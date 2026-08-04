// zm_types.h
//
// Minimal, hand-written "stand-in" declarations for a handful of ZModeler
// classes/functions. ZModeler does not ship a public SDK, so there is no
// real header to include. Instead we declare JUST ENOUGH for the C++
// compiler to generate the exact same mangled (decorated) names that
// already exist inside ZModeler3.exe. The linker then wires our calls
// straight to ZModeler's own code, using the import library we built from
// ZModeler3.exe's own export table (see lib/ZModeler3.def).
//
// This is not guesswork: every function declared here was confirmed to
// exist, with this exact signature, in ZModeler3.exe's export table
// (checked with `dumpbin /exports ZModeler3.exe`).

#pragma once
#include <cstdint>
#include <cstddef>

// ZModeler's own return-code type. 1 means success; anything else is some
// kind of failure/"not supported" code. We only ever check "== 1", so the
// exact meaning of the other numbers doesn't matter to us.
//
// This MUST be a real `enum` (not a typedef/using-alias for int) so that
// the C++ compiler mangles function names that return it exactly the same
// way ZModeler's own compiler did — that's what lets the linker match our
// calls to ZModeler's real, exported functions.
enum ZRESULT {
    ZR_OK = 1,
};

// Common failure codes, used with an explicit cast since they don't fit
// as named enumerators of ZRESULT (see note above about matching ZModeler's
// plain "enum ZRESULT { ... }" declaration).
constexpr uint32_t ZR_NOT_FOUND = 2;
constexpr uint32_t ZR_NOT_IMPLEMENTED = 0x80000005; // ZModeler's own "not implemented" code

// Forward declarations only. We never need to know what's inside these
// classes — we only ever hold pointers to them and hand them to ZModeler's
// own functions, which know how to use them.
class ZUnknown;
namespace core {
    class IProcParams;
    class INamed;
    class IModeler;
}
namespace scene {
    class INode;
    class IGroupNode;
    class ITransformable;
    class IDummyNode;
}

// ---------------------------------------------------------------------
// ZString - ZModeler's own string class. It has a real, exported
// constructor/destructor/etc. in ZModeler3.exe, so we declare it here
// exactly as ZModeler declares it, and the linker connects our calls to
// ZModeler's real, working implementation. We never touch its internals.
// ---------------------------------------------------------------------
class ZString {
public:
    ZString();
    ZString(const char* text);
    ZString(const ZString& other);
    ~ZString();

    ZString& operator=(const ZString& other);
    ZString& operator=(const char* text);
    bool operator==(const ZString& other) const;

    // Lets you use a ZString anywhere a "const char*" is expected.
    operator const char*() const;

private:
    // We don't know (or need to know) ZString's private fields. This is
    // just a block of memory big enough for ZModeler's real constructor to
    // use — sized generously above what we observed (32 bytes) so there's
    // no risk of it being too small.
    unsigned char reserved_[48];
};

class ZBlackBox;

// ---------------------------------------------------------------------
// Renaming and undo support (free functions, exported by ZModeler3.exe)
// ---------------------------------------------------------------------
namespace core {

    // Renames any ZModeler object that has a name (nodes, materials, etc).
    ZRESULT setINamedTitle(ZUnknown* target, const char* newName);
    ZRESULT getINamedTitle(ZUnknown* target, ZString& out);

    namespace undo {
        enum eCommonUndo : int {
            ChangeParent           = 0xc,
            RemoveNodeToAddToGroup = 0xb,
            ReplaceNodeWithDummy   = 0xd,
            AddNode                = 10,
            AddGroupElement        = 0x97,
        };

        // Wraps a batch of changes so the user can undo them with one Ctrl+Z.
        ZRESULT beginUndoBranch(const char* label);
        ZRESULT commitUndoBranch();

        // Records a single node-rename for undo purposes.
        ZRESULT undoNamingOperation(const char* label, core::IProcParams* ctx, core::INamed* named);

        ZRESULT undoDummyNode(const char* label, core::IProcParams* ctx,
                              scene::IDummyNode* dummy);

        ZRESULT undoGroupNode(const char* label, eCommonUndo kind, core::IProcParams* ctx,
                              scene::IGroupNode* group, scene::INode* child);

        ZRESULT undoNodeOperation(const char* label, eCommonUndo kind, core::IProcParams* ctx,
                                  scene::INode* node);

        ZRESULT undoTransformOperation(const char* label, core::IProcParams* ctx,
                                       scene::ITransformable* transformable);

        ZRESULT createCommonUndo(eCommonUndo kind, const char* label, ::ZBlackBox* box);
    }

} // namespace core

namespace core::ui::controls {

    class IUserDefinedOptions;
    ZRESULT copyUserDefinedOptions(IUserDefinedOptions* src, IUserDefinedOptions* dst);

} // namespace core::ui::controls

// Undo payload used by createCommonUndo (DisplayTools convert-to-dummy path).
class ZBlackBox {
public:
    ZBlackBox();
    ~ZBlackBox();
    void addUnknown(ZUnknown* obj);

private:
    unsigned char reserved_[512];
};

// Minimal ZColor stub for IDummyNode display reads/writes.
class ZColor {
public:
    ZColor();
    ~ZColor();

private:
    unsigned char reserved_[16];
};

namespace core {

enum eAxis : int {
    eAxis_X = 0,
    eAxis_Y = 1,
    eAxis_Z = 2,
};

enum eLevel : int {
    eLevel_Default = 0,
};

} // namespace core

// ZAngle is a single float (radians). ZAngle(float) stores the value as-is;
// ZMatrix::rotate uses sin/cos on that float directly.
class ZAngle {
public:
    explicit ZAngle(float radians);

private:
    float radians_;
};

// ZMatrix is 4x4 floats (0x40 bytes) in ZModeler3.exe.
class ZMatrix;

// ZPoint3D is 3 floats (0x0C bytes) in ZModeler3.exe.
class ZPoint3D {
public:
    ZPoint3D();
    ~ZPoint3D();
    ZPoint3D& operator=(const ZPoint3D& other);
    ZPoint3D& operator+=(const ZPoint3D& other);
    ZPoint3D operator-() const;

private:
    float x_;
    float y_;
    float z_;
};

ZPoint3D operator*(const ZPoint3D& point, const ZMatrix& matrix);

class ZMatrix {
public:
    ZMatrix();
    ZMatrix(const ZMatrix& other);
    ~ZMatrix();
    ZMatrix& operator=(const ZMatrix& other);
    ZMatrix operator*(const ZMatrix& other) const;
    ZMatrix& operator*=(const ZMatrix& other);
    void rotate(core::eAxis axis, ZAngle angle);
    void noTranslation();
    void noRotation();
    void noScale();
    void invert();
    void getTranslation(ZPoint3D& out) const;
    void setTranslation(ZPoint3D translation);

private:
    float m_[4][4];
};

namespace core::tools {

ZRESULT backupModifyTransform(const char* undoName, scene::INode** nodes, long count, eLevel level,
                              bool fromSet, bool includeChildren, bool skipChildren,
                              bool geometryFlag);

} // namespace core::tools

namespace scene {

    ZRESULT getITransformableMatrix(ZUnknown* node, ZMatrix& matrix);
    ZRESULT setITransformableMatrix(ZUnknown* node, ZMatrix& matrix);
    void getNodeToWorldTransform(INode* node, ZMatrix& matrix);
    void getWorldToNodeTransform(INode* node, ZMatrix& matrix);

} // namespace scene

// ---------------------------------------------------------------------
// scene::CSubsetIterator - walks the currently selected nodes, in the same
// order ZModeler's own built-in tools see them (top-to-bottom of the
// Nodes Browser for a shift-click range). This is the same class used by
// ZModeler's own "Copy" tool.
// ---------------------------------------------------------------------
namespace scene {

    class CSubsetIterator {
    public:
        CSubsetIterator();
        virtual ~CSubsetIterator(); // ZModeler declares this destructor virtual

        // Point this iterator at the current tool context's selection.
        ZRESULT initialize(core::IProcParams* ctx, bool rebuildSelection);

        // Move to the next selected node. Returns true while there is one.
        bool next();

        // Build subset from an explicit node array (used by rescaleNodes / per-node tools).
        ZRESULT initializeFromSet(scene::INode** nodes, long count, bool filter, core::eLevel level);

        // Get the node the iterator is currently pointing at.
        ZRESULT getNode(scene::INode** outNode);

    private:
        // Same idea as ZString: we don't know CSubsetIterator's private
        // fields, so we just reserve extra space for ZModeler's real
        // constructor to use. Ghidra's stack analysis showed ~184 bytes
        // for one of these; 256 gives a safe margin.
        unsigned char reserved_[256];
    };

} // namespace scene

// ---------------------------------------------------------------------
// The running ZModeler application object. We don't have (or need) its
// full interface — we only ever call one function through its vtable
// (see vtable_call below), to ask it for the "module registrar".
//
// __declspec(dllimport) tells the compiler this variable actually lives
// inside ZModeler3.exe, not in our own DLL, so it should read it through
// the import table instead of expecting a local definition.
// ---------------------------------------------------------------------
extern __declspec(dllimport) core::IModeler* g_pZModeler33x_dx11_x64;

namespace core::events {
    // Dispatches event 0x34 / slot 3 → triggers CNodesBrowser::FUN_180017d90
    // (ISceneEventHandler_nameChanged), which compares the tree-row label to the
    // node's current INamed title and updates ITreeControl+0xE0 if they differ.
    // Must be called once per node, after setINamedTitle, to make the Hierarchy
    // sidebar label refresh.  flags = 0 is sufficient.
    //
    // Mangled export: ?sceneNodeChange@events@core@@YA?AW4ZRESULT@@PEAVINode@scene@@K@Z
    ZRESULT sceneNodeChange(scene::INode* node, unsigned long flags);

    // Dispatches event 0x34 / slot 8 — refreshes viewports / overall scene UI.
    // Call once after all per-node sceneNodeChange calls are done.
    ZRESULT sceneOveralChanges(bool refreshViewports, bool refreshScene);
}

// Creates a ZModeler object by class name (routes through the module registrar).
// Used to instantiate built-in tools such as core::tools::CCopyTool.
ZRESULT createSharedClass(const char* className, const char* interfaceName, void** out,
                          ZUnknown* parent);

// Ask the running ZModeler app for the current tool/scene context object.
// Toolbar tools receive this from the dispatcher; our Structure-tab button
// fetches it the same way (IModeler vtable slot +0x68).
core::IProcParams* GetCurrentProcParams();
void ReleaseProcParams(core::IProcParams* params);

// ---------------------------------------------------------------------
// Small helper for calling into ZModeler objects we DON'T have a full
// class declaration for (the host application object, its registrar, and
// our own hand-built objects below). ZModeler's internal objects all work
// like simple hand-rolled COM: the first 8 bytes of the object is a
// pointer to a "vtable" (an array of function pointers), and calling
// "function number N" means reading the pointer at byte offset N*8 in
// that array and calling it.
//
// Example: to call "the function at vtable slot 0x28" on object `obj`:
//     using Fn = ZRESULT(*)(void* self, void** out);
//     vtable_call<Fn>(obj, 0x28)(obj, &out);
// ---------------------------------------------------------------------
template <typename FnPtr>
inline FnPtr vtable_call(void* obj, size_t byteOffset) {
    void* vtable = *reinterpret_cast<void**>(obj);
    void* slot = *reinterpret_cast<void**>(reinterpret_cast<char*>(vtable) + byteOffset);
    return reinterpret_cast<FnPtr>(slot);
}
