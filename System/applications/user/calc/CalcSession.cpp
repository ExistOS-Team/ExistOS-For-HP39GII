#include "CalcSession.h"
#ifndef DATUM_SESSION_HOST_TEST
#include "CalcStorage.h"
#include "SystemFs.h"
#include "SystemUI.h"
#include "SystemConfig.h"
extern "C" {
void *SystemTryBorrowCasBuffer(size_t bytes);
void SystemReleaseCasStack(void);
size_t CalcGraphSaveAllowance();
uint16_t CalcGraphQuickId();
}
#endif

#include <stdlib.h>
#include <new>
#include <string.h>

namespace datum_session {

namespace {

static constexpr uint8_t kMagic[4] = {'S', '9', 'V', '1'};
static constexpr size_t kHeaderBytes = 12U;
static constexpr unsigned kMaxSlots = 4U;

#ifndef DATUM_SESSION_HOST_TEST
static constexpr CalcStoragePaths kSessionPaths = {
    "/session1.dat",
    "/session2.dat",
    nullptr // strict checksummed #Calc1 snapshots only
};
#endif

struct HookSlot {
    CaptureFn capture;
    FlushFn flush;
};

static HookSlot g_hooks[kMaxSlots]{};
static AppId g_activeApp = AppId::Desktop;
static uint8_t g_activeSub = 0U;

// Each independently owned TLV is streamed directly into its final lazy
// restore allocation while CalcStorage verifies the selected generation.
// No second envelope, realloc/copy peak, or borrowed CAS storage survives
// boot. Publication of remainingMask is deferred until CRC + close succeed.
struct PendingRecords {
    uint16_t storedMask, quickId, quickExpected;
    bool quickChecked;
    uint16_t lengths[16];
    uint8_t *records[16];
};
// The ordinary/no-session UI holds only the lazy owner and current flags.
// Allocate the per-record index when a usable record first arrives, never
// as permanent static RAM. The owner survives exactly as long as a record.
struct PendingState {
    PendingRecords *index;
    uint16_t remainingMask;
    bool noticePending;
    uint8_t workUsed; // bits 2/4/6: solver, systems, reference
};
#ifdef __arm__
static_assert(sizeof(PendingState)==8,"compact lazy session owner");
#endif

static PendingState g_pending{};

// Combined transient I/O staging block — NEVER placed on UI_Task's 4 KiB stack!
#ifndef DATUM_SESSION_HOST_TEST
struct SessionIoBlock {
    FIL file;
    char scratch[256];
    uint8_t *payload(){return reinterpret_cast<uint8_t*>(this+1);} // storage immediately after the header
};

static_assert(alignof(SessionIoBlock) <= 8U, "SessionIoBlock fits 8-byte CAS lease");

static SessionIoBlock *acquireIoBlock(bool &fromCasLease, size_t cap) {
    const size_t raw = sizeof(SessionIoBlock) + cap;
    const size_t bytes = (raw + 7U) & ~(size_t)7U;
    fromCasLease = false;
    if (bytes < raw) return nullptr;
    void *p = SystemTryBorrowCasBuffer(bytes);
    if (p) {
        if ((reinterpret_cast<uintptr_t>(p) & 7U) == 0U) {
            fromCasLease = true;
            return static_cast<SessionIoBlock *>(p);
        }
        SystemReleaseCasStack();
    }
    p = malloc(bytes);
    return static_cast<SessionIoBlock *>(p);
}

static void releaseIoBlock(SessionIoBlock *io, bool fromCasLease) {
    if (!io) return;
    if (fromCasLease) SystemReleaseCasStack();
    else free(io);
}
#endif

static inline void putLe16(uint8_t *p, uint16_t v) {
    p[0] = uint8_t(v & 0xFFU);
    p[1] = uint8_t((v >> 8) & 0xFFU);
}

static inline uint16_t getLe16(const uint8_t *p) {
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}

static inline void putLe32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4U; ++i) p[i] = uint8_t((v >> (8U * i)) & 0xFFU);
}

static inline uint32_t getLe32(const uint8_t *p) {
    uint32_t v = 0U;
    for (unsigned i = 0; i < 4U; ++i) v |= uint32_t(p[i]) << (8U * i);
    return v;
}

#ifndef DATUM_SESSION_HOST_TEST
static uint16_t scanTagMask(const uint8_t *buf, size_t len) {
    uint16_t mask = 0U;
    size_t off = kHeaderBytes;
    while (off + 3U <= len) {
        const uint8_t tag = buf[off];
        const uint16_t tlen = getLe16(buf + off + 1U);
        off += 3U;
        if (tlen > len - off) return 0U; // corrupt TLV length
        if (tag >= 1U && tag <= 16U) mask |= uint16_t(1U << (tag - 1U));
        off += tlen;
    }
    return (off == len) ? mask : 0U;
}
#endif

} // namespace

// ============================================================================
// Writer / Reader Primitives
// ============================================================================

bool Writer::putU8(uint8_t v) {
    if (overflow || pos >= cap) { overflow = true; return false; }
    buf[pos++] = v;
    return true;
}

bool Writer::putU16(uint16_t v) {
    if (overflow || cap - pos < 2U) { overflow = true; return false; }
    putLe16(buf + pos, v);
    pos += 2U;
    return true;
}

bool Writer::putI16(int16_t v) {
    return putU16(static_cast<uint16_t>(v));
}

bool Writer::putU32(uint32_t v) {
    if (overflow || cap - pos < 4U) { overflow = true; return false; }
    putLe32(buf + pos, v);
    pos += 4U;
    return true;
}

bool Writer::putU64(uint64_t v) {
    if (overflow || cap - pos < 8U) { overflow = true; return false; }
    for (unsigned i = 0; i < 8U; ++i) buf[pos + i] = uint8_t((v >> (8U * i)) & 0xFFU);
    pos += 8U;
    return true;
}

bool Writer::putF64(double v) {
    uint64_t bits = 0U;
    memcpy(&bits, &v, sizeof(bits));
    return putU64(bits);
}

bool Writer::putStr8(const char *s, size_t maxLen) {
    if (!s) s = "";
    size_t n = strlen(s);
    if (n > maxLen) n = maxLen;
    if (n > 255U) n = 255U;
    if (overflow || cap - pos < 1U + n) { overflow = true; return false; }
    buf[pos++] = uint8_t(n);
    if (n) { memcpy(buf + pos, s, n); pos += n; }
    return true;
}

bool Writer::putStr16(const char *s, size_t maxLen) {
    if (!s) s = "";
    size_t n = strlen(s);
    if (n > maxLen) n = maxLen;
    if (n > 65535U) n = 65535U;
    if (overflow || cap - pos < 2U + n) { overflow = true; return false; }
    putLe16(buf + pos, uint16_t(n));
    pos += 2U;
    if (n) { memcpy(buf + pos, s, n); pos += n; }
    return true;
}

bool Writer::beginTag(Tag tag, size_t &lenOffset) {
    if (overflow || cap - pos < 3U) { overflow = true; return false; }
    buf[pos++] = static_cast<uint8_t>(tag);
    lenOffset = pos;
    buf[pos++] = 0U;
    buf[pos++] = 0U;
    return true;
}

bool Writer::endTag(size_t lenOffset) {
    if (overflow || lenOffset + 2U > pos) return false;
    const size_t body = pos - (lenOffset + 2U);
    if (body > 65535U) { overflow = true; return false; }
    putLe16(buf + lenOffset, uint16_t(body));
    return true;
}

bool Writer::writeTag(Tag tag, const void *data, uint16_t len) {
    if (overflow || cap - pos < 3U + size_t(len)) { overflow = true; return false; }
    buf[pos++] = static_cast<uint8_t>(tag);
    putLe16(buf + pos, len);
    pos += 2U;
    if (len && data) { memcpy(buf + pos, data, len); pos += len; }
    return true;
}

bool Reader::getU8(uint8_t &v) {
    if (!has(1U)) return false;
    v = buf[pos++];
    return true;
}

bool Reader::getU16(uint16_t &v) {
    if (!has(2U)) return false;
    v = getLe16(buf + pos);
    pos += 2U;
    return true;
}

bool Reader::getI16(int16_t &v) {
    uint16_t u = 0U;
    if (!getU16(u)) return false;
    v = static_cast<int16_t>(u);
    return true;
}

bool Reader::getU32(uint32_t &v) {
    if (!has(4U)) return false;
    v = getLe32(buf + pos);
    pos += 4U;
    return true;
}

bool Reader::getU64(uint64_t &v) {
    if (!has(8U)) return false;
    v = 0U;
    for (unsigned i = 0; i < 8U; ++i) v |= uint64_t(buf[pos + i]) << (8U * i);
    pos += 8U;
    return true;
}

bool Reader::getF64(double &v) {
    uint64_t bits = 0U;
    if (!getU64(bits)) return false;
    memcpy(&v, &bits, sizeof(v));
    return true;
}

bool Reader::getStr8(char *dst, size_t dstCap) {
    uint8_t n = 0U;
    if (!getU8(n) || !has(n) || !dst || dstCap == 0U) return false;
    const size_t copy = n < dstCap - 1U ? n : dstCap - 1U;
    if (copy) memcpy(dst, buf + pos, copy);
    dst[copy] = '\0';
    pos += n;
    return true;
}

bool Reader::getStr16(char *dst, size_t dstCap) {
    uint16_t n = 0U;
    if (!getU16(n) || !has(n) || !dst || dstCap == 0U) return false;
    const size_t copy = n < dstCap - 1U ? n : dstCap - 1U;
    if (copy) memcpy(dst, buf + pos, copy);
    dst[copy] = '\0';
    pos += n;
    return true;
}

// ============================================================================
// Pure Envelope & Domain Codecs
// ============================================================================

bool encodeEnvelopeHeader(uint8_t *buf, size_t cap, uint16_t flags, AppId app, uint8_t sub) {
    if (!buf || cap < kHeaderBytes) return false;
    memcpy(buf, kMagic, 4U);
    putLe16(buf + 4U, flags);
    buf[6U] = static_cast<uint8_t>(app);
    buf[7U] = sub;
    putLe32(buf + 8U, 0U);
    return true;
}

bool parseEnvelopeHeader(const uint8_t *buf, size_t len, uint16_t &flags, AppId &app, uint8_t &sub) {
    if (!buf || len < kHeaderBytes || memcmp(buf, kMagic, 4U) != 0) return false;
    flags = getLe16(buf + 4U);
    const uint8_t rawApp = buf[6U];
    if (rawApp > static_cast<uint8_t>(AppId::Sheet)) return false;
    app = static_cast<AppId>(rawApp);
    sub = buf[7U];
    return true;
}

bool findTagInEnvelope(const uint8_t *buf, size_t len, Tag target,
                       const uint8_t *&valOut, uint16_t &valLenOut) {
    valOut = nullptr;
    valLenOut = 0U;
    if (!buf || len < kHeaderBytes || memcmp(buf, kMagic, 4U) != 0) return false;
    size_t off = kHeaderBytes;
    const uint8_t want = static_cast<uint8_t>(target);
    while (off + 3U <= len) {
        const uint8_t tag = buf[off];
        const uint16_t tlen = getLe16(buf + off + 1U);
        off += 3U;
        if (tlen > len - off) return false;
        if (tag == want) {
            valOut = buf + off;
            valLenOut = tlen;
            return true;
        }
        off += tlen;
    }
    return false;
}

bool encodePlot3D(Writer &w, const Plot3DState &s) {
    size_t lenOff = 0U;
    if (!w.beginTag(Tag::Plot3DState, lenOff)) return false;
    bool ok = w.putU8(s.flags) &&
              w.putU8(s.span) &&
              w.putU8(s.savedSpan) &&
              w.putU8(static_cast<uint8_t>(s.demo)) &&
              w.putU8(static_cast<uint8_t>(s.azimuth)) &&
              w.putU8(static_cast<uint8_t>(s.elevation)) &&
              w.putU8(static_cast<uint8_t>(s.zoom)) &&
              w.putU8(s.col) &&
              w.putU8(s.row) &&
              w.putStr8(s.expr, sizeof(s.expr) - 1U) &&
              w.putStr8(s.savedUser, sizeof(s.savedUser) - 1U);
    if (ok && (s.editFlags & 1U)) {
        ok=w.putU8(0xD1U) && // optional editor-tail schema 1
           w.putU8(s.editFlags) && w.putU8(s.caret) &&
           w.putStr8(s.draft,sizeof(s.draft)-1U);
        for (uint8_t v : s.generated) if(ok) ok=w.putU8(v);
    } else if (ok && s.pendingSpan) {
        ok=w.putU8(0xD2U) && w.putU8(s.pendingSpan) &&
           w.putU8(static_cast<uint8_t>(s.pendingDemo)) &&
           w.putStr8(s.draft,sizeof(s.draft)-1U);
    }
    return ok && w.endTag(lenOff);
}

bool decodePlot3D(Reader &r, Plot3DState &s) {
    memset(&s, 0, sizeof(s));
    uint8_t demo = 0U, az = 0U, el = 0U, zm = 0U;
    if (!r.getU8(s.flags) || !r.getU8(s.span) || !r.getU8(s.savedSpan) ||
        !r.getU8(demo) || !r.getU8(az) || !r.getU8(el) || !r.getU8(zm) ||
        !r.getU8(s.col) || !r.getU8(s.row) ||
        !r.getStr8(s.expr, sizeof(s.expr)) ||
        !r.getStr8(s.savedUser, sizeof(s.savedUser))) {
        return false;
    }
    s.demo = static_cast<int8_t>(demo);
    s.azimuth = static_cast<int8_t>(az);
    s.elevation = static_cast<int8_t>(el);
    s.zoom = static_cast<int8_t>(zm);
    if (s.span != 1U && s.span != 2U && s.span != 4U && s.span != 8U && s.span != 16U) {
        s.span = 4U;
    }
    if (s.elevation < 1 || s.elevation > 5) s.elevation = 2;
    if (s.zoom < 2 || s.zoom > 8) s.zoom = 4;
    if (s.col >= 25U) s.col = 12U;
    if (s.row >= 25U) s.row = 12U;
    // A damaged/unknown optional tail may never invalidate the compatible
    // committed prefix. Validate the exact length and closer provenance.
    uint8_t schema=0,edit=0,caret=0;
    if (!r.getU8(schema)) return s.expr[0]!='\0';
    if (schema==0xD1U && r.getU8(edit) &&
        (edit==1U || edit==3U) && r.getU8(caret) && r.has(1U)) {
        const uint8_t n=r.buf[r.pos];
        if (n<sizeof(s.draft) && caret<=n &&
            r.len-r.pos==1U+n+sizeof(s.generated) &&
            r.getStr8(s.draft,sizeof(s.draft)) && strlen(s.draft)==n) {
            bool valid=true;
            for (uint8_t &v : s.generated) valid=r.getU8(v)&&valid;
            for (unsigned i=0; i<sizeof(s.draft); ++i)
                if ((s.generated[i/8U]&(1U<<(i%8U))) &&
                    (i>=n || s.draft[i]!=')')) valid=false;
            if (valid) { s.editFlags=edit; s.caret=caret; }
        }
    } else if (schema==0xD2U) {
        uint8_t span=0,demo=0;
        if (r.getU8(span) && (span==1 || span==2 || span==4 || span==8 || span==16) &&
            r.getU8(demo) && (demo<=5U || demo==255U) && r.has(1U)) {
            const uint8_t n=r.buf[r.pos];
            if (n && n<sizeof(s.draft) && r.len-r.pos==1U+n &&
                r.getStr8(s.draft,sizeof(s.draft)) && strlen(s.draft)==n) {
                s.pendingSpan=span;
                s.pendingDemo=static_cast<int8_t>(demo);
            }
        }
    }
    return s.expr[0] != '\0';
}

// ============================================================================
// Registration & Lifecycle
// ============================================================================

void registerCapture(unsigned slot, CaptureFn cap, FlushFn flush) {
    if (slot >= kMaxSlots) return;
    g_hooks[slot].capture = cap;
    g_hooks[slot].flush = flush;
}

void setActiveApp(AppId app, uint8_t sub) {
    g_activeApp = app;
    g_activeSub = sub;
}

AppId activeApp() { return g_activeApp; }
uint8_t activeSub() { return g_activeSub; }

static void releasePending(unsigned i) {
    auto *index=g_pending.index;
    if(!index||i>=16||!(index->storedMask&(1u<<i)))return;
    free(index->records[i]);index->records[i]=nullptr;
    index->lengths[i]=0;
    index->storedMask&=uint16_t(~(1u<<i));
}
static void releasePendingIndex(){
    if(!g_pending.index)return;
    for(unsigned i=0;i<16;++i)releasePending(i);
    free(g_pending.index);g_pending.index=nullptr;
}
void clearPendingRestore() {
    releasePendingIndex();
    g_pending.remainingMask=0;
    g_pending.noticePending=false;
    g_pending.workUsed=0;
}
static bool pendingTag(Tag tag,const uint8_t *&p,uint16_t &n){
    const unsigned t=unsigned(tag);const auto *index=g_pending.index;
    if(!index||!t||t>16||!(index->storedMask&(1u<<(t-1))))return false;
    p=index->records[t-1];n=index->lengths[t-1];return true;
}

bool takeRestoredNotice() {
    const bool had = g_pending.noticePending;
    g_pending.noticePending = false;
    return had;
}

static void dropPending(uint16_t bit) {
    g_pending.remainingMask &= uint16_t(~bit);
    constexpr uint16_t native=1u<<1,graph=1u<<6;
    // The optional quick role belongs to the exact native+registry pair.
    // A live Calc capture may replace native bytes before lazy graph restore;
    // save must still be able to compare that original native record.
    auto *index=g_pending.index;
    if(bit!=native || !(g_pending.remainingMask&graph) || !index || !index->quickId){
        unsigned i=0;while(i<16&&(bit!=(1u<<i)))++i;
        releasePending(i);
    }
    if(bit==graph&&index){
        index->quickId=index->quickExpected=0;
        index->quickChecked=false;
        if(!(g_pending.remainingMask&native))releasePending(1);
    }
    if(!g_pending.remainingMask)releasePendingIndex();
}
bool pendingWorkbenchPart(unsigned route, Reader &out) {
    if ((route!=2 && route!=4 && route!=6) || (g_pending.workUsed & (1u<<route))) return false;
    const uint8_t *p=nullptr; uint16_t n=0;
    if (!(g_pending.remainingMask & 16u) ||
        !pendingTag(Tag::WorkbenchMin,p,n) ||
        !n || *p!=1) return false;
    Reader r{p,n,1}; bool found=false;
    while(r.pos<r.len) {
        uint8_t key;uint16_t len;
        if(!r.getU8(key)||!r.getU16(len)||!r.has(len))return false;
        if(key==route){if(found)return false;found=true;out={r.buf+r.pos,len,0};}
        r.pos+=len;
    }
    return found;
}
void usedWorkbenchPart(unsigned route) {
    if(route!=2 && route!=4 && route!=6)return;
    g_pending.workUsed |= uint8_t(1u<<route);
    Reader r{};for(unsigned i=2;i<=6;i+=2)if(pendingWorkbenchPart(i,r))return;
    dropPending(16u);
}

bool hasPendingGraph(){return g_pending.remainingMask&(1u<<6);}
bool hasPendingPython(){return g_pending.remainingMask&(1u<<(static_cast<uint8_t>(Tag::PythonState)-1u));}

// The storage envelope has a CRC over its entire payload. A second compact
// purpose-tagged checksum binds the optional role to exactly the companion
// GraphRegistry and native Plot2DState bytes. It rejects stale metadata,
// including a role from a prior graph if a live capture replaces that graph.
template<class Find>static bool quickChecksum(uint16_t id,uint16_t &check,Find find){
    if(!id)return false;
    uint32_t h=0x51315339u; // "Q1S9" namespace/version
    auto feed=[&](uint8_t b){h=(h^b)*16777619u;};
    feed(uint8_t(id));feed(uint8_t(id>>8));
    const Tag tags[]={Tag::Plot2DState,Tag::GraphRegistry};
    for(const Tag tag:tags){
        const uint8_t *p=nullptr;uint16_t n=0;
        if(!find(tag,p,n)||!n)return false;
        feed(uint8_t(tag));feed(uint8_t(n));feed(uint8_t(n>>8));
        for(unsigned i=0;i<n;++i)feed(p[i]);
    }
    check=uint16_t(h^(h>>16));return true;
}
uint16_t pendingGraphQuickId(){
    auto *index=g_pending.index;
    if(!hasPendingGraph()||!index||!index->quickId)return 0;
    // The whole generation CRC has already passed. Verify this optional
    // cross-record role only on its first actual use (save/graph restore),
    // not at desktop boot for a large graph the user may never reopen.
    if(!index->quickChecked){
        uint16_t check=0;
        if(!quickChecksum(index->quickId,check,pendingTag)||check!=index->quickExpected)
            index->quickId=0;
        index->quickChecked=true;
    }
    return index->quickId;
}
#ifndef DATUM_SESSION_HOST_TEST
static void writeQuickHeader(uint8_t *buf,size_t len,uint16_t id){
    uint16_t check=0;
    auto lookup=[&](Tag tag,const uint8_t *&p,uint16_t &n){return findTagInEnvelope(buf,len,tag,p,n);};
    if(quickChecksum(id,check,lookup)){putLe16(buf+8,id);putLe16(buf+10,check);}
}
#endif

bool takePendingTag(Tag tag, bool (*apply)(Reader &r, void *ctx), void *ctx) {
    if (!apply) return false;
    const uint8_t t = static_cast<uint8_t>(tag);
    if (t < 1U || t > 16U) return false;
    const uint16_t bit = uint16_t(1U << (t - 1U));
    if (!(g_pending.remainingMask & bit)) return false;

    const uint8_t *val = nullptr;
    uint16_t vlen = 0U;
    bool applied = false;
    if (pendingTag(tag, val, vlen)) {
        Reader r{val, vlen, 0U};
        applied = apply(r, ctx);
    }
    if(applied)dropPending(bit);
    return applied;
}

#ifndef DATUM_SESSION_HOST_TEST

bool saveBeforePowerOff(bool /*isAutoOff*/) {
    if (!SystemFSIsMounted()) return false;

    // 1. Flush dirty config & registered companion persistent stores.
    config_flush_if_dirty();
    // Config failure must not be silently treated as successful shutdown,
    // but still save the session text even when config is temporarily
    // unwritable (especially during low battery protection).
    const bool configOk = !config_get()->dirty;
    bool companionOk = true;
    for (unsigned i = 0; i < kMaxSlots; ++i) {
        if (g_hooks[i].flush) {
            if (!g_hooks[i].flush()) companionOk = false;
        }
    }

    // Never publish metadata for a companion that was not made durable.
    if(!companionOk)return false;
    // 2. Stage TLV payload into heap / borrowed CAS buffer (never UI_Task stack).
    bool fromLease = false;
    size_t extra=CalcGraphSaveAllowance();
    const uint8_t *old=nullptr;uint16_t oldLen=0;
    if(hasPendingGraph()&&pendingTag(Tag::GraphRegistry,old,oldLen)&&extra<oldLen+3u)extra=oldLen+3u;
    if (g_hooks[kSlotSheet].capture || (g_pending.remainingMask & (1U<<7))) extra+=96;
    // Optional editor tail: marker, flags, caret, length, at most 95
    // draft bytes and 12 closer-provenance bytes. Reserve for either
    // the live capture or an unopened boot record carried byte-for-byte.
    if (g_hooks[kSlotPlot3D].capture || (g_pending.remainingMask & (1U<<2))) extra+=111;
    const size_t cap=extra<kMaxPayloadBytes-kBasePayloadBytes?kBasePayloadBytes+extra:kMaxPayloadBytes;
    SessionIoBlock *io = acquireIoBlock(fromLease,cap);
    if (!io) return false;
    memset(&io->file, 0, sizeof(io->file));

    Writer w{io->payload(), cap, kHeaderBytes, false};
    uint16_t flags = 0U;

    // Capture live state from every registered domain.
    for (unsigned i = 0; i < kMaxSlots; ++i) {
        if (!g_hooks[i].capture) continue;
        const size_t before = w.pos;
        const bool has=g_hooks[i].capture(w);
        if(w.overflow || (!has && w.pos!=before)) {
            releaseIoBlock(io,fromLease);return false;
        }
    }

    // Choose the role from the same graph generation as its body. A live
    // hook may have written a wholly different graph; never re-attach the
    // pending role simply because the numeric ID happens to coincide.
    encodeEnvelopeHeader(io->payload(),cap,0U,g_activeApp,g_activeSub);
    const uint8_t *liveGraph=nullptr;uint16_t liveLen=0;
    const bool live=findTagInEnvelope(io->payload(),w.pos,Tag::GraphRegistry,liveGraph,liveLen);
    const uint16_t quick=live?CalcGraphQuickId():pendingGraphQuickId();
    // Carry forward any still-unconsumed boot tags from apps the user did not
    // re-open during this power cycle, so cross-reboot multi-app work is never
    // silently lost when powering off again from another app!
    if (g_pending.remainingMask) {
        for (uint8_t tagNum = 1U; tagNum <= 8U; ++tagNum) {
            const uint16_t bit = uint16_t(1U << (tagNum - 1U));
            if (!(g_pending.remainingMask & bit)) continue;
            // Skip if a live hook already wrote this tag.
            const uint8_t *already = nullptr;
            uint16_t alreadyLen = 0U;
            if (w.pos > kHeaderBytes) {
                encodeEnvelopeHeader(io->payload(), cap, 0U, g_activeApp, g_activeSub);
                if (findTagInEnvelope(io->payload(), w.pos, static_cast<Tag>(tagNum), already, alreadyLen)) {
                    // A Python live snapshot may not supersede unclaimed
                    // boot text. Invariant violation: leave both intact.
                    if (tagNum==static_cast<uint8_t>(Tag::PythonState)) {
                        releaseIoBlock(io,fromLease);return false;
                    }
                    continue;
                }
            }
            const uint8_t *val = nullptr;
            uint16_t vlen = 0U;
            if (pendingTag(static_cast<Tag>(tagNum), val, vlen)) {
                if (!w.writeTag(static_cast<Tag>(tagNum), val, vlen)) {
                    releaseIoBlock(io,fromLease);return false;
                }
            }
        }
    }

    // Canonicalize the at-most-six small TLVs in place. Dirty-skip is a byte
    // comparison: untouched, lazily-carried domains must not move on disk.
    auto reverse=[](uint8_t *l,uint8_t *end){while(l<end && l<--end){uint8_t b=*l;*l++=*end;*end=b;}};
    for(size_t i=kHeaderBytes;i<w.pos;){
        size_t at=i;
        for(size_t j=i;j<w.pos;){
            if(w.pos-j<3 || getLe16(w.buf+j+1)>w.pos-j-3){releaseIoBlock(io,fromLease);return false;}
            if(w.buf[j]<w.buf[at])at=j;
            j+=3+getLe16(w.buf+j+1);
        }
        const size_t span=3+getLe16(w.buf+at+1);
        if(at!=i){reverse(w.buf+i,w.buf+at);reverse(w.buf+at,w.buf+at+span);reverse(w.buf+i,w.buf+at+span);}
        i+=span;
    }
    // Compute present-tag bitmask cleanly from written TLVs.
    encodeEnvelopeHeader(io->payload(), cap, 0U, g_activeApp, g_activeSub);
    flags = scanTagMask(io->payload(), w.pos);
    encodeEnvelopeHeader(io->payload(), cap, flags, g_activeApp, g_activeSub);
    if(quick){
        // A carried registry must be paired with the exact old native
        // record. A new viewport/formula snapshot without a materialized
        // registry is not sufficient evidence of the same scratch role.
        bool paired=live;
        if(!paired){
            const uint8_t *a=nullptr,*b=nullptr;uint16_t an=0,bn=0;
            paired=pendingTag(Tag::Plot2DState,a,an)&&
                findTagInEnvelope(io->payload(),w.pos,Tag::Plot2DState,b,bn)&&an==bn&&!memcmp(a,b,an);
        }
        if(paired)writeQuickHeader(io->payload(),w.pos,quick);
    }

    const bool saved = calcStorageSave(&io->file, kSessionPaths,
                                       reinterpret_cast<const char *>(io->payload()),
                                       w.pos, kMaxPayloadBytes,
                                       io->scratch, sizeof(io->scratch));
    releaseIoBlock(io, fromLease);
    return configOk && companionOk && saved;
}

namespace {
// Adaptive reader: read precisely the envelope header, each tag prefix,
// then each tag payload directly into its owned allocation. Invalid known
// record framing is discarded under the same CRC check as before. On CRC
// fallback the stream callback resets all provisional records first.
struct PendingRead {
    FIL file;
    CalcStorageReader reader;
    uint8_t header[kHeaderBytes], prefix[3], scratch[128];
    enum Stage:uint8_t { Header, Prefix, Body, Skip, Invalid } stage;
    size_t remain,seen;
    bool anyBody;
    void next(uint8_t *p,unsigned n,Stage s){
        reader.chunk=reinterpret_cast<char *>(p);reader.capacity=UINT(n);stage=s;
    }
    void nextPrefix(){next(prefix,sizeof prefix,Prefix);}
    void invalid(){next(scratch,sizeof scratch,Invalid);}
    void skip(){
        if(!remain){nextPrefix();return;}
        next(scratch,remain<sizeof scratch?unsigned(remain):sizeof scratch,Skip);
    }
    void consume(const char *bytes,size_t n){
        if(!bytes){
            clearPendingRestore();remain=seen=0;anyBody=false;
            next(header,sizeof header,Header);return;
        }
        if(stage==Invalid)return;
        if(n>kMaxPayloadBytes-seen){invalid();return;}
        seen+=n;
        if(stage==Header){
            uint16_t flags;AppId app;uint8_t sub;
            if(n!=sizeof header||!parseEnvelopeHeader(header,n,flags,app,sub)){invalid();return;}
            nextPrefix();return;
        }
        if(stage==Skip){
            if(n>remain){invalid();return;}
            remain-=n;skip();return;
        }
        if(stage==Body){
            if(n!=remain){invalid();return;}
            remain=0;nextPrefix();return;
        }
        anyBody=true;
        if(n!=sizeof prefix){invalid();return;}
        remain=getLe16(prefix+1);
        if(remain>kMaxPayloadBytes-seen){invalid();return;}
        const unsigned tag=prefix[0];
        // Preserve the existing first-record semantics for duplicate tags
        // and ignored out-of-range tags; an unknown valid bit is retained.
        auto *index=g_pending.index;
        if(!tag||tag>16||(index&&(index->storedMask&(1u<<(tag-1))))){skip();return;}
        if(!index){
            index=static_cast<PendingRecords *>(calloc(1,sizeof(PendingRecords)));
            if(!index){reader.chunk=nullptr;reader.capacity=0;stage=Invalid;return;}
            g_pending.index=index;
        }
        const unsigned i=tag-1;
        auto *p=remain?static_cast<uint8_t *>(malloc(remain)):nullptr;
        if(remain&&!p){
            // The verified loader sees the null destination before its next
            // read; this is an I/O/allocator failure, not a stale fallback
            // to a possibly older or partially read snapshot.
            reader.chunk=nullptr;reader.capacity=0;stage=Invalid;return;
        }
        index->records[i]=p;index->lengths[i]=uint16_t(remain);
        index->storedMask|=uint16_t(1u<<i);
        if(remain)next(p,unsigned(remain),Body);
        else nextPrefix();
    }
    static void receive(void *ctx,const char *bytes,size_t n){
        static_cast<PendingRead *>(ctx)->consume(bytes,n);
    }
};
}
bool tryBootRestore(BootRoute &out, bool safeBypass) {
    out = BootRoute{false, AppId::Desktop, 0U};
    clearPendingRestore();
    if (safeBypass || !SystemFSIsMounted()) return false;
    // Synchronous startup IO is not session ownership. Reuse the same
    // guarded idle CAS lease as save, and release it before routing or
    // starting any UI worker; decoded record bodies remain normal heap.
    void *raw=SystemTryBorrowCasBuffer(sizeof(PendingRead));
    bool leased=raw!=nullptr;
    if(leased && (reinterpret_cast<uintptr_t>(raw)&(alignof(PendingRead)-1U))){
        SystemReleaseCasStack();raw=nullptr;leased=false;
    }
    if(!raw)raw=malloc(sizeof(PendingRead));
    if(!raw)return false;
    auto *io=new(raw) PendingRead{};
    auto release=[=](){if(leased)SystemReleaseCasStack();else free(io);};
    io->reader.user=io;io->reader.consume=PendingRead::receive;
    io->consume(nullptr,0);
    const auto status=calcStorageStream(&io->file,kSessionPaths,kMaxPayloadBytes,io->reader);
    uint16_t flags=0;
    AppId app=AppId::Desktop;uint8_t sub=0;
    const bool valid=status==CalcLoadStatus::Loaded && io->stage==PendingRead::Prefix &&
        parseEnvelopeHeader(io->header,kHeaderBytes,flags,app,sub) &&
        (!io->anyBody || (g_pending.index&&g_pending.index->storedMask));
    if(!valid){release();clearPendingRestore();return false;}
    // Keep the optional role unexamined until its first use. A nonzero
    // role conservatively retains its exact native companion meanwhile.
    constexpr uint16_t pairMask=(1u<<1)|(1u<<6);
    auto *index=g_pending.index;
    if(index&&(index->storedMask&pairMask)==pairMask){
        index->quickId=getLe16(io->header+8);
        index->quickExpected=getLe16(io->header+10);
    }
    release();
    // R9 shell routing resolves the native graph pane before its first UI.
    if(app==AppId::Calc || (app==AppId::Plot2D && !(sub&0x80u))){
        const uint8_t *draft=nullptr;uint16_t n=0;
        if(pendingTag(Tag::CalcDraft,draft,n)&&n>=11u&&draft[2]==0&&
           draft[0]>=1u&&draft[0]<=3u){app=AppId::Plot2D;sub=uint8_t(0x80u|draft[0]);}
    }
    g_activeApp=app;g_activeSub=sub;
    g_pending.remainingMask=index?index->storedMask:0;
    g_pending.noticePending=app!=AppId::Desktop || g_pending.remainingMask!=0;
    out=BootRoute{true,app,sub};return true;
}

#endif // DATUM_SESSION_HOST_TEST

} // namespace datum_session
