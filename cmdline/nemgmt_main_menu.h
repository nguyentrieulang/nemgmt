#ifndef MENU_H_NEMGMT
#define MENU_H_NEMGMT
#include <stddef.h>

#include "app.h"

namespace Cmdline {
	struct MenuItem {
		int key;
		const char* title;
		void (*action)(App& app);      // nullptr: opens sub
		const struct Menu* sub;
	};
	struct Menu {
		const char* title;
		const MenuItem* items;
		size_t count;
	};

	const Menu& mainMenu();
	// Prints the menu, reads a key; 0 = back (Quit in the main menu). Returns false when the app
	// must stop (quit, end of input, signal).
	bool runMenu(App& app, const Menu& menu);
}
#endif
