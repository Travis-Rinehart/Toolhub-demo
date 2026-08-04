// proc_params.cpp
//
// Small helper to obtain the same IProcParams pointer toolbar tools get when
// their apply() runs. Confirmed from ToolBar.zms handleCommandOrApplyTool:
//   g_pZModeler33x_dx11_x64->vtable[+0x68](host, &params)

#include "zm_types.h"

using Fn_GetProcParams = ZRESULT (*)(void* self, core::IProcParams** out);
using Fn_Release       = uint64_t (*)(void* self);

core::IProcParams* GetCurrentProcParams() {
    core::IModeler* host = g_pZModeler33x_dx11_x64;
    if (host == nullptr) {
        return nullptr;
    }

    core::IProcParams* params = nullptr;
    ZRESULT result = vtable_call<Fn_GetProcParams>(host, 0x68)(host, &params);
    return (result == ZR_OK) ? params : nullptr;
}

void ReleaseProcParams(core::IProcParams* params) {
    if (params != nullptr) {
        vtable_call<Fn_Release>(params, 0x08)(params);
    }
}
