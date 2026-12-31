#ifndef NEMGMT_MAIN_MENU_H_NEMGMT
#define NEMGMT_MAIN_MENU_H_NEMGMT
#include "nemgmt_shell.h"

#include "app.h"

// The one menu of the app: every command of the client API.
namespace Cmdline {
	nemgmt_prompt_t* nemgmt_main_menu_shell_get_global_prompt(void);

	// The handlers of the rows (nemgmt_req_fp). user_data: the App. They return NULL: stay in the menu.
	nemgmt_prompt_t* nemgmt_open_server_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_close_server_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_online_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_device_info_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_set_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_save_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_read_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_clear_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_reload_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_manual_test_gpio_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_manual_gpio_mask_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_set_gpio_cmd_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_read_flash_id_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_read_rdac_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_read_max2871_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_set_dac_freq_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_set_dac61416_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_set_adl4355_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_performance_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_firmware_request_handler(uint32_t tid, void* user_data);
	nemgmt_prompt_t* nemgmt_reset_device_request_handler(uint32_t tid, void* user_data);
}
#endif
