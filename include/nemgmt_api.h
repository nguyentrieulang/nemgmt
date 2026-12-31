#ifndef NEMGMT_API_H_NEMGMT
#define NEMGMT_API_H_NEMGMT

#include <stddef.h>
#include <stdint.h>
#include "nemgmt_define.h"
#include "nemgmt_version.h"

/*
 * C API of the nemgmt client. Link libnemgmt.a with g++ (or add -lstdc++) and
 * -lpthread.
 *
 * One instance per process. Do not use the C++ platform (WorkerManagement,
 * MessageRouter, ...) in the same process.
 *
 * Call NEMGMT_API_init and NEMGMT_API_deinit on the main thread. Call init
 * before you create threads that use the API. Every other function may be
 * called from any thread, including from inside a callback.
 *
 * COMMANDS AND CALLBACKS
 * - A command function returns NEMGMT_OK when the command was accepted. Then its
 *   callback runs exactly once. If the function returns an error, the callback
 *   never runs.
 * - Result callbacks run on a thread of the library, normally a worker. A
 *   firmware notify runs on the network receive thread. During
 *   NEMGMT_API_deinit a "cancelled" callback may, in rare cases, run on the
 *   thread that calls deinit.
 * - A callback may run before the command function returns, but never on the
 *   thread that is calling that function, so you may hold your own lock across
 *   a command call.
 * - A callback must be short and must not block: no sleep, no terminal or pipe
 *   output, no lock that is held for long. A blocked callback delays every other
 *   command and the heartbeat.
 * - Pointers passed to a callback are valid only inside that callback. Copy what
 *   you need.
 * - "user" is returned unchanged. Release it in the callback, or after
 *   NEMGMT_API_deinit returned NEMGMT_OK.
 * - Data pointers are NULL when result != NEMGMT_OK (the firmware report is the
 *   exception, it is always given).
 * - NEMGMT_ERR_TIMEOUT / CANCELLED / SEND / INTERNAL / BAD_REPLY do not mean the
 *   server did not execute the command.
 * - Replies are not authenticated. Treat the data as untrusted input.
 *
 * STRUCTS
 * Every struct except nemgmt_gpio_entry_t has struct_size. Zero a struct first,
 * then set struct_size, before passing it to the library (<string.h>):
 *     nemgmt_config_t cfg;
 *     memset(&cfg, 0, sizeof cfg);
 *     cfg.struct_size = sizeof cfg;
 * A wrong value is NEMGMT_ERR_ARG. The library sets struct_size in the structs
 * it gives to callbacks.
 * Compatibility: new fields are only added at the end of a struct, and a later
 * library accepts every struct_size that was released before.
 * nemgmt_gpio_entry_t never changes.
 */

#ifdef __cplusplus
extern "C" {
#endif

typedef uint32_t nemgmt_peer_t;   /* 0 is never valid; a value is never reused */

typedef void (*nemgmt_result_cb)(int result, void* user);
/* status: wire value of the server (0 = ok). version: "a.b.c". Display only. */
typedef void (*nemgmt_fw_notify_cb)(int status, const char* version, void* user);

typedef struct {
	size_t              struct_size;
	const char*         ini_path;      /* NULL: no file, defaults */
	const char*         local_ip;      /* NULL: ini [network] local_ip, else 127.0.0.1 */
	uint16_t            local_port;    /* 0: ini local_port, else 3400 */
	const char*         server_ip;     /* NULL: ini server_ip, else 127.0.0.1 */
	uint16_t            server_port;   /* 0: ini server_port, else 3388 */
	nemgmt_fw_notify_cb fw_notify;     /* may be NULL */
	void*               fw_notify_user;
} nemgmt_config_t;

typedef struct {
	size_t   struct_size;
	char     ip[NEMGMT_IP_TEXT_MAX];
	uint16_t port;
} nemgmt_address_t;

typedef struct {
	size_t   struct_size;
	uint8_t  p_on;     /* 0..1 */
	uint16_t t_on;     /* 0..0x7FFF */
	uint8_t  p_off;    /* 0..1 */
	uint16_t t_off;    /* 0..0x7FFF */
} nemgmt_gpio_timing_t;

typedef struct {
	uint8_t  index;
	uint8_t  p_on;
	uint16_t t_on;
	uint8_t  p_off;
	uint16_t t_off;
} nemgmt_gpio_entry_t;   /* array element: no struct_size */

typedef struct {
	size_t                     struct_size;
	size_t                     count;      /* 0..NEMGMT_GPIO_MAX_ENTRIES */
	const nemgmt_gpio_entry_t* entries;    /* NULL when count is 0 */
} nemgmt_gpio_list_t;

typedef struct {
	size_t   struct_size;
	uint16_t mfg_id;
	uint16_t mem_type;
	uint16_t mem_capacity;
} nemgmt_flash_id_t;

typedef struct {
	size_t   struct_size;
	uint16_t value;
} nemgmt_rdac_t;

typedef struct {
	size_t   struct_size;
	uint32_t reg6;
	uint8_t  read_status;
	uint8_t  die;
	uint8_t  adc;
	uint8_t  adcv;
	uint8_t  vco;
} nemgmt_max2871_t;

typedef struct {
	size_t struct_size;
	int    has_fw_version;                       /* 0: the server does not say */
	char   fw_version[NEMGMT_VERSION_TEXT_MAX];  /* "" if not known */
} nemgmt_device_info_t;

typedef struct {
	size_t   struct_size;
	uint32_t seq;           /* 0: the server has collected nothing yet */
	uint32_t age_ms;
	uint32_t interval_ms;
	int      has_cpu;
	uint32_t cpu_centi_percent;   /* 0..10000 */
	int      has_ram_used;
	uint64_t ram_used_kib;
	int      has_ram_total;
	uint64_t ram_total_kib;
	/*
	 * Every counter that has a usable value, the ones above included; may be 0.
	 * counter_id[i] has counter_value[i] for i < counter_count. An id keeps its meaning for good
	 * (NEMGMT_PERF_ID_*); an unknown id is a counter this header cannot name yet.
	 */
	size_t   counter_count;       /* 0..NEMGMT_PERF_MAX_COUNTERS */
	uint16_t counter_id[NEMGMT_PERF_MAX_COUNTERS];
	uint64_t counter_value[NEMGMT_PERF_MAX_COUNTERS];
} nemgmt_perf_t;

typedef struct {
	size_t struct_size;
	int    step;                                     /* NEMGMT_FW_STEP_* */
	char   target_version[NEMGMT_VERSION_TEXT_MAX];
	char   server_version[NEMGMT_VERSION_TEXT_MAX];  /* "" if not known */
	int    has_code;                                 /* 0: no status was received */
	int    last_code;                                /* last status of the server */
} nemgmt_fw_report_t;

typedef void (*nemgmt_gpio_list_cb)(int result, const nemgmt_gpio_list_t* list, void* user);
typedef void (*nemgmt_flash_id_cb)(int result, const nemgmt_flash_id_t* id, void* user);
typedef void (*nemgmt_rdac_cb)(int result, const nemgmt_rdac_t* rdac, void* user);
typedef void (*nemgmt_max2871_cb)(int result, const nemgmt_max2871_t* regs, void* user);
typedef void (*nemgmt_device_info_cb)(int result, const nemgmt_device_info_t* info, void* user);
typedef void (*nemgmt_perf_cb)(int result, const nemgmt_perf_t* perf, void* user);
typedef void (*nemgmt_fw_cb)(int result, const nemgmt_fw_report_t* report, void* user);

/* ---- life cycle ---- */

/*
 * Starts the library. A notify must not be relied on to arrive after init
 * returned: it may run earlier, and API calls made from it then return
 * NEMGMT_ERR_NOT_INIT.
 */
int NEMGMT_API_init(const nemgmt_config_t* cfg);
/*
 * Stops the library. Pending commands get their callback (usually
 * NEMGMT_ERR_CANCELLED) before this returns NEMGMT_OK; after that no callback
 * runs. A cancelled firmware update at step APPLY or later may still be applied.
 * So may one that ends at step APPLY or later with NEMGMT_ERR_FW_NO_REPLY or
 * NEMGMT_ERR_FW_RESULT_TIMEOUT.
 * NEMGMT_ERR_INTERNAL: a shutdown step failed; do not release "user". If the
 * next call then returns NEMGMT_ERR_STOPPING, the library cannot be used again
 * in this process: end the process.
 * May take long or hang if a blocking job (reading the image, e.g. from a dead
 * network file system) or the log output does not return.
 * Do not hold a lock that a callback waits for. Not from inside a callback.
 * NEMGMT_ERR_STOPPING: another thread is stopping; do not release "user" yet.
 */
int NEMGMT_API_deinit(void);
const char* NEMGMT_API_getVersion(void);
const char* NEMGMT_API_resultName(int result);   /* never NULL */
int NEMGMT_API_getLocalAddress(nemgmt_address_t* out);

/* ---- peers ---- */

/*
 * ip NULL and port 0: the configured server. Otherwise ip (IPv4 text, no host
 * names) and port must both be given. Success does not mean the server is up.
 */
int NEMGMT_API_openPeer(const char* ip, uint16_t port, nemgmt_peer_t* out);
/*
 * Stops listening to this address at once, unless another open peer has the
 * same address: a pending command of this peer may then end with
 * NEMGMT_ERR_TIMEOUT although the server executed it. Its callback still runs.
 * NEMGMT_ERR_BUSY: the peer stays open, call again. NEMGMT_ERR_BAD_PEER also
 * while another thread is closing the same peer.
 */
int NEMGMT_API_closePeer(nemgmt_peer_t peer);
/* Advisory only. May stay 1 for a while after close and reopen. */
int NEMGMT_API_isOnline(nemgmt_peer_t peer, int* online);
int NEMGMT_API_getPeerAddress(nemgmt_peer_t peer, nemgmt_address_t* out);

/* ---- queries ---- */

int NEMGMT_API_getDeviceInfo(nemgmt_peer_t peer, nemgmt_device_info_cb cb, void* user);
int NEMGMT_API_getPerformance(nemgmt_peer_t peer, nemgmt_perf_cb cb, void* user);
/* The notify of the server, if any, comes through cfg.fw_notify. */
int NEMGMT_API_updateFirmware(nemgmt_peer_t peer, const char* image_path,
	const char* version, nemgmt_fw_cb cb, void* user);

/* ---- device commands ---- */

int NEMGMT_API_setGpio(nemgmt_peer_t peer, uint8_t index, const nemgmt_gpio_timing_t* t,
	nemgmt_result_cb cb, void* user);
int NEMGMT_API_saveGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_readGpio(nemgmt_peer_t peer, nemgmt_gpio_list_cb cb, void* user);
int NEMGMT_API_clearGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_reloadGpio(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_manualTestGpio(nemgmt_peer_t peer, uint8_t flag, nemgmt_result_cb cb, void* user);
int NEMGMT_API_manualGpioMask(nemgmt_peer_t peer, uint32_t mask18, uint32_t mask1c,
	uint32_t mask20, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setGpioCmd(nemgmt_peer_t peer, uint8_t reg_index, uint32_t value,
	nemgmt_result_cb cb, void* user);
int NEMGMT_API_resetSystem(nemgmt_peer_t peer, nemgmt_result_cb cb, void* user);
int NEMGMT_API_readFlashId(nemgmt_peer_t peer, nemgmt_flash_id_cb cb, void* user);
int NEMGMT_API_readRdac(nemgmt_peer_t peer, nemgmt_rdac_cb cb, void* user);
int NEMGMT_API_readMax2871(nemgmt_peer_t peer, nemgmt_max2871_cb cb, void* user);
/* freq_mhz and gain_db are not range checked; the device clamps the gain to -9..+26. */
int NEMGMT_API_setDacFreq(nemgmt_peer_t peer, uint32_t freq_mhz, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setDac61416(nemgmt_peer_t peer, uint8_t device, uint8_t channel, uint8_t range,
	uint16_t code, nemgmt_result_cb cb, void* user);
int NEMGMT_API_setAdl4355(nemgmt_peer_t peer, uint8_t channel, int8_t gain_db,
	uint8_t fast_attack, nemgmt_result_cb cb, void* user);

#ifdef __cplusplus
}
#endif

#endif
