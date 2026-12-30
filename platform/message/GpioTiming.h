#ifndef GPIO_TIMING_H_CCPLATFORM
#define GPIO_TIMING_H_CCPLATFORM
#include <stdint.h>
#include "DeviceMsgCodec.h"

namespace CCMessage {
	// One GPIO timing as four separate whole-byte fields (QD-034). The server packs them into
	// the 32-bit hardware word; message classes never do (C13, C14).
	struct GpioTiming {
		static constexpr uint8_t  kMaxPolarity = 1;
		static constexpr uint16_t kMaxTime     = 0x7FFF;
		uint8_t  pOn  = 0;  uint16_t tOn  = 0;
		uint8_t  pOff = 0;  uint16_t tOff = 0;
		bool isValid() const { return pOn <= kMaxPolarity && pOff <= kMaxPolarity && tOn <= kMaxTime && tOff <= kMaxTime; }
		bool operator==(const GpioTiming& o) const { return pOn == o.pOn && tOn == o.tOn && pOff == o.pOff && tOff == o.tOff; }
	};
	constexpr uint16_t kGpioTimingWireSize = 6;   // pOn(1) tOn(2) pOff(1) tOff(2)
	// Whole-field read/write of the 6 timing bytes at p (getU16/putU16, no shifts). Shared by
	// SetGpioRequest and ReadGpioReply so the GPIO layout lives in one place.
	GpioTiming readGpioTiming(const uint8_t* p);
	void       writeGpioTiming(uint8_t* p, const GpioTiming& t);
}
#endif
