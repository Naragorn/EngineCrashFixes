#include "PluginEntry.h"

namespace ecf {

namespace {

LoadReport g_report;

}  // namespace

bool Query(const ExtenderInterfaceHead& xse, PluginInfo* info, const Host& host) {
	info->infoVersion = kInfoVersion;
	info->name = kPluginName;
	info->version = kPluginVersion;
	host.resetLog();
	host.log("%s %u - xOBSE %u, Oblivion %08X, editor=%u", kPluginName, kPluginVersion, xse.obseVersion,
	         xse.oblivionVersion, xse.isEditor);
	return true;
}

bool Load(const ExtenderInterfaceHead& xse, const Host& host, const FixModule* fixes, uint32_t count) {
	g_report = LoadReport{};
	if (xse.isEditor != 0) {
		host.log("Editor: nothing to do");
		return true;
	}
	if (xse.oblivionVersion != kOblivionVersion_1_2_416) {
		host.log("Oblivion %08X is not 1.2.0.416 (%08X): the fixes patch addresses of 1.2.0.416 only - nothing "
		         "done",
		         xse.oblivionVersion, kOblivionVersion_1_2_416);
		return true;
	}
	g_report.ran = true;
	const bool ini = host.iniFound();
	if (!ini) {
		host.log("No EngineCrashFixes.ini next to the DLL - every fix at its default");
	}
	int lines = ini ? host.readInt("Log", "LinesPerMinute", kDefaultLinesPerMinute) : kDefaultLinesPerMinute;
	if (lines < 0 || lines > kMostLinesPerMinute) {
		host.log("[Log] LinesPerMinute=%d is out of range (0 to %d) - %d taken", lines, kMostLinesPerMinute,
		         kDefaultLinesPerMinute);
		lines = kDefaultLinesPerMinute;
	}
	g_report.linesPerMinute = lines;
	for (uint32_t i = 0; i < count; ++i) {
		const FixModule& fix = fixes[i];
		int mode = ini ? host.readInt("Fixes", fix.key, fix.defaultMode) : fix.defaultMode;
		if (mode < 0 || mode > fix.highestMode) {
			host.log("%s=%d is not a value it knows (0 to %d) - %d taken", fix.key, mode, fix.highestMode,
			         fix.defaultMode);
			mode = fix.defaultMode;
		}
		if (mode == 0) {
			host.log("%s: off (%s=0) - the game's own code runs", fix.key, fix.key);
			++g_report.off;
			continue;
		}
		if (fix.install(mode, static_cast<uint32_t>(lines))) {
			++g_report.installed;
		} else {
			++g_report.refused;
		}
	}
	host.log("%u of %u fix(es) installed, %u off, %u refused; at most %d log line(s) a minute each", g_report.installed,
	         count, g_report.off, g_report.refused, lines);
	return true;
}

const LoadReport& LastLoad() {
	return g_report;
}

void ResetForTest() {
	g_report = LoadReport{};
}

}  // namespace ecf
