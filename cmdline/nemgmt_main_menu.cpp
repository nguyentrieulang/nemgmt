#include "nemgmt_main_menu.h"

#define NEMGMT_MAIN_MENU_PROMPT_MSG "Input: "
#define NEMGMT_MAIN_MENU_TITLE_MSG  "Main menu"

namespace Cmdline {
	namespace {
		enum {
			NEMGMT_MAIN_MENU_OPEN_SERVER_ID = 1,
			NEMGMT_MAIN_MENU_CLOSE_SERVER_ID,
			NEMGMT_MAIN_MENU_ONLINE_ID,
			NEMGMT_MAIN_MENU_DEVICE_INFO_ID,
			NEMGMT_MAIN_MENU_GPIO_SET_ID,
			NEMGMT_MAIN_MENU_GPIO_SAVE_ID,
			NEMGMT_MAIN_MENU_GPIO_READ_ID,
			NEMGMT_MAIN_MENU_GPIO_CLEAR_ID,
			NEMGMT_MAIN_MENU_GPIO_RELOAD_ID,
			NEMGMT_MAIN_MENU_GPIO_MANUAL_TEST_ID,
			NEMGMT_MAIN_MENU_GPIO_MANUAL_MASK_ID,
			NEMGMT_MAIN_MENU_GPIO_SET_CMD_ID,
			NEMGMT_MAIN_MENU_READ_FLASH_ID_ID,
			NEMGMT_MAIN_MENU_READ_RDAC_ID,
			NEMGMT_MAIN_MENU_READ_MAX2871_ID,
			NEMGMT_MAIN_MENU_SET_DAC_FREQ_ID,
			NEMGMT_MAIN_MENU_SET_DAC61416_ID,
			NEMGMT_MAIN_MENU_SET_ADL4355_ID,
			NEMGMT_MAIN_MENU_PERFORMANCE_ID,
			NEMGMT_MAIN_MENU_FIRMWARE_UPDATE_ID,
			NEMGMT_MAIN_MENU_RESET_DEVICE_ID,
			NEMGMT_MAIN_MENU_QUIT_ID
		};

		const nemgmt_shell_t g_main_menu_shell_tbl[] = {
			{NEMGMT_MAIN_MENU_OPEN_SERVER_ID, "Open server", nemgmt_open_server_request_handler},
			{NEMGMT_MAIN_MENU_CLOSE_SERVER_ID, "Close server", nemgmt_close_server_request_handler},
			{NEMGMT_MAIN_MENU_ONLINE_ID, "Server online?", nemgmt_online_request_handler},
			{NEMGMT_MAIN_MENU_DEVICE_INFO_ID, "Device info", nemgmt_device_info_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_SET_ID, "GPIO set", nemgmt_set_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_SAVE_ID, "GPIO save", nemgmt_save_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_READ_ID, "GPIO read", nemgmt_read_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_CLEAR_ID, "GPIO clear", nemgmt_clear_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_RELOAD_ID, "GPIO reload", nemgmt_reload_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_MANUAL_TEST_ID, "GPIO manual test", nemgmt_manual_test_gpio_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_MANUAL_MASK_ID, "GPIO manual mask", nemgmt_manual_gpio_mask_request_handler},
			{NEMGMT_MAIN_MENU_GPIO_SET_CMD_ID, "GPIO set cmd", nemgmt_set_gpio_cmd_request_handler},
			{NEMGMT_MAIN_MENU_READ_FLASH_ID_ID, "Read flash id", nemgmt_read_flash_id_request_handler},
			{NEMGMT_MAIN_MENU_READ_RDAC_ID, "Read RDAC", nemgmt_read_rdac_request_handler},
			{NEMGMT_MAIN_MENU_READ_MAX2871_ID, "Read MAX2871", nemgmt_read_max2871_request_handler},
			{NEMGMT_MAIN_MENU_SET_DAC_FREQ_ID, "Set DAC freq", nemgmt_set_dac_freq_request_handler},
			{NEMGMT_MAIN_MENU_SET_DAC61416_ID, "Set DAC61416", nemgmt_set_dac61416_request_handler},
			{NEMGMT_MAIN_MENU_SET_ADL4355_ID, "Set ADL4355", nemgmt_set_adl4355_request_handler},
			{NEMGMT_MAIN_MENU_PERFORMANCE_ID, "Performance (CPU, RAM)", nemgmt_performance_request_handler},
			{NEMGMT_MAIN_MENU_FIRMWARE_UPDATE_ID, "Firmware update", nemgmt_firmware_request_handler},
			{NEMGMT_MAIN_MENU_RESET_DEVICE_ID, "Reset device", nemgmt_reset_device_request_handler},
			{NEMGMT_MAIN_MENU_QUIT_ID, "Quit", NULL},
			{0, NULL, NULL}  // Finish
		};

		nemgmt_prompt_t* nemgmt_main_menu_shell_global_dump(const char* start_space);

		nemgmt_prompt_t g_main_menu_prompt_global = {
			NEMGMT_MAIN_MENU_TITLE_MSG, NEMGMT_MAIN_MENU_PROMPT_MSG,
			nemgmt_main_menu_shell_global_dump, NULL
		};

		nemgmt_prompt_t* nemgmt_main_menu_shell_global_dump(const char* start_space) {
			const int number_command = sizeof(g_main_menu_shell_tbl) / sizeof(nemgmt_shell_t);
			nemgmt_shell_dump(start_space, g_main_menu_prompt_global.title, g_main_menu_prompt_global.gtm,
				g_main_menu_shell_tbl, number_command);
			return nemgmt_shell_prompt(&g_main_menu_prompt_global, g_main_menu_shell_tbl, number_command);
		}
	}

	nemgmt_prompt_t* nemgmt_main_menu_shell_get_global_prompt(void) {
		return &g_main_menu_prompt_global;
	}
}
