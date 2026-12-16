#pragma once

#include <windows.h>

#include <cstdint>

#include "LogBudgetLogic.h"

// A fix's case lines under the minute's budget, with the count of the lines held back. For fixes whose
// cases come on the game's main thread only: no lock.

namespace ecf {

using LogFn = void (*)(const char* format, ...);

class CaseLog {
public:
	void Open(const char* fix, uint32_t linesPerMinute, LogFn log) {
		m_fix = fix;
		m_log = log;
		m_budget.SetPerMinute(linesPerMinute);
	}

	// Counts the case; true when its line may be written now.
	bool Take() {
		++m_cases;
		uint32_t held = 0;
		const bool write = m_budget.Take(GetTickCount64(), &held);
		if (held != 0) {
			m_log("%s: %u more line(s) in the minute before, not written (at most %u a minute)", m_fix, held,
			      m_budget.PerMinute());
		}
		return write;
	}

	uint32_t Cases() const { return m_cases; }
	LogFn Line() const { return m_log; }

private:
	const char* m_fix = "";
	LogFn m_log = nullptr;
	LogBudget m_budget;
	uint32_t m_cases = 0;
};

}  // namespace ecf
