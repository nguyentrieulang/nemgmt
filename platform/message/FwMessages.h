#ifndef FW_MESSAGES_H_CCPLATFORM
#define FW_MESSAGES_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <vector>

#include "FwMsgIds.h"
#include "IMessage.h"

// The eleven messages of the firmware update protocol, version 2. Every number is big-endian.
// Only sizes are checked here: what the values mean is up to the layers above.
namespace CCMessage {
	// Common part of every firmware message: header checks, then the VALUE hooks.
	class FwMessage : public IIPBaseMessage {
		public:
			// Returns 14 + Length, or -1 (every field at its default). Does not log.
			int decode(uint8_t buf[], uint16_t len) final;
			// Returns 14 + Length, or -1 (nothing written) if len is too small or the VALUE is
			// larger than any firmware message may be. Does not set Length or SEQ (the router does).
			int encode(uint8_t buf[], uint16_t len) const final;
		protected:
			explicit FwMessage(uint16_t msgId) : mId(msgId) { setMsgID(msgId); }
			virtual void   clearValue() = 0;
			virtual bool   decodeValue(const uint8_t* v, size_t n) = 0;   // false: wrong size
			virtual size_t valueSize() const = 0;
			virtual void   encodeValue(uint8_t* v) const = 0;             // writes valueSize() bytes
		private:
			const uint16_t mId;
	};

	// VALUE: session u64.
	class FwSessionRequest : public FwMessage {
		public:
			uint64_t session() const { return mSession; }
			void setSession(uint64_t s) { mSession = s; }
		protected:
			explicit FwSessionRequest(uint16_t msgId) : FwMessage(msgId) {}
			void   clearValue() override { mSession = 0; }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 8; }
			void   encodeValue(uint8_t* v) const override;
		private:
			uint64_t mSession = 0;
	};

	// VALUE: status u8. Busy until set or decoded, so that it never looks like a success.
	class FwResultReply : public FwMessage {
		public:
			FwResult status() const { return mStatus; }
			void setStatus(FwResult st) { mStatus = st; }
		protected:
			explicit FwResultReply(uint16_t msgId) : FwMessage(msgId) {}
			void   clearValue() override { mStatus = FwResult::Busy; }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 1; }
			void   encodeValue(uint8_t* v) const override;
		private:
			FwResult mStatus = FwResult::Busy;
	};

	// VALUE: version u32, length u32, crc u32 (CRC-32 of the whole image).
	class FwUpdateRequest : public FwMessage {
		public:
			FwUpdateRequest() : FwMessage(MSG_FW_UPDATE_ID) {}
			uint32_t version() const { return mVersion; }
			uint32_t length() const { return mLength; }
			uint32_t crc() const { return mCrc; }
			void set(uint32_t version, uint32_t length, uint32_t crc) {
				mVersion = version; mLength = length; mCrc = crc;
			}
		protected:
			void   clearValue() override { set(0, 0, 0); }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 12; }
			void   encodeValue(uint8_t* v) const override;
		private:
			uint32_t mVersion = 0;
			uint32_t mLength = 0;
			uint32_t mCrc = 0;
	};

	// VALUE: status u8, session u64.
	class FwUpdateReply : public FwMessage {
		public:
			FwUpdateReply() : FwMessage(MSG_FW_UPDATE_REPLY_ID) {}
			FwResult status() const { return mStatus; }
			uint64_t session() const { return mSession; }
			void set(FwResult status, uint64_t session = 0) { mStatus = status; mSession = session; }
		protected:
			void   clearValue() override { set(FwResult::Busy, 0); }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 9; }
			void   encodeValue(uint8_t* v) const override;
		private:
			FwResult mStatus = FwResult::Busy;
			uint64_t mSession = 0;
	};

	// VALUE: session u64, block u32 (0 ends the image), dataLength u16, data.
	class FwDataRequest : public FwMessage {
		public:
			FwDataRequest() : FwMessage(MSG_FW_DATA_ID) {}
			uint64_t session() const { return mSession; }
			uint32_t block() const { return mBlock; }
			// The dataLength field as sent. It is not checked against data().size().
			uint16_t declaredLength() const { return mDeclaredLength; }
			// The bytes that really arrived.
			const std::vector<uint8_t>& data() const { return mData; }
			// Copies len bytes (nullptr counts as 0). More than kFwMaxBlockData makes encode fail.
			void set(uint64_t session, uint32_t block, const uint8_t* data, size_t len);
		protected:
			void   clearValue() override;
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return kFwDataFixedSize + mData.size(); }
			void   encodeValue(uint8_t* v) const override;
		private:
			uint64_t mSession = 0;
			uint32_t mBlock = 0;
			uint16_t mDeclaredLength = 0;
			std::vector<uint8_t> mData;
	};

	// VALUE: status u8, block u32.
	class FwDataReply : public FwMessage {
		public:
			FwDataReply() : FwMessage(MSG_FW_DATA_REPLY_ID) {}
			FwResult status() const { return mStatus; }
			uint32_t block() const { return mBlock; }
			void set(FwResult status, uint32_t block) { mStatus = status; mBlock = block; }
		protected:
			void   clearValue() override { set(FwResult::Busy, 0); }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 5; }
			void   encodeValue(uint8_t* v) const override;
		private:
			FwResult mStatus = FwResult::Busy;
			uint32_t mBlock = 0;
	};

	class FwUpdateApply : public FwSessionRequest {
		public:
			FwUpdateApply() : FwSessionRequest(MSG_FW_APPLY_ID) {}
	};

	class FwUpdateApplyReply : public FwResultReply {
		public:
			FwUpdateApplyReply() : FwResultReply(MSG_FW_APPLY_REPLY_ID) {}
	};

	class FwUpdateStatus : public FwSessionRequest {
		public:
			FwUpdateStatus() : FwSessionRequest(MSG_FW_STATUS_ID) {}
	};

	class FwUpdateStatusReply : public FwResultReply {
		public:
			FwUpdateStatusReply() : FwResultReply(MSG_FW_STATUS_REPLY_ID) {}
	};

	class FwUpdateAbort : public FwSessionRequest {
		public:
			FwUpdateAbort() : FwSessionRequest(MSG_FW_ABORT_ID) {}
	};

	class FwUpdateAbortReply : public FwResultReply {
		public:
			FwUpdateAbortReply() : FwResultReply(MSG_FW_ABORT_REPLY_ID) {}
	};

	// VALUE: status u8, version u32 (of the image asked to be applied). No reply.
	class FwUpdateApplyNotify : public FwMessage {
		public:
			FwUpdateApplyNotify() : FwMessage(MSG_FW_APPLY_NOTIFY_ID) {}
			FwResult status() const { return mStatus; }
			uint32_t version() const { return mVersion; }
			void set(FwResult status, uint32_t version) { mStatus = status; mVersion = version; }
		protected:
			void   clearValue() override { set(FwResult::Busy, 0); }
			bool   decodeValue(const uint8_t* v, size_t n) override;
			size_t valueSize() const override { return 5; }
			void   encodeValue(uint8_t* v) const override;
		private:
			FwResult mStatus = FwResult::Busy;
			uint32_t mVersion = 0;
	};
}
#endif
