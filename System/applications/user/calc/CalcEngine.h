#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CALC_EXPR_MAX          192U
#define CALC_OUT_MAX           256U
#define CALC_PLOT_MAX_SAMPLES  256

enum CalcStatus {
    CALC_OK = 0,
    CALC_ERR_SYNTAX,
    CALC_ERR_ABORTED,
    CALC_ERR_MEMORY,
    CALC_ERR_EVAL
};

struct CalcEvalResult {
    CalcStatus status;
    char output[CALC_OUT_MAX];
    uint32_t elapsed_ms;
    bool is_approx;
};

struct CalcPlotData {
    bool valid;
    bool used_fast_rpn;
    bool aborted;
    char simplified_expr[CALC_EXPR_MAX];
    char err_msg[64];
    double x_min;
    double x_max;
    int count;
    float y[CALC_PLOT_MAX_SAMPLES];
    float y_min_auto;
    float y_max_auto;
};

/*
 * Async CAS & 2D plotting engine backed by Giac on the shared 40 KB static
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
    bool isBusy() const { return m_busy; }

    /* Async symbolic / numeric evaluation */
    bool beginEval(const char *expr, bool approx_mode, bool deg_mode);
    bool takeEvalResult(CalcEvalResult *out);

    /* Async 2D plot compile & initial sampling */
    bool beginPlotCompile(const char *expr, bool deg_mode,
                          double x_min, double x_max, int samples);
    bool takePlotResult(CalcPlotData *out);

    /* Fast synchronous re-sample / trace using compiled RPN (returns false if
     * the current plot expression required Giac fallback). */
    bool hasFastPlot() const { return m_rpn_valid; }
    bool evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                      CalcPlotData *out) const;
    bool evalPlotPointFast(double x, bool deg_mode, double *y_out) const;

    /* Async CAS context reset (clears all variables and reclaims Giac heap) */
    bool beginReset();
    bool takeResetDone();

    /* Thread-safe immediate cancellation of running Giac evaluation */
    void abortCurrent();

    /* Helper: compute robust auto Y-range from sample array */
    static void computeAutoYRange(const float *y, int count,
                                  float *out_ymin, float *out_ymax);

    struct RpnInstr {
        uint8_t op;
        double val;
    };

private:
    enum WorkerCmd {
        CMD_NONE = 0,
        CMD_EVAL,
        CMD_PLOT,
        CMD_RESET,
        CMD_QUIT
    };

    static const int RPN_MAX_OPS = 128;

    static void workerEntry(void *arg);
    void workerLoop();
    void runEvalJob();
    void runPlotJob();
    bool compileRpn(const char *expr);
    bool evalRpnAt(double x, bool deg_mode, double *y_out) const;

    void *m_task_handle;
    void *m_req_sem;
    void *m_done_sem;
    void *m_ctx; /* giac::context* */

    volatile bool m_running;
    volatile bool m_busy;
    volatile bool m_aborted;
    volatile bool m_eval_ready;
    volatile bool m_plot_ready;
    volatile bool m_reset_ready;
    volatile int m_cmd;

    /* Request parameters (written by UI while !m_busy, read by worker) */
    char m_req_expr[CALC_EXPR_MAX];
    bool m_req_approx;
    bool m_req_deg;
    double m_req_xmin;
    double m_req_xmax;
    int m_req_samples;

    /* Results (written by worker before setting *_ready, read by UI) */
    CalcEvalResult m_eval_res;
    CalcPlotData m_plot_res;

    /* Fast RPN program for instant 2D pan/zoom/trace */
    bool m_rpn_valid;
    int m_rpn_len;
    RpnInstr m_rpn[RPN_MAX_OPS];
};
