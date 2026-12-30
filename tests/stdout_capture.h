#ifndef STDOUT_CAPTURE_H_CCPLATFORM
#define STDOUT_CAPTURE_H_CCPLATFORM
#include <stdio.h>
#include <unistd.h>
#include <string>

// Redirects fd 1 to a temporary file. Call stop() before any CHECK: the framework prints to stdout.
class StdoutCapture {
	public:
		StdoutCapture() {
			fflush(stdout);
			mTmp = tmpfile();
			mSaved = dup(1);
			if (mTmp && mSaved >= 0) dup2(fileno(mTmp), 1);
		}
		~StdoutCapture() { stop(); }
		std::string stop() {
			std::string text;
			if (mSaved >= 0) {
				fflush(stdout);
				dup2(mSaved, 1);
				close(mSaved);
				mSaved = -1;
			}
			if (mTmp) {
				rewind(mTmp);
				char buf[4096];
				size_t n;
				while ((n = fread(buf, 1, sizeof(buf), mTmp)) > 0) text.append(buf, n);
				fclose(mTmp);
				mTmp = nullptr;
			}
			return text;
		}
	private:
		FILE* mTmp = nullptr;
		int mSaved = -1;
};

#endif
