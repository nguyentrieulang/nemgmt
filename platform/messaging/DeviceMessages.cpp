#include "DeviceMessages.h"
#include <type_traits>
#include "MessageRouter.h"
#include "../command/SetGpioResponderCommand.h"
#include "../command/SaveGpioResponderCommand.h"
#include "../command/ReadGpioResponderCommand.h"
#include "../command/ClearGpioResponderCommand.h"
#include "../command/GpioReloadResponderCommand.h"
#include "../command/ManualTestGpioResponderCommand.h"
#include "../command/ManualGpioMaskResponderCommand.h"
#include "../command/ResetSystemResponderCommand.h"
#include "../command/SetGpioCmdResponderCommand.h"
#include "../command/ReadFlashIdResponderCommand.h"
#include "../command/ReadRdacResponderCommand.h"
#include "../command/ReadMax2871ResponderCommand.h"
#include "../command/DacSetFreqResponderCommand.h"
#include "../command/Dac61416SetResponderCommand.h"
#include "../command/Adl4355SetResponderCommand.h"
#include "../message/DeviceMsgFactory.h"

namespace CCMessaging {
	namespace {
		// One server responder per device request id; T::kRequestId keeps id and class together.
		template <class T> void registerResponder() {
			static_assert(std::is_base_of<CCCommand::DeviceResponderBase, T>::value, "T must be a device responder");
			MessageRouter::registerCommand<T>(T::kRequestId);
		}
	}

	void registerDeviceMessages() {
		for (uint16_t id : CCMessage::kDeviceMsgIds) {
			MessageRouter::registerMessage(id, [id] { return CCMessage::makeDeviceMessage(id); });
		}
	}

	void registerDeviceResponders() {
		using namespace CCCommand;
		registerResponder<SetGpioResponderCommand>(); // 0x1101
		registerResponder<SaveGpioResponderCommand>(); // 0x1102
		registerResponder<ReadGpioResponderCommand>(); // 0x1103
		registerResponder<ClearGpioResponderCommand>(); // 0x1104
		registerResponder<GpioReloadResponderCommand>(); // 0x1105
		registerResponder<ManualTestGpioResponderCommand>(); // 0x1106
		registerResponder<ManualGpioMaskResponderCommand>(); // 0x1107
		registerResponder<ResetSystemResponderCommand>(); // 0x1109
		registerResponder<SetGpioCmdResponderCommand>(); // 0x110A
		registerResponder<ReadFlashIdResponderCommand>(); // 0x110B
		registerResponder<ReadRdacResponderCommand>(); // 0x110C
		registerResponder<ReadMax2871ResponderCommand>(); // 0x110D
		registerResponder<DacSetFreqResponderCommand>(); // 0x110E
		registerResponder<Dac61416SetResponderCommand>(); // 0x110F
		registerResponder<Adl4355SetResponderCommand>(); // 0x1111
	}
}
