// The per-minute log budget (src/LogBudgetLogic.h): lines within the minute, the ones left out, the
// count of those handed out with the next minute's first line, a budget of none, and a clock that
// goes back.

#include <cstdio>

#include "LogBudgetLogic.h"

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

void TestWithinAndPast() {
	std::printf("Within a minute and past it\n");
	ecf::LogBudget budget(3);
	uint32_t held = 99;
	Check(budget.Take(1000, &held) && held == 0, "the first line, nothing held before");
	Check(budget.Take(2000, &held) && held == 0, "the second");
	Check(budget.Take(3000, &held) && held == 0, "the third");
	Check(!budget.Take(4000, &held) && held == 0, "the fourth in the same minute is left out");
	Check(!budget.Take(60999, &held) && budget.HeldBack() == 2, "the fifth too, two held back now");
	Check(budget.Take(61000, &held) && held == 2, "a minute after the first: written, the two held back handed out");
	Check(budget.HeldBack() == 0, "...and the count starts again");
	Check(budget.Take(61001, &held) && held == 0, "the new minute's second line");
}

void TestLongSession() {
	std::printf("A long session\n");
	ecf::LogBudget budget(2);
	uint32_t held = 0;
	uint32_t written = 0;
	uint32_t heldTotal = 0;
	// Ten lines a minute for ten hours: two written each minute, the other eight said in the next.
	for (uint64_t minute = 0; minute < 600; ++minute) {
		for (uint64_t i = 0; i < 10; ++i) {
			if (budget.Take(minute * 60000 + i * 1000, &held)) {
				++written;
			}
			heldTotal += held;
		}
	}
	Check(written == 1200, "two lines a minute for ten hours: the budget never runs dry");
	Check(heldTotal == 599 * 8, "every minute's eight left out are said with the next minute's first line");
}

void TestNone() {
	std::printf("A budget of none\n");
	ecf::LogBudget budget(0);
	uint32_t held = 7;
	Check(!budget.Take(0, &held) && held == 0, "nothing written");
	Check(!budget.Take(120000, &held) && held == 0 && budget.HeldBack() == 0, "and nothing counted");
	budget.SetPerMinute(1);
	Check(budget.Take(130000, &held) && budget.PerMinute() == 1, "set to one: the next line is written");
}

void TestClockBack() {
	std::printf("A clock that goes back\n");
	ecf::LogBudget budget(1);
	uint32_t held = 0;
	Check(budget.Take(50000, &held), "a line at 50 s");
	Check(!budget.Take(50001, &held), "the next is left out");
	Check(budget.Take(10000, &held) && held == 1, "the clock back to 10 s opens a new minute");
}

}  // namespace

int main() {
	TestWithinAndPast();
	TestLongSession();
	TestNone();
	TestClockBack();
	if (g_failures != 0) {
		std::printf("%d check(s) failed\n", g_failures);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
