#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CALC_EXPR_MAX          192U
#define CALC_OUT_MAX           256U
#define CALC_CONVERSION_MAX    64U
#define CALC_PLOT_MAX_SAMPLES  256
#define CALC_PLOT_MAX_EDGES    12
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

struct CalcPlotData {
    int slot;
    bool valid;
    bool used_fast_rpn;
    bool aborted;
    char simplified_expr[CALC_EXPR_MAX];
    char err_msg[64];
    double x_min;
    double x_max;
    int count;
    float y[CALC_PLOT_MAX_SAMPLES];
    int edge_count;
    CalcPlotEdge edges[CALC_PLOT_MAX_EDGES];
    float y_min_auto;
    float y_max_auto;
};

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
 * For 2D plotting, Giac symbolically simplifies f(x) once and compiles it into a
 * compact pure-C double RPN program so pan, zoom, and trace re-sample 256 columns
 * in < 2 ms without waking the CAS worker. Exotic CAS functions automatically
 * fall back to Giac evaluation inside the worker task.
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
                          double x_min, double x_max, int samples, int slot = 0);
    bool takePlotResult(CalcPlotData *out);
    bool beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max, double near_x);
    bool takePlotRoot(CalcRootResult *out);

    /* Fast synchronous re-sample / trace using compiled RPN (returns false if
     * the current plot expression required Giac fallback). */
    bool hasFastPlot(int slot = 0) const {
        return (slot >= 0 && slot < CALC_PLOT_SLOTS) ? m_rpn_valid[slot] : false;
    }
    void clearPlotSlot(int slot) {
        if (slot >= 0 && slot < CALC_PLOT_SLOTS) {
            m_rpn_valid[slot] = false;
            m_rpn_len[slot] = 0;
        }
    }
    bool evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                      CalcPlotData *out, int slot = 0) const;
    bool evalPlotPointFast(double x, bool deg_mode, double *y_out, int slot = 0) const;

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

    /* Helper: compute robust auto Y-range from sample array */
    static void computeAutoYRange(const float *y, int count,
                                  float *out_ymin, float *out_ymax);

private:
    enum WorkerCmd {
        CMD_NONE = 0,
        CMD_EVAL,
        CMD_PLOT,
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
    bool compileRpn(int slot, const char *expr);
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
    int m_req_samples;
    double m_root_near;

    /* Results (written by worker before setting *_ready, read by UI) */
    CalcEvalResult m_eval_res;
    CalcPlotData m_plot_res;
    CalcRootResult m_root_res;
    CalcVarList m_vars_res;

    /* Fast RPN programs for instant 2D pan/zoom/trace (2 slots: f1, f2) */
    volatile bool m_rpn_valid[CALC_PLOT_SLOTS];
    int m_rpn_len[CALC_PLOT_SLOTS];
    uint8_t m_rpn_op[CALC_PLOT_SLOTS][RPN_MAX_OPS];
    double m_rpn_val[CALC_PLOT_SLOTS][RPN_MAX_OPS];
};
