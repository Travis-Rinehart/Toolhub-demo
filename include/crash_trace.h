#pragma once

// Crash / SEH tracing for diagnosing ZModeler hard crashes during plugin work.
// Writes flushed lines to AutoNameTool_debug.log — the last ">>" step before
// a CRASH line is where execution died.

namespace CrashTrace {

void Install();
void Uninstall();

// Records the current checkpoint (shown in crash logs if ZMod dies).
void SetStep(const char* step);
void StepDone(const char* step);

// __try/__except wrappers — must not be called from functions with C++ unwinding
// on the same stack frame; call these from leaf handlers only.
bool GuardVoid(const char* step, void (*fn)(void*), void* ctx);
int GuardInt(const char* step, int (*fn)(void*), void* ctx);

constexpr int kGuardFault = -2;

} // namespace CrashTrace
