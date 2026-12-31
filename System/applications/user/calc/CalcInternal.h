#pragma once
#include "../../../graphics/UILang.h"
#include "CalcApp.h"
#include "CalcNaturalEdit.h"
#include "CalcNaturalView.h"
#include "CalcCatalog.h"
#include "CalcEngine.h"
#include "CalcDecimal.h"
#include "CalcHistory.h"
#include "CalcPairs.h"
#include "CalcFields.h"
#include "CalcRecurrence.h"
#include "CalcPretty.h"
#include "CalcPlotPaper.h"
#include "CalcTraceLine.h"
#include "CalcMixedPlot.h"
#include "CalcGraphNav.h"
#include "CalcToolPlot.h"
#include "CalcDataOverlay.h"
#include "CalcHost.h"
#include "CalcGraphMenu.h"
#include "../workbench/Transfers.h"
#include "CalcLabBook.h"

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "SystemFs.h"
#include "SystemUI.h"
#include "UICore.h"
#include "DatumMenu.h"
#include "UI_Config.h"
#include "CalcStorage.h"
#include "../workbench/PlotRegion.h"
#include "../workbench/DeskPaint.h"
#include "../workbench/GridNavigation.h"
#include "../KeyChars.h"
#include "sys_llapi.h"
#include "UIClock.h"

#include <ctype.h>
#include <float.h>
#include <math.h>
#include <new>
#include <type_traits>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" {
void SystemNotifyUserActivity(void);
extern volatile bool UIForceRefresh;
extern volatile uint32_t UIMediaResumeEpoch;
void *SystemTryBorrowCasBuffer(size_t bytes);
void SystemReleaseCasStack(void);
bool SystemCheckAutoPowerOff(void);
uint32_t getHeapAllocateSize(void);
size_t getTotalHeapCapacity(void);
}

#ifdef __arm__
#define CALC_DRAW_FAST __attribute__((target("arm"), optimize("O2")))
#else
#define CALC_DRAW_FAST
#endif

namespace calc_internal {

/* ============================================================================
 * Shared Constants, Geometry & Enums
 * ============================================================================ */

static const int CALC_HIST_MAX            = 64;
static const int CALC_HIST_LEGACY         = 20;
static const int CALC_HIST_VISIBLE        = 4;
static const size_t CALC_HIST_EXPR_MAX    = CALC_EXPR_MAX;
static const size_t CALC_HIST_RES_MAX     = CALC_OUT_MAX;
static const size_t CALC_HIST_LINE_MAX    = CALC_HIST_EXPR_MAX + CALC_HIST_RES_MAX + 2U;
static const size_t CALC_HIST_RAM_BYTES   = CALC_HIST_LEGACY * (CALC_EXPR_MAX + CALC_OUT_MAX);
static const size_t CALC_HIST_FILE_LEGACY = CALC_HIST_LEGACY * CALC_HIST_LINE_MAX + 1U;
static const size_t CALC_HIST_FILE_MAX    = CALC_HIST_RAM_BYTES + 2U * CALC_HIST_MAX;

static const uint8_t CALC_DIRTY_TOP       = 0x01U;
static const uint8_t CALC_DIRTY_HIST      = 0x02U;
static const uint8_t CALC_DIRTY_ED        = 0x04U;
static const uint8_t CALC_DIRTY_SOFT      = 0x08U;
static const uint8_t CALC_DIRTY_TRACE     = 0x10U;
static const uint8_t CALC_DIRTY_HINT      = CALC_DIRTY_TRACE;
static const uint8_t CALC_DIRTY_POPUP     = 0x20U;
static const uint8_t CALC_DIRTY_TABLE     = 0x40U;
static const uint8_t CALC_DIRTY_RESULT    = CALC_DIRTY_TABLE;
static const uint8_t CALC_DIRTY_TRACE_MODE = CALC_DIRTY_TABLE | CALC_DIRTY_TRACE;
static const uint8_t CALC_DIRTY_PAN       = 0x80U;
static const uint8_t CALC_DIRTY_QUERY     = CALC_DIRTY_PAN;
static const uint8_t CALC_DIRTY_FULL      = 0x0FU;

static const int CALC_HIST_Y0             = 14;
static const int CALC_HIST_Y1             = 91;
static const int CALC_HIST_ITEM_H         = 19;
static const int CALC_HIST_ITEM_STRIDE    = 19;

static const int CALC_ED_Y0               = 92;
static const int CALC_ED_Y1               = 111;
static const int CALC_ED_BOX_X            = 3;
static const int CALC_ED_BOX_Y            = 93;
static const int CALC_ED_BOX_W            = 250;
static const int CALC_ED_BOX_H            = 16;
static const int CALC_ED_TEXT_X           = 7;
static const int CALC_ED_TEXT_Y           = 95;
static const int CALC_ED_VIS_CHARS        = 40;

static const int PLOT_X0                  = plot_paper::left;
static const int PLOT_X1                  = plot_paper::right;
static_assert(PLOT_X1+1==LCD_PIX_W,"native plot paper width");
static const int PLOT_W                   = LCD_PIX_W;
static const int PLOT_Y0                  = plot_paper::top;
static const int PLOT_Y1                  = plot_paper::bottom;
static const int PLOT_H                   = PLOT_Y1-PLOT_Y0+1;
static const int PLOT_SAMPLE_H            = CALC_PLOT_IMPL_H;
static const int PLOT_CAPTION_Y           = 99;
static_assert(PLOT_SAMPLE_H==98&&PLOT_H==PLOT_SAMPLE_H,"Full sampled graph paper");
static constexpr int plotSampleRow(int row){
    return (row*(PLOT_H-1)+(PLOT_SAMPLE_H-1)/2)/(PLOT_SAMPLE_H-1);
}
static_assert(plotSampleRow(0)==0&&plotSampleRow(PLOT_SAMPLE_H-1)==PLOT_H-1,"Full y range");

static const double PLOT_DEFAULT_XMIN     = -6.5;
static const double PLOT_DEFAULT_XMAX     = 6.5;
static const double PLOT_PIXEL_ASPECT     = (double)(PLOT_H - 1) / (double)(PLOT_W - 1);
static const double PLOT_SAMPLE_ASPECT    = double(PLOT_SAMPLE_H-1)/double(PLOT_W-1);
static const double PLOT_DEFAULT_YMIN     = -6.5 * PLOT_SAMPLE_ASPECT;
static const double PLOT_DEFAULT_YMAX     = 6.5 * PLOT_SAMPLE_ASPECT;

static const uint32_t CURSOR_BLINK_MS     = 500U;
static const uint32_t BUSY_ANIM_MS        = 250U;
static const uint32_t TOAST_DURATION_MS   = 1100U;

static constexpr int SYMB_VIS=30;
static constexpr int GRAPH_EDITOR_Y=16;
static constexpr int ALPHA_ONCE=3, ALPHA_UPPER_ONCE=4;
inline bool alphaOnce(int alpha) { return alpha==ALPHA_ONCE || alpha==ALPHA_UPPER_ONCE; }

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
    // 14 retired: keyboard help is a transient overlay, never a scene or modal owner.
    POPUP_JUMP_X     = 15,
    POPUP_CONFIRM,
    POPUP_INTEGRAL,
    POPUP_RECURRENCE,
    POPUP_RESULT_ROWS,
    POPUP_DESK,
    POPUP_GUIDE=23,
    POPUP_REGION,
    POPUP_PURGE,
    POPUP_EQUATION,
    POPUP_MIXED,
    POPUP_INSPECT, POPUP_TRACE_LINE, POPUP_HISTORY
};

static const uint8_t kPlotCurveCol[CALC_PLOT_SLOTS] = { 0, 68, 119, 153 };
static const int PLOT_CALC_COUNT = 12;
static const int TABLE_STEP_COUNT = 6;
static const double kTableSteps[TABLE_STEP_COUNT] = {
    0.1, 0.25, 0.5, 1.0, 0.7853981633974483, 1.5707963267948966
};
static const char *const kTableStepLabels[TABLE_STEP_COUNT] = {
    "0.1", "0.25", "0.5", "1", "pi/4", "pi/2"
};

enum GridPrompt : uint8_t { GRID_PROMPT_NONE, GRID_PROMPT_DELETE, GRID_PROMPT_OMIT };
static constexpr bool gridNeedsDecision(GridPrompt p) { return p==GRID_PROMPT_DELETE; }

enum GridDecision : uint8_t {
    GRID_ARMED=1, GRID_HOLD_F5=2, GRID_HOLD_ENTER=4, GRID_RETURNING=8
};

struct GridEditor {
    CalcGrid data;
    int r, c, op, scroll;
    bool editing, dirty, pending;
    GridPrompt confirm;
    uint32_t after_save;
    uint8_t painted_rows, decisionGate;
    GridRole role;
    DataReturnTarget returnTarget;
    DataSubModal dataModal;
    bool omit_shown;
    union { CalcStats report; char operationResult[CALC_OUT_MAX]; };
    char modalScratch[48]; // CalQuery (28 B) or calc_stats::RepFit (44 B)
    const char *inputError;
    bool errorShown;
    uint8_t historyStage; // 1 destination picker, 2 preview awaiting display
    workbook::Picker ops;
};
static_assert(sizeof(GridEditor) <= 1024 + CALC_HIST_LINE_MAX,
              "grid modal must stay bounded");

inline bool gridPopup(CalcPopup p) { return p == POPUP_MATRIX || p == POPUP_LIST; }

// Heap-backed CalcGrid scratch so Matrix/Solver/Python transfers never reserve
// 665 bytes on the 4 KiB UI task stack.
struct GridBox {
    CalcGrid *p;
    GridBox() : p(static_cast<CalcGrid*>(calloc(1, sizeof(CalcGrid)))) {}
    ~GridBox() { free(p); }
    GridBox(const GridBox&) = delete;
    GridBox& operator=(const GridBox&) = delete;
    CalcGrid &operator*() const { return *p; }
    CalcGrid *operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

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


struct EditorInk {
    uint8_t cells[CALC_ED_VIS_CHARS];
    EditorMarks marks;
    int8_t caret;
    uint8_t offset;
    uint8_t count, hints;
    bool symbols = false;
    uint8_t width = 0;
};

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
// One on-demand packet per visited tool. A packet owns the modal union only
// when parked; the active Desk/Grid has sole ownership otherwise.
struct ScenePocket {
    CalcPopup popup;
    int selection, alpha;
    alignas(8) unsigned char payload[1];
};
static_assert(std::is_trivially_copyable<study::Desk>::value &&
              std::is_trivially_copyable<GridEditor>::value,
              "Hot scenes require stable, relocatable modal storage");
struct CalcState {
    CalcEngine engine;
    NaturalSession *natural=nullptr;

    CalcMode mode;
    CalcPopup popup;
    bool charColumn=false,historySurface=false;
    uint8_t historySheet=0;
    uint8_t keyHelpOverlay=0; // independent page (1..3); never aliases a live popup or uses a second buffer
    datum::DatumTabs calcTabs;
    ScenePocket *scene[8]{}; // six app shortcuts, two legacy direct slot shortcuts
    uint16_t deferredGridKey=0xffff;
    uint8_t activeWork=0, rootRequest=0; // 0=Calc; request 1=HOME, 2=APPS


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
    int8_t eng_shift = 0;   /* Gem #2: ENG exponent shift steps of 3 (-10..+10) */
    int16_t eng_card = -1;  /* Focused history index displayed in ENG mode (-1 = off) */
    bool history_dirty, history_expanded;
    // Read-only borrow of the published Eval mailbox. Retired before
    // drawing the next request, including when it fails or is cancelled.
    const char *live_matrix="";
    CalcHistAnswer live_layout{}; // paired only with the current answer
    uint8_t live_shape=0;
    bool history_read_failed = false;
    bool history_loaded = false;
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
    uint8_t cat_id:7, cat_numbered:1; // Picker-local input mode, not global ALPHA.
    char cat_query[24];
    uint8_t guide_mode=0; // 1: inline hints explicitly enabled this session
    uint8_t guide_hint=0;
    bool guide_names=false;
    uint8_t guide_undo=0; // prefix length+1; high bit removes a newly added anchor
    uint8_t guide_inserted=0;
    char guide_formula_prefix[24]{}; // formula lookup text restored by immediate BS
    uint32_t guide_case_bits=0;
    uint8_t cat_query_len;
    // Last LCD list model, not a shadow framebuffer. Discard on entry,
    // full repaint, Info or toast. No stale row number becomes an action.
    struct CatalogInk {
        int16_t ids[5];
        uint16_t count,first;
        uint8_t focus,mode,soft,summaryWidth;
        bool summaryWide,summaryFallback;
        bool valid=false;
    } cat_ink;
    union {
        CalcCatalogMatches cat_matches;
        uint8_t hist_matches[CALC_HIST_MAX]; // index in low 7 bits; matched persisted alternate in bit 7
    };
    static constexpr uint8_t HistoryAlternate=0x80U;
    static_assert(CALC_HIST_MAX<=HistoryAlternate,"history picker bit must not alias an index");
    unsigned historyMatchIndex(unsigned row) const {return hist_matches[row]&0x7fU;}
    bool historyMatchAlternate(unsigned row) const {return hist_matches[row]&HistoryAlternate;}
    const CalcHistEntry &historyMatchEntry(unsigned row) const {return hist[historyMatchIndex(row)];}
    const char *historyMatchValue(unsigned row) const {
        const auto &e=historyMatchEntry(row);
        return historyMatchAlternate(row)?e.savedAlternate():e.result;
    }
    bool historyMatchApprox(unsigned row) const {
        return historyMatchEntry(row).is_approx != historyMatchAlternate(row);
    }
    uint16_t cat_match_count;
    uint16_t cat_scroll;
    uint16_t old_scroll = 0;

    /* VARS popup state */
    // Mutually exclusive popups. Engine mailbox prevents concurrent VARS/grid replies.
    union {
        study::Desk desk;
        plotregion::Tool region;
        trace_line::Frame traceLine;
        CalcVarList vars_list;
        calc_rec::Form rec;
        GridEditor grid;
        char history_io[1024 + CALC_HIST_LINE_MAX];
    };
    uint8_t last_slot[2] = {};
    uint16_t old_focus = 0;  // first move since the last painted frame
    uint8_t vars_scroll,vars_kind,vars_panel,vars_select; // same storage as old scroll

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
    bool mixed_motion = false; // transform committed layer tape only while held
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
    lab_book::Book *book=nullptr;
    study::eng::Resume engineeringResume{};
    study::SolverDraft *linearDraft=nullptr;
    calc_data::Overlay *dataOverlay=nullptr;
    calc_mixed::Layers *mixed=nullptr; // optional session-only extra layers
    calc_graph::Stack graphNav{};
    calc_toolplot::Snapshot *toolPlot=nullptr; // optional generated plot, independent of user objects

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
    uint8_t edit_hint_mod=0xff; // painted Shift + alpha mode; existing padding
    uint8_t fixedHeader=0,fixedEdge=0; // last stable title/clock cluster; same two alignment bytes
    int help_page;

    /* UI timers, indicators & feedback */
    bool cursor_visible;
    uint8_t edit_hint_x = 0; // tagged by fixedHeader: unobstructed hint cell (1) or A/B prefix end (3..6)
    uint8_t busy_anim = 0;
    bool copy_hint = false;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_hm;
    uint32_t last_batt_dv;
    uint32_t last_busy_ms;
    uint32_t copy_until_ms = 0; // reuses padding by grouping the byte fields above
    int last_ind_mask;

    char toast_msg[96]; // two full native LCD lines; no shared or heap storage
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
    }
    ~CalcState() {if(book){book->~Book();free(book);}if(popup==POPUP_DESK)study::releaseEngineering(desk);
        for(auto *p:scene)if(p){if(p->popup==POPUP_DESK)study::releaseEngineering(*reinterpret_cast<study::Desk*>(p->payload));free(p);}
        free(engineeringResume.system);free(engineeringResume.physical);free(linearDraft);if(mixed){mixed->~Layers();free(mixed);}if(dataOverlay){dataOverlay->~Overlay();free(dataOverlay);}free(toolPlot);}

};


extern CalcState *hotCalc;
extern uint8_t pythonMatrixSelection;

/* ============================================================================
 * Cross-TU Contracts: CalcApp (Core)
 * ============================================================================ */
bool calcDraftHeader(const CalcState *st);
bool calcDraftViews(const CalcState *st);
bool workbookViewTabs(const CalcState *st);
bool calcHelpAvailable(const CalcState *st);
void swapCalcDrafts(CalcState *st);
void drainKeyFifo();
void copyStrSafe(char *dst, size_t dst_sz, const char *src);
void refreshIndicators(CalcState *st, bool force);
void setToast(CalcState *st, const char *msg);
void resetCursorBlink(CalcState *st);
void formatCompactNum(double v, char *out, size_t out_sz);
void closePopup(CalcState *st);
void openHistorySearch(CalcState *st);
void drawHistorySearch(UI_Display *d,CalcState *st,uint8_t mask);
void returnToCalc(CalcState *st);
bool stashWork(CalcState *st);
bool restoreWork(CalcState *st, unsigned route);
bool rootReady(const CalcState *st);
bool startEval(CalcState *st, const char *expr, bool approx,
               unsigned eq_target = 0, const char *first = nullptr,
               const char *second = nullptr, bool prepared_editor = false);
bool openLinearTarget(CalcState *st);
study::Error insertStudyText(CalcState *st, const char *value, uint8_t retreat, bool additive = false);
// Commit the Calc edit only after a desktop-owned source can be parked.
study::Error handoffStudyText(CalcState *st,const char *value,uint8_t retreat=0,bool additive=false,bool raw=false);
bool desktopBookSource(const CalcState *st);
void handoffFailure(CalcState *st,study::Error error);
void markPopupMove(CalcState *st, int old_focus, int old_scroll = 0);
void invalidateModalBody(CalcState *st);
void invalidateFormFields(CalcState *st, unsigned fields);
void rejectFieldKey(CalcState *st, const char *msg);
bool handleSimpleCellInput(CalcState *st, char *buf, size_t cap, uint32_t key);
int keyToDigitIndex(uint32_t key);
void finishCalcExit(CalcState *st, int how);
bool ensureLineDraft(CalcState *st);
void deskKey(CalcState *st,uint32_t key,bool repeat);
const char *lastCard(const CalcState *st);
void copyUiValue(CalcState *st, const char *text, const char *toast);
void editorClear(CalcEditor *ed);
void editorSetText(CalcEditor *ed, const char *text, int vis_chars);
bool editorInsert(CalcEditor *ed, const char *text, int cursor_back, int vis_chars, bool auto_close = false);
void histEnsureVisible(CalcState *st);
bool histAppend(CalcState *st,const char *expr,const char *result,const char *alternate,bool error,bool approx,
                bool restored=false, MatrixPreview matrix=MatrixPreview::None, uint8_t digits=0);
void retireResultView(CalcState *st);
void loadHistory(CalcState *st);
void saveHistory(CalcState *st);
// Local to one paint. The header and marker read the same trace result;
// no sample/cache survives a viewport, layer, worker or key transition.
struct FrameTrace {
    track::Point point{NAN,NAN};
    bool object_sampled=false;
};
void drawTopBar(UI_Display *disp, CalcState *st, FrameTrace *trace_out = nullptr, bool plot_band = false);
bool drawClockDelta(UI_Display *d,uint32_t oldhm,uint32_t olddv,
                    uint32_t hm,uint32_t dv,bool workbench);
void drawCurveSwatch(UI_Display *disp, int x, int y, int slot, bool enabled);
void drawEditorBox(UI_Display *disp, CalcEditor *ed, EditorInk &ink,
                   int box_x, int box_y, int box_w, int box_h,
                   int text_x, int text_y, int vis_chars,
                   bool focused, bool cursor_vis, int paper = UI_COL_WHITE);
bool showEmptyMathField(CalcState *st, CalcEditor &ed, int width, int at);
void calcTextSymbols(UI_Display *d, int x, int y, int width, int size,
                     int fg, const char *s, int start = 0, int knownPixels = -1);
void openVarsPopup(CalcState *st);
void openDesk(CalcState *st);
int calcHeader(UI_Display *disp, const CalcState *st, const char *identity, const char *context, int max_left);
const char *prepareMathDraft(const CalcEditor &ed, char *out, int &error, bool natural = false);
int calcContextStop(const CalcState *st, int max_left);
void paintFormValue(UI_Display *d, int x, int y, int w, int h, const char *value, bool selected);
void openCatalogPopup(CalcState *st);
void openCharsPopup(CalcState *st);
void openModesPopup(CalcState *st);
void openHelpPopup(CalcState *st);
bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars, uint32_t key, bool is_repeat);
void handlePopupKey(CalcState *st, uint32_t key);

/* ============================================================================
 * Cross-TU Contracts: CalcPlotApp (2D Plot, Table, SYMB, Mixed, Region, ToolPlot)
 * ============================================================================ */
bool plotSlotEnabled(const CalcState *st, int slot);
int firstActivePlotSlot(const CalcState *st);
int activePlotCount(const CalcState *st);
bool plotSlotPending(const CalcState *st, int slot);
bool plotSamplesMatchView(const CalcState *st, int slot);
bool plotRpnReady(const CalcState *st, int slot);
void invalidatePlotSlot(CalcState *st, int slot);
void startQueuedPlotCompile(CalcState *st);
void resamplePlot(CalcState *st);
bool overlayActive(const CalcState *st);
bool dataActive(const CalcState *st);
bool mixedActive(const CalcState *st);
bool mixedFieldEditor(const CalcState *st);
void plotObjectLabel(const CalcState *st, int slot, char (&out)[12]);
double traceX(const CalcState *st);
bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out);
bool objectTracePoint(const CalcState *st, unsigned row, track::Point &p, double &t);
const char *mixedName(unsigned kind);
const char *graphVariable(const CalcState *st);
bool widePlotValue(double v);
void drawAnalysisRows(UI_Display *d, CalcState *st, bool moving);
bool plotTraceCopyAvailable(const CalcState *st);
unsigned plotAnalysisActions(const CalcState *st, uint8_t (&out)[PLOT_CALC_COUNT]);
bool hasStandaloneParamA(const char *expr);
void formatEngResult(double x, int8_t shift, char *out, size_t cap);
bool ensureObjectRegistry(CalcState *st);
int plotAnalysisSlot(const CalcState *st);
double tableBase(const CalcState *st);
int tableBand(int row);
uint8_t tableDigits(const CalcState *st, int delta = 0);
double tableX(const CalcState *st);
void enterSymbMode(CalcState *st);
void enterTableMode(CalcState *st, bool explicit_setup = false);
void enterPlotMode(CalcState *st, bool overlay=false);
bool importHistoryCurve(CalcState *st,const char *source);
unsigned visibleGraphCount(const CalcState *st);
void zoomPlot(CalcState *st, double factor, bool repeat = false);
void switchSymbToPlot(CalcState *st);
void openMixed(CalcState *st, bool window = false);
void openPlotSetupPopup(CalcState *st);
void openNumSetupPopup(CalcState *st);
void openIntegral(CalcState *st, int slot);
void openJumpXPopup(CalcState *st);
void openPlotAnalysisPopup(CalcState *st);
void openDesktopGraph(CalcState *st, unsigned key);
void cancelOverflow(CalcState *st, bool userStop, bool abandonDraft = false);
void syncOverflowView(CalcState *st, bool contextChanged);
void leaveGraphForRoot(CalcState *st);
bool graphBack(CalcState *st, bool returnToDesktop = true);
void reopenDataGraph(CalcState *st);
bool plotBook(CalcState *st);
bool plotBookDistribution(CalcState *st, bool box, unsigned col);
bool compareBookTheory(CalcState *st);
bool showSolverODEPlot(CalcState *st, const float *x, const float *y, unsigned n, bool phase);
bool sendHistoryToPlot(CalcState *st, const char *expr);
bool plotForm(CalcPopup popup);
bool traceCopyKey(uint32_t key);
void executeTraceCopy(CalcState *st, uint32_t key);
bool canInsertTableX(const CalcState *st);
void insertTableX(CalcState *st);
void markTraceMode(CalcState *st);
void jumpPlotX(CalcState *st, double x);
void moveViewport(CalcState *st, bool repeat);
void finishViewport(CalcState *st);
void markerPixels(UI_Display *disp, CalcState *st, bool save);
CALC_DRAW_FAST void drawPlotCanvas(UI_Display *disp, CalcState *st, bool accelerate = true);
void drawTraceMarker(UI_Display *disp, CalcState *st, const FrameTrace &trace, bool trace_only);
void drawTableView(UI_Display *disp, CalcState *st, int delta = 0);
void drawSymbView(UI_Display *disp, CalcState *st);
bool paintGraphEditorField(UI_Display *d,CalcState *st);
void drawRegion(UI_Display *d, CalcState *st, uint8_t mask);
void drawMixedPanel(UI_Display *d, const CalcState *st);
void drawParameterPlot(UI_Display *d, CalcState *st);
void drawTraceLine(UI_Display *d, CalcState *st);
void drawToolPlot(UI_Display *d, CalcState *st);
bool toolPlotKey(CalcState *st, uint32_t key);
void drawCardPlotSetup(UI_Display *disp, CalcState *st, bool moving);
void drawCardNumericForm(UI_Display *disp, CalcState *st, bool moving);
void drawCardJumpX(UI_Display *disp, CalcState *st, bool moving);
void drawCardPlotAnalysis(UI_Display *d, CalcState *st);
void regionKey(CalcState *st, unsigned key, bool repeated);
void mixedKey(CalcState *st, uint32_t key, bool repeat);
bool parameterKey(CalcState *st, uint32_t key, bool repeat);
void handlePlotKey(CalcState *st, uint32_t key, bool is_repeat);
void handleTableKey(CalcState *st, uint32_t key);
void handleSymbKey(CalcState *st, uint32_t key);
bool handlePlotPopupKey(CalcState *st, uint32_t key);
void pollPlotResults(CalcState *st, bool &context_changed);
bool pathStop();
void plotReadout(char (&out)[256], const char *name, double x, double y,
                 double xspan, double yspan, int cols, bool estimated,
                 bool shifted, bool toast);
void plotBounds(char (&out)[44], char axis, double lo, double hi, bool local = false);

/* ============================================================================
 * Cross-TU Contracts: CalcDataApp (Data Workbook, L1..L9/M1..M9, Calib, RepFit)
 * ============================================================================ */
void openGrid(CalcState *st, bool matrix, GridRole role = GridRole::SlotEditor,
              DataReturnTarget ret = DataReturnTarget::Calc);
bool finishGrid(CalcState *st);
bool gridDecision(CalcState *st, uint32_t key, bool repeat);
void gridKey(CalcState *st, uint32_t key);
void workbookKey(CalcState *st, uint32_t key);
void startBookCalibration(CalcState *st);
void calibrationKey(CalcState *st,uint32_t key);
void startBookRepFit(CalcState *st);
void repFitKey(CalcState *st,uint32_t key);
void openProbTestForColumn(CalcState *st,unsigned col);
void slotResultReceive(CalcState *st);
bool sendHistoryToMatrix(CalcState *st, const char *value);
bool ensureBook(CalcState *st);
bool showBook(CalcState *st);
bool showBook(CalcState *st, DataReturnTarget ret);
// 1 imported, 0 cancelled/refused, -1 requested normal shutdown.
int importFilesBook(UI_Display *disp,CalcState *st,const char *path);
bool importBookColumn(CalcState *st, const double *v, unsigned count);
bool openBookColumn(CalcState *st, bool group = false);
bool bookDecisionPending(const CalcState *st);
bool drawBookDelta(UI_Display *disp, CalcState *st);
void drawDataTopBar(UI_Display *disp, const CalcState *st, int max_left);
void fillDataSoftkeys(const CalcState *st, const char **labels, int &active_idx);
void drawDataPopup(UI_Display *disp, CalcState *st, bool moving);

} // namespace calc_internal

#include "CalcPaintInternal.h"
