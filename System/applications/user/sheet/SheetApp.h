#pragma once
#include "SheetExtract.h"
#include "SheetBridge.h"
#include "SheetCodec.h"
#include "SheetFavorites.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"
#include "graphics/UILang.h"
#include "graphics/DatumMenu.h"
#include "sys_llapi.h"
#include "../calc/CalcDecimal.h"

namespace sheet {
enum Mode : uint8_t {
    Browse,
    Menu,
    Add,
    Edit,
    Bind,
    Import,
    Replace,
    Review,
    Plot,
    Seek,
    Branches,
    Sweep,
    FitTrial,
    RcTrial,
    Run,
    ResultView,
    Remove,
    Batch,
    Send,
    Tool,
    Remember,
    Help,
    Problem,
    Export,
    Sensitivity,
    Vars,
    ParamMeta,
    DeleteRule,
    NewSheet,
    CaseDelete,
    CaseLoad,
    E24View,
    AddSub,
    CaseRename,
    ReportMenu,
    MatView,
    PyMultiView,
    FitModelView,
    ProbView,
    FftView,
    SyncGuide,
    SensRadar,
    CaptureMode,
    UncertaintyView,
    PeriodicTable,
    PackFind,
    PackDelete
};
inline bool varRule(Kind k) { return k==Param||k==Calc||k==Fn||k==Column||k==Matrix||k==Strip; }
static constexpr const char *VarHelpers[]={"mean(","stdev(","sum(","count(","slope(","r2(","integ(","if("};
constexpr unsigned VarHelperCount=sizeof(VarHelpers)/sizeof(VarHelpers[0]);
struct ScatterTrace;
struct App {
    Book *b, *next;
    Program p;
    Mode mode;
    UI_Display *d;
    const Capture *history;
    Selection sel;
    Angle angle;
    const char *error;
    bool shift, alpha, locked, repeat, dirty, blocked, split, showCases, hasFit;
    bool headerFocus, alphaLock, caseDiffOnly, caseInputs, shiftChord, heldNav;
    bool shifted() const { return shift || shiftChord; }
    bool tableStats; // requested analytical tray, off in the dense grid by default
    int pageFirst, tableFirst, packFirst, packShown;
    static constexpr int LibraryPageRows = 7;
    uint8_t packDomain;
    char packQuery[56];
    PackScan packScan;
    int menu, pack, files, which, in, out, branch, field, kind, serial, offset, trace;
    int varSel, metaField, subMenuKind, addSubChoice;
    uint8_t editAt; // UTF-8 byte position, always at a codepoint boundary
    void insertDraft(const char *s);
    int caseScroll, caseSel, matCursor, caseInputScroll;
    int sensCount, sweepIdx;
    uint8_t ptZ, ptDigits, ptAlpha;
    uint16_t ptJump;
    int8_t ptZSlot, ptArSlot;
    bool ptDetail;
    char ptSym[4];
    int plotFn, plotParam, studyX, studyY;
    int dependentPlotParam(int fn,int preferred=-1) const;
    bool casStrip;
    double nullMean, e24Scale;
    uint8_t resultDetail;
    char solverVar[12];
    uint8_t fitModelSel, probKindSel, fftWinSel, reportFmtSel;
    bool reportStopKey; // release the physical ON used to stop an export
    uint8_t dataMap[MaxCols], dataMapFocus; // target raw column -> parked Data column, always injective
    uint16_t dataPreviewRows;
    CasOp casOp;
    PackEntry *packList;
    Favorites favorites;
    char draft[96], message[96], reply[96], file[64];
    unsigned line;
    double test, was, target, lo, hi, low, high, plotLo, plotHi, targetFc;
    double probStat, probP, probDf, fftAmp, outTraceX, outTraceY;
    double sweepCurve[17];
    // Pin sparkline samples are valid during a verified immutable Move run.
    // Any edit/compile/adoption/overlay or forced repaint regenerates them.
    double pinPreview[12];
    SensItem sensTop[4];
    E24Suggestion e24Sug;
    FitSummary fitSum;
    UncertaintyResult uncertaintyResult;
    bool uncertaintyDetail;
    void openUncertainty(const StripSpec &spec);
    void insertUncertainty();
    PyKvResult *pyRes;
    InlineMatrix *matBuf;
    study::Answers answers;
    Fit fit;
    int key(unsigned k);
    // Only a single, verified navigation step may reuse the previous pixels.
    struct Move {
        int previous;
        int col;
        bool shifted;
    };
    void paint(const Move *move = nullptr);
    uint8_t badgeWidth, pageActions;
    void header(bool reuse);
    void page(const Move *move = nullptr);
    void table(const Move *move);
    void casesView();
    void drawCaseInputs(int visCols);
    double caseParamValue(unsigned scenario, unsigned ordinal) const;
    bool showCaseParam(unsigned ordinal, int visCols) const;
    int caseInputRows(int visCols) const;
    void packs(const Move *move);
    void overlay();
    ScatterTrace *scatter; // owned only by the visible scatter plot
    void drawPlot();
    void scatterLegend(const char *value);
    bool paintScatterTrace();
    void openPeriodic(const StripSpec &spec);
    void periodicKey(unsigned k, int digit, int dx, int dy, bool sh);
    void drawPeriodic();
    void drawDialog();
    void scan();
    void findPacks(const char *query);
    void open(int pack, const char *path = nullptr);
    void bind();
    void cancel();
    void adopt();
    void action(int i);
    void startEdit(bool fresh, int newKind = -1);
    void edit(unsigned k, int digit);
    void commit();
    void trial(int row);
    void engine();
    void sensitivity();
    void adjustSeek(int dx, int dy);
    void preview();
    void pin();
    void jump(bool pass);
    void computePlotRange(int fnSlot, double &xl, double &xh) const;
    void computeSweepCurve();
    bool openSolver(const StripSpec &spec);
    void openStudy(const StripSpec &spec);
    bool updateStudy(StripEngine engine);
    const char *studyName(int ref) const;
    void adoptStudyFit();
    bool nativeExpr(const char *raw, bool surface, char (&expr)[96]) const;
    bool makeCas(CasOp op);
    void openE24();
    void openCircuit(const StripSpec &spec);
    void openAddSub(int groupIdx);
    void handleAddSub(unsigned k, int digit);
    void handleDialogKey(unsigned k, int digit, int dx, int dy, bool sh);
    void handleCasesKey(unsigned k, int digit, int dx, int dy, bool sh);
    void handlePacksKey(unsigned k, int digit, int dx, int dy, bool sh);
    void saveNewCase();
    bool isFavoritePack(int raw) const;
    int filteredPackCount() const;
    int filteredPackAt(int visIdx) const;
    unsigned visiblePageCount() const;
    int visiblePageSlot(unsigned visIdx) const;
    int visiblePagePos(int slot) const;
    void captureCurrentMeta();
    void captureData();
    void ensurePyBuf();
    void ensureMatBuf();
    bool isRootsHero() const;
    bool persist();
    bool archive();
    int output() const;
    double input() const;
    datum::MenuSource options() const;
    void say(const char *s) { copy(message, s); }
    void problem(const char *s) {
        say(s);
        mode = Problem;
    }
    void text(int y, const char *s, int x = 8, int width = 240, int color = UI_COL_INK);
    void row(int i, const char *left, const char *right = nullptr, bool focus = false,
             int color = UI_COL_INK);
    void keys(const char *one = "", const char *two = "", const char *three = "", const char *four = "",
              const char *five = "", const char *six = nullptr);
};
constexpr unsigned BuiltInCount = 5;
const char *periodicBadge(unsigned z, char (&buf)[24]);
} // namespace sheet
