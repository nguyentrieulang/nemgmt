#ifndef PERF_MESSAGES_H_NEMGMT
#define PERF_MESSAGES_H_NEMGMT

namespace CCMessaging {
	// Registers the factories of PERF_GET and its reply (both sides need them). Call after
	// MessageRouter::Init() (Reset() drops registrations), before openUdp/openFifo. Idempotent.
	void registerPerfMessages();

	// Server side only. Answers PERF_GET with a PerfQueryCommand. Call after WorkerManagement::Init,
	// MessageRouter::Init and PerformanceMgmt::Init, before opening an endpoint.
	// false: the handler was not registered.
	bool registerPerfResponder();
}
#endif
