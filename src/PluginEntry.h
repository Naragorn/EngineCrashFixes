#pragma once

#include <cstdint>

// What the plugin does when xOBSE queries and loads it - with the side effects behind a Host, so
// every flow runs in a test (PluginEntryTest).
//
// The plugin is a collection: each fix is a module with its own switch under [Fixes] in
// EngineCrashFixes.ini, its own line in EngineCrashFixes.log at load (installed, off, or refused
// and why) and its own check of the game's bytes before it writes any.

namespace ecf {

// The first fields of xOBSE's OBSEInterface (obse/obse/PluginAPI.h); nothing past isEditor is read.
struct ExtenderInterfaceHead {
	uint32_t obseVersion;
	uint32_t oblivionVersion;
	uint32_t editorVersion;
	uint32_t isEditor;
};

// PluginAPI.h PluginInfo; kInfoVersion is 3 in xOBSE 22.
struct PluginInfo {
	uint32_t infoVersion;
	const char* name;
	uint32_t version;
};

constexpr const char* kPluginName = "EngineCrashFixes";
constexpr uint32_t kPluginVersion = 1;
constexpr uint32_t kInfoVersion = 3;

// obse_common/obse_version.h: MAKE_OBLIVION_VERSION(1, 2, 416). Every fix patches addresses of this
// build and is made on no other.
constexpr uint32_t kOblivionVersion_1_2_416 = 0x010201A0;

// [Log] LinesPerMinute when the INI does not say, and the most it takes.
constexpr int kDefaultLinesPerMinute = 20;
constexpr int kMostLinesPerMinute = 1000;

// One fix of the collection.
struct FixModule {
	// Its key under [Fixes], also its name in the log.
	const char* key;
	// Its value when the INI does not set it, and the highest value it knows: 1 for on and off only,
	// 2 when it also has a probe that logs each case and changes nothing. 0 is always off.
	int defaultMode;
	int highestMode;
	// Makes the patch for a mode above 0; writes its own line - installed, or refused and why - and
	// answers whether the patch is in.
	bool (*install)(int mode, uint32_t linesPerMinute);
};

struct Host {
	void (*resetLog)();
	void (*log)(const char* format, ...);
	// Whether EngineCrashFixes.ini is next to the DLL.
	bool (*iniFound)();
	// An integer from that INI, or fallback.
	int (*readInt)(const char* section, const char* key, int fallback);
};

bool Query(const ExtenderInterfaceHead& xse, PluginInfo* info, const Host& host);

// Installs the fixes the INI turns on. Always true: refusing to load would make nothing safer, and
// the log says what was done and what was not.
bool Load(const ExtenderInterfaceHead& xse, const Host& host, const FixModule* fixes, uint32_t count);

// What the last Load did, for the tests.
struct LoadReport {
	bool ran = false;  // past the editor and version checks
	uint32_t installed = 0;
	uint32_t off = 0;
	uint32_t refused = 0;
	int linesPerMinute = kDefaultLinesPerMinute;
};
const LoadReport& LastLoad();
void ResetForTest();

}  // namespace ecf
