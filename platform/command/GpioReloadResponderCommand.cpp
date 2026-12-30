#include "GpioReloadResponderCommand.h"

namespace CCCommand {
	GpioReloadResponderCommand::GpioReloadResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
}
