// The DLL's exports and real side effects: the log, the INI, the list of fixes. The decisions live in
// PluginEntry and in each fix's Logic header.

#include "PluginEntry.h"
#include "fixes/CellScriptWalk.h"
#include "fixes/DeletionQueue.h"
#include "fixes/FreedListedActor.h"
#include "fixes/FreedMenuTile.h"
#include "fixes/ProcessListWalk.h"
#include "fixes/SavedTorch.h"
#include "fixes/StaleActionSequence.h"
#include "fixes/StaleBlendInterpolator.h"
#include "fixes/TreeListLock.h"

#include <windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {

constexpr const char* kLogFile = "EngineCrashFixes.log";
// The start before keeps its log: a crash's log survives the next start.
constexpr const char* kPreviousLogFile = "EngineCrashFixes.log.prev";
constexpr const char* kIniFile = "EngineCrashFixes.ini";

HMODULE g_module = nullptr;
SRWLOCK g_logLock = SRWLOCK_INIT;
char g_iniPath[MAX_PATH] = {};

void Log(const char* format, ...) {
	va_list args;
	va_start(args, format);
	AcquireSRWLockExclusive(&g_logLock);
	if (FILE* file = std::fopen(kLogFile, "a")) {
		std::vfprintf(file, format, args);
		std::fputc('\n', file);
		std::fclose(file);
	}
	ReleaseSRWLockExclusive(&g_logLock);
	va_end(args);
}

void ResetLog() {
	AcquireSRWLockExclusive(&g_logLock);
	MoveFileExA(kLogFile, kPreviousLogFile, MOVEFILE_REPLACE_EXISTING);
	if (FILE* file = std::fopen(kLogFile, "w")) {
		std::fclose(file);
	}
	ReleaseSRWLockExclusive(&g_logLock);
}

// The INI next to the DLL, whatever folder that is.
bool IniFound() {
	char module[MAX_PATH] = {};
	if (GetModuleFileNameA(g_module, module, MAX_PATH) == 0) {
		return false;
	}
	char* slash = std::strrchr(module, '\\');
	if (slash == nullptr) {
		return false;
	}
	*(slash + 1) = '\0';
	std::snprintf(g_iniPath, sizeof(g_iniPath), "%s%s", module, kIniFile);
	if (GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES) {
		return false;
	}
	Log("Settings from %s", g_iniPath);
	return true;
}

int ReadInt(const char* section, const char* key, int fallback) {
	return static_cast<int>(GetPrivateProfileIntA(section, key, fallback, g_iniPath));
}

bool InstallStaleActionSequence(int mode, uint32_t linesPerMinute) {
	const bool trace = g_iniPath[0] != '\0' && ReadInt("Diagnostics", "StaleActionSequenceTrace", 0) != 0;
	return ecf::stale_action::Install(mode, linesPerMinute, trace, &Log);
}

bool InstallStaleBlendInterpolator(int mode, uint32_t linesPerMinute) {
	return ecf::stale_blend::Install(mode, linesPerMinute, &Log);
}

bool InstallCellScriptWalk(int mode, uint32_t linesPerMinute) {
	return ecf::cell_walk::Install(mode, linesPerMinute, &Log);
}

bool InstallFreedListedActor(int mode, uint32_t linesPerMinute) {
	return ecf::freed_actor::Install(mode, linesPerMinute, &Log);
}

bool InstallTreeListLock(int mode, uint32_t linesPerMinute) {
	return ecf::tree_list::Install(mode, linesPerMinute, &Log);
}

bool InstallSavedTorch(int mode, uint32_t linesPerMinute) {
	return ecf::saved_torch::Install(mode, linesPerMinute, &Log);
}

bool InstallFreedMenuTile(int mode, uint32_t linesPerMinute) {
	return ecf::menu_tile::Install(mode, linesPerMinute, &Log);
}

bool InstallDeletionQueue(int mode, uint32_t linesPerMinute) {
	return ecf::deletion_queue::Install(mode, linesPerMinute, &Log);
}

bool InstallProcessListWalk(int mode, uint32_t linesPerMinute) {
	return ecf::list_walk::Install(mode, linesPerMinute, &Log);
}

// The collection. A new fix is one more row: its key under [Fixes], its default, the highest value
// it knows, its install.
const ecf::FixModule kFixes[] = {
	{"StaleActionSequence", 1, 2, &InstallStaleActionSequence},
	{"StaleBlendInterpolator", 2, 2, &InstallStaleBlendInterpolator},
	{"CellScriptWalk", 1, 2, &InstallCellScriptWalk},
	{"FreedListedActor", 1, 2, &InstallFreedListedActor},
	{"TreeListLock", 1, 2, &InstallTreeListLock},
	{"SavedTorch", 1, 2, &InstallSavedTorch},
	{"FreedMenuTile", 1, 2, &InstallFreedMenuTile},
	{"DeletionQueue", 1, 2, &InstallDeletionQueue},
	{"ProcessListWalk", 1, 2, &InstallProcessListWalk},
};

const ecf::Host kHost{&ResetLog, &Log, &IniFound, &ReadInt};

}  // namespace

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
	if (reason == DLL_PROCESS_ATTACH) {
		g_module = instance;
		DisableThreadLibraryCalls(instance);
	}
	return TRUE;
}

extern "C" {

__declspec(dllexport) bool OBSEPlugin_Query(const ecf::ExtenderInterfaceHead* xse, ecf::PluginInfo* info) {
	return ecf::Query(*xse, info, kHost);
}

__declspec(dllexport) bool OBSEPlugin_Load(const ecf::ExtenderInterfaceHead* xse) {
	return ecf::Load(*xse, kHost, kFixes, static_cast<uint32_t>(sizeof(kFixes) / sizeof(kFixes[0])));
}

}  // extern "C"
