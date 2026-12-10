#include "CalcApp.h"
#include "CalcEngine.h"

#include "FreeRTOS.h"
#include "task.h"

#include "SystemFs.h"
#include "SystemUI.h"
#include "UICore.h"
#include "UI_Config.h"
#include "filesystem/fatfs/ff.h"
#include "keyboard_gii39.h"
#include "sys_llapi.h"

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
static const size_t CALC_HIST_EXPR_MAX    = 128U;
static const size_t CALC_HIST_RES_MAX     = 192U;
static const size_t CALC_HIST_FILE_MAX    = 8192U;
static const char CALC_HIST_PATH[]        = "/calc_history.txt";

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
static const double PLOT_DEFAULT_YMIN     = -3.5;
static const double PLOT_DEFAULT_YMAX     = 3.5;

/* Key repeat & animation timings */
static const uint32_t KEY_REPEAT_DELAY_MS = 260U;
static const uint32_t KEY_REPEAT_RATE_MS  = 45U;
static const uint32_t CURSOR_BLINK_MS     = 500U;
static const uint32_t BUSY_ANIM_MS        = 250U;
static const uint32_t TOAST_DURATION_MS   = 1100U;

enum CalcMode {
    MODE_CALC = 0,
    MODE_PLOT = 1
};

enum CalcPopup {
    POPUP_NONE = 0,
    POPUP_CAS  = 1,
    POPUP_FUNC = 2,
    POPUP_MENU = 3
};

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

static const int MENU_ITEM_COUNT = 6;
static const char *const kMenuItems[MENU_ITEM_COUNT] = {
    "Insert ans",
    "Plot f(x)...",
    "Clear History",
    "Restart CAS",
    "Open KhiCAS Pro",
    "Exit to Apps"
};

/* ============================================================================
 * Heap-Allocated Calculator State (keeps UI_Task 4 KB stack untouched)
 * ============================================================================ */

struct CalcHistEntry {
    char expr[CALC_HIST_EXPR_MAX];
    char result[CALC_HIST_RES_MAX];
    bool is_error;
    bool is_approx;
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
    int shift; /* 0 = off, 1 = one-shot shift */
    int alpha; /* 0 = off, 1 = A..Z, 2 = a..z */

    CalcHistEntry hist[CALC_HIST_MAX];
    int hist_count;
    int hist_focus;   /* -1 = editor focused, 0..hist_count-1 = browsing */
    int hist_scroll;  /* first visible history index */
    int hist_hscroll; /* horizontal char scroll for long focused result */
    bool history_dirty;

    CalcEditor editor;
    CalcEditor plot_edit;

    /* Async job state */
    bool eval_pending;
    bool eval_toggle_sd;
    int eval_toggle_idx;
    char pending_expr[CALC_EXPR_MAX];
    CalcEvalResult tmp_eval;

    bool reset_pending;

    /* 2D Plotter state */
    char plot_expr[CALC_EXPR_MAX];
    bool plot_deg_compiled;
    bool plot_pending;
    bool plot_autofit_pending;
    bool plot_recompile_queued;
    bool plot_autofit_queued;
    bool plot_trace_mode;
    bool plot_editing_fx;
    bool plot_y_fitted;
    double plot_x_min;
    double plot_x_max;
    double plot_y_min;
    double plot_y_max;
    int trace_px;
    CalcPlotData plot_data;

    /* UI timers, indicators & feedback */
    bool cursor_visible;
    uint32_t last_blink_ms;
    uint32_t last_sec;
    uint32_t last_busy_ms;
    uint8_t busy_anim;
    int last_ind_mask;

    char toast_msg[48];
    uint32_t toast_until_ms;

    char scratch[256]; /* shared heap formatting buffer */

    int exit_code;
    bool running;
    bool needs_redraw;

    CalcState()
        : engine(),
          mode(MODE_CALC),
          popup(POPUP_NONE),
          popup_sel(0),
          deg_mode(false),
          approx_mode(false),
          shift(0),
          alpha(0),
          hist_count(0),
          hist_focus(-1),
          hist_scroll(0),
          hist_hscroll(0),
          history_dirty(false),
          eval_pending(false),
          eval_toggle_sd(false),
          eval_toggle_idx(-1),
          reset_pending(false),
          plot_deg_compiled(false),
          plot_pending(false),
          plot_autofit_pending(false),
          plot_recompile_queued(false),
          plot_autofit_queued(false),
          plot_trace_mode(true),
          plot_editing_fx(false),
          plot_y_fitted(false),
          plot_x_min(PLOT_DEFAULT_XMIN),
          plot_x_max(PLOT_DEFAULT_XMAX),
          plot_y_min(PLOT_DEFAULT_YMIN),
          plot_y_max(PLOT_DEFAULT_YMAX),
          trace_px(PLOT_W / 2),
          cursor_visible(true),
          last_blink_ms(0U),
          last_sec(0U),
          last_busy_ms(0U),
          busy_anim(0U),
          last_ind_mask(-1),
          toast_until_ms(0U),
          exit_code(CALC_EXIT_HOME),
          running(true),
          needs_redraw(true) {
        memset(hist, 0, sizeof(hist));
        memset(&editor, 0, sizeof(editor));
        memset(&plot_edit, 0, sizeof(plot_edit));
        memset(pending_expr, 0, sizeof(pending_expr));
        memset(&tmp_eval, 0, sizeof(tmp_eval));
        memset(plot_expr, 0, sizeof(plot_expr));
        memset(&plot_data, 0, sizeof(plot_data));
        memset(toast_msg, 0, sizeof(toast_msg));
        memset(scratch, 0, sizeof(scratch));
        strncpy(plot_expr, "sin(x)", sizeof(plot_expr) - 1U);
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
    st->needs_redraw = true;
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

static bool hasValidHistory(const CalcState *st) {
    if (st == NULL) return false;
    for (int i = st->hist_count - 1; i >= 0; i--) {
        if (!st->hist[i].is_error && st->hist[i].result[0] != '\0') {
            return true;
        }
    }
    return false;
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
    int tlen = (int)strlen(text);
    if (tlen <= 0) return false;

    int cap = (int)sizeof(ed->buf) - 1;
    int avail = cap - ed->len;
    if (avail <= 0) return false;
    if (tlen > avail) {
        tlen = avail;
        cursor_back = 0;
    }

    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;

    memmove(&ed->buf[ed->cursor + tlen], &ed->buf[ed->cursor], (size_t)(ed->len - ed->cursor + 1));
    memcpy(&ed->buf[ed->cursor], text, (size_t)tlen);
    ed->len += tlen;
    ed->buf[ed->len] = '\0';

    int new_cur = ed->cursor + tlen - cursor_back;
    if (new_cur < 0) new_cur = 0;
    if (new_cur > ed->len) new_cur = ed->len;
    ed->cursor = new_cur;
    editorUpdateScroll(ed, vis_chars);
    return true;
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
                       bool is_error, bool is_approx) {
    if (st == NULL || expr == NULL || res == NULL) return;
    if (st->hist_count >= CALC_HIST_MAX) {
        memmove(&st->hist[0], &st->hist[1],
                (size_t)(CALC_HIST_MAX - 1) * sizeof(CalcHistEntry));
        st->hist_count = CALC_HIST_MAX - 1;
    }
    CalcHistEntry *e = &st->hist[st->hist_count++];
    copyStrSafe(e->expr, sizeof(e->expr), expr);
    copyStrSafe(e->result, sizeof(e->result), res);
    e->is_error = is_error;
    e->is_approx = is_approx;
    st->hist_focus = -1;
    st->hist_hscroll = 0;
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
    const char *expr = line;
    const char *res = tab + 1;
    if (expr[0] == '\0') return;

    histAppend(st, expr, res, false, false);
}

static void loadHistory(CalcState *st) {
    if (st == NULL || !SystemFSIsMounted()) return;

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    char *chunk = (char *)malloc(256U);
    char *line = (char *)malloc(384U);
    if (fp == NULL || chunk == NULL || line == NULL) {
        free(line);
        free(chunk);
        free(fp);
        return;
    }

    if (f_open(fp, CALC_HIST_PATH, FA_READ) == FR_OK) {
        size_t total_read = 0U;
        size_t line_len = 0U;
        bool overflow = false;

        while (total_read < CALC_HIST_FILE_MAX) {
            UINT to_read = (UINT)((CALC_HIST_FILE_MAX - total_read < 256U)
                                      ? (CALC_HIST_FILE_MAX - total_read)
                                      : 256U);
            UINT br = 0U;
            if (f_read(fp, chunk, to_read, &br) != FR_OK || br == 0U) {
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
                    if (line_len + 1U < 384U) {
                        line[line_len++] = c;
                    } else {
                        overflow = true;
                    }
                }
            }
        }
        if (!overflow && line_len > 0U) {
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
    char *line = (char *)malloc(384U);
    if (fp == NULL || line == NULL) {
        free(line);
        free(fp);
        return;
    }

    if (f_open(fp, CALC_HIST_PATH, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK) {
        size_t written_total = 0U;
        for (int i = 0; i < st->hist_count; i++) {
            const CalcHistEntry *e = &st->hist[i];
            if (e->expr[0] == '\0') continue;

            char clean_e[CALC_HIST_EXPR_MAX];
            char clean_r[CALC_HIST_RES_MAX];
            sanitizeField(clean_e, sizeof(clean_e), e->expr);
            sanitizeField(clean_r, sizeof(clean_r), e->result);

            int n = snprintf(line, 384U, "%s\t%s\n", clean_e, clean_r);
            if (n <= 0) continue;
            size_t len = (size_t)n;
            if (len >= 384U) len = 383U;
            if (written_total + len > CALC_HIST_FILE_MAX) {
                break;
            }
            UINT bw = 0U;
            if (f_write(fp, line, (UINT)len, &bw) != FR_OK || bw != (UINT)len) {
                break;
            }
            written_total += len;
        }
        (void)f_sync(fp);
        (void)f_close(fp);
        st->history_dirty = false;
    }

    free(line);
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

static void startPlotCompile(CalcState *st, bool autofit_y) {
    if (st == NULL) return;
    if (st->plot_expr[0] == '\0') {
        copyStrSafe(st->plot_expr, sizeof(st->plot_expr), "sin(x)");
    }
    if (st->engine.isBusy()) {
        st->plot_recompile_queued = true;
        st->plot_autofit_queued = autofit_y;
        st->engine.abortCurrent();
        st->needs_redraw = true;
        return;
    }
    st->plot_recompile_queued = false;
    st->plot_autofit_queued = false;
    st->plot_deg_compiled = st->deg_mode;
    st->plot_autofit_pending = autofit_y;
    if (st->engine.beginPlotCompile(st->plot_expr, st->deg_mode,
                                    st->plot_x_min, st->plot_x_max, PLOT_W)) {
        st->plot_pending = true;
    } else {
        st->plot_pending = false;
        setToast(st, "CAS busy");
    }
    refreshIndicators(st, false);
    st->needs_redraw = true;
}

static void resamplePlot(CalcState *st, bool autofit_y) {
    if (st == NULL) return;
    if (st->engine.hasFastPlot() && st->plot_deg_compiled == st->deg_mode) {
        if (st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                    PLOT_W, st->deg_mode, &st->plot_data)) {
            if (autofit_y && st->plot_data.valid) {
                applyAutoYRange(st, st->plot_data.y_min_auto, st->plot_data.y_max_auto);
            }
            st->needs_redraw = true;
            return;
        }
    }
    startPlotCompile(st, autofit_y);
}

static double plotPixelToX(const CalcState *st, int px) {
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    return st->plot_x_min +
           ((double)px / (double)(PLOT_W - 1)) * (st->plot_x_max - st->plot_x_min);
}

static bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = plotPixelToX(st, st->trace_px);
    if (x_out != NULL) *x_out = x;

    double y = NAN;
    if (st->engine.hasFastPlot() && st->plot_deg_compiled == st->deg_mode) {
        if (!st->engine.evalPlotPointFast(x, st->deg_mode, &y)) {
            y = NAN;
        }
    } else if (st->plot_data.valid &&
               st->trace_px >= 0 && st->trace_px < st->plot_data.count) {
        y = (double)st->plot_data.y[st->trace_px];
    }
    if (y_out != NULL) *y_out = y;
    return isfinite(y);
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

static void drawClippedPlotSegment(UI_Display *disp, int x0, int y0, int x1, int y1, uint8_t col) {
    if ((y0 < PLOT_Y0 && y1 < PLOT_Y0) || (y0 > PLOT_Y1 && y1 > PLOT_Y1)) {
        return;
    }
    int cy0 = y0;
    int cy1 = y1;
    if (cy0 < PLOT_Y0) cy0 = PLOT_Y0;
    if (cy0 > PLOT_Y1) cy0 = PLOT_Y1;
    if (cy1 < PLOT_Y0) cy1 = PLOT_Y0;
    if (cy1 > PLOT_Y1) cy1 = PLOT_Y1;
    disp->draw_line((uint32_t)x0, (uint32_t)cy0, (uint32_t)x1, (uint32_t)cy1, col);
}

static void enterPlotMode(CalcState *st) {
    if (st == NULL) return;
    st->popup = POPUP_NONE;
    st->hist_focus = -1;
    st->mode = MODE_PLOT;
    st->plot_editing_fx = false;
    st->plot_trace_mode = true;

    bool expr_changed = false;
    /* If user typed an expression in Calc editor, offer to plot it immediately;
     * otherwise auto-pick the most recent history expression/result containing 'x'. */
    const char *candidate = NULL;
    if (st->editor.len > 0) {
        const char *s = st->editor.buf;
        while (*s == ' ') s++;
        if (*s != '\0' && strchr(s, '=') == NULL) {
            candidate = s;
        }
    } else if (st->hist_count > 0) {
        const CalcHistEntry &last = st->hist[st->hist_count - 1];
        if (!last.is_error && last.result[0] != '\0' &&
            (strchr(last.result, 'x') != NULL || strchr(last.result, 'X') != NULL) &&
            strchr(last.result, '=') == NULL && strchr(last.result, '[') == NULL) {
            candidate = last.result;
        } else if (!last.is_error && last.expr[0] != '\0' &&
                   (strchr(last.expr, 'x') != NULL || strchr(last.expr, 'X') != NULL) &&
                   strchr(last.expr, '=') == NULL) {
            candidate = last.expr;
        }
    }
    if (candidate != NULL && strcmp(st->plot_expr, candidate) != 0) {
        copyStrSafe(st->plot_expr, sizeof(st->plot_expr), candidate);
        expr_changed = true;
    }

    if (expr_changed || !st->plot_data.valid || st->plot_deg_compiled != st->deg_mode) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        st->trace_px = PLOT_W / 2;
        st->plot_y_fitted = true;
        startPlotCompile(st, true);
    }
    st->needs_redraw = true;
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

static void startEval(CalcState *st, const char *expr, bool approx,
                      bool is_sd_toggle, int sd_idx) {
    if (st == NULL || expr == NULL) return;
    while (*expr == ' ') expr++;
    if (*expr == '\0') return;

    if (st->engine.isBusy()) {
        setToast(st, "Busy - press [ON] to cancel");
        return;
    }

    copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
    st->eval_toggle_sd = is_sd_toggle;
    st->eval_toggle_idx = sd_idx;

    if (st->engine.beginEval(st->pending_expr, approx, st->deg_mode)) {
        st->eval_pending = true;
    } else {
        st->eval_pending = false;
        setToast(st, "CAS engine busy");
    }
    refreshIndicators(st, false);
    st->needs_redraw = true;
}

static void handleToggleSD(CalcState *st) {
    if (st == NULL) return;
    st->approx_mode = !st->approx_mode;

    if (st->engine.isBusy()) {
        st->needs_redraw = true;
        return;
    }

    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        int idx = st->hist_focus;
        if (!st->hist[idx].is_error && st->hist[idx].expr[0] != '\0') {
            bool target_approx = !st->hist[idx].is_approx;
            st->approx_mode = target_approx;
            startEval(st, st->hist[idx].expr, target_approx, true, idx);
            return;
        }
    } else if (st->editor.len == 0 && st->hist_count > 0) {
        int idx = st->hist_count - 1;
        if (!st->hist[idx].is_error && st->hist[idx].expr[0] != '\0') {
            startEval(st, st->hist[idx].expr, st->approx_mode, true, idx);
            return;
        }
    }
    st->needs_redraw = true;
}

/* ============================================================================
 * Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View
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
        int rx = LCD_PIX_W - 4;
        uint32_t sec = ll_rtc_get_sec();
        char hm[8];
        snprintf(hm, sizeof(hm), "%02lu:%02lu",
                 (unsigned long)((sec / 3600U) % 24U),
                 (unsigned long)((sec / 60U) % 60U));
        int hm_w = disp->measure_text_px(hm, 8);
        rx -= hm_w;
        disp->draw_text_raw(rx, 3, 8, UI_COL_WHITE, -1, hm);

        rx -= 4;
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

        int max_left = rx - 3;

        /* Left title + compact status pills */
        disp->draw_text_raw(4, 2, 12, UI_COL_WHITE, -1, "Calc");
        int px = 31;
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
        if (st->engine.isBusy()) {
            static const char *const kBusyStr[3] = { "BUSY.", "BUSY..", "BUSY..." };
            px = drawTopPill(disp, px, max_left, kBusyStr[st->busy_anim % 3U],
                             UI_COL_WHITE, UI_COL_INK);
        }
    } else {
        /* Plot mode top bar */
        disp->draw_text_raw(4, 2, 12, UI_COL_WHITE, -1, "Plot");

        /* Right angle pill */
        const char *ang = st->deg_mode ? "DEG" : "RAD";
        int ang_w = disp->measure_text_px(ang, 8) + 4;
        int rx = LCD_PIX_W - 3 - ang_w;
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

        int info_x = 32;
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (st->plot_editing_fx) {
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_PILL_BG, -1,
                                        "Edit function f(x)");
            } else if (st->plot_trace_mode) {
                double tx = 0.0, ty = NAN;
                plotGetTracePoint(st, &tx, &ty);
                char sx[20], sy[20];
                formatCompactNum(tx, sx, sizeof(sx));
                formatCompactNum(ty, sy, sizeof(sy));
                snprintf(st->scratch, sizeof(st->scratch), "x=%s y=%s", sx, sy);
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_WHITE, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN", UI_COL_WHITE, UI_COL_INK);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    snprintf(st->scratch, sizeof(st->scratch), "f(x)=%s", st->plot_expr);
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

    if (st->mode == MODE_PLOT) {
        if (st->plot_editing_fx) {
            labels[0] = "Clr";
            labels[1] = "x";
            labels[2] = "^";
            labels[3] = "pi";
            labels[4] = "Plot";
            labels[5] = "Back";
            active_idx = 4;
        } else {
            labels[0] = st->plot_trace_mode ? "Trace" : "Pan";
            labels[1] = "Z+";
            labels[2] = "Z-";
            labels[3] = "Auto";
            labels[4] = "f(x)";
            labels[5] = "Back";
            active_idx = 0;
        }
    } else if (st->popup != POPUP_NONE) {
        labels[0] = "CAS";
        labels[1] = "Func";
        labels[2] = "";
        labels[3] = "";
        labels[4] = "Menu";
        labels[5] = "Close";
        active_idx = 5;
        dim_others = true;
    } else if (st->hist_focus >= 0) {
        labels[0] = "CopyE";
        labels[1] = "CopyR";
        labels[2] = "S<>D";
        labels[3] = "Del";
        labels[4] = "Menu";
        labels[5] = "Edit";
    } else {
        labels[0] = "CAS";
        labels[1] = "Func";
        labels[2] = "S<>D";
        labels[3] = st->deg_mode ? "Deg" : "Rad";
        labels[4] = "Menu";
        labels[5] = "Plot";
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
            disp->draw_text_centered(x0 + 1, UI_SOFTKEY_Y + 2, w - 2, 12, fg, -1, labels[i]);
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

static void drawCalcHistory(UI_Display *disp, CalcState *st) {
    disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);
    disp->draw_box(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1, -1, UI_COL_WHITE);

    if (st->hist_count == 0) {
        disp->draw_round_rect(8, 22, 240, 62, UI_COL_BORDER, UI_COL_SURFACE);
        disp->draw_text_centered(12, 27, 232, 12, UI_COL_INK, -1, "ExistOS CAS");
        disp->draw_text_centered(12, 44, 232, 8, UI_COL_MUTED, -1,
                                 "diff(sin(x),x)   int(x^2,x)");
        disp->draw_text_centered(12, 55, 232, 8, UI_COL_MUTED, -1,
                                 "solve(x^2-2=0,x)   factor(x^4-1)");
        disp->draw_text_centered(12, 69, 232, 8, UI_COL_TEXT, -1,
                                 "[F1] CAS  [F2] Func  [F6] Plot");
    } else {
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

            /* Bottom sub-row: result right-aligned (or horizontally pannable when focused) */
            const char *prefix = e->is_error ? "[!] " : (e->is_approx ? "~ " : "= ");
            uint8_t fg = e->is_error ? UI_COL_MUTED : UI_COL_INK;
            snprintf(st->scratch, sizeof(st->scratch), "%s%s", prefix, e->result);

            int full_len = (int)strlen(st->scratch);
            int full_px = full_len * 6;
            int res_y = card_y + 11;

            if (full_px <= inner_w) {
                int rx = card_x + card_w - 5 - full_px;
                disp->draw_text_raw(rx, res_y, 12, fg, -1, st->scratch);
            } else if (focused) {
                int vis_ch = inner_w / 6;
                int max_hs = full_len - vis_ch;
                if (max_hs < 0) max_hs = 0;
                int hs = st->hist_hscroll;
                if (hs < 0) hs = 0;
                if (hs > max_hs) hs = max_hs;
                st->hist_hscroll = hs;

                disp->setClip(inner_x, res_y, card_x + card_w - 5, res_y + 11);
                disp->draw_text_raw(inner_x, res_y, 12, fg, -1, st->scratch + hs);
                disp->setClip(0, CALC_HIST_Y0, LCD_PIX_W - 1, CALC_HIST_Y1);

                /* Edge scroll indicators */
                if (hs > 0) {
                    disp->draw_char_ascii(card_x + 2, card_y + 13, '<', 8, UI_COL_MUTED, UI_COL_SURFACE);
                }
                if (hs < max_hs) {
                    disp->draw_char_ascii(card_x + card_w - 7, card_y + 13, '>', 8, UI_COL_MUTED, UI_COL_SURFACE);
                }
            } else {
                disp->draw_text_clipped(inner_x, res_y, inner_w, 12, fg, -1, st->scratch);
            }
        }

        if (has_sb) {
            disp->draw_scrollbar(251, 16, 75,
                                 (uint32_t)st->hist_count,
                                 (uint32_t)CALC_HIST_VISIBLE,
                                 (uint32_t)st->hist_scroll);
        }
    }

    /* Floating busy strip or transient toast at bottom of history area */
    if (st->engine.isBusy()) {
        static const char *const kComp[3] = {
            "Computing.   [ON] Cancel",
            "Computing..  [ON] Cancel",
            "Computing... [ON] Cancel"
        };
        disp->draw_round_rect(25, 75, 208, 16, -1, UI_COL_BORDER);
        disp->draw_round_rect(24, 74, 208, 16, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(28, 78, 200, 8, UI_COL_INK, -1, kComp[st->busy_anim % 3U]);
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
        const int mx = 34;
        const int my = 16;
        const int mw = 188;
        const int mh = 93;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);

        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, "Calculator Menu");
        disp->draw_text_raw(mx + mw - 66, my + 4, 8, UI_COL_PILL_BG, -1, "1-6 / OK");

        for (int i = 0; i < MENU_ITEM_COUNT; i++) {
            int ry = my + 16 + i * 12;
            bool sel = (i == st->popup_sel);
            if (sel) {
                disp->draw_round_rect(mx + 4, ry, mw - 8, 12, UI_COL_INK, UI_COL_FOCUS_BG);
            } else if ((i & 1) != 0) {
                disp->draw_rect(mx + 4, ry, mw - 8, 12, -1, UI_COL_ALT_ROW);
            }
            snprintf(st->scratch, sizeof(st->scratch), "%d. %s", i + 1, kMenuItems[i]);
            disp->draw_text_clipped(mx + 9, ry + 2, mw - 18, 8,
                                    sel ? UI_COL_WHITE : UI_COL_TEXT, -1, st->scratch);
        }
    }
}

static void drawPlotCanvas(UI_Display *disp, CalcState *st) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_step = niceGridStep(x_span, 6);
        double y_step = niceGridStep(y_span, 5);

        /* Subtle dotted gridlines */
        double gx0 = ceil(x_min / x_step) * x_step;
        for (int n = 0; n < 24; n++) {
            double gx = gx0 + (double)n * x_step;
            if (gx > x_max + 1e-9 * x_step) break;
            int px = (int)lround(((gx - x_min) / x_span) * (double)(PLOT_W - 1));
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
            int py = PLOT_Y0 + (int)lround(((y_max - gy) / y_span) * (double)(PLOT_H - 1));
            if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                for (int px = PLOT_X0 + 1; px <= PLOT_X1 - 1; px += 3) {
                    disp->draw_point((uint32_t)px, (uint32_t)py, UI_COL_PILL_BG);
                }
            }
        }

        /* Solid axes at x=0 and y=0 with 3px ticks */
        int ax_x = -1;
        if (x_min <= 0.0 && x_max >= 0.0) {
            ax_x = (int)lround(((0.0 - x_min) / x_span) * (double)(PLOT_W - 1));
            if (ax_x >= PLOT_X0 && ax_x <= PLOT_X1) {
                disp->draw_vline(ax_x, PLOT_Y0, PLOT_Y1, UI_COL_BORDER);
                for (int n = 0; n < 24; n++) {
                    double gy = gy0 + (double)n * y_step;
                    if (gy > y_max + 1e-9 * y_step) break;
                    int py = PLOT_Y0 + (int)lround(((y_max - gy) / y_span) * (double)(PLOT_H - 1));
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_MUTED);
                    }
                }
            }
        }

        int ax_y = -1;
        if (y_min <= 0.0 && y_max >= 0.0) {
            ax_y = PLOT_Y0 + (int)lround(((y_max - 0.0) / y_span) * (double)(PLOT_H - 1));
            if (ax_y >= PLOT_Y0 && ax_y <= PLOT_Y1) {
                disp->draw_hline(PLOT_X0, PLOT_X1, ax_y, UI_COL_BORDER);
                for (int n = 0; n < 24; n++) {
                    double gx = gx0 + (double)n * x_step;
                    if (gx > x_max + 1e-9 * x_step) break;
                    int px = (int)lround(((gx - x_min) / x_span) * (double)(PLOT_W - 1));
                    if (px >= PLOT_X0 && px <= PLOT_X1) {
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_MUTED);
                    }
                }
            }
        }

        /* Function curve with asymptote/discontinuity protection */
        if (st->plot_data.valid && st->plot_data.count > 0) {
            int cnt = st->plot_data.count;
            if (cnt > PLOT_W) cnt = PLOT_W;

            bool has_prev = false;
            double prev_y = 0.0;
            int prev_py = 0;

            for (int px = 0; px < cnt; px++) {
                double cur_y = (double)st->plot_data.y[px];
                int cur_py = 0;
                bool cur_ok = plotMapY(cur_y, y_min, y_max, &cur_py);

                if (cur_ok) {
                    bool connect = false;
                    if (has_prev) {
                        bool jump_ok = (fabs(cur_y - prev_y) < 2.2 * y_span);
                        bool opp_sides = ((prev_y > y_max && cur_y < y_min) ||
                                          (prev_y < y_min && cur_y > y_max));
                        connect = (jump_ok && !opp_sides);
                    }

                    if (connect) {
                        drawClippedPlotSegment(disp, px - 1, prev_py, px, cur_py, UI_COL_BLACK);
                        if (abs(cur_py - prev_py) <= 2 &&
                            cur_py >= PLOT_Y0 && cur_py + 1 <= PLOT_Y1) {
                            disp->draw_point((uint32_t)px, (uint32_t)(cur_py + 1), UI_COL_BLACK);
                        }
                    } else if (cur_py >= PLOT_Y0 && cur_py <= PLOT_Y1) {
                        disp->draw_point((uint32_t)px, (uint32_t)cur_py, UI_COL_BLACK);
                    }
                }

                has_prev = cur_ok;
                prev_y = cur_y;
                prev_py = cur_py;
            }
        }

        /* Trace crosshair */
        if (st->plot_trace_mode && st->plot_data.valid && !st->plot_editing_fx) {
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
            snprintf(st->scratch, sizeof(st->scratch), "f(x)=%s", st->plot_expr);
            int fw = disp->measure_text_px(st->scratch, 8);
            if (fw > max_fw) fw = max_fw;
            disp->draw_rect(1, PLOT_Y1 - 10, fw + 3, 10, -1, UI_COL_WHITE);
            disp->draw_text_clipped(3, PLOT_Y1 - 9, fw, 8, UI_COL_MUTED, -1, st->scratch);
        }
    }

    /* Error card if plot compile failed */
    if (!st->plot_data.valid && !st->plot_pending && !st->plot_editing_fx &&
        st->plot_data.err_msg[0] != '\0') {
        disp->draw_round_rect(22, 34, 212, 42, UI_COL_INK, UI_COL_WHITE);
        disp->draw_text_centered(26, 41, 204, 12, UI_COL_INK, -1, st->plot_data.err_msg);
        disp->draw_text_centered(26, 58, 204, 8, UI_COL_MUTED, -1, "Press [F5] to edit f(x)");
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

    /* Inline floating f(x)= editor card */
    if (st->plot_editing_fx) {
        const int mx = 10;
        const int my = 31;
        const int mw = 236;
        const int mh = 56;

        disp->draw_round_rect(mx + 2, my + 2, mw, mh, -1, UI_COL_BORDER);
        disp->draw_round_rect(mx, my, mw, mh, UI_COL_INK, UI_COL_WHITE);
        disp->draw_rect(mx + 1, my + 1, mw - 2, 13, -1, UI_COL_INK);
        disp->draw_text_raw(mx + 6, my + 4, 8, UI_COL_WHITE, -1, "Plot f(x) =");

        drawEditorBox(disp, &st->plot_edit,
                      mx + 6, my + 19, mw - 12, 16,
                      mx + 10, my + 21, 36,
                      true, st->cursor_visible);

        disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
        disp->draw_text_centered(mx + 6, my + 41, mw - 12, 8, UI_COL_MUTED, -1,
                                 "[ENTER] Plot    [ON / F6] Cancel");
    }

    disp->resetClip();
}

static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL) return;

    disp->beginFrame();
    drawTopBar(disp, st);

    if (st->mode == MODE_CALC) {
        drawCalcHistory(disp, st);

        disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
        bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
        drawEditorBox(disp, &st->editor,
                      CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                      CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                      ed_focused, st->cursor_visible && !st->engine.isBusy());

        drawCalcPopup(disp, st);
    } else {
        drawPlotCanvas(disp, st);
    }

    drawSoftkeyBar(disp, st);
    disp->endFrame();
    st->needs_redraw = false;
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
            editorInsert(ed, ins, back, vis_chars);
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
    case KEY_SUBTRACTION:    ins = "-"; break;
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

    if (auto_ans && allow_auto_ans && ed->len == 0 && hasValidHistory(st)) {
        editorInsert(ed, "ans", 0, vis_chars);
    }
    editorInsert(ed, ins, back, vis_chars);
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
    editorInsert(&st->editor, items[idx].text, items[idx].cursor_back, CALC_ED_VIS_CHARS);
    resetCursorBlink(st);
    st->needs_redraw = true;
}

static void applyMenuAction(CalcState *st, int idx) {
    st->popup = POPUP_NONE;
    switch (idx) {
    case 0: /* Insert ans */
        st->hist_focus = -1;
        editorInsert(&st->editor, "ans", 0, CALC_ED_VIS_CHARS);
        resetCursorBlink(st);
        break;
    case 1: /* Plot f(x)... */
        enterPlotMode(st);
        break;
    case 2: /* Clear History */
        st->hist_count = 0;
        st->hist_focus = -1;
        st->hist_scroll = 0;
        st->hist_hscroll = 0;
        st->history_dirty = true;
        setToast(st, "History cleared");
        break;
    case 3: /* Restart CAS */
        if (st->engine.isBusy()) {
            st->engine.abortCurrent();
            setToast(st, "Cancelling busy job...");
        } else if (st->engine.beginReset()) {
            st->reset_pending = true;
            setToast(st, "Resetting CAS...");
        }
        break;
    case 4: /* Open KhiCAS Pro */
        st->exit_code = CALC_EXIT_KHICAS;
        st->running = false;
        break;
    case 5: /* Exit to Apps */
        st->exit_code = CALC_EXIT_HOME;
        st->running = false;
        break;
    default:
        break;
    }
    st->needs_redraw = true;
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
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F1) {
        st->popup = (st->popup == POPUP_CAS) ? POPUP_NONE : POPUP_CAS;
        st->popup_sel = 0;
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F2) {
        st->popup = (st->popup == POPUP_FUNC) ? POPUP_NONE : POPUP_FUNC;
        st->popup_sel = 0;
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F5) {
        st->popup = (st->popup == POPUP_MENU) ? POPUP_NONE : POPUP_MENU;
        st->popup_sel = 0;
        st->needs_redraw = true;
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
            st->needs_redraw = true;
        } else if (key == KEY_DOWN) {
            st->popup_sel = (st->popup_sel + 1) % MENU_ITEM_COUNT;
            st->needs_redraw = true;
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
        st->needs_redraw = true;
    } else if (key == KEY_RIGHT) {
        st->popup_sel = (st->popup_sel + 1) % count;
        st->needs_redraw = true;
    } else if (key == KEY_UP) {
        st->popup_sel = (st->popup_sel + count - 2) % count;
        st->needs_redraw = true;
    } else if (key == KEY_DOWN) {
        st->popup_sel = (st->popup_sel + 2) % count;
        st->needs_redraw = true;
    } else if (key == KEY_ENTER) {
        applyTemplatePopup(st, st->popup_sel);
    }
}

/* ============================================================================
 * Plot Mode Key Handling
 * ============================================================================ */

static void handlePlotKey(CalcState *st, uint32_t key) {
    if (st->plot_editing_fx) {
        if (key == KEY_F6) {
            st->plot_editing_fx = false;
            st->needs_redraw = true;
            return;
        }
        if (key == KEY_F1) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->needs_redraw = true;
            return;
        }
        if (key == KEY_F2) {
            editorInsert(&st->plot_edit, "x", 0, 36);
            resetCursorBlink(st);
            st->needs_redraw = true;
            return;
        }
        if (key == KEY_F3) {
            editorInsert(&st->plot_edit, "^", 0, 36);
            resetCursorBlink(st);
            st->needs_redraw = true;
            return;
        }
        if (key == KEY_F4) {
            editorInsert(&st->plot_edit, "pi", 0, 36);
            resetCursorBlink(st);
            st->needs_redraw = true;
            return;
        }
        if ((key == KEY_ENTER && st->shift == 0) || key == KEY_F5) {
            const char *s = st->plot_edit.buf;
            while (*s == ' ') s++;
            if (*s != '\0') {
                copyStrSafe(st->plot_expr, sizeof(st->plot_expr), s);
                st->plot_editing_fx = false;
                st->plot_y_fitted = true;
                startPlotCompile(st, true);
            } else {
                st->plot_editing_fx = false;
                st->needs_redraw = true;
            }
            return;
        }
        if (handleEditorKey(st, &st->plot_edit, 36, key, false)) {
            resetCursorBlink(st);
            st->needs_redraw = true;
        } else if (st->shift != 0) {
            st->shift = 0;
            st->needs_redraw = true;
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
        st->needs_redraw = true;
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
        if (shifted || st->plot_y_fitted) {
            st->plot_x_min = PLOT_DEFAULT_XMIN;
            st->plot_x_max = PLOT_DEFAULT_XMAX;
            st->trace_px = PLOT_W / 2;
            st->plot_y_fitted = true;
            resamplePlot(st, true);
        } else if (st->plot_data.valid) {
            float ymin = 0.0f, ymax = 0.0f;
            CalcEngine::computeAutoYRange(st->plot_data.y, st->plot_data.count, &ymin, &ymax);
            applyAutoYRange(st, ymin, ymax);
            st->plot_y_fitted = true;
            st->needs_redraw = true;
        } else {
            st->plot_y_fitted = true;
            startPlotCompile(st, true);
        }
        break;

    case KEY_F5:
    case KEY_SYMB:
        editorSetText(&st->plot_edit, st->plot_expr, 36);
        st->plot_editing_fx = true;
        resetCursorBlink(st);
        st->needs_redraw = true;
        break;

    case KEY_F6:
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->needs_redraw = true;
        break;

    case KEY_LEFT:
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->needs_redraw = true;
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
            st->needs_redraw = true;
        } else {
            double dx = 0.15 * (st->plot_x_max - st->plot_x_min);
            st->plot_x_min += dx;
            st->plot_x_max += dx;
            st->plot_y_fitted = false;
            resamplePlot(st, false);
        }
        break;

    case KEY_UP: {
        double dy = 0.15 * (st->plot_y_max - st->plot_y_min);
        st->plot_y_min += dy;
        st->plot_y_max += dy;
        st->plot_y_fitted = false;
        st->needs_redraw = true;
        break;
    }

    case KEY_DOWN: {
        double dy = 0.15 * (st->plot_y_max - st->plot_y_min);
        st->plot_y_min -= dy;
        st->plot_y_max -= dy;
        st->plot_y_fitted = false;
        st->needs_redraw = true;
        break;
    }

    default:
        if (shifted) {
            st->needs_redraw = true;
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
            st->needs_redraw = true;
        }
        return;

    case KEY_DOWN:
        if (st->hist_focus + 1 < st->hist_count) {
            st->hist_focus++;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
        } else {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
        }
        st->needs_redraw = true;
        return;

    case KEY_LEFT: {
        int step = shifted ? 10 : 3;
        if (shifted) st->shift = 0;
        st->hist_hscroll -= step;
        if (st->hist_hscroll < 0) st->hist_hscroll = 0;
        st->needs_redraw = true;
        return;
    }

    case KEY_RIGHT: {
        int step = shifted ? 10 : 3;
        if (shifted) st->shift = 0;
        st->hist_hscroll += step;
        st->needs_redraw = true;
        return;
    }

    case KEY_F1: /* CopyE */
        editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->needs_redraw = true;
        return;

    case KEY_F2: /* CopyR */
        if (!st->hist[st->hist_focus].is_error) {
            editorInsert(&st->editor, st->hist[st->hist_focus].result, 0, CALC_ED_VIS_CHARS);
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->needs_redraw = true;
        return;

    case KEY_F3:
    case KEY_APPS:
    case KEY_NUM:
        handleToggleSD(st);
        return;

    case KEY_F4:
    case KEY_BACKSPACE: {
        int idx = st->hist_focus;
        if (idx >= 0 && idx < st->hist_count) {
            memmove(&st->hist[idx], &st->hist[idx + 1],
                    (size_t)(st->hist_count - idx - 1) * sizeof(CalcHistEntry));
            st->hist_count--;
            st->history_dirty = true;
            st->hist_hscroll = 0;
            if (st->hist_count == 0) {
                st->hist_focus = -1;
            } else if (st->hist_focus >= st->hist_count) {
                st->hist_focus = st->hist_count - 1;
            }
            histEnsureVisible(st);
            st->needs_redraw = true;
        }
        return;
    }

    case KEY_F5:
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->needs_redraw = true;
        return;

    case KEY_F6: /* Edit */
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->needs_redraw = true;
        return;

    case KEY_ENTER:
        if (shifted) {
            st->shift = 0;
            if (!st->hist[st->hist_focus].is_error) {
                editorInsert(&st->editor, st->hist[st->hist_focus].result, 0, CALC_ED_VIS_CHARS);
            }
        } else {
            editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        }
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->needs_redraw = true;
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
        st->needs_redraw = true;
    } else if (shifted) {
        st->shift = 0;
        st->needs_redraw = true;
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
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F2) {
        st->shift = 0;
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F3) {
        st->shift = 0;
        handleToggleSD(st);
        return;
    }
    if (key == KEY_F4) {
        st->shift = 0;
        st->deg_mode = !st->deg_mode;
        st->needs_redraw = true;
        return;
    }
    if (key == KEY_F5) {
        st->shift = 0;
        st->popup = POPUP_MENU;
        st->popup_sel = 0;
        st->needs_redraw = true;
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
        if (key == KEY_MATH || key == KEY_SYMB) {
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->needs_redraw = true;
            return;
        }
        if (key == KEY_VARS) {
            st->popup = POPUP_FUNC;
            st->popup_sel = 0;
            st->needs_redraw = true;
            return;
        }
    }

    if (key == KEY_UP) {
        if (st->hist_count > 0) {
            st->hist_focus = st->hist_count - 1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->needs_redraw = true;
        }
        return;
    }
    if (key == KEY_DOWN) {
        st->editor.cursor = st->editor.len;
        editorUpdateScroll(&st->editor, CALC_ED_VIS_CHARS);
        resetCursorBlink(st);
        st->needs_redraw = true;
        return;
    }

    if (key == KEY_ENTER && st->shift == 0) {
        if (st->editor.len > 0) {
            startEval(st, st->editor.buf, st->approx_mode, false, -1);
        }
        return;
    }

    if (handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        st->needs_redraw = true;
    } else if (st->shift != 0) {
        st->shift = 0;
        st->needs_redraw = true;
    }
}

/* ============================================================================
 * Global Key Dispatch
 * ============================================================================ */

static void dispatchKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st == NULL) return;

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
        st->needs_redraw = true;
        return;
    }
    if (!is_repeat && key == KEY_ALPHA) {
        if (st->alpha == 0) st->alpha = 2;      /* a..z */
        else if (st->alpha == 2) st->alpha = 1; /* A..Z */
        else st->alpha = 0;                     /* off  */
        refreshIndicators(st, false);
        st->needs_redraw = true;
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
            st->plot_recompile_queued = false;
            st->engine.abortCurrent();
            setToast(st, "Cancelling...");
        } else if (st->popup != POPUP_NONE) {
            st->popup = POPUP_NONE;
            st->needs_redraw = true;
        } else if (st->mode == MODE_PLOT && st->plot_editing_fx) {
            st->plot_editing_fx = false;
            st->needs_redraw = true;
        } else if (st->mode == MODE_CALC && st->hist_focus >= 0) {
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->needs_redraw = true;
        } else if (st->mode == MODE_CALC && st->editor.len > 0) {
            editorClear(&st->editor);
            resetCursorBlink(st);
            st->needs_redraw = true;
        }
        return;
    }

    /* Global VIEWS -> Close popup / Exit Plot to Calc / Exit Calc to Home */
    if (!is_repeat && key == KEY_VIEWS) {
        if (st->popup != POPUP_NONE) {
            st->popup = POPUP_NONE;
            st->needs_redraw = true;
        } else if (st->mode == MODE_PLOT) {
            if (st->plot_editing_fx) {
                st->plot_editing_fx = false;
            } else {
                st->mode = MODE_CALC;
                resetCursorBlink(st);
            }
            st->needs_redraw = true;
        } else {
            st->exit_code = CALC_EXIT_HOME;
            st->running = false;
        }
        return;
    }

    if (st->mode == MODE_PLOT) {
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

            if (st->eval_toggle_sd &&
                st->eval_toggle_idx >= 0 && st->eval_toggle_idx < st->hist_count) {
                CalcHistEntry *e = &st->hist[st->eval_toggle_idx];
                copyStrSafe(e->result, sizeof(e->result), out_str);
                e->is_error = is_err;
                e->is_approx = st->tmp_eval.is_approx;
                st->hist_hscroll = 0;
                st->history_dirty = true;
            } else {
                histAppend(st, st->pending_expr, out_str, is_err, st->tmp_eval.is_approx);
                st->history_dirty = true;
                if (!is_err) {
                    editorClear(&st->editor);
                }
            }
        }
        st->eval_toggle_sd = false;
        st->eval_toggle_idx = -1;
        resetCursorBlink(st);
        refreshIndicators(st, false);
        st->needs_redraw = true;
    }

    if (st->engine.takePlotResult(&st->plot_data)) {
        st->plot_pending = false;
        if (st->plot_data.valid && !st->plot_data.aborted) {
            if (st->plot_autofit_pending) {
                applyAutoYRange(st, st->plot_data.y_min_auto, st->plot_data.y_max_auto);
                st->plot_autofit_pending = false;
            }
        } else if (st->plot_data.aborted && !st->plot_recompile_queued) {
            setToast(st, "Plot cancelled");
        }
        refreshIndicators(st, false);
        st->needs_redraw = true;
    }

    if (st->engine.takeResetDone()) {
        st->reset_pending = false;
        setToast(st, "CAS restarted");
        refreshIndicators(st, false);
        st->needs_redraw = true;
    }

    if (st->plot_recompile_queued && !st->engine.isBusy()) {
        bool af = st->plot_autofit_queued;
        st->plot_recompile_queued = false;
        st->plot_autofit_queued = false;
        startPlotCompile(st, af);
    }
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
    st->last_blink_ms = ll_get_time_ms();
    st->last_busy_ms = st->last_blink_ms;

    refreshIndicators(st, true);
    renderScreen(disp, st);

    uint32_t held_key = 0xFFFFU;
    uint32_t next_repeat_ms = 0U;

    while (st->running) {
        SystemUICheckSuspendPoint();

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
            st->needs_redraw = true;
        }

        /* Busy indicator animation (4 Hz) */
        if (st->engine.isBusy()) {
            if ((uint32_t)(now_ms - st->last_busy_ms) >= BUSY_ANIM_MS) {
                st->last_busy_ms = now_ms;
                st->busy_anim = (uint8_t)((st->busy_anim + 1U) % 3U);
                st->needs_redraw = true;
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
            if (!st->needs_redraw) {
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

        /* Live 1 Hz clock & battery refresh in Calc mode */
        uint32_t cur_sec = ll_rtc_get_sec();
        if (cur_sec != st->last_sec) {
            st->last_sec = cur_sec;
            if (st->mode == MODE_CALC && !st->needs_redraw) {
                disp->beginFrame();
                drawTopBar(disp, st);
                disp->endFrame();
            }
        }

        if (st->needs_redraw) {
            renderScreen(disp, st);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    /* Clean teardown: stop worker, persist history, reset LCD indicators, free heap */
    st->engine.stop();
    saveHistory(st);
    ll_disp_set_indicator(0, -1);
    drainKeyFifo();

    int ret = st->exit_code;
    st->~CalcState();
    free(st);
    return ret;
}
