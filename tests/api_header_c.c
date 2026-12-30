/*
 * The public headers are C: this file is checked as C99 and as C++17 (make api-header-check).
 * The headers come first and are named one by one, so that each has to stand on its own
 * includes. Syntax only for now: there is no library behind the functions yet.
 */
#include "../include/nemgmt_version.h"
#include "../include/nemgmt_define.h"
#include "../include/nemgmt_api.h"
/* A second time: the include guards. */
#include "../include/nemgmt_api.h"
#include <string.h>

/*
 * Zero, then struct_size, as the header tells the caller to. memset, not "= {0}": g++ -Wextra
 * warns about "= {0}" (missing initializers), C does not.
 */
int apiHeaderUse(void) {
	nemgmt_config_t cfg;
	nemgmt_address_t addr;
	nemgmt_gpio_timing_t timing;
	nemgmt_peer_t peer = 0;
	int (*init)(const nemgmt_config_t*) = NEMGMT_API_init;

	memset(&cfg, 0, sizeof cfg);
	memset(&addr, 0, sizeof addr);
	memset(&timing, 0, sizeof timing);
	cfg.struct_size = sizeof cfg;
	addr.struct_size = sizeof addr;
	timing.struct_size = sizeof timing;
	return init != NULL && peer == 0 && NEMGMT_VERSION[0] != '\0';
}
