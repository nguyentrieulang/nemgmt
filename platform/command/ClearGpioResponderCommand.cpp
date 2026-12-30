#include "ClearGpioResponderCommand.h"

namespace CCCommand {
	ClearGpioResponderCommand::ClearGpioResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
}
