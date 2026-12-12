#include "CalcEngine.h"
#include "CalcPlotRoot.h"
#include "CalcPlotRpn.h"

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

#include "giac.h"
#include "gen.h"
#include "intg.h"
#include "prog.h"
#include "rpn.h"
#include "series.h"
#include "subst.h"
#include "sym2poly.h"
#include "usual.h"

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
static const size_t CALC_VARS_FILE_MAX = 4096U;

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

} // namespace

void calcNormalizeMathUtf8(const char *src, char *dst, size_t cap) {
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
            if (b1 == 0x88U && (b2 == 0xA1U || b2 == 0xA2U)) {                         /* ∠ / ∡ */
                emitStr("|_"); p += 3; continue;
            }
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

        /* Skip unrecognized UTF-8 multi-byte sequence so raw high bytes never leak into GBK UI */
        size_t adv = 1U;
        if ((b0 & 0xE0U) == 0xC0U) adv = 2U;
        else if ((b0 & 0xF0U) == 0xE0U) adv = 3U;
        else if ((b0 & 0xF8U) == 0xF0U) adv = 4U;
        for (size_t k = 0U; k < adv && *p != 0U; k++) {
            p++;
        }
    }

    if (truncated && cap >= 4U) {
        dst[cap - 4U] = '.';
        dst[cap - 3U] = '.';
        dst[cap - 2U] = '.';
        out = cap - 1U;
    }
    dst[out] = '\0';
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
      m_vars_ready(false),
      m_purge_ready(false),
      m_cmd(CMD_NONE),
      m_vars_dirty(false),
      m_req_approx(false),
      m_req_deg(false),
      m_req_slot(0),
      m_req_xmin(-6.5),
      m_req_xmax(6.5),
      m_req_ymin(-2.5),
      m_req_ymax(2.5),
      m_req_samples(256),
      m_root_near(0.0) {
    memset(m_req_expr, 0, sizeof(m_req_expr));
    memset(&m_eval_res, 0, sizeof(m_eval_res));
    memset(&m_plot_res, 0, sizeof(m_plot_res));
    memset(&m_root_res, 0, sizeof(m_root_res));
    memset(&m_vars_res, 0, sizeof(m_vars_res));
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
        m_rpn_is_implicit[s] = false;
        m_rpn_len[s] = 0;
    }
    memset(m_rpn_op, 0, sizeof(m_rpn_op));
    memset(m_rpn_val, 0, sizeof(m_rpn_val));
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

    m_stop_requested = false;
    m_running = true;
    m_ready = false;
    m_has_answer = false;
    m_busy = false;
    m_aborted = false;
    m_eval_ready = false;
    m_plot_ready = false;
    m_root_ready = false;
    m_reset_ready = false;
    m_vars_ready = false;
    m_purge_ready = false;
    m_cmd = CMD_NONE;
    m_vars_dirty = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
        m_rpn_len[s] = 0;
    }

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
    giac::kbd_interrupted = true;
    giac::ctrl_c = true;
    giac::interrupted = true;
}

bool CalcEngine::beginEval(const char *expr, bool approx_mode, bool deg_mode) {
    if (!m_running || !m_ready || m_eval_ready || m_busy || expr == NULL || expr[0] == '\0') {
        return false;
    }

    strncpy(m_req_expr, expr, CALC_EXPR_MAX - 1U);
    m_req_expr[CALC_EXPR_MAX - 1U] = '\0';
    m_req_approx = approx_mode;
    m_req_deg = deg_mode;
    m_eval_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_EVAL;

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
    if (!m_running || !m_ready || m_plot_ready || m_busy || expr == NULL || expr[0] == '\0') {
        return false;
    }
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) slot = 0;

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

    strncpy(m_req_expr, expr, CALC_EXPR_MAX - 1U);
    m_req_expr[CALC_EXPR_MAX - 1U] = '\0';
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

const CalcPlotData *CalcEngine::takePlotResult() {
    if (!m_plot_ready) return NULL;
    __asm volatile("" ::: "memory");
    m_plot_ready = false;
    return &m_plot_res;
}

bool CalcEngine::beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max,
                               double near_x) {
    if (!m_running || !m_ready || m_root_ready || m_busy || !(x_max > x_min)) {
        return false;
    }

    m_root_res.intersection = intersection;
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

bool CalcEngine::beginListVars() {
    if (!m_running || !m_ready || m_vars_ready || m_busy) {
        return false;
    }
    m_vars_ready = false;
    m_aborted = false;
    m_busy = true;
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
    if (!m_running || !m_ready || m_purge_ready || m_busy || name == NULL || name[0] == '\0') {
        return false;
    }
    strncpy(m_req_expr, name, CALC_EXPR_MAX - 1U);
    m_req_expr[CALC_EXPR_MAX - 1U] = '\0';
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
    if (!m_running || !m_ready || m_reset_ready || m_busy) {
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
    self->m_busy = false;
    self->m_ready = false;
    self->m_running = false;
    (void)xSemaphoreGive((SemaphoreHandle_t)self->m_done_sem);
    for (;;) {
        vTaskSuspend(NULL);
    }
}

void CalcEngine::workerLoop() {
    if (m_stop_requested) return;
    giac_ensure_slab_init();

    giac::context *ctx = new (std::nothrow) giac::context();
    if (ctx == NULL) {
        return;
    }

    m_ctx = (void *)ctx;
    contextptr = ctx;
    configureCasContext(ctx);
    if (!m_stop_requested) {
        loadVarsFromDisk();
    }
    m_ready = true;

    giac::gen plot_expressions[CALC_PLOT_SLOTS] = {giac::undef, giac::undef};
    while (!m_stop_requested) {
        if (xSemaphoreTake((SemaphoreHandle_t)m_req_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (m_stop_requested) {
            break;
        }

        int cmd = m_cmd;
        m_cmd = CMD_NONE;

        if (cmd == CMD_EVAL) {
            runEvalJob();
            m_vars_dirty = true;
        } else if (cmd == CMD_PLOT) {
            runPlotJob(plot_expressions[m_req_slot]);
        } else if (cmd == CMD_RESAMPLE_IMPLICIT) {
            evalImplicitPlotFast(m_req_xmin, m_req_xmax, m_req_ymin, m_req_ymax,
                                 m_req_deg, &m_plot_res, m_req_slot);
        } else if (cmd == CMD_PLOT_ROOT) {
            runPlotRootJob(plot_expressions);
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
            if (m_aborted) {
                m_plot_res.aborted = true;
                m_plot_res.valid = false;
            }
            giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
        }

        // Publish only after all job-local Giac objects have been destroyed.
        // The UI must never see an idle worker with a result still unpublished.
        taskENTER_CRITICAL();
        switch (cmd) {
        case CMD_EVAL: m_eval_ready = true; break;
        case CMD_PLOT:
        case CMD_RESAMPLE_IMPLICIT: m_plot_ready = true; break;
        case CMD_PLOT_ROOT: m_root_ready = true; break;
        case CMD_LIST_VARS: m_vars_ready = true; break;
        case CMD_PURGE_VAR: m_purge_ready = true; break;
        case CMD_RESET: m_reset_ready = true; break;
        default: break;
        }
        m_busy = false;
        taskEXIT_CRITICAL();
    }

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
    if (m_vars_dirty) {
        saveVarsToDisk();
    }

    for (giac::gen &expr : plot_expressions) expr = giac::undef;
    giac::context *old_ctx = static_cast<giac::context *>(m_ctx);
    contextptr = NULL;
    delete old_ctx;
    m_ctx = NULL;
}

void CalcEngine::runListVarsJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    memset(&m_vars_res, 0, sizeof(m_vars_res));

    if (ctx != NULL && ctx->tabptr != NULL) {
        for (giac::sym_tab::const_iterator it = ctx->tabptr->begin();
             it != ctx->tabptr->end() && m_vars_res.count < CALC_VAR_MAX; ++it) {
            const char *nm = it->first;
            if (nm == NULL || nm[0] == '\0' || nm[0] == '_' || nm[0] == '$') {
                continue;
            }
            CalcVarItem *item = &m_vars_res.items[m_vars_res.count++];
            strncpy(item->name, nm, sizeof(item->name) - 1U);
            item->name[sizeof(item->name) - 1U] = '\0';
            item->truncated_name = strlen(nm) >= sizeof(item->name);
            if (item->truncated_name)
                memcpy(item->name + sizeof(item->name) - 4, "...", 4);

            int te = giac::taille(it->second, 128);
            if (te > 128) {
                strncpy(item->preview, "<large>", sizeof(item->preview) - 1U);
            } else {
                std::string s = formatGiacSafe(it->second, ctx);
                sanitizeText(s, item->preview, sizeof(item->preview));
            }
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

void CalcEngine::loadVarsFromDisk() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    if (ctx == NULL || !SystemFSIsMounted()) return;

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    char *buf = (char *)malloc(CALC_VARS_FILE_MAX + 1U);
    if (fp == NULL || buf == NULL) {
        free(buf);
        free(fp);
        return;
    }

    if (calcStorageOpen(fp, CALC_VARS_FILES, CALC_VARS_FILE_MAX)) {
        UINT br = 0U;
        const FSIZE_t remaining = f_size(fp) - f_tell(fp);
        if (remaining <= CALC_VARS_FILE_MAX &&
            f_read(fp, buf, (UINT)remaining, &br) == FR_OK && br == remaining && br > 0U) {
            buf[br] = '\0';
            char *p = buf;
            int loaded = 0;
            while (*p != '\0' && loaded < CALC_VAR_MAX && !m_stop_requested) {
                char *nl = strchr(p, '\n');
                if (nl != NULL) *nl = '\0';
                char *tab = strchr(p, '\t');
                if (tab != NULL) {
                    *tab = '\0';
                    const char *name = p;
                    const char *expr = tab + 1;
                    if (name[0] != '\0' && name[0] != '_' && strcmp(name, "ans") != 0 && expr[0] != '\0') {
                        giac::first_error_line(0, ctx);
                        giac::gen g(expr, ctx);
                        if (!m_stop_requested && giac::first_error_line(ctx) == 0 && !giac::is_undef(g)) {
                            giac::gen val = giac::eval(g, 1, ctx);
                            if (!giac::is_undef(val)) {
                                (void)giac::sto(val, giac::identificateur(name), ctx);
                                loaded++;
                            }
                        }
                    }
                }
                if (nl == NULL) break;
                p = nl + 1;
            }
        }
        (void)f_close(fp);
    }

    free(buf);
    free(fp);
}

void CalcEngine::saveVarsToDisk() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    if (ctx == NULL || ctx->tabptr == NULL || !SystemFSIsMounted()) return;

    FIL *fp = (FIL *)malloc(sizeof(FIL));
    char *buf = (char *)malloc(CALC_VARS_FILE_MAX);
    if (fp == NULL || buf == NULL) {
        free(buf);
        free(fp);
        return;
    }

    size_t pos = 0U;
    int saved = 0;
    for (giac::sym_tab::const_iterator it = ctx->tabptr->begin();
         it != ctx->tabptr->end() && saved < CALC_VAR_MAX; ++it) {
        const char *nm = it->first;
        if (nm == NULL || nm[0] == '\0' || nm[0] == '_' || nm[0] == '$' ||
            strcmp(nm, "ans") == 0) {
            continue;
        }
        if (giac::is_undef(it->second) || giac::taille(it->second, 128) > 128) {
            continue;
        }
        std::string s = formatGiacSafe(it->second, ctx);
        if (s.empty() || s.size() > 96U) {
            continue;
        }
        char clean[100];
        sanitizeText(s, clean, sizeof(clean));
        for (size_t i = 0; clean[i] != '\0'; i++) {
            if (clean[i] == '\t') clean[i] = ' ';
        }
        int n = snprintf(buf + pos, CALC_VARS_FILE_MAX - pos, "%s\t%s\n", nm, clean);
        if (n <= 0 || pos + (size_t)n >= CALC_VARS_FILE_MAX) {
            // Do not replace a complete snapshot with a partial prefix.
            free(buf);
            free(fp);
            return;
        }
        pos += (size_t)n;
        saved++;
    }

    if (calcStorageSave(fp, CALC_VARS_FILES, buf, pos, CALC_VARS_FILE_MAX)) {
        m_vars_dirty = false;
    }

    free(buf);
    free(fp);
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

void CalcEngine::runEvalJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    memset(&m_eval_res, 0, sizeof(m_eval_res));
    m_eval_res.is_approx = m_req_approx;

    if (ctx == NULL) {
        m_eval_res.status = CALC_ERR_MEMORY;
        strncpy(m_eval_res.output, "CAS unavailable", CALC_OUT_MAX - 1U);
        return;
    }

    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(m_req_approx, ctx);
    giac::first_error_line(0, ctx);

    uint32_t t0 = ll_get_time_ms();

    giac::gen g(expandBareAns(m_req_expr), ctx);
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
    } else {
        giac::gen g_sto = giac::equaltosto(g, ctx);
        giac::gen g_eval = wrapAutoSimplify(g_sto, ctx);
        giac::gen ge = giac::eval(g_eval, 1, ctx);
        /* Combine unsimplified radical products from intgab/Gamma/sum/limit
         * (e.g. int(sqrt(1-x^2),x,0,1) -> sqrt(pi)/2*sqrt(pi)/2 -> pi/4)
         * even if user switched autosimplify("Nop"), without touching unevaluated integrals. */
        if (!m_req_approx && !m_aborted && !giac::ctrl_c && !giac::interrupted &&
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
        std::string alternate;
        if (!m_aborted && !giac::ctrl_c && !giac::interrupted && !giac::is_undef(ge)) {
            const bool convertible = ge.type != giac::_VECT && ge.type != giac::_INT_ &&
                                     ge.type != giac::_ZINT && canConvertNumber(ge, 6) &&
                                     giac::taille(ge, 24) <= 24;
            if (m_req_approx) {
                if (convertible) alternate = formatGiacSafe(ge, ctx);
                ge = giac::evalf(ge, 1, ctx);
            } else if (convertible) {
                giac::gen decimal = giac::evalf(ge, 1, ctx);
                if (decimal.type == giac::_DOUBLE_ || decimal.type == giac::_REAL ||
                    decimal.type == giac::_FLOAT_) {
                    alternate = formatGiacSafe(decimal, ctx);
                }
            }
        }

        if (m_aborted || giac::ctrl_c || giac::interrupted) {
            m_eval_res.status = CALC_ERR_ABORTED;
            strncpy(m_eval_res.output, "Interrupted", CALC_OUT_MAX - 1U);
        } else if (giac::is_undef(ge)) {
            m_eval_res.status = CALC_ERR_EVAL;
            std::string s = ge.print(ctx);
            if (s.empty()) {
                strncpy(m_eval_res.output, "undef", CALC_OUT_MAX - 1U);
            } else {
                sanitizeText(s, m_eval_res.output, CALC_OUT_MAX);
            }
        } else if (giac::taille(ge, 256) > 256) {
            giac::history_out(ctx).clear();
            m_has_answer = false;
            m_eval_res.status = CALC_ERR_RESULT_TOO_LARGE;
            strncpy(m_eval_res.output, "Result too large", CALC_OUT_MAX - 1U);
        } else {
            std::string s;
            if (ge.type == giac::_STRNG && ge._STRNGptr != NULL) {
                s = "\"" + *ge._STRNGptr + "\"";
            } else if (ge.is_symb_of_sommet(giac::at_pnt) ||
                       (ge.type == giac::_VECT && ge._VECTptr != NULL &&
                        !ge._VECTptr->empty() && ge._VECTptr->back().is_symb_of_sommet(giac::at_pnt))) {
                s = "Graphic object";
            } else {
                s = formatGiacSafe(ge, ctx);
            }

            sanitizeText(s, m_eval_res.output, CALC_OUT_MAX);
            /* Both strings must fit because the UI swaps them in place. */
            if (!alternate.empty() && alternate.size() < CALC_CONVERSION_MAX &&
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
            giac::vecteur &answers = giac::history_out(ctx);
            answers.clear();
            answers.push_back(ge);
            m_has_answer = true;
            m_eval_res.status = CALC_OK;
        }
    }

    m_eval_res.elapsed_ms = (uint32_t)(ll_get_time_ms() - t0);
    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
}

bool CalcEngine::compileRpn(int slot, const char *expr, bool allow_y) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return false;
    m_rpn_valid[slot] = false;
    // Giac fallback still needs this flag to substitute y=0 during root finding.
    m_rpn_is_implicit[slot] = allow_y;
    __asm volatile("" ::: "memory");
    m_rpn_len[slot] = 0;
    if (expr == NULL || expr[0] == '\0') {
        return false;
    }

    RpnCompiler comp;
    comp.p = expr;
    comp.out_op = m_rpn_op[slot];
    comp.out_val = m_rpn_val[slot];
    comp.max_ops = RPN_MAX_OPS;
    comp.len = 0;
    comp.err = false;
    comp.allow_y = allow_y;

    if (!comp.parseAll()) {
        return false;
    }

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

    return evalRpnProgram(m_rpn_op[slot], m_rpn_val[slot], m_rpn_len[slot],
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

    return evalRpnProgram(m_rpn_op[slot], m_rpn_val[slot], m_rpn_len[slot],
                          x, y, deg_mode, f_out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalImplicitPlotFast(double x_min, double x_max, double y_min, double y_max,
                                 bool deg_mode, CalcPlotData *out, int slot) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || !m_rpn_is_implicit[slot] ||
        m_rpn_len[slot] <= 0 || out == NULL) {
        return false;
    }
    if (x_max <= x_min) { x_min = -6.5; x_max = 6.5; }
    if (y_max <= y_min) { y_min = -2.5; y_max = 2.5; }

    out->slot = slot;
    out->used_fast_rpn = true;
    CalcRpnImplEvalFn evalFn{m_rpn_op[slot], m_rpn_val[slot], m_rpn_len[slot], deg_mode};
    auto cancelled = [&]() { return m_aborted || m_stop_requested; };
    return rasterizeRpnField(evalFn, cancelled, x_min, x_max, y_min, y_max, out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                              CalcPlotData *out, int slot) const {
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
    const double *vals = m_rpn_val[slot];
    const int len = m_rpn_len[slot];
    double dx = (samples > 1) ? ((x_max - x_min) / (double)(samples - 1)) : 0.0;
    int finite_cnt = 0;
    bool prev_ok = false;
    bool any_transition = false;

    for (int i = 0; i < samples; i++) {
        double xv = x_min + dx * (double)i;
        double yv = 0.0;
        bool ok = evalRpnProgram(ops, vals, len, xv, 0.0, deg_mode, &yv) && fabs(yv) < 1e30;
        if (ok) {
            out->samples.y[i] = (float)yv;
            finite_cnt++;
        } else {
            out->samples.y[i] = NAN;
        }
        if (i > 0 && ok != prev_ok) {
            any_transition = true;
        }
        prev_ok = ok;
    }

    if (any_transition && finite_cnt > 0) {
        refineRpnPlotEdges(ops, vals, len, x_min, dx, samples, deg_mode, out);
    }

    computeAutoYRange(*out);
    out->valid = (finite_cnt > 0);
    if (!out->valid) {
        strncpy(out->err_msg, "No real points in range", sizeof(out->err_msg) - 1U);
    }
    return true;
}

void CalcEngine::runPlotJob(giac::gen &expression) {
    expression = giac::undef;
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    int slot = (m_req_slot >= 0 && m_req_slot < CALC_PLOT_SLOTS) ? m_req_slot : 0;
    memset(&m_plot_res, 0, sizeof(m_plot_res));
    m_plot_res.slot = slot;
    m_plot_res.x_min = m_req_xmin;
    m_plot_res.x_max = m_req_xmax;
    m_plot_res.y_min = m_req_ymin;
    m_plot_res.y_max = m_req_ymax;
    m_plot_res.count = m_req_samples;
    m_rpn_valid[slot] = false;
    m_rpn_is_implicit[slot] = false;
    m_rpn_len[slot] = 0;

    char work_expr[CALC_EXPR_MAX + 5];
    bool is_implicit = false;
    if (!preparePlotEquation(m_req_expr, work_expr, sizeof(work_expr), &is_implicit)) {
        strncpy(m_plot_res.err_msg, "Syntax error", sizeof(m_plot_res.err_msg) - 1U);
        return;
    }
    m_plot_res.is_implicit = is_implicit;
    m_rpn_is_implicit[slot] = is_implicit;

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

    if (ctx == NULL) {
        strncpy(m_plot_res.err_msg, "CAS unavailable", sizeof(m_plot_res.err_msg) - 1U);
        return;
    }

    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(false, ctx);
    giac::first_error_line(0, ctx);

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

    expression = ge;
    std::string simp_str = (!giac::is_undef(ge)) ? ge.print(ctx) : std::string(work_expr);
    sanitizeText(simp_str, work_expr, sizeof(work_expr));

    /* Retry fast RPN compile after Giac resolved symbolic commands / user variables */
    if (compileRpn(slot, work_expr, is_implicit)) {
        if (is_implicit) {
            evalImplicitPlotFast(m_req_xmin, m_req_xmax, m_req_ymin, m_req_ymax,
                                 m_req_deg, &m_plot_res, slot);
        } else {
            evalPlotFast(m_req_xmin, m_req_xmax, m_req_samples, m_req_deg, &m_plot_res, slot);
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
        rasterizeImplicitField(evalGiac2D, checkAbort,
                               m_req_xmin, m_req_xmax, m_req_ymin, m_req_ymax,
                               32, 12, &m_plot_res);
        if (m_plot_res.aborted) {
            strncpy(m_plot_res.err_msg, "Interrupted", sizeof(m_plot_res.err_msg) - 1U);
        } else if (!m_plot_res.valid) {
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
            if (val.type == giac::_DOUBLE_) {
                double yv = val._DOUBLE_val;
                if (std::isfinite(yv) && fabs(yv) < 1e30) {
                    coarse_y[i] = (float)yv;
                    finite_cnt++;
                    continue;
                }
            }
            coarse_y[i] = NAN;
        }

        if (!m_plot_res.aborted) {
            int out_n = m_req_samples;
            for (int i = 0; i < out_n; i++) {
                float pos = ((float)i * (float)(coarse_n - 1)) / (float)(out_n - 1);
                int idx = (int)pos;
                float frac = pos - (float)idx;
                if (idx >= coarse_n - 1) {
                    m_plot_res.samples.y[i] = coarse_y[coarse_n - 1];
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
                    if (val.type == giac::_DOUBLE_ &&
                        std::isfinite(val._DOUBLE_val) && fabs(val._DOUBLE_val) < 1e30) {
                        x_good = xm;
                        y_good = val._DOUBLE_val;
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
            computeAutoYRange(m_plot_res);
            m_plot_res.valid = (finite_cnt > 0);
            if (!m_plot_res.valid) {
                strncpy(m_plot_res.err_msg, "Cannot plot expression", sizeof(m_plot_res.err_msg) - 1U);
            }
        }
    }

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
}

void CalcEngine::runPlotRootJob(const giac::gen *expressions) {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    const bool intersection = m_root_res.intersection;
    m_root_res.found = false;
    if (ctx != NULL) {
        giac::angle_radian(!m_req_deg, ctx);
        giac::identificateur x_id("x");
        giac::identificateur y_id("y");
        auto eval = [&](int slot, double x, double &y, bool &is_impl_slot) -> bool {
            if (m_aborted || giac::ctrl_c || giac::interrupted) return false;
            if (hasFastPlot(slot)) {
                is_impl_slot = isImplicitPlot(slot);
                if (is_impl_slot) {
                    return evalImplicitPointFast(x, 0.0, m_req_deg, &y, slot);
                }
                return evalPlotPointFast(x, m_req_deg, &y, slot);
            }
            if (giac::is_undef(expressions[slot])) return false;

            giac::gen sub = giac::subst(expressions[slot], x_id, giac::gen(x), false, ctx);
            if (is_impl_slot) {
                sub = giac::subst(sub, y_id, giac::gen(0.0), false, ctx);
            }
            giac::gen val = giac::evalf_double(sub, 1, ctx);
            if (val.type == giac::_DOUBLE_) y = val._DOUBLE_val;
            else if (val.type == giac::_INT_) y = val.val;
            else return false;
            return std::isfinite(y);
        };
        auto sample = [&](CalcRootPoint &point) -> bool {
            bool impl0 = isImplicitPlot(0);
            if (!eval(0, point.x, point.y, impl0)) return false;
            if (impl0 && !intersection) {
                point.residual = point.y;
                point.y = 0.0;
                return std::isfinite(point.residual);
            }
            double y2 = 0.0;
            bool impl1 = isImplicitPlot(1);
            if (intersection && !eval(1, point.x, y2, impl1)) return false;
            point.residual = point.y - y2;
            return std::isfinite(point.residual);
        };
        CalcRootPoint root{};
        if (findCalcRoot(sample, m_req_xmin, m_req_xmax, m_root_near, root)) {
            m_root_res.x = root.x;
            m_root_res.y = root.y;
            m_root_res.found = true;
        }
    }
    m_root_res.aborted = m_aborted || giac::ctrl_c || giac::interrupted;
    giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
}

void CalcEngine::computeAutoYRange(CalcPlotData &data) {
    const int max_n = std::min(data.count, CALC_PLOT_MAX_SAMPLES);
    const float *y = data.samples.y;
    float *vals = data.samples.sorted;
    bool ascending = true, descending = true;
    int n = 0;
    for (int i = 0; i < max_n; i++) {
        if (std::isfinite(y[i]) && fabsf(y[i]) < 1e12f) {
            if (n > 0) {
                ascending &= vals[n - 1] <= y[i];
                descending &= vals[n - 1] >= y[i];
            }
            vals[n++] = y[i];
        }
    }

    if (n == 0) {
        data.y_min_auto = -5.0f;
        data.y_max_auto = 5.0f;
        return;
    }

    if (!ascending) {
        if (descending) std::reverse(vals, vals + n);
        else std::sort(vals, vals + n);
    }

    float raw_min = vals[0];
    float raw_max = vals[n - 1];
    float q1 = vals[n / 4];
    float q3 = vals[(3 * n) / 4];
    float iqr = q3 - q1;

    float lo = raw_min;
    float hi = raw_max;
    /* Protect against vertical asymptotes (tan(x), 1/x) flattening the view */
    if (n >= 16 && iqr > 1e-5f && (raw_max - raw_min) > 4.0f * iqr) {
        lo = vals[n / 20];
        hi = vals[n - 1 - (n / 20)];
        float fence_lo = q1 - 2.5f * iqr;
        float fence_hi = q3 + 2.5f * iqr;
        if (lo < fence_lo) lo = fence_lo;
        if (hi > fence_hi) hi = fence_hi;
    }

    float span = hi - lo;
    if (span < 1e-4f) {
        float mid = 0.5f * (lo + hi);
        lo = mid - 2.0f;
        hi = mid + 2.0f;
    } else {
        float pad = span * 0.15f;
        lo -= pad;
        hi += pad;
    }

    // Clipping a range wholly outside ±1e6 used to invert the viewport.
    if (lo < 1e6f && hi > -1e6f) {
        if (lo < -1e6f) lo = -1e6f;
        if (hi > 1e6f) hi = 1e6f;
    }
    if (!(hi > lo)) {
        const float pad = std::max(2.0f, fabsf(lo) * 1e-5f);
        lo -= pad;
        hi += pad;
    }
    data.y_min_auto = lo;
    data.y_max_auto = hi;
}
