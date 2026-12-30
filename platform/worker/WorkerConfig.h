#ifndef WORKER_CONFIG_H_CCPLATFORM
#define WORKER_CONFIG_H_CCPLATFORM
#include <stddef.h>
#include <stdint.h>
#include <map>
#include <string>
#include <vector>

namespace CCWorker {
	// Settings for WorkerManagement::Init.
	struct WorkerConfig {
		uint16_t numberWorker       = 1;       // 0 is treated as 1
		size_t   blockingThreads    = 4;       // 0 -> no pool: runBlocking returns 0
		size_t   blockingQueueLimit = 10000;   // jobs waiting in the pool; 0 = unlimited (like queueLimit)
		// name -> worker indices. Indices >= numberWorker are ignored with a WARN.
		std::map<std::string, std::vector<uint16_t>> groups;
		// Per worker. A post() that finds this many queued events drops the event; 0 = unlimited.
		size_t   queueLimit         = 10000;
		// At most one drop WARN per interval (the first drop always logs).
		uint64_t dropWarnIntervalMs = 5000;
		// A callback longer than this is counted and WARNed (at most once per dropWarnIntervalMs).
		uint64_t slowCallbackMs     = 100;
		// A timer fired later than this past its deadline is counted.
		uint64_t lateTimerMs        = 50;
		// Monitor thread period; 0 = no monitor thread.
		uint64_t monitorIntervalMs  = 1000;
		// The monitor WARNs when one callback has run longer than this.
		uint64_t stuckWorkerMs      = 1000;
		// The monitor logs getStats() this often; 0 = never.
		uint64_t statsLogIntervalMs = 60000;
	};

	// Reads an ini file. Missing file / section / key: the value in cfg is kept.
	// Returns false (cfg unchanged) if the file cannot be read or a value cannot be parsed.
	// A [worker.groups] section, when present, replaces cfg.groups.
	//
	//   [worker]
	//   count = 6
	//   blocking_threads = 4
	//   blocking_queue_limit = 10000
	//   queue_limit = 10000
	//   drop_warn_interval_ms = 5000
	//   slow_callback_ms = 100
	//   late_timer_ms = 50
	//   monitor_interval_ms = 1000
	//   stuck_worker_ms = 1000
	//   stats_log_interval_ms = 60000
	//
	//   [worker.groups]
	//   ; name = comma-separated worker indices
	//   realtime = 0
	//   io = 1,2
	bool loadWorkerConfig(const std::string& path, WorkerConfig& cfg);
}

#endif
