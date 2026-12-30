#include "ReadGpioReply.h"
#include <bitset>

namespace CCMessage {
	bool ReadGpioReply::addEntry(uint8_t index, const GpioTiming& timing) {
		if (mEntries.size() >= kMaxEntries || index > kMaxIndex || !timing.isValid()) return false;
		for (const GpioEntry& e : mEntries)
			if (e.index == index) return false;
		GpioEntry e;
		e.index = index;
		e.timing = timing;
		mEntries.push_back(e);
		return true;
	}

	bool ReadGpioReply::readData(const uint8_t* d, uint16_t avail) {
		if (avail < 1) return false;
		const size_t count = d[0];
		// count is checked before the multiplication, so 1 + 7 * count <= 701 cannot overflow.
		if (count > kMaxEntries || avail != 1 + 7 * count) return false;
		std::bitset<kMaxEntries> seen;
		for (size_t k = 0; k < count; k++) {
			const uint8_t* p = d + 1 + 7 * k;
			GpioEntry e;
			e.index = p[0];
			e.timing = readGpioTiming(p + 1);
			if (e.index > kMaxIndex || seen[e.index] || !e.timing.isValid()) return false;
			seen[e.index] = true;
			mEntries.push_back(e);
		}
		return true;
	}

	void ReadGpioReply::writeData(uint8_t* d) const {
		d[0] = static_cast<uint8_t>(mEntries.size());
		for (size_t k = 0; k < mEntries.size(); k++) {
			uint8_t* p = d + 1 + 7 * k;
			p[0] = mEntries[k].index;
			writeGpioTiming(p + 1, mEntries[k].timing);
		}
	}
}
