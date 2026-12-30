#ifndef IMESSAGE_H_CCPLATFORM
#define IMESSAGE_H_CCPLATFORM
#include <stdint.h>
#include <arpa/inet.h>
#include <stddef.h>   // offsetof
#include <string.h>   // memcpy

#define MSG_BASE_MSK		0x0FFF
#define MSG_BASE_REQ_MSK  	0x1000
#define MSG_BASE_REPLY_MSK 	0x2000
#define MSG_BASE_NOTIFY_MSK	0x3000

// Message ids. Every id of the platform is defined here, from the masks above:
// request MSG_<NAME>_ID, reply MSG_<NAME>_REPLY_ID, notify MSG_<NAME>_NOTIFY_ID.
// A new id also needs a line in MsgNames.h (its name in logs).
// Heartbeat
#define MSG_HEARTBEAT_ID        (MSG_BASE_REQ_MSK   | 0x0001)   // 0x1001
#define MSG_HEARTBEAT_REPLY_ID  (MSG_BASE_REPLY_MSK | 0x0001)   // 0x2001

// Sample
#define MSG_SAMPLE_ID       (MSG_BASE_REQ_MSK   | 0x0002)   // 0x1002
#define MSG_SAMPLE_REPLY_ID (MSG_BASE_REPLY_MSK | 0x0002)   // 0x2002

// Device commands: request = 0x1100 + UART tag, reply = 0x2100 + UART tag (QD-032).
// Tags 0x08 (REPORT) and 0x10 (xADC_READ) are reserved: no macro.
#define MSG_DEV_GROUP 0x0100
#define MSG_SET_GPIO_ID                  (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x01)   // 0x1101
#define MSG_SET_GPIO_REPLY_ID            (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x01)   // 0x2101
#define MSG_SAVE_GPIO_ID                 (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x02)   // 0x1102
#define MSG_SAVE_GPIO_REPLY_ID           (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x02)   // 0x2102
#define MSG_READ_GPIO_ID                 (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x03)   // 0x1103
#define MSG_READ_GPIO_REPLY_ID           (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x03)   // 0x2103
#define MSG_CLEAR_GPIO_ID                (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x04)   // 0x1104
#define MSG_CLEAR_GPIO_REPLY_ID          (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x04)   // 0x2104
#define MSG_GPIO_RELOAD_ID               (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x05)   // 0x1105
#define MSG_GPIO_RELOAD_REPLY_ID         (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x05)   // 0x2105
#define MSG_MANUAL_TEST_GPIO_ID          (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x06)   // 0x1106
#define MSG_MANUAL_TEST_GPIO_REPLY_ID    (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x06)   // 0x2106
#define MSG_MANUAL_GPIO_MASK_ID          (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x07)   // 0x1107
#define MSG_MANUAL_GPIO_MASK_REPLY_ID    (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x07)   // 0x2107
#define MSG_RESET_SYSTEM_ID              (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x09)   // 0x1109
#define MSG_RESET_SYSTEM_REPLY_ID        (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x09)   // 0x2109
#define MSG_SET_GPIO_CMD_ID              (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0A)   // 0x110A
#define MSG_SET_GPIO_CMD_REPLY_ID        (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0A)   // 0x210A
#define MSG_READ_FLASH_ID             (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0B)   // 0x110B
#define MSG_READ_FLASH_REPLY_ID       (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0B)   // 0x210B
#define MSG_READ_RDAC_ID                 (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0C)   // 0x110C
#define MSG_READ_RDAC_REPLY_ID           (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0C)   // 0x210C
#define MSG_READ_MAX2871_ID              (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0D)   // 0x110D
#define MSG_READ_MAX2871_REPLY_ID        (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0D)   // 0x210D
#define MSG_DAC_SET_FREQ_ID              (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0E)   // 0x110E
#define MSG_DAC_SET_FREQ_REPLY_ID        (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0E)   // 0x210E
#define MSG_DAC61416_SET_ID              (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x0F)   // 0x110F
#define MSG_DAC61416_SET_REPLY_ID        (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x0F)   // 0x210F
#define MSG_ADL4355_SET_ID               (MSG_BASE_REQ_MSK   | MSG_DEV_GROUP | 0x11)   // 0x1111
#define MSG_ADL4355_SET_REPLY_ID         (MSG_BASE_REPLY_MSK | MSG_DEV_GROUP | 0x11)   // 0x2111

// Firmware update, version 2
#define MSG_FW_UPDATE_ID             (MSG_BASE_REQ_MSK    | 0x0201)   // 0x1201
#define MSG_FW_UPDATE_REPLY_ID       (MSG_BASE_REPLY_MSK  | 0x0201)   // 0x2201
#define MSG_FW_DATA_ID               (MSG_BASE_REQ_MSK    | 0x0202)   // 0x1202
#define MSG_FW_DATA_REPLY_ID         (MSG_BASE_REPLY_MSK  | 0x0202)   // 0x2202
// 0x1203 (file end of version 1) is left unused: block 0 replaces it.
#define MSG_FW_APPLY_ID              (MSG_BASE_REQ_MSK    | 0x0204)   // 0x1204
#define MSG_FW_APPLY_REPLY_ID        (MSG_BASE_REPLY_MSK  | 0x0204)   // 0x2204
#define MSG_FW_STATUS_ID             (MSG_BASE_REQ_MSK    | 0x0205)   // 0x1205
#define MSG_FW_STATUS_REPLY_ID       (MSG_BASE_REPLY_MSK  | 0x0205)   // 0x2205
#define MSG_FW_ABORT_ID              (MSG_BASE_REQ_MSK    | 0x0206)   // 0x1206
#define MSG_FW_ABORT_REPLY_ID        (MSG_BASE_REPLY_MSK  | 0x0206)   // 0x2206
#define MSG_FW_APPLY_NOTIFY_ID       (MSG_BASE_NOTIFY_MSK | 0x0204)   // 0x3204

// Performance counters
#define MSG_PERF_GET_ID        (MSG_BASE_REQ_MSK   | 0x0301)   // 0x1301
#define MSG_PERF_GET_REPLY_ID  (MSG_BASE_REPLY_MSK | 0x0301)   // 0x2301

// Peer management
#define MSG_GET_DEVICE_INFO_ID        (MSG_BASE_REQ_MSK   | 0x0401)   // 0x1401
#define MSG_GET_DEVICE_INFO_REPLY_ID  (MSG_BASE_REPLY_MSK | 0x0401)   // 0x2401

// 14-byte header, every field big-endian on the wire. Stored as raw bytes:
// decode copies them and does not convert; getters convert once.
typedef struct __attribute__((__packed__)) {
	uint16_t mMsgID;    // offset 0
	uint16_t mLen;      // offset 2: number of VALUE bytes that follow the header
	uint32_t mTidSeq;   // offset 4
	uint32_t mTidRnd;   // offset 8
	uint16_t mSeq;      // offset 12: fragment sequence (0 until fragmentation is introduced)
} MsgHdr_t;

namespace CCMessage {
	constexpr uint16_t kMsgHeaderSize = sizeof(MsgHdr_t);
	static_assert(kMsgHeaderSize == 14, "IP message header is 14 bytes");
	static_assert(offsetof(MsgHdr_t, mLen) == 2 && offsetof(MsgHdr_t, mSeq) == 12,
	              "IP message header layout changed");
	constexpr size_t kMsgLenOffset = offsetof(MsgHdr_t, mLen);
	constexpr size_t kMsgSeqOffset = offsetof(MsgHdr_t, mSeq);

	// Raw-buffer helpers for the router (it holds bytes, not a message object).
	// wireValueLength: Length field of buf; requires len >= kMsgHeaderSize.
	inline uint16_t wireValueLength(const uint8_t* buf) {
		uint16_t v;
		memcpy(&v, buf + kMsgLenOffset, sizeof(v));
		return ntohs(v);
	}
	// stampWireLengthAndSeq: writes Length = total - kMsgHeaderSize and SEQ = 0.
	// Requires buf holding an encoded message of total bytes, kMsgHeaderSize <= total <= 0xFFFF + kMsgHeaderSize.
	inline void stampWireLengthAndSeq(uint8_t* buf, int total) {
		uint16_t len = htons(static_cast<uint16_t>(total - kMsgHeaderSize));
		uint16_t seq = 0;
		memcpy(buf + kMsgLenOffset, &len, sizeof(len));
		memcpy(buf + kMsgSeqOffset, &seq, sizeof(seq));
	}

	enum class MsgKind { Unknown, Request, Reply, Notify };

	inline MsgKind msgKindOf(uint16_t id) {
		switch (id & 0xF000) {
			case MSG_BASE_REQ_MSK:    return MsgKind::Request;
			case MSG_BASE_REPLY_MSK:  return MsgKind::Reply;
			case MSG_BASE_NOTIFY_MSK: return MsgKind::Notify;
			default:                  return MsgKind::Unknown;
		}
	}
	inline bool IS_MSG_REQ(uint16_t id)   { return msgKindOf(id) == MsgKind::Request; }
	inline bool IS_MSG_REPLY(uint16_t id) { return msgKindOf(id) == MsgKind::Reply; }
	inline bool IS_MSG_NOTIF(uint16_t id) { return msgKindOf(id) == MsgKind::Notify; }


#define MSG_IPBASE_BASE_TYPE 0

	class IMessage {
		public:
			virtual ~IMessage() {} ;
			void setMsgType( int msgType ) { this->msgType = msgType ;} ;
			int  getMsgType () { return this->msgType;} ;
		protected:
			int msgType ;

	};
	class IIPBaseMessage: public IMessage  {
		public:
			IIPBaseMessage () ;
			virtual ~IIPBaseMessage() {} ;
			uint16_t getMsgID() const { return ntohs(mMsgHdr.mMsgID); }  ;
			void	setMsgID (uint16_t msgID ) { mMsgHdr.mMsgID= htons(msgID); };
			// Number of VALUE bytes (not counting the header). The router overwrites it on send.
			uint16_t getMsgLen() const { return ntohs(mMsgHdr.mLen); }  ;
			void	setMsgLen (uint16_t len ) { mMsgHdr.mLen= htons(len); };
			// Fragment sequence. The router sets it to 0 on send; unused until fragmentation exists.
			uint16_t getSeq() const { return ntohs(mMsgHdr.mSeq); }
			void	setSeq (uint16_t seq ) { mMsgHdr.mSeq= htons(seq); };
			// High 32 bits are the sequence, low 32 bits the random part.
			uint64_t getTID() const {
				return (static_cast<uint64_t>(ntohl(mMsgHdr.mTidSeq)) << 32) | ntohl(mMsgHdr.mTidRnd);
			}
			void 	setTID(uint64_t tid) {
				mMsgHdr.mTidSeq = htonl(static_cast<uint32_t>(tid >> 32));
				mMsgHdr.mTidRnd = htonl(static_cast<uint32_t>(tid));
			}
			virtual int decode (uint8_t buf[], uint16_t len ) ;  	//return:
										//	0 : success,
										//	-1: decode

			virtual int encode (uint8_t buf[], uint16_t len) const ;	//return:
										//	>=0 : len encode msg
										//	<0  : encode fail

		private:
			MsgHdr_t mMsgHdr{};   // zeroed: mLen, mSeq and the TID are 0 unless set
	};
}

#endif
