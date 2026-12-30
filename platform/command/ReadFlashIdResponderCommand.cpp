#include "ReadFlashIdResponderCommand.h"

namespace CCCommand {
	ReadFlashIdResponderCommand::ReadFlashIdResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
}
