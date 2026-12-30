#ifndef PEER_ADDRESS_H_CCPLATFORM
#define PEER_ADDRESS_H_CCPLATFORM
#include <stdint.h>
#include <string>

// Conversions between endpoint addresses (uint64_t) and their readable parts.
namespace CCTransport {
	// UDP address: (IPv4 in network order << 16) | port in host order. 0 if ip is not IPv4.
	uint64_t udpAddress(const std::string& ip, uint16_t port);
	// Reverse of udpAddress. false (outputs unchanged): addr has bits above 48 or inet_ntop fails.
	bool udpSplitAddress(uint64_t addr, std::string& ip, uint16_t& port);
	// FIFO address: process-wide id of a FIFO path (registered on first use, never reused, != 0).
	// 0 for an empty path.
	uint64_t fifoAddress(const std::string& path);
	std::string fifoPath(uint64_t addr);               // "" if unknown
}
#endif
