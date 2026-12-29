#pragma once
#include <stdint.h>
#include <stddef.h>
#include <math.h>
#include <string.h>

namespace sheet {
enum State : uint8_t { OK, Missing, Stale, Excluded, Error, Limit };
enum Kind : uint8_t {
    Param = 0,
    Fn = 1,
    Calc = 2,
    Assert = 3,
    Check = 4,
    Note = 5,
    Strip = 6,
    Column = 7,
    Reference = 8,
    Section = 9,
    Matrix = 10,
};
enum StepMode : uint8_t { StepLinear = 0, StepE24 = 1, StepE12 = 2, Step125 = 3 };
enum Angle : uint8_t { Unknown, Rad, Deg };
enum Source : uint8_t { Native, Graph, Data, History };
enum View : uint8_t { Page = 0, Table = 1, Cases = 2, Packs = 3 };
enum Domain : uint8_t { DomAll = 0, DomMath = 1, DomResearch = 2, DomEE = 3, DomMech = 4, DomPlugin = 5 };
enum RuleFlag : uint8_t { FlagFolded = 1, FlagPinned = 2, FlagExternal = 4, FlagHasBounds = 8 };

constexpr unsigned Slots = 64, Rows = 256, MaxCols = 4;
constexpr unsigned BlockRows = 16, BlockCount = Rows / BlockRows;
constexpr unsigned MaxCases = 8, MaxCaseParams = 16, MaxCaseWatch = 4;
constexpr unsigned MaxMats = 4, MaxMatDim = 5;
constexpr unsigned MaxExtraBytes = 16384;
constexpr uint32_t MagicV1 = 0x31534844; // DHS1 (legacy flat layout)
constexpr uint32_t Magic = 0x32534844;   // DHS2 (lazy-block v3 layout)
constexpr uint32_t MagicLabels = 0x33534844; // DHS3 (optional assertion labels)
constexpr unsigned MaxAssertLabel = 95, MaxAssertLabelBytes = 2048;
bool validAssertLabel(const char *s);

struct Value {
    double n;
    State state;
    bool usable() const { return state == OK || state == Limit; }
};

struct Rule {
    double value, step;
    uint8_t kindRaw;
    uint8_t stepMode; // StepMode
    uint8_t flags;    // RuleFlag bitmask
    uint8_t aux;      // Matrix pool index (0..3), or Param bound index+1 (1..16), or Fn arity (1|2)
    char name[12], unit[10], expr[96];
    Kind kind() const { return Kind(kindRaw); }
    void setKind(Kind k) { kindRaw = uint8_t(k); }
    bool folded() const { return (flags & FlagFolded) != 0; }
    void setFolded(bool v) {
        if (v)
            flags |= FlagFolded;
        else
            flags &= uint8_t(~FlagFolded);
    }
};

// Same four double values and serialized DHS1/DHS2 layout. A real row array
// can be borrowed safely by both Sheet and Data, without aliasing casts.
using Record = double[MaxCols];

struct Fit {
    double slope, intercept, c2, c3, r2, rmse;
    uint16_t count;
    uint8_t model; // 0..6 matching lab_model::Model
    uint8_t fresh;
};

struct ParamBounds {
    double lo, hi;
};

// Multi-parameter scenario snapshot (8 cases x up to 16 params x 4 watched outputs).
enum CaseVerdict : uint8_t { CaseUnknown = 0, CasePass = 1, CaseFail = 2, CaseNoChecks = 3 };
struct CaseSnapshot {
    uint32_t rules, revision;
    uint16_t paramMask; // bit i = book param ordinal i captured
    uint8_t watchCount;
    uint8_t passMask;   // R5 compatibility only; never used as R6 proof
    char name[16];
    // Occupies four bytes formerly alignment padding. A signature makes
    // legacy (or rollback-cleared) padding explicitly unknown, never PASS.
    uint32_t verdictStamp;
    double params[MaxCaseParams];
    double outputs[MaxCaseWatch];
    CaseVerdict verdict() const {
        return (verdictStamp & 0xfffc0000u) == 0xca500000u
            ? CaseVerdict((verdictStamp >> 16) & 3u) : CaseUnknown;
    }
    uint16_t verdictRowId() const {
        return (verdictStamp & 0xfffc0000u) == 0xca500000u ? uint16_t(verdictStamp) : 0;
    }
    void setVerdict(CaseVerdict v, uint16_t rowId = 0) {
        verdictStamp = 0xca500000u | (uint32_t(v) << 16) | rowId;
        // Rollback renders an unknown/failure conservatively, including cases
        // with >8 assertions. Only capture can safely fill legacy pass bits.
        passMask = 0;
    }
};
static_assert(offsetof(CaseSnapshot, params) == 32 && sizeof(CaseSnapshot) == 192,
              "DHS2 case binary layout must remain R5-compatible");

struct CaseTable {
    CaseSnapshot items[MaxCases];
    uint8_t watchSlot[MaxCaseWatch]; // rule slot indices (255 = unused)
    uint8_t count;
};

struct InlineMatrix {
    uint8_t rows, cols, slot; // slot: 0=inline only, 1..9=M1..M9 link
    uint8_t pad;
    double values[MaxMatDim * MaxMatDim];
};

struct MatPool {
    InlineMatrix items[MaxMats];
    uint8_t usedMask;
};

struct Cursor {
    uint16_t row;
    uint8_t view, focus, col, form, pin, style;
    double baseline;
};

struct Book {
    uint32_t magic, revision, rules, origin, originalRevision;
    char id[24], title[60];
    char favoritePath[64];
    uint8_t favorite;
    Angle angle;
    Source source;
    Domain domain;
    uint8_t count, width, readonly, edited;
    uint16_t rows, nextId, dataRev;
    Cursor cursor;
    Rule rule[Slots];
    char column[MaxCols][12], unit[MaxCols][10];
    Fit fit;
    uint8_t excluded[Rows / 8], reason[Rows];
    uint16_t ids[Rows];
    // On-demand heap attachments (0 B when unused — far lighter than v2's flat 18 KiB Book!).
    Record (*dataBlocks[BlockCount])[BlockRows]; // allocated 16-row blocks on demand
    CaseTable *caseTable;
    MatPool *matPool;
    ParamBounds *bounds; // array of 16 optional (lo, hi) pairs for bounded Params
    char *extra;
    char **assertLabels; // 64 pointers allocated only when annotations are present
    uint16_t prefix, inner, total, extraCap;
    uint8_t foldMask[Slots / 8]; // persisted section fold bits for Tag 0x08

    // Safe cell / lazy-block accessors.
    double cellAt(unsigned r, unsigned c) const {
        if (r >= rows || c >= MaxCols)
            return NAN;
        const auto *blk = dataBlocks[r / BlockRows];
        return blk ? (*blk)[r % BlockRows][c] : NAN;
    }
    bool ensureBlock(unsigned r);
    bool setCellRaw(unsigned r, unsigned c, double x);
    bool excludedAt(unsigned r) const { return r < rows && ((excluded[r / 8] >> (r % 8)) & 1); }
    void exclude(unsigned r, uint8_t why);
    bool insert(unsigned r);
    void erase(unsigned r);
    bool set(unsigned r, unsigned c, double x);
    void clearRows();
    // Optional attachments.
    bool ensureCases();
    bool ensureMats();
    bool ensureBounds();
    const char *assertLabel(unsigned at) const {
        return assertLabels && at < count ? assertLabels[at] : nullptr;
    }
    bool setAssertLabel(unsigned at, const char *label);
    unsigned labelBytes(unsigned *count = nullptr) const;
    bool setExtraBytes(const char *p, size_t n);
    bool appendExtraBytes(const char *p, size_t n);
    // Page rule CRUD + Section fold helpers (preserve cursor/pin/fold consistency).
    bool addRule(unsigned at, const Rule &r);
    bool deleteRule(unsigned at);
    bool moveRule(unsigned from, unsigned to);
    bool renameRule(unsigned at, const char *name, const char *unit = nullptr, double step = NAN,
                    uint8_t stepMode = 255);
    bool setParamBounds(unsigned at, double lo, double hi);
    bool getParamBounds(unsigned at, double &lo, double &hi) const;
    bool isHiddenByFold(unsigned idx) const;
    void toggleFold(unsigned secIdx);
    void sectionRollup(unsigned secIdx, unsigned &children, unsigned &checksDone, unsigned &checksTotal) const;
    // Multi-param Case helpers.
    int caseCount() const { return caseTable ? caseTable->count : 0; }
    bool deleteCase(unsigned idx);
    bool renameCase(unsigned idx, const char *name);
    // Matrix helpers.
    int allocMatrix(uint8_t rows, uint8_t cols, uint8_t linkSlot = 0);
    InlineMatrix *matrixAt(unsigned ruleIdx);
    const InlineMatrix *matrixAt(unsigned ruleIdx) const;
    // Lifecycle.
    void change(bool observations = false);
    int find(const char *s) const;
    int first(Kind k) const;
    void freeOwned();
    size_t serializedBytes() const;
    // Compatibility proxy for legacy read-only callers expecting b.data[r][c] -> use cellAt()!
};

void reset(Book &b);
void initBlank(Book &b, const char *id = "sheet", const char *title = "New Sheet");
double snapStep(double v, int dir, double step, StepMode mode);
double clampParam(const Book &b, unsigned at, double v);
uint32_t fingerprint(const Book &b);
template <size_t N> bool copy(char (&out)[N], const char *s) {
    if (!s)
        return false;
    size_t n = strlen(s);
    if (n >= N)
        return false;
    memmove(out, s, n + 1);
    return true;
}
} // namespace sheet
