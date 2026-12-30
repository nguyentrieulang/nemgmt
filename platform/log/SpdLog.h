#ifndef SPD_LOG_H_CCPLATFORM
#define SPD_LOG_H_CCPLATFORM
#include <memory>
#include <string>
#include "ILog.h"

namespace CCLog {
	// The only backend that uses spdlog; no spdlog type appears in this header.
	class SpdLog : public ILog {
		public:
			// nullptr and a reason in error if a sink cannot be created.
			static std::unique_ptr<SpdLog> create(const LogConfig& cfg, std::string& error) noexcept;
			~SpdLog() override;
			bool write(int level, const char* file, int line, const char* msg, size_t len) noexcept override;
			void flush() noexcept override;
			void close() noexcept override;
		private:
			struct Impl;
			explicit SpdLog(std::unique_ptr<Impl> impl);
			std::unique_ptr<Impl> mImpl;
	};
}
#endif
