#include "CalcEngine.h"
// Declare the sampler before per-function ARM/Thumb target attributes.
#include "CalcPlotAnalysis.h"
#include "CalcStats.h"
#include "CalcPyMatrix.h"
#include "CalcDecimal.h"
#include "CalcResultRows.h"
#include "CalcPlotRoot.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <cmath>
#include <new>
#include <string>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"
#include "sys_llapi.h"
#include "SystemFs.h"
#include "CalcStorage.h"
#include "CalcPlotRpn.h"
#include "CalcOverflowSyntax.h"
#include "CalcLocalAnalysis.h"
#include "CalcPlotInverse.h"
#include "CalcPlotSlope.h"
#include "CalcPlotIntegral.h"

// Must precede giac.h -> first.h, just as in Giac's giacPCH.h.
// Otherwise mpz_t is declared as GNU GMP here but LibTomMath in the CAS.
#include "Libs/src/khicas/config.h"
#include "giac.h"
static_assert(sizeof(mpz_t) == sizeof(mp_int), "HP39 Giac integer ABI");
#include "gen.h"
#include "intg.h"
#include "prog.h"
#include "rpn.h"
#include "series.h"
#include "subst.h"
#include "sym2poly.h"
#include "usual.h"
#include "CalcPlotRange.h"
#include "CalcRadical.h"
#include "CalcExpand.h"
#include "CalcLinear.h"
#include "CalcPolynomial.h"
#include "CalcLimit.h"
#include "CalcArithmetic.h"
#include "CalcPair.h"
#include "CalcRatioPreview.h"
#include "CalcMatrixPinv.h"
#include "hp_factorial_scope.h"
#include "hp_harmonic.h"

extern giac::context *contextptr;

extern "C" {
bool SystemAcquireCasStack(StackType_t **out_stack, uint32_t *out_words, StaticTask_t **out_tcb);
void SystemReleaseCasStack(void);
void giac_ensure_slab_init(void);
}

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#ifndef M_E
#define M_E  2.71828182845904523536
#endif

static StaticSemaphore_t g_calc_req_sem_buf;
static StaticSemaphore_t g_calc_done_sem_buf;
static const CalcStoragePaths CALC_VARS_FILES = {
    "/calc_vars.txt", "/calc_vars.bak", "/calc_vars.tmp"
};
// 24 ordinary bindings + 18 grids. Reserve the extra space only while
// loading or serializing. The canonical text budget is per slot.
static const size_t GRID_TEXT_MAX = 432U;
static const size_t CALC_VARS_FILE_MAX = 12288U;

static bool gridName(const char *s) {
    return s && (*s == 'M' || *s == 'L') && s[1] >= '1' && s[1] <= '9' && !s[2];
}

namespace {

static bool containsPolarComplex(const giac::gen &g, int depth) {
    if (depth > 16) return false;
    if (g.type == giac::_CPLX) {
        return !giac::is_exactly_zero(*(g._CPLXptr + 1)) &&
               ((*giac::complex_display_ptr(g) & 1) != 0);
    }
    if (g.type == giac::_VECT && g._VECTptr != NULL &&
        g.subtype != giac::_GRAPH__VECT && g.subtype != giac::_SPREAD__VECT) {
        const giac::vecteur &v = *g._VECTptr;
        const size_t lim = (v.size() < 64U) ? v.size() : 64U;
        for (size_t i = 0; i < lim; i++) {
            if (containsPolarComplex(v[i], depth + 1)) return true;
        }
    } else if (g.type == giac::_SYMB && g._SYMBptr != NULL) {
        return containsPolarComplex(g._SYMBptr->feuille, depth + 1);
    }
    return false;
}

static giac::gen rewritePolarComplex(const giac::gen &g, giac::context *ctx, int depth) {
    if (depth > 16 || !containsPolarComplex(g, depth)) {
        return g;
    }
    if (g.type == giac::_CPLX && !giac::is_exactly_zero(*(g._CPLXptr + 1)) &&
        ((*giac::complex_display_ptr(g) & 1) != 0)) {
        giac::gen r = rewritePolarComplex(giac::abs(g, ctx), ctx, depth + 1);
        giac::gen th = rewritePolarComplex(giac::arg(g, ctx), ctx, depth + 1);
        return giac::symbolic(giac::at_polar_complex, giac::makesequence(r, th));
    }
    if (g.type == giac::_VECT && g._VECTptr != NULL) {
        const giac::vecteur &v = *g._VECTptr;
        giac::vecteur out;
        out.reserve(v.size());
        for (size_t i = 0; i < v.size(); i++) {
            out.push_back(rewritePolarComplex(v[i], ctx, depth + 1));
        }
        return giac::gen(out, g.subtype);
    }
    if (g.type == giac::_SYMB && g._SYMBptr != NULL) {
        return giac::symbolic(g._SYMBptr->sommet,
                              rewritePolarComplex(g._SYMBptr->feuille, ctx, depth + 1));
    }
    return g;
}

static std::string formatGiacSafe(const giac::gen &g, giac::context *ctx) {
    if (!containsPolarComplex(g, 0)) {
        return g.print(ctx);
    }
    return rewritePolarComplex(g, ctx, 0).print(ctx);
}

static void sanitizeText(const std::string &src, char *dst, size_t cap) {
    calcNormalizeMathUtf8(src.c_str(), dst, cap);
}

/* Temporarily unbind user variables x and y so plot variables are never shadowed. */
struct PlotVarGuard {
    giac::sym_tab *tab;
    const char *name;
    giac::gen saved;
    bool bound;
    PlotVarGuard(giac::sym_tab *t, const char *key) : tab(t), name(key), bound(false) {
        if (!tab) return;
        auto it = tab->find(name);
        if (it == tab->end()) return;
        bound = true;
        saved = it->second;
        tab->erase(it);
    }
    ~PlotVarGuard() {
        if (!tab) return;
        // A nested CAS command may itself have created a binding.
        if (bound) (*tab)[name] = saved;
        else tab->erase(name);
    }
};

} // namespace

void calcNormalizeMathUtf8(const char *src, char *dst, size_t cap, bool *truncated_out) {
    if (truncated_out != NULL) *truncated_out = false;
    if (dst == NULL || cap == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    size_t out = 0U;
    bool truncated = false;

    auto emitChar = [&](char ch) {
        if (out + 1U < cap) {
            dst[out++] = ch;
        } else {
            truncated = true;
        }
    };
    auto emitStr = [&](const char *s) {
        while (*s != '\0') {
            emitChar(*s++);
        }
    };

    const unsigned char *p = (const unsigned char *)src;
    while (*p != 0U) {
        unsigned char b0 = *p;
        if (b0 < 0x80U) {
            p++;
            if (b0 == '\r') continue;
            if (b0 == '\n' || b0 == '\t') b0 = ' ';
            emitChar((char)b0);
            continue;
        }

        unsigned char b1 = p[1];
        unsigned char b2 = (b1 != 0U) ? p[2] : 0U;

        /* 2-byte UTF-8 math/Greek sequences emitted by Giac */
        if (b0 == 0xC2U && b1 != 0U) {
            if (b1 == 0xB1U) { emitStr("+-"); p += 2; continue; }      /* ± */
            if (b1 == 0xB2U) { emitStr("^2"); p += 2; continue; }      /* ² */
            if (b1 == 0xB3U) { emitStr("^3"); p += 2; continue; }      /* ³ */
            if (b1 == 0xB7U) { emitChar('*'); p += 2; continue; }      /* · */
        } else if (b0 == 0xC3U && b1 == 0x97U) {
            emitChar('*'); p += 2; continue;                           /* × */
        } else if (b0 == 0xCEU && b1 != 0U) {
            if (b1 == 0x94U) { emitStr("Delta");  p += 2; continue; }  /* Δ */
            if (b1 == 0xB1U) { emitStr("alpha");  p += 2; continue; }  /* α */
            if (b1 == 0xB2U) { emitStr("beta");   p += 2; continue; }  /* β */
            if (b1 == 0xB3U) { emitStr("gamma");  p += 2; continue; }  /* γ */
            if (b1 == 0xB4U) { emitStr("delta");  p += 2; continue; }  /* δ */
            if (b1 == 0xB8U) { emitStr("theta");  p += 2; continue; }  /* θ */
            if (b1 == 0xBBU) { emitStr("lambda"); p += 2; continue; }  /* λ */
            if (b1 == 0xBCU) { emitStr("mu");     p += 2; continue; }  /* μ */
        } else if (b0 == 0xCFU && b1 != 0U) {
            if (b1 == 0x80U) { emitStr("pi");     p += 2; continue; }  /* π */
            if (b1 == 0x83U) { emitStr("sigma");  p += 2; continue; }  /* σ */
            if (b1 == 0x89U) { emitStr("omega");  p += 2; continue; }  /* ω */
        } else if (b0 == 0xE2U && b1 != 0U && b2 != 0U) {
            if (b1 == 0x86U && b2 == 0x92U) { emitStr("->"); p += 3; continue; }       /* → */
            if (b1 == 0x88U && b2 == 0x92U) { emitChar('-'); p += 3; continue; }       /* − */
            if (b1 == 0x88U && b2 == 0x9EU) { emitStr("infinity"); p += 3; continue; } /* ∞ */
            if (b1 == 0x88U && b2 == 0xA1U) {                                        /* ∡ */
                // Giac accepts U+2221, but has no ASCII "|_" alias. Keep
                // all three bytes together on history/result normalization.
                if (out+3U<cap) emitStr("\xe2\x88\xa1");
                else truncated=true;
                p += 3; continue;
            }
            if (b1 == 0x88U && b2 == 0xA2U) { emitStr("|_"); p += 3; continue; }
            if (b1 == 0x89U && b2 == 0xA0U) { emitStr("!="); p += 3; continue; }       /* ≠ */
            if (b1 == 0x89U && b2 == 0xA4U) { emitStr("<="); p += 3; continue; }       /* ≤ */
            if (b1 == 0x89U && b2 == 0xA5U) { emitStr(">="); p += 3; continue; }       /* ≥ */
            if (b1 == 0x88U && b2 == 0x9AU) {                                          /* √ */
                p += 3;
                if (*p == '(') {
                    emitStr("sqrt");
                } else {
                    emitStr("sqrt(");
                    if (p[0] == 0xCFU && p[1] == 0x80U) {
                        emitStr("pi");
                        p += 2;
                    } else {
                        while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'z') ||
                               (*p >= 'A' && *p <= 'Z') || *p == '_' || *p == '.') {
                            emitChar((char)*p++);
                        }
                    }
                    emitChar(')');
                }
                continue;
            }
        } else if (b0 == 0xF0U && b1 == 0x9DU && b2 == 0x90U && p[3] == 0xA2U) {
            emitChar('i'); p += 4; continue;                                           /* 𝐢 */
        }

        /* Skip unrecognized UTF-8 multi-byte sequence so raw high bytes never leak into ASCII UI */
        size_t adv = 1U;
        if ((b0 & 0xE0U) == 0xC0U) adv = 2U;
        else if ((b0 & 0xF0U) == 0xE0U) adv = 3U;
        else if ((b0 & 0xF8U) == 0xF0U) adv = 4U;
        for (size_t k = 0U; k < adv && *p != 0U; k++) {
            p++;
        }
    }

    if (truncated && cap >= 4U) {
        // Keep the ellipsis from splitting an already-emitted angle.
        size_t end=out<cap-4U ? out : cap-4U;
        while (end && end<out && (static_cast<unsigned char>(dst[end])&0xc0U)==0x80U) --end;
        dst[end++]='.';
        dst[end++]='.';
        dst[end++]='.';
        out=end;
    }
    if (truncated_out != NULL) *truncated_out = truncated;
    dst[out] = '\0';
}

bool calcEvalRpnXY(const uint8_t *ops, const uint8_t *args, const double *constants, int len,
                   double x, double y, double *out) {
    return evalRpnProgram(ops,args,constants,len,x,y,false,out);
}

bool calcEvalSimpleNumeric(const char *expr, bool deg_mode, double *out_val) {
    return evalSimpleNumericExpr(expr, deg_mode, out_val);
}

/* ============================================================================
 * CalcEngine Implementation
 * ============================================================================ */

CalcEngine::CalcEngine()
    : m_task_handle(NULL),
      m_req_sem(NULL),
      m_done_sem(NULL),
      m_ctx(NULL),
      m_running(false),
      m_stop_requested(false),
      m_ready(false),
      m_has_answer(false),
      m_busy(false),
      m_aborted(false),
      m_eval_ready(false),
      m_plot_ready(false),
      m_root_ready(false),
      m_reset_ready(false),
      m_grid_ready(false),
      m_vars_ready(false),
      m_purge_ready(false),
      m_cmd(CMD_NONE),
      m_vars_dirty(false),
      m_req_approx(false),
      m_req_deg(false),
      m_req_slot(0),
      m_req_slot2(1),
      m_req_xmin(-6.5),
      m_req_xmax(6.5),
      m_req_ymin(-2.5),
      m_req_ymax(2.5),
      m_req_samples(256),
      m_root_near(0.0) {
    memset(m_req_expr, 0, sizeof(m_req_expr));
    memset(&m_eval_res, 0, sizeof(m_eval_res));
    memset(&m_root_res, 0, sizeof(m_root_res));
    memset(&m_vars_res, 0, sizeof(m_vars_res));
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
        m_rpn_is_implicit[s] = false;
        m_rpn_len[s] = 0;
        m_rpn_const_cnt[s] = 0;
    }
    memset(m_rpn_op, 0, sizeof(m_rpn_op));
    memset(m_rpn_arg, 0, sizeof(m_rpn_arg));
    memset(m_rpn_consts, 0, sizeof(m_rpn_consts));
}

CalcEngine::~CalcEngine() {
    stop();
}

bool CalcEngine::start() {
    if (m_task_handle != NULL) {
        return m_running;
    }

    StackType_t *stack = NULL;
    uint32_t words = 0U;
    StaticTask_t *tcb = NULL;
    if (!SystemAcquireCasStack(&stack, &words, &tcb)) {
        return false;
    }

    m_req_sem = (void *)xSemaphoreCreateBinaryStatic(&g_calc_req_sem_buf);
    m_done_sem = (void *)xSemaphoreCreateBinaryStatic(&g_calc_done_sem_buf);
    if (m_req_sem == NULL || m_done_sem == NULL) {
        SystemReleaseCasStack();
        return false;
    }

    m_park_requested = false;
    m_stop_requested = false;
    m_running = true;
    m_ready = false;
    if (!m_parked) {
    m_has_answer = false;
    m_busy = false;
    m_aborted = false;
    m_eval_ready = false;
    m_plot_ready = false;
    m_overflow_ready=false;m_overflow_out=nullptr;
    m_root_ready = false;
    m_reset_ready = false;
    m_grid_ready = false;
    m_vars_ready = false;
    m_purge_ready = false;
    m_cmd = CMD_NONE;
    m_vars_dirty = false;
    m_snapshot = Snapshot::Ready;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
        m_rpn_len[s] = 0;
    }

    } // On resume keep math state and all completed, unconsumed mailboxes.

    /* Non-blocking async startup: return immediately so Calc UI paints in <30 ms
     * while workerLoop initializes giac::context and restores /calc_vars.txt. */
    TaskHandle_t h = xTaskCreateStatic(workerEntry, "CalcEval", words, this,
                                       configMAX_PRIORITIES - 3, stack, tcb);
    if (h == NULL) {
        m_running = false;
        m_req_sem = NULL;
        m_done_sem = NULL;
        SystemReleaseCasStack();
        return false;
    }
    m_task_handle = (void *)h;
    return true;
}

void CalcEngine::park() {
    if(!m_task_handle)return;
    // No command is discarded, including one just posted before HOME.
    // Waiting is bounded by the current operation; foreground HOME already
    // permits cancelling a long user evaluation.
    m_park_requested=true;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    while(xSemaphoreTake((SemaphoreHandle_t)m_done_sem,portMAX_DELAY)!=pdTRUE){}
    vTaskDelete((TaskHandle_t)m_task_handle);
    m_task_handle=m_req_sem=m_done_sem=nullptr;
    m_running=m_ready=m_busy=false;
    m_park_requested=false;
    SystemReleaseCasStack();
}

void CalcEngine::stop() {
    if (m_task_handle == NULL) {
        return;
    }

    if (m_busy || (m_running && !m_ready)) {
        abortCurrent();
    }
    m_stop_requested = true;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);

    /* The worker signals after releasing all resources. Only the caller
     * deletes the task, so FreeRTOS can retire its static TCB synchronously. */
    while (xSemaphoreTake((SemaphoreHandle_t)m_done_sem, portMAX_DELAY) != pdTRUE) {}
    vTaskDelete((TaskHandle_t)m_task_handle);
    // A stop may beat the worker's semaphore receipt. Complete the
    // outstanding borrowed lease only after the worker has joined.
    if(m_overflow_out&&!m_overflow_ready){
        m_overflow_out->status=CalcOverflowStatus::Cancelled;
        m_overflow_out->count=0;m_overflow_out->partial=true;m_overflow_out->segmentValid=0;
        memset(m_overflow_out->bits,0,CALC_PLOT_IMPL_BYTES);
        m_overflow_ready=true;
    }

    m_running = false;
    m_ready = false;
    m_has_answer = false;
    m_busy = false;
    m_task_handle = NULL;
    m_req_sem = NULL;
    m_done_sem = NULL;
    m_ctx = NULL;
    contextptr = NULL;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
        m_rpn_len[s] = 0;
    }
    SystemReleaseCasStack();
}

void CalcEngine::abortCurrent() {
    m_aborted = true;
    // A cancelled first command must not corrupt the separate restoration
    // of the persisted context. Stop still sets m_stop_requested.
    if (!m_ready) return;
    giac::kbd_interrupted = true;
    giac::ctrl_c = true;
    giac::interrupted = true;
}

// One mailbox for all commands. A job can finish between a key event and
// the UI poll. Drain its result before reusing any of the request state.
bool CalcEngine::mailboxVacant() const {
    return !m_busy && !m_eval_ready && !m_plot_ready &&
           !m_root_ready && !m_grid_ready && !m_vars_ready && !m_purge_ready && !m_reset_ready &&
           !m_overflow_ready && !m_overflow_out;
}
bool CalcEngine::canSubmit() const {
    return m_running && m_ready && mailboxVacant();
}

// Only a genuine command starts a dormant worker. The same one-slot
// mailbox is consumed after workerLoop finishes restoring its context.
// Preserve the busy/ready contract for already running workers.
bool CalcEngine::prepareFirstRequest() {
    return isDormant() ? start() && m_running && mailboxVacant() : canSubmit();
}

bool CalcEngine::beginEval(const char *expr, bool approx_mode, bool deg_mode) {
    return submitEval(expr, approx_mode, deg_mode, nullptr, nullptr);
}

bool CalcEngine::beginEquationEval(const char *expr, bool approx_mode, bool deg_mode,
                                  const char *solve_first, const char *solve_second) {
    return submitEval(expr, approx_mode, deg_mode, solve_first, solve_second);
}

bool CalcEngine::submitEval(const char *expr, bool approx_mode, bool deg_mode,
                            const char *solve_first, const char *solve_second) {
    if (!expr || !*expr || strlen(expr) >= sizeof(m_req_expr)) return false;

    if ((solve_first && strlen(solve_first) >= sizeof(m_req_solve_vars[0])) ||
        (solve_second && strlen(solve_second) >= sizeof(m_req_solve_vars[1]))) return false;
    if (!prepareFirstRequest()) return false;
    strcpy(m_req_expr, expr);
    strcpy(m_req_solve_vars[0], solve_first ? solve_first : "");
    strcpy(m_req_solve_vars[1], solve_second ? solve_second : "");
    m_req_approx = approx_mode;
    m_req_deg = deg_mode;
    // A cold worker can fail allocation while the UI fills this mailbox.
    // Publish a job atomically with its live-worker check.
    taskENTER_CRITICAL();
    if (!m_running) { taskEXIT_CRITICAL(); return false; }
    m_eval_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_EVAL;
    taskEXIT_CRITICAL();

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;

    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takeEvalResult(CalcEvalResult *out) {
    if (!m_eval_ready) {
        return false;
    }
    if (out != NULL) {
        *out = m_eval_res;
    }
    m_eval_ready = false;
    return true;
}

bool CalcEngine::beginPlotCompile(const char *expr, bool deg_mode,
                                  double x_min, double x_max,
                                  double y_min, double y_max,
                                  int samples, int slot, bool reuse_implicit) {
    if (!canSubmit() || !expr || !*expr || strlen(expr) >= sizeof(m_req_expr)) {
        return false;
    }
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return false;

    if (samples < 16) samples = 16;
    if (samples > CALC_PLOT_MAX_SAMPLES) samples = CALC_PLOT_MAX_SAMPLES;
    if (x_max <= x_min) {
        x_min = -6.5;
        x_max = 6.5;
    }
    if (y_max <= y_min) {
        y_min = -2.5;
        y_max = 2.5;
    }

    strcpy(m_req_expr, expr);
    m_req_deg = deg_mode;
    m_req_slot = slot;
    m_req_xmin = x_min;
    m_req_xmax = x_max;
    m_req_ymin = y_min;
    m_req_ymax = y_max;
    m_req_samples = samples;
    m_plot_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = reuse_implicit && hasFastPlot(slot) && isImplicitPlot(slot)
                ? CMD_RESAMPLE_IMPLICIT : CMD_PLOT;

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;

    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::beginPlotValidate(const char *expr,int slot,bool deg_mode){
    if(!canSubmit()||!expr||!*expr||strlen(expr)>=sizeof(m_req_expr)||slot<0||slot>=CALC_PLOT_SLOTS)return false;
    strcpy(m_req_expr,expr);m_req_slot=slot;m_req_deg=deg_mode;
    m_plot_ready=false;m_aborted=false;m_busy=true;m_cmd=CMD_PLOT_VALIDATE;
    giac::ctrl_c=giac::interrupted=giac::kbd_interrupted=false;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);return true;
}
CalcPlotData *CalcEngine::takePlotResult() {
    if (!m_plot_ready) return NULL;
    __asm volatile("" ::: "memory");
    m_plot_ready = false;
    return &m_plot_res;
}

bool CalcEngine::beginPlotOverflow(const CalcOverflowRequest &r,CalcOverflowResult &out){
    const double dx=r.xmax-r.xmin,dy=r.ymax-r.ymin;
    if(!canSubmit()||!r.expr||!*r.expr||strlen(r.expr)>=sizeof(m_req_expr)||
       !std::isfinite(r.xmin)||!std::isfinite(r.ymin)||
       !(dx>0)||!(dy>0)||!std::isfinite(dx)||!std::isfinite(dy)||
       !std::isfinite(255./dx)||!std::isfinite(97./dy)||
       (r.kind!=CalcOverflowKind::Explicit&&r.kind!=CalcOverflowKind::Implicit&&r.kind!=CalcOverflowKind::ExplicitAnalysis&&r.kind!=CalcOverflowKind::ImplicitAnalysis)||
       (r.kind==CalcOverflowKind::ExplicitAnalysis&&r.samples>2)||(r.kind==CalcOverflowKind::ImplicitAnalysis&&r.samples>2)||
       (r.kind==CalcOverflowKind::Explicit&&(r.samples<16||r.samples>64)))return false;
    memset(&out,0,sizeof(out));out.ticket=r.ticket;out.kind=r.kind;out.status=CalcOverflowStatus::Invalid;
    strcpy(m_req_expr,r.expr);m_req_deg=r.ticket.degrees;
    m_req_xmin=r.xmin;m_req_xmax=r.xmax;m_req_ymin=r.ymin;m_req_ymax=r.ymax;m_req_samples=r.samples;
    m_overflow_out=&out;m_overflow_ready=false;m_aborted=false;m_busy=true;m_cmd=CMD_PLOT_OVERFLOW_SAMPLE;
    giac::ctrl_c=giac::interrupted=giac::kbd_interrupted=false;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);return true;
}
bool CalcEngine::takePlotOverflow(){
    if(!m_overflow_ready)return false;
    __asm volatile("" ::: "memory");
    m_overflow_out=nullptr;m_overflow_ready=false;return true;
}
bool CalcEngine::beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max,
                               double near_x) {
    return beginPlotRootForSlots(intersection, 0, 1, deg_mode, x_min, x_max, near_x);
}

bool CalcEngine::beginPlotRootForSlots(bool intersection, int slot1, int slot2, bool deg_mode,
                                       double x_min, double x_max, double near_x) {
    return startPlotAction(intersection ? PLOT_INTERSECTION : PLOT_ROOT, slot1, slot2,
                           deg_mode, x_min, x_max, near_x);
}

bool CalcEngine::beginPlotMeasure(CalcPlotAction action, int slot, bool deg_mode,
                                  double x_min, double x_max, double near_x) {
    if (action == PLOT_INTEGRAL) {
        if (!hasFastPlot(slot)) return false;
    } else if (action != PLOT_MINIMUM && action != PLOT_MAXIMUM && action != PLOT_SLOPE)
        return false;
    if (isImplicitPlot(slot)) return false;
    return startPlotAction(action, slot, slot, deg_mode, x_min, x_max, near_x);
}

bool CalcEngine::startPlotAction(CalcPlotAction action, int slot1, int slot2, bool deg_mode,
                                 double x_min, double x_max, double near_x) {
    if (!canSubmit() || (action != PLOT_INTEGRAL && !(x_max > x_min)) ||
        !std::isfinite(x_max - x_min) || !std::isfinite(near_x) ||
        slot1 < 0 || slot1 >= CALC_PLOT_SLOTS || slot2 < 0 || slot2 >= CALC_PLOT_SLOTS) {
        return false;
    }

    m_root_res = {};
    m_root_res.action = action;
    m_root_res.slope = 0;
    m_req_slot = slot1;
    m_req_slot2 = slot2;
    m_root_near = near_x;
    m_req_xmin = x_min;
    m_req_xmax = x_max;
    m_req_deg = deg_mode;
    m_root_ready = false;
    m_aborted = false;
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
    m_busy = true;
    m_cmd = CMD_PLOT_ROOT;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takePlotRoot(CalcRootResult *out) {
    if (!m_root_ready) return false;
    if (out != NULL) *out = m_root_res;
    m_root_ready = false;
    return true;
}

bool CalcEngine::beginGrid(const CalcGrid &grid, bool deg_mode) {
    if (grid.slot >= 9 || grid.cmd > GRID_PY_WRITE ||
        (grid.cmd >= GRID_PY_READ && !grid.matrix) ||
        (grid.cmd == GRID_STATS && (grid.matrix || grid.cols > 9))) return false;
    if (!prepareFirstRequest()) return false;
    static_assert(sizeof(CalcGrid) <= sizeof(CalcVarList), "keep the shared mailbox bounded");
    // Only a save consumes cell text. Index and clear return metadata only.
    if (grid.cmd == GRID_SAVE || grid.cmd >= GRID_PY_PREVIEW) m_grid = grid;
    else memcpy(&m_grid, &grid, offsetof(CalcGrid, cells));
    return submitGrid(deg_mode);
}

bool CalcEngine::submitGrid(bool deg_mode) {
    m_grid.error = GRID_OK;
    m_req_deg = deg_mode;
    taskENTER_CRITICAL();
    if (!m_running) { taskEXIT_CRITICAL(); return false; }
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_GRID;
    taskEXIT_CRITICAL();
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takeGrid(CalcGrid *out) {
    if (!m_grid_ready) return false;
    if (out) {
        if (m_grid.cmd == GRID_STATS) {
            // Read-only catalog command, never submitted by a draft editor.
            // In particular do not clobber a good report on a failed Y change.
            const size_t head = offsetof(CalcGrid, cells);
            memcpy(out, &m_grid, head + (m_grid.error == GRID_OK ? sizeof(CalcStats) : 0));
        } else if (m_grid.error != GRID_OK) out->error = m_grid.error;  // Keep the UI draft.
        else if (m_grid.cmd == GRID_READ || m_grid.cmd == GRID_SAVE || m_grid.cmd >= GRID_PY_READ) *out = m_grid;
        else memcpy(out, &m_grid, offsetof(CalcGrid, cells));
    }
    m_grid_ready = false;
    return true;
}

bool CalcEngine::beginListVars(){return beginListVars(VAR_ALL);}

bool CalcEngine::beginListVars(CalcVarKind kind) {
    if (!canSubmit()) {
        return false;
    }
    m_vars_ready = false;
    m_aborted = false;
    m_busy = true;
    m_req_slot=kind; // mailbox slot is unused by this read-only command
    m_cmd = CMD_LIST_VARS;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takeVarsList(CalcVarList *out) {
    if (!m_vars_ready) {
        return false;
    }
    if (out != NULL) {
        *out = m_vars_res;
    }
    m_vars_ready = false;
    return true;
}

bool CalcEngine::beginPurgeVar(const char *name) {
    if (!canSubmit() || !name || !*name || strlen(name) >= sizeof(m_req_expr)) {
        return false;
    }
    strcpy(m_req_expr, name);
    m_purge_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_PURGE_VAR;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takePurgeDone() {
    if (!m_purge_ready) {
        return false;
    }
    m_purge_ready = false;
    return true;
}

bool CalcEngine::beginReset() {
    if (!canSubmit()) {
        return false;
    }
    m_reset_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_RESET;
    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takeResetDone() {
    if (!m_reset_ready) {
        return false;
    }
    m_reset_ready = false;
    return true;
}

static void configureCasContext(giac::context *ctx) {
    if (ctx == NULL) return;
    giac::_srand(giac::vecteur(0), ctx);
    /* Force Xcas math syntax (^ output, symbolic int(f)) instead of libcas's
     * precompiled _python_compat_ = 1 default, and enable regroup autosimplify. */
    giac::python_compat(0, ctx);
    giac::autosimplify("regroup", ctx);
}

static giac::gen wrapAutoSimplify(const giac::gen &g, giac::context *ctx) {
    if (g.is_symb_of_sommet(giac::at_sto) &&
        g._SYMBptr->feuille.type == giac::_VECT &&
        g._SYMBptr->feuille._VECTptr != NULL &&
        g._SYMBptr->feuille._VECTptr->size() == 2) {
        const giac::vecteur &sv = *g._SYMBptr->feuille._VECTptr;
        return giac::symbolic(giac::at_sto,
                              giac::makesequence(wrapAutoSimplify(sv[0], ctx), sv[1]));
    }
    return giac::add_autosimplify(g, ctx);
}

void CalcEngine::workerEntry(void *arg) {
    CalcEngine *self = static_cast<CalcEngine *>(arg);
    self->workerLoop();
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
    // Failed cold context allocation must settle an already accepted first
    // request, not leave the caller pending or destroy its editor.
    taskENTER_CRITICAL();
    if (!self->m_stop_requested && !self->m_ctx) {
        if (self->m_cmd == CMD_EVAL) {
            memset(&self->m_eval_res, 0, sizeof(self->m_eval_res));
            self->m_eval_res.status = CALC_ERR_MEMORY;
            self->m_eval_res.is_approx = self->m_req_approx;
            self->m_cancelled_store = false;
            self->m_ram_hint = false;
            self->m_eval_ready = true;
        } else if (self->m_cmd == CMD_GRID) {
            self->m_grid.error = GRID_NO_MEMORY;
            self->m_grid_ready = true;
        }
    }
    self->m_cmd = CMD_NONE;
    self->m_busy = false;
    self->m_ready = false;
    self->m_running = false;
    taskEXIT_CRITICAL();
    (void)xSemaphoreGive((SemaphoreHandle_t)self->m_done_sem);
    for (;;) {
        vTaskSuspend(NULL);
    }
}

void CalcEngine::workerLoop() {
    if (m_stop_requested) return;
    giac_ensure_slab_init();

    const bool resumed=m_parked;
    giac::context *ctx = resumed ? static_cast<giac::context*>(m_ctx) : new (std::nothrow) giac::context();
    if(!ctx)return;
    m_ctx=ctx;contextptr=ctx;
    if(!resumed){configureCasContext(ctx);if(!m_stop_requested)loadVarsFromDisk();}
    static_assert(CALC_PLOT_SLOTS*sizeof(giac::gen)<=sizeof(m_park_expr),"bounded saved plot handles");
    giac::gen plot_expressions[CALC_PLOT_SLOTS];
    for(unsigned i=0;i<CALC_PLOT_SLOTS;++i){
        if(resumed){
            auto *v=reinterpret_cast<giac::gen*>(m_park_expr+i*sizeof(giac::gen));
            plot_expressions[i]=*v;v->~gen();
        }else plot_expressions[i]=giac::undef;
    }
    m_parked=false;
    m_ready=true;
    while (!m_stop_requested) {
        if (xSemaphoreTake((SemaphoreHandle_t)m_req_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (m_stop_requested || (m_park_requested && m_cmd==CMD_NONE)) break;

        int cmd = m_cmd;
        m_cmd = CMD_NONE;
        giac::ctrl_c = false;
        giac::interrupted = false;
        giac::kbd_interrupted = false;

        if (cmd == CMD_EVAL) {
            giac::context *c = static_cast<giac::context *>(m_ctx);
            size_t prev_vars = (c != NULL && c->tabptr != NULL) ? c->tabptr->size() : 0U;
            runEvalJob();
            size_t new_vars = (c != NULL && c->tabptr != NULL) ? c->tabptr->size() : 0U;
            if (new_vars != prev_vars && m_eval_res.status == CALC_ERR_ABORTED)
                m_cancelled_store = true;
            // Inserts/removals include purge. Replacements and direct
            // in-place increments are reported by the active CAS scope.
            if (new_vars != prev_vars) m_vars_dirty = true;
        } else if (cmd == CMD_PLOT) {
            runPlotJob(plot_expressions[m_req_slot]);
        } else if(cmd==CMD_PLOT_VALIDATE){
            runPlotValidateJob();
        } else if(cmd==CMD_PLOT_OVERFLOW_SAMPLE){
            runPlotOverflowJob();
        } else if (cmd == CMD_RESAMPLE_IMPLICIT) {
            evalImplicitPlotFast(m_req_xmin, m_req_xmax, m_req_ymin, m_req_ymax,
                                 m_req_deg, &m_plot_res, m_req_slot);
        } else if (cmd == CMD_PLOT_ROOT) {
            runPlotRootJob(plot_expressions);
        } else if (cmd == CMD_GRID) {
            runGridJob();
            if (m_aborted && (m_grid.cmd == GRID_INDEX || m_grid.cmd == GRID_READ ||
                m_grid.cmd == GRID_STATS || m_grid.cmd == GRID_PY_READ || m_grid.cmd == GRID_PY_PREVIEW))
                m_grid.error = GRID_CANCELLED;
            giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
        } else if (cmd == CMD_LIST_VARS) {
            runListVarsJob();
        } else if (cmd == CMD_PURGE_VAR) {
            runPurgeVarJob();
        } else if (cmd == CMD_RESET) {
            for (giac::gen &expr : plot_expressions) expr = giac::undef;
            giac::context *old_ctx = static_cast<giac::context *>(m_ctx);
            contextptr = NULL;
            delete old_ctx;
            m_ctx = NULL;
            m_has_answer = false;

            giac::context *fresh = new (std::nothrow) giac::context();
            m_ctx = (void *)fresh;
            contextptr = fresh;
            if (!fresh) {
                // No context remains. Retire this worker and leave the last
                // complete variable snapshot untouched.
                m_vars_dirty = false;
                break;
            }
            configureCasContext(fresh);
            for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
                clearPlotSlot(s);
            }
            m_vars_dirty = true;
            giac::ctrl_c = false;
            giac::interrupted = false;
            giac::kbd_interrupted = false;
        }

        if (cmd == CMD_PLOT || cmd == CMD_RESAMPLE_IMPLICIT) {
            if (m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted || m_plot_res.aborted) {
                m_plot_res.aborted = true;
                m_plot_res.valid = false;
                strcpy(m_plot_res.err_msg, "Interrupted");
            }
            if (!m_plot_res.valid) {
                m_plot_res.clearLocalY(); // includes a stop on the final sampled column
                m_plot_res.releaseImplicitBits();
            }
            giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
        }

        if(cmd==CMD_PLOT_OVERFLOW_SAMPLE){
            if(m_overflow_out&&(m_aborted||m_stop_requested||giac::ctrl_c||giac::interrupted)){
                m_overflow_out->status=CalcOverflowStatus::Cancelled;
                m_overflow_out->count=0;m_overflow_out->partial=true;m_overflow_out->segmentValid=0;
                memset(m_overflow_out->bits,0,CALC_PLOT_IMPL_BYTES);
            }
            giac::ctrl_c=giac::interrupted=giac::kbd_interrupted=false;
        }
        // Publish only after all job-local Giac objects have been destroyed.
        // The UI must never see an idle worker with a result still unpublished.
        taskENTER_CRITICAL();
        switch (cmd) {
        case CMD_EVAL: m_eval_ready = true; break;
        case CMD_PLOT:
        case CMD_PLOT_VALIDATE:
        case CMD_RESAMPLE_IMPLICIT: m_plot_ready = true; break;
        case CMD_PLOT_ROOT: m_root_ready = true; break;
        case CMD_PLOT_OVERFLOW_SAMPLE: m_overflow_ready=true;break;
        case CMD_GRID: m_grid_ready = true; break;
        case CMD_LIST_VARS: m_vars_ready = true; break;
        case CMD_PURGE_VAR: m_purge_ready = true; break;
        case CMD_RESET: m_reset_ready = true; break;
        default: break;
        }
        m_busy = false;
        taskEXIT_CRITICAL();
        if(m_park_requested) break;
    }

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
    if (m_vars_dirty) {
        saveVarsToDisk();
    }

    if(m_park_requested && m_ctx){
        for(unsigned i=0;i<CALC_PLOT_SLOTS;++i)
            new(m_park_expr+i*sizeof(giac::gen)) giac::gen(plot_expressions[i]);
        m_parked=true;
        contextptr=nullptr;
        return;
    }
    for (giac::gen &expr : plot_expressions) expr = giac::undef;
    giac::context *old_ctx = static_cast<giac::context *>(m_ctx);
    contextptr = NULL;
    delete old_ctx;
    m_ctx = NULL;
}

static bool gridInt(const giac::gen &cell) {
    return cell.type == giac::_INT_ && !cell.subtype &&
           cell.val >= -2147483647; // writeGridInt negates the signed magnitude
}

// ARM926 has no integer divider. ARM -O2 turns division by constant
// ten into a multiply-high and shift; Thumb -Os called two helpers/digit.
static char * __attribute__((target("arm"), optimize("O2")))
writeGridInt(char *dst, int n) {
    if (n < 0) { *dst++ = '-'; n = -n; }
    unsigned value = (unsigned)n;
    char rev[9]; // ten digits including the final leading digit
    unsigned used = 0;
    while (value >= 10U) {
        unsigned q = value / 10U;
        rev[used++] = (char)('0' + value - q*10U);
        value = q;
    }
    *dst++ = (char)('0' + value);
    while (used) *dst++ = rev[--used];
    return dst;
}

#include "CalcExactText.h"

// Plain int32 scalars and rows have no format-dependent syntax in
// the normal decimal mode. For h <= 8, 16^h < 10^(h+2): 0x plus
// the hex digits is never shorter. No second print of a long row.
// Stop formatting beyond the 96-byte storage budget but still check
// every cell: a special subtype or a matrix must take its own route.
static bool simpleRow(const giac::gen &v, giac::context *ctx, char *out) {
    // Caller reserves at least 96 + comma + 11 digits incl. sign + ] + NUL.
    if (gridInt(v)) {
        *writeGridInt(out, v.val) = 0;
        return true;
    }
    if (v.type != giac::_VECT || v.subtype || v._VECTptr->size() > 128 ||
        giac::calc_mode(ctx)) return false;
    char *p = out;
    *p++ = '[';
    for (const auto &x : *v._VECTptr) {
        if (!gridInt(x)) return false;
        if (p - out > 96) continue;
        if (p != out+1) *p++ = ',';
        p = writeGridInt(p, x.val);
    }
    *p++ = ']';
    *p = 0;
    return true;
}

static bool sessionOnly(const char *name, const giac::gen &v, giac::context *ctx,
                        const std::string *preview);

// Classify the stored gen directly. Symbolic algebra (including unevaluated
// constants) is an expression, while native exact fractions and complex
// numbers belong to Numbers. Never evaluate a user program to classify it.
static CalcVarKind storedVarKind(const giac::gen &v) {
    if(v.type<=giac::_CPLX || v.type==giac::_FLOAT_)return VAR_NUMBER;
    if(v.type==giac::_FRAC){
        const auto &f=*v._FRACptr;
        if(f.num.type<=giac::_CPLX && f.den.type<=giac::_CPLX)return VAR_NUMBER;
    }
    if(v.type==giac::_FUNC || (v.type==giac::_SYMB && v._SYMBptr->sommet==giac::at_program))
        return VAR_FUNCTION;
    if(v.type==giac::_VECT)
        return giac::ckmatrix(*v._VECTptr)?VAR_MATRIX:VAR_LIST;
    return VAR_EXPRESSION;
}

void CalcEngine::runListVarsJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    memset(&m_vars_res, 0, sizeof(m_vars_res));

    if (ctx != NULL && ctx->tabptr != NULL) {
        for (giac::sym_tab::const_iterator it = ctx->tabptr->begin();
             it != ctx->tabptr->end(); ++it) {
            const char *nm = it->first;
            if (nm == NULL || nm[0] == '\0' || nm[0] == '_' || nm[0] == '$') {
                continue;
            }
            const CalcVarKind kind=storedVarKind(it->second);
            if(m_req_slot!=VAR_ALL&&m_req_slot!=kind)continue;
            if (m_vars_res.count == CALC_VAR_MAX) {
                m_vars_res.items[0].more = true;
                break;
            }
            CalcVarItem *item = &m_vars_res.items[m_vars_res.count++];
            item->kind=kind;
            strncpy(item->name, nm, sizeof(item->name) - 1U);
            item->name[sizeof(item->name) - 1U] = '\0';
            item->truncated_name = strlen(nm) >= sizeof(item->name);
            if (item->truncated_name)
                memcpy(item->name + sizeof(item->name) - 4, "...", 4);

            const bool big = giac::taille(it->second, 128) > 128;
            char row[110];
            if (!big && !giac::integer_format(ctx) && simpleRow(it->second, ctx, row)) {
                calcNormalizeMathUtf8(row, item->preview, sizeof(item->preview));
                if (!varsReadFailed() && !gridName(nm) && strcmp(nm, "ans"))
                    item->session_only = strlen(row) > 96U || strlen(nm) >= CALC_EXPR_MAX;
                continue;
            }
            std::string s;
            if (big) {
                strncpy(item->preview, "<large>", sizeof(item->preview) - 1U);
            } else {
                s = formatGiacSafe(it->second, ctx);
                sanitizeText(s, item->preview, sizeof(item->preview));
            }
            // The preview may be clipped, or wider than the actual hex snapshot.
            if (!varsReadFailed())
                item->session_only = sessionOnly(nm, it->second, ctx, big ? nullptr : &s);
        }
    }

}

void CalcEngine::runPurgeVarJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    if (ctx != NULL && m_req_expr[0] != '\0') {
        (void)giac::_purge(giac::identificateur(m_req_expr), ctx);
        m_vars_dirty = true;
    }
}

// Preflight the entire literal. Even a late formula, non-decimal base,
// longer integer or irregular row must go to Giac without first building
// (and freeing) a partial vector of large integers.
static bool snapshotNumber(const char *&p, bool real, bool &hasDecimal) {
    const char *start = p;
    if (*p == '-') ++p;
    if (*p < '0' || *p > '9' || (*p == '0' && p[1] >= '0' && p[1] <= '9')) return false;
    const char *digits = p;
    do { ++p; } while (*p >= '0' && *p <= '9');
    if (*p == '.') {
        if (!real || p - digits > 9) return false;
        ++p;
        if (*p < '0' || *p > '9') return false;
        hasDecimal = true;
        do { ++p; } while (*p >= '0' && *p <= '9');
        // Preserve the normal parser's handling of signed zero.
        if (*start == '-' && *digits == '0') {
            const char *q = digits + 2;
            while (q < p && *q == '0') ++q;
            if (q == p) return false;
        }
    }
    return p - start <= 25;
}

static bool numberGridShape(const char *p, bool matrix, unsigned &rows, unsigned &cols,
                            bool real, bool &hasDecimal) {
    if (*p++ != '[') return false;
    rows = cols = 0;
    do {
        if (matrix && *p++ != '[') return false;
        unsigned width = 0;
        do {
            if (!snapshotNumber(p, real, hasDecimal) || ++width > (matrix ? 5U : 24U)) return false;
        } while (*p == ',' && (++p, true));
        if (*p++ != ']' || ++rows > 5 || (cols && cols != width)) return false;
        cols = width;
        if (!matrix) return !*p;
    } while (*p == ',' && (++p, true));
    return *p == ']' && !p[1];
}

enum class GridDecode { Generic, Ready, NoMemory };

// The first nine places are already in n. A 25-character field fits in
// three 28-bit limbs. (2^28-1)*10+9 fits an unsigned 32-bit intermediate.
// Preserve the capacity of the old reader (see allocation below).
static __attribute__((noinline)) GridDecode readWideGrid(const char *&p, int n,
                                                          bool neg, giac::gen &cell, bool fromLexer) {
    static_assert(MP_DIGIT_BIT == 28 && sizeof(mp_digit) == 4, "HP39 bignum ABI");
    mp_digit digits[3] = {(unsigned)n & MP_MASK, (unsigned)n >> 28, 0};
    do {
        mp_digit carry = (unsigned)(*p++ - '0');
        for (unsigned i = 0; i < 3; ++i) {
            const mp_digit d = digits[i] * 10U + carry;
            digits[i] = d & MP_MASK;
            carry = d >> 28;
        }
        if (carry) return GridDecode::Generic;
    } while (*p >= '0' && *p <= '9');
    if (!digits[2] && digits[1] < 8U) {
        const int v = int(digits[0] + (digits[1] << 28));
        cell = giac::gen(neg ? -v : v);
        return GridDecode::Ready;
    }
    // mp_init and mp_init_size leave dp null on failure; mp_clear accepts it.
    // Do not retry a failed allocation with a larger lexer and AST.
    // The prior Grid codec used 64 limbs. In contrast the general
    // parser used the default 32 when negating a ZINT or parsing a
    // magnitude above INT64_MAX (bit 7 of the third 28-bit limb).
    // Preserve both contracts so a restart cannot increase standing RAM.
    const bool compact = fromLexer && (neg || digits[2] >= 128U);
    auto *value = compact ? new (std::nothrow) giac::ref_mpz_t()
                          : new (std::nothrow) giac::ref_mpz_t(size_t(84));
    if (!value || !value->z.dp || value->z.alloc < 3) {
        delete value;
        return GridDecode::NoMemory;
    }
    mp_int &z = value->z;
    z.used = digits[2] ? 3 : 2;
    z.sign = neg ? MP_NEG : MP_ZPOS;
    for (int i = 0; i < z.used; ++i) z.dp[i] = digits[i];
    cell = giac::gen(value); // ownership passes to gen
    return GridDecode::Ready;
}

// Only after a full literal preflight. Preserve the parser's exact INT
// vs DOUBLE distinction: 1 and 1.0 remain different. On this HP build
// chartab2gen reads the unsigned decimal with strtod, applies gen's
// low-bit packing, then handles unary minus; no expression or exponent
// is interpreted here. Wider integers keep their checked reserve path.
static GridDecode readSnapshotNumber(const char *&p, giac::gen &cell, bool fromLexer) {
    const bool neg = *p == '-';
    if (neg) ++p;
    const char *start = p;
    int n = 0;
    do {
        if (n > 99999999) return readWideGrid(p, n, neg, cell, fromLexer);
        n = n * 10 + (*p++ - '0');
    } while (*p >= '0' && *p <= '9');
    if (*p == '.') {
        char *end;
        const double d = strtod(start, &end);
        if ((*end && *end != ',' && *end != ']') ||
            !std::isfinite(d) || (d == 0 && neg)) return GridDecode::Generic;
        if (!d)
            for (auto q = start; q != end; ++q)
                if (*q >= '1' && *q <= '9') return GridDecode::Generic;
        p = end;
        cell = giac::gen(neg ? -d : d);
    } else cell = giac::gen(neg ? -n : n);
    return GridDecode::Ready;
}

static GridDecode parseNumberGrid(const char *p, bool matrix, giac::gen &out, bool real) {
    unsigned rows, cols;
    bool hasDecimal = false;
    if (!numberGridShape(p, matrix, rows, cols, real, hasDecimal)) return GridDecode::Generic;
    giac::vecteur outer(matrix ? rows : 0);
    if (matrix) ++p;
    for (unsigned r = 0; r < rows; ++r) {
        if (r) ++p; // comma between rows
        giac::vecteur cells(cols);
        for (auto &cell : cells) {
            ++p; // '[' for the first cell, ',' for subsequent cells
            const auto status = readSnapshotNumber(p, cell, hasDecimal);
            if (status != GridDecode::Ready) return status;
        }
        if (!matrix) {
            out = giac::gen(cells);
            return GridDecode::Ready;
        }
        outer[r] = giac::gen(cells);
        ++p; // ']'
    }
    out = giac::gen(outer);
    return GridDecode::Ready;
}

static uint8_t gridSize(const giac::gen &value, bool matrix) {
    if (value.type != giac::_VECT) return 255;
    const auto &rows = *value._VECTptr;
    if (rows.empty() || rows.size() > (matrix ? 5U : 24U)) return 255;
    unsigned cols = 0;
    for (const auto &row : rows) {
        if (!matrix) {
            if (row.type == giac::_VECT) return 255;
            continue;
        }
        if (row.type != giac::_VECT) return 255;
        const auto &cells = *row._VECTptr;
        if (cells.empty() || cells.size() > 5 || (cols && cols != cells.size())) return 255;
        cols = cells.size();
        for (const auto &v : cells) if (v.type == giac::_VECT) return 255;
    }
    return matrix ? 8 * rows.size() + cols : rows.size();
}

// Match the keypad's scalar syntax. Reject separators, unmatched parentheses
// and arbitrary calls before constructing a single vector for Giac.
static bool gridCellValid(const char *s) {
    if (strstr(s, "/*") || strstr(s, "*/") || strstr(s, "//")) return false;
    int depth = 0;
    for (const char *p = s; *p; ++p) {
        if (isalpha((unsigned char)*p)) {
            const char *name = p;
            while (isalnum((unsigned char)p[1])) ++p;
            if (p[1] == '(' && (p-name != 3 || strncmp(name, "sqrt", 4))) return false;
        } else if (*p == '(') ++depth;
        else if (*p == ')') { if (--depth < 0) return false; }
        else if (!strchr("0123456789.+-*/^", *p)) return false;
    }
    return depth == 0;
}

// Inverse of parseNumberGrid for its exact decimal subset only. No tagged
// integers, special vector subtypes, alternate bases or CAS expressions.
// At most 84 bits: up to 26 decimal places, one sign and NUL.
// mp_toradix uses a private four-limb stack copy on this target.
static bool printGridWide(const giac::gen &x, char (&tmp)[28]) {
    if (x.type != giac::_ZINT || x.subtype) return false;
    mp_int *z = x._ZINTptr;
    return z && z->dp && z->used > 0 && z->used <= 3 && z->used <= z->alloc &&
           mp_toradix(z, tmp, 10) == MP_OKAY;
}

// Reserve four bytes for a separator, the final two brackets and NUL.
// A conservative miss leaves the normal decimal/hex fallback in charge.
static bool appendGridInt(const giac::gen &x, char *&dst, const char *end) {
    if (end - dst < 15) return false;
    if (gridInt(x)) dst = writeGridInt(dst, x.val);
    else {
        char field[28];
        if (!printGridWide(x, field)) return false;
        const size_t n = strlen(field);
        if (size_t(end - dst) < n + 4) return false;
        memcpy(dst, field, n);
        dst += n;
    }
    return true;
}

static bool packIntGrid(const giac::gen &v, bool matrix, char *dst) {
    if (v.subtype || gridSize(v, matrix) == 255) return false;
    const char *end = dst + GRID_TEXT_MAX;
    *dst++ = '[';
    bool first = true;
    for (const auto &row : *v._VECTptr) {
        if (!first) *dst++ = ',';
        first = false;
        if (!matrix) {
            if (!appendGridInt(row, dst, end)) return false;
            continue;
        }
        if (row.subtype) return false;
        *dst++ = '[';
        for (const auto &cell : *row._VECTptr) {
            if (!appendGridInt(cell, dst, end)) return false;
            *dst++ = ',';
        }
        dst[-1] = ']';
    }
    *dst++ = ']';
    *dst = 0;
    return true;
}

static void compactExponent(char *e) {
    char *p = e + 1;
    if (*p == '+') ++p;
    else if (*p == '-') { ++e; ++p; }
    while (*p == '0' && p[1]) ++p;
    memmove(e+1, p, strlen(p)+1);
}

// Scalar answers and their F<>D previews only. Never feed this rounded
// text to the CAS context, saved bindings, grid editor or plot sampler.
static std::string displayNumber(const giac::gen &value, giac::context *ctx,
                                 uint8_t digits, bool scientific) {
    if (value.type != giac::_DOUBLE_) return formatGiacSafe(value, ctx);
    const double d = value._DOUBLE_val;
    if (!std::isfinite(d)) return formatGiacSafe(value, ctx);
    const int requested = digits ? digits : giac::decimal_digits(ctx);
    const int n = requested < 1 ? 1 : requested > 13 ? 13 : requested;
    const bool sci = scientific || giac::scientific_format(ctx) == 1;
    if (!d) return sci ? "0e0" : "0.0";
    if (!sci && n >= 9 && d > -1e9 && d < 1e9 && d == int(d))
        return formatGiacSafe(value, ctx);
    char buf[32];
    const int length = snprintf(buf, sizeof(buf), sci ? "%.*e" : "%.*g", sci ? n-1 : n, d);
    if (length <= 0 || size_t(length) >= sizeof(buf)) return formatGiacSafe(value, ctx);
    if (char *e = strchr(buf, 'e')) {
        compactExponent(e);
        if (sci && n>1) {
            char *last = e;
            while (last>buf && last[-1]=='0') --last;
            if (last>buf && last[-1]=='.') --last;
            memmove(last, e, strlen(e)+1);
        }
    }
    return buf;
}

// Output digit preferences are unrelated to the storage precision.
// Edit/persist a scalar with enough digits to reconstruct the *packed*
// Giac double. Keep short decimal input short whenever it round-trips.
static std::string decimalText(const giac::gen &value) {
    double d = value._DOUBLE_val;
    if (!std::isfinite(d)) return "";
    char buf[32];
    // Exactly representable multiples of 1/64 below 2^26 have at
    // most eight integer and six fractional digits. The old %.14g +
    // round-trip probe must produce this same non-exponential spelling.
    // A packed Giac double already has its low tag bits cleared.
    uint64_t raw;
    static_assert(sizeof(raw) == sizeof(d) && std::numeric_limits<double>::is_iec559,
                  "dyadic serialization requires a binary64 double");
    memcpy(&raw, &d, sizeof(raw));
    const unsigned exp = unsigned(raw >> 52) & 2047U;
    if (exp >= 1017 && exp < 1049) {
        const unsigned shift = 1069 - exp; // 52 - unbiased exponent - 6
        if (!(raw & ((uint64_t(1) << shift)-1))) {
            const uint64_t one = uint64_t(1) << 52;
            const uint32_t n = uint32_t(((raw & (one-1)) | one) >> shift);
            char *p = buf;
            if (raw >> 63) *p++ = '-';
            p = writeGridInt(p, int(n >> 6));
            *p++ = '.';
            unsigned fraction = n & 63U;
            do {
                fraction *= 10;
                *p++ = char('0' + (fraction >> 6));
                fraction &= 63U;
            } while (fraction);
            *p = 0;
            return buf;
        }
    }
    static constexpr int precision[] = {14, 13, 15, 12, 16, 17};
    for (int n : precision) {
        int len = snprintf(buf, sizeof(buf), "%.*g", n, d);
        if (len <= 0 || (size_t)len >= sizeof(buf)) continue;
        char *end;
        double parsed = strtod(buf, &end);
        if (*end || giac::gen(parsed)._DOUBLE_val != d) continue;
        if (char *e = strchr(buf, 'e')) {
            // Compact exponents. e-09 -> e-9, e+10 -> e10.
            compactExponent(e);
        } else if (!strchr(buf, '.') && len + 2 < (int)sizeof(buf)) {
            strcpy(buf+len, ".0");
        }
        return buf;
    }
    return "";
}

// Display preferences must not determine the on-disk value or whether an
// integer can be reopened in a 25-character cell. Protect the ambient CAS
// mode across early returns, including failed writes.
struct IntegerFormatGuard {
    int &mode;
    int saved;
    IntegerFormatGuard(giac::context *ctx, int value)
        : mode(giac::integer_format(ctx)), saved(mode) { mode = value; }
    ~IntegerFormatGuard() { mode = saved; }
};

// The display printer deliberately rounds DOUBLE leaves. Look through
// supported tree nodes before reusing its text for a durable binding.
static bool snapshotNeedsDigits(const giac::gen &v, unsigned depth = 0) {
    if (depth >= 24) return true; // do not guess past the bounded walk
    switch (v.type) {
    case giac::_DOUBLE_:
        return std::isfinite(v._DOUBLE_val);
    case giac::_CPLX:
        return snapshotNeedsDigits(v._CPLXptr[0], depth + 1) ||
               snapshotNeedsDigits(v._CPLXptr[1], depth + 1);
    case giac::_VECT:
        for (const auto &item : *v._VECTptr)
            if (snapshotNeedsDigits(item, depth + 1)) return true;
        return false;
    case giac::_SYMB:
        return snapshotNeedsDigits(v._SYMBptr->feuille, depth + 1);
    case giac::_FRAC:
        return snapshotNeedsDigits(v._FRACptr->num, depth + 1) ||
               snapshotNeedsDigits(v._FRACptr->den, depth + 1);
    default:
        return false;
    }
}

// Emit ordinary containers and rectangular complex numbers without display
// rounding, including irregular nested lists and mixed exact/real cells.
// Keep the engine's spelling/subtypes for exact leaves. For unsupported
// approximate objects fail rather than silently writing the display preview.
static bool snapshotAppend(const giac::gen &v, giac::context *ctx,
                           std::string &out, size_t limit, unsigned depth,
                           bool knownPrecise = false) {
    auto add = [&](const std::string &part) {
        if (part.empty() || part.size() > limit - out.size()) return false;
        out += part;
        return true;
    };
    if (depth >= 24) return false;
    if (v.type == giac::_DOUBLE_ && std::isfinite(v._DOUBLE_val))
        return add(decimalText(v));
    // Numeric CAS matrix results are tagged _MATRIX__VECT, not the plain
    // list-of-rows used by the slot editor. Preserve the top-level subtype
    // for ordinary variables; slot snapshots normalize it below to the
    // existing packed numeric array grammar, including old readers.
    if (v.type == giac::_VECT && (!v.subtype || v.subtype == giac::_SET__VECT ||
                                 (depth==0 && v.subtype==giac::_MATRIX__VECT))) {
        const char *prefix=v.subtype==giac::_MATRIX__VECT?"matrix[":v.subtype?"set[":"[";
        if (!add(prefix)) return false;
        bool first = true;
        for (const auto &item : *v._VECTptr) {
            if ((!first && !add(",")) ||
                !snapshotAppend(item, ctx, out, limit, depth + 1)) return false;
            first = false;
        }
        return add("]");
    }
    if (knownPrecise || snapshotNeedsDigits(v, depth)) {
        if (v.type != giac::_CPLX) return false;
        return add("(") && snapshotAppend(v._CPLXptr[0], ctx, out, limit, depth + 1) &&
               add(")+(") && snapshotAppend(v._CPLXptr[1], ctx, out, limit, depth + 1) &&
               add(")*i");
    }
    return add(formatGiacSafe(v, ctx));
}

static std::string snapshotText(const giac::gen &v, giac::context *ctx, bool slot, bool precise) {
    // Slots previously emitted doubles by cell even when display rounding
    // happened to be invisible. Keep that invariant for every shape.
    if (v.type == giac::_DOUBLE_) return decimalText(v);
    if (!precise) return formatGiacSafe(v, ctx);
    std::string out;
    out.reserve(96);
    if (slot && v.type==giac::_VECT && v.subtype==giac::_MATRIX__VECT) {
        giac::gen rows=v;
        rows.subtype=0; // shallow wrapper only; retain each exact packed cell
        return snapshotAppend(rows,ctx,out,GRID_TEXT_MAX-1U,0,true)?out:"";
    }
    return snapshotAppend(v, ctx, out, slot ? GRID_TEXT_MAX - 1U : 96U, 0, true) ? out : "";
}

static bool unpackGrid(CalcGrid &g, const giac::gen &v, giac::context *ctx) {
    uint8_t size = gridSize(v, g.matrix);
    if (size == 255 || giac::taille(v, 512) > 512) return false;
    g.rows = g.matrix ? size/8 : size;
    g.cols = g.matrix ? size%8 : 1;
    IntegerFormatGuard decimal(ctx, 0);
    memset(g.cells, 0, sizeof(g.cells));
    for (int r=0; r<g.rows; ++r) {
        const auto &row = (*v._VECTptr)[r];
        for (int c=0; c<g.cols; ++c) {
            const auto &cell = g.matrix ? (*row._VECTptr)[c] : row;
            char *dest = g.cell(r,c);
            if (gridInt(cell)) {
                *writeGridInt(dest, cell.val) = 0;
                continue;
            }
            char tmp[28];
            if (printGridWide(cell, tmp)) {
                const size_t len = strlen(tmp);
                if (len < sizeof(g.cells[0])) {
                    memcpy(dest, tmp, len + 1);
                    continue;
                }
            }
            if (giac::is_undef(cell) || giac::is_inf(cell)) {
                g.error = GRID_BAD_CELL;
                return false;
            }
            const bool precise = cell.type == giac::_DOUBLE_ || snapshotNeedsDigits(cell);
            // A rounded complex cell would be resubmitted when saving an
            // unrelated edit. Refuse to open it if exact text cannot fit.
            std::string text = precise ? snapshotText(cell, ctx, true, true) : formatGiacSafe(cell, ctx);
            if (text.size() >= sizeof(g.cells[0]) && cell.type != giac::_DOUBLE_) {
                IntegerFormatGuard hex(ctx, 16);
                text = precise ? snapshotText(cell, ctx, true, true) : formatGiacSafe(cell, ctx);
            }
            if (precise && (text.empty() || text.size() >= sizeof(g.cells[0]))) {
                g.error = GRID_TOO_LONG;
                return false;
            }
            bool cut = false;
            calcNormalizeMathUtf8(text.c_str(), dest, sizeof(g.cells[0]), &cut);
            if (cut || !*dest || !gridCellValid(dest)) return false;
        }
    }
    return true;
}

static bool packGrid(CalcGrid &g, char *text, int &count) {
    if (!g.rows || g.rows > (g.matrix ? 5 : 24) || !g.cols || g.cols > (g.matrix ? 5 : 1))
        return false;

    char *p = text;
    *p++ = '[';
    count = 0;
    for (int r=0; r<g.rows; ++r) {
        if (g.matrix) {
            if (r) *p++ = ',';
            *p++ = '[';
        }
        for (int c=0; c<g.cols; ++c) {
            const char *s = g.cell(r,c);
            if (!memchr(s, 0, sizeof(g.cells[0]))) return false;
            if (!*s && !g.matrix) continue;
            if (!*s) s = "0";
            if (!gridCellValid(s)) return false;
            if (g.matrix ? c != 0 : count != 0) *p++ = ',';
            size_t n = strlen(s);
            memcpy(p, s, n);
            p += n;
            ++count;
        }
        if (g.matrix) *p++ = ']';
    }
    *p++ = ']';
    *p = 0;
    return count != 0;
}

static bool canConvertNumber(const giac::gen &g, unsigned depth);
static bool lostDecimal(const giac::gen &exact, const giac::gen &number);

// Read the live binding directly. Never parse printed/rounded grid text,
// evaluate a user function or issue a normal eval that would replace Ans.
static CalcGridError statsValue(const giac::gen &v, giac::context *ctx, double &out) {
    if (v.type == giac::_INT_ && !v.subtype) out = v.val;
    else if (v.type == giac::_DOUBLE_) out = v._DOUBLE_val;
    else if (v.type == giac::_ZINT) {
        // Do not silently collapse adjacent exact, out-of-precision integers.
        const int bits = mp_count_bits(v._ZINTptr);
        if (bits > 53 && (bits > 1024 || mp_cnt_lsb(v._ZINTptr) < bits-53))
            return GRID_PRECISION;
        out = mpz_get_d(*v._ZINTptr);
    } else {
        const bool rational = v.type == giac::_FRAC &&
            (v._FRACptr->num.type == giac::_INT_ || v._FRACptr->num.type == giac::_ZINT) &&
            (v._FRACptr->den.type == giac::_INT_ || v._FRACptr->den.type == giac::_ZINT);
        if (!rational && (v.type == giac::_INT_ || !canConvertNumber(v, 6)))
            return GRID_NOT_REAL;
        const giac::gen f = giac::evalf_double(v, 1, ctx);
        if (f.type != giac::_DOUBLE_) return GRID_NOT_REAL;
        if (lostDecimal(v, f)) return GRID_PRECISION;
        out = f._DOUBLE_val;
    }
    return std::isfinite(out) ? GRID_OK : GRID_NOT_REAL;
}

// Matrix workspace command, also valid when explicitly inserted into Calc.
static bool slotPinv(const char *text,giac::gen &result,giac::context *ctx){
    if(strlen(text)!=8||strncmp(text,"pinv(M",6)||text[6]<'1'||text[6]>'9'||text[7]!=')')return false;
    result=giac::undef;
    if(!ctx->tabptr)return true;
    char name[3]={'M',text[6],0};
    const auto pos=ctx->tabptr->find(name);
    if(pos==ctx->tabptr->end())return true;
    const giac::gen &matrix=pos->second;
    if(!giac::ckmatrix(matrix))return true;
    const unsigned rows=matrix._VECTptr->size(),cols=(*matrix._VECTptr)[0]._VECTptr->size();
    if(!rows||!cols||rows>calc_matrix::limit||cols>calc_matrix::limit)return true;
    double a[5][5]={},out[5][5]={};
    for(unsigned i=0;i<rows;++i)for(unsigned j=0;j<cols;++j)
        if(statsValue((*matrix._VECTptr)[i][j],ctx,a[i][j])!=GRID_OK)return true;
    if(!calc_matrix::inverse(a,rows,cols,out)||giac::ctrl_c||giac::interrupted)return true;
    giac::vecteur v;
    for(unsigned i=0;i<cols;++i){
        giac::vecteur row;
        for(unsigned j=0;j<rows;++j)row.push_back(giac::gen(out[i][j]));
        v.push_back(giac::gen(row,0));
    }
    result=giac::gen(v,giac::_MATRIX__VECT);return true;
}

// A Giac double carries its type in five low bits. For wide dyadics this
// may turn distinct exact samples into one point. Certify both complete
// columns first: correcting only some values can reverse their order.
static bool statsDyadicColumn(const giac::vecteur &values, bool &wide) {
    for (const auto &v : values) {
        if (v.type == giac::_INT_ && !v.subtype) continue;
        if (v.type == giac::_ZINT && mp_count_bits(v._ZINTptr) <= 53) continue;
        if (v.type != giac::_FRAC) return false;
        const auto &n = v._FRACptr->num, &d = v._FRACptr->den;
        if (d.type != giac::_INT_ || d.subtype || d.val <= 1 || (d.val & (d.val-1)))
            return false;
        if (n.type == giac::_INT_ && !n.subtype) continue;
        if (n.type != giac::_ZINT) return false;
        const int bits = mp_count_bits(n._ZINTptr);
        if (!bits || bits > 53) return false;
        if (bits > 48) wide = true;
    }
    return true;
}

void CalcEngine::runStatsJob() {
    auto *ctx = static_cast<giac::context *>(m_ctx);
    auto &tab = *ctx->tabptr;
    CalcGrid &g = m_grid;
    const unsigned y = g.cols;
    double data[2][24];
    bool checked = false, direct = false;
    unsigned count = 0;
    auto stopped = [&]() {
        return m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted;
    };
    // Set only the angle mode used by numeric conversion, and restore it
    // even on a cancelled or rejected entry.
    const int prior_angle = giac::angle_mode(ctx);
    giac::angle_radian(!m_req_deg, ctx);
    for (int column=0; column < (y ? 2 : 1); ++column) {
        g.rows = 0;
        g.cols = column ? y : g.slot+1;
        char name[] = {'L', char('0' + g.cols), 0};
        auto it = tab.find(name);
        if (stopped()) { g.error = GRID_CANCELLED; break; }
        if (it == tab.end() || it->second.subtype || gridSize(it->second, false) == 255) {
            g.error = GRID_BAD_SHAPE;
            break;
        }
        const auto &v = *it->second._VECTptr;
        if (column && v.size() != count) { g.error = GRID_LENGTH; break; }
        count = v.size();
        for (unsigned i=0; i<count; ++i) {
            g.rows = i+1;
            const auto &cell = v[i];
            if (!checked && cell.type == giac::_FRAC) {
                checked = true;
                bool wide = false;
                bool valid = statsDyadicColumn(v, wide);
                if (valid && y && y != g.slot+1u) {
                    char peer[] = {'L', char('0' + (column ? g.slot+1 : y)), 0};
                    auto p = tab.find(peer);
                    valid = p != tab.end() && !p->second.subtype &&
                            gridSize(p->second, false) == count &&
                            statsDyadicColumn(*p->second._VECTptr, wide);
                }
                direct = valid && wide;
            }
            if (direct && cell.type == giac::_FRAC) {
                // Both integers are exact, and this power-of-two shift
                // cannot overflow, underflow or round a nonzero value.
                const auto &f = *cell._FRACptr;
                const double n = f.num.type == giac::_INT_ ? double(f.num.val)
                                                           : mpz_get_d(*f.num._ZINTptr);
                data[column][i] = n / double(f.den.val);
                g.error = GRID_OK;
            } else g.error = statsValue(cell, ctx, data[column][i]);
            if (stopped()) g.error = GRID_CANCELLED;
            if (g.error != GRID_OK) break;
        }
        if (g.error != GRID_OK) break;
    }
    giac::angle_mode(prior_angle, ctx);
    if (g.error != GRID_OK) return;
    CalcStats stats;
    static_assert(sizeof(stats) <= sizeof(g.cells), "use existing worker mailbox");
    if (!calc_stats::summarize(data[0],data[1],count,y,stats)) {
        g.error = GRID_NOT_REAL;
        return;
    }
    if (stopped()) { g.error = GRID_CANCELLED; return; }
    g.cols = y;
    g.rows = count;
    memcpy(g.cells, &stats, sizeof(stats)); // cells aren't aligned for double
}

static bool snapshotValue(const giac::gen &v,giac::context *ctx,bool slot,bool matrix,
                          char (&clean)[GRID_TEXT_MAX],const std::string *preview);
void CalcEngine::runGridJob() {
    auto *ctx = static_cast<giac::context *>(m_ctx);
    CalcGrid &g = m_grid;
    if (m_aborted || m_stop_requested) { g.error = GRID_CANCELLED; return; }
    if (!ctx || !ctx->tabptr || varsReadFailed()) {
        g.error = GRID_RESTORE_FAILED;
        return;
    }
    if (g.cmd == GRID_STATS) { runStatsJob(); return; }
    auto &tab = *ctx->tabptr;
    char name[3];
    g.name(name);
    auto it = tab.find(name);
    bool exists = it != tab.end();
    giac::gen old = exists ? it->second : giac::gen(0);
    if (g.cmd == GRID_READ) {
        if (!exists) {
            memset(g.cells, 0, sizeof(g.cells));
            g.rows = g.cols = g.matrix ? 2 : 1;
        } else if (!unpackGrid(g, old, ctx) && g.error == GRID_OK) g.error = GRID_BAD_SHAPE;
        return;
    }
    if(g.cmd==GRID_PY_READ){
        g.rows=g.cols=0;
        if(!exists)return;
        const unsigned size=gridSize(old,true);
        if(size==255){g.error=GRID_BAD_SHAPE;return;}
        g.rows=size/8;g.cols=size%8;
        for(unsigned r=0;r<g.rows;++r)for(unsigned c=0;c<g.cols;++c){
            const auto &v=(*old._VECTptr)[r][c];
            double x;
            if(v.type==giac::_INT_&&!v.subtype)x=v.val;
            else if(v.type==giac::_DOUBLE_)x=v._DOUBLE_val;
            else if(v.type==giac::_ZINT){
                if(mp_count_bits(v._ZINTptr)>53){g.error=GRID_PRECISION;return;}
                x=mpz_get_d(*v._ZINTptr);
            }else {g.error=GRID_NOT_REAL;return;}
            if(!std::isfinite(x)){g.error=GRID_NOT_REAL;return;}
            memcpy(reinterpret_cast<char*>(g.cells)+sizeof(double)*(r*g.cols+c),&x,sizeof(x));
        }
        return;
    }
    if (g.cmd == GRID_SAVE || g.cmd == GRID_CLEAR || g.cmd >= GRID_PY_PREVIEW) {
        giac::gen value;
        if(g.cmd>=GRID_PY_PREVIEW){
            // Check the actual destination binding again, inside the serialized
            // native worker. A stale review can never overwrite it.
            if(exists){g.error=GRID_OCCUPIED;return;}
            if(!g.rows||!g.cols||g.rows>5||g.cols>5){g.error=GRID_BAD_SHAPE;return;}
            bool rounded=false;giac::vecteur matrix;matrix.reserve(g.rows);
            for(unsigned r=0;r<g.rows;++r){
                giac::vecteur row;row.reserve(g.cols);
                for(unsigned c=0;c<g.cols;++c){
                    double x;memcpy(&x,reinterpret_cast<const char*>(g.cells)+sizeof(double)*(r*g.cols+c),sizeof(x));
                    if(!std::isfinite(x)){g.error=GRID_NOT_REAL;return;}
                    const giac::gen v(x);
                    const double y=v._DOUBLE_val;
                    if(v.type!=giac::_DOUBLE_||!std::isfinite(y)||(x!=0&&y==0)||
                       (x==0&&std::signbit(x)!=std::signbit(y))){g.error=GRID_PRECISION;return;}
                    if(y!=x){
                        if(g.cmd==GRID_PY_WRITE){g.error=GRID_PRECISION;return;}
                        rounded=true;
                        memcpy(reinterpret_cast<char*>(g.cells)+sizeof(double)*(r*g.cols+c),&y,sizeof(y));
                    }
                    row.push_back(v);
                }
                matrix.push_back(giac::gen(row,0));
            }
            // Same untagged vector of rows produced by parseNumberGrid.
            value=giac::gen(matrix);
            char clean[GRID_TEXT_MAX];
            if(!snapshotValue(value,ctx,true,true,clean,nullptr)){g.error=GRID_SLOT_LIMIT;return;}
            if(g.cmd==GRID_PY_PREVIEW){g.sizes[0]=rounded;return;}
        }else if (g.cmd == GRID_SAVE) {
            // Includes row brackets and delimiters. Enforce the smaller
            // snapshot limit after evaluation, when expressions may shrink.
            char literal[sizeof(g.cells) + 12];
            int count;
            if (!packGrid(g, literal, count)) { g.error = GRID_BAD_CELL; return; }
            const auto result = parseNumberGrid(literal, g.matrix, value, false);
            if (result == GridDecode::NoMemory) { g.error = GRID_NO_MEMORY; return; }
            if (result == GridDecode::Generic) {
                giac::angle_radian(!m_req_deg, ctx);
                giac::approx_mode(false, ctx);
                giac::first_error_line(0, ctx);
                giac::gen parsed(literal, ctx);
                if (giac::first_error_line(ctx) || giac::is_undef(parsed)) {
                    g.error = GRID_BAD_CELL;
                    return;
                }
                value = giac::eval(parsed, 1, ctx);
            }
            if (gridSize(value, g.matrix) != (g.matrix ? g.rows * 8 + g.cols : count)) {
                g.error = GRID_BAD_CELL;
                return;
            }
            if (!unpackGrid(g, value, ctx)) {
                if (g.error == GRID_OK) g.error = GRID_TOO_LONG;
                return;
            }
        }
        if (m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted) {
            g.error = GRID_CANCELLED;
            return;
        }
        // Keep the previous binding until the checksummed snapshot commits.
        // Never put a stack-local name into sym_tab (borrowed keys).
        giac::gen id = giac::find_or_make_symbol(std::string(name), false, ctx);
        if (id.type != giac::_IDNT) { g.error = GRID_BAD_SHAPE; return; }
        bool dirty = m_vars_dirty;
        if (g.cmd == GRID_CLEAR) tab.erase(name);
        else giac::sto(value, id, ctx);
        m_vars_dirty = true;
        g.error = saveVarsToDisk(true);
        if (g.error != GRID_OK) {
            if (exists) giac::sto(old, id, ctx);
            else tab.erase(name);
            m_vars_dirty = dirty;
            return;
        }
    }
    for (int i=0; i<9; ++i) {
        name[1] = '1' + i;
        auto entry = tab.find(name);
        g.sizes[i] = entry == tab.end() ? 0 : gridSize(entry->second, g.matrix);
    }
}

// A fresh context is not published to the UI until restoration completes.
// Never expose a parsed prefix as a complete catalog or save it over the file.
static bool restoreVariables(giac::context *ctx, char *buf, size_t bytes,
                             const volatile bool &stop) {
    if (memchr(buf, 0, bytes)) return false;
    int ordinary = 0, slots = 0;
    for (char *p = buf; *p; ) {
        if (stop) return false;
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = 0;
            if (nl > p && nl[-1] == '\r') nl[-1] = 0;
        }
        char *tab = strchr(p, '\t');
        if (!tab || tab == p || !tab[1] || strchr(tab+1, '\t') || strchr(p, '\r'))
            return false;
        *tab = 0;
        const char *name = p, *expr = tab + 1;
        const bool slot = gridName(name);
        if (*name == '_' || *name == '$' || !strcmp(name, "ans") ||
            strlen(name) >= CALC_EXPR_MAX || strlen(expr) >= (slot ? GRID_TEXT_MAX : CALC_EXPR_MAX) ||
            (slot ? ++slots > 18 : ++ordinary > CALC_VAR_MAX) ||
            ctx->tabptr->find(name) != ctx->tabptr->end()) return false;

        // sym_tab borrows keys. Intern the name before freeing the payload.
        giac::gen id = giac::find_or_make_symbol(std::string(name), false, ctx);
        if (id.type != giac::_IDNT) return false;
        giac::first_error_line(0, ctx);
        giac::gen value;
        // Ordinary plain vectors use the same grammar as saved M/L slots.
        // Never reinterpret a slot with the wrong shape as a different slot.
        const bool taggedMatrix=!strncmp(expr,"matrix[",7);
        const bool matrix = slot ? name[0] == 'M' : taggedMatrix || expr[1] == '[';
        // Only restore from the fresh, default numeric context. The grid
        // editor still sends decimal input to its existing validation path.
#if defined(HAVE_LIBMPFR) || defined(__FAST_MATH__)
        constexpr bool real = false;
#else
        const bool real = !giac::calc_mode(ctx) && !giac::xcas_mode(ctx) &&
                          !giac::python_compat(ctx) && !giac::integer_format(ctx);
#endif
        GridDecode decoded = GridDecode::Generic;
        if (*expr == '[') decoded = parseNumberGrid(expr, matrix, value, real);
        else if (taggedMatrix && matrix) {
            decoded=parseNumberGrid(expr+6,true,value,real);
            if(decoded==GridDecode::Ready)value.subtype=giac::_MATRIX__VECT;
        } else if (real && !slot) {
            const char *end = expr;
            bool hasDecimal = false;
            if (snapshotNumber(end, true, hasDecimal) && !*end) {
                const char *p = expr;
                decoded = readSnapshotNumber(p, value, true);
            }
        }
        if (decoded == GridDecode::NoMemory) return false;
        if (decoded == GridDecode::Generic) {
            giac::gen parsed(expr, ctx);
            if (stop || giac::first_error_line(ctx) || giac::is_undef(parsed)) return false;
            value = giac::eval(parsed, 1, ctx);
        }
        if (stop || giac::is_undef(value)) return false;
        giac::sto(value, id, ctx);
        if (ctx->tabptr->find(name) == ctx->tabptr->end()) return false;
        if (!nl) break;
        p = nl + 1;
    }
    return true;
}

void CalcEngine::loadVarsFromDisk() {
    auto *ctx = static_cast<giac::context *>(m_ctx);
    m_snapshot = Snapshot::ReadFailed;
    if (!ctx || !ctx->tabptr || !SystemFSIsMounted()) return;

    FIL file{};
    char *buf = nullptr;
    size_t bytes = 0;
    const auto status = calcStorageLoad(&file, CALC_VARS_FILES, buf, CALC_VARS_FILE_MAX, bytes);
    const bool failed = status == CalcLoadStatus::Failed ||
        (status == CalcLoadStatus::Loaded && !restoreVariables(ctx, buf, bytes, m_stop_requested));
    if (failed) ctx->tabptr->clear();
    else m_snapshot = Snapshot::Ready;
    free(buf);
}

static bool writableName(const char *name) {
    return name && *name && *name != '_' && *name != '$' && strcmp(name, "ans") != 0;
}

// One serialization decision for the on-demand catalog and the real
// snapshot. Only a successful save can certify storage or whole-file limits.
// An optional preview is the *unclipped* decimal spelling in this context.
static bool snapshotValue(const giac::gen &v, giac::context *ctx, bool slot, bool matrix,
                          char (&clean)[GRID_TEXT_MAX], const std::string *preview) {
    if (!slot && gridInt(v)) {
        *writeGridInt(clean, v.val) = 0;
        return true;
    }
    if (v.type == giac::_VECT && packIntGrid(v, matrix, clean) &&
        (slot || strlen(clean) <= 96)) return true;
    const int tree = slot ? 512 : 128;
    if (giac::is_undef(v) || (!preview && giac::taille(v, tree) > tree)) return false;

    if (!slot && v.type == giac::_VECT && !v.subtype && !matrix) {
        if (simpleRow(v, ctx, clean)) return strlen(clean) <= 96U;
        // Brackets, commas and a lower bound on the digits in either
        // decimal or hexadecimal. Other cell types still go through Giac.
        unsigned width = v._VECTptr->size() + 1U;
        for (const auto &x : *v._VECTptr) {
            if (gridInt(x)) ++width;
            else if (x.type == giac::_ZINT && !x.subtype)
                width += (mp_count_bits(x._ZINTptr) + 3U) / 4U;
            else { width = 0; break; }
        }
        if (width > 96U) return false;
    }
    const size_t limit = slot ? GRID_TEXT_MAX - 1U : 96U;
    auto normalize = [&](const std::string &s) {
        if (s.empty() || s.size() > limit) return false;
        bool cut = false;
        calcNormalizeMathUtf8(s.c_str(), clean, sizeof(clean), &cut);
        return !cut && *clean && (slot || strlen(clean) <= 96U);
    };

    // Giac prints ordinary large integers in decimal or as [-]0x... .
    // A 377-bit unsigned magnitude needs 95 hex digits as well as the
    // prefix; a 373-bit negative one needs 94 plus sign and prefix.
    // Below that limit skip decimal only when 2^319 > 10^96 or
    // 2^316 > 10^95 proves the magnitude cannot fit in that base.
    if (!slot && v.type == giac::_FRAC && !v.subtype) {
        // A reduced integer fraction spells out both operands. Even
        // discarding the sign and every base prefix, decimal and hex
        // need >= ceil(bits / 4) digits for each nonzero magnitude.
        auto digits = [](const giac::gen &n) {
            if (n.subtype) return 0;
            if (n.type == giac::_INT_) return int(n.val != 0);
            return n.type == giac::_ZINT ? (mp_count_bits(n._ZINTptr) + 3) / 4 : 0;
        };
        const int a = digits(v._FRACptr->num), b = digits(v._FRACptr->den);
        if (a && b && a + b + 1 > 96) return false;
    }
    if (!slot && v.type == giac::_ZINT && !v.subtype) {
        const mp_int *z = v._ZINTptr;
        const bool neg = z->sign == MP_NEG;
        const int bits = mp_count_bits(v._ZINTptr);
        if (bits > (neg ? 372 : 376)) return false;
        if (bits >= (neg ? 317 : 320)) {
            IntegerFormatGuard hex(ctx, 16);
            return normalize(snapshotText(v, ctx, false, false));
        }
    }
    const bool precise = v.type != giac::_DOUBLE_ && snapshotNeedsDigits(v);
    std::string printed;
    if (!preview || precise) {
        printed = snapshotText(v, ctx, slot, precise);
        preview = &printed;
    }
    if (!preview->empty() && preview->size() <= limit) return normalize(*preview);
    if (v.type == giac::_DOUBLE_) return false;
    IntegerFormatGuard hex(ctx, 16);
    return normalize(snapshotText(v, ctx, slot, precise));
}

static bool sessionOnly(const char *name, const giac::gen &v, giac::context *ctx,
                        const std::string *preview) {
    // Slots use a larger, all-or-nothing transaction; do not mark them
    // as individually omitted. The first 24 displayed names cannot have
    // 24 *earlier* ordinary names, even with M/L slots mixed in.
    if (!writableName(name) || gridName(name)) return false;
    if (strlen(name) >= CALC_EXPR_MAX) return true;
    // A finite normal binary64 needs at most 17 significant decimal
    // digits and a bounded exponent. It cannot breach 96 bytes. This
    // is a size hint, not a prediction of I/O or allocation success.
    if (v.type == giac::_DOUBLE_) {
        const double x = v._DOUBLE_val;
        if (x == 0 || std::isnormal(x)) return false;
    }
    // A plain stored integer fitting in the hex limit needs no preview
    // conversion. U+2212 modes still verify the raw UTF-8 width.
    if (v.type == giac::_ZINT && !v.subtype && !giac::calc_mode(ctx))
        return mp_count_bits(v._ZINTptr) > (v._ZINTptr->sign == MP_NEG ? 372 : 376);
    char clean[GRID_TEXT_MAX];
    const bool matrix = v.type == giac::_VECT && !v._VECTptr->empty() &&
                        v._VECTptr->front().type == giac::_VECT;
    if (giac::integer_format(ctx) || v.type == giac::_DOUBLE_) preview = nullptr;
    IntegerFormatGuard decimal(ctx, 0);
    return !snapshotValue(v, ctx, false, matrix, clean, preview);
}

// Revisit the last verified snapshot only if the normal pass omitted
// an ordinary binding. Keep its previous spelling, not its display value.
struct PriorOrdinaryVars {
    struct Record { const char *name; char *text; };
    Record rows[CALC_VAR_MAX];
    unsigned count = 0, oldCount = 0, used = 0;
    size_t scanned = 0;
    char chunk[256], line[GRID_TEXT_MAX + 8];
    const char *previous = nullptr;
    const giac::sym_tab &bindings;
    const char *const provisional;
    const size_t provisionalSize;
    const uint16_t (&slotOffsets)[18];
    bool ok = true, identical = true, bytesMatch = true;
    uint32_t sameSlots = 0;

    PriorOrdinaryVars(const giac::sym_tab &b, const char *buf, size_t len, const uint16_t (&slots)[18])
        : bindings(b), provisional(buf), provisionalSize(len), slotOffsets(slots) {}
    ~PriorOrdinaryVars() { reset(); }

    static unsigned slotIndex(const char *name) {
        return (*name == 'M' ? 9U : 0U) + unsigned(name[1] - '1');
    }
    void reset() {
        while (count) free(rows[--count].text);
        oldCount = used = sameSlots = 0;
        scanned = 0;
        previous = nullptr;
        ok = identical = bytesMatch = true;
    }
    void record(bool lf) {
        ++oldCount;
        if (!lf) identical = false;
        if (lf && used && line[used - 1] == '\r') {
            --used;
            identical = false;
        }
        line[used] = 0;
        char *tab = strchr(line, '\t');
        if (!tab || tab == line || !tab[1] || strchr(tab+1, '\t') || strchr(line, '\r')) {
            ok = false;
            return;
        }
        *tab = 0;
        const auto binding = writableName(line) ? bindings.find(line) : bindings.end();
        if (binding == bindings.end()) { identical = false; return; }
        const char *name = binding->first;
        if (previous && strcmp(name, previous) <= 0) identical = false;
        previous = name;
        const size_t bytes = used - size_t(tab+1 - line);
        if (gridName(name)) {
            const unsigned slot = slotIndex(name);
            const char *p = provisional + slotOffsets[slot];
            // Every currently bound slot already has its own provisional row.
            // Slots are deterministic and never use an old-record fallback.
            if (size_t(strchr(p, '\n') - p) == bytes + 3 &&
                !memcmp(p + 3, tab + 1, bytes)) sameSlots |= 1u << slot;
            return;
        }
        if (count >= CALC_VAR_MAX || bytes >= CALC_EXPR_MAX) { ok = false; return; }
        char *text = (char *)malloc(bytes + 1);
        if (!text) { ok = false; return; }
        memcpy(text, tab + 1, bytes + 1);
        rows[count++] = {name, text};
    }
    bool sort() {
        if (used && ok) record(false);
        if (!ok) return false;
        // There are at most 24 ordinary bindings, normally already ordered.
        for (unsigned i = 1; i < count; ++i) {
            const Record r = rows[i];
            unsigned j = i;
            while (j && strcmp(r.name, rows[j-1].name) < 0) {
                rows[j] = rows[j-1];
                --j;
            }
            rows[j] = r;
        }
        for (unsigned i = 1; i < count; ++i)
            if (rows[i-1].name == rows[i].name) return false;
        return true;
    }
    void consume(const char *data, size_t size) {
        if (!data) { reset(); return; } // CRC fallback starts a new candidate
        if (bytesMatch && (size > provisionalSize - scanned ||
                           memcmp(provisional + scanned, data, size))) bytesMatch = false;
        scanned += size;
        if (memchr(data, 0, size)) { ok = false; return; }
        while (size && ok) {
            const char *lf = static_cast<const char *>(memchr(data, '\n', size));
            const size_t bytes = lf ? size_t(lf - data) : size;
            if (bytes >= sizeof(line) - used) { ok = false; return; }
            memcpy(line + used, data, bytes);
            used += bytes;
            if (!lf) break;
            record(true);
            used = 0;
            data = lf + 1;
            size -= bytes + 1;
        }
    }
    const char *find(const char *name) const {
        unsigned first = 0, end = count;
        while (first < end) {
            const unsigned mid = (first + end) / 2;
            const int order = strcmp(name, rows[mid].name);
            if (!order) return rows[mid].text;
            if (order < 0) end = mid;
            else first = mid + 1;
        }
        return nullptr;
    }
};

CalcGridError CalcEngine::saveVarsToDisk(bool grid_commit) {
    auto *ctx = static_cast<giac::context *>(m_ctx);
    if (varsReadFailed()) return GRID_RESTORE_FAILED;
    if (!ctx || !ctx->tabptr || !SystemFSIsMounted()) return GRID_IO;

    // Ordinary bindings keep their original 4 KiB budget. Reserve up to
    // 436 B per present slot, not 4 KiB when there are no ordinary names.
    size_t ordinary = 0, slots = 0;
    bool slotsArePrefix = true;
    for (const auto &entry : *ctx->tabptr) {
        if (!writableName(entry.first)) continue;
        if (gridName(entry.first)) {
            slots += GRID_TEXT_MAX + 4;
            if (ordinary) slotsArePrefix = false;
        }
        else if (ordinary < 4096U) ordinary += strlen(entry.first) + 98;
    }
    const size_t capacity = slots + (ordinary > 4096U ? 4096U : ordinary);
    char *buf = (char *)malloc(capacity + 1);
    if (!buf) return GRID_NO_MEMORY;

    size_t pos = 0;
    bool omitted = false;
    IntegerFormatGuard decimal(ctx, 0);
    uint16_t offsets[18]{};
    size_t slotEnd = 0;
    bool identical = false;
    const auto serialize = [&](const PriorOrdinaryVars *previous) {
        // When all slots precede all ordinary names, no prior name can
        // insert between slots. Their first pass bytes are already final.
        // For mixed ordering (e.g. an uppercase ordinary name), retain
        // the normal full merge and reserialize in symbol-table order.
        const bool reuseSlots = previous && slotsArePrefix;
        pos = reuseSlots ? slotEnd : 0;
        unsigned saved = 0, records = 0, pending = previous ? previous->count : 0;
        identical = previous && previous->identical;
        for (const auto &entry : *ctx->tabptr) {
            const char *nm = entry.first;
            if (!writableName(nm)) continue;
            const bool slot = gridName(nm);
            if (slot && reuseSlots) {
                if (!(previous->sameSlots & (1u << PriorOrdinaryVars::slotIndex(nm))))
                    identical = false;
                ++records;
                continue;
            }
            const char *prior = !slot && previous ? previous->find(nm) : nullptr;
            if (prior) --pending;
            if (!slot && !prior && (saved + pending >= CALC_VAR_MAX || strlen(nm) >= CALC_EXPR_MAX)) {
                omitted = true;
                continue;
            }
            char clean[GRID_TEXT_MAX];
            const giac::gen &v = entry.second;
            const bool matrix = slot ? *nm == 'M' : v.type == giac::_VECT &&
                !v._VECTptr->empty() && v._VECTptr->front().type == giac::_VECT;
            const char *text = clean;
            if (!snapshotValue(v, ctx, slot, matrix, clean, nullptr)) {
                // Never erase a durable slot while committing another slot.
                if (slot) return GRID_SLOT_LIMIT;
                omitted = true;
                if (!prior) continue;
                text = prior;
            }
            const size_t key = strlen(nm), length = strlen(text);
            if (key + length + 2 > capacity - pos) return GRID_IO;
            if (slot) {
                const unsigned index = PriorOrdinaryVars::slotIndex(nm);
                if (!previous) offsets[index] = uint16_t(pos);
                else if (!(previous->sameSlots & (1u << index))) identical = false;
            } else if (previous && (!prior || strcmp(prior, text))) identical = false;
            ++records;
            memcpy(buf + pos, nm, key);
            pos += key;
            buf[pos++] = '\t';
            memcpy(buf + pos, text, length);
            pos += length;
            buf[pos++] = '\n';
            if (!slot) ++saved;
            else if (!previous && slotsArePrefix) slotEnd = pos;
        }
        if (previous && records != previous->oldCount) identical = false;
        return GRID_OK;
    };
    CalcGridError error = serialize(nullptr);
    const auto cancelled = [&] {
        return grid_commit && (m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted);
    };
    bool saved = false;
    if (error == GRID_OK && omitted) {
        auto *prior = new (std::nothrow) PriorOrdinaryVars(*ctx->tabptr, buf, pos, offsets);
        if (!prior) error = GRID_NO_MEMORY;
        else {
            FIL file{};
            struct WriteContext {
                PriorOrdinaryVars &prior;
                const decltype(serialize) &serializeRows;
                const decltype(cancelled) &isCancelled;
                CalcGridError &status;
                size_t &len;
                bool &same;
            } write{*prior, serialize, cancelled, error, pos, identical};
            const CalcStorageReader reader{prior->chunk, sizeof(prior->chunk), &write,
                [](void *user, const char *data, size_t size) {
                    static_cast<WriteContext *>(user)->prior.consume(data, size);
                }};
            const auto res = calcStorageRewrite(&file, CALC_VARS_FILES, CALC_VARS_FILE_MAX,
                reader, buf, [](void *user, size_t &size, bool &same) {
                    auto &w = *static_cast<WriteContext *>(user);
                    if (!w.prior.sort()) w.status = GRID_IO;
                    else if (w.prior.count) w.status = w.serializeRows(&w.prior);
                    else w.same = w.prior.bytesMatch && w.prior.scanned == w.len;
                    if (w.status == GRID_OK && w.isCancelled()) w.status = GRID_CANCELLED;
                    size = w.len;
                    same = w.same;
                    return w.status == GRID_OK;
                });
            if (res == CalcRewriteStatus::Saved) saved = true;
            else if (res == CalcRewriteStatus::LegacyOrMissing) {
                const auto result = calcStorageStream(&file, CALC_VARS_FILES, CALC_VARS_FILE_MAX,
                                                      reader);
                if (result == CalcLoadStatus::Failed) error = GRID_IO;
                else if (result == CalcLoadStatus::Loaded) {
                    if (!prior->sort()) error = GRID_IO;
                    else if (prior->count) error = serialize(prior);
                }
            } else if (error == GRID_OK) error = GRID_IO;
            delete prior;
        }
    }
    if (error == GRID_OK && !saved) {
        // Last safe cancellation point: a FatFs sync already in flight must
        // finish and report its actual outcome, not a fictitious rollback.
        if (cancelled()) error = GRID_CANCELLED;
        else {
            FIL file{};
            saved = calcStorageSave(&file, CALC_VARS_FILES, buf, pos, CALC_VARS_FILE_MAX);
            if (!saved) error = GRID_IO;
        }
    }
    if (saved) {
        m_snapshot = omitted ? Snapshot::Partial : Snapshot::Ready;
        m_vars_dirty = false;
    }
    free(buf);
    return error;
}

static std::string expandBareAns(const char *expr) {
    std::string input;
    while (*expr != '\0') {
        if (*expr == '"') {
            const char *start = expr++;
            while (*expr != '\0' && *expr != '"') {
                if (*expr == '\\' && expr[1] != '\0') ++expr;
                ++expr;
            }
            if (*expr == '"') ++expr;
            input.append(start, expr - start);
        } else if (isalnum(static_cast<unsigned char>(*expr)) || *expr == '_') {
            const char *start = expr++;
            while (isalnum(static_cast<unsigned char>(*expr)) || *expr == '_') ++expr;
            input.append(start, expr - start);
            if (expr - start == 3 && memcmp(start, "ans", 3) == 0) {
                const char *next = expr;
                while (isspace(static_cast<unsigned char>(*next))) ++next;
                if (*next != '(') input += "()";
            }
        } else {
            input += *expr++;
        }
    }
    return input;
}

/* Preview only small scalar numeric expressions built from known pure
 * operators. Excluding big integers also bounds the cost of printing. */
static bool canConvertNumber(const giac::gen &g, unsigned depth) {
    if (depth == 0) return false;
    switch (g.type) {
    case giac::_INT_:
        return true;
    case giac::_IDNT:
        return g == giac::cst_pi;
    case giac::_FRAC:
        return canConvertNumber(g._FRACptr->num, depth - 1) &&
               canConvertNumber(g._FRACptr->den, depth - 1);
    case giac::_VECT:
        if (g._VECTptr->size() > 8) return false;
        for (const giac::gen &item : *g._VECTptr) {
            if (!canConvertNumber(item, depth - 1)) return false;
        }
        return true;
    case giac::_SYMB: {
        const giac::unary_function_ptr &op = g._SYMBptr->sommet;
        if (op != giac::at_plus && op != giac::at_prod && op != giac::at_pow &&
            op != giac::at_neg && op != giac::at_inv && op != giac::at_sqrt &&
            op != giac::at_exp && op != giac::at_ln && op != giac::at_sin &&
            op != giac::at_cos && op != giac::at_tan) {
            return false;
        }
        return canConvertNumber(g._SYMBptr->feuille, depth - 1);
    }
    default:
        return false;
    }
}
// A decimal expansion that provably cannot fit need not allocate a string
// and run multi-limb radix division just to discard it. Count at most the
// *hexadecimal* digit floor: even the current low-memory hex fallback is
// then too long. The actual retained value remains the original gen.
static unsigned exactDigitFloor(const giac::gen &x) {
    if (x.subtype) return 0;
    if (x.type==giac::_INT_) return x.val?1U:0U;
    if (x.type!=giac::_ZINT) return 0;
    mp_int *z=x._ZINTptr;
    if (!z || z->used<=0 || z->used>z->alloc || !z->dp || z->used>147) return 0;
    const int bits=mp_count_bits(z);
    return bits>0 && bits<=4096 ? (unsigned(bits)+3U)/4U : 0U;
}
__attribute__((noinline)) static bool cannotFitExact(const giac::gen &g,giac::context *ctx) {
#if defined(HP39) && defined(HAVE_LIBTOMMATH) && defined(MP_28BIT)
    if (g.subtype || giac::MAX_PRINTABLE_ZINT<1300) return false;
    if (g.type==giac::_FRAC) {
        const auto &a=g._FRACptr->num,&b=g._FRACptr->den;
        if (a.type!=giac::_ZINT && b.type!=giac::_ZINT) return false;
    }
    if (
        (giac::integer_format(ctx) && giac::integer_format(ctx)!=10) ||
        giac::calc_mode(ctx) || giac::xcas_mode(ctx) || giac::python_compat(ctx)) return false;
    const giac::gen *power=&g;
    if (g.type==giac::_FRAC) {
        const auto &a=g._FRACptr->num,&b=g._FRACptr->den;
        const unsigned n=exactDigitFloor(a),d=exactDigitFloor(b);
        if (!n || !d || n+d+1U<CALC_OUT_MAX) return false;
        if (a.type!=giac::_INT_ || (a.val!=1 && a.val!=-1)) return true;
        power=&b;
    } else if (g.type!=giac::_ZINT || exactDigitFloor(g)<CALC_OUT_MAX) return false;
    if (power->type!=giac::_ZINT) return false;
    // Preserve shortenExactPower for positive/negative 10^j and 10^(-j).
    // The exponent j equals the trailing binary zero count. Since
    // 2^(3j)<10^j<2^(4j), decline if this could be a decimal power.
    mp_int *z=power->_ZINTptr;
    const int zeros=mp_cnt_lsb(z),bits=mp_count_bits(z);
    return bits<=3*zeros || bits>4*zeros;
#else
    (void)g;(void)ctx;return false;
#endif
}

// Only an exact power of ten can use this shorthand. In particular
// never replace another long integer with rounded, copyable text.
static void shortenExactPower(std::string &text) {
    const char *p = text.c_str();
    const bool negative = *p == '-';
    if (negative) ++p;
    const bool inverse = p[0] == '1' && p[1] == '/';
    if (inverse) p += 2;
    if (*p++ != '1' || !*p) return;
    const size_t exponent = strspn(p, "0");
    if (!exponent || p[exponent]) return;
    char buf[32];
    snprintf(buf, sizeof(buf), inverse ? "%s10^(-%u)" : "%s10^%u",
             negative ? "-" : "", unsigned(exponent));
    text = buf;
}

static bool lostDecimal(const giac::gen &exact, const giac::gen &number) {
    if (number.type != giac::_DOUBLE_) return false;
    const double d = number._DOUBLE_val;
    if (!std::isfinite(d)) return true;
    if (d != 0.0) return false;
    if (exact.type == giac::_FRAC) {
        const giac::gen &n = exact._FRACptr->num;
        return n.type == giac::_ZINT || (n.type == giac::_INT_ && n.val);
    }
    return exact.is_symb_of_sommet(giac::at_exp) ||
           (exact.is_symb_of_sommet(giac::at_inv) &&
            exact._SYMBptr->feuille.is_symb_of_sommet(giac::at_exp));
}
static bool smallInteger(const giac::gen &x) {
    return (x.type==giac::_INT_ && !x.subtype) ||
           (x.type==giac::_ZINT && mpz_sizeinbase(*x._ZINTptr,2)<=2048);
}

static bool integerOrRatio(const giac::gen &a) {
    auto integer=[](const giac::gen &v) {
        return v.type==giac::_ZINT || (v.type==giac::_INT_ && !v.subtype);
    };
    return integer(a) || (a.type==giac::_FRAC && integer(a._FRACptr->num) &&
                          integer(a._FRACptr->den));
}

// Only fault an explicit DEC evaluation if the *exact* subtree is known
// finite, real and nonzero. E.g. exp(-400)*exp(-500) normalises to the
// reciprocal of a product. Never treat an explicit oo/i or sum as proof.
static bool positiveMagnitude(const giac::gen &a, unsigned depth, unsigned &left) {
    if (!left || !depth) return false;
    --left;
    if (integerOrRatio(a)) {
        const auto &n=a.type==giac::_FRAC ? a._FRACptr->num : a;
        return n.type==giac::_ZINT || n.val!=0;
    }
    if (a.type!=giac::_SYMB) return false;
    const auto &op=a._SYMBptr->sommet;
    const auto &e=a._SYMBptr->feuille;
    if (op==giac::at_neg || op==giac::at_inv) return positiveMagnitude(e,depth-1,left);
    if (op==giac::at_exp) return integerOrRatio(e);
    if (op==giac::at_sqrt) return e.type==giac::_INT_ && !e.subtype && e.val>0;
    if (e.type!=giac::_VECT || (e.subtype && e.subtype!=giac::_SEQ__VECT &&
            e.subtype!=giac::_SORTED__VECT)) return false;
    const auto &v=*e._VECTptr;
    if (op==giac::at_pow) return v.size()==2 && v[0].type==giac::_INT_ &&
        !v[0].subtype && v[0].val>0 && integerOrRatio(v[1]);
    if (op!=giac::at_prod || v.empty()) return false;
    for (const auto &term:v) if (!positiveMagnitude(term,depth-1,left)) return false;
    return true;
}

static bool lostComponent(const giac::gen &a, const giac::gen &b) {
    if (b.type!=giac::_DOUBLE_ || (b._DOUBLE_val!=0 && std::isfinite(b._DOUBLE_val))) return false;
    unsigned left=80;
    return positiveMagnitude(a,9,left);
}

// The true Giac tag is important: solve returns list[[...]], not a
// matrix. Only these three encodings have an unambiguous keypad spelling.
static bool previewVector(const giac::gen &x) {
    return x.type==giac::_VECT && (!x.subtype || x.subtype==giac::_LIST__VECT ||
                                  x.subtype==giac::_MATRIX__VECT);
}

constexpr unsigned PREVIEW_DEPTH=4;

// Exact scalar, exact matrix F<>D and DEC components use the same
// packed number. Decimal widths 1..13 are decided against the complete
// integer operands, not against an already-rounded display string.
static __attribute__((noinline)) bool roundedRatio(const giac::gen &x,double &v,
        const volatile bool *abort=nullptr,const volatile bool *request=nullptr) {
    if (x.type!=giac::_FRAC || x.subtype) return false;
    const auto &n=x._FRACptr->num, &d=x._FRACptr->den;
    const bool nz=n.type==giac::_ZINT,dz=d.type==giac::_ZINT;
    if ((!nz && (n.type!=giac::_INT_ || n.subtype)) ||
        (!dz && (d.type!=giac::_INT_ || d.subtype))) return false;
    const auto stop=[=]() {
        return (abort && *abort) || (request && *request) ||
               giac::ctrl_c || giac::interrupted;
    };
    return calc_ratio_direct::select(nz?n._ZINTptr:nullptr,nz?0:n.val,
            dz?d._ZINTptr:nullptr,dz?0:d.val,stop,v);
}


// DEC's final evalf may turn exact components into zero. Check matching
// paths, including lists of solutions and empty branches. Keep looking
// for proven loss even when a sibling cannot have an exact preview.
static bool pairedDecimal(const giac::gen &value, const giac::gen &decimal,
                          unsigned depth, unsigned &left, bool &lost) {
    if (!depth || !previewVector(value) || decimal.type!=giac::_VECT ||
        value.subtype!=decimal.subtype || value._VECTptr->size()!=decimal._VECTptr->size())
        return false;
    bool safe=true;
    for (unsigned i=0;i<value._VECTptr->size();++i) {
        if (!left || giac::ctrl_c || giac::interrupted) return false;
        --left;
        const auto &x=(*value._VECTptr)[i], &d=(*decimal._VECTptr)[i];
        if (x.type==giac::_VECT) {
            if (!pairedDecimal(x,d,depth-1,left,lost)) safe=false;
        } else if (lostComponent(x,d)) {
            lost=true;
            return false;
        } else if (d.type==giac::_DOUBLE_) {
            if (!std::isfinite(d._DOUBLE_val) || (!d._DOUBLE_val &&
                (x.type!=giac::_INT_ || x.val))) safe=false;
        } else if (d.type!=giac::_INT_ || d.subtype) safe=false;
    }
    return safe;
}

// Worker-local cache of a single *integer pair*. No pointers into a
// binding, no lifetime past this request and no borrowed display text.
struct RatioCell {
    int n=0,d=0;
    double number;
    __attribute__((noinline)) bool get(const giac::gen &x,double &result) {
        const auto &a=x._FRACptr->num, &b=x._FRACptr->den;
        if (x.subtype || a.type!=giac::_INT_ || b.type!=giac::_INT_ ||
            a.subtype || b.subtype || !a.val || !b.val)
            return roundedRatio(x,result);
        if (a.val==n && b.val==d) { result=number; return true; }
        if (!roundedRatio(x,result)) return false;
        n=a.val; d=b.val; number=result;
        return true;
    }
};

// Specialize the same mapping as Giac evalf_VECT, *after* the decimal
// plan has admitted the complete 64-cell, depth-4 tree. Only plain,
// list and matrix nodes qualify: there is no sequence flattening or set
// deduplication to do. Build a fresh result once, in source order, and
// delegate every other leaf unchanged. Never amend a shared container.
static __attribute__((noinline)) giac::gen decimalVector(
        const giac::gen &x,giac::context *ctx,RatioCell &last,unsigned depth) {
    if (!depth || !previewVector(x)) return x.evalf(1,ctx);
    const auto &items=*x._VECTptr;
    giac::vecteur v;
    v.reserve(items.size());
    for (const auto &item:items) {
        if (giac::ctrl_c || giac::interrupted) return giac::undef;
        double value;
        if (item.type==giac::_VECT)
            v.push_back(decimalVector(item,ctx,last,depth-1));
        else if (item.type==giac::_FRAC && last.get(item,value))
            v.push_back(giac::gen(value));
        else if (item.type==giac::_INT_ && !item.subtype)
            v.push_back(giac::gen(double(item.val)));
        else v.push_back(item.evalf(1,ctx));
    }
    return giac::gen(v,x.subtype);
}

enum class PreviewMode { Exact, Decimal, Compact };

// A private, bounded display plan, never an AST or an evaluation command.
// Up to 64 numbers share space with validated fallback pointers. Each
// container (including []) contributes exactly two tokens. No nested
// formatting frames while the decimal formatter uses its own stack.
struct NumericPreview {
    enum Token : uint8_t { Vector, List, Matrix, End, Integer, Real, Pending };
    union Cell { double number; int integer; const giac::gen *pending; };
    static constexpr unsigned MAX_CELLS=64, MAX_GROUPS=32;
    Cell cells[MAX_CELLS];
    Token tokens[MAX_CELLS+2*MAX_GROUPS];
    unsigned count=0, groups=0, used=0, shape=0;
    bool changed=false, fallback=false, page_rationals=true;
    PreviewMode mode;

    // All leaves must qualify before requesting even a whitelisted evalf.
    MatrixPreview leaf(const giac::gen &x,RatioCell &last) {
        if (count==MAX_CELLS) return MatrixPreview::Shape;
        Cell &slot=cells[count++];
        if (x.type==giac::_INT_ && !x.subtype) {
            tokens[used++]=Integer;
            slot.integer=x.val;
            return MatrixPreview::Ready;
        }
        if (x.type==giac::_DOUBLE_) {
            page_rationals=false;
            if (!std::isfinite(x._DOUBLE_val)) return MatrixPreview::Range;
            if (mode==PreviewMode::Decimal) return MatrixPreview::NoExact;
            tokens[used++]=Real;
            slot.number=x._DOUBLE_val;
            return MatrixPreview::Ready;
        }
        if (mode==PreviewMode::Compact) return MatrixPreview::Unsupported;
        changed=true;
        if (x.type==giac::_FRAC && smallInteger(x._FRACptr->num) &&
            smallInteger(x._FRACptr->den)) {
            const auto &a=x._FRACptr->num, &b=x._FRACptr->den;
            if (a.type==giac::_INT_ && b.type==giac::_INT_) {
                if (!a.val || !b.val) return MatrixPreview::Range;
                tokens[used++]=Real;
                if (mode==PreviewMode::Exact && !last.get(x,slot.number))
                    slot.number=double(a.val)/b.val;
                return MatrixPreview::Ready;
            }
        } else if (x.type==giac::_SYMB || x.type==giac::_IDNT) {
            page_rationals=false;
            double d;
            const auto status=calc_radical::inspect(x,d);
            if (status==calc_radical::Status::Unstable) return MatrixPreview::Range;
            if (status==calc_radical::Status::Ready) {
                slot.number=d;
                tokens[used++]=Real;
                return MatrixPreview::Ready;
            }
            if (!canConvertNumber(x,6) || giac::taille(x,24)>24)
                return MatrixPreview::Unsupported;
        } else if (x.type!=giac::_ZINT || !smallInteger(x)) {
            return MatrixPreview::Unsupported;
        }
        page_rationals=false;
        fallback=true;
        tokens[used++]=Pending;
        slot.pending=&x;
        return MatrixPreview::Ready;
    }

    // A row is a plain vector of scalars, possibly empty. A tagged list
    // is never reclassified as a matrix, even with equal-length solutions.
    static constexpr unsigned NOT_ROW=~0u;
    MatrixPreview scan(const giac::gen &v,unsigned depth,unsigned &rowWidth,RatioCell &last) {
        if (!previewVector(v)) return MatrixPreview::Unsupported;
        const auto &items=*v._VECTptr;
        if (!depth || groups==MAX_GROUPS || items.size()>24) return MatrixPreview::Shape;
        ++groups;
        const auto tag=v.subtype==giac::_LIST__VECT ? List : v.subtype ? Matrix : Vector;
        tokens[used++]=tag;
        bool row=tag==Vector, rectangle=tag!=List && !items.empty();
        unsigned cols=NOT_ROW;
        for (const auto &item:items) {
            if (giac::ctrl_c || giac::interrupted) return MatrixPreview::Unsupported;
            unsigned width=NOT_ROW;
            const bool nested=item.type==giac::_VECT;
            const auto status=nested ? scan(item,depth-1,width,last) : leaf(item,last);
            if (status!=MatrixPreview::Ready) return status;
            if (nested) row=false;
            if (width==NOT_ROW || (cols!=NOT_ROW && cols!=width)) rectangle=false;
            cols=width;
        }
        // A plain vector of empty vectors carries no matrix width.
        if (!cols && tag!=Matrix) rectangle=false;
        if (rectangle && (items.size()>8 || cols>8)) return MatrixPreview::Shape;
        if (tag==Matrix && !rectangle && !items.empty()) return MatrixPreview::Unsupported;
        rowWidth=row ? items.size() : NOT_ROW;
        if (depth==PREVIEW_DEPTH)
            shape=rectangle ? 16*items.size()+cols : CALC_PREVIEW_FLAT+items.size();
        tokens[used++]=End;
        return MatrixPreview::Ready;
    }

    MatrixPreview resolve(giac::context *ctx) {
        unsigned k=0;
        for (unsigned i=0;i<used;++i) {
            if (tokens[i]<Integer) continue;
            auto &slot=cells[k++];
            if (tokens[i]!=Pending) continue;
            if (giac::ctrl_c || giac::interrupted) return MatrixPreview::Unsupported;
            double ratio;
            if (slot.pending->type==giac::_FRAC && roundedRatio(*slot.pending,ratio)) {
                slot.number=ratio;
                tokens[i]=Real;
                continue;
            }
            const auto decimal=giac::evalf(*slot.pending,1,ctx);
            if (decimal.type!=giac::_DOUBLE_) return MatrixPreview::Unsupported;
            if (!decimal._DOUBLE_val || !std::isfinite(decimal._DOUBLE_val))
                return MatrixPreview::Range;
            slot.number=decimal._DOUBLE_val;
            tokens[i]=Real;
        }
        return MatrixPreview::Ready;
    }

    // A second spelling of the whole value cannot fit. Encode only
    // complete, rectangular rows of the exact small rationals already
    // validated above, not a truncated expression or rescanned Ans.
    __attribute__((noinline)) unsigned rows(bool sci,char (&text)[CALC_OUT_MAX]) const {
        using namespace calc_result_rows;
        static_assert(Capacity<=CALC_OUT_MAX, "rows use only the current alternate");
        if (!page_rationals || used<4 || tokens[0]>Matrix) return 0;
        unsigned r=0,c=0,i=1;
        while (i<used && tokens[i]==Vector) {
            ++i;
            unsigned n=0;
            while (i<used && (tokens[i]==Integer || tokens[i]==Real)) { ++n; ++i; }
            if (!n || n>Limit || (r && n!=c) || ++r>Limit || i>=used || tokens[i++]!=End)
                return 0;
            c=n;
        }
        if (i+1!=used || tokens[i]!=End || r*c!=count) return 0;
        unsigned k=0;
        for (i=1;i<used;++i) {
            if (tokens[i]!=Integer && tokens[i]!=Real) continue;
            if (giac::ctrl_c || giac::interrupted) return 0;
            char decimal[32];
            const Cell &v=cells[k];
            calc_decimal::format(decimal,tokens[i]==Integer ? double(v.integer) : v.number,2);
            if (!pack(decimal,text+Head+2*k)) return 0;
            ++k;
        }
        text[0]='@';text[1]='R';text[2]='0'+r;text[3]='0'+c;text[4]=sci ? 'S' : 'A';
        text[Head+2*k]=0;
        return 16*r+c;
    }

    // Each retry changes only the digit cap, never the value or structure.
    MatrixPreview render(giac::context *ctx,int cap,bool sci,char (&text)[CALC_OUT_MAX]) const {
        char *p=text;
        const char *end=p+sizeof(text);
        bool comma=false;
        unsigned k=0;
        for (unsigned i=0;i<used;++i) {
            if (giac::ctrl_c || giac::interrupted) return MatrixPreview::Unsupported;
            const Token token=tokens[i];
            if (end-p<=1) return MatrixPreview::TooLong;
            if (token==End) { *p++=']'; comma=true; continue; }
            if (comma) *p++=',';
            char tmp[32];
            const char *part;
            if (token<Integer) {
                part=token==List ? "list[" : token==Matrix ? "matrix[" : "[";
                comma=false;
            } else {
                const Cell &slot=cells[k++];
                if (token==Integer) {
                    if (slot.integer>=-999999999 && slot.integer<=999999999)
                        *writeGridInt(tmp,slot.integer)=0;
                    else snprintf(tmp,sizeof(tmp),"%d",slot.integer);
                } else if (token!=Real) return MatrixPreview::Unsupported;
                else if (sci) {
                    const std::string t=displayNumber(giac::gen(slot.number),ctx,cap,true);
                    if (t.empty() || t.size()>=sizeof(tmp)) return MatrixPreview::Unsupported;
                    memcpy(tmp,t.c_str(),t.size()+1);
                } else {
                    calc_decimal::format(tmp,slot.number,cap);
                    if (char *e=strchr(tmp,'e')) compactExponent(e);
                }
                // The keypad accepts a leading dot, including -.125.
                char *a=tmp+(tmp[0]=='-');
                if (count>16 && a[0]=='0' && a[1]=='.') memmove(a,a+1,strlen(a));
                part=tmp;
                comma=true;
            }
            const size_t n=strlen(part);
            if (size_t(end-p)<=n) return MatrixPreview::TooLong;
            memcpy(p,part,n);
            p+=n;
        }
        *p=0;
        return MatrixPreview::Ready;
    }
};
static_assert(sizeof(NumericPreview)<=672,"bounded worker-only F<>D plan");

static __attribute__((noinline)) MatrixPreview matrixCandidate(
        const giac::gen &value, PreviewMode mode, giac::context *ctx,
        uint8_t digits, bool sci, CalcEvalResult &result) {
    NumericPreview plan;
    plan.mode=mode;
    unsigned width;
    RatioCell last;
    auto status=plan.scan(value,PREVIEW_DEPTH,width,last);
    if (status!=MatrixPreview::Ready) return status;
    if (!plan.count) return MatrixPreview::Empty;
    if (!plan.changed && mode!=PreviewMode::Compact) return MatrixPreview::NoChange;
    if (giac::taille(value,256)>256) return MatrixPreview::Unsupported;
    result.matrix_shape=plan.shape;
    if (mode==PreviewMode::Decimal) return MatrixPreview::Ready;
    if (plan.fallback) {
        status=plan.resolve(ctx);
        if (status!=MatrixPreview::Ready) return status;
    }
    const unsigned count=plan.count;
    int cap=count<=9 ? 13 : count<=16 ? 8 : count<=25 ? 5 :
            count<=36 ? 4 : count<=49 ? 3 : 2;
    const int requested=digits ? digits : giac::decimal_digits(ctx);
    if (cap>requested) cap=requested>0 ? requested : 1;
    sci=sci || giac::scientific_format(ctx)==1;
    for (;;) {
        status=plan.render(ctx,cap,sci,result.alternate);
        if (status==MatrixPreview::Ready) result.matrix_digits=cap;
        if (status==MatrixPreview::TooLong && cap==2 && mode==PreviewMode::Exact) {
            if (const unsigned dims=plan.rows(sci,result.alternate)) {
                result.matrix_shape=dims;
                result.matrix_digits=2;
                return MatrixPreview::Paged;
            }
        }
        if (status!=MatrixPreview::TooLong || cap<=2) return status;
        --cap;
    }
}

// Advisory only: inspect the already-parsed command after cancellation.
// Do not re-evaluate expressions, follow bindings or inspect quoted code.
static bool interruptedStore(const giac::gen &g, unsigned depth, unsigned &left) {
    // Incomplete inspection is a reason to caution, not evidence of purity.
    if (!left || !depth) return true;
    --left;
    if (g.type == giac::_SYMB) {
        if (g.is_symb_of_sommet(giac::at_quote)) return false;
        if (g.is_symb_of_sommet(giac::at_sto) ||
            g.is_symb_of_sommet(giac::at_purge) ||
            g.is_symb_of_sommet(giac::at_assume)) return true;
        return interruptedStore(g._SYMBptr->feuille, depth - 1, left);
    }
    if (g.type == giac::_VECT) {
        const giac::vecteur &v = *g._VECTptr;
        for (size_t i=0; i<v.size(); ++i)
            if (interruptedStore(v[i], depth - 1, left)) return true;
    }
    return false;
}


// Only called with the complete EXACT literal parser's ordinary
// integers. Preserve signs; even the magnitude of INT_MIN fits unsigned.
static char *writeLiteralInt(char *out, int value) {
    uint32_t n = (uint32_t)value;
    if (value < 0) {
        *out++ = '-';
        n = 0U - n;
    }
    char *p = out;
    do {
        *p++ = (char)('0' + n % 10U);
        n /= 10U;
    } while (n);
    *p = '\0';
    for (char *last = p - 1; out < last; ++out, --last) {
        const char tmp = *out;
        *out = *last;
        *last = tmp;
    }
    return p;
}

void CalcEngine::runEvalJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    memset(&m_eval_res, 0, sizeof(m_eval_res));
    m_cancelled_store = false;
    m_ram_hint = false;
    m_eval_res.is_approx = m_req_approx;

    if (ctx == NULL) {
        m_eval_res.status = CALC_ERR_MEMORY;
        strncpy(m_eval_res.output, "CAS unavailable", CALC_OUT_MAX - 1U);
        return;
    }

    if (m_aborted || m_stop_requested) {
        m_eval_res.status = CALC_ERR_ABORTED;
        strcpy(m_eval_res.output, "Interrupted");
        return;
    }

    // Check bindings on the CAS thread, before parsing the actual request or
    // committing any result. In particular, never purge an assigned/assumed x.
    for (const auto &name : m_req_solve_vars) {
        if (!*name) continue;
        if (ctx->tabptr && ctx->tabptr->find(name) != ctx->tabptr->end()) {
            m_eval_res.status = CALC_ERR_SOLVE_TARGET;
            snprintf(m_eval_res.output, sizeof(m_eval_res.output), "%s is set; use Original", name);
            return;
        }
        giac::first_error_line(0, ctx);
        const giac::gen id(name, ctx);
        if (giac::first_error_line(ctx) || id.type != giac::_IDNT ||
            strcmp(id._IDNTptr->id_name, name)) {
            m_eval_res.status = CALC_ERR_SOLVE_TARGET;
            snprintf(m_eval_res.output, sizeof(m_eval_res.output), "%s is not a variable", name);
            return;
        }
    }

    giac::HpFactorialScope factorialScope(ctx);
    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(m_req_approx, ctx);
    giac::first_error_line(0, ctx);

    uint32_t t0 = ll_get_time_ms();

    // Formatting can outlast an ON request. Check again immediately
    // before replacing or discarding Ans. This is the commit boundary;
    // it does not undo stores or any other earlier CAS side effects.
    const auto beginAnswerCommit = [&](bool approx) -> giac::vecteur * {
        giac::vecteur &answers = giac::history_out(ctx);
        if (m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted) {
            memset(&m_eval_res, 0, sizeof(m_eval_res));
            m_eval_res.is_approx = approx;
            m_eval_res.status = CALC_ERR_ABORTED;
            strcpy(m_eval_res.output, "Interrupted");
            return nullptr;
        }
        answers.clear();
        return &answers;
    };

    giac::gen g;
    // No change to the ordinary interruption, preview or Ans boundary.
    // Only a complete, bounded EXACT arithmetic expression or fresh
    // integer array may use a literal. DEC arrays retain ordinary conversion,
    // preview, range and final Ans semantics.
    const bool pinv=slotPinv(m_req_expr,g,ctx);
    if(pinv)m_eval_res.is_approx=true;
    const bool literal=pinv || (*m_req_expr=='[' && CalcArithmetic::arrayLiteral(m_req_expr,g,ctx)) ||
        ((*m_req_expr=='s') ? (!m_req_approx && CalcPair::literal(m_req_expr,g,ctx)) :
        ((*m_req_expr>='0' && *m_req_expr<='9') || *m_req_expr=='(' || *m_req_expr=='-') &&
        (!m_req_approx || !strchr(m_req_expr,'/')) &&
        CalcArithmetic::literal(m_req_expr,g,ctx));
    if (!literal) g=giac::gen(expandBareAns(m_req_expr),ctx);
    bool syntax_err = giac::first_error_line(ctx) != 0;

    if (m_aborted || giac::ctrl_c || giac::interrupted) {
        m_eval_res.status = CALC_ERR_ABORTED;
        strncpy(m_eval_res.output, "Interrupted", CALC_OUT_MAX - 1U);
    } else if (syntax_err) {
        m_eval_res.status = CALC_ERR_SYNTAX;
        std::string perr = giac::parser_error(ctx);
        if (!perr.empty()) {
            sanitizeText(perr, m_eval_res.output, CALC_OUT_MAX);
        } else {
            strncpy(m_eval_res.output, "Syntax error", CALC_OUT_MAX - 1U);
        }
    } else if (!m_req_approx && literal && g.type == giac::_INT_ && !g.subtype && !factorialScope.exceeded()) {
        // This fresh canonical integer has no symbolic child, preview or
        // side effect. The same final ON check still precedes replacement.
        static_assert(CALC_OUT_MAX >= 12, "signed decimal output");
        writeLiteralInt(m_eval_res.output, g.val);
        if (giac::vecteur *answers = beginAnswerCommit(false)) {
            answers->push_back(g);
            m_has_answer = true;
            m_eval_res.status = CALC_OK;
        }
    } else {
        giac::gen g_sto = literal ? g : giac::equaltosto(g, ctx);
        // A recurrence is a symbolic formula even in DEC: converting the
        // offsets first makes them invalid indices, while a second evalf
        // after solving can silently substitute a previous binding for n.
        // Preserve an exact history card for this job, not a mode change.
        const bool recurrence = g_sto.is_symb_of_sommet(giac::at_rsolve);
        if (recurrence && m_req_approx) {
            giac::approx_mode(false, ctx);
            m_eval_res.is_approx = false;
        }
        bool approx = m_eval_res.is_approx;
        // rsolve already returns closed forms; regroup traverses them
        // again and may unquote the formal index after the solver exits.
        const bool solved = recurrence && giac::autosimplify(ctx) == "regroup";
        giac::gen g_eval = (solved || literal) ? g_sto : wrapAutoSimplify(g_sto, ctx);
        giac::gen ge;
        // At most one bounded, pure top-level sum. Nested expressions,
        // custom simplifiers and effects stay on the ordinary Giac path.
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
        const bool directSeries = approx && g_eval.is_symb_of_sommet(giac::at_regrouper) &&
            giac::hp39DecHarmonic(g_sto,ge,ctx);
#else
        const bool directSeries=false;
#endif
        const bool closed = directSeries || (g_sto.is_symb_of_sommet(giac::at_sum) &&
            g_eval.is_symb_of_sommet(giac::at_regrouper) &&
            (approx ? giac::hpDecExpressionSum(g_sto._SYMBptr->feuille, ge, ctx)
                    : giac::hpClosedSeries(g_sto._SYMBptr->feuille, ge, ctx)));
        const bool expanded = !approx && g_eval.is_symb_of_sommet(giac::at_expand) &&
            CalcExpand::polynomial(g_eval._SYMBptr->feuille, ge, ctx);
        const bool linear = !approx && (g_sto.is_symb_of_sommet(giac::at_solve) ||
            g_sto.is_symb_of_sommet(giac::at_linsolve)) &&
            g_eval.is_symb_of_sommet(giac::at_regrouper) && CalcLinear::exact(g_sto,ge,ctx);
        bool keepExact=false;
        // Compounds use Giac sprint_double (9 significant figures).
        // The EXACT -> F<>D matrix preview has an independent digit cap.
        const bool polynomial = !linear && g_sto.is_symb_of_sommet(giac::at_solve) &&
            g_eval.is_symb_of_sommet(giac::at_regrouper) &&
            CalcPolynomial::exact(g_sto._SYMBptr->feuille,ge,ctx,
                                  approx ? 9 : m_display_digits,keepExact);
        // A certified, already reduced real primitive has no radicals left
        // to simplify. Only direct EXACT requests under the default wrapper.
        const bool integral = !approx &&
            (g_sto.is_symb_of_sommet(giac::at_int) ||
             g_sto.is_symb_of_sommet(giac::at_integrate)) &&
            g_eval.is_symb_of_sommet(giac::at_regrouper) &&
            giac::hpQuadraticPrimitive(g_sto._SYMBptr->feuille, ge, ctx);
        const bool removable = g_sto.is_symb_of_sommet(giac::at_limit) &&
            g_eval.is_symb_of_sommet(giac::at_regrouper) &&
            CalcLimit::exact(g_sto._SYMBptr->feuille,ge,ctx);
        if (literal) ge=g_sto; // already canonical, no symbolic children
        else if (!closed && !expanded && !linear && !polynomial && !integral && !removable)
            ge = giac::eval(g_eval, 1, ctx);
        if (!polynomial &&
            (g_sto.is_symb_of_sommet(giac::at_ans) || g_sto.is_symb_of_sommet(giac::at_at)))
            keepExact=CalcPolynomial::protectReplay(g_sto,ge,ctx,approx ? 9 : m_display_digits);
        if (keepExact && approx) {
            giac::approx_mode(false,ctx);
            m_eval_res.is_approx = approx = false;
        }
        /* Combine unsimplified radical products from intgab/Gamma/sum/limit
         * (e.g. int(sqrt(1-x^2),x,0,1) -> sqrt(pi)/2*sqrt(pi)/2 -> pi/4)
         * even if user switched autosimplify("Nop"), without touching unevaluated integrals. */
        if (!closed && !integral && !approx && !factorialScope.exceeded() &&
            !m_aborted && !giac::ctrl_c && !giac::interrupted &&
            !giac::is_undef(ge) && ge.type == giac::_SYMB &&
            !ge.is_symb_of_sommet(giac::at_integrate) &&
            (g_sto.is_symb_of_sommet(giac::at_int) ||
             g_sto.is_symb_of_sommet(giac::at_integrate) ||
             g_sto.is_symb_of_sommet(giac::at_sum) ||
             g_sto.is_symb_of_sommet(giac::at_limit))) {
            int t_before = giac::taille(ge, 256);
            if (t_before > 3 && t_before < 128) {
                giac::gen simp = giac::simplifier(ge, ctx);
                if (!m_aborted && !giac::ctrl_c && !giac::interrupted &&
                    !giac::is_undef(simp) && giac::taille(simp, 256) < t_before) {
                    ge = simp;
                }
            }
        }
        // Never format, publish, or evict a previous answer for a wrapped
        // series tree beyond the same bound as a direct exact harmonic.
        if (factorialScope.usedSeries() && !factorialScope.exceeded() &&
            !m_aborted && !giac::ctrl_c && !giac::interrupted && !giac::is_undef(ge))
            giac::HpFactorialScope::rejectSeriesTree(ge,ctx);
        std::string alternate;
        bool decimal_range = false, decimal_precision = false, rounded = false;
        double precise = 0;
        if (!factorialScope.exceeded() &&
            !m_aborted && !giac::ctrl_c && !giac::interrupted && !giac::is_undef(ge)) {
            bool convertible = ge.type != giac::_VECT && ge.type != giac::_INT_ &&
                                     ge.type != giac::_ZINT && canConvertNumber(ge, 6) &&
                                     giac::taille(ge, 24) <= 24;
            auto &matrix=m_eval_res.matrix;
            // F<>D for certified arcs: evaluate the *area*, not two rounded
            // antiderivatives. Do not whitelist arbitrary inverse functions
            // or write an approximation into the exact Ans or archive.
            double area;
            if (!approx && !convertible && ge.type==giac::_SYMB &&
                (g_sto.is_symb_of_sommet(giac::at_int) ||
                 g_sto.is_symb_of_sommet(giac::at_integrate)) &&
                g_eval.is_symb_of_sommet(giac::at_regrouper) &&
                !ge.is_symb_of_sommet(giac::at_int) &&
                !ge.is_symb_of_sommet(giac::at_integrate) &&
                giac::hpArcPreview(g_sto._SYMBptr->feuille,integral,area,ctx) &&
                std::isfinite(area) && area!=0) {
                alternate=displayNumber(giac::gen(area),ctx,m_display_digits,m_scientific);
                sanitizeText(alternate,m_eval_res.alternate,sizeof(m_eval_res.alternate));
                matrix=MatrixPreview::Ready;
            } else if (ge.type==giac::_VECT && !keepExact) {
                matrix=matrixCandidate(ge,approx ? PreviewMode::Decimal : PreviewMode::Exact,
                                       ctx,m_display_digits,m_scientific,m_eval_res);
            } else if (!approx && ge.type==giac::_FRAC && !convertible &&
                       (!giac::integer_format(ctx) || giac::integer_format(ctx)==10)) {
                const auto &n=ge._FRACptr->num, &d=ge._FRACptr->den;
                const bool nz=n.type==giac::_ZINT, dz=d.type==giac::_ZINT;
                if ((nz || dz) && (nz || (n.type==giac::_INT_ && !n.subtype)) &&
                    (dz || (d.type==giac::_INT_ && !d.subtype))) {
                    const int digits=m_display_digits ? m_display_digits : giac::decimal_digits(ctx);
                    const bool sci=m_scientific || giac::scientific_format(ctx)==1;
                    const auto stop=[&]() {
                        return m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted;
                    };
                    char text[32];
                    if (calc_ratio_preview::format(nz?n._ZINTptr:nullptr,nz?0:n.val,
                                                   dz?d._ZINTptr:nullptr,dz?0:d.val,
                                                   digits,sci,stop,text)) {
                        // Same live view as longer scalar radicals; zero shape,
                        // no alternate in archives and no new history field.
                        strcpy(m_eval_res.alternate,text);
                        matrix=MatrixPreview::Ready;
                    }
                }
            } else if (ge.type==giac::_SYMB &&
                       (!convertible || ge.is_symb_of_sommet(giac::at_plus) ||
                        ge.is_symb_of_sommet(giac::at_prod) || ge.is_symb_of_sommet(giac::at_inv) ||
                        ge.is_symb_of_sommet(giac::at_neg))) {
                // A longer real radical may also be returned by ans[r,c].
                // It borrows the live view, not the 63-byte on-disk field.
                double d;
                const auto test=calc_radical::inspect(ge,d);
                if (test==calc_radical::Status::Unstable) {
                    matrix=MatrixPreview::Range;
                    convertible=false;
                    if (approx && (g_sto.is_symb_of_sommet(giac::at_normal) ||
                                   g_sto.is_symb_of_sommet(giac::at_simplify))) {
                        const auto proof=calc_radical::rounded(ge,precise);
                        rounded=proof==calc_radical::Status::Ready;
                        decimal_precision=proof==calc_radical::Status::Unstable;
                    }
                } else if (test==calc_radical::Status::Ready) {
                    if (!convertible) matrix=MatrixPreview::Ready;
                    if (!approx) {
                        alternate=displayNumber(giac::gen(d),ctx,m_display_digits,m_scientific);
                        if (!convertible) sanitizeText(alternate,m_eval_res.alternate,sizeof(m_eval_res.alternate));
                        convertible=false;
                    }
                }
            }
            // A completed scalar only. Never read back text or repeat STO.
            if (!rounded && !decimal_precision && (approx || convertible) &&
                ge.type==giac::_FRAC)
                rounded=roundedRatio(ge,precise,&m_aborted,&m_stop_requested);
            if (approx) {
                if (convertible) alternate = formatGiacSafe(ge, ctx);
                RatioCell last;
                giac::gen decimal = rounded ? giac::gen(precise) :
                    decimal_precision ? giac::undef :
                    ge.type==giac::_VECT && matrix==MatrixPreview::Ready ?
                        decimalVector(ge,ctx,last,PREVIEW_DEPTH) : giac::evalf(ge, 1, ctx);
                decimal_range=lostDecimal(ge,decimal) || lostComponent(ge,decimal);
                unsigned left=256;
                const bool paired=ge.type==giac::_VECT &&
                    pairedDecimal(ge,decimal,PREVIEW_DEPTH,left,decimal_range);
                if (matrix==MatrixPreview::Ready && !decimal_range &&
                    !m_aborted && !giac::ctrl_c && !giac::interrupted) {
                    if (ge.type==giac::_VECT ? !paired :
                        (decimal.type!=giac::_DOUBLE_ || !std::isfinite(decimal._DOUBLE_val) ||
                         !decimal._DOUBLE_val)) matrix=MatrixPreview::Unsupported;
                    else alternate=formatGiacSafe(ge,ctx);
                }
                ge=decimal;
            } else if (convertible) {
                giac::gen decimal = rounded ? giac::gen(precise) : giac::evalf(ge, 1, ctx);
                if ((decimal.type == giac::_DOUBLE_ || decimal.type == giac::_REAL ||
                     decimal.type == giac::_FLOAT_) && !lostDecimal(ge, decimal) &&
                    !lostComponent(ge,decimal)) {
                    alternate = displayNumber(decimal, ctx, m_display_digits, m_scientific);
                }
            }
        }

        if (m_aborted || giac::ctrl_c || giac::interrupted) {
            m_eval_res.status = CALC_ERR_ABORTED;
            strncpy(m_eval_res.output, "Interrupted", CALC_OUT_MAX - 1U);
        } else if (factorialScope.exceeded()) {
            // is_undef(vector) intentionally only checks the first item.
            // A resource refusal hidden later in a result, or consumed by
            // another operation, still cannot replace the previous Ans.
            m_eval_res.status = CALC_ERR_EVAL;
            if (factorialScope.memory())
                strcpy(m_eval_res.output,"Integer out of memory");
            else if (factorialScope.power())
                strcpy(m_eval_res.output,"Integer power >32768 bits");
            else if (factorialScope.seriesTree())
                strcpy(m_eval_res.output,"Series too large - try DEC");
            else if (factorialScope.series())
                strcpy(m_eval_res.output,"Harmonic resource limit");
            else if (factorialScope.numericRange())
                strcpy(m_eval_res.output,"Gamma/Beta/Psi range");
            else if (factorialScope.special())
                strcpy(m_eval_res.output,"Gamma/Beta exact size limit");
            else if (factorialScope.combination())
                strcpy(m_eval_res.output, "Combination limit exceeded");
            else
                snprintf(m_eval_res.output,sizeof(m_eval_res.output),
                         "Factorial size limit (n <= %d)",giac::FACTORIAL_SIZE_LIMIT);
        } else if (decimal_range || decimal_precision) {
            m_eval_res.status = CALC_ERR_EVAL;
            strcpy(m_eval_res.output, decimal_precision ? "DEC loses digits - retry EXACT" :
                                                          "DEC out of range - retry EXACT");
        } else if (giac::is_undef(ge)) {
            m_eval_res.status = CALC_ERR_EVAL;
            std::string s = ge.print(ctx);
            if (s.empty()) {
                strncpy(m_eval_res.output, "undef", CALC_OUT_MAX - 1U);
            } else {
                sanitizeText(s, m_eval_res.output, CALC_OUT_MAX);
            }
        } else if (giac::taille(ge, 256) > 256) {
            if ((closed && ge.type==giac::_FRAC) ||
                g_sto.is_symb_of_sommet(giac::at_harmonic) ||
                g_sto.is_symb_of_sommet(giac::at_Psi)) {
                // A large reciprocal result may be consumed by a smaller
                // enclosing call. Refuse only the direct oversized answer.
                m_eval_res.status=CALC_ERR_EVAL;
                strcpy(m_eval_res.output,"Series too large - try DEC");
            } else if (polynomial) {
                // Unlike a long printable list, this tree cannot become
                // Ans. A pure solve refusal must keep the previous answer.
                m_eval_res.status=CALC_ERR_EVAL;
                strcpy(m_eval_res.output,"Solve result too large");
            } else if (beginAnswerCommit(approx)) {
                m_has_answer = false;
                m_eval_res.status = CALC_ERR_RESULT_TOO_LARGE;
                strncpy(m_eval_res.output, "Result too large", CALC_OUT_MAX - 1U);
            }
        } else {
            std::string s;
            bool truncated=false,plain=false;
            // A 28-bit limb contributes at most seven hex digits.
            if (!approx && ((ge.type==giac::_ZINT && ge._ZINTptr &&
                             unsigned(ge._ZINTptr->used)>(CALC_OUT_MAX-1)/7) ||
                            ge.type==giac::_FRAC) &&
                cannotFitExact(ge,ctx)) {
                truncated=true;
            } else if (ge.type == giac::_STRNG && ge._STRNGptr != NULL) {
                s = "\"" + *ge._STRNGptr + "\"";
            } else if (ge.is_symb_of_sommet(giac::at_pnt) ||
                       (ge.type == giac::_VECT && ge._VECTptr != NULL &&
                        !ge._VECTptr->empty() && ge._VECTptr->back().is_symb_of_sommet(giac::at_pnt))) {
                s = "Graphic object";
            } else if (!approx && ge.type==giac::_VECT &&
                       CalcExactText::print(ge,ctx,m_eval_res.output)) {
                plain=true;
            } else {
                s = displayNumber(ge, ctx, m_display_digits, m_scientific);
                if (s.size() >= CALC_OUT_MAX &&
                    (!giac::integer_format(ctx) || giac::integer_format(ctx) == 10) &&
                    (ge.type == giac::_ZINT || ge.type == giac::_FRAC))
                    shortenExactPower(s);
            }

            if (!truncated && !plain)
                calcNormalizeMathUtf8(s.c_str(), m_eval_res.output, CALC_OUT_MAX, &truncated);
            if (truncated) strcpy(m_eval_res.output, "Result too long - use ans");
            // A complete but unprintable primary retains the old status,
            // original history bytes and Ans. Offer a decimal view, not a
            // forged exact result. This also covers long DEC display text.
            if (truncated && approx && ge.type==giac::_VECT) {
                m_eval_res.matrix=matrixCandidate(ge,PreviewMode::Compact,ctx,
                                                  m_display_digits,m_scientific,m_eval_res);
            } else if (m_eval_res.matrix==MatrixPreview::Ready && approx) {
                bool cut=false;
                calcNormalizeMathUtf8(alternate.c_str(),m_eval_res.alternate,CALC_OUT_MAX,&cut);
                if (cut) m_eval_res.matrix=MatrixPreview::TooLong;
            } else if (m_eval_res.matrix==MatrixPreview::None && !truncated &&
                !alternate.empty() && alternate.size() < CALC_CONVERSION_MAX &&
                strlen(m_eval_res.output) < CALC_CONVERSION_MAX) {
                char text[CALC_OUT_MAX];
                sanitizeText(alternate, text, sizeof(text));
                if (strlen(text) < CALC_CONVERSION_MAX &&
                    strcmp(text, m_eval_res.output) != 0) {
                    memcpy(m_eval_res.alternate, text, strlen(text) + 1);
                }
            }
            /* Giac has a reserved ans() function backed by history_out. Keep
             * only the last answer in the CAS context and history text in UI. */
            if (giac::vecteur *answers = beginAnswerCommit(approx)) {
                answers->push_back(ge);
                m_has_answer = true;
                m_eval_res.status = truncated ? CALC_ERR_RESULT_TOO_LARGE : CALC_OK;
            }
        }
        if (m_eval_res.status == CALC_ERR_ABORTED) {
            // A short nested sum consumes both symbol and vector levels.
            // Limit visits and call depth independently, even for expanded syntax.
            unsigned left = CALC_EXPR_MAX;
            m_cancelled_store = interruptedStore(g_sto, CALC_EXPR_MAX / 2U, left);
        }
        // Direct assignments can be RAM-only even when rounding makes the
        // printed answer appear short. Inspect the stored value, not the
        // display or the input spelling; never walk the entire catalog.
        if (!varsReadFailed() && factorialScope.bindingChanged() &&
            (m_eval_res.status == CALC_OK ||
             (m_eval_res.status == CALC_ERR_RESULT_TOO_LARGE && m_has_answer)) &&
            ctx->tabptr && g_sto.is_symb_of_sommet(giac::at_sto)) {
            const auto &args = g_sto._SYMBptr->feuille;
            if (args.type == giac::_VECT && args._VECTptr->size() == 2 &&
                args._VECTptr->back().type == giac::_IDNT) {
                const char *name = args._VECTptr->back()._IDNTptr->id_name;
                if (writableName(name)) {
                    const auto it = ctx->tabptr->find(name);
                    if (it != ctx->tabptr->end()) {
                        const auto &binding = it->second;
                        if (strlen(m_eval_res.output) > 96 ||
                            m_eval_res.status == CALC_ERR_RESULT_TOO_LARGE ||
                            snapshotNeedsDigits(binding))
                            m_ram_hint = sessionOnly(name, binding, ctx, nullptr);
                    }
                }
            }
        }
        if (!approx && m_req_approx) giac::approx_mode(true, ctx);
    }

    if (factorialScope.bindingChanged()) {
        m_vars_dirty = true;
        if (m_eval_res.status == CALC_ERR_ABORTED) m_cancelled_store = true;
    }
    if (m_eval_res.status!=CALC_OK && (m_eval_res.status!=CALC_ERR_RESULT_TOO_LARGE || !m_has_answer))
        m_eval_res.matrix=MatrixPreview::None;
    if (m_eval_res.matrix==MatrixPreview::Ready && (!m_eval_res.alternate[0] ||
        !strcmp(m_eval_res.alternate,m_eval_res.output))) m_eval_res.matrix=MatrixPreview::NoChange;
    if (m_eval_res.matrix!=MatrixPreview::Ready && m_eval_res.matrix!=MatrixPreview::Paged &&
        (m_eval_res.matrix!=MatrixPreview::None || m_eval_res.status!=CALC_OK))
        m_eval_res.alternate[0]=0;
    m_eval_res.elapsed_ms = (uint32_t)(ll_get_time_ms() - t0);
    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
}

bool CalcEngine::compileLocalPlot(int slot,const char *expr,double a){
    if(slot<0||slot>=CALC_PLOT_SLOTS||isBusy()||!isReady()||!std::isfinite(a))return false;
    char normalized[CALC_EXPR_MAX+5];bool implicit=false;
    if(!preparePlotEquation(expr,normalized,sizeof(normalized),&implicit)||implicit)return false;
    uint8_t ops[RPN_MAX_OPS],args[RPN_MAX_OPS];double constants[RPN_MAX_CONSTS];
    RpnCompiler p{};p.p=normalized;p.out_op=ops;p.out_arg=args;p.out_consts=constants;
    p.max_ops=RPN_MAX_OPS;p.max_consts=RPN_MAX_CONSTS;p.bind_a=true;p.bound_a=a;
    // Constant folding is deliberately disabled: the a slot is mutable.
    if(!p.parseAll(18)||!p.saw_a)return false;
    m_rpn_valid[slot]=false;__asm volatile("" ::: "memory");
    memcpy(m_rpn_op[slot],ops,p.len);memcpy(m_rpn_arg[slot],args,p.len);
    memcpy(m_rpn_consts[slot],constants,p.const_cnt*sizeof(double));
    m_rpn_len[slot]=p.len;m_rpn_const_cnt[slot]=p.const_cnt;
    m_rpn_is_implicit[slot]=false;m_plot_uses_cas[slot]=false;m_rpn_local_a[slot]=true;
    __asm volatile("" ::: "memory");m_rpn_valid[slot]=true;return true;
}
bool CalcEngine::updateLocalPlot(int slot,double a){
    if(slot<0||slot>=CALC_PLOT_SLOTS||isBusy()||!m_rpn_valid[slot]||!m_rpn_local_a[slot]||!std::isfinite(a))return false;
    m_rpn_consts[slot][0]=a;return true;
}
bool CalcEngine::compileRpn(int slot, const char *expr, bool allow_y) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return false;
    m_rpn_valid[slot] = false;m_rpn_local_a[slot]=false;
    // Giac fallback still needs this flag to substitute y=0 during root finding.
    m_rpn_is_implicit[slot] = allow_y;
    __asm volatile("" ::: "memory");
    m_rpn_len[slot] = 0;
    m_rpn_const_cnt[slot] = 0;
    if (expr == NULL || expr[0] == '\0') {
        return false;
    }

    RpnCompiler comp{};
    comp.p = expr;
    comp.out_op = m_rpn_op[slot];
    comp.out_arg = m_rpn_arg[slot];
    comp.out_consts = m_rpn_consts[slot];
    comp.max_ops = RPN_MAX_OPS;
    comp.max_consts = RPN_MAX_CONSTS;
    comp.len = 0;
    comp.const_cnt = 0;
    comp.err = false;
    comp.allow_y = allow_y;

    if (!comp.parseAll()) {
        return false;
    }

    foldPlotLiterals(comp);
    m_rpn_const_cnt[slot] = (uint8_t)comp.const_cnt;
    m_rpn_len[slot] = comp.len;
    __asm volatile("" ::: "memory");
    m_rpn_valid[slot] = true;
    return true;
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalRpnAt(int slot, double x, bool deg_mode, double *y_out) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || m_rpn_is_implicit[slot] ||
        m_rpn_len[slot] <= 0 || y_out == NULL) {
        return false;
    }

    return evalRpnProgram(m_rpn_op[slot], m_rpn_arg[slot], m_rpn_consts[slot], m_rpn_len[slot],
                          x, 0.0, deg_mode, y_out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalPlotPointFast(double x, bool deg_mode, double *y_out, int slot) const {
    return evalRpnAt(slot, x, deg_mode, y_out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalImplicitPointFast(double x, double y, bool deg_mode,
                                  double *f_out, int slot) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || !m_rpn_is_implicit[slot] ||
        m_rpn_len[slot] <= 0 || f_out == NULL) {
        return false;
    }

    return evalRpnProgram(m_rpn_op[slot], m_rpn_arg[slot], m_rpn_consts[slot], m_rpn_len[slot],
                          x, y, deg_mode, f_out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalImplicitPlotFast(double x_min, double x_max, double y_min, double y_max,
                                 bool deg_mode, CalcPlotData *out, int slot) const {
    if (out != NULL) {
        out->clearLocalY();
        out->valid = false;
        out->aborted = false;
        out->slot = slot;
        out->err_msg[0] = '\0';
    }
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || !m_rpn_is_implicit[slot] ||
        m_rpn_len[slot] <= 0 || out == NULL) {
        return false;
    }
    if (x_max <= x_min) { x_min = -6.5; x_max = 6.5; }
    if (y_max <= y_min) { y_min = -2.5; y_max = 2.5; }

    out->slot = slot;
    out->used_fast_rpn = true;
    CalcRpnImplEvalFn evalFn{m_rpn_op[slot], m_rpn_arg[slot], m_rpn_consts[slot], m_rpn_len[slot], deg_mode};
    auto cancelled = [&]() { return m_aborted || m_stop_requested; };
    return rasterizeRpnField(evalFn, cancelled, x_min, x_max, y_min, y_max, out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                         CalcPlotData *out, int slot, uint32_t *sort_scratch) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS || !m_rpn_valid[slot] ||
        m_rpn_is_implicit[slot] || out == NULL) {
        return false;
    }
    if (samples < 16) samples = 16;
    if (samples > CALC_PLOT_MAX_SAMPLES) samples = CALC_PLOT_MAX_SAMPLES;
    if (x_max <= x_min) {
        x_min = -6.5;
        x_max = 6.5;
    }

    out->releaseImplicitBits();
    out->clearLocalY();
    out->slot = slot;
    out->x_min = x_min;
    out->x_max = x_max;
    out->count = samples;
    out->used_fast_rpn = true;
    out->is_implicit = false;
    out->aborted = false;
    out->edge_count = 0;
    out->err_msg[0] = '\0';

    const uint8_t *ops = m_rpn_op[slot];
    const uint8_t *args = m_rpn_arg[slot];
    const double *consts = m_rpn_consts[slot];
    const int len = m_rpn_len[slot];
    double dx = (samples > 1) ? ((x_max - x_min) / (double)(samples - 1)) : 0.0;
    int finite_cnt = 0;
    bool prev_ok = false;
    bool any_transition = false;

    // A constant expression has the same value (or domain error) in
    // every column. Re-evaluate once per request, including angle changes.
    const bool constant = std::find(ops, ops + len, OP_VAR_X) == ops + len;
    const int columns = constant ? 1 : samples;
    // Decode short graph programs once per sweep. Keep the generic
    // evaluator for every other opcode and for edge refinement. No
    // finite differencing or reassociation: use the identical x and op.
    uint8_t simple=0;
    double factor=0;
    bool reversed=false;
    if (len==1 && ops[0]==OP_VAR_X) simple=OP_VAR_X;
    if (len==2 && ops[0]==OP_VAR_X &&
        (ops[1]==OP_NEG || ops[1]==OP_SQUARE || ops[1]==OP_CUBE)) simple=ops[1];
    if (len==3 && ops[0]==OP_VAR_X && ops[1]==OP_VAR_X && ops[2]==OP_MUL)
        simple=OP_SQUARE;
    if (len==3 && ((ops[0]==OP_CONST && ops[1]==OP_VAR_X) ||
                   (ops[1]==OP_CONST && ops[0]==OP_VAR_X))) {
        reversed=ops[0]==OP_CONST;
        factor=consts[args[reversed?0:1]];
        if (ops[2]==OP_ADD || ops[2]==OP_SUB || ops[2]==OP_MUL) simple=ops[2];
    }
    CalcLocalOrdinate local;
    for (int i = 0; i < columns; i++) {
        if (out == &m_plot_res && (m_aborted || m_stop_requested)) {
            out->clearLocalY();
            out->valid = false;
            out->aborted = true;
            return false;
        }
        double xv = x_min + dx * (double)i;
        double yv = 0.0;
        bool ok=true;
        switch (simple) {
        case OP_VAR_X: yv=xv; break;
        case OP_NEG: yv=-xv; break;
        case OP_SQUARE: yv=xv*xv; break;
        case OP_CUBE: yv=xv*xv*xv; break;
        case OP_ADD: yv=xv+factor; break;
        case OP_SUB: yv=reversed ? factor-xv : xv-factor; break;
        case OP_MUL: yv=xv*factor; break;
        default: ok=evalRpnProgram(ops,args,consts,len,xv,0.0,deg_mode,&yv); break;
        }
        // Binary64 magnitude bits compare in the same order for finite
        // numbers and put infinities and NaNs above this positive limit.
        ok = ok && (plotDoubleBits(yv) & (UINT64_MAX >> 1)) < plotDoubleBits(1e30);
        local.store(*out, i, yv, ok ? float(yv) : NAN);
        finite_cnt += ok;
        if (i > 0 && ok != prev_ok) {
            any_transition = true;
        }
        prev_ok = ok;
    }

    // A high constant also uses its true ordinate. The single evaluation
    // becomes a zero residual in all columns, never a fabricated variation.
    if (constant) {
        std::fill(out->samples.y + 1, out->samples.y + samples, out->samples.y[0]);
    }
    if (any_transition && finite_cnt > 0) {
        refineRpnPlotEdges(ops, args, consts, len, x_min, dx, samples, deg_mode, out);
    }

    if (sort_scratch != NULL) {
        calcPlotAutoYRange(*out, sort_scratch);
    } else {
        // Keep the worker's fallback buffer off the UI task stack.
        auto sortLocal = [](CalcPlotData &data) __attribute__((noinline)) {
            uint32_t sorted[CALC_PLOT_MAX_SAMPLES];
            calcPlotAutoYRange(data, sorted);
        };
        sortLocal(*out);
    }
    if (!out->local_y) {
        out->y_min = out->y_min_auto;
        out->y_max = out->y_max_auto;
    }
    out->valid = (finite_cnt > 0);
    if (!out->valid) {
        strncpy(out->err_msg, "No real points in range", sizeof(out->err_msg) - 1U);
    }
    return true;
}

// A plot outside the four original slots: no user symbol table, no
// native expression/program/result writes, no arbitrary evaluation jobs.
// Normalize a strictly bounded ordinary numeric expression and use the
// established Giac scalar substitution and numeric evaluation only.
static bool overflowReadBinding(void *raw,const char *name,size_t n,double &v){
    const giac::context *ctx=static_cast<const giac::context *>(raw);
    if(!ctx||!ctx->tabptr||!n||n>8)return false;
    char key[9];memcpy(key,name,n);key[n]=0;
    const giac::sym_tab &tab=*ctx->tabptr;
    const giac::sym_tab::const_iterator it=tab.find(static_cast<const char *>(key));
    if(it==tab.end())return false;
    const giac::gen &g=it->second;
    if(g.type==giac::_DOUBLE_)v=g._DOUBLE_val;
    else if(g.type==giac::_INT_)v=double(g.val);
    else return false;
    return std::isfinite(v);
}
// The regular symbolic and extra-layer evaluators have different language and
// cancellation contracts, but use exactly the same slow 32x12 contour grid.
// Keep the optimized, axis-cached RPN instantiation separate. Typed adapters
// below borrow stack objects synchronously; nothing survives the worker call.
namespace {
struct SlowContourSample { const void *obj; bool(*fn)(const void*,double,double,double*);
    bool operator()(double x,double y,double *out)const{return fn(obj,x,y,out);} };
struct SlowContourStop { const void *obj; bool(*fn)(const void*);
    bool operator()()const{return fn(obj);} };
static __attribute__((noipa)) bool slowContour(const SlowContourSample &sample,const SlowContourStop &stop,
        double x0,double x1,double y0,double y1,CalcPlotData *out) {
    return rasterizeImplicitField(sample,stop,x0,x1,y0,y1,32,12,out);
}
template<class E,class A> bool symbolicContour(const E &eval,const A &abort,
        double x0,double x1,double y0,double y1,CalcPlotData *out) {
    const SlowContourSample sample{&eval,[](const void *p,double x,double y,double *v){return (*static_cast<const E*>(p))(x,y,v);}};
    const SlowContourStop stop{&abort,[](const void *p){return (*static_cast<const A*>(p))();}};
    return slowContour(sample,stop,x0,x1,y0,y1,out);
}
}

void CalcEngine::runPlotOverflowJob(){
    if(!m_overflow_out)return;
    auto &out=*m_overflow_out;
    using S=CalcOverflowStatus;const bool implicit=out.kind==CalcOverflowKind::Implicit||out.kind==CalcOverflowKind::ImplicitAnalysis;
    const bool analysis=out.kind==CalcOverflowKind::ExplicitAnalysis||out.kind==CalcOverflowKind::ImplicitAnalysis;
    auto stopped=[&](){return m_aborted||m_stop_requested||giac::ctrl_c||giac::interrupted;};
    if(stopped()){out.status=S::Cancelled;return;}
    char work[384];
    // Copy a direct, finite real binding to a numeric literal. This
    // read-only lookup neither invokes nor copies executable/symbolic
    // user objects into the separate evaluation context.
    if(!calc_overflow_syntax::normalize(m_req_expr,implicit,work,sizeof(work),overflowReadBinding,m_ctx)){out.status=S::Unsupported;return;}
    // Local context does not consult or mutate the user's x,y,Ans, modes,
    // variables or history. Keep the global compatibility pointer restored.
    giac::context *isolated=new(std::nothrow) giac::context();
    if(!isolated){out.status=S::Memory;return;}
    struct ContextLease{
        giac::context *local,*prior;
        explicit ContextLease(giac::context *p):local(p),prior(contextptr){contextptr=local;}
        ~ContextLease(){contextptr=prior;delete local;}
    } lease(isolated);
    giac::python_compat(0,isolated);giac::angle_radian(!m_req_deg,isolated);
    giac::approx_mode(true,isolated);giac::first_error_line(0,isolated);
    giac::gen expression(work,isolated);
    if(giac::first_error_line(isolated)||giac::is_undef(expression)){out.status=S::Invalid;return;}
    giac::identificateur x_id("x"),y_id("y");
    giac::vecteur vars(implicit?2:1),vals(implicit?2:1);
    vars[0]=x_id;if(implicit)vars[1]=y_id;
    constexpr unsigned budget=4096;unsigned calls=0;bool exhausted=false;
    auto eval=[&](double x,double y,double *value)->bool{
        if(stopped())return false;
        if(calls>=budget){exhausted=true;return false;}
        ++calls;vals[0]=giac::gen(x);if(implicit)vals[1]=giac::gen(y);
        giac::gen sub=giac::subst(expression,vars,vals,false,isolated);
        giac::gen result=giac::evalf_double(sub,1,isolated);
        double v=NAN;if(result.type==giac::_DOUBLE_)v=result._DOUBLE_val;
        else if(result.type==giac::_INT_)v=double(result.val);
        if(!std::isfinite(v)||fabs(v)>=1e30){out.partial=true;return false;}
        *value=v;return true;
    };
    if(analysis){
        // Analysis re-evaluates the original function, never its picture.
        calc_local::Point p;
        auto abort=[&](){return stopped()||exhausted;};
        auto f=[&](double x,double y,double &z){return eval(x,y,&z);};
        const bool branch=implicit&&m_req_samples!=0;
        bool found=calc_local::find(m_req_xmin,m_req_xmax,m_req_samples,
            [&](double x,double &y){return branch?calc_local::implicitY(x,m_req_ymin,m_req_ymax,f,abort,y):eval(x,0,&y);},abort,p,branch?24:64);
        if(found&&branch){double residual;found=eval(p.x,p.y,&residual)&&fabs(residual)<=1e-9;if(found)p.residual=fabs(residual);}
        if(stopped())out.status=S::Cancelled;
        else if(exhausted)out.status=S::Unsupported;
        else if(found){memcpy(out.bits,&p,sizeof(p));out.count=1;out.status=S::Ready;out.partial=true;}
        else out.status=S::Empty;
        return;
    }
    if(implicit){
        // Borrow the result bitmap directly, never allocate a second full
        // frame. Reset the borrowed pointer before the local object's dtor.
        CalcPlotData tmp;tmp.implicit_bits=out.bits;
        out.partial=true;
        auto abort=[&](){return stopped()||exhausted;};
        bool complete=symbolicContour(eval,abort,m_req_xmin,m_req_xmax,m_req_ymin,m_req_ymax,&tmp);
        tmp.implicit_bits=nullptr;
        if(stopped())out.status=S::Cancelled;
        else if(exhausted)out.status=S::Unsupported;
        else if(!complete||tmp.aborted)out.status=S::Invalid;
        else out.status=tmp.valid?S::Ready:S::Empty;
    }else{
        const int n=m_req_samples;unsigned finite=0;
        for(int i=0;i<n;++i){
            double x=i==n-1?m_req_xmax:m_req_xmin+(m_req_xmax-m_req_xmin)*double(i)/double(n-1);
            double y;
            out.y[i]=eval(x,0,&y)?(++finite,float(y)):NAN;
            if(stopped())break;
        }
        // 63 independent midpoint evaluations at most; never infer a
        // connecting stroke from endpoints alone. Half a screen y-pixel
        // tolerance certifies only approximate interpolation at this test.
        const double step=(m_req_xmax-m_req_xmin)/double(n-1);
        const double tolerance=(m_req_ymax-m_req_ymin)/(2.*(CALC_PLOT_IMPL_H-1));
        for(int i=0;i<n-1&&!stopped();++i){
            double a=double(out.y[i]),b=double(out.y[i+1]),mid;
            const double x=m_req_xmin+step*(double(i)+.5);
            if(std::isfinite(a)&&std::isfinite(b)&&eval(x,0,&mid)&&
               fabs(mid-(a*.5+b*.5))<=tolerance)
                out.segmentValid|=UINT64_C(1)<<i;
            else out.partial=true;
        }
        if(stopped())out.status=S::Cancelled;
        else if(exhausted)out.status=S::Unsupported;
        else{out.count=uint16_t(n);out.status=finite?S::Ready:S::Empty;}
    }
    if(out.status==S::Cancelled||out.status==S::Unsupported||out.status==S::Invalid){
        out.count=0;out.segmentValid=0;memset(out.bits,0,CALC_PLOT_IMPL_BYTES);
    }
}

bool CalcEngine::parsePlotSyntax(const char *work,bool implicit,int budget){
    uint8_t ops[RPN_MAX_OPS],args[RPN_MAX_OPS];double constants[RPN_MAX_CONSTS];
    RpnCompiler p{};p.p=work;p.out_op=ops;p.out_arg=args;p.out_consts=constants;
    p.max_ops=RPN_MAX_OPS;p.max_consts=RPN_MAX_CONSTS;p.allow_y=implicit;
    return p.parseAll(budget);
}
bool CalcEngine::fastPlotSyntax(const char *expr) const{
    char work[CALC_EXPR_MAX+5];bool implicit=false;
    // Short, bounded RPN parsing on the UI preserves everyday fast Save
    // routes. A budget or parser miss is NOT a rejection: defer to worker.
    return preparePlotEquation(expr,work,sizeof(work),&implicit)&&parsePlotSyntax(work,implicit,12);
}
bool CalcEngine::hasUserVar(const char *name) const{
    if(!name||!*name||isBusy()||!isReady())return false;
    const auto *ctx=static_cast<const giac::context*>(m_ctx);
    return ctx&&ctx->tabptr&&ctx->tabptr->find(name)!=ctx->tabptr->end();
}
void CalcEngine::runPlotValidateJob(){
    auto &r=m_plot_res;r.slot=m_req_slot;r.valid=false;r.aborted=false;
    char work[CALC_EXPR_MAX+5];bool implicit=false;
    if(!m_aborted&&!m_stop_requested&&preparePlotEquation(m_req_expr,work,sizeof(work),&implicit)){
        r.valid=parsePlotSyntax(work,implicit,32);
        // A valid fast expression need not be accepted by Giac's grammar.
        // Otherwise use exactly the original Giac parse entrance (no eval).
        if(!r.valid&&!m_aborted&&!m_stop_requested){
            auto *ctx=static_cast<giac::context*>(m_ctx);
            if(ctx){
                PlotVarGuard x(ctx->tabptr,"x"),y(ctx->tabptr,"y");
                giac::first_error_line(0,ctx);
                giac::gen candidate(expandBareAns(work),ctx);
                r.valid=giac::first_error_line(ctx)==0;
                // Parse diagnostics are not a published CAS result.
                giac::first_error_line(0,ctx);
            }
        }
    }
    r.aborted=m_aborted||m_stop_requested||giac::ctrl_c||giac::interrupted;
    if(r.aborted)r.valid=false;
}
// Translate only the real scalar subset accepted by the native bytecode.
// Giac has already bound user variables, so a DOUBLE leaf is the actual
// packed binary value, not the rounded display string. Unsupported trees
// retain the original Giac evaluator; never approximate by printing them.
static bool emitBoundPlot(RpnCompiler &c, const giac::gen &v, unsigned depth = 0) {
    if (depth >= 24 || c.err) return false;
    switch (v.type) {
    case giac::_INT_:
        return !v.subtype && c.emitConst(v.val);
    case giac::_DOUBLE_:
        return std::isfinite(v._DOUBLE_val) && c.emitConst(v._DOUBLE_val);
    case giac::_ZINT: {
        const int bits = mp_count_bits(v._ZINTptr);
        if (bits > 53 && (bits > 1024 || mp_cnt_lsb(v._ZINTptr)<bits-53)) return false;
        const double d=mpz_get_d(*v._ZINTptr);
        return std::isfinite(d) && c.emitConst(d);
    }
    case giac::_FRAC:
        return emitBoundPlot(c,v._FRACptr->num,depth+1) &&
               emitBoundPlot(c,v._FRACptr->den,depth+1) && c.emit(OP_DIV);
    case giac::_IDNT:
        if (v == giac::cst_pi) return c.emitConst(M_PI);
        if (!strcmp(v._IDNTptr->id_name,"x")) return c.emit(OP_VAR_X);
        if (c.allow_y && !strcmp(v._IDNTptr->id_name,"y")) return c.emit(OP_VAR_Y);
        return false;
    case giac::_SYMB:
        break;
    default:
        return false;
    }
    const auto &op=v._SYMBptr->sommet;
    const auto &f=v._SYMBptr->feuille;
    if (op == giac::at_plus || op == giac::at_prod || op == giac::at_pow ||
        op == giac::at_minus || op == giac::at_division) {
        if (f.type!=giac::_VECT) return false;
        const auto &args=*f._VECTptr;
        const bool list=op==giac::at_plus||op==giac::at_prod;
        if (args.empty() || (!list && args.size()!=2)) return false;
        const uint8_t code=op==giac::at_plus?OP_ADD:op==giac::at_prod?OP_MUL:
                           op==giac::at_minus?OP_SUB:op==giac::at_division?OP_DIV:OP_POW;
        if(!emitBoundPlot(c,args.front(),depth+1)) return false;
        for(unsigned i=1;i<args.size();++i)
            if(!emitBoundPlot(c,args[i],depth+1)||!c.emit(code))return false;
        return true;
    }
    if (op==giac::at_inv)
        return c.emitConst(1.)&&emitBoundPlot(c,f,depth+1)&&c.emit(OP_DIV);
    const uint8_t code =
        op==giac::at_neg?OP_NEG:op==giac::at_sin?OP_SIN:op==giac::at_cos?OP_COS:
        op==giac::at_tan?OP_TAN:op==giac::at_asin?OP_ASIN:op==giac::at_acos?OP_ACOS:
        op==giac::at_atan?OP_ATAN:op==giac::at_sinh?OP_SINH:op==giac::at_cosh?OP_COSH:
        op==giac::at_tanh?OP_TANH:op==giac::at_exp?OP_EXP:op==giac::at_ln?OP_LN:
        op==giac::at_log10?OP_LOG10:op==giac::at_sqrt?OP_SQRT:op==giac::at_abs?OP_ABS:
        op==giac::at_floor?OP_FLOOR:op==giac::at_ceil?OP_CEIL:op==giac::at_sign?OP_SIGN:0;
    return code && emitBoundPlot(c,f,depth+1) && c.emit(code);
}

void CalcEngine::runPlotJob(giac::gen &expression) {
    expression = giac::undef;
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    int slot = (m_req_slot >= 0 && m_req_slot < CALC_PLOT_SLOTS) ? m_req_slot : 0;
    m_plot_res.resetMetadata();
    m_plot_res.slot = slot;
    m_plot_res.x_min = m_req_xmin;
    m_plot_res.x_max = m_req_xmax;
    m_plot_res.y_min = m_req_ymin;
    m_plot_res.y_max = m_req_ymax;
    m_plot_res.count = m_req_samples;
    m_rpn_valid[slot] = false;m_rpn_local_a[slot]=false;
    m_rpn_is_implicit[slot] = false;
    m_rpn_len[slot] = 0;
    m_rpn_const_cnt[slot] = 0;

    m_plot_uses_cas[slot] = false;
    if (m_aborted || m_stop_requested) return;

    char work_expr[CALC_EXPR_MAX + 5];
    bool is_implicit = false;
    if (!preparePlotEquation(m_req_expr, work_expr, sizeof(work_expr), &is_implicit)) {
        m_plot_res.releaseImplicitBits();
        strncpy(m_plot_res.err_msg, "Syntax error", sizeof(m_plot_res.err_msg) - 1U);
        return;
    }
    m_plot_res.is_implicit = is_implicit;
    m_rpn_is_implicit[slot] = is_implicit;
    if (!is_implicit) {
        m_plot_res.releaseImplicitBits();
    }

    /* Fast path: pure-C RPN compilation directly avoids Giac overhead and prevents
     * any stored CAS variables x/y from shadowing plot variables. */
    if (compileRpn(slot, work_expr, is_implicit)) {
        if (is_implicit) {
            evalImplicitPlotFast(m_req_xmin, m_req_xmax, m_req_ymin, m_req_ymax,
                                 m_req_deg, &m_plot_res, slot);
        } else {
            evalPlotFast(m_req_xmin, m_req_xmax, m_req_samples, m_req_deg, &m_plot_res, slot);
        }
        return;
    }

    m_plot_uses_cas[slot] = true;
    if (ctx == NULL) {
        strncpy(m_plot_res.err_msg, "CAS unavailable", sizeof(m_plot_res.err_msg) - 1U);
        return;
    }

    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(false, ctx);
    giac::first_error_line(0, ctx);

    PlotVarGuard guard_x(ctx->tabptr, "x"), guard_y(ctx->tabptr, "y");

    giac::gen g(expandBareAns(work_expr), ctx);
    bool syntax_err = giac::first_error_line(ctx) != 0;

    if (syntax_err) {
        strncpy(m_plot_res.err_msg, "Syntax error", sizeof(m_plot_res.err_msg) - 1U);
        return;
    }

    giac::gen g_eval = wrapAutoSimplify(g, ctx);
    giac::gen ge = giac::eval(g_eval, 1, ctx);
    if (m_aborted || giac::ctrl_c || giac::interrupted) {
        m_plot_res.aborted = true;
        strncpy(m_plot_res.err_msg, "Interrupted", sizeof(m_plot_res.err_msg) - 1U);
        giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
        return;
    }

    if (ge.is_symb_of_sommet(giac::at_equal) &&
        ge._SYMBptr->feuille.type == giac::_VECT &&
        ge._SYMBptr->feuille._VECTptr->size() == 2) {
        ge = (*ge._SYMBptr->feuille._VECTptr)[0] - (*ge._SYMBptr->feuille._VECTptr)[1];
        is_implicit = true;
        m_plot_res.is_implicit = true;
        m_rpn_is_implicit[slot] = true;
    }

    expression = ge;
    // Retain the established implicit-classification fallback; printed text
    // is used only to discover the variable, not as numeric program input.
    if (!is_implicit && !giac::is_undef(ge)) {
        const std::string shape=ge.print(ctx);
        if (containsIdentY(shape.c_str(),shape.size())) {
            is_implicit = true;
            m_plot_res.is_implicit = true;
            m_rpn_is_implicit[slot] = true;
        }
    }
    RpnCompiler bound{};
    bound.out_op=m_rpn_op[slot];bound.out_arg=m_rpn_arg[slot];
    bound.out_consts=m_rpn_consts[slot];bound.max_ops=RPN_MAX_OPS;
    bound.max_consts=RPN_MAX_CONSTS;bound.allow_y=is_implicit;
    if (emitBoundPlot(bound,ge) && !bound.err && bound.stackSize==1) {
        foldPlotLiterals(bound);
        m_rpn_const_cnt[slot]=(uint8_t)bound.const_cnt;
        m_rpn_len[slot]=bound.len;
        __asm volatile("" ::: "memory");
        m_rpn_valid[slot]=true;
        if (is_implicit) {
            evalImplicitPlotFast(m_req_xmin,m_req_xmax,m_req_ymin,m_req_ymax,
                                 m_req_deg,&m_plot_res,slot);
        } else {
            evalPlotFast(m_req_xmin,m_req_xmax,m_req_samples,m_req_deg,&m_plot_res,slot);
        }
        return;
    }

    giac::identificateur x_id("x");
    if (is_implicit) {
        giac::identificateur y_id("y");
        giac::vecteur vars(2);
        vars[0] = x_id;
        vars[1] = y_id;
        giac::vecteur vals(2);
        auto evalGiac2D = [&](double xv, double yv, double *f_out) -> bool {
            if (m_aborted || giac::ctrl_c || giac::interrupted) return false;
            vals[0] = giac::gen(xv);
            vals[1] = giac::gen(yv);
            giac::gen sub = giac::subst(ge, vars, vals, false, ctx);
            giac::gen val = giac::evalf_double(sub, 1, ctx);
            if (val.type == giac::_DOUBLE_ && std::isfinite(val._DOUBLE_val)) {
                *f_out = val._DOUBLE_val;
                return true;
            }
            if (val.type == giac::_INT_) {
                *f_out = (double)val.val;
                return true;
            }
            return false;
        };
        auto checkAbort = [&]() -> bool {
            return m_aborted || giac::ctrl_c || giac::interrupted;
        };
        symbolicContour(evalGiac2D,checkAbort,m_req_xmin,m_req_xmax,m_req_ymin,m_req_ymax,&m_plot_res);
        if (m_plot_res.aborted) {
            strncpy(m_plot_res.err_msg, "Interrupted", sizeof(m_plot_res.err_msg) - 1U);
        } else if (!m_plot_res.valid && m_plot_res.err_msg[0] == '\0') {
            strncpy(m_plot_res.err_msg, "Cannot plot equation", sizeof(m_plot_res.err_msg) - 1U);
        }
    } else {
        /* Fallback: sample 64 points with Giac evalf_double(subst(ge, x, xv)) and interpolate */
        const int coarse_n = 64;
        float coarse_y[coarse_n];
        double dx_c = (m_req_xmax - m_req_xmin) / (double)(coarse_n - 1);
        int finite_cnt = 0;

        for (int i = 0; i < coarse_n; i++) {
            if (m_aborted || giac::ctrl_c || giac::interrupted) {
                m_plot_res.aborted = true;
                strncpy(m_plot_res.err_msg, "Interrupted", sizeof(m_plot_res.err_msg) - 1U);
                break;
            }
            double xv = m_req_xmin + dx_c * (double)i;
            giac::gen sub = giac::subst(ge, x_id, giac::gen(xv), false, ctx);
            giac::gen val = giac::evalf_double(sub, 1, ctx);
            double yv = NAN;
            if (val.type == giac::_DOUBLE_) yv = val._DOUBLE_val;
            else if (val.type == giac::_INT_) yv = (double)val.val;
            if (std::isfinite(yv) && fabs(yv) < 1e30) {
                coarse_y[i] = (float)yv;
                finite_cnt++;
                continue;
            }
            coarse_y[i] = NAN;
        }

        if (!m_plot_res.aborted) {
            int out_n = m_req_samples;
            for (int i = 0; i < out_n; i++) {
                float pos = ((float)i * (float)(coarse_n - 1)) / (float)(out_n - 1);
                int idx = (int)pos;
                float frac = pos - (float)idx;
                if (idx >= coarse_n - 1 || frac == 0.0f) {
                    m_plot_res.samples.y[i] = coarse_y[idx];
                } else if (std::isfinite(coarse_y[idx]) && std::isfinite(coarse_y[idx + 1])) {
                    m_plot_res.samples.y[i] = coarse_y[idx] + frac * (coarse_y[idx + 1] - coarse_y[idx]);
                } else {
                    m_plot_res.samples.y[i] = NAN;
                }
            }
            for (int i = 0; i < coarse_n - 1; i++) {
                bool ok_a = std::isfinite(coarse_y[i]);
                bool ok_b = std::isfinite(coarse_y[i + 1]);
                if (ok_a == ok_b || m_plot_res.edge_count >= CALC_PLOT_MAX_EDGES) continue;
                if (m_aborted || giac::ctrl_c || giac::interrupted) break;

                double x_good = m_req_xmin + dx_c * (double)(ok_a ? i : (i + 1));
                double x_bad  = m_req_xmin + dx_c * (double)(ok_a ? (i + 1) : i);
                double x_start = x_good;
                double y_start = (double)(ok_a ? coarse_y[i] : coarse_y[i + 1]);
                double y_good = y_start;

                for (int k = 0; k < 8; k++) {
                    if (m_aborted || giac::ctrl_c || giac::interrupted) break;
                    double xm = 0.5 * (x_good + x_bad);
                    giac::gen sub = giac::subst(ge, x_id, giac::gen(xm), false, ctx);
                    giac::gen val = giac::evalf_double(sub, 1, ctx);
                    double ym = NAN;
                    if (val.type == giac::_DOUBLE_) ym = val._DOUBLE_val;
                    else if (val.type == giac::_INT_) ym = (double)val.val;
                    if (std::isfinite(ym) && fabs(ym) < 1e30) {
                        x_good = xm;
                        y_good = ym;
                    } else {
                        x_bad = xm;
                    }
                }

                CalcPlotEdge &e = m_plot_res.samples.edges[m_plot_res.edge_count++];
                e.x0 = x_start;
                e.y0 = y_start;
                e.x1 = x_good;
                e.y1 = y_good;
            }
            uint32_t sorted[CALC_PLOT_MAX_SAMPLES];
            calcPlotAutoYRange(m_plot_res, sorted);
            m_plot_res.y_min = m_plot_res.y_min_auto;
            m_plot_res.y_max = m_plot_res.y_max_auto;
            m_plot_res.valid = (finite_cnt > 0);
            if (!m_plot_res.valid) {
                strncpy(m_plot_res.err_msg, "Cannot plot expression", sizeof(m_plot_res.err_msg) - 1U);
            }
        }
    }

}

static void measureExplicit(const CalcMeasure &fn, double a, double b, double near_x,
                            const CalcPlotData *cache, CalcRootResult &out) {
    if (out.action == PLOT_SLOPE) {
        out.x = near_x;
        out.found = fn.slope(near_x, b - a, out.slope, out.y);
    } else {
        out.found = fn.extreme(a, b, out.action == PLOT_MINIMUM, cache, out.x, out.y);
    }
}

CalcRootResult CalcEngine::measureFastPlot(CalcPlotAction action, const CalcPlotData &data,
                                           bool deg_mode, double near_x, bool *trace_chain) const {
    if (trace_chain) *trace_chain = false;
    CalcRootResult out{};
    out.action = action;
    if (!data.valid || !data.used_fast_rpn || data.is_implicit ||
        (action != PLOT_MINIMUM && action != PLOT_MAXIMUM && action != PLOT_SLOPE))
        return out;
    const int slot = data.slot;
    if (action == PLOT_SLOPE && hasFastPlot(slot) && !isImplicitPlot(slot)) {
        const double span = data.x_max - data.x_min;
        if (span > 0 && std::isfinite(span) &&
            calcRpnSlope(m_rpn_op[slot], m_rpn_arg[slot], m_rpn_consts[slot],
                         m_rpn_const_cnt[slot], m_rpn_len[slot], near_x, deg_mode, out.y, out.slope)) {
            out.x = near_x;
            out.found = true;
            if (trace_chain) *trace_chain = true;
            return out;
        }
    }
    auto sample = [&](double x, double &y) {
        return evalPlotPointFast(x, deg_mode, &y, data.slot);
    };
    if (trace_chain && action == PLOT_SLOPE) {
        out.x = near_x;
        out.found = CalcMeasure(sample).slope(near_x, data.x_max - data.x_min, out.slope, out.y, true);
    } else {
        measureExplicit(CalcMeasure(sample), data.x_min, data.x_max, near_x, &data, out);
    }
    return out;
}

bool CalcEngine::tryDirectRoot(bool intersection, int first, int second, bool degrees,
                                double lo, double hi, double near_x, CalcRootResult &out) const {
    if (!hasFastPlot(first) || isImplicitPlot(first) ||
        (intersection && (!hasFastPlot(second) || isImplicitPlot(second)))) return false;
    auto program = [&](int s) {
        return CalcPlotInverse{m_rpn_op[s],m_rpn_arg[s],m_rpn_consts[s],m_rpn_len[s]};
    };
    double target=0;
    int slot=first;
    if (intersection) {
        const auto g=program(second);
        if (!g.literal(0,g.length,target)) {
            const auto f=program(first);
            if (!f.literal(0,f.length,target)) return false;
            slot=second;
        }
    }
    auto sample = [&](CalcRootPoint &p) {
        if (!evalPlotPointFast(p.x,degrees,&p.y,first)) return false;
        double y2=0;
        if (intersection && !evalPlotPointFast(p.x,degrees,&y2,second)) return false;
        p.residual=p.y-y2;
        return p.residual==0 && program(slot).verifyZero(p.x,0,degrees,target);
    };
    CalcRootPoint root{};
    if (!program(slot).solve(target,lo,hi,near_x,sample,root)) return false;
    out={intersection ? PLOT_INTERSECTION : PLOT_ROOT,true,false,INTEGRAL_OK,root.x,root.y,{0}};
    return true;
}

void CalcEngine::runPlotRootJob(const giac::gen *expressions) {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    const bool intersection = m_root_res.action == PLOT_INTERSECTION;
    const int s1 = (m_req_slot >= 0 && m_req_slot < CALC_PLOT_SLOTS) ? m_req_slot : 0;
    const int s2 = (m_req_slot2 >= 0 && m_req_slot2 < CALC_PLOT_SLOTS) ? m_req_slot2 : 1;
    m_root_res.found = false;
    const bool direct = ctx && !m_aborted && !m_stop_requested && (intersection || m_root_res.action==PLOT_ROOT) &&
        tryDirectRoot(intersection,s1,s2,m_req_deg,m_req_xmin,m_req_xmax,m_root_near,m_root_res);
    if (m_root_res.action == PLOT_INTEGRAL) {
        // No Giac substitution, no state mutations. Revalidate before using
        // the compiled program and poll the worker's cancellation each sample.
        m_root_res.integral_status = INTEGRAL_UNSUPPORTED;
        if (hasFastPlot(s1) && !isImplicitPlot(s1)) {
            const CalcPlotIntegral f{m_rpn_op[s1], m_rpn_arg[s1], m_rpn_consts[s1],
                                     m_rpn_len[s1], m_rpn_const_cnt[s1], m_req_deg};
            auto stop = [&]() { return m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted; };
            double estimate;
            m_root_res.integral_status = f.integrate(m_req_xmin, m_req_xmax, stop, estimate);
            if (m_root_res.integral_status == INTEGRAL_OK && !stop()) {
                m_root_res.integral = estimate;
                m_root_res.found = true;
            }
        }
    } else if (ctx != NULL && !direct && !m_aborted && !m_stop_requested) {
        giac::angle_radian(!m_req_deg, ctx);
        // Giac may resolve y during substitution of x, before y is replaced.
        const bool uses_cas = !hasFastPlot(s1) || (intersection && !hasFastPlot(s2));
        giac::sym_tab *tab = uses_cas ? ctx->tabptr : NULL;
        PlotVarGuard guard_x(tab, "x"), guard_y(tab, "y");
        giac::identificateur x_id("x");
        giac::identificateur y_id("y");
        auto evalAt = [&](int slot, double x, double y_arg, bool use_y, double &out) -> bool {
            if (m_aborted || giac::ctrl_c || giac::interrupted) return false;
            if (hasFastPlot(slot)) {
                if (isImplicitPlot(slot)) {
                    return evalImplicitPointFast(x, y_arg, m_req_deg, &out, slot);
                }
                return evalPlotPointFast(x, m_req_deg, &out, slot);
            }
            if (giac::is_undef(expressions[slot])) return false;

            giac::gen sub = giac::subst(expressions[slot], x_id, giac::gen(x), false, ctx);
            if (use_y) {
                sub = giac::subst(sub, y_id, giac::gen(y_arg), false, ctx);
            }
            giac::gen val = giac::evalf_double(sub, 1, ctx);
            if (val.type == giac::_DOUBLE_) out = val._DOUBLE_val;
            else if (val.type == giac::_INT_) out = (double)val.val;
            else return false;
            return std::isfinite(out);
        };

        const bool impl1 = isImplicitPlot(s1);
        const bool impl2 = intersection ? isImplicitPlot(s2) : false;

        if (!intersection && m_root_res.action != PLOT_ROOT) {
            auto sample = [&](double x, double &y) {
                return evalAt(s1, x, 0.0, false, y);
            };
            if (!impl1) measureExplicit(CalcMeasure(sample), m_req_xmin, m_req_xmax,
                                       m_root_near, nullptr, m_root_res);
        } else if (!(intersection && impl1 && impl2)) {
            auto sample = [&](CalcRootPoint &point) -> bool {
                if (!intersection) {
                    if (!evalAt(s1, point.x, 0.0, impl1, point.y)) return false;
                    if (impl1) {
                        point.residual = point.y;
                        point.y = 0.0;
                    } else {
                        point.residual = point.y;
                    }
                    return std::isfinite(point.residual);
                }
                if (!impl1 && !impl2) {
                    double y2 = 0.0;
                    if (!evalAt(s1, point.x, 0.0, false, point.y)) return false;
                    if (!evalAt(s2, point.x, 0.0, false, y2)) return false;
                    point.residual = point.y - y2;
                    return std::isfinite(point.residual);
                }
                /* Explicit + Implicit intersection: solve F_im(x, f_ex(x)) = 0 */
                const int ex_slot = impl1 ? s2 : s1;
                const int im_slot = impl1 ? s1 : s2;
                double y_ex = 0.0, f_im = 0.0;
                if (!evalAt(ex_slot, point.x, 0.0, false, y_ex)) return false;
                if (!evalAt(im_slot, point.x, y_ex, true, f_im)) return false;
                point.y = y_ex;
                point.residual = f_im;
                return std::isfinite(point.residual);
            };
            auto checked = [&](CalcRootPoint &p) {
                if (!sample(p)) return false;
                if (uses_cas || !plotZero(p.residual)) return true;
                auto verify = [&](int s, bool implicit) {
                    const CalcPlotInverse f{m_rpn_op[s],m_rpn_arg[s],m_rpn_consts[s],m_rpn_len[s]};
                    return f.verifyZero(p.x,implicit ? p.y : 0,m_req_deg,implicit ? 0 : p.y);
                };
                return verify(s1,impl1) && (!intersection || verify(s2,impl2));
            };
            CalcRootPoint root{};
            if (findCalcRoot(checked, m_req_xmin, m_req_xmax, m_root_near, root, !uses_cas)) {
                m_root_res.x = root.x;
                m_root_res.y = root.y;
                m_root_res.found = true;
            }
        }
    }
    m_root_res.aborted = m_aborted || m_stop_requested || giac::ctrl_c || giac::interrupted;
    if (m_root_res.aborted) m_root_res.found = false;
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
}
