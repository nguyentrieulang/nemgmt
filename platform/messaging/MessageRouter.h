#ifndef MESSAGE_ROUTER_H_NEMGMT
#define MESSAGE_ROUTER_H_NEMGMT
#include <stdint.h>
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>
#include "../command/CommandTypes.h"
#include "../message/IMessage.h"
#include "../transport/IEndpoint.h"
#include "../worker/worker.h"
#include "../peermgmt/IPeer.h"

namespace CCMessaging {
	class IChannel {
		public:
			virtual ~IChannel() = default;
			// addr is the peer's send address; its meaning belongs to the channel (udpAddress, fifoAddress).
			// Returns >= 0 on success.
			virtual int sendBytes(const uint8_t* buf, int len, uint64_t addr) = 0;
			// Which IPeer class the router builds for a sender on this channel.
			virtual CCPeer::PeerType peerType() const = 0;
	};

	struct RouterStats {
		uint64_t droppedShort      = 0;
		uint64_t droppedTooLong    = 0;
		uint64_t droppedBadMessage = 0;
		uint64_t droppedUnknownTid = 0;
		uint64_t droppedNoHandler  = 0;
		uint64_t droppedNoWorker   = 0;
		uint64_t droppedNoChannel  = 0;
		uint64_t routedReplies     = 0;
		uint64_t droppedStopped    = 0;   // received after Stop()
		uint64_t droppedBadLength  = 0;   // len != kMsgHeaderSize + Length
		uint64_t droppedException  = 0;   // an exception on a receive path, packet dropped
		uint64_t droppedNotSendable = 0;  // send(): peer without an address, or not of the channel's kind
		uint64_t droppedSource     = 0;   // source address not in the filter of the channel
	};

	// Which sources a channel accepts. Set when the endpoint is opened. This is an address filter,
	// not authentication: a UDP source address can be forged.
	enum class SourceFilterMode : uint8_t { kAllowAll, kAllowList };
	struct AllowedSource {
		std::string ip;          // IPv4, not 0.0.0.0
		uint16_t    port = 0;    // 0: any port
	};
	struct SourceFilter {
		SourceFilterMode mode = SourceFilterMode::kAllowAll;
		std::vector<AllowedSource> allowed;       // kAllowList with no entry drops everything
	};

	// The only layer that includes worker, command, message and transport together.
	// Handlers and channels are copied out of the lock before they are called.
	class MessageRouter {
		public:
			// Compile-time ceiling of one message on the wire (header + VALUE). Equals the transport ceiling.
			static constexpr int kMaxMsgSize = 2048;
			static_assert(kMaxMsgSize == CCTransport::kMaxPayload, "router and transport sizes differ");
			static_assert(kMaxMsgSize - CCMessage::kMsgHeaderSize <= 0xFFFF, "Length must fit in u16");

			// Runtime limit of one message (header + VALUE) for send() and onReceive(). Default kMaxMsgSize.
			// bytes is clamped into [CCMessage::kMsgHeaderSize, kMaxMsgSize]; returns the value in effect.
			// Any thread; call it before openUdp/openFifo. A clamped value logs a WARN.
			// Endpoints are not affected: they always use the compile-time ceiling.
			static int setMaxMsgSize(int bytes);
			static int maxMsgSize();

			using MessageFactory = std::function<std::unique_ptr<CCMessage::IMessage>()>;
			using RequestHandler = std::function<void(std::unique_ptr<CCMessage::IMessage>, CCPeer::PeerPtr)>;

			// Installs this router as the process sender. Idempotent.
			// Reset() closes every endpoint and drops channels, registrations, stats and the sender.
			// Channel ids are not reused.
			// Init() also clears the Stop() flag, so Close(); Init(); receives again.
			static void Init();
			// Also clears the Stop() flag. Not on an endpoint receive thread (a handler registered
			// with registerHandler runs on one): there it logs an ERROR and only applies Stop().
			static void Reset();
			// Any thread, idempotent. From now on onReceive drops every packet (droppedStopped).
			// Endpoints stay open and send() keeps working, so commands can still send from onShutdown.
			// App order: Stop(); WorkerManagement::Shutdown(); Close();
			static void Stop();
			// Idempotent; implies Stop(). Closes every endpoint (its receive thread is joined) outside
			// the router lock. The channels stay registered until Reset(), but send() on a closed
			// endpoint fails. Any thread except an endpoint receive thread (a handler registered with
			// registerHandler runs on one): there it logs an ERROR and only applies Stop(), since
			// joining another receive thread from one can deadlock.
			static void Close();

			static void registerMessage(uint16_t msgId, MessageFactory factory);
			// Request or Notify only. Returns false for a reply id or an empty handler.
			static bool registerHandler(uint16_t msgId, RequestHandler handler);

			// T is default-constructed on the worker. onStart receives the request as initial; the
			// sender is kept by the worker as the command's origin (Context::reply).
			template <class T>
			static bool registerCommand(uint16_t msgId) {
				static_assert(std::is_default_constructible<T>::value,
				              "T must be default constructible");
				return registerHandler(msgId, [](std::unique_ptr<CCMessage::IMessage> msg, CCPeer::PeerPtr from) {
					auto* raw = dynamic_cast<CCMessage::IIPBaseMessage*>(msg.get());
					if (raw == nullptr) return;
					msg.release();
					CCWorker::WorkerManagement::createFromRequest<T>(
						std::unique_ptr<CCMessage::IIPBaseMessage>(raw), std::move(from));
				});
			}

			// 0 if channel is null. Ids start at 1.
			static uint32_t addChannel(std::shared_ptr<IChannel> channel);

			// Takes ownership, registers the channel, then opens the endpoint with a callback bound
			// to the new channel id (a packet may arrive before this returns). 0 on failure: the
			// channel is removed and the endpoint destroyed. No limit on the number of channels.
			static uint32_t openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep);
			// = openEndpoint(createUdpEndpoint(ip, port)). 0 on failure (e.g. port busy).
			static uint32_t openUdp(const char* ip, uint16_t port);
			// = openEndpoint(createFifoEndpoint(path)). 0 on failure.
			static uint32_t openFifo(const std::string& path);

			// As openEndpoint/openUdp, with the filter in force before open(), so that no packet gets
			// past it. 0 also for a bad entry, or kAllowList on an endpoint that is not UDP. The
			// forms without a filter accept every source.
			static uint32_t openEndpoint(std::unique_ptr<CCTransport::IEndpoint> ep, const SourceFilter& filter);
			static uint32_t openUdp(const char* ip, uint16_t port, const SourceFilter& filter);

			// Entries are counted: an entry added twice stays until removed twice. Any thread; a
			// packet already past the filter is still delivered after removeAllowedSource().
			// false: unknown channel, not a UDP channel, a channel without kAllowList, a bad
			// address, or (remove) no such entry.
			static bool addAllowedSource(uint32_t channel, const char* ip, uint16_t port);
			static bool removeAllowedSource(uint32_t channel, const char* ip, uint16_t port);

			// Peer objects for a destination on `channel` (peerId() is 0). udpPeer: null if ip is null
			// or not an IPv4 address; not sendable() with port 0. fifoPeer: null if path is empty.
			// The channel id is not checked here: send() to an unknown channel fails.
			static CCPeer::PeerPtr udpPeer(uint32_t channel, const char* ip, uint16_t port);
			static CCPeer::PeerPtr fifoPeer(uint32_t channel, const std::string& path);

			// < 0: unknown channel, `to` not sendable(), the message does not encode or is too long,
			// or the channel refused it.
			static int  send(const CCPeer::IPeer& to, const CCMessage::IIPBaseMessage& msg);
			static void onReceive(uint32_t channel, const uint8_t* buf, int len, uint64_t fromAddr);
			static RouterStats stats();
	};
}
#endif
