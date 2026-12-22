cmake_minimum_required(VERSION 3.20)
project(EngineCrashFixes CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
	message(FATAL_ERROR "Oblivion is 32-bit: configure with a 32-bit toolchain (vcvars32.bat, -A Win32, or cmake/toolchain-linux-clang-cl.cmake).")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static runtime: the plugin carries no dependency on an installed VC++ redistributable and imports
# from KERNEL32 only.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
add_compile_options(/W4 /permissive- /utf-8)
add_compile_definitions(WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)

# The pure decisions, process-free, so the tests run them on any machine.
add_library(logic INTERFACE)
target_include_directories(logic INTERFACE src)

add_library(detour STATIC src/CodeWriter.cpp src/EntryDetour.cpp src/fixes/SetAnimDataStub.cpp)
target_include_directories(detour PUBLIC src)

# One source per fix, beside the memory helpers they share.
add_library(fixes STATIC src/Memory.cpp src/fixes/StaleActionSequence.cpp
	src/fixes/GuardedRead.cpp src/fixes/StaleBlendDescribe.cpp src/fixes/StaleBlendInterpolator.cpp
	src/fixes/CellScriptWalk.cpp src/fixes/FreedListedActor.cpp src/fixes/TreeListLock.cpp
	src/fixes/SavedTorch.cpp src/fixes/FreedMenuTile.cpp src/fixes/DeletionQueue.cpp
	src/fixes/ProcessListWalk.cpp)
target_include_directories(fixes PUBLIC src)
target_link_libraries(fixes PUBLIC detour)

add_library(plugin_entry STATIC src/PluginEntry.cpp)
target_include_directories(plugin_entry PUBLIC src)

add_library(EngineCrashFixes SHARED src/Plugin.cpp)
target_link_libraries(EngineCrashFixes PRIVATE plugin_entry fixes)

# Never for a release: makes the loading thread's removals meet the walk (tests/harness/ListWalkStress.h).
option(ECF_LIST_WALK_STRESS "Force the meeting ProcessListWalk is for" OFF)
if(ECF_LIST_WALK_STRESS)
	target_compile_definitions(fixes PRIVATE ECF_LIST_WALK_STRESS)
endif()

# The tests, for the MSVC build on Windows; on Linux tests/CMakeLists.txt builds them natively.
enable_testing()

add_executable(PluginEntryTest tests/PluginEntryTest.cpp)
target_link_libraries(PluginEntryTest PRIVATE plugin_entry)
add_test(NAME PluginEntryTest COMMAND PluginEntryTest)

add_executable(LogBudgetTest tests/LogBudgetTest.cpp)
target_link_libraries(LogBudgetTest PRIVATE logic)
add_test(NAME LogBudgetTest COMMAND LogBudgetTest)

add_executable(StaleActionSequenceTest tests/StaleActionSequenceTest.cpp)
target_link_libraries(StaleActionSequenceTest PRIVATE logic)
add_test(NAME StaleActionSequenceTest COMMAND StaleActionSequenceTest)

add_executable(StaleBlendInterpolatorTest tests/StaleBlendInterpolatorTest.cpp)
target_link_libraries(StaleBlendInterpolatorTest PRIVATE logic)
add_test(NAME StaleBlendInterpolatorTest COMMAND StaleBlendInterpolatorTest)

add_executable(CellScriptWalkTest tests/CellScriptWalkTest.cpp)
target_link_libraries(CellScriptWalkTest PRIVATE logic)
add_test(NAME CellScriptWalkTest COMMAND CellScriptWalkTest)

add_executable(FreedListedActorTest tests/FreedListedActorTest.cpp)
target_link_libraries(FreedListedActorTest PRIVATE logic)
add_test(NAME FreedListedActorTest COMMAND FreedListedActorTest)

add_executable(TreeListLockTest tests/TreeListLockTest.cpp)
target_link_libraries(TreeListLockTest PRIVATE logic)
add_test(NAME TreeListLockTest COMMAND TreeListLockTest)

add_executable(SavedTorchTest tests/SavedTorchTest.cpp)
target_link_libraries(SavedTorchTest PRIVATE logic)
add_test(NAME SavedTorchTest COMMAND SavedTorchTest)

add_executable(FreedMenuTileTest tests/FreedMenuTileTest.cpp)
target_link_libraries(FreedMenuTileTest PRIVATE detour)
add_test(NAME FreedMenuTileTest COMMAND FreedMenuTileTest)

add_executable(DeletionQueueTest tests/DeletionQueueTest.cpp)
target_link_libraries(DeletionQueueTest PRIVATE logic)
add_test(NAME DeletionQueueTest COMMAND DeletionQueueTest)

add_executable(ProcessListWalkTest tests/ProcessListWalkTest.cpp)
target_link_libraries(ProcessListWalkTest PRIVATE logic)
add_test(NAME ProcessListWalkTest COMMAND ProcessListWalkTest)

# Windows only: the guarded reads and the probe's description against pages that fault.
add_executable(GuardedReadTest tests/GuardedReadTest.cpp src/fixes/GuardedRead.cpp)
target_include_directories(GuardedReadTest PRIVATE src)
add_test(NAME GuardedReadTest COMMAND GuardedReadTest)

add_executable(StaleBlendDescribeTest tests/StaleBlendDescribeTest.cpp src/fixes/GuardedRead.cpp src/fixes/StaleBlendDescribe.cpp)
target_include_directories(StaleBlendDescribeTest PRIVATE src)
add_test(NAME StaleBlendDescribeTest COMMAND StaleBlendDescribeTest)

# Not a test: the probe's common path timed (StaleBlendInterpolator's cost per call, 32-bit, this build).
add_executable(StaleBlendInterpolatorBench tests/StaleBlendInterpolatorBench.cpp src/fixes/GuardedRead.cpp)
target_include_directories(StaleBlendInterpolatorBench PRIVATE src)

add_executable(SetAnimDataStubTest tests/SetAnimDataStubTest.cpp)
target_link_libraries(SetAnimDataStubTest PRIVATE detour)
add_test(NAME SetAnimDataStubTest COMMAND SetAnimDataStubTest)

add_executable(EntryDetourTest tests/EntryDetourTest.cpp)
target_link_libraries(EntryDetourTest PRIVATE detour)
add_test(NAME EntryDetourTest COMMAND EntryDetourTest)
