#ifndef ICOUNTER_SOURCE_H_CCPLATFORM
#define ICOUNTER_SOURCE_H_CCPLATFORM
#include <stdint.h>
#include <vector>

#include "PerfTypes.h"

namespace CCPerformance {
	// Reads one group of counters. Called on the collector thread only, never twice at once.
	class ICounterSource {
		public:
			virtual ~ICounterSource() = default;
			virtual const char* name() const = 0;               // for the log
			virtual std::vector<uint16_t> ids() const = 0;      // asked once, by Init
			// out has one entry per id, in the order of ids(), set to not valid. Fills valid and value of
			// what it could read; must not resize it, and an id written here is ignored. Must return soon:
			// Stop() waits for it. May throw: the whole group is then not valid.
			virtual void collect(std::vector<PerfValue>& out) = 0;
	};
}
#endif
