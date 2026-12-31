#ifndef NEMGMT_SHELL_H_NEMGMT
#define NEMGMT_SHELL_H_NEMGMT
#include <stddef.h>
#include <stdint.h>

// Text menus: a table of commands and a prompt for each menu. The app runs
//   while (prompt != NULL) prompt = nemgmt_prompt_dump("   ", prompt);
// Not thread safe: use it from one thread only.
// Prompts and tables must live as long as the loop runs: make them static.

typedef struct nemgmt_shell_t_  nemgmt_shell_t;
typedef struct nemgmt_prompt_t_ nemgmt_prompt_t;

// Handler of a row. tid: position of the row in its table, from 0. user_data: from the config.
// Returns the prompt of a sub menu, or NULL to stay in this menu.
typedef nemgmt_prompt_t* (*nemgmt_req_fp)(uint32_t tid, void* user_data);
// Shows one menu, runs one choice and returns the next prompt (NULL: end).
typedef nemgmt_prompt_t* (*nemgmt_shell_dump_fp)(const char* start_space);

struct nemgmt_shell_t_ {
	uint32_t      msg_id;          // 0: end of the table, not shown, cannot be chosen
	const char*   description;
	nemgmt_req_fp req;             // NULL: back to the parent menu, or quit in the first one
};

struct nemgmt_prompt_t_ {
	const char*          title;
	const char*          gtm;      // the text before the cursor, "Input: "
	nemgmt_shell_dump_fp shell_dump;
	nemgmt_prompt_t*     parent;   // set by the shell when the menu is entered
};

#define NEMGMT_SHELL_MAX_LINE 1024

enum {
	NEMGMT_SHELL_LINE = 0,         // buf holds a line, without its end of line
	NEMGMT_SHELL_INVALID,          // a line that cannot be used (too long, NUL byte)
	NEMGMT_SHELL_END               // no more input: the menu loop ends
};

typedef struct {
	// Reads one line into buf (size bytes with the final NUL). NULL: a plain reader of stdin.
	// Returns a NEMGMT_SHELL_* code; any other value is taken as NEMGMT_SHELL_END.
	int  (*read_line)(char* buf, size_t size, void* user_data);
	// Called after the error message of a bad choice. May be NULL.
	// The shell goes on to read the next line: an app whose input is a pipe, where the lines that
	// follow may belong to a command, must stop its loop here.
	void (*invalid_input)(void* user_data);
	void* user_data;               // given to the two functions above and to every handler
} nemgmt_shell_config_t;

// Copies *config. NULL: back to the defaults.
void nemgmt_shell_set_config(const nemgmt_shell_config_t* config);

// Prints the title, the rows of the table (numbered by position) and the prompt text.
// More than 10 shown rows are printed in two columns, filled column by column.
void nemgmt_shell_dump(const char* start_space, const char* title, const char* prompt_msg,
	const nemgmt_shell_t* shells, int number_command);
// Reads a choice and runs it. parent: the prompt of this table, not NULL.
nemgmt_prompt_t* nemgmt_shell_prompt(nemgmt_prompt_t* parent, const nemgmt_shell_t* shells, int number_command);
nemgmt_prompt_t* nemgmt_prompt_dump(const char* start_space, nemgmt_prompt_t* prompt);
#endif
