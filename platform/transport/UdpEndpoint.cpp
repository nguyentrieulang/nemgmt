#include "UdpEndpoint.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include "../log/ILog.h"

using namespace CCLock;

namespace CCTransport {
	uint64_t udpAddress(const std::string& ip, uint16_t port) {
		uint32_t ipNet = 0;
		if (inet_pton(AF_INET, ip.c_str(), &ipNet) != 1) return 0;
		return (static_cast<uint64_t>(ipNet) << 16) | port;
	}

	bool udpSplitAddress(uint64_t addr, std::string& ip, uint16_t& port) {
		if ((addr >> 48) != 0) return false;
		uint32_t ipNet = static_cast<uint32_t>(addr >> 16);
		char text[INET_ADDRSTRLEN];
		if (!inet_ntop(AF_INET, &ipNet, text, sizeof(text))) return false;
		ip = text;
		port = static_cast<uint16_t>(addr & 0xFFFF);
		return true;
	}

	std::unique_ptr<IEndpoint> createUdpEndpoint(const std::string& ip, uint16_t port) {
		return std::unique_ptr<IEndpoint>(new UdpEndpoint(ip, port));
	}

	UdpEndpoint::UdpEndpoint(const std::string& ip, uint16_t port)
		: mIp(ip), mPort(port), mLock(LockFactory::createLock(STD_MUTEX_LOCK)) {}

	UdpEndpoint::~UdpEndpoint() {
		close();
	}

	bool UdpEndpoint::open(RxCallback onReceive) {
		LockGuard g(*mLock);
		if (mState != State::Fresh || !onReceive) return false;
		mState = State::Closed;   // a failed open is final as well

		struct sockaddr_in local;
		memset(&local, 0, sizeof(local));
		local.sin_family = AF_INET;
		local.sin_port = htons(mPort);
		if (inet_pton(AF_INET, mIp.c_str(), &local.sin_addr) != 1) {
			LogPrint(ERROR_LOG, "UdpEndpoint: '%s' is not an IPv4 address", mIp.c_str());
			return false;
		}
		int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
		if (fd < 0) {
			LogPrint(ERROR_LOG, "UdpEndpoint: socket() failed: %s", strerror(errno));
			return false;
		}
		// No SO_REUSEADDR: on Linux it lets a second UDP socket bind the same port,
		// and a busy port must fail here.
		if (bind(fd, reinterpret_cast<struct sockaddr*>(&local), sizeof(local)) != 0) {
			LogPrint(ERROR_LOG, "UdpEndpoint: bind(%s:%u) failed: %s", mIp.c_str(),
			         static_cast<unsigned>(mPort), strerror(errno));
			::close(fd);
			return false;
		}
		int flags = fcntl(fd, F_GETFL);
		if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) != 0) {
			LogPrint(ERROR_LOG, "UdpEndpoint: cannot make the socket non-blocking: %s", strerror(errno));
			::close(fd);
			return false;
		}
		mFd = fd;
		mCallback = std::move(onReceive);
		if (!mRx.start(fd, [this] { onReadable(); })) {
			mFd = -1;
			::close(fd);
			return false;
		}
		mState = State::Open;
		return true;
	}

	void UdpEndpoint::onReadable() {
		uint8_t buf[kMaxPayload + 1];   // one spare byte detects an oversized datagram
		for (;;) {
			if (mRx.stopping()) return;
			struct sockaddr_in from;
			socklen_t fromLen = sizeof(from);
			ssize_t n = recvfrom(mFd, buf, sizeof(buf), MSG_DONTWAIT,
			                     reinterpret_cast<struct sockaddr*>(&from), &fromLen);
			if (n < 0) {
				if (errno == EINTR) continue;
				if (errno != EAGAIN && errno != EWOULDBLOCK)
					LogPrint(ERROR_LOG, "UdpEndpoint: recvfrom() on port %u failed: %s",
					         static_cast<unsigned>(mPort), strerror(errno));
				return;
			}
			if (n > kMaxPayload) {
				uint64_t dropped = 0;
				if (mOversizeLimit.allow(std::chrono::steady_clock::now(), dropped))
					LogPrint(WARN_LOG, "UdpEndpoint: dropped a datagram over %d bytes on port %u (%llu dropped since the last one)",
					         kMaxPayload, static_cast<unsigned>(mPort), static_cast<unsigned long long>(dropped));
				continue;
			}
			if (fromLen < sizeof(from) || from.sin_family != AF_INET) continue;
			uint64_t fromAddr = (static_cast<uint64_t>(from.sin_addr.s_addr) << 16) | ntohs(from.sin_port);
			mCallback(buf, static_cast<int>(n), fromAddr);
		}
	}

	int UdpEndpoint::sendTo(const uint8_t* buf, int len, uint64_t addr) {
		if (len < 0 || len > kMaxPayload || (buf == nullptr && len > 0)) return -1;
		struct sockaddr_in to;
		memset(&to, 0, sizeof(to));
		to.sin_family = AF_INET;
		to.sin_addr.s_addr = static_cast<uint32_t>(addr >> 16);
		to.sin_port = htons(static_cast<uint16_t>(addr & 0xFFFF));
		ssize_t n;
		int err = 0;
		bool logIt = false;
		uint64_t dropped = 0;
		{
			LockGuard g(*mLock);
			if (mFd < 0) return -1;
			do {
				n = sendto(mFd, buf, static_cast<size_t>(len), MSG_DONTWAIT,
				           reinterpret_cast<struct sockaddr*>(&to), sizeof(to));
			} while (n < 0 && errno == EINTR);
			if (n < 0) {
				err = errno;
				logIt = mSendFailLimit.allow(std::chrono::steady_clock::now(), dropped);
			}
		}
		if (n >= 0) return static_cast<int>(n);
		if (logIt)   // never with mLock held: writing the log may block
			LogPrint(ERROR_LOG, "UdpEndpoint: sendto() from port %u failed: %s (%llu dropped since the last one)",
			         static_cast<unsigned>(mPort), strerror(err), static_cast<unsigned long long>(dropped));
		return -1;
	}

	void UdpEndpoint::close() {
		mRx.stop();   // never with mLock held: the callback may take it through sendTo()
		LockGuard g(*mLock);
		if (mFd >= 0) {
			::close(mFd);
			mFd = -1;
		}
		mState = State::Closed;
	}
}
