#pragma once

#include "CalcGrid.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#define CALC_EXPR_MAX          192U
#define CALC_OUT_MAX           256U
#define CALC_CONVERSION_MAX    64U
#define CALC_PLOT_MAX_SAMPLES  256
#define CALC_PLOT_MAX_EDGES    12
#define CALC_PLOT_IMPL_W       256
#define CALC_PLOT_IMPL_H       98
#define CALC_PLOT_IMPL_BYTES   ((CALC_PLOT_IMPL_W / 8) * CALC_PLOT_IMPL_H) /* 3136 B (1 bit/px) */
#define CALC_VAR_MAX           24
#define CALC_PLOT_SLOTS        4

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
    CALC_ERR_RESULT_TOO_LARGE,
    CALC_ERR_SOLVE_TARGET
};

// The current Eval mailbox alone holds extended views. Scalar history
// still stores at most CALC_CONVERSION_MAX bytes per representation.
constexpr unsigned CALC_PREVIEW_FLAT=0xa0; // + count 1..24; distinct from 8x8
enum class MatrixPreview : uint8_t {
    None, Ready, NoExact, Shape, Unsupported, TooLong, Range, NoChange, Empty, Paged
};

struct CalcEvalResult {
    CalcStatus status;
    char output[CALC_OUT_MAX];
    char alternate[CALC_OUT_MAX]; // Paged carries only a private row envelope
    uint32_t elapsed_ms;
    bool is_approx;
    MatrixPreview matrix;
    uint8_t matrix_digits; // significant-digit cap of a rounded matrix view
    uint8_t matrix_shape; // rows:cols nibbles (Ready or Paged), count tag, or 0
};
static_assert(sizeof(CalcEvalResult)==524, "one extended live preview");

#include <stdlib.h>

struct CalcPlotSamples {
    float y[CALC_PLOT_MAX_SAMPLES];
    // Local ordinates are used only on an entirely finite grid. The
    // rollback log must have been retired before refining any boundaries.
    struct Local {
        double origin;
        uint8_t bins[CALC_PLOT_MAX_SAMPLES];
    };
    static_assert(sizeof(Local) <= sizeof(CalcPlotEdge)*CALC_PLOT_MAX_EDGES,
                  "No extra cache per curve");
    union {
        CalcPlotEdge edges[CALC_PLOT_MAX_EDGES];
        Local local;
    };
    CalcPlotSamples() : y{}, edges{} {}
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
    // Offset 120 on 32-bit ARM: allocated on demand (3136 B) only when is_implicit.
    uint8_t *implicit_bits;
    bool local_y = false; // ARM padding; only valid for explicit RPN, edge_count==0
    CalcPlotSamples samples;

    double sampleY(int i) const {
        return local_y ? samples.local.origin + double(samples.y[i]) : double(samples.y[i]);
    }

    void clearLocalY() {
        if (!local_y) return;
        // Begin the lifetime of the boundary array before any edge references.
        samples.edges[0].x0 = 0;
        memset(samples.edges, 0, sizeof(samples.edges));
        local_y = false;
    }

    CalcPlotData() : implicit_bits(NULL), samples{} {
        resetMetadata();
    }

    ~CalcPlotData() {
        releaseImplicitBits();
    }

    CalcPlotData(const CalcPlotData &) = delete;
    CalcPlotData &operator=(const CalcPlotData &) = delete;

    void resetMetadata() {
        clearLocalY();
        slot = 0;
        valid = false;
        used_fast_rpn = false;
        is_implicit = false;
        aborted = false;
        err_msg[0] = '\0';
        x_min = 0.0;
        x_max = 0.0;
        y_min = 0.0;
        y_max = 0.0;
        count = 0;
        edge_count = 0;
        y_min_auto = 0.0f;
        y_max_auto = 0.0f;
    }

    bool ensureImplicitBits() {
        if (implicit_bits != NULL) return true;
        implicit_bits = (uint8_t *)malloc(CALC_PLOT_IMPL_BYTES);
        return implicit_bits != NULL;
    }

    void releaseImplicitBits() {
        if (implicit_bits != NULL) {
            free(implicit_bits);
            implicit_bits = NULL;
        }
    }

    // Accept a completed worker result before submitting the next plot.
    // An implicit bitmap has one owner, even when the heap is nearly full.
    void adoptResult(CalcPlotData &src) {
        if (this == &src) return;
        clearLocalY();
        slot = src.slot;
        valid = src.valid;
        used_fast_rpn = src.used_fast_rpn;
        is_implicit = src.is_implicit;
        aborted = src.aborted;
        memcpy(err_msg, src.err_msg, sizeof(err_msg));
        x_min = src.x_min;
        x_max = src.x_max;
        y_min = src.y_min;
        y_max = src.y_max;
        count = src.count;
        edge_count = src.edge_count;
        y_min_auto = src.y_min_auto;
        y_max_auto = src.y_max_auto;
        releaseImplicitBits();
        if (is_implicit) {
            implicit_bits = src.implicit_bits;
            src.implicit_bits = NULL;
            src.valid = false;
        } else {
            samples = src.samples;
            local_y = src.local_y;
        }
    }
};

#ifdef __arm__
static_assert(offsetof(CalcPlotData, samples)==128 && sizeof(CalcPlotData)==1536,
              "Keep all four curve caches and the worker result at the original size");
#endif

static inline bool calcPlotImplTestBit(const uint8_t *bits, int px, int py) {
    return bits != NULL && (unsigned)px < CALC_PLOT_IMPL_W && (unsigned)py < CALC_PLOT_IMPL_H &&
           (bits[py * (CALC_PLOT_IMPL_W / 8) + (px >> 3)] & (1U << (px & 7))) != 0U;
}

static inline void calcPlotImplSetBit(uint8_t *bits, int px, int py) {
    if (bits != NULL && (unsigned)px < CALC_PLOT_IMPL_W && (unsigned)py < CALC_PLOT_IMPL_H) {
        bits[py * (CALC_PLOT_IMPL_W / 8) + (px >> 3)] |= (uint8_t)(1U << (px & 7));
    }
}

// Independent overflow sampling lease. Ticket is opaque to the worker;
// the caller resolves stable IDs and view/context revisions before install.
// Caller keeps the result storage alive through takePlotOverflow() or stop().
enum class CalcOverflowKind : uint8_t { Explicit, Implicit, ExplicitAnalysis, ImplicitAnalysis };
enum class CalcOverflowStatus : uint8_t { Ready, Unsupported, Invalid, Empty, Cancelled, Memory };
struct CalcOverflowTicket {
    uint32_t id,revision,view,context;
    bool degrees;
};
struct CalcOverflowRequest {
    CalcOverflowTicket ticket;
    CalcOverflowKind kind;
    double xmin,xmax,ymin,ymax;
    uint16_t samples;
    const char *expr;
};
struct CalcOverflowResult {
    CalcOverflowTicket ticket;
    CalcOverflowStatus status;
    CalcOverflowKind kind;
    uint16_t count;
    bool partial;
    union { float y[CALC_PLOT_MAX_SAMPLES]; uint8_t bits[CALC_PLOT_IMPL_BYTES]; };
    // Explicit intervals: finite endpoints and independently evaluated
    // midpoint consistent with a screen-space line within half a pixel.
    // Not a continuity proof. A clear bit means draw actual points only.
    uint64_t segmentValid;
};
#ifdef __arm__
static_assert(sizeof(CalcOverflowTicket)==20&&sizeof(CalcOverflowRequest)==64&&
              offsetof(CalcOverflowResult,bits)==28&&offsetof(CalcOverflowResult,segmentValid)==3168&&
              sizeof(CalcOverflowResult)==3176,"overflow lease ABI");
#endif
enum CalcPlotAction : uint8_t {
    PLOT_ROOT, PLOT_MINIMUM, PLOT_MAXIMUM, PLOT_INTERSECTION, PLOT_SLOPE, PLOT_INTEGRAL
};
enum CalcIntegralStatus : uint8_t {
    INTEGRAL_OK, INTEGRAL_DOMAIN, INTEGRAL_UNSTABLE, INTEGRAL_UNSUPPORTED
};

struct CalcRootResult {
    CalcPlotAction action;
    bool found;
    bool aborted;
    CalcIntegralStatus integral_status;
    double x;
    double y;
    union { double slope; double integral; };
};
static_assert(sizeof(CalcRootResult) == 32, "Keep the plot reply mailbox unchanged");

enum CalcVarKind : uint8_t { VAR_ALL, VAR_NUMBER, VAR_FUNCTION, VAR_EXPRESSION, VAR_LIST, VAR_MATRIX, VAR_KIND_COUNT };

struct CalcVarItem {
    char name[24];
    char preview[48];
    uint8_t truncated_name : 1;
    uint8_t session_only : 1;
    uint8_t more : 1; // used on the first item only
    uint8_t kind : 3; // Giac value type, not inferred from its printed preview
};
static_assert(sizeof(CalcVarItem) == 73, "bounded VARS mailbox");

struct CalcVarList {
    int count;
    CalcVarItem items[CALC_VAR_MAX];
};

/* Normalizes Giac UTF-8 math output (π, θ, ∞, ∠, 𝐢, ±, −, √, ≤, ≥, ≠, ×, ·, →, ², ³)
 * into clean canonical ASCII safe for ASCII UI rendering, CopyR, CalcPretty, and disk. */
void calcNormalizeMathUtf8(const char *src, char *dst, size_t cap, bool *truncated_out = NULL);
bool calcEvalSimpleNumeric(const char *expr, bool deg_mode, double *out_val);
// Pure evaluator shared with the independent surface app. No Giac session.
bool calcEvalRpnXY(const uint8_t *ops, const uint8_t *args, const double *constants, int len,
                   double x, double y, double *out);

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
    // End the worker task, not its live math session. Return the shared
    // static stack/TCB to Python before the launcher is allowed to dispatch.
    void park();
    bool parked() const { return m_parked; }
    // There is no live worker: either never requested, or joined/parked.
    bool isDormant() const { return m_task_handle == nullptr; }
    bool needsStore() const {return m_vars_dirty;}

    bool isRunning() const { return m_running; }
    bool isReady() const { return m_ready; }
    bool isBusy() const { return m_busy; }
    bool hasAnswer() const { return m_has_answer; }
    bool ramHint() const { return m_ram_hint; }
    bool varsReadFailed() const { return m_snapshot == Snapshot::ReadFailed; }
    // After stop() has joined the worker only.
    bool varsUnsavedAfterStop() const { return m_vars_dirty; }
    bool varsOmittedAfterStop() const { return m_snapshot == Snapshot::Partial; }

    /* Async symbolic / numeric evaluation */
    // Capture the UI preference before submit. A Modes key while the
    // worker is busy can only change the display of a future result.
    void setNumberDisplay(uint8_t digits, bool scientific) {
        if (m_busy) return;
        m_display_digits = digits;
        m_scientific = scientific;
    }
    bool beginEval(const char *expr, bool approx_mode, bool deg_mode);
    bool beginEquationEval(const char *expr, bool approx_mode, bool deg_mode,
                           const char *solve_first, const char *solve_second);
    bool takeEvalResult(CalcEvalResult *out);
    // Published answer stays valid until the next successful beginEval.
    // No plot, catalog, or storage job reuses the evaluation mailbox.
    const char *matrixView() const { return m_eval_res.alternate; }
    bool cancelledStoreHint() const { return m_cancelled_store; }

    /* Async 2D plot compile & initial sampling (slot 0 = f1, slot 1 = f2) */
    bool beginPlotCompile(const char *expr, bool deg_mode,
                          double x_min, double x_max,
                          double y_min, double y_max,
                          int samples, int slot = 0, bool reuse_implicit = false);
    // Borrowed by the UI until it submits the next plot request.
    CalcPlotData *takePlotResult();
    // Read-only mailbox flags, the same volatile publication state that the
    // individual take methods use. A callback need not touch graph code to
    // discover "no reply"; a result arriving just after this check is
    // consumed next tick, exactly as after an empty take.
    bool hasPlotReply() const { return m_plot_ready || m_root_ready || m_overflow_ready; }
    bool hasUiReply() const {
        return m_eval_ready || m_vars_ready || m_grid_ready || m_purge_ready ||
               m_reset_ready || hasPlotReply();
    }

    // Syntax-only preflight. The borrowed plot mailbox's valid flag here is
    // parser acceptance, never a claim of finite samples or an adopted plot.
    bool beginPlotValidate(const char *expr,int slot,bool deg_mode);
    bool fastPlotSyntax(const char *expr) const;
    // Read-only check on the UI thread while idle (returns false if busy/unready).
    bool hasUserVar(const char *name) const;
    // One borrowed output lease. No native plot slot/mailbox is reused.
    bool beginPlotOverflow(const CalcOverflowRequest &request,CalcOverflowResult &result);
    bool takePlotOverflow();
    bool beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max, double near_x);
    bool beginPlotRootForSlots(bool intersection, int slot1, int slot2, bool deg_mode,
                               double x_min, double x_max, double near_x);
    bool beginPlotMeasure(CalcPlotAction action, int slot, bool deg_mode,
                          double x_min, double x_max, double near_x);
    // Request trace_chain for the stricter live Trace/export check.
    // A false flag on success means resolved bilateral differences, not AD.
    CalcRootResult measureFastPlot(CalcPlotAction action, const CalcPlotData &data,
                                   bool deg_mode, double near_x, bool *trace_chain = nullptr) const;
    // Only explicit, bounded programs, while idle on the UI or from the worker.
    bool tryDirectRoot(bool intersection, int first, int second, bool degrees,
                       double lo, double hi, double near_x, CalcRootResult &out) const;
    bool takePlotRoot(CalcRootResult *out);

    /* Fast synchronous re-sample / trace using compiled RPN (returns false if
     * the current plot expression required Giac fallback). */
    bool plotUsesCas(int slot) const {
        return slot >= 0 && slot < CALC_PLOT_SLOTS && m_plot_uses_cas[slot];
    }
    bool hasFastPlot(int slot = 0) const {
        return (slot >= 0 && slot < CALC_PLOT_SLOTS) ? m_rpn_valid[slot] : false;
    }
    bool isImplicitPlot(int slot = 0) const {
        return (slot >= 0 && slot < CALC_PLOT_SLOTS) ? m_rpn_is_implicit[slot] : false;
    }
    void clearPlotSlot(int slot) {
        if (slot >= 0 && slot < CALC_PLOT_SLOTS) {
            m_plot_uses_cas[slot] = false;
            m_rpn_valid[slot] = false;
            m_rpn_is_implicit[slot] = false;
            m_rpn_len[slot] = 0;
            m_rpn_const_cnt[slot] = 0;
            m_rpn_local_a[slot]=false;
        }
    }
    // Local parameter compile is a pure checked RPN transaction on the idle UI.
    // The reserved constant at index zero cannot alias other literals.
    bool compileLocalPlot(int slot,const char *expr,double a);
    bool updateLocalPlot(int slot,double a);
    bool evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                      CalcPlotData *out, int slot = 0, uint32_t *sort_scratch = NULL) const;
    bool evalPlotPointFast(double x, bool deg_mode, double *y_out, int slot = 0) const;
    bool evalImplicitPointFast(double x, double y, bool deg_mode,
                               double *f_out, int slot = 0) const;

    /* Async VARS inspection & purge */
    bool beginGrid(const CalcGrid &grid, bool deg_mode);
    bool takeGrid(CalcGrid *out);
    // Read a numeric List once via the ordinary worker/GRID_STATS conversion.
    bool beginListVars();
    bool beginListVars(CalcVarKind kind);
    bool takeVarsList(CalcVarList *out);
    bool beginPurgeVar(const char *name);
    bool takePurgeDone();

    /* Async CAS context reset (clears all variables and reclaims Giac heap) */
    bool beginReset();
    bool takeResetDone();

    /* Thread-safe immediate cancellation of running Giac evaluation */
    void abortCurrent();

private:
    bool canSubmit() const;
    bool prepareFirstRequest();
    bool mailboxVacant() const;
    bool submitGrid(bool deg_mode);
    bool submitEval(const char *expr, bool approx_mode, bool deg_mode,
                    const char *solve_first, const char *solve_second);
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
        CMD_GRID,
        CMD_PURGE_VAR,
        CMD_PLOT_OVERFLOW_SAMPLE,
        CMD_PLOT_VALIDATE
    };

    static const int RPN_MAX_OPS = 128;
    static const int RPN_MAX_CONSTS = 24;

    static void workerEntry(void *arg);
    void workerLoop();
    void runEvalJob();
    void runPlotJob(giac::gen &expression);
    void runPlotValidateJob();
    static bool parsePlotSyntax(const char *work,bool implicit,int budget);
    void runPlotOverflowJob();
    bool startPlotAction(CalcPlotAction action, int slot1, int slot2, bool deg_mode,
                         double x_min, double x_max, double near_x);
    void runPlotRootJob(const giac::gen *expressions);
    void runGridJob();
    void runStatsJob();
    void runListVarsJob();
    void runPurgeVarJob();
    void loadVarsFromDisk();
    CalcGridError saveVarsToDisk(bool grid_commit = false);
    bool compileRpn(int slot, const char *expr, bool allow_y = false);
    bool evalRpnAt(int slot, double x, bool deg_mode, double *y_out) const;

    void *m_task_handle;
    void *m_req_sem;
    void *m_done_sem;
    void *m_ctx; /* giac::context* */

    volatile bool m_running;
    volatile bool m_stop_requested;
    volatile bool m_park_requested=false;
    bool m_parked=false;
    // Four placement-constructed Giac handles, only live while the worker is parked.
    alignas(8) unsigned char m_park_expr[32]{};

    volatile bool m_ready;
    volatile bool m_has_answer;
    volatile bool m_busy;
    volatile bool m_aborted;
    volatile bool m_eval_ready;
    volatile bool m_plot_ready;
    volatile bool m_overflow_ready=false;
    CalcOverflowResult *m_overflow_out=nullptr;
    volatile bool m_root_ready;
    volatile bool m_reset_ready;
    volatile bool m_grid_ready;
    volatile bool m_vars_ready;
    volatile bool m_purge_ready;
    uint8_t m_display_digits = 0;
    bool m_scientific = false;
    volatile bool m_cancelled_store = false; // one evaluation; not persisted
    volatile int m_cmd;
    bool m_vars_dirty;
    // Partial still has a committed snapshot; only ReadFailed inhibits writes.
    enum class Snapshot : uint8_t { Ready, ReadFailed, Partial };
    volatile Snapshot m_snapshot = Snapshot::Ready;

    /* Request parameters (written by UI while !m_busy, read by worker) */
    char m_req_expr[CALC_EXPR_MAX];
    char m_req_solve_vars[2][16];
    bool m_req_approx;
    bool m_req_deg;
    int m_req_slot;
    int m_req_slot2;
    double m_req_xmin;
    double m_req_xmax;
    double m_req_ymin;
    double m_req_ymax;
    int m_req_samples;
    // Worker-to-UI hint for this result only. Occupies ARM alignment padding.
    volatile bool m_ram_hint = false;
    double m_root_near;

    /* Results (written by worker before setting *_ready, read by UI) */
    CalcEvalResult m_eval_res;
    CalcPlotData m_plot_res;
    CalcRootResult m_root_res;
    union { CalcVarList m_vars_res; CalcGrid m_grid; };

    /* Fast RPN programs for instant 2D pan/zoom/trace (4 slots: f1..f4) */
    bool m_plot_uses_cas[CALC_PLOT_SLOTS] = {};
    volatile bool m_rpn_valid[CALC_PLOT_SLOTS];
    volatile bool m_rpn_is_implicit[CALC_PLOT_SLOTS];
    volatile int m_rpn_len[CALC_PLOT_SLOTS];
    uint8_t m_rpn_const_cnt[CALC_PLOT_SLOTS];
    bool m_rpn_local_a[CALC_PLOT_SLOTS]{};
    uint8_t m_rpn_op[CALC_PLOT_SLOTS][RPN_MAX_OPS];
    uint8_t m_rpn_arg[CALC_PLOT_SLOTS][RPN_MAX_OPS];
    double m_rpn_consts[CALC_PLOT_SLOTS][RPN_MAX_CONSTS];
};
