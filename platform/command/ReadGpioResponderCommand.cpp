#include "ReadGpioResponderCommand.h"

namespace CCCommand {
	ReadGpioResponderCommand::ReadGpioResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
}
