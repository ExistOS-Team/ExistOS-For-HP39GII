#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CALC_EXPR_MAX          192U
#define CALC_OUT_MAX           256U
#define CALC_CONVERSION_MAX    64U
#define CALC_PLOT_MAX_SAMPLES  256
#define CALC_PLOT_MAX_EDGES    12
#define CALC_PLOT_IMPL_W       256
#define CALC_PLOT_IMPL_H       98
#define CALC_PLOT_IMPL_BYTES   ((CALC_PLOT_IMPL_W / 8) * CALC_PLOT_IMPL_H) /* 3136 B (1 bit/px) */
#define CALC_VAR_MAX           24
#define CALC_PLOT_SLOTS        2

struct CalcPlotEdge {
    double x0;
    double y0;
    double x1;
    double y1;
};

enum CalcStatus {
    CALC_OK = 0,
    CALC_ERR_SYNTAX,
    CALC_ERR_ABORTED,
    CALC_ERR_MEMORY,
    CALC_ERR_EVAL,
    CALC_ERR_RESULT_TOO_LARGE
};

struct CalcEvalResult {
    CalcStatus status;
    char output[CALC_OUT_MAX];
    char alternate[CALC_CONVERSION_MAX];
    uint32_t elapsed_ms;
    bool is_approx;
};

struct CalcPlotSamples {
    float y[CALC_PLOT_MAX_SAMPLES];
    CalcPlotEdge edges[CALC_PLOT_MAX_EDGES];
    float sorted[CALC_PLOT_MAX_SAMPLES]; // Auto-Y scratch, fits inside the bitmap footprint
};

struct CalcPlotData {
    int slot;
    bool valid;
    bool used_fast_rpn;
    bool is_implicit;
    bool aborted;
    char err_msg[64];
    double x_min;
    double x_max;
    double y_min;
    double y_max;
    int count;
    int edge_count;
    float y_min_auto;
    float y_max_auto;
    // Only one representation is live. is_implicit selects the bitmap.
    union {
        CalcPlotSamples samples;
        uint8_t implicit_bits[CALC_PLOT_IMPL_BYTES];
    };
};

static inline bool calcPlotImplTestBit(const uint8_t *bits, int px, int py) {
    return (unsigned)px < CALC_PLOT_IMPL_W && (unsigned)py < CALC_PLOT_IMPL_H &&
           (bits[py * (CALC_PLOT_IMPL_W / 8) + (px >> 3)] & (1U << (px & 7))) != 0U;
}

static inline void calcPlotImplSetBit(uint8_t *bits, int px, int py) {
    if ((unsigned)px < CALC_PLOT_IMPL_W && (unsigned)py < CALC_PLOT_IMPL_H) {
        bits[py * (CALC_PLOT_IMPL_W / 8) + (px >> 3)] |= (uint8_t)(1U << (px & 7));
    }
}

struct CalcRootResult {
    bool intersection;
    bool found;
    bool aborted;
    double x;
    double y;
};

struct CalcVarItem {
    char name[24];
    char preview[48];
    bool truncated_name;
};

struct CalcVarList {
    int count;
    CalcVarItem items[CALC_VAR_MAX];
};

/* Normalizes Giac UTF-8 math output (π, θ, ∞, ∠, 𝐢, ±, −, √, ≤, ≥, ≠, ×, ·, →, ², ³)
 * into clean canonical ASCII safe for GBK UI rendering, CopyR, CalcPretty, and disk. */
void calcNormalizeMathUtf8(const char *src, char *dst, size_t cap);

namespace giac { class gen; }

/*
 * Async CAS & 2D plotting engine backed by Giac on the 28 KiB static
 * CAS stack (acquired via SystemAcquireCasStack / released via SystemReleaseCasStack).
 *
 * UI_Task calls beginEval / beginPlotCompile / beginReset without blocking,
 * polls isBusy() / takeEvalResult() / takePlotResult(), and can call abortCurrent()
 * at any time (e.g. on KEY_ON) to interrupt runaway symbolic evaluations.
 *
 * Explicit RPN plots re-sample synchronously. Implicit rasterization, including
 * pan/zoom, runs on the larger worker stack and polls for cancellation.
 * Unsupported operations fall back to Giac inside the worker task.
 */
class CalcEngine {
public:
    CalcEngine();
    ~CalcEngine();

    bool start();
    void stop();
    bool isRunning() const { return m_running; }
    bool isReady() const { return m_ready; }
    bool isBusy() const { return m_busy; }
    bool hasAnswer() const { return m_has_answer; }

    /* Async symbolic / numeric evaluation */
    bool beginEval(const char *expr, bool approx_mode, bool deg_mode);
    bool takeEvalResult(CalcEvalResult *out);

    /* Async 2D plot compile & initial sampling (slot 0 = f1, slot 1 = f2) */
    bool beginPlotCompile(const char *expr, bool deg_mode,
                          double x_min, double x_max,
                          double y_min, double y_max,
                          int samples, int slot = 0, bool reuse_implicit = false);
    // Borrowed by the UI until it submits the next plot request.
    const CalcPlotData *takePlotResult();
    bool beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max, double near_x);
    bool takePlotRoot(CalcRootResult *out);

    /* Fast synchronous re-sample / trace using compiled RPN (returns false if
     * the current plot expression required Giac fallback). */
    bool hasFastPlot(int slot = 0) const {
        return (slot >= 0 && slot < CALC_PLOT_SLOTS) ? m_rpn_valid[slot] : false;
    }
    bool isImplicitPlot(int slot = 0) const {
        return (slot >= 0 && slot < CALC_PLOT_SLOTS) ? m_rpn_is_implicit[slot] : false;
    }
    void clearPlotSlot(int slot) {
        if (slot >= 0 && slot < CALC_PLOT_SLOTS) {
            m_rpn_valid[slot] = false;
            m_rpn_is_implicit[slot] = false;
            m_rpn_len[slot] = 0;
        }
    }
    bool evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                      CalcPlotData *out, int slot = 0) const;
    bool evalPlotPointFast(double x, bool deg_mode, double *y_out, int slot = 0) const;
    bool evalImplicitPointFast(double x, double y, bool deg_mode,
                               double *f_out, int slot = 0) const;

    /* Async VARS inspection & purge */
    bool beginListVars();
    bool takeVarsList(CalcVarList *out);
    bool beginPurgeVar(const char *name);
    bool takePurgeDone();

    /* Async CAS context reset (clears all variables and reclaims Giac heap) */
    bool beginReset();
    bool takeResetDone();

    /* Thread-safe immediate cancellation of running Giac evaluation */
    void abortCurrent();

private:
    static void computeAutoYRange(CalcPlotData &data);
    bool evalImplicitPlotFast(double x_min, double x_max, double y_min, double y_max,
                              bool deg_mode, CalcPlotData *out, int slot = 0) const;
    enum WorkerCmd {
        CMD_NONE = 0,
        CMD_EVAL,
        CMD_PLOT,
        CMD_RESAMPLE_IMPLICIT,
        CMD_PLOT_ROOT,
        CMD_RESET,
        CMD_LIST_VARS,
        CMD_PURGE_VAR
    };

    static const int RPN_MAX_OPS = 128;

    static void workerEntry(void *arg);
    void workerLoop();
    void runEvalJob();
    void runPlotJob(giac::gen &expression);
    void runPlotRootJob(const giac::gen *expressions);
    void runListVarsJob();
    void runPurgeVarJob();
    void loadVarsFromDisk();
    void saveVarsToDisk();
    bool compileRpn(int slot, const char *expr, bool allow_y = false);
    bool evalRpnAt(int slot, double x, bool deg_mode, double *y_out) const;

    void *m_task_handle;
    void *m_req_sem;
    void *m_done_sem;
    void *m_ctx; /* giac::context* */

    volatile bool m_running;
    volatile bool m_stop_requested;
    volatile bool m_ready;
    volatile bool m_has_answer;
    volatile bool m_busy;
    volatile bool m_aborted;
    volatile bool m_eval_ready;
    volatile bool m_plot_ready;
    volatile bool m_root_ready;
    volatile bool m_reset_ready;
    volatile bool m_vars_ready;
    volatile bool m_purge_ready;
    volatile int m_cmd;
    bool m_vars_dirty;

    /* Request parameters (written by UI while !m_busy, read by worker) */
    char m_req_expr[CALC_EXPR_MAX];
    bool m_req_approx;
    bool m_req_deg;
    int m_req_slot;
    double m_req_xmin;
    double m_req_xmax;
    double m_req_ymin;
    double m_req_ymax;
    int m_req_samples;
    double m_root_near;

    /* Results (written by worker before setting *_ready, read by UI) */
    CalcEvalResult m_eval_res;
    CalcPlotData m_plot_res;
    CalcRootResult m_root_res;
    CalcVarList m_vars_res;

    /* Fast RPN programs for instant 2D pan/zoom/trace (2 slots: f1, f2) */
    volatile bool m_rpn_valid[CALC_PLOT_SLOTS];
    volatile bool m_rpn_is_implicit[CALC_PLOT_SLOTS];
    int m_rpn_len[CALC_PLOT_SLOTS];
    uint8_t m_rpn_op[CALC_PLOT_SLOTS][RPN_MAX_OPS];
    double m_rpn_val[CALC_PLOT_SLOTS][RPN_MAX_OPS];
};
