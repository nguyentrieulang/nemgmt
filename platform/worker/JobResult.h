#ifndef JOB_RESULT_H_CCPLATFORM
#define JOB_RESULT_H_CCPLATFORM
#include <functional>
#include <memory>
#include <string>
#include <utility>

namespace CCWorker {
	// Base of what a blocking job returns. Derive and add fields; delivered to onJobResult.
	class JobResult {
		public:
			virtual ~JobResult() = default;
	};

	// Delivered instead when the job threw. what = e.what(), or "unknown exception".
	class JobError : public JobResult {
		public:
			explicit JobError(std::string w) : what(std::move(w)) {}
			std::string what;
	};

	// Runs on a pool thread. Capture values only: never `this`, a command reference or Context.
	// Every blocking call inside must have its own timeout.
	using BlockingFn = std::function<std::unique_ptr<JobResult>()>;
}

#endif
