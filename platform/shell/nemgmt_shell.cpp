#include "nemgmt_shell.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
	nemgmt_shell_config_t gConfig = {NULL, NULL, NULL};

	// The default reader. getchar, not fgets: after a NUL byte fgets does not tell where the line ends.
	int readStdin(char* buf, size_t size) {
		size_t length = 0;
		bool usable = true;
		for (;;) {
			const int c = getchar();
			if (c == EOF) return NEMGMT_SHELL_END;   // an unfinished line is dropped
			if (c == '\n') break;
			if (c == '\0' || length + 1 >= size) usable = false;
			else buf[length++] = static_cast<char>(c);
		}
		if (!usable) return NEMGMT_SHELL_INVALID;
		if (length > 0 && buf[length - 1] == '\r') --length;
		buf[length] = '\0';
		return NEMGMT_SHELL_LINE;
	}

	int readLine(char* buf, size_t size) {
		if (gConfig.read_line != NULL) return gConfig.read_line(buf, size, gConfig.user_data);
		return readStdin(buf, size);
	}

	// The whole line must be one decimal number, spaces around it allowed. 0: not a position.
	int parsePosition(const char* text) {
		char* end = NULL;
		errno = 0;
		const long value = strtol(text, &end, 10);
		if (end == text || errno != 0 || value < 1 || value > INT_MAX) return 0;
		while (isspace(static_cast<unsigned char>(*end))) ++end;
		return *end == '\0' ? static_cast<int>(value) : 0;
	}

	// A menu with more rows than this is printed in two columns, to fit a terminal of 24 lines.
	const int kOneColumnRows = 10;
	const int kColumnGap = 4;

	// The first shown row at or after i; number_command when there is none.
	int shownFrom(const nemgmt_shell_t* shells, int number_command, int i) {
		while (i < number_command && shells[i].msg_id == 0) ++i;
		return i;
	}
}

void nemgmt_shell_set_config(const nemgmt_shell_config_t* config) {
	if (config != NULL) gConfig = *config;
	else gConfig = {NULL, NULL, NULL};
}

void nemgmt_shell_dump(const char* start_space, const char* title, const char* prompt_msg,
		const nemgmt_shell_t* shells, int number_command) {
	printf("\n********************%s********************\n", title);
	int shown = 0;
	for (int i = 0; i < number_command; ++i)
		if (shells[i].msg_id != 0) ++shown;
	// Rows of the left column: every shown row, or the first half of them.
	const int rows = shown > kOneColumnRows ? (shown + 1) / 2 : shown;

	// right: the first row after the left column. width: the longest text of the left column.
	int right = shownFrom(shells, number_command, 0);
	size_t width = 0;
	for (int k = 0; k < rows; ++k) {
		const size_t length = strlen(shells[right].description);
		if (length > width) width = length;
		right = shownFrom(shells, number_command, right + 1);
	}

	int left = shownFrom(shells, number_command, 0);
	for (int k = 0; k < rows; ++k) {
		printf("%s%02d. ", start_space, left + 1);
		if (right < number_command) {
			printf("%-*s%02d. %s\n", static_cast<int>(width) + kColumnGap, shells[left].description,
				right + 1, shells[right].description);
			right = shownFrom(shells, number_command, right + 1);
		} else {
			printf("%s\n", shells[left].description);
		}
		left = shownFrom(shells, number_command, left + 1);
	}
	printf("\n%s", prompt_msg);
	fflush(stdout);   // the prompt has no end of line
}

nemgmt_prompt_t* nemgmt_shell_prompt(nemgmt_prompt_t* parent, const nemgmt_shell_t* shells, int number_command) {
	char line[NEMGMT_SHELL_MAX_LINE];
	const int got = readLine(line, sizeof(line));
	if (got != NEMGMT_SHELL_LINE && got != NEMGMT_SHELL_INVALID) return NULL;
	const int position = got == NEMGMT_SHELL_LINE ? parsePosition(line) : 0;
	if (position < 1 || position > number_command || shells[position - 1].msg_id == 0) {
		printf("ERROR: Invalid input data\n");
		if (gConfig.invalid_input != NULL) gConfig.invalid_input(gConfig.user_data);
		return parent;
	}
	const nemgmt_shell_t& chosen = shells[position - 1];
	if (chosen.req == NULL) return parent != NULL ? parent->parent : NULL;
	nemgmt_prompt_t* next = chosen.req(static_cast<uint32_t>(position - 1), gConfig.user_data);
	if (next == NULL) return parent;
	// This menu or one above it: its parent stays, or Back would loop.
	for (const nemgmt_prompt_t* p = parent; p != NULL; p = p->parent)
		if (p == next) return next;
	next->parent = parent;
	return next;
}

nemgmt_prompt_t* nemgmt_prompt_dump(const char* start_space, nemgmt_prompt_t* prompt) {
	return prompt != NULL && prompt->shell_dump != NULL ? prompt->shell_dump(start_space) : NULL;
}
