// module.cpp
//
// This file's only job is to make ZModeler recognize AutoNameTool.zmp as a
// real plugin module when it loads the DLL, using the exact same recipe
// ZModeler's own "CreateTools.zmp" plugin uses (we reverse-engineered it
// step by step, function by function, and reproduce it here).
//
// The recipe, in plain English:
//   1. Windows calls our DllMain when the DLL is loaded.
//   2. We build a small "module object" — just a struct with a pointer to
//      a table of functions ZModeler knows how to call ("a vtable").
//   3. We ask ZModeler (via its global g_pZModeler33x_dx11_x64 pointer) for
//      its "module registrar" — the thing that keeps track of all loaded
//      plugin modules.
//   4. We hand our module object to that registrar. From then on, whenever
//      ZModeler wants to create "core::tools::CAutoNameTool" (see
//      auto_name_tool.cpp), it will ask OUR module object to make one.
//
// None of this is guesswork: every offset and call sequence below was
// read directly out of ZModeler's own compiled CreateTools.zmp plugin.

#include "zm_types.h"
#include "debug_log.h"
#include "crash_trace.h"
#include "diag.h"
#include "tool_hub.h"
#include <windows.h>
#include <cstring>

// Implemented in auto_name_tool.cpp.
ZRESULT CreateAutoNameToolInstance(void** outTool);
extern const char* kAutoNameToolClassName; // "core::tools::CAutoNameTool"

// Implemented in tool_hub_window.cpp — floating hub for all tool panels.

namespace {

// ---------------------------------------------------------------------
// Our module object. This is what ZModeler will hold a pointer to and
// call through, forever, once we register it. It only needs to remember
// a refcount and the DLL's instance handle.
// ---------------------------------------------------------------------
struct ModuleObject {
    const void* vtable; // must be the first field — see kModuleVTable below
    long refCount;
    HINSTANCE moduleHandle;
};

// Generic vtable function types. "self" is always the object the function
// was called on (like the hidden "this" pointer).
using Fn_AddRef            = void    (*)(void* self);
using Fn_Release           = uint64_t(*)(void* self);
using Fn_QueryInterface    = ZRESULT (*)(void* self, const char* name, void** out);
using Fn_GetSelf           = void*   (*)(void* self);
using Fn_NotImplemented    = ZRESULT (*)();
using Fn_ListClassNames    = ZRESULT (*)(void* self, void* outArray);
using Fn_CreateInstance    = ZRESULT (*)(void* self, ZString* className, void** out, void* extra);
using Fn_GetModuleHandle   = ZRESULT (*)(void* self, HINSTANCE* out);
using Fn_SetModuleHandle   = ZRESULT (*)(void* self, HINSTANCE handle);
using Fn_GetFlag           = ZRESULT (*)(void* self, int* out);

void Module_AddRef(ModuleObject* self) {
    self->refCount++;
}

uint64_t Module_Release(ModuleObject* self) {
    self->refCount--;
    // We deliberately never delete the module object, even at refCount 0.
    // ZModeler holds onto it for the lifetime of the process anyway, so
    // this is not a real leak in practice — and skipping deletion removes
    // any risk of us getting object lifetime/ownership subtly wrong.
    return static_cast<uint64_t>(self->refCount);
}

ZRESULT Module_QueryInterface(ModuleObject* /*self*/, const char* /*name*/, void** out) {
    // We don't expose any extra interfaces beyond what this vtable already
    // provides. Returning "not supported" here is safe: ZModeler's own
    // code already expects and handles this failure everywhere it does a
    // QueryInterface.
    *out = nullptr;
    return static_cast<ZRESULT>(ZR_NOT_FOUND);
}

// --- Slots ZModeler's own CLibrary uses for things we don't need ---
// (library display name, aggregation support, etc). Real ZModeler code
// uses this exact "return not implemented" pattern for slots a particular
// object doesn't support, so we do the same.
ZRESULT Module_NotImplemented() {
    return static_cast<ZRESULT>(ZR_NOT_IMPLEMENTED);
}

void* Module_GetSelf(ModuleObject* self) {
    return self;
}

// vtable +0x30 — ZModeler calls this to list every class name this module
// provides (used by a "Plugins Manager" style UI). We simply report that
// we have nothing to add; our tool is still fully usable by name via
// Module_CreateInstanceByName below.
ZRESULT Module_ListClassNames(ModuleObject* /*self*/, void* /*outArray*/) {
    return ZR_OK;
}

// vtable +0x38 — ZModeler calls this whenever something asks to create an
// instance of a named class. This is the important one: when the name
// matches ours, we create our tool object.
ZRESULT Module_CreateInstanceByName(ModuleObject* /*self*/, ZString* className, void** out, void* /*extra*/) {
    *out = nullptr;
    ZRESULT result = static_cast<ZRESULT>(ZR_NOT_FOUND); // "class name not found"

    if (className != nullptr) {
        const char* name = static_cast<const char*>(*className);
        DebugLog::Print("createInstanceByName(\"%s\") requested", name ? name : "(null)");

        if (name != nullptr && std::strcmp(name, kAutoNameToolClassName) == 0) {
            result = CreateAutoNameToolInstance(out);
        }

        // ZModeler's own createInstanceByName always destroys the ZString
        // it was handed. We do the same.
        className->~ZString();
    }
    return result;
}

ZRESULT Module_GetModuleHandle(ModuleObject* self, HINSTANCE* out) {
    *out = self->moduleHandle;
    return (self->moduleHandle == nullptr) ? ZR_OK : static_cast<ZRESULT>(ZR_NOT_FOUND);
}

ZRESULT Module_SetModuleHandle(ModuleObject* self, HINSTANCE handle) {
    self->moduleHandle = handle;
    return ZR_OK;
}

ZRESULT Module_GetFlag(ModuleObject* /*self*/, int* out) {
    *out = 1;
    return ZR_OK;
}

// ---------------------------------------------------------------------
// The vtable itself: a plain array of function pointers, laid out at the
// exact byte offsets ZModeler expects (0x00, 0x08, 0x10, ... 0x58).
// Slots we don't implement use the same "not implemented" stub ZModeler's
// own CLibrary uses for its unused slots — this is a proven-safe pattern,
// not a guess, because we saw ZModeler's own code do exactly this for one
// of its own slots.
// ---------------------------------------------------------------------
struct ModuleVTable {
    Fn_AddRef         addRef;              // +0x00
    Fn_Release        release;             // +0x08
    Fn_QueryInterface queryInterface;      // +0x10
    Fn_GetSelf        getSelf;             // +0x18 (unused by us; safe passthrough)
    Fn_NotImplemented getDisplayNames;     // +0x20 (unused by us)
    Fn_NotImplemented reserved28;          // +0x28 (unused; matches ZModeler's own stub)
    Fn_ListClassNames listClassNames;      // +0x30
    Fn_CreateInstance createInstanceByName;// +0x38
    Fn_GetModuleHandle getModuleHandle;    // +0x40
    Fn_SetModuleHandle setModuleHandle;    // +0x48
    Fn_GetFlag        getFlag;             // +0x50 (unused by us)
    Fn_NotImplemented reserved58;          // +0x58 (unused by us)
};

const ModuleVTable kModuleVTable = {
    reinterpret_cast<Fn_AddRef>(Module_AddRef),
    reinterpret_cast<Fn_Release>(Module_Release),
    reinterpret_cast<Fn_QueryInterface>(Module_QueryInterface),
    reinterpret_cast<Fn_GetSelf>(Module_GetSelf),
    reinterpret_cast<Fn_NotImplemented>(Module_NotImplemented),
    reinterpret_cast<Fn_NotImplemented>(Module_NotImplemented),
    reinterpret_cast<Fn_ListClassNames>(Module_ListClassNames),
    reinterpret_cast<Fn_CreateInstance>(Module_CreateInstanceByName),
    reinterpret_cast<Fn_GetModuleHandle>(Module_GetModuleHandle),
    reinterpret_cast<Fn_SetModuleHandle>(Module_SetModuleHandle),
    reinterpret_cast<Fn_GetFlag>(Module_GetFlag),
    reinterpret_cast<Fn_NotImplemented>(Module_NotImplemented),
};

ModuleObject* g_module = nullptr;

// ---------------------------------------------------------------------
// Registers our module object with ZModeler's own registrar, exactly the
// way ZModeler's own CreateTools.zmp plugin does it.
// ---------------------------------------------------------------------
void RegisterWithZModeler(HINSTANCE hinstDLL) {
    Diag::Begin(Diag::Action::Register);
    DebugLog::Step("REG-01", "RegisterWithZModeler enter, hinst=%p", hinstDLL);

    g_module = new ModuleObject();
    DebugLog::Step("REG-02", "ModuleObject allocated at %p", g_module);

    g_module->vtable = &kModuleVTable;
    g_module->refCount = 1;
    g_module->moduleHandle = nullptr;
    Module_SetModuleHandle(g_module, hinstDLL);
    DebugLog::Step("REG-03", "Module handle set");

    core::IModeler* host = g_pZModeler33x_dx11_x64;
    DebugLog::Step("REG-04", "g_pZModeler33x_dx11_x64 = %p", host);
    if (host == nullptr) {
        DebugLog::Step("REG-ERR", "host is null — aborting registration");
        Diag::End();
        return;
    }

    Diag::SetStep(Diag::Step::S03);
    DebugLog::Step("REG-05", "about to call host->vtable[+0x28] (getRegistrar)...");
    using Fn_GetRegistrar = ZRESULT(*)(void* self, void** outRegistrar);
    void* registrar = nullptr;
    ZRESULT gotRegistrar = vtable_call<Fn_GetRegistrar>(host, 0x28)(host, &registrar);
    DebugLog::Step("REG-06", "getRegistrar returned %d, registrar=%p", gotRegistrar, registrar);

    if (gotRegistrar != ZR_OK || registrar == nullptr) {
        DebugLog::Step("REG-ERR", "getRegistrar failed — aborting");
        Diag::End();
        return;
    }

    Diag::StepDone();
    Diag::SetStep(Diag::Step::S04);
    DebugLog::Step("REG-07", "about to call registrar->vtable[+0x20] (registerModule)...");
    using Fn_RegisterModule = ZRESULT(*)(void* self, void* moduleObj);
    ZRESULT registered = vtable_call<Fn_RegisterModule>(registrar, 0x20)(registrar, g_module);
    DebugLog::Step("REG-08", "registerModule returned %d", registered);
    Diag::StepDone();

    DebugLog::Step("REG-09", "about to release registrar...");
    vtable_call<Fn_Release>(registrar, 0x08)(registrar);
    DebugLog::Step("REG-10", "registrar released");

    Module_Release(g_module);
    DebugLog::Step("REG-11", "module ref released");

    if (registered == ZR_OK) {
        DebugLog::Step("REG-12", "registration OK, tool class \"%s\"", kAutoNameToolClassName);
        Diag::SetStep(Diag::Step::S05);
        DebugLog::Step("REG-13", "about to StartToolHub...");
        StartToolHub(reinterpret_cast<HINSTANCE>(g_module->moduleHandle));
        DebugLog::Step("REG-14", "StartToolHub returned");
        Diag::StepDone();
    } else {
        DebugLog::Step("REG-ERR", "ZModeler rejected registration (result=%d)", registered);
    }

    DebugLog::Step("REG-15", "RegisterWithZModeler exit");
    Diag::End();
}

DWORD WINAPI DeferredPluginInit(LPVOID param) {
    const HINSTANCE moduleInstance = reinterpret_cast<HINSTANCE>(param);
    DebugLog::Step("INIT-01", "DeferredPluginInit enter, hinst=%p", moduleInstance);

    // Stay off the loader lock — do not register from DllMain.
    Sleep(100);

    DebugLog::Step("INIT-02", "RegisterWithZModeler...");
    RegisterWithZModeler(moduleInstance);
    DebugLog::Step("INIT-99", "DeferredPluginInit exit (ok)");
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hinstDLL, DWORD reason, LPVOID /*reserved*/) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinstDLL);
        DebugLog::OpenFileOnly();
        Diag::Init();
        CrashTrace::Install();
        Diag::Begin(Diag::Action::Register);
        Diag::SetStep(Diag::Step::S01);
        DebugLog::Step("DLL-01", "DllMain PROCESS_ATTACH enter, hinst=%p", hinstDLL);

        HANDLE initThread = CreateThread(nullptr, 0, DeferredPluginInit,
                                        reinterpret_cast<LPVOID>(hinstDLL), 0, nullptr);
        if (initThread == nullptr) {
            DebugLog::Step("DLL-ERR", "CreateThread failed — plugin not loaded");
        } else {
            CloseHandle(initThread);
            DebugLog::Step("DLL-02", "DeferredPluginInit thread started");
        }

        Diag::StepDone();
        Diag::End();
        DebugLog::Step("DLL-99", "DllMain PROCESS_ATTACH exit");

    } else if (reason == DLL_PROCESS_DETACH) {
        DebugLog::Step("DLL-99", "DllMain PROCESS_DETACH");
        CrashTrace::Uninstall();
        Diag::Shutdown();
        DebugLog::Close();
    }
    return TRUE;
}
