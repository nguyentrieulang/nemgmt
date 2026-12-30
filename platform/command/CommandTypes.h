#ifndef COMMANDTYPES_H_CCPLATFORM
#define COMMANDTYPES_H_CCPLATFORM
#include <stdint.h>

// Return values of ICommand callbacks. Any value other than CMD_STOP keeps the command alive.
#define CMD_CONTINUE 0x00
#define CMD_STOP     0x01

namespace CCCommand {
	using CmdId = uint64_t;                                   // 0 = invalid
	// Address of a command: the worker that owns it and its process-unique id.
	struct CommandRef { uint16_t worker = 0; CmdId id = 0; bool valid() const { return id != 0; } };
}

#endif
