#pragma once

#include <stddef.h>
#include <stdint.h>

// ExistOS Datum R9 — Lightweight Atomic Dual-Gen Session Snapshot ("S9V1").
// Reuses CalcStorage (#Calc1 CRC32 dual-gen alternation on /session1.dat &
// /session2.dat) with strict heap/CAS-buffer staging so UI_Task stack stays
// < 128 B well inside its 4 KiB ceiling.

namespace datum_session {

enum class AppId : uint8_t {
    Desktop = 0,
    Calc    = 1,
    Python  = 2,
    Plot3D  = 3,
    Data    = 4,
    Solver  = 5,
    Matrix  = 6,
    Systems = 7,
    Prob    = 8,
    Ref     = 9,
    Plot2D  = 10,
    Sheet   = 11,
};

enum class Tag : uint8_t {
    CalcDraft    = 0x01,
    Plot2DState  = 0x02,
    Plot3DState  = 0x03,
    PythonState  = 0x04,
    WorkbenchMin = 0x05,
    DataMeta     = 0x06,
    GraphRegistry= 0x07,
    SheetRef     = 0x08,
};

// Maximum serialized payload bytes (excludes #Calc1 26-byte header).
static constexpr size_t kBasePayloadBytes = 6144U;
static constexpr size_t kMaxPayloadBytes = 16384U; // upper bound only: graph extensions use sparse staging
bool hasPendingGraph();
bool hasPendingPython();
// Optional quick-plot role in the four previously zero/ignored S9V1
// header bytes. It is bound to the accompanying native and graph records;
// old readers ignore it and their next save naturally clears the role.
uint16_t pendingGraphQuickId();

// Domain capture/restore callback interface.
// Each app (3D Plot, Python, Calc/Plot2D/Data/Workbench) registers a tiny
// capture/apply hook or provides a direct struct so CalcSession has zero
// compile-time coupling to heavy app headers.
struct Writer {
    uint8_t *buf;
    size_t cap;
    size_t pos;
    bool overflow;

    bool writeTag(Tag tag, const void *data, uint16_t len);
    bool beginTag(Tag tag, size_t &lenOffset);
    bool endTag(size_t lenOffset);
    bool putU8(uint8_t v);
    bool putU16(uint16_t v);
    bool putI16(int16_t v);
    bool putU32(uint32_t v);
    bool putU64(uint64_t v);
    bool putF64(double v);
    bool putStr8(const char *s, size_t maxLen);
    bool putStr16(const char *s, size_t maxLen);
};

struct Reader {
    const uint8_t *buf;
    size_t len;
    size_t pos;

    bool has(size_t n) const { return pos <= len && n <= len - pos; }
    bool getU8(uint8_t &v);
    bool getU16(uint16_t &v);
    bool getI16(int16_t &v);
    bool getU32(uint32_t &v);
    bool getU64(uint64_t &v);
    bool getF64(double &v);
    bool getStr8(char *dst, size_t dstCap);
    bool getStr16(char *dst, size_t dstCap);
};

// Compact 3D Surface snapshot record (Tag 0x03 PLOT3D_STATE).
struct Plot3DState {
    uint8_t flags;      // bit0=wire, bit1=section, bit2=alongY, bit3=trace
    uint8_t span;
    uint8_t savedSpan;
    int8_t  demo;
    int8_t  azimuth;
    int8_t  elevation;
    int8_t  zoom;
    uint8_t col;
    uint8_t row;
    char    expr[96];
    char    savedUser[96];
    // An optional, versioned tail after the original compatible fields.
    // Older readers see only the committed surface. A draft may be empty.
    uint8_t editFlags;  // bit0=editing, bit1=replace selection
    uint8_t caret;
    char    draft[96];
    uint8_t generated[12];  // one bit per draft byte
    // Alternate tail for an explicit, unfinished non-editor range/demo
    // job. Uses draft[] as the pending expression; editor and job tails
    // are mutually exclusive. The earlier compatible prefix stays valid.
    uint8_t pendingSpan;
    int8_t pendingDemo;
};

// Boot route returned by CalcSessionTryBootRestore().
struct BootRoute {
    bool valid;
    AppId activeApp;
    uint8_t activeSub;
};

// Domain hook registered by subsystems (Calc/Plot2D/Data/Workbench, Python, 3D).
// captureFn appends 0..N TLV records into Writer; returns true if anything
// meaningful was appended.
using CaptureFn = bool (*)(Writer &w);
// flushDirtyFn flushes any companion persistent stores (e.g. LabBook LDT2)
// before session write; returns true if clean or flush succeeded.
using FlushFn = bool (*)();

// Register hooks (fixed tiny static table, 0 heap).
void registerCapture(unsigned slot, CaptureFn cap, FlushFn flush = nullptr);

// Built-in hook slots (keep distinct so domains never overwrite each other).
static constexpr unsigned kSlotCalc   = 0;
static constexpr unsigned kSlotPlot3D = 1;
static constexpr unsigned kSlotPython = 2;
static constexpr unsigned kSlotSheet = 3;

// Track active app & sub-page (called by UICore / apps on launch/return).
void setActiveApp(AppId app, uint8_t sub = 0);
AppId activeApp();
uint8_t activeSub();

// Save full atomic dual-gen session snapshot prior to power-off.
// - Flushes registered dirty companion stores first.
// - Writes /session1.dat or /session2.dat only if changed (CalcStorage dedup).
// - Returns true if clean or saved cleanly; false ONLY on disk-full / I/O error.
// - Never allocates large stack frames (< 128 B local stack).
bool saveBeforePowerOff(bool isAutoOff);

// Load newest CRC32-valid /session{1,2}.dat at boot (skipped if safeBypass=true).
// Streams independent TLV allocations for lazy per-app consumption after CRC.
bool tryBootRestore(BootRoute &out, bool safeBypass);

// True if a boot restore occurred and the toast has not been consumed yet.
bool takeRestoredNotice();

// Consume a specific TLV tag from the pending boot restore records.
// Copies raw tag bytes (or invokes callback with Reader over tag payload) and
// marks that tag consumed. Releases each successfully consumed record, except
// the native graph companion still needed to validate a pending quick role.
bool takePendingTag(Tag tag, bool (*apply)(Reader &r, void *ctx), void *ctx);

// Versioned 0x05 subrecords are consumed only when the workspace actually opens.
// A cold Calc/Data/Python launch does not allocate desks for unopened work.
bool pendingWorkbenchPart(unsigned route, Reader &out);
void usedWorkbenchPart(unsigned route);

// Discard any unconsumed pending restore records.
void clearPendingRestore();

// Helper encoders/decoders for Plot3DState (also host-unit-testable).
bool encodePlot3D(Writer &w, const Plot3DState &s);
bool decodePlot3D(Reader &r, Plot3DState &s);

// Low-level pure-memory TLV envelope helpers (used by both firmware and host tests).
bool encodeEnvelopeHeader(uint8_t *buf, size_t cap, uint16_t flags, AppId app, uint8_t sub);
bool parseEnvelopeHeader(const uint8_t *buf, size_t len, uint16_t &flags, AppId &app, uint8_t &sub);
bool findTagInEnvelope(const uint8_t *buf, size_t len, Tag target,
                       const uint8_t *&valOut, uint16_t &valLenOut);

} // namespace datum_session
