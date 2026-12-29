#pragma once
#include "SheetModel.h"
class UI_Display;
namespace sheet {
struct Sample {
    const char *expression;
    double answer;
    bool exact;
};
struct Capture {
    Sample latest, previous;
    bool pair;
    Source source = Native;
};
struct FitSummary {
    double coeff[4];
    double r2, rmse;
    uint16_t used;
    uint8_t model;
    bool valid;
};
struct PlotPreviewReq {
    const char *expr;
    bool degMode;
    double lo, hi;
    bool hasParamA;
    double paramA;
    const double (*scatter)[4];
    unsigned scatterRows;
    const uint8_t *excluded;
};
struct Snippet {
    Kind kind;
    char name[12], unit[10], expr[96];
    double value;
    bool hasTable;
    uint8_t width;
    uint16_t rows;
    const char (*cols)[12];
    const double (*data)[4];
    const uint8_t *excluded;
};
// Inputs are borrowed for the duration of the synchronous call. No engine or
// application state crosses this boundary.
bool run(UI_Display *display, const char *path = nullptr, const Capture *history = nullptr);
bool runWithSnippet(UI_Display *display, const Snippet &snip, bool appendToActive);
bool isFile(const char *name);
bool normalize(const char *s, Source source, char *out, size_t cap);
// Stable, parked worksheet. Return row count or -1. The exclusion mask is copied by value.
int dataMask(uint8_t (&mask)[32]);
// Non-template native bridges implemented in CalcDataApp / CalcSpectrumApp /
// WorkbenchProbSys / CalcApp so Sheet never duplicates heavy template instantiations.
bool fitLinearBridge(unsigned n, const double (*rows)[4], const uint8_t *excluded, int toggle,
                     double &slope, double &intercept, uint16_t &count);
bool fitBookBridge(const Book &b,unsigned xc,unsigned yc,int toggle,uint8_t model, FitSummary &out);
bool fitModelBridge(unsigned n, const double (*rows)[4], unsigned xc, unsigned yc,
                    const uint8_t *excluded, int toggle, uint8_t model, FitSummary &out);
bool fftPeakBridge(unsigned n, const double (*rows)[4], const uint8_t *excluded, double &peakHz);
bool fftPeakBridgeEx(unsigned n, const double (*rows)[4], unsigned xc, unsigned yc,
                     const uint8_t *excluded, uint8_t win, double &peakHz, double &peakAmp);
bool probTestBridge(unsigned n, const double (*rows)[4], const uint8_t *excluded, uint8_t kind,
                    unsigned c1, unsigned c2, double mu0, double &stat, double &pval, double &df);
// M1..M9 is one-based throughout Sheet; v is compact row-major (r*c).
int matrixSyncRead(uint8_t slot, double (&v)[25], uint8_t &r, uint8_t &c);
int matrixSyncWrite(uint8_t slot, const double (&v)[25], uint8_t r, uint8_t c);
int openPlotPreview(UI_Display *display, const char *expr, bool degMode, double lo, double hi);
int openPlotPreviewEx(UI_Display *display, const PlotPreviewReq &req, double &outParamA,
                      double &outTraceX, double &outTraceY);
} // namespace sheet
