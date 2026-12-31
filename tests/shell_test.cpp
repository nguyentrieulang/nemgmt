// platform/shell: cases 1-9 of docs/LLD-shell-cmdline.md section 6.
#include "testlib.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "shell/nemgmt_shell.h"
#include "stdout_capture.h"

namespace {
	// What the fake reader hands out, then END. The int is the code read_line returns.
	struct Input {
		std::vector<std::pair<int, std::string>> lines;
		size_t next = 0;
		int invalid = 0;                 // calls of invalid_input
		std::vector<uint32_t> tids;      // calls of the handlers
		void* userData = nullptr;

		void line(const char* text) { lines.push_back({NEMGMT_SHELL_LINE, text}); }
	};

	int fakeRead(char* buf, size_t size, void* user_data) {
		Input& in = *static_cast<Input*>(user_data);
		if (in.next >= in.lines.size()) return NEMGMT_SHELL_END;
		const std::pair<int, std::string>& l = in.lines[in.next++];
		if (l.first == NEMGMT_SHELL_LINE) snprintf(buf, size, "%s", l.second.c_str());
		return l.first;
	}

	void fakeInvalid(void* user_data) { ++static_cast<Input*>(user_data)->invalid; }

	// The shell uses the fake reader as long as this object lives.
	struct Config {
		explicit Config(Input& in, void (*invalid)(void*) = fakeInvalid) {
			const nemgmt_shell_config_t cfg = {fakeRead, invalid, &in};
			nemgmt_shell_set_config(&cfg);
		}
		~Config() { nemgmt_shell_set_config(NULL); }
	};

	nemgmt_prompt_t* stay(uint32_t tid, void* user_data) {
		Input& in = *static_cast<Input*>(user_data);
		in.tids.push_back(tid);
		in.userData = user_data;
		return NULL;
	}

	nemgmt_prompt_t* dumpMain(const char* start_space);
	nemgmt_prompt_t* dumpSub(const char* start_space);
	nemgmt_prompt_t gMain = {"Main", "Input: ", dumpMain, NULL};
	nemgmt_prompt_t gSub = {"Sub", "Input: ", dumpSub, NULL};

	nemgmt_prompt_t* openSub(uint32_t, void*) { return &gSub; }
	nemgmt_prompt_t* openMain(uint32_t, void*) { return &gMain; }

	const nemgmt_shell_t kMain[] = {{1, "Sub", openSub}, {2, "Quit", NULL}, {0, NULL, NULL}};
	const nemgmt_shell_t kSub[] = {{1, "Self", openSub}, {2, "Top", openMain}, {3, "Back ...", NULL}, {0, NULL, NULL}};
	const nemgmt_shell_t kCommands[] = {{1, "First", stay}, {2, "Second", stay}, {3, "Back ...", NULL}, {0, NULL, NULL}};

	template <size_t N>
	nemgmt_prompt_t* dump(const char* start_space, nemgmt_prompt_t& prompt, const nemgmt_shell_t (&table)[N]) {
		nemgmt_shell_dump(start_space, prompt.title, prompt.gtm, table, static_cast<int>(N));
		return nemgmt_shell_prompt(&prompt, table, static_cast<int>(N));
	}
	nemgmt_prompt_t* dumpMain(const char* start_space) { return dump(start_space, gMain, kMain); }
	nemgmt_prompt_t* dumpSub(const char* start_space) { return dump(start_space, gSub, kSub); }

	// One choice in the table of commands, gMain being its prompt. The output goes to text.
	nemgmt_prompt_t* choose(std::string& text) {
		gMain.parent = NULL;
		StdoutCapture out;
		nemgmt_prompt_t* next = nemgmt_shell_prompt(&gMain, kCommands, 4);
		text = out.stop();
		return next;
	}

	// The default reader on the given bytes: what the calls of nemgmt_shell_prompt do.
	struct StdinFrom {
		int saved = -1;
		FILE* file = tmpfile();
		explicit StdinFrom(const std::string& data) {
			if (file == NULL || fwrite(data.data(), 1, data.size(), file) != data.size() || fflush(file) != 0) return;
			rewind(file);
			saved = dup(0);
			if (saved >= 0 && dup2(fileno(file), 0) < 0) restore();
			clearerr(stdin);
		}
		void restore() {
			if (saved < 0) return;
			while (getchar() != EOF) {}      // nothing of this file stays in the buffer of stdin
			dup2(saved, 0);
			close(saved);
			saved = -1;
			clearerr(stdin);
		}
		~StdinFrom() {
			restore();
			if (file != NULL) fclose(file);
		}
	};
}

TEST(shell_dump_format) {
	const nemgmt_shell_t table[] = {{1, "Set", stay}, {2, "Back ...", NULL}, {0, NULL, NULL}};
	StdoutCapture out;
	nemgmt_shell_dump("   ", "GPIO", "Input: ", table, 3);
	const std::string text = out.stop();
	CHECK(text == "\n********************GPIO********************\n   01. Set\n   02. Back ...\n\nInput: ");
}

TEST(shell_handler_gets_tid_and_user_data) {
	Input in;
	in.line("2");
	Config config(in);
	std::string text;
	CHECK(choose(text) == &gMain);
	REQUIRE(in.tids.size() == 1);
	CHECK(in.tids[0] == 1);
	CHECK(in.userData == &in);
	CHECK(text.empty());
}

TEST(shell_sub_menu_back_quit) {
	Input in;
	in.line("1");                    // main: Sub
	in.line("3");                    // sub: Back
	in.line("2");                    // main: Quit
	Config config(in);
	gMain.parent = NULL;
	gSub.parent = NULL;
	StdoutCapture out;
	nemgmt_prompt_t* first = nemgmt_prompt_dump("", &gMain);
	nemgmt_prompt_t* parent = gSub.parent;
	nemgmt_prompt_t* second = nemgmt_prompt_dump("", first);
	nemgmt_prompt_t* third = nemgmt_prompt_dump("", second);
	out.stop();
	CHECK(first == &gSub);
	CHECK(parent == &gMain);
	CHECK(second == &gMain);
	CHECK(third == NULL);
	CHECK(in.next == 3);
	CHECK(nemgmt_prompt_dump("", NULL) == NULL);
	nemgmt_prompt_t noDump = {"None", "Input: ", NULL, NULL};
	CHECK(nemgmt_prompt_dump("", &noDump) == NULL);
	// Back with no prompt at all (the header asks for one): ends, no crash.
	in.line("3");
	StdoutCapture again;
	nemgmt_prompt_t* noParent = nemgmt_shell_prompt(NULL, kSub, 4);
	again.stop();
	CHECK(noParent == NULL);
	CHECK(in.next == 4);
}

TEST(shell_invalid_choice) {
	// 4: the row that ends the table.
	const char* const bad[] = {"0", "-1", "abc", "2abc", "", "99999999999999999999", "4294967297", "5", "4", "1 2"};
	for (const char* value : bad) {
		Input in;
		in.line(value);
		Config config(in);
		std::string text;
		nemgmt_prompt_t* next = choose(text);
		const bool ok = next == &gMain && text == "ERROR: Invalid input data\n" && in.invalid == 1 && in.tids.empty();
		if (!ok) printf("  value '%s'\n", value);
		CHECK(ok);
	}
}

TEST(shell_number_forms) {
	const char* const good[] = {"1", "01", " 1 ", "\t1\r"};
	for (const char* value : good) {
		Input in;
		in.line(value);
		Config config(in);
		std::string text;
		CHECK(choose(text) == &gMain);
		CHECK(in.tids.size() == 1 && in.tids[0] == 0);
		CHECK(in.invalid == 0);
	}
}

TEST(shell_end_of_input) {
	Input in;                        // no line at all
	Config config(in);
	std::string text;
	CHECK(choose(text) == NULL);
	CHECK(text.empty());
	CHECK(in.invalid == 0);
	CHECK(in.tids.empty());

	Input broken;                    // a reader that returns a code of its own
	broken.lines.push_back({-1, ""});
	Config second(broken);
	CHECK(choose(text) == NULL);
	CHECK(text.empty());
	CHECK(broken.invalid == 0);
	CHECK(broken.tids.empty());
}

TEST(shell_unusable_line) {
	Input in;
	in.lines.push_back({NEMGMT_SHELL_INVALID, ""});
	in.lines.push_back({NEMGMT_SHELL_INVALID, ""});
	std::string text;
	{
		Config config(in);
		CHECK(choose(text) == &gMain);
		CHECK(text == "ERROR: Invalid input data\n");
		CHECK(in.invalid == 1);
	}
	Config config(in, NULL);         // no invalid_input
	CHECK(choose(text) == &gMain);
	CHECK(text == "ERROR: Invalid input data\n");
	CHECK(in.invalid == 1);
	CHECK(in.tids.empty());
}

TEST(shell_returning_open_menu_keeps_parent) {
	Input in;
	in.line("1");                    // main: Sub
	in.line("1");                    // sub: itself
	in.line("2");                    // sub: the menu above
	in.line("1");                    // main: Sub
	in.line("3");                    // sub: Back
	in.line("2");                    // main: Quit
	Config config(in);
	gMain.parent = NULL;
	gSub.parent = NULL;
	StdoutCapture out;
	nemgmt_prompt_t* prompt = nemgmt_prompt_dump("", &gMain);
	nemgmt_prompt_t* self = nemgmt_prompt_dump("", prompt);
	nemgmt_prompt_t* subParent = gSub.parent;
	nemgmt_prompt_t* top = nemgmt_prompt_dump("", self);
	nemgmt_prompt_t* mainParent = gMain.parent;
	prompt = nemgmt_prompt_dump("", top);
	prompt = nemgmt_prompt_dump("", prompt);
	nemgmt_prompt_t* last = nemgmt_prompt_dump("", prompt);
	out.stop();
	CHECK(self == &gSub);
	CHECK(subParent == &gMain);
	CHECK(top == &gMain);
	CHECK(mainParent == NULL);
	CHECK(prompt == &gMain);
	CHECK(last == NULL);
	CHECK(in.next == 6);
}

TEST(shell_default_reader) {
	std::string data = "2\n1\r\n";
	data += std::string(5000, '1') + "\n1\n";
	// NEMGMT_SHELL_MAX_LINE counts the final NUL: 1023 characters are used, 1024 are refused, not cut.
	const std::string longest = "1" + std::string(NEMGMT_SHELL_MAX_LINE - 2, ' ');
	data += longest + "\n" + longest + " \n";
	data += std::string("1\0x\n", 4) + "2\r\n1";      // the last line has no end
	nemgmt_shell_set_config(NULL);
	StdinFrom input(data);
	REQUIRE(input.saved >= 0);
	// user_data of the default config is null: handlers that need none.
	static std::vector<uint32_t> tids;
	tids.clear();
	const nemgmt_shell_t table[] = {
		{1, "a", [](uint32_t tid, void*) -> nemgmt_prompt_t* { tids.push_back(tid); return NULL; }},
		{2, "b", [](uint32_t tid, void*) -> nemgmt_prompt_t* { tids.push_back(tid); return NULL; }},
		{0, NULL, NULL}};
	gMain.parent = NULL;
	StdoutCapture out;
	nemgmt_prompt_t* results[10];
	for (nemgmt_prompt_t*& r : results) r = nemgmt_shell_prompt(&gMain, table, 3);
	const std::string text = out.stop();
	input.restore();
	for (int i = 0; i < 8; ++i) CHECK(results[i] == &gMain);
	CHECK(results[8] == NULL);
	CHECK(results[9] == NULL);
	CHECK((tids == std::vector<uint32_t>{1, 0, 0, 0, 1}));
	// The two long lines and the one with a NUL byte, one error each; the next line is whole.
	CHECK(text == "ERROR: Invalid input data\nERROR: Invalid input data\nERROR: Invalid input data\n");
}

// A row with msg_id 0 is a hole wherever it is: not shown, not chosen, the others keep their number.
TEST(shell_hole_row_keeps_numbers) {
	const nemgmt_shell_t table[] = {{1, "First", stay}, {0, "Hidden", stay}, {3, "Third", stay}};
	Input in;
	in.line("2");
	in.line("3");
	Config config(in);
	gMain.parent = NULL;
	StdoutCapture out;
	nemgmt_shell_dump("", "T", "", table, 3);
	nemgmt_prompt_t* hole = nemgmt_shell_prompt(&gMain, table, 3);
	nemgmt_prompt_t* third = nemgmt_shell_prompt(&gMain, table, 3);
	const std::string text = out.stop();
	CHECK(hole == &gMain);
	CHECK(third == &gMain);
	CHECK(text == "\n********************T********************\n01. First\n03. Third\n\nERROR: Invalid input data\n");
	CHECK(in.invalid == 1);
	CHECK((in.tids == std::vector<uint32_t>{2}));
}

// More than 10 shown rows: two columns, filled column by column. A hole keeps its number.
TEST(shell_two_columns) {
	const nemgmt_shell_t table[] = {{1, "a", stay}, {2, "bb", stay}, {3, "cccccc", stay}, {4, "d", stay},
		{5, "e", stay}, {0, "Hidden", stay}, {7, "g", stay}, {8, "h", stay}, {9, "i", stay}, {10, "j", stay},
		{11, "k", stay}, {12, "Quit", NULL}, {0, NULL, NULL}};
	StdoutCapture out;
	nemgmt_shell_dump(" ", "T", "> ", table, 13);                  // 11 shown rows
	const std::string two = out.stop();
	CHECK(two == "\n********************T********************\n"
		" 01. a         08. h\n"
		" 02. bb        09. i\n"
		" 03. cccccc    10. j\n"
		" 04. d         11. k\n"
		" 05. e         12. Quit\n"
		" 07. g\n"
		"\n> ");

	StdoutCapture again;
	nemgmt_shell_dump("", "T", "> ", table, 11);                   // 10 shown rows: one column
	const std::string one = again.stop();
	CHECK(one == "\n********************T********************\n"
		"01. a\n02. bb\n03. cccccc\n04. d\n05. e\n07. g\n08. h\n09. i\n10. j\n11. k\n"
		"\n> ");
}
