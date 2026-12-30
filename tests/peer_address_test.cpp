// PeerMgmt K1: peer address helpers and the IPeer classes (docs/LLD-peermgmt-module.md 4.3, case 1).
// No socket is opened: addresses are plain numbers here, so testPort() is not needed.
#include <cstdint>
#include <memory>
#include <string>
#include "testlib.h"
#include "peermgmt/FifoPeer.h"
#include "peermgmt/IPeer.h"
#include "peermgmt/UdpPeer.h"
#include "transport/PeerAddress.h"

using namespace CCPeer;
using namespace CCTransport;

namespace {
	// channel() and sendAddress() are for MessageRouter only; the test reads them through subclasses.
	struct UdpProbe : UdpPeer {
		using UdpPeer::UdpPeer;
		using UdpPeer::channel;
		using UdpPeer::sendAddress;
	};
	struct FifoProbe : FifoPeer {
		using FifoPeer::FifoPeer;
		using FifoPeer::channel;
		using FifoPeer::sendAddress;
	};

	bool hasControlChar(const std::string& text) {
		for (unsigned char c : text) {
			if (c < 0x20 || c == 0x7F) return true;
		}
		return false;
	}
}

TEST(peer_addresses_round_trip) {
	// udpAddress and udpSplitAddress are inverses.
	const uint64_t addr = udpAddress("127.0.0.1", 3399);
	REQUIRE(addr != 0);
	std::string ip;
	uint16_t port = 0;
	REQUIRE(udpSplitAddress(addr, ip, port));
	CHECK(ip == "127.0.0.1");
	CHECK(port == 3399);
	CHECK(udpAddress(ip, port) == addr);
	CHECK(udpAddress("999.1.1.1", 3399) == 0);
	// Bits above 48: refused, outputs unchanged.
	ip = "unchanged";
	port = 7;
	CHECK(!udpSplitAddress(addr | (1ULL << 48), ip, port));
	CHECK(ip == "unchanged");
	CHECK(port == 7);

	// A new UdpPeer has no address: not sendable, and not even the same address as itself.
	UdpProbe empty(1);
	CHECK(empty.type() == PeerType::Udp);
	CHECK(empty.peerId() == 0);
	CHECK(empty.channel() == 1);
	CHECK(empty.address() == "0.0.0.0");
	CHECK(empty.port() == 0);
	CHECK(empty.sendAddress() == 0);
	CHECK(!empty.sendable());
	CHECK(!empty.sameAddress(empty));
	CHECK(!empty.sameAddress(UdpProbe(1)));

	// The send address follows setAddress and setPort, in either order.
	UdpProbe udp(1);
	udp.setPort(3399);
	REQUIRE(udp.setAddress("127.0.0.1"));
	CHECK(udp.sendAddress() == addr);
	CHECK(udp.sendable());
	CHECK(udp.sameAddress(udp));
	CHECK(udp.info() == "udp 127.0.0.1:3399 channel 1");
	CHECK(!hasControlChar(udp.info()));
	CHECK(!udp.sameAddress(empty));
	CHECK(!empty.sameAddress(udp));

	// A refused address changes nothing.
	CHECK(!udp.setAddress("999.1.1.1"));
	CHECK(!udp.setAddress(""));
	CHECK(!udp.setAddress(std::string("127.0.0.2\0x", 11)));   // embedded NUL
	CHECK(udp.address() == "127.0.0.1");
	CHECK(udp.port() == 3399);
	CHECK(udp.sendAddress() == addr);

	// Same channel and address match; another channel or port does not.
	UdpProbe same(1), otherChannel(2), otherPort(1);
	REQUIRE(same.setAddress("127.0.0.1"));
	same.setPort(3399);
	REQUIRE(otherChannel.setAddress("127.0.0.1"));
	otherChannel.setPort(3399);
	REQUIRE(otherPort.setAddress("127.0.0.1"));
	otherPort.setPort(3400);
	CHECK(udp.sameAddress(same));
	CHECK(same.sameAddress(udp));
	CHECK(!udp.sameAddress(otherChannel));
	CHECK(!udp.sameAddress(otherPort));
	UdpProbe otherIp(1);
	REQUIRE(otherIp.setAddress("127.0.0.2"));
	otherIp.setPort(3399);
	CHECK(!udp.sameAddress(otherIp));
	CHECK(!otherIp.sameAddress(udp));

	// IP 0.0.0.0 is valid: the small addresses of fake channels survive the round trip.
	for (const uint64_t small : {static_cast<uint64_t>(1), static_cast<uint64_t>(0x1111)}) {
		std::string smallIp;
		uint16_t smallPort = 0;
		REQUIRE(udpSplitAddress(small, smallIp, smallPort));
		CHECK(smallIp == "0.0.0.0");
		UdpProbe fake(1);
		REQUIRE(fake.setAddress(smallIp));
		fake.setPort(smallPort);
		CHECK(fake.sendAddress() == small);
		CHECK(fake.sendable());
		CHECK(fake.sameAddress(fake));
	}

	// Port 0 cannot be sent to: not sendable, matches nothing, but the IP stays for the logs.
	UdpProbe noPort(1);
	REQUIRE(noPort.setAddress("127.0.0.1"));
	noPort.setPort(0);
	CHECK(noPort.sendAddress() == 0);
	CHECK(!noPort.sendable());
	CHECK(!noPort.sameAddress(noPort));
	CHECK(noPort.address() == "127.0.0.1");
	CHECK(noPort.info().find("127.0.0.1") != std::string::npos);

	// withPeerId: a copy that carries the id and keeps the address; the original is unchanged.
	const PeerPtr udpCopy = udp.withPeerId(42);
	REQUIRE(udpCopy != nullptr);
	CHECK(udpCopy->peerId() == 42);
	CHECK(udp.peerId() == 0);
	REQUIRE(udpCopy->type() == PeerType::Udp);
	const UdpPeer& copied = static_cast<const UdpPeer&>(*udpCopy);
	CHECK(copied.address() == "127.0.0.1");
	CHECK(copied.port() == 3399);
	CHECK(udpCopy->sendable());
	CHECK(udpCopy->sameAddress(udp));                    // peer_id is not compared
	CHECK(udp.sameAddress(*udpCopy->withPeerId(43)));

	// FifoPeer: only an address issued by transport is accepted.
	FifoProbe noFifo(2);
	CHECK(noFifo.type() == PeerType::Fifo);
	CHECK(noFifo.channel() == 2);
	CHECK(!noFifo.setAddress(0));
	CHECK(!noFifo.setAddress(UINT64_MAX));               // never issued
	CHECK(noFifo.path().empty());
	CHECK(noFifo.sendAddress() == 0);
	CHECK(!noFifo.sendable());
	CHECK(!noFifo.sameAddress(noFifo));
	CHECK(!noFifo.sameAddress(FifoProbe(2)));

	const std::string path = testScratchDir() + "peer_k1";
	const uint64_t fifoAddr = fifoAddress(path);
	REQUIRE(fifoAddr != 0);
	FifoProbe fifo(2);
	REQUIRE(fifo.setAddress(fifoAddr));
	CHECK(fifo.path() == path);
	CHECK(fifo.sendAddress() == fifoAddr);
	CHECK(fifo.sendable());
	CHECK(fifo.info() == "fifo " + path + " channel 2");
	CHECK(!fifo.setAddress(0));
	CHECK(!fifo.setAddress(UINT64_MAX));
	CHECK(fifo.path() == path);
	CHECK(fifo.sendAddress() == fifoAddr);

	FifoProbe fifoSame(2), fifoOtherChannel(3), fifoOtherPath(2);
	REQUIRE(fifoSame.setAddress(fifoAddr));
	REQUIRE(fifoOtherChannel.setAddress(fifoAddr));
	REQUIRE(fifoOtherPath.setAddress(fifoAddress(path + "_b")));
	CHECK(fifo.sameAddress(fifoSame));
	CHECK(!fifo.sameAddress(fifoOtherChannel));
	CHECK(!fifo.sameAddress(fifoOtherPath));
	CHECK(!fifo.sameAddress(noFifo));
	CHECK(!noFifo.sameAddress(fifo));

	const PeerPtr fifoCopy = fifo.withPeerId(7);
	REQUIRE(fifoCopy != nullptr);
	CHECK(fifoCopy->peerId() == 7);
	CHECK(fifo.peerId() == 0);
	REQUIRE(fifoCopy->type() == PeerType::Fifo);
	CHECK(static_cast<const FifoPeer&>(*fifoCopy).path() == path);
	CHECK(fifoCopy->sameAddress(fifo));

	// Different types never match, even with the same channel and the same address number.
	const uint64_t n = fifoAddr;
	std::string nIp;
	uint16_t nPort = 0;
	REQUIRE(udpSplitAddress(n, nIp, nPort));
	UdpProbe sameNumber(2);
	REQUIRE(sameNumber.setAddress(nIp));
	sameNumber.setPort(nPort);
	REQUIRE(sameNumber.sendAddress() == fifo.sendAddress());
	CHECK(!sameNumber.sameAddress(fifo));
	CHECK(!fifo.sameAddress(sameNumber));

	// info() of a FIFO peer has no control or non-ASCII bytes, whatever the path contains.
	FifoProbe dirty(2);
	REQUIRE(dirty.setAddress(fifoAddress(testScratchDir() + "a\nb\x01" "c\x7f" "d\x80" "e\xff" "f")));
	CHECK(!hasControlChar(dirty.info()));
	CHECK(dirty.info() == "fifo " + testScratchDir() + "a?b?c?d?e?f channel 2");
}
