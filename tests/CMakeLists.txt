cmake_minimum_required(VERSION 3.20)

# The tests on their own, built natively but 32-bit, for working on Linux: none of them needs
# Windows, and the DLL build (clang-cl against xwin's winsysroot) makes Windows executables that
# cannot run here.
#
#   cmake -S tests -B build-linux-tests -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_CXX_FLAGS=-m32
#   cmake --build build-linux-tests && ctest --test-dir build-linux-tests --output-on-failure

project(EngineCrashFixesTests LANGUAGES CXX)

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 4)
	message(FATAL_ERROR "The tests must be built 32-bit (clang++ with -m32): the game's addresses and structures hold for that pointer size.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
enable_testing()

function(ecf_test name)
	add_executable(${name} ${name}.cpp ${ARGN})
	target_include_directories(${name} PRIVATE ../src)
	target_compile_options(${name} PRIVATE -Wall -Wextra)
	add_test(NAME ${name} COMMAND ${name})
endfunction()

ecf_test(PluginEntryTest ../src/PluginEntry.cpp)
ecf_test(LogBudgetTest)
ecf_test(StaleActionSequenceTest)
ecf_test(StaleBlendInterpolatorTest)
ecf_test(CellScriptWalkTest)
ecf_test(FreedListedActorTest)
ecf_test(TreeListLockTest)
ecf_test(SavedTorchTest)
ecf_test(FreedMenuTileTest ../src/CodeWriter.cpp)
ecf_test(DeletionQueueTest)
ecf_test(ProcessListWalkTest)
ecf_test(SetAnimDataStubTest ../src/CodeWriter.cpp ../src/EntryDetour.cpp ../src/fixes/SetAnimDataStub.cpp)
ecf_test(EntryDetourTest ../src/CodeWriter.cpp ../src/EntryDetour.cpp)
