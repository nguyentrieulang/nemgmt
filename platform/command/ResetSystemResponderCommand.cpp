#include "ResetSystemResponderCommand.h"

namespace CCCommand {
	ResetSystemResponderCommand::ResetSystemResponderCommand() : DeviceResponderBase(kRequestId, kReadCommand) {}
}
