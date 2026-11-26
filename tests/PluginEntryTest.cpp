// Every flow of Query and Load (src/PluginEntry.cpp), with the side effects replaced by fakes: the
// editor, another game version, no INI, each value of a fix's switch, a value it does not know, a
// refused install, and the log budget's setting.

#include "PluginEntry.h"

#include <cstdarg>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool condition, const char* what) {
	std::printf("  %s  %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition) {
		++g_failures;
	}
}

struct Fake {
	int resets = 0;
	bool iniFound = true;
	std::map<std::string, int> ini;  // "Section/Key" -> value
	bool refuse = false;             // what the second fix's install answers
	std::vector<std::pair<int, uint32_t>> firstInstalls;   // (mode, lines a minute)
	std::vector<std::pair<int, uint32_t>> secondInstalls;
	std::vector<std::string> lines;

	bool Logged(const char* text) const {
		for (const auto& line : lines) {
			if (line.find(text) != std::string::npos) {
				return true;
			}
		}
		return false;
	}
};
Fake* g_fake = nullptr;

void FakeReset() { ++g_fake->resets; }
void FakeLog(const char* format, ...) {
	char buffer[512];
	va_list args;
	va_start(args, format);
	std::vsnprintf(buffer, sizeof(buffer), format, args);
	va_end(args);
	g_fake->lines.emplace_back(buffer);
}
bool FakeIniFound() { return g_fake->iniFound; }
int FakeReadInt(const char* section, const char* key, int fallback) {
	const auto it = g_fake->ini.find(std::string(section) + "/" + key);
	return it == g_fake->ini.end() ? fallback : it->second;
}
bool FirstInstall(int mode, uint32_t lines) {
	g_fake->firstInstalls.emplace_back(mode, lines);
	return true;
}
bool SecondInstall(int mode, uint32_t lines) {
	g_fake->secondInstalls.emplace_back(mode, lines);
	return !g_fake->refuse;
}

const ecf::Host kHost{&FakeReset, &FakeLog, &FakeIniFound, &FakeReadInt};
// A fix with a probe (on by default) and one with on and off only (off by default).
const ecf::FixModule kFixes[] = {{"FirstFix", 1, 2, &FirstInstall}, {"SecondFix", 0, 1, &SecondInstall}};
constexpr uint32_t kFixCount = 2;

ecf::ExtenderInterfaceHead Game() { return {22, ecf::kOblivionVersion_1_2_416, 0, 0}; }

void TestQuery() {
	std::printf("Query\n");
	Fake fake;
	g_fake = &fake;
	ecf::PluginInfo info{};
	Check(ecf::Query(Game(), &info, kHost), "answers true");
	Check(info.infoVersion == 3 && info.version == 1 && std::string(info.name) == "EngineCrashFixes",
	      "names the plugin");
	Check(fake.resets == 1 && fake.Logged("EngineCrashFixes 1 - xOBSE 22, Oblivion 010201A0"),
	      "starts a new log with the versions");
}

void TestNotTheGame() {
	std::printf("The editor and other versions\n");
	Fake fake;
	g_fake = &fake;
	ecf::ExtenderInterfaceHead editor = Game();
	editor.isEditor = 1;
	Check(ecf::Load(editor, kHost, kFixes, kFixCount) && fake.Logged("Editor: nothing to do"), "the editor: nothing");
	Check(fake.firstInstalls.empty() && !ecf::LastLoad().ran, "...no fix installed");

	Fake other;
	g_fake = &other;
	ecf::ExtenderInterfaceHead old = Game();
	old.oblivionVersion = 0x010200A0;
	Check(ecf::Load(old, kHost, kFixes, kFixCount), "another version: still loads");
	Check(other.Logged("Oblivion 010200A0 is not 1.2.0.416") && other.firstInstalls.empty() &&
	          other.secondInstalls.empty() && !ecf::LastLoad().ran,
	      "...says so and installs nothing");
}

void TestNoIni() {
	std::printf("No INI\n");
	Fake fake;
	g_fake = &fake;
	fake.iniFound = false;
	fake.ini["Fixes/FirstFix"] = 0;  // not read without the file
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(fake.Logged("No EngineCrashFixes.ini next to the DLL"), "says so");
	Check(fake.firstInstalls.size() == 1 && fake.firstInstalls[0].first == 1 && fake.firstInstalls[0].second == 20,
	      "the first fix at its default 1, twenty lines a minute");
	Check(fake.secondInstalls.empty() && fake.Logged("SecondFix: off (SecondFix=0)"), "the second at its default 0: off");
	Check(ecf::LastLoad().installed == 1 && ecf::LastLoad().off == 1 && ecf::LastLoad().refused == 0,
	      "one installed, one off");
	Check(fake.Logged("1 of 2 fix(es) installed, 1 off, 0 refused"), "the summary line");
}

void TestModes() {
	std::printf("Each value\n");
	for (int mode = 0; mode <= 2; ++mode) {
		Fake fake;
		g_fake = &fake;
		fake.ini["Fixes/FirstFix"] = mode;
		fake.ini["Fixes/SecondFix"] = 1;
		ecf::Load(Game(), kHost, kFixes, kFixCount);
		char what[96];
		std::snprintf(what, sizeof(what), "FirstFix=%d: %s", mode, mode == 0 ? "off, install not called" : "installed with it");
		Check(mode == 0 ? fake.firstInstalls.empty() && fake.Logged("FirstFix: off (FirstFix=0)")
		                : fake.firstInstalls.size() == 1 && fake.firstInstalls[0].first == mode,
		      what);
		Check(fake.secondInstalls.size() == 1 && fake.secondInstalls[0].first == 1, "...SecondFix=1 installed");
	}
}

void TestUnknownValues() {
	std::printf("Values a fix does not know\n");
	Fake fake;
	g_fake = &fake;
	fake.ini["Fixes/FirstFix"] = 3;
	fake.ini["Fixes/SecondFix"] = 2;  // the second has no probe
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(fake.Logged("FirstFix=3 is not a value it knows (0 to 2) - 1 taken") && fake.firstInstalls.size() == 1 &&
	          fake.firstInstalls[0].first == 1,
	      "3 for a fix with a probe: its default 1");
	Check(fake.Logged("SecondFix=2 is not a value it knows (0 to 1) - 0 taken") && fake.secondInstalls.empty(),
	      "2 for a fix without one: its default 0, off");

	Fake negative;
	g_fake = &negative;
	negative.ini["Fixes/FirstFix"] = -1;
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(negative.Logged("FirstFix=-1 is not a value it knows") && negative.firstInstalls.size() == 1,
	      "-1: the default");
}

void TestRefused() {
	std::printf("A refused install\n");
	Fake fake;
	g_fake = &fake;
	fake.ini["Fixes/SecondFix"] = 1;
	fake.refuse = true;
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(ecf::LastLoad().installed == 1 && ecf::LastLoad().refused == 1 && ecf::LastLoad().off == 0,
	      "counted as refused");
	Check(fake.Logged("1 of 2 fix(es) installed, 0 off, 1 refused"), "the summary says so");
}

void TestLines() {
	std::printf("[Log] LinesPerMinute\n");
	Fake fake;
	g_fake = &fake;
	fake.ini["Log/LinesPerMinute"] = 5;
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(fake.firstInstalls.size() == 1 && fake.firstInstalls[0].second == 5 && ecf::LastLoad().linesPerMinute == 5,
	      "5 handed to the fix");

	Fake none;
	g_fake = &none;
	none.ini["Log/LinesPerMinute"] = 0;
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(none.firstInstalls.size() == 1 && none.firstInstalls[0].second == 0, "0: no lines, the fix still on");

	Fake wild;
	g_fake = &wild;
	wild.ini["Log/LinesPerMinute"] = 100000;
	ecf::Load(Game(), kHost, kFixes, kFixCount);
	Check(wild.Logged("LinesPerMinute=100000 is out of range") && wild.firstInstalls[0].second == 20,
	      "out of range: the default 20");
}

}  // namespace

int main() {
	TestQuery();
	TestNotTheGame();
	TestNoIni();
	TestModes();
	TestUnknownValues();
	TestRefused();
	TestLines();
	if (g_failures != 0) {
		std::printf("%d check(s) failed\n", g_failures);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
