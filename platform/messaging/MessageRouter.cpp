#include "MessageRouter.h"
#include <stdio.h>
#include <string.h>
#include <atomic>
#include <chrono>
#include <exception>
#include <unordered_map>
#include <utility>
#include <vector>
#include <arpa/inet.h>
#include "../lock/ILock.h"
#include "../log/ILog.h"
#include "../log/LogRateLimit.h"
#include "../message/MsgNames.h"
#include "../peermgmt/FifoPeer.h"
#include "../peermgmt/UdpPeer.h"
#include "../transport/PeerAddress.h"
#include "../worker/TidTable.h"

namespace CCMessaging {
	namespace {
		// A channel that owns a transport endpoint. close() is called by Stop()/Reset() outside
		// the router lock; the destructor closes as well.
		class EndpointChannel : public IChannel {
			public:
				EndpointChannel(std::unique_ptr<CCTransport::IEndpoint> ep, CCPeer::PeerType type)
					: mEp(std::move(ep)), mType(type) {}
				CCPeer::PeerType peerType() const override { return mType; }
				int sendBytes(const uint8_t* buf, int len, uint64_t addr) override {
					return mEp->sendTo(buf, len, addr);
				}
				bool open(CCTransport::RxCallback cb) { return mEp->open(std::move(cb)); }
				void close() { mEp->close(); }
			private:
				std::unique_ptr<CCTransport::IEndpoint> mEp;
				const CCPeer::PeerType mType;
		};

		// The only place that builds a peer object from an address.
		CCPeer::PeerPtr makePeer(CCPeer::PeerType type, uint32_t channel, uint64_t addr) {
			if (type == CCPeer::PeerType::Udp) {
				auto p = std::make_shared<CCPeer::UdpPeer>(channel);
				std::string ip;
				uint16_t port = 0;
				// Source port 0 cannot be answered: UdpPeer keeps such a peer not sendable.
				if (CCTransport::udpSplitAddress(addr, ip, port) && p->setAddress(ip))
					p->setPort(port);
				return p;
			}
			auto p = std::make_shared<CCPeer::FifoPeer>(channel);
			if (!p->setAddress(addr)) {
				// 0 or an unknown address: stays not sendable, so it is never listed.
			}
			return p;
		}

		// Key: udpAddress(ip, port), port 0 for any port. Value: how often the entry was added.
		using SourceMap = std::unordered_map<uint64_t, uint32_t>;

		struct ChannelEntry {
			std::shared_ptr<IChannel> channel;
			CCPeer::PeerType type;
			SourceFilterMode mode = SourceFilterMode::kAllowAll;
			SourceMap sources;               // used in kAllowList only
		};

		// 0: not an IPv4 address, or 0.0.0.0, which is never the source of a packet.
		uint64_t sourceKey(const char* ip, uint16_t port) {
			if (ip == nullptr) return 0;
			const uint64_t key = CCTransport::udpAddress(ip, port);
			return (key >> 16) != 0 ? key : 0;
		}

		bool sourceAllowed(const SourceMap& sources, uint64_t fromAddr) {
			return sources.count(fromAddr) != 0 || sources.count(fromAddr & ~static_cast<uint64_t>(0xFFFF)) != 0;
		}

		// Closes the endpoints among channels. Must be called without the router lock.
		void closeEndpoints(const std::vector<std::shared_ptr<IChannel>>& channels) {
			for (const auto& c : channels) {
				auto* ep = dynamic_cast<EndpointChannel*>(c.get());
				if (ep != nullptr) ep->close();
			}
		}

		class RouterSender : public CCWorker::ISender {
			public:
				int send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) override {
					return MessageRouter::send(to, msg);
				}
		};

		struct State {
			std::unique_ptr<CCLock::ILock> lock;
			std::unordered_map<uint32_t, ChannelEntry> channels;
			uint32_t nextChannel = 1;
			std::unordered_map<uint16_t, MessageRouter::MessageFactory> factories;
			std::unordered_map<uint16_t, MessageRouter::RequestHandler> handlers;
			CCLog::LogRateLimit exceptionLog;      // guarded by lock
			CCLog::LogRateLimit wrongKindLog;      // guarded by lock
			CCLog::LogRateLimit sourceLog;         // guarded by lock
			State() : lock(CCLock::LockFactory::createLock(STD_MUTEX_LOCK)) {}
		};

		State& state() {
			static State s;
			return s;
		}

		std::atomic<bool>     gInited{false};

		std::atomic<uint64_t> gDroppedShort{0};
		std::atomic<uint64_t> gDroppedTooLong{0};
		std::atomic<uint64_t> gDroppedBadMessage{0};
		std::atomic<uint64_t> gDroppedUnknownTid{0};
		std::atomic<uint64_t> gDroppedNoHandler{0};
		std::atomic<uint64_t> gDroppedNoWorker{0};
		std::atomic<uint64_t> gDroppedNoChannel{0};
		std::atomic<uint64_t> gRoutedReplies{0};
		std::atomic<uint64_t> gDroppedStopped{0};
		std::atomic<uint64_t> gDroppedBadLength{0};
		std::atomic<uint64_t> gDroppedException{0};
		std::atomic<uint64_t> gDroppedNotSendable{0};
		std::atomic<uint64_t> gDroppedSource{0};
		std::atomic<int>      gMaxMsgSize{MessageRouter::kMaxMsgSize};
		std::atomic<bool>     gStopped{false};

		// True while this thread runs a router receive callback (an endpoint receive thread).
		// Closing or destroying endpoints from there could join another receive thread that is
		// joining this one (deadlock), or destroy the endpoint this thread is still inside.
		thread_local bool tOnReceiveThread = false;

		// Called from a catch block on a receive thread, typically out of memory: must not throw.
		void reportReceiveException(uint32_t channel, const uint8_t* buf, int len, uint64_t fromAddr,
		                            const char* what) noexcept {
			const uint64_t total = ++gDroppedException;
			try {
				uint64_t suppressed = 0;
				{
					State& s = state();
					CCLock::LockGuard g(*s.lock);
					if (!s.exceptionLog.allow(std::chrono::steady_clock::now(), suppressed)) return;
				}
				uint16_t idRaw = 0;
				if (buf != nullptr && len >= static_cast<int>(sizeof(idRaw))) memcpy(&idRaw, buf, sizeof(idRaw));
				LogPrint(ERROR_LOG, "MessageRouter: exception, packet %s (0x%04x) from channel %u addr %llx dropped: %s "
					"(%llu dropped so far, %llu more since the last line)",
					CCMessage::msgIdName(ntohs(idRaw)), static_cast<unsigned>(ntohs(idRaw)), channel, static_cast<unsigned long long>(fromAddr), what,
					static_cast<unsigned long long>(total), static_cast<unsigned long long>(suppressed));
			} catch (...) {                        // the log line is lost, the receive thread is not
			}
		}

		// Called without the router lock. The address is text only when a line is written.
		void reportDroppedSource(uint32_t channel, uint64_t fromAddr, uint64_t total, uint64_t suppressed) {
			std::string ip = "?";
			uint16_t port = 0;
			CCTransport::udpSplitAddress(fromAddr, ip, port);
			LogPrint(WARN_LOG, "MessageRouter: packet from %s:%u on channel %u dropped, source not allowed "
				"(%llu dropped, %llu more since the last line)", ip.c_str(), static_cast<unsigned>(port),
				static_cast<unsigned>(channel), static_cast<unsigned long long>(total),
				static_cast<unsigned long long>(suppressed));
		}

		// Shared by addChannel and openEndpoint: the channel and its filter appear in one step.
		uint32_t insertChannel(std::shared_ptr<IChannel> channel, SourceFilterMode mode, SourceMap sources) {
			const CCPeer::PeerType type = channel->peerType();   // outside the lock
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			uint32_t id = s.nextChannel++;
			if (id == 0) id = s.nextChannel++;
			s.channels.emplace(id, ChannelEntry{std::move(channel), type, mode, std::move(sources)});
			return id;
		}
	}

	void MessageRouter::Init() {
		gStopped = false;   // Close() then Init() receives again
		bool expected = false;
		if (!gInited.compare_exchange_strong(expected, true)) return;
		CCWorker::WorkerManagement::SetSender(std::make_shared<RouterSender>());
	}

	void MessageRouter::Reset() {
		if (tOnReceiveThread) {
			LogPrint(ERROR_LOG, "MessageRouter::Reset() on a receive thread is not allowed: only Stop() applied");
			Stop();
			return;
		}
		std::vector<std::shared_ptr<IChannel>> dropped;
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			for (auto& kv : s.channels) dropped.push_back(std::move(kv.second.channel));
			s.channels.clear();
			s.factories.clear();
			s.handlers.clear();
			// Channel ids are never reused: a packet for an old id must not land on a channel
			// created after Reset().
		}
		closeEndpoints(dropped);   // joins the receive threads, outside the lock
		dropped.clear();
		gDroppedShort = 0;
		gDroppedTooLong = 0;
		gDroppedBadMessage = 0;
		gDroppedUnknownTid = 0;
		gDroppedNoHandler = 0;
		gDroppedNoWorker = 0;
		gDroppedNoChannel = 0;
		gRoutedReplies = 0;
		gDroppedStopped = 0;
		gDroppedBadLength = 0;
		gDroppedException = 0;
		gDroppedNotSendable = 0;
		gDroppedSource = 0;
		gMaxMsgSize = kMaxMsgSize;
		gStopped = false;
		gInited = false;
		CCWorker::WorkerManagement::SetSender(nullptr);
	}

	void MessageRouter::Stop() {
		gStopped.store(true);
	}

	void MessageRouter::Close() {
		Stop();
		if (tOnReceiveThread) {
			LogPrint(ERROR_LOG, "MessageRouter::Close() on a receive thread: only Stop() applied; call Close() from another thread");
			return;
		}
		std::vector<std::shared_ptr<IChannel>> channels;
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			for (const auto& kv : s.channels) channels.push_back(kv.second.channel);
		}
		closeEndpoints(channels);   // outside the lock: a callback in flight may need it
	}

	void MessageRouter::registerMessage(uint16_t msgId, MessageFactory factory) {
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		s.factories[msgId] = std::move(factory);
	}

	bool MessageRouter::registerHandler(uint16_t msgId, RequestHandler handler) {
		CCMessage::MsgKind kind = CCMessage::msgKindOf(msgId);
		if (kind != CCMessage::MsgKind::Request && kind != CCMessage::MsgKind::Notify) return false;
		if (!handler) return false;
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		s.handlers[msgId] = std::move(handler);
		return true;
	}

	uint32_t MessageRouter::addChannel(std::shared_ptr<IChannel> channel) {
		if (!channel) return 0;
		return insertChannel(std::move(channel), SourceFilterMode::kAllowAll, SourceMap());
	}

	uint32_t MessageRouter::openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep) {
		return openEndpoint(std::move(ep), SourceFilter());
	}

	uint32_t MessageRouter::openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep, const SourceFilter& filter) {
		if (!ep) return 0;
		CCPeer::PeerType type;
		if (strcmp(ep->kind(), "udp") == 0) type = CCPeer::PeerType::Udp;
		else if (strcmp(ep->kind(), "fifo") == 0) type = CCPeer::PeerType::Fifo;
		else {
			LogPrint(ERROR_LOG, "MessageRouter: unknown endpoint kind %s", ep->kind());
			return 0;
		}
		SourceMap sources;
		if (filter.mode == SourceFilterMode::kAllowList) {
			// The addresses of a FIFO channel are not IP addresses.
			if (type != CCPeer::PeerType::Udp) {
				LogPrint(ERROR_LOG, "MessageRouter: a source filter needs a UDP endpoint");
				return 0;
			}
			for (const AllowedSource& a : filter.allowed) {
				const uint64_t key = sourceKey(a.ip.c_str(), a.port);
				if (key == 0) {
					LogPrint(ERROR_LOG, "MessageRouter: bad allowed source %s:%u", a.ip.c_str(),
						static_cast<unsigned>(a.port));
					return 0;
				}
				++sources[key];
			}
		}
		auto channel = std::make_shared<EndpointChannel>(std::move(ep), type);
		// Registered before open(), with its filter: the first packet may arrive before open()
		// returns.
		uint32_t ch = insertChannel(channel, filter.mode, std::move(sources));
		if (ch == 0) return 0;
		bool opened = channel->open([ch](const uint8_t* buf, int len, uint64_t fromAddr) {
			tOnReceiveThread = true;
			MessageRouter::onReceive(ch, buf, len, fromAddr);
		});
		if (opened) return ch;
		LogPrint(ERROR_LOG, "MessageRouter: cannot open the endpoint of channel %u", ch);
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			s.channels.erase(ch);
		}
		return 0;   // the endpoint is destroyed with the last reference, outside the lock
	}

	uint32_t MessageRouter::openUdp(const char* ip, uint16_t port) {
		if (ip == nullptr) return 0;
		return openEndpoint(CCTransport::createUdpEndpoint(ip, port));
	}

	uint32_t MessageRouter::openUdp(const char* ip, uint16_t port, const SourceFilter& filter) {
		if (ip == nullptr) return 0;
		return openEndpoint(CCTransport::createUdpEndpoint(ip, port), filter);
	}

	uint32_t MessageRouter::openFifo(const std::string& path) {
		return openEndpoint(CCTransport::createFifoEndpoint(path));
	}

	bool MessageRouter::addAllowedSource(uint32_t channel, const char* ip, uint16_t port) {
		const uint64_t key = sourceKey(ip, port);
		if (key == 0) return false;
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		auto it = s.channels.find(channel);
		// kAllowList implies a UDP channel (openEndpoint).
		if (it == s.channels.end() || it->second.mode != SourceFilterMode::kAllowList) return false;
		++it->second.sources[key];
		return true;
	}

	bool MessageRouter::removeAllowedSource(uint32_t channel, const char* ip, uint16_t port) {
		const uint64_t key = sourceKey(ip, port);
		if (key == 0) return false;
		State& s = state();
		CCLock::LockGuard g(*s.lock);
		auto it = s.channels.find(channel);
		if (it == s.channels.end() || it->second.mode != SourceFilterMode::kAllowList) return false;
		auto entry = it->second.sources.find(key);
		if (entry == it->second.sources.end()) return false;
		if (--entry->second == 0) it->second.sources.erase(entry);
		return true;
	}

	CCPeer::PeerPtr MessageRouter::udpPeer(uint32_t channel, const char* ip, uint16_t port) {
		if (ip == nullptr) return nullptr;
		const uint64_t addr = CCTransport::udpAddress(ip, port);
		if (addr == 0) return nullptr;
		return makePeer(CCPeer::PeerType::Udp, channel, addr);
	}

	CCPeer::PeerPtr MessageRouter::fifoPeer(uint32_t channel, const std::string& path) {
		const uint64_t addr = CCTransport::fifoAddress(path);
		if (addr == 0) return nullptr;
		return makePeer(CCPeer::PeerType::Fifo, channel, addr);
	}

	int MessageRouter::setMaxMsgSize(int bytes) {
		int v = bytes;
		if (v < CCMessage::kMsgHeaderSize) v = CCMessage::kMsgHeaderSize;
		if (v > kMaxMsgSize) v = kMaxMsgSize;
		if (v != bytes) {
			LogPrint(WARN_LOG, "MessageRouter::setMaxMsgSize(%d) clamped to %d", bytes, v);
		}
		gMaxMsgSize.store(v);
		return v;
	}

	int MessageRouter::maxMsgSize() {
		return gMaxMsgSize.load();
	}

	int MessageRouter::send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg) {
		std::shared_ptr<IChannel> channel;
		const CCPeer::PeerType peerType = to.type();   // virtual calls stay outside the router lock
		const uint32_t channelId = to.channel();
		bool wrongKind = false;
		bool logWrongKind = false;
		uint64_t suppressed = 0;
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			auto it = s.channels.find(channelId);
			if (it == s.channels.end()) {
				gDroppedNoChannel++;
				return -1;
			}
			// The address of one kind of peer means nothing to a channel of another kind.
			if (it->second.type != peerType) {
				wrongKind = true;
				logWrongKind = s.wrongKindLog.allow(std::chrono::steady_clock::now(), suppressed);
			} else {
				channel = it->second.channel;
			}
		}
		if (wrongKind) {
			gDroppedNotSendable++;
			// A setup error of the application, not network data. Logged outside the router lock.
			if (logWrongKind) {
				LogPrint(WARN_LOG, "MessageRouter: the peer and channel %u are of different kinds, message not sent "
					"(%llu more since the last line)", static_cast<unsigned>(channelId),
					static_cast<unsigned long long>(suppressed));
			}
			return -1;
		}
		const uint64_t addr = to.sendAddress();
		if (addr == 0) {
			gDroppedNotSendable++;
			return -1;
		}
		uint8_t buf[kMaxMsgSize];
		int cap = maxMsgSize();
		int n = msg.encode(buf, static_cast<uint16_t>(cap));
		if (n < CCMessage::kMsgHeaderSize || n > cap) return -1;   // encode failed or too long
		CCMessage::stampWireLengthAndSeq(buf, n);                  // Length = n - 14, SEQ = 0
		return channel->sendBytes(buf, n, addr);
	}

	// Function try block: factories, decoding, app handlers and the worker queues may all throw
	// (bad_alloc above all), and nothing above this function catches. The packet is dropped.
	void MessageRouter::onReceive(uint32_t channel, const uint8_t* buf, int len, uint64_t fromAddr) try {
		if (gStopped.load()) { gDroppedStopped++; return; }
		CCPeer::PeerType type;
		bool rejected = false;
		bool logRejected = false;
		uint64_t rejectedTotal = 0;
		uint64_t suppressed = 0;
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			auto it = s.channels.find(channel);
			if (it == s.channels.end()) {
				gDroppedNoChannel++;
				return;
			}
			type = it->second.type;
			// Before anything looks at the bytes of the packet.
			if (it->second.mode == SourceFilterMode::kAllowList && !sourceAllowed(it->second.sources, fromAddr)) {
				rejected = true;
				rejectedTotal = ++gDroppedSource;
				logRejected = s.sourceLog.allow(std::chrono::steady_clock::now(), suppressed);
			}
		}
		if (rejected) {
			if (logRejected) reportDroppedSource(channel, fromAddr, rejectedTotal, suppressed);
			return;
		}
		if (len < 0 || len > maxMsgSize()) { gDroppedTooLong++; return; }
		if (buf == nullptr || len < CCMessage::kMsgHeaderSize) { gDroppedShort++; return; }
		// The Length field must match the bytes that arrived, on every transport.
		if (len != CCMessage::kMsgHeaderSize + CCMessage::wireValueLength(buf)) { gDroppedBadLength++; return; }

		uint16_t idRaw = 0;
		memcpy(&idRaw, buf, sizeof(idRaw));
		uint16_t id = ntohs(idRaw);
		if (CCMessage::msgKindOf(id) == CCMessage::MsgKind::Unknown) {
			gDroppedBadMessage++;
			return;
		}

		MessageFactory factory;
		RequestHandler handler;
		{
			State& s = state();
			CCLock::LockGuard g(*s.lock);
			auto fit = s.factories.find(id);
			if (fit != s.factories.end()) factory = fit->second;
			auto hit = s.handlers.find(id);
			if (hit != s.handlers.end()) handler = hit->second;
		}
		// A missing factory still decodes the header. Otherwise a reply whose id was never
		// registered becomes a silent timeout on the sender.
		std::unique_ptr<CCMessage::IMessage> msg = factory ? factory()
		                                                   : std::make_unique<CCMessage::IIPBaseMessage>();
		auto* ip = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
		if (ip == nullptr || ip->decode(const_cast<uint8_t*>(buf), static_cast<uint16_t>(len)) < 0) {
			gDroppedBadMessage++;
			return;
		}

		switch (CCMessage::msgKindOf(id)) {
			case CCMessage::MsgKind::Reply: {
				auto owner = CCWorker::TidTable::find(ip->getTID());
				if (!owner) { gDroppedUnknownTid++; return; }
				if (CCWorker::WorkerManagement::deliverReply(*owner, ip->getTID(), std::move(msg)))
					gRoutedReplies++;
				else
					gDroppedNoWorker++;
				return;
			}
			case CCMessage::MsgKind::Request:
			case CCMessage::MsgKind::Notify:
				if (!handler) { gDroppedNoHandler++; return; }
				// Built outside the lock; bad_alloc is caught below and drops the packet.
				handler(std::move(msg), makePeer(type, channel, fromAddr));
				return;
			default:
				gDroppedNoHandler++;
				return;
		}
	} catch (const std::exception& e) {
		reportReceiveException(channel, buf, len, fromAddr, e.what());
	} catch (...) {
		reportReceiveException(channel, buf, len, fromAddr, "unknown exception");
	}

	RouterStats MessageRouter::stats() {
		RouterStats s;
		s.droppedShort      = gDroppedShort.load();
		s.droppedTooLong    = gDroppedTooLong.load();
		s.droppedBadMessage = gDroppedBadMessage.load();
		s.droppedUnknownTid = gDroppedUnknownTid.load();
		s.droppedNoHandler  = gDroppedNoHandler.load();
		s.droppedNoWorker   = gDroppedNoWorker.load();
		s.droppedNoChannel  = gDroppedNoChannel.load();
		s.routedReplies     = gRoutedReplies.load();
		s.droppedStopped    = gDroppedStopped.load();
		s.droppedBadLength  = gDroppedBadLength.load();
		s.droppedException  = gDroppedException.load();
		s.droppedNotSendable = gDroppedNotSendable.load();
		s.droppedSource     = gDroppedSource.load();
		return s;
	}
}
