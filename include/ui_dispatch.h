#pragma once

#include <windows.h>

// Run work on ZModeler's main UI thread (required for scene rename + tree/property UI).
typedef void (*UiTaskFn)(void* ctx);

DWORD GetZModelerUiThreadId();
HWND  GetZModelerUiHwnd();

// True while inside a RunOnZModelerUiThread callback (avoids nested blocking dispatch).
bool IsOnZModelerUiDispatchThread();

// Blocks until fn finishes. If no main window is found, runs fn on the current thread.
bool RunOnZModelerUiThread(UiTaskFn fn, void* ctx);

// Blocks until fn finishes on hwnd's UI thread (SetTimer fallback).
bool RunOnWindowUiThread(HWND hwnd, UiTaskFn fn, void* ctx);

// Always marshals to hwnd's owning thread (SendMessage). Use for MFC tree/browser APIs
// even when already inside a RunOnZModelerUiThread callback.
bool RunOnWindowUiThreadStrict(HWND hwnd, UiTaskFn fn, void* ctx);
