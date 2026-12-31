#ifndef NEMGMT_DEFINE_H_NEMGMT
#define NEMGMT_DEFINE_H_NEMGMT

#include <stdint.h>

#define NEMGMT_IP_TEXT_MAX       16   /* "255.255.255.255" and the NUL */
#define NEMGMT_VERSION_TEXT_MAX  16   /* "255.255.65535" and the NUL */
#define NEMGMT_GPIO_MAX_ENTRIES  100
#define NEMGMT_MAX_PEERS         64
/* Part of the layout of nemgmt_perf_t: never changes once released. */
#define NEMGMT_PERF_MAX_COUNTERS 64

/*
 * Ids of the performance counters this header can name. An id keeps its meaning
 * for good; a server may send ids that are not listed here.
 */
#define NEMGMT_PERF_ID_CPU       1    /* whole machine, 0.01 % */
#define NEMGMT_PERF_ID_RAM_USED  2    /* KiB */
#define NEMGMT_PERF_ID_RAM_TOTAL 3    /* KiB */

/*
 * Return value of every API function, and "result" of every callback.
 * 0 is success, errors are negative. Values never change once released.
 *
 * ERR_TIMEOUT, ERR_CANCELLED, ERR_SEND, ERR_INTERNAL and ERR_BAD_REPLY in a
 * callback do NOT mean that the server did not execute the command. Do not
 * resend such a command automatically (reset, clear, save, firmware).
 */
enum {
	NEMGMT_OK                     = 0,

	/* Returned by a function; no callback follows. */
	NEMGMT_ERR_NOT_INIT           = -1,
	NEMGMT_ERR_ALREADY_INIT       = -2,
	NEMGMT_ERR_STOPPING           = -3,
	NEMGMT_ERR_ARG                = -4,
	NEMGMT_ERR_BAD_PEER           = -5,
	NEMGMT_ERR_BIND               = -6,   /* the local UDP port cannot be opened */
	NEMGMT_ERR_CONFIG             = -7,   /* bad ini file or address setup */
	NEMGMT_ERR_WRONG_THREAD       = -8,   /* init/deinit inside a callback */
	NEMGMT_ERR_NO_MEMORY          = -9,
	NEMGMT_ERR_NOT_ALLOWED        = -10,  /* the platform is already used directly by this process */
	NEMGMT_ERR_NO_BLOCKING_POOL   = -11,
	NEMGMT_ERR_BUSY               = -12,  /* a queue is full, try again */
	NEMGMT_ERR_TOO_MANY_PEERS     = -13,

	/* Returned by a function or passed to a callback. */
	NEMGMT_ERR_INTERNAL           = -14,

	/* Passed to a callback. */
	NEMGMT_ERR_TIMEOUT            = -20,
	NEMGMT_ERR_SEND               = -21,
	NEMGMT_ERR_BAD_REPLY          = -22,
	NEMGMT_ERR_DEVICE_FAIL        = -23,
	NEMGMT_ERR_DEVICE_FORMAT      = -24,
	NEMGMT_ERR_CANCELLED          = -25,  /* the API is shutting down */

	/* Firmware update only. */
	NEMGMT_ERR_FW_IMAGE           = -30,
	NEMGMT_ERR_FW_VERSION_REFUSED = -31,
	NEMGMT_ERR_FW_REJECTED        = -32,
	NEMGMT_ERR_FW_SERVER_BUSY     = -33,
	NEMGMT_ERR_FW_UNVERIFIED      = -34,
	NEMGMT_ERR_FW_TRANSFER        = -35,
	NEMGMT_ERR_FW_APPLY           = -36,
	NEMGMT_ERR_FW_VERSION_MISMATCH = -37,
	/* At step APPLY or later the server may still apply the image after these two. */
	NEMGMT_ERR_FW_NO_REPLY        = -38,
	NEMGMT_ERR_FW_RESULT_TIMEOUT  = -39
};

/* Step where a firmware update ended. */
enum {
	NEMGMT_FW_STEP_LOAD = 0, NEMGMT_FW_STEP_OPEN, NEMGMT_FW_STEP_DATA,
	NEMGMT_FW_STEP_FINISH, NEMGMT_FW_STEP_APPLY, NEMGMT_FW_STEP_WAIT,
	NEMGMT_FW_STEP_VERIFY
};

#endif
