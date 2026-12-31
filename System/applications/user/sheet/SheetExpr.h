#pragma once
#include "SheetModel.h"
namespace sheet {
bool number(const char *s, double &x);
bool identifier(const char *s);
bool normalize(const char *s, Source source, char *out, size_t cap);
struct Token {
    enum Type : uint8_t { End, Literal, Name, Operator, Bad } type;
    const char *start, *end;
    double value;
    char name[12];
    void scan(const char *s, bool allowSi = true);
};
struct AggCache {
    uint16_t rev;
    uint16_t rows;
    uint8_t validCols;     // bit c = single-col moments valid
    uint8_t medianCols;    // bit c = median sampled successfully (including empty columns)
    uint8_t fitPairKey;    // (xc<<4)|yc | 0x80 when valid
    double count[MaxCols], sum[MaxCols], mean[MaxCols], stdev[MaxCols];
    double minv[MaxCols], maxv[MaxCols], med[MaxCols], ua[MaxCols];
    double slope, intercept, r2, rmse, corr;
    bool fitValid;
    void invalidate() {
        rev = 0xffff;
        validCols = 0;
        medianCols = 0;
        fitPairKey = 0;
        fitValid = false;
    }
};
struct Program {
    struct Op {
        uint8_t code, arg;
    };
    struct Sub {
        uint16_t begin, end;
    };
    struct AggSpec {
        uint8_t op, c1, c2, pair; // c1,c2: 0..3 raw col, or 0x80|ruleSlot computed @column
    };
    Op ops[768];
    double constants[192];
    uint16_t begin[Slots + 1], size, used;
    uint64_t deps[Slots];
    uint8_t order[Slots], bad, subCount, aggCount;
    bool external[Slots], rowDependent[Slots];
    Sub subs[8];
    AggSpec aggs[16];
    AggCache agg;
    const char *compile(Book &b);
    // Iterative evaluator. Stack and call depth are in the foreground arena.
    Value values[Slots];
    double stack[64], arg[Slots + 1], arg2[Slots + 1];
    uint16_t ret[Slots + 1], end[Slots + 1];
    // Computed aggregates are invariant across observation rows during a single update.
    // Cache their result for that update only: trial parameter values need no Book revision.
    double aggValue[16];
    uint16_t aggReady, aggGood, aggPrefetched;
    // A speculative sibling result may only be consumed by the same
    // depth-zero batch. Nested range evaluation has its own depth budget;
    // do not promote a sibling to Ready until its actual call.
    uint8_t rangeDepth;
    bool updating;
    bool aggregate(const Book &b, unsigned spec, bool pair, unsigned row, double &out);
    Value evaluate(const Book &b, int slot, unsigned row, double x = 0, double y = 0);
    Value evalRange(const Book &b, uint16_t pcStart, uint16_t pcEnd, unsigned row, double x, double y = 0);
    void update(const Book &b, unsigned row);
    // Only within a read-only run on the same compiled book, after a full update().
    // Parameters, externally adopted values, data, and fit stay unchanged.
    void moveRow(const Book &b, unsigned row);
    // Re-evaluate only the trial target's affected dependency subgraph.
    // Caller has updated all baseline values and must restore them afterwards.
    void trialScalar(const Book &b, unsigned row, int slot, double value, uint64_t affected);
};
// SheetAgg.cpp — fast zero-CAS table aggregates & multi-param sensitivity radar.
enum AggColOp : uint8_t { AggCount, AggSum, AggMean, AggStdev, AggMinc, AggMaxc, AggMed, AggUA };
enum AggPairOp : uint8_t { AggSlope, AggIntercept, AggR2, AggRmse, AggCorr };
void ensureColAgg(AggCache &cache, const Book &b, unsigned col);
void ensurePairAgg(AggCache &cache, const Book &b, unsigned xc, unsigned yc);
bool evalAggCol(Program &p, const Book &b, uint8_t op, uint8_t colRef, unsigned row, double &out);
bool evalAggPair(Program &p, const Book &b, uint8_t op, uint8_t c1, uint8_t c2, unsigned row, double &out);
struct SensItem {
    uint8_t paramSlot;
    double elasticity; // dY%/dX% (or abs delta if baseline == 0)
    double deltaAbs;
};
unsigned sensitivityTop4(Book &b, Program &p, int outSlot, unsigned row, SensItem (&top)[4]);
// Multi-parameter @case snapshot helpers (SheetAgg.cpp).
bool captureCase(Book &b, Program &p, const char *name, const uint8_t (&watchSlots)[MaxCaseWatch],
                 unsigned watchCount, unsigned row);
bool caseApplicable(const Book &b, unsigned caseIdx);
bool applyCase(Book &b, unsigned caseIdx);
// Transactional cold UI mutations: preflight the complete expression graph.
bool renameRuleChecked(Book &b, Program &p, unsigned at, const char *name, const char *unit = nullptr,
                       double step = NAN, uint8_t stepMode = 255);
bool deleteRuleChecked(Book &b, Program &p, unsigned at);
} // namespace sheet
