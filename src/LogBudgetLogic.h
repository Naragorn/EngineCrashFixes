#pragma once

// How many lines a fix may write to the log while the game runs: at most a set number in any one
// minute, counted from the first line of that minute. Lines past it are counted, and the count is
// handed out with the first line of the next minute, so the log says how many it left out. A long
// session never uses the budget up, and a burst of cases cannot flood the log.
//
// Plain values only: the caller passes the clock in milliseconds (LogBudgetTest).

#include <cstdint>

namespace ecf {

class LogBudget {
public:
	explicit LogBudget(uint32_t perMinute = 20, uint64_t windowMs = 60000)
		: perMinute_(perMinute), windowMs_(windowMs) {}

	void SetPerMinute(uint32_t perMinute) { perMinute_ = perMinute; }
	uint32_t PerMinute() const { return perMinute_; }

	// Whether a line may be written at nowMs. When this call opens a new minute, *heldBack gets the
	// number of lines left out in the minute before (0 when none), to be said first; otherwise 0.
	// A budget of 0 writes nothing and counts nothing.
	bool Take(uint64_t nowMs, uint32_t* heldBack) {
		*heldBack = 0;
		if (perMinute_ == 0) {
			return false;
		}
		// A clock that went back (it should not) opens a new minute as well.
		if (!open_ || nowMs < start_ || nowMs - start_ >= windowMs_) {
			*heldBack = held_;
			held_ = 0;
			used_ = 0;
			start_ = nowMs;
			open_ = true;
		}
		if (used_ < perMinute_) {
			++used_;
			return true;
		}
		++held_;
		return false;
	}

	// Lines left out so far in the current minute.
	uint32_t HeldBack() const { return held_; }

private:
	uint32_t perMinute_;
	uint64_t windowMs_;
	bool open_ = false;
	uint64_t start_ = 0;
	uint32_t used_ = 0;
	uint32_t held_ = 0;
};

}  // namespace ecf
