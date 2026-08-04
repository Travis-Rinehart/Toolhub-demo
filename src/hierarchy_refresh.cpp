// hierarchy_refresh.cpp
//
// After INamed::setName the scene name is correct but Hierarchy row text is a separate
// cache in CTreeControl @ browser+0x2f8. Native code commits it via ITreeControl+0xE0
// (NodesService.zms FUN_1800080d0 / FUN_180017d90). Map lookup: FUN_180007970.

#include "hierarchy_refresh.h"
#include "debug_log.h"
#include "crash_trace.h"
#include "diag.h"
#include "ui_dispatch.h"
#include <windows.h>
#include <psapi.h>
#include <cstdint>
#include <cstring>
#include <vector>

#pragma comment(lib, "psapi.lib")

namespace {

constexpr uintptr_t kNodesBrowserSingletonRva = 0x504c0;
constexpr uintptr_t kGetNodeByTreeIndexRva    = 0x0078f0;
constexpr uintptr_t kBrowserMarkDirtyRva      = 0x00ea90;
constexpr uintptr_t kCNodesBrowserVtableRva   = 0x34ed8;

constexpr uintptr_t kBrowserOffsetTreeControl = 0x2f8;
constexpr uintptr_t kBrowserOffsetMapRoot     = 0x338;
constexpr uintptr_t kBrowserOffsetController  = 0x2a0;
constexpr uintptr_t kBrowserOffsetHwnd        = 0x40;
constexpr uintptr_t kBrowserOffsetDockerHwnd  = 0x330;
constexpr uintptr_t kControllerOffsetTree     = 0x58;
constexpr uintptr_t kMfcWndHwndOffset         = 0x40;

constexpr uintptr_t kMapNodeLeft      = 0x00;
constexpr uintptr_t kMapNodeParent    = 0x08;
constexpr uintptr_t kMapNodeRight     = 0x10;
constexpr uintptr_t kMapNodeIsNil     = 0x19;
constexpr uintptr_t kMapNodeKeyINode  = 0x20;
constexpr uintptr_t kMapNodeTreeIndex = 0x28;

constexpr int kHierarchyTreeDlgId = 1000;

using Fn_MarkBrowserDirty   = void (*)(void* browser, char scheduleRepaint);
using Fn_GetTreeCount       = int (*)(void* tree);
using Fn_SetTreeRowLabel    = void (*)(void* tree, int treeIndex, ZString* name);
using Fn_Release            = uint64_t (*)(void* self);

void* g_cachedBrowser = nullptr;
HWND  g_cachedTreeHwnd = nullptr;

bool IsPlausibleUserPointer(const void* ptr) {
    const uintptr_t value = reinterpret_cast<uintptr_t>(ptr);
    return value >= 0x10000 && value <= 0x00007FFFFFFFFFFFULL;
}

bool LooksLikeAsciiGarbage(uintptr_t value) {
    if (value < 0x10000) {
        return false;
    }
    int printable = 0;
    for (int i = 0; i < 8; ++i) {
        const unsigned char byte = static_cast<unsigned char>((value >> (i * 8)) & 0xff);
        if (byte >= 0x20 && byte < 0x7f) {
            ++printable;
        }
    }
    return printable >= 6;
}

HMODULE GetNodesServiceModule() {
    static HMODULE cached = nullptr;
    if (cached != nullptr) {
        return cached;
    }

    HMODULE modules[256] = {};
    DWORD needed = 0;
    if (EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &needed)) {
        const DWORD count = needed / sizeof(HMODULE);
        for (DWORD i = 0; i < count; ++i) {
            char path[MAX_PATH] = {};
            if (GetModuleFileNameA(modules[i], path, MAX_PATH) == 0) {
                continue;
            }
            const char* slash = std::strrchr(path, '\\');
            const char* base = (slash != nullptr) ? slash + 1 : path;
            if (_stricmp(base, "NodesService.zms") == 0) {
                cached = modules[i];
                DebugLog::Print("browser lookup: NodesService.zms base=%p", cached);
                return cached;
            }
        }
    }

    cached = GetModuleHandleA("NodesService.zms");
    return cached;
}

void* ResolveExpectedVtable() {
    HMODULE nodesSvc = GetNodesServiceModule();
    if (nodesSvc == nullptr) {
        return nullptr;
    }
    return reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(nodesSvc) + kCNodesBrowserVtableRva);
}

bool BrowserHasExpectedVtable(void* browser) {
    void* expected = ResolveExpectedVtable();
    if (expected == nullptr || !IsPlausibleUserPointer(browser)) {
        return false;
    }

    __try {
        if (*reinterpret_cast<void**>(browser) != expected) {
            return false;
        }
        auto* base = reinterpret_cast<char*>(browser);
        return *reinterpret_cast<void**>(base + 0x2a0) == expected &&
               *reinterpret_cast<void**>(base + 0x2c0) == expected;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void* ReadTreeControlRaw(void* browser) {
    if (browser == nullptr) {
        return nullptr;
    }
    __try {
        return *reinterpret_cast<void**>(reinterpret_cast<char*>(browser) + kBrowserOffsetTreeControl);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

HWND ReadHwndField(void* browser, uintptr_t offset) {
    if (browser == nullptr) {
        return nullptr;
    }
    __try {
        HWND hwnd = *reinterpret_cast<HWND*>(reinterpret_cast<char*>(browser) + offset);
        return (hwnd != nullptr && IsWindow(hwnd)) ? hwnd : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

HWND GetTreeHwndFromTreeObject(void* tree) {
    if (tree == nullptr) {
        return nullptr;
    }
    __try {
        HWND hwnd = *reinterpret_cast<HWND*>(reinterpret_cast<char*>(tree) + kMfcWndHwndOffset);
        return (hwnd != nullptr && IsWindow(hwnd)) ? hwnd : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool BrowserOwnsTreeHwnd(void* browser, HWND treeHwnd) {
    if (browser == nullptr || treeHwnd == nullptr) {
        return false;
    }

    const HWND dialogHwnd = ReadHwndField(browser, kBrowserOffsetHwnd);
    if (dialogHwnd != nullptr && GetDlgItem(dialogHwnd, kHierarchyTreeDlgId) == treeHwnd) {
        return true;
    }

    const HWND dockerHwnd = ReadHwndField(browser, kBrowserOffsetDockerHwnd);
    if (dockerHwnd != nullptr && GetDlgItem(dockerHwnd, kHierarchyTreeDlgId) == treeHwnd) {
        return true;
    }

    void* tree = ReadTreeControlRaw(browser);
    return tree != nullptr && GetTreeHwndFromTreeObject(tree) == treeHwnd;
}

bool IsLiveBrowser(void* browser, HWND treeHwnd) {
    if (!IsPlausibleUserPointer(browser) ||
        LooksLikeAsciiGarbage(reinterpret_cast<uintptr_t>(browser))) {
        return false;
    }
    if (!BrowserHasExpectedVtable(browser)) {
        return false;
    }
    if (ReadTreeControlRaw(browser) == nullptr) {
        return false;
    }
    if (treeHwnd != nullptr && !BrowserOwnsTreeHwnd(browser, treeHwnd)) {
        return false;
    }
    return true;
}

void* ReadRawSingleton() {
    HMODULE nodesSvc = GetNodesServiceModule();
    if (nodesSvc == nullptr) {
        return nullptr;
    }

    void* singletonRaw = nullptr;
    __try {
        singletonRaw = *reinterpret_cast<void**>(
            reinterpret_cast<uintptr_t>(nodesSvc) + kNodesBrowserSingletonRva);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }

    if (!IsPlausibleUserPointer(singletonRaw) ||
        LooksLikeAsciiGarbage(reinterpret_cast<uintptr_t>(singletonRaw))) {
        DebugLog::Print(
            "browser lookup: singleton @ RVA 0x%zx is not live (raw=%p)",
            kNodesBrowserSingletonRva, singletonRaw);
        return nullptr;
    }
    return singletonRaw;
}

void* TreeObjectFromHwnd(HWND treeHwnd) {
    if (treeHwnd == nullptr || !IsWindow(treeHwnd)) {
        return nullptr;
    }

    void* userData = reinterpret_cast<void*>(GetWindowLongPtr(treeHwnd, GWLP_USERDATA));
    if (userData != nullptr && GetTreeHwndFromTreeObject(userData) == treeHwnd) {
        return userData;
    }
    return nullptr;
}

void* BrowserFromController(void* controller, HWND treeHwnd) {
    if (!IsPlausibleUserPointer(controller)) {
        return nullptr;
    }

    void* browser = reinterpret_cast<char*>(controller) - kBrowserOffsetController;
    if (!IsLiveBrowser(browser, treeHwnd)) {
        return nullptr;
    }

    void* treeViaController = nullptr;
    __try {
        treeViaController =
            *reinterpret_cast<void**>(reinterpret_cast<char*>(controller) + kControllerOffsetTree);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }

    if (ReadTreeControlRaw(browser) != treeViaController) {
        return nullptr;
    }
    return browser;
}

void* FindBrowserFromParentChain(HWND treeHwnd) {
    if (treeHwnd == nullptr) {
        return nullptr;
    }

    void* treeObject = TreeObjectFromHwnd(treeHwnd);

    for (HWND hwnd = treeHwnd; hwnd != nullptr; hwnd = GetParent(hwnd)) {
        void* userData = reinterpret_cast<void*>(GetWindowLongPtr(hwnd, GWLP_USERDATA));
        if (userData == nullptr) {
            continue;
        }

        if (IsLiveBrowser(userData, treeHwnd)) {
            DebugLog::Print("browser lookup: parent hwnd=%p USERDATA -> browser=%p", hwnd,
                            userData);
            return userData;
        }

        if (void* fromController = BrowserFromController(userData, treeHwnd)) {
            DebugLog::Print("browser lookup: parent hwnd=%p controller -> browser=%p", hwnd,
                            fromController);
            return fromController;
        }

        if (treeObject != nullptr && ReadTreeControlRaw(userData) == treeObject &&
            IsLiveBrowser(userData, treeHwnd)) {
            DebugLog::Print("browser lookup: parent hwnd=%p owns tree object %p", hwnd, userData);
            return userData;
        }
    }

    return nullptr;
}

struct BrowserSearch {
    HWND treeHwnd = nullptr;
};

BOOL CALLBACK FindHierarchyTreeRecursive(HWND hwnd, LPARAM lp) {
    auto* search = reinterpret_cast<BrowserSearch*>(lp);
    if (search == nullptr || search->treeHwnd != nullptr) {
        return FALSE;
    }

    if (GetDlgCtrlID(hwnd) == kHierarchyTreeDlgId) {
        search->treeHwnd = hwnd;
        return FALSE;
    }

    EnumChildWindows(hwnd, FindHierarchyTreeRecursive, lp);
    return search->treeHwnd == nullptr;
}

BOOL CALLBACK FindZModelerTopLevelForTree(HWND hwnd, LPARAM lp) {
    if (!IsWindowVisible(hwnd)) {
        return TRUE;
    }

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) {
        return TRUE;
    }

    EnumChildWindows(hwnd, FindHierarchyTreeRecursive, lp);
    auto* search = reinterpret_cast<BrowserSearch*>(lp);
    return (search == nullptr || search->treeHwnd == nullptr) ? TRUE : FALSE;
}

HWND FindHierarchyTreeHwnd() {
    BrowserSearch search;
    EnumWindows(FindZModelerTopLevelForTree, reinterpret_cast<LPARAM>(&search));
    return search.treeHwnd;
}

void* GetNodesBrowser(HWND* outTreeHwnd) {
    HWND treeHwnd = FindHierarchyTreeHwnd();
    if (outTreeHwnd != nullptr) {
        *outTreeHwnd = treeHwnd;
    }

    if (g_cachedBrowser != nullptr && g_cachedTreeHwnd == treeHwnd &&
        IsLiveBrowser(g_cachedBrowser, treeHwnd)) {
        return g_cachedBrowser;
    }

    void* browser = nullptr;

    if (void* singleton = ReadRawSingleton()) {
        if (IsLiveBrowser(singleton, treeHwnd)) {
            DebugLog::Print("browser lookup: singleton %p (treeHwnd=%p)", singleton, treeHwnd);
            browser = singleton;
        }
    }

    if (browser == nullptr && treeHwnd != nullptr) {
        browser = FindBrowserFromParentChain(treeHwnd);
    }

    if (browser == nullptr) {
        DebugLog::Print("browser lookup: unresolved (treeHwnd=%p)", treeHwnd);
        g_cachedBrowser = nullptr;
        g_cachedTreeHwnd = nullptr;
        return nullptr;
    }

    g_cachedBrowser = browser;
    g_cachedTreeHwnd = treeHwnd;
    return browser;
}

bool IsMapNodeNil(void* node) {
    return node == nullptr ||
           *reinterpret_cast<unsigned char*>(reinterpret_cast<char*>(node) + kMapNodeIsNil) != 0;
}

void* MapTreeSuccessor(void* head, void* node) {
    char* n = reinterpret_cast<char*>(node);

    void* right = *reinterpret_cast<void**>(n + kMapNodeRight);
    if (!IsMapNodeNil(right)) {
        void* p = right;
        while (!IsMapNodeNil(*reinterpret_cast<void**>(p))) {
            p = *reinterpret_cast<void**>(p);
        }
        return p;
    }

    void* parent = *reinterpret_cast<void**>(n + kMapNodeParent);
    void* cur = node;
    while (parent != head &&
           cur == *reinterpret_cast<void**>(reinterpret_cast<char*>(parent) + kMapNodeRight)) {
        cur = parent;
        parent = *reinterpret_cast<void**>(reinterpret_cast<char*>(parent) + kMapNodeParent);
    }
    return parent;
}

// FUN_180007970 — map<INode*, int> at browser+0x338: key @ +0x20, treeIndex @ +0x28.
bool FindTreeIndexByNode(void* browser, scene::INode* node, int* outTreeIndex) {
    if (browser == nullptr || node == nullptr || outTreeIndex == nullptr) {
        return false;
    }

    __try {
        void* head = *reinterpret_cast<void**>(
            reinterpret_cast<char*>(browser) + kBrowserOffsetMapRoot);
        if (head == nullptr) {
            return false;
        }

        void* cursor = *reinterpret_cast<void**>(reinterpret_cast<char*>(head) + kMapNodeLeft);
        while (cursor != head) {
            void* mapped = *reinterpret_cast<void**>(
                reinterpret_cast<char*>(cursor) + kMapNodeKeyINode);
            if (mapped == node) {
                *outTreeIndex = *reinterpret_cast<int*>(
                    reinterpret_cast<char*>(cursor) + kMapNodeTreeIndex);
                return true;
            }
            cursor = MapTreeSuccessor(head, cursor);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }

    return false;
}

bool NodeHasName(scene::INode* node, const char* expectedName) {
    if (node == nullptr || expectedName == nullptr || expectedName[0] == '\0') {
        return false;
    }
    ZString name;
    if (core::getINamedTitle(reinterpret_cast<ZUnknown*>(node), name) != ZR_OK) {
        return false;
    }
    return std::strcmp(static_cast<const char*>(name), expectedName) == 0;
}

void SetTreeRowLabelUnsafe(void* tree, int treeIndex, ZString* label) {
    if (tree == nullptr || label == nullptr) {
        return;
    }
    __try {
        vtable_call<Fn_SetTreeRowLabel>(tree, 0xe0)(tree, treeIndex, label);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DebugLog::Print("browser refresh: ITreeControl+0xE0 SEH index=%d", treeIndex);
    }
}

void SetTreeRowLabel(void* browser, int treeIndex, const char* name) {
    void* tree = ReadTreeControlRaw(browser);
    if (tree == nullptr || name == nullptr) {
        return;
    }

    ZString label(name);
    SetTreeRowLabelUnsafe(tree, treeIndex, &label);
}

void MarkBrowserDirty(void* browser) {
    HMODULE nodesSvc = GetNodesServiceModule();
    if (nodesSvc == nullptr || browser == nullptr) {
        return;
    }

    __try {
        auto fn = reinterpret_cast<Fn_MarkBrowserDirty>(
            reinterpret_cast<uintptr_t>(nodesSvc) + kBrowserMarkDirtyRva);
        fn(browser, 1);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DebugLog::Print("browser refresh: MarkBrowserDirty SEH");
    }

    HWND hwnd = ReadHwndField(browser, kBrowserOffsetHwnd);
    if (hwnd == nullptr) {
        hwnd = ReadHwndField(browser, kBrowserOffsetDockerHwnd);
    }
    if (hwnd != nullptr) {
        InvalidateRect(hwnd, nullptr, TRUE);
    }
}

void RefreshNodesBrowserUiImpl(const std::vector<RenamedNodeEntry>* entries) {
    if (entries == nullptr || entries->empty()) {
        return;
    }

    HWND treeHwnd = nullptr;
    void* browser = GetNodesBrowser(&treeHwnd);
    if (browser == nullptr) {
        DebugLog::Print("browser refresh: skipped — no CNodesBrowser*");
        return;
    }

    DebugLog::Print(
        "browser refresh: begin %d label(s), tid=%lu, browser=%p treeHwnd=%p",
        static_cast<int>(entries->size()), GetCurrentThreadId(), browser, treeHwnd);

    int updated = 0;
    for (const RenamedNodeEntry& entry : *entries) {
        if (entry.node == nullptr || entry.newName[0] == '\0') {
            continue;
        }

        int treeIndex = -1;
        if (!FindTreeIndexByNode(browser, entry.node, &treeIndex)) {
            DebugLog::Print("  tree: node=%p name=\"%s\" — no map entry", entry.node,
                            entry.newName);
            continue;
        }

        CrashTrace::SetStep(Diag::Step::S20);
        SetTreeRowLabel(browser, treeIndex, entry.newName);
        CrashTrace::StepDone(Diag::Step::S20);
        DebugLog::Print("  tree: +0xE0 index=%d name=\"%s\"", treeIndex, entry.newName);
        ++updated;
    }

    if (updated > 0) {
        CrashTrace::SetStep(Diag::Step::S21);
        MarkBrowserDirty(browser);
        CrashTrace::StepDone(Diag::Step::S21);
        DebugLog::Print("browser refresh: updated %d hierarchy row(s)", updated);
    } else {
        DebugLog::Print("browser refresh: no hierarchy rows matched");
    }
}

struct RefreshCtx {
    const std::vector<RenamedNodeEntry>* entries;
};

void InvokeRefreshImpl(void* raw) {
    auto* refresh = static_cast<RefreshCtx*>(raw);
    if (refresh != nullptr) {
        RefreshNodesBrowserUiImpl(refresh->entries);
    }
}

void RefreshNodesBrowserUiSafe(void* raw) {
    __try {
        InvokeRefreshImpl(raw);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        DebugLog::Print("browser refresh: SEH — skipped (code=0x%08lx)",
                        static_cast<unsigned long>(GetExceptionCode()));
    }
}

} // namespace

void RefreshNodesBrowserUi(core::IProcParams* /*ctx*/,
                           const std::vector<RenamedNodeEntry>& renamed) {
    if (renamed.empty()) {
        return;
    }

    RefreshCtx refresh{&renamed};

    HWND treeHwnd = nullptr;
    void* browser = GetNodesBrowser(&treeHwnd);

    HWND dispatchHwnd = treeHwnd;
    if (browser != nullptr) {
        const HWND browserDlg = ReadHwndField(browser, kBrowserOffsetHwnd);
        if (browserDlg != nullptr) {
            dispatchHwnd = browserDlg;
        } else {
            const HWND dockerDlg = ReadHwndField(browser, kBrowserOffsetDockerHwnd);
            if (dockerDlg != nullptr) {
                dispatchHwnd = dockerDlg;
            }
        }
    }

    if (dispatchHwnd != nullptr) {
        if (IsOnZModelerUiDispatchThread()) {
            RunOnWindowUiThreadStrict(dispatchHwnd, RefreshNodesBrowserUiSafe, &refresh);
        } else {
            RunOnWindowUiThread(dispatchHwnd, RefreshNodesBrowserUiSafe, &refresh);
        }
        return;
    }

    DebugLog::Print("browser refresh: no UI hwnd — running inline on tid=%lu",
                    GetCurrentThreadId());
    RefreshNodesBrowserUiSafe(&refresh);
}
