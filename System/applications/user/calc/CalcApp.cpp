#include "CalcApp.h"
#include "CalcCatalog.h"
#include "CalcEngine.h"
#include "CalcHistory.h"
#include "CalcPretty.h"

#include "FreeRTOS.h"
#include "task.h"

#include "SystemConfig.h"
#include "SystemFs.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Config.h"
#include "CalcStorage.h"
#include "keyboard_gii39.h"
#include "sys_llapi.h"

extern "C" {
void SystemNotifyUserActivity(void);
bool SystemCheckAutoPowerOff(void);
}

#include <ctype.h>
#include <math.h>
#include <new>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {

/* ============================================================================
 * Constants & Layout Geometry (256x127 8-bit Grayscale LCD)
 * ============================================================================ */

static const int CALC_HIST_MAX            = 20;
static const int CALC_HIST_VISIBLE        = 3;
static const size_t CALC_HIST_EXPR_MAX    = CALC_EXPR_MAX;
static const size_t CALC_HIST_RES_MAX     = CALC_OUT_MAX;
/* E, two tabs, 191 input bytes, 255 result bytes, newline. With an
 * alternate the two shorter strings and their separator fit in 255 bytes. */
static const size_t CALC_HIST_LINE_MAX    = CALC_HIST_EXPR_MAX + CALC_HIST_RES_MAX + 2U;
static const size_t CALC_HIST_FILE_MAX    = CALC_HIST_MAX * CALC_HIST_LINE_MAX + 1U;
static const CalcStoragePaths CALC_HIST_FILES = {
    "/calc_history.txt", "/calc_history.bak", "/calc_history.tmp"
};

/* Partial-redraw dirty bitmask (avoids full-screen DMA on typing/busy ticks) */
static const uint8_t CALC_DIRTY_TOP       = 0x01U;
static const uint8_t CALC_DIRTY_HIST      = 0x02U;
static const uint8_t CALC_DIRTY_ED        = 0x04U;
static const uint8_t CALC_DIRTY_SOFT      = 0x08U;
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
    MODE_TABLE = 2
};

enum CalcPopup {
    POPUP_NONE      = 0,
    POPUP_CAS       = 1,
    POPUP_FUNC      = 2,
    POPUP_MENU      = 3,
    POPUP_CATALOG   = 4,
    POPUP_VARS      = 5,
    POPUP_PRETTY    = 6,
    POPUP_PLOT_CALC = 7
};

static inline bool isCn(void) {
    return config_get_language() == UI_LANG_CN;
}

static inline const char *L(const char *en, const char *cn) {
    return isCn() ? cn : en;
}

struct CalcTemplateItem {
    const char *label;
    const char *text;
    int cursor_back;
};

static const int CAS_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT] = {
    { "diff(,x)",       "diff(,x)",       3 },
    { "int(,x)",        "int(,x)",        3 },
    { "solve(=0,x)",    "solve(=0,x)",    5 },
    { "factor()",       "factor()",       1 },
    { "expand()",       "expand()",       1 },
    { "simplify()",     "simplify()",     1 },
    { "limit(,x,0)",    "limit(,x,0)",    5 },
    { "series(,x,0,5)", "series(,x,0,5)", 7 },
    { "subst(,x=)",     "subst(,x=)",     4 },
    { "partfrac()",     "partfrac()",     1 }
};

static const int FUNC_TEMPLATE_COUNT = 10;
static const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT] = {
    { "sqrt()",      "sqrt()",      1 },
    { "abs()",       "abs()",       1 },
    { "pi",          "pi",          0 },
    { "e",           "e",           0 },
    { "i",           "i",           0 },
    { "infinity",    "infinity",    0 },
    { "sum(,k,1,n)", "sum(,k,1,n)", 7 },
    { "det()",       "det()",       1 },
    { "rref()",      "rref()",      1 },
    { "approx()",    "approx()",    1 }
};

static const int MENU_ITEM_COUNT = 9;
static const char *const kMenuItemsEn[MENU_ITEM_COUNT] = {
    "CAS Catalog",
    "Variables (VARS)",
    "2D Math View",
    "2D Display: ON",
    "Plot f1/f2...",
    "Insert ans",
    "Clear History",
    "Restart CAS",
    "Exit to Apps"
};
static const char *const kMenuItemsCn[MENU_ITEM_COUNT] = {
    "CAS \xC4\xBF\xC2\xBC",
    "\xB1\xE4\xC1\xBF (VARS)",
    "2D \xB9\xAB\xCA\xBD",
    "2D \xB9\xAB\xCA\xBD: \xBF\xAA",
    "\xBB\xE6\xCD\xBC f1/f2...",
    "\xB2\xE5\xC8\xEB" "ans",
    "\xC7\xE5\xB3\xFD\xC0\xFA\xCA\xB7",
    "\xD6\xD8\xC6\xF4" "CAS",
    "\xB7\xB5\xBB\xD8\xD7\xC0\xC3\xE6"
};

static const int PLOT_CALC_COUNT = 5;
static const char *const kPlotCalcEn[PLOT_CALC_COUNT] = {
    "Root (f1 = 0)",
    "Minimum (f1)",
    "Maximum (f1)",
    "Intersect (f1 = f2)",
    "Value Table (NUM)"
};
static const char *const kPlotCalcCn[PLOT_CALC_COUNT] = {
    "\xC7\xF3\xB8\xF9 (f1 = 0)",
    "\xD7\xEE\xD0\xA1\xD6\xB5 (f1)",
    "\xD7\xEE\xB4\xF3\xD6\xB5 (f1)",
    "\xBD\xBB\xB5\xE3 (f1 = f2)",
    "\xBA\xAF\xCA\xFD\xB1\xED\xB8\xF1 (NUM)"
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

struct CalcHistCardLayout {
    int card_h;
    int top_h;
    int res_h;
    bool top_is_2d;
    bool res_is_2d;
    bool res_small;
    bool res_clipped;
    CalcPrettyBounds eb;
    CalcPrettyBounds rb;
};

struct CalcHistEntry : CalcHistoryText {
    char expr[CALC_HIST_EXPR_MAX];
    bool is_error;
    bool is_approx;
    bool layout_valid;
    int16_t layout_inner_w;
    CalcHistCardLayout layout;
};

struct CalcEditor {
    char buf[CALC_EXPR_MAX];
    int len;
    int cursor;
    int scroll;
};

struct CalcState {
    CalcEngine engine;

    CalcMode mode;
    CalcPopup popup;
    int popup_sel;

    bool deg_mode;
    bool approx_mode;
    bool pretty_mode;
    int shift; /* 0 = off, 1 = one-shot shift */
    int alpha; /* 0 = off, 1 = A..Z, 2 = a..z */

    CalcHistory<CalcHistEntry, CALC_HIST_MAX> hist;
    int hist_count;
    int hist_focus;   /* -1 = editor focused, 0..hist_count-1 = browsing */
    int hist_scroll;  /* first visible history index */
    int hist_hscroll; /* horizontal char scroll for long focused result */
    bool history_dirty;

    CalcEditor editor;
    CalcEditor plot_edit;

    /* Async job state */
    bool eval_pending;
    char pending_expr[CALC_EXPR_MAX];
    CalcEvalResult tmp_eval;

    bool reset_pending;
    bool vars_pending;
    bool purge_pending;
    bool cas_was_ready;

    /* Catalog popup state */
    uint8_t cat_id;
    char cat_query[24];
    int cat_query_len;
    uint16_t cat_matches[140];
    int cat_match_count;
    int cat_scroll;

    /* VARS popup state */
    CalcVarList vars_list;
    int vars_scroll;

    /* 2D Pretty-Print popup state */
    int pretty_hist_idx;
    int pretty_view_mode; /* 0 = Both (expr+res), 1 = Result, 2 = Input */
    int pretty_pan_x;
    int pretty_pan_y;
    CalcPrettyBounds pretty_bounds;

    /* 2D Multi-Function Plotter state (slot 0 = f1, slot 1 = f2) */
    char plot_expr[CALC_PLOT_SLOTS][CALC_EXPR_MAX];
    bool plot_active[CALC_PLOT_SLOTS];
    bool plot_deg_compiled[CALC_PLOT_SLOTS];
    uint32_t plot_revision[CALC_PLOT_SLOTS];
    bool plot_pending;
    int plot_pending_slot;
    uint32_t plot_pending_revision;
    bool plot_pending_deg;
    bool plot_autofit_pending;
    uint8_t plot_compile_queue;
    bool plot_autofit_queued;
    bool plot_trace_mode;
    int plot_trace_fn;     /* 0 = f1, 1 = f2 */
    int plot_trace_branch; /* branch selector on multi-valued implicit plots */
    bool plot_editing_fx;
    int plot_edit_slot; /* 0 = f1, 1 = f2 */
    char plot_other_draft[CALC_EXPR_MAX];
    bool plot_y_fitted;
    bool plot_autocenter_pending;
    double plot_x_min;
    double plot_x_max;
    double plot_y_min;
    double plot_y_max;
    int trace_px;
    CalcPlotData plot_data[CALC_PLOT_SLOTS];

    /* NUM Value Table state */
    double table_x0;
    int table_step_idx;

    /* UI timers, indicators & feedback */
    bool cursor_visible;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_hm;
    uint32_t last_batt_dv;
    uint32_t last_busy_ms;
    uint8_t busy_anim;
    int last_ind_mask;

    char toast_msg[48];
    uint32_t toast_until_ms;

    char scratch[256]; /* shared heap formatting buffer */

    int exit_code;
    bool running;
    uint8_t dirty_mask;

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
          plot_revision{},
          plot_pending(false),
          plot_pending_slot(0),
          plot_pending_revision(0U),
          plot_pending_deg(false),
          plot_autofit_pending(false),
          plot_compile_queue(0U),
          plot_autofit_queued(false),
          plot_trace_mode(true),
          plot_trace_fn(0),
          plot_editing_fx(false),
          plot_edit_slot(0),
          plot_y_fitted(false),
          plot_autocenter_pending(false),
          plot_x_min(PLOT_DEFAULT_XMIN),
          plot_x_max(PLOT_DEFAULT_XMAX),
          plot_y_min(PLOT_DEFAULT_YMIN),
          plot_y_max(PLOT_DEFAULT_YMAX),
          trace_px(PLOT_W / 2),
          table_x0(0.0),
          table_step_idx(2),
          cursor_visible(true),
          last_blink_ms(0U),
          last_sec(0U),
          last_hm(0xFFFFFFFFU),
          last_batt_dv(0xFFFFFFFFU),
          last_busy_ms(0U),
          busy_anim(0U),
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
        memset(cat_matches, 0, sizeof(cat_matches));
        memset(&vars_list, 0, sizeof(vars_list));
        memset(&pretty_bounds, 0, sizeof(pretty_bounds));
        memset(plot_expr, 0, sizeof(plot_expr));
        memset(plot_data, 0, sizeof(plot_data));
        memset(toast_msg, 0, sizeof(toast_msg));
        memset(scratch, 0, sizeof(scratch));
        strncpy(plot_expr[0], "sin(x)", sizeof(plot_expr[0]) - 1U);
        plot_active[0] = true;
        plot_active[1] = false;
        plot_deg_compiled[0] = false;
        plot_deg_compiled[1] = false;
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
    if (st->alpha == 1) ind |= INDICATE_A__Z;
    else if (st->alpha == 2) ind |= INDICATE_a__z;
    if (st->engine.isBusy()) ind |= INDICATE_BUSY;

    if (force || ind != st->last_ind_mask) {
        st->last_ind_mask = ind;
        ll_disp_set_indicator(ind, -1);
    }
}

static void setToast(CalcState *st, const char *msg) {
    if (st == NULL || msg == NULL) return;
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
    if (av < 1e-12) {
        copyStrSafe(out, out_sz, "0");
        return;
    }
    if (av >= 1e5 || av < 1e-3) {
        snprintf(out, out_sz, "%.3g", v);
    } else {
        snprintf(out, out_sz, "%.4g", v);
    }
    /* Normalize "-0" to "0" */
    if (out[0] == '-' && out[1] == '0' && out[2] == '\0') {
        out[0] = '0';
        out[1] = '\0';
    }
}

/* ============================================================================
 * Expression Editor Helpers
 * ============================================================================ */

static void editorUpdateScroll(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || vis_chars <= 1) return;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    if (ed->scroll < 0) ed->scroll = 0;
    if (ed->cursor < ed->scroll) {
        ed->scroll = ed->cursor;
    } else if (ed->cursor > ed->scroll + vis_chars) {
        ed->scroll = ed->cursor - vis_chars;
    }
    int max_scroll = ed->len - vis_chars;
    if (max_scroll < 0) max_scroll = 0;
    if (ed->scroll > max_scroll) {
        ed->scroll = max_scroll;
    }
}

static void editorClear(CalcEditor *ed) {
    if (ed == NULL) return;
    ed->buf[0] = '\0';
    ed->len = 0;
    ed->cursor = 0;
    ed->scroll = 0;
}

static void editorSetText(CalcEditor *ed, const char *text, int vis_chars) {
    if (ed == NULL) return;
    copyStrSafe(ed->buf, sizeof(ed->buf), text);
    ed->len = (int)strlen(ed->buf);
    ed->cursor = ed->len;
    ed->scroll = 0;
    editorUpdateScroll(ed, vis_chars);
}

static bool editorInsert(CalcEditor *ed, const char *text, int cursor_back, int vis_chars) {
    if (ed == NULL || text == NULL) return false;
    if (!insertCalcText(ed->buf, sizeof(ed->buf), ed->len, ed->cursor, text, cursor_back))
        return false;
    editorUpdateScroll(ed, vis_chars);
    return true;
}

static bool insertEditorResult(CalcState *st, const char *text) {
    if (editorInsert(&st->editor, text, 0, CALC_ED_VIS_CHARS)) return true;
    if (st->popup == POPUP_PRETTY) {
        st->popup = POPUP_NONE;
        st->dirty_mask = CALC_DIRTY_FULL;
    }
    setToast(st, "Result too long for editor");
    return false;
}

static bool editorBackspace(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->cursor <= 0 || ed->len <= 0) return false;
    memmove(&ed->buf[ed->cursor - 1], &ed->buf[ed->cursor], (size_t)(ed->len - ed->cursor + 1));
    ed->cursor--;
    ed->len--;
    ed->buf[ed->len] = '\0';
    editorUpdateScroll(ed, vis_chars);
    return true;
}

static void editorMoveCursor(CalcEditor *ed, int delta, int vis_chars) {
    if (ed == NULL) return;
    ed->cursor += delta;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    editorUpdateScroll(ed, vis_chars);
}

/* ============================================================================
 * History Management & Persistence (/calc_history.txt)
 * ============================================================================ */

static void histEnsureVisible(CalcState *st) {
    if (st == NULL) return;
    int max_scroll = st->hist_count - CALC_HIST_VISIBLE;
    if (max_scroll < 0) max_scroll = 0;
    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        if (st->hist_focus < st->hist_scroll) {
            st->hist_scroll = st->hist_focus;
        } else if (st->hist_focus >= st->hist_scroll + CALC_HIST_VISIBLE) {
            st->hist_scroll = st->hist_focus - CALC_HIST_VISIBLE + 1;
        }
    } else {
        st->hist_scroll = max_scroll;
    }
    if (st->hist_scroll < 0) st->hist_scroll = 0;
    if (st->hist_scroll > max_scroll) st->hist_scroll = max_scroll;
}

static void histAppend(CalcState *st, const char *expr, const char *res,
                       const char *alternate, bool is_error, bool is_approx) {
    if (st == NULL || expr == NULL || res == NULL) return;
    if (st->hist_count >= CALC_HIST_MAX) {
        st->hist.erase(0, CALC_HIST_MAX);
        if (st->popup == POPUP_PRETTY && st->pretty_hist_idx > 0) --st->pretty_hist_idx;
        st->hist_count = CALC_HIST_MAX - 1;
        if (st->hist_focus > 0) st->hist_focus--;
    }
    CalcHistEntry *e = &st->hist[st->hist_count++];
    copyStrSafe(e->expr, sizeof(e->expr), expr);
    if (!e->setResult(res, alternate)) {
        e->setResult("Result too large", NULL);
        is_error = true;
    }
    e->is_error = is_error;
    e->is_approx = is_approx;
    e->layout_valid = false;
    e->layout_inner_w = 0;
    if (st->hist_focus <= 0) st->hist_hscroll = 0;
    histEnsureVisible(st);
}

static void sanitizeField(char *dst, size_t dst_sz, const char *src) {
    if (dst == NULL || dst_sz == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t j = 0U;
    for (size_t i = 0U; src[i] != '\0' && j + 1U < dst_sz; i++) {
        char c = src[i];
        if (c == '\t' || c == '\r' || c == '\n') {
            c = ' ';
        }
        dst[j++] = c;
    }
    dst[j] = '\0';
}

static void parseHistoryLine(CalcState *st, char *line) {
    if (st == NULL || line == NULL) return;
    size_t n = strlen(line);
    while (n > 0U && (line[n - 1U] == '\r' || line[n - 1U] == '\n')) {
        line[--n] = '\0';
    }
    if (n == 0U) return;

    char *tab = strchr(line, '\t');
    if (tab == NULL) return;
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
    if (expr[0] == '\0') return;

    /* Repair any legacy UTF-8 math bytes (e.g. π = 0xCF 0x80) stored in older history files */
    char norm_expr[CALC_HIST_EXPR_MAX];
    char norm_res[CALC_HIST_RES_MAX];
    char norm_alt[CALC_CONVERSION_MAX];
    calcNormalizeMathUtf8(expr, norm_expr, sizeof(norm_expr));
    calcNormalizeMathUtf8(res, norm_res, sizeof(norm_res));
    if (norm_expr[0] == '\0') return;
    calcNormalizeMathUtf8(alternate, norm_alt, sizeof(norm_alt));

    histAppend(st, norm_expr, norm_res, norm_alt, is_error, is_approx);
}

static void loadHistory(CalcState *st) {
    if (st == NULL || !SystemFSIsMounted()) return;

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    char *chunk = (char *)malloc(256U);
    char *line = (char *)malloc(CALC_HIST_LINE_MAX);
    if (fp == NULL || chunk == NULL || line == NULL) {
        free(line);
        free(chunk);
        free(fp);
        return;
    }

    if (calcStorageOpen(fp, CALC_HIST_FILES, CALC_HIST_FILE_MAX)) {
        size_t total_read = 0U;
        size_t line_len = 0U;
        bool overflow = false;

        const FSIZE_t payload = f_size(fp) - f_tell(fp);
        while (payload <= CALC_HIST_FILE_MAX && total_read < payload) {
            UINT to_read = (UINT)((payload - total_read < 256U)
                                      ? (payload - total_read)
                                      : 256U);
            UINT br = 0U;
            if (f_read(fp, chunk, to_read, &br) != FR_OK || br != to_read) {
                break;
            }
            total_read += br;
            for (UINT i = 0U; i < br; i++) {
                char c = chunk[i];
                if (c == '\n') {
                    if (!overflow && line_len > 0U) {
                        line[line_len] = '\0';
                        parseHistoryLine(st, line);
                    }
                    line_len = 0U;
                    overflow = false;
                } else if (c != '\r') {
                    if (line_len + 1U < CALC_HIST_LINE_MAX) {
                        line[line_len++] = c;
                    } else {
                        overflow = true;
                    }
                }
            }
        }
        if (total_read != payload) {
            st->hist_count = 0;
            setToast(st, "History read failed");
        } else if (!overflow && line_len > 0U) {
            line[line_len] = '\0';
            parseHistoryLine(st, line);
        }
        (void)f_close(fp);
    }

    free(line);
    free(chunk);
    free(fp);

    st->history_dirty = false;
    st->hist_focus = -1;
    histEnsureVisible(st);
}

static void saveHistory(CalcState *st) {
    if (st == NULL || !st->history_dirty || !SystemFSIsMounted()) return;

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    char *buf = (char *)malloc(CALC_HIST_FILE_MAX);
    if (fp == NULL || buf == NULL) {
        free(buf);
        free(fp);
        return;
    }

    size_t pos = 0U;
    for (int i = 0; i < st->hist_count; i++) {
        const CalcHistEntry *e = &st->hist[i];
        if (e->expr[0] == '\0') continue;

        char clean_e[CALC_HIST_EXPR_MAX];
        char clean_r[CALC_HIST_RES_MAX];
        char clean_a[CALC_CONVERSION_MAX];
        sanitizeField(clean_e, sizeof(clean_e), e->expr);
        sanitizeField(clean_r, sizeof(clean_r), e->result);
        sanitizeField(clean_a, sizeof(clean_a), e->alternate());

        char flag = e->is_error ? '!' : (e->is_approx ? 'A' : 'E');
        int n = snprintf(buf + pos, CALC_HIST_FILE_MAX - pos, "%c\t%s\t%s%s%s\n",
                         flag, clean_e, clean_r, clean_a[0] ? "\t" : "", clean_a);
        if (n <= 0 || pos + (size_t)n >= CALC_HIST_FILE_MAX) {
            free(buf);
            free(fp);
            return;
        }
        pos += (size_t)n;
    }

    if (calcStorageSave(fp, CALC_HIST_FILES, buf, pos, CALC_HIST_FILE_MAX)) {
        st->history_dirty = false;
    }

    free(buf);
    free(fp);
}

/* ============================================================================
 * Plot Math & Resampling Helpers
 * ============================================================================ */

static void applyAutoYRange(CalcState *st, float ymin_f, float ymax_f) {
    double ymin = (double)ymin_f;
    double ymax = (double)ymax_f;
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

static void applySquareYRange(CalcState *st, double center_y) {
    if (st == NULL) return;
    double x_span = st->plot_x_max - st->plot_x_min;
    if (!(x_span > 0.0) || !isfinite(x_span)) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        x_span = PLOT_DEFAULT_XMAX - PLOT_DEFAULT_XMIN;
    }
    double half_y = 0.5 * x_span * PLOT_PIXEL_ASPECT;
    st->plot_y_min = center_y - half_y;
    st->plot_y_max = center_y + half_y;
    st->plot_y_fitted = false;
}

static void ensureSquareCurveVisible(CalcState *st) {
    if (st == NULL || !st->plot_data[0].valid) return;
    const CalcPlotData &d = st->plot_data[0];
    if (d.is_implicit || d.count <= 0) return;
    double raw_min = 1e30, raw_max = -1e30;
    bool any_visible = false;
    bool any_finite = false;
    for (int i = 0; i < d.count; i++) {
        double y = (double)d.samples.y[i];
        if (!isfinite(y)) continue;
        any_finite = true;
        if (y >= st->plot_y_min && y <= st->plot_y_max) {
            any_visible = true;
            break;
        }
        if (y < raw_min) raw_min = y;
        if (y > raw_max) raw_max = y;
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

static void queuePlotCompile(CalcState *st, int slot, bool autofit_y) {
    st->plot_compile_queue |= (uint8_t)(1U << slot);
    if (slot == 0) st->plot_autofit_queued = autofit_y;
}

static bool plotSlotPending(const CalcState *st, int slot) {
    return ((st->plot_compile_queue & (1U << slot)) != 0U) ||
           (st->plot_pending && st->plot_pending_slot == slot);
}

static void startQueuedPlotCompile(CalcState *st) {
    if (st->plot_compile_queue == 0U || st->plot_pending ||
        !st->engine.isReady() || st->engine.isBusy()) return;

    /* Drain the two slots independently. A new viewport replaces a queued
     * request for a slot while leaving the other slot's request intact. */
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        uint8_t bit = (uint8_t)(1U << slot);
        if ((st->plot_compile_queue & bit) == 0U) continue;
        if (!st->plot_active[slot]) {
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
        // A new compilation replaces the engine slot before the UI accepts
        // its result. A cancelled or superseded job must not revive old metadata.
        if (!reuse) st->plot_data[slot].used_fast_rpn = false;
        st->plot_pending = true;
        st->plot_pending_slot = slot;
        st->plot_pending_revision = st->plot_revision[slot];
        st->plot_pending_deg = st->deg_mode;
        st->plot_autofit_pending = slot == 0 && st->plot_autofit_queued;
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

static bool plotSamplesMatchView(const CalcState *st, int slot) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!st->plot_active[slot] || !data.valid ||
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
    ++st->plot_revision[slot];
    st->plot_data[slot].valid = false;
    st->plot_data[slot].used_fast_rpn = false;
    st->plot_data[slot].err_msg[0] = '\0';
}

static bool anyPlotImplicit(const CalcState *st) {
    if (st == NULL) return false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (st->plot_active[s] && (st->plot_data[s].is_implicit || st->engine.isImplicitPlot(s))) {
            return true;
        }
    }
    return false;
}

static void evalSlotFromRpnOrQueue(CalcState *st, int slot, bool autofit_y) {
    if (plotRpnReady(st, slot) && !st->engine.isImplicitPlot(slot)) {
        st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                PLOT_W, st->deg_mode, &st->plot_data[slot], slot);
    } else {
        queuePlotCompile(st, slot, autofit_y);
    }
}

static void resamplePlot(CalcState *st, bool autofit_y) {
    if (st == NULL) return;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!st->plot_active[s] || plotSamplesMatchView(st, s)) continue;
        evalSlotFromRpnOrQueue(st, s, autofit_y);
    }
    if (plotSamplesMatchView(st, 0)) {
        if (autofit_y) {
            applyAutoYRange(st, st->plot_data[0].y_min_auto, st->plot_data[0].y_max_auto);
            for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
                if (st->plot_active[s] && st->plot_data[s].is_implicit && !plotSamplesMatchView(st, s)) {
                    evalSlotFromRpnOrQueue(st, s, false);
                }
            }
        } else if (st->plot_autocenter_pending && !st->plot_y_fitted) {
            ensureSquareCurveVisible(st);
            st->plot_autocenter_pending = false;
            if (st->plot_active[1] && st->plot_data[1].is_implicit &&
                !plotSamplesMatchView(st, 1)) queuePlotCompile(st, 1, false);
        }
    }
    startQueuedPlotCompile(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static double plotPixelToX(const CalcState *st, int px) {
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    return st->plot_x_min +
           ((double)px / (double)(PLOT_W - 1)) * (st->plot_x_max - st->plot_x_min);
}

static bool plotEvalAtX(const CalcState *st, int slot, double x, double *y_out) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS || !st->plot_active[slot] ||
        st->reset_pending || plotSlotPending(st, slot) ||
        st->plot_deg_compiled[slot] != st->deg_mode) return false;
    if (plotRpnReady(st, slot)) {
        return st->engine.evalPlotPointFast(x, st->deg_mode, y_out, slot);
    }
    const CalcPlotData &data = st->plot_data[slot];
    if (!data.valid || data.count < 2 || !(data.x_max > data.x_min) ||
        !(x >= data.x_min && x <= data.x_max)) return false;
    double pos = (x - data.x_min) / (data.x_max - data.x_min) * (data.count - 1);
    int idx = (int)pos;
    double y = data.samples.y[idx];
    if (!isfinite(y)) return false;

    if (idx < data.count - 1 && pos != idx) {
        double next = data.samples.y[idx + 1];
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

static bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = plotPixelToX(st, st->trace_px);
    if (x_out != NULL) *x_out = x;

    int fn = (st->plot_trace_fn == 1 && st->plot_active[1]) ? 1 : 0;
    double y = NAN;
    if (st->plot_data[fn].is_implicit) {
        if (!plotGetImplicitTraceY(st, fn, st->trace_px, x, &y)) {
            y = NAN;
        }
    } else if (!plotEvalAtX(st, fn, x, &y)) {
        y = NAN;
    }
    if (y_out != NULL) *y_out = y;
    return isfinite(y);
}

static void plotJumpTraceToX(CalcState *st, double x) {
    double span = st->plot_x_max - st->plot_x_min;
    if (!(span > 0.0)) return;
    int px = (int)lround(((x - st->plot_x_min) / span) * (double)(PLOT_W - 1));
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    st->trace_px = px;
    st->plot_trace_mode = true;
}

/* Root and intersection use the CAS worker so each candidate can be evaluated
 * directly, even for curves whose displayed points are interpolated. */
static void runPlotAnalysis(CalcState *st, int action) {
    if (st == NULL) return;
    double a0 = st->plot_x_min;
    double b0 = st->plot_x_max;
    if (!(b0 > a0)) return;

    if (action == 4) { /* Value Table (NUM) */
        st->popup = POPUP_NONE;
        st->mode = MODE_TABLE;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (action == 0 || action == 3) {
        const bool intersection = action == 3;
        if (st->plot_pending || st->plot_compile_queue != 0U || st->engine.isBusy()) {
            setToast(st, "Wait for calculation");
        } else if (!st->plot_active[0] || !st->plot_data[0].valid) {
            setToast(st, "Set f1 first");
        } else if (intersection && (!st->plot_active[1] || !st->plot_data[1].valid)) {
            setToast(st, "Set f2 via [F5] first");
        } else if (intersection && (st->plot_data[0].is_implicit || st->plot_data[1].is_implicit)) {
            setToast(st, "Use explicit y=f(x)");
        } else if (st->plot_deg_compiled[0] != st->deg_mode ||
                   (intersection && st->plot_deg_compiled[1] != st->deg_mode)) {
            setToast(st, "Wait for plot");
        } else {
            const double near_x = plotPixelToX(st, st->trace_px);
            if (st->engine.beginPlotRoot(intersection, st->deg_mode, a0, b0, near_x)) {
                setToast(st, intersection ? "Finding intersect..." : "Finding root...");
            } else {
                setToast(st, "CAS unavailable");
            }
        }
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (st->plot_data[0].is_implicit || st->engine.isImplicitPlot(0)) {
        setToast(st, "Use explicit y=f(x)");
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    const int N = 128;
    const double dx = (b0 - a0) / N;

    /* Minimum (action==1) or Maximum (action==2) of f1 in visible window */
    bool find_min = (action == 1);
    bool found = false;
    double best_x = a0, best_y = 0.0;
    for (int i = 0; i <= N; i++) {
        double xv = a0 + dx * (double)i;
        double yv = 0.0;
        if (!plotEvalAtX(st, 0, xv, &yv)) continue;
        if (!found || (find_min ? (yv < best_y) : (yv > best_y))) {
            found = true;
            best_x = xv;
            best_y = yv;
        }
    }
    if (found) {
        /* Golden-section refinement around best_x +- dx */
        double lo = (best_x - dx > a0) ? (best_x - dx) : a0;
        double hi = (best_x + dx < b0) ? (best_x + dx) : b0;
        const double invphi = 0.6180339887498949;
        for (int it = 0; it < 28; it++) {
            double c = hi - invphi * (hi - lo);
            double d = lo + invphi * (hi - lo);
            double fc = 0.0, fd = 0.0;
            if (!plotEvalAtX(st, 0, c, &fc) || !plotEvalAtX(st, 0, d, &fd)) break;
            if (find_min ? (fc < fd) : (fc > fd)) {
                hi = d;
            } else {
                lo = c;
            }
        }
        double candidate_x = 0.5 * (lo + hi);
        double candidate_y;
        if (plotEvalAtX(st, 0, candidate_x, &candidate_y) &&
            (find_min ? candidate_y < best_y : candidate_y > best_y)) {
            best_x = candidate_x;
            best_y = candidate_y;
        }
        st->plot_trace_fn = 0;
        plotJumpTraceToX(st, best_x);
        char sx[16], sy[16];
        formatCompactNum(best_x, sx, sizeof(sx));
        formatCompactNum(best_y, sy, sizeof(sy));
        snprintf(st->scratch, sizeof(st->scratch), "%s x=%s y=%s",
                 find_min ? "Min" : "Max", sx, sy);
        setToast(st, st->scratch);
    } else {
        setToast(st, "No extremum found");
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
    return (v >= 0.0) ? (int)(v + 0.5) : (int)(v - 0.5);
}

static __attribute__((noinline, target("arm"), optimize("O2"))) void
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

    if (!clipTest(-dx, x0 - x_min) || !clipTest(dx, x_max - x0) ||
        !clipTest(-dy, y0 - y_min) || !clipTest(dy, y_max - y0)) {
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

static __attribute__((noinline, target("arm"), optimize("O2"))) void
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

static bool containsPlotVar(const char *s) {
    if (s == NULL) return false;
    return strchr(s, 'x') != NULL || strchr(s, 'X') != NULL ||
           strchr(s, 'y') != NULL || strchr(s, 'Y') != NULL;
}

static void enterPlotMode(CalcState *st) {
    if (st == NULL) return;
    st->popup = POPUP_NONE;
    st->hist_focus = -1;
    st->mode = MODE_PLOT;
    st->plot_editing_fx = false;
    st->plot_trace_mode = true;
    st->plot_trace_branch = 0;

    bool expr_changed = false;
    /* If user typed an expression or general equation in Calc editor, plot it immediately;
     * otherwise auto-pick the most recent history expression/result containing 'x' or 'y'. */
    const char *candidate = NULL;
    if (st->editor.len > 0) {
        const char *s = st->editor.buf;
        while (*s == ' ') s++;
        if (*s != '\0' && strstr(s, ":=") == NULL && strchr(s, '[') == NULL) {
            candidate = s;
        }
    } else if (st->hist_count > 0) {
        const CalcHistEntry &last = st->hist[st->hist_count - 1];
        if (!last.is_error && last.result[0] != '\0' &&
            strlen(last.result) < CALC_EXPR_MAX && containsPlotVar(last.result) &&
            strstr(last.result, ":=") == NULL && strchr(last.result, '[') == NULL) {
            candidate = last.result;
        } else if (!last.is_error && last.expr[0] != '\0' &&
                   containsPlotVar(last.expr) &&
                   strstr(last.expr, ":=") == NULL && strchr(last.expr, '[') == NULL &&
                   strchr(last.expr, ',') == NULL) {
            candidate = last.expr;
        }
    }
    if (candidate != NULL && strcmp(st->plot_expr[0], candidate) != 0) {
        copyStrSafe(st->plot_expr[0], sizeof(st->plot_expr[0]), candidate);
        st->plot_active[0] = true;
        invalidatePlotSlot(st, 0);
        queuePlotCompile(st, 0, false);
        expr_changed = true;
    }

    if (expr_changed || !st->plot_data[0].valid || st->plot_deg_compiled[0] != st->deg_mode) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        applySquareYRange(st, 0.0);
        st->trace_px = PLOT_W / 2;
        st->plot_autocenter_pending = true;
        resamplePlot(st, false);
    } else if (st->plot_active[1] && !plotSamplesMatchView(st, 1)) {
        resamplePlot(st, false);
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void zoomPlot(CalcState *st, double factor) {
    if (st == NULL) return;
    double cx = 0.5 * (st->plot_x_min + st->plot_x_max);
    double cy = 0.5 * (st->plot_y_min + st->plot_y_max);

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

    st->plot_x_min = cx - hx;
    st->plot_x_max = cx + hx;
    st->plot_y_min = cy - hy;
    st->plot_y_max = cy + hy;
    if (st->plot_trace_mode) {
        st->trace_px = PLOT_W / 2;
    }
    st->plot_y_fitted = false;
    resamplePlot(st, false);
}

/* ============================================================================
 * Async CAS Evaluation Helpers
 * ============================================================================ */

static void startEval(CalcState *st, const char *expr, bool approx) {
    if (st == NULL || expr == NULL) return;
    while (*expr == ' ') expr++;
    if (*expr == '\0') return;

    if (!st->engine.isReady()) {
        setToast(st, L("CAS initializing...", "CAS \xB3\xF5\xCA\xBC\xBB\xAF..."));
        return;
    }
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st, L("Busy - press [ON] to cancel", "\xBC\xC6\xCB\xE3\xD6\xD0 - [ON]\xC8\xA1\xCF\xFB"));
        return;
    }

    if (st->engine.beginEval(expr, approx, st->deg_mode)) {
        copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
        st->eval_pending = true;
    } else {
        st->eval_pending = false;
        setToast(st, "CAS engine busy");
    }
    refreshIndicators(st, false);
    st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
}

static void handleToggleSD(CalcState *st) {
    if (st == NULL) return;
    int idx = st->hist_focus;
    if (idx < 0 || idx >= st->hist_count) {
        st->approx_mode = !st->approx_mode;
        config_set_calc_approx(st->approx_mode);
        st->dirty_mask |= CALC_DIRTY_TOP;
        if (st->editor.len != 0 || st->hist_count == 0) {
            return;
        }
        idx = st->hist_count - 1;
    }

    CalcHistEntry &entry = st->hist[idx];
    if (entry.is_error || !entry.toggle()) {
        setToast(st, "No saved conversion");
        st->dirty_mask |= CALC_DIRTY_HIST;
        return;
    }

    entry.is_approx = !entry.is_approx;
    entry.layout_valid = false;
    entry.layout_inner_w = 0;
    st->hist_hscroll = 0;
    st->history_dirty = true;
    st->dirty_mask |= CALC_DIRTY_HIST;
}

static void refreshCatalogFilter(CalcState *st) {
    if (st == NULL) return;
    st->cat_match_count = calcCatalogFilter(st->cat_id, st->cat_query, st->cat_matches, 140);
    st->popup_sel = 0;
    st->cat_scroll = 0;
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
    st->popup = POPUP_VARS;
    st->popup_sel = 0;
    st->vars_scroll = 0;
    if (st->engine.isReady() && !st->engine.isBusy()) {
        if (st->engine.beginListVars()) {
            st->vars_pending = true;
        }
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void openPrettyPopup(CalcState *st, int hist_idx) {
    if (st == NULL || st->hist_count <= 0) {
        setToast(st, "No result to view");
        return;
    }
    if (hist_idx < 0 || hist_idx >= st->hist_count) {
        hist_idx = st->hist_count - 1;
    }
    st->shift = 0;
    st->popup = POPUP_PRETTY;
    st->pretty_hist_idx = hist_idx;
    st->pretty_view_mode = 0;
    st->pretty_pan_x = 0;
    st->pretty_pan_y = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

/* ============================================================================
 * Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View, Table View
 * ============================================================================ */

static int drawTopPill(UI_Display *disp, int x, int max_x, const char *text,
                       uint8_t fill_col, uint8_t text_col) {
    int tw = disp->measure_text_px(text, 8);
    int pw = tw + 4;
    if (x + pw > max_x) return x;
    disp->draw_round_rect(x, 2, pw, 10, -1, fill_col);
    disp->draw_text_raw(x + 2, 3, 8, text_col, -1, text);
    return x + pw + 2;
}

static void drawTopBar(UI_Display *disp, CalcState *st) {
    disp->setClip(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1);
    disp->draw_box(0, UI_TOPBAR_Y, LCD_PIX_W - 1, UI_TOPBAR_Y + UI_TOPBAR_H - 1, -1, UI_COL_INK);

    if (st->mode == MODE_CALC) {
        /* Right cluster: HH:MM + battery/USB */
        int rx = LCD_PIX_W - 5;
        uint32_t sec = ll_rtc_get_sec();
        char hm[8];
        snprintf(hm, sizeof(hm), "%02lu:%02lu",
                 (unsigned long)((sec / 3600U) % 24U),
                 (unsigned long)((sec / 60U) % 60U));
        int hm_w = disp->measure_text_px(hm, 8);
        rx -= hm_w;
        disp->draw_text_raw(rx, 3, 8, UI_COL_WHITE, -1, hm);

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
        disp->draw_text_raw(rx, 3, 8, UI_COL_PILL_BG, -1, bat);

        int max_left = rx - 4;

        /* Left title + compact status pills (y=0 aligns 12px title with 8px pills/clock) */
        const char *title = L("Calc", "\xBC\xC6\xCB\xE3\xC6\xF7");
        disp->draw_text_raw(5, 0, 12, UI_COL_WHITE, -1, title);
        int px = 5 + disp->measure_text_px(title, 12) + 4;
        px = drawTopPill(disp, px, max_left, st->deg_mode ? "DEG" : "RAD",
                         UI_COL_PILL_BG, UI_COL_INK);
        px = drawTopPill(disp, px, max_left, st->approx_mode ? "DEC" : "EXACT",
                         UI_COL_PILL_BG, UI_COL_INK);

        if (st->shift != 0) {
            px = drawTopPill(disp, px, max_left, "SH", UI_COL_WHITE, UI_COL_BLACK);
        }
        if (st->alpha == 1) {
            px = drawTopPill(disp, px, max_left, "A-Z", UI_COL_WHITE, UI_COL_BLACK);
        } else if (st->alpha == 2) {
            px = drawTopPill(disp, px, max_left, "a-z", UI_COL_WHITE, UI_COL_BLACK);
        }
        if (!st->engine.isReady()) {
            px = drawTopPill(disp, px, max_left, "CAS...", UI_COL_WHITE, UI_COL_INK);
        } else if (st->engine.isBusy()) {
            static const char *const kBusyStr[3] = { "BUSY.", "BUSY..", "BUSY..." };
            px = drawTopPill(disp, px, max_left, kBusyStr[st->busy_anim % 3U],
                             UI_COL_WHITE, UI_COL_INK);
        }
    } else if (st->mode == MODE_TABLE) {
        const char *title = L("Table", "\xB1\xED\xB8\xF1");
        disp->draw_text_raw(5, 0, 12, UI_COL_WHITE, -1, title);
        snprintf(st->scratch, sizeof(st->scratch), "dx=%s  %s",
                 kTableStepLabels[st->table_step_idx % TABLE_STEP_COUNT],
                 st->deg_mode ? "DEG" : "RAD");
        int sw = disp->measure_text_px(st->scratch, 8);
        disp->draw_text_raw(LCD_PIX_W - 5 - sw, 3, 8, UI_COL_PILL_BG, -1, st->scratch);
    } else {
        /* Plot mode top bar */
        const char *title = L("Plot", "\xBB\xE6\xCD\xBC");
        disp->draw_text_raw(5, 0, 12, UI_COL_WHITE, -1, title);

        /* Right angle pill */
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        int rx = LCD_PIX_W - 4 - ang_w;
        disp->draw_round_rect(rx, 2, ang_w, 10, -1, UI_COL_PILL_BG);
        disp->draw_text_raw(rx + 2, 3, 8, UI_COL_INK, -1, ang);

        if (st->shift != 0) {
            int sw = disp->measure_text_px("SH", 8) + 4;
            rx -= (sw + 2);
            disp->draw_round_rect(rx, 2, sw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, "SH");
        } else if (st->plot_editing_fx && st->alpha != 0) {
            const char *al = (st->alpha == 1) ? "A-Z" : "a-z";
            int aw = disp->measure_text_px(al, 8) + 4;
            rx -= (aw + 2);
            disp->draw_round_rect(rx, 2, aw, 10, -1, UI_COL_WHITE);
            disp->draw_text_raw(rx + 2, 3, 8, UI_COL_BLACK, -1, al);
        }

        int info_x = 5 + disp->measure_text_px(title, 12) + 4;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_editing_fx) {
                snprintf(st->scratch, sizeof(st->scratch), "Edit f%d", st->plot_edit_slot + 1);
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_PILL_BG, -1, st->scratch);
            } else if (st->plot_trace_mode) {
                double tx = 0.0, ty = NAN;
                plotGetTracePoint(st, &tx, &ty);
                char sx[20], sy[20];
                formatCompactNum(tx, sx, sizeof(sx));
                formatCompactNum(ty, sy, sizeof(sy));
                int fn = (st->plot_trace_fn == 1 && st->plot_active[1]) ? 2 : 1;
                snprintf(st->scratch, sizeof(st->scratch), "f%d x=%s y=%s", fn, sx, sy);
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_WHITE, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN", UI_COL_WHITE, UI_COL_INK);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    snprintf(st->scratch, sizeof(st->scratch), "f1=%s", st->plot_expr[0]);
                    disp->draw_text_clipped(nx, 3, rem_w, 8, UI_COL_PILL_BG, -1, st->scratch);
                }
            }
        }
    }

    disp->resetClip();
}

static void drawSoftkeyBar(UI_Display *disp, const CalcState *st) {
    const char *labels[UI_SOFTKEY_COUNT] = { "", "", "", "", "", "" };
    int active_idx = -1;
    bool dim_others = false;

    if (st->mode == MODE_TABLE) {
        labels[0] = "PgUp";
        labels[1] = "PgDn";
        labels[2] = "x=0";
        labels[3] = "dx<>";
        labels[4] = L("Plot", "\xBB\xE6\xCD\xBC");
        labels[5] = L("Back", "\xB7\xB5\xBB\xD8");
        active_idx = 4;
    } else if (st->mode == MODE_PLOT) {
        if (st->popup == POPUP_PLOT_CALC) {
            labels[0] = "";
            labels[1] = "";
            labels[2] = "";
            labels[3] = "";
            labels[4] = "OK";
            labels[5] = L("Close", "\xB9\xD8\xB1\xD5");
            active_idx = 5;
        } else if (st->plot_editing_fx) {
            labels[0] = (st->plot_edit_slot == 0) ? "->f2" : "->f1";
            labels[1] = "Clr";
            labels[2] = "y";
            labels[3] = "=";
            labels[4] = L("Plot", "\xBB\xE6\xCD\xBC");
            labels[5] = L("Back", "\xB7\xB5\xBB\xD8");
            active_idx = 4;
        } else {
            labels[0] = st->plot_trace_mode ? L("Trace", "\xD7\xB7\xD7\xD9") : L("Pan", "\xC6\xBD\xD2\xC6");
            labels[1] = "Z+";
            labels[2] = "Z-";
            labels[3] = st->plot_y_fitted ? "1:1" : L("Auto", "\xCA\xCA\xD3\xA6");
            labels[4] = "f1/f2";
            labels[5] = L("Back", "\xB7\xB5\xBB\xD8");
            active_idx = 0;
        }
    } else if (st->popup == POPUP_PRETTY) {
        static const char *const kViewLabels[3] = { "Both", "Res", "In" };
        labels[0] = L("Copy", "\xB8\xB4\xD6\xC6");
        labels[1] = kViewLabels[st->pretty_view_mode % 3];
        labels[2] = "S<>D";
        labels[3] = (st->pretty_hist_idx > 0) ? "<Prev" : "";
        labels[4] = (st->pretty_hist_idx + 1 < st->hist_count) ? "Next>" : "";
        labels[5] = L("Close", "\xB9\xD8\xB1\xD5");
        active_idx = 5;
    } else if (st->popup == POPUP_VARS) {
        labels[0] = L("Ins", "\xB2\xE5\xC8\xEB");
        labels[1] = "";
        labels[2] = "";
        labels[3] = L("Del", "\xC9\xBE\xB3\xFD");
        labels[4] = "";
        labels[5] = L("Close", "\xB9\xD8\xB1\xD5");
        active_idx = 5;
    } else if (st->popup == POPUP_CATALOG) {
        labels[0] = "<Cat";
        labels[1] = "Cat>";
        labels[2] = "Clr";
        labels[3] = "";
        labels[4] = L("Ins", "\xB2\xE5\xC8\xEB");
        labels[5] = L("Close", "\xB9\xD8\xB1\xD5");
        active_idx = 5;
    } else if (st->popup != POPUP_NONE) {
        labels[0] = "CAS";
        labels[1] = L("Cat", "\xC4\xBF\xC2\xBC");
        labels[2] = "";
        labels[3] = "";
        labels[4] = L("Menu", "\xB2\xCB\xB5\xA5");
        labels[5] = L("Close", "\xB9\xD8\xB1\xD5");
        active_idx = 5;
        dim_others = true;
    } else if (st->hist_focus >= 0) {
        labels[0] = "CopyE";
        labels[1] = "CopyR";
        labels[2] = "S<>D";
        labels[3] = L("2D", "\xB9\xAB\xCA\xBD");
        labels[4] = L("Del", "\xC9\xBE\xB3\xFD");
        labels[5] = L("Edit", "\xB1\xE0\xBC\xAD");
    } else {
        labels[0] = "CAS";
        labels[1] = L("Func", "\xBA\xAF\xCA\xFD");
        labels[2] = "S<>D";
        labels[3] = st->deg_mode ? L("Deg", "\xBD\xC7\xB6\xC8") : L("Rad", "\xBB\xA1\xB6\xC8");
        labels[4] = L("Menu", "\xB2\xCB\xB5\xA5");
        labels[5] = L("Plot", "\xBB\xE6\xCD\xBC");
    }

    disp->setClip(0, UI_SOFTKEY_Y, LCD_PIX_W - 1, LCD_PIX_H - 1);
    disp->draw_hline(0, LCD_PIX_W - 1, UI_SOFTKEY_Y, UI_COL_BORDER);

    for (int i = 0; i < UI_SOFTKEY_COUNT; i++) {
        int x0 = (i * LCD_PIX_W) / UI_SOFTKEY_COUNT;
        int x1 = ((i + 1) * LCD_PIX_W) / UI_SOFTKEY_COUNT - 1;
        int w = x1 - x0 + 1;
        bool is_active = (i == active_idx);

        if (is_active) {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_INK);
        } else {
            disp->draw_box((uint32_t)x0, UI_SOFTKEY_Y + 1, (uint32_t)x1, LCD_PIX_H - 1, -1, UI_COL_SURFACE);
            if (i + 1 < UI_SOFTKEY_COUNT && (i + 1) != active_idx) {
                disp->draw_vline(x1, UI_SOFTKEY_Y + 2, LCD_PIX_H - 2, UI_COL_BORDER);
            }
        }

        if (labels[i] != NULL && labels[i][0] != '\0') {
            uint8_t fg = is_active ? UI_COL_WHITE : (dim_others ? UI_COL_MUTED : UI_COL_TEXT);
            disp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 1, w - 2, 12, fg, -1, labels[i]);
        }
    }

    disp->resetClip();
}

static void drawEditorBox(UI_Display *disp, const CalcEditor *ed,
                          int box_x, int box_y, int box_w, int box_h,
                          int text_x, int text_y, int vis_chars,
                          bool focused, bool cursor_vis) {
    disp->draw_round_rect(box_x, box_y, box_w, box_h,
                          focused ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE);

    disp->setClip(box_x + 2, box_y + 1, box_x + box_w - 3, box_y + box_h - 2);

    /* Subtle horizontal scroll hints */
    if (ed->scroll > 0) {
        disp->draw_vline(box_x + 2, text_y + 2, text_y + 9, UI_COL_MUTED);
    }
    if (ed->scroll + vis_chars < ed->len) {
        disp->draw_vline(box_x + box_w - 3, text_y + 2, text_y + 9, UI_COL_MUTED);
    }

    int x = text_x;
    int end_idx = ed->scroll + vis_chars;
    if (end_idx > ed->len) end_idx = ed->len;
    for (int i = ed->scroll; i < end_idx; i++) {
        disp->draw_char_ascii(x, text_y, ed->buf[i], 12, UI_COL_INK, -1);
        x += 6;
    }

    if (focused && cursor_vis) {
        int col = ed->cursor - ed->scroll;
        if (col >= 0 && col <= vis_chars) {
            int cx = text_x + col * 6;
            if (cx + 1 <= box_x + box_w - 3) {
                disp->draw_rect(cx, text_y, 2, 12, -1, UI_COL_INK);
            }
        }
    }

    disp->resetClip();
}

static void measureHistCard(CalcHistEntry *e, int inner_w, CalcHistCardLayout *out) {
    if (e->layout_valid && (int)e->layout_inner_w == inner_w) {
        *out = e->layout;
        return;
    }

    memset(out, 0, sizeof(*out));
    out->top_h = 10;
    out->res_h = 13;

    if (!e->is_error && calcPrettyHasRichMath(e->result)) {
        if (calcPrettyMeasure(e->result, false, &out->rb) && out->rb.ok && out->rb.height <= 38) {
            out->res_is_2d = true;
            out->res_small = false;
        } else if (calcPrettyMeasure(e->result, true, &out->rb) && out->rb.ok) {
            out->res_is_2d = true;
            out->res_small = true;
        }
    }

    /* For tall 2D outputs (e.g. 3x3/4x4 matrices), keep top input compact 1-line text
     * so maximum vertical room inside the 77px history area goes to the matrix itself. */
    bool tall_result = out->res_is_2d && out->rb.height > 34;
    if (!tall_result && calcPrettyHasRichMath(e->expr) &&
        calcPrettyMeasure(e->expr, true, &out->eb) &&
        out->eb.ok && out->eb.height <= 26 && out->eb.width <= inner_w - 8) {
        out->top_is_2d = true;
        out->top_h = out->eb.height + 2;
        if (out->top_h < 10) out->top_h = 10;
    }

    if (out->res_is_2d) {
        int max_res_h = 77 - out->top_h - 4;
        if (max_res_h < 13) max_res_h = 13;
        int h = out->rb.height + 2;
        if (h < 13) h = 13;
        if (h > max_res_h) h = max_res_h;
        out->res_h = h;
        out->res_clipped = (out->rb.height + 2 > max_res_h || out->rb.width > inner_w - 14);
    }

    int ch = out->top_h + out->res_h + 4;
    if (ch < 25) ch = 25;
    if (ch > 77) ch = 77;
    out->card_h = ch;

    e->layout = *out;
    e->layout_inner_w = (int16_t)inner_w;
    e->layout_valid = true;
}

static void drawHistPlainResult(UI_Display *disp, CalcState *st, const CalcHistEntry &entry,
                                bool focused, int card_x, int card_w, int y) {
    const int inner_x = card_x + 6;
    const int inner_w = card_w - 11;
    const char *prefix = entry.is_error ? "[!] " : (entry.is_approx ? "~ " : "= ");
    const uint8_t fg = entry.is_error ? UI_COL_MUTED : UI_COL_INK;
    char plain[CALC_HIST_RES_MAX];
    if (entry.is_error) {
        copyStrSafe(plain, sizeof(plain), entry.result);
    } else {
        calcFormatPlainDisplay(entry.result, plain, sizeof(plain));
    }
    snprintf(st->scratch, sizeof(st->scratch), "%s%s", prefix, plain);

    const int width = disp->measure_text_px(st->scratch, 12);
    if (width <= inner_w) {
        disp->draw_text_raw(card_x + card_w - 5 - width, y, 12, fg, -1, st->scratch);
        return;
    }

    int end = (int)strlen(st->scratch) - inner_w / 6;
    if (end < 0) end = 0;
    int scroll = 0;
    if (focused) {
        scroll = st->hist_hscroll;
        if (scroll > end) scroll = end;
        st->hist_hscroll = scroll;
    }
    disp->draw_text_clipped(inner_x, y, inner_w, 12, fg, -1, st->scratch + scroll);
    if (focused && scroll > 0) {
        disp->draw_char_ascii(card_x + 2, y + 3, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
    if (focused && scroll < end) {
        disp->draw_char_ascii(card_x + card_w - 7, y + 3, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
    }
}

static void drawCalcHistory(UI_Display *disp, CalcState *st) {
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);
    disp->draw_box(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1, -1, UI_COL_WHITE);

    if (st->hist_count == 0) {
        disp->draw_round_rect(8, 22, 240, 62, UI_COL_BORDER, UI_COL_SURFACE);
        disp->draw_text_centered(12, 24, 232, 12, UI_COL_INK, -1, "ExistOS CAS");
        disp->draw_hline(24, 231, 38, UI_COL_PILL_BG);
        disp->draw_text_centered(12, 43, 232, 8, UI_COL_MUTED, -1,
                                 "diff(sin(x),x)   int(x^2,x)");
        disp->draw_text_centered(12, 54, 232, 8, UI_COL_MUTED, -1,
                                 "solve(x^2-2=0,x)   factor(x^4-1)");
        disp->draw_text_centered(12, 68, 232, 8, UI_COL_TEXT, -1,
                                 "[F1] CAS  [F2] Func  [F6] Plot");
    } else if (!st->pretty_mode) {
        bool has_sb = (st->hist_count > CALC_HIST_VISIBLE);
        int card_x = 3;
        int card_w = has_sb ? 245 : 250;
        int visible = (st->hist_count < CALC_HIST_VISIBLE) ? st->hist_count : CALC_HIST_VISIBLE;
        int first_slot = CALC_HIST_VISIBLE - visible;

        for (int i = 0; i < visible; i++) {
            int idx = st->hist_scroll + i;
            if (idx < 0 || idx >= st->hist_count) continue;
            const CalcHistEntry *e = &st->hist[idx];
            bool focused = (idx == st->hist_focus);
            int card_y = 15 + (first_slot + i) * CALC_HIST_ITEM_STRIDE;

            if (focused) {
                disp->draw_round_rect(card_x, card_y, card_w, CALC_HIST_ITEM_H,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, CALC_HIST_ITEM_H - 4,
                                -1, UI_COL_INK);
            } else if (i + 1 < visible) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + CALC_HIST_ITEM_H, UI_COL_PILL_BG);
            }

            /* Top sub-row: "> expr" left-aligned */
            int inner_x = card_x + 6;
            int inner_w = card_w - 11;
            snprintf(st->scratch, sizeof(st->scratch), "> %s", e->expr);
            disp->draw_text_clipped(inner_x, card_y + 2, inner_w, 8, UI_COL_MUTED, -1, st->scratch);

            drawHistPlainResult(disp, st, *e, focused, card_x, card_w, card_y + 10);
        }

        if (has_sb) {
            disp->draw_scrollbar(251, 16, 75,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)CALC_HIST_VISIBLE,
                                 (uint32_t)st->hist_scroll);
        }
    } else {
        /* Inline Adaptive 2D Natural Display Mode */
        const int avail_h = 77; /* y = 15..91 */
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
                measureHistCard(&st->hist[idx], inner_w, &lay);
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
            measureHistCard(&st->hist[f], inner_w, &vis_lay[0]);
            vis_cnt = 1;
            total_h = vis_lay[0].card_h;

            /* Expand downward first, then upward */
            for (int idx = f + 1; idx < st->hist_count && vis_cnt < CALC_HIST_VISIBLE; idx++) {
                measureHistCard(&st->hist[idx], inner_w, &vis_lay[vis_cnt]);
                const int need = 1 + vis_lay[vis_cnt].card_h;
                if (total_h + need > avail_h) break;
                vis_idx[vis_cnt++] = idx;
                total_h += need;
            }
            for (int idx = f - 1; idx >= 0 && vis_cnt < CALC_HIST_VISIBLE; idx--) {
                CalcHistCardLayout play;
                measureHistCard(&st->hist[idx], inner_w, &play);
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

            if (focused) {
                disp->draw_round_rect(card_x, card_y, card_w, lay.card_h,
                                      UI_COL_INK, UI_COL_SURFACE);
                disp->draw_rect(card_x + 1, card_y + 2, 2, lay.card_h - 4,
                                -1, UI_COL_INK);
            } else if (i + 1 < vis_cnt) {
                disp->draw_hline(card_x + 4, card_x + card_w - 5,
                                 card_y + lay.card_h, UI_COL_PILL_BG);
            }

            /* Top sub-row: Input expression (compact 2D or 8px text) */
            int top_y = card_y + 2;
            if (lay.top_is_2d) {
                int my = top_y + lay.eb.baseline - 6;
                if (my < top_y) my = top_y;
                disp->draw_char_ascii(inner_x, my, '>', 8, UI_COL_MUTED, -1);
                calcPrettyRenderEx(disp, e->expr,
                                   inner_x + 8, top_y, inner_w - 8, lay.top_h,
                                   0, 0, PRETTY_ALIGN_LEFT, true, UI_COL_TEXT, NULL);
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "> %s", e->expr);
                disp->draw_text_clipped(inner_x, top_y, inner_w, 8, UI_COL_MUTED, -1, st->scratch);
            }

            /* Bottom sub-row: Output result (2D right-aligned/pannable or 1D fallback) */
            int res_y = top_y + lay.top_h + 1;
            if (lay.res_is_2d) {
                char pfx = e->is_approx ? '~' : '=';
                int draw_top = (lay.rb.height <= lay.res_h)
                                   ? (res_y + (lay.res_h - lay.rb.height) / 2)
                                   : (res_y + 1);
                int pfx_y = draw_top + lay.rb.baseline - 9;
                if (pfx_y < res_y) pfx_y = res_y;
                if (pfx_y + 12 > res_y + lay.res_h) pfx_y = res_y + lay.res_h - 12;

                if (lay.rb.width <= inner_w - 12) {
                    int rx = card_x + card_w - 5 - lay.rb.width;
                    disp->draw_char_ascii(rx - 10, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->result,
                                       rx, res_y, lay.rb.width, lay.res_h,
                                       0, 0, PRETTY_ALIGN_LEFT, lay.res_small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);
                } else {
                    int vw = inner_w - 12;
                    int max_px = lay.rb.width - vw + 4;
                    if (max_px < 0) max_px = 0;
                    int pan = 0;
                    if (focused) {
                        pan = st->hist_hscroll * 10;
                        if (pan > max_px) {
                            pan = max_px;
                            st->hist_hscroll = (max_px + 9) / 10;
                        }
                    }
                    disp->draw_char_ascii(inner_x, pfx_y, pfx, 12, UI_COL_MUTED, -1);
                    calcPrettyRenderEx(disp, e->result,
                                       inner_x + 10, res_y, vw, lay.res_h,
                                       pan, 0, PRETTY_ALIGN_LEFT, lay.res_small, UI_COL_INK, NULL);
                    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);
                    if (focused) {
                        if (pan > 0) {
                            disp->draw_char_ascii(card_x + 2, res_y + lay.res_h / 2 - 4, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                        if (pan < max_px) {
                            disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h / 2 - 4, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                        }
                    }
                }
                if (lay.rb.height + 2 > lay.res_h) {
                    disp->draw_char_ascii(card_x + card_w - 7, res_y + lay.res_h - 8, 'v', 8, UI_COL_MUTED,
                                          focused ? UI_COL_SURFACE : UI_COL_WHITE);
                }
            } else {
                drawHistPlainResult(disp, st, *e, focused, card_x, card_w, res_y);
            }

            cur_y += lay.card_h + 1;
        }

        if (show_sb) {
            disp->draw_scrollbar(251, 16, 75,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)(vis_cnt > 0 ? vis_cnt : 1),
                                 (uint32_t)st->hist_scroll);
        }
    }

    /* Floating busy strip or transient toast at bottom of history area */
    if (st->engine.isBusy()) {
        disp->draw_round_rect(25, 75, 208, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(24, 74, 208, 16, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(28, 78, 200, 8, UI_COL_INK, -1, "Computing... [ON] Cancel");
    } else if (st->toast_until_ms != 0U &&
               (int32_t)(ll_get_time_ms() - st->toast_until_ms) < 0) {
        int tw = disp->measure_text_px(st->toast_msg, 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 224) tw = 224;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, 76, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, 79, tw - 8, 8, UI_COL_WHITE, -1, st->toast_msg);
    }

    disp->resetClip();
}

static void drawCalcPopup(UI_Display *disp, CalcState *st) {
    if (st->popup == POPUP_NONE) return;

    if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        const CalcTemplateItem *items =
            (st->popup == POPUP_CAS) ? kCasTemplates : kFuncTemplates;
        const int count =
            (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
        const char *title =
            (st->popup == POPUP_CAS) ? "CAS Templates" : "Math Functions";

        const int mx = 10;
        const int my = 17;
        const int mw = 236;
        const int mh = 92;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, title);
        disp->draw_text_raw(mx + mw - 72, my + 4, 8, UI_COL_PILL_BG, -1, "1-0 / ENTER");

        for (int i = 0; i < count; i++) {
            int row = i / 2;
            int col = i % 2;
            int cx = mx + 4 + col * 116;
            int cy = my + 17 + row * 14;
            int cw = 112;
            int ch = 13;
            bool sel = (i == st->popup_sel);

            if (sel) {
                disp->draw_round_rect(cx, cy, cw, ch, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((row & 1) != 0) {
                disp->draw_round_rect(cx, cy, cw, ch, -1, UI_COL_ALT_ROW);
            }

            char digit = (i < 9) ? (char)('1' + i) : '0';
            snprintf(st->scratch, sizeof(st->scratch), "%c %s", digit, items[i].label);
            disp->draw_text_clipped(cx + 3, cy + 3, cw - 6, 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
    } else if (st->popup == POPUP_MENU) {
        const int mx = 28;
        const int my = 15;
        const int mw = 200;
        const int mh = 96;
        const int vis = 6;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, "Menu");
        disp->draw_text_raw(mx + mw - 66, my + 4, 8, UI_COL_PILL_BG, -1, "1-9 / OK");

        int scroll = 0;
        if (st->popup_sel >= vis) scroll = st->popup_sel - vis + 1;
        if (scroll > MENU_ITEM_COUNT - vis) scroll = MENU_ITEM_COUNT - vis;

        const char *const *items = isCn() ? kMenuItemsCn : kMenuItemsEn;
        for (int r = 0; r < vis; r++) {
            int i = scroll + r;
            if (i >= MENU_ITEM_COUNT) break;
            int ry = my + 16 + r * 13;
            bool sel = (i == st->popup_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((r & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
            }
            const char *lbl = items[i];
            if (i == 3) {
                lbl = st->pretty_mode
                          ? L("2D Display: ON", "2D \xB9\xAB\xCA\xBD: \xBF\xAA")
                          : L("2D Display: OFF", "2D \xB9\xAB\xCA\xBD: \xB9\xD8");
            }
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", i + 1, lbl);
            disp->draw_text_clipped(mx + 8, ry, mw - 20, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
        disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13, MENU_ITEM_COUNT, vis, (uint32_t)scroll);
    } else if (st->popup == POPUP_CATALOG) {
        const int mx = 6;
        const int my = 15;
        const int mw = 244;
        const int mh = 95;
        const int vis = 5;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        snprintf(st->scratch, sizeof(st->scratch), "CAS [%s] %s_",
                 calcCatalogCatName(st->cat_id), st->cat_query);
        disp->draw_text_clipped(mx + 5, my + 4, mw - 42, 8, UI_COL_WHITE, -1, st->scratch);
        char ccnt[12];
        snprintf(ccnt, sizeof(ccnt), "%d", st->cat_match_count);
        int cw = disp->measure_text_px(ccnt, 8);
        disp->draw_text_raw(mx + mw - 5 - cw, my + 4, 8, UI_COL_PILL_BG, -1, ccnt);

        if (st->cat_match_count <= 0) {
            disp->draw_text_centered(mx + 6, my + 38, mw - 12, 8, UI_COL_MUTED, -1, "No matching commands");
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->cat_scroll + r;
                if (idx >= st->cat_match_count) break;
                const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[idx]);
                if (e == NULL) continue;
                int ry = my + 16 + r * 13;
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 12, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 12, -1, UI_COL_ALT_ROW);
                }
                disp->draw_text_clipped(mx + 8, ry + 2, 110, 8,
                                        sel ? UI_COL_WHITE : UI_COL_INK, -1, e->tmpl);
                disp->draw_text_clipped(mx + 120, ry + 2, mw - 130, 8,
                                        sel ? UI_COL_PILL_BG : UI_COL_MUTED, -1, e->hint);
            }
            if (st->cat_match_count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 16, vis * 13,
                                     (uint32_t)st->cat_match_count, (uint32_t)vis, (uint32_t)st->cat_scroll);
            }
            const CalcCatalogEntry *cur = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
            disp->draw_hline(mx + 4, mx + mw - 5, my + mh - 12, UI_COL_BORDER);
            if (cur != NULL) {
                disp->draw_text_clipped(mx + 6, my + mh - 10, mw - 12, 8, UI_COL_MUTED, -1, cur->hint);
            }
        }
    } else if (st->popup == POPUP_VARS) {
        const int mx = 10;
        const int my = 17;
        const int mw = 236;
        const int mh = 92;
        const int vis = 5;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, "Variables (VARS)");
        disp->draw_text_raw(mx + mw - 78, my + 4, 8, UI_COL_PILL_BG, -1, "OK:Ins DEL:Rm");

        if (st->vars_pending || st->purge_pending) {
            disp->draw_text_centered(mx + 6, my + 40, mw - 12, 8, UI_COL_MUTED, -1, "Loading...");
        } else if (st->vars_list.count <= 0) {
            disp->draw_text_centered(mx + 6, my + 38, mw - 12, 8, UI_COL_MUTED, -1, "No user variables");
            disp->draw_text_centered(mx + 6, my + 52, mw - 12, 8, UI_COL_MUTED, -1, "Use a:=5 or f(x):=x^2");
        } else {
            for (int r = 0; r < vis; r++) {
                int idx = st->vars_scroll + r;
                if (idx >= st->vars_list.count) break;
                int ry = my + 17 + r * 14;
                bool sel = (idx == st->popup_sel);
                if (sel) {
                    disp->draw_round_rect(mx + 4, ry, mw - 12, 13, UI_COL_INK, UI_COL_FOCUS_BG);
                } else if ((r & 1) != 0) {
                    disp->draw_rect(mx + 4, ry, mw - 12, 13, -1, UI_COL_ALT_ROW);
                }
                char plain_prev[sizeof(st->vars_list.items[idx].preview)];
                calcFormatPlainDisplay(st->vars_list.items[idx].preview, plain_prev, sizeof(plain_prev));
                snprintf(st->scratch, sizeof(st->scratch), "%s = %s",
                         st->vars_list.items[idx].name, plain_prev);
                disp->draw_text_clipped(mx + 8, ry + 3, mw - 20, 8,
                                        sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
            }
            if (st->vars_list.count > vis) {
                disp->draw_scrollbar(mx + mw - 6, my + 17, vis * 14,
                                     (uint32_t)st->vars_list.count, (uint32_t)vis, (uint32_t)st->vars_scroll);
            }
        }
    } else if (st->popup == POPUP_PRETTY) {
        const int mx = 6;
        const int my = 16;
        const int mw = 244;
        const int mh = 93;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
            const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
            static const char *const kModeNames[3] = { "Both", "Result", "Input" };
            snprintf(st->scratch, sizeof(st->scratch), "2D [%s] #%d/%d",
                     kModeNames[st->pretty_view_mode % 3],
                     st->pretty_hist_idx + 1, st->hist_count);
            disp->draw_text_clipped(mx + 5, my + 4, mw - 72, 8, UI_COL_WHITE, -1, st->scratch);
            disp->draw_text_raw(mx + mw - 66, my + 4, 8, UI_COL_PILL_BG, -1, "Arrows:Pan");

            int vx = mx + 4;
            int vy = my + 16;
            int vw = mw - 8;
            int vh = mh - 20;

            if (st->pretty_view_mode == 1) {
                calcPrettyRenderEx(disp, e.result, vx, vy, vw, vh,
                                   st->pretty_pan_x, st->pretty_pan_y,
                                   PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
            } else if (st->pretty_view_mode == 2) {
                calcPrettyRenderEx(disp, e.expr, vx, vy, vw, vh,
                                   st->pretty_pan_x, st->pretty_pan_y,
                                   PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
            } else {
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
                calcPrettyRenderEx(disp, e.expr, vx, vy, vw, in_h,
                                   0, 0, PRETTY_ALIGN_LEFT, small_in, UI_COL_TEXT, NULL);
                int div_y = vy + in_h + 1;
                disp->draw_hline(vx + 2, vx + vw - 3, div_y, UI_COL_PILL_BG);
                int res_y = div_y + 2;
                int res_h = (vy + vh) - res_y;
                if (res_h < 16) res_h = 16;
                calcPrettyRenderEx(disp, e.result, vx, res_y, vw, res_h,
                                   st->pretty_pan_x, st->pretty_pan_y,
                                   PRETTY_ALIGN_CENTER, false, UI_COL_INK, &st->pretty_bounds);
            }
        }
    } else if (st->popup == POPUP_PLOT_CALC) {
        const int mx = 34;
        const int my = 19;
        const int mw = 188;
        const int mh = 84;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, "Plot Analysis");
        disp->draw_text_raw(mx + mw - 54, my + 4, 8, UI_COL_PILL_BG, -1, "1-5 / OK");

        const char *const *items = isCn() ? kPlotCalcCn : kPlotCalcEn;
        for (int i = 0; i < PLOT_CALC_COUNT; i++) {
            int ry = my + 16 + i * 13;
            bool sel = (i == st->popup_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 8, 13, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((i & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 8, 13, -1, UI_COL_ALT_ROW);
            }
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", i + 1, items[i]);
            disp->draw_text_clipped(mx + 8, ry, mw - 16, 12,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
    }
}

static void __attribute__((target("arm"), optimize("O2")))
drawPlotCanvas(UI_Display *disp, CalcState *st) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_scale = (double)(PLOT_W - 1) / x_span;
        double y_scale = (double)(PLOT_H - 1) / y_span;
        double x_step = niceGridStep(x_span, 6);
        double y_step = st->plot_y_fitted ? niceGridStep(y_span, 5) : x_step;
        double tick_step_x = (!st->plot_y_fitted) ? (0.5 * x_step) : x_step;
        double tick_step_y = (!st->plot_y_fitted) ? (0.5 * y_step) : y_step;

        /* Subtle dotted gridlines (square cells in 1:1 mode) */
        double gx0 = ceil(x_min / x_step) * x_step;
        for (int n = 0; n < 24; n++) {
            double gx = gx0 + (double)n * x_step;
            if (gx > x_max + 1e-9 * x_step) break;
            int px = fastPlotRound((gx - x_min) * x_scale);
            if (px >= PLOT_X0 && px <= PLOT_X1) {
                for (int py = PLOT_Y0 + 1; py <= PLOT_Y1 - 1; py += 3) {
                    disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_PILL_BG);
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
                    disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_PILL_BG);
                }
            }
        }

        /* Solid axes at x=0 and y=0 with crisp unit ticks */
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
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_MUTED);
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
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_MUTED);
                    }
                }
            }
        }

        /* Function curves: f2 (dashed muted) drawn under f1 (solid 2px black) */
        for (int pass = 1; pass >= 0; pass--) {
            if (!plotSamplesMatchView(st, pass)) {
                continue;
            }
            const CalcPlotData &pdata = st->plot_data[pass];
            uint8_t col = (pass == 0) ? UI_COL_BLACK : UI_COL_MUTED;
            bool thick = (pass == 0);

            if (pdata.is_implicit) {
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
                            disp->draw_point((uint32_t)scr_x, (uint32_t)scr_y, col);
                            if (thick) {
                                if (calcPlotImplTestBit(pdata.implicit_bits, px + 1, py) ||
                                    calcPlotImplTestBit(pdata.implicit_bits, px - 1, py)) {
                                    int ny = (py + 1 < CALC_PLOT_IMPL_H) ? (scr_y + 1) : (scr_y - 1);
                                    disp->draw_point((uint32_t)scr_x, (uint32_t)ny, col);
                                } else {
                                    int nx = (px + 1 < PLOT_W) ? (scr_x + 1) : (scr_x - 1);
                                    disp->draw_point((uint32_t)nx, (uint32_t)scr_y, col);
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

            bool has_prev = false;
            double prev_x = 0.0;
            double prev_y = 0.0;

            for (int px = 0; px < cnt; px++) {
                double cur_x = pdata.x_min + dx_col * (double)px;
                double cur_y = (double)pdata.samples.y[px];
                bool cur_ok = isfinite(cur_y);

                if (cur_ok) {
                    bool draw_px = (pass == 0) || ((px & 2) == 0);
                    if (has_prev) {
                        if (!((prev_y < y_min && cur_y < y_min) ||
                              (prev_y > y_max && cur_y > y_max))) {
                            double ady = fabs(cur_y - prev_y);
                            if (ady <= 0.30 * y_span) {
                                if (draw_px) {
                                    drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            } else if (rpn_ok) {
                                double x_mid = 0.5 * (prev_x + cur_x);
                                double y_mid = 0.0;
                                double lo = (prev_y < cur_y) ? prev_y : cur_y;
                                double hi = (prev_y > cur_y) ? prev_y : cur_y;
                                bool mid_ok = st->engine.evalPlotPointFast(x_mid, st->deg_mode, &y_mid, pass) &&
                                              fabs(y_mid) < 1e30;
                                if (mid_ok && y_mid > lo && y_mid < hi) {
                                    /* Smooth monotonic steep curve (e.g. ln(x), exp(x), 1/x^2): connect via midpoint */
                                    if (draw_px) {
                                        drawClippedMathSegment(disp, prev_x, prev_y, x_mid, y_mid,
                                                               x_min, x_max, y_min, y_max,
                                                               x_scale, y_scale, col, thick);
                                        drawClippedMathSegment(disp, x_mid, y_mid, cur_x, cur_y,
                                                               x_min, x_max, y_min, y_max,
                                                               x_scale, y_scale, col, thick);
                                    }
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
                                if (!opp_sides && ady < 3.0 * y_span && draw_px) {
                                    drawClippedMathSegment(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            }
                        }
                    } else if (draw_px) {
                        drawClippedMathSegment(disp, cur_x, cur_y, cur_x, cur_y,
                                               x_min, x_max, y_min, y_max,
                                               x_scale, y_scale, col, thick);
                    }
                }

                has_prev = cur_ok;
                prev_x = cur_x;
                prev_y = cur_y;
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

        /* Trace is only drawn over samples for the current window. */
        int tfn = (st->plot_trace_fn == 1 && st->plot_active[1]) ? 1 : 0;
        if (st->plot_trace_mode && !st->plot_editing_fx && plotSamplesMatchView(st, tfn)) {
            double tx = 0.0, ty = NAN;
            if (plotGetTracePoint(st, &tx, &ty)) {
                int py = 0;
                if (plotMapY(ty, y_min, y_max, &py)) {
                    int cx = st->trace_px;
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        /* Crisp ringed crosshair */
                        disp->draw_hline(cx - 5, cx - 3, py, UI_COL_INK);
                        disp->draw_hline(cx + 3, cx + 5, py, UI_COL_INK);
                        disp->draw_vline(cx, py - 5, py - 3, UI_COL_INK);
                        disp->draw_vline(cx, py + 3, py + 5, UI_COL_INK);
                        disp->draw_rect(cx - 2, py - 2, 5, 5, UI_COL_INK, UI_COL_WHITE);
                        disp->draw_point((uint32_t)cx, (uint32_t)py, UI_COL_BLACK);
                    } else {
                        /* Offscreen Y indicator arrow at top/bottom edge */
                        int ey = (py < PLOT_Y0) ? (PLOT_Y0 + 1) : (PLOT_Y1 - 2);
                        disp->draw_rect(cx - 1, ey, 3, 2, -1, UI_COL_INK);
                    }
                }
            }
        }
    }

    /* Corner labels on subtle white backing boxes for crisp legibility */
    {
        char sy0[16], sy1[16];
        formatCompactNum(y_min, sy0, sizeof(sy0));
        formatCompactNum(y_max, sy1, sizeof(sy1));
        char ylbl[44];
        snprintf(ylbl, sizeof(ylbl), "y:[%s,%s]", sy0, sy1);
        int yw = disp->measure_text_px(ylbl, 8);
        if (yw > 120) yw = 120;
        disp->draw_rect(1, PLOT_Y0 + 1, yw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(3, PLOT_Y0 + 2, yw, 8, UI_COL_MUTED, -1, ylbl);

        char sx0[16], sx1[16];
        formatCompactNum(x_min, sx0, sizeof(sx0));
        formatCompactNum(x_max, sx1, sizeof(sx1));
        char xlbl[44];
        snprintf(xlbl, sizeof(xlbl), "x:[%s,%s]", sx0, sx1);
        int xw = disp->measure_text_px(xlbl, 8);
        if (xw > 120) xw = 120;
        int bx = PLOT_X1 - xw - 4;
        disp->draw_rect(bx, PLOT_Y1 - 10, xw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_clipped(bx + 2, PLOT_Y1 - 9, xw, 8, UI_COL_MUTED, -1, xlbl);

        int max_fw = bx - 6;
        if (max_fw > 24) {
            if (st->plot_active[1] && st->plot_expr[1][0] != '\0') {
                snprintf(st->scratch, sizeof(st->scratch), "f1=%s f2=%s",
                         st->plot_expr[0], st->plot_expr[1]);
            } else {
                snprintf(st->scratch, sizeof(st->scratch), "f1=%s", st->plot_expr[0]);
            }
            int fw = disp->measure_text_px(st->scratch, 8);
            if (fw > max_fw) fw = max_fw;
            disp->draw_rect(1, PLOT_Y1 - 10, fw + 3, 10, -1, UI_COL_WHITE);
            disp->draw_text_clipped(3, PLOT_Y1 - 9, fw, 8, UI_COL_MUTED, -1, st->scratch);
        }
    }

    /* Error card if f1 plot compile failed */
    if (!st->plot_data[0].valid && !plotSlotPending(st, 0) && !st->plot_editing_fx &&
        st->plot_data[0].err_msg[0] != '\0') {
        disp->draw_round_rect(22, 34, 212, 42, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(26, 41, 204, 12, UI_COL_INK, -1, st->plot_data[0].err_msg);
        disp->draw_text_centered(26, 58, 204, 8, UI_COL_MUTED, -1, "Press [F5] to edit f1/f2");
    }

    /* Transient toast on Plot (e.g. Root / Min / Max / Intersect result) */
    if (!st->plot_pending && !st->plot_editing_fx && st->popup == POPUP_NONE &&
        st->toast_until_ms != 0U && (int32_t)(ll_get_time_ms() - st->toast_until_ms) < 0) {
        int tw = disp->measure_text_px(st->toast_msg, 8) + 14;
        if (tw < 92) tw = 92;
        if (tw > 236) tw = 236;
        int tx = (LCD_PIX_W - tw) / 2;
        disp->draw_round_rect(tx, 18, tw, 14, UI_COL_INK, UI_COL_INK);
        disp->draw_text_centered(tx + 4, 21, tw - 8, 8, UI_COL_WHITE, -1, st->toast_msg);
    }

    /* Busy badge during Giac fallback sampling */
    if (st->plot_pending || st->engine.isBusy()) {
        static const char *const kPlotBusy[3] = {
            "Plotting.   [ON] Cancel",
            "Plotting..  [ON] Cancel",
            "Plotting... [ON] Cancel"
        };
        disp->draw_round_rect(35, 21, 186, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(34, 20, 186, 16, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(38, 24, 178, 8, UI_COL_INK, -1, kPlotBusy[st->busy_anim % 3U]);
    }

    /* Inline floating f1(x)/f2(x) editor card */
    if (st->plot_editing_fx) {
        const int mx = 10;
        const int my = 31;
        const int mw = 236;
        const int mh = 56;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        snprintf(st->scratch, sizeof(st->scratch), "Plot f%d =/expr (UP/DN: f1/f2)",
                 st->plot_edit_slot + 1);
        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, st->scratch);

        drawEditorBox(disp, &st->plot_edit,
                      mx + 6, my + 19, mw - 12, 16,
                      mx + 10, my + 21, 36,
                      true, st->cursor_visible);

        disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
        disp->draw_text_centered(mx + 6, my + 41, mw - 12, 8, UI_COL_MUTED, -1,
                                 "[ENTER] Plot   [F1] Switch f1/f2");
    }

    if (st->popup == POPUP_PLOT_CALC) {
        drawCalcPopup(disp, st);
    }

    disp->resetClip();
}

static void formatTableValue(const CalcState *st, int slot, double x, char *buf, size_t cap) {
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
        if (!plotRpnReady(st, slot)) {
            *buf++ = '~';
            --cap;
        }
        formatCompactNum(y, buf, cap);
    } else if (!plotRpnReady(st, slot) &&
               (!st->plot_data[slot].valid || x < st->plot_data[slot].x_min ||
                x > st->plot_data[slot].x_max)) {
        copyStrSafe(buf, cap, "--");
    } else {
        copyStrSafe(buf, cap, "undef");
    }
}

static void drawTableView(UI_Display *disp, CalcState *st) {
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);

    bool has_f2 = (st->plot_active[1] && st->plot_expr[1][0] != '\0');
    int col_x = 4;
    int col_f1 = has_f2 ? 84 : 112;
    int col_f2 = 170;

    /* Column header row (y=14..26) */
    disp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + 12, -1, UI_COL_SURFACE);
    disp->draw_hline(0, LCD_PIX_W - 1, UI_CONTENT_Y + 13, UI_COL_BORDER);
    disp->draw_text_raw(col_x + 4, UI_CONTENT_Y + 3, 8, UI_COL_INK, -1, "x");
    disp->draw_text_clipped(col_f1 + 4, UI_CONTENT_Y + 3, has_f2 ? 80 : 136, 8, UI_COL_INK, -1, "f1(x)");
    if (has_f2) {
        disp->draw_text_clipped(col_f2 + 4, UI_CONTENT_Y + 3, 80, 8, UI_COL_MUTED, -1, "f2(x)");
    }

    /* Vertical dividers */
    disp->draw_vline(col_f1, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
    if (has_f2) {
        disp->draw_vline(col_f2, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
    }

    double step = kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
    for (int r = 0; r < 6; r++) {
        int ry = UI_CONTENT_Y + 15 + r * 13;
        if ((r & 1) != 0) {
            disp->draw_box(0, (uint32_t)ry, LCD_PIX_W - 1, (uint32_t)(ry + 12), -1, UI_COL_ALT_ROW);
            disp->draw_vline(col_f1, ry, ry + 12, UI_COL_BORDER);
            if (has_f2) disp->draw_vline(col_f2, ry, ry + 12, UI_COL_BORDER);
        }

        double xv = st->table_x0 + step * (double)r;
        char bx[20], b1[20], b2[20];
        formatCompactNum(xv, bx, sizeof(bx));
        formatTableValue(st, 0, xv, b1, sizeof(b1));
        disp->draw_text_clipped(col_x + 2, ry + 2, col_f1 - col_x - 4, 8, UI_COL_TEXT, -1, bx);
        disp->draw_text_clipped(col_f1 + 4, ry + 2, (has_f2 ? col_f2 : LCD_PIX_W) - col_f1 - 6, 8, UI_COL_INK, -1, b1);
        if (has_f2) {
            formatTableValue(st, 1, xv, b2, sizeof(b2));
            disp->draw_text_clipped(col_f2 + 4, ry + 2, LCD_PIX_W - col_f2 - 6, 8, UI_COL_MUTED, -1, b2);
        }
    }

    disp->resetClip();
}

static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL || st->dirty_mask == 0U) return;

    uint8_t mask = st->dirty_mask;
    st->dirty_mask = 0U;

    disp->beginFrame();
    if (st->mode == MODE_CALC) {
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
        }
        // A full-screen formula pan only changes the opaque popup. The
        // narrow history margins remain intact until the next full redraw.
        if ((mask & CALC_DIRTY_HIST) && !(mask == CALC_DIRTY_HIST && st->popup == POPUP_PRETTY)) {
            drawCalcHistory(disp, st);
        }
        if (mask & CALC_DIRTY_ED) {
            disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
            bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
            drawEditorBox(disp, &st->editor,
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
    } else if (st->mode == MODE_TABLE) {
        drawTopBar(disp, st);
        drawTableView(disp, st);
        drawSoftkeyBar(disp, st);
    } else {
        if (mask == CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
        } else {
            drawTopBar(disp, st);
            drawPlotCanvas(disp, st);
            drawSoftkeyBar(disp, st);
        }
    }
    disp->endFrame();
}

/* ============================================================================
 * Keymap Translation for Editor Input (Calc Editor & Plot f(x) Editor)
 * ============================================================================ */

static char mapAlphaChar(uint32_t key, bool upper) {
    char ch = 0;
    switch (key) {
    case KEY_VARS:           ch = 'a'; break;
    case KEY_MATH:           ch = 'b'; break;
    case KEY_ABC:            ch = 'c'; break;
    case KEY_XTPHIN:         ch = 'd'; break;
    case KEY_SIN:            ch = 'e'; break;
    case KEY_COS:            ch = 'f'; break;
    case KEY_TAN:            ch = 'g'; break;
    case KEY_LN:             ch = 'h'; break;
    case KEY_LOG:            ch = 'i'; break;
    case KEY_X2:             ch = 'j'; break;
    case KEY_XY:             ch = 'k'; break;
    case KEY_LEFTBRACKET:    ch = 'l'; break;
    case KEY_RIGHTBRACKET:   ch = 'm'; break;
    case KEY_DIVISION:       ch = 'n'; break;
    case KEY_COMMA:          ch = 'o'; break;
    case KEY_7:              ch = 'p'; break;
    case KEY_8:              ch = 'q'; break;
    case KEY_9:              ch = 'r'; break;
    case KEY_MULTIPLICATION: ch = 's'; break;
    case KEY_4:              ch = 't'; break;
    case KEY_5:              ch = 'u'; break;
    case KEY_6:              ch = 'v'; break;
    case KEY_SUBTRACTION:    ch = 'w'; break;
    case KEY_1:              ch = 'x'; break;
    case KEY_2:              ch = 'y'; break;
    case KEY_3:              ch = 'z'; break;
    case KEY_PLUS:           return ' ';
    case KEY_0:              return '"';
    case KEY_DOT:            return ':';
    case KEY_NEGATIVE:       return ';';
    default:                 return 0;
    }
    if (upper && ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    return ch;
}

/* Returns true if key was handled as text/editing input */
static bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars,
                            uint32_t key, bool allow_auto_ans) {
    bool shifted = (st->shift != 0);

    if (key == KEY_LEFT) {
        if (shifted) {
            ed->cursor = 0;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            editorMoveCursor(ed, -1, vis_chars);
        }
        return true;
    }
    if (key == KEY_RIGHT) {
        if (shifted) {
            ed->cursor = ed->len;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            editorMoveCursor(ed, 1, vis_chars);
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
            char tmp[2] = { ch, '\0' };
            editorInsert(ed, tmp, 0, vis_chars);
            return true;
        }
    }

    const char *ins = NULL;
    int back = 0;
    bool auto_ans = false;

    if (shifted) {
        switch (key) {
        case KEY_X2:             ins = "sqrt()"; back = 1; break;
        case KEY_XY:             ins = "^(1/)";  back = 1; break;
        case KEY_SIN:            ins = "asin()"; back = 1; break;
        case KEY_COS:            ins = "acos()"; back = 1; break;
        case KEY_TAN:            ins = "atan()"; back = 1; break;
        case KEY_LN:             ins = "exp()";  back = 1; break;
        case KEY_LOG:            ins = "10^()";  back = 1; break;
        case KEY_XTPHIN:         ins = "e";      break;
        case KEY_NEGATIVE:       ins = "|";      break;
        case KEY_DOT:            ins = "=";      break;
        case KEY_MULTIPLICATION: ins = "!";      break;
        case KEY_DIVISION:       ins = "^(-1)";  break;
        case KEY_2:              ins = "i";      break;
        case KEY_3:              ins = "pi";     break;
        case KEY_5:              ins = "[";      break;
        case KEY_6:              ins = "]";      break;
        case KEY_8:              ins = "{";      break;
        case KEY_9:              ins = "}";      break;
        case KEY_LEFTBRACKET:    ins = "<";      break;
        case KEY_RIGHTBRACKET:   ins = ">";      break;
        case KEY_COMMA:          ins = ";";      break;
        case KEY_ENTER:          ins = "ans";    break;
        default:                 break;
        }
        if (ins != NULL) {
            st->shift = 0;
            if (!editorInsert(ed, ins, back, vis_chars)) setToast(st, "Editor full");
            return true;
        }
        return false;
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
    if (!editorInsert(ed, ins, back, vis_chars)) setToast(st, "Editor full");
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

    st->popup = POPUP_NONE;
    st->hist_focus = -1;
    if (!editorInsert(&st->editor, items[idx].text, items[idx].cursor_back, CALC_ED_VIS_CHARS))
        setToast(st, "Editor full");
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void applyMenuAction(CalcState *st, int idx) {
    st->popup = POPUP_NONE;
    switch (idx) {
    case 0: /* CAS Catalog */
        openCatalogPopup(st);
        return;
    case 1: /* Variables (VARS) */
        openVarsPopup(st);
        return;
    case 2: /* 2D Math View */
        openPrettyPopup(st, (st->hist_focus >= 0) ? st->hist_focus : (st->hist_count - 1));
        return;
    case 3: /* Toggle Inline 2D Display */
        st->pretty_mode = !st->pretty_mode;
        config_set_calc_pretty(st->pretty_mode);
        setToast(st, st->pretty_mode ? "2D Display: ON" : "2D Display: OFF");
        break;
    case 4: /* Plot f1/f2... */
        enterPlotMode(st);
        return;
    case 5: /* Insert ans */
        st->hist_focus = -1;
        editorInsert(&st->editor, "ans", 0, CALC_ED_VIS_CHARS);
        resetCursorBlink(st);
        break;
    case 6: /* Clear History */
        st->hist_count = 0;
        st->hist_focus = -1;
        st->hist_scroll = 0;
        st->hist_hscroll = 0;
        st->history_dirty = true;
        setToast(st, "History cleared");
        break;
    case 7: /* Restart CAS */
        if (st->engine.isBusy()) {
            st->engine.abortCurrent();
            setToast(st, "Cancelling busy job...");
        } else if (st->engine.beginReset()) {
            st->reset_pending = true;
            setToast(st, "Resetting CAS...");
        }
        break;
    case 8: /* Exit to Apps */
        st->exit_code = CALC_EXIT_HOME;
        st->running = false;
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

static void handlePopupKey(CalcState *st, uint32_t key) {
    if (key == KEY_F6) {
        st->popup = POPUP_NONE;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (st->popup == POPUP_PLOT_CALC) {
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < PLOT_CALC_COUNT) {
            st->popup = POPUP_NONE;
            runPlotAnalysis(st, d);
            return;
        }
        if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + PLOT_CALC_COUNT - 1) % PLOT_CALC_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + 1) % PLOT_CALC_COUNT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ENTER || key == KEY_F5) {
            int sel = st->popup_sel;
            st->popup = POPUP_NONE;
            runPlotAnalysis(st, sel);
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        const int vw = 236;
        const int vh = (st->pretty_view_mode == 0) ? 44 : 73;
        int max_px = (st->pretty_bounds.width > vw) ? (st->pretty_bounds.width - vw + 8) : 0;
        int max_py = (st->pretty_bounds.height > vh) ? (st->pretty_bounds.height - vh + 8) : 0;
        if (key == KEY_LEFT) {
            st->pretty_pan_x -= 16;
            if (st->pretty_pan_x < 0) st->pretty_pan_x = 0;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_RIGHT) {
            st->pretty_pan_x += 16;
            if (st->pretty_pan_x > max_px) st->pretty_pan_x = max_px;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_UP) {
            st->pretty_pan_y -= 12;
            if (st->pretty_pan_y < 0) st->pretty_pan_y = 0;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_DOWN) {
            st->pretty_pan_y += 12;
            if (st->pretty_pan_y > max_py) st->pretty_pan_y = max_py;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_F2) {
            st->pretty_view_mode = (st->pretty_view_mode + 1) % 3;
            st->pretty_pan_x = 0;
            st->pretty_pan_y = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_F4) {
            if (st->pretty_hist_idx > 0) {
                st->pretty_hist_idx--;
                st->pretty_pan_x = 0;
                st->pretty_pan_y = 0;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
        } else if (key == KEY_F5) {
            if (st->pretty_hist_idx + 1 < st->hist_count) {
                st->pretty_hist_idx++;
                st->pretty_pan_x = 0;
                st->pretty_pan_y = 0;
                st->dirty_mask = CALC_DIRTY_FULL;
            }
        } else if (key == KEY_F1 || key == KEY_ENTER) {
            if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count &&
                !st->hist[st->pretty_hist_idx].is_error) {
                if (!insertEditorResult(st, st->hist[st->pretty_hist_idx].result)) return;
            }
            st->popup = POPUP_NONE;
            st->hist_focus = -1;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_F3) {
            if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
                st->hist_focus = st->pretty_hist_idx;
                handleToggleSD(st);
            }
        }
        return;
    }

    if (st->popup == POPUP_VARS) {
        const int vis = 5;
        if ((key == KEY_ENTER || key == KEY_F1 || key == KEY_BACKSPACE || key == KEY_F4) &&
            st->popup_sel >= 0 && st->popup_sel < st->vars_list.count &&
            st->vars_list.items[st->popup_sel].truncated_name) {
            // A displayed prefix can name a different, shorter CAS variable.
            st->popup = POPUP_NONE;
            setToast(st, "Name too long for VARS");
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_UP && st->vars_list.count > 0) {
            if (st->popup_sel > 0) st->popup_sel--;
            if (st->popup_sel < st->vars_scroll) st->vars_scroll = st->popup_sel;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_DOWN && st->vars_list.count > 0) {
            if (st->popup_sel + 1 < st->vars_list.count) st->popup_sel++;
            if (st->popup_sel >= st->vars_scroll + vis) st->vars_scroll = st->popup_sel - vis + 1;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if ((key == KEY_ENTER || key == KEY_F1) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count) {
            if (!editorInsert(&st->editor, st->vars_list.items[st->popup_sel].name, 0, CALC_ED_VIS_CHARS))
                setToast(st, "Editor full");
            st->popup = POPUP_NONE;
            st->hist_focus = -1;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if ((key == KEY_BACKSPACE || key == KEY_F4) &&
                   st->vars_list.count > 0 && st->popup_sel < st->vars_list.count &&
                   !st->engine.isBusy()) {
            if (st->engine.beginPurgeVar(st->vars_list.items[st->popup_sel].name)) {
                st->purge_pending = true;
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
        }
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        const int vis = 5;
        if (key == KEY_LEFT || key == KEY_F1) {
            st->cat_id = (uint8_t)((st->cat_id + CAT_COUNT - 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_RIGHT || key == KEY_F2) {
            st->cat_id = (uint8_t)((st->cat_id + 1) % CAT_COUNT);
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_F3) {
            st->cat_query[0] = '\0';
            st->cat_query_len = 0;
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_UP && st->cat_match_count > 0) {
            if (st->popup_sel > 0) st->popup_sel--;
            if (st->popup_sel < st->cat_scroll) st->cat_scroll = st->popup_sel;
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if (key == KEY_DOWN && st->cat_match_count > 0) {
            if (st->popup_sel + 1 < st->cat_match_count) st->popup_sel++;
            if (st->popup_sel >= st->cat_scroll + vis) st->cat_scroll = st->popup_sel - vis + 1;
            st->dirty_mask |= CALC_DIRTY_HIST;
            return;
        }
        if ((key == KEY_ENTER || key == KEY_F5) &&
            st->cat_match_count > 0 && st->popup_sel < st->cat_match_count) {
            const CalcCatalogEntry *e = calcCatalogGet((int)st->cat_matches[st->popup_sel]);
            st->popup = POPUP_NONE;
            st->hist_focus = -1;
            if (e != NULL) {
                if (!editorInsert(&st->editor, e->tmpl, e->cursor_back, CALC_ED_VIS_CHARS))
                    setToast(st, "Editor full");
            }
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_BACKSPACE) {
            if (st->cat_query_len > 0) {
                st->cat_query[--st->cat_query_len] = '\0';
                refreshCatalogFilter(st);
                st->dirty_mask |= CALC_DIRTY_HIST;
            }
            return;
        }
        /* Direct letter typing filters catalog without needing ALPHA toggle */
        char ch = mapAlphaChar(key, false);
        if (ch >= 'a' && ch <= 'z' && st->cat_query_len + 1 < (int)sizeof(st->cat_query)) {
            st->cat_query[st->cat_query_len++] = ch;
            st->cat_query[st->cat_query_len] = '\0';
            refreshCatalogFilter(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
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
    if (key == KEY_F5) {
        st->popup = (st->popup == POPUP_MENU) ? POPUP_NONE : POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    if (st->popup == POPUP_MENU) {
        int d = keyToDigitIndex(key);
        if (d >= 0 && d < MENU_ITEM_COUNT) {
            applyMenuAction(st, d);
            return;
        }
        if (key == KEY_UP) {
            st->popup_sel = (st->popup_sel + MENU_ITEM_COUNT - 1) % MENU_ITEM_COUNT;
            st->dirty_mask |= CALC_DIRTY_HIST;
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + 1) % MENU_ITEM_COUNT;
            st->dirty_mask |= CALC_DIRTY_HIST;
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
        st->popup_sel = (st->popup_sel + count - 1) % count;
        st->dirty_mask |= CALC_DIRTY_HIST;
    } else if (key == KEY_RIGHT) {
        st->popup_sel = (st->popup_sel + 1) % count;
        st->dirty_mask |= CALC_DIRTY_HIST;
    } else if (key == KEY_UP) {
        st->popup_sel = (st->popup_sel + count - 2) % count;
        st->dirty_mask |= CALC_DIRTY_HIST;
    } else if (key == KEY_DOWN) {
        st->popup_sel = (st->popup_sel + 2) % count;
        st->dirty_mask |= CALC_DIRTY_HIST;
    } else if (key == KEY_ENTER) {
        applyTemplatePopup(st, st->popup_sel);
    }
}

/* ============================================================================
 * Plot Mode Key Handling
 * ============================================================================ */

static void handleTableKey(CalcState *st, uint32_t key) {
    double step = kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
    switch (key) {
    case KEY_UP:
        st->table_x0 -= step;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_DOWN:
        st->table_x0 += step;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F1:
        st->table_x0 -= step * 6.0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F2:
        st->table_x0 += step * 6.0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F3:
        st->table_x0 = 0.0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_LEFT:
        st->table_step_idx = (st->table_step_idx + TABLE_STEP_COUNT - 1) % TABLE_STEP_COUNT;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_RIGHT:
    case KEY_F4:
        st->table_step_idx = (st->table_step_idx + 1) % TABLE_STEP_COUNT;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F5:
    case KEY_F6:
    case KEY_PLOT:
        st->mode = MODE_PLOT;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    default:
        break;
    }
}

static void handlePlotKey(CalcState *st, uint32_t key) {
    if (st->popup == POPUP_PLOT_CALC) {
        handlePopupKey(st, key);
        return;
    }

    if (st->plot_editing_fx) {
        if (key == KEY_F6) {
            st->plot_editing_fx = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F1 || key == KEY_UP || key == KEY_DOWN) {
            char draft[CALC_EXPR_MAX];
            copyStrSafe(draft, sizeof(draft), st->plot_edit.buf);
            st->plot_edit_slot = 1 - st->plot_edit_slot;
            editorSetText(&st->plot_edit, st->plot_other_draft, 36);
            copyStrSafe(st->plot_other_draft, sizeof(st->plot_other_draft), draft);
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F2) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F3) {
            editorInsert(&st->plot_edit, "y", 0, 36);
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if (key == KEY_F4) {
            editorInsert(&st->plot_edit, "=", 0, 36);
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
            return;
        }
        if ((key == KEY_ENTER && st->shift == 0) || key == KEY_F5) {
            st->plot_editing_fx = false;
            st->plot_trace_branch = 0;
            for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
                const char *s = slot == st->plot_edit_slot ? st->plot_edit.buf : st->plot_other_draft;
                while (*s == ' ') ++s;
                if ((slot == 0 && *s == '\0') || strcmp(st->plot_expr[slot], s) == 0) continue;

                copyStrSafe(st->plot_expr[slot], sizeof(st->plot_expr[slot]), s);
                st->plot_active[slot] = *s != '\0';
                invalidatePlotSlot(st, slot);
                if (st->plot_active[slot]) {
                    if (slot == 0) {
                        st->plot_y_fitted = false;
                        applySquareYRange(st, 0.0);
                        st->plot_autocenter_pending = true;
                    }
                    queuePlotCompile(st, slot, false);
                } else {
                    st->plot_compile_queue &= (uint8_t)~(1U << slot);
                    st->plot_trace_fn = 0;
                }
            }
            resamplePlot(st, false);
            return;
        }
        if (handleEditorKey(st, &st->plot_edit, 36, key, false)) {
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->shift != 0) {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }

    /* Normal Plot navigation / controls */
    bool shifted = (st->shift != 0);
    if (shifted) {
        st->shift = 0;
    }

    switch (key) {
    case KEY_F1:
        st->plot_trace_mode = !st->plot_trace_mode;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_F2:
    case KEY_PLUS:
        zoomPlot(st, 0.65);
        break;

    case KEY_F3:
    case KEY_SUBTRACTION:
        zoomPlot(st, 1.54);
        break;

    case KEY_F4:
        if (shifted) {
            st->popup = POPUP_PLOT_CALC;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->plot_y_fitted) {
            double cy = (st->plot_y_min <= 0.0 && st->plot_y_max >= 0.0)
                            ? 0.0
                            : 0.5 * (st->plot_y_min + st->plot_y_max);
            applySquareYRange(st, cy);
            st->plot_autocenter_pending = false;
            ensureSquareCurveVisible(st);
            if (anyPlotImplicit(st)) {
                resamplePlot(st, false);
            } else {
                st->dirty_mask = CALC_DIRTY_FULL;
            }
        } else {
            st->plot_y_fitted = true;
            st->plot_autocenter_pending = false;
            if (plotSamplesMatchView(st, 0)) {
                applyAutoYRange(st, st->plot_data[0].y_min_auto, st->plot_data[0].y_max_auto);
                if (anyPlotImplicit(st)) {
                    resamplePlot(st, false);
                } else {
                    st->dirty_mask = CALC_DIRTY_FULL;
                }
            } else {
                resamplePlot(st, true);
            }
        }
        break;

    case KEY_BACKSPACE:
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        applySquareYRange(st, 0.0);
        st->trace_px = PLOT_W / 2;
        st->plot_autocenter_pending = true;
        resamplePlot(st, false);
        break;

    case KEY_MATH:
        st->popup = POPUP_PLOT_CALC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_NUM:
        st->mode = MODE_TABLE;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_F5:
    case KEY_SYMB:
        st->plot_edit_slot = 0;
        editorSetText(&st->plot_edit, st->plot_expr[0], 36);
        copyStrSafe(st->plot_other_draft, sizeof(st->plot_other_draft), st->plot_expr[1]);
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_F6:
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        break;

    case KEY_LEFT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            double dx = 0.15 * (st->plot_x_max - st->plot_x_min);
            st->plot_x_min -= dx;
            st->plot_x_max -= dx;
            st->plot_y_fitted = false;
            resamplePlot(st, false);
        }
        break;

    case KEY_RIGHT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px += step;
            if (st->trace_px >= PLOT_W) st->trace_px = PLOT_W - 1;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            double dx = 0.15 * (st->plot_x_max - st->plot_x_min);
            st->plot_x_min += dx;
            st->plot_x_max += dx;
            st->plot_y_fitted = false;
            resamplePlot(st, false);
        }
        break;

    case KEY_UP:
    case KEY_DOWN: {
        if (!shifted && st->plot_trace_mode && st->plot_active[1] && st->plot_data[1].valid) {
            st->plot_trace_fn = 1 - st->plot_trace_fn;
        } else if (!shifted && st->plot_trace_mode && st->plot_data[0].is_implicit) {
            st->plot_trace_branch += (key == KEY_UP) ? -1 : 1;
        } else {
            double dy = 0.15 * (st->plot_y_max - st->plot_y_min);
            st->plot_y_min += (key == KEY_UP) ? dy : -dy;
            st->plot_y_max += (key == KEY_UP) ? dy : -dy;
            st->plot_y_fitted = false;
            if (anyPlotImplicit(st)) {
                resamplePlot(st, false);
                break;
            }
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

    switch (key) {
    case KEY_UP:
        if (st->hist_focus > 0) {
            st->hist_focus--;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST;
        }
        return;

    case KEY_DOWN:
        if (st->hist_focus + 1 < st->hist_count) {
            st->hist_focus++;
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

    case KEY_LEFT: {
        int step = shifted ? 10 : 3;
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        st->hist_hscroll -= step;
        if (st->hist_hscroll < 0) st->hist_hscroll = 0;
        st->dirty_mask |= CALC_DIRTY_HIST;
        return;
    }

    case KEY_RIGHT: {
        int step = shifted ? 10 : 3;
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        st->hist_hscroll += step;
        st->dirty_mask |= CALC_DIRTY_HIST;
        return;
    }

    case KEY_F1: /* CopyE */
        editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F2: /* CopyR */
        if (!st->hist[st->hist_focus].is_error) {
            if (!insertEditorResult(st, st->hist[st->hist_focus].result)) return;
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F3:
    case KEY_APPS:
    case KEY_NUM:
        handleToggleSD(st);
        return;

    case KEY_F4: /* 2D Pretty-Print View */
        openPrettyPopup(st, st->hist_focus);
        return;

    case KEY_F5:
    case KEY_BACKSPACE: {
        int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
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
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_ENTER:
        if (shifted) {
            st->shift = 0;
            if (!st->hist[st->hist_focus].is_error) {
                if (!insertEditorResult(st, st->hist[st->hist_focus].result)) return;
            }
        } else {
            editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_PLOT:
        enterPlotMode(st);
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

static void autoCloseParens(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->len <= 0) return;
    char stk[8];
    int sp = 0;
    for (int i = 0; i < ed->len; i++) {
        char c = ed->buf[i];
        if (c == '(' || c == '[' || c == '{') {
            if (sp < 8) stk[sp++] = c;
        } else if (c == ')' || c == ']' || c == '}') {
            char need = (c == ')') ? '(' : ((c == ']') ? '[' : '{');
            if (sp > 0 && stk[sp - 1] == need) sp--;
        }
    }
    if (sp > 0) {
        ed->cursor = ed->len;
        while (sp > 0) {
            char open = stk[--sp];
            const char *close = (open == '(') ? ")" : ((open == '[') ? "]" : "}");
            editorInsert(ed, close, 0, vis_chars);
        }
    }
}

static void handleCalcKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        handleHistoryBrowseKey(st, key);
        return;
    }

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
        st->shift = 0;
        handleToggleSD(st);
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
        st->shift = 0;
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F6) {
        st->shift = 0;
        enterPlotMode(st);
        return;
    }

    /* Hardware shortcut keys (when not in ALPHA letter entry) */
    if (st->alpha == 0 && st->shift == 0) {
        if (key == KEY_APPS || key == KEY_NUM) {
            handleToggleSD(st);
            return;
        }
        if (key == KEY_PLOT) {
            enterPlotMode(st);
            return;
        }
        if (key == KEY_MATH) {
            openCatalogPopup(st);
            return;
        }
        if (key == KEY_SYMB) {
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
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
        if (st->editor.len > 0) {
            autoCloseParens(&st->editor, CALC_ED_VIS_CHARS);
            startEval(st, st->editor.buf, st->approx_mode);
        }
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

static void dispatchKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st == NULL) return;
    SystemNotifyUserActivity();

    /* Global SHIFT + ON -> Shutdown */
    if (!is_repeat && key == KEY_ON && st->shift != 0) {
        st->shift = 0;
        st->exit_code = CALC_EXIT_SHUTDOWN;
        st->running = false;
        return;
    }

    /* Modifiers */
    if (!is_repeat && key == KEY_SHIFT) {
        st->shift = (st->shift == 0) ? 1 : 0;
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }
    if (!is_repeat && key == KEY_ALPHA) {
        if (st->alpha == 0) st->alpha = 2;      /* a..z */
        else if (st->alpha == 2) st->alpha = 1; /* A..Z */
        else st->alpha = 0;                     /* off  */
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* Global HOME -> Exit cleanly to ExistOS Apps home */
    if (!is_repeat && key == KEY_HOME) {
        st->exit_code = CALC_EXIT_HOME;
        st->running = false;
        return;
    }

    /* Global ON (unshifted) -> Cancel / Close / Clear */
    if (!is_repeat && key == KEY_ON) {
        if (st->engine.isBusy()) {
            st->plot_compile_queue = 0U;
            st->engine.abortCurrent();
            setToast(st, "Cancelling...");
        } else if (st->popup != POPUP_NONE) {
            st->popup = POPUP_NONE;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_PLOT && st->plot_editing_fx) {
            st->plot_editing_fx = false;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_CALC && st->hist_focus >= 0) {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_CALC && st->editor.len > 0) {
            editorClear(&st->editor);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
        }
        return;
    }

    /* Global VIEWS -> Close popup / Exit Table->Plot / Exit Plot->Calc / Exit Calc->Home */
    if (!is_repeat && key == KEY_VIEWS) {
        if (st->popup != POPUP_NONE) {
            st->popup = POPUP_NONE;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_TABLE) {
            st->mode = MODE_PLOT;
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (st->mode == MODE_PLOT) {
            if (st->plot_editing_fx) {
                st->plot_editing_fx = false;
            } else {
                st->mode = MODE_CALC;
                resetCursorBlink(st);
            }
            st->dirty_mask = CALC_DIRTY_FULL;
        } else {
            st->exit_code = CALC_EXIT_HOME;
            st->running = false;
        }
        return;
    }

    if (st->mode == MODE_TABLE) {
        handleTableKey(st, key);
    } else if (st->mode == MODE_PLOT) {
        handlePlotKey(st, key);
    } else {
        handleCalcKey(st, key);
    }

    refreshIndicators(st, false);
}

/* ============================================================================
 * Engine Result Polling
 * ============================================================================ */

static void pollEngineResults(CalcState *st) {
    if (st == NULL) return;

    if (st->engine.takeEvalResult(&st->tmp_eval)) {
        st->eval_pending = false;
        if (st->tmp_eval.status == CALC_ERR_ABORTED) {
            setToast(st, "Cancelled");
        } else {
            bool is_err = (st->tmp_eval.status != CALC_OK);
            const char *out_str = st->tmp_eval.output;
            if (out_str[0] == '\0') {
                if (st->tmp_eval.status == CALC_ERR_SYNTAX) out_str = "Syntax error";
                else if (st->tmp_eval.status == CALC_ERR_MEMORY) out_str = "Out of memory";
                else if (st->tmp_eval.status == CALC_ERR_EVAL) out_str = "Eval error";
                else out_str = "0";
            }

            histAppend(st, st->pending_expr, out_str, st->tmp_eval.alternate,
                       is_err, st->tmp_eval.is_approx);
            st->history_dirty = true;
            const char *current = st->editor.buf;
            while (*current == ' ') current++;
            if (!is_err && strcmp(current, st->pending_expr) == 0) {
                editorClear(&st->editor);
            }
        }
        resetCursorBlink(st);
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
    }

    /* Detect async CAS context init completion */
    if (!st->cas_was_ready && st->engine.isReady()) {
        st->cas_was_ready = true;
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (st->engine.takeVarsList(&st->vars_list)) {
        st->vars_pending = false;
        if (st->popup_sel >= st->vars_list.count) {
            st->popup_sel = (st->vars_list.count > 0) ? (st->vars_list.count - 1) : 0;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (st->engine.takePurgeDone()) {
        st->purge_pending = false;
        if (st->popup == POPUP_VARS && st->engine.beginListVars()) {
            st->vars_pending = true;
        }
        st->dirty_mask |= CALC_DIRTY_HIST;
    }

    if (const CalcPlotData *result = st->engine.takePlotResult()) {
        st->plot_pending = false;
        int slot = (result->slot >= 0 && result->slot < CALC_PLOT_SLOTS) ? result->slot : 0;
        if (st->plot_active[slot] && !plotSlotPending(st, slot) &&
            st->plot_pending_revision == st->plot_revision[slot]) {
            if (result->aborted) {
                setToast(st, "Plot cancelled");
            } else if (st->plot_pending_deg == st->deg_mode &&
                       result->x_min == st->plot_x_min && result->x_max == st->plot_x_max &&
                       (!result->is_implicit ||
                        (result->y_min == st->plot_y_min && result->y_max == st->plot_y_max))) {
                st->plot_data[slot] = *result;
                st->plot_deg_compiled[slot] = st->plot_pending_deg;
                if (slot == 0 && st->plot_data[0].valid) {
                    if (st->plot_autofit_pending) {
                        st->plot_autofit_pending = false;
                        applyAutoYRange(st, st->plot_data[0].y_min_auto, st->plot_data[0].y_max_auto);
                        if (anyPlotImplicit(st)) resamplePlot(st, false);
                    } else if (st->plot_autocenter_pending && !st->plot_y_fitted) {
                        ensureSquareCurveVisible(st);
                        st->plot_autocenter_pending = false;
                        if (st->plot_active[1] && st->plot_data[1].is_implicit &&
                            !plotSamplesMatchView(st, 1)) queuePlotCompile(st, 1, false);
                    }
                }
            } else if (st->plot_pending_deg == st->deg_mode) {
                /* Viewport changed while compiling (e.g. vertical pan on implicit plot) */
                queuePlotCompile(st, slot, st->plot_autofit_pending);
            }
        }
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    CalcRootResult root;
    if (st->engine.takePlotRoot(&root) && st->mode == MODE_PLOT &&
        !st->plot_pending && st->plot_compile_queue == 0U &&
        st->plot_active[0] && (!root.intersection || st->plot_active[1])) {
        if (root.aborted) {
            setToast(st, "Cancelled");
        } else if (root.found) {
            st->plot_trace_fn = 0;
            plotJumpTraceToX(st, root.x);
            char sx[16], sy[16];
            formatCompactNum(root.x, sx, sizeof(sx));
            formatCompactNum(root.y, sy, sizeof(sy));
            snprintf(st->scratch, sizeof(st->scratch), "%s x=%s y=%s",
                     root.intersection ? "Isect" : "Root", sx, sy);
            setToast(st, st->scratch);
        } else {
            setToast(st, root.intersection ? "No intersect in view" : "No root in view");
        }
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    if (st->engine.takeResetDone()) {
        st->reset_pending = false;
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) invalidatePlotSlot(st, slot);
        setToast(st, "CAS restarted");
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST);
    }

    startQueuedPlotCompile(st);
}

} /* namespace */

/* ============================================================================
 * Public Entry Point
 * ============================================================================ */

extern "C" int RunNativeCalc(UI_Display *disp) {
    if (disp == NULL || !disp->hasBuffer()) {
        return CALC_EXIT_HOME;
    }

    /* Non-fatal malloc: avoids triggering fatal vApplicationMallocFailedHook if heap is tight */
    void *raw = malloc(sizeof(CalcState));
    if (raw == NULL) {
        UI_Modal::drawCard(disp, "Calculator", "Out of memory", "Returning...");
        vTaskDelay(pdMS_TO_TICKS(1000));
        return CALC_EXIT_HOME;
    }

    CalcState *st = new (raw) CalcState();
    st->deg_mode = config_get_calc_deg();
    st->approx_mode = config_get_calc_approx();
    st->pretty_mode = config_get_calc_pretty();

    if (!st->engine.start()) {
        UI_Modal::drawCard(disp, "Calculator", "CAS worker failed to start", "Returning...");
        vTaskDelay(pdMS_TO_TICKS(1200));
        st->~CalcState();
        free(st);
        return CALC_EXIT_HOME;
    }

    loadHistory(st);
    drainKeyFifo();

    st->last_sec = ll_rtc_get_sec();
    st->last_hm = (st->last_sec / 60U) % 1440U;
    {
        uint32_t mv = ll_get_bat_voltage();
        st->last_batt_dv = (mv < 400U) ? 0U : (mv / 100U);
    }
    st->last_blink_ms = ll_get_time_ms();
    st->last_busy_ms = st->last_blink_ms;

    refreshIndicators(st, true);
    renderScreen(disp, st);

    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;

    while (st->running) {
        SystemUICheckSuspendPoint();
        if (!st->engine.isRunning()) {
            UI_Modal::drawCard(disp, "Calculator", "CAS unavailable", "Returning...");
            vTaskDelay(pdMS_TO_TICKS(1200));
            break;
        }

        /* Drain FIFO key events */
        uint32_t ev;
        while (st->running && (ev = ll_vm_pop_key()) != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U) {
                CalcMode prev_mode = st->mode;
                CalcPopup prev_popup = st->popup;
                bool prev_plot_ed = st->plot_editing_fx;

                dispatchKey(st, key, false);

                if (st->running && isRepeatableKey(key) &&
                    st->mode == prev_mode &&
                    st->popup == prev_popup &&
                    st->plot_editing_fx == prev_plot_ed) {
                    held_key = key;
                    next_repeat_ms = ll_get_time_ms() + KEY_REPEAT_DELAY_MS;
                } else {
                    held_key = 0xFFFFU;
                }
            } else {
                if (key == held_key) {
                    held_key = 0xFFFFU;
                }
            }
        }

        if (!st->running) break;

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

        /* Poll async CAS / Plot worker results */
        pollEngineResults(st);

        uint32_t now_ms = ll_get_time_ms();

        /* Expire transient toast */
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

        /* Cursor blink at 500 ms: partial 16-row editor-box-only redraw avoids full-screen
         * DMA and eliminates idle VRAM page-fault churn while saving battery power. */
        bool has_cursor =
            ((st->mode == MODE_CALC && st->hist_focus < 0 && st->popup == POPUP_NONE &&
              !st->engine.isBusy()) ||
             (st->mode == MODE_PLOT && st->plot_editing_fx));
        if (has_cursor && (uint32_t)(now_ms - st->last_blink_ms) >= CURSOR_BLINK_MS) {
            st->last_blink_ms = now_ms;
            st->cursor_visible = !st->cursor_visible;
            if (st->dirty_mask == 0U) {
                disp->beginFrame();
                if (st->mode == MODE_CALC) {
                    drawEditorBox(disp, &st->editor,
                                  CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                                  CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                                  true, st->cursor_visible);
                } else {
                    drawEditorBox(disp, &st->plot_edit,
                                  16, 50, 224, 16,
                                  20, 52, 36,
                                  true, st->cursor_visible);
                }
                disp->endFrame();
            }
        }

        /* 1 Hz check: only redraw TopBar when HH:MM or 0.1V battery changes, and check Auto-Off */
        uint32_t cur_sec = ll_rtc_get_sec();
        if (cur_sec != st->last_sec) {
            st->last_sec = cur_sec;
            if (!st->engine.isBusy() && SystemCheckAutoPowerOff()) {
                st->exit_code = CALC_EXIT_SHUTDOWN;
                st->running = false;
                break;
            }
            if (st->mode == MODE_CALC) {
                uint32_t cur_hm = (cur_sec / 60U) % 1440U;
                uint32_t mv = ll_get_bat_voltage();
                uint32_t cur_dv = (mv < 400U) ? 0U : (mv / 100U);
                if (cur_hm != st->last_hm || cur_dv != st->last_batt_dv) {
                    st->last_hm = cur_hm;
                    st->last_batt_dv = cur_dv;
                    st->dirty_mask |= CALC_DIRTY_TOP;
                }
            }
        }

        if (st->dirty_mask != 0U) {
            renderScreen(disp, st);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* Clean teardown: stop worker, persist history & config, reset LCD indicators, free heap */
    st->engine.stop();
    saveHistory(st);
    config_flush_if_dirty();
    ll_disp_set_indicator(0, -1);
    drainKeyFifo();

    int ret = st->exit_code;
    st->~CalcState();
    free(st);
    calcPrettyReleaseCache();
    return ret;
}
