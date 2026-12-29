#pragma once
#include "SheetHost.h"
#include "SheetExpr.h"
#include "../workbench/Numeric.h"
namespace sheet {
enum CasOp : uint8_t { CasDiff, CasInt, CasSimplify, CasFactor, CasExpand, CasSolve, CasLimit, CasSeries };
enum StripEngine : uint8_t {
    EngNone = 0,
    EngPlot2D,
    EngPlot3D,
    EngSolver,
    EngFit,
    EngCas,
    EngMat,
    EngProb,
    EngCircuit,
    EngFft,
    EngPy,
    EngLegacyCubic,
    EngLegacyRc,
    EngLegacyBode,
    EngLegacyDet,
    EngLegacyNormal,
    EngLegacyE24,
    EngUncertainty,
    EngPeriodic
};
struct StripSpec {
    StripEngine engine;
    char sub[12];
    // Pointers borrow this descriptor's storage; the caller parses and consumes it in place.
    char storage[96];
    const char *args[6];
    uint8_t argCount;
    bool hasRange;
    double lo, hi;
};
enum UncertaintyStatus : uint8_t {
    UncOK, UncSpec, UncInput, UncUnit, UncDependent, UncRange, UncUnstable, UncStopped
};
struct UncertaintyTerm {
    double standard, contribution;
    uint16_t sharePermille;
    uint8_t inputSlot;
};
struct UncertaintyResult {
    double nominal, combined, expanded, factor;
    UncertaintyTerm terms[4];
    uint8_t count, outputSlot;
    bool nonlinear;
};
UncertaintyStatus uncertainty(const Book &b, Program &p, const StripSpec &spec, unsigned row,
                              UncertaintyResult &out, bool (*stop)() = nullptr);
uint64_t ruleDependencies(const Book &b, const Program &p, unsigned slot);
struct E24Suggestion {
    double single, singleErr;
    double sA, sB, sVal, sErr;
    double pA, pB, pVal, pErr;
    bool hasSingle, hasSeries, hasParallel;
};
struct PyKvResult {
    static constexpr unsigned MaxOut = 8;
    char keys[MaxOut][12];
    double values[MaxOut];
    uint8_t count;
    char raw[96];
};
bool parseStrip(const char *expr, StripSpec &out);
bool linear(const Book &b, Fit &out, int toggle = -1);
bool fitModel(const Book &b, unsigned xc, unsigned yc, uint8_t model, FitSummary &out, int toggle = -1);
bool probTest(const Book &b, uint8_t kind, unsigned c1, unsigned c2, double mu0, double &stat, double &pval,
              double &df, bool (*stop)() = nullptr);
bool goal(Book &b, Program &p, int input, int output, double target, double lo, double hi,
          study::Answers &answers, bool (*stop)(), unsigned row);
inline bool goal(Book &b, Program &p, int input, int output, double target, double lo, double hi,
                 study::Answers &answers, bool (*stop)()) {
    return goal(b, p, input, output, target, lo, hi, answers, stop, b.cursor.row);
}
int findRoots(Book &b, Program &p, int fnSlot, double lo, double hi, study::Answers &answers,
              bool (*stop)(), unsigned row);
int cubic(double a, double &left, double &right);
bool rcModel(const Book &b);
bool cubicModel(const Book &b);
int findParam(const Book &b, const char *name);
bool rcCorners(double r_kohm, double c_nf, double r_tol_pct, double c_tol_pct, double &low, double &high);
bool corners(double r, double c, double tol, double &low, double &high);
bool e24MatchOhm(double targetOhm, E24Suggestion &out);
bool e24MatchFc(double targetHz, double c_nf, E24Suggestion &out);
double e24(double capacitance, double targetHz = 1000.0);
double normal(double z);
double peak(const Book &b, bool (*stop)());
bool fftPeakEx(const Book &b, unsigned xc, unsigned yc, uint8_t win, double &peakHz, double &peakAmp,
               bool (*stop)() = nullptr);
double rcGainAt(double r_kohm, double c_nf, double freqHz);
double gain(double r, double c, double freqHz = 1000.0);
double det(const Book &b, unsigned row);
// Inline <=5x5 matrix ops (SheetBridge.cpp, heap scratch so stack frames stay small).
bool matDet(const InlineMatrix &m, double &out);
bool matInv(const InlineMatrix &m, InlineMatrix &out);
bool matRref(const InlineMatrix &m, InlineMatrix &out);
bool matSolve(const InlineMatrix &A, const double *rhs, unsigned rhsLen, double *sol);
// Safe read-only CAS query builders.
bool buildCasQuery(const Book &b, int slot, CasOp op, const char *var, char (&query)[96]);
bool buildCasQueryExpr(const Book &b, const char *expr, CasOp op, const char *var, char (&query)[96]);
bool polynomial(const Book &b, int slot, char (&query)[96]);
// Worker runners (SheetWorker.cpp).
bool execute(const char *path, const char *query, double input, char (&output)[96]);
bool executePyKv(const char *path, const char *kvInput, PyKvResult &out);
bool formatParamKv(const Book &b, char *out, size_t cap);
} // namespace sheet
