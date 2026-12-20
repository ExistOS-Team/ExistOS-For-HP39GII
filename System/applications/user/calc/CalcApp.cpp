#include "../../../graphics/UILang.h"
#include "CalcApp.h"
#include "CalcNaturalEdit.h"
#include "CalcNaturalTokens.h"
#include "CalcLinearMath.h"
#include "CalcNaturalView.h"
#include "CalcEquation.h"
#include "CalcCatalog.h"
#include "CalcEngine.h"
#include "CalcStatsView.h"
#include "CalcDecimal.h"
#include "CalcResultRows.h"
#include "CalcHistory.h"
#include "CalcPairs.h"
#include "CalcFields.h"
#include "CalcOptional.h"
#include "CalcConstantTokens.h"
#include "CalcRecurrence.h"
#include "CalcPretty.h"
#include "CalcPlotProjection.h"

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "SystemFs.h"
#include "SystemUI.h"
#include "UICore.h"
#include "CalcDirectoryCard.h"
#include "UI_Config.h"
#include "CalcStorage.h"
#include "../workbench/PlotRegion.h"
#include "../workbench/StudyPathPaint.h"
#include "../workbench/InputAssist.h"
#include "../workbench/Transfers.h"
#include "../workbench/MeanTest.h"
#include "../KeyChars.h"
#include "sys_llapi.h"
#include "UIClock.h"

extern "C" {
void SystemNotifyUserActivity(void);
extern volatile bool UIForceRefresh;
void *SystemTryBorrowCasBuffer(size_t bytes);
void SystemReleaseCasStack(void);
bool SystemCheckAutoPowerOff(void);
}

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
    uint32_t getHeapAllocateSize(void);
    size_t getTotalHeapCapacity(void);
}

#ifdef __arm__
#define CALC_DRAW_FAST __attribute__((target("arm"), optimize("O2")))
#else
#define CALC_DRAW_FAST
#endif

#ifdef HP39_TIMING_CARD
// Written and observed by the UI, after receiving the existing worker mailbox.
// No extra timestamps, I/O, persistence, Loader API or direct Worker reads.
uint32_t hp39_last_calc_ms = UINT32_MAX;
#endif

namespace {

/* ============================================================================
 * Constants & Layout Geometry (256x127 8-bit Grayscale LCD)
 * ============================================================================ */

static const int CALC_HIST_MAX            = 64;
static const int CALC_HIST_LEGACY         = 20;
static const int CALC_HIST_VISIBLE        = 3;
static const size_t CALC_HIST_EXPR_MAX    = CALC_EXPR_MAX;
static const size_t CALC_HIST_RES_MAX     = CALC_OUT_MAX;
/* E, two tabs, 191 input bytes, 255 result bytes, newline. With an
 * alternate the two shorter strings and their separator fit in 255 bytes. */
static const size_t CALC_HIST_LINE_MAX    = CALC_HIST_EXPR_MAX + CALC_HIST_RES_MAX + 2U;
static const size_t CALC_HIST_RAM_BYTES   = CALC_HIST_LEGACY * (CALC_EXPR_MAX + CALC_OUT_MAX);
static const size_t CALC_HIST_FILE_LEGACY = CALC_HIST_LEGACY * CALC_HIST_LINE_MAX + 1U;
// One tag and at most one more delimiter than the packed NUL bytes.
static const size_t CALC_HIST_FILE_MAX    = CALC_HIST_RAM_BYTES + 2U * CALC_HIST_MAX;
static const CalcStoragePaths CALC_HIST_EXPANDED = {
    "/history5.txt", "/history5.bak", nullptr
};
static const CalcStoragePaths CALC_HIST_FILES = {
    "/calc_history.txt", "/calc_history.bak", "/calc_history.tmp"
};

/* Partial-redraw dirty bitmask (avoids full-screen DMA on typing/busy ticks) */
static const uint8_t CALC_DIRTY_TOP       = 0x01U;
static const uint8_t CALC_DIRTY_HIST      = 0x02U;
static const uint8_t CALC_DIRTY_ED        = 0x04U;
static const uint8_t CALC_DIRTY_SOFT      = 0x08U;
static const uint8_t CALC_DIRTY_TRACE     = 0x10U;
// Mutually exclusive: the Calc editor has no Plot trace. A mixed frame
// or change of the title/clock always wins over a modifier-only repaint.
static const uint8_t CALC_DIRTY_HINT      = CALC_DIRTY_TRACE;
static const uint8_t CALC_DIRTY_POPUP     = 0x20U;
static const uint8_t CALC_DIRTY_TABLE     = 0x40U;
// Mutually exclusive owners: only a clean Calc result flip can reuse the
// table-row bit. Any transition or mixed frame repaints history instead.
static const uint8_t CALC_DIRTY_RESULT    = CALC_DIRTY_TABLE;
// This combination is meaningful only in a settled Plot without a modal.
static const uint8_t CALC_DIRTY_TRACE_MODE = CALC_DIRTY_TABLE | CALC_DIRTY_TRACE;
static const uint8_t CALC_DIRTY_PAN       = 0x80U;
// No history pan while a catalog is open. Mixed damage implies HIST.
static const uint8_t CALC_DIRTY_QUERY     = CALC_DIRTY_PAN;
static const uint8_t CALC_DIRTY_SYMB_EDIT = CALC_DIRTY_PAN; // mode-local
static const uint8_t CALC_DIRTY_FULL      = 0x0FU;

/* Calc Mode vertical layout */
static const int CALC_HIST_Y0             = 14;
static const int CALC_HIST_Y1             = 92;
static const int CALC_HIST_ITEM_H         = 25;
static const int CALC_HIST_ITEM_STRIDE    = 26;

static const int CALC_ED_Y0               = 93;
static const int CALC_ED_Y1               = 111;
static const int CALC_ED_BOX_X            = 3;
static const int CALC_ED_BOX_Y            = 94;
static const int CALC_ED_BOX_W            = 250;
static const int CALC_ED_BOX_H            = 16;
static const int CALC_ED_TEXT_X           = 7;
static const int CALC_ED_TEXT_Y           = 96;
static const int CALC_ED_VIS_CHARS        = 40;

/* Plot Mode canvas layout */
static const int PLOT_X0                  = 0;
static const int PLOT_X1                  = LCD_PIX_W - 1;
static const int PLOT_W                   = LCD_PIX_W;
static const int PLOT_Y0                  = UI_CONTENT_Y;
static const int PLOT_Y1                  = UI_CONTENT_Y + UI_CONTENT_H - 1;
static const int PLOT_H                   = UI_CONTENT_H;

static const double PLOT_DEFAULT_XMIN     = -6.5;
static const double PLOT_DEFAULT_XMAX     = 6.5;
static const double PLOT_PIXEL_ASPECT     = (double)(PLOT_H - 1) / (double)(PLOT_W - 1);
static const double PLOT_DEFAULT_YMIN     = -6.5 * PLOT_PIXEL_ASPECT;
static const double PLOT_DEFAULT_YMAX     = 6.5 * PLOT_PIXEL_ASPECT;

/* Key repeat & animation timings */
static const uint32_t KEY_REPEAT_DELAY_MS = 260U;
static const uint32_t KEY_REPEAT_RATE_MS  = 45U;
static const uint32_t CURSOR_BLINK_MS     = 500U;
static const uint32_t BUSY_ANIM_MS        = 250U;
static const uint32_t TOAST_DURATION_MS   = 1100U;

enum CalcMode {
    MODE_CALC  = 0,
    MODE_PLOT  = 1,
    MODE_TABLE = 2,
    MODE_SYMB  = 3
};

enum CalcPopup {
    POPUP_NONE       = 0,
    POPUP_CAS        = 1,
    POPUP_FUNC       = 2,
    POPUP_MENU       = 3,
    POPUP_CATALOG    = 4,
    POPUP_VARS       = 5,
    POPUP_PRETTY     = 6,
    POPUP_PLOT_CALC  = 7,
    POPUP_MATRIX     = 8,
    POPUP_LIST       = 9,
    POPUP_CHARS      = 10,
    POPUP_PLOT_SETUP = 11,
    POPUP_NUM_SETUP  = 12,
    POPUP_MODES      = 13,
    POPUP_HELP       = 14,
    POPUP_JUMP_X     = 15,
    POPUP_CONFIRM,
    POPUP_DRAFT_EXIT,
    POPUP_INTEGRAL,
    POPUP_RECURRENCE,
    POPUP_RESULT_ROWS,
    POPUP_DESK,
    POPUP_PATHS,
    POPUP_GUIDE,
    POPUP_REGION,
    POPUP_PURGE,
    POPUP_EQUATION
};

/* Distinct 16-level solid grayscale shades for f1..f4 (pure black -> light-mid gray) */
static const uint8_t kPlotCurveCol[CALC_PLOT_SLOTS] = { 0, 68, 119, 153 };

struct CalcCharItem {
    const char *label;
    const char *token;
};

static constexpr int CHARS_COLS=6, CHARS_ROWS=5, CHARS_COUNT=CHARS_COLS*CHARS_ROWS;
static constexpr int kPolarAngleCell = 12;
static constexpr char kPolarAngle[] = "\xe2\x88\xa1"; // Giac measured angle, U+2221
static const CalcCharItem kCharsItems[CHARS_COUNT] = {
    { "_",   "_" },      { ":=",  ":=" },     { "->",  "->" },     { "!=",  "!=" },     { "<=",  "<=" },     { ">=",  ">=" },
    { "<",   "<" },      { ">",   ">" },      { "==",  "==" },     { "|",   "|" },      { "'",   "'" },      { "oo",  "oo" },
    { "angle", kPolarAngle }, { "a+-b", "+-" },     { "th",  "theta" },  { "al",  "alpha" },  { "be",  "beta" },   { "ga",  "gamma" },
    { "de",  "delta" },  { "De",  "Delta" },  { "la",  "lambda" }, { "mu",  "mu" },     { "si",  "sigma" },  { "om",  "omega" },
    { "pi", "pi" }, { "i", "i" }, { "rho", "rho" }, { "phi", "phi" }, { "psi", "psi" }, { "eta", "eta" }
};

/* Page 2 of SHIFT + VARS: 30 high-frequency Giac units (all verified via mksa()) */
static const CalcCharItem kUnitItems[CHARS_COUNT] = {
    { "m",   "_m" },     { "cm",  "_cm" },    { "mm",  "_mm" },    { "km",  "_km" },    { "kg",  "_kg" },    { "g",   "_g" },
    { "s",   "_s" },     { "min", "_min" },   { "h",   "_h" },     { "m/s", "_(m/s)" }, { "N",   "_N" },     { "Pa",  "_Pa" },
    { "kPa", "_kPa" },   { "MPa", "_MPa" },   { "atm", "_atm" },   { "J",   "_J" },     { "W",   "_W" },     { "K",   "_K" },
    { "V",   "_V" },     { "A",   "_A" },     { "Ohm", "_Ohm" },   { "Hz",  "_Hz" },    { "deg", "_deg" },   { "mol", "_mol" },
    { "L", "_L" }, { "mL", "_mL" }, { "in", "_inch" }, { "ft", "_ft" }, { "lb", "_lb" }, { "kWh", "_kWh" }
};

static const int MAT_OP_COUNT = 6;
static const char *const kMatOpNames[MAT_OP_COUNT] = {
    "Raw", "rref", "det", "inv", "tran", "eig"
};
static const char *const kMatOpPrefix[MAT_OP_COUNT] = {
    "", "rref(", "det(", "inv(", "tran(", "eigenvals("
};

static const int LIST_OP_COUNT = 7;
static const char *const kListOpNames[LIST_OP_COUNT] = {
    "Raw", "mean", "std", "med", "sum", "sort", "var"
};
static const char *const kListOpPrefix[LIST_OP_COUNT] = {
    "", "mean(", "stddev(", "median(", "sum(", "sort(", "variance("
};

enum GridPrompt : uint8_t { GRID_PROMPT_NONE, GRID_PROMPT_DELETE, GRID_PROMPT_OMIT };

// Destructive grid decisions must follow a painted question, not just
// a previous token in the FIFO. A held confirm needs its own release.
enum GridDecision : uint8_t {
    GRID_ARMED=1, GRID_HOLD_F5=2, GRID_HOLD_ENTER=4, GRID_RETURNING=8
};

struct GridEditor {
    CalcGrid data;
    int r, c, op, scroll;
    bool editing, dirty, pending;
    GridPrompt confirm;
    uint32_t after_save;
    StatsPage stats;
    uint8_t point, painted_rows, decisionGate;
    bool omit_shown;
    CalcStats report;
    stats_view::Trace trace;
    char fitCache[sizeof(calc_stats::ResidualMap)]; // shares existing popup scratch
    const char *inputError;
    bool errorShown;
    workbook::Picker ops;
    study::MeanTest test; // active only within X/Y statistics
};
static_assert(sizeof(GridEditor) <= 1024 + CALC_HIST_LINE_MAX,
              "statistics must share the existing history scratch");

static bool gridPopup(CalcPopup p) { return p == POPUP_MATRIX || p == POPUP_LIST; }

struct CalcTemplateItem {
    const char *label;
    const char *text;
    int cursor_back;
};

static const int CAS_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT] = {
    { "diff",    kDiffTemplate,    4 },
    { "int",     kIntTemplate,     5 },
    { "solve",      "solve(,x)",      3 },
    { "factor",       "factor()",       1 },
    { "expand",       "expand()",       1 },
    { "simplify",     "simplify()",     1 },
    { "limit",   kLimitTemplate,   6 },
    { "series", "series(,x,0,5)", 7 },
    { "subst",     "subst(,x=)",     4 },
    { "partfrac",     "partfrac()",     1 }
};

static const int FUNC_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT] = {
    { "approx",    "approx()",    1 },
    { "round", kRoundTemplate, 2 },
    { "floor",     "floor()",     1 },
    { "ceil",      "ceil()",      1 },
    { "lcm",      "lcm(,)",      2 },
    { "median",  "median([])",  2 },
    { "det",       "det()",       1 },
    { "rref",      "rref()",      1 },
    { "rank",      "rank()",      1 },
    { "infinity",   "infinity",    0 }
};

static const int MENU_ITEM_COUNT = 9;
static const char *const kMenuItems[MENU_ITEM_COUNT] = {
    "MATH Catalog",
    "Variables (VARS)",
    "Matrix Editor (SH+4)",
    "List Editor (SH+7)",
    "Plot f1..f4 (SYMB)",
    "2D Math View",
    "Modes (SH+HOME)",
    "Clear History",
    "Restart CAS"
};
static const int PLOT_CALC_COUNT = 9;
static const char *const kPlotCalc[PLOT_CALC_COUNT] = {
    "Root (f = 0)",
    "Minimum",
    "Maximum",
    "Intersect",
    "Slope dy/dx  [Trace:5 live]",
    "Jump x  [Plot:6 / 0=zero]",
    "Window Setup",
    "Value Table (NUM)",
    "Signed integral  [Plot:9]"
};
static const int TABLE_STEP_COUNT = 6;
static const double kTableSteps[TABLE_STEP_COUNT] = {
    0.1, 0.25, 0.5, 1.0, 0.7853981633974483, 1.5707963267948966
};
static const char *const kTableStepLabels[TABLE_STEP_COUNT] = {
    "0.1", "0.25", "0.5", "1", "pi/4", "pi/2"
};

/* ============================================================================
 * Heap-Allocated Calculator State (keeps UI_Task 4 KB stack untouched)
 * ============================================================================ */

// Same signed pixel dimensions as PrettyNode; height == 0 is plain text.
// Do not cache pointers into the single expression arena or enlarge every
// archived card to hold geometry which only the newest answer can use.
struct CalcHistAnswer {
    int16_t width, height, baseline;
    bool small;
};
struct CalcHistCardLayout {
    CalcHistAnswer primary;
    uint8_t card_h, top_h, res_h;
    int8_t top_base; // -1: one linear input row
};
static_assert(sizeof(CalcHistCardLayout)<=12, "bounded history geometry");

struct CalcHistEntry : CalcPackedText {
    bool is_error;
    bool is_approx;
    mutable uint8_t equation_label; // cached byte offset into expr; 0 = uncomputed
    View view; // uses the padding before layout_inner_w
    int16_t layout_inner_w;
    MatrixPreview matrix;
    uint8_t matrix_digits; // last byte of padding, no per-card storage growth
    CalcHistCardLayout layout;
    bool canPage() const { return matrix==MatrixPreview::Paged && view!=View::Archived; }
    const char *savedAlternate() const {
        return matrix==MatrixPreview::Ready || matrix==MatrixPreview::Paged ? "" : alternate();
    }
    const char *visibleResult(const char *live) const {
        return matrix==MatrixPreview::Ready && view==View::Other ? live : shown(view);
    }
    bool visibleApprox() const { return view==View::Other ? is_error || !is_approx : is_approx; }
    bool displayError() const { return is_error && view!=View::Other; }
    bool canFlip() const {
        return view!=View::Archived && (matrix==MatrixPreview::Ready || (!is_error && *alternate()));
    }
};
#ifdef __arm__
static_assert(sizeof(CalcHistEntry) <= 36, "packed history metadata");
#endif

// The next editing key after a Find roundtrip may still undo a fresh template
// or Wrap. Nothing to serialize, no copy of the draft: these actions
// insert known spans and never reclaim user text or pending delimiters.
struct FreshEdit {
    static constexpr uint8_t Held = UINT8_MAX, Guide = Held-1;
    uint8_t added; // zero: none; Held: ignore repeats of the undoing BS
    uint8_t cursor, scroll, wrap;
};
struct CalcEditor {
    char buf[CALC_EXPR_MAX];
    int len;
    // Even a full-line jump before clamping fits in a signed halfword.
    int16_t cursor, scroll;
    FreshEdit fresh;
    EditorClosers generated;
    uint8_t changed_from; // first invalidated text byte; 255 after paint
    uint8_t left_match, right_match; // last valid matched pair; right=0 means none
    uint8_t wrap; // zero or selection anchor+1; uses the existing padding byte
    CalcNaturalEdit::EntryMarks intro; // ephemeral roles; not part of stored input
    void changed(int at) {
        fresh.added=0;
        if (at<changed_from) changed_from=at;
        right_match=0;
    }
};
static_assert(sizeof(CalcEditor)==CALC_EXPR_MAX+sizeof(EditorClosers)+20,
              "Visual entry anchors cost only four bytes per draft");

static inline int editorAdjacent(const CalcEditor *ed) {
    const int p=ed->cursor;
    const char left=p ? ed->buf[p-1] : 0, right=ed->buf[p];
    return editorClose(left) ? p-1 : editorRight(right) || editorClose(right) ? p :
           editorRight(left) ? p-1 : -1;
}

static CALC_DRAW_FAST int editorPartner(CalcEditor *ed,int at) {
    if (ed->right_match && (at==ed->right_match || at==ed->left_match))
        return at==ed->right_match ? ed->left_match : ed->right_match;
    int other=editorMate(ed->buf,ed->len,at);
    if (other>=0) {
        ed->left_match=at<other ? at : other;
        ed->right_match=at<other ? other : at;
    }
    return other;
}

static inline EditorMarks editorRange(const CalcEditor *ed,int width) {
    const int a=int(ed->wrap)-1-ed->scroll, b=ed->cursor-ed->scroll;
    const int l=a<b ? a : b, r=a<b ? b : a;
    return {int8_t(l<0 ? 0 : l),int8_t(r>width ? width : r)};
}

static CALC_DRAW_FAST EditorMarks editorMarks(CalcEditor *ed,int width) {
    const int at=editorAdjacent(ed);
    if (at<0) return {-1,-1};
    const int other=editorPartner(ed,at);
    if (other==-2) return {-1,-1};
    auto col=[&](int n) -> int8_t {
        const int x=n-ed->scroll;
        return x>=0 && x<width ? x : -1;
    };
    const int8_t mate=other<0 ? -2 : other<ed->scroll ? -3 :
                      other>=ed->scroll+width ? -4 : col(other);
    return {col(at),mate};
}

// Mirror of the last visible *row*, not a second expression buffer.
// This is advanced only after painting, so multiple keys per tick are safe.
struct EditorInk {
    // Display glyph in the low seven bits, temporary closer in the high
    // bit. Keep this a render cache: clipboard/history use only ed.buf.
    uint8_t cells[CALC_ED_VIS_CHARS];
    EditorMarks marks;
    int8_t caret;
    uint8_t offset;
    uint8_t count, hints;
    bool symbols = false; // whether the last painted source contains candidate constants
    uint8_t width = 0; // zero = unknown; 40/30 + high bit for a Wrap range
};

static inline uint8_t editorCell(const CalcEditor *ed,int at) {
    const uint8_t ch=ed->buf[at];
    if (ch<32 || ch>126) return ' '; // unrenderable bytes are blank, not previews
    return ed->generated.has(at) ? ch|128 : ch;
}

// Glyph substitution never writes the source, clipboard or history.
static_assert(CalcPi==UI_Display::MathPi && CalcInfinity==UI_Display::MathInfinity,
              "renderer and editor constant IDs");
static inline bool calcEditorGlyph(uint8_t cell) {
    return cell>0 && cell<=ui_math_ink::MATH_SYM_COUNT;
}
struct CalcSymbolScan {
    const char *s;
    int pos=0;
    CalcLinearMath::Literal literal;

    uint8_t next(int &count) {
        const uint8_t c=s[pos];
        count=1;
        uint8_t ch=c<32 ? ' ' : c;
        const bool quoted=literal.take(s+pos);
        const auto token=quoted ? CalcLinearMath::unicodeAt(s,pos) : CalcLinearMath::at(s,pos);
        if (CalcLinearMath::math(token)) {
            count=token.bytes;
            ch=token.symbol+1;
        }
        pos+=count;
        return ch;
    }
};
static bool calcHasDisplaySymbols(const char *s) {
    // Skip the expensive lexical work entirely for plain digits, brackets
    // or arithmetic which has no display substitution.
    if (!strpbrk(s,"-*<>!piotabgdDlms\xc2\xc3\xe2")) return false;
    CalcSymbolScan scan{s};
    while (s[scan.pos]) {
        int n;
        if (calcEditorGlyph(scan.next(n))) return true;
    }
    return false;
}

static constexpr uint8_t CalcGlyphTail=31;
static_assert(CalcGlyphTail>ui_math_ink::MATH_SYM_COUNT,"collapsed glyph tail must be distinct");
static inline int calcGlyphWidth(uint8_t glyph) {
    return glyph==UI_Display::MathInfinity ? ui_math_ink::InfinityWidth : ui_math_ink::Width;
}
static void calcEditorSymbols(const CalcEditor *ed,int count,uint8_t *cell) {
    CalcSymbolScan scan{ed->buf};
    const int start=ed->scroll, end=start+count, cols=ui_math_ink::Width;
    int pixels=0;
    while (scan.pos<end) {
        const int at=scan.pos;
        int n;
        const uint8_t glyph=scan.next(n);
        if (!calcEditorGlyph(glyph)) {
            if (at>=start) pixels+=cols;
            continue;
        }
        // Atomic even at either raw byte viewport edge. Only mark tails
        // inside the viewport, and never paint a glyph into the padding
        // reserved for the insertion bar or past the editor's clip edge.
        for (int i=at<start ? start : at;i<end && i<at+n;++i)
            cell[i-start]=CalcGlyphTail;
        if (at<start) continue;
        const int advance=calcGlyphWidth(glyph);
        if (pixels+advance<=count*cols) {
            cell[at-start]=glyph;
            pixels+=advance;
        } else {
            cell[at-start]=' ';
            pixels+=cols;
        }
    }
}
static inline int calcDisplayAdvance(CalcSymbolScan &scan) {
    int n;
    const uint8_t glyph=scan.next(n);
    return calcEditorGlyph(glyph) ? calcGlyphWidth(glyph) : ui_math_ink::Width;
}
static int calcDisplayWidth(CalcSymbolScan scan) {
    int pixels=0;
    while (scan.s[scan.pos]) pixels+=calcDisplayAdvance(scan);
    return pixels;
}
struct CalcTextFit { int pixels, pan; };
static CalcTextFit calcFitSymbols(const char *s,int width,int prefix=0) {
    CalcSymbolScan scan{s};
    const int pixels=prefix*ui_math_ink::Width+calcDisplayWidth(scan);
    int rest=pixels, pan=0;
    while (rest>width && pan<prefix) { rest-=ui_math_ink::Width; ++pan; }
    while (rest>width && s[scan.pos]) { rest-=calcDisplayAdvance(scan); ++pan; }
    return {pixels,pan};
}

// Unlike the editor, static history pans by painted columns. Never
// enter the middle of a constant's ASCII spelling on a history scroll.
static void calcTextSymbols(UI_Display *d,int x,int y,int width,int size,
                            int fg,const char *s,int start=0,int knownPixels=-1) {
    if (knownPixels<0 && !calcHasDisplaySymbols(s)) {
        d->draw_text_clipped(x,y,width,size,fg,-1,s+start);
        return;
    }
    const int cols=ui_math_ink::Width;
    CalcSymbolScan scan{s};
    int skipped=0;
    while (start>0 && s[scan.pos]) { skipped+=calcDisplayAdvance(scan); --start; }
    const bool truncated=width>=3*cols && (knownPixels>=0 ? knownPixels-skipped : calcDisplayWidth(scan))>width;
    const int end=x+width-(truncated ? 3*cols : 0);
    // Buffer at most one LCD row of ordinary letters, then use the
    // packed text renderer for that run instead of one call per glyph.
    char ascii[LCD_PIX_W/ui_math_ink::Width+1];
    int run=0;
    auto flush=[&] {
        if (!run) return;
        ascii[run]='\0';
        d->draw_text_raw(x-run*cols,y,size,fg,-1,ascii);
        run=0;
    };
    d->beginFrame();
    while (s[scan.pos] && x+cols<=end) {
        int n;
        const uint8_t ch=scan.next(n);
        const bool math=calcEditorGlyph(ch);
        const int advance=math ? calcGlyphWidth(ch) : cols;
        if (x+advance>end) break;
        if (!math && ch>=32 && ch<=126) {
            ascii[run++]=ch;
            x+=cols;
            if (run==int(sizeof(ascii))-1) flush();
            continue;
        }
        flush();
        if (math) {
            const bool small=size==8;
            d->draw_math_glyph(x,y+(small ? 0 : 1),ui_math_ink::face(ch-1,small),
                               advance,small ? 8 : 10,fg);
        }
        x+=advance;
    }
    flush();
    if (truncated) d->draw_text_raw(end,y,size,fg,-1,"...");
    d->endFrame();
}

// Lowercase for exactly one editor key. Never a persisted setting or a
// replacement for the original lower/upper locks (2 and 1 respectively).
static constexpr int ALPHA_ONCE=3, ALPHA_UPPER_ONCE=4;
static bool alphaOnce(int alpha) {
    return alpha==ALPHA_ONCE || alpha==ALPHA_UPPER_ONCE;
}

// Allocated only for Natural. The original ASCII edit buffer remains authoritative.
struct NaturalSession {
    CalcNaturalViewport view{};
    CalcEditor undo{};
    bool armed=false, expanded=false, menu=false;
    int16_t cursor=-1, anchor=-1;
    int16_t deleteStart=-1, deleteEnd=-1;
    bool deleteShown=false, deleteReleased=false, deleteBlocked=false, wrapPainted=false;
    char hint[28]{};
};
// Park only user-owned edit state. Render caches and engine state are shared.
struct ParkedDraft {
    CalcEditor editor{};
    CalcEditor *undo=nullptr;   // only allocated for a real Natural undo
    int8_t alpha=0;
    bool activeB=false, armed=false, expanded=false, menu=false;
};
struct CalcState {
    CalcEngine engine;
    NaturalSession *natural=nullptr;

    CalcMode mode;
    CalcPopup popup;
    int popup_sel;

    bool deg_mode;
    bool approx_mode;
    bool pretty_mode;
    bool quick_alpha=false; // Settings > Input; the live lock is never persisted
    int shift; /* 0 = off, 1 = one-shot shift */
    int alpha; /* 0 = off, 1 = A..Z, 2 = a..z, 3 = a..z once */

    CalcPackedHistory<CalcHistEntry, CALC_HIST_MAX, CALC_HIST_RAM_BYTES> hist;
    int hist_count;
    int hist_focus;   /* -1 = editor focused, 0..hist_count-1 = browsing */
    int hist_scroll;  /* first visible history index */
    uint16_t hist_hscroll; /* shared position; each line clamps independently */
    uint16_t hist_end = 0;
    bool history_dirty, history_expanded;
    // Read-only borrow of the published Eval mailbox. Retired before
    // drawing the next request, including when it fails or is cancelled.
    const char *live_matrix="";
    CalcHistAnswer live_layout{}; // paired only with the current answer
    uint8_t live_shape=0;
    bool history_read_failed = false;
    uint8_t var_gate=0; // armed only after the deletion prompt reaches the LCD

    CalcEditor editor;
    CalcEditor plot_edit;
    EditorInk ink;

    /* Async job state */
    bool eval_pending;
    bool eval_from_editor = false;
    char pending_expr[CALC_EXPR_MAX];
    uint8_t pending_eq_target = 0; // 1..4 solve; 255 ordinary two-row
    // Both are transient UI-only scratch. The worker owns its own result.
    union {
        CalcEvalResult tmp_eval;
        uint32_t plot_sort_scratch[CALC_PLOT_MAX_SAMPLES];
    };

    bool reset_pending;
    bool vars_pending;
    bool purge_pending;
    bool cas_was_ready;

    /* Catalog popup state */
    uint8_t cat_id;
    char cat_query[24];
    uint8_t guide_mode=0; // 1: inline hints explicitly enabled this session
    uint8_t guide_hint=0;
    bool guide_names=false;
    uint8_t guide_undo=0; // prefix length+1; high bit removes a newly added anchor
    uint8_t guide_inserted=0;
    uint32_t guide_case_bits=0;
    uint8_t cat_query_len;
    uint8_t cat_damage;
    CalcCatalogMatches cat_matches;
    uint16_t cat_match_count;
    uint16_t cat_scroll;
    uint16_t old_scroll = 0;

    /* VARS popup state */
    // Mutually exclusive popups. Engine mailbox prevents concurrent VARS/grid replies.
    union {
        study::Desk desk;
        plotregion::Tool region;
        study::PathPanel paths;
        CalcVarList vars_list;
        calc_rec::Form rec;
        GridEditor grid;
        char history_io[1024 + CALC_HIST_LINE_MAX];
    };
    uint8_t last_slot[2] = {};
    uint16_t old_focus = 0;  // first move since the last painted frame
    int vars_scroll;

    /* 2D Pretty-Print popup state */
    int pretty_hist_idx;
    int pretty_view_mode; /* 0 = Both (expr+res), 1 = Result, 2 = Input */
    int pretty_pan_x;
    int pretty_pan_y;
    int pretty_last_res_h;
    CalcPrettyBounds pretty_bounds;

    /* 2D Multi-Function Plotter state (slots 0..3 = f1..f4) */
    char plot_expr[CALC_PLOT_SLOTS][CALC_EXPR_MAX];
    bool plot_enabled[CALC_PLOT_SLOTS];
    double pending_x_min, pending_x_max, pending_y_min, pending_y_max;
    bool plot_deg_compiled[CALC_PLOT_SLOTS];
    uint32_t plot_revision[CALC_PLOT_SLOTS];
    bool plot_pending;
    bool plot_starter = false; // only the constructor's unclaimed f1, never inferred from text
    // Packed viewport start (high nibble) and painted slot (low nibble).
    // FF means a new Plot Analysis session; reuse existing CalcState byte.
    uint8_t analysis_paint = 0xff;
    bool trace_needs_pick = false; // no prior hover after an unresolved solver request
    int plot_pending_slot;
    uint32_t plot_pending_revision;
    bool plot_pending_deg;
    bool plot_autofit_pending; // one viewport request, independent of slot order
    uint8_t plot_compile_queue;
    bool plot_trace_mode;
    int plot_trace_fn;     /* 0..3 = f1..f4 */
    int plot_trace_branch; /* branch selector on multi-valued implicit plots */
    bool follow_root = false;
    bool plot_trace_slope = false; // Live header + copy tools. The marker still follows y.
    int8_t measured_slot = -1; // one exact value for a non-RPN Trace -> NUM handoff
    uint8_t anchor_px = PLOT_W/2; // column of trace_exact_x, not necessarily the current cursor
    int plot_root_slot1;
    int plot_root_slot2;
    bool plot_editing_fx;
    int plot_edit_slot; /* 0..3 = f1..f4 */
    int symb_sel;       /* 0..3 in MODE_SYMB */
    bool plot_y_fitted;
    bool plot_autocenter_pending;
    bool plot_motion = false; // preview only; no substitute for stored samples
    double plot_x_min;
    double plot_x_max;
    double plot_y_min;
    double plot_y_max;
    int trace_px;
    double trace_exact_x = NAN;
    double measured_x, measured_y;
    int16_t marker_x, marker_y;
    uint8_t marker_bg[37]; // 7px disc: 3+5+7+7+7+5+3
    int8_t marker_slot = -1; // legend as actually painted, not last input
    CalcPlotData plot_data[CALC_PLOT_SLOTS];

    /* NUM Value Table state */
    double table_x0;
    int table_step_idx;
    double table_custom_step; /* > 0 overrides kTableSteps[] */
    int table_col_offset;
    // Immutable x anchor + integer row avoids both drift and stale row reuse.
    int32_t table_row = 0;
    int8_t table_delta = 0;
    int8_t table_fn = 0;
    uint8_t table_digits = 9;  // 0: x - Base; 17: read out a single row
    bool table_detail = false;

    /* Clipboard, setup form & on-demand Matrix/List editors */
    char clipboard[CALC_EXPR_MAX];
    int form_sel;
    char form_buf[4][26];
    uint8_t form_damage=0; // paint mask, in the existing pre-help_page padding
    int help_page;

    /* UI timers, indicators & feedback */
    bool cursor_visible;
    uint8_t edit_hint_x = 0; // last painted, unobstructed 15-character status cell
    uint8_t busy_anim = 0;
    bool copy_hint = false;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_hm;
    uint32_t last_batt_dv;
    uint32_t last_busy_ms;
    uint32_t copy_until_ms = 0; // reuses padding by grouping the byte fields above
    int last_ind_mask;

    char toast_msg[48];
    uint32_t toast_until_ms;

    char scratch[256]; /* shared heap formatting buffer */

    int exit_code;
    bool running;
    bool home_wait = false;
    bool home_cancel = false;
    uint8_t dirty_mask;

    ParkedDraft *parked=nullptr;

    CalcState()
        : engine(),
          mode(MODE_CALC),
          popup(POPUP_NONE),
          popup_sel(0),
          deg_mode(false),
          approx_mode(false),
          pretty_mode(true),
          shift(0),
          alpha(0),
          hist_count(0),
          hist_focus(-1),
          hist_scroll(0),
          hist_hscroll(0),
          history_dirty(false),
          history_expanded(false),
          eval_pending(false),
          reset_pending(false),
          vars_pending(false),
          purge_pending(false),
          cas_was_ready(false),
          cat_id(CAT_ALL),
          cat_query_len(0),
          cat_match_count(0),
          cat_scroll(0),
          vars_scroll(0),
          pretty_hist_idx(-1),
          pretty_view_mode(0),
          pretty_pan_x(0),
          pretty_pan_y(0),
          pretty_last_res_h(44),
          plot_revision{},
          plot_pending(false),
          plot_pending_slot(0),
          plot_pending_revision(0U),
          plot_pending_deg(false),
          plot_autofit_pending(false),
          plot_compile_queue(0U),
          plot_trace_mode(true),
          plot_trace_fn(0),
          plot_trace_branch(0),
          plot_root_slot1(0),
          plot_root_slot2(1),
          plot_editing_fx(false),
          plot_edit_slot(0),
          symb_sel(0),
          plot_y_fitted(false),
          plot_autocenter_pending(false),
          plot_x_min(PLOT_DEFAULT_XMIN),
          plot_x_max(PLOT_DEFAULT_XMAX),
          plot_y_min(PLOT_DEFAULT_YMIN),
          plot_y_max(PLOT_DEFAULT_YMAX),
          trace_px(PLOT_W / 2),
          marker_x(-1), marker_y(-1),
          table_x0(0.0),
          table_step_idx(2),
          table_custom_step(0.0),
          table_col_offset(0),
          form_sel(0),
          help_page(0),
          cursor_visible(true),
          last_blink_ms(0U),
          last_sec(0U),
          last_hm(0xFFFFFFFFU),
          last_batt_dv(0xFFFFFFFFU),
          last_busy_ms(0U),
          last_ind_mask(-1),
          toast_until_ms(0U),
          exit_code(CALC_EXIT_HOME),
          running(true),
          dirty_mask(CALC_DIRTY_FULL) {
        memset(&editor, 0, sizeof(editor));
        memset(&plot_edit, 0, sizeof(plot_edit));
        memset(pending_expr, 0, sizeof(pending_expr));
        memset(&tmp_eval, 0, sizeof(tmp_eval));
        memset(cat_query, 0, sizeof(cat_query));
        memset(&cat_matches, 0, sizeof(cat_matches));
        memset(&vars_list, 0, sizeof(vars_list));
        memset(&pretty_bounds, 0, sizeof(pretty_bounds));
        memset(plot_expr, 0, sizeof(plot_expr));
        memset(clipboard, 0, sizeof(clipboard));
        memset(form_buf, 0, sizeof(form_buf));
        memset(toast_msg, 0, sizeof(toast_msg));
        memset(scratch, 0, sizeof(scratch));
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            plot_enabled[s] = false;
            plot_deg_compiled[s] = false;
        }
        strncpy(plot_expr[0], "sin(x)", sizeof(plot_expr[0]) - 1U);
        plot_enabled[0] = true;
        plot_starter = true;
    }


};

/* ============================================================================
 * Small Utilities
 * ============================================================================ */

static void drainKeyFifo() {
    while (ll_vm_pop_key() != 0xFFFFFFFFU) {
    }
}

static bool isRepeatableKey(uint32_t key) {
    return (key == KEY_LEFT || key == KEY_RIGHT ||
            key == KEY_UP || key == KEY_DOWN ||
            key == KEY_BACKSPACE || key == KEY_PLUS ||
            key == KEY_SUBTRACTION);
}

static void copyStrSafe(char *dst, size_t dst_sz, const char *src) {
    if (dst == NULL || dst_sz == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_sz) {
        n = dst_sz - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void refreshIndicators(CalcState *st, bool force) {
    if (st == NULL) return;
    int ind = 0;
    if (st->shift != 0) ind |= INDICATE_LEFT;
    if (st->alpha == 1 || st->alpha == ALPHA_UPPER_ONCE) ind |= INDICATE_A__Z;
    else if (st->alpha == 2 || st->alpha == ALPHA_ONCE) ind |= INDICATE_a__z;
    if (st->engine.isBusy()) ind |= INDICATE_BUSY;

    if (force || ind != st->last_ind_mask) {
        st->last_ind_mask = ind;
        ll_disp_set_indicator(ind, -1);
    }
}

// Selection feedback lives in the editor's status cell, never over a
// history card. The next key or a real toast takes priority. Test the
// active flag separately: millisecond wrap can make a valid deadline 0.
static void endCopyHint(CalcState *st) {
    st->copy_hint=false;
    st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
}

static void expireCopyHint(CalcState *st,uint32_t now) {
    if (st->copy_hint && (int32_t)(now-st->copy_until_ms)>=0) endCopyHint(st);
}

static const char *ramToast(bool view) {
    return view ? UI_TR("F3: view; variable RAM only", "F3 查看；新值仅在内存") :
                  UI_TR("New value only in RAM", "新值仅在内存");
}

static void setToast(CalcState *st, const char *msg) {
    if (st == NULL || msg == NULL) return;
    if (st->copy_hint) endCopyHint(st);
    copyStrSafe(st->toast_msg, sizeof(st->toast_msg), msg);
    st->toast_until_ms = ll_get_time_ms() + TOAST_DURATION_MS;
    st->dirty_mask |= CALC_DIRTY_HIST;
}

static void resetCursorBlink(CalcState *st) {
    if (st == NULL) return;
    st->cursor_visible = true;
    st->last_blink_ms = ll_get_time_ms();
}

static void formatCompactNum(double v, char *out, size_t out_sz) {
    if (out == NULL || out_sz == 0U) return;
    if (!isfinite(v)) {
        copyStrSafe(out, out_sz, "undef");
        return;
    }
    double av = fabs(v);
    if (av == 0.0) {
        copyStrSafe(out, out_sz, "0");
        return;
    }
    char value[32];
    calc_decimal::format(value, v, av >= 1e5 || av < 1e-3 ? 3 : 4);
    copyStrSafe(out, out_sz, value);
}

// A Plot character occupies 6 pixels. Prefer absolute coordinates, never
// truncate a numeric suffix, and reserve y~ for approximate sample methods.
static bool widePlotValue(double v) {
    return fabs(v) >= 1e4 && isfinite(v);
}

static void plotReadout(char (&out)[256], const char *name, double x, double y,
                        double xspan, double yspan, int cols, bool estimated,
                        bool shifted, bool toast) {
    char sx[32], sy[32];
    const bool wx=widePlotValue(x), wy=widePlotValue(y);
    if (wx) calc_decimal::format(sx,x,17);
    else formatCompactNum(x,sx,sizeof(sx));
    if (wy) calc_decimal::format(sy,y,17);
    else formatCompactNum(y,sy,sizeof(sy));
    const char eq=estimated ? '~' : '=';
    const int id=int(strlen(name)), nx=int(strlen(sx)), ny=int(strlen(sy));
    const int room=cols-id-6; // " x=" and " y="
    if (nx+ny<=room) {
        snprintf(out,sizeof(out),"%s x=%s y%c%s",name,sx,eq,sy);
        return;
    }
    if (wx!=wy) {
        // Keep the long axis visible beside an ordinary compact coordinate.
        // Leave space for its decimal point and possible sign.
        const double v=wx ? x:y;
        int digits=room-(wx ? ny:nx)-1-int(v<0.);
        char value[32];
        // Do not merge neighbouring columns on a narrow high-x view.
        if (digits>=10 && fabs(v)<1e16 &&
            (!wx || (digits>=13 && fabs(v)*2.56e-10<xspan))) {
            calc_decimal::format(value,v,digits);
            if (int(strlen(value))+(wx ? ny:nx)<=room) {
                snprintf(out,sizeof(out),"%s x=%s y%c%s",name,wx ? value:sx,eq,wy ? value:sy);
                return;
            }
        }
    } else if (wx && wy && !estimated) {
        // These are equalities of the original numbers, not of their labels.
        if ((x==y || x==-y) && id+5+nx+int(x!=y)<=cols) {
            snprintf(out,sizeof(out),"%s x=%sy=%s",name,x==y ? "":"-",sx);
            return;
        }
        // A compact absolute pair. Conservative upper bounds on decimal
        // rounding units must be below one column and one row respectively.
        const int digits=(cols-id-4-int(x<0.)-int(y<0.))/2;
        if (digits>=12 && digits<=16) {
            static const double rel[]={1e-11,1e-12,1e-13,1e-14,1e-15};
            const double unit=rel[digits-12];
            if (fabs(x)*(256.*unit)<xspan && fabs(y)*(100.*unit)<yspan) {
                char a[32], b[32];
                calc_decimal::format(a,x,digits);
                calc_decimal::format(b,y,digits);
                const int n=int(strlen(a)+strlen(b));
                if (strcmp(a,b) && id+2+n<=cols) {
                    // Keep both labels whenever these rounded numbers fit.
                    snprintf(out,sizeof(out),n<=room ? "%s x=%s y=%s" :
                             id+3+n<=cols ? "%s(%s,%s)" : "%s %s,%s",name,a,b);
                    return;
                }
            }
        }
        // Close to a signed power of ten, spell out the base twice. The
        // integer powers through 10^15 are exact; both small subtractions
        // are exact by Sterbenz. Four significant digits on |delta|<10
        // have a decimal rounding unit <= 0.001.
        if (xspan>.256 && yspan>.100 && fabs(x)<2e15 && fabs(y)<2e15) {
            const char *p=sx+int(x<0.);
            int k=int(strcspn(p,".")) - int(*p!='9');
            if (k>=4 && k<=15) {
                double base=1e4;
                for (int j=4;j<k;j++) base*=10.;
                const double dx=x-copysign(base,x), dy=y-copysign(base,y);
                if (fabs(dx)<10. && fabs(dy)<10.) {
                    char a[32], b[32];
                    calc_decimal::format(a,fabs(dx),4);
                    calc_decimal::format(b,fabs(dy),4);
                    const char *ax=a+int(a[0]=='0' && a[1]=='.');
                    const char *ay=b+int(b[0]=='0' && b[1]=='.');
                    if ((x<0.)!=(y<0.) || (dx<0.)!=(dy<0.) || strcmp(a,b)) {
                        const int count=snprintf(out,sizeof(out),"%s x=%s1e%d%s%s y=%s1e%d%s%s",
                            name,x<0. ? "-":"",k,dx<0. ? "-":dx>0. ? "+":"",dx==0. ? "":ax,
                            y<0. ? "-":"",k,dy<0. ? "-":dy>0. ? "+":"",dy==0. ? "":ay);
                        if (count>=0 && count<=cols) return;
                    }
                }
            }
        }
    }
    // A 17-digit binary64 string uses at most 24 ASCII cells. There are
    // 38 for a toast, 32 for Trace and 29 after its existing Shift pill.
    // No new key binding, state, or alternate value is needed.
    if (toast) snprintf(out,sizeof(out),"%s x=%s y:NUM",name,sx);
    else if (shifted) snprintf(out,sizeof(out),"%s y%c%s",name,eq,sy);
    else if (id+8+nx<=cols) snprintf(out,sizeof(out),"%s x=%s SH:y",name,sx);
    else snprintf(out,sizeof(out),"x=%s SH:y",sx);
}

/* ============================================================================
 * Expression Editor Helpers
 * ============================================================================ */

static void editorUpdateScroll(CalcEditor *ed, int vis_chars, bool leading=false) {
    if (ed == NULL || vis_chars <= 1) return;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    // Even a mutation that joins text into a newly valid constant must
    // not leave the caret in its middle (e.g. deleting '+' from p+i).
    int bytes;
    const int atom=CalcLinearMath::crossing(ed->buf,ed->len,ed->cursor,&bytes);
    if (atom>=0) ed->cursor=leading ? atom : atom+bytes;
    const int start_before=ed->scroll;
    if (ed->scroll < 0) ed->scroll = 0;
    if (ed->cursor < ed->scroll) {
        ed->scroll = ed->cursor;
    } else if (ed->cursor > ed->scroll + vis_chars) {
        ed->scroll = ed->cursor - vis_chars;
    }
    // At the last column leave room for a closing-delimiter preview.
    // Show the selected delimiter itself, even at either viewport edge.
    if (ed->cursor==ed->scroll+vis_chars &&
        (editorRight(ed->buf[ed->cursor]) || editorClose(ed->buf[ed->cursor])))
        ++ed->scroll;
    if (ed->scroll && ed->cursor==ed->scroll && editorClose(ed->buf[ed->cursor-1]))
        --ed->scroll;
    int max_scroll = ed->len - vis_chars;
    if (max_scroll < 0) max_scroll = 0;
    if (ed->scroll > max_scroll) {
        ed->scroll = max_scroll;
    }
    // A caret immediately before an atomic constant should not face a
    // blank at the right edge. The seven-pixel infinity needs more than
    // one six-pixel slot; pan before painting rather than clip it.
    const int room=ed->scroll+vis_chars-ed->cursor;
    if (room<2 && ed->cursor<ed->len) {
        const auto next=CalcLinearMath::at(ed->buf,ed->cursor);
        const int slots=CalcLinearMath::math(next) ? (next.symbol==ui_math_ink::MATH_SYM_INF ? 2 : 1) : 0;
        if (slots && slots>room && (static_cast<unsigned char>(ed->buf[ed->cursor])>=128 ||
            !CalcLinearMath::literalAt(ed->buf,ed->cursor)))
            ed->scroll+=slots-room;
    }
    if (ed->scroll!=start_before || ed->changed_from!=255) {
        const int start=CalcLinearMath::crossing(ed->buf,ed->len,ed->scroll,&bytes);
        if (start>=0)
            ed->scroll=ed->cursor<=start+vis_chars ? start : start+bytes;
    }
}

// Preserve the editable inside edge: (|abc) <-> (abc|). An empty pair
// exits to the right. Never consume a generated closer just by navigating.
static bool editorJumpPair(CalcEditor *ed,int width) {
    ed->fresh.added=0;
    int at=editorAdjacent(ed);
    if (at<0) at=editorEnclosing(ed->buf,ed->cursor);
    if (at<0 || editorPartner(ed,at)<0) return false;
    const int l=ed->left_match, r=ed->right_match;
    ed->cursor=at==l ? r : l+1;
    if (r==l+1 && at==l) ++ed->cursor;
    if (r-l<width) {
        if (ed->scroll>l) ed->scroll=l;
        if (ed->scroll+width<=r) ed->scroll=r-width+1;
    } else {
        // Include a few surrounding characters when both ends cannot fit.
        ed->scroll=at==l ? r-width+4 : l-3;
    }
    editorUpdateScroll(ed,width);
    return true;
}

// Leave a missing field in the draft instead of sending a parser error
// to history or replacing a plotted formula. Syntax and arity still belong
// to Giac; this is only a caret hint for visible, empty comma fields.
static bool showEmptyMathField(CalcState *st,CalcEditor &ed,int width,int at) {
    if (at<0) return false;
    ed.cursor=at;
    ed.fresh.added=0;
    editorUpdateScroll(&ed,width);
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    setToast(st,UI_TR("Fill the empty field","请先填此处"));
    return true;
}

// Compile exactly the typed arguments. The in-editor template isn't mutated
// on CAS error or cancel, and the raw source is still what Copy returns.
static __attribute__((noinline)) const char *prepareMathDraft(
        const CalcEditor &ed,char *out,int &error,bool natural=false) {
    EditorClosers omit;
    const bool changed=calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit);
    const auto *skip=changed ? &omit : nullptr;
    error=natural ? CalcNaturalEdit::firstRequired(ed.buf,skip) : -1;
    if (error<0) error=calcEmptyMathField(ed.buf,ed.len,skip);
    if (!changed) return ed.buf;
    calcCopyWithoutOptional(ed.buf,ed.len,omit,out);
    return out;
}

// The linear buffer owns every byte. Both editor renderings share
// operator-boundary navigation; an ordinary character still moves once.
static __attribute__((noinline)) int editorStructureArrow(CalcEditor &ed,int dir,bool visual=false) {
    const int cursor=ed.cursor;
    if (dir>0 ? ed.buf[cursor]!=',' && !(visual && ed.buf[cursor]==')') : !cursor || (ed.buf[cursor-1]!=')' &&
        !(visual && (ed.buf[cursor]==',' || ed.buf[cursor-1]==',' || ed.buf[cursor-1]=='(')))) return -1;
    if (CalcLinearMath::literalAt(ed.buf,dir>0 || ed.buf[cursor]==',' ? cursor : cursor-1)) return -1;
    const int target=CalcNaturalEdit::operatorBoundary(ed.buf,ed.len,cursor,dir,visual,&ed.generated,visual ? &ed.intro : nullptr);
    if (target>=0 || dir<0 || !ed.generated.has(cursor)) return target;
    // A non-structural template such as round may have optional trailing
    // scaffolding; only skip a tail provably created by that template.
    EditorClosers omit;
    if (!calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit) || !omit.has(cursor))
        return -1;
    int tail=cursor;
    while (tail<ed.len && omit.has(tail)) ++tail;
    return tail<ed.len && ed.buf[tail]==')' ? tail+1 : -1;
}

static bool editorJumpArgument(CalcEditor *ed,int width,bool forward) {
    ed->fresh.added=0;
    int raw=editorArgument(ed->buf,ed->len,ed->cursor,
                           forward ? ArgMove::Next : ArgMove::Previous);
    if (raw<0 && forward) {
        const int exit=editorListArgumentExit(ed->buf,ed->len,ed->cursor,ed->generated);
        if (exit>=0) raw=editorArgument(ed->buf,ed->len,exit,ArgMove::Next);
    }
    if (raw<0) return false;
    const int pos=editorFieldCaret(ed->buf,raw,ed->generated);
    ed->cursor=pos;
    // Keep the end of a long argument visible even if the target is a
    // comma rather than a delimiter. Never consume a preview by moving.
    if (pos>=ed->scroll+width || pos<=ed->scroll)
        ed->scroll=pos-width+4;
    editorUpdateScroll(ed,width);
    return true;
}

static void editorClear(CalcEditor *ed) {
    if (ed == NULL) return;
    ed->wrap=0;
    ed->changed(0);
    ed->generated.clear();
    ed->intro.clear();
    ed->buf[0] = '\0';
    ed->len = 0;
    ed->cursor = 0;
    ed->scroll = 0;
}

static void editorSetText(CalcEditor *ed, const char *text, int vis_chars) {
    if (ed == NULL) return;
    ed->wrap=0;
    ed->changed(0);
    ed->generated.clear();
    ed->intro.clear();
    copyStrSafe(ed->buf, sizeof(ed->buf), text);
    ed->len = (int)strlen(ed->buf);
    ed->cursor = ed->len;
    ed->scroll = 0;
    editorUpdateScroll(ed, vis_chars);
}

// Coordinates are relative to the complete template even if the editor
// already contains its name prefix. The ordinary input path never enters it.
static inline void editorTemplateMarks(CalcEditor *ed,const char *text,int at,int n,
                                       int cursor_back,bool from_template) {
    if (CalcNaturalEdit::operatorTemplate(text,n) && !editorInString(ed->buf,at))
        ed->intro.add(at);
    if (from_template) {
        unsigned optional=optionalTmplFields(text);
        for (int off=n-2;optional && off>=0 && text[off]==',';--off,--optional)
            ed->generated.add(at+off);
    }
    if (cursor_back>0 && !editorInString(ed->buf,at))
        for (int i=at+n-cursor_back;i<at+n;++i)
            if (editorRight(ed->buf[i])) ed->generated.add(i);
}

static bool editorInsert(CalcEditor *ed, const char *text, int cursor_back, int vis_chars,
                         bool from_template=false) {
    if (!ed || !text || !*text) return false;
    ed->fresh.added=0;
    const int n=strlen(text), at=ed->cursor;
    if (n>=(int)sizeof(ed->buf)) return false;
    // Inserting a new pair or template must not remove an outer closer.
    // Only ordinary text can reclaim a generated suffix (see below).
    if (cursor_back && ed->len+n>=(int)sizeof(ed->buf)) return false;
    // When nearly full, reclaim only an untouched generated suffix. This
    // keeps all typed digits and lets ENTER report a missing closer instead
    // of submitting a shorter but apparently valid number.
    int keep=ed->len;
    while (keep+n>=(int)sizeof(ed->buf)) {
        if (keep<=at || !ed->generated.has(keep-1)) return false;
        --keep;
    }
    while (ed->len>keep) ed->generated.remove(--ed->len);
    ed->buf[ed->len]=0;
    int cursor=at;
    if (!insertCalcText(ed->buf,sizeof(ed->buf),ed->len,cursor,text,cursor_back)) return false;
    ed->cursor=cursor;
    if (at<ed->changed_from) ed->changed_from=at;
    if (ed->right_match) {
        // Plain digits or letters before the same mate cannot change
        // delimiter nesting or quoted strings. All other edits rescan.
        if (n==1 && at>ed->left_match && at<=ed->right_match && keep>ed->right_match &&
            ed->buf[at-1]!='\\' &&
            !editorClose(*text) && !editorRight(*text) && *text!='"' && *text!='\\')
            ++ed->right_match;
        else ed->right_match=0;
    }
    ed->generated.insert(at,keep,n);
    ed->intro.edit(at,0,n);
    if (from_template || cursor_back>0)
        editorTemplateMarks(ed,text,at,n,cursor_back,from_template);
    // Bare pairs keep their existing paired-deletion semantics. Never
    // infer a template from the spelling of pasted or typed text.
    if (cursor_back>0 && n>2 && ed->generated.has(at+n-1))
        ed->fresh={uint8_t(n),uint8_t(at),uint8_t(ed->scroll),0};
    editorUpdateScroll(ed,vis_chars);
    return true;
}

static bool editorType(CalcEditor *ed,const char *text,int back,int width) {
    ed->fresh.added=0;
    const int at=ed->cursor;
    const char ch=text[0];
    // The common keypad path appends one literal at the end, or just
    // before the final synthesized mate. No full insert/strlen/memmove.
    if (!back && !text[1] && !editorClose(ch) && ed->len+1<(int)sizeof(ed->buf) &&
        (at==ed->len || (ed->len==at+1 && ed->generated.has(at) &&
                         !editorRight(ch) && ch!='"' && ch!='\\'))) {
        if (at!=ed->len) {
            ed->buf[at+1]=ed->buf[at];
            ed->generated.remove(at);
            ed->generated.add(at+1);
            if (at>0 && ed->right_match==at && ed->buf[at-1]!='\\') ++ed->right_match;
            else ed->right_match=0;
        }
        if (at<ed->changed_from) ed->changed_from=at;
        ed->intro.edit(at,0,1);
        ed->buf[at]=ch;
        ed->buf[++ed->len]=0;
        ed->cursor=at+1;
        editorUpdateScroll(ed,width);
        return true;
    }
    // A validated mate is necessarily outside quoted text. This also
    // reuses the highlighted pair instead of scanning a long draft twice.
    if (!text[1] && editorRight(ch) && ed->buf[at]==ch && ed->generated.has(at) && editorPartner(ed,at)>=0) {
        ed->generated.remove(at);
        if (at<ed->changed_from) ed->changed_from=at;
        ++ed->cursor;
        editorUpdateScroll(ed,width);
        return true;
    }
    if (!text[1] && editorClose(ch) && !editorInString(ed->buf,at) &&
        !editorCanWrap(ed->buf+at,ed->len-at)) {
        const char pair[]={ch,editorClose(ch),0};
        return editorInsert(ed,pair,1,width);
    }
    return editorInsert(ed,text,back,width);
}

// CopyR inserts the displayed *value*, not its ungrouped arithmetic
// spelling. CopyE, the text clipboard and an empty draft remain literal.
enum class RecallJoin { Literal, Group, NeedOperator };
static RecallJoin recalledValueJoin(const CalcEditor &ed,const char *s) {
    if (!ed.len || editorInString(ed.buf,ed.cursor)) return RecallJoin::Literal;
    int a=ed.cursor,b=a;
    while (a && ed.buf[a-1]==' ') --a;
    while (b<ed.len && ed.buf[b]==' ') ++b;
    // Preserve literal insertion for atomic results (e.g. 7 then 927).
    // A composite result must not silently turn 1/2 then 2 into 1/22.
    const auto atomByte=[](char c) {return c && (calcSymbolByte(c) || c=='.' || c=='"');};
    const bool adjacent=(a && (atomByte(ed.buf[a-1]) || editorRight(ed.buf[a-1]))) ||
                        (b<ed.len && (atomByte(ed.buf[b]) || editorClose(ed.buf[b])));
    const char *ops="+-*/^%=<>!&|";
    if (!adjacent && (!a || !strchr(ops,ed.buf[a-1])) &&
        (b==ed.len || !strchr(ops,ed.buf[b]))) return RecallJoin::Literal;
    unsigned depth=0;
    bool quoted=false;
    for (;*s;++s) {
        const char c=*s;
        if (quoted && c=='\\' && s[1]) { ++s; continue; }
        if (c=='"') { quoted=!quoted; continue; }
        if (quoted) continue;
        if (editorClose(c)) ++depth;
        else if (editorRight(c)) { if (depth) --depth; }
        else if (!depth && (strchr(ops,c) || c==',' || c==' '))
            return adjacent ? RecallJoin::NeedOperator : RecallJoin::Group;
    }
    return RecallJoin::Literal;
}

static __attribute__((noinline)) bool insertGroupedResult(CalcEditor &ed,const char *text) {
    const size_t n=strlen(text);
    char grouped[CALC_EXPR_MAX];
    // Never sacrifice either grouping parenthesis or an existing generated
    // closer to squeeze in a value: leave the entire draft as it was.
    if (ed.len+n+2>=sizeof(grouped)) return false;
    grouped[0]='('; memcpy(grouped+1,text,n); grouped[n+1]=')'; grouped[n+2]=0;
    return editorInsert(&ed,grouped,0,CALC_ED_VIS_CHARS);
}

// Natural's explicit fraction template keeps the recalled value editable
// in two dimensions. Only lift a single outer slash with unambiguous
// operands; do not reinterpret arbitrary flattened operators or strings.
static __attribute__((noinline)) bool insertNaturalRecalledFraction(CalcEditor &ed,const char *text) {
    const char *bar=nullptr, *operand=text, *p=text;
    unsigned depth=0;
    char closers[16];
    for (; *p; ++p) {
        const char c=*p;
        if (c=='"' || c=='\\' || c=='\n' || c=='\r') return false;
        if (const char closer=editorClose(c)) {
            if (depth==sizeof(closers)) return false;
            closers[depth++]=closer;
        } else if (editorRight(c)) {
            if (!depth || closers[--depth]!=c) return false;
        }
        else if (!depth && c=='/') {
            if (bar || p==operand || (p==operand+1 && (*operand=='+' || *operand=='-'))) return false;
            bar=p; operand=p+1;
        } else if (!depth && c!='.' && !(static_cast<unsigned char>(c)<128 && calcSymbolByte(c)) &&
                   !(p==operand && (c=='+' || c=='-'))) return false;
    }
    if (depth || !bar || p==operand || (p==operand+1 && (*operand=='+' || *operand=='-'))) return false;
    const size_t n=p-text, numerator=bar-text, denominator=p-bar-1;
    char out[CALC_EXPR_MAX];
    if (ed.len+n+6>=sizeof(out)) return false;
    out[0]='('; out[1]='('; memcpy(out+2,text,numerator);
    memcpy(out+2+numerator,")/(",3);
    memcpy(out+5+numerator,bar+1,denominator);
    out[n+4]=')'; out[n+5]=')'; out[n+6]=0;
    return editorInsert(&ed,out,0,CALC_ED_VIS_CHARS);
}

static bool insertEditorResult(CalcState *st,const char *text,bool literal=false) {
    const auto join=literal ? RecallJoin::Literal : recalledValueJoin(st->editor,text);
    if (join==RecallJoin::NeedOperator) {
        setToast(st,UI_TR("Add an operator first","请先输入运算符"));
        return false;
    }
    if (!literal && st->natural && strchr(text,'/') && !editorInString(st->editor.buf,st->editor.cursor) &&
        insertNaturalRecalledFraction(st->editor,text)) return true;
    if (join==RecallJoin::Group ? insertGroupedResult(st->editor,text) :
                editorInsert(&st->editor,text,0,CALC_ED_VIS_CHARS)) return true;
    setToast(st,UI_TR("Editor full","编辑区已满"));
    return false;
}

static void editorErase(CalcEditor *ed,int at,int count) {
    ed->changed(at);
    ed->generated.erase(at,ed->len,count);
    ed->intro.edit(at,count,0);
    memmove(ed->buf+at,ed->buf+at+count,ed->len-at-count+1);
    ed->len-=count;
}

static bool editorBackspace(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->cursor <= 0 || ed->len <= 0) return false;
    const int atom=CalcLinearMath::before(ed->buf,ed->cursor);
    if (atom) {
        const int first=ed->cursor-atom;
        editorErase(ed,first,atom);
        ed->cursor=first;
        editorUpdateScroll(ed,vis_chars);
        return true;
    }
    const int at=ed->cursor-1;
    const bool pair=ed->generated.has(ed->cursor) &&
        editorClose(ed->buf[at])==ed->buf[ed->cursor] && !editorInString(ed->buf,at);
    const int count=pair ? 2 : 1;
    // Removing a nonempty opener must not let an orphaned preview
    // swallow a later close key or participate in another pair deletion.
    if (!pair && ed->generated.count && editorClose(ed->buf[at])) {
        const int mate=editorPartner(ed,at);
        if (mate>=0 && ed->generated.has(mate)) ed->generated.remove(mate);
    }
    editorErase(ed,at,count);
    ed->cursor=at;
    editorUpdateScroll(ed, vis_chars);
    return true;
}

static void editorMoveCursor(CalcEditor *ed, int delta, int vis_chars) {
    if (ed == NULL) return;
    ed->fresh.added=0;
    ed->cursor += delta;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    editorUpdateScroll(ed, vis_chars, delta<0);
}

// Wrap uses an explicit, half-open selection. It may not grow the range,
// split a token or run through half a quoted string.
static const char *editorRange(const CalcEditor *ed,int &a,int &b,int extra) {
    const int anchor=int(ed->wrap)-1, pos=ed->cursor;
    a=anchor<pos ? anchor : pos;
    b=anchor<pos ? pos : anchor;
    if (a<0 || a==b || b>ed->len) return UI_TR("Wrap: arrows or F5 All","选区：方向键选择或F5全选");
    if (ed->len+extra>=(int)sizeof(ed->buf)) return UI_TR("Wrap: editor full","选区：编辑区已满");
    if (editorInString(ed->buf,a) || !editorBalanced(ed->buf+a,b-a))
        return UI_TR("Wrap: select complete groups","选区：请选择完整括号组");
    if (editorCutsToken(ed->buf,a) || editorCutsToken(ed->buf,b))
        return UI_TR("Wrap: select a whole name or number","选区：请选完整名称或数字");
    return nullptr;
}

// Copy accepts any non-empty explicit selection [a, b). Unlike Wrap,
// copying never mutates the buffer, so ordinary partial names, strings
// and unbalanced fragments are allowed. Atomic constants are selected at
// whole-token edges. Never copy ownership bits.
static const char *editorCopyRange(CalcEditor *ed,char *dst,size_t cap,int width) {
    const int anchor=int(ed->wrap)-1, pos=ed->cursor;
    const int a=anchor<pos ? anchor : pos;
    const int b=anchor<pos ? pos : anchor;
    if (a<0 || a==b || b>ed->len) return UI_TR("Wrap: arrows or F5 All","选区：方向键选择或F5全选");
    if (size_t(b-a)>=cap) return UI_TR("Wrap: too long to copy","选区：超过复制上限");
    memcpy(dst,ed->buf+a,b-a);
    dst[b-a]=0;
    ed->wrap=0;
    ed->cursor=b;
    editorUpdateScroll(ed,width);
    return nullptr;
}

// Both ends are explicitly placed, so the new closing delimiter is
// already confirmed. Move pending markers *inside* and *after* the range
// by different amounts. No clipboard, second draft, or partial insertion.
static const char *editorWrap(CalcEditor *ed,const char *prefix,int width) {
    const int n=strlen(prefix);
    int a,b;
    if (const char *error=editorRange(ed,a,b,n+1)) return error;
    ed->changed(a);
    ed->generated.insert(b,ed->len,n+1);
    ed->generated.insert(a,b,n);
    ed->intro.edit(b,0,1);
    ed->intro.edit(a,0,n);
    memmove(ed->buf+b+n+1,ed->buf+b,ed->len-b+1);
    memmove(ed->buf+a+n,ed->buf+a,b-a);
    memcpy(ed->buf+a,prefix,n);
    ed->buf[b+n]=editorClose(prefix[n-1]);
    ed->len+=n+1;
    ed->fresh={uint8_t(n+1),uint8_t(ed->cursor),uint8_t(ed->scroll),ed->wrap};
    ed->cursor=b+n+1;
    ed->wrap=0;
    editorUpdateScroll(ed,width);
    return nullptr;
}

/* ============================================================================
 * History Management & Persistence (/calc_history.txt)
 * ============================================================================ */

static void histEnsureVisible(CalcState *st) {
    if (st == NULL) return;
    const int visible=st->natural ? 2 : CALC_HIST_VISIBLE;
    int max_scroll = st->hist_count - visible;
    if (max_scroll < 0) max_scroll = 0;
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        if (st->hist_focus < st->hist_scroll) {
            st->hist_scroll = st->hist_focus;
        } else if (st->hist_focus >= st->hist_scroll + visible) {
            st->hist_scroll = st->hist_focus - visible + 1;
        }
    } else {
        st->hist_scroll = max_scroll;
    }
    if (st->hist_scroll < 0) st->hist_scroll = 0;
    if (st->hist_scroll > max_scroll) st->hist_scroll = max_scroll;
}

// Never revive an older answer on a failed/cancelled request, deletion or
// reload. The view follows the newest physical card through index moves.
static void retireResultView(CalcState *st) {
    if (st->hist_count<=0) return;
    auto &last=st->hist[st->hist_count-1];
    // A taller secondary view must not permanently enlarge an archived card.
    if (last.view!=CalcHistoryText::View::Archived && last.layout_inner_w > 0 &&
        st->live_layout.height>last.layout.primary.height) last.layout_inner_w=0;
    st->live_layout={};
    if (last.canPage()) st->dirty_mask|=CALC_DIRTY_SOFT;
    last.view=CalcHistoryText::View::Archived;
    st->live_matrix="";
    st->live_shape=0;
    if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
}

static void histAppend(CalcState *st, const char *expr, const char *res,
                       const char *alternate, bool is_error, bool is_approx, bool restored=false,
                       MatrixPreview matrix=MatrixPreview::None, uint8_t matrix_digits=0) {
    if (st == NULL || expr == NULL || res == NULL) return;
    if (!restored) retireResultView(st); // startup records are already archived
    const bool live=matrix==MatrixPreview::Ready || matrix==MatrixPreview::Paged;
    if (strlen(res)>=CALC_HIST_RES_MAX) {
        res="Result too large";
        alternate=nullptr;
        is_error=true;
    }
    const bool ready=live && !restored && alternate && *alternate;
    if (live) {
        if (ready) st->live_matrix=alternate;
        else matrix=MatrixPreview::None;
        alternate=nullptr;
    }
    auto fields=st->hist.fields(expr,res,alternate);
    while (!st->hist.fits(st->hist_count,fields)) {
        st->hist.erase(0,st->hist_count--);
        if (st->popup == POPUP_PRETTY) {
            if (st->pretty_hist_idx > 0) --st->pretty_hist_idx;
            else {
                st->pretty_pan_x = st->pretty_pan_y = 0;
                st->pretty_bounds = {};
            }
        }
        if (st->hist_focus > 0) st->hist_focus--;
    }
    CalcHistEntry *e=&st->hist.append(st->hist_count++,expr,res,alternate,fields);
    e->matrix=matrix;
    e->matrix_digits=matrix_digits;
    e->is_error = is_error;
    e->is_approx = is_approx;
    e->view = (is_error && !ready) || restored ? CalcHistoryText::View::Archived : CalcHistoryText::View::Original;
    e->layout_inner_w = 0;
    e->equation_label = 0;
    e->layout_inner_w = 0;
    if (!restored) {
        if (st->hist_focus <= 0) st->hist_hscroll = 0;
        histEnsureVisible(st);
    }
}

static bool parseHistoryLine(CalcState *st, char *line) {
    if (st == NULL || line == NULL) return false;
    size_t n = strlen(line);
    while (n > 0U && (line[n - 1U] == '\r' || line[n - 1U] == '\n')) {
        line[--n] = '\0';
    }
    if (n == 0U) return true;

    char *tab = strchr(line, '\t');
    if (tab == NULL) return false;
    *tab = '\0';

    bool is_error = false;
    bool is_approx = false;
    const char *expr = line;
    const char *res = tab + 1;
    const char *alternate = "";

    /* Accept legacy two-field and mode-tagged three/four-field records. */
    if ((line[0] == 'E' || line[0] == 'A' || line[0] == '!') && line[1] == '\0') {
        char *tab2 = strchr(tab + 1, '\t');
        if (tab2 != NULL) {
            *tab2 = '\0';
            is_error = (line[0] == '!');
            is_approx = (line[0] == 'A');
            expr = tab + 1;
            res = tab2 + 1;
            char *tab3 = strchr(tab2 + 1, '\t');
            if (tab3 != NULL) {
                *tab3 = '\0';
                alternate = tab3 + 1;
            }
        }
    }
    // Empty or extra fields must not disappear when a later session
    // saves. Preserve old two-field lines, including variables E and A.
    if (!*expr || !*res || strchr(res, '\t') || strchr(alternate, '\t')) return false;

    /* Repair any legacy UTF-8 math bytes (e.g. π = 0xCF 0x80) stored in older history files */
    char norm_expr[CALC_HIST_EXPR_MAX];
    char norm_res[CALC_HIST_RES_MAX];
    char norm_alt[CALC_CONVERSION_MAX];
    bool truncated = false;
    calcNormalizeMathUtf8(expr, norm_expr, sizeof(norm_expr), &truncated);
    if (truncated || !norm_expr[0]) return false;
    calcNormalizeMathUtf8(res, norm_res, sizeof(norm_res), &truncated);
    if (truncated || !norm_res[0]) return false;
    calcNormalizeMathUtf8(alternate, norm_alt, sizeof(norm_alt), &truncated);
    if (truncated || (*norm_alt && strlen(norm_res) >= CALC_CONVERSION_MAX)) return false;

    histAppend(st, norm_expr, norm_res, norm_alt, is_error, is_approx, true);
    return true;
}

struct HistoryReader {
    CalcState *st;
    char *line;
    size_t len;
    bool bad;

    static void consume(void *user, const char *data, size_t n) {
        auto &r = *static_cast<HistoryReader *>(user);
        if (!data) {
            r.st->hist.clear();
            r.st->hist_count = 0;
            r.bad = false;
            r.len = 0;
            return;
        }
        for (size_t i = 0; i < n && !r.bad; ++i) {
            char c = data[i];
            if (c == '\n') {
                if (r.len) {
                    r.line[r.len] = 0;
                    if (!parseHistoryLine(r.st, r.line)) r.bad = true;
                    r.len = 0;
                }
            } else if (c != '\r') {
                if (!c || r.len + 1 >= CALC_HIST_LINE_MAX) r.bad = true;
                else r.line[r.len++] = c;
            }
        }
    }
};

static void loadHistory(CalcState *st) {
    // Only used before the first frame. The UI's variable mailbox is idle,
    // and the CAS worker has separate storage. Avoid a second FAT read and
    // a large allocation alongside concurrent variable restoration.
    FIL file{};
    st->history_io[0] = 0;
    char *chunk = st->history_io;
    static_assert(sizeof(st->vars_list) >= CALC_HIST_LINE_MAX + 1024,
                  "history startup scratch");
    HistoryReader reader{st, chunk + 1024, 0, false};
    const CalcStorageReader stream{chunk, 1024, &reader, HistoryReader::consume};
    auto read=[&](const CalcStoragePaths &paths,size_t limit) {
        HistoryReader::consume(&reader,nullptr,0);
        auto status=calcStorageStream(&file,paths,limit,stream);
        if (status==CalcLoadStatus::Loaded && reader.len)
            HistoryReader::consume(&reader,"\n",1);
        return reader.bad ? CalcLoadStatus::Failed : status;
    };
    auto status=CalcLoadStatus::Failed;
    bool expanded_unavailable=false;
    if (SystemFSIsMounted()) {
        status=read(CALC_HIST_EXPANDED,CALC_HIST_FILE_MAX);
        st->history_expanded=status!=CalcLoadStatus::Missing;
        expanded_unavailable=status==CalcLoadStatus::Failed;
        if (status!=CalcLoadStatus::Loaded) status=read(CALC_HIST_FILES,CALC_HIST_FILE_LEGACY);
    }
    st->vars_list.count = 0;
    if (status==CalcLoadStatus::Failed) {
        st->hist.clear();
        st->hist_count=0;
    }
    st->history_read_failed=expanded_unavailable || status==CalcLoadStatus::Failed;
    if (st->history_read_failed)
        setToast(st, expanded_unavailable ? UI_TR("Expanded history unavailable - session only","扩展历史不可用，仅本次") :
                                           UI_TR("History read failed - session only","历史读取失败，仅本次"));
    st->history_dirty = false;
    st->hist_focus = -1;
    histEnsureVisible(st);
}

static void saveHistory(CalcState *st) {
    if (!st->history_dirty || st->history_read_failed || !SystemFSIsMounted()) return;
    // Each field's previous NUL becomes its TAB; add the mode and LF.
    const size_t length=st->hist.occupied()+2U*st->hist_count;
    if (length > CALC_HIST_FILE_MAX) return;
    // Only after CalcEngine::stop has synchronously retired the worker.
    // The shared stack lease is nonblocking. A competing owner keeps its
    // lease and we fall back to the previous heap allocation.
    char *lease = (char *)SystemTryBorrowCasBuffer(length + 1);
    char *buf = lease ? lease : (char *)malloc(length + 1);
    if (!buf) return;
    char *p = buf;
    auto field = [&](const char *src) {
        *p++ = '\t';
        for (; *src; ++src) {
            char c = *src;
            *p++ = c == '\t' || c == '\r' || c == '\n' ? ' ' : c;
        }
    };
    for (int i = 0; i < st->hist_count; ++i) {
        const CalcHistEntry &e = st->hist[i];
        *p++ = e.is_error ? '!' : (e.is_approx ? 'A' : 'E');
        field(e.expr);
        field(e.result);
        const char *alt = e.savedAlternate();
        if (*alt) field(alt);
        *p++ = '\n';
    }
    FIL file{};
    const bool expanded=st->history_expanded || st->hist_count>CALC_HIST_LEGACY;
    if (size_t(p-buf)==length && calcStorageSave(&file,expanded ? CALC_HIST_EXPANDED : CALC_HIST_FILES,buf,length,
                        expanded ? CALC_HIST_FILE_MAX : CALC_HIST_FILE_LEGACY,st->history_io,1024)) {
        st->history_dirty=false;
        st->history_expanded=expanded;
    }
    if (lease) SystemReleaseCasStack();
    else free(buf);
}

/* ============================================================================
 * Plot Math & Resampling Helpers
 * ============================================================================ */

static bool plotSlotEnabled(const CalcState *st, int slot) {
    return st != NULL && slot >= 0 && slot < CALC_PLOT_SLOTS &&
           st->plot_enabled[slot] &&
           st->plot_expr[slot][0] != '\0';
}

static int firstActivePlotSlot(const CalcState *st) {
    if (st == NULL) return -1;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) return s;
    }
    return -1;
}

static int nextActivePlotSlot(const CalcState *st, int cur, int dir) {
    if (st == NULL) return -1;
    if (cur < 0 || cur >= CALC_PLOT_SLOTS) return firstActivePlotSlot(st);
    for (int step = 1; step <= CALC_PLOT_SLOTS; step++) {
        int s = (cur + dir * step + CALC_PLOT_SLOTS * 4) % CALC_PLOT_SLOTS;
        if (plotSlotEnabled(st, s)) return s;
    }
    return -1;
}

static int activePlotCount(const CalcState *st) {
    int n = 0;
    if (st == NULL) return 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) n++;
    }
    return n;
}

static void applyAutoYRange(CalcState *st, double ymin, double ymax) {
    if (!isfinite(ymin) || !isfinite(ymax) || ymin > ymax) {
        st->plot_y_min = PLOT_DEFAULT_YMIN;
        st->plot_y_max = PLOT_DEFAULT_YMAX;
        return;
    }
    double span = ymax - ymin;
    if (span < 1e-6) {
        double mid = 0.5 * (ymin + ymax);
        double pad = (fabs(mid) > 1.0) ? (fabs(mid) * 0.25) : 1.0;
        st->plot_y_min = mid - pad;
        st->plot_y_max = mid + pad;
    } else {
        st->plot_y_min = ymin;
        st->plot_y_max = ymax;
    }
}

static bool plotSamplesMatchView(const CalcState *st, int slot);

static bool applyMergedAutoYRange(CalcState *st) {
    if (st == NULL) return false;
    double ymin = 1e30;
    double ymax = -1e30;
    bool found = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!plotSamplesMatchView(st, s) || st->plot_data[s].is_implicit) {
            continue;
        }
        const CalcPlotData &d = st->plot_data[s];
        double a = d.local_y ? d.y_min : double(d.y_min_auto);
        double b = d.local_y ? d.y_max : double(d.y_max_auto);
        if (!isfinite(a) || !isfinite(b) || a > b) continue;
        if (!found || a < ymin) ymin = a;
        if (!found || b > ymax) ymax = b;
        found = true;
    }
    if (!found) return false;
    applyAutoYRange(st, ymin, ymax);
    return true;
}

static bool usableAxis(double lo, double hi, int count = PLOT_W) {
    const double span = hi - lo;
    if (!(span > 0) || !isfinite(span) || !isfinite(PLOT_W / span)) return false;
    // Testing just the first/last addition accepts a step barely over
    // half an ULP. Interior columns can still repeat (1e15..1e15+20).
    // Bound the largest *inward* binary64 gap, not the outward gap at
    // a power of two. Exactly one representable value per column is OK.
    static_assert(sizeof(double)==8 && DBL_MANT_DIG==53, "binary64 axes");
    double edge = fabs(lo) > fabs(hi) ? fabs(lo) : fabs(hi), prev;
    uint64_t bits;
    memcpy(&bits, &edge, sizeof(bits));
    --bits;
    memcpy(&prev, &bits, sizeof(prev));
    return span >= (edge - prev) * (count-1);
}

// Pan is a transaction: never publish one overflowing endpoint to the
// sampler or discard a precise Trace position on a rejected move.
static bool panAxis(CalcState *st, double &lo, double &hi, int direction, int count=PLOT_W) {
    const double delta = direction * 0.15 * (hi - lo);
    const double next_lo = lo + delta, next_hi = hi + delta;
    if (!usableAxis(next_lo, next_hi, count) || next_lo == lo || next_hi == hi) {
        setToast(st, UI_TR("Pan: range/precision limit","平移已达范围或精度上限"));
        return false;
    }
    lo = next_lo;
    hi = next_hi;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
    return true;
}

static double tableStep(const CalcState *st) {
    return st->table_custom_step > 0.0 ? st->table_custom_step :
           kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
}

static double tableCoordinate(double anchor, double step, int row) {
    return row == 0 ? anchor : anchor + step * (double)row;
}

static double tableX(const CalcState *st) {
    return tableCoordinate(st->table_x0, tableStep(st), st->table_row);
}

static bool usableTable(double anchor, double step, int row = 0) {
    if (!(step > 0) || !isfinite(step) || row > INT32_MAX - 6) return false;
    // Validate exactly the expression used to render each visible row
    // plus the next page boundary, including the interior rounding cases.
    double prev = tableCoordinate(anchor, step, row);
    if (!isfinite(prev)) return false;
    for (int i = 1; i <= 6; ++i) {
        const double next = tableCoordinate(anchor, step, row + i);
        if (!(next > prev) || !isfinite(next)) return false;
        prev = next;
    }
    return true;
}

// On a 12-character axis, a valid dx can be much smaller than the
// displayed unit in the last place. Avoid changing scale for ordinary
// tables; 5 significant digits suffice for the narrowest fallback cell.
static uint8_t tableDigits(const CalcState *st, int delta = 0) {
    if (st->table_detail) return 17;
    const double mag = fabs(tableX(st)), step = tableStep(st);
    if (mag * 1.25e-4 < step) return 9;
    if (mag * 1e-12 > step) return 0;
    // Only in the transition band: confirm that *all* actual labels fit
    // without aliasing. Changing format forces a full repaint below.
    // During a valid one-row scroll five labels from a 12-digit frame
    // already passed both checks. Recheck the incoming adjacent pair.
    if (st->table_digits != 12) delta = 0;
    char prev[13] = {}, value[32];
    for (int r=delta > 0 ? 4 : 0; r<(delta < 0 ? 2 : 6); ++r) {
        const double x = tableCoordinate(st->table_x0, step, st->table_row+r);
        calc_decimal::format(value, x, 12);
        if (strlen(value) >= sizeof(prev) || !strcmp(value, prev)) return 0;
        strcpy(prev, value);
    }
    return 12;
}

static int tableBand(int row) { return (row / 1000) * 1000; }

static double tableBase(const CalcState *st) {
    // Keep the same origin while moving inside a band. Use actual rounded
    // grid coordinates, not r*dx (which can be different by one ULP).
    return tableCoordinate(st->table_x0, tableStep(st), tableBand(st->table_row));
}

static void tableChoose(CalcState *st, int slot, bool gridFocus = false) {
    if (!plotSlotEnabled(st, slot)) slot = firstActivePlotSlot(st);
    int before = 0;
    for (int i = 0; i < slot; ++i) before += plotSlotEnabled(st, i);
    const int offset = before > 0 && before + 1 == activePlotCount(st) ? before-1 : before;
    // The grid highlights the X row, not the active curve. If the same
    // columns remain visible, only the heading and copy softkeys change.
    // Pending worker results, an overlay, or an unpainted burst must still
    // take the old redraw path (also used by the focused detail rows).
    const bool reuse = gridFocus && !st->table_detail && offset == st->table_col_offset &&
                       !st->dirty_mask && !st->toast_until_ms && !st->plot_pending &&
                       !st->plot_compile_queue && !st->engine.isBusy();
    st->table_col_offset = offset;
    st->table_fn = slot;
    st->dirty_mask = reuse ? CALC_DIRTY_TOP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

static void applySquareYRange(CalcState *st, double center_y) {
    if (st == NULL) return;
    double x_span = st->plot_x_max - st->plot_x_min;
    if (!(x_span > 0.0) || !isfinite(x_span)) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        x_span = PLOT_DEFAULT_XMAX - PLOT_DEFAULT_XMIN;
    }
    double half_y = 0.5 * x_span * PLOT_PIXEL_ASPECT;
    if (!usableAxis(center_y - half_y, center_y + half_y, CALC_PLOT_IMPL_H)) center_y = 0;
    st->plot_y_min = center_y - half_y;
    st->plot_y_max = center_y + half_y;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
}

static void ensureSquareCurveVisible(CalcState *st) {
    if (st == NULL) return;
    double raw_min = 1e30, raw_max = -1e30;
    bool any_visible = false;
    bool any_finite = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!plotSamplesMatchView(st, s)) continue;
        const CalcPlotData &d = st->plot_data[s];
        if (d.is_implicit || d.count <= 0) continue;
        for (int i = 0; i < d.count; i++) {
            double y = d.sampleY(i);
            if (!isfinite(y)) continue;
            any_finite = true;
            if (y >= st->plot_y_min && y <= st->plot_y_max) {
                any_visible = true;
                break;
            }
            if (y < raw_min) raw_min = y;
            if (y > raw_max) raw_max = y;
        }
        if (any_visible) return;
    }
    if (!any_finite || any_visible) return;

    double half_y = 0.5 * (st->plot_y_max - st->plot_y_min);
    if (!(half_y > 0.0)) return;
    double cy = 0.5 * (raw_min + raw_max);
    if ((raw_max - raw_min) > 1.6 * half_y) {
        cy = (raw_min > st->plot_y_max) ? (raw_min + 0.6 * half_y) : (raw_max - 0.6 * half_y);
    }
    applySquareYRange(st, cy);
}

static void queuePlotCompile(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (st->plot_pending && st->plot_pending_slot == slot &&
        st->plot_pending_revision == st->plot_revision[slot] &&
        st->plot_pending_deg == st->deg_mode &&
        st->pending_x_min == st->plot_x_min && st->pending_x_max == st->plot_x_max &&
        st->pending_y_min == st->plot_y_min && st->pending_y_max == st->plot_y_max) {
        // SYMB -> PLOT -> NUM may request the very same in-flight result.
        st->plot_compile_queue &= (uint8_t)~(1U << slot);
        return;
    }
    st->plot_compile_queue |= (uint8_t)(1U << slot);
}

static bool plotSlotPending(const CalcState *st, int slot) {
    return ((st->plot_compile_queue & (1U << slot)) != 0U) ||
           (st->plot_pending && st->plot_pending_slot == slot);
}

static void startQueuedPlotCompile(CalcState *st) {
    if (st->plot_compile_queue == 0U || st->plot_pending ||
        !st->engine.isReady() || st->engine.isBusy()) return;

    /* Drain the 4 slots independently. A new viewport replaces a queued
     * request for a slot while leaving other slots' requests intact. */
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        uint8_t bit = (uint8_t)(1U << slot);
        if ((st->plot_compile_queue & bit) == 0U) continue;
        if (!plotSlotEnabled(st, slot)) {
            st->plot_compile_queue &= (uint8_t)~bit;
            continue;
        }
        // The slot is invalidated on every edit and CAS reset. Reuse only
        // the program of a previously accepted result at the same angle mode.
        const bool reuse = st->plot_data[slot].used_fast_rpn &&
                           st->plot_deg_compiled[slot] == st->deg_mode &&
                           st->engine.isImplicitPlot(slot) && st->engine.hasFastPlot(slot);
        if (!st->engine.beginPlotCompile(st->plot_expr[slot], st->deg_mode,
                                         st->plot_x_min, st->plot_x_max,
                                         st->plot_y_min, st->plot_y_max,
                                         PLOT_W, slot, reuse)) return;
        st->plot_compile_queue &= (uint8_t)~bit;
        if (!reuse) st->plot_data[slot].used_fast_rpn = false;
        st->plot_pending = true;
        st->plot_pending_slot = slot;
        st->pending_x_min = st->plot_x_min;
        st->pending_x_max = st->plot_x_max;
        st->pending_y_min = st->plot_y_min;
        st->pending_y_max = st->plot_y_max;
        st->plot_pending_revision = st->plot_revision[slot];
        st->plot_pending_deg = st->deg_mode;
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

static bool plotSamplesMatchView(const CalcState *st, int slot) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSlotEnabled(st, slot) || !data.valid ||
        st->plot_deg_compiled[slot] != st->deg_mode || plotSlotPending(st, slot) ||
        data.x_min != st->plot_x_min || data.x_max != st->plot_x_max) {
        return false;
    }
    if (data.is_implicit &&
        (data.y_min != st->plot_y_min || data.y_max != st->plot_y_max)) {
        return false;
    }
    return true;
}

static bool plotRpnReady(const CalcState *st, int slot) {
    return !st->reset_pending && !plotSlotPending(st, slot) &&
           st->plot_deg_compiled[slot] == st->deg_mode && st->plot_data[slot].used_fast_rpn &&
           st->engine.hasFastPlot(slot);
}

static void invalidatePlotSlot(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (slot == st->measured_slot) st->measured_slot = -1;
    ++st->plot_revision[slot];
    st->plot_data[slot].valid = false;
    st->plot_data[slot].used_fast_rpn = false;
    st->plot_data[slot].is_implicit = false;
    st->plot_data[slot].err_msg[0] = '\0';
    st->plot_data[slot].clearLocalY();
    st->plot_data[slot].releaseImplicitBits();
}

static bool initialPlotWindow(const CalcState *st) {
    return !st->plot_y_fitted && !st->plot_autofit_pending &&
           st->plot_x_min == PLOT_DEFAULT_XMIN && st->plot_x_max == PLOT_DEFAULT_XMAX &&
           st->plot_y_min == PLOT_DEFAULT_YMIN && st->plot_y_max == PLOT_DEFAULT_YMAX;
}

static void clearPlotSlot(CalcState *st, int slot) {
    if (slot == 0) st->plot_starter = false;
    st->plot_expr[slot][0] = '\0';
    st->plot_enabled[slot] = false;
    st->plot_compile_queue &= (uint8_t)~(1U << slot);
    invalidatePlotSlot(st, slot);
    if (st->plot_trace_fn == slot) st->plot_trace_fn = firstActivePlotSlot(st);
}

static bool anyPlotImplicit(const CalcState *st) {
    if (st == NULL) return false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s) &&
            (st->plot_data[s].is_implicit || st->engine.isImplicitPlot(s))) {
            return true;
        }
    }
    return false;
}

// Auto Y and automatic centering belong to the viewport. A failed last
// slot must not suppress the usable curves, or cause that slot to be retried.
// Known implicit bitmaps do not contribute a y range; fit before drawing
// them again when the remaining explicit curves are already available.
static void settlePlotView(CalcState *st) {
    if (!st->plot_autofit_pending && !st->plot_autocenter_pending) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (plotSlotEnabled(st, slot) && plotSlotPending(st, slot) &&
            !st->plot_data[slot].is_implicit) return;
    }
    const bool fit = st->plot_autofit_pending;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    const double lo = st->plot_y_min, hi = st->plot_y_max;
    if (fit) {
        if (!applyMergedAutoYRange(st)) {
            setToast(st, UI_TR("Auto Y needs a real y=f(x)","自动 Y 需要实数曲线 y=f(x)"));
            return;
        }
        st->plot_y_fitted = true;
    } else if (!st->plot_y_fitted) {
        ensureSquareCurveVisible(st);
    }
    if (lo == st->plot_y_min && hi == st->plot_y_max) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        const CalcPlotData &data = st->plot_data[slot];
        if (plotSlotEnabled(st, slot) && data.valid && data.is_implicit &&
            !plotSamplesMatchView(st, slot)) {
            queuePlotCompile(st, slot);
        }
    }
}

static void resamplePlot(CalcState *st) {
    if (st == NULL) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (!plotSlotEnabled(st, slot) || plotSamplesMatchView(st, slot)) continue;
        if (plotRpnReady(st, slot) && !st->engine.isImplicitPlot(slot)) {
            st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                    PLOT_W, st->deg_mode, &st->plot_data[slot], slot,
                                    st->plot_sort_scratch);
        } else {
            queuePlotCompile(st, slot);
        }
    }
    settlePlotView(st);
    startQueuedPlotCompile(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A moving viewport is not a new sample cache. Keep all authoritative
// ordinates unchanged while the key is held; this lets the release repaint
// use precisely the same RPN and pixel columns as a sequence of taps.
static bool canPreviewViewport(const CalcState *st) {
    if (st->mode != MODE_PLOT || st->popup != POPUP_NONE ||
        // Live slopes include window-dependent secants: keep the full samples.
        st->plot_trace_slope || st->plot_pending || st->plot_compile_queue || st->reset_pending ||
        st->plot_autofit_pending || st->plot_autocenter_pending ||
        st->engine.isBusy()) return false;
    bool any = false;
    for (int i = 0; i < CALC_PLOT_SLOTS; ++i) {
        if (!plotSlotEnabled(st, i)) continue;
        if (!plotRpnReady(st, i) || st->engine.isImplicitPlot(i) ||
            st->plot_data[i].is_implicit) return false;
        any = true;
    }
    return any;
}

static void moveViewport(CalcState *st, bool repeat) {
    st->plot_motion = repeat && canPreviewViewport(st);
    if (st->plot_motion) st->dirty_mask = CALC_DIRTY_FULL;
    else resamplePlot(st);
}

static void finishViewport(CalcState *st) {
    if (!st->plot_motion) return;
    st->plot_motion = false;
    resamplePlot(st);
}


static double plotPixelToX(const CalcState *st, int px) {
    if (px <= 0) return st->plot_x_min;
    if (px >= PLOT_W-1) return st->plot_x_max;
    return st->plot_x_min +
           ((double)px / (double)(PLOT_W - 1)) * (st->plot_x_max - st->plot_x_min);
}

static double traceX(const CalcState *st) {
    if (!isfinite(st->trace_exact_x)) return plotPixelToX(st,st->trace_px);
    // A Jump/NUM/solver result need not be a sampled column. Step from
    // that point, never an accumulated sum or a rounded screen x. The
    // anchor is exact on return. Both view limits remain reachable.
    const int delta = st->trace_px - st->anchor_px;
    if (!delta) return st->trace_exact_x;
    if (st->trace_px <= 0) return st->plot_x_min;
    if (st->trace_px >= PLOT_W-1) return st->plot_x_max;
    const double step = (st->plot_x_max-st->plot_x_min)/(PLOT_W-1);
    const double x = st->trace_exact_x + delta*step;
    return x < st->plot_x_min ? st->plot_x_min : (x > st->plot_x_max ? st->plot_x_max : x);
}

static bool plotEvalAtX(const CalcState *st, int slot, double x, double *y_out) {
    if (!plotSlotEnabled(st, slot) ||
        st->reset_pending || plotSlotPending(st, slot) ||
        st->plot_deg_compiled[slot] != st->deg_mode) return false;
    if (plotRpnReady(st, slot)) {
        return st->engine.evalPlotPointFast(x, st->deg_mode, y_out, slot);
    }
    const CalcPlotData &data = st->plot_data[slot];
    if (!data.valid || data.count < 2 || !(data.x_max > data.x_min) ||
        !(x >= data.x_min && x <= data.x_max)) return false;
    if (slot == st->measured_slot && x == st->measured_x) {
        *y_out = st->measured_y;
        return true;
    }
    double pos = (x - data.x_min) / (data.x_max - data.x_min) * (data.count - 1);
    int idx = (int)pos;
    double y = data.sampleY(idx);
    if (!isfinite(y)) return false;

    if (idx < data.count - 1 && pos != idx) {
        double next = data.sampleY(idx + 1);
        if (!isfinite(next)) return false;
        y += (pos - idx) * (next - y);
    }
    *y_out = y;
    return true;
}

static bool plotGetImplicitTraceY(const CalcState *st, int slot, int px,
                                    double x, double *y_out) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit || (unsigned)px >= CALC_PLOT_IMPL_W) {
        return false;
    }

    const uint8_t *bits = data.implicit_bits;
    double run_mid_py[12];
    int run_cnt = 0;
    int py = 0;
    while (py < CALC_PLOT_IMPL_H && run_cnt < 12) {
        while (py < CALC_PLOT_IMPL_H && !calcPlotImplTestBit(bits, px, py)) {
            py++;
        }
        if (py >= CALC_PLOT_IMPL_H) break;
        int start_py = py;
        while (py < CALC_PLOT_IMPL_H && calcPlotImplTestBit(bits, px, py)) {
            py++;
        }
        run_mid_py[run_cnt++] = 0.5 * (double)(start_py + py - 1);
    }

    if (run_cnt == 0) return false;
    int idx = st->plot_trace_branch % run_cnt;
    if (idx < 0) idx += run_cnt;

    double y_span = st->plot_y_max - st->plot_y_min;
    if (!(y_span > 0.0)) return false;
    double dy_px = y_span / (double)(CALC_PLOT_IMPL_H - 1);
    double y_center = st->plot_y_max - run_mid_py[idx] * dy_px;

    if (plotRpnReady(st, slot) && st->engine.isImplicitPlot(slot)) {
        double y0 = y_center - 2.0 * dy_px;
        double y1 = y_center + 2.0 * dy_px;
        const int steps = 16;
        double step = (y1 - y0) / (double)steps;
        double prev_y = y0, prev_f = 0.0;
        bool prev_ok = false;
        double best_y = y_center, best_abs_f = 1e300;
        for (int s = 0; s <= steps; s++) {
            double cy = y0 + step * (double)s;
            double cf = 0.0;
            if (!st->engine.evalImplicitPointFast(x, cy, st->deg_mode, &cf, slot)) {
                prev_ok = false;
                continue;
            }
            if (fabs(cf) < best_abs_f) {
                best_abs_f = fabs(cf);
                best_y = cy;
            }
            if (prev_ok && (cf == 0.0 || (cf < 0.0) != (prev_f < 0.0))) {
                double a = prev_y, fa = prev_f;
                double b = cy;
                for (int it = 0; it < 16; it++) {
                    double m = 0.5 * (a + b);
                    double fm = 0.0;
                    if (!st->engine.evalImplicitPointFast(x, m, st->deg_mode, &fm, slot)) break;
                    if (fm == 0.0) { a = b = m; break; }
                    if ((fa < 0.0) != (fm < 0.0)) { b = m; }
                    else { a = m; fa = fm; }
                }
                *y_out = 0.5 * (a + b);
                return true;
            }
            prev_y = cy;
            prev_f = cf;
            prev_ok = true;
        }
        *y_out = best_y;
        return true;
    }

    *y_out = y_center;
    return true;
}

static void openPlotSetupPopup(CalcState *st);
static void enterTableMode(CalcState *st, bool explicit_setup = false);
static void openJumpXPopup(CalcState *st);
static void openIntegral(CalcState *st, int slot);

static int plotGetImplicitBranchCount(const CalcState *st, int slot, int px) {
    if (st == NULL || slot < 0 || slot >= CALC_PLOT_SLOTS) return 0;
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit ||
        data.implicit_bits == NULL || (unsigned)px >= CALC_PLOT_IMPL_W) {
        return 0;
    }
    const uint8_t *bits = data.implicit_bits;
    int run_cnt = 0;
    int py = 0;
    while (py < CALC_PLOT_IMPL_H && run_cnt < 12) {
        while (py < CALC_PLOT_IMPL_H && !calcPlotImplTestBit(bits, px, py)) py++;
        if (py >= CALC_PLOT_IMPL_H) break;
        while (py < CALC_PLOT_IMPL_H && calcPlotImplTestBit(bits, px, py)) py++;
        run_cnt++;
    }
    return run_cnt;
}

static bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = traceX(st);
    if (x_out != NULL) *x_out = x;

    int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    double y = NAN;
    if (fn >= 0) {
        if (st->plot_data[fn].is_implicit) {
            if (!plotGetImplicitTraceY(st, fn, st->trace_px, x, &y)) {
                y = NAN;
            }
        } else if (!plotEvalAtX(st, fn, x, &y)) {
            y = NAN;
        }
    }
    if (y_out != NULL) *y_out = y;
    return isfinite(y);
}

static void plotJumpTraceToX(CalcState *st, double x) {
    double span = st->plot_x_max - st->plot_x_min;
    if (!(span > 0.0)) return;
    if (!isfinite(x) || x < st->plot_x_min || x > st->plot_x_max) return;
    int px = (int)lround(((x - st->plot_x_min) / span) * (double)(PLOT_W - 1));
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    static_assert(PLOT_W<=256,"Trace anchor must fit in one byte");
    st->trace_needs_pick = false;
    st->trace_exact_x = x;
    st->anchor_px = px;
    st->trace_px = px;
    st->plot_trace_mode = true;
}

static void showPlotAnalysis(CalcState *st, int slot, const CalcRootResult &r) {
    if (r.action == PLOT_INTEGRAL) {
        // Keep the bounds and result available for correction and reversal.
        // No Trace jump, interpolated point, history entry, or new Ans.
        if (st->popup != POPUP_INTEGRAL) return;
        char *answer = st->form_buf[2];
        if (r.found && !r.aborted) {
            char value[32];
            calc_decimal::format(value, r.integral, 8);
            answer[0] = '~';
            answer[1] = ' ';
            copyStrSafe(answer+2, sizeof(st->form_buf[2])-2, value);
        } else {
            const char *why = r.aborted ? UI_TR("Cancelled","已取消") :
                r.integral_status == INTEGRAL_DOMAIN ? UI_TR("Domain error or pole","定义域错误或极点") :
                r.integral_status == INTEGRAL_UNSUPPORTED ? UI_TR("Try int() in Calc","可在 Calc 用 int()") :
                UI_TR("Unresolved: check bounds","未完成，检查上下限");
            copyStrSafe(answer, sizeof(st->form_buf[2]), why);
        }
        return;
    }
    if (r.aborted) {
        setToast(st, UI_TR("Cancelled","已取消"));
        return;
    }
    if (!r.found) {
        const char *err = r.action == PLOT_ROOT ? UI_TR("No root found","没有找到零点") :
                          r.action == PLOT_INTERSECTION ? UI_TR("No intersection found","没有找到交点") :
                          r.action == PLOT_SLOPE ? UI_TR("No stable slope here","此处斜率不稳定") : UI_TR("No stable extremum","未找到稳定极值");
        setToast(st, err);
        return;
    }
    if (!st->plot_data[slot].is_implicit && !plotRpnReady(st, slot)) {
        st->measured_slot = slot;
        st->measured_x = r.x;
        st->measured_y = r.y;
    }
    char sx[16], sy[16];
    if (r.action == PLOT_SLOPE) {
        formatCompactNum(r.x, sx, sizeof(sx));
        formatCompactNum(r.slope, sy, sizeof(sy));
        snprintf(st->scratch, sizeof(st->scratch), "f%d'(%s) = %s", slot + 1, sx, sy);
    } else {
        st->plot_trace_fn = slot;
        plotJumpTraceToX(st, r.x);
        const char *what = r.action == PLOT_ROOT ? "Root" :
                           r.action == PLOT_INTERSECTION ? "Isect" :
                           r.action == PLOT_MINIMUM ? "Min" : "Max";
        if (widePlotValue(r.x) || widePlotValue(r.y)) {
            plotReadout(st->scratch,what,r.x,r.y,st->plot_x_max-st->plot_x_min,
                        st->plot_y_max-st->plot_y_min,(236-8)/6,false,false,true);
        } else {
            formatCompactNum(r.x, sx, sizeof(sx));
            formatCompactNum(r.y, sy, sizeof(sy));
            snprintf(st->scratch, sizeof(st->scratch), "%s x=%s y=%s", what, sx, sy);
        }
    }
    setToast(st, st->scratch);
}

static void runPlotAnalysis(CalcState *st, int action) {
    if (st == NULL) return;
    double a0 = st->plot_x_min;
    double b0 = st->plot_x_max;
    if (!(b0 > a0)) return;

    if (action == 5) { /* Jump to x=... */
        openJumpXPopup(st);
        return;
    }
    if (action == 6) { /* Window Setup */
        openPlotSetupPopup(st);
        return;
    }
    if (action == 7) { /* Value Table (NUM) */
        enterTableMode(st);
        return;
    }

    int fk = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    if (fk < 0) {
        setToast(st, UI_TR("No active curve","没有选中曲线"));
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    st->plot_trace_fn = fk;

    if (action == 8) {
        openIntegral(st, fk);
        return;
    }
    const CalcPlotAction op = static_cast<CalcPlotAction>(action);
    const bool intersection = op == PLOT_INTERSECTION;
    CalcRootResult direct{};
    const bool measure = op == PLOT_SLOPE || op == PLOT_MINIMUM || op == PLOT_MAXIMUM;
    if (op != PLOT_SLOPE) st->trace_needs_pick = true;
    int fj = intersection ? nextActivePlotSlot(st, fk, 1) : fk;
    if (st->plot_pending || st->plot_compile_queue != 0U || st->engine.isBusy()) {
        setToast(st, UI_TR("Wait for calculation","请等待计算完成"));
    } else if (!plotSamplesMatchView(st, fk)) {
        setToast(st, UI_TR("Active curve invalid","当前曲线无效"));
    } else if (intersection && (fj < 0 || fj == fk || !plotSamplesMatchView(st, fj))) {
        setToast(st, UI_TR("Enable 2+ curves in SYMB","请在 SYMB 启用两条或更多曲线"));
    } else if (intersection && st->plot_data[fk].is_implicit && st->plot_data[fj].is_implicit) {
        setToast(st, UI_TR("Need 1 explicit y=f(x)","需要一条显式曲线 y=f(x)"));
    } else if (measure && (st->plot_data[fk].is_implicit || st->engine.isImplicitPlot(fk))) {
        setToast(st, UI_TR("Use explicit y=f(x)","请使用显式曲线 y=f(x)"));
    } else if (!measure && plotRpnReady(st, fk) && (!intersection || plotRpnReady(st, fj)) &&
               st->engine.tryDirectRoot(intersection, fk, fj, st->deg_mode, a0, b0, traceX(st), direct)) {
        // A bounded inverse verified with the original RPN needs no CAS
        // round trip. A following NUM in this key batch sees the new x.
        showPlotAnalysis(st, fk, direct);
    } else if (measure && plotRpnReady(st, fk)) {
        showPlotAnalysis(st, fk, st->engine.measureFastPlot(
            op, st->plot_data[fk], st->deg_mode, traceX(st)));
    } else {
        const double near_x = traceX(st);
        st->plot_root_slot1 = fk;
        st->plot_root_slot2 = fj;
        // Only the worker may touch Giac. Slow curves used to measure the
        // straight lines drawn between 64 samples instead of the function.
        const bool sent = measure
            ? st->engine.beginPlotMeasure(op, fk, st->deg_mode, a0, b0, near_x)
            : st->engine.beginPlotRootForSlots(intersection, fk, fj, st->deg_mode, a0, b0, near_x);
        if (sent) {
            st->follow_root = true;
            setToast(st, measure ? UI_TR("Measuring...","正在测量…") :
                     intersection ? UI_TR("Finding intersect...","正在求交点…") : UI_TR("Finding root...","正在求零点…"));
        } else setToast(st, UI_TR("CAS unavailable","CAS 不可用"));
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static double niceGridStep(double span, int target_lines) {
    if (!(span > 0.0) || !isfinite(span) || target_lines <= 0) return 1.0;
    double raw = span / (double)target_lines;
    if (!(raw > 0.0) || !isfinite(raw)) return 1.0;
    double p10 = pow(10.0, floor(log10(raw)));
    if (!(p10 > 0.0) || !isfinite(p10)) return 1.0;
    double norm = raw / p10;
    double nice;
    if (norm <= 1.5) nice = 1.0;
    else if (norm <= 3.5) nice = 2.0;
    else if (norm <= 7.5) nice = 5.0;
    else nice = 10.0;
    return nice * p10;
}

static bool plotMapY(double y, double y_min, double y_max, int *py_out) {
    if (!isfinite(y)) return false;
    double span = y_max - y_min;
    if (!(span > 0.0) || !isfinite(span)) return false;
    double t = (y_max - y) / span;
    if (t < -4.0) t = -4.0;
    if (t > 5.0) t = 5.0;
    *py_out = PLOT_Y0 + (int)lround(t * (double)(PLOT_H - 1));
    return true;
}

static inline int fastPlotRound(double v) {
    // Cancellation in clipped high-dynamic-range segments can overshoot.
    if (!(v > -32768.0)) return -32768;
    if (v > 32768.0) return 32768;
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawClippedMathSegment(UI_Display *disp,
                       double x0, double y0, double x1, double y1,
                       double x_min, double x_max, double y_min, double y_max,
                       double x_scale, double y_scale,
                       uint8_t col, bool thick) {
    if (!isfinite(x0) || !isfinite(y0) || !isfinite(x1) || !isfinite(y1)) return;
    if ((y0 < y_min && y1 < y_min) || (y0 > y_max && y1 > y_max)) return;
    if ((x0 < x_min && x1 < x_min) || (x0 > x_max && x1 > x_max)) return;

    double dx = x1 - x0;
    double dy = y1 - y0;
    double t0 = 0.0;
    double t1 = 1.0;

    auto clipTest = [&](double p, double q) -> bool {
        if (p == 0.0) return q >= 0.0;
        double r = q / p;
        if (p < 0.0) {
            if (r > t1) return false;
            if (r > t0) t0 = r;
        } else {
            if (r < t0) return false;
            if (r < t1) t1 = r;
        }
        return true;
    };

    // Liang-Barsky is only needed on axes with an outside endpoint.
    // In-view segments dominate dense plots; each skipped pair saves up
    // to two software double divisions on ARM926. Keep the same endpoint
    // reconstruction and rounding for pixel-identical output.
    const bool clip_x = x0 < x_min || x1 < x_min || x0 > x_max || x1 > x_max;
    const bool clip_y = y0 < y_min || y1 < y_min || y0 > y_max || y1 > y_max;
    if ((clip_x && (!clipTest(-dx, x0 - x_min) || !clipTest(dx, x_max - x0))) ||
        (clip_y && (!clipTest(-dy, y0 - y_min) || !clipTest(dy, y_max - y0)))) {
        return;
    }

    double cx0 = x0 + t0 * dx;
    double cy0 = y0 + t0 * dy;
    double cx1 = x0 + t1 * dx;
    double cy1 = y0 + t1 * dy;

    int px0 = PLOT_X0 + fastPlotRound((cx0 - x_min) * x_scale);
    int py0 = PLOT_Y0 + fastPlotRound((y_max - cy0) * y_scale);
    int px1 = PLOT_X0 + fastPlotRound((cx1 - x_min) * x_scale);
    int py1 = PLOT_Y0 + fastPlotRound((y_max - cy1) * y_scale);

    if (px0 < PLOT_X0) px0 = PLOT_X0;
    if (px0 > PLOT_X1) px0 = PLOT_X1;
    if (px1 < PLOT_X0) px1 = PLOT_X0;
    if (px1 > PLOT_X1) px1 = PLOT_X1;
    if (py0 < PLOT_Y0) py0 = PLOT_Y0;
    if (py0 > PLOT_Y1) py0 = PLOT_Y1;
    if (py1 < PLOT_Y0) py1 = PLOT_Y0;
    if (py1 > PLOT_Y1) py1 = PLOT_Y1;

    if (px0 == px1 && py0 == py1) {
        disp->draw_point((uint32_t)px0, (uint32_t)py0, col);
        if (thick && py0 + 1 <= PLOT_Y1) {
            disp->draw_point((uint32_t)px0, (uint32_t)(py0 + 1), col);
        }
        return;
    }

    disp->draw_line((uint32_t)px0, (uint32_t)py0, (uint32_t)px1, (uint32_t)py1, col);
    if (thick) {
        int adx = (px1 >= px0) ? (px1 - px0) : (px0 - px1);
        int ady = (py1 >= py0) ? (py1 - py0) : (py0 - py1);
        if (adx >= ady) {
            int oy = (py0 + 1 <= PLOT_Y1 && py1 + 1 <= PLOT_Y1) ? 1 : -1;
            disp->draw_line((uint32_t)px0, (uint32_t)(py0 + oy),
                            (uint32_t)px1, (uint32_t)(py1 + oy), col);
        } else {
            int ox = (px0 + 1 <= PLOT_X1 && px1 + 1 <= PLOT_X1) ? 1 : -1;
            disp->draw_line((uint32_t)(px0 + ox), (uint32_t)py0,
                            (uint32_t)(px1 + ox), (uint32_t)py1, col);
        }
    }
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawPoleBranch(UI_Display *disp, const CalcEngine &engine, int slot, bool deg_mode,
               double x_in, double y_in, double x_other, double y_other,
               double x_min, double x_max, double y_min, double y_max,
               double x_scale, double y_scale, uint8_t col, bool thick) {
    if (y_in < y_min || y_in > y_max) return;

    double xg = x_in;
    double yg = y_in;
    double xb = x_other;
    for (int k = 0; k < 10; k++) {
        double xm = 0.5 * (xg + xb);
        double ym = 0.0;
        if (engine.evalPlotPointFast(xm, deg_mode, &ym, slot) &&
            fabs(ym) < 1e30 &&
            ((ym - yg) * (y_other - yg) <= 0.0)) {
            xg = xm;
            yg = ym;
            if (yg < y_min || yg > y_max) break;
        } else {
            xb = xm;
        }
    }
    if (xg != x_in || yg != y_in) {
        drawClippedMathSegment(disp, x_in, y_in, xg, yg,
                               x_min, x_max, y_min, y_max,
                               x_scale, y_scale, col, thick);
    }
}

static void closePopup(CalcState *st) {
    if (st == NULL) return;
    if (st->popup==POPUP_RECURRENCE) st->alpha=st->rec.savedAlpha;
    st->shift = 0;
    st->popup = POPUP_NONE;
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Symb edits in place: preserve all four slot names, check marks and
// swatches. Only the horizontally scrolled viewport is narrower.
static constexpr int SYMB_VIS=30;
static constexpr int symbY(int slot) { return 16+20*slot; }

static CalcEditor *activeEditor(CalcState *st, int *vis_chars_out) {
    if ((st->mode == MODE_SYMB || st->mode == MODE_PLOT) && st->plot_editing_fx) {
        if (vis_chars_out != NULL) *vis_chars_out = SYMB_VIS;
        return &st->plot_edit;
    }
    if (vis_chars_out != NULL) *vis_chars_out = CALC_ED_VIS_CHARS;
    return &st->editor;
}

static void returnToCalc(CalcState *st) {
    closePopup(st);
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_CALC;
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    resetCursorBlink(st);
    refreshIndicators(st, false);
}

static void enterSymbMode(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->hist_focus = -1;
    st->mode = MODE_SYMB;
    st->plot_editing_fx = false;
    if (st->symb_sel < 0 || st->symb_sel >= CALC_PLOT_SLOTS) st->symb_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Every entry path (including setup, history and SYMB) needs current samples.
static bool requirePlotSlot(CalcState *st) {
    if (!plotSlotEnabled(st, st->plot_trace_fn)) {
        st->plot_trace_fn = firstActivePlotSlot(st);
        st->plot_trace_branch = 0;
    }
    if (st->plot_trace_fn >= 0) return true;
    enterSymbMode(st);
    setToast(st, UI_TR("Enter or enable a curve","请先输入或启用曲线"));
    return false;
}

static void enterTableMode(CalcState *st, bool explicit_setup) {
    closePopup(st);
    st->shift = st->alpha = 0;
    st->hist_focus = -1;
    if (!requirePlotSlot(st)) return;
    if (!explicit_setup && st->mode == MODE_PLOT && st->plot_trace_mode) {
        const double x = traceX(st); // includes off-pixel exact roots and Jump X
        if (!usableTable(x, tableStep(st))) {
            setToast(st, UI_TR("Trace x needs larger dx: SH+NUM","请用 SH+NUM 调大 dx"));
            return;
        }
        st->table_x0 = x;
        st->table_row = 0;
    }
    if (st->mode != MODE_TABLE) st->table_detail = false;
    if (st->mode != MODE_TABLE || !plotSlotEnabled(st, st->table_fn)) {
        tableChoose(st, st->mode == MODE_SYMB && plotSlotEnabled(st, st->symb_sel) ?
                        st->symb_sel : st->plot_trace_fn);
    }
    st->mode = MODE_TABLE;
    resamplePlot(st);
}

// A table row may lie outside the old graph. Recenter only when necessary,
// and reject unrepresentable windows without destroying either view.
static void tableToPlot(CalcState *st) {
    const double x = tableX(st);
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = (st->plot_x_max - st->plot_x_min) * 0.5;
    if (!isfinite(x) || (outside && !usableAxis(x - half, x + half))) {
        setToast(st, UI_TR("X needs a wider window","需要更宽的 x 范围"));
        return;
    }
    if (!requirePlotSlot(st)) return;
    if (outside) {
        st->plot_x_min = x - half;
        st->plot_x_max = x + half;
    }
    if (plotSlotEnabled(st, st->table_fn) && st->plot_trace_fn != st->table_fn) {
        st->plot_trace_fn = st->table_fn;
        st->plot_trace_branch = 0;
    }
    st->mode = MODE_PLOT;
    plotJumpTraceToX(st, x);
    resamplePlot(st);
}

static void enterPlotMode(CalcState *st) {
    if (st == NULL) return;
    char prepared[CALC_EXPR_MAX];
    int error=-1;
    const char *candidate = st->hist_focus >= 0 && st->hist_focus < st->hist_count
        ? st->hist[st->hist_focus].expr : prepareMathDraft(st->editor,prepared,error);
    if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error)) return;
    // A two-line system is not a single plottable expression. Keep both
    // equations and all four plot slots unchanged rather than compiling a prefix.
    if (strchr(candidate,'\n')) { setToast(st,UI_TR("Plot one equation at a time","一次只能绘制一条方程")); return; }
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->hist_focus = -1;
    st->mode = MODE_PLOT;
    st->plot_editing_fx = false;
    st->plot_trace_mode = true;
    st->trace_needs_pick = false;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;

    // Import only an explicit choice. Disabled slots still belong to the user.
    while (*candidate == ' ') ++candidate;
    if (!*candidate || strstr(candidate, ":=") || strchr(candidate, '[')) candidate = NULL;

    if (candidate != NULL) {
        int target = -1;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (st->plot_expr[s][0] != '\0' && strcmp(st->plot_expr[s], candidate) == 0) {
                target = s;
                break;
            }
        }
        if (target < 0) {
            for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
                if ((s == 0 && st->plot_starter) || !st->plot_expr[s][0]) {
                    target = s;
                    break;
                }
            }
            if (target < 0) {
                enterSymbMode(st);
                setToast(st, UI_TR("Slots full - clear one first","已满，请先清空一项"));
                return;
            }
            copyStrSafe(st->plot_expr[target], sizeof(st->plot_expr[target]), candidate);
            invalidatePlotSlot(st, target);
            st->plot_autocenter_pending = st->plot_starter
                    ? initialPlotWindow(st) : !st->plot_y_fitted;
        }
        // An explicit import owns f1 even if it exactly matches the preview.
        if (st->plot_starter && target == 0) {
            st->plot_starter = false;
            st->symb_sel = 0;
        }
        st->plot_enabled[target] = true;
        st->plot_trace_fn = target;
    }
    if (requirePlotSlot(st)) resamplePlot(st);
}

static void zoomPlot(CalcState *st, double factor, bool repeat=false) {
    if (st == NULL) return;
    double cx = st->plot_x_min + 0.5 * (st->plot_x_max - st->plot_x_min);
    double cy = st->plot_y_min + 0.5 * (st->plot_y_max - st->plot_y_min);

    if (st->plot_trace_mode) {
        double tx = cx;
        double ty = cy;
        if (plotGetTracePoint(st, &tx, &ty)) {
            cx = tx;
            if (ty >= st->plot_y_min && ty <= st->plot_y_max) {
                cy = ty;
            }
        } else {
            cx = tx;
        }
    }

    double hx = 0.5 * (st->plot_x_max - st->plot_x_min) * factor;
    double hy = 0.5 * (st->plot_y_max - st->plot_y_min) * factor;
    if (hx < 1e-6) hx = 1e-6;
    if (hx > 1e8) hx = 1e8;
    if (hy < 1e-6) hy = 1e-6;
    if (hy > 1e8) hy = 1e8;

    if (!usableAxis(cx - hx, cx + hx) || !usableAxis(cy - hy, cy + hy, CALC_PLOT_IMPL_H)) {
        setToast(st, UI_TR("Zoom: range/precision limit","缩放已达范围或精度上限"));
        return;
    }
    st->plot_x_min = cx - hx;
    st->plot_x_max = cx + hx;
    st->plot_y_min = cy - hy;
    st->plot_y_max = cy + hy;
    if (st->plot_trace_mode) {
        // Even-width LCD: resetting to the sample under column 128
        // would walk a stationary cursor by half a pixel on every zoom.
        plotJumpTraceToX(st,cx);
    } else st->trace_exact_x = NAN; // Pan zoom changed the abscissa scale.
    st->plot_y_fitted = false;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    moveViewport(st,repeat);
}

/* ============================================================================
 * Async CAS Evaluation Helpers
 * ============================================================================ */

static bool startEval(CalcState *st, const char *expr, bool approx,
                      unsigned eq_target = 0, const char *first = nullptr,
                      const char *second = nullptr,bool prepared_editor=false) {
    if (st == NULL || expr == NULL) return false;
    bool from_editor = prepared_editor || eq_target || expr == st->editor.buf;
    while (*expr == ' ') expr++;
    if (*expr == '\0') return false;

    if (!st->engine.isReady()) {
        setToast(st, UI_TR("CAS initializing...","CAS 正在启动…"));
        return false;
    }
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st, UI_TR("Busy - press [ON] to cancel","请等，按 ON 可取消"));
        return false;
    }

    st->engine.setNumberDisplay(config_get_calc_digits(), config_get_calc_scientific());
    const bool accepted = first ? st->engine.beginEquationEval(expr, approx, st->deg_mode, first, second)
                                : st->engine.beginEval(expr, approx, st->deg_mode);
    if (accepted) {
        // The retry fixed the incomplete draft; don't overlay its valid result.
        if (st->toast_until_ms && !strcmp(st->toast_msg,UI_TR("Fill the empty field","请先填此处")))
            st->toast_until_ms=0;
        st->pending_eq_target = eq_target;
        copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
        retireResultView(st);
        st->eval_pending = true;
        st->eval_from_editor = from_editor;
    } else {
        st->eval_pending = false;
        setToast(st, UI_TR("CAS engine busy","CAS 正在计算"));
    }
    refreshIndicators(st, false);
    st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
    return st->eval_pending;
}

static bool equationHint(const calc_eq::Info &info, bool two_lines, bool auto_solve,
                         char *out, size_t cap) {
    // The status slot is about 100px in EXACT with a battery display.
    // Use names only if all fit in at most 84px, never a truncated name.
    const char *fallback=nullptr;
    if (!info.rows) {
        if (!two_lines) return false;
        fallback=UI_TR("Fill both eqs","补齐方程");
    } else if (!auto_solve) return false;
    else if (info.domainCheck) fallback=UI_TR("Check domain","检查定义域");
    else if (info.rows==1 && info.count==1) {
        if (strlen(info.vars[0])<=8) {
            const int n=snprintf(out,cap,UI_TR("Solve %.8s","求解 %.8s"),info.vars[0]);
            if (n>=0 && size_t(n)<cap) return true;
        }
        fallback=UI_TR("Solve eq.","求解方程");
    } else if (info.rows==2 && info.count==2) {
        if (strlen(info.vars[0])+strlen(info.vars[1])<=7) {
            const int n=snprintf(out,cap,UI_TR("Solve %.7s,%.7s","求解 %.7s,%.7s"),info.vars[0],info.vars[1]);
            if (n>=0 && size_t(n)<cap) return true;
        }
        fallback=UI_TR("Solve pair","解方程组");
    } else fallback=info.rows==1 ? UI_TR("Choose var.","选择变量") : UI_TR("Need two vars","需要两变量");
    const size_t bytes=strlen(fallback)+1;
    if (bytes>cap) {
        if (cap) out[0]='\0';
        return false;
    }
    memcpy(out,fallback,bytes);
    return true;
}

static bool equationCanAdd(const CalcState *st, const calc_eq::Info &info) {
    return info.rows == 1 && !strchr(st->editor.buf, '\n');
}

static bool equationMenu(CalcState *st) {
    if (!config_get_calc_natural() || !config_get_calc_auto_solve() ||
        !calc_eq::analyze(st->editor.buf).rows) return false;
    st->popup = POPUP_EQUATION;
    st->popup_sel = 0;
    st->shift = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

static unsigned equationChoices(const calc_eq::Info &info) {
    if (info.domainCheck) return 0;
    return info.rows == 1 ? info.count : (info.rows == 2 && info.count == 2 ? 1 : 0);
}

static void submitEquation(CalcState *st, bool raw = false, int target = -1) {
    char prepared[CALC_EXPR_MAX];
    int error;
    const char *expr=prepareMathDraft(st->editor,prepared,error,true);
    if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error)) return;
    const auto info = calc_eq::analyze(expr);
    const bool multiline = strchr(expr, '\n');
    if (multiline && info.rows != 2) {
        setToast(st,UI_TR("Complete both equations","请补齐两个方程"));
        return;
    }
    const bool auto_solve = config_get_calc_auto_solve() && !raw && info.rows;
    if (!auto_solve && !multiline) {
        startEval(st,expr,st->approx_mode,0,nullptr,nullptr,true);
        return;
    }
    if (auto_solve && info.domainCheck) {
        setToast(st,UI_TR("Check domain: Menu > Eq opts or CAS","需检查定义域，菜单→方程"));
        return;
    }
    if (auto_solve && target < 0) {
        if ((info.rows == 1 && info.count != 1) || (info.rows == 2 && info.count != 2)) {
            equationMenu(st);
            return;
        }
        target = 0;
    }
    const unsigned variable = target < 0 ? 0 : unsigned(target);
    char command[CALC_EXPR_MAX];
    if (!calc_eq::command(expr, info, variable, auto_solve, command, sizeof(command))) {
        setToast(st,UI_TR("No room for solve command","求解式超出编辑长度"));
        return;
    }
    // The command is copied to both the async request and the history
    // staging buffer. The editor still owns the original two-line draft.
    startEval(st, command, st->approx_mode, auto_solve ? variable + 1 : 255,
              auto_solve ? info.vars[variable] : nullptr,
              auto_solve && info.rows == 2 ? info.vars[1] : nullptr);
}

static bool evalDraftUnchanged(const CalcState *st) {
    char prepared[CALC_EXPR_MAX];
    EditorClosers omit;
    const auto &ed=st->editor;
    const char *current=ed.buf;
    if (calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit)) {
        calcCopyWithoutOptional(ed.buf,ed.len,omit,prepared);
        current=prepared;
    }
    if (st->pending_eq_target) {
        char command[CALC_EXPR_MAX];
        const bool solve = st->pending_eq_target != 255;
        return calc_eq::command(current, calc_eq::analyze(current),
                                solve ? st->pending_eq_target - 1 : 0, solve,
                                command, sizeof(command)) &&
               strcmp(command, st->pending_expr) == 0;
    }
    while (*current == ' ') ++current;
    return strcmp(current, st->pending_expr) == 0;
}


// F<>D is a display command, never a mode change, eval or history edit.
// The engine supplied both strings at the original evaluation. In DEC the
// second may be a genuine exact form; never rationalise rounded text.
static bool toggleResultView(CalcState *st, int idx) {
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st,UI_TR("F<>D: wait for result","F<>D: 请等待结果"));
        return false;
    }
    if (idx<0 || idx>=st->hist_count) {
        setToast(st,UI_TR("F<>D: calculate a result first","F<>D: 请先算出结果"));
        return false;
    }
    auto &e=st->hist[idx];
    if (idx!=st->hist_count-1 || e.view==CalcHistoryText::View::Archived) {
        setToast(st,idx!=st->hist_count-1 ? UI_TR("F<>D: latest result only","F<>D: 仅限最新结果") : UI_TR("F<>D: need a new result","F<>D: 请先算出新结果"));
        return false;
    }
    if (e.canPage()) {
        if (!calc_result_rows::View::open(st->live_matrix,st->live_shape).payload) {
            setToast(st,UI_TR("F<>D: rows unavailable","F<>D: 无可用结果行"));
            return false;
        }
        st->popup=POPUP_RESULT_ROWS;
        st->popup_sel=0;
        st->toast_until_ms=0;
        st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }
    if (e.matrix==MatrixPreview::Ready) {
        e.view=e.view==CalcHistoryText::View::Original ? CalcHistoryText::View::Other
                                                     : CalcHistoryText::View::Original;
        if (e.is_error) st->dirty_mask|=CALC_DIRTY_SOFT;
    } else if (!e.toggle(e.view)) {
        const char *why=e.is_approx ? UI_TR("F<>D: no exact form saved","F<>D: 未存精确式") : UI_TR("F<>D: no alternate form","F<>D: 无可切换形式");
        switch (e.matrix) {
        case MatrixPreview::NoExact: why=UI_TR("F<>D: no exact form saved","F<>D: 未存精确式"); break;
        case MatrixPreview::Shape: why=UI_TR("F<>D: size or nesting limit","F<>D: 过大或嵌套过深"); break;
        case MatrixPreview::Empty: why=UI_TR("F<>D: no values to convert","F<>D: 无可转换数值"); break;
        case MatrixPreview::Unsupported: why=UI_TR("F<>D: simple real cells only","F<>D: 仅支持简单实数项"); break;
        case MatrixPreview::TooLong: why=UI_TR("F<>D: preview too long","F<>D: 预览太长"); break;
        case MatrixPreview::Range: why=UI_TR("F<>D: unstable or out of range","F<>D: 不稳定或超出范围"); break;
        case MatrixPreview::NoChange: why=UI_TR("F<>D: already numeric","F<>D: 已是数值"); break;
        default: break;
        }
        setToast(st,why);
        return false;
    }
    // A panned input, toast or modal also needs pixels outside the answer.
    const bool isolated=st->mode==MODE_CALC && st->popup==POPUP_NONE &&
                        !st->hist_hscroll && !st->toast_until_ms;
    st->hist_hscroll=0;
    st->toast_until_ms=0;
    st->dirty_mask|=isolated ? CALC_DIRTY_RESULT : CALC_DIRTY_HIST;
    return true;
}

static void handleResultView(CalcState *st) {
    toggleResultView(st,st->hist_focus<0 ? st->hist_count-1 : st->hist_focus);
}

static constexpr int CATALOG_ROWS=CalcDirectoryCard::resultRows;
static void refreshCatalogFilter(CalcState *st) {
    if (st == NULL) return;
    st->cat_match_count = calcCatalogFilter(st->cat_id, st->cat_query, &st->cat_matches, CALC_CATALOG_MAX);
    st->popup_sel = 0;
    st->cat_scroll = 0;
}

// Preserve the painted sheet and untouched result rows. Pending
// refinements union their damage; an interleaved navigation, toast or
// full redraw invalidates that reuse.
enum { CAT_DAMAGE_ROWS=(1u<<CATALOG_ROWS)-1, CAT_DAMAGE_RAIL=1u<<CATALOG_ROWS,
       CAT_DAMAGE_DETAIL=1u<<(CATALOG_ROWS+1) };
static_assert((CAT_DAMAGE_ROWS|CAT_DAMAGE_RAIL|CAT_DAMAGE_DETAIL)<=UINT8_MAX);
static void changeCatalogFilter(CalcState *st) {
    const bool clean=(!st->dirty_mask || st->dirty_mask==CALC_DIRTY_QUERY) &&
                     !st->popup_sel && !st->cat_scroll && !st->toast_until_ms;
    const int count=st->cat_match_count;
    uint16_t ids[CATALOG_ROWS];
    if (clean) {
        for (int i=0;i<CATALOG_ROWS;++i)
            ids[i]=i<count ? st->cat_matches[i] : UINT16_MAX;
    }
    refreshCatalogFilter(st);
    if (!clean) {
        st->dirty_mask|=CALC_DIRTY_HIST;
        return;
    }
    const int n=st->cat_match_count;
    unsigned damage=st->dirty_mask ? st->cat_damage : 0;
    if ((!count)!=(!n)) damage|=CAT_DAMAGE_ROWS|CAT_DAMAGE_DETAIL;
    else for (int i=0;i<CATALOG_ROWS;++i) {
        const unsigned id=i<n ? st->cat_matches[i] : UINT16_MAX;
        if (id!=ids[i]) {
            damage|=1u<<i;
            if (!i) damage|=CAT_DAMAGE_DETAIL;
        }
    }
    if (n!=count && (n>CATALOG_ROWS || count>CATALOG_ROWS)) damage|=CAT_DAMAGE_RAIL;
    st->cat_damage=damage;
    st->dirty_mask=CALC_DIRTY_QUERY;
}

static void openCatalogPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    st->popup = POPUP_CATALOG;
    st->cat_id = CAT_ALL;
    st->cat_query[0] = '\0';
    st->cat_query_len = 0;
    refreshCatalogFilter(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openVarsPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    if (!st->engine.isReady() || st->engine.isBusy() || st->vars_pending ||
        st->purge_pending || !st->engine.beginListVars()) {
        setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        return;
    }
    st->vars_pending = true;
    st->vars_list.count = 0;
    st->popup = POPUP_VARS;
    st->popup_sel = 0;
    st->vars_scroll = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void resetPrettyView(CalcState *st) {
    st->pretty_pan_x = st->pretty_pan_y = 0;
    st->pretty_bounds = {};
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openPrettyPopup(CalcState *st, int hist_idx) {
    if (st == NULL || st->hist_count <= 0) {
        setToast(st, UI_TR("No result to view","没有可查看的结果"));
        return;
    }
    if (hist_idx < 0 || hist_idx >= st->hist_count) {
        hist_idx = st->hist_count - 1;
    }
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_PRETTY;
    st->pretty_hist_idx = hist_idx;
    st->pretty_view_mode = 0;
    resetPrettyView(st);
}

static void revealGridRow(GridEditor &ed) {
    if (ed.r < ed.scroll) ed.scroll = ed.r;
    if (ed.r >= ed.scroll+5) ed.scroll = ed.r-4;
}

static bool requestGrid(CalcState *st, CalcGridCommand cmd, bool omit = false) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    if (cmd == GRID_SAVE && !g.matrix && !omit) {
        // ENTER after the last value adds an optional empty tail. A blank
        // *before* data instead moves every later X/Y pair up by one row.
        // Keep the historical packing rule only after explicit confirmation.
        int last = g.rows;
        while (last && !g.cells[last-1][0]) --last;
        if (!last) {
            ed.after_save = 0;
            setToast(st, UI_TR("List empty - enter a value","列表为空，请先输入值"));
            return false;
        }
        for (int i=0; i<last; ++i) if (!g.cells[i][0]) {
            ed.r = i;
            revealGridRow(ed);
            ed.confirm = GRID_PROMPT_OMIT;
            ed.omit_shown = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return false;
        }
    }
    ed.data.cmd = cmd;
    if (!st->engine.beginGrid(ed.data, st->deg_mode)) {
        ed.after_save = 0;
        setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        return false;
    }
    ed.pending = true;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

static void openGrid(CalcState *st, bool matrix) {
    closePopup(st);
    st->grid = GridEditor{};
    st->grid.data.matrix = matrix;
    st->grid.data.slot = st->last_slot[matrix];
    if (!requestGrid(st, GRID_INDEX)) return;
    st->alpha = 0;
    st->popup = matrix ? POPUP_MATRIX : POPUP_LIST;
    st->toast_until_ms = 0;
}

static_assert(sizeof(study::PathPanel)<=sizeof(CalcVarList),"Curves must share modal RAM");
static_assert(sizeof(study::Desk)<=sizeof(CalcVarList),"Study desk must share modal RAM");

static void openDesk(CalcState *st) {
    // Only enter from an idle editor or its menu. During the early startup
    // screen the worker may still be loading variables, but cannot produce
    // a VARS/grid reply. Do not reuse the union with any outstanding request.
    if (st->mode!=MODE_CALC || (st->popup!=POPUP_NONE && st->popup!=POPUP_MENU)) return;
    if (st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
        st->plot_pending || st->plot_compile_queue || st->engine.isBusy()) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS")); return;
    }
    new (&st->desk) study::Desk{};
    st->desk.init(st->deg_mode);
    st->popup=POPUP_DESK;
    st->shift=st->alpha=0;
    st->ink.width=0;
    st->toast_until_ms=0;
    refreshIndicators(st,false);
    st->dirty_mask=CALC_DIRTY_FULL;
}

static study::Error insertStudyText(CalcState *st,const char *value,uint8_t retreat,bool additive=false) {
    auto &ed=st->editor;
    const int at=ed.cursor;
    const auto word=[](unsigned char ch) {
        return (ch>='a' && ch<='z') || (ch>='A' && ch<='Z') ||
               (ch>='0' && ch<='9') || ch=='_' || ch=='.' || ch>=128;
    };
    const char left=at ? ed.buf[at-1] : 0, right=ed.buf[at];
    bool quoted=false;
    for (int i=0;i<at;++i) {
        if (ed.buf[i]=='\\') ++i;
        else if (ed.buf[i]=='"') quoted=!quoted;
    }
    if (quoted || (word(left) && word(right))) return study::Error::Cursor;
    const bool a=word(left) || left==')' || left==']' || left=='!';
    const bool b=word(right) || right=='(' || right=='[';
    const bool group=!retreat && (additive || value[0]=='-' || strchr(value,'/') ||
                    strchr(value,'*') || strchr(value,'^') || strchr(value,'_'));
    const size_t n=strlen(value);
    const size_t total=n+a+b+2*group;
    // No reclamation of auto-generated closing delimiters, no truncation,
    // no mutation on rejection. Leave the tool open if the draft is full.
    if (total+ed.len>=sizeof(ed.buf) || total>=sizeof(st->scratch))
        return study::Error::Full;
    char *p=st->scratch;
    if (a) *p++='*';
    if (group) *p++='(';
    memcpy(p,value,n); p+=n;
    if (group) *p++=')';
    if (b) *p++='*';
    *p=0;
    const int back=retreat ? retreat+b : 0;
    return editorInsert(&ed,st->scratch,back,CALC_ED_VIS_CHARS) ?
        study::Error::None : study::Error::Full;
}
static void switchSymbToPlot(CalcState *st);
static bool pathStop() {return ll_vm_is_key_down(KEY_ON)!=0;}
static void openPaths(CalcState *st,bool polar,bool show_chart,bool from_plot) {
    if (st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
        st->plot_pending || st->plot_compile_queue || st->engine.isBusy()) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS")); return;
    }
    if (st->plot_motion) finishViewport(st);
    new (&st->paths) study::PathPanel{};
    st->paths.init(st->deg_mode);
    st->paths.polar=polar;
    st->paths.from_plot=from_plot;
    if (show_chart) {
        study::PathPanel::Source src{st->paths,nullptr,pathStop};
        st->paths.plot(src);
    }
    st->popup=POPUP_PATHS;
    st->shift=st->alpha=0;
    st->ink.width=0;
    st->toast_until_ms=0;
    refreshIndicators(st,false);
    st->dirty_mask=CALC_DIRTY_FULL;
}
static void pathKey(CalcState *st,uint32_t key,bool repeat) {
    const bool shifted=st->shift!=0;
    st->shift=0;st->toast_until_ms=0;
    const bool firstBoxMove=!shifted && st->paths.show &&
        st->paths.nav.plot.page==track::Page::First &&
        (key==KEY_UP || key==KEY_DOWN || key==KEY_LEFT || key==KEY_RIGHT);
    const int target=st->paths.key(key,shifted,repeat,st->editor.buf,st->clipboard,pathStop);
    if (target==1) {
        st->popup=POPUP_NONE;
        enterSymbMode(st);
    } else if (target==2) returnToCalc(st);
    else if (target==3) {
        st->popup=POPUP_NONE;
        if (st->mode!=MODE_PLOT) switchSymbToPlot(st);
        else { st->plot_editing_fx=false; st->dirty_mask=CALC_DIRTY_FULL; }
    } else if (firstBoxMove && !(st->dirty_mask&~CALC_DIRTY_POPUP)) st->dirty_mask=CALC_DIRTY_POPUP;
    else st->dirty_mask=CALC_DIRTY_FULL;
    refreshIndicators(st,false);
}
// Last always means the text on the latest card (including F<>D), never
// an implicit evaluation of ans or an older successful result after an error.
static const char *lastCard(const CalcState *st) {
    if (!st->hist_count) return "";
    const auto &h=st->hist[st->hist_count-1];
    return h.displayError() ? "" : h.visibleResult(st->live_matrix);
}

// Copy is all-or-nothing. A rejected source must not discard the prior
// clipboard, consume a saved slot or evaluate the text along the way.
static __attribute__((noinline)) void copyUiValue(CalcState *st,const char *src,const char *ok) {
    if (!src || !*src) setToast(st,UI_TR("Nothing to copy","没有可复制的内容"));
    else if (strlen(src)>=sizeof(st->clipboard)) setToast(st,UI_TR("Copy too long","内容太长，无法复制"));
    else {
        strcpy(st->clipboard,src);
        setToast(st,ok);
    }
}

// Keep infrequent transfer paths out of the already profiled UI hot pages.
static __attribute__((noinline)) bool deskTransfer(CalcState *st,uint32_t key) {
    using namespace study;
    Desk &d=st->desk;
    if (key==KEY_LEFTBRACKET && (d.page==Units || d.page==Constants)) key=KEY_F5;
    if (d.page==Constants) {
        if (key==KEY_RIGHTBRACKET) {setToast(st,UI_TR("Paste in Calc or a numeric field","请在计算页或数值栏粘贴"));return true;}
        if (key==KEY_F3) { d.constant=0; return true; }
        if (key==KEY_F4 || key==KEY_F5) {
            const Constant &item=constants[d.constant];
            const bool wantUnit=(key==KEY_F5) && d.const_units;
            char buf[64];
            if (!formatConstant(item,false,wantUnit,buf,sizeof(buf))) {
                d.error=Error::Full; return true;
            }
            if (*buf=='-' || strchr(buf,'_')) snprintf(st->clipboard,sizeof(st->clipboard),"(%s)",buf);
            else strcpy(st->clipboard,buf);
            setToast(st,wantUnit ? (item.giacUnit ? UI_TR("Copied with Giac unit","已复制 Giac 单位值")
                                                  : UI_TR("Copied decimal (no Giac unit)","已复制小数，无 Giac 单位"))
                                 : UI_TR("Copied decimal without units","已复制小数，不含单位"));
            return true;
        }
    }
    if (d.page==Units && (key==KEY_F1 || key==KEY_F2)) {
        const Measure &m=families[d.q.group].units[d.q.focus ? d.q.dst : d.q.src];
        if (!m.giacUnit) {
            setToast(st,UI_TR("No Giac unit","没有对应的 Giac 单位"));
            return true;
        }
        if (key==KEY_F1) {
            if (!editorInsert(&st->editor,m.giacUnit,0,CALC_ED_VIS_CHARS)) {
                d.error=Error::Full; return true;
            }
            returnToCalc(st);
            return true;
        }
        char val[32], buf[48];
        if (d.q.focus==0) {
            double x;
            if (!parseDecimal(d.q.raw,x)) { d.error=Error::Input; return true; }
            strcpy(val,d.q.raw);
        } else {
            d.error=d.q.answer(val);
            if (d.error!=Error::None) return true;
        }
        if (!formatQuantity(val,m,true,buf,sizeof(buf))) {
            d.error=Error::Full; return true;
        }
        d.error=insertStudyText(st,buf,0);
        if (d.error==Error::None) returnToCalc(st);
        return true;
    }
    if (key==KEY_F5 && d.page==Units) {
        char buf[32];
        d.error=d.q.answer(buf);
        if (d.error!=Error::None) return true;
        if (*buf=='-') snprintf(st->clipboard,sizeof(st->clipboard),"(%s)",buf);
        else strcpy(st->clipboard,buf);
        setToast(st,UI_TR("Copied decimal without units","已复制小数，不含单位"));
        return true;
    }
    if (key==KEY_LEFTBRACKET) {
        const char *field=nullptr;
        if (d.page==Solver && !d.sheet.display)
            field=d.sheet.editingExpr()?d.sheet.expression():d.sheet.number();
        else if (d.page==Probability && !d.stats.result && !d.stats.help)
            field=d.stats.field(d.stats.focus);
        else if (d.page==Algebra && !d.sheet.cpx.visible)
            field=d.sheet.cpx.raw[d.sheet.cpx.focus];
        else return false;
        copyUiValue(st,field,UI_TR("Copied field. Shift + ) to paste","已复制输入栏，SH+) 粘贴"));
        return true;
    }
    if (key!=KEY_F3 && key!=KEY_RIGHTBRACKET && key!=KEY_F4) return false;
    const char *src=key==KEY_F4 ? lastCard(st) : st->clipboard;
    using transfer::Read;
    Read r;
    if (d.page==Units) {
        r=transfer::field(src,d.q.raw);
        if (r>=Read::ExactText) { d.q.focus=0;d.q.fresh=true; }
    } else if (d.page==Solver && !d.sheet.display) {
        auto &s=d.sheet;
        if (s.editingExpr()) {
            if (key==KEY_F4) return false; // keep symbolic Copy CAS
            s.why=Issue::OK;
            s.fromDraft(src);
            return true;
        }
        r=transfer::field(src,s.number());
        if (r>=Read::ExactText) { s.move(s.field);s.why=Issue::OK; }
    } else if (d.page==Probability && !d.stats.result && !d.stats.help) {
        auto &f=d.stats;
        r=transfer::field(src,f.field(f.focus));
        if (r>=Read::ExactText) { f.fresh=true;f.why=chance::Status::OK; }
    } else if (d.page==Algebra && !d.sheet.cpx.visible) {
        auto &f=d.sheet.cpx;
        r=transfer::field(src,f.raw[f.focus]);
        if (r>=Read::ExactText) { f.fresh=true;f.changed(); }
    } else return false;
    setToast(st,transfer::feedback(r,ui_language_zh));
    return true;
}
static void deskKey(CalcState *st,uint32_t key,bool repeat) {
    const bool shifted=st->shift!=0;
    if (key==KEY_VIEWS && !repeat) {
        // Only change presentation, never leave a worksheet or clear a draft.
        st->shift=0;
        if (!shifted && st->desk.page==study::Probability && st->desk.stats.result && !st->desk.stats.help)
            st->desk.stats.details=!st->desk.stats.details;
        else if (!shifted && st->desk.page==study::Constants)
            st->desk.const_units=!st->desk.const_units;
        else if (shifted && st->desk.page==study::Home) st->desk.page=study::Keys;
        else { refreshIndicators(st,false); st->dirty_mask|=CALC_DIRTY_TOP; return; }
        refreshIndicators(st,false);
        st->dirty_mask=CALC_DIRTY_FULL;
        return;
    }
    // Reuse only a painted Lab launcher. Preserve the initial selection
    // across multiple moves in a single FIFO drain.
    const bool home=!shifted && st->desk.page==study::Home && !st->toast_until_ms &&
                    st->desk.error==study::Error::None &&
                    !(st->dirty_mask&~CALC_DIRTY_POPUP);
    const int before=st->dirty_mask==CALC_DIRTY_POPUP ? st->old_focus : st->desk.sel;
    st->shift=0;
    st->toast_until_ms=0;
    st->dirty_mask=CALC_DIRTY_FULL;
    if (shifted && (st->desk.page==study::Constants || st->desk.page==study::Forms)) {
        if (key==KEY_UP) key=KEY_LEFT;
        else if (key==KEY_DOWN) key=KEY_RIGHT;
    }
    if (shifted && !repeat) {
        st->desk.error=study::Error::None;
        if (deskTransfer(st,key)) {refreshIndicators(st,false);return;}
    }
    // Result sheets already have a Copy soft action. Alias it only while
    // displaying a result, not when that key means editing or clearing.
    if (shifted && !repeat && key==KEY_LEFTBRACKET &&
        ((st->desk.page==study::Solver && st->desk.sheet.display) ||
         (st->desk.page==study::Probability && st->desk.stats.result && !st->desk.stats.help) ||
         (st->desk.page==study::Algebra && st->desk.sheet.cpx.visible))) key=KEY_F4;
    auto action=study::handle(st->desk,key,repeat);
    if (home && st->desk.page==study::Home && action==study::Wait) {
        st->old_focus=before;
        st->dirty_mask=before==st->desk.sel ? 0 : CALC_DIRTY_POPUP;
    }
    if (action==study::Adjust)
        action=study::solverKey(st->desk,key,shifted,st->editor.buf,
                                 [](){return ll_vm_is_key_down(KEY_ON)!=0;});
    if (action==study::PlotLaw)
        action=study::chanceKey(st->desk,key,shifted,[](){return ll_vm_is_key_down(KEY_ON)!=0;});
    if (action==study::AlgebraTap)
        action=study::algebraKey(st->desk,key,shifted);
    if (action==study::Paste) {
        st->desk.error=insertStudyText(st,st->desk.result,st->desk.back);
        if (st->desk.error==study::Error::None) returnToCalc(st);
    } else if (action==study::ToClipboard) {
        static_assert(sizeof(st->clipboard)>=sizeof(st->desk.result),"Clipboard capacity");
        strcpy(st->clipboard,st->desk.result);
        setToast(st,UI_TR("Copied. Calc: Shift + ) to paste","已复制，Calc 中按 SH+) 粘贴"));
    } else if (action==study::Leave) returnToCalc(st);
    else if (action==study::Matrix || action==study::List) {
        // Grid and Desk share the modal mailbox. Do not read Desk after this call.
        openGrid(st,action==study::Matrix);
    }
    refreshIndicators(st,false);
}

// Only reached from a stable slot catalog. Keep all reads and writes in
// the original worker and all dirty-cell / confirmation paths in gridKey.
static bool slotOperationKey(CalcState *st,uint32_t key) {
    using workbook::Task;
    auto &p=st->grid.ops;
    auto &g=st->grid.data;
    st->dirty_mask=CALC_DIRTY_FULL;
    st->toast_until_ms=0;
    if (!p.active) {p.start(g.slot);return false;}
    const char *issue=study::slotIssue(g,p);
    const auto action=workbook::slots(p,g.matrix,g.slot,study::workKey(key),st->shift!=0,
                                     study::digit(key),issue);
    st->last_slot[g.matrix]=g.slot;
    if (action==Task::Cell) return true;
    if (action!=Task::Insert && action!=Task::Calculate) return false;
    char text[32];
    if (!p.emit(g.matrix,g.slot,text)) {setToast(st,UI_TR("Check slots","请检查各项输入"));return false;}
    if (action==Task::Calculate) {
        if (!startEval(st,text,st->approx_mode)) return false;
    } else {
        const auto e=insertStudyText(st,text,0,strchr(text,'+') || strchr(text,'-'));
        if (e!=study::Error::None) {
            setToast(st,e==study::Error::Cursor?UI_TR("Move outside the term first","请先移出当前项"):UI_TR("Editor full","编辑区已满"));
            return false;
        }
    }
    returnToCalc(st);
    return false;
}


// Contextual completion uses the text already at the caret. Inline hints
// are opt-in; saved names use the existing read-only VARS request.
struct GuideList {
    static constexpr int rows=CalcDirectoryCard::resultRows;
    guide::Token span;
    int n=0,legacy=0;
    uint8_t slot[CALC_VAR_MAX];
    CalcCatalogPrefixRange range{};
    uint32_t shown[(CALC_CATALOG_MAX+31)/32];
    mutable unsigned next=0;
    mutable int ranked=-1, resolved=-1;
    explicit GuideList(const CalcState *st) : span(guide::Token::get(st->editor.buf,
              st->editor.len,st->editor.cursor,true)) {
        if (!span.ok) return;
        if (st->guide_names) {
            if (st->vars_pending) return;
            for (int i=0;i<st->vars_list.count && i<CALC_VAR_MAX;++i) {
                const auto &a=st->vars_list.items[i];
                if (!a.truncated_name && span.matches(st->editor.buf,a.name)) slot[n++]=uint8_t(i);
            }
            return;
        }
        n=legacy=span.scan.options;
        if (!span.n) return; // the blank picker is still the original examples
        range=calcCatalogCompletionPrefix(st->editor.buf+span.start,span.n);
        if (!range.count) return;
        memset(shown,0,sizeof(shown));
        n+=range.count;
        for (int i=0;i<legacy;++i) {
            const unsigned id=calcCatalogGuideId(span.scan.first+i);
            const auto *e=calcCatalogGet(id);
            // Some examples use an alias (log shares ln help). Only omit
            // the canonical entry when that spelling belongs to this range.
            if (e && !duplicate(id) &&
                !guide::compareExamplePrefix(e->name,st->editor.buf+span.start,span.n,true)) {
                shown[id/32]|=UINT32_C(1)<<(id%32);
                --n;
            }
        }
    }
    bool duplicate(unsigned id) const {
        return id>=CALC_CATALOG_MAX || (shown[id/32] & (UINT32_C(1)<<(id%32)));
    }
    int id(int index) const {
        if (index<legacy) return calcCatalogGuideId(span.scan.first+index);
        index-=legacy;
        if (index<ranked) {next=0;ranked=-1;resolved=-1;}
        while (ranked<index && next<range.count) {
            const int v=calcCatalogCompletionId(range.begin+next++);
            if (!duplicate(v)) {++ranked;resolved=v;}
        }
        if (ranked==index) return resolved;
        return -1;
    }
    bool demo(int index) const {
        return index>=0 && index<legacy && !span.scan.forward;
    }
    int page(int sel) const {
        return sel>=0 && sel<n ? (sel/rows)*rows:0;
    }
};
static void guideOpen(CalcState *st) {
    st->shift=0;
    if (st->engine.isBusy() || st->eval_pending || st->vars_pending || st->purge_pending ||
        st->reset_pending || st->plot_pending || st->plot_compile_queue) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return;
    }
    st->guide_names=false;
    st->guide_undo=0;
    st->popup=POPUP_GUIDE;st->popup_sel=0;
    st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
}
static void guideKey(CalcState *st,uint32_t key,bool repeat) {
    if (repeat && key!=KEY_LEFT && key!=KEY_RIGHT && key!=KEY_UP && key!=KEY_DOWN) return;
    const bool shifted=st->shift!=0;
    const uint8_t incoming=st->dirty_mask;
    const bool delta=!shifted && !st->toast_until_ms && !(incoming&~CALC_DIRTY_POPUP);
    const int before=incoming==CALC_DIRTY_POPUP ? st->old_focus : st->popup_sel;
    st->shift=0;
    st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
    if (st->vars_pending) {
        if ((key==KEY_ON || key==KEY_F6) && st->engine.isBusy()) st->engine.abortCurrent();
        return;
    }
    if (key==KEY_F6 || key==KEY_ON || key==KEY_APPS) {
        closePopup(st);refreshIndicators(st,false);return;
    }
    if (key==KEY_F4) {st->guide_mode=!st->guide_mode;return;}
    if (key==KEY_F3 || key==KEY_VARS) {
        if (st->guide_names) st->guide_names=false;
        else {
            if (!st->engine.isReady() || st->engine.isBusy() || st->purge_pending ||
                !st->engine.beginListVars()) {setToast(st,UI_TR("Wait for VARS","请等待变量读取"));return;}
            new (&st->vars_list) CalcVarList;
            st->vars_list.count=0;
            st->vars_pending=st->guide_names=true;
        }
        st->popup_sel=0;return;
    }
    auto &ed=st->editor;
    // The dedicated MATH key opens the real catalog, even here.
    // Opening it never touches the expression or caret.
    if (key==KEY_MATH) {
        openCatalogPopup(st);
        refreshIndicators(st,false);
        return;
    }
    if (key==KEY_F1 || key==KEY_F2) {
        const bool pair=key==KEY_F2 && shifted;
        if (!(pair?editorJumpPair(&ed,CALC_ED_VIS_CHARS):
                   editorJumpArgument(&ed,CALC_ED_VIS_CHARS,key==KEY_F2))) {
            setToast(st,pair?UI_TR("No matching bracket","没有匹配括号"):UI_TR("No adjacent argument","没有相邻参数"));return;
        }
        closePopup(st);resetCursorBlink(st);refreshIndicators(st,false);return;
    }
    const GuideList g(st);
    if (!g.n) return;
    int i=st->popup_sel;
    if (i<0 || i>=g.n) i=0;
    if (key==KEY_UP || key==KEY_DOWN) {
        st->popup_sel=study::cycle(i,key==KEY_UP?-1:1,g.n);
        if (delta && g.page(before)==g.page(st->popup_sel)) {
            st->old_focus=before;
            st->dirty_mask=before==st->popup_sel ? 0 : CALC_DIRTY_POPUP;
        }
        return;
    }
    if (key==KEY_LEFT || key==KEY_RIGHT) {
        const int first=g.page(i);
        const int count=GuideList::rows;
        st->popup_sel=key==KEY_LEFT?(first?first-count:g.page(g.n-1)):
                       first+count<g.n?first+count:0;
        return;
    }
    if (key!=KEY_F5 && key!=KEY_ENTER) {
        const int digit=study::digit(key);
        const int at=g.page(i)+digit-1;
        if (digit<1 || digit>GuideList::rows || at>=g.n) {
            // Preserve a previously queued valid focus delta, but do not
            // repaint from an unassigned number on a partially filled page.
            if (delta) st->dirty_mask=incoming;
            return;
        }
        i=at;
    }
    const char *name=nullptr, *example=nullptr;
    const CalcCatalogEntry *entry=nullptr;
    if (st->guide_names) name=st->vars_list.items[g.slot[i]].name;
    else if (i<g.legacy) {
        const auto &demo=guide::catalog[g.span.scan.first+i];
        name=demo.name;
        entry=calcCatalogGet(g.id(i));
        if (shifted && key==KEY_F5) {
            if (g.span.scan.forward) {setToast(st,UI_TR("Use F5 to keep existing arguments","按 F5 保留已有参数"));return;}
            example=demo.example;
        }
    } else if ((entry=calcCatalogGet(g.id(i)))) name=entry->name;
    if (!name) return;
    const unsigned n=g.span.n;
    const unsigned start=g.span.start;
    const unsigned forward=g.span.scan.forward;
    const bool from_template=entry && !example && !forward;
    const char *text=example ? example : name;
    unsigned back=0;
    if (from_template) {
        text=entry->tmpl;
        back=entry->cursor_back;
        // The legacy log example intentionally retains log, though its
        // help/template metadata is shared with ln.
        if (strcmp(name,entry->name)) {
            const char *body=text+strlen(entry->name);
            const unsigned size=strlen(name)+strlen(body);
            if (size>=sizeof(st->scratch)) return;
            strcpy(st->scratch,name);
            strcat(st->scratch,body);
            text=st->scratch;
        }
    }
    const unsigned length=strlen(text);
    if (length<n || back>length-n || ed.len+length-n>=sizeof(ed.buf)) {
        setToast(st,UI_TR("Editor full","编辑区已满"));return;
    }
    const unsigned inserted=length-n;
    uint32_t case_bits=0;
    for (unsigned j=0;j<n;++j) {
        const char have=ed.buf[start+j];
        if (have!=text[j]) {
            if (j>=32 || (have^text[j])!=32) return;
            case_bits|=UINT32_C(1)<<j;
        }
    }
    const int at=ed.cursor, scroll=ed.scroll;
    const bool had_intro=ed.intro.has(start);
    // Insert bytes only: deriving provenance from a tail like "(,x,,)"
    // would lose the operator owner (int) and its optional bounds.
    if (inserted && !editorInsert(&ed,text+n,0,CALC_ED_VIS_CHARS)) {
        setToast(st,UI_TR("Editor full","编辑区已满"));return;
    }
    if (case_bits) {
        memcpy(ed.buf+start,text,n);
        ed.changed(start);
    }
    if (from_template) {
        ed.cursor=at+inserted-back;
        ed.scroll=scroll;
        editorTemplateMarks(&ed,text,start,length,back,true);
        editorUpdateScroll(&ed,CALC_ED_VIS_CHARS);
    } else if (forward) editorMoveCursor(&ed,forward,CALC_ED_VIS_CHARS);
    if ((from_template || forward || case_bits) && (inserted || case_bits)) {
        const bool intro=from_template && n && !had_intro && ed.intro.has(start);
        st->guide_case_bits=case_bits;
        st->guide_undo=uint8_t((n+1)|(intro ? 128 : 0));
        st->guide_inserted=inserted;
        ed.fresh={FreshEdit::Guide,uint8_t(at),uint8_t(scroll),0};
    }
    st->alpha=0;
    returnToCalc(st);
}
// MATH is normally an explicit fresh insertion. The one exception is
// choosing the same complete command at its already present call opener:
// attaching a second template would produce two adjacent command names.
static bool catalogReuseCall(CalcState *st, CalcEditor *ed,const CalcCatalogEntry &entry,int width) {
    if (st->mode!=MODE_CALC || ed!=&st->editor || ed->cursor>=ed->len) return false;
    int right=ed->cursor;
    while (right<ed->len && guide::space(ed->buf[right])) ++right;
    if (right>=ed->len || ed->buf[right]!='(') return false;
    const auto span=guide::Token::get(ed->buf,ed->len,ed->cursor,true);
    const unsigned n=strlen(entry.name);
    if (!span.ok || !span.scan.forward || !n || n>32 || span.n!=n) return false;
    uint32_t changed=0;
    for (unsigned i=0;i<n;++i) {
        const char typed=ed->buf[span.start+i],canonical=entry.name[i];
        if (typed==canonical) continue;
        const int lower=canonical|32;
        if (lower<'a' || lower>'z' || (typed^canonical)!=32) return false;
        changed|=UINT32_C(1)<<i;
    }
    const int at=ed->cursor, scroll=ed->scroll;
    editorMoveCursor(ed,span.scan.forward,width);
    if (changed) {
        memcpy(ed->buf+span.start,entry.name,n);
        ed->changed(span.start);
        st->guide_case_bits=changed;
        st->guide_undo=uint8_t(n+1);
        st->guide_inserted=0;
        ed->fresh={FreshEdit::Guide,uint8_t(at),uint8_t(scroll),0};
    }
    return true;
}
static void guidePaint(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    const GuideList g(st);
    const auto &c=g.span.scan;
    const bool names=st->guide_names;
    const bool zh=ui_language_zh;
    const int selected=st->popup_sel<0 || st->popup_sel>=g.n?0:st->popup_sel;
    const auto &ed=st->editor;
    const int first=g.page(selected);
    const study::Paint p{disp};
    disp->resetClip();
    const bool demo=!names && g.demo(selected);
    const bool advertise=demo && !st->shift;
    if (moving && (!g.n || st->shift || st->toast_until_ms || g.page(st->old_focus)!=first))
        moving=false;

    const bool demoChanged=moving && !names && demo!=g.demo(st->old_focus);
    if (!moving || demoChanged) {
        disp->beginFrame();
        if (!moving) {
            p.title(names?UI_TR("Complete / Names","补全 / 变量"):UI_TR("Complete / Commands","补全 / 命令"),
                    st->last_hm,st->last_batt_dv,st->shift);
            // The backing region (including the gutters) is already
            // white. Draw the shared shell without clearing the card twice.
            p.bg(0,C::y,LCD_PIX_W,C::h,UI_COL_WHITE);
            C::detailFrame(disp,true);
        } else {
            // A same-page change between a demo and an ordinary command
            // needs fresh title text, not new background or result rows.
            disp->fillBand(C::x+6,C::y+1,C::w-12,12,UI_COL_WHITE);
        }
        char field[16],line[72],page[24]{};
        if (st->toast_until_ms) {
            copyStrSafe(line,sizeof(line),st->toast_msg);
        } else if (names && st->vars_list.count && st->vars_list.items[0].more) {
            strcpy(line,UI_TR("Partial VARS list","部分变量"));
        } else if (c.field(field)) {
            const char *name=guide::catalog[c.call].name;
            if (zh) {
                // Only the label is localized. Completion still operates on
                // the exact ASCII catalog signature and its optional marks.
                static const struct { const char *key,*label; } labels[]={
                    {"value","数值"},{"angle","角度"},{"eq","方程"},{"var","变量"},{"expr","表达式"},
                    {"guess","初值"},{"lo","下限"},{"hi","上限"},{"lo?","下限可空"},{"hi?","上限可空"},
                    {"n?","阶数可空"},{"at","趋近值"},{"dir?","方向可空"},{"old","原值"},{"new","新值"}
                };
                const char *caption=field;
                for (const auto &a:labels) if (!strcmp(field,a.key)) {caption=a.label;break;}
                snprintf(line,sizeof(line),UI_UTF8_MARK "%s #%u：%s",name,unsigned(c.arg)+1,caption);
            } else snprintf(line,sizeof(line),"%s  #%u: %s",name,unsigned(c.arg)+1,field);
        } else if (g.span.ok && g.span.n) {
            snprintf(line,sizeof(line),UI_TR("Prefix: %.*s","前缀：%.*s"),int(g.span.n>28?28:g.span.n),ed.buf+g.span.start);
        } else {
            strcpy(line,names ? UI_TR("Saved names","已有变量") :
                                UI_TR("Type a prefix for matches","先输入前缀可筛选"));
        }
        const int count=GuideList::rows;
        // Keep the examples discoverable without crowding the focused row.
        if (g.n>count) snprintf(page,sizeof(page),"%s%d/%d",advertise ? "SH F5  " : "",first/count+1,(g.n+count-1)/count);
        else if (advertise) strcpy(page,"SH F5");
        C::title(disp,line,page);
        if (!g.n) {
            const char *msg=st->vars_pending?UI_TR("Reading VARS...","正在读取变量…"):
                !g.span.ok?UI_TR("Move the caret to the end of a name","将光标移到名称末尾"):
                names?UI_TR("No matching saved name","没有匹配的变量"):UI_TR("No matching command","没有匹配的命令");
            p.center(C::left,53,C::right-C::left,msg);
        }
        if (demoChanged) disp->endFrame();
    }
    constexpr int x=C::left+20, mid=C::x+120, end=C::x+C::w-10;
    int sharedDetail=-1;
    for (int index=first;index<first+GuideList::rows && index<g.n;++index) {
        const int y=C::Results::at(index-first);
        const bool focused=index==selected;
        if (moving && !focused && index!=st->old_focus) continue;
        if (focused && !names) sharedDetail=g.id(index);
        // Unshifted row text does not depend on focus. Leave its glyphs
        // untouched; repaint separately for odd dimensions or other clips.
        if (moving) disp->beginFrame();
        if (moving && disp->togglePickerRow(C::left,y,C::right-C::left-4,C::resultPitch,focused)) {
            disp->endFrame();
            continue;
        }
        C::resultFocus(disp,y,focused);
        char number[2]={char('1'+index-first),0};
        p.center(C::left+4,y+3,13,number,UI_COL_MUTED);
        if (names) {
            const auto &a=st->vars_list.items[g.slot[index]];
            // Names are not commands: preserve the old longer name column.
            constexpr int valueX=C::right-74;
            disp->draw_text_clipped(x,y+3,valueX-x-6,8,UI_COL_INK,-1,a.name);
            disp->draw_text_clipped(valueX,y+3,end-valueX,8,UI_COL_MUTED,-1,a.preview);
        } else if (demo && focused && st->shift) {
            disp->draw_text_clipped(x,y+3,end-x,8,UI_COL_INK,-1,
                                    guide::catalog[c.first+index].example);
        } else {
            const int id=focused ? sharedDetail : g.id(index);
            if (const auto *e=calcCatalogGet(id)) {
                const auto widths=calcCatalogRowWidths(id);
                const int div=(mid>x+widths.tmpl+4) ? mid : x+widths.tmpl+4;
                const char *tmpl=e->tmpl;
                // log is a real spelling in the legacy examples; its help
                // and template metadata deliberately refer to the ln entry.
                if (index<g.legacy && !strcmp(guide::catalog[c.first+index].name,"log")) tmpl="log()";
                disp->draw_text_clipped(x,y+3,end-x,8,UI_COL_INK,-1,tmpl);
                disp->draw_text_clipped(div,y+(zh ? 1 : 3),end-div,zh ? 12 : 8,UI_COL_MUTED,-1,
                                        zh ? calcCatalogZh(id) : e->hint);
            }
        }
        if (moving) disp->endFrame();
    }
    const char *detail=nullptr;
    if (g.n) {
        if (names) {
            const auto &entry=st->vars_list.items[g.slot[selected]];
            detail=entry.session_only ? UI_TR("Session only; insert variable name","仅本次运行；插入变量名") :
                                        UI_TR("Value preview; insert variable name","右侧为值；插入变量名");
        } else {
            detail=zh ? calcCatalogDetailZh(sharedDetail) : calcCatalogDetailEn(sharedDetail);
        }
    }
    if (moving) disp->beginFrame();
    C::detail(disp,detail,zh,moving);
    if (moving) disp->endFrame();
    if (!moving) {
        p.softbar(UI_TR("<Arg","上项"),st->shift?UI_TR("Pair","跳括号"):UI_TR("Arg>","下项"),
                  names?UI_TR("Cmds","命令"):UI_TR("Names","变量"),
                  st->guide_mode?UI_TR("Hide","关闭"):UI_TR("Hints","提示"),
                  g.n?(st->shift && demo?UI_TR("Demo","示例"):UI_TR("Use","插入")):"",
                  UI_TR("Back","返回"),st->shift);
        disp->endFrame();
    }
}

static void openCharsPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_CHARS;
    st->popup_sel = 0;
    st->help_page = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void formatSetupValue(double v, char *out, size_t size) {
    // Keep simple decimals readable and preserve the original double on OK.
    char value[32];
    calc_decimal::format(value, v, 12);
    if (strtod(value, NULL) != v) calc_decimal::format(value, v, 17);
    copyStrSafe(out, size, value);
}

static void openPlotSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_PLOT_SETUP;
    st->form_sel = 0;
    st->form_damage=0;
    formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
    formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
    formatSetupValue(st->plot_y_min, st->form_buf[2], sizeof(st->form_buf[2]));
    formatSetupValue(st->plot_y_max, st->form_buf[3], sizeof(st->form_buf[3]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openNumSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_NUM_SETUP;
    st->form_sel = 0;
    st->form_damage=0;
    double x = st->mode == MODE_PLOT && st->plot_trace_mode ? traceX(st) : tableX(st);
    formatSetupValue(x, st->form_buf[0], sizeof(st->form_buf[0]));
    double step = tableStep(st);
    formatSetupValue(step, st->form_buf[1], sizeof(st->form_buf[1]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A clean, settled graph can keep its image under a new overlay.
static bool canOverlayPlot(const CalcState *st, bool analysis = false) {
    const int slot = st->plot_trace_fn;
    // The broad analysis sheet now covers x=6..249 and y=14..111.
    // Keep the previous conservative toast reuse bound rather than infer
    // from bytes the width of a mixed-language label.
    return st->mode==MODE_PLOT && st->popup==POPUP_NONE &&
        (!st->toast_until_ms || (analysis && strlen(st->toast_msg) <= 31)) &&
        !(st->dirty_mask & ~CALC_DIRTY_TOP) && !st->plot_pending && !st->plot_compile_queue &&
        !st->engine.isBusy() && plotSlotEnabled(st,slot) && plotSamplesMatchView(st,slot);
}

static void openIntegral(CalcState *st, int slot) {
    if (st->plot_pending || st->plot_compile_queue || st->engine.isBusy())
        setToast(st, UI_TR("Wait for calculation","请等待计算完成"));
    else if (!plotSamplesMatchView(st, slot))
        setToast(st, UI_TR("Active curve invalid","当前曲线无效"));
    else if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        setToast(st, UI_TR("Use explicit y=f(x)","请使用显式曲线 y=f(x)"));
    else if (!plotRpnReady(st, slot))
        setToast(st, UI_TR("Use Calc int(expr,x,a,b)","请在 Calc 使用 int(f,x,a,b)"));
    else {
        const bool clean = canOverlayPlot(st);
        st->popup = POPUP_INTEGRAL;
        st->form_sel = 0;
        st->form_damage=0;
        st->toast_until_ms = 0;
        st->follow_root = false;
        st->plot_root_slot1 = slot;
        formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
        formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
        st->form_buf[2][0] = 0;
        st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
        return;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openJumpXPopup(CalcState *st) {
    if (st == NULL) return;
    const bool clean = canOverlayPlot(st);
    st->shift = 0;
    st->popup = POPUP_JUMP_X;
    st->form_sel = 0;
    st->form_damage=0;
    st->form_buf[0][0] = '\0';
    st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

enum ModeRow {
    MODE_ANGLE, MODE_FORMAT, MODE_NOTATION, MODE_DIGITS, MODE_PRETTY,
    MODE_INPUT, MODE_AUTO_SOLVE, MODE_ALPHA, MODE_LANGUAGE, MODE_CONTRAST, MODE_ROWS
};
static constexpr uint8_t kModeGroupStart[] = {MODE_ANGLE, MODE_INPUT, MODE_LANGUAGE, MODE_ROWS};
static int modeGroup(int selected) {
    return selected < MODE_INPUT ? 0 : selected < MODE_LANGUAGE ? 1 : 2;
}
static const char *modeGroupName(int group) {
    return group == 0 ? UI_TR("Calc","计算") :
           group == 1 ? UI_TR("Input","输入") : UI_TR("System","系统");
}
static bool setNaturalInputMode(CalcState *st, bool enable);
static const uint8_t kDisplayDigits[] = {0, 6, 9, 12, 13};

static void openModesPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_MODES;
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openHelpPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_HELP;
    st->help_page = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

/* ============================================================================
 * Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View, Table View
 * ============================================================================ */

static void drawCurveSwatch(UI_Display *disp, int x, int y, int slot, bool enabled) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (enabled) {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, kPlotCurveCol[slot]);
    } else {
        disp->draw_rect(x, y, 6, 6, UI_COL_BORDER, UI_COL_WHITE);
    }
}

static int drawTopPill(UI_Display *disp, int x, int max_x, const char *text,
                       bool strong) {
    const bool mixed=text[0]==UI_UTF8_MARK[0];
    const int size=mixed ? 12 : 8;
    int tw = disp->measure_text_px(text, size);
    int pw = tw + 4;
    if (x + pw > max_x) return x;
    if (!strong)
        disp->draw_text_raw(x+2,mixed ? 1 : 3,size,UI_COL_SECONDARY,-1,text);
    else if (mixed) {
        disp->draw_round_rect(x,0,pw,13,-1,UI_COL_INK);
        disp->draw_text_raw(x+2,1,12,UI_COL_WHITE,-1,text);
    } else UI_Chrome::topBadge(disp,x,pw,text);
    return x + pw + 2;
}

static int drawEditStatus(UI_Display *disp,const CalcState *st,int x,int end) {
    const bool wide=end-x>=94 && !st->alpha;
    if (st->copy_hint)
        return drawTopPill(disp,x,end,wide ? UI_TR("Range copied","已复制选区") : UI_TR("Copied","已复制"),true);
    if (st->editor.wrap)
        return drawTopPill(disp,x,end,st->shift ? UI_TR("SH Wrap","SH 选区") : UI_TR("Wrap","选区"),true);
    if (st->natural && st->natural->deleteStart>=0 && !st->popup && st->hist_focus<0)
        return drawTopPill(disp,x,end,wide ? UI_TR("BS: delete term","再按删除") : UI_TR("BS again","再按删除"),true);
    if (!st->shift) {
        if (st->natural && st->natural->hint[0] && !st->alpha && !st->popup && st->hist_focus<0)
            return drawTopPill(disp,x,end,st->natural->hint,false);
        if (alphaOnce(st->alpha))
            return drawTopPill(disp,x,end,st->alpha==ALPHA_ONCE ? "a-z 1x" : "A-Z 1x",true);
        if (st->guide_mode==1 && st->guide_hint && !st->alpha && !st->popup &&
            st->hist_focus<0 && end>=x+40) {
            char label[16];
            if (guide::caption(st->guide_hint,label,unsigned(end-x-4)/6))
                return drawTopPill(disp,x,end,label,false);
        }
        if (st->quick_alpha && !st->alpha && !st->popup && st->hist_focus<0)
            return drawTopPill(disp,x,end,"A:1x",false);
        return x;
    }
    return drawTopPill(disp,x,end,"SH",true);
}

static void drawTopBar(UI_Display *disp, CalcState *st, double *trace_y = NULL, bool plot_band = false) {
    st->edit_hint_x=0;
    if (!plot_band) {
        disp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
        UI_Chrome::topBar(disp);
    }

    if (st->mode == MODE_CALC) {
        /* Right cluster: HH:MM + battery/USB */
        int rx = LCD_PIX_W - 5;
        char hm[7];
        UIClockMinuteText(hm, st->last_hm);
        int hm_w = disp->measure_text_px(hm, 8);
        rx -= hm_w;
        disp->draw_text_raw(rx, 3, 8, UI_COL_INK, -1, hm);

        rx -= 6;
        uint32_t mv = ll_get_bat_voltage();
        char bat[16];
        if (mv < 400U) {
            copyStrSafe(bat, sizeof(bat), "USB");
        } else {
            snprintf(bat, sizeof(bat), "%lu.%luV",
                     (unsigned long)(mv / 1000U),
                     (unsigned long)((mv % 1000U) / 100U));
        }
        int bat_w = disp->measure_text_px(bat, 8);
        rx -= bat_w;
        disp->draw_text_raw(rx, 3, 8, UI_COL_SECONDARY, -1, bat);

        int max_left = rx - 4;

        /* Left title + compact status pills (y=0 aligns 12px title with 8px pills/clock) */
        const char *title = st->parked ? (st->parked->activeB ? "Calc B" : "Calc A") : "Calc";
        disp->draw_text_raw(5, 0, 12, UI_COL_INK, -1, title);
        int px = 5 + disp->measure_text_px(title, 12) + 4;
        UI_Chrome::identitySplit(disp,px-2);
        px = drawTopPill(disp, px, max_left, st->deg_mode ? "DEG" : "RAD",false);
        px = drawTopPill(disp, px, max_left, st->approx_mode ? "DEC" : "EXACT",false);

        const bool available=st->engine.isReady() && !st->engine.isBusy() &&
            !st->engine.varsReadFailed() && !st->history_read_failed;
        if (max_left-px>=94 && (!st->alpha || alphaOnce(st->alpha)) && available) st->edit_hint_x=px;
        if (st->editor.wrap || st->shift || alphaOnce(st->alpha) ||
            (st->natural && st->natural->deleteStart>=0 && !st->popup && st->hist_focus<0) ||
            (st->natural && st->natural->hint[0] && !st->popup && st->hist_focus<0 && !st->alpha && available) ||
            ((st->copy_hint || ((st->quick_alpha || (st->guide_mode==1 && st->guide_hint && !st->popup && st->hist_focus<0)) && !st->alpha)) && available))
            px=drawEditStatus(disp,st,px,max_left);
        if (st->alpha == 1) {
            px = drawTopPill(disp, px, max_left, "A-Z",true);
        } else if (st->alpha == 2) {
            px = drawTopPill(disp, px, max_left, "a-z",true);
        }
        if (!st->engine.isReady()) {
            px = drawTopPill(disp, px, max_left, "CAS...",true);
        } else if (st->engine.isBusy()) {
            static const char *const kBusyStr[3] = { "BUSY.", "BUSY..", "BUSY..." };
            px = drawTopPill(disp, px, max_left, kBusyStr[st->busy_anim % 3U],true);
        } else if (st->engine.varsReadFailed()) {
            px = drawTopPill(disp, px, max_left, "VARS!",true);
        } else if (st->history_read_failed) {
            px = drawTopPill(disp, px, max_left, "HIST!",true);
        }
        // Preserve the warning and its position. Only use spare space
        // after it; the separate body error keeps its own expiry.
        if (st->copy_hint && !available)
            drawTopPill(disp,px,max_left,max_left-px>=40 ? "Copied" : "OK",true);
    } else if (st->mode == MODE_SYMB) {
        const char *title = st->plot_edit.wrap ? UI_TR("Wrap","选区") : "Symb";
        disp->draw_text_raw(5, 0, 12, UI_COL_INK, -1, title);
        int rx = LCD_PIX_W - 4;
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        rx -= ang_w;
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_SECONDARY, -1, ang);

        if (st->shift || st->copy_hint) {
            const char *label=st->copy_hint ? (st->alpha ? UI_TR("Copied","已复制") :
                UI_TR("Range copied","已复制选区")) : "SH";
            const int sw=disp->measure_text_px(label,ui_language_zh && st->copy_hint ? 12 : 8)+4;
            rx-=sw+2;
            drawTopPill(disp,rx,rx+sw,label,true);
        }
        if (!st->shift && (st->alpha || (st->quick_alpha && st->plot_editing_fx &&
            !st->plot_edit.wrap && !st->popup && !st->copy_hint))) {
            const char *al = st->alpha==1 ? "A-Z" : st->alpha==2 ? "a-z" :
                             st->alpha==ALPHA_ONCE ? "a-z 1x" : st->alpha==ALPHA_UPPER_ONCE ? "A-Z 1x" : "A:1x";
            int aw = disp->measure_text_px(al, 8) + 4;
            rx -= (aw + 2);
            UI_Chrome::topBadge(disp,rx,aw,al);
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        if (!plot_band) UI_Chrome::identitySplit(disp,info_x-2);
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_editing_fx) {
                snprintf(st->scratch,sizeof(st->scratch),
                    st->plot_edit.wrap ? UI_TR("Wrap f%d(x)","选择 f%d(x)") :
                    UI_TR("Edit f%d(x) or eq","编辑 f%d(x) 或方程"),st->plot_edit_slot+1);
                disp->draw_text_clipped(info_x,ui_language_zh ? 1 : 3,info_w,ui_language_zh ? 12 : 8,
                    UI_COL_SECONDARY,-1,st->scratch);
            } else {
                int nx = drawTopPill(disp,info_x,rx-3,UI_TR("Func","函数"),false);
                if (rx - 3 - nx > 12) {
                    snprintf(st->scratch, sizeof(st->scratch), "f1..f4 (%d)", activePlotCount(st));
                    disp->draw_text_clipped(nx, 3, rx - 3 - nx, 8, UI_COL_SECONDARY, -1, st->scratch);
                }
            }
        }
    } else if (st->mode == MODE_TABLE) {
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        if (st->shift) {
            UI_Chrome::modifier(disp,5,true);
        }
        if (st->table_detail) {
            disp->draw_text_raw(st->shift?25:5,0,12,UI_COL_INK,-1,UI_TR("Row","单行"));
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("NUM:grid   ENTER:f%d   %s","NUM 表格  ENTER:f%d  %s"),
                     st->table_fn + 1, ang);
        } else if (!st->table_digits) {
            char base[32];
            calc_decimal::format(base, tableBase(st), 17);
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("Base=%s  f%d %s","基准=%s  f%d %s"), base, st->table_fn + 1, ang);
        } else {
            disp->draw_text_raw(st->shift?25:5,0,12,UI_COL_INK,-1,UI_TR("Table","数表"));
            char sdx[16];
            if (st->table_custom_step > 0.0) formatCompactNum(st->table_custom_step, sdx, sizeof(sdx));
            else copyStrSafe(sdx, sizeof(sdx), kTableStepLabels[st->table_step_idx % TABLE_STEP_COUNT]);
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("NUM:row  f%d  dx=%s  %s","NUM 单行  f%d  dx=%s  %s"),
                     st->table_fn + 1, sdx, ang);
        }
        int sw = disp->measure_text_px(st->scratch, 8);
        disp->draw_text_raw(LCD_PIX_W - 5 - sw, 3, 8, UI_COL_SECONDARY, -1, st->scratch);
    } else {
        /* Plot mode top bar */
        const bool slope = st->plot_trace_mode && st->plot_trace_slope;
        const char *title = slope ? "d/dx" : "Plot";

        /* Right angle pill */
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        int rx = LCD_PIX_W - 4 - ang_w;
        if (!plot_band) {
            disp->draw_text_raw(5, 0, 12, UI_COL_INK, -1, title);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_SECONDARY, -1, ang);
        }

        if (st->shift != 0) {
            int sw = disp->measure_text_px("SH", 8) + 4;
            rx -= (sw + 2);
            UI_Chrome::topBadge(disp,rx,sw,"SH");
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        if (!plot_band) UI_Chrome::identitySplit(disp,info_x-2);
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (plot_band) {
                // Plot/Pan info occupies y=3..10 (PAN pill y=2..11).
                // Preserve the title and units only when neither has changed.
                const int end = info_x + info_w - 1;
                disp->setClip(info_x, 2, end, 11);
                disp->draw_box(info_x, 2, end, 11, -1, UI_COL_WHITE);
            }
            if (st->plot_trace_mode) {
                const int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
                const double tx = traceX(st);
                double ty = NAN, derivative = NAN;
                bool from_chain = false;
                // Never run Giac from a paint or interpolate a derivative.
                // Even if the slope is absent, show any valid original point.
                if (slope && fn >= 0 && !st->plot_pending && !st->plot_compile_queue &&
                    !st->engine.isBusy() && plotSamplesMatchView(st, fn) &&
                    plotRpnReady(st, fn) && !st->plot_data[fn].is_implicit) {
                    const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[fn],
                                                              st->deg_mode, tx, &from_chain);
                    if (r.found) { ty = r.y; derivative = r.slope; }
                }
                if (!isfinite(ty)) plotGetTracePoint(st, NULL, &ty);
                if (trace_y) *trace_y = ty;
                // Mark interpolated and implicit readings, just as NUM
                // marks interpolation. Never present them as an RPN value.
                const bool estimated = !slope && fn >= 0 && isfinite(ty) &&
                    (st->plot_data[fn].is_implicit || (!plotRpnReady(st,fn) &&
                     !(st->measured_slot==fn && tx==st->measured_x)));
                if (!slope && (widePlotValue(tx) || widePlotValue(ty))) {
                    const char name[]={'f',char(fn<0 ? '1':'1'+fn),0};
                    plotReadout(st->scratch,name,tx,ty,st->plot_x_max-st->plot_x_min,
                                st->plot_y_max-st->plot_y_min,info_w/6,estimated,st->shift!=0,false);
                } else {
                    char sx[20], sy[20];
                    formatCompactNum(tx, sx, sizeof(sx));
                    formatCompactNum(slope ? derivative : ty, sy, sizeof(sy));
                    snprintf(st->scratch, sizeof(st->scratch), slope ?
                             (isfinite(derivative) && !from_chain ? "f%d x=%s f'~%s" : "f%d x=%s f'=%s") :
                             estimated ? "f%d x=%s y~%s" : "f%d x=%s y=%s",
                             fn < 0 ? 1 : fn + 1, sx, sy);
                }
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_INK, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN",false);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    int fn = firstActivePlotSlot(st);
                    if (fn < 0) fn = 0;
                    snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", fn + 1, st->plot_expr[fn]);
                    disp->draw_text_clipped(nx, 3, rem_w, 8, UI_COL_SECONDARY, -1, st->scratch);
                }
            }
        }
    }

    disp->resetClip();
}

static bool softbarHasShift(const CalcState *st) {
    if (st->popup != POPUP_NONE) {
        return gridPopup(st->popup) ||
               ((st->popup==POPUP_CAS || st->popup==POPUP_FUNC) && !st->plot_editing_fx) ||
               st->popup == POPUP_CATALOG ||
               st->popup == POPUP_RESULT_ROWS;
    }
    if (st->editor.wrap || st->plot_edit.wrap) return true;
    if (st->mode == MODE_CALC) return st->hist_focus < 0 || st->editor.cursor > 0;
    if (st->mode == MODE_SYMB) return st->plot_editing_fx;
    return st->mode == MODE_PLOT || st->mode == MODE_TABLE;
}

// Keep optional study labels out of the common Calc redraw path.
static __attribute__((noinline)) void statsStudyKeys(const GridEditor &ed,const char **labels) {
    if (ed.test.active) {
        const bool done=ed.test.result;
        labels[0]=done?UI_TR("Edit","编辑"):UI_TR("Tail","尾部");
        labels[1]=done?UI_TR("Tail","尾部"):UI_TR("Paste","粘贴");
        labels[2]=done?UI_TR("Cp t","复制t"):UI_TR("Clear","清空");
        labels[3]=done?UI_TR("Cp p","复制p"):UI_TR("Last","末项");
        labels[4]=done?UI_TR("Cp CI","区间"):UI_TR("Run","运行");
        labels[5]=UI_TR("Back","返回");
        return;
    }
    if (ed.stats==STAT_FIT || stats_view::isPlot(ed.stats)) {
        labels[0]=UI_TR("Cp a","复制a");labels[1]=UI_TR("Cp b","复制b");labels[2]=UI_TR("Cp r","复制r");labels[3]=UI_TR("Line","直线");
        if (ed.stats==STAT_GRAPH) labels[4]=UI_TR("Cp XY","复制XY");
    } else {
        labels[0]=UI_TR("Mean","均值");labels[1]=UI_TR("Pop SD","总体差");labels[2]=UI_TR("Smp SD","样本差");
        labels[3]=UI_TR("Box 5","五数");labels[4]=UI_TR("t Test","t 检验");
    }
    labels[5]=UI_TR("Back","返回");
}

static __attribute__((noinline)) void tableCopyKeys(const CalcState *st,const char **labels) {
    static const char *const one[]={"Cp f1","Cp f2","Cp f3","Cp f4"};
    static const char *const zh[]={"复制f1","复制f2","复制f3","复制f4"};
    static const char *const six[]={"f1[6]","f2[6]","f3[6]","f4[6]"};
    labels[0]=UI_TR("Cp X","复制X");
    labels[2]=UI_TR("Cp XY","复制XY");
    if (!st->table_detail) labels[3]="X[6]";
    if (plotSlotEnabled(st,st->table_fn)) {
        labels[1]=(ui_language_zh ? zh : one)[st->table_fn];
        if (!st->table_detail) labels[4]=six[st->table_fn];
    }
    labels[5]=st->table_detail?UI_TR("Grid","表格"):UI_TR("Back","返回");
}

static bool canInsertTableX(const CalcState *st) {
    return st->mode==MODE_TABLE && !st->editor.wrap && !st->eval_pending && !st->engine.isBusy();
}

static void drawSoftkeyBar(UI_Display *disp, const CalcState *st, bool first_only = false) {
    const char *labels[UI_SOFTKEY_COUNT] = { "", "", "", "", "", "" };
    int active_idx = -1;

    if (st->popup == POPUP_EQUATION) {
        labels[4] = UI_TR("Apply","应用");
        labels[5] = UI_TR("Back","返回");
    } else if (st->popup == POPUP_DRAFT_EXIT) {
        labels[4] = UI_TR("Leave","退出");
        labels[5] = UI_TR("Keep","保留");

    } else if (st->popup == POPUP_RESULT_ROWS) {
        labels[0] = st->popup_sel>0 ? (st->shift ? UI_TR("First","首项") : UI_TR("Prev","上一项")) : "";
        labels[1] = unsigned(st->popup_sel+1)<(st->live_shape>>4) ? (st->shift ? UI_TR("Last","末项") : UI_TR("Next","下一项")) : "";
        labels[2] = UI_TR("Back","返回");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup==POPUP_PURGE || st->popup==POPUP_CONFIRM) {
        labels[4] = st->popup==POPUP_PURGE ? UI_TR("Delete","删除") :
            st->popup_sel==7 ? UI_TR("Clear","清空") : UI_TR("Reset","重启");
        labels[5] = UI_TR("Cancel","取消");

    } else if (gridPopup(st->popup)) {
        const GridEditor &ed = st->grid;
        const bool mat = ed.data.matrix;
        if (ed.inputError) {
            labels[5] = UI_TR("Edit","编辑");

        } else if (ed.confirm) {
            labels[4] = ed.confirm == GRID_PROMPT_OMIT ? UI_TR("Omit","忽略") : ed.editing ? UI_TR("Drop","放弃") : UI_TR("Clear","清空");
            labels[5] = ed.confirm == GRID_PROMPT_OMIT ? UI_TR("Edit","编辑") : UI_TR("Cancel","取消");

        } else if (ed.stats && !ed.pending && (ed.test.active || st->shift)) {
            statsStudyKeys(ed,labels);
        } else if (ed.stats && !ed.pending) {
            labels[0] = stats_view::axisKey(0,ed.stats,ed.report.ySlot);
            labels[1] = stats_view::axisKey(1,ed.stats,ed.report.ySlot);
            if (ed.report.ySlot) {
                labels[2] = UI_TR("Fit","拟合");
                labels[3] = stats_view::plotKey(ed.stats);
                active_idx = ed.stats == STAT_BOX_X ? 0 : ed.stats == STAT_BOX_Y ? 1 :
                             stats_view::isPlot(ed.stats) ? 3 : ed.stats-1;
            } else {
                active_idx = ed.stats == STAT_BOX_X ? 1 : 0;
            }
            labels[4] = UI_TR("Next Y","换Y");
            labels[5] = UI_TR("Back","返回");
        } else if (!ed.pending) {
            labels[0] = !ed.editing ? (st->shift ? UI_TR("Paste","粘贴") : UI_TR("Edit","编辑")) : mat ? (st->shift ? UI_TR("Row-","删行") : UI_TR("Row+","加行")) : st->shift ? UI_TR("Insert","插入") : UI_TR("Add","添加");
            labels[1] = !ed.editing ? (st->shift ? UI_TR("Last","末项") : UI_TR("Clear","清空")) : mat ? (st->shift ? UI_TR("Col-","删列") : UI_TR("Col+","加列")) : UI_TR("Del","删除");
            labels[2] = !ed.op ? UI_TR("Raw","原值") : mat ? kMatOpNames[ed.op] : kListOpNames[ed.op];
            const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
            labels[3] = save_first ? "S+Ins" : UI_TR("Ins","插入");
            labels[4] = ed.editing && !st->shift ? UI_TR("Save","保存") : save_first ? "S+Eval" : UI_TR("Eval","求值");
            labels[5] = UI_TR("Back","返回");
        }
    } else if (st->popup == POPUP_RECURRENCE) {
        labels[0] = st->rec.second ? UI_TR("1st","一阶") : UI_TR("2nd","二阶");
        labels[1] = !st->rec.second ? "" : st->rec.startZero ? "1,2" : "0,1";
        labels[2] = UI_TR("Edit","编辑");
        labels[3] = UI_TR("Clear","清空");
        labels[4] = UI_TR("Insert","插入");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_CHARS) {
        const bool unit_page = (st->help_page != 0);
        labels[0] = UI_TR("Sym","符号");
        labels[1] = UI_TR("Unit","单位");
        labels[2] = unit_page ? "SI" : "";
        labels[3] = unit_page ? UI_TR("Conv","换算") : "";
        labels[4] = UI_TR("Ins","插入");
        labels[5] = UI_TR("Close","关闭");
        active_idx = unit_page ? 1 : 0;

    } else if (st->popup == POPUP_PLOT_SETUP) {
        labels[0] = UI_TR("Std","标准");
        labels[1] = UI_TR("Trig","三角");
        labels[2] = "1:1";
        labels[3] = UI_TR("Clr","清空");
        labels[4] = UI_TR("Apply","应用");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_INTEGRAL) {
        if (st->follow_root) {
            labels[5] = UI_TR("Cancel","取消");

        } else {
            labels[0] = UI_TR("Clr","清空");
            labels[1] = UI_TR("Trace","追踪");
            labels[2] = "0..1";
            labels[3] = UI_TR("Swap","交换");
            labels[4] = UI_TR("Run","运行");
            labels[5] = UI_TR("Close","关闭");

        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_JUMP_X) {
        labels[0] = UI_TR("Clr","清空");
        labels[1] = "";
        labels[2] = "";
        labels[3] = "";
        labels[4] = st->popup == POPUP_NUM_SETUP ? UI_TR("Apply","应用") : UI_TR("Go","跳转");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_MODES) {
        for (int i = 0; i < 3; ++i) labels[i] = modeGroupName(i);
        active_idx = modeGroup(st->popup_sel);
        if (st->popup_sel != MODE_AUTO_SOLVE || st->natural)
            labels[4] = UI_TR("Change","切换");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup == POPUP_HELP) {
        labels[0] = UI_TR("Next>","下页");
        labels[1] = "";
        labels[2] = "";
        labels[3] = "";
        labels[4] = "";
        labels[5] = UI_TR("Close","关闭");

    } else if (st->popup == POPUP_PLOT_CALC) {
        labels[0] = UI_TR("Copy X","复制X");
        labels[1] = st->plot_trace_slope ? UI_TR("Copy m","复制m") : UI_TR("Copy Y","复制Y");
        labels[2] = st->plot_trace_slope ? UI_TR("Line","直线") : UI_TR("CopyXY","复制XY");
        labels[3] = "";
        labels[4] = UI_TR("OK","确定");
        labels[5] = UI_TR("Close","关闭");

    } else if (st->popup == POPUP_PRETTY) {
        // Header = current view. F2 names the destination. A failed
        // expression has no result to copy, but can be recalled for repair.
        static const char *const kNext[3] = { "Res", "In", "Both" };
        static const char *const kNextZh[3] = { "结果", "原式", "两者" };
        const int idx = st->pretty_hist_idx;
        const CalcHistEntry *e = idx >= 0 && idx < st->hist_count ? &st->hist[idx] : NULL;
        const bool input = st->pretty_view_mode == 2 || !e || e->displayError();
        labels[0] = input ? UI_TR("CopyE","复制式") : UI_TR("CopyR","复制值");
        labels[1] = (ui_language_zh ? kNextZh : kNext)[st->pretty_view_mode % 3];
        labels[2] = e && st->pretty_view_mode!=2 && e->canFlip() ? "F<>D" : "";
        labels[3] = (st->pretty_hist_idx > 0) ? UI_TR("<Prev","上页") : "";
        labels[4] = (st->pretty_hist_idx + 1 < st->hist_count) ? UI_TR("Next>","下页") : "";
        labels[5] = UI_TR("Close","关闭");

    } else if (st->popup == POPUP_VARS) {
        labels[0] = UI_TR("Ins","插入");
        labels[3] = UI_TR("Del","删除");
        labels[4] = UI_TR("Insert","插入");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup == POPUP_CATALOG) {
        labels[0] = UI_TR("<Cat","前类");
        labels[1] = UI_TR("Cat>","后类");
        labels[2] = UI_TR("Clr","清空");
        labels[3] = st->shift ? UI_TR("<Page","前页") : UI_TR("Page","翻页");
        labels[4] = UI_TR("Insert","插入");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup != POPUP_NONE) {
        labels[0] = "CAS";
        labels[1] = UI_TR("Cat","目录");
        labels[2] = st->popup==POPUP_CAS && st->mode==MODE_CALC ? "rsolve" :
                    st->popup==POPUP_MENU && st->mode==MODE_CALC && st->editor.cursor>0 ?
                    UI_TR("Find","查找") : "";
        labels[3] = st->popup==POPUP_MENU && st->mode==MODE_CALC &&
                    st->natural && st->natural->menu ? UI_TR("Eq opts","方程") : "";
        labels[4] = st->popup==POPUP_MENU ? UI_TR("Open","打开") :
                    st->shift && !st->plot_editing_fx ? UI_TR("Menu","菜单") : UI_TR("Insert","插入");
        labels[5] = UI_TR("Back","返回");

    } else if ((st->mode==MODE_CALC && st->editor.wrap) ||
               (st->mode==MODE_SYMB && st->plot_editing_fx && st->plot_edit.wrap)) {
        if (st->shift) {
            labels[0]=UI_TR("Exit","退出");
            labels[1]=UI_TR("Pair","跳括号");
            labels[2]=UI_TR("Copy","复制");
            labels[3]="";
            labels[4]="";
            labels[5]=UI_TR("Cancel","取消");
        } else {
            labels[0]="( )";
            labels[1]="[ ]";
            labels[2]="{ }";
            labels[3]=UI_TR("sqrt","根号");
            labels[4]=UI_TR("All","全选");
            labels[5]=UI_TR("Cancel","取消");

        }
    } else if (st->mode == MODE_SYMB) {
        if (st->plot_editing_fx) {
            labels[0] = st->shift ? UI_TR("Wrap","选区") : UI_TR("Clr","清空");
            labels[1] = st->shift ? UI_TR("Pair","跳括号") : UI_TR("Func","常用");
            labels[2] = "y";
            labels[3] = "=";
            labels[4] = UI_TR("OK","确定");
            labels[5] = UI_TR("Back","返回");

        } else {
            labels[0] = UI_TR("Edit","编辑");
            labels[1] = UI_TR("Chk","选用");
            labels[2] = UI_TR("Clr","清空");
            labels[3] = UI_TR("Win","窗口");
            labels[4] = UI_TR("Plot","绘图");
            labels[5] = UI_TR("Calc","计算");

        }
    } else if (st->mode==MODE_TABLE && st->shift) {
        tableCopyKeys(st,labels);
    } else if (st->mode == MODE_TABLE) {
        labels[0] = UI_TR("PgUp","上页");
        labels[1] = UI_TR("PgDn","下页");
        labels[2] = "x=0";
        labels[3] = UI_TR("dx<>","步长");
        labels[4] = (activePlotCount(st) > 2) ? (st->table_detail ? UI_TR("Next","下一项") : UI_TR("Cols","列")) : UI_TR("Plot","绘图");
        labels[5] = st->table_detail ? UI_TR("Grid","表格") : UI_TR("Back","返回");

    } else if (st->mode == MODE_PLOT) {
        active_idx = 0;
        labels[0] = st->plot_trace_mode ? UI_TR("Trace","追踪") : UI_TR("Pan","平移");
        labels[1] = UI_TR("Z+","放大");
        labels[2] = UI_TR("Z-","缩小");
        labels[3] = st->shift ? UI_TR("Math","分析") : (st->plot_autofit_pending ? UI_TR("Cancel","取消") : st->plot_y_fitted ? "1:1" : UI_TR("Auto","自适应"));
        labels[4] = UI_TR("Symb","函数");
        labels[5] = UI_TR("Back","返回");

    } else if (st->hist_focus >= 0) {
        const auto &entry=st->hist[st->hist_focus];
        char original[CALC_EXPR_MAX];
        labels[0] = st->shift && st->natural &&
                    calc_eq::restore(entry.expr, original, sizeof(original)) ? UI_TR("Eq","原式") : UI_TR("CopyE","复制式");
        labels[1] = entry.canPage() && entry.displayError() ? "" : UI_TR("CopyR","复制值");
        labels[2] = (st->shift && st->editor.cursor > 0) ? UI_TR("Find","查找") :
                    entry.canPage() ? UI_TR("Rows","各行") : entry.canFlip() ? "F<>D" : "";
        labels[3] = "2D";
        labels[4] = UI_TR("Del","删除");
        labels[5] = UI_TR("Edit","编辑");
    } else if (st->shift) {
        labels[0] = UI_TR("Wrap","选区");
        labels[1] = UI_TR("Pair","跳括号");
        labels[2] = st->editor.cursor > 0 ? UI_TR("Find","查找") :
                    (st->hist_count && st->hist[st->hist_count-1].canPage() ? UI_TR("Rows","各行") : "F<>D");
        labels[3] = st->natural ? (st->natural->expanded ? UI_TR("Shrink","收起") : UI_TR("Expand","展开")) : "2D";
        labels[4] = UI_TR("Lab","工具");
        labels[5] = UI_TR("Comp.","补全");
    } else {
        labels[0] = "CAS";
        labels[1] = UI_TR("Func","常用");
        labels[2] = st->hist_count && st->hist[st->hist_count-1].canPage() ? UI_TR("Rows","各行") : "F<>D";
        labels[3] = st->deg_mode ? UI_TR("Deg","度") : UI_TR("Rad","弧度");
        labels[4] = UI_TR("Menu","菜单");
        labels[5] = UI_TR("Plot","绘图");
    }

    disp->resetClip();
    UI_SoftBar::paint(disp,labels,active_idx,!first_only && st->shift && softbarHasShift(st),first_only);
}

// The normal scroll bar becomes a compact dark pointer on the side
// containing the off-screen partner. Both pixels stay inside the margin.
static inline int editorHints(const CalcEditor *ed,int width,EditorMarks m) {
    return (ed->scroll>0 ? 1 : 0) | (ed->len-ed->scroll>width ? 2 : 0) |
           (m.second==-3 ? 4 : m.second==-4 ? 8 : 0);
}
static void editorSide(UI_Display *d,int x,int y,int hints,int side) {
    const bool active=hints&(side<<2);
    d->draw_vline(x,y+2,y+9,active ? UI_COL_INK : hints&side ? UI_COL_MUTED : UI_COL_WHITE);
    const int q=x+(side==1 ? 1 : -1);
    d->draw_vline(q,y+2,y+9,active ? UI_COL_INK : UI_COL_WHITE);
    if (active) {
        d->draw_vline(x,y+2,y+3,UI_COL_WHITE);
        d->draw_vline(x,y+8,y+9,UI_COL_WHITE);
    }
}

// 1px insertion bar + a clear 1px gap. The gap survives blinking so
// neither the minus sign nor the decimal moves, and only 10 LCD pixels
// need to be sent on a blink. Reuse the spare high bit of the hint mask.
static constexpr int EditorBar=0x10;
static inline int editorStyle(EditorMarks m,int i,bool range) {
    if (!range) return m.style(i);
    if (i<m.first || i>=m.second) return 0;
    return 4; // continuous Wrap highlight with no corner strokes
}


struct EditorProjection {
    uint8_t glyph[CALC_ED_VIS_CHARS], mark[CALC_ED_VIS_CHARS];
    int count=0, caret=-1, pixels=0;

    EditorProjection(const uint8_t *source,int len,int at,EditorMarks marks,bool range) {
        for (int i=0;i<len;++i) {
            if (i==at) caret=pixels;
            if (source[i]==CalcGlyphTail) continue;
            glyph[count]=source[i];
            mark[count++]=editorStyle(marks,i,range);
            pixels+=calcGlyphWidth(source[i]);
        }
        if (at==len) caret=pixels;
    }
};

// Compare visual columns, not source offsets, because pi and infinity
// hide multiple ASCII bytes and infinity is one pixel wider.
static __attribute__((noinline)) bool paintCompactEditor(UI_Display *d,CalcEditor *ed,
                    EditorInk &ink,int x,int y,int count,int caret,
                    EditorMarks marks,bool range,bool oldRange,int hints,bool symbols) {
    const bool rebuild=ed->changed_from!=255 || ed->scroll!=ink.offset ||
                       count!=ink.count || symbols!=ink.symbols;
    if (!rebuild && !(marks!=ink.marks) && range==oldRange &&
        caret>=0 && ink.caret>=0 && caret<=count && ink.caret<=count) {
        // Only the cells between the two insertion bars move. Walk the
        // cached source-to-ink projection once; don't rebuild two complete
        // visual rows to advance one column or blink a stationary caret.
        const int lo=caret<ink.caret ? caret : ink.caret;
        const int hi=caret>ink.caret ? caret : ink.caret;
        int px=0;
        for (int i=0;i<lo;++i)
            if (ink.cells[i]!=CalcGlyphTail) px+=calcGlyphWidth(ink.cells[i]);
        int newBar=px;
        for (int i=lo;i<hi;++i) {
            const uint8_t cell=ink.cells[i];
            if (cell==CalcGlyphTail) continue;
            const int style=editorStyle(marks,i,range)|(calcEditorGlyph(cell) ? UI_Display::MathCell : 0);
            if (!d->drawEditorCell(x+px+(i>=caret ? 2 : 0),y,cell&127,false,style,cell&128)) return false;
            px+=calcGlyphWidth(cell);
        }
        if (caret==hi) newBar=px;
        if (caret!=ink.caret) d->draw_rect(x+newBar,y,2,12,-1,UI_COL_WHITE);
        if (caret!=ink.caret || ((ink.hints^hints)&EditorBar))
            d->draw_vline(x+newBar,y+1,y+10,(hints&EditorBar) ? UI_COL_INK : UI_COL_WHITE);
        return true;
    }
    const EditorProjection old(ink.cells,ink.count,ink.caret,ink.marks,oldRange);
    uint8_t rendered[CALC_ED_VIS_CHARS];
    if (rebuild) {
        for (int i=0;i<count;++i) rendered[i]=editorCell(ed,ed->scroll+i);
        if (symbols) calcEditorSymbols(ed,count,rendered);
    }
    // Movement and blinking change glyph positions/styles, not tokenization.
    const EditorProjection next(rebuild ? rendered : ink.cells,count,caret,marks,range);
    int oldX=0, nextX=0;
    for (int i=0;i<next.count;++i) {
        const uint8_t cell=next.glyph[i];
        const int mark=next.mark[i];
        const int col=nextX+(nextX>=next.caret ? 2 : 0);
        const bool same=i<old.count && cell==old.glyph[i] && mark==old.mark[i] &&
                        col==oldX+(oldX>=old.caret ? 2 : 0);
        if (i<old.count) oldX+=calcGlyphWidth(old.glyph[i]);
        nextX+=calcGlyphWidth(cell);
        if (same) continue;
        const int style=calcEditorGlyph(cell) ? mark|UI_Display::MathCell : mark;
        if (!d->drawEditorCell(x+col,y,cell&127,false,style,cell&128)) return false;
    }
    if (old.pixels>next.pixels)
        d->fillBand(x+next.pixels+2,y,old.pixels-next.pixels,12,UI_COL_WHITE);
    const int bar=x+next.caret;
    if (old.caret!=next.caret) d->draw_rect(bar,y,2,12,-1,UI_COL_WHITE);
    if (old.caret!=next.caret || ((ink.hints^hints)&EditorBar))
        d->draw_vline(bar,y+1,y+10,(hints&EditorBar) ? UI_COL_INK : UI_COL_WHITE);
    if (rebuild) memcpy(ink.cells,rendered,count);
    return true;
}

// A clean editor keeps its border, margins and unmodified cells. Redraw
// conservatively on any change of focus or view. A caret one past the last
// visible column uses two pixels of padding, not a 41st glyph.
template<bool wrap=false>
static CALC_DRAW_FAST bool paintEditorDelta(UI_Display *d, CalcEditor *ed,
                                          EditorInk &ink, int width, bool visible, int slot) {
    if ((ink.width & (wrap ? 127 : 255)) != width) return false;
    const bool symb = width == SYMB_VIS;
    const int x = symb ? 60 : CALC_ED_TEXT_X, y = symb ? symbY(slot)+3 : CALC_ED_TEXT_Y;
    const int count = ed->len-ed->scroll < width ? ed->len-ed->scroll : width;
    const int caret = ed->cursor-ed->scroll;
    const bool oldRange=wrap && (ink.width&128), range=wrap && ed->wrap;
    const EditorMarks marks=range ? editorRange(ed,width) : editorMarks(ed,width);
    const bool highlights=marks!=ink.marks || range!=oldRange;
    const int hints=editorHints(ed,width,marks)|(visible ? EditorBar : 0);
    if ((hints^ink.hints)&5) editorSide(d,symb ? 58 : CALC_ED_BOX_X+2,y,hints,1);
    if ((hints^ink.hints)&10) editorSide(d,symb ? 243 : CALC_ED_BOX_X+CALC_ED_BOX_W-3,y,hints,2);
    const bool symbols=ed->changed_from==255 ? ink.symbols : calcHasDisplaySymbols(ed->buf);
    if (symbols || ink.symbols) {
        if (!paintCompactEditor(d,ed,ink,x,y,count,caret,marks,range,oldRange,hints,symbols))
            return false;
        ink.symbols=symbols;
        ink.marks=marks;
        if (wrap) ink.width=width|(range ? 128 : 0);
        ink.offset=ed->scroll;
        ed->changed_from=255;
        ink.count=count;
        ink.caret=caret;
        ink.hints=hints;
        return true;
    }
    int n = count>ink.count ? count : ink.count;
    // Text edits damage a suffix; pure cursor moves usually change two
    // cells. A viewport shift can change the entire row. Preserve the
    // unchanged opening bracket when its other end advances.
    int first=ink.offset==ed->scroll ? ed->changed_from-ed->scroll : 0;
    if (first<0) first=0;
    int last=first<n ? n : 0;
    auto include=[&](int i) {
        if (i<0 || i>=n) return;
        if (i<first) first=i;
        if (i>=last) last=i+1;
    };
    if (ink.caret!=caret) {
        include(ink.caret); include(caret);
        if (ink.caret==n || caret==n) last=n;
    }
    // The selection endpoints can both lie outside the viewport. Compare
    // the visible styles, not just the two endpoints. Keep the regular
    // typing path specialized for individual bracket highlights.
    if (wrap && highlights) { first=0; last=n; }
    else if (highlights) {
        const auto changed=[&](int i) {
            if (i>=0 && marks.style(i)!=ink.marks.style(i)) include(i);
        };
        changed(marks.first); changed(marks.second);
        changed(ink.marks.first); changed(ink.marks.second);
    }
    for (int i=first;i<last;++i) {
        const uint8_t cell=i<count ? editorCell(ed,ed->scroll+i) : ' ';
        const uint8_t previous=i<ink.count ? ink.cells[i] : ' ';
        ink.cells[i]=cell;
        if (previous==cell && (i>=ink.caret)==(i>=caret) &&
            (!highlights || editorStyle(marks,i,range)==editorStyle(ink.marks,i,oldRange))) continue;
        const int col=x+6*i+(i>=caret ? 2 : 0);
        if (!d->drawEditorCell(col,y,cell&127,false,editorStyle(marks,i,range),cell&128)) return false;
    }
    const int bar=x+caret*6;
    if (ink.caret!=caret) d->draw_rect(bar,y,2,12,-1,UI_COL_WHITE);
    if (ink.caret!=caret || ((ink.hints^hints)&EditorBar))
        d->draw_vline(bar,y+1,y+10,visible ? UI_COL_INK : UI_COL_WHITE);
    ink.marks = marks;
    if (wrap) ink.width=width|(range ? 128 : 0);
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.count = count;
    ink.caret = caret;
    ink.hints = hints;
    return true;
}

static void drawEditorBox(UI_Display *disp, CalcEditor *ed, EditorInk &ink,
                          int box_x, int box_y, int box_w, int box_h,
                          int text_x, int text_y, int vis_chars,
                          bool focused, bool cursor_vis) {
    disp->draw_rect(box_x, box_y, box_w, box_h,
                          focused ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);

    disp->setClip(box_x + 2, box_y + 1, box_x + box_w - 3, box_y + box_h - 2);

    int x = text_x;
    int end_idx = ed->scroll + vis_chars;
    if (end_idx > ed->len) end_idx = ed->len;
    const bool range=focused && ed->wrap;
    ink.marks=range ? editorRange(ed,vis_chars) :
              focused ? editorMarks(ed,vis_chars) : EditorMarks{-1,-1};
    ink.hints=editorHints(ed,vis_chars,ink.marks)|(focused && cursor_vis ? EditorBar : 0);
    if (ink.hints&1) editorSide(disp,box_x+2,text_y,ink.hints,1);
    if (ink.hints&2) editorSide(disp,box_x+box_w-3,text_y,ink.hints,2);
    ink.symbols=calcHasDisplaySymbols(ed->buf);
    for (int i=ed->scroll;i<end_idx;++i) ink.cells[i-ed->scroll]=editorCell(ed,i);
    if (ink.symbols) calcEditorSymbols(ed,end_idx-ed->scroll,ink.cells);
    int caret_x=-1;
    for (int i=ed->scroll;i<end_idx;++i) {
        const uint8_t cell=ink.cells[i-ed->scroll];
        if (focused && i==ed->cursor) {
            caret_x=x;
            x+=2;
        }
        if (cell==CalcGlyphTail) continue;
        const int mark=editorStyle(ink.marks,i-ed->scroll,range);
        const bool symbol=calcEditorGlyph(cell);
        if ((!mark && !(cell&128) && !symbol) ||
            !disp->drawEditorCell(x,text_y,cell&127,false,symbol ? mark|UI_Display::MathCell : mark,cell&128)) {
            if (symbol)
                disp->draw_math_glyph(x,text_y+1,ui_math_ink::face(cell-1,false),calcGlyphWidth(cell),10,UI_COL_INK);
            else
                disp->draw_char_ascii(x,text_y,cell&127,12,UI_COL_INK,-1);
        }
        x+=calcGlyphWidth(cell);
    }

    if (focused && cursor_vis)
        disp->draw_vline(caret_x>=0 ? caret_x : x,text_y+1,text_y+10,UI_COL_INK);

    disp->resetClip();
    ink.width = focused ? vis_chars|(range ? 128 : 0) : 0;
    ink.offset=ed->scroll;
    ed->changed_from=255;
    ink.caret = focused ? ed->cursor-ed->scroll : -1;
    ink.count = end_idx-ed->scroll;
}

static CalcHistAnswer measureAnswer(const char *text) {
    if (calcPrettyHasRichMath(text)) {
        CalcPrettyBounds b;
        const bool small=!calcPrettyMeasure(text,false,&b) || !b.ok || b.height>38;
        if ((!small || (calcPrettyMeasure(text,true,&b) && b.ok)) && b.height>0) {
            return {(int16_t)b.width,(int16_t)b.height,(int16_t)b.baseline,small};
        }
    }
    return {};
}

static constexpr int HIST_INNER_H=CALC_HIST_Y1-CALC_HIST_Y0-1; // 15..91
static void measureHistCard(CalcState *st, CalcHistEntry *e, int inner_w, CalcHistCardLayout *out) {
    const int budget=HIST_INNER_H-(st->natural ? 18 : 0);
    if (e->layout_inner_w == inner_w) {
        *out = e->layout;
        return;
    }

    // Reserve the taller of the two measured answers, regardless of which
    // one is initially visible (DEC, rapid F3 or returning from Both/Res).
    // Only one live alternate; archived cards require no second parse.
    int max_h=0;
    if (e->canFlip()) {
        st->live_layout=measureAnswer(e->matrix==MatrixPreview::Ready ? st->live_matrix : e->alternate());
        max_h=st->live_layout.height;
    }
    const bool eq_plain = st->natural && !e->is_error &&
        calc_eq::resultText(e->expr,e->result,e->is_approx,st->scratch,sizeof(st->scratch),&e->equation_label);
    out->primary=e->is_error || eq_plain ? CalcHistAnswer{} : measureAnswer(e->result);
    if (max_h<out->primary.height) max_h=out->primary.height;
    int need=max_h+2;
    if (need<13) need=13;

    // Fit the actual expression, not a fixed output-height threshold.
    // A one-line fallback is stable, scrollable and never costs result rows.
    out->top_base=-1;
    out->top_h=10;
    CalcPrettyBounds eb;
    if (need+10+4<=budget && calcPrettyHasRichMath(e->expr) &&
        calcPrettyMeasure(e->expr,true,&eb) && eb.ok && eb.width<=inner_w-8 &&
        eb.height+2+need+4<=budget) {
        out->top_base=(int8_t)eb.baseline;
        if (eb.height+2>10) out->top_h=(uint8_t)(eb.height+2);
    }
    const int room=budget-out->top_h-4;
    out->res_h=(uint8_t)(need>room ? room : need);
    out->card_h=(uint8_t)(out->top_h+out->res_h+4);

    e->layout=*out;
    e->layout_inner_w=(int16_t)inner_w;
}

// Input and result keep their own endpoints. A short answer (or a
// narrower 2D result) must not make the tail of a long input unreachable.
static int histPan(CalcState *st, int end) {
    if (end > st->hist_end) st->hist_end = end;
    return st->hist_hscroll < end ? st->hist_hscroll : end;
}

static void drawHistInput(UI_Display *disp, CalcState *st, const char *expr,
                          bool focused, int x, int y, int w, bool pan_only, bool flip_only) {
    const int width=w-12;
    const bool symbols=calcHasDisplaySymbols(expr);
    const CalcTextFit fit=symbols ? calcFitSymbols(expr,width) :
        CalcTextFit{-1,(int)strlen(expr)-width/ui_math_ink::Width};
    const int end=fit.pan;
    const int pan = focused && end > 0 ? histPan(st, end) : 0;
    if (flip_only) return; // preserve the input limit even when not painting
    if (pan_only) {
        if (end <= 0) return;
        disp->fillBand(x,y,w,8,UI_COL_SURFACE);
    }
    disp->draw_char_ascii(x, y, pan ? '<' : '>', 8, UI_COL_MUTED, -1);
    if (symbols) calcTextSymbols(disp,x+12,y,width,8,UI_COL_SECONDARY,expr,pan,fit.pixels);
    else disp->draw_text_clipped(x+12,y,width,8,UI_COL_SECONDARY,-1,expr+pan);
}

static void drawHistPlainResult(UI_Display *disp, CalcState *st, const CalcHistEntry &entry,
                                bool focused, int card_x, int card_w, int y, bool pan_only) {
    const int inner_x = card_x + 6;
    const int inner_w = card_w - 11;
    const char *prefix = entry.displayError() ? "[!] " : (entry.visibleApprox() ? "~ " : "= ");
    const uint8_t fg = entry.displayError() ? UI_COL_MUTED : UI_COL_INK;
    // Keep the marker outside the 256-byte result buffer. A legal
    // 255-byte answer (or diagnostic) used to lose its final 2 (or 4)
    // bytes before measuring, making the missing digits unrecoverable.
    static_assert(sizeof(st->scratch) >= CALC_OUT_MAX, "history result");
    const char *body = entry.visibleResult(st->live_matrix);
    const bool equation = st->natural && !entry.displayError() &&
        calc_eq::resultText(entry.expr,body,entry.visibleApprox(),st->scratch,sizeof(st->scratch),&entry.equation_label);
    if (equation) body = st->scratch;
    else if (!entry.displayError() && (strchr(body, '[') || strchr(body, '('))) {
        calcFormatPlainDisplay(body, st->scratch, sizeof(st->scratch));
        body = st->scratch;
    }
    const int pfx = equation ? 0 : entry.displayError() ? 4 : 2;
    const bool symbols=!entry.displayError() && calcHasDisplaySymbols(body);
    const int cap=inner_w/ui_math_ink::Width;
    const int len=symbols ? 0 : pfx+(int)strlen(body);
    const CalcTextFit fit=symbols ? calcFitSymbols(body,inner_w,pfx) :
        CalcTextFit{len*ui_math_ink::Width,len>cap ? len-cap : 0};
    const int end=fit.pan;
    if (pan_only) {
        if (!end) return;
        // The left arrow starts just beyond the two-column stripe.
        disp->fillBand(card_x+2,y,card_w-3,12,UI_COL_SURFACE);
    }
    const int scroll = focused ? histPan(st, end) : 0;
    const int right = card_x + card_w - 5;
    int x = end ? inner_x : right - fit.pixels;
    if (scroll < pfx) {
        disp->draw_text_raw(x, y, 12, fg, -1, prefix + scroll);
        x += 6*(pfx - scroll);
    }
    const int start=scroll>pfx ? scroll-pfx : 0;
    if (symbols) calcTextSymbols(disp,x,y,right-x,12,fg,body,start,fit.pixels-pfx*ui_math_ink::Width);
    else disp->draw_text_clipped(x,y,right-x,12,fg,-1,body+start);
    if (focused && scroll > 0) {
        disp->draw_char_ascii(card_x + 2, y + 3, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
    if (focused && scroll < end) {
        disp->draw_char_ascii(card_x + card_w - 7, y + 3, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
}

// Clear answer ink and both arrowheads, not the stripe or row above.
static void clearHistAnswer(UI_Display *disp,int x,int y,int w,int h,bool focused) {
    disp->fillBand(x+2,y,w-3,h,focused ? UI_COL_SURFACE : UI_COL_WHITE);
}



static bool setNaturalInputMode(CalcState *st,bool enable) {
    if (enable && !st->natural) {
        void *p=malloc(sizeof(NaturalSession));
        if (!p) { setToast(st,UI_TR("Low RAM: using Linear","内存不足，保留线性")); return false; }
        st->natural=new (p) NaturalSession();
    } else if (!enable && st->natural) {
        const auto allowLinear=[&](const CalcEditor &ed,bool parked) {
            if (strchr(ed.buf,'\n')) {
                setToast(st,parked ?
                    UI_TR("Other draft: two equations","另一草稿有两个方程") :
                    UI_TR("Finish or remove second equation","请完成或删除第二个方程"));
                return false;
            }
            EditorClosers omit;
            const bool optional=calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit);
            if (CalcNaturalEdit::firstRequired(ed.buf,optional ? &omit : nullptr)>=0) {
                setToast(st,parked ?
                    UI_TR("Other draft: fill empty slots","另一草稿：请先填好空槽") :
                    UI_TR("Fill slots before switching","请填好空槽再切换"));
                return false;
            }
            return true;
        };
        // Layout is shared by A and B. A parked draft can still contain
        // Natural-only state that Linear cannot safely display or submit.
        if (!allowLinear(st->editor,false) ||
            (st->parked && st->parked->editor.len && !allowLinear(st->parked->editor,true))) return false;
        free(st->natural);
        st->natural=nullptr;
    }
    for (int i=0;i<st->hist_count;i++) st->hist[i].layout_inner_w=0;
    st->editor.changed_from=0;
    st->ink.width=0;
    if (enable!=config_get_calc_natural()) config_set_calc_natural(enable);
    st->dirty_mask=CALC_DIRTY_FULL;
    return true;
}
static constexpr int NATURAL_COMPACT_RULE=75, NATURAL_TALL_RULE=29;
static bool naturalEditingWide(const CalcState *st) {
    const auto *n=st->natural;
    return n && st->hist_focus<0 &&
        (n->expanded || (n->view.valid && n->view.panel_y<=NATURAL_TALL_RULE+1));
}

static void drawCalcHistory(UI_Display *,CalcState *,bool pan_only=false,bool flip_only=false);

struct NaturalFitContext {
    UI_Display *display;
    CalcState *state;
    bool delta, history;
};

static int fitNaturalPanel(void *opaque,int contentHeight) {
    auto &f=*static_cast<NaturalFitContext *>(opaque);
    auto &n=*f.state->natural;
    const int y=f.state->hist_focus>=0 ? NATURAL_COMPACT_RULE :
        contentHeight>CALC_ED_Y1-NATURAL_TALL_RULE ? UI_CONTENT_Y :
        n.expanded || contentHeight>CALC_ED_Y1-NATURAL_COMPACT_RULE ? NATURAL_TALL_RULE :
        NATURAL_COMPACT_RULE;
    const bool move=n.view.valid && n.view.panel_y!=y+1;
    // Do not render History while the Natural panel's tree is live on
    // the UI stack. Its own rich-result drawing is another recursion.
    f.history=y==NATURAL_COMPACT_RULE && (move || f.history);
    if (y==NATURAL_TALL_RULE && (move || !f.delta)) {
        f.display->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,y-UI_CONTENT_Y,UI_COL_WHITE);
        if (n.expanded && contentHeight<=CALC_ED_Y1-NATURAL_COMPACT_RULE)
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("Natural   SH+F4: shrink","自然输入  SH+F4 收起"));
        else if (n.expanded)
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("SH+F4: auto fit","SH+F4 自适应"));
        else
            f.display->draw_text_raw(5,15,12,UI_COL_SECONDARY,-1,
                UI_TR("Expanded input","展开输入"));
    }
    if (move || !f.delta)
        f.display->draw_hline(0,LCD_PIX_W-1,y,UI_COL_RULE);
    return y+1;
}

static void naturalPaint(UI_Display *d, CalcState *st,bool delta,bool history=false) {
    auto &n=*st->natural;
    auto &e=st->editor;
    const bool focus=st->hist_focus<0;
    const bool on=focus && st->cursor_visible && !st->engine.isBusy();
    const int anchor=e.wrap ? int(e.wrap)-1 : focus ? n.deleteStart : -1;
    n.wrapPainted=bool(e.wrap);
    if (anchor>=0 && !e.wrap) n.deleteShown=true;
    if (delta && e.changed_from==255 && n.cursor==e.cursor && n.anchor==anchor) {
        calcNaturalBlink(d,n.view,UI_COL_INK,on);
        return;
    }
    const char *at=strchr(e.buf,'\n');
    NaturalFitContext fit{d,st,delta,history};
    calcNaturalRender(d,e.buf,e.cursor,anchor,at ? int(at-e.buf) : -1,0,NATURAL_COMPACT_RULE+1,
                      LCD_PIX_W,CALC_ED_Y1-NATURAL_COMPACT_RULE,UI_COL_INK,on,&n.view,
                      delta,!e.wrap && n.deleteStart>=0,fitNaturalPanel,&fit,
                      !delta || n.expanded || !n.view.valid || n.view.panel_y!=NATURAL_COMPACT_RULE+1);
    if (fit.history) drawCalcHistory(d,st);
    n.cursor=e.cursor;n.anchor=anchor;e.changed_from=255;
}

static int calcKeyGuideY() {return ui_language_zh ? 63 : 68;}
static int calcKeyGuideHeight() {return ui_language_zh ? 12 : 8;}
static void drawCalcKeys(UI_Display *disp,const CalcState *st) {
    disp->draw_text_centered(12,calcKeyGuideY(),232,calcKeyGuideHeight(),UI_COL_TEXT,-1,
        st->editor.wrap ? UI_TR("<> Select  SH+(:Copy  ENTER:()","左右键选择  SH+( 复制  ENTER 加括号") :
        UI_TR("[F1] CAS  [F2] Func  [F6] Plot","F1 CAS   F2 常用   F6 绘图"));
}

static void drawCalcHistory(UI_Display *disp, CalcState *st, bool pan_only, bool flip_only) {
    const int shave=st->natural ? 18 : 0;
    const int last=CALC_HIST_Y1-shave;
    const int slots=st->natural ? 2 : CALC_HIST_VISIBLE;
    const bool partial=pan_only || flip_only;
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
    if (!partial) disp->fillBand(0,CALC_HIST_Y0,LCD_PIX_W,last-CALC_HIST_Y0+1,UI_COL_WHITE);
    st->hist_end = 0;
    if (st->hist_focus < 0) histEnsureVisible(st);

    if (st->hist_count == 0) {
        // A live key guide rather than a second oversized title. This band
        // also has a tiny, independent repaint when Wrap is toggled.
        disp->draw_text_raw(14,22,12,UI_COL_INK,-1,"ExistOS CAS");
        disp->draw_text_clipped(147,23,100,12,UI_COL_SECONDARY,-1,UI_TR("SH+F6 Complete","SH+F6 补全"));
        disp->draw_hline(12,243,37,UI_COL_RULE);
        disp->draw_text_raw(14,41,8,UI_COL_INK,-1,"diff(sin(x),x)");
        disp->draw_text_raw(134,41,8,UI_COL_INK,-1,"int(x^2,x)");
        disp->draw_text_raw(14,53,8,UI_COL_INK,-1,"solve(x^2-2=0,x)");
        disp->draw_text_raw(134,53,8,UI_COL_INK,-1,"factor(x^4-1)");
        disp->draw_vline(126,41,59,UI_COL_RULE);
        disp->draw_rect(7,ui_language_zh ? 62 : 65,242,17,-1,UI_COL_CARD);
        drawCalcKeys(disp,st);
    } else if (!st->pretty_mode) {
        bool has_sb = (st->hist_count > slots);
        int card_x = 3;
        int card_w = has_sb ? 245 : 250;
        int visible = (st->hist_count < slots) ? st->hist_count : slots;
        int first_slot = slots - visible;

        for (int i = 0; i < visible; i++) {
            int idx = st->hist_scroll + i;
            if (idx < 0 || idx >= st->hist_count) continue;
            const CalcHistEntry *e = &st->hist[idx];
            bool focused = (idx == st->hist_focus);
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) continue;
            int card_y = 15 + (st->natural?8:0) + (first_slot + i) * CALC_HIST_ITEM_STRIDE;

            if (focused && !partial) {
                UI_Chrome::rowFocus(disp,card_x,card_y,card_w,CALC_HIST_ITEM_H,true);
            } else if (!partial && i + 1 < visible) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + CALC_HIST_ITEM_H, UI_COL_PILL_BG);
            }

            /* Top sub-row: "> expr" left-aligned */
            int inner_x = card_x + 6;
            int inner_w = card_w - 11;
            drawHistInput(disp, st, e->expr, focused, inner_x, card_y+2, inner_w, pan_only, flip_only);
            if (flip_only) clearHistAnswer(disp,card_x,card_y+10,card_w,12,focused);
            drawHistPlainResult(disp, st, *e, focused, card_x, card_w, card_y + 10, pan_only);
        }

        if (has_sb && !partial) {
            disp->draw_scrollbar(251, 16, 75-shave,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)slots,
                                 (uint32_t)st->hist_scroll);
        }
    } else {
        /* Inline Adaptive 2D Natural Display Mode */
        const int avail_h = HIST_INNER_H-shave;
        bool has_sb = (st->hist_count > 1);
        int card_x = 3;
        int card_w = has_sb ? 245 : 250;
        int inner_x = card_x + 6;
        int inner_w = card_w - 11;

        /* Pack visible cards (up to 3 fit in 77px) */
        int vis_idx[CALC_HIST_VISIBLE];
        CalcHistCardLayout vis_lay[CALC_HIST_VISIBLE];
        int vis_cnt = 0;
        int total_h = 0;

        if (st->hist_focus < 0 || st->hist_focus >= st->hist_count) {
            /* Editor focused: anchor newest entries at bottom */
            for (int idx = st->hist_count - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout lay;
                measureHistCard(st, &st->hist[idx], inner_w, &lay);
                int need = lay.card_h + ((vis_cnt > 0) ? 1 : 0);
                if (vis_cnt > 0 && total_h + need > avail_h) break;
                vis_idx[vis_cnt] = idx;
                vis_lay[vis_cnt] = lay;
                vis_cnt++;
                total_h += need;
            }
            /* Reverse so vis_idx[0..vis_cnt-1] is oldest -> newest */
            for (int i = 0; i < vis_cnt / 2; i++) {
                int ti = vis_idx[i];
                vis_idx[i] = vis_idx[vis_cnt - 1 - i];
                vis_idx[vis_cnt - 1 - i] = ti;
                CalcHistCardLayout tl = vis_lay[i];
                vis_lay[i] = vis_lay[vis_cnt - 1 - i];
                vis_lay[vis_cnt - 1 - i] = tl;
            }
        } else {
            /* Browsing history: guarantee hist_focus is visible */
            const int f = st->hist_focus;
            vis_idx[0] = f;
            measureHistCard(st, &st->hist[f], inner_w, &vis_lay[0]);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;

            /* Expand downward first, then upward */
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < CALC_HIST_VISIBLE; idx++) {
                measureHistCard(st, &st->hist[idx], inner_w, &vis_lay[vis_cnt]);
                const int need = 1 + vis_lay[vis_cnt].card_h;
                if (total_h + need > avail_h) break;
                vis_idx[vis_cnt++] = idx;
                total_h += need;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout play;
                measureHistCard(st, &st->hist[idx], inner_w, &play);
                if (total_h + 1 + play.card_h > avail_h) break;
                for (int i = vis_cnt; i > 0; i--) {
                    vis_idx[i] = vis_idx[i - 1];
                    vis_lay[i] = vis_lay[i - 1];
                }
                vis_idx[0] = idx;
                vis_lay[0] = play;
                vis_cnt++;
                total_h += 1 + play.card_h;
            }
        }

        if (vis_cnt > 0) {
            st->hist_scroll = vis_idx[0];
        }
        bool show_sb = (vis_cnt < st->hist_count);
        int cur_y = 15 + (avail_h - total_h);
        if (cur_y < 15) cur_y = 15;

        for (int i = 0; i < vis_cnt; i++) {
            int idx = vis_idx[i];
            const CalcHistEntry *e = &st->hist[idx];
            const CalcHistCardLayout &lay = vis_lay[i];
            bool focused = (idx == st->hist_focus);
            int card_y = cur_y;
            if (partial && (flip_only ? idx!=st->hist_count-1 : !focused)) {
                cur_y += lay.card_h + 1;
                continue;
            }
            const auto &rb=e->view==CalcHistoryText::View::Other ? st->live_layout : lay.primary;
            if (focused && !partial) {
                UI_Chrome::rowFocus(disp,card_x,card_y,card_w,lay.card_h,true);
            } else if (!partial && i + 1 < vis_cnt) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + lay.card_h, UI_COL_PILL_BG);
            }

            /* Top sub-row: Input expression (compact 2D or 8px text) */
            int top_y = card_y + 2;
            if (lay.top_base>=0 && !partial) {
                int my = top_y + lay.top_base - 6;
                if (my < top_y) my = top_y;
                disp->draw_char_ascii(inner_x, my, '>', 8, UI_COL_MUTED, -1);
                calcPrettyRenderEx(disp, e->expr,
                                   inner_x + 8, top_y, inner_w - 8, lay.top_h,
                                   0, 0, PRETTY_ALIGN_LEFT, true, UI_COL_SECONDARY, NULL);
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
            } else if (lay.top_base<0) {
                drawHistInput(disp, st, e->expr, focused, inner_x, top_y, inner_w, pan_only, flip_only);
            }

            /* Bottom sub-row: Output result (2D right-aligned/pannable or 1D fallback) */
            int res_y = top_y + lay.top_h + 1;
            if (pan_only && rb.height && rb.width<=inner_w-12) {
                // Only a long plain input moved. No parse/paint for a fixed result.
                cur_y += lay.card_h + 1;
                continue;
            }
            if (flip_only || (pan_only && rb.height))
                clearHistAnswer(disp,card_x,res_y,card_w,lay.res_h,focused);
            if (rb.height) {
                char pfx = e->visibleApprox() ? '~' : '=';
                int draw_top = (rb.height <= lay.res_h)
                                   ? (res_y + (lay.res_h - rb.height) / 2)
                                   : (res_y + 1);
                int pfx_y = draw_top + rb.baseline - 9;
                if (pfx_y < res_y) pfx_y = res_y;
                if (pfx_y + 12 > res_y + lay.res_h) pfx_y = res_y + lay.res_h - 12;

                if (rb.width <= inner_w - 12) {
                    int rx = card_x + card_w - 5 - rb.width;
                    disp->draw_char_ascii(rx - 10, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       rx, res_y, rb.width, lay.res_h,
                                       0, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
                } else {
                    int vw = inner_w - 12;
                    int max_px = rb.width - vw + 4;
                    if (max_px < 0) max_px = 0;
                    int pan = 0;
                    if (focused) {
                        pan = histPan(st, (max_px + 9) / 10) * 10;
                        if (pan > max_px) pan = max_px;
                    }
                    disp->draw_char_ascii(inner_x, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->visibleResult(st->live_matrix),
                                       inner_x + 10, res_y, vw, lay.res_h,
                                       pan, 0, PRETTY_ALIGN_LEFT, rb.small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, last);
                    if (focused) {
                        if (pan > 0) {
                            disp->draw_char_ascii(card_x + 2, res_y + lay.res_h / 2 - 4, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                        if (pan < max_px) {
                            disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h / 2 - 4, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                    }
                }
                if (rb.height + 2 > lay.res_h) {
                    disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h - 8, 'v', 8, UI_COL_MUTED,
                                          focused ? UI_COL_SURFACE : UI_COL_WHITE);
                }
            } else {
                drawHistPlainResult(disp, st, *e, focused, card_x, card_w,
                                    res_y+(lay.res_h-13)/2, pan_only);
            }

            cur_y += lay.card_h + 1;
        }

        if (show_sb && !partial) {
            disp->draw_scrollbar(251, 16, 75-shave,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)(vis_cnt > 0 ? vis_cnt : 1),
                                 (uint32_t)st->hist_scroll);
        }
    }

    if (st->hist_hscroll > st->hist_end) st->hist_hscroll = st->hist_end;

    /* Floating busy strip or transient toast at bottom of history area */
    if (st->engine.isBusy()) {
        disp->draw_round_rect(25, 75-shave, 208, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(24, 74-shave, 208, 16, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(28, 76-shave, 200, 12, UI_COL_INK, -1, UI_TR("Computing... [ON] Cancel","计算中… ON 取消"));
    } else if (st->toast_until_ms != 0U &&
               (int32_t)(ll_get_time_ms() - st->toast_until_ms) < 0) {
        const bool mixed=st->toast_msg[0]==UI_UTF8_MARK[0];
        const int font=mixed ? 12 : 8;
        int tw = disp->measure_text_px(st->toast_msg,font)+14;
        if (tw < 92) tw = 92;
        if (tw > 224) tw = 224;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx,76-shave,tw,14,UI_COL_INK,UI_COL_INK);
        disp->draw_text_centered(tx+4, (mixed ? 77 : 79)-shave, tw-8,font,UI_COL_WHITE,-1,st->toast_msg);
    }

    disp->resetClip();
}

static constexpr int PRETTY_X = 10, PRETTY_Y = 32, PRETTY_W = 236, PRETTY_H = 73;

static void drawPrettyBand(UI_Display *disp, CalcState *st, const CalcHistEntry &e, bool pan) {
    const int h = st->pretty_last_res_h;
    const int y = PRETTY_Y + PRETTY_H - h;
    if (pan) disp->fillBand(PRETTY_X,y,PRETTY_W,h,UI_COL_WHITE);
    calcPrettyRenderEx(disp, st->pretty_view_mode == 2 ? e.expr : e.visibleResult(st->live_matrix),
                       PRETTY_X, y, PRETTY_W, h, st->pretty_pan_x, st->pretty_pan_y,
                       PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
    // Any clipped expression can look complete. The two rails occupy
    // only the outer gutter; Input and scalar results pan just like matrices.
    const auto rail=[&](bool vertical,int size,int span,int pan_at) {
        if (size<=span) return;
        int thumb=span*span/(size+8);
        if (thumb<6) thumb=6;
        int off=pan_at*(span-thumb)/(size+8-span);
        if (off>span-thumb) off=span-thumb;
        if (vertical) {
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y,y+h-1,UI_COL_BORDER);
            disp->draw_vline(PRETTY_X+PRETTY_W+1,y+off,y+off+thumb-1,UI_COL_INK);
        } else {
            disp->draw_hline(PRETTY_X,PRETTY_X+PRETTY_W-1,y+h+1,UI_COL_BORDER);
            disp->draw_hline(PRETTY_X+off,PRETTY_X+off+thumb-1,y+h+1,UI_COL_INK);
        }
    };
    rail(false,st->pretty_bounds.width,PRETTY_W,st->pretty_pan_x);
    rail(true,st->pretty_bounds.height,h,st->pretty_pan_y);
}

// Only these modal pickers share the immutable panel + cursor path.
static bool picker(const CalcState *st) {
    return st->popup==POPUP_CAS || st->popup==POPUP_FUNC || st->popup==POPUP_MENU ||
           st->popup==POPUP_CATALOG || st->popup==POPUP_MODES || st->popup==POPUP_EQUATION ||
           st->popup==POPUP_VARS;
}

static constexpr int MENU_ROWS=6;
static int menuFirst(int index) {
    return index<MENU_ROWS ? 0 : index-MENU_ROWS+1;
}

// Last body row is above the softkey strip. Only touched rows are
// repainted during typing, including every edit queued in the same tick.
static bool secondColumn(const GridEditor &ed) {
    return ed.stats==STAT_Y || ed.stats==STAT_BOX_Y;
}

static __attribute__((noinline)) void drawMeanTest(UI_Display *disp,const GridEditor &ed) {
    const auto &f=ed.test;
    const auto &s=ed.report;
    const bool second=secondColumn(ed);
    const auto &col=second?s.y:s.x;
    study::Paint a{disp};
    UI_Chrome::sheet(disp,6,15,244,96);
    char buf[48];
    snprintf(buf,sizeof(buf),UI_TR("One-sample t    L%d    n=%d   df=%d","单样本 t   L%d   n=%d  df=%d"),
             second?s.ySlot:ed.data.slot+1,s.n,s.n-1);
    a.label(14,19,228,buf,UI_COL_TEXT);
    auto row=[&](int y,const char *label,double x) {
        char val[32];
        calc_decimal::format(val,x,13);
        a.label(14,y,70,label,UI_COL_MUTED,12);
        a.label(87,y,153,val,UI_COL_INK,12);
    };
    if (!f.result) {
        row(32,UI_TR("Mean","均值"),col.mean);row(45,UI_TR("Sample SD","样本标准差"),col.sample);
        a.label(14,61,70,"H0: mu =",UI_COL_TEXT,12);
        disp->draw_rect(84,59,158,17,UI_COL_INK,UI_COL_WHITE);
        a.label(87,61,153,*f.nullMean?f.nullMean:"_",UI_COL_TEXT,12);
        snprintf(buf,sizeof(buf),UI_TR("H1: mu %s H0 mean     F1: tail","H1: mu %s H0 均值   F1 改尾部"),f.hypothesis());
        a.center(10,81,236,buf);
        a.center(9,98,238,UI_TR("Assume independent normal observations","假定样本独立且服从正态分布"),UI_COL_MUTED);
    } else {
        snprintf(buf,sizeof(buf),"H1: mu %s %s",f.hypothesis(),f.nullMean);
        a.label(14,32,230,buf);
        row(43,"t",f.t);a.bg(9,55,238,14,UI_COL_ALT_ROW);
        row(56,f.p==1 && f.t!=0?UI_TR("p (near 1)","p 接近 1"):"p",f.p);
        a.center(9,71,238,UI_TR("95% CI for mean (two-sided)","均值的 95% 双侧置信区间"),UI_COL_MUTED);
        row(81,UI_TR("Lower","下限"),f.low);row(94,UI_TR("Upper","上限"),f.high);
    }
}

static void drawRecurrence(UI_Display *disp,CalcState *st,bool moving) {
    using namespace calc_rec;
    Form &f=st->rec;
    if (f.dirty & Form::Layout) moving=false;
    if (!moving) {
        // Entry can reuse the opaque CAS sheet. Cover its exact footprint
        // so its top/side rails cannot survive an incremental transition.
        UI_WorkCard::frame(disp);
        disp->draw_text_raw(14,20,8,UI_COL_TEXT,-1,
            f.second ? "u(n+2)=A*u(n+1)+B*u(n)+C" : "u(n+1)=A*u(n)+C");
        disp->draw_text_raw(181,ui_language_zh ? 16 : 20,ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,f.second ? UI_TR("2nd order","二阶") : UI_TR("1st order","一阶"));
    }
    const char *const name[]={ "A","B","C",f.start() ? "u(1)" : "u(0)",f.start() ? "u(2)" : "u(1)" };
    const char *const note[]={ f.second ? UI_TR("int -127..127","±127 内整数") : UI_TR("nonzero integer","非零整数"),
        UI_TR("nonzero integer","非零整数"),UI_TR("constant (p/q)","常数 p/q"),UI_TR("first value","初值"),UI_TR("next value","下一项") };
    int y=f.second ? 32 : 37;
    for (int i=0;i<Count;++i) {
        if (!f.visible(i)) continue;
        if (!moving || (f.dirty & (1u<<i))) {
            const bool active=i==st->popup_sel, replace=active && !f.editing;
            if (!moving) {
                disp->draw_text_raw(15,y+2,8,UI_COL_TEXT,-1,name[i]);
                disp->draw_text_clipped(148,y+(ui_language_zh ? 0 : 2),94,ui_language_zh ? 12 : 8,UI_COL_TEXT,-1,note[i]);
            }
            disp->draw_rect(46,y,95,12,active ? UI_COL_INK : UI_COL_BORDER,
                            replace ? UI_COL_FOCUS_BG : UI_COL_WHITE);
            const size_t n=strlen(f.cells[i]);
            memcpy(st->scratch,f.cells[i],n+1);
            if (active && f.editing) { st->scratch[n]='_'; st->scratch[n+1]=0; }
            disp->draw_text_raw(51,y+2,8,UI_COL_INK,-1,st->scratch);
        }
        y+=f.second ? 13 : 20;
    }
    if (!moving || (f.dirty & Form::Footer)) {
        disp->draw_rect(10,97,236,ui_language_zh ? 13 : 11,-1,f.error ? UI_COL_INK : UI_COL_WHITE);
        disp->draw_text_centered(11,ui_language_zh ? 97 : 99,234,ui_language_zh ? 12 : 8,
            f.error ? UI_COL_WHITE : UI_COL_TEXT,-1,
            f.error ? f.error : UI_TR("Arrows: select    Type: replace","方向键选项，键入替换"));
    }
    f.dirty=0;
}

// Like the NUM row detail, show indexed values rather than a chopped
// expression. One full row fits in two columns without horizontal pan.
static void drawResultRows(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int x=6,y=16,w=244,h=93;
    const auto v=calc_result_rows::View::open(st->live_matrix,st->live_shape);
    const unsigned r=st->popup_sel;
    if (!moving) {
        UI_Chrome::sheet(disp,x,y,w,h);
        disp->draw_hline(x+8,x+w-9,y+74,UI_COL_BORDER);
        disp->draw_text_centered(x+6,y+(ui_language_zh ? 78 : 80),w-12,ui_language_zh ? 12 : 8,
                                 UI_COL_MUTED,-1,UI_TR("Read only. Ans unchanged","只读，Ans 不变"));
    }
    if (moving) disp->draw_rect(x+1,y+1,w-2,12,-1,UI_COL_WHITE);
    if (!v.payload || r>=v.rows) {
        UI_Chrome::sheetTitle(disp,x,y,w,UI_TR("Rows unavailable","没有可查看的行"));
        return;
    }
    snprintf(st->scratch,sizeof(st->scratch),UI_TR("Row %u  |  %u/%u  |  ~2 sig%s","第 %u 行  |  %u/%u  |  约 2 位%s"),
             r,r+1,v.rows,v.sci ? " SCI" : "");
    if (ui_language_zh) UI_Chrome::sheetTitle(disp,x,y,w,st->scratch);
    else disp->draw_text_raw(x+5,y+4,8,UI_COL_TEXT,-1,st->scratch);
    for (unsigned c=0;c<v.cols;++c) {
        char text[16];
        if (!v.cell(r,c,text)) return;
        const int col=x+6+116*(c&1), line=y+19+13*(c>>1);
        disp->draw_rect(col,line,116,12,-1,(c>>1)&1 ? UI_COL_ALT_ROW : UI_COL_WHITE);
        char name[5]={'C','o','l',char('0'+c),0};
        disp->draw_text_raw(col+3,line+2,8,UI_COL_MUTED,-1,name);
        disp->draw_text_clipped(col+34,line+1,80,12,UI_COL_INK,-1,text);
    }
}

// Keep the visible page at rest until focus actually leaves it. A
// repaint consumes the same window as the incremental paths; a key burst
// can skip intervening slots without replaying every viewport shift.
static void drawAnalysisRows(UI_Display *disp, CalcState *st, bool move) {
    constexpr int x=UI_WorkCard::left,y=UI_WorkCard::body+2,w=UI_WorkCard::w-12,h=13,visible=6;
    static_assert(y+h*visible<=UI_WorkCard::y+UI_WorkCard::h-1);
    static_assert(PLOT_CALC_COUNT >= visible && PLOT_CALC_COUNT < 15,"Plot Analysis rows");
    const int sel = st->popup_sel;
    const bool painted=st->analysis_paint!=0xff;
    const int old=painted ? st->analysis_paint&15 : -1;
    const int oldFirst=painted ? st->analysis_paint>>4 : 0;
    const int first=std::max(sel-visible+1,std::min(oldFirst,sel));
    if (move && sel==old) return;
    const bool same=move && first==oldFirst && painted;
    const bool split=same && (sel-old>1 || old-sel>1);
    bool drew=false;
    for (int row=0;row<visible;++row) {
        const int index=first+row;
        if (same && index!=old && index!=sel) continue;
        // Disjoint focus bands from a FIFO burst must not resubmit the
        // rows between them. Consecutive keyboard moves submit one band.
        if (split && drew) { disp->endFrame(); disp->beginFrame(); }
        drew=true;
        const int ry=y+row*h;
        const bool focused=index==sel;
        if (same && disp->togglePickerRow(x,ry,w,h-1,focused)) continue;
        UI_Chrome::browseFocus(disp,x,ry,w,h-1,focused);
        UI_Chrome::cap(disp,x+3,ry+1,char('1'+index),focused);
        static const char *const zh[]={"\x1f" "零点 (f = 0)","\x1f" "极小值","\x1f" "极大值","\x1f" "交点","\x1f" "斜率 dy/dx","\x1f" "跳转到 x","\x1f" "窗口设置","\x1f" "数表 (NUM)","\x1f" "有符号积分"};
        disp->draw_text_clipped(x+21,ry,w-25,12,UI_COL_INK,-1,(ui_language_zh ? zh : kPlotCalc)[index]);
    }
    if (!same) {
        // Row painters already clear their own paper. Only the old
        // scrollbar needs erasing; leave the footer and graph alone.
        if (move) disp->draw_rect(x+w+2,y,3,h*visible,-1,UI_COL_WHITE);
        disp->draw_scrollbar(x+w+2,y,h*visible,PLOT_CALC_COUNT,visible,first);
    }
    st->analysis_paint=uint8_t((first<<4)|sel);
}

static void drawCatalogQuery(UI_Display *disp,CalcState *st,bool clear=false) {
    using C=CalcDirectoryCard;
    static const char *const cats[]={"全部","微积分","代数","求解","矩阵","三角","数值","统计"};
    static_assert(sizeof(cats)/sizeof(*cats)==CAT_COUNT,"catalog category count");
    const bool zh=ui_language_zh;
    snprintf(st->scratch,sizeof(st->scratch),zh ? UI_UTF8_MARK "MATH [%s] %s_" : "MATH [%s] %s_",
             zh ? cats[st->cat_id] : calcCatalogCatName(st->cat_id),st->cat_query);
    char count[12];
    snprintf(count,sizeof(count),"%d",st->cat_match_count);
    if (clear) disp->fillBand(C::x+6,C::y+1,C::w-12,12,UI_COL_WHITE);
    // A full search string and its caret outrank the match counter.
    // At most 23 letters fit in this field; only long titles can compete.
    const bool full=st->cat_query_len>=20 &&
        disp->measure_text_px(st->scratch,12)+disp->measure_text_px(count,12)+6>C::w-12;
    C::title(disp,st->scratch,full ? "" : count);
}

// A 12px face, with positive space above and below Chinese strokes.
struct CalcPickerCard : UI_WorkCard {
    static constexpr int row=Rows5::pitch,body=Rows5::top,inner=left,span=w-10;
    static_assert(body+5*row<=y+h-1);
    static void header(UI_Display *d,const char *label,const char *end) {
        frame(d);
        title(d,label,end);
    }
    static void rightText(UI_Display *d,int at,const char *value,int ink,int width) {
        int len=d->measure_text_px(value,12);
        if (len>width) len=width;
        d->draw_text_clipped(inner+span-2-len,at,len,12,ink,-1,value);
    }
};

static __attribute__((noinline)) void drawModesPopup(UI_Display *d,const CalcState *st,bool moving) {
    using C=CalcPickerCard;
    const int group=modeGroup(st->popup_sel);
    if (modeGroup(st->old_focus)!=group) moving=false;
    if (!moving) C::header(d,UI_TR("Settings","设置"),modeGroupName(group));

    for (int i=kModeGroupStart[group]; i<kModeGroupStart[group+1]; ++i) {
        bool selected=i==st->popup_sel;
        if (moving && !selected && i!=st->old_focus) continue;
        const char *label="", *value="";
        char number[16];
        switch (i) {
            case MODE_ANGLE:
                label=UI_TR("Angle","角度");
                value=st->deg_mode ? UI_TR("Degrees","度") : UI_TR("Radians","弧度"); break;
            case MODE_FORMAT:
                label=UI_TR("Result format","结果格式");
                value=st->approx_mode ? UI_TR("Decimal","近似") : UI_TR("Exact","精确"); break;
            case MODE_NOTATION:
                label=UI_TR("Decimal notation","小数记数");
                value=config_get_calc_scientific() ? UI_TR("Scientific","科学记数") : UI_TR("Auto","自动"); break;
            case MODE_DIGITS:
                label=UI_TR("Significant digits","有效位");
                if (config_get_calc_digits()) {
                    snprintf(number,sizeof number,"%u",(unsigned)config_get_calc_digits()); value=number;
                } else value=UI_TR("CAS default (12)","CAS 默认 (12)");
                break;
            case MODE_PRETTY:
                label=UI_TR("2D results","二维结果");
                value=st->pretty_mode ? UI_TR("On","开") : UI_TR("Off","关"); break;
            case MODE_INPUT:
                label=UI_TR("Layout","输入排版");
                value=st->natural ? UI_TR("Natural","自然") : UI_TR("Linear","线性"); break;
            case MODE_AUTO_SOLVE:
                label=UI_TR("Auto solve","自动求解");
                value=!st->natural ? UI_TR("Natural only","仅自然输入") :
                    config_get_calc_auto_solve() ? UI_TR("On","开") : UI_TR("Off","关"); break;
            case MODE_ALPHA:
                label=UI_TR("Alpha mode","字母输入");
                value=st->quick_alpha ? UI_TR("Once","单次") : UI_TR("Lock","锁定"); break;
            case MODE_LANGUAGE:
                label=UI_TR("Language","界面语言");
                value=UI_TR("English","中文"); break;
            case MODE_CONTRAST:
                label=UI_TR("Contrast","对比度");
                snprintf(number,sizeof number,"%d",config_get_contrast()); value=number; break;
        }
        const int y=C::Rows5::at(i-kModeGroupStart[group]);
        const int ink=i==MODE_AUTO_SOLVE && !st->natural ? UI_COL_HELP : UI_COL_TEXT;
        UI_Chrome::rowFocus(d,C::inner,y,C::span,C::row-1,selected);
        d->draw_text_clipped(C::inner+(i==MODE_AUTO_SOLVE ? 15 : 6),y+2,115,12,ink,-1,label);
        C::rightText(d,y+2,value,ink,102);
    }
}

static __attribute__((noinline)) void drawEquationPopup(UI_Display *d,CalcState *st,bool moving) {
    using C=CalcPickerCard;
    const auto info=calc_eq::analyze(st->editor.buf);
    const unsigned count=equationChoices(info);
    const unsigned n=count+1+equationCanAdd(st,info);
    // One more item than the visible list can occur with four variables.
    constexpr unsigned vis=5;
    const unsigned first=st->popup_sel>=vis ? st->popup_sel-vis+1 : 0;
    const unsigned old=st->old_focus>=int(vis) ? st->old_focus-vis+1 : 0;
    if (first!=old) moving=false;
    if (!moving) {
        char keys[20];
        snprintf(keys,sizeof keys,n==1 ? "1 / OK" : "1-%u / OK",n);
        C::header(d,UI_TR("Equation","方程"),keys);
    }
    for (unsigned i=first; i<n && i<first+vis; ++i) {
        const bool sel=int(i)==st->popup_sel;
        if (moving && !sel && int(i)!=st->old_focus) continue;
        const char *label;
        char name[40];
        if (i<count) {
            if (info.rows==2)
                snprintf(name,sizeof name,UI_TR("Solve %s,%s","求解 %s,%s"),info.vars[0],info.vars[1]);
            else snprintf(name,sizeof name,UI_TR("Solve %s","求解 %s"),info.vars[i]);
            label=name;
        } else label=i==count ? UI_TR("Evaluate original","原式求值") : UI_TR("Add second equation","加第二个方程");
        const int y=C::Rows5::at(i-first);
        UI_Chrome::browseFocus(d,C::inner,y,C::span,C::row-1,sel);
        UI_Chrome::cap(d,C::inner+3,y+2,char('1'+i),sel);
        d->draw_text_clipped(C::inner+23,y+2,C::span-31,12,UI_COL_TEXT,-1,label);
    }
    if (!moving && n>vis) d->draw_scrollbar(C::x+C::w-5,C::body,C::row*vis,n,vis,first);
}

static __attribute__((noinline)) void drawCardTemplates(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    const bool cas=st->popup==POPUP_CAS;
    const CalcTemplateItem *items=cas ? kCasTemplates : kFuncTemplates;
    const bool zh=ui_language_zh;
    if (!moving) {
        C::frame(disp);
        C::title(disp,cas ? UI_TR("CAS Templates","CAS 模板") : UI_TR("Quick Templates","常用模板"),
                UI_TR("1-0: Insert","1-0 插入"));
        disp->draw_vline(127,C::Rows5::top,C::Rows5::end-2,UI_COL_RULE);
    }

    // A physical digit selects immediately, so the meaning is shown next
    // to each command, not hidden in a footer that needs directional focus.
    // Keep short command labels independent of the exact inserted template.
    static const char *const cn[2][10] = {
        {UI_UTF8_MARK "近似", UI_UTF8_MARK "四舍五入", UI_UTF8_MARK "向下取整", UI_UTF8_MARK "向上取整",
         UI_UTF8_MARK "最小公倍数", UI_UTF8_MARK "中位数", UI_UTF8_MARK "行列式", UI_UTF8_MARK "行最简形",
         UI_UTF8_MARK "矩阵秩", UI_UTF8_MARK "正无穷"},
        {UI_UTF8_MARK "求导", UI_UTF8_MARK "积分", UI_UTF8_MARK "解方程", UI_UTF8_MARK "因式分解",
         UI_UTF8_MARK "展开", UI_UTF8_MARK "化简", UI_UTF8_MARK "求极限", UI_UTF8_MARK "级数展开",
         UI_UTF8_MARK "代入", UI_UTF8_MARK "拆分式"}
    };
    static const char *const en[2][10] = {
        {"Decimal","Nearest","Down","Up","Common mult.","Middle","Determinant","R. echelon","Matrix","Pos inf"},
        {"Derivative","Integral","Equation","Factors","Distrib.","Reduce","Approach","Taylor","Replace","Split"}
    };
    constexpr int colW=116, labelX=16, labelGap=4, tail=3;
    static_assert(C::left+2*colW+4==C::right);
    static_assert(CAS_TEMPLATE_COUNT==10 && FUNC_TEMPLATE_COUNT==10);
    for (int i=0;i<10;++i) {
        const bool selected=i==st->popup_sel;
        if (moving && (!selected && i!=st->old_focus)) continue;
        const int tx=C::left+(i%2)*(colW+4), ty=C::Rows5::at(i/2);
        // Paper/rail-only movement keeps the unchanged digits and glyphs.
        if (moving && disp->togglePickerRow(tx,ty,colW,C::gridH,selected)) continue;
        C::gridFocus(disp,tx,ty,colW,selected);
        const char digit=i<9 ? char('1'+i) : '0';
        UI_Chrome::cap(disp,tx,ty+2,digit,selected);
        const char *name=items[i].label;
        const int nw=disp->measure_text_px(name,8);
        disp->draw_text_raw(tx+labelX,ty+4,8,UI_COL_TEXT,-1,name);
        // Anchor both languages to the same column edge using the actual
        // drawing face. The lower bound reserves the command/name gap.
        const char *hint=zh ? cn[cas][i] : en[cas][i];
        const int height=zh ? 12 : 8;
        const int first=tx+labelX+nw+labelGap, end=tx+colW-tail;
        const int hx=std::max(first,end-disp->measure_text_px(hint,height));
        disp->draw_text_clipped(hx,ty+(zh ? 2 : 4),end-hx,height,UI_COL_HELP,-1,hint);
    }
}

static __attribute__((noinline)) void drawCardMenu(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int mx=UI_WorkCard::x,my=UI_WorkCard::y,mw=UI_WorkCard::w;
    const int vis = MENU_ROWS;

    const int scroll=menuFirst(st->popup_sel);
    const bool scrolled=moving && scroll!=menuFirst(st->old_focus);
    const int oldFirst=menuFirst(st->old_focus);
    const bool reuse=moving && (!scrolled ||
        disp->movePickerBody(mx+4,mw-12,my+16,13*vis,13*(scroll-oldFirst)));
    if (scrolled && reuse) {
        disp->fillBand(mx+mw-6,my+16,3,13*vis,UI_COL_WHITE);
    } else if (scrolled) {
        disp->draw_rect(mx+4,my+16,mw-7,13*vis,-1,UI_COL_WHITE);
    } else if (!moving) {
        UI_WorkCard::frame(disp);

        UI_WorkCard::title(disp,UI_TR("Menu","菜单"),
            st->mode==MODE_CALC ? UI_TR("1-9  0:Lab","1-9  0:工具") : UI_TR("1-9 / OK","1-9 确定"));
    }

    static const char *const zh[]={"\x1f" "MATH 命令目录","\x1f" "变量 (VARS)","\x1f" "矩阵编辑 (SH+4)","\x1f" "列表编辑 (SH+7)","\x1f" "绘图函数 (SYMB)","\x1f" "二维公式","\x1f" "模式 (SH+HOME)","\x1f" "清空历史","\x1f" "重启 CAS"};
    const char *const *items = ui_language_zh ? zh : kMenuItems;
    for (int r = 0; r < vis; r++) {
        int i = scroll + r;
        if (i >= MENU_ITEM_COUNT) break;
        int ry = my + 16 + r * 13;
        bool sel = (i == st->popup_sel);
        if (reuse && i>=oldFirst && i<oldFirst+vis) {
            if (sel==(i==st->old_focus)) continue;
            if (disp->togglePickerRow(mx+4,ry,mw-12,13,sel)) continue;
        }
        UI_Chrome::browseFocus(disp, mx + 4, ry, mw - 12, 13, sel);
        const char *lbl = items[i];
        static_assert(MENU_ITEM_COUNT<=9,"single-digit menu shortcuts");
        UI_Chrome::cap(disp,mx+7,ry+1,char('1'+i),sel);
        disp->draw_text_clipped(mx+25,ry,mw-38,12,UI_COL_TEXT,-1,lbl);
        if (i>=7) disp->draw_text_raw(mx+mw-25,ry+2,8,UI_COL_MUTED,-1,"!");
    }
    if (!moving || scrolled) disp->draw_scrollbar(mx+mw-6,my+16,vis*13,MENU_ITEM_COUNT,vis,(uint32_t)scroll);
}

static void drawCatalogRow(UI_Display *disp,int entry,int ry,bool sel,bool zh) {
    using C=CalcDirectoryCard;
    const CalcCatalogEntry *e=calcCatalogGet(entry);
    if (e==nullptr) return;
    C::resultFocus(disp,ry,sel);
    // Keep the default split unless either string is wider. Give
    // the insertion skeleton priority, then take spare left-column
    // space for long hints. The footer holds the full focused help.
    constexpr int tx=C::x+8, split=C::x+120, end=C::x+C::w-10, gap=4;
    const auto widths=calcCatalogRowWidths(entry);
    const int tw=widths.tmpl, hw=zh ? widths.hintZh : widths.hintEn;
    const char *hint=zh ? calcCatalogZh(entry) : e->hint;
    const int f=zh ? 12 : 8;
    int hx=end-hw<split ? end-hw : split;
    if (hx<tx+tw+gap && (tw>110 || hw>end-split)) hx=tx+tw+gap;
    disp->draw_text_clipped(tx,C::textAt(ry,8),tw>110 ? tw : 110,8,UI_COL_INK,-1,e->tmpl);
    disp->draw_text_clipped(hx,C::textAt(ry,f),end-hx,f,UI_COL_MUTED,-1,hint);
}

static void drawCatalogEmpty(UI_Display *disp) {
    using C=CalcDirectoryCard;
    disp->draw_text_centered(C::x+6,C::resultTop+20,C::w-12,12,UI_COL_MUTED,-1,
                            UI_TR("No matching commands","没有匹配命令"));
}

static const char *catalogDetail(const CalcState *st,bool zh) {
    if (!st->cat_match_count)
        return UI_TR("Name or pinyin initials (part or all)","函数名或部分首字母（如 jf）");
    const int id=st->cat_matches[st->popup_sel];
    return zh ? calcCatalogDetailZh(id) : calcCatalogDetailEn(id);
}

static __attribute__((noinline)) void paintCatalogFilter(UI_Display *disp,CalcState *st) {
    using C=CalcDirectoryCard;
    const int n=st->cat_match_count;
    const unsigned damage=st->cat_damage;
    const bool zh=ui_language_zh;
    // One LCD submission per refilter: skip untouched raster work without
    // imposing multiple callback/transfer setups on the physical bus.
    disp->beginFrame();
    drawCatalogQuery(disp,st,true);
    if (damage&CAT_DAMAGE_ROWS) {
        const auto clear=[](UI_Display *d,int y,int h) {
            d->fillBand(C::left,y,C::right-C::left-4,h,UI_COL_WHITE);
        };
        if (!n) {
            clear(disp,C::resultTop,C::resultHeight);
            drawCatalogEmpty(disp);
        } else {
            for (int r=0;r<CATALOG_ROWS;++r) {
                if (!(damage&(1u<<r))) continue;
                const int y=C::Results::at(r);
                if (r<n) drawCatalogRow(disp,st->cat_matches[r],y,r==0,zh);
                else clear(disp,y,C::resultPitch);
            }
        }
    }
    if (damage&CAT_DAMAGE_RAIL) {
        constexpr int x=C::x+C::w-6, h=C::resultHeight;
        disp->fillBand(x,C::resultTop,3,h,UI_COL_WHITE);
        if (n>CATALOG_ROWS) disp->draw_scrollbar(x,C::resultTop,h,n,CATALOG_ROWS,0);
    }
    if (damage&CAT_DAMAGE_DETAIL) C::detail(disp,catalogDetail(st,zh),zh,true);
    disp->endFrame();
}

static __attribute__((noinline)) void drawCardCatalogList(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    constexpr int mx=C::x, mw=C::w, body=C::resultTop;
    const int vis = CATALOG_ROWS;
    const bool zh=ui_language_zh;
    // Neither the rule nor the detail band is part of the scrollable body.
    constexpr int rows_h=C::resultHeight;

    const bool scrolled=moving && st->cat_scroll!=st->old_scroll;
    const int oldFirst=st->old_scroll;
    const bool reuse=moving && (!scrolled ||
        disp->movePickerBody(mx+4,mw-12,body,rows_h,C::resultPitch*(st->cat_scroll-oldFirst)));
    if (scrolled && reuse) {
        disp->fillBand(mx+mw-6,body,3,rows_h,UI_COL_WHITE);
    } else if (scrolled) {
        disp->draw_rect(mx+4,body,mw-7,rows_h,-1,UI_COL_WHITE);
    } else if (!moving) {
        C::detailFrame(disp);
        drawCatalogQuery(disp,st);
    }

    if (st->cat_match_count <= 0) {
        drawCatalogEmpty(disp);
        C::detail(disp,catalogDetail(st,zh),zh);
    } else {
        for (int r = 0; r < vis; r++) {
            int idx = st->cat_scroll + r;
            if (idx >= st->cat_match_count) break;
            int ry = C::Results::at(r);
            bool sel = (idx == st->popup_sel);
            if (reuse && idx>=oldFirst && idx<oldFirst+vis) {
                if (sel==(idx==st->old_focus)) continue;
                if (disp->togglePickerRow(C::left,ry,C::right-C::left-4,C::resultPitch,sel)) continue;
            }
            drawCatalogRow(disp,st->cat_matches[idx],ry,sel,zh);
        }
        if ((!moving || scrolled) && st->cat_match_count > vis) {
            disp->draw_scrollbar(mx + mw - 6, body, rows_h,
                                 (uint32_t)st->cat_match_count, (uint32_t)vis, (uint32_t)st->cat_scroll);
        }
        // Footer damage stays out of the moving row band.
        if (moving && !scrolled) { disp->endFrame(); disp->beginFrame(); }
        C::detail(disp,catalogDetail(st,zh),zh,moving);
    }
}

static __attribute__((noinline)) void drawCardVariableList(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int mx=UI_WorkCard::x,my=UI_WorkCard::y,mw=UI_WorkCard::w;
    using Rows=UI_WorkCard::Rows5;
    constexpr int vis=Rows::count, rowH=Rows::pitch-1;

    // Worker/loading, overlays and scrolling replace the body, never
    // reuse a previous list. In a fixed view only the two focus bands change.
    moving = moving && st->vars_scroll==st->old_scroll &&
        !st->vars_pending && !st->purge_pending && !st->toast_until_ms &&
        st->vars_list.count>0;
    if (moving && st->old_focus==st->popup_sel) return;
    if (!moving) {
        UI_WorkCard::frame(disp);
        const char *heading = UI_TR("Variables (VARS)","变量 (VARS)");
        if (st->engine.varsReadFailed()) heading = UI_TR("VARS: session only","变量：仅本次运行");
        else if (!st->vars_pending && !st->purge_pending && st->vars_list.count > 0) {
            const bool more = st->vars_list.items[0].more;
            if (more) heading = UI_TR("VARS: first 24","变量：前 24 项");
            for (int i = 0; i < st->vars_list.count; ++i) {
                if (!st->vars_list.items[i].session_only) continue;
                heading = more ? UI_TR("VARS: *RAM only (24+)","*仅内存（24+）") : UI_TR("VARS: *RAM only","*仅内存");
                break;
            }
        }
        UI_WorkCard::title(disp,heading);
    }
    const int font=ui_language_zh ? 12 : 8;

    if (st->vars_pending || st->purge_pending) {
        disp->draw_text_centered(mx + 6, my + 39, mw - 12, 12, UI_COL_MUTED, -1, UI_TR("Loading...","正在读取变量…"));
    } else if (st->vars_list.count <= 0) {
        disp->draw_text_centered(mx + 6, my + 38, mw - 12, font, UI_COL_MUTED, -1, UI_TR("No user variables","没有自定义变量"));
        disp->draw_text_centered(mx + 6, my + 52, mw - 12, font, UI_COL_MUTED, -1, UI_TR("Use a:=5 or f(x):=x^2","例如 a:=5 或 f(x):=x^2"));
    } else {
        bool painted=false;
        const bool split=moving && abs(st->old_focus-st->popup_sel)>1;
        for (int r = 0; r < vis; r++) {
            int idx = st->vars_scroll + r;
            if (idx >= st->vars_list.count) break;
            const int ry=Rows::at(r), baseline=Rows::glyph(r,8);
            bool sel = (idx == st->popup_sel);
            if (moving && !sel && idx!=st->old_focus) continue;
            if (split && painted) { disp->endFrame(); disp->beginFrame(); }
            painted=true;
            if (moving && disp->togglePickerRow(mx+4,ry,mw-12,rowH,sel)) continue;
            UI_Chrome::rowFocus(disp, mx + 4, ry, mw - 12, rowH, sel);
            char plain_prev[sizeof(st->vars_list.items[idx].preview)];
            calcFormatPlainDisplay(st->vars_list.items[idx].preview, plain_prev, sizeof(plain_prev));
            const auto &item=st->vars_list.items[idx];
            // Same right edge for values, with a flexible minimum start so
            // a long real name keeps its full spelling and value budget.
            constexpr int nameX=UI_WorkCard::left+8,valueEnd=UI_WorkCard::right-4;
            if (item.session_only)
                disp->draw_char_ascii(nameX-6,baseline,'*',8,UI_COL_HELP,-1);
            const int nw=disp->measure_text_px(item.name,8);
            const int start=std::max(nameX+nw+12,valueEnd-disp->measure_text_px(plain_prev,8));
            disp->draw_text_raw(nameX,baseline,8,UI_COL_TEXT,-1,item.name);
            disp->draw_text_clipped(start,baseline,valueEnd-start,8,UI_COL_TEXT,-1,plain_prev);
        }
        if (!moving && st->vars_list.count > vis) {
            disp->draw_scrollbar(mx + mw - 6, Rows::top, Rows::end-Rows::top,
                                 (uint32_t)st->vars_list.count, (uint32_t)vis, (uint32_t)st->vars_scroll);
        }
    }
}

static __attribute__((noinline)) void drawCardPrettyResult(UI_Display *disp,CalcState *st) {
    const int mx = 6;
    const int my = 16;
    const int mw = 244;
    const int mh = 93;

    UI_Chrome::sheet(disp,mx,my,mw,mh);

    if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
        static const char *const kModeNames[3] = { "Both", "Result", "Input" };
        snprintf(st->scratch, sizeof(st->scratch), "2D [%s] #%d/%d",
                 kModeNames[st->pretty_view_mode % 3],
                 st->pretty_hist_idx + 1, st->hist_count);
        if (e.matrix==MatrixPreview::Ready && e.canFlip() && st->live_shape && st->pretty_view_mode!=2) {
            if (st->live_shape>CALC_PREVIEW_FLAT)
                snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d n=%u",
                         kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                         unsigned(st->live_shape-CALC_PREVIEW_FLAT));
            else snprintf(st->scratch,sizeof(st->scratch),"2D %s #%d/%d %ux%u",
                          kModeNames[st->pretty_view_mode],st->pretty_hist_idx+1,st->hist_count,
                          unsigned(st->live_shape>>4),unsigned(st->live_shape&15));
        }
        if (e.view==CalcHistoryText::View::Other && e.matrix_digits && st->pretty_view_mode!=2) {
            const size_t n=strlen(st->scratch);
            snprintf(st->scratch+n,sizeof(st->scratch)-n," ~%u sig",unsigned(e.matrix_digits));
        }
        disp->draw_text_clipped(mx + 5, my + 4, mw - 72, 8, UI_COL_TEXT, -1, st->scratch);
        disp->draw_text_raw(mx + mw - 66, my + 4, 8, UI_COL_MUTED, -1, "SH: Edges");
        st->pretty_last_res_h = PRETTY_H;
        if (st->pretty_view_mode == 0) {
            /* Both mode: input expr in top band (up to 28px), divider, result in bottom band */
            CalcPrettyBounds eb;
            bool small_in = false;
            int in_h = 26;
            if (calcPrettyMeasure(e.expr, false, &eb) && eb.ok && eb.height <= 26) {
                in_h = (eb.height < 16) ? 18 : (eb.height + 4);
            } else {
                small_in = true;
                if (calcPrettyMeasure(e.expr, true, &eb) && eb.ok) {
                    in_h = eb.height + 4;
                    if (in_h < 14) in_h = 14;
                    if (in_h > 28) in_h = 28;
                }
            }
            calcPrettyRenderEx(disp, e.expr, PRETTY_X, PRETTY_Y, PRETTY_W, in_h,
                               0, 0, PRETTY_ALIGN_LEFT, small_in, UI_COL_TEXT, NULL);
            disp->draw_hline(PRETTY_X+2, PRETTY_X+PRETTY_W-3, PRETTY_Y+in_h+1, UI_COL_PILL_BG);
            st->pretty_last_res_h = PRETTY_H-in_h-3;
        }
        drawPrettyBand(disp, st, e, false);
    }
}

static __attribute__((noinline)) void drawCardPlotAnalysis(UI_Display *disp,CalcState *st) {
    UI_WorkCard::frame(disp);
    int fk = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    if (fk < 0) fk = 0;
    snprintf(st->scratch, sizeof(st->scratch),
             st->plot_trace_slope ? UI_TR("Plot f%d / Tangent","曲线 f%d 切线") : UI_TR("Plot Analysis (f%d)","曲线分析 (f%d)"), fk + 1);
    UI_WorkCard::title(disp,st->scratch,UI_TR("1-9 / OK","1-9 确定"));

    drawAnalysisRows(disp, st, false);
}

static __attribute__((noinline)) void drawCardStatistics(UI_Display *disp,CalcState *st) {
    GridEditor &ed = st->grid;
    stats_view::draw(disp, ed.report, ed.stats, ed.point, ed.data.slot+1, ed.trace, ed.fitCache);
}

static __attribute__((noinline)) bool drawCardGridSlots(UI_Display *disp,CalcState *st,bool moving) {
    const GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    if (!moving) {
        UI_WorkCard::frame(disp);
        const bool loading=ed.pending && g.cmd==GRID_INDEX;
        UI_WorkCard::title(disp,g.matrix ? UI_TR("Matrix  M1-M9","矩阵  M1-M9") :
                          UI_TR("List  L1-L9","列表  L1-L9"),
                          loading ? "" : UI_TR("1-9 Edit   MATH Ops","1-9 编辑 MATH 运算"));
        if (loading) {
            disp->draw_text_centered(9, 56, 238, 12, UI_COL_MUTED, -1, UI_TR("Reading slots...","正在读取…"));
            return true;  // no empty placeholders while the catalog is unknown
        }
    }
    for (int i=0; i<9; ++i) {
        if (moving && i != st->old_focus && i != g.slot) continue;
        const int x=12 + i%3*78, y=33 + i/3*21;
        const bool sel = i == g.slot && !ed.confirm && !ed.pending && !ed.inputError;
        const int size = g.sizes[i];
        char info[10];
        if (size == 255 || !size) strcpy(info,ui_language_zh ? (size ? "其他" : "空") : (size ? "Other" : "Empty"));
        else if (g.matrix) snprintf(info, sizeof(info), "%dx%d", size/8, size%8);
        else snprintf(info, sizeof(info), "%d", size);
        snprintf(st->scratch, sizeof(st->scratch), UI_TR("%c%d  %s","%c%d  %s"), g.matrix ? 'M' : 'L', i+1, info);
        UI_Chrome::browseFocus(disp, x, y, 76, 19, sel);
        disp->draw_text_centered(x+1, y+3, 74, 12, UI_COL_INK, -1, st->scratch);
    }
    if (!moving)
        disp->draw_text_centered(9, 96, 238, 12, UI_COL_MUTED, -1,
                                 g.matrix ? UI_TR("F3: Op    F4: Insert    F5: Evaluate","F3 运算  F4 插入  F5 求值") :
                                            UI_TR("NUM: Stats   F3: Op   F4/F5: Ins/Eval","NUM 统计 F3 运算 F4 插入 F5 求值"));
    return false;
}

static __attribute__((noinline)) void drawCardMatrix(UI_Display *disp,CalcState *st,bool moving) {
    const GridEditor *m = &st->grid;
    using C=UI_WorkCard;
    constexpr int mx=C::x,my=C::y,mw=C::w;

    if (!moving) {
        C::frame(disp);
        const bool raw=ui_language_zh && !m->op;
        snprintf(st->scratch,sizeof(st->scratch),raw ? UI_UTF8_MARK "M%d%s  %dx%d [%s]" : "M%d%s  %dx%d [%s]",
                 m->data.slot+1,m->dirty ? "*" : "",m->data.rows,m->data.cols,raw ? "原值" : kMatOpNames[m->op % MAT_OP_COUNT]);
        disp->draw_text_raw(mx+6,my+(raw ? 1 : 4),raw ? 12 : 8,UI_COL_TEXT,-1,st->scratch);
        const char *keys=UI_TR("SH: F1/2 -  F5 Eval","SH: F1/2 删 F5 求值");
        const int face=ui_language_zh ? 12 : 8;
        disp->draw_text_raw(mx+mw-6-disp->measure_text_px(keys,face),
                            my+(ui_language_zh ? 1 : 4),face,UI_COL_MUTED,-1,keys);
    }
    int cell_w = (mw - 12) / m->data.cols;
    if (cell_w > 56) cell_w = 56;
    int cell_h = 12;
    int grid_w = cell_w * m->data.cols;
    int gx0 = mx + (mw - grid_w) / 2;
    int gy0 = C::body + 4;
    if (!moving) {
        // The matrix has one semantic boundary, not one box per entry.
        const int floor=gy0 + m->data.rows*(cell_h+1) - 2;
        const int xl=gx0-4, xr=gx0+grid_w+3;
        disp->draw_vline(xl,gy0,floor,UI_COL_SECONDARY);
        disp->draw_vline(xr,gy0,floor,UI_COL_SECONDARY);
        for (int y : {gy0,floor}) {
            disp->draw_hline(xl,xl+2,y,UI_COL_SECONDARY);
            disp->draw_hline(xr-2,xr,y,UI_COL_SECONDARY);
        }
    }

    for (int r = 0; r < m->data.rows; r++) {
        for (int c = 0; c < m->data.cols; c++) {
            int cx = gx0 + c * cell_w;
            int cy = gy0 + r * (cell_h + 1);
            bool sel = r==m->r && c==m->c && !m->confirm && !m->pending && !m->inputError;
            if (moving && !sel && 5*r+c != st->old_focus) continue;
            disp->draw_rect(cx, cy, cell_w - 1, cell_h,
                            sel ? UI_COL_INK : -1,
                            sel ? UI_COL_FOCUS_BG : UI_COL_WHITE);
            const char *val = m->data.cells[5*r+c][0] ? m->data.cells[5*r+c] : "0";
            const int avail=cell_w-5;
            const int text_w=disp->measure_text_px(val,8);
            const int left=text_w<avail ? avail-text_w : 0;
            disp->draw_text_clipped(cx+2+left,cy+2,avail-left,8,UI_COL_TEXT,-1,val);
        }
    }
    if (moving) {
        // Flush the two cells and the disjoint value strip separately.
        disp->endFrame();
        disp->beginFrame();
        disp->draw_rect(mx+6, C::footer+2, mw-12, 8, -1, UI_COL_WHITE);
    } else disp->draw_hline(mx + 4, mx + mw - 5, C::footer-1, UI_COL_BORDER);
    snprintf(st->scratch, sizeof(st->scratch), "R%d C%d = %s_", m->r + 1, m->c + 1,
             m->data.cells[5*m->r+m->c]);
    disp->draw_text_clipped(mx + 6, C::footer+2, mw - 12, 8, UI_COL_MUTED, -1, st->scratch);
}

static __attribute__((noinline)) void drawCardList(UI_Display *disp,CalcState *st,bool moving) {
    GridEditor *l = &st->grid;
    using C=UI_WorkCard;
    using Rows=C::RowsWithDetail;
    constexpr int mx=C::x,my=C::y,mw=C::w, vis=Rows::count;
    const int old_rows = l->painted_rows;
    const bool added = old_rows != l->data.rows;
    l->painted_rows = l->data.rows;
    if (!moving) {
        C::frame(disp);
    }
    if (!moving || added) {
        if (moving) disp->draw_rect(mx+1,my+1,mw-2,12,-1,UI_COL_WHITE);
        const bool raw=ui_language_zh && !l->op;
        snprintf(st->scratch,sizeof(st->scratch),raw ? UI_UTF8_MARK "L%d%s  (%d) [%s]" : "L%d%s  (%d) [%s]",
                 l->data.slot+1,l->dirty ? "*" : "",l->data.rows,raw ? "原值" : kListOpNames[l->op % LIST_OP_COUNT]);
        disp->draw_text_raw(mx+6,my+(raw ? 1 : 4),raw ? 12 : 8,UI_COL_TEXT,-1,st->scratch);
        const char *hint=UI_TR("SH+F5: Eval","SH+F5 求值");
        const int face=ui_language_zh ? 12 : 8;
        disp->draw_text_raw(mx+mw-6-disp->measure_text_px(hint,face),
                            my+(ui_language_zh ? 1 : 4),face,UI_COL_MUTED,-1,hint);
    }
    for (int r = 0; r < vis; r++) {
        int idx = l->scroll + r;
        if (idx >= l->data.rows) break;
        const int ry=Rows::at(r);
        bool sel = idx==l->r && !l->confirm && !l->pending && !l->inputError;
        if (moving && idx < old_rows && st->old_scroll == l->scroll && !sel && idx != st->old_focus) continue;
        UI_Chrome::rowFocus(disp, mx + 4, ry, mw - 14, Rows::pitch-1, sel);
        const char *val = l->data.cells[idx][0] ? l->data.cells[idx] : "_";
        snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx + 1, val);
        disp->draw_text_clipped(mx + 8, Rows::glyph(r,8), mw - 22, 8,
                                UI_COL_TEXT, -1, st->scratch);
    }
    if (l->data.rows > vis && (!moving || added || st->old_scroll != l->scroll)) {
        if (moving) disp->draw_rect(mx+mw-6, Rows::top, 3, Rows::end-Rows::top, -1, UI_COL_WHITE);
        disp->draw_scrollbar(mx + mw - 6, Rows::top, Rows::end-Rows::top,
                             (uint32_t)l->data.rows, (uint32_t)vis, (uint32_t)l->scroll);
    }
    if (!moving) {
        disp->draw_hline(mx + 4, mx + mw - 5, C::footer-1, UI_COL_BORDER);
        disp->draw_text_clipped(mx+6,C::footer+(ui_language_zh ? 0 : 2),mw-12,
                                ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,
                                UI_TR("<> Pg  SH+Up/Dn Ends  SH+F1 Insert","左右翻页  SH 上下到头  SH+F1 插入"));
    }
}

static __attribute__((noinline)) void drawCardChars(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int mx=UI_WorkCard::x,mw=UI_WorkCard::w;
    constexpr int cols=CHARS_COLS;
    const bool unit_page = (st->help_page != 0);
    const CalcCharItem *items = unit_page ? kUnitItems : kCharsItems;

    if (!moving) {
        UI_WorkCard::frame(disp);
        UI_WorkCard::title(disp,
            unit_page ? UI_TR("Giac Units","单位") : UI_TR("Special Characters","符号"),
            UI_TR("ENTER: Insert","ENTER 插入"));
    }

    using R=UI_WorkCard::Rows5;
    constexpr int cw=(mw-10)/cols, ch=15;
    constexpr int gx0=mx+(mw-cw*cols)/2;
    static_assert(R::at(CHARS_ROWS-1)+ch<=UI_WorkCard::y+UI_WorkCard::h-1);
    if (!moving) {
        for (int i=0;i<CHARS_ROWS;++i) {
            const int y=R::at(i);
            disp->draw_rect(gx0-1,y,cw*cols,ch,-1,UI_COL_CARD);
            for (int c=1;c<cols;++c)
                disp->draw_vline(gx0+c*cw-1,y+3,y+12,UI_COL_GROUP);
        }
    }
    // Repaint just old and new key cells. Keep the disjoint rows/cells
    // in separate LCD transactions instead of flushing their bounding box.
    bool painted=false;
    for (int i = 0; i < CHARS_COUNT; i++) {
        if (moving && i!=st->old_focus && i!=st->popup_sel) continue;
        if (moving && painted) {
            disp->endFrame();
            disp->beginFrame();
        }
        painted=true;
        int r = i / cols;
        int c = i % cols;
        int cx = gx0 + c * cw;
        int cy = R::at(r);
        bool sel = (i == st->popup_sel);
        UI_Chrome::browseFocus(disp, cx, cy, cw - 2, ch, sel,UI_COL_CARD);
        if (!unit_page && i==kPolarAngleCell) {
            using namespace ui_math_ink;
            const int width=symbolWidth(MATH_SYM_ANGLE);
            disp->draw_math_glyph(cx+(cw-2-width)/2,R::glyph(r,8),face(MATH_SYM_ANGLE,true),width,8,UI_COL_TEXT);
        } else disp->draw_text_centered(cx + 1, R::glyph(r,8), cw - 4, 8,
                                        UI_COL_TEXT, -1, items[i].label);
    }
}

// A value-only repaint preserves the actual field under the text; no
// second framebuffer, string cache or partially redrawn field borders.
static void paintFormValue(UI_Display *d,int x,int y,int w,int h,const char *value,bool selected) {
    d->draw_rect(x,y,w,h,selected ? UI_COL_INK : UI_COL_BORDER,UI_COL_WHITE);
    const int ty=y+(h-8)/2;
    const int width=w-10;
    const int length=d->measure_text_px(value,8);
    const bool scroll=length+(selected ? 6 : 0)>width;
    const char *visible=scroll ? value+(length+(selected ? 6 : 0)-width+5)/6 : value;
    d->draw_text_clipped(x+5,ty,width,8,UI_COL_INK,-1,visible);
    if (selected) {
        const int cursorX=x+5+6*int(strlen(visible));
        d->draw_vline(cursorX,y+2,y+h-3,UI_COL_INK);
    }
}

static __attribute__((noinline)) void drawCardPlotSetup(UI_Display *disp,CalcState *st,bool moving) {
    static const char *const kLabels[4] = { "Xmin", "Xmax", "Ymin", "Ymax" };
    constexpr int x=UI_WorkCard::x,w=UI_WorkCard::w;
    using Rows=UI_RowBands<UI_WorkCard::body,UI_WorkCard::footer-1,4,16>;
    const uint8_t damage=moving ? st->form_damage : 0;
    st->form_damage=0;
    if (!damage) {
        UI_WorkCard::frame(disp);
        UI_WorkCard::title(disp,UI_TR("Plot Window","绘图窗口"),UI_TR("Expr: pi, e","支持 pi、e"));
    }

    for (int i=0;i<4;++i) {
        if (damage && !(damage&(1u<<i))) continue;
        const int ry=Rows::at(i);
        if (!damage) disp->draw_text_raw(x+8,Rows::glyph(i,8),8,UI_COL_TEXT,-1,kLabels[i]);
        paintFormValue(disp,x+46,ry,w-54,15,st->form_buf[i],i==st->form_sel);
    }
    if (!damage)
        disp->draw_text_centered(x+6,UI_WorkCard::footer,w-12,12,UI_COL_HELP,-1,
                                 UI_TR("ENTER applies the new window","ENTER 应用绘图窗口"));
}

static __attribute__((noinline)) void drawCardNumericForm(UI_Display *disp,CalcState *st,bool moving) {
    const bool area=st->popup==POPUP_INTEGRAL;
    using C=UI_CompactCard;
    constexpr int x=C::x,y=C::y,w=C::w;
    const uint8_t damage=moving && !area ? st->form_damage : 0;
    st->form_damage=0;
    if (!damage) {
        C::frame(disp);
        if (area) snprintf(st->scratch,sizeof st->scratch,UI_TR("Signed integral of f%d(x)","f%d(x) 定积分"),
                           st->plot_root_slot1+1);
        C::title(disp,area ? st->scratch : UI_TR("Table Setup","数表设置"),
                             area ? (st->deg_mode ? "DEG" : "RAD") : "SH+NUM");
    }
    for (int i=0;i<2;++i) {
        if (damage && !(damage&(1u<<i))) continue;
        using Rows=UI_RowBands<y+14,C::footer-3,2,16>;
        const int ry=Rows::at(i);
        if (!damage) {
            const char *label=area ? (i ? UI_TR("To","结束") : UI_TR("From","起点"))
                                   : (i ? UI_TR("Xstep","步长") : UI_TR("Xstart","起点"));
            disp->draw_text_clipped(x+8,ry+1,40,12,UI_COL_TEXT,-1,label);
        }
        // 25 ASCII math characters plus the caret fit without a hidden prefix.
        static_assert(w-58-10 >= 26*6);
        paintFormValue(disp,x+50,ry,w-58,14,st->form_buf[i],i==st->form_sel);
    }
    if (damage) return;
    if (area) {
        const char *text=st->follow_root ? UI_TR("Integrating... ON:Cancel","积分中… ON 取消") :
            st->form_buf[2][0] ? st->form_buf[2] : UI_TR("Set bounds, ENTER for estimate","输入上下限，ENTER 估算");
        disp->draw_rect(x+5,C::footer-2,w-10,14,-1,UI_COL_CARD);
        disp->draw_text_centered(x+7,C::footer,w-14,12,UI_COL_HELP,-1,text);
    } else disp->draw_text_centered(x+6,C::footer,w-12,12,UI_COL_HELP,-1,
                                    UI_TR("UP/DN: Field    ENTER: Apply","上下键换项  ENTER 应用"));
}

static __attribute__((noinline)) void drawCardJumpX(UI_Display *disp,CalcState *st,bool moving) {
    using C=UI_CompactCard;
    constexpr int x=C::x,y=C::y,w=C::w;
    const uint8_t damage=moving ? st->form_damage : 0;
    st->form_damage=0;
    if (!damage) {
        C::frame(disp);
        C::title(disp,UI_TR("Jump Trace to x","追踪跳到 x"));
    }
    paintFormValue(disp,x+8,y+27,w-16,15,st->form_buf[0],true);
    if (!damage)
        disp->draw_text_centered(x+6,C::footer,w-12,12,UI_COL_HELP,-1,
                                 UI_TR("Supports pi, e, /  [ENTER] Go","支持 pi、e、/  ENTER 跳转"));
}

extern "C" __attribute__((noinline)) void DrawCalcKeymapCard(UI_Display *disp,unsigned page) {
    // Shared by Calc and the launcher, but the mappings refer to Calc.
    // Keys do not change with language; action glyphs stay on their own rail.
    struct Entry { const char *key, *en, *zh; };
    static const Entry entries[3][5][2]={
        {
            {{"APPS","Calc",UI_UTF8_MARK "计算"},{"HOME","Desktop",UI_UTF8_MARK "桌面"}},
            {{"SYMB","Functions",UI_UTF8_MARK "函数"},{"PLOT","Graph",UI_UTF8_MARK "图形"}},
            {{"NUM","Table",UI_UTF8_MARK "数表"},{"VIEWS","Next slot",UI_UTF8_MARK "下一参数"}},
            {{"SH+4","Matrix",UI_UTF8_MARK "矩阵"},{"SH+7","List",UI_UTF8_MARK "列表"}},
            {{"SH+F5","Lab",UI_UTF8_MARK "工具"},{"SH+F6","Complete",UI_UTF8_MARK "补全"}},
        },{
            {{"SH+VARS","Chars",UI_UTF8_MARK "符号"},{"SH+MATH","Templates",UI_UTF8_MARK "模板"}},
            {{"SH+UP/DN","Step slot",UI_UTF8_MARK "前后参数"},{"SH+F1","Wrap",UI_UTF8_MARK "选区"}},
            {{"SH+(","Copy",UI_UTF8_MARK "复制"},{"SH+)","Paste",UI_UTF8_MARK "粘贴"}},
            {{"ALPHA x2","Uppercase",UI_UTF8_MARK "大写"},{"SH+ALPHA","Lock",UI_UTF8_MARK "锁定"}},
            {{"SH+VIEWS","Draft A/B",UI_UTF8_MARK "草稿A/B"},{"SH+0","Keymap",UI_UTF8_MARK "按键帮助"}},
        },{
            {{"SH+PLOT","Window",UI_UTF8_MARK "窗口"},{"SH+NUM","Tbl setup",UI_UTF8_MARK "数表设置"}},
            {{"PLOT","Par/Polar",UI_UTF8_MARK "参/极坐标"},{"7/8","Box/Shade",UI_UTF8_MARK "取框/阴影"}},
            {{"Plot 1-4","Trace",UI_UTF8_MARK "追踪"},{"UP/DOWN","Curve",UI_UTF8_MARK "换曲线"}},
            {{"+/-  BS","Zoom/1:1",UI_UTF8_MARK "缩放/等比"},{"MATH","Analysis",UI_UTF8_MARK "分析"}},
            {{"M/L+MATH","Operate",UI_UTF8_MARK "矩阵列表"},{"SH++","Sum",UI_UTF8_MARK "求和"}},
        }
    };
    static const char *const captions[3][2]={
        {"Calc keys: Pages", UI_UTF8_MARK "计算按键：页面"},
        {"Calc keys: Editing", UI_UTF8_MARK "计算按键：编辑"},
        {"Calc keys: Plot & tools", UI_UTF8_MARK "计算按键：绘图工具"},
    };
    page%=3;
    CalcDirectoryCard::frame(disp);
    CalcDirectoryCard::title(disp,captions[page][ui_language_zh ? 1 : 0],
                             page==0 ? "1/3" : page==1 ? "2/3" : "3/3");
    constexpr int x=14, column=120, keyW=48, actionAt=56, actionW=54;
    constexpr int y=32, row=15;
    static_assert(x+column+actionAt+actionW<=CalcDirectoryCard::right);
    static_assert(y+4*row+12<UI_SOFTKEY_Y-1);
    disp->draw_vline(128,y,105,UI_COL_RULE);
    for (unsigned r=0;r<5;++r) {
        for (unsigned c=0;c<2;++c) {
            const Entry &e=entries[page][r][c];
            const int left=x+column*int(c), top=y+row*int(r);
            disp->draw_text_clipped(left,top+2,keyW,8,UI_COL_INK,-1,e.key);
            disp->draw_text_clipped(left+actionAt,top,actionW,12,UI_COL_HELP,-1,
                                    ui_language_zh ? e.zh : e.en);
        }
    }
}

static void drawCalcPopup(UI_Display *disp, CalcState *st, bool moving = false) {
    if (st->popup == POPUP_NONE) return;

    if (st->popup == POPUP_EQUATION) {
        drawEquationPopup(disp,st,moving);
    } else if (st->popup == POPUP_RECURRENCE) {
        drawRecurrence(disp,st,moving);
    } else if (st->popup == POPUP_DRAFT_EXIT) {
        UI_Modal::drawCard(disp,UI_TR("Leave Calc?","退出计算？"),
            UI_TR("Drafts A/B are temporary","草稿 A/B 仅存内存"),
            UI_TR("F5 Leave    F6 Keep","F5 退出  F6 保留"));
    } else if (st->popup==POPUP_PURGE) {
        UI_Modal::drawCard(disp,UI_TR("Delete variable?","删除变量？"),st->vars_list.items[st->popup_sel].name,
                           UI_TR("ENTER / F5: Delete    F6: Cancel","ENTER/F5 删除  F6 取消"));
    } else if (st->popup == POPUP_CONFIRM) {
        const bool clear=st->popup_sel==7;
        UI_Modal::drawCard(disp,clear ? UI_TR("Clear history?","清空历史？") : UI_TR("Reset CAS?","重启 CAS？"),
            clear ? UI_TR("All history entries will be lost.","全部计算历史将被清空")
                  : UI_TR("Variables and M1-L9 will be erased","变量及 M1-L9 将被清空"),
            UI_TR("ENTER: confirm","ENTER 确认"));
    } else if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        drawCardTemplates(disp,st,moving);
    } else if (st->popup == POPUP_MENU) {
        drawCardMenu(disp,st,moving);
    } else if (st->popup == POPUP_CATALOG) {
        drawCardCatalogList(disp,st,moving);
    } else if (st->popup == POPUP_VARS) {
        drawCardVariableList(disp,st,moving);
    } else if (st->popup == POPUP_RESULT_ROWS) {
        drawResultRows(disp,st,moving);
    } else if (st->popup == POPUP_PRETTY) {
        drawCardPrettyResult(disp,st);
    } else if (st->popup == POPUP_PLOT_CALC) {
        drawCardPlotAnalysis(disp,st);
    } else if (st->popup==POPUP_LIST && st->grid.stats && st->grid.test.active) {
        drawMeanTest(disp,st->grid);
    } else if (st->popup == POPUP_LIST && st->grid.stats) {
        drawCardStatistics(disp,st);
    } else if (gridPopup(st->popup) && !st->grid.editing) {
        if (drawCardGridSlots(disp,st,moving)) return;
    } else if (st->popup == POPUP_MATRIX) {
        drawCardMatrix(disp,st,moving);
    } else if (st->popup == POPUP_LIST) {
        drawCardList(disp,st,moving);
    } else if (st->popup == POPUP_CHARS) {
        drawCardChars(disp,st,moving);
    } else if (st->popup == POPUP_PLOT_SETUP) {
        drawCardPlotSetup(disp,st,moving);
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        drawCardNumericForm(disp,st,moving);
    } else if (st->popup == POPUP_JUMP_X) {
        drawCardJumpX(disp,st,moving);
    } else if (st->popup == POPUP_MODES) {
        drawModesPopup(disp,st,moving);
    } else if (st->popup == POPUP_HELP) {
        DrawCalcKeymapCard(disp,st->help_page);
    }
    if (gridPopup(st->popup) && (st->grid.confirm || st->grid.pending || st->grid.inputError)) {
        const GridEditor &ed = st->grid;
        char name[3];
        ed.data.name(name);
        if (ed.inputError) {
            copyStrSafe(st->scratch,sizeof(st->scratch),ed.inputError);
            st->grid.errorShown = true;
        } else if (ed.confirm == GRID_PROMPT_OMIT)
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("%s[%d] blank. Omit gaps?","%s[%d] 为空。跳过空白项？"), name, ed.r+1);
        else snprintf(st->scratch, sizeof(st->scratch), ed.confirm ?
                 (ed.editing ? UI_TR("Discard changes to %s?","不保存对 %s 的更改？") : UI_TR("Clear %s?","清空 %s？")) :
                 (ed.data.cmd == GRID_STATS ? UI_TR("Stats %s...  ON: Stop","正在统计 %s；ON 停止") :
                  ed.data.cmd == GRID_SAVE || ed.data.cmd == GRID_CLEAR ? UI_TR("Saving %s...","正在保存 %s") : UI_TR("Loading %s...","正在读取 %s")), name);
        if (ed.inputError || ed.confirm) {
            const char *heading=ed.inputError ? UI_TR("Check the value","检查数值") :
                ed.confirm==GRID_PROMPT_OMIT ? UI_TR("Blank entries","空白项") :
                ed.editing ? UI_TR("Unsaved changes","未保存的更改") : UI_TR("Clear slot","清空存储项");
            UI_Modal::drawCard(disp,heading,st->scratch,nullptr);
        } else {
            constexpr int x=14,y=42,w=228,h=38;
            UI_Chrome::sheet(disp,x,y,w,h);
            UI_Chrome::sheetTitle(disp,x,y,w,UI_TR("Working","处理中"));
            disp->draw_text_centered(x+6,y+19,w-12,12,UI_COL_INK,-1,st->scratch);
        }
        if (ed.confirm == GRID_PROMPT_OMIT) st->grid.omit_shown = true;
    }
}

// A partial exponent or two identical rounded endpoints is misleading.
// Prefer the range. Show its width when the endpoints cannot be separated;
// the trace readout and Window editor still expose absolute coordinates.
static void plotBounds(char (&out)[44],char axis,double lo,double hi,bool local=false) {
    char a[16],b[16];
    formatCompactNum(lo,a,sizeof(a));
    formatCompactNum(hi,b,sizeof(b));
    if (!strcmp(a,b) && hi>lo && local) {
        const double half=(hi-lo)*.5;
        const int n=snprintf(out,sizeof(out),"y~%.15g +/-%.3g",lo+half,half);
        if (n>0 && n<=41) return;
    }
    if (strcmp(a,b) && (axis=='y' || strlen(a)+strlen(b)<=15))
        snprintf(out,sizeof(out),"%c:[%s,%s]",axis,a,b);
    else {
        char span[32];
        calc_decimal::format(span,hi-lo,5);
        snprintf(out,sizeof(out),"%c span:%s",axis,span);
    }
}

// Even the widest x-axis label (120 px) leaves all four tags visible.
// The graph stays visible beside a modal. Remove the two caption strips
// in both draw paths: no chopped-off formula, no second curve evaluation.
static void clearPlotCaptions(UI_Display *d) {
    d->fillBand(0,PLOT_Y0+1,256,10,UI_COL_WHITE);
    d->fillBand(0,PLOT_Y1-10,256,10,UI_COL_WHITE);
}

static void drawTraceLegend(UI_Display *disp, const CalcState *st, bool changed_only) {
    static_assert(PLOT_X1 - 120 - 4 - 3 >= 2 + CALC_PLOT_SLOTS*23, "curve legend");
    int lx = 2;
    for (int s = 0; s < CALC_PLOT_SLOTS; ++s) {
        if (!plotSlotEnabled(st, s)) continue;
        if (!changed_only) drawCurveSwatch(disp, lx + 1, PLOT_Y1 - 8, s, true);
        if (!changed_only || s == st->marker_slot || s == st->plot_trace_fn) {
            // Repaint exactly the same glyph mask in the new shade.
            const char tag[3] = {'f', char('1' + s), 0};
            disp->draw_text_raw(lx + 9, PLOT_Y1 - 9, 8,
                                s == st->plot_trace_fn ? UI_COL_INK : UI_COL_MUTED, -1, tag);
        }
        lx += 23;
    }
}

// Exactly the 37 opaque pixels of the hollow 7px marker. No heap or
// second canvas, and the off-scale 3x2 indicator is a subset of this mask.
static void markerPixels(UI_Display *disp, CalcState *st, bool save) {
    int n = 0;
    for (int j=-3; j<=3; ++j) {
        const int half = abs(j)<=1 ? 3 : 4-abs(j);
        for (int i=-half; i<=half; ++i) {
            const int x = st->marker_x+i, y = st->marker_y+j;
            if (save) st->marker_bg[n] = disp->pixelAt(x, y);
            else disp->draw_point(x, y, st->marker_bg[n]);
            ++n;
        }
    }
}

static void drawTraceMarker(UI_Display *disp, CalcState *st, double y, bool restore) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    if (restore && st->marker_x >= 0) markerPixels(disp, st, false);
    if (restore && st->marker_slot != st->plot_trace_fn && activePlotCount(st) > 1) {
        // The old marker can cover the old tag and the new marker can
        // overlap the new one. Restore first, then update tags, then cache.
        // Separate small LCD regions instead of spanning the whole graph.
        disp->endFrame();
        disp->beginFrame();
        drawTraceLegend(disp, st, true);
        disp->endFrame();
        disp->beginFrame();
    }
    st->marker_slot = st->plot_trace_fn;
    st->marker_x = -1;
    int py;
    if (st->plot_trace_mode && plotSlotEnabled(st, st->plot_trace_fn) &&
        (st->plot_motion || plotSamplesMatchView(st, st->plot_trace_fn)) &&
        plotMapY(y, st->plot_y_min, st->plot_y_max, &py)) {
        const int cx = st->trace_px;
        const bool visible = py >= PLOT_Y0 && py <= PLOT_Y1;
        if (!visible) py = py < PLOT_Y0 ? PLOT_Y0 + 1 : PLOT_Y1 - 2;
        st->marker_x = cx;
        st->marker_y = py;
        markerPixels(disp, st, true);
        if (visible) {
            disp->draw_rect(cx-2,py-2,5,5,UI_COL_INK,UI_COL_WHITE);
            for (int sign=-1;sign<=1;sign+=2) {
                disp->draw_hline(cx-1,cx+1,py+sign*2,UI_COL_WHITE);
                disp->draw_hline(cx-1,cx+1,py+sign*3,UI_COL_INK);
                disp->draw_vline(cx+sign*2,py-1,py+1,UI_COL_WHITE);
                disp->draw_vline(cx+sign*3,py-1,py+1,UI_COL_INK);
            }
            disp->draw_point(cx, py, UI_COL_BLACK);
        } else {
            disp->draw_rect(cx - 1, py, 3, 2, -1, UI_COL_INK);
        }
    }
    disp->resetClip();
}

// Fast projection is only legal for a real one-sample-per-column view.
// Avoid assuming that property on windows near the double precision limit.
static inline bool plotHasUnitColumns(int n, double lo, double hi) {
    const double span = hi - lo;
    return n == PLOT_W && span > 0.0 && isfinite(span) &&
           span > 1e-10 * fmax(fabs(lo), fabs(hi));
}

static inline void drawColumnPair(UI_Display::RasterBatch &ink, int px,
                                  int prev, int cur, uint8_t col) {
    if (abs(cur - prev) <= 1) {
        ink.shortPair(px, prev, cur, prev == PLOT_Y1 || cur == PLOT_Y1, col);
    } else {
        ink.edge(px - 1, prev, px, cur, col);
        const int ox = px == PLOT_X1 ? -1 : 1;
        ink.edge(px - 1 + ox, prev, px + ox, cur, col);
    }
}

// A dotted, not interpolated, temporary layer. An unseen hole cannot
// acquire a new line segment. Explicit RPN is read-only: no heap, CAS
// evaluation, approximate analysis, or writes to the authoritative samples.
// px multiples of 3 stay on the same grid, including columns 0 and 255.
template <typename Eval, typename Ink>
static CALC_DRAW_FAST void previewCurve(Ink &ink, const Eval &eval,
                                       double lo, double hi, double bottom, double top,
                                       uint8_t color) {
    static_assert(PLOT_W == 256 && PLOT_X0 == 0, "preview grid");
    const double dx = (hi-lo)/(PLOT_W-1);
    const double scale = (PLOT_H-1)/(top-bottom);
    if (!(scale > 0 && dx > 0 && isfinite(scale) && isfinite(dx))) return;
    for (int x=0; x<PLOT_W; x+=3) {
        double y;
        if (!eval(lo+dx*(double)x, &y) || !isfinite(y) ||
            !(fabs(y)<1e30 && bottom<=y && y<=top)) continue;
        const double row = (top-y)*scale + 0.5;
        if (!(row>=0 && row<PLOT_H)) continue;
        const int py = PLOT_Y0+(int)row;
        const int nx = x==PLOT_X1 ? x-1 : x+1;
        const int ny = py==PLOT_Y1 ? py-1 : py+1;
        ink.point(x,py,color);
        ink.point(nx,py,color);
        ink.point(x,ny,color);
        ink.point(nx,ny,color);
    }
}


static CALC_DRAW_FAST void
drawPlotCanvas(UI_Display *disp, CalcState *st, bool accelerate=true) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;
    bool local_axis = false;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_scale = (double)(PLOT_W - 1) / x_span;
        double y_scale = (double)(PLOT_H - 1) / y_span;
        double x_step = niceGridStep(x_span, 6);
        double y_step = st->plot_y_fitted ? niceGridStep(y_span, 5) : x_step;
        double tick_step_x = (!st->plot_y_fitted) ? (0.5 * x_step) : x_step;
        double tick_step_y = (!st->plot_y_fitted) ? (0.5 * y_step) : y_step;

        // draw_box already invalidates the complete canvas. Hold a single
        // fixed-clip batch across the grid, axes and all four curve passes.
        UI_Display::RasterBatch ink(*disp);
        /* Subtle dotted gridlines (square cells in 1:1 mode) */
        double gx0 = ceil(x_min / x_step) * x_step;
        for (int n = 0; n < 24; n++) {
            double gx = gx0 + (double)n * x_step;
            if (gx > x_max + 1e-9 * x_step) break;
            int px = fastPlotRound((gx - x_min) * x_scale);
            if (px >= PLOT_X0 && px <= PLOT_X1) {
                for (int py = PLOT_Y0 + 1; py <= PLOT_Y1 - 1; py += 3) {
                    ink.point(px, py, UI_COL_RULE);
                }
            }
        }

        double gy0 = ceil(y_min / y_step) * y_step;
        for (int n = 0; n < 24; n++) {
            double gy = gy0 + (double)n * y_step;
            if (gy > y_max + 1e-9 * y_step) break;
            int py = PLOT_Y0 + fastPlotRound((y_max - gy) * y_scale);
            if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                for (int px = PLOT_X0 + 1; px <= PLOT_X1 - 1; px += 3) {
                    ink.point(px, py, UI_COL_RULE);
                }
            }
        }

        /* Solid muted axes at x=0 and y=0 with crisp unit ticks */
        int ax_x = -1;
        if (x_min <= 0.0 && x_max >= 0.0) {
            ax_x = fastPlotRound((0.0 - x_min) * x_scale);
            if (ax_x >= PLOT_X0 && ax_x <= PLOT_X1) {
                disp->draw_vline(ax_x, PLOT_Y0, PLOT_Y1, UI_COL_BORDER);
                double ty0 = ceil(y_min / tick_step_y) * tick_step_y;
                for (int n = 0; n < 32; n++) {
                    double gy = ty0 + (double)n * tick_step_y;
                    if (gy > y_max + 1e-9 * tick_step_y) break;
                    int py = PLOT_Y0 + fastPlotRound((y_max - gy) * y_scale);
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_BORDER);
                    }
                }
            }
        }

        int ax_y = -1;
        if (y_min <= 0.0 && y_max >= 0.0) {
            ax_y = PLOT_Y0 + fastPlotRound((y_max - 0.0) * y_scale);
            if (ax_y >= PLOT_Y0 && ax_y <= PLOT_Y1) {
                disp->draw_hline(PLOT_X0, PLOT_X1, ax_y, UI_COL_BORDER);
                double tx0 = ceil(x_min / tick_step_x) * tick_step_x;
                for (int n = 0; n < 32; n++) {
                    double gx = tx0 + (double)n * tick_step_x;
                    if (gx > x_max + 1e-9 * tick_step_x) break;
                    int px = fastPlotRound((gx - x_min) * x_scale);
                    if (px >= PLOT_X0 && px <= PLOT_X1) {
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_BORDER);
                    }
                }
            }
        }

        using Projection = calc_projection::Projector<PLOT_H>;
        const Projection project(y_max,y_scale);
        /* Function curves: solid 2px grayscale shades f4 (lightest) down to f1 (black) */
        for (int pass = CALC_PLOT_SLOTS - 1; pass >= 0; pass--) {
            if (st->plot_motion) {
                if (plotSlotEnabled(st,pass)) {
                    auto eval = [&](double x,double *y) {
                        return st->engine.evalPlotPointFast(x,st->deg_mode,y,pass);
                    };
                    previewCurve(ink,eval,x_min,x_max,y_min,y_max,kPlotCurveCol[pass]);
                }
                continue;
            }
            if (!plotSamplesMatchView(st, pass)) {
                continue;
            }
            const CalcPlotData &pdata = st->plot_data[pass];
            uint8_t col = kPlotCurveCol[pass];
            bool thick = true;

            if (pdata.is_implicit) {
                if (pdata.implicit_bits == NULL) continue;
                const int stride = CALC_PLOT_IMPL_W / 8;
                for (int py = 0; py < CALC_PLOT_IMPL_H; py++) {
                    const uint8_t *row = pdata.implicit_bits + py * stride;
                    for (int w = 0; w < (CALC_PLOT_IMPL_W / 32); w++) {
                        uint32_t mask;
                        memcpy(&mask, row + w * sizeof(mask), sizeof(mask));
                        if (mask == 0U) continue;
                        int base_x = w * 32;
                        while (mask != 0U) {
                            int b = __builtin_ctz(mask);
                            mask &= (mask - 1U);
                            int px = base_x + b;
                            int scr_x = PLOT_X0 + px;
                            int scr_y = PLOT_Y0 + py;
                            ink.point(scr_x, scr_y, col);
                            if (thick) {
                                if (calcPlotImplTestBit(pdata.implicit_bits, px + 1, py) ||
                                    calcPlotImplTestBit(pdata.implicit_bits, px - 1, py)) {
                                    int ny = (py + 1 < CALC_PLOT_IMPL_H) ? (scr_y + 1) : (scr_y - 1);
                                    ink.point(scr_x, ny, col);
                                } else {
                                    int nx = (px + 1 < PLOT_W) ? (scr_x + 1) : (scr_x - 1);
                                    ink.point(nx, scr_y, col);
                                }
                            }
                        }
                    }
                }
                continue;
            }

            if (pdata.count <= 0) {
                continue;
            }
            int cnt = pdata.count;
            if (cnt > PLOT_W) cnt = PLOT_W;
            bool rpn_ok = plotRpnReady(st, pass);
            double dx_col = (cnt > 1) ? ((pdata.x_max - pdata.x_min) / (double)(cnt - 1)) : 0.0;

            const bool unit = isfinite(y_scale) && plotHasUnitColumns(cnt, x_min, x_max);
            local_axis |= pdata.local_y;
            Projection current = project;
            if (pdata.local_y) current.localize(pdata.samples.local.origin, y_max, y_scale);
            const bool fast = accelerate && unit && current.factor;
            bool has_prev = false;
            int prev_side = 2, prev_py = 0;
            for (int px = 0; px < cnt; px++) {
                // Both samples must be unambiguously on the same side or
                // in view. Never cross a hole, clip or final column here.
                if (fast && prev_side!=2 && px<PLOT_W-1) {
                    const uint32_t a = calc_projection::bits(pdata.samples.y[px-1]);
                    const uint32_t b = calc_projection::bits(pdata.samples.y[px]);
                    if (a==b) {
                        if (!prev_side) drawColumnPair(ink,px,prev_py,prev_py,col);
                        continue;
                    }
                    const int row = current.row(b);
                    if (!prev_side && (unsigned)row < PLOT_H) {
                        const int cur_py = PLOT_Y0+row;
                        // Endpoints add at most one pixel of uncertainty.
                        // Strict inequality keeps the 30%-jump policy.
                        if ((abs(cur_py-prev_py)+1)*10 < 3*(PLOT_H-1) &&
                            calc_projection::reversible(a,b)) {
                            drawColumnPair(ink,px,prev_py,cur_py,col);
                            prev_py=cur_py;
                            continue;
                        }
                    } else if ((prev_side==1 && row==Projection::above) ||
                               (prev_side==-1 && row==Projection::below)) continue;
                }
                const double prev_y = has_prev ? pdata.sampleY(px-1) : 0.;
                double cur_y = pdata.sampleY(px);
                bool cur_ok = isfinite(cur_y);
                int side = 2, py = 0;
                bool done = false;
                // On a dense graph most adjacent columns are both in view.
                // Only project the new ordinate; keep Liang-Barsky for the
                // final rounded x, clipped spans, jumps and domain boundaries.
                if (unit && cur_ok && px < PLOT_W - 1) {
                    side = cur_y < y_min ? -1 : cur_y > y_max ? 1 : 0;
                    if (!side) {
                        py = PLOT_Y0 + int((y_max - cur_y) * y_scale + 0.5);
                        if (!prev_side) {
                            const double dy = cur_y - prev_y;
                            // Match the original t=1 reconstruction even for
                            // cancellation between widely separated exponents.
                            if (fabs(dy) <= 0.30 * y_span && prev_y + dy == cur_y) {
                                drawColumnPair(ink, px, prev_py, py, col);
                                done = true;
                            }
                        }
                    } else if (side == prev_side) done = true;
                }
                if (cur_ok && !done) {
                    const double cur_x = pdata.x_min + dx_col * (double)px;
                    if (has_prev) {
                        const double prev_x = pdata.x_min + dx_col * (double)(px - 1);
                        if (!((prev_y < y_min && cur_y < y_min) ||
                              (prev_y > y_max && cur_y > y_max))) {
                            double ady = fabs(cur_y - prev_y);
                            if (ady <= 0.30 * y_span) {
                                drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                       x_min, x_max, y_min, y_max,
                                                       x_scale, y_scale, col, thick);
                            } else if (rpn_ok) {
                                double x_mid = 0.5 * (prev_x + cur_x);
                                double y_mid = 0.0;
                                double lo = (prev_y < cur_y) ? prev_y : cur_y;
                                double hi = (prev_y > cur_y) ? prev_y : cur_y;
                                bool mid_ok = st->engine.evalPlotPointFast(x_mid, st->deg_mode, &y_mid, pass) &&
                                              fabs(y_mid) < 1e30;
                                if (mid_ok && y_mid > lo && y_mid < hi) {
                                    /* Smooth monotonic steep curve (e.g. ln(x), exp(x), 1/x^2): connect via midpoint */
                                    drawClippedMathSegment(disp, prev_x, prev_y, x_mid, y_mid,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                    drawClippedMathSegment(disp, x_mid, y_mid, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                } else {
                                    /* Pole or jump discontinuity: never bridge across pole; extend visible branches */
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   prev_x, prev_y, cur_x, cur_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   cur_x, cur_y, prev_x, prev_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                }
                            } else {
                                bool opp_sides = ((prev_y > y_max && cur_y < y_min) ||
                                                  (prev_y < y_min && cur_y > y_max));
                                if (!opp_sides && ady < 3.0 * y_span) {
                                    drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            }
                        }
                    } else {
                        drawClippedMathSegment(disp, cur_x, cur_y, cur_x, cur_y,
                                               x_min, x_max, y_min, y_max,
                                               x_scale, y_scale, col, thick);
                    }
                }

                has_prev = cur_ok;
                prev_side = side;
                prev_py = py;
            }

            /* Domain boundary / domain-asymptote refined endpoints */
            int ecnt = pdata.edge_count;
            if (ecnt > CALC_PLOT_MAX_EDGES) ecnt = CALC_PLOT_MAX_EDGES;
            for (int e = 0; e < ecnt; e++) {
                drawClippedMathSegment(disp,
                                       pdata.samples.edges[e].x0, pdata.samples.edges[e].y0,
                                       pdata.samples.edges[e].x1, pdata.samples.edges[e].y1,
                                       x_min, x_max, y_min, y_max,
                                       x_scale, y_scale, col, thick);
            }
        }

    }

    /* The region workspace has its own live axis readout and needs all columns. */
    if (st->popup==POPUP_NONE) {
        char ylbl[44],xlbl[44];
        plotBounds(ylbl,'y',y_min,y_max,local_axis);
        const int yw=disp->measure_text_px(ylbl,8);
        disp->draw_rect(1, PLOT_Y0 + 1, yw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_raw(3, PLOT_Y0 + 2, 8, UI_COL_MUTED, -1, ylbl);

        plotBounds(xlbl,'x',x_min,x_max);
        const int xw=disp->measure_text_px(xlbl,8);
        int bx = PLOT_X1 - xw - 4;
        disp->draw_rect(bx, PLOT_Y1 - 10, xw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_raw(bx + 2, PLOT_Y1 - 9, 8, UI_COL_MUTED, -1, xlbl);

        /* Bottom-left grayscale swatch legend for active curves */
        int max_lx = bx - 3;
        int active_n = activePlotCount(st);
        if (active_n > 0 && max_lx > 20) {
            if (active_n == 1) {
                int s = firstActivePlotSlot(st);
                snprintf(st->scratch, sizeof(st->scratch), "f%d=%s", s + 1, st->plot_expr[s]);
                int fw = disp->measure_text_px(st->scratch, 8);
                if (fw > max_lx - 12) fw = max_lx - 12;
                if (fw > 8) {
                    disp->draw_rect(1, PLOT_Y1 - 10, fw + 12, 10, -1, UI_COL_WHITE);
                    drawCurveSwatch(disp, 3, PLOT_Y1 - 8, s, true);
                    disp->draw_text_clipped(11, PLOT_Y1 - 9, fw, 8, UI_COL_MUTED, -1, st->scratch);
                }
            } else {
                disp->draw_rect(1, PLOT_Y1 - 10, active_n * 23 + 1, 10, -1, UI_COL_WHITE);
                drawTraceLegend(disp, st, false);
            }
        }
    }

    if (st->popup!=POPUP_NONE && st->popup!=POPUP_REGION) clearPlotCaptions(disp);

    // A draft can move outside the previously sampled domain; never show
    // a stale error or infer validity from that sparse layer.
    if (st->plot_motion) {
        disp->draw_round_rect(201,PLOT_Y0+1,52,ui_language_zh ? 12 : 11,-1,UI_COL_INK);
        disp->draw_text_centered(202,PLOT_Y0+(ui_language_zh ? 1 : 2),50,ui_language_zh ? 12 : 8,UI_COL_WHITE,-1,UI_TR("PREVIEW","预览"));
    } else {
        bool any_valid = false;
        bool any_pending = false;
        const char *first_err = NULL;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (!plotSlotEnabled(st, s)) continue;
            if (plotSlotPending(st, s)) any_pending = true;
            else if (st->plot_data[s].valid) any_valid = true;
            else if (first_err == NULL && st->plot_data[s].err_msg[0] != '\0') {
                first_err = st->plot_data[s].err_msg;
            }
        }
        if (!any_valid && !any_pending && first_err != NULL && st->popup == POPUP_NONE) {
            disp->draw_round_rect(22, 34, 212, 42, UI_COL_INK, UI_COL_WHITE);
            disp->draw_text_centered(26, 41, 204, 12, UI_COL_INK, -1, first_err);
            disp->draw_text_centered(26, 57, 204, 12, UI_COL_MUTED, -1, UI_TR("Press [SYMB] / [F5] to edit","SYMB / F5 编辑"));
        }
    }

    /* Transient toast on Plot (e.g. Root / Min / Max / Intersect / Slope result) */
    if (!st->plot_pending && st->popup == POPUP_NONE &&
        st->toast_until_ms != 0U && (int32_t)(ll_get_time_ms() - st->toast_until_ms) < 0) {
        const bool mixed=st->toast_msg[0]==UI_UTF8_MARK[0];
        const int font=mixed ? 12 : 8;
        int tw = disp->measure_text_px(st->toast_msg,font)+14;
        if (tw < 92) tw = 92;
        if (tw > 236) tw = 236;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, 18, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx+4,mixed ? 19 : 21,tw-8,font,UI_COL_WHITE,-1,st->toast_msg);
    }

    /* Busy badge during Giac fallback sampling */
    if (st->popup==POPUP_NONE && (st->plot_pending || st->engine.isBusy())) {
        static const char *const kPlotBusy[3] = {
            "Plotting.   [ON] Cancel",
            "Plotting..  [ON] Cancel",
            "Plotting... [ON] Cancel"
        };
        // Top caption may span most of the graph width. The busy badge
        // owns a separate strip below it, leaving the y scale readable.
        const int y=PLOT_Y0+12;
        disp->draw_round_rect(34,y,186,16,UI_COL_INK,UI_COL_WHITE);
        disp->draw_text_centered(38,y+2,178,12,UI_COL_INK,-1,
            ui_language_zh ? UI_TR("","绘图中… ON 取消") : kPlotBusy[st->busy_anim % 3U]);
    }

    disp->resetClip();
}

// A temporary, reversible pixel layer. Re-use the same samples the
// graph shows, never a separate evaluator. Bounds sent to analysis remain
// full precision and always go through the existing editable form.
static double regionY(const CalcState *st,int y) {
    if(y<=0)return st->plot_y_max;
    if(y>=PLOT_H-1)return st->plot_y_min;
    return st->plot_y_max-(double(y)/(PLOT_H-1))*(st->plot_y_max-st->plot_y_min);
}

static int8_t regionLevel(const CalcState *st,double value) {
    if(!isfinite(value))return int8_t(plotregion::Missing);
    if(value>st->plot_y_max)return int8_t(plotregion::Above);
    if(value<st->plot_y_min)return int8_t(plotregion::Below);
    int row=0;
    if(!plotMapY(value,st->plot_y_min,st->plot_y_max,&row))return int8_t(plotregion::Missing);
    return int8_t(row-PLOT_Y0);
}

static void openRegion(CalcState *st,bool shade) {
    static_assert(sizeof(plotregion::Tool)<=sizeof(study::PathPanel),"Re-use modal memory");
    static_assert(PLOT_W==plotregion::W && PLOT_H==plotregion::H && PLOT_X0==0,"fixed plot grid");
    static_assert(CALC_PLOT_SLOTS==int(plotregion::Slots),"slot shape");
    if(st->popup!=POPUP_NONE || st->mode!=MODE_PLOT || st->plot_motion ||
       st->plot_pending || st->plot_compile_queue || st->engine.isBusy() ||
       st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
       st->follow_root || st->plot_autofit_pending || st->plot_autocenter_pending) {
        setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;
    }
    if(!usableAxis(st->plot_x_min,st->plot_x_max) ||
       !usableAxis(st->plot_y_min,st->plot_y_max,PLOT_H)) {
        setToast(st,UI_TR("Use a wider window","请扩大绘图范围"));return;
    }
    auto &r=*new (&st->region) plotregion::Tool{};
    if(shade) {
        r.now.mode=plotregion::Axis;
        r.zero=regionLevel(st,0.);
        for(int i=0;i<CALC_PLOT_SLOTS;++i){
            const auto &v=st->plot_data[i];
            if(!plotSamplesMatchView(st,i) || v.is_implicit || v.count!=PLOT_W)continue;
            for(int x=0;x<PLOT_W;++x) {
                const int8_t y=regionLevel(st,v.sampleY(x));
                r.level[i][x]=y;
                if(y!=plotregion::Missing)r.available|=uint8_t(1U<<i);
            }
        }
        if(!r.available){setToast(st,UI_TR("Shade needs y=f(x)","填色需要曲线 y=f(x)"));return;}
        if(!r.choose(st->plot_trace_fn))r.choose(int(r.next(CALC_PLOT_SLOTS-1,1)));
    }
    st->popup=POPUP_REGION;
    st->shift=st->alpha=0;
    st->toast_until_ms=0;
    st->dirty_mask=CALC_DIRTY_FULL;
    refreshIndicators(st,false);
}

static void regionKey(CalcState *st,unsigned key,bool repeated) {
    using namespace plotregion;
    auto &r=st->region;
    const bool wasWhole=r.now.whole();
    const bool shifted=st->shift || (repeated && ll_vm_is_key_down(KEY_SHIFT));
    st->shift=0;
    if(shifted)refreshIndicators(st,false);
    const auto action=r.press(key,repeated,shifted);
    if(action==Back){closePopup(st);return;}
    const plotregion::Window w=r.now;
    if(action==Zoom || action==Integral) {
        const double a=plotPixelToX(st,w.l), b=plotPixelToX(st,w.r);
        if(action==Zoom) {
            const double lo=regionY(st,w.b),hi=regionY(st,w.t);
            if(!usableAxis(a,b) || !usableAxis(lo,hi,CALC_PLOT_IMPL_H))
                r.message=BoxTooSmall;
            else {
                st->plot_x_min=a;st->plot_x_max=b;
                st->plot_y_min=lo;st->plot_y_max=hi;
                st->plot_y_fitted=true;
                st->plot_autofit_pending=st->plot_autocenter_pending=false;
                st->trace_px=PLOT_W/2;st->trace_needs_pick=false;st->trace_exact_x=NAN;
                closePopup(st);
                resamplePlot(st);
                return;
            }
        } else if(!plotRpnReady(st,w.slot) || st->engine.isImplicitPlot(w.slot))
            r.message=UseCalcIntegral;
        else if(!(a<b) || !isfinite(b-a))r.message=WidenInterval;
        else {
            closePopup(st);
            openIntegral(st,w.slot);
            if(st->popup==POPUP_INTEGRAL) {
                formatSetupValue(a,st->form_buf[0],sizeof(st->form_buf[0]));
                formatSetupValue(b,st->form_buf[1],sizeof(st->form_buf[1]));
            }
            st->dirty_mask=CALC_DIRTY_FULL;
            return;
        }
    }
    st->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_TRACE;
    if(wasWhole!=w.whole())st->dirty_mask|=CALC_DIRTY_SOFT;
    if(!repeated && (key==KEY_F1 || key==KEY_F2 || key==KEY_F3 || key==KEY_F4 ||
       key==KEY_F5 || key==KEY_ENTER || key==KEY_BACKSPACE))st->dirty_mask|=CALC_DIRTY_SOFT;
}

struct RegionInk {
    UI_Display *d;
    inline void invert(int x,int y)const {
        d->draw_point(x,y+PLOT_Y0,uint8_t(255U-d->pixelAt(x,y+PLOT_Y0)));
    }
    inline void tone(int x,int y)const {
        const uint8_t was=d->pixelAt(x,y+PLOT_Y0);
        if(was==255 || was==187)d->draw_point(x,y+PLOT_Y0,was==255?187:255);
    }
};

static void drawRegion(UI_Display *d,CalcState *st,uint8_t mask) {
    auto &r=st->region;
    const auto &w=r.now;
    const bool full=!r.painted || (mask&CALC_DIRTY_ED);
    const bool box=w.mode==plotregion::Box;
    const bool both=w.move;
    study::Paint p{d};
    if(full || (mask&CALC_DIRTY_TRACE)) {
        d->beginFrame();
        if(full)drawPlotCanvas(d,st);
        d->setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
        RegionInk ink{d};r.refresh(ink,full);
        d->resetClip();
        d->endFrame();
    }
    if(full || (mask&CALC_DIRTY_TOP)) {
        char name[18],a[32],b[32];
        const char *tip=both?"AB":w.second?"B":"A";
        if(box) {
            snprintf(name,sizeof(name),UI_TR("Box %s","取框 %s"),tip);
            calc_decimal::format(a,plotPixelToX(st,w.second?w.r:w.l),5);
            calc_decimal::format(b,regionY(st,w.second?w.b:w.t),5);
        } else {
            if(w.mode==plotregion::Gap)snprintf(name,sizeof(name),"f%d/f%d %s",w.slot+1,w.other+1,tip);
            else snprintf(name,sizeof(name),"%s%d %s",
                          w.mode==plotregion::Axis?"f":w.mode==plotregion::Over?"y>f":"y<f",w.slot+1,tip);
            calc_decimal::format(a,plotPixelToX(st,w.l),5);
            calc_decimal::format(b,plotPixelToX(st,w.r),5);
            if(!strcmp(a,b)) {
                snprintf(a,sizeof(a),"px%d",int(w.l));
                snprintf(b,sizeof(b),"px%d",int(w.r));
            }
        }
        d->beginFrame();
        UI_Chrome::topBar(d);
        if(r.message!=plotregion::NoNotice) {
            const char *msg;
            switch (r.message) {
                case plotregion::NeedSample: msg=UI_TR("Need sampled y=f(x)","需要已绘出的 y=f(x)"); break;
                case plotregion::BoxTooSmall: msg=UI_TR("Box too small: widen","选框太小，请扩大"); break;
                case plotregion::UseCalcIntegral: msg=UI_TR("Use Calc int(expr,x,a,b)","请用 Calc 的 int(expr,x,a,b)"); break;
                default: msg=UI_TR("Widen interval","请扩大区间"); break;
            }
            p.center(2,3,252,msg,UI_COL_INK);
        } else {
            p.label(4,3,51,name,UI_COL_INK);
            p.label(59,3,10,box?"X":"a",UI_COL_SECONDARY);p.label(68,3,76,a,UI_COL_INK);
            p.label(146,3,10,box?"Y":"b",UI_COL_SECONDARY);p.label(155,3,76,b,UI_COL_INK);
            if(st->shift) UI_Chrome::topBadge(d,234,16,"SH");
            else p.label(233,3,22,w.fine?"1px":"4px",UI_COL_SECONDARY);
        }
        d->endFrame();
    }
    if(full || (mask&CALC_DIRTY_SOFT)) {
        d->beginFrame();
        p.softbar(w.second?UI_TR("Tip A","点 A"):UI_TR("Tip B","点 B"),
            both?UI_TR("Point","端点"):UI_TR("Move","移动"),
            box?(w.fine?"4px":"1px"):UI_TR("Style","方式"),
            box?UI_TR("Reset","复位"):w.whole()?UI_TR("Center","中间"):UI_TR("Full","全宽"),
            box?UI_TR("Zoom","缩放"):w.mode==plotregion::Axis?UI_TR("Int","积分"):UI_TR("Axis","到零"),
            UI_TR("Back","返回"));
        d->endFrame();
    }
}

static void drawSymbBrowseHint(UI_Display *disp) {
    UI_Chrome::ribbon(disp,UI_TR("ENTER:Edit F2:Chk SYMB:Param PLOT:Draw",
                                "ENTER 编辑 F2 选用 SYMB 参数 PLOT 绘图"));
}

static void drawSymbEditHint(UI_Display *disp,const CalcState *st) {
    UI_Chrome::ribbon(disp,
        !st->plot_edit.wrap ? UI_TR("ENTER Save  SH:Wrap/Pair  ON Back","ENTER 保存  SH 选区或跳括号  ON 返回") :
        !st->alpha && strchr(st->plot_edit.buf,',') ? UI_TR("<> Select Comma:Arg SH+(:Copy","左右键选择  按 , 选参数  SH+( 复制") :
        UI_TR("<> Select  SH+(:Copy  ENTER:()","左右键选择  SH+( 复制  ENTER 加括号"));
}

static void drawSymbRow(UI_Display *d, CalcState *st, int s, bool partial) {
    const int y=symbY(s);
    const bool edit=st->plot_editing_fx && st->plot_edit_slot==s;
    const bool focus=!st->plot_editing_fx && st->symb_sel==s;
    if (partial || focus) UI_Chrome::rowFocus(d,4,y,248,19,focus);
    // Opaque checkboxes and swatches have identical pixels on every paper.
    d->draw_rect(11,y+5,9,9,UI_COL_INK,UI_COL_WHITE);
    if (plotSlotEnabled(st,s)) {
        d->draw_line(12,y+9,14,y+11,UI_COL_INK);
        d->draw_line(14,y+11,18,y+7,UI_COL_INK);
    }
    d->draw_rect(25,y+7,5,5,-1,kPlotCurveCol[s]);
    const char name[]={'f',char('1'+s),':',0};
    d->draw_text_raw(35,y+3,12,UI_COL_TEXT,-1,name);
    if (edit) {
        drawEditorBox(d,&st->plot_edit,st->ink,56,y+1,190,17,60,y+3,
                      SYMB_VIS,true,st->cursor_visible);
        return;
    }
    const char *expr=st->plot_expr[s];
    if (!*expr) {
        if (ui_language_zh) d->draw_text_raw(60,y+3,12,UI_COL_MUTED,-1,UI_UTF8_MARK "空");
        else d->draw_text_raw(60,y+5,8,UI_COL_MUTED,-1,"(empty)");
        return;
    }
    const auto &data=st->plot_data[s];
    const char *badge=plotSlotPending(st,s) ? "..." :
        data.err_msg[0] && !data.valid ? "!Err" :
        data.is_implicit || strchr(expr,'=') ? "eq" : nullptr;
    int right=248;
    if (badge) {
        right-=6*int(strlen(badge));
        d->draw_text_raw(right,y+5,8,UI_COL_SECONDARY,-1,badge);
        right-=4;
    }
    calcTextSymbols(d,60,y+3,right-60,12,UI_COL_TEXT,expr);
}

static void drawSymbView(UI_Display *disp, CalcState *st) {
    disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    for (int s=0; s<CALC_PLOT_SLOTS; ++s) drawSymbRow(disp,st,s,false);
    if (st->plot_editing_fx) drawSymbEditHint(disp,st);
    else drawSymbBrowseHint(disp);
}

// A narrow table still has room for more than three or four digits.
// Never clip an exponent: reduce precision, not the right-hand end.
static void tableNumber(double v, char *buf, size_t cap, int digits = 9) {
    if (!isfinite(v)) { copyStrSafe(buf, cap, "undef"); return; }
    if (v == 0.0 && digits != 17) { copyStrSafe(buf, cap, "0"); return; }
    char value[32];
    calc_decimal::format(value, v, digits);
    if (strlen(value) >= cap) calc_decimal::format(value, v, 5);
    copyStrSafe(buf, cap, value);
}

static void formatTableValue(const CalcState *st, int slot, double x, char *buf, size_t cap,
                             int digits = 9) {
    if (plotSlotPending(st, slot)) {
        copyStrSafe(buf, cap, "...");
        return;
    }
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot)) {
        copyStrSafe(buf, cap, "eq");
        return;
    }
    double y;
    if (plotEvalAtX(st, slot, x, &y)) {
        if (!plotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x)) {
            *buf++ = '~';
            --cap;
        }
        tableNumber(y, buf, cap, digits);
    } else if (!plotRpnReady(st, slot) &&
               (!st->plot_data[slot].valid || x < st->plot_data[slot].x_min ||
                x > st->plot_data[slot].x_max)) {
        copyStrSafe(buf, cap, "--");
    } else {
        copyStrSafe(buf, cap, "undef");
    }
}

// One row at full binary64 display precision. Keep the interpolation
// marker: extra display digits never improve the underlying plot samples.
static void drawTableDetail(UI_Display *disp, CalcState *st, bool moved) {
    const double x = tableX(st);
    static const char *const names[] = {"x", "dx", "f1", "f2", "f3", "f4"};
    static_assert(CALC_PLOT_SLOTS == 4, "row labels");
    if (!moved) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        disp->draw_hline(4, LCD_PIX_W-5, UI_CONTENT_Y+81, UI_COL_BORDER);
        disp->draw_text_centered(0, UI_CONTENT_Y+85, LCD_PIX_W, 8, UI_COL_MUTED, -1,
                                 "~ interp.  eq implicit  -- out of view");
    }
    for (int i=0; i<CALC_PLOT_SLOTS+2; ++i) {
        const int slot = i-2, y = UI_CONTENT_Y+1+i*13;
        const bool on = slot < 0 || plotSlotEnabled(st, slot);
        const bool selected = slot == st->table_fn && slot >= 0;
        if (moved && (i == 1 || !on)) continue;
        const int bg = selected ? UI_COL_FOCUS_BG : (i & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE;
        const int fg = on ? UI_COL_INK : UI_COL_MUTED;
        int left = moved ? 36 : 0;
        disp->draw_rect(left, y, LCD_PIX_W-left, 13, -1, bg);
        if (!moved && selected) disp->draw_rect(0,y+2,2,9,-1,UI_COL_INK);
        if (!moved) disp->draw_text_raw(6, y+2, 8, fg, -1, names[i]);
        char value[32];
        if (slot < 0) tableNumber(i ? tableStep(st) : x, value, sizeof(value), 17);
        else if (on) formatTableValue(st, slot, x, value, sizeof(value), 17);
        else copyStrSafe(value, sizeof(value), "-");
        disp->draw_text_raw(248-int(strlen(value))*6, y+2, 8, fg, -1, value);
    }
}

static void drawTableView(UI_Display *disp, CalcState *st, int delta = 0) {
    if (st->table_detail) {
        drawTableDetail(disp, st, delta != 0);
        return;
    }
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    const int y0 = UI_CONTENT_Y + 15, h = 13;
    int active_slots[CALC_PLOT_SLOTS];
    int active_n = 0;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s)) active_slots[active_n++] = s;
    }
    if (active_n == 0) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        disp->resetClip();
        return;
    }
    int max_off = (active_n > 2) ? (active_n - 2) : 0;
    if (st->table_col_offset < 0) st->table_col_offset = 0;
    if (st->table_col_offset > max_off) st->table_col_offset = max_off;

    int slotA = active_slots[st->table_col_offset];
    bool has_B = (st->table_col_offset + 1 < active_n);
    int slotB = has_B ? active_slots[st->table_col_offset + 1] : -1;

    int col_f1 = has_B ? 84 : 112;
    int col_f2 = 170;

    if (!delta) {
        // Header + six opaque rows cover the rest of the content.
        disp->draw_hline(0, LCD_PIX_W - 1, y0 - 1, UI_COL_WHITE);
        disp->draw_rect(0, y0 + 6*h, LCD_PIX_W, UI_CONTENT_Y + UI_CONTENT_H - y0 - 6*h,
                        -1, UI_COL_WHITE);
        /* Column header row (y=14..26) */
        disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 12, -1, UI_COL_SURFACE);
        disp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + 13, UI_COL_BORDER);
        const char *head=st->table_digits ? "x" : "x-Base";
        disp->draw_text_raw(col_f1-4-int(strlen(head))*6,17,8,UI_COL_INK,-1,head);
        if (!st->table_digits) disp->draw_text_raw(6,17,8,UI_COL_SECONDARY,-1,"[NUM]");
        auto caption=[&](int right,int slot) {
            const char name[]={'f',char('1'+slot),'(','x',')',0};
            drawCurveSwatch(disp,right-44,18,slot,true);
            disp->draw_text_raw(right-34,17,8,UI_COL_INK,-1,name);
        };
        caption(has_B ? col_f2 : LCD_PIX_W,slotA);
        if (has_B) caption(LCD_PIX_W,slotB);

        /* Vertical dividers */
        disp->draw_vline(col_f1, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        if (has_B) {
            disp->draw_vline(col_f2, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        }
    }

    if (delta) {
        // Only the first row is selected. The copied row either becomes
        // selected (down) or loses focus (up); no second sample required.
        const int y=y0+(delta<0 ? h : 0);
        const bool odd=(st->table_row+(delta<0))&1;
        // Copy the four unchanged rows on the safe side of the
        // recolour so that neither operation overwrites its source.
        const int src=y0+(delta>0 ? h : 0);
        if ((delta<0 && !disp->moveScanlines(src+h,y+h,4*h)) ||
            !disp->moveNumRow(src,y,odd,delta>0) ||
            (delta>0 && !disp->moveScanlines(src+h,y+h,4*h))) delta=0;
    }
    // Row colour follows the anchored index, so moving a painted row
    // is pixel-identical to a full redraw, including negative offsets.
    const double step = tableStep(st);
    const double base = st->table_digits ? 0.0 : tableBase(st);
    int first = delta > 0 ? 5 : 0, end = delta < 0 ? 1 : 6;
    for (int r = first; r < end; ++r) {
        const int ry = y0 + r*h;
        const int index = st->table_row + r;
        const int paper=!r ? UI_COL_FOCUS_BG : (index&1) ? UI_COL_ALT_ROW : UI_COL_WHITE;
        const int rule=UI_COL_BORDER;
        disp->draw_rect(0,ry,LCD_PIX_W,h,-1,paper);
        if (!r) disp->draw_rect(0,ry+2,2,h-4,-1,UI_COL_INK);
        disp->draw_vline(col_f1,ry,ry+h-1,rule);
        if (has_B) disp->draw_vline(col_f2,ry,ry+h-1,rule);

        const double xv = tableCoordinate(st->table_x0, step, index);
        char bx[13], b1[14], b2[14];
        if (st->table_digits) tableNumber(xv, bx, sizeof(bx), st->table_digits);
        else tableNumber(xv - base, bx, sizeof(bx));
        formatTableValue(st, slotA, xv, b1, sizeof(b1));
        // 12 / 13 / 13 digits at a six-pixel advance. The formatters
        // have already reserved space for a negative sign and exponent.
        auto value=[&](int edge,const char *text) {
            disp->numValue(edge-4,ry+2,text,paper);
        };
        value(col_f1,bx);
        value(has_B ? col_f2 : LCD_PIX_W,b1);
        if (has_B) {
            formatTableValue(st, slotB, xv, b2, sizeof(b2));
            value(LCD_PIX_W,b2);
        }
    }

    disp->resetClip();
}

static bool plotForm(CalcPopup popup) {
    return popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
           popup == POPUP_JUMP_X || popup == POPUP_PLOT_CALC || popup == POPUP_INTEGRAL;
}

static bool traceCopyKey(uint32_t key) {
    return key == KEY_F1 || key == KEY_F2 || key == KEY_F3;
}

// Trace coordinates are numerical, not exact roots or a symbolic answer.
// Match NUM detail, including off-column anchors, but keep even integers
// decimal in Calc. Do not let a subnormal vanish in Giac's packed double.
static bool traceLiteral(double value, char (&out)[32], unsigned digits = 17) {
    return transfer::literal(value,out,digits);
}

static const char *copyTrace(CalcState *st, uint32_t key, bool &chain) {
    if (!st->plot_trace_mode) return UI_TR("F1: Trace before copying","F1 进入追踪再复制");
    if (st->plot_pending || st->plot_compile_queue || st->plot_autofit_pending ||
        st->plot_autocenter_pending || st->reset_pending || st->eval_pending ||
        st->purge_pending || st->follow_root || st->engine.isBusy()) return "Wait for calculation";
    if (st->trace_needs_pick) return UI_TR("No result: move Trace to copy","移动追踪点后再复制");
    const int slot = plotSlotEnabled(st, st->plot_trace_fn) ?
                     st->plot_trace_fn : firstActivePlotSlot(st);
    if (slot < 0 || !plotSamplesMatchView(st, slot)) return "Active curve invalid";
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        return "Use explicit y=f(x)";

    const double x = traceX(st);
    if (st->plot_trace_slope && key != KEY_F1) {
        if (!(x >= st->plot_x_min && x <= st->plot_x_max) || !plotRpnReady(st, slot))
            return UI_TR("Need fast curve: try MATH 5","需要快速曲线，可试 MATH 5");
        const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[slot],
                                                   st->deg_mode, x, &chain);
        if (!r.found || r.x != x || !isfinite(r.y) || !isfinite(r.slope))
            return UI_TR("No stable slope to copy","没有可复制的稳定斜率");
        char m[32], a[32], b[32];
        // A secant estimate is not a full-precision derivative. Suppress
        // its noisy tail; leave the sampled anchor coordinates unchanged.
        if (!traceLiteral(r.slope, m, chain ? 17 : 10)) return UI_TR("Too small for Calc","数值太小，无法复制");
        if (key == KEY_F2) {
            if (m[0] == '-') snprintf(st->clipboard, sizeof(st->clipboard), "(%s)", m);
            else copyStrSafe(st->clipboard, sizeof(st->clipboard), m);
            return nullptr;
        }
        if (!traceLiteral(x, a) || !traceLiteral(r.y, b)) return UI_TR("Too small for Calc","数值太小，无法复制");
        // Form m*(x-x0)+y0 without rounding a large intercept or ever
        // turning a negative coordinate into the ambiguous token "--".
        // Never edit a plot slot, submit an expression or overwrite Ans.
        static_assert(sizeof(st->clipboard) >= 3*sizeof(m)+16, "Trace tangent");
        const char *sign = r.y == 0. ? "" : (r.y < 0. ? "-" : "+");
        const char *offset = r.y == 0. ? "" : b + (b[0] == '-');
        if (x == 0.) snprintf(st->clipboard, sizeof(st->clipboard), "(%s*x%s%s)", m, sign, offset);
        else snprintf(st->clipboard, sizeof(st->clipboard), "(%s*(x%c%s)%s%s)",
                      m, x < 0. ? '+' : '-', a + (a[0] == '-'), sign, offset);
        return nullptr;
    }
    // A sample or an inferred branch is not a measurement. A slow-curve
    // measurement is keyed to this slot, its compiled view and this exact x.
    if (!plotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x))
        return UI_TR("Cannot copy interpolated point","不能复制插值点");
    double y;
    if (!(x >= st->plot_x_min && x <= st->plot_x_max) ||
        !plotEvalAtX(st, slot, x, &y) || !isfinite(y)) return UI_TR("Point undefined","该点无定义");

    char a[32], b[32];
    const bool pair = key == KEY_F3;
    if (!traceLiteral(key == KEY_F2 ? y : x, a) || (pair && !traceLiteral(y, b)))
        return UI_TR("Too small for Calc","数值太小，无法复制");
    // Commit only after both values are usable. A copied negative scalar
    // must still mean the same value when followed by X^2.
    static_assert(sizeof(st->clipboard) >= 2*sizeof(a) + 2, "Trace pair");
    if (pair) snprintf(st->clipboard, sizeof(st->clipboard), "[%s,%s]", a, b);
    else if (a[0] == '-') snprintf(st->clipboard, sizeof(st->clipboard), "(%s)", a);
    else copyStrSafe(st->clipboard, sizeof(st->clipboard), a);
    return nullptr;
}

static void openPlotAnalysisPopup(CalcState *st) {
    // The menu hides the Trace marker, not the underlying graph. A queued
    // pan, uncovered toast, invalid plot or unsettled worker needs a full redraw.
    const bool clean = canOverlayPlot(st, true);
    st->popup=POPUP_PLOT_CALC;
    st->popup_sel=0;
    st->analysis_paint=0xff;
    st->dirty_mask=clean ? CALC_DIRTY_TOP|CALC_DIRTY_POPUP|CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

static void invalidateModalBody(CalcState *st) {
    st->form_damage=0;
    // Do not promote a stale, occluded graph if an earlier key in this FIFO
    // batch opened a new dialog, moved the view or showed a validation error.
    if ((st->toast_until_ms && st->popup != POPUP_PLOT_CALC) ||
        (st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_POPUP)))
        st->dirty_mask = CALC_DIRTY_FULL;
    else st->dirty_mask |= CALC_DIRTY_POPUP;
}

// Preserve the union of fields touched by one hardware FIFO burst. Entry,
// a preset, async completion or an error already queued a broader update.
static void invalidateFormFields(CalcState *st,unsigned fields) {
    if (st->toast_until_ms || (st->dirty_mask&~(CALC_DIRTY_TOP|CALC_DIRTY_POPUP)) ||
        ((st->dirty_mask&CALC_DIRTY_POPUP) && !st->form_damage)) {
        invalidateModalBody(st);
        return;
    }
    st->form_damage|=fields;
    st->dirty_mask|=CALC_DIRTY_POPUP;
}

static void drawModalToast(UI_Display *disp, const CalcState *st) {
    // An inline Symb editor can occupy row 1; keep its caret clear.
    if (st->mode==MODE_SYMB && st->popup==POPUP_NONE) {
        UI_Chrome::ribbon(disp,st->toast_msg,true);
        return;
    }
    // Errors must stay visible above modal forms without closing them.
    disp->resetClip();
    const bool chinese=st->toast_msg[0]==UI_UTF8_MARK[0];
    disp->draw_round_rect(8,16,LCD_PIX_W-16,chinese ? 16 : 13,UI_COL_WHITE,UI_COL_INK);
    disp->draw_text_centered(11,chinese ? 18 : 19,LCD_PIX_W-22,chinese ? 12 : 8,UI_COL_WHITE,-1,st->toast_msg);
}

static void finishDecisionFrame(CalcState *st, uint8_t mask) {
    if (!(mask&CALC_DIRTY_HIST)) return;
    // Only touch the active member of the Grid / VARS union. The prompt
    // must actually reach the LCD before a fresh Enter or F5 can confirm.
    const bool grid=gridPopup(st->popup);
    if (!grid && st->popup!=POPUP_PURGE && st->popup!=POPUP_DRAFT_EXIT &&
        st->popup!=POPUP_CONFIRM && !st->var_gate) return;
    uint8_t &gate=grid ? st->grid.decisionGate : st->var_gate;
    const bool prompt=grid ? st->grid.confirm==GRID_PROMPT_DELETE :
                           st->popup==POPUP_PURGE || st->popup==POPUP_DRAFT_EXIT || st->popup==POPUP_CONFIRM;
    if (gate==GRID_RETURNING) {
        drainKeyFifo();
        gate=0;
    } else if (prompt && !gate) {
        drainKeyFifo();
        gate=GRID_ARMED;
        if (ll_vm_is_key_down(KEY_F5)) gate|=GRID_HOLD_F5;
        if (ll_vm_is_key_down(KEY_ENTER)) gate|=GRID_HOLD_ENTER;
    }
}

static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL || st->dirty_mask == 0U) return;

    uint8_t mask = st->dirty_mask;
    if (naturalEditingWide(st) && (mask&CALC_DIRTY_HIST)) mask|=CALC_DIRTY_ED;
    if (st->natural && st->mode==MODE_CALC && !st->popup && st->hist_focus<0 &&
        (mask & CALC_DIRTY_ED) && (st->editor.changed_from!=255 || (mask&CALC_DIRTY_HIST))) {
        auto &n=*st->natural;
        char hint[sizeof n.hint]{};
        const char *draft=st->editor.buf;
        const bool two_lines=strchr(draft,'\n')!=nullptr;
        const bool auto_solve=config_get_calc_auto_solve();
        bool menu=false;
        if (two_lines || (auto_solve && strchr(draft,'='))) {
            const auto info=calc_eq::analyze(draft);
            menu=info.rows && auto_solve;
            equationHint(info,two_lines,auto_solve,hint,sizeof hint);
        }
        n.menu=menu;
        if (strcmp(hint,n.hint)) {
            copyStrSafe(n.hint,sizeof n.hint,hint);
            mask|=CALC_DIRTY_TOP;
        }
    }
    st->dirty_mask = 0U;
    if (mask==CALC_DIRTY_QUERY && st->popup==POPUP_CATALOG) {
        paintCatalogFilter(disp,st);
        return;
    }
    if (st->popup==POPUP_GUIDE) {
        guidePaint(disp,st,mask==CALC_DIRTY_POPUP);
        return;
    }
    if (st->guide_mode==1 && st->mode==MODE_CALC && st->hist_focus<0 &&
        st->popup==POPUP_NONE && (mask & (CALC_DIRTY_TOP|CALC_DIRTY_ED))) {
        const auto &e=st->editor;
        const auto previous=st->guide_hint;
        auto span=guide::Token::get(e.buf,e.len,e.cursor);
        if (!span.ok) span.scan.common=0;
        st->guide_hint=span.scan.obscured || e.wrap ? 0 : guide::prompt(span.scan);
        if (previous!=st->guide_hint && !(mask & CALC_DIRTY_TOP) &&
            !st->alpha && !st->shift && !st->copy_hint) mask|=CALC_DIRTY_HINT;
    }
    if (st->popup==POPUP_REGION) {
        drawRegion(disp,st,mask);return;
    }
    if (st->popup==POPUP_PATHS) {
        const study::PathPaint paint(disp);
        if (mask!=CALC_DIRTY_POPUP || st->shift || !paint.moveFirstBoxPoint(st->paths,pathStop))
            paint.render(st->paths,st->shift,pathStop);
        return;
    }
    if (gridPopup(st->popup) && st->grid.ops.active && !st->grid.editing &&
        !st->grid.pending && !st->grid.stats && !st->grid.confirm && !st->grid.inputError) {
        study::Paint{disp}.slotTools(st->grid.data,st->grid.ops,st->last_hm,st->last_batt_dv,
            st->shift,st->toast_until_ms?st->toast_msg:nullptr);
        finishDecisionFrame(st,mask);
        return;
    }
    if (st->popup==POPUP_DESK) {
        if (mask==CALC_DIRTY_POPUP && st->desk.page==study::Home) {
            study::Paint{disp}.home(st->desk,st->old_focus);
            return;
        }
        study::Paint{disp}.render(st->desk,st->last_hm,st->last_batt_dv,st->shift,
                                  st->toast_until_ms ? st->toast_msg : nullptr);
        return;
    }
    if (st->mode==MODE_CALC && (mask&CALC_DIRTY_HINT)) {
        mask&=~CALC_DIRTY_HINT;
        if (!(mask&~(CALC_DIRTY_ED|CALC_DIRTY_SOFT)) && st->edit_hint_x &&
            !(st->natural && st->natural->hint[0]) &&
            (!st->alpha || alphaOnce(st->alpha)) && st->popup==POPUP_NONE && st->hist_focus<0 && st->engine.isReady() &&
            !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed) {
            const int x=st->edit_hint_x;
            disp->beginFrame();
            disp->fillBand(x,ui_language_zh ? 0 : 2,94,ui_language_zh ? 13 : 10,UI_COL_WHITE);
            drawEditStatus(disp,st,x,x+94);
            disp->endFrame();
            if (!mask) return;
        } else mask|=CALC_DIRTY_TOP;
    }
    if (st->mode == MODE_TABLE && (mask & (CALC_DIRTY_TABLE | CALC_DIRTY_HIST))) {
        const uint8_t digits = tableDigits(st, mask == CALC_DIRTY_TABLE ? st->table_delta : 0);
        if (mask == CALC_DIRTY_TABLE && (digits != st->table_digits ||
            (!digits && tableBand(st->table_row) != tableBand(st->table_row - st->table_delta))))
            mask = CALC_DIRTY_FULL;
        st->table_digits = digits;
    }

    disp->beginFrame();
    if ((mask & CALC_DIRTY_ED) && !(mask & ~(CALC_DIRTY_ED | CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) &&
        st->popup==POPUP_NONE && ((st->mode==MODE_CALC && st->hist_focus<0) ||
                                  (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed = activeEditor(st, &width);
        const bool visible = st->cursor_visible && (st->mode==MODE_SYMB || !st->engine.isBusy());
        const bool wrap=ed->wrap || (st->ink.width&128);
        const bool nat=st->natural && st->mode==MODE_CALC;
        const bool natural_key_guide=nat && !st->hist_count && !naturalEditingWide(st) &&
                                     bool(ed->wrap)!=st->natural->wrapPainted;
        if (nat) naturalPaint(disp,st,true);
        if (nat || (wrap ? paintEditorDelta<true>(disp,ed,st->ink,width,visible,st->plot_edit_slot) :
                   paintEditorDelta(disp,ed,st->ink,width,visible,st->plot_edit_slot))) {
            disp->endFrame();
            if (natural_key_guide && !naturalEditingWide(st)) {
                // Update the empty-history guide only where it is visible.
                // Its last raster line is clipped above the Natural divider.
                disp->beginFrame();
                const int y=calcKeyGuideY();
                disp->setClip(8,y,247,74);
                disp->fillBand(8,y,240,75-y,UI_COL_CARD);
                drawCalcKeys(disp,st);
                disp->resetClip();
                disp->endFrame();
            }
            if (mask&CALC_DIRTY_SOFT) {
                if (wrap && !nat) {
                    if (st->mode==MODE_SYMB) {
                        disp->beginFrame();
                        if (!st->toast_until_ms) drawSymbEditHint(disp,st);
                        disp->endFrame();
                    } else if (!st->hist_count) {
                        disp->beginFrame();
                        disp->fillBand(ui_language_zh ? 8 : 38,calcKeyGuideY(),ui_language_zh ? 240 : 180,
                                       calcKeyGuideHeight(),UI_COL_CARD);
                        drawCalcKeys(disp,st);
                        disp->endFrame();
                    }
                }
                disp->beginFrame();
                drawSoftkeyBar(disp,st);
                disp->endFrame();
            }
            // Do not submit the entire screen between two small changed strips.
            if (mask & CALC_DIRTY_TOP) {
                disp->beginFrame();
                drawTopBar(disp, st);
                disp->endFrame();
            }
            return;
        }
    }
    // The latest dual-view card reserves a fixed result band. Do not
    // reuse surrounding pixels across a pan+flip burst, overlay or job.
    const bool flip=(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))==CALC_DIRTY_RESULT;
    const bool pan=(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))==CALC_DIRTY_PAN;
    if (st->mode==MODE_CALC && st->popup==POPUP_NONE && !st->toast_until_ms &&
        ((pan && st->hist_focus>=0 && st->hist_focus<st->hist_count) ||
         (flip && !naturalEditingWide(st) && st->hist_count>0 && (st->hist_focus<0 || st->hist_focus==st->hist_count-1))) &&
        !st->engine.isBusy()) {
        drawCalcHistory(disp,st,pan,flip);
        disp->endFrame();
        if (mask & CALC_DIRTY_TOP) {
            disp->beginFrame();
            drawTopBar(disp, st);
            disp->endFrame();
        }
        if (mask & CALC_DIRTY_SOFT) {
            disp->beginFrame();
            drawSoftkeyBar(disp, st);
            disp->endFrame();
        }
        return;
    }
    if (mask==(CALC_DIRTY_SYMB_EDIT|CALC_DIRTY_TOP|CALC_DIRTY_SOFT) &&
        st->mode==MODE_SYMB && st->popup==POPUP_NONE && !st->toast_until_ms &&
        st->plot_edit_slot==st->symb_sel) {
        drawTopBar(disp,st);
        disp->endFrame();
        disp->beginFrame();
        drawSymbRow(disp,st,st->symb_sel,true);
        disp->endFrame();
        disp->beginFrame();
        if (st->plot_editing_fx) drawSymbEditHint(disp,st);
        else drawSymbBrowseHint(disp);
        drawSoftkeyBar(disp,st);
        disp->endFrame();
        return;
    }
    if ((mask & CALC_DIRTY_PAN) || (st->mode==MODE_CALC && (mask & CALC_DIRTY_RESULT)))
        mask |= CALC_DIRTY_HIST;
    // Leave the title and the input in Both mode untouched. Rendering
    // the input again may displace the panned result from the bounded arena.
    if ((mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP && st->popup == POPUP_PRETTY &&
        st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawPrettyBand(disp, st, st->hist[st->pretty_hist_idx], true);
        disp->endFrame();
        return;
    }
    // A Symb burst keeps the first painted slot; worker replies, toasts,
    // edits and checks invalidate reuse. Split on wrap, never flush the gap.
    if (mask==CALC_DIRTY_POPUP && st->mode==MODE_SYMB && !st->popup &&
        !st->plot_editing_fx && !st->toast_until_ms && st->old_focus<CALC_PLOT_SLOTS) {
        drawSymbRow(disp,st,st->old_focus,true);
        disp->endFrame();
        if (st->symb_sel!=st->old_focus) {
            disp->beginFrame();
            drawSymbRow(disp,st,st->symb_sel,true);
            disp->endFrame();
        }
        return;
    }
    // Only a single row event against an otherwise clean table is reusable.
    // Key bursts, overlays, unit changes and worker replies take the full path.
    if (mask == CALC_DIRTY_TABLE && st->mode == MODE_TABLE &&
        st->popup == POPUP_NONE && !st->toast_until_ms) {
        drawTableView(disp, st, st->table_delta);
        disp->endFrame();
        return;
    }
    if (mask == CALC_DIRTY_POPUP && st->popup == POPUP_LIST &&
        stats_view::isPlot(st->grid.stats) && st->grid.trace.valid &&
        !st->grid.pending && !st->toast_until_ms) {
        stats_view::repaint(disp,st->grid.report,st->grid.stats,st->grid.point,st->grid.trace,st->grid.fitCache);
        disp->endFrame();
        return;
    }
    // Entry includes SOFT; messages, expiry and worker replies set HIST.
    // Only cursor movement against an already painted panel can use rows.
    if (st->popup == POPUP_PLOT_CALC && (mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawAnalysisRows(disp, st, true);
        disp->endFrame();
        return;
    }
    // Movement inside an unchanged opaque overlay cannot affect the hidden
    // graph or history. A completion, dismissal, resize or toast wins instead.
    if ((mask & CALC_DIRTY_POPUP) && !(mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED | CALC_DIRTY_TRACE)) &&
        (st->popup == POPUP_CHARS || st->popup == POPUP_RECURRENCE ||
         st->popup == POPUP_RESULT_ROWS || gridPopup(st->popup) || plotForm(st->popup) || picker(st))) {
        if ((st->popup == POPUP_PLOT_CALC || st->popup == POPUP_INTEGRAL || st->popup == POPUP_JUMP_X) && (mask & CALC_DIRTY_SOFT) && st->marker_x>=0) {
            disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
            markerPixels(disp, st, false);
            disp->resetClip();
            st->marker_x=-1;
        }
        if (st->mode==MODE_PLOT && plotForm(st->popup) && (mask & CALC_DIRTY_SOFT))
            clearPlotCaptions(disp);
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp,st);
            if (st->popup==POPUP_MODES || st->popup==POPUP_EQUATION) {
                // Avoid paying for all unchanged rows between the clock and
                // the touched item. It is deliberately a separate LCD band.
                disp->endFrame();
                disp->beginFrame();
            }
        }
        // Keep transient forms strictly above the action strip.
        if (plotForm(st->popup)) disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W-1, UI_SOFTKEY_Y-1);
        drawCalcPopup(disp, st, true);
        if (plotForm(st->popup)) disp->resetClip();
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
        if (st->popup == POPUP_PLOT_CALC && st->toast_until_ms)
            drawModalToast(disp, st);
        disp->endFrame();
        return;
    }
    if (st->mode == MODE_CALC) {
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
            if (mask == (CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) {
                disp->endFrame();
                disp->beginFrame();
            }
        }
        // Opaque sheets replace history and editor, rather than painting
        // two views and exposing fragments of expressions around the sheet.
        // The next close invalidates both. Never repaint margins on a pan.
        const bool sheet=st->popup!=POPUP_NONE;
        if (sheet && (mask & (CALC_DIRTY_HIST|CALC_DIRTY_ED)) &&
            !(mask==CALC_DIRTY_HIST && st->popup==POPUP_PRETTY))
            disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        const bool hist=mask&CALC_DIRTY_HIST;
        const bool natural=st->natural && ((mask&CALC_DIRTY_ED) || (hist && naturalEditingWide(st)));
        if (!sheet && hist && !natural) drawCalcHistory(disp,st);
        if (!sheet && natural) {
            naturalPaint(disp,st,false,hist);
        } else if (!sheet && (mask & CALC_DIRTY_ED)) {
            disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
            bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
            drawEditorBox(disp, &st->editor, st->ink,
                          CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                          CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                          ed_focused, st->cursor_visible && !st->engine.isBusy());
        }
        if (st->popup != POPUP_NONE && (mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED))) {
            drawCalcPopup(disp, st);
        }
        if (mask & CALC_DIRTY_SOFT) {
            drawSoftkeyBar(disp, st);
        }
    } else if (!(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))) {
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
            if (mask & CALC_DIRTY_SOFT) {
                disp->endFrame();
                disp->beginFrame();
            }
        }
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
    } else {
        double trace_y = NAN;
        const bool graph = st->mode == MODE_PLOT && st->popup == POPUP_NONE;
        const bool soft = (mask & CALC_DIRTY_SOFT) != 0;
        const bool toggle = graph && (mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) == CALC_DIRTY_TRACE_MODE;
        const bool trace_only = toggle || (graph && (mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) == CALC_DIRTY_TRACE);
        drawTopBar(disp, st, &trace_y, trace_only && !(mask & CALC_DIRTY_TOP) && !st->shift);
        if (trace_only) {
            // Flush the header separately, avoiding the rectangle spanning
            // the entire screen width from the header down to the cursor.
            disp->endFrame();
            disp->beginFrame();
            if (toggle || soft) {
                // Keep the softkey and marker writes disjoint, too.
                drawSoftkeyBar(disp, st, toggle && !soft);
                disp->endFrame();
                disp->beginFrame();
            }
        } else if (st->mode == MODE_SYMB) {
            if (st->popup==POPUP_NONE) drawSymbView(disp,st);
            else disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        } else if (st->mode == MODE_TABLE) {
            if (!st->popup) drawTableView(disp, st);
            else disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        } else {
            drawPlotCanvas(disp, st);
        }
        if (st->popup != POPUP_NONE) drawCalcPopup(disp, st);
        else if (st->mode == MODE_PLOT) drawTraceMarker(disp, st, trace_y, trace_only);
        if (!trace_only) drawSoftkeyBar(disp, st);
    }
    if ((mask & CALC_DIRTY_HIST) && st->toast_until_ms &&
        (st->popup != POPUP_NONE || st->mode == MODE_SYMB || st->mode == MODE_TABLE ||
         naturalEditingWide(st))) {
        drawModalToast(disp, st);
    }
    disp->endFrame();

    finishDecisionFrame(st,mask);
}

/* ============================================================================
 * Keymap Translation for Editor Input (Calc Editor & Plot f(x) Editor)
 * ============================================================================ */

// A transient toast is not enough in a data grid: another digit or F5
// could silently store a different number before the next paint.
static void rejectFieldKey(CalcState *st, const char *msg) {
    if (!gridPopup(st->popup)) {
        setToast(st, msg);
        return;
    }
    st->grid.inputError = msg;
    st->grid.errorShown = false;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static bool handleSimpleCellInput(CalcState *st, char *buf, size_t cap, uint32_t key) {
    int alpha = st->alpha;
    if (buf == NULL || cap < 2U) return false;
    bool shifted = st->shift != 0;
    size_t len = strlen(buf);

    if (key == KEY_BACKSPACE) {
        if (shifted) {
            buf[0] = '\0';
            st->shift = 0;
        } else if (len > 0U) {
            buf[len - 1U] = '\0';
        }
        return true;
    }

    if (!shifted && alpha != 0) {
        char ch = mapAlphaChar(key, (alpha == 1));
        if (ch != 0) {
            if (len + 1U >= cap) { rejectFieldKey(st, UI_TR("Field full","输入栏已满")); return true; }
            buf[len] = ch;
            buf[len + 1U] = '\0';
            return true;
        }
    }

    const char *ins = NULL;
    if (shifted) {
        switch (key) {
        case KEY_3:      ins = "pi"; break;
        case KEY_XTPHIN: ins = "e"; break;
        case KEY_X2:     ins = "sqrt("; break;
        case KEY_2:      ins = "i"; break;
        default:         break;
        }
        if (ins != NULL) {
            st->shift = 0;
        } else {
            return false;
        }
    } else {
        switch (key) {
        case KEY_0:              ins = "0"; break;
        case KEY_1:              ins = "1"; break;
        case KEY_2:              ins = "2"; break;
        case KEY_3:              ins = "3"; break;
        case KEY_4:              ins = "4"; break;
        case KEY_5:              ins = "5"; break;
        case KEY_6:              ins = "6"; break;
        case KEY_7:              ins = "7"; break;
        case KEY_8:              ins = "8"; break;
        case KEY_9:              ins = "9"; break;
        case KEY_DOT:            ins = "."; break;
        case KEY_NEGATIVE:       ins = "-"; break;
        case KEY_SUBTRACTION:    ins = "-"; break;
        case KEY_PLUS:           ins = "+"; break;
        case KEY_MULTIPLICATION: ins = "*"; break;
        case KEY_DIVISION:       ins = "/"; break;
        case KEY_ABC:            ins = "/"; break;
        case KEY_X2:
            // As in Calc: append a postfix ^2, never replace the base.
            // A blank cell is not the last result, even when Ans exists.
            if (!gridPopup(st->popup)) return false;
            if (!len || strchr("(+-*/^", buf[len-1])) {
                rejectFieldKey(st, UI_TR("Square needs a value","请先输入值再平方"));
                return true;
            }
            ins = "^2";
            break;
        case KEY_XY:             ins = "^"; break;
        case KEY_LEFTBRACKET:    ins = "("; break;
        case KEY_RIGHTBRACKET:   ins = ")"; break;
        case KEY_XTPHIN:         ins = "x"; break;
        default:                 return false;
        }
    }

    size_t add = strlen(ins);
    if (len + add < cap) {
        memcpy(buf + len, ins, add + 1U);
    } else {
        rejectFieldKey(st, UI_TR("Field full","输入栏已满"));
    }
    return true;
}

/* Returns true if key was handled as text/editing input */
static bool naturalProductBefore(CalcEditor&,int,bool);
static bool insertAlpha(CalcState *st,CalcEditor *ed,char ch,int width) {
    const char text[3]={'*',ch,0};
    const bool implicit=st->natural && ed==&st->editor && st->mode==MODE_CALC &&
        ch!='e' && ch!='E' && ((ch>='a' && ch<='z') || (ch>='A' && ch<='Z')) &&
        naturalProductBefore(*ed,ed->cursor,false);
    return editorInsert(ed,text+(implicit ? 0 : 1),0,width);
}

static bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars,
                            uint32_t key, bool allow_auto_ans) {
    bool shifted = (st->shift != 0);

    if (key == KEY_LEFT) {
        if (shifted) {
            ed->cursor = 0;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            const int target=ed->cursor && ed->buf[ed->cursor-1]==')' ? editorStructureArrow(*ed,-1) : -1;
            editorMoveCursor(ed,target<0 ? -1 : target-ed->cursor,vis_chars);
        }
        return true;
    }
    if (key == KEY_RIGHT) {
        if (shifted) {
            ed->cursor = ed->len;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            const int target=ed->buf[ed->cursor]==',' ? editorStructureArrow(*ed,1) : -1;
            editorMoveCursor(ed,target<0 ? 1 : target-ed->cursor,vis_chars);
        }
        return true;
    }
    if (key == KEY_BACKSPACE) {
        if (shifted) {
            editorClear(ed);
            st->shift = 0;
        } else {
            editorBackspace(ed, vis_chars);
        }
        return true;
    }

    /* Sticky ALPHA mode (when not overridden by one-shot SHIFT) */
    if (!shifted && st->alpha != 0) {
        char ch = mapAlphaChar(key, (st->alpha == 1));
        if (ch != 0) {
            if (!insertAlpha(st,ed,ch,vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            return true;
        }
    }

    const char *ins = NULL;
    int back = 0;
    bool auto_ans = false;

    if (shifted) {
        if (key == KEY_VARS) {
            openCharsPopup(st);
            return true;
        }
        if (key == KEY_MATH) {
            st->shift = 0;
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (key == KEY_4 && ed == &st->editor) {
            openGrid(st, true);
            return true;
        }
        if (key == KEY_7 && ed == &st->editor) {
            openGrid(st, false);
            return true;
        }
        if (key == KEY_0 && ed == &st->editor) {
            openHelpPopup(st);
            return true;
        }
        if (key == KEY_LEFTBRACKET) { /* SHIFT+( = Copy */
            st->shift = 0;
            if (ed->len > 0) {
                copyStrSafe(st->clipboard, sizeof(st->clipboard), ed->buf);
                setToast(st, UI_TR("Copied editor","已复制输入式"));
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, UI_TR("Result too long - use ans","结果太长，请用 ans"));
                } else {
                    copyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, UI_TR("Copied last result","已复制上次结果"));
                }
            } else {
                setToast(st, UI_TR("Nothing to copy","没有可复制的内容"));
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (key == KEY_RIGHTBRACKET) { /* SHIFT+) = Paste */
            st->shift = 0;
            if (st->clipboard[0] != '\0') {
                if (strchr(st->clipboard,'\n') && (!st->natural || ed!=&st->editor || ed->len))
                    setToast(st,UI_TR("Paste equations in empty Natural","请在空白自然输入区粘贴"));
                else if (!editorInsert(ed, st->clipboard, 0, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            } else {
                setToast(st, UI_TR("Clipboard empty","没有可粘贴的内容"));
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (key == KEY_COMMA) { /* SHIFT+, = Mem */
            st->shift = 0;
            uint32_t used_kb = getHeapAllocateSize() / 1024U;
            uint32_t tot_kb = (uint32_t)(getTotalHeapCapacity() / 1024U);
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("RAM free: %lu/%lu KB","可用内存：%lu/%lu KB"),
                     (unsigned long)free_kb, (unsigned long)tot_kb);
            setToast(st, st->scratch);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }

        switch (key) {
        case KEY_X2:             ins = "sqrt()";      back = 1; break;
        case KEY_XY:             ins = "^(1/)";       back = 1; break;
        case KEY_SIN:            ins = "asin()";      back = 1; break;
        case KEY_COS:            ins = "acos()";      back = 1; break;
        case KEY_TAN:            ins = "atan()";      back = 1; break;
        case KEY_LN:             ins = "exp()";       back = 1; break;
        case KEY_LOG:            ins = "10^()";       back = 1; break;
        case KEY_XTPHIN:         ins = "e";           break;
        case KEY_ABC:            ins = "*pi/180";     break;
        case KEY_NEGATIVE:       ins = "abs()";       back = 1; break;
        case KEY_DOT:            ins = "=";           break;
        case KEY_PLUS:           ins = kSumTemplate; back = kSumCursorBack; break;
        case KEY_SUBTRACTION:    ins = kPolarAngle;    break;
        case KEY_MULTIPLICATION: ins = "!";           break;
        case KEY_DIVISION:       ins = "^(-1)";       break;
        case KEY_1:              ins = ":=";          break;
        case KEY_2:              ins = "i";           break;
        case KEY_3:              ins = "pi";          break;
        case KEY_5:              ins = "[";           break;
        case KEY_6:              ins = "]";           break;
        case KEY_8:              ins = "{";           break;
        case KEY_9:              ins = "}";           break;
        case KEY_ENTER:          ins = "ans";         break;
        default:                 break;
        }
        if (ins != NULL) {
            st->shift = 0;
            if (!editorType(ed, ins, back, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            return true;
        }
        return false;
    }

    if (key == KEY_ABC && ed == &st->editor && ed->len == 0 && allow_auto_ans) {
        handleResultView(st);
        return true;
    }

    switch (key) {
    case KEY_0:              ins = "0"; break;
    case KEY_1:              ins = "1"; break;
    case KEY_2:              ins = "2"; break;
    case KEY_3:              ins = "3"; break;
    case KEY_4:              ins = "4"; break;
    case KEY_5:              ins = "5"; break;
    case KEY_6:              ins = "6"; break;
    case KEY_7:              ins = "7"; break;
    case KEY_8:              ins = "8"; break;
    case KEY_9:              ins = "9"; break;
    case KEY_DOT:            ins = "."; break;
    case KEY_COMMA:          ins = ","; break;
    case KEY_LEFTBRACKET:    ins = "("; break;
    case KEY_RIGHTBRACKET:   ins = ")"; break;
    case KEY_PLUS:           ins = "+"; auto_ans = true; break;
    case KEY_SUBTRACTION:    ins = "-"; auto_ans = true; break;
    case KEY_MULTIPLICATION: ins = "*"; auto_ans = true; break;
    case KEY_DIVISION:       ins = "/"; auto_ans = true; break;
    case KEY_ABC:            ins = "/"; break;
    case KEY_X2:             ins = "^2"; auto_ans = true; break;
    case KEY_XY:             ins = "^";  auto_ans = true; break;
    case KEY_SIN:            ins = "sin()";   back = 1; break;
    case KEY_COS:            ins = "cos()";   back = 1; break;
    case KEY_TAN:            ins = "tan()";   back = 1; break;
    case KEY_LN:             ins = "ln()";    back = 1; break;
    case KEY_LOG:            ins = "log10()"; back = 1; break;
    case KEY_XTPHIN:         ins = "x"; break;
    case KEY_NEGATIVE:       ins = "-"; break;
    default:                 return false;
    }

    if (auto_ans && allow_auto_ans && ed->len == 0 && st->engine.hasAnswer()) {
        editorInsert(ed, "ans", 0, vis_chars);
    }
    if (!editorType(ed, ins, back, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
    return true;
}

/* ============================================================================
 * Popup Action & Key Handling
 * ============================================================================ */

static void applyTemplatePopup(CalcState *st, int idx) {
    const CalcTemplateItem *items =
        (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    if (idx < 0 || idx >= count) return;

    int vis_chars = CALC_ED_VIS_CHARS;
    CalcEditor *ed = activeEditor(st, &vis_chars);
    closePopup(st);
    st->hist_focus = -1;
    if (!editorInsert(ed, items[idx].text, items[idx].cursor_back, vis_chars,true))
        setToast(st, UI_TR("Editor full","编辑区已满"));
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void applyMenuAction(CalcState *st, int idx) {
    if ((idx == 7 || idx == 8) && st->popup != POPUP_CONFIRM) {
        st->popup = POPUP_CONFIRM;
        st->popup_sel = idx;
        st->var_gate=0;
        st->toast_until_ms=0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    closePopup(st);
    switch (idx) {
    case 0: /* CAS Catalog */
        openCatalogPopup(st);
        return;
    case 1: /* Variables (VARS) */
        openVarsPopup(st);
        return;
    case 2: /* Matrix Editor */
        openGrid(st, true);
        return;
    case 3: /* List Editor */
        openGrid(st, false);
        return;
    case 4: /* Plot f1..f4 (SYMB) */
        enterSymbMode(st);
        return;
    case 5: /* 2D Math View */
        openPrettyPopup(st, (st->hist_focus >= 0) ? st->hist_focus : (st->hist_count - 1));
        return;
    case 6: /* Modes */
        openModesPopup(st);
        return;
    case 7: /* Clear History */
        st->hist.clear();
        st->hist_count = 0;
        st->hist_focus = -1;
        st->hist_scroll = 0;
        st->hist_hscroll = 0;
        st->history_dirty = true;
        setToast(st, UI_TR("History cleared","已清空历史"));
        break;
    case 8: /* Restart CAS */
        if (st->engine.isBusy()) {
            setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        } else if (st->engine.beginReset()) {
            retireResultView(st);
            st->reset_pending = true;
            setToast(st, UI_TR("Resetting CAS...","正在重启 CAS…"));
        } else setToast(st, UI_TR("CAS not ready","CAS 未启动完成"));
        break;
    default:
        break;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static int keyToDigitIndex(uint32_t key) {
    switch (key) {
    case KEY_1: return 0;
    case KEY_2: return 1;
    case KEY_3: return 2;
    case KEY_4: return 3;
    case KEY_5: return 4;
    case KEY_6: return 5;
    case KEY_7: return 6;
    case KEY_8: return 7;
    case KEY_9: return 8;
    case KEY_0: return 9;
    default:    return -1;
    }
}

static void useGrid(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    const char *op = g.matrix ? kMatOpPrefix[ed.op] : kListOpPrefix[ed.op];
    char name[3], expr[24];
    g.name(name);
    snprintf(expr, sizeof(expr), "%s%s%s", op, name, *op ? ")" : "");
    if (key == KEY_F4 && st->editor.len + strlen(expr) >= sizeof(st->editor.buf)) {
        setToast(st, UI_TR("Editor full","编辑区已满"));
        return;
    }
    if (ed.editing && (ed.dirty || !g.sizes[g.slot])) {
        ed.after_save = key;
        requestGrid(st, GRID_SAVE);
        return;
    }
    if (!g.sizes[g.slot]) { setToast(st, UI_TR("Empty slot","此槽为空")); return; }
    if (key == KEY_F4) {
        if (!editorInsert(&st->editor, expr, 0, CALC_ED_VIS_CHARS)) {
            setToast(st, UI_TR("Editor full","编辑区已满"));
            return;
        }
    } else if (!startEval(st, expr, st->approx_mode)) return;
    // Restore the requested background view when opening a catalog.
    returnToCalc(st);
}

static bool finishGrid(CalcState *st) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    ed.pending = false;
    st->dirty_mask = CALC_DIRTY_FULL;
    refreshIndicators(st, false);
    if (g.cmd == GRID_STATS && g.error != GRID_RESTORE_FAILED && g.error != GRID_CANCELLED) {
        if (g.error == GRID_OK) {
            memcpy(&ed.report, g.cells, sizeof(ed.report)); // unaligned mailbox
            ed.point = 0;
            ed.stats = ed.report.ySlot ? STAT_FIT : STAT_X;
            st->toast_until_ms = 0;
        } else {
            if (g.error == GRID_LENGTH)
                snprintf(st->scratch, sizeof(st->scratch), UI_TR("L%d: need same length as L%d","L%d 需与 L%d 等长"), g.cols, g.slot+1);
            else if (g.error == GRID_BAD_SHAPE)
                snprintf(st->scratch, sizeof(st->scratch), UI_TR("L%d: need 1-24 numbers","L%d 需含 1-24 个数"), g.cols);
            else
                snprintf(st->scratch,sizeof(st->scratch),g.error==GRID_PRECISION ?
                         UI_TR("L%d[%d]: outside precision","L%d[%d] 超出精度") :
                         UI_TR("L%d[%d]: need a finite real","L%d[%d] 需有限实数"),g.cols,g.rows);
            setToast(st, st->scratch);
        }
        return false;
    }
    if (g.error != GRID_OK) {
        ed.after_save = 0;
        if (g.cmd == GRID_INDEX) closePopup(st);
        setToast(st, g.error == GRID_RESTORE_FAILED ? UI_TR("VARS read failed - reopen Calc","变量读取失败，请重新打开") :
                     g.error == GRID_SLOT_LIMIT ? UI_TR("M/L too large - simplify or clear","M/L 太大，请简化或清空") :
                     g.error == GRID_NO_MEMORY ? UI_TR("Low memory - not saved","内存不足，未保存") :
                     g.error == GRID_IO ? UI_TR("Save failed - check storage","保存失败，检查存储") :
                     g.error == GRID_CANCELLED ? UI_TR("Cancelled","已取消") :
                     g.error == GRID_BAD_SHAPE ? UI_TR("Cannot edit - use VARS","无法编辑，请用 VARS") :
                     g.error == GRID_TOO_LONG ? UI_TR("Cell result too large","单元格结果过大") : UI_TR("Check cell values","请检查单元格数值"));
        return false;
    }
    st->toast_until_ms = 0;
    if (g.cmd == GRID_READ) {
        ed.editing = true;
        ed.r = ed.c = ed.scroll = 0;
    }
    if (g.cmd != GRID_SAVE && g.cmd != GRID_CLEAR) return false;
    ed.dirty = ed.editing = false;
    if (g.cmd == GRID_SAVE && ed.after_save) {
        const uint32_t key = ed.after_save;
        ed.after_save = 0;
        useGrid(st, key);
    } else {
        snprintf(st->scratch,sizeof(st->scratch),g.cmd==GRID_SAVE ?
                 UI_TR("%c%d saved","%c%d 已保存") : UI_TR("%c%d cleared","%c%d 已清空"),
                 g.matrix ? 'M' : 'L',g.slot+1);
        setToast(st, st->scratch);
    }
    return true;
}

static void markPopupMove(CalcState *st, int old_focus, int old_scroll = 0) {
    if (!(st->dirty_mask & CALC_DIRTY_POPUP)) {
        st->old_focus = old_focus;
        st->old_scroll = old_scroll;
    }
    st->dirty_mask |= CALC_DIRTY_POPUP;
}

static __attribute__((noinline)) void meanTestKey(CalcState *st,uint32_t key) {
    auto &ed=st->grid;
    auto &f=ed.test;
    st->dirty_mask=CALC_DIRTY_FULL;
    st->toast_until_ms=0;
    if (key==KEY_F6) { f.active=false;return; }
    if (st->shift && key==KEY_LEFTBRACKET){
        if (!f.result){copyUiValue(st,f.nullMean,UI_TR("Copied null mean","已复制原假设均值"));return;}
        key=KEY_F4; // same clipboard action as the existing p softkey
    }
    if (f.result) {
        if (key==KEY_F1) { f.result=false;return; }
        if (key==KEY_F3 || key==KEY_F4 || key==KEY_F5) {
            const double ci[]={f.low,f.high};
            const bool ok=key==KEY_F5 ? transfer::numbers(st->clipboard,ci,2) :
                          transfer::number(st->clipboard,key==KEY_F3?f.t:f.p);
            setToast(st,ok?UI_TR("Copied. Shift + ) to paste","已复制，SH+) 粘贴"):UI_TR("Outside Calc range","超出计算范围"));
            return;
        }
        if (key!=KEY_F2) return;
        f.next();
    } else if (key==KEY_F1) {f.next();return;}
    else if (key==KEY_F2 || key==KEY_F4 || (st->shift && key==KEY_RIGHTBRACKET)) {
        const auto r=transfer::field(key==KEY_F4?lastCard(st):st->clipboard,f.nullMean);
        if (r>=transfer::Read::ExactText) f.fresh=true;
        setToast(st,transfer::feedback(r,ui_language_zh));
        return;
    } else if (key==KEY_F3) {f.nullMean[0]=0;f.fresh=true;return;}
    else if (key!=KEY_F5 && key!=KEY_ENTER) {
        const auto e=study::decimal(f.nullMean,f.fresh,key);
        if (e!=study::Error::None) setToast(st,e==study::Error::Full?UI_TR("Field full","输入栏已满"):UI_TR("Check number","请检查数值"));
        return;
    }
    if (const char *issue=f.run(ed.report,secondColumn(ed),pathStop)) setToast(st,issue);
}

static __attribute__((noinline)) void statsTransfer(CalcState *st,int k) {
    auto &ed=st->grid;
    const auto &s=ed.report;
    const bool second=secondColumn(ed);
    bool ok=false;
    st->dirty_mask=CALC_DIRTY_FULL;
    st->toast_until_ms=0;
    if (ed.stats==STAT_FIT || stats_view::isPlot(ed.stats)) {
        if (k<=3) ok=transfer::number(st->clipboard,k==1?s.slope:k==2?s.intercept:s.r);
        else if (k==4) {
            ok=transfer::line(st->clipboard,s);
            if (ok) {setToast(st,UI_TR("Line copied. Paste in SYMB or Calc","已复制该行，在 SYMB 或 Calc 粘贴"));return;}
        } else if (ed.stats==STAT_GRAPH && ed.point<s.n)
            ok=transfer::numbers(st->clipboard,s.pair[ed.point],2);
        else return;
    } else {
        const auto &col=second?s.y:s.x;
        if (k<=3) ok=transfer::number(st->clipboard,k==1?col.mean:k==2?col.population:col.sample);
        else if (k==4) {
            calc_stats::Box box;
            if (calc_stats::box(s,second,box) && !box.belowRange) {
                const double five[]={col.low,box.value[0],box.value[1],box.value[2],col.high};
                ok=transfer::numbers(st->clipboard,five,5);
            }
        } else {
            if (const char *issue=study::MeanTest::unavailable(col,s.n)) setToast(st,issue);
            else {
                ed.test=study::MeanTest{};
                strcpy(ed.test.nullMean,"0");
                ed.test.active=ed.test.fresh=true;
                st->alpha=0;
            }
            return;
        }
    }
    setToast(st,ok?UI_TR("Copied. Shift + ) to paste","已复制，SH+) 粘贴"):UI_TR("Undefined or outside range","无定义或超出范围"));
}

// NUM from the catalog never consumes a mutable editor draft. 1..9 select Y
// directly; cycling visits compatible partners without silently dropping rows.
static void statsKey(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    if (ed.test.active) {meanTestKey(st,key);return;}
    if (ed.stats && st->shift) {
        if (key==KEY_LEFTBRACKET){
            statsTransfer(st,ed.stats==STAT_GRAPH ? 5 : 1);
            return;
        }
        if (key==KEY_RIGHTBRACKET){setToast(st,UI_TR("Paste in Calc or an empty cell","请在 Calc 或空单元格粘贴"));return;}
        const int k=study::soft(key);
        if (k && k<6) {statsTransfer(st,k);return;}
    }
    if (stats_view::move(key,ed.report,ed.stats,ed.point,ed.trace)) {
        // Repeated arrows before a paint still refer to the first saved
        // outline. A pending page change, background or toast wins.
        if (!st->toast_until_ms && ed.trace.valid)
            st->dirty_mask |= CALC_DIRTY_POPUP;
        else {
            st->toast_until_ms = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    const int digit = keyToDigitIndex(key);
    int y = -1;
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (key == KEY_F6) ed.stats = STAT_OFF;
    else if (!ed.stats) y = 0;
    else if (digit >= 0 && digit < 9) y = digit+1;
    else if (key == KEY_F5) {
        const int from = ed.report.ySlot ? ed.report.ySlot-1 : ed.data.slot;
        for (int i=1; i<=9; ++i) {
            const int slot = (from+i)%9;
            if (slot != ed.data.slot && ed.data.sizes[slot] == ed.report.n) {
                y = slot + 1;
                break;
            }
        }
        if (y < 0) setToast(st, UI_TR("Need another list of same length","需要另一个等长列表"));
    } else ed.stats = stats_view::select(key,ed.stats,ed.report.ySlot);
    if (y >= 0) {
        ed.data.cols = y;
        requestGrid(st, GRID_STATS);
    }
}

static bool gridDecision(CalcState *st, uint32_t key, bool repeat) {
    GridEditor &ed = st->grid;
    if (ed.decisionGate == GRID_RETURNING) return true;
    if (ed.confirm != GRID_PROMPT_DELETE) return false;
    if (repeat) return true;
    const bool yes = key == KEY_F5 || key == KEY_ENTER;
    const bool leave = key == KEY_HOME || key == KEY_APPS;
    if (yes) {
        if (!(ed.decisionGate & GRID_ARMED) ||
            (ed.decisionGate & (key == KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER))) return true;
    } else if (!leave && key != KEY_F6 && key != KEY_ON) return true;

    // A second event in this burst must not evaluate the catalog, save
    // the restored draft, or turn a cancelled question into another one.
    ed.confirm = GRID_PROMPT_NONE;
    ed.decisionGate = GRID_RETURNING;
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (yes) {
        if (ed.editing) ed.dirty = ed.editing = false;
        else requestGrid(st, GRID_CLEAR);
    } else if (leave && ed.dirty) setToast(st, UI_TR("F5: Save    F6: Back","F5 保存 F6 返回"));
    return true;
}

static void gridKey(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    if (ed.pending) return;
    if (!ed.editing && !ed.confirm && !ed.stats &&
        (ed.ops.active || (key==KEY_MATH && !st->shift))) {
        if (!slotOperationKey(st,key)) return;
        key=KEY_F1; // existing slot editor incl. read, save and confirmation
    }
    if (!g.matrix && !ed.editing && !ed.confirm && (ed.stats || key == KEY_NUM)) {
        statsKey(st, key);
        return;
    }
    const bool advance = ed.editing && key == KEY_ENTER && (g.matrix || ed.r + 1 < g.rows);
    const bool move = advance || key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN;
    // Once the unsaved marker is visible, typing affects only one cell.
    // A queued move may have changed a different cell in the same frame.
    const bool cell_edit = ed.editing && ed.dirty && !(st->dirty_mask & CALC_DIRTY_POPUP) &&
        key != KEY_F1 && key != KEY_F2 && key != KEY_F3 && key != KEY_F4 &&
        key != KEY_F5 && key != KEY_F6 && key != KEY_ENTER;
    // A single empty tail changes the length label, scrolling window
    // and selection. Existing cell contents and the plot below are intact.
    const bool append = ed.editing && !g.matrix && !st->shift && !st->dirty_mask &&
        (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1));
    if ((move || cell_edit || append) && !ed.confirm && !st->toast_until_ms)
        markPopupMove(st, !ed.editing ? g.slot : g.matrix ? 5*ed.r + ed.c : ed.r, ed.scroll);
    else st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (ed.confirm == GRID_PROMPT_OMIT) {
        // ENTER normally advances. Never accept a second queued F5 until
        // the prompt has been presented between the two keypresses.
        if (key == KEY_F5 && ed.omit_shown) {
            ed.confirm = GRID_PROMPT_NONE;
            requestGrid(st, GRID_SAVE, true);
        } else if (key == KEY_F6 || key == KEY_ENTER) {
            ed.confirm = GRID_PROMPT_NONE;
            ed.after_save = 0;
        }
        return;
    }
    if (ed.confirm) return;  // destructive choices belong to gridDecision
    if (st->shift && !ed.editing && (key==KEY_F1 || key==KEY_F2 || key==KEY_RIGHTBRACKET)) {
        const char *src=key==KEY_F2 ? lastCard(st) : st->clipboard;
        if (g.sizes[g.slot]) setToast(st,UI_TR("Select an empty slot first","请先选一个空位"));
        else if (!*src) setToast(st,UI_TR("Nothing to import","没有可读取的内容"));
        else if (!transfer::grid(src,g))
            setToast(st,g.matrix?UI_TR("Need numeric matrix up to 5 x 5","需至多 5 x 5 的数值矩阵"):UI_TR("Need list of 1-24 numbers","需含 1-24 个数的列表"));
        else {
            ed.r=ed.c=ed.scroll=ed.op=0;
            ed.editing=ed.dirty=true;
            ed.after_save=0;
            st->alpha=0;
            setToast(st,UI_TR("Draft from text. F5 saves","已读取文本，按 F5 保存"));
        }
        return;
    }
    if (st->shift && ed.editing && key==KEY_LEFTBRACKET){
        copyUiValue(st,g.cell(ed.r,ed.c),UI_TR("Cell copied. Shift + ) to paste","已复制单元格，SH+) 粘贴"));
        return;
    }
    if (st->shift && ed.editing && key==KEY_RIGHTBRACKET) {
        char *cell=g.cell(ed.r,ed.c),token[26];
        st->dirty_mask=CALC_DIRTY_FULL;
        double value;
        if (*cell) rejectFieldKey(st,UI_TR("Clear cell: SH+BS","SH+BS 清空此格"));
        else if (!transfer::scalar(st->clipboard,strlen(st->clipboard),token,value))
            rejectFieldKey(st,UI_TR("Need number or fraction","请输入数值或分数"));
        else { strcpy(cell,token);ed.dirty=true; }
        return;
    }
    if (key == KEY_F6) {
        if (!ed.editing) closePopup(st);
        else if (ed.dirty) ed.confirm = GRID_PROMPT_DELETE;
        else ed.editing = false;
        return;
    }
    if (key == KEY_F3) {
        ed.op = (ed.op + 1) % (g.matrix ? MAT_OP_COUNT : LIST_OP_COUNT);
        return;
    }
    if (key == KEY_F4 || (key == KEY_F5 && (!ed.editing || st->shift))) {
        useGrid(st, key);
        return;
    }
    if (!ed.editing) {
        int digit = keyToDigitIndex(key);
        bool direct = digit >= 0 && digit < 9;
        if (direct) g.slot = digit;
        if (key == KEY_LEFT) g.slot = (g.slot+8)%9;
        if (key == KEY_RIGHT) g.slot = (g.slot+1)%9;
        if (key == KEY_UP) g.slot = (g.slot+6)%9;
        if (key == KEY_DOWN) g.slot = (g.slot+3)%9;
        st->last_slot[g.matrix] = g.slot;
        if (key == KEY_F2 || key == KEY_BACKSPACE) {
            if (g.sizes[g.slot]) ed.confirm = GRID_PROMPT_DELETE;
            else setToast(st, UI_TR("Empty slot","此槽为空"));
        } else if (direct || key == KEY_ENTER || key == KEY_F1) {
            if (g.sizes[g.slot] == 255) setToast(st, UI_TR("Cannot edit - use VARS","无法编辑，请用 VARS"));
            else if (g.sizes[g.slot]) requestGrid(st, GRID_READ);
            else {
                memset(g.cells, 0, sizeof(g.cells));
                g.rows = g.cols = g.matrix ? 2 : 1;
                ed.editing = true;
                ed.r = ed.c = ed.scroll = 0;
            }
        }
        return;
    }
    if (key == KEY_F5) {
        ed.after_save = 0;
        if (ed.dirty || !g.sizes[g.slot]) requestGrid(st, GRID_SAVE);
        else ed.editing = false;
        return;
    }
    if (g.matrix && (key == KEY_F1 || key == KEY_F2)) {
        uint8_t &n = key == KEY_F1 ? g.rows : g.cols;
        if (st->shift ? n == 1 : n == 5) {
            setToast(st, st->shift ? UI_TR("Minimum 1","至少保留一项") : UI_TR("Max 5 - SHIFT to shrink","最多 5 项，SH 删减"));
            return;
        }
        if (st->shift) {
            // Cropping removes cells from the draft. Expanding later in
            // the same edit must not silently resurrect their old values.
            --n;
            if (key == KEY_F1) {
                for (int col = 0; col < g.cols; ++col) g.cell(n, col)[0] = 0;
            } else {
                for (int row = 0; row < g.rows; ++row) g.cell(row, n)[0] = 0;
            }
        } else ++n;
        if (ed.r >= g.rows) ed.r = g.rows - 1;
        if (ed.c >= g.cols) ed.c = g.cols - 1;
        ed.dirty = true;
    } else if (!g.matrix && (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1))) {
        if (g.rows == 24) { setToast(st, UI_TR("Max 24 items","最多 24 项")); return; }
        if (key == KEY_F1 && st->shift) {
            memmove(g.cells[ed.r+1], g.cells[ed.r], (g.rows-ed.r)*sizeof(g.cells[0]));
            ++g.rows;
            g.cells[ed.r][0] = 0;
            ed.dirty = true;
        } else {
            g.cells[g.rows][0] = 0;
            ed.r = g.rows++;
        }
    } else if (!g.matrix && key == KEY_F2) {
        if (g.rows > 1) {
            --g.rows;
            memmove(g.cells[ed.r], g.cells[ed.r+1], (g.rows-ed.r)*sizeof(g.cells[0]));
            if (ed.r == g.rows) --ed.r;
            if (ed.scroll && ed.scroll+5 > g.rows) --ed.scroll;
        } else g.cells[0][0] = 0;
        ed.dirty = true;
    } else if (key == KEY_ENTER) {
        if (++ed.c >= g.cols) { ed.c = 0; ed.r = (ed.r+1)%g.rows; }
    } else if (st->shift && key == KEY_UP) ed.r = 0;
    else if (st->shift && key == KEY_DOWN) ed.r = g.rows-1;
    else if (!g.matrix && (key == KEY_LEFT || key == KEY_RIGHT)) {
        const int step = key == KEY_RIGHT ? 5 : -5;
        ed.r += step;
        if (ed.r < 0) ed.r = 0;
        if (ed.r >= g.rows) ed.r = g.rows-1;
        ed.scroll += step;
        if (ed.scroll > g.rows-5) ed.scroll = g.rows-5;
        if (ed.scroll < 0) ed.scroll = 0;
    } else if (key == KEY_RIGHT) ed.c = (ed.c+1)%g.cols;
    else if (key == KEY_LEFT) ed.c = (ed.c+g.cols-1)%g.cols;
    else if (key == KEY_UP) ed.r = (ed.r+g.rows-1)%g.rows;
    else if (key == KEY_DOWN) ed.r = (ed.r+1)%g.rows;
    else {
        char *cell = g.cell(ed.r, ed.c);
        size_t before = strlen(cell);
        if (handleSimpleCellInput(st, cell, sizeof(g.cells[0]), key)) {
            if (strlen(cell) != before) ed.dirty = true;
        } else if (key == KEY_SIN || key == KEY_COS || key == KEY_TAN ||
                   key == KEY_LN || key == KEY_LOG || key == KEY_COMMA ||
                   (st->shift && (key == KEY_XY || key == KEY_NEGATIVE || key == KEY_ABC ||
                    key == KEY_PLUS || key == KEY_SUBTRACTION || key == KEY_MULTIPLICATION ||
                    key == KEY_DIVISION || key == KEY_DOT || keyToDigitIndex(key) >= 0))) {
            // ALPHA mappings and supported SHIFT functions were handled above.
            rejectFieldKey(st, UI_TR("Not supported in cells","单元格不支持此操作"));
        }
    }
    revealGridRow(ed);
}

static void switchSymbToPlot(CalcState *st);

static void insertTableX(CalcState *st) {
    if (!canInsertTableX(st)) {
        setToast(st,st->editor.wrap ? UI_TR("Finish Wrap first","请先结束选区") :
                                     UI_TR("Wait for calculation","请等待计算"));
        return;
    }
    const double x=tableX(st);
    char token[32],operand[36];
    if (!transfer::literal(x,token)) {setToast(st,UI_TR("Cannot insert this x","无法插入这个 x 值")); return;}
    if (token[0]=='-') snprintf(operand,sizeof operand,"(%s)",token);
    else strcpy(operand,token);
    if (strlen(operand)+st->editor.len>=sizeof(st->editor.buf) ||
        !editorInsert(&st->editor,operand,0,CALC_ED_VIS_CHARS)) {
        setToast(st,UI_TR("Editor full","编辑区已满")); return;
    }
    returnToCalc(st);
    return;
}

static void movePicker(CalcState *st,int next,int scroll=0) {
    const bool catalog=st->popup==POPUP_CATALOG;
    if (next==st->popup_sel && (!catalog || scroll==st->cat_scroll)) return;
    if (st->toast_until_ms || (st->dirty_mask & ~(CALC_DIRTY_POPUP|CALC_DIRTY_TOP)))
        st->dirty_mask=CALC_DIRTY_FULL;
    else markPopupMove(st,st->popup_sel,catalog ? st->cat_scroll : 0);
    st->popup_sel=next;
    if (catalog) st->cat_scroll=scroll;
}

// Nothing in the graph raster depends on Trace vs Pan, even the legend
// retains the selected slot. Reuse only a clean, fully settled view and
// the marker's saved background. Never hide a queued full redraw.
static void markTraceMode(CalcState *st) {
    if (canOverlayPlot(st) && !st->plot_autofit_pending &&
        !st->plot_autocenter_pending && !st->follow_root) {
        st->dirty_mask |= CALC_DIRTY_TRACE_MODE;
        // This also covers a live d/dx -> PAN, or PAN -> d/dx.
        if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
    } else st->dirty_mask = CALC_DIRTY_FULL;
}

static void jumpPlotX(CalcState *st, double x) {
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = 0.5*(st->plot_x_max - st->plot_x_min);
    if (!isfinite(x) || (outside && !usableAxis(x-half, x+half))) {
        setToast(st, UI_TR("X needs a wider window","需要更宽的 x 范围"));
        return;
    }
    if (st->popup == POPUP_JUMP_X) closePopup(st);
    if (!st->plot_trace_mode && !outside) markTraceMode(st);
    else if (!st->plot_trace_mode || st->toast_until_ms || st->plot_pending ||
             st->plot_compile_queue || st->engine.isBusy()) st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (outside) {
        st->plot_x_min = x-half;
        st->plot_x_max = x+half;
        resamplePlot(st);
    }
    plotJumpTraceToX(st,x);
    st->dirty_mask |= CALC_DIRTY_TRACE;
}

// This modal shares scratch with the grid and VARS. Do not open it until
// any in-flight mailbox reply that can touch those bytes has been consumed.
static void openRecurrence(CalcState *st) {
    if (st->engine.isBusy() || !st->engine.isReady() || st->eval_pending ||
        st->vars_pending || st->purge_pending || st->reset_pending) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));
        return;
    }
    const CalcEditor &ed=st->editor;
    const int at=ed.cursor;
    if (editorInString(ed.buf,at) || (at && !strchr("([{,=+-*/^",ed.buf[at-1])) ||
        (at<ed.len && !strchr(")]},=+-*/^",ed.buf[at]))) {
        setToast(st,UI_TR("rsolve: place cursor in a free field","rsolve: 请将光标移到空参数"));
        return;
    }
    new (&st->rec) calc_rec::Form{};
    st->rec.second=true;
    for (int i=0;i<calc_rec::Count;++i)
        st->rec.cells[i][0]=i==calc_rec::C ? '0' : '1';
    st->popup=POPUP_RECURRENCE;
    st->popup_sel=0;
    st->rec.savedAlpha=st->alpha;
    if (st->alpha) st->dirty_mask|=CALC_DIRTY_TOP;
    st->alpha=0;
    st->rec.dirty=calc_rec::Form::Layout;
    invalidateModalBody(st);
    st->toast_until_ms=0;
    st->dirty_mask|=CALC_DIRTY_SOFT;
}

static void recurrenceKey(CalcState *st,uint32_t key) {
    using namespace calc_rec;
    Form &f=st->rec;
    int &pos=st->popup_sel;
    if (f.blocked) {
        // Never turn a mistyped "2*3" into 23. Acknowledge the rejected
        // key without deleting the preceding digit, or clear the field.
        if (key!=KEY_BACKSPACE && key!=KEY_F4) return;
        f.blocked=false;
        f.error=nullptr;
        f.dirty|=Form::Footer;
        invalidateModalBody(st);
        if (key==KEY_BACKSPACE && !st->shift) return;
    }
    if (key==KEY_F2 && !f.second) return;
    if (key==KEY_F1 || key==KEY_F2) {
        if (key==KEY_F1) f.second=!f.second;
        else f.startZero=!f.startZero;
        if (!f.visible(pos)) pos=pos==B ? A : First;
        f.editing=false;
        f.error=nullptr;
        f.dirty=Form::Layout;
        invalidateModalBody(st);
        st->dirty_mask|=CALC_DIRTY_SOFT;
        return;
    }

    const int old=pos;
    const char *error=nullptr;
    if (key==KEY_F5 || key==KEY_ENTER) {
        int bad=pos;
        if ((error=compose(f,bad,st->scratch,sizeof(st->scratch)))) {
            pos=bad;
            f.editing=false;
        } else if (!editorInsert(&st->editor,st->scratch,2,CALC_ED_VIS_CHARS)) {
            error=UI_TR("Editor full. F6 to keep original","编辑区满，F6 保留原式");
        } else {
            closePopup(st);
            resetCursorBlink(st);
            return; // Insert only. A separate ENTER submits the ordinary text.
        }
    } else if (key==KEY_UP || key==KEY_LEFT || key==KEY_DOWN || key==KEY_RIGHT) {
        const int step=key==KEY_UP || key==KEY_LEFT ? Count-1 : 1;
        do { pos=(pos+step)%Count; } while (!f.visible(pos));
        f.editing=false;
    } else {
        char *s=f.cells[pos];
        const size_t n=strlen(s);
        if (key==KEY_F4 || (key==KEY_BACKSPACE && st->shift)) *s=0;
        else if (key==KEY_BACKSPACE) { if (n) s[n-1]=0; }
        else if (key!=KEY_F3) {
            const int digit=keyToDigitIndex(key);
            const char ch=digit>=0 ? '0'+(digit+1)%10 :
                key==KEY_NEGATIVE || key==KEY_SUBTRACTION ? '-' :
                key==KEY_DIVISION || key==KEY_ABC ? '/' : key==KEY_DOT ? '.' : 0;
            if (!ch || st->shift) {
                f.blocked=true;
                f.error=UI_TR("Use digits, (-), /. BS to continue","输入数字、负号或 /，BS 继续");
                f.dirty|=Form::Footer;
                invalidateModalBody(st);
                return;
            }
            const size_t end=f.editing ? n : 0;
            if (end+1<sizeof(f.cells[0])) {
                s[end]=ch;
                s[end+1]=0;
            } else error=UI_TR("Field full. BS to correct","输入栏已满，BS 修改");
        }
        f.editing=true;
    }
    if (error!=f.error) f.dirty|=Form::Footer;
    f.error=error;
    f.dirty|=(1u<<old)|(1u<<pos);
    invalidateModalBody(st);
}

// Find uses the text before the cursor so a pending ')' after sin( does
// not become part of the query. Neither the draft nor any answer is copied.
static void findHistoryInput(CalcState *st) {
    const auto &ed=st->editor;
    if (st->popup==POPUP_MENU) closePopup(st);
    if (ed.cursor<=0 || ed.cursor>ed.len || ed.wrap) return;
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st,UI_TR("Find: wait for calculation","Find: 请等待计算"));
        return;
    }
    if (!st->hist_count) {
        setToast(st,st->history_read_failed ? UI_TR("History read failed - session only","历史读取失败，仅本次") :
                 UI_TR("Find: history empty","Find: 历史为空"));
        return;
    }
    const int previous=st->hist_focus;
    const int i=st->hist.findInput(st->hist_count,previous,ed.buf,ed.cursor,
                                   st->scratch,sizeof(st->scratch));
    if (i<0 || i==previous) {
        setToast(st,i<0 ? UI_TR("Find: no input match","Find: 未找到匹配输入") : UI_TR("Find: only match","Find: 仅此一项匹配"));
        return;
    }
    if (st->toast_until_ms && !strncmp(st->toast_msg+(st->toast_msg[0]==UI_UTF8_MARK[0]),"Find:",5)) st->toast_until_ms=0;
    st->hist_focus=i;
    st->hist_hscroll=0;
    histEnsureVisible(st);
    st->dirty_mask|=previous<0 ? CALC_DIRTY_FULL : CALC_DIRTY_HIST | CALC_DIRTY_SOFT;
}

static void toggleAlphaPreference(CalcState *st) {
    st->quick_alpha=!st->quick_alpha;
    config_set_calc_alpha_once(st->quick_alpha);
    st->alpha=0;
    refreshIndicators(st,false);
}

static void handlePopupKey(CalcState *st, uint32_t key) {
    if (gridPopup(st->popup)) {
        gridKey(st, key);
        return;
    }
    if (key == KEY_F6) {
        closePopup(st);
        return;
    }

    if (st->popup == POPUP_EQUATION) {
        const auto info=calc_eq::analyze(st->editor.buf);
        const unsigned count=equationChoices(info), n=count+1+equationCanAdd(st,info);
        const int digit=keyToDigitIndex(key);
        if (key==KEY_ON || key==KEY_LEFT) closePopup(st);
        else if (key==KEY_UP || key==KEY_DOWN) {
            movePicker(st,st->shift ? (key==KEY_UP ? 0 : n-1) :
                (st->popup_sel+n+(key==KEY_UP ? -1 : 1))%n);
        } else if (key==KEY_F5 || key==KEY_ENTER || (digit>=0 && unsigned(digit)<n)) {
            const unsigned which=digit>=0 ? digit : st->popup_sel;
            closePopup(st);
            if (which<=count) submitEquation(st,which==count,which);
            else {
                auto &ed=st->editor;
                if (ed.len+1>=int(sizeof ed.buf)) setToast(st,UI_TR("No room for another row","没有空间添加方程"));
                else {
                    ed.cursor=ed.len;
                    editorInsert(&ed,"\n",0,CALC_ED_VIS_CHARS);
                    resetCursorBlink(st);
                }
            }
        }
        return;
    }

    if (st->popup==POPUP_RESULT_ROWS) {
        if (key==KEY_F3) closePopup(st);
        else {
            const int last=(st->live_shape>>4)-1;
            const int before=st->popup_sel;
            int next=before;
            if (key==KEY_F1 || key==KEY_UP) next=st->shift ? 0 : before-1;
            if (key==KEY_F2 || key==KEY_DOWN) next=st->shift ? last : before+1;
            if (next!=before && next>=0 && next<=last) {
                st->popup_sel=next;
                invalidateModalBody(st);
                if (!before || before==last || !next || next==last) st->dirty_mask|=CALC_DIRTY_SOFT;
            }
        }
        return; // no text, selections or expression/clipboard commands
    }
    if (st->popup==POPUP_RECURRENCE) {
        recurrenceKey(st,key);
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_0 && !st->shift) {
        openDesk(st);
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_F3 &&
        !st->shift && st->editor.cursor>0) {
        findHistoryInput(st);
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_F4 && !st->shift) {
        equationMenu(st);
        return;
    }
    if (st->popup==POPUP_CAS && st->mode==MODE_CALC && key==KEY_F3) {
        openRecurrence(st);
        return;
    }
    if (st->popup == POPUP_CHARS) {
        const int cols=CHARS_COLS, old=st->popup_sel;
        if (key == KEY_F1 || key == KEY_F2) {
            const int target = (key == KEY_F2) ? 1 : 0;
            if (st->help_page != target) {
                st->help_page = target;
                st->popup_sel = 0;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
            return;
        }
        if (st->help_page != 0 && (key == KEY_F3 || key == KEY_F4)) {
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            const char *tmpl = (key == KEY_F3) ? "mksa()" : "convert(,_)";
            const int back = (key == KEY_F3) ? 1 : 3;
            if (!editorInsert(ed, tmpl, back, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
            return;
        }
        if (key == KEY_LEFT) {
            st->popup_sel = (st->popup_sel + CHARS_COUNT - 1) % CHARS_COUNT;
            markPopupMove(st,old);
        } else if (key == KEY_RIGHT) {
            st->popup_sel = (st->popup_sel + 1) % CHARS_COUNT;
            markPopupMove(st,old);
        } else if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + CHARS_COUNT - cols) % CHARS_COUNT;
            markPopupMove(st,old);
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + cols) % CHARS_COUNT;
            markPopupMove(st,old);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            const CalcCharItem *items = (st->help_page != 0) ? kUnitItems : kCharsItems;
            const char *tok = items[st->popup_sel % CHARS_COUNT].token;
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (!editorInsert(ed, tok, 0, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_SETUP) {
        if (key == KEY_UP) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = (st->form_sel + 3) % 4;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_DOWN) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = (st->form_sel + 1) % 4;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_F1) { /* Std [-10,10] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-10");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "10");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-10");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "10");
            invalidateModalBody(st);
        } else if (key == KEY_F2) { /* Trig [-2*pi, 2*pi] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-2*pi");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "2*pi");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-2");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "2");
            invalidateModalBody(st);
        } else if (key == KEY_F3) { /* 1:1 from Xmin..Xmax */
            double x0 = PLOT_DEFAULT_XMIN, x1 = PLOT_DEFAULT_XMAX;
            if (calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) &&
                calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &x1) && x1 > x0) {
                double hy = 0.5 * (x1 - x0) * PLOT_PIXEL_ASPECT;
                formatSetupValue(-hy, st->form_buf[2], sizeof(st->form_buf[2]));
                formatSetupValue(hy, st->form_buf[3], sizeof(st->form_buf[3]));
            }
            invalidateModalBody(st);
        } else if (key == KEY_F4) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double v[4];
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                if (!calcEvalSimpleNumeric(st->form_buf[i], st->deg_mode, &v[i])) ok = false;
            }
            if (!ok || !(v[0]<v[1]) || !(v[2]<v[3]) ||
                !isfinite(v[1]-v[0]) || !isfinite(v[3]-v[2])) {
                setToast(st, UI_TR("Invalid window range","绘图范围无效"));
                return;
            }
            if (!usableAxis(v[0], v[1])) { setToast(st, UI_TR("X too narrow: widen range","X 范围太小，请扩大")); return; }
            if (!usableAxis(v[2], v[3], CALC_PLOT_IMPL_H)) {
                setToast(st, UI_TR("Y too narrow: widen range","Y 范围太小，请扩大"));
                return;
            }
            st->plot_x_min = v[0];
            st->plot_x_max = v[1];
            st->plot_y_min = v[2];
            st->plot_y_max = v[3];
            st->plot_y_fitted = true;
            st->plot_autofit_pending = st->plot_autocenter_pending = false;
            st->trace_px = PLOT_W / 2;
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            closePopup(st);
            if (!requirePlotSlot(st)) return;
            st->mode = MODE_PLOT;
            resamplePlot(st);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return;
    }

    if (st->popup == POPUP_INTEGRAL) {
        char *cell = st->form_buf[st->form_sel];
        char *answer = st->form_buf[2];
        const size_t size = sizeof(st->form_buf[0]);
        if (key == KEY_UP || key == KEY_DOWN) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
            return;
        }
        if (key == KEY_F1) cell[0] = 0;
        else if (key == KEY_F2) formatSetupValue(traceX(st), cell, size);
        else if (key == KEY_F3) {
            copyStrSafe(st->form_buf[0], size, "0");
            copyStrSafe(st->form_buf[1], size, "1");
        } else if (key == KEY_F4) {
            for (size_t i=0; i<size; ++i) std::swap(st->form_buf[0][i],st->form_buf[1][i]);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double a, b;
            const int slot = st->plot_root_slot1;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &a) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &b) || !isfinite(b-a))
                copyStrSafe(answer, size, UI_TR("Invalid bounds","上下限有误"));
            else if (!plotSlotEnabled(st,slot) || !plotSamplesMatchView(st,slot) ||
                     !plotRpnReady(st,slot) ||
                     !st->engine.beginPlotMeasure(PLOT_INTEGRAL, slot, st->deg_mode, a, b, traceX(st)))
                copyStrSafe(answer, size, UI_TR("Curve unavailable","曲线不可用"));
            else {
                st->follow_root = true;
                answer[0] = 0;
            }
            invalidateModalBody(st);
            if (st->follow_root) {
                st->dirty_mask |= CALC_DIRTY_SOFT;
                if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
            }
            return;
        } else if (!handleSimpleCellInput(st,cell,size,key)) return;
        answer[0] = 0;
        invalidateModalBody(st);
        return;
    }

    if (st->popup == POPUP_NUM_SETUP) {
        if (key == KEY_UP || key == KEY_DOWN) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = 1 - st->form_sel;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_F1) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double x0 = 0.0, dx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &dx) || !usableTable(x0, dx)) {
                setToast(st, UI_TR("Invalid table setup","数表设置无效"));
                return;
            }
            st->table_x0 = x0;
            st->table_custom_step = dx;
            st->table_row = 0;
            enterTableMode(st, true);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return;
    }

    if (st->popup == POPUP_JUMP_X) {
        if (key == KEY_F1) {
            st->form_buf[0][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double tx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &tx)) {
                setToast(st, UI_TR("Invalid x value","x 值无效"));
                return;
            }
            jumpPlotX(st,tx);
        } else if (handleSimpleCellInput(st, st->form_buf[0], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return;
    }

    if (st->popup == POPUP_MODES) {
        const int group=modeGroup(st->popup_sel);
        if (key==KEY_F1 || key==KEY_F2 || key==KEY_F3) {
            const int target=key==KEY_F1 ? 0 : key==KEY_F2 ? 1 : 2;
            if (group!=target) {
                st->popup_sel=kModeGroupStart[target];
                // Softkey highlight and group body change together.
                st->dirty_mask=CALC_DIRTY_FULL;
            }
        } else if (key==KEY_UP || key==KEY_DOWN) {
            const int first=kModeGroupStart[group], end=kModeGroupStart[group+1];
            const int n=end-first;
            int next=key==KEY_UP ? -1 : 1;
            next=st->shift ? (key==KEY_UP ? first : end-1) :
                 first+(st->popup_sel-first+n+next)%n;
            const bool toggleLabel=!st->natural && next!=st->popup_sel &&
                (next==MODE_AUTO_SOLVE || st->popup_sel==MODE_AUTO_SOLVE);
            movePicker(st,next);
            if (toggleLabel) st->dirty_mask|=CALC_DIRTY_SOFT;
        } else if (key==KEY_ENTER || key==KEY_F5 || key==KEY_LEFT || key==KEY_RIGHT) {
            const uint8_t before=st->dirty_mask;
            bool redrawTop=false;
            switch (st->popup_sel) {
            case MODE_ANGLE:
                st->deg_mode = !st->deg_mode;
                config_set_calc_deg(st->deg_mode);
                if (st->mode == MODE_TABLE || st->mode == MODE_PLOT) {
                    resamplePlot(st);
                    st->dirty_mask=CALC_DIRTY_FULL;
                }
                redrawTop=true;
                break;
            case MODE_FORMAT:
                st->approx_mode = !st->approx_mode;
                config_set_calc_approx(st->approx_mode);
                redrawTop=true;
                break;
            case MODE_INPUT:
                if (!setNaturalInputMode(st, !st->natural)) return;
                break;
            case MODE_AUTO_SOLVE:
                if (!st->natural) return;
                config_set_calc_auto_solve(!config_get_calc_auto_solve());
                break;
            case MODE_ALPHA:
                toggleAlphaPreference(st);
                redrawTop=true;
                break;
            case MODE_LANGUAGE:
                config_set_language_zh(!ui_language_zh);
                st->toast_until_ms=0;
                st->dirty_mask=CALC_DIRTY_FULL;
                break;
            case MODE_PRETTY:
                st->pretty_mode = !st->pretty_mode;
                config_set_calc_pretty(st->pretty_mode);
                break;
            case MODE_CONTRAST: {
                int c = config_get_contrast();
                if (key == KEY_LEFT) c -= 1;
                else if (key == KEY_RIGHT) c += 1;
                else c = (c >= 100) ? 40 : (c + 10);
                if (c < 20) c = 20;
                if (c > 110) c = 110;
                config_set_contrast(c);
                ll_disp_set_contrast((uint32_t)c);
                break;
            }
            case MODE_NOTATION:
                config_set_calc_display(config_get_calc_digits(), !config_get_calc_scientific());
                break;
            case MODE_DIGITS: {
                const int count = sizeof(kDisplayDigits) / sizeof(kDisplayDigits[0]);
                const int digits = config_get_calc_digits();
                int i = 0;
                while (i<count && kDisplayDigits[i]!=digits) ++i;
                i = (i + (key == KEY_LEFT ? count-1 : 1)) % count;
                config_set_calc_display(kDisplayDigits[i], config_get_calc_scientific());
                break;
            }
            default:
                break;
            }
            // Preserve an already queued redraw. If the same batch also
            // changed focus, more than two rows could hold stale values.
            if (st->toast_until_ms || (before & ~CALC_DIRTY_TOP) || st->dirty_mask==CALC_DIRTY_FULL)
                st->dirty_mask=CALC_DIRTY_FULL;
            else {
                markPopupMove(st,st->popup_sel);
                if (redrawTop) st->dirty_mask|=CALC_DIRTY_TOP;
            }
        }
        return;
    }

    if (st->popup == POPUP_HELP) {
        if (key == KEY_LEFT || key == KEY_RIGHT || key == KEY_F1) {
            st->help_page=(st->help_page+(key==KEY_LEFT ? 2 : 1))%3;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ENTER) {
            closePopup(st);
        }
        return;
    }

    if (st->popup == POPUP_PLOT_CALC) {
        if (!st->shift && traceCopyKey(key)) {
            const bool slope = st->plot_trace_slope && key != KEY_F1;
            bool chain = false;
            if (const char *error = copyTrace(st, key, chain)) {
                closePopup(st);
                setToast(st, error);
                return;
            }
            returnToCalc(st);
            const char *label = slope ? (key == KEY_F2 ? "slope" : "tangent") :
                                  key == KEY_F1 ? "x" : key == KEY_F2 ? "y" : "[x,y]";
            snprintf(st->scratch, sizeof(st->scratch), "Copied %s%s   SH+):Paste",
                     slope && !chain ? "est. " : "~", label);
            setToast(st, st->scratch);
            return;
        }
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < PLOT_CALC_COUNT) {
            closePopup(st);
            runPlotAnalysis(st, d);
            return;
        }
        if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + PLOT_CALC_COUNT - 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + 1) % PLOT_CALC_COUNT;
            invalidateModalBody(st);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            int sel = st->popup_sel;
            closePopup(st);
            runPlotAnalysis(st, sel);
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        const int idx = st->pretty_hist_idx;
        if (idx < 0 || idx >= st->hist_count) { closePopup(st); return; }
        const CalcHistEntry &entry = st->hist[idx];
        const bool input = st->pretty_view_mode == 2 || entry.displayError();
        const bool horizontal = key == KEY_LEFT || key == KEY_RIGHT;
        if (horizontal || key == KEY_UP || key == KEY_DOWN) {
            const int size = horizontal ? st->pretty_bounds.width : st->pretty_bounds.height;
            const int span = horizontal ? PRETTY_W : st->pretty_last_res_h;
            const int limit = size > span ? size - span + 8 : 0;
            const bool forward = key == KEY_RIGHT || key == KEY_DOWN;
            const int step = horizontal ? 16 : 12;
            int &pos = horizontal ? st->pretty_pan_x : st->pretty_pan_y;
            int next = st->shift ? (forward ? limit : 0) : pos + (forward ? step : -step);
            if (next < 0) next = 0;
            if (next > limit) next = limit;
            if (pos != next) {
                pos = next;
                invalidateModalBody(st);
            }
        } else if (key == KEY_F2) {
            st->pretty_view_mode = (st->pretty_view_mode + 1) % 3;
            resetPrettyView(st);
        } else if (key == KEY_F4 || key == KEY_F5) {
            const int next = idx + (key == KEY_F4 ? -1 : 1);
            if (next >= 0 && next < st->hist_count) {
                st->pretty_hist_idx = next;
                // Restore the viewed card on Back, but do not turn a
                // SHIFT+F4 preview from the editor into a history selection.
                if (st->hist_focus >= 0) {
                    st->hist_focus = next;
                    st->hist_hscroll = 0;
                    histEnsureVisible(st);
                }
                resetPrettyView(st);
            }
        } else if (key == KEY_F1 || key == KEY_ENTER) {
            // A syntax error leaves its editable draft in place. Recalling
            // that same input must not concatenate "1+" twice.
            const bool sameDraft = entry.displayError() && !strcmp(st->editor.buf,entry.expr);
            if (!sameDraft && !insertEditorResult(st, input ? entry.expr : entry.visibleResult(st->live_matrix),input)) return;
            closePopup(st);
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
        } else if (key == KEY_F3 && st->pretty_view_mode!=2 && entry.canFlip()) {
            if (toggleResultView(st, idx)) resetPrettyView(st);
        }
        return;
    }

    if (st->popup == POPUP_VARS) {
        if (st->vars_pending || st->purge_pending) return;
        if (key==KEY_F5) key=KEY_ENTER; // includes the truncated-name check
        const int vis = 5;
        const int old=st->popup_sel,scroll=st->vars_scroll;
        if ((key == KEY_ENTER || key == KEY_F1 || key == KEY_BACKSPACE || key == KEY_F4) &&
            st->popup_sel >= 0 && st->popup_sel < st->vars_list.count &&
            st->vars_list.items[st->popup_sel].truncated_name) {
            // A displayed prefix can name a different, shorter CAS variable.
            closePopup(st);
            setToast(st, UI_TR("Name too long for VARS","变量名过长，无法使用"));
            return;
        }
        if ((key == KEY_UP || key == KEY_LEFT) && st->vars_list.count > 0) {
            st->popup_sel-=(st->shift || key==KEY_LEFT) ? vis : 1;
            if (st->popup_sel<0) st->popup_sel=0;
            if (st->popup_sel < st->vars_scroll) st->vars_scroll = st->popup_sel;
            if (st->popup_sel!=old) {
                if (st->toast_until_ms) st->dirty_mask|=CALC_DIRTY_HIST;
                else markPopupMove(st,old,scroll);
            }
        } else if ((key == KEY_DOWN || key == KEY_RIGHT) && st->vars_list.count > 0) {
            st->popup_sel+=(st->shift || key==KEY_RIGHT) ? vis : 1;
            if (st->popup_sel>=st->vars_list.count) st->popup_sel=st->vars_list.count-1;
            if (st->popup_sel >= st->vars_scroll + vis) st->vars_scroll = st->popup_sel - vis + 1;
            if (st->popup_sel!=old) {
                if (st->toast_until_ms) st->dirty_mask|=CALC_DIRTY_HIST;
                else markPopupMove(st,old,scroll);
            }
        } else if ((key == KEY_ENTER || key == KEY_F1) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count) {
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            if (!editorInsert(ed, st->vars_list.items[st->popup_sel].name, 0, vis_chars))
                setToast(st, UI_TR("Editor full","编辑区已满"));
            closePopup(st);
            st->hist_focus = -1;
            resetCursorBlink(st);
        } else if ((key == KEY_BACKSPACE || key == KEY_F4) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count &&
                   !st->engine.isBusy()) {
            st->var_gate=0;
            st->popup=POPUP_PURGE;
            st->toast_until_ms=0;
            st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        const int vis = CATALOG_ROWS;
        if (key == KEY_LEFT || key == KEY_F1) {
            st->cat_id = (uint8_t)((st->cat_id + CAT_COUNT - 1) % CAT_COUNT);
            changeCatalogFilter(st);
            return;
        }
        if (key == KEY_RIGHT || key == KEY_F2) {
            st->cat_id = (uint8_t)((st->cat_id + 1) % CAT_COUNT);
            changeCatalogFilter(st);
            return;
        }
        if (key == KEY_F3) {
            if (!st->cat_query_len && !st->popup_sel && !st->cat_scroll) return;
            st->cat_query[0] = '\0';
            st->cat_query_len = 0;
            changeCatalogFilter(st);
            return;
        }
        if (key==KEY_UP || key==KEY_DOWN || key==KEY_F4) {
            const int n=st->cat_match_count;
            if (!n) return;
            int next=st->popup_sel, scroll=st->cat_scroll;
            if (key==KEY_F4) {
                const int step=st->shift ? -vis : vis;
                next+=step;
                scroll+=step;
            } else if (st->shift) {
                next=key==KEY_UP ? 0 : n-1;
            } else next+=key==KEY_UP ? -1 : 1;
            if (next<0) next=0;
            if (next>=n) next=n-1;
            if (scroll>n-vis) scroll=n-vis;
            if (scroll<0) scroll=0;
            if (next<scroll) scroll=next;
            if (next>=scroll+vis) scroll=next-vis+1;
            movePicker(st,next,scroll);
            return;
        }
        if ((key == KEY_ENTER || key == KEY_F5) &&
            st->cat_match_count > 0 && st->popup_sel < st->cat_match_count) {
            const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (e != NULL) {
                if (!catalogReuseCall(st,ed,*e,vis_chars) &&
                    !editorInsert(ed, e->tmpl, e->cursor_back, vis_chars,true))
                    setToast(st, UI_TR("Editor full","编辑区已满"));
            }
            resetCursorBlink(st);
            return;
        }
        if (key == KEY_BACKSPACE) {
            if (st->cat_query_len > 0) {
                st->cat_query[--st->cat_query_len] = '\0';
                changeCatalogFilter(st);
            }
            return;
        }
        /* Direct letter typing filters catalog without needing ALPHA toggle */
        char ch = mapAlphaChar(key, false);
        if (ch >= 'a' && ch <= 'z' && st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
            st->cat_query[st->cat_query_len++] = ch;
            st->cat_query[st->cat_query_len] = '\0';
            changeCatalogFilter(st);
        }
        return;
    }

    if (key == KEY_F1) {
        st->popup = (st->popup == POPUP_CAS) ? POPUP_NONE : POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        openCatalogPopup(st);
        return;
    }
    // F5 confirms a picker, just like Enter. The old template-to-menu
    // shortcut remains on Shift+F5 in Calc; SYMB never switches editors.
    if (key==KEY_F5) {
        if (st->shift && st->popup!=POPUP_MENU && !st->plot_editing_fx) {
            st->popup=POPUP_MENU;
            st->popup_sel=0;
            st->dirty_mask=CALC_DIRTY_FULL;
            return;
        }
        key=KEY_ENTER;
    }

    if (st->popup == POPUP_MENU) {
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < MENU_ITEM_COUNT) {
            applyMenuAction(st, d);
            return;
        }
        if (key == KEY_UP) {
            movePicker(st,st->shift ? 0 : (st->popup_sel + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT);
        } else if (key == KEY_DOWN) {
            movePicker(st,st->shift ? MENU_ITEM_COUNT-1 : (st->popup_sel + 1) % MENU_ITEM_COUNT);
        } else if (key == KEY_ENTER) {
            applyMenuAction(st, st->popup_sel);
        }
        return;
    }

    /* 2-column grid (POPUP_CAS / POPUP_FUNC) */
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    int d = keyToDigitIndex(key);
    if (d >= 0 && d < count) {
        applyTemplatePopup(st, d);
        return;
    }
    if (key == KEY_LEFT) {
        movePicker(st,(st->popup_sel + count - 1) % count);
    } else if (key == KEY_RIGHT) {
        movePicker(st,(st->popup_sel + 1) % count);
    } else if (key == KEY_UP) {
        movePicker(st,st->shift ? st->popup_sel%2 : (st->popup_sel + count - 2) % count);
    } else if (key == KEY_DOWN) {
        movePicker(st,st->shift ? count-2+st->popup_sel%2 : (st->popup_sel + 2) % count);
    } else if (key == KEY_ENTER) {
        applyTemplatePopup(st, st->popup_sel);
    }
}

/* ============================================================================
 * Plot Mode Key Handling
 * ============================================================================ */

static void switchSymbToPlot(CalcState *st) {
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_PLOT;
    st->plot_trace_mode = true;
    st->trace_needs_pick = false;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;
    if (requirePlotSlot(st)) resamplePlot(st);
}

// Only one isolated transition can reuse the previously painted view.
static void markSymbEdit(CalcState *st) {
    const uint8_t chrome=CALC_DIRTY_TOP|CALC_DIRTY_SOFT;
    st->dirty_mask = !st->toast_until_ms && st->mode==MODE_SYMB &&
        st->symb_sel==st->plot_edit_slot && !(st->dirty_mask&~chrome)
        ? chrome|CALC_DIRTY_SYMB_EDIT : CALC_DIRTY_FULL;
}

static void handleSymbKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->plot_editing_fx) {
        if (key == KEY_F6) {
            st->plot_editing_fx = false;
            markSymbEdit(st);
            return;
        }
        if (key == KEY_F1) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (key == KEY_F2) {
            st->shift = 0;
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F3) {
            if (!editorInsert(&st->plot_edit, "y", 0, SYMB_VIS)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (key == KEY_F4) {
            if (!editorInsert(&st->plot_edit, "=", 0, SYMB_VIS)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (st->alpha == 0 && st->shift == 0) {
            if (key == KEY_MATH) {
                openCatalogPopup(st);
                return;
            }
            if (key == KEY_VARS) {
                openVarsPopup(st);
                return;
            }
        }
        if ((key == KEY_ENTER && st->shift == 0) || key == KEY_F5) {
            char prepared[CALC_EXPR_MAX];
            int error;
            const char *s=prepareMathDraft(st->plot_edit,prepared,error);
            if (showEmptyMathField(st,st->plot_edit,SYMB_VIS,error)) return;
            int slot = st->plot_edit_slot;
            while (*s == ' ') s++;
            st->plot_editing_fx = false;
            // Confirming an unchanged f1 is intentional. A save elsewhere
            // must keep the chosen slot and retire only the unclaimed sample.
            const bool starter = st->plot_starter;
            if (slot == 0) st->plot_starter = false;
            else if (*s && st->plot_starter) clearPlotSlot(st, 0);
            const bool changed=strcmp(st->plot_expr[slot],s)!=0 || (*s && !st->plot_enabled[slot]);
            if (changed) {
                copyStrSafe(st->plot_expr[slot], sizeof(st->plot_expr[slot]), s);
                bool non_empty = (*s != '\0');
                st->plot_enabled[slot] = non_empty;
                invalidatePlotSlot(st, slot);
                if (non_empty) {
                    if (starter && initialPlotWindow(st)) st->plot_autocenter_pending = true;
                    st->plot_trace_fn = slot;
                    queuePlotCompile(st, slot);
                    startQueuedPlotCompile(st);
                } else {
                    st->plot_compile_queue &= (uint8_t)~(1U << slot);
                    if (!plotSlotEnabled(st, st->plot_trace_fn)) {
                        st->plot_trace_fn = firstActivePlotSlot(st);
                    }
                }
            }
            if (changed || (slot!=0 && *s && starter)) st->dirty_mask = CALC_DIRTY_FULL;
            else markSymbEdit(st);
            return;
        }
        if (handleEditorKey(st, &st->plot_edit, SYMB_VIS, key, false)) {
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        } else if (st->shift != 0) {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }

    bool shifted = (st->shift != 0);
    if (shifted) st->shift = 0;

    if (shifted) {
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
    }

    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
        if (shifted) st->dirty_mask=CALC_DIRTY_FULL;
        else markPopupMove(st,st->symb_sel);
        st->symb_sel=(st->symb_sel+(key==KEY_UP ? CALC_PLOT_SLOTS-1 : 1))%CALC_PLOT_SLOTS;
        return;
    case KEY_F1:
    case KEY_ENTER:
        st->plot_edit_slot = st->symb_sel;
        editorSetText(&st->plot_edit, st->plot_expr[st->symb_sel], SYMB_VIS);
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        markSymbEdit(st);
        return;
    case KEY_F2: {
        int s = st->symb_sel;
        if (st->plot_expr[s][0] != '\0') {
            if (s == 0) st->plot_starter = false; // an off slot belongs to the user too
            st->plot_enabled[s] = !st->plot_enabled[s];
            if (st->plot_enabled[s] && !plotSamplesMatchView(st, s)) {
                queuePlotCompile(st, s);
                startQueuedPlotCompile(st);
            } else if (!st->plot_enabled[s]) {
                st->plot_compile_queue &= (uint8_t)~(1U << s);
                if (st->plot_trace_fn == s) st->plot_trace_fn = firstActivePlotSlot(st);
            }
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    case KEY_F3:
    case KEY_BACKSPACE: {
        clearPlotSlot(st, st->symb_sel);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    case KEY_F4:
        openPlotSetupPopup(st);
        return;
    case KEY_F5:
    case KEY_PLOT:
        switchSymbToPlot(st);
        return;
    case KEY_SYMB:
        openPaths(st, false, false, false);
        return;
    case KEY_NUM:
        enterTableMode(st);
        return;
    case KEY_F6:
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    default:
        /* Direct typing starts inline editing of the selected slot */
        st->plot_edit_slot = st->symb_sel;
        editorClear(&st->plot_edit);
        if (shifted) st->shift = 1;
        if (handleEditorKey(st, &st->plot_edit, SYMB_VIS, key, false)) {
            st->plot_editing_fx = true;
            resetCursorBlink(st);
            markSymbEdit(st);
        } else {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }
}

static __attribute__((noinline)) const char *copyTable(CalcState *st,int k) {
    const bool column=k>3, wantY=k!=1 && k!=4;
    const int slot=st->table_fn;
    if (column && st->table_detail) return UI_TR("NUM: open grid for six rows","NUM 回表格后可复制六行");
    if (!usableTable(st->table_x0,tableStep(st),st->table_row)) return "Table limit";
    if (wantY) {
        if (!plotSlotEnabled(st,slot) || st->plot_pending || st->plot_compile_queue ||
            st->engine.isBusy() || st->reset_pending) return UI_TR("Wait for active curve","请等当前曲线就绪");
        if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
            return "Use explicit y=f(x)";
    }
    // Do not copy truncated cells or x-Base. Recreate the exact same six
    // anchored coordinates as the grid, including after repeated scrolling.
    double value[6];
    const int count=column?6:1;
    for (int i=0;i<count;++i) {
        const double x=tableCoordinate(st->table_x0,tableStep(st),st->table_row+i);
        if (!wantY) value[i]=x;
        else {
            if (!plotRpnReady(st,slot) && !(slot==st->measured_slot && x==st->measured_x))
                return UI_TR("Cannot copy interpolated values","不能复制插值数值");
            if (k==3) value[0]=x;
            if (!plotEvalAtX(st,slot,x,&value[k==3?1:i])) return UI_TR("Undefined value: nothing copied","数值无定义，未复制");
        }
    }
    if (!transfer::numbers(st->clipboard,value,k==3?2:count)) return UI_TR("Calc loses detail. Rescale or step up","精度不足，请缩放或增大步长");
    return column ? "Copied six rows. Paste in Lists" : UI_TR("Copied. Shift + ) to paste","已复制，SH+) 粘贴");
}

static void handleTableKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    bool shifted = (st->shift != 0);
    if (shifted) {
        st->shift = 0;
        // NUM's copied columns can go straight into Lists. These global
        // keypad chords open a modal over the saved table, not Calc.
        if (key==KEY_7 || key==KEY_4) { openGrid(st,key==KEY_4); return; }
        const int k=study::soft(key);
        if (k && k<6) {setToast(st,copyTable(st,k));return;}
        if (key==KEY_LEFTBRACKET){setToast(st,copyTable(st,3));return;}
        if (key==KEY_RIGHTBRACKET){setToast(st,UI_TR("Paste in Calc or a numeric field","请在计算页或数值栏粘贴"));return;}
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (!shifted && key == KEY_VARS) { insertTableX(st); return; }

    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        const int slot = keyToDigitIndex(key);
        if (plotSlotEnabled(st, slot)) tableChoose(st, slot, true);
        else setToast(st, UI_TR("Curve empty/off (SYMB)","曲线为空或未启用"));
        return;
    }
    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_F1:
    case KEY_F2: {
        const int delta=key==KEY_UP ? (shifted ? -6 : -1) :
                        key==KEY_DOWN ? (shifted ? 6 : 1) : key==KEY_F1 ? -6 : 6;
        const int64_t next = (int64_t)st->table_row + delta;
        const double step = tableStep(st);
        if (next < INT32_MIN || next > INT32_MAX-6 ||
            !usableTable(st->table_x0, step, (int)next)) {
            setToast(st, UI_TR("Table limit","已到数表边界"));
            break;
        }
        st->table_row = (int)next;
        if ((delta == 1 || delta == -1) && st->dirty_mask == 0 && !st->toast_until_ms &&
            !st->plot_pending && !st->plot_compile_queue && !st->engine.isBusy()) {
            st->table_delta = delta;
            st->dirty_mask = CALC_DIRTY_TABLE;
        } else st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F3:
        st->table_x0 = 0.0;
        st->table_row = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_LEFT:
    case KEY_RIGHT:
    case KEY_F4: {
        const int delta = key == KEY_LEFT ? TABLE_STEP_COUNT - 1 : 1;
        const int next = (st->table_step_idx + delta) % TABLE_STEP_COUNT;
        const double x = tableX(st);
        if (!usableTable(x, kTableSteps[next])) {
            setToast(st, UI_TR("Table limit","已到数表边界"));
            break;
        }
        st->table_x0 = x;
        st->table_row = 0;
        st->table_custom_step = 0.0;
        st->table_step_idx = next;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F5: {
        int n = activePlotCount(st);
        if (n > 2 && st->table_detail) {
            tableChoose(st, nextActivePlotSlot(st, st->table_fn, 1));
        } else if (n > 2) {
            st->table_col_offset = (st->table_col_offset + 1) % (n - 1);
            int slot = firstActivePlotSlot(st);
            for (int i = 0; i < st->table_col_offset; ++i)
                slot = nextActivePlotSlot(st, slot, 1);
            tableChoose(st, slot);
        } else tableToPlot(st);
        break;
    }
    case KEY_SYMB:
        enterSymbMode(st);
        break;
    case KEY_PLOT:
    case KEY_ENTER:
        tableToPlot(st);
        break;
    case KEY_NUM:
        st->table_detail = !st->table_detail;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F6:
        if (st->table_detail) {
            st->table_detail = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            break;
        }
        // Back cancels table navigation, including off-screen jumps.
        st->mode = MODE_PLOT;
        if (requirePlotSlot(st)) resamplePlot(st);
        break;
    default:
        break;
    }
}

static void selectTrace(CalcState *st, int slot, int branch) {
    if (!st->plot_trace_mode && plotSamplesMatchView(st, slot)) markTraceMode(st);
    else if (st->plot_trace_mode && !st->plot_pending && !st->plot_compile_queue &&
             !st->engine.isBusy() && !st->toast_until_ms)
        st->dirty_mask |= CALC_DIRTY_TRACE;
    else st->dirty_mask = CALC_DIRTY_FULL;
    // All visible curves share the same scale and abscissa. Keep the
    // original anchor (a rebase would introduce roundoff after a cycle);
    // measured y is always keyed separately by slot and x.
    st->plot_trace_mode = true;
    st->plot_trace_fn = slot;
    st->trace_needs_pick = false;
    st->plot_trace_branch = branch;
}

static void handlePlotKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    /* Normal Plot navigation / controls */
    bool shifted = (st->shift != 0) || (is_repeat && ll_vm_is_key_down(KEY_SHIFT) != 0U);
    if (st->shift != 0) {
        st->shift = 0;
    }

    if (shifted) {
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
    }

    if (!shifted && !is_repeat && key == KEY_0) {
        jumpPlotX(st,0.0);
        return;
    }
    if (!shifted && !is_repeat && (key==KEY_7 || key==KEY_8)) {
        openRegion(st,key==KEY_8);return;
    }
    if (!shifted && !is_repeat && key == KEY_6) {
        openJumpXPopup(st);
        return;
    }
    if (!shifted && !is_repeat && key == KEY_9) {
        runPlotAnalysis(st, 8);
        return;
    }
    // Numeric 5 is distinct from F5, Shift keys, and MATH -> 5.
    if (!shifted && !is_repeat && key == KEY_5) {
        st->plot_trace_slope = !st->plot_trace_slope;
        if (!st->plot_trace_mode || st->toast_until_ms) {
            markTraceMode(st);
            st->plot_trace_mode = true;
            st->toast_until_ms = 0;
        } else st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* Quick jump Trace to f1..f4 via keys 1..4 */
    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        int s = (key == KEY_1) ? 0 : ((key == KEY_2) ? 1 : ((key == KEY_3) ? 2 : 3));
        if (plotSlotEnabled(st, s)) {
            selectTrace(st, s, 0);
        } else {
            snprintf(st->scratch,sizeof(st->scratch),UI_TR("f%d empty/off (SYMB)","f%d 未输入或未选用"),s+1);
            setToast(st, st->scratch);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    switch (key) {
    case KEY_F1:
        markTraceMode(st);
        st->plot_trace_mode = !st->plot_trace_mode;
        st->plot_trace_slope = false;
        break;

    case KEY_F2:
    case KEY_PLUS:
        zoomPlot(st, 0.65, is_repeat);
        break;

    case KEY_F3:
    case KEY_SUBTRACTION:
        zoomPlot(st, 1.54, is_repeat);
        break;

    case KEY_F4:
        if (shifted) {
            openPlotAnalysisPopup(st);
        } else if (st->plot_autofit_pending) {
            // F4 again cancels an in-flight fit without moving the window.
            st->plot_autofit_pending = false;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->plot_y_fitted) {
            double cy = (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0)
                            ? 0.0
                            : 0.5 * (st->plot_y_min + st->plot_y_max);
            applySquareYRange(st, cy);
            ensureSquareCurveVisible(st);
            if (anyPlotImplicit(st)) resamplePlot(st);
            else st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            st->plot_autofit_pending = true;
            st->plot_autocenter_pending = false;
            settlePlotView(st);
            startQueuedPlotCompile(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        break;

    case KEY_BACKSPACE:
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        st->plot_y_fitted = false;
        applySquareYRange(st, 0.0);
        st->trace_px = PLOT_W / 2;
        st->trace_needs_pick = false;
        st->trace_exact_x = NAN;
        st->plot_autocenter_pending = true;
        resamplePlot(st);
        break;

    case KEY_MATH:
        openPlotAnalysisPopup(st);
        break;

    case KEY_NUM:
        enterTableMode(st);
        break;

    case KEY_F5:
    case KEY_SYMB:
        enterSymbMode(st);
        break;

    case KEY_PLOT:
        if (!is_repeat) openPaths(st, false, true, true);
        break;

    case KEY_F6:
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_LEFT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_needs_pick = false;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, -1)) {
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            moveViewport(st,is_repeat);
        }
        break;

    case KEY_RIGHT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_needs_pick = false;
            st->trace_px += step;
            if (st->trace_px >= PLOT_W) st->trace_px = PLOT_W - 1;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, 1)) {
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            moveViewport(st,is_repeat);
        }
        break;

    case KEY_UP:
    case KEY_DOWN: {
        int dir = (key == KEY_UP) ? -1 : 1;
        int cur = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
        if (!shifted && st->plot_trace_mode && cur >= 0) {
            const int branches = st->plot_data[cur].is_implicit
                                 ? plotGetImplicitBranchCount(st, cur, st->trace_px) : 0;
            if (branches > 1) {
                int b = (st->plot_trace_branch % branches + branches) % branches;
                if (b + dir >= 0 && b + dir < branches) {
                    selectTrace(st, cur, b + dir);
                    break;
                }
            }
            if (branches > 1 || activePlotCount(st) > 1) {
                // The order is f1 top→bottom, f2 top→bottom, ... . In
                // reverse, enter the previous curve at its LAST branch;
                // otherwise Up then Down does not recover the same point.
                int next = nextActivePlotSlot(st, cur, dir);
                if (next >= 0) {
                    int count = dir < 0 && st->plot_data[next].is_implicit
                              ? (next == cur ? branches : plotGetImplicitBranchCount(st, next, st->trace_px))
                              : 0;
                    selectTrace(st, next, count > 1 ? count - 1 : 0);
                    break;
                }
            }
        }
        if (!panAxis(st, st->plot_y_min, st->plot_y_max, key == KEY_UP ? 1 : -1, CALC_PLOT_IMPL_H)) break;
        if (anyPlotImplicit(st)) {
            resamplePlot(st);
            break;
        }
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }

    default:
        if (shifted) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        break;
    }
}

/* ============================================================================
 * Calc Mode Key Handling
 * ============================================================================ */

static void handleHistoryBrowseKey(CalcState *st, uint32_t key) {
    bool shifted = (st->shift != 0);
    if (shifted && key==KEY_LEFTBRACKET){
        st->shift=0;
        const auto &e=st->hist[st->hist_focus];
        copyUiValue(st,e.displayError()?nullptr:e.visibleResult(st->live_matrix),UI_TR("Copied selected result","已复制所选结果"));
        return;
    }

    switch (key) {
    case KEY_UP:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus > 0) {
            if (st->hist[st->hist_focus].canFlip() || st->hist[st->hist_focus].canPage())
                st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_focus = shifted ? 0 : st->hist_focus-1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;

    case KEY_DOWN:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus + 1 < st->hist_count || shifted) {
            st->hist_focus = shifted ? st->hist_count-1 : st->hist_focus+1;
            if (st->hist[st->hist_focus].canFlip() || st->hist[st->hist_focus].canPage())
                st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;

    case KEY_LEFT:
    case KEY_RIGHT: {
        const int step = shifted ? 10 : 3;
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        const bool stable = !(st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_PAN));
        // A newly selected card can receive RIGHT in the same FIFO batch,
        // before layout has established its bounds. Clamp it during paint.
        const int end = stable ? st->hist_end : UINT16_MAX;
        int next = st->hist_hscroll + (key == KEY_RIGHT ? step : -step);
        if (next < 0) next = 0;
        if (next > end) next = end;
        if (next != st->hist_hscroll) {
            st->hist_hscroll = next;
            st->dirty_mask |= stable ? CALC_DIRTY_PAN : CALC_DIRTY_HIST;
        }
        return;
    }

    case KEY_F1: { /* CopyE; SHIFT+F1 explicitly opens original equation. */
        st->shift = 0;
        const char *stored = st->hist[st->hist_focus].expr;
        char original[CALC_EXPR_MAX];
        const bool equation = shifted && st->natural &&
                              calc_eq::restore(stored, original, sizeof(original));
        editorSetText(&st->editor, equation ? original : stored, CALC_ED_VIS_CHARS);
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    case KEY_F2: /* CopyR */
        st->shift = 0;
        if (!st->hist[st->hist_focus].displayError()) {
            if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F3:
        st->shift = 0;
        if (shifted && st->editor.cursor>0) findHistoryInput(st);
        else handleResultView(st);
        return;

    case KEY_F4: /* 2D Pretty-Print View */
        st->shift = 0;
        openPrettyPopup(st, st->hist_focus);
        return;

    case KEY_F5:
    case KEY_BACKSPACE: {
        st->shift = 0;
        int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
            st->dirty_mask|=CALC_DIRTY_SOFT;
            if (idx==st->hist_count-1) retireResultView(st);
            st->hist.erase(idx, st->hist_count);
            st->hist_count--;
            st->history_dirty = true;
            st->hist_hscroll = 0;
            if (st->hist_count == 0) {
                st->hist_focus = -1;
                st->dirty_mask = CALC_DIRTY_FULL;
            } else {
                if (st->hist_focus >= st->hist_count) {
                    st->hist_focus = st->hist_count - 1;
                }
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            histEnsureVisible(st);
        }
        return;
    }

    case KEY_F6: /* Edit */
        st->shift = 0;
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_ENTER:
        if (shifted) {
            st->shift = 0;
            if (!st->hist[st->hist_focus].displayError()) {
                if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
            }
        } else {
            editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_SYMB:
        st->shift = 0;
        enterSymbMode(st);
        return;

    case KEY_PLOT:
        st->shift = 0;
        enterPlotMode(st);
        return;

    case KEY_NUM:
        st->shift = 0;
        st->hist_focus = -1;
        enterTableMode(st);
        return;

    default:
        break;
    }

    /* Seamless return to editor if user starts typing while browsing history */
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    if (handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (shifted) {
        st->shift = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
    }
}

// Match ordinary unclosed groups on ENTER. Use the UI scratch area for
// the complete input depth, then append all or none. Never interpret string
// contents as delimiters, or try to "fix" an already mismatched expression.
static bool autoCloseParens(CalcState *st) {
    CalcEditor &ed = st->editor;
    static_assert(sizeof(st->scratch)>=sizeof(ed.buf), "bracket depth");
    int depth = 0;
    bool quoted = false;
    for (int i=0; i<ed.len; ++i) {
        const char c = ed.buf[i];
        if (c=='"') quoted = !quoted;
        else if (quoted) {
            if (c=='\\' && i+1<ed.len) ++i;
        } else if (c=='(' || c=='[' || c=='{') {
            st->scratch[depth++] = c=='(' ? ')' : c=='[' ? ']' : '}';
        } else if (c==')' || c==']' || c=='}') {
            if (!depth || st->scratch[--depth]!=c) return true;
        }
    }
    if (quoted || !depth) return true;
    if (ed.len+depth >= (int)sizeof(ed.buf)) {
        setToast(st, UI_TR("No room to close brackets","空间不足，无法补齐括号"));
        return false;
    }
    ed.changed(ed.len);
    while (depth) {
        ed.generated.add(ed.len);
        ed.buf[ed.len++] = st->scratch[--depth];
    }
    ed.buf[ed.len] = 0;
    ed.cursor = ed.len;
    editorUpdateScroll(&ed, CALC_ED_VIS_CHARS);
    return true;
}

static void naturalSync(CalcState *st,int pos) {
    auto &e=st->editor;
    e.len=strlen(e.buf); e.cursor=pos; e.wrap=0; e.changed(0); e.generated.clear(); e.intro.clear();
    editorUpdateScroll(&e,CALC_ED_VIS_CHARS);
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
}
static bool naturalInsert(CalcState *st,CalcNaturalEdit::Kind kind) {
    auto &e=st->editor;
    auto &n=*st->natural;
    if (e.wrap) {
        int a,b;
        const char *error=editorRange(&e,a,b,0);
        if (error) { setToast(st,error); return true; }
    }
    n.undo=e; n.armed=false;
    const bool ans=!e.len && st->engine.hasAnswer() &&
        (kind==CalcNaturalEdit::Kind::Square || kind==CalcNaturalEdit::Kind::Power);
    if (ans) editorSetText(&e,"ans",CALC_ED_VIS_CHARS);
    int pos=e.cursor;
    CalcNaturalEdit::Insertion patch{};
    if (!CalcNaturalEdit::insert(e.buf,sizeof e.buf,pos,kind,int(e.wrap)-1,&patch)) {
        e=n.undo;
        setToast(st,e.wrap ? UI_TR("Wrap: need space or a whole term","选区：请选完整项并保留空间") :
                              UI_TR("Check space or select an operand","请留出空间或选中一项"));
        return true;
    }
    naturalSync(st,pos);
    if (!ans) {
        e.intro=n.undo.intro;
        e.intro.edit(patch.b,0,patch.tail);
        e.intro.edit(patch.a,0,patch.front);
    }
    // Map each old closer by the two exact insertion spans, never by
    // matching the spelling of consecutive identical closing parentheses.
    if (!ans) for (int k=0;k<n.undo.len;k++) if (n.undo.generated.has(k))
        e.generated.add(k+(k>=patch.a ? patch.front : 0)+(k>=patch.b ? patch.tail : 0));
    for (int j=patch.b+patch.front;j<patch.b+patch.front+patch.tail;j++)
        if (editorRight(e.buf[j])) e.generated.add(j);
    if (n.undo.wrap) st->dirty_mask|=CALC_DIRTY_SOFT|CALC_DIRTY_HINT;
    n.armed=true;
    return true;
}
// Keypad-only multiplication. Do not infer it in pasted/history text or
// after a function, subscript, identifier, or quoted run.
static bool naturalProductBefore(CalcEditor &e,int pos,bool allowGroup) {
    if (!pos || calcSymbolByte(e.buf[pos]) || editorInString(e.buf,pos)) return false;
    if (e.buf[pos-1]==')' && allowGroup) {
        const int open=editorPartner(&e,pos-1);
        if (open<0) return false;
        int prev=open;
        while (prev && (e.buf[prev-1]==' ' || e.buf[prev-1]=='\t')) --prev;
        return !prev || (!calcSymbolByte(e.buf[prev-1]) && e.buf[prev-1]!=')' &&
            e.buf[prev-1]!=']' && e.buf[prev-1]!='\'' && e.buf[prev-1]!='^' &&
            !(prev>1 && e.buf[prev-1]=='*' && e.buf[prev-2]=='*'));
    }
    if (e.buf[pos-1]<'0' || e.buf[pos-1]>'9') return false;
    int at=pos-1;
    while (at && ((e.buf[at-1]>='0' && e.buf[at-1]<='9') || e.buf[at-1]=='.')) --at;
    return !at || (!calcSymbolByte(e.buf[at-1]) && e.buf[at-1]!='`' &&
             e.buf[at-1]!='^' && !(at>1 && e.buf[at-1]=='*' && e.buf[at-2]=='*'));
}

static void clearNaturalDelete(CalcState *st) {
    if (!st->natural || st->natural->deleteStart<0) return;
    auto &n=*st->natural;
    n.deleteStart=n.deleteEnd=-1;
    n.deleteShown=n.deleteReleased=false;
    st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_TOP;
}

static bool naturalKey(CalcState *st,uint32_t key,bool repeat) {
    auto &e=st->editor; auto &n=*st->natural;
    const bool shifted=st->shift!=0;
    int pos=e.cursor=CalcNaturalTokens::snap(e.buf,e.len,e.cursor,false);
    if (shifted && key==KEY_F4) {
        n.expanded=!n.expanded; st->dirty_mask=CALC_DIRTY_FULL; return true;
    }
    if (!shifted && (key==KEY_UP || key==KEY_DOWN)) {
        const int dir=key==KEY_UP ? -1 : 1;
        int lo,hi,initial;
        using Scope=CalcNaturalEdit::VerticalScope;
        auto scope=CalcNaturalEdit::navigationScope(e.buf,e.len,pos,dir,e.intro,lo,hi,initial);
        const char *nl=strchr(e.buf,'\n');
        if (scope!=Scope::None) {
            const int split=nl ? nl-e.buf : -1;
            const int from=pos;
            const auto visibleTarget=[&]() {
                return initial>=lo && initial<=hi ? initial : calcNaturalVerticalTarget(e.buf,from,split,dir,lo,hi);
            };
            pos=visibleTarget();
            if (pos<0 && scope==Scope::InnerEdge) {
                // An inner call can parse at a depth where the view
                // intentionally shows raw text, so it cannot own focus.
                scope=CalcNaturalEdit::navigationScope(e.buf,e.len,from,dir,e.intro,lo,hi,initial,false);
                if (scope!=Scope::None) pos=visibleTarget();
            }
            if (pos<0 && scope==Scope::Field) return true; // keep focus inside this structure
        } else pos=CalcNaturalEdit::move(e.buf,pos,dir);
        if (pos<0) {
            if (!nl) return false;
            const int at=nl-e.buf;
            if (key==KEY_UP && e.cursor>at) pos=e.cursor-at-1 < at ? e.cursor-at-1 : at;
            else if (key==KEY_DOWN && e.cursor<=at) pos=at+1+e.cursor<e.len ? at+1+e.cursor:e.len;
            else return false;
        }
    } else if (!shifted && (key==KEY_LEFT || key==KEY_RIGHT)) {
        const int dir=key==KEY_LEFT ? -1 : 1;
        const bool boundary=dir>0 ? e.buf[pos]==',' || e.buf[pos]==')' :
            pos && (e.buf[pos]==',' || e.buf[pos-1]==',' || e.buf[pos-1]==')' || e.buf[pos-1]=='(');
        const int target=boundary ? editorStructureArrow(e,dir,true) : -1;
        pos=target>=0 ? target : CalcNaturalEdit::horizontal(e.buf,pos,dir,e.len);
        if (pos<0) return false;
    } else if (!shifted && key==KEY_BACKSPACE) {
        if (n.deleteStart>=0) {
            if (repeat || !n.deleteShown || !n.deleteReleased) return true;
            const int start=n.deleteStart, end=n.deleteEnd;
            clearNaturalDelete(st);
            if (pos!=end || CalcNaturalEdit::completeAtomStart(e.buf,pos,e.len)!=start) return true;
            editorErase(&e,start,end-start);
            pos=e.cursor=start;
            // A held confirmation press or an unpaired duplicate event
            // from this same FIFO drain must not eat a neighbor.
            n.deleteBlocked=true;
            e.fresh.added=FreshEdit::Held;
        } else {
            if (!pos) return true;
            const int start=CalcNaturalEdit::completeAtomStart(e.buf,pos,e.len);
            if (start>=0) {
                if (!repeat) {
                    n.deleteStart=start;n.deleteEnd=pos;
                    n.deleteShown=n.deleteReleased=false;
                    resetCursorBlink(st);
                    st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_TOP;
                }
                return true;
            }
            const char left=e.buf[pos-1];
            if (left=='\n' && pos<e.len) {
                setToast(st,UI_TR("Clear second row before joining","请先清空第二行"));
                return true;
            }
            // At a field edge no preceding atom belongs to this field.
            // Do not jump across separators or turn an empty slot into
            // an invalid function or truncate a neighboring operand.
            if (std::strchr("(),[]{}",left) && !calcConstQuoteBefore(e.buf,pos-1)) return true;
            if (const int bytes=CalcNaturalTokens::before(e.buf,pos)) {
                editorErase(&e,pos-bytes,bytes);
                pos=e.cursor=pos-bytes;
            } else {
                editorBackspace(&e,CALC_ED_VIS_CHARS);
                pos=e.cursor;
            }
        }
    } else if (const char *times=[&]() -> const char* {
        if (!shifted && !st->alpha && key==KEY_LEFTBRACKET) return "*()";
        if (!shifted && !st->alpha && key==KEY_XTPHIN) return "*x";
        if (!st->alpha || shifted) {
            switch (key) {
            case KEY_SIN: return shifted ? "*asin()" : "*sin()";
            case KEY_COS: return shifted ? "*acos()" : "*cos()";
            case KEY_TAN: return shifted ? "*atan()" : "*tan()";
            case KEY_LN: return shifted ? "*exp()" : "*ln()";
            case KEY_LOG: return shifted ? "*10^()" : "*log10()";
            case KEY_X2: return shifted ? "*sqrt()" : nullptr;
            case KEY_3: return shifted ? "*pi" : nullptr;
            case KEY_2: return shifted ? "*i" : nullptr;
            }
        }
        return nullptr;
    }(); times && naturalProductBefore(e,pos,key==KEY_LEFTBRACKET && !shifted)) {
        const int len=strlen(times), back=times[len-1]==')' ? 1 : 0;
        if (!editorType(&e,times,back,CALC_ED_VIS_CHARS))
            setToast(st,UI_TR("Editor full","编辑区已满"));
        resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;return true;
    } else if ((key==KEY_ABC || key==KEY_X2 || key==KEY_XY || key==KEY_NEGATIVE ||
                (shifted && key==KEY_MULTIPLICATION && !st->alpha)) &&
               (!st->alpha || shifted) && !editorInString(e.buf,e.cursor)) {
        using K=CalcNaturalEdit::Kind;
        if (!shifted && key==KEY_ABC) return naturalInsert(st,K::Fraction);
        if (!shifted && key==KEY_X2) return naturalInsert(st,K::Square);
        if (!shifted && key==KEY_XY) return naturalInsert(st,K::Power);
        if (shifted && key==KEY_X2) return naturalInsert(st,K::Root);
        if (shifted && key==KEY_NEGATIVE) return naturalInsert(st,K::Abs);
        if (shifted && key==KEY_MULTIPLICATION) return naturalInsert(st,K::Factorial);
        return false;
    } else return false;
    e.cursor=CalcNaturalTokens::snap(e.buf,e.len,pos,key==KEY_LEFT || key==KEY_UP);
    editorUpdateScroll(&e,CALC_ED_VIS_CHARS);
    resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;return true;
}
static void handleCalcKey(CalcState *st, uint32_t key,bool repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        handleHistoryBrowseKey(st, key);
        return;
    }

    if (st->natural && naturalKey(st,key,repeat)) return;
    /* Softkeys in Calc editor mode */
    if (key == KEY_F1) {
        st->shift = 0;
        st->popup = POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        st->shift = 0;
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F3) {
        const bool search=st->shift && st->editor.cursor>0;
        st->shift = 0;
        if (search) findHistoryInput(st);
        else handleResultView(st);
        return;
    }
    if (key == KEY_F4) {
        if (st->shift != 0) {
            st->shift = 0;
            openPrettyPopup(st, st->hist_count - 1);
            return;
        }
        st->deg_mode = !st->deg_mode;
        config_set_calc_deg(st->deg_mode);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_SOFT);
        return;
    }
    if (key == KEY_F5) {
        const bool desk=st->shift!=0;
        st->shift = 0;
        if (desk) { openDesk(st); return; }
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F6) {
        if (st->shift) {guideOpen(st);return;}
        st->shift = 0;
        enterPlotMode(st);
        return;
    }

    /* HP 39gII View Trinity (SYMB/PLOT/NUM) works even if ALPHA is active */
    if (key == KEY_SYMB) {
        if (st->shift != 0) {
            openModesPopup(st);
        } else {
            enterSymbMode(st);
        }
        return;
    }
    if (key == KEY_PLOT) {
        if (st->shift != 0) {
            openPlotSetupPopup(st);
        } else {
            enterPlotMode(st);
        }
        return;
    }
    if (key == KEY_NUM) {
        if (st->shift != 0) {
            openNumSetupPopup(st);
        } else {
            enterTableMode(st);
        }
        return;
    }

    /* Hardware shortcut keys (when not in ALPHA letter entry) */
    if (st->alpha == 0 && st->shift == 0) {
        if (key == KEY_MATH) {
            openCatalogPopup(st);
            return;
        }
        if (key == KEY_VARS) {
            openVarsPopup(st);
            return;
        }
    }

    if (key == KEY_UP) {
        if (st->hist_count > 0) {
            st->hist_focus = st->hist_count - 1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (key == KEY_DOWN) {
        st->editor.cursor = st->editor.len;
        editorUpdateScroll(&st->editor, CALC_ED_VIS_CHARS);
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        return;
    }

    if (key == KEY_ENTER && st->shift == 0) {
        const int before=st->editor.len;
        if (!before) return;
        char prepared[CALC_EXPR_MAX];
        int error;
        const char *expr=prepareMathDraft(st->editor,prepared,error,st->natural!=nullptr);
        if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error) || !autoCloseParens(st)) return;
        if (st->editor.len!=before) {
            expr=prepareMathDraft(st->editor,prepared,error,st->natural!=nullptr);
            if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error)) return;
        }
        if (st->natural) submitEquation(st);
        else startEval(st,expr,st->approx_mode,0,nullptr,nullptr,true);
        return;
    }

    int prev_shift = st->shift;
    if (handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        /* Partial 16-row editor redraw only! */
        st->dirty_mask |= CALC_DIRTY_ED;
        if (st->shift != prev_shift) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
    } else if (st->shift != 0) {
        st->shift = 0;
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}

/* ============================================================================
 * Global Key Dispatch
 * ============================================================================ */

static const char *wrapPrefix(uint32_t key,bool shifted) {
    switch (key) {
    case KEY_SIN: return shifted ? "asin(" : "sin(";
    case KEY_COS: return shifted ? "acos(" : "cos(";
    case KEY_TAN: return shifted ? "atan(" : "tan(";
    case KEY_LN:  return shifted ? "exp(" : "ln(";
    case KEY_LOG: return shifted ? "10^(" : "log10(";
    default: break;
    }
    if (shifted) {
        if (key==KEY_X2) return "sqrt(";
        if (key==KEY_NEGATIVE) return "abs(";
        if (key==KEY_5) return "[";
        if (key==KEY_8) return "{";
    } else {
        if (key==KEY_LEFTBRACKET || key==KEY_F1 || key==KEY_ENTER) return "(";
        if (key==KEY_F2) return "[";
        if (key==KEY_F3) return "{";
        if (key==KEY_F4) return "sqrt(";
    }
    return nullptr;
}

// Mark a range, then wrap it or explicitly copy it with SHIFT+(. This
// mode cannot replace text, run Calc or save a SYMB formula. Only the
// active nonempty formula uses SHIFT+F1; all other shortcuts keep priority.
static void clearWrapToast(CalcState *st) {
    if (!st->toast_until_ms) return;
    // A bilingual Wrap failure can share this toast buffer with warnings
    // about variables and storage. Only retire our own previous status.
    const char *prefix=UI_TR("Wrap:","选区：");
    if (!strncmp(st->toast_msg,prefix,strlen(prefix))) {
        st->toast_until_ms=0;
        st->dirty_mask|=CALC_DIRTY_HIST;
    }
}

static bool handleWrapKey(CalcState *st,uint32_t key,bool repeat) {
    if (st->popup!=POPUP_NONE ||
        !((st->mode==MODE_CALC && st->hist_focus<0) ||
          (st->mode==MODE_SYMB && st->plot_editing_fx))) return false;
    int width;
    CalcEditor *ed=activeEditor(st,&width);
    const bool natural=ed==&st->editor && st->natural;
    if (natural) ed->cursor=CalcNaturalTokens::snap(ed->buf,ed->len,ed->cursor,false);
    const bool shifted=st->shift!=0, was=ed->wrap!=0;
    const char *error=nullptr;
    bool naturalAction=false;
    if (!was) {
        if (!shifted || key!=KEY_F1) return false;
        if (!ed->len) error=UI_TR("Wrap: type an expression first","选区：请先输入算式");
        else if (st->eval_pending || st->engine.isBusy()) error=UI_TR("Wrap: wait for calculation","选区：请等待计算");
        else ed->wrap=ed->cursor+1;
    } else if (shifted && key==KEY_PLOT && st->mode==MODE_CALC) {
        // Reopen saved curves without sending the editor or its selection.
        st->shift=st->alpha=0;
        if (plotSlotEnabled(st,st->plot_trace_fn) && plotSamplesMatchView(st,st->plot_trace_fn)) {
            st->mode=MODE_PLOT;
            resamplePlot(st);
        } else switchSymbToPlot(st);
        refreshIndicators(st,false);
        return true;
    } else if (key==KEY_VIEWS && st->mode==MODE_CALC) {
        return false; // SHIFT+VIEWS help suspends the selection
    } else if (shifted && key==KEY_HOME && st->mode==MODE_CALC) {
        // A display/input preference does not change the draft or its range.
        return false; // the global shortcut opens Modes
    } else if (key==KEY_HOME || key==KEY_APPS || (key==KEY_ON && st->engine.isBusy())) {
        ed->wrap=0;
        st->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_SOFT|CALC_DIRTY_ED;
        return false; // retain the system shortcut, never leave a hidden selection
    } else if (key==KEY_ON || key==KEY_F6 || (shifted && key==KEY_F1)) {
        ed->wrap=0;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) {
        editorMoveCursor(ed,(key==KEY_LEFT ? -1 : 1)*(shifted ? ed->len : 1),width);
    } else if (key==KEY_UP || key==KEY_DOWN) {
        if (!editorJumpArgument(ed,width,key==KEY_DOWN)) error=UI_TR("Wrap: no adjacent argument","选区：没有相邻参数");
    } else if (key==KEY_COMMA && !shifted && !st->alpha && !repeat && ed->wrap==ed->cursor+1) {
        // Explicit action only. Up followed by Right is an established
        // way to exclude a separator without dropping a leading minus.
        const int pos=editorBalanced(ed->buf,ed->len) ?
                      editorArgument(ed->buf,ed->len,ed->cursor,ArgMove::Field) : -1;
        if (pos<0) error=UI_TR("Wrap: mark a field edge","选区：光标须在参数首尾");
        else editorMoveCursor(ed,pos-ed->cursor,width);
    } else if (key==KEY_F2 && shifted) {
        if (!editorJumpPair(ed,width)) error=UI_TR("Wrap: no matching bracket","选区：没有配对括号");
    } else if (key==KEY_F5 && !shifted) {
        ed->wrap=1;
        ed->cursor=ed->len;
        editorUpdateScroll(ed,width);
    } else if ((key==KEY_LEFTBRACKET || key==KEY_F3) && shifted && !repeat) {
        error=editorCopyRange(ed,st->clipboard,sizeof st->clipboard,width);
        if (!error) {
            if (st->toast_until_ms) {
                // A queued select+copy can skip the marked frame. The
                // SYMB fallback redraws the entire body, so include any
                // live error in this repaint; only supersede old copies.
                if (!strncmp(st->toast_msg,"Copied ",7) ||
                    !strncmp(st->toast_msg,UI_UTF8_MARK "已复制",sizeof(UI_UTF8_MARK "已复制")-1)) st->toast_until_ms=0;
                st->dirty_mask|=CALC_DIRTY_HIST;
            }
            st->copy_hint=true;
            st->copy_until_ms=ll_get_time_ms()+TOAST_DURATION_MS;
        }
    } else if (st->mode==MODE_CALC && st->natural && !st->alpha && !repeat &&
               ((!shifted && (key==KEY_ABC || key==KEY_XY || key==KEY_X2)) ||
                (shifted && (key==KEY_X2 || key==KEY_NEGATIVE || key==KEY_MULTIPLICATION)))) {
        using K=CalcNaturalEdit::Kind;
        clearWrapToast(st);
        naturalAction=true;
        naturalInsert(st,shifted ? (key==KEY_X2 ? K::Root : key==KEY_NEGATIVE ? K::Abs : K::Factorial) :
                      key==KEY_ABC ? K::Fraction : key==KEY_X2 ? K::Square : K::Power);
    } else if (const char *prefix=wrapPrefix(key,shifted)) {
        error=editorWrap(ed,prefix,width);
    } else if (!repeat) error=UI_TR("Wrap: arrows, function or F6","选区：方向键选择或F6返回");
    if (natural) ed->cursor=CalcNaturalTokens::snap(ed->buf,ed->len,ed->cursor,
                                                   key==KEY_LEFT || key==KEY_UP);
    if (error) setToast(st,error);
    else if (!naturalAction) clearWrapToast(st);
    if (was!=bool(ed->wrap) || shifted) st->dirty_mask|=CALC_DIRTY_SOFT;
    if (was!=bool(ed->wrap) || shifted)
        st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
    if (shifted) {
        st->shift=0;
        refreshIndicators(st,false);
    }
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    return true;
}

// Outside a read-only history search, expire on intervening keys:
// Shift, help, focus changes,
// a failed insertion or a move back to the same position. Display blinks
// and redraws are not edits. Neither copied text nor a recalled formula
// can arm this. Holding BS cannot eat the text preceding the correction.
static bool freshKey(CalcState *st,uint32_t key,bool repeat) {
    CalcEditor *ed=activeEditor(st,nullptr);
    const FreshEdit old=ed->fresh;
    // Both Find routes (Shift-F3 or Menu -> Find) are read-only. Postpone
    // expiry only on that route. Other menu actions, menu cancel, copies,
    // deletion and edits consume the old token exactly as before. Held
    // Backspace after an undo must never carry through this exception.
    if (old.added && old.added!=FreshEdit::Held && st->mode==MODE_CALC &&
        ed->cursor>0 && !ed->wrap && !st->home_wait && !st->eval_pending) {
        if (st->popup==POPUP_NONE && st->hist_focus>=0) {
            if (key==KEY_LEFT || key==KEY_RIGHT || key==KEY_UP || key==KEY_DOWN ||
                (!st->shift && (key==KEY_F6 || key==KEY_ON || key==KEY_SHIFT)) ||
                (st->shift && key==KEY_F3)) return false;
        } else if (!repeat && st->hist_focus<0) {
            if (st->popup==POPUP_NONE &&
                (st->shift ? key==KEY_F3 : key==KEY_SHIFT || key==KEY_F5)) return false;
            if (st->popup==POPUP_MENU && !st->shift && key==KEY_F3) return false;
        }
    }
    const unsigned guide_undo=st->guide_undo;
    st->guide_undo=0;
    st->editor.fresh.added=st->plot_edit.fresh.added=0;
    if (!old.added || key!=KEY_BACKSPACE) return false;
    if (old.added==FreshEdit::Held) {
        if (repeat) ed->fresh.added=FreshEdit::Held;
        return repeat;
    }
    if (repeat || st->shift || st->home_wait || st->popup!=POPUP_NONE ||
        st->eval_pending || st->engine.isBusy() ||
        !((st->mode==MODE_CALC && st->hist_focus<0) ||
          (st->mode==MODE_SYMB && st->plot_editing_fx))) return false;
    if (old.added==FreshEdit::Guide && guide_undo && ed==&st->editor) {
        const unsigned prefix_n=(guide_undo&127)-1;
        const int n=st->guide_inserted;
        if (prefix_n>old.cursor || prefix_n>32 || old.cursor+n>ed->len) return false;
        const int start=old.cursor-prefix_n;
        if (n) editorErase(ed,old.cursor,n);
        if (guide_undo&128) ed->intro.leave(start);
        ed->changed(start);
        for (unsigned j=0;j<prefix_n;++j)
            if (st->guide_case_bits & (UINT32_C(1)<<j)) ed->buf[start+j]^=32;
    } else if (old.added>ed->len) return false;
    else if (old.wrap) {
        // Remove the confirmed closer first, then only the prefix. The
        // selected, possibly nested expression and both sets of pending
        // markers shift back to their exact previous offsets.
        const int anchor=old.wrap-1;
        const int a=anchor<old.cursor ? anchor : old.cursor;
        const int b=anchor<old.cursor ? old.cursor : anchor;
        if (a==b || ed->cursor!=b+old.added || ed->cursor>ed->len) return false;
        editorErase(ed,ed->cursor-1,1);
        editorErase(ed,a,old.added-1);
        st->dirty_mask|=CALC_DIRTY_SOFT|
                        (st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP);
    } else {
        if (old.cursor+old.added>ed->len || !ed->generated.has(old.cursor+old.added-1))
            return false;
        editorErase(ed,old.cursor,old.added);
    }
    ed->cursor=old.cursor;
    ed->scroll=old.scroll;
    ed->wrap=old.wrap;
    ed->fresh.added=FreshEdit::Held;
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    return true;
}

// A session option, never a timed chord: a scan can report an ALPHA
// release after an earlier-row press even when the keys did not overlap.
// Catalog, numeric fields, confirmation dialogs and Wrap own their keys.
static bool alphaEditor(const CalcState *st) {
    return !st->popup && ((st->mode==MODE_CALC && st->hist_focus<0 && !st->editor.wrap) ||
            (st->mode==MODE_SYMB && st->plot_editing_fx && !st->plot_edit.wrap));
}

// Consume the modifier even if insertion fails. A navigation key or
// shortcut should never carry it into another editor, menu or history.
// A quote deliberately starts the ordinary lower lock for continuous text.
static bool takeAlphaOnce(CalcState *st,uint32_t key) {
    const bool upper=st->alpha==ALPHA_UPPER_ONCE;
    st->alpha=0;
    st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
    bool handled=false;
    if (alphaEditor(st)) {
        const char ch=mapAlphaChar(key,upper);
        if (ch) {
            int width;
            CalcEditor *ed=activeEditor(st,&width);
            if (!insertAlpha(st,ed,ch,width)) setToast(st,UI_TR("Editor full","编辑区已满"));
            else if (ch=='"') st->alpha=2;
            resetCursorBlink(st);
            st->dirty_mask|=CALC_DIRTY_ED;
            handled=true;
        } else if (key==KEY_BACKSPACE || (key==KEY_ON && !st->engine.isBusy())) {
            handled=true; // cancel the pending letter, not the draft
        }
    }
    refreshIndicators(st,false);
    return handled;
}

static bool parkingWouldLoseDraft(const CalcState *st) {
    return st->parked && (st->parked->editor.len ||
                          (st->parked->activeB && st->editor.len));
}

static void askDraftExit(CalcState *st,int how) {
    if (st->popup!=POPUP_NONE) {
        setToast(st,UI_TR("Close this panel first","请先关闭当前面板"));
    } else {
        st->popup=POPUP_DRAFT_EXIT;
        st->popup_sel=how;
        st->var_gate=0;
        st->toast_until_ms=0;
        st->dirty_mask=CALC_DIRTY_FULL;
    }
    st->shift=0;
    refreshIndicators(st,false);
}

static void finishCalcExit(CalcState *st,int how) {
    st->exit_code=how;
    if (how==CALC_EXIT_HOME && st->eval_pending && st->engine.isBusy()) {
        st->home_wait=true;
        st->home_cancel=false;
        SystemDrawCalcHome(KEY_HOME,false);
    } else st->running=false;
}

static __attribute__((noinline)) void swapCalcDrafts(CalcState *st) {
    if (st->eval_pending || st->engine.isBusy() || !st->engine.isReady()) {
        setToast(st,UI_TR("Wait for calculation","请等待计算"));
        return;
    }
    // Prepare all storage before touching the active draft or its undo.
    ParkedDraft *p=st->parked;
    if (!p) {
        void *memory=malloc(sizeof(ParkedDraft));
        if (memory) p=new (memory) ParkedDraft{};
    }
    NaturalSession *n=st->natural;
    if (p && n && n->armed && !p->undo)
        p->undo=static_cast<CalcEditor*>(malloc(sizeof(CalcEditor)));
    if (!p || (n && n->armed && !p->undo)) {
        if (p!=st->parked) free(p);
        setToast(st,UI_TR("No RAM for another draft","内存不足，草稿保留"));
        return;
    }
    st->parked=p;
    std::swap(st->editor,p->editor);
    const int oldAlpha=st->alpha;
    st->alpha=p->alpha;
    p->alpha=oldAlpha;
    p->activeB=!p->activeB;
    if (n) {
        if (n->armed && p->armed) std::swap(n->undo,*p->undo);
        else if (n->armed) *p->undo=n->undo;
        else if (p->armed) n->undo=*p->undo;
        std::swap(n->armed,p->armed);
        std::swap(n->expanded,p->expanded);
        std::swap(n->menu,p->menu);
        n->cursor=n->anchor=-1;
        n->hint[0]=0;
    } else {
        // A deliberate mode change can retire display-specific undo;
        // authoritative ASCII, caret and Wrap never depend on the mode.
        p->armed=p->expanded=p->menu=false;
    }
    if (!p->armed) { free(p->undo); p->undo=nullptr; }
    st->hist_focus=-1;
    st->hist_hscroll=0;
    st->editor.changed_from=0;
    st->toast_until_ms=0;
    resetCursorBlink(st);
    refreshIndicators(st,false);
    st->dirty_mask=CALC_DIRTY_FULL;
}

static void dispatchKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st == NULL) return;
    SystemNotifyUserActivity();
    if (st->copy_hint) endCopyHint(st);
    if (st->mode != MODE_PLOT) st->plot_trace_slope = false;
    // This advisory must not cover the next popup (especially VARS).
    if (st->toast_until_ms &&
        (!strcmp(st->toast_msg, ramToast(false)) || !strcmp(st->toast_msg, ramToast(true)))) {
        st->toast_until_ms = 0;
        st->dirty_mask |= CALC_DIRTY_HIST;
    }
    if (st->natural && st->natural->deleteBlocked && key==KEY_BACKSPACE) return;
    if (st->natural && st->natural->deleteStart>=0 &&
        (key!=KEY_BACKSPACE || st->shift || st->popup || st->mode!=MODE_CALC ||
         st->hist_focus>=0 || st->editor.wrap || st->engine.isBusy())) {
        clearNaturalDelete(st);
        // ON normally clears; F6 normally opens Plot. While the range is
        // marked, either physical key cancels just that pending deletion.
        if (!st->shift && (key==KEY_ON || key==KEY_F6)) {
            resetCursorBlink(st);
            return;
        }
    }
    // Modal decisions and view navigation precede editing-key retirement:
    // changing the caret or draft must not be mistaken for a text edit.
    if (!st->home_wait && st->var_gate!=GRID_RETURNING) {
        if (st->popup==POPUP_DRAFT_EXIT) {
            if (is_repeat) return;
            if (key==KEY_F6 || key==KEY_ON) {
                closePopup(st);
                st->var_gate=GRID_RETURNING;
                refreshIndicators(st,false);
            } else if (key==KEY_F5 && (st->var_gate&GRID_ARMED) && !(st->var_gate&GRID_HOLD_F5))
                finishCalcExit(st,st->popup_sel);
            return;
        }
        if (st->popup==POPUP_NONE && !is_repeat && parkingWouldLoseDraft(st) &&
            ((key==KEY_HOME && !st->shift) || (key==KEY_ON && st->shift))) {
            askDraftExit(st,key==KEY_HOME ? CALC_EXIT_HOME : CALC_EXIT_SHUTDOWN);
            return;
        }
        if (!st->popup && key==KEY_VIEWS &&
            (st->mode==MODE_CALC || (st->mode==MODE_SYMB && st->plot_editing_fx))) {
            if (is_repeat) return;
            if (st->mode==MODE_CALC && st->shift) {
                st->shift=0;
                st->dirty_mask|=CALC_DIRTY_HINT|CALC_DIRTY_SOFT;
                refreshIndicators(st,false);
                swapCalcDrafts(st);
                return;
            }
            if (!st->shift) {
                if ((st->mode==MODE_CALC && st->hist_focus>=0) ||
                    st->engine.isBusy() || st->eval_pending) return;
                int width;
                CalcEditor *ed=activeEditor(st,&width);
                if (!ed->len) return;
                const int slot=st->natural && ed==&st->editor ?
                    CalcNaturalEdit::nextSlot(ed->buf,ed->cursor) : -1;
                bool moved=slot>=0 && slot!=ed->cursor;
                if (moved) {
                    ed->cursor=slot;
                    ed->fresh.added=0;
                    editorUpdateScroll(ed,width);
                } else if (slot<0) {
                    const int previous=ed->fresh.added;
                    moved=editorJumpArgument(ed,width,true);
                    if (!moved) ed->fresh.added=previous;
                }
                if (moved) {
                    // Undo's pre-edit caret is meaningful only until navigation.
                    if (st->natural && ed==&st->editor) st->natural->armed=false;
                    resetCursorBlink(st);
                    st->dirty_mask|=CALC_DIRTY_ED;
                }
                return;
            }
        }
    }
    if (st->natural && st->natural->armed && key!=KEY_SHIFT) {
        st->natural->armed=false;
        if (!is_repeat && key==KEY_BACKSPACE && !st->shift && !st->popup &&
            st->mode==MODE_CALC && st->hist_focus<0 && !st->engine.isBusy() && !st->eval_pending &&
            (st->natural->undo.wrap ||
             CalcNaturalEdit::completeAtomStart(st->editor.buf,st->editor.cursor,st->editor.len)<0)) {
            st->editor=st->natural->undo;
            st->editor.changed_from=0; st->editor.fresh.added=FreshEdit::Held;
            resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_SOFT|CALC_DIRTY_HINT;
            return;
        }
    }
    if ((st->editor.fresh.added || st->plot_edit.fresh.added) &&
        freshKey(st,key,is_repeat)) return;

    // HOME can show the actual launcher without terminating a pending
    // expression. The current UI loop still owns the FIFO and CalcState.
    // Until completion only navigation, resume and cancel are enabled.
    if (st->home_wait) {
        if (key == KEY_APPS) {
            st->home_wait = false;
            refreshIndicators(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ON && !st->home_cancel && st->engine.isBusy()) {
            st->engine.abortCurrent();
            st->home_cancel = true;
            SystemDrawCalcHome(key, true);
        } else if (key == KEY_HOME || key == KEY_UP || key == KEY_DOWN ||
                   key == KEY_LEFT || key == KEY_RIGHT) {
            SystemDrawCalcHome(key, st->home_cancel);
        }
        return;
    }

    // The displayed interval owns this bounded request until its reply.
    if (st->popup == POPUP_INTEGRAL && st->follow_root) {
        if (!is_repeat && (key == KEY_ON || key == KEY_F6) && st->engine.isBusy())
            st->engine.abortCurrent();
        return;
    }

    // VARS and Grid share a union. Keep the gate outside it so the exact
    // approved name and slot survive both the prompt and its cancellation.
    if (st->var_gate==GRID_RETURNING) return;
    if (st->popup==POPUP_CONFIRM) {
        if (is_repeat) return;
        if (key==KEY_F5 || key==KEY_ENTER) {
            const uint8_t held=key==KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER;
            if ((st->var_gate&GRID_ARMED) && !(st->var_gate&held)) {
                applyMenuAction(st,st->popup_sel);
                st->var_gate=GRID_RETURNING;
            }
            return;
        }
        if (key==KEY_F6 || (key==KEY_ON && !st->shift)) {
            closePopup(st);
            st->var_gate=GRID_RETURNING;
            return;
        }
    }
    if (st->popup==POPUP_PURGE) {
        if (is_repeat) return;
        const bool yes=key==KEY_F5 || key==KEY_ENTER;
        if (yes) {
            if (!(st->var_gate&GRID_ARMED) ||
                (st->var_gate&(key==KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER))) return;
            const auto &item=st->vars_list.items[st->popup_sel];
            if (!item.truncated_name && st->engine.beginPurgeVar(item.name)) st->purge_pending=true;
            else setToast(st,UI_TR("Variable unchanged","变量未改动"));
        } else if (key!=KEY_F6 && key!=KEY_ON && key!=KEY_APPS && key!=KEY_HOME) return;
        st->popup=POPUP_VARS;
        st->var_gate=GRID_RETURNING;
        st->dirty_mask=CALC_DIRTY_FULL;
        return;
    }

    // No queued digits, saves, shortcuts or repeats may pass a rejected
    // cell edit; dismiss only after its explanation has been drawn.
    if (gridPopup(st->popup) && st->grid.inputError) {
        if (st->grid.errorShown && !is_repeat &&
            (key == KEY_F6 || key == KEY_ON)) {
            st->grid.inputError = nullptr;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    // Pending I/O owns the mailbox. A key must not replace the active
    // editor or cause a second save before the first reply is consumed.
    if (gridPopup(st->popup) && st->grid.pending) {
        if (key == KEY_ON && !st->shift &&
            (st->grid.data.cmd == GRID_SAVE || st->grid.data.cmd == GRID_STATS))
            st->engine.abortCurrent();
        st->shift = 0;
        return;
    }
    if (gridPopup(st->popup) && gridDecision(st, key, is_repeat)) return;
    if (gridPopup(st->popup) && st->grid.editing && st->grid.dirty &&
        (key == KEY_APPS || key == KEY_HOME || (key == KEY_ON && st->shift))) {
        st->shift = 0;
        // Never display "F5: Save" while F5 still means discard.
        st->grid.confirm = GRID_PROMPT_NONE;
        st->grid.after_save = 0;
        setToast(st, UI_TR("F5: Save    F6: Back","F5 保存 F6 返回"));
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_SOFT;
        return;
    }
    if (gridPopup(st->popup) && !st->shift && key == KEY_ON) {
        gridKey(st, KEY_F6);
        return;
    }

    /* Global SHIFT + ON -> Shutdown */
    if (!is_repeat && key == KEY_ON && st->shift != 0) {
        st->shift=0;
        if (parkingWouldLoseDraft(st)) askDraftExit(st,CALC_EXIT_SHUTDOWN);
        else finishCalcExit(st,CALC_EXIT_SHUTDOWN);
        return;
    }

    if ((st->popup==POPUP_DESK || st->popup==POPUP_PATHS) && key!=KEY_SHIFT && key!=KEY_HOME) {
        if (st->popup==POPUP_PATHS) pathKey(st,key,is_repeat);
        else deskKey(st,key,is_repeat);
        return;
    }
    if ((st->popup==POPUP_DESK || st->popup==POPUP_PATHS) && st->shift && key==KEY_HOME) {
        st->shift=0;
        refreshIndicators(st,false);
        st->dirty_mask=CALC_DIRTY_FULL;
        return;
    }
    if (st->popup==POPUP_REGION && key!=KEY_SHIFT && key!=KEY_HOME &&
        key!=KEY_APPS && key!=KEY_ON) {
        regionKey(st,key,is_repeat);return;
    }
    if (st->popup==POPUP_GUIDE && key!=KEY_SHIFT && key!=KEY_HOME) {
        guideKey(st,key,is_repeat);return;
    }
    if (st->popup==POPUP_GUIDE && key==KEY_HOME && st->shift) {
        st->shift=0;refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    /* Modifiers */
    if (alphaOnce(st->alpha) && key!=KEY_ALPHA && takeAlphaOnce(st,key)) return;
    if (!is_repeat && key == KEY_SHIFT) {
        st->shift = (st->shift == 0) ? 1 : 0;
        if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
        refreshIndicators(st, false);
        st->dirty_mask |= st->mode==MODE_CALC && !st->popup && st->hist_focus<0 ?
                          CALC_DIRTY_HINT : CALC_DIRTY_TOP;
        return;
    }
    if (!is_repeat && key == KEY_ALPHA) {
        if (st->popup==POPUP_RECURRENCE) {
            st->shift=0;
            refreshIndicators(st,false);
            st->dirty_mask|=CALC_DIRTY_TOP;
            recurrenceKey(st,key);
            return;
        }
        const int oldAlpha=st->alpha;
        if (st->shift != 0) {
            /* SHIFT+ALPHA = lowercase alpha toggle */
            if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
            st->shift = 0;
            st->alpha = (st->alpha == 2) ? 0 : 2;
        } else {
            /* One-shot cycles lower → upper → off; locked mode keeps its original cycle. */
            if (!st->alpha) {
                st->alpha=2;
                if (st->quick_alpha && alphaEditor(st)) {
                    const CalcEditor *ed=activeEditor(st,nullptr);
                    if (!editorInString(ed->buf,ed->cursor)) st->alpha=ALPHA_ONCE;
                }
            } else if (st->alpha==ALPHA_ONCE) {
                st->alpha=ALPHA_UPPER_ONCE;
            } else {
                st->alpha=st->alpha==1 || st->alpha==ALPHA_UPPER_ONCE ? 0 : 1;
            }
        }
        refreshIndicators(st, false);
        const bool partial=st->mode==MODE_CALC &&
            (!oldAlpha || alphaOnce(oldAlpha)) && (!st->alpha || alphaOnce(st->alpha));
        st->dirty_mask |= partial ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
        if (st->plot_edit.wrap) st->dirty_mask |= CALC_DIRTY_ED | CALC_DIRTY_SOFT;
        return;
    }

    if ((st->editor.wrap || st->plot_edit.wrap || (st->shift && key==KEY_F1)) &&
        handleWrapKey(st,key,is_repeat)) return;

    // Navigation cancels a late solver jump. Merely opening the analysis
    // menu (or attempting to copy while waiting) is not navigation. The
    // normal end-of-frame poll can still adopt the newly finished point.
    if (key != KEY_ON && st->follow_root &&
        !(st->mode == MODE_PLOT &&
          ((st->popup == POPUP_NONE && (key == KEY_MATH || (key == KEY_F4 && st->shift))) ||
           (st->popup == POPUP_PLOT_CALC && traceCopyKey(key)))))
        st->follow_root = false;

    // Never let an auxiliary shortcut free a draft behind the user's back.
    if (st->shift && (key == KEY_HOME || key == KEY_VIEWS) &&
        (st->popup == POPUP_MATRIX || st->popup == POPUP_LIST ||
         st->popup == POPUP_PLOT_SETUP || st->popup == POPUP_NUM_SETUP ||
         st->popup == POPUP_JUMP_X || st->popup == POPUP_INTEGRAL ||
         st->popup == POPUP_RECURRENCE)) {
        st->shift = 0;
        if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
        setToast(st, UI_TR("Finish editing or press F6","请完成编辑或按 F6"));
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* Unshifted HOME returns to the launcher. Keep SHIFT+HOME for Modes. */
    if (!is_repeat && key == KEY_HOME) {
        if (st->shift != 0) {
            openModesPopup(st);
            refreshIndicators(st, false);
            return;
        }
        if (parkingWouldLoseDraft(st)) askDraftExit(st,CALC_EXIT_HOME);
        else finishCalcExit(st,CALC_EXIT_HOME);
        return;
    }

    /* APPS selects the editor without reinitializing the CAS session. */
    if (!is_repeat && key == KEY_APPS) {
        if (st->shift != 0) {
            if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
            st->shift = 0;
            setToast(st, "ExistOS HP39gII | Giac CAS");
            refreshIndicators(st, false);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return;
        }
        returnToCalc(st);
        return;
    }

    /* Global ON (unshifted) -> Cancel / Close / Clear / Back to Calc */
    if (!is_repeat && key == KEY_ON) {
        if (st->engine.isBusy()) {
            st->plot_compile_queue = 0U;
            st->plot_autocenter_pending = st->plot_autofit_pending = false;
            st->engine.abortCurrent();
            setToast(st, UI_TR("Cancelling...","正在取消…"));
        } else if (st->popup != POPUP_NONE) {
            closePopup(st);
        } else if (st->plot_editing_fx) {
            st->plot_editing_fx = false;
            markSymbEdit(st);
        } else if (st->mode == MODE_CALC && st->hist_focus >= 0) {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_CALC && st->editor.len > 0) {
            editorClear(&st->editor);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        } else if (st->mode==MODE_TABLE) {
            handleTableKey(st,KEY_F6);
        } else if (st->mode != MODE_CALC) {
            st->mode = MODE_CALC;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    // Outside Calc, the existing physical view keys and F6 already
    // provide direct navigation. Do not put another picker or Back here.
    if (!is_repeat && key==KEY_VIEWS) {
        if (st->shift && st->popup==POPUP_NONE) openHelpPopup(st);
        else st->shift=0;
        refreshIndicators(st,false);
        st->dirty_mask|=CALC_DIRTY_TOP;
        return;
    }

    if (is_repeat && key == KEY_BACKSPACE &&
        (st->hist_focus >= 0 || st->popup == POPUP_VARS ||
         (st->mode == MODE_SYMB && !st->plot_editing_fx))) return;

    const bool consume_shift = st->shift != 0;
    const bool had_shift_soft = consume_shift && softbarHasShift(st);
    const bool argument=(key==KEY_UP || key==KEY_DOWN) &&
                        (st->mode==MODE_SYMB || st->editor.len);
    if (consume_shift && (key==KEY_F2 || argument) && st->popup==POPUP_NONE &&
        ((st->mode==MODE_CALC && st->hist_focus<0) || (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed=activeEditor(st,&width);
        const int slot=(argument && key==KEY_DOWN && st->natural && ed==&st->editor)
                       ? CalcNaturalEdit::nextSlot(ed->buf,ed->cursor) : -1;
        if (slot>=0) { ed->cursor=slot; editorUpdateScroll(ed,width); }
        const bool moved=slot>=0 || (argument ? editorJumpArgument(ed,width,key==KEY_DOWN) : editorJumpPair(ed,width));
        const char *const pairMissing=UI_TR("Pair: no matching bracket","没有配对括号");
        const char *const nextMissing=UI_TR("Arg: no next argument","没有下一个参数");
        const char *const prevMissing=UI_TR("Arg: no previous argument","没有上一个参数");
        if (!moved) {
            setToast(st,!argument ? pairMissing : key==KEY_DOWN ? nextMissing : prevMissing);
        } else {
            if (st->toast_until_ms &&
                (!strcmp(st->toast_msg,pairMissing) || !strcmp(st->toast_msg,nextMissing) ||
                 !strcmp(st->toast_msg,prevMissing))) {
                st->toast_until_ms=0;
                st->dirty_mask|=CALC_DIRTY_HIST;
            }
            resetCursorBlink(st);
            st->dirty_mask|=CALC_DIRTY_ED;
        }
    } else if (st->mode == MODE_SYMB) {
        handleSymbKey(st, key);
    } else if (st->mode == MODE_TABLE) {
        handleTableKey(st, key);
    } else if (st->mode == MODE_PLOT) {
        handlePlotKey(st, key, is_repeat);
    } else {
        handleCalcKey(st,key,is_repeat);
    }
    // SHIFT is one-shot even if the popup ignores this key. Otherwise
    // pressing ON to dismiss the popup can unexpectedly power off.
    if (consume_shift) {
        st->shift = 0;
        const bool hint_only = st->mode == MODE_CALC && !st->popup && st->hist_focus < 0;
        st->dirty_mask |= hint_only ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
        if (had_shift_soft || softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
    }

    refreshIndicators(st, false);
}

/* ============================================================================
 * Engine Result Polling
 * ============================================================================ */

static void pollEngineResults(CalcState *st) {
    if (st == NULL) return;

    bool context_changed = false;
    if (gridPopup(st->popup) && st->grid.pending && st->engine.takeGrid(&st->grid.data))
        context_changed = finishGrid(st);
    if (st->engine.takeEvalResult(&st->tmp_eval)) {
#ifdef HP39_TIMING_CARD
        if (st->tmp_eval.status==CALC_OK)
            hp39_last_calc_ms=st->tmp_eval.elapsed_ms;
#endif
        // A result or cancellation can retire an in-flight editor job
        // without another key; never carry an auto-edit across that edge.
        st->editor.fresh.added=st->plot_edit.fresh.added=0;
        context_changed = true;
        st->eval_pending = false;
        if (!strncmp(st->toast_msg+(st->toast_msg[0]==UI_UTF8_MARK[0]),"F<>D:",5)) st->toast_until_ms=0;
        if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
        if (st->tmp_eval.status == CALC_ERR_ABORTED) {
            setToast(st, st->engine.cancelledStoreHint() ?
                     UI_TR("Stopped; vars may have changed","已停止，变量可能已改动") : UI_TR("Cancelled","已取消"));
        } else if (st->tmp_eval.status == CALC_ERR_SOLVE_TARGET) {
            setToast(st, st->tmp_eval.output);
        } else {
            bool is_err = (st->tmp_eval.status != CALC_OK);
            const char *out_str = st->tmp_eval.output;
            if (out_str[0] == '\0') {
                if (st->tmp_eval.status == CALC_ERR_SYNTAX) out_str = "Syntax error";
                else if (st->tmp_eval.status == CALC_ERR_MEMORY) out_str = "Out of memory";
                else if (st->tmp_eval.status == CALC_ERR_EVAL) out_str = "Eval error";
                else out_str = "0";
            }

            const auto &out=st->tmp_eval;
            const bool pages=out.matrix==MatrixPreview::Paged;
            const bool matrix=out.matrix==MatrixPreview::Ready || pages;
            histAppend(st, st->pending_expr, out_str, matrix ? st->engine.matrixView() : out.alternate,
                       is_err, out.is_approx, false, out.matrix, out.matrix_digits);
            if (matrix) st->live_shape=out.matrix_shape;
            if (pages) st->dirty_mask|=CALC_DIRTY_SOFT;
            if (st->engine.ramHint()) setToast(st, ramToast(matrix && is_err));
            else if (matrix && is_err) setToast(st,pages ? UI_TR("F3: rows; Ans kept","F3 查看行，保留 Ans") : UI_TR("F3: preview; Ans kept","F3 预览，保留 Ans"));
            st->history_dirty = true;
            if (st->eval_from_editor && !is_err && evalDraftUnchanged(st)) {
                editorClear(&st->editor);
            }
        }
        resetCursorBlink(st);
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
    }

    // There is no second command in flight alongside a pending eval.
    // In launcher mode consume its result, but never queue a resample.
    if (st->home_wait) return;

    /* Detect async CAS context init completion */
    if (!st->cas_was_ready && st->engine.isReady()) {
        st->cas_was_ready = true;
        if (st->engine.varsReadFailed()) setToast(st, UI_TR("VARS read failed - session only","变量读取失败，仅本次有效"));
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (st->engine.takeVarsList(&st->vars_list)) {
        st->vars_pending = false;
        // A list reply can precede the next animation tick. Do not leave
        // BUSY in the status bar over an already interactive variable list.
        st->dirty_mask |= CALC_DIRTY_TOP;
        refreshIndicators(st, false);
        if (st->popup == POPUP_VARS && st->popup_sel >= st->vars_list.count) {
            st->popup_sel = (st->vars_list.count > 0) ? (st->vars_list.count - 1) : 0;
            if (st->vars_scroll > st->popup_sel) st->vars_scroll = st->popup_sel;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (st->engine.takePurgeDone()) {
        context_changed = true;
        st->purge_pending = false;
        st->dirty_mask |= CALC_DIRTY_TOP;
        refreshIndicators(st, false);
        st->vars_list.count = 0;
        if (st->popup == POPUP_VARS && st->engine.beginListVars()) {
            st->vars_pending = true;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (CalcPlotData *result = st->engine.takePlotResult()) {
        st->plot_pending = false;
        int slot = (result->slot >= 0 && result->slot < CALC_PLOT_SLOTS) ? result->slot : 0;
        if (plotSlotEnabled(st, slot) && !plotSlotPending(st, slot) &&
            st->plot_pending_revision == st->plot_revision[slot]) {
            if (result->aborted) {
                setToast(st, UI_TR("Plot cancelled","已取消绘图"));
            } else if (st->plot_pending_deg == st->deg_mode &&
                       result->x_min == st->plot_x_min && result->x_max == st->plot_x_max &&
                       (!result->is_implicit ||
                        (result->y_min == st->plot_y_min && result->y_max == st->plot_y_max))) {
                if (slot == st->measured_slot) st->measured_slot = -1;
                st->plot_data[slot].adoptResult(*result);
                st->plot_deg_compiled[slot] = st->plot_pending_deg;
                if (!st->plot_data[slot].valid && st->plot_data[slot].err_msg[0] != '\0' &&
                    activePlotCount(st) > 1) {
                    snprintf(st->scratch, sizeof(st->scratch), "f%d: %s",
                             slot + 1, st->plot_data[slot].err_msg);
                    setToast(st, st->scratch);
                }
            } else if (st->plot_pending_deg == st->deg_mode) {
                /* Viewport changed while compiling (e.g. vertical pan on implicit plot) */
                queuePlotCompile(st, slot);
            }
        }
        settlePlotView(st);
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    CalcRootResult root;
    const bool got_root = st->engine.takePlotRoot(&root);
    if (got_root) {
        refreshIndicators(st, false);
        if (root.action == PLOT_INTEGRAL && st->popup == POPUP_INTEGRAL && st->follow_root) {
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
        } else st->dirty_mask = CALC_DIRTY_FULL;
    }
    if (got_root && st->follow_root && st->mode == MODE_PLOT &&
        !st->plot_pending && st->plot_compile_queue == 0U &&
        plotSlotEnabled(st, st->plot_root_slot1) &&
        (root.action != PLOT_INTERSECTION || plotSlotEnabled(st, st->plot_root_slot2))) {
        showPlotAnalysis(st, st->plot_root_slot1, root);
    }
    if (got_root) st->follow_root = false;

    if (context_changed) {
        // Even a fast RPN program may contain folded values of CAS variables.
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
            if (st->engine.plotUsesCas(slot))
                invalidatePlotSlot(st, slot);
        }
    }
    if (st->engine.takeResetDone()) {
        context_changed = true;
        st->reset_pending = false;
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) invalidatePlotSlot(st, slot);
        setToast(st, UI_TR("CAS restarted","CAS 已重启"));
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST);
    }

    if (context_changed && (st->mode == MODE_PLOT || st->mode == MODE_TABLE))
        resamplePlot(st);
    else
        startQueuedPlotCompile(st);
}

} /* namespace */

/* ============================================================================
 * Public Entry Point
 * ============================================================================ */

static int runCalcView(UI_Display *disp, bool desk, unsigned shortcut=0) {
    if (disp == NULL || !disp->hasBuffer()) {
        return CALC_EXIT_HOME;
    }

    /* Non-fatal malloc: avoids triggering fatal vApplicationMallocFailedHook if heap is tight */
    void *raw = malloc(sizeof(CalcState));
    if (raw == NULL) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("Out of memory","内存不足"),
                           UI_TR("Returning...","正在返回…"));
        vTaskDelay(pdMS_TO_TICKS(1000));
        return CALC_EXIT_HOME;
    }

    CalcState *st = new (raw) CalcState();
    st->deg_mode = config_get_calc_deg();
    st->approx_mode = config_get_calc_approx();
    st->pretty_mode = config_get_calc_pretty();
    st->quick_alpha = config_get_calc_alpha_once();

    if (!st->engine.start()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("CAS failed to start","CAS 启动失败"),
                           UI_TR("Returning...","正在返回…"));
        vTaskDelay(pdMS_TO_TICKS(1200));
        st->~CalcState();
        free(st);
        return CALC_EXIT_HOME;
    }

    loadHistory(st);
    if (config_get_calc_natural()) setNaturalInputMode(st,true);
    drainKeyFifo();

    st->last_sec = UIClockSample();
    st->last_hm = UIClockMinute(st->last_sec);
    {
        uint32_t mv = ll_get_bat_voltage();
        st->last_batt_dv = (mv < 400U) ? 0U : (mv / 100U);
    }
    st->last_blink_ms = ll_get_time_ms();
    st->last_busy_ms = st->last_blink_ms;

    if (desk) {
        openDesk(st);
        if (st->popup==POPUP_DESK && shortcut==KEY_0) deskKey(st,KEY_F4,false);
        else if (st->popup==POPUP_DESK && (shortcut==KEY_1 ||
            shortcut==KEY_3 || shortcut==KEY_7 || shortcut==KEY_8 || shortcut==KEY_9))
            deskKey(st,shortcut,false);
    }
    refreshIndicators(st, true);
    renderScreen(disp, st);

    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;

    while (st->running) {
        SystemUICheckSuspendPoint();
        if (!st->engine.isRunning()) {
            UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("CAS unavailable","CAS 不可用"),
                               UI_TR("Returning...","正在返回…"));
            vTaskDelay(pdMS_TO_TICKS(1200));
            break;
        }

        // The worker may still be restoring L/M data at launch. Open the
        // native catalog only once it is ready, never initialize a second CAS.
        if (!desk && shortcut && st->engine.isReady()) {
            openGrid(st,shortcut==KEY_4);
            shortcut=0;
        }

        // UI_Resume restores an empty shared framebuffer. A cursor blink,
        // trace move or popup delta is not a valid base image after resume.
        const bool restored=UIForceRefresh;
        if (restored) {
            UIForceRefresh=false;
            held_key=0xFFFFU;
            refreshIndicators(st,true);
            if (st->home_wait) SystemDrawCalcHome(0,st->home_cancel);
        }

        /* Drain FIFO key events */
        uint32_t ev;
        while (st->running && (ev = ll_vm_pop_key()) != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U) {
                if (((gridPopup(st->popup) && st->grid.pending) ||
                     (st->popup == POPUP_INTEGRAL && st->follow_root)) && !st->engine.isBusy())
                    pollEngineResults(st);
                CalcMode prev_mode = st->mode;
                CalcPopup prev_popup = st->popup;
                bool prev_plot_ed = st->plot_editing_fx;
                // A held w/space must not turn into -/+ after the one-shot;
                // a held BS used to cancel it must not erase the draft.
                bool once = alphaOnce(st->alpha);

                // Analysis, NUM, switching tools and new presses in the
                // same FIFO burst always observe full-precision samples.
                if (st->plot_motion) finishViewport(st);
                dispatchKey(st, key, false);

                if (st->running && isRepeatableKey(key) &&
                    !(once && (key==KEY_SUBTRACTION || key==KEY_PLUS || key==KEY_BACKSPACE)) &&
                    !(gridPopup(st->popup) && (st->grid.decisionGate || st->grid.confirm == GRID_PROMPT_DELETE)) &&
                    st->mode == prev_mode &&
                    st->popup == prev_popup &&
                    st->plot_editing_fx == prev_plot_ed) {
                    held_key = key;
                    next_repeat_ms = ll_get_time_ms() + KEY_REPEAT_DELAY_MS;
                } else {
                    held_key = 0xFFFFU;
                }
            } else {
                if (key==KEY_BACKSPACE && st->natural) {
                    st->natural->deleteBlocked=false;
                    if (st->natural->deleteStart>=0) st->natural->deleteReleased=true;
                }
                if (st->popup==POPUP_PURGE || st->popup==POPUP_DRAFT_EXIT || st->popup==POPUP_CONFIRM) {
                    if (key==KEY_F5) st->var_gate&=~GRID_HOLD_F5;
                    if (key==KEY_ENTER) st->var_gate&=~GRID_HOLD_ENTER;
                }
                if (gridPopup(st->popup) && st->grid.confirm == GRID_PROMPT_DELETE) {
                    if (key == KEY_F5) st->grid.decisionGate &= ~GRID_HOLD_F5;
                    if (key == KEY_ENTER) st->grid.decisionGate &= ~GRID_HOLD_ENTER;
                }
                if (key == held_key) {
                    held_key = 0xFFFFU;
                }
            }
        }

        if (!st->running) break;
        // A release can be coalesced with a bitmap update. Requiring an
        // already presented range also prevents same-FIFO confirm.
        if (st->natural && (st->natural->deleteBlocked ||
            (st->natural->deleteStart>=0 && !st->natural->deleteReleased)) &&
            !ll_vm_is_key_down(KEY_BACKSPACE)) {
            st->natural->deleteBlocked=false;
            if (st->natural->deleteStart>=0) st->natural->deleteReleased=true;
        }

        /* Smooth key-repeat (260 ms initial delay, 45 ms repeat cadence) */
        if (held_key != 0xFFFFU) {
            if (ll_vm_is_key_down(held_key) != 0U) {
                uint32_t now = ll_get_time_ms();
                if ((int32_t)(now - next_repeat_ms) >= 0) {
                    next_repeat_ms = now + KEY_REPEAT_RATE_MS;
                    dispatchKey(st, held_key, true);
                }
            } else {
                held_key = 0xFFFFU;
            }
        }

        if (!st->running) break;

        // Also settle a dropped key-up when the physical line goes low.
        if (held_key == 0xFFFFU && st->plot_motion) finishViewport(st);
        /* Poll async CAS / Plot worker results */
        pollEngineResults(st);
        if (st->home_wait) {
            if (!st->eval_pending) break;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        uint32_t now_ms = ll_get_time_ms();

        /* Expire transient toast */
        expireCopyHint(st,now_ms);
        if (st->toast_until_ms != 0U && (int32_t)(now_ms - st->toast_until_ms) >= 0) {
            st->toast_until_ms = 0U;
            st->dirty_mask |= CALC_DIRTY_HIST;
        }

        /* Busy indicator animation (4 Hz, TopBar-only 14-row redraw to avoid VRAM thrashing) */
        if (st->engine.isBusy()) {
            if ((uint32_t)(now_ms - st->last_busy_ms) >= BUSY_ANIM_MS) {
                st->last_busy_ms = now_ms;
                st->busy_anim = (uint8_t)((st->busy_anim + 1U) % 3U);
                st->dirty_mask |= CALC_DIRTY_TOP;
            }
        }

        // Blink through the regular dirty path even if a top-bar update is
        // already pending: the software and visible cursor must stay in sync.
        bool has_cursor =
            ((st->mode == MODE_CALC && st->hist_focus < 0 && st->popup == POPUP_NONE &&
              !st->engine.isBusy()) ||
             (st->mode == MODE_SYMB && st->plot_editing_fx && st->popup == POPUP_NONE));
        if (has_cursor && (uint32_t)(now_ms - st->last_blink_ms) >= CURSOR_BLINK_MS) {
            st->last_blink_ms = now_ms;
            st->cursor_visible = !st->cursor_visible;
            st->dirty_mask |= CALC_DIRTY_ED;
        }

        if (!st->engine.isBusy() && SystemCheckAutoPowerOff()) {
            st->exit_code = CALC_EXIT_SHUTDOWN;
            st->running = false;
            break;
        }
        /* Only repaint the status bar when HH:MM, session mode or battery changes. */
        uint32_t cur_sec = UIClockSample();
        if (cur_sec != st->last_sec) {
            st->last_sec = cur_sec;
            {
                const uint32_t cur_hm = UIClockMinute(cur_sec);
                uint32_t mv = ll_get_bat_voltage();
                uint32_t cur_dv = (mv < 400U) ? 0U : (mv / 100U);
                if (cur_hm != st->last_hm || cur_dv != st->last_batt_dv) {
                    st->last_hm = cur_hm;
                    st->last_batt_dv = cur_dv;
                    if (st->mode == MODE_CALC) st->dirty_mask |= CALC_DIRTY_TOP;
                    if (st->popup == POPUP_GUIDE || st->popup == POPUP_DESK || st->popup == POPUP_PATHS ||
                        (gridPopup(st->popup) && st->grid.ops.active))
                        st->dirty_mask |= CALC_DIRTY_FULL;
                }
            }
        }

        // Apply after polling: a queued key or worker reply can otherwise
        // replace the full repaint with a delta in the very same tick.
        if (restored) st->dirty_mask=CALC_DIRTY_FULL;
        if (st->dirty_mask != 0U) {
            renderScreen(disp, st);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    // A result may already be in the mailbox when HOME arrives between
    // dispatch and the next UI tick. Do not silently drop that history row.
    if (st->eval_pending && !st->engine.isBusy()) pollEngineResults(st);

    /* Clean teardown: stop worker, persist history & config, reset LCD indicators, free heap */
    st->engine.stop();
    if (st->engine.varsUnsavedAfterStop()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("Variables not saved","变量未保存"),
                           st->engine.varsReadFailed() ? UI_TR("Read failed: check storage","读取失败，请检查存储") :
                                                       UI_TR("Check M/L size and storage","请检查 M/L 大小和存储"));
        vTaskDelay(pdMS_TO_TICKS(1500));
    } else if (st->engine.varsOmittedAfterStop()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator", "计算"),
                           UI_TR("Some new values not saved", "部分新值未保存"),
                           UI_TR("Previously saved values kept", "原有记录保留"));
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    saveHistory(st);
    if (st->history_dirty) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("History not saved","历史未保存"),
                           UI_TR("Check storage","请检查存储"));
        vTaskDelay(pdMS_TO_TICKS(1200));
    }
    config_flush_if_dirty();
    ll_disp_set_indicator(0, -1);
    drainKeyFifo();

    int ret = st->exit_code;
    free(st->natural);
    if (st->parked) {
        free(st->parked->undo);
        free(st->parked);
    }
    st->~CalcState();
    free(st);
    calcPrettyReleaseCache();
    return ret;
}

extern "C" int RunNativeCalc(UI_Display *disp) { return runCalcView(disp,false); }
extern "C" int RunCalcSlots(UI_Display *disp,bool matrix) {
    return runCalcView(disp,false,matrix ? KEY_4 : KEY_7);
}
extern "C" int RunStudyDesk(UI_Display *disp) { return runCalcView(disp,true); }
extern "C" int RunStudyTool(UI_Display *disp,unsigned shortcut) { return runCalcView(disp,true,shortcut); }
