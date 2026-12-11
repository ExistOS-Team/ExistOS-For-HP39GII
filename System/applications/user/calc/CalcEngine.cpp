#include "CalcEngine.h"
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

/* ============================================================================
 * Fast Pure-C Double RPN Bytecode Compiler & Evaluator for 2D Plotting
 * ============================================================================ */

enum RpnOp : uint8_t {
    OP_CONST = 1,
    OP_VAR_X,
    OP_ADD,
    OP_SUB,
    OP_MUL,
    OP_DIV,
    OP_POW,
    OP_NEG,
    OP_SIN,
    OP_COS,
    OP_TAN,
    OP_ASIN,
    OP_ACOS,
    OP_ATAN,
    OP_SINH,
    OP_COSH,
    OP_TANH,
    OP_EXP,
    OP_LN,
    OP_LOG10,
    OP_SQRT,
    OP_ABS,
    OP_FLOOR,
    OP_CEIL,
    OP_SIGN
};

namespace {

struct RpnCompiler {
    const char *p;
    uint8_t *out_op;
    double *out_val;
    int max_ops;
    int len;
    bool err;

    void skipWs() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
            p++;
        }
    }

    bool emit(uint8_t op, double val = 0.0) {
        if (err || len >= max_ops) {
            err = true;
            return false;
        }
        out_op[len] = op;
        out_val[len] = val;
        len++;
        return true;
    }

    bool parseAll() {
        skipWs();
        if (*p == '\0') {
            err = true;
            return false;
        }
        parseExpr();
        skipWs();
        if (*p != '\0') {
            err = true;
        }
        return !err && (len > 0);
    }

    void parseExpr() {
        parseTerm();
        while (!err) {
            skipWs();
            if (*p == '+') {
                p++;
                parseTerm();
                emit(OP_ADD);
            } else if (*p == '-') {
                p++;
                parseTerm();
                emit(OP_SUB);
            } else {
                break;
            }
        }
    }

    static bool startsImplicitMul(char c) {
        return (c == '(') || (c == '.') ||
               (c >= '0' && c <= '9') ||
               (c >= 'a' && c <= 'z') ||
               (c >= 'A' && c <= 'Z') ||
               (c == '_');
    }

    void parseTerm() {
        parseUnary();
        while (!err) {
            skipWs();
            if (*p == '*') {
                p++;
                parseUnary();
                emit(OP_MUL);
            } else if (*p == '/') {
                p++;
                parseUnary();
                emit(OP_DIV);
            } else if (startsImplicitMul(*p)) {
                /* Support implicit multiplication such as 2x, 2(x+1), x sin(x) */
                parseUnary();
                emit(OP_MUL);
            } else {
                break;
            }
        }
    }

    void parseUnary() {
        skipWs();
        if (*p == '+') {
            p++;
            parseUnary();
        } else if (*p == '-') {
            p++;
            parseUnary();
            emit(OP_NEG);
        } else {
            parsePower();
        }
    }

    void parsePower() {
        parsePrimary();
        skipWs();
        if (!err && (*p == '^' || (p[0] == '*' && p[1] == '*'))) {
            p += (*p == '^') ? 1 : 2;
            /* Right-associative power, allowing unary sign in exponent (e.g. 2^-x) */
            parseUnary();
            emit(OP_POW);
        }
    }

    static bool matchIdent(const char *id, size_t n, const char *lit) {
        size_t m = strlen(lit);
        if (n != m) return false;
        for (size_t i = 0; i < n; i++) {
            if (tolower((unsigned char)id[i]) != tolower((unsigned char)lit[i])) {
                return false;
            }
        }
        return true;
    }

    void parsePrimary() {
        skipWs();
        if (err) return;

        if (*p == '(') {
            p++;
            parseExpr();
            skipWs();
            if (*p != ')') {
                err = true;
                return;
            }
            p++;
            return;
        }

        if ((*p >= '0' && *p <= '9') || *p == '.') {
            char *endp = NULL;
            double v = strtod(p, &endp);
            if (endp == p || !std::isfinite(v)) {
                err = true;
                return;
            }
            p = endp;
            emit(OP_CONST, v);
            return;
        }

        if ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || *p == '_') {
            const char *start = p;
            while ((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                   (*p >= '0' && *p <= '9') || *p == '_') {
                p++;
            }
            size_t idlen = (size_t)(p - start);
            skipWs();

            /* Function call */
            if (*p == '(') {
                uint8_t fn = 0;
                if (matchIdent(start, idlen, "sin")) fn = OP_SIN;
                else if (matchIdent(start, idlen, "cos")) fn = OP_COS;
                else if (matchIdent(start, idlen, "tan")) fn = OP_TAN;
                else if (matchIdent(start, idlen, "asin") || matchIdent(start, idlen, "arcsin")) fn = OP_ASIN;
                else if (matchIdent(start, idlen, "acos") || matchIdent(start, idlen, "arccos")) fn = OP_ACOS;
                else if (matchIdent(start, idlen, "atan") || matchIdent(start, idlen, "arctan")) fn = OP_ATAN;
                else if (matchIdent(start, idlen, "sinh")) fn = OP_SINH;
                else if (matchIdent(start, idlen, "cosh")) fn = OP_COSH;
                else if (matchIdent(start, idlen, "tanh")) fn = OP_TANH;
                else if (matchIdent(start, idlen, "exp")) fn = OP_EXP;
                else if (matchIdent(start, idlen, "ln") || matchIdent(start, idlen, "log")) fn = OP_LN;
                else if (matchIdent(start, idlen, "log10")) fn = OP_LOG10;
                else if (matchIdent(start, idlen, "sqrt")) fn = OP_SQRT;
                else if (matchIdent(start, idlen, "abs") || matchIdent(start, idlen, "fabs")) fn = OP_ABS;
                else if (matchIdent(start, idlen, "floor")) fn = OP_FLOOR;
                else if (matchIdent(start, idlen, "ceil")) fn = OP_CEIL;
                else if (matchIdent(start, idlen, "sign")) fn = OP_SIGN;
                else {
                    err = true;
                    return;
                }

                p++; /* consume '(' */
                parseExpr();
                skipWs();
                if (*p != ')') {
                    err = true;
                    return;
                }
                p++; /* consume ')' */
                emit(fn);
                return;
            }

            /* Variable or known constant */
            if (matchIdent(start, idlen, "x")) {
                emit(OP_VAR_X);
                return;
            }
            if (matchIdent(start, idlen, "pi")) {
                emit(OP_CONST, M_PI);
                return;
            }
            if (matchIdent(start, idlen, "e")) {
                emit(OP_CONST, M_E);
                return;
            }

            err = true;
            return;
        }

        err = true;
    }
};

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
      m_req_samples(256),
      m_root_near(0.0) {
    memset(m_req_expr, 0, sizeof(m_req_expr));
    memset(&m_eval_res, 0, sizeof(m_eval_res));
    memset(&m_plot_res, 0, sizeof(m_plot_res));
    memset(&m_root_res, 0, sizeof(m_root_res));
    memset(&m_vars_res, 0, sizeof(m_vars_res));
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        m_rpn_valid[s] = false;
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
    if (!m_running || !m_ready || m_busy || expr == NULL || expr[0] == '\0') {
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
                                  double x_min, double x_max, int samples, int slot) {
    if (!m_running || !m_ready || m_busy || expr == NULL || expr[0] == '\0') {
        return false;
    }
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) slot = 0;

    if (samples < 16) samples = 16;
    if (samples > CALC_PLOT_MAX_SAMPLES) samples = CALC_PLOT_MAX_SAMPLES;
    if (x_max <= x_min) {
        x_min = -6.5;
        x_max = 6.5;
    }

    strncpy(m_req_expr, expr, CALC_EXPR_MAX - 1U);
    m_req_expr[CALC_EXPR_MAX - 1U] = '\0';
    m_req_deg = deg_mode;
    m_req_slot = slot;
    m_req_xmin = x_min;
    m_req_xmax = x_max;
    m_req_samples = samples;
    m_plot_ready = false;
    m_aborted = false;
    m_busy = true;
    m_cmd = CMD_PLOT;

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;

    (void)xSemaphoreGive((SemaphoreHandle_t)m_req_sem);
    return true;
}

bool CalcEngine::takePlotResult(CalcPlotData *out) {
    if (!m_plot_ready) {
        return false;
    }
    if (out != NULL) {
        *out = m_plot_res;
    }
    m_plot_ready = false;
    return true;
}

bool CalcEngine::beginPlotRoot(bool intersection, bool deg_mode, double x_min, double x_max,
                               double near_x) {
    if (!m_running || !m_ready || m_busy || !(x_max > x_min)) {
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
    if (!m_running || !m_ready || m_busy) {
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
    if (!m_running || !m_ready || m_busy || name == NULL || name[0] == '\0') {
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
    if (!m_running || !m_ready || m_busy) {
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
                m_rpn_valid[s] = false;
                m_rpn_len[s] = 0;
            }
            m_vars_dirty = true;
            giac::ctrl_c = false;
            giac::interrupted = false;
            giac::kbd_interrupted = false;
            m_busy = false;
            m_reset_ready = true;
        }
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

            int te = giac::taille(it->second, 128);
            if (te > 128) {
                strncpy(item->preview, "<large>", sizeof(item->preview) - 1U);
            } else {
                std::string s = formatGiacSafe(it->second, ctx);
                sanitizeText(s, item->preview, sizeof(item->preview));
            }
        }
    }

    m_busy = false;
    m_vars_ready = true;
}

void CalcEngine::runPurgeVarJob() {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    if (ctx != NULL && m_req_expr[0] != '\0') {
        (void)giac::_purge(giac::identificateur(m_req_expr), ctx);
        m_vars_dirty = true;
    }
    m_busy = false;
    m_purge_ready = true;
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
        if (f_read(fp, buf, (UINT)CALC_VARS_FILE_MAX, &br) == FR_OK && br > 0U) {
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
            break;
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
        m_busy = false;
        m_eval_ready = true;
        return;
    }

    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(m_req_approx, ctx);
    giac::first_error_line(0, ctx);

    uint32_t t0 = ll_get_time_ms();

    giac::gen g(expandBareAns(m_req_expr), ctx);
    bool syntax_err = (giac::first_error_line(ctx) != 0) && giac::is_undef(g);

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
    m_busy = false;
    m_eval_ready = true;
}

bool CalcEngine::compileRpn(int slot, const char *expr) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return false;
    m_rpn_valid[slot] = false;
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

    if (!comp.parseAll()) {
        return false;
    }

    m_rpn_len[slot] = comp.len;
    __asm volatile("" ::: "memory");
    m_rpn_valid[slot] = true;
    return true;
}

static __attribute__((noinline, target("arm"), optimize("O2"))) bool
evalRpnProgram(const uint8_t *ops, const double *vals, int len,
               double x, bool deg_mode, double *y_out) {
    double stk[48];
    int sp = 0;
    const double d2r = M_PI / 180.0;
    const double r2d = 180.0 / M_PI;

    for (int i = 0; i < len; i++) {
        uint8_t op = ops[i];
        switch (op) {
        case OP_CONST:
            if (sp >= 48) return false;
            stk[sp++] = vals[i];
            break;
        case OP_VAR_X:
            if (sp >= 48) return false;
            stk[sp++] = x;
            break;
        case OP_ADD:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] + stk[sp - 1];
            sp--;
            break;
        case OP_SUB:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] - stk[sp - 1];
            sp--;
            break;
        case OP_MUL:
            if (sp < 2) return false;
            stk[sp - 2] = stk[sp - 2] * stk[sp - 1];
            sp--;
            break;
        case OP_DIV:
            if (sp < 2) return false;
            if (stk[sp - 1] == 0.0) return false;
            stk[sp - 2] = stk[sp - 2] / stk[sp - 1];
            sp--;
            break;
        case OP_POW: {
            if (sp < 2) return false;
            double base = stk[sp - 2];
            double expo = stk[sp - 1];
            double r;
            if (expo == 2.0) {
                r = base * base;
            } else if (expo == 3.0) {
                r = base * base * base;
            } else if (expo == 0.5 && base >= 0.0) {
                r = sqrt(base);
            } else if (expo == -1.0) {
                if (base == 0.0) return false;
                r = 1.0 / base;
            } else if (expo >= -8.0 && expo <= 8.0 && floor(expo) == expo) {
                int ie = (int)expo;
                int ae = (ie < 0) ? -ie : ie;
                double acc = 1.0, b = base;
                while (ae > 0) {
                    if (ae & 1) acc *= b;
                    b *= b;
                    ae >>= 1;
                }
                if (ie < 0) {
                    if (acc == 0.0) return false;
                    r = 1.0 / acc;
                } else {
                    r = acc;
                }
            } else {
                r = pow(base, expo);
            }
            if (!std::isfinite(r)) return false;
            stk[sp - 2] = r;
            sp--;
            break;
        }
        case OP_NEG:
            if (sp < 1) return false;
            stk[sp - 1] = -stk[sp - 1];
            break;
        case OP_SIN:
            if (sp < 1) return false;
            stk[sp - 1] = sin(deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1]);
            break;
        case OP_COS:
            if (sp < 1) return false;
            stk[sp - 1] = cos(deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1]);
            break;
        case OP_TAN: {
            if (sp < 1) return false;
            double a = deg_mode ? (stk[sp - 1] * d2r) : stk[sp - 1];
            double c = cos(a);
            if (fabs(c) < 1e-12) return false;
            stk[sp - 1] = sin(a) / c;
            break;
        }
        case OP_ASIN: {
            if (sp < 1) return false;
            if (stk[sp - 1] < -1.0 || stk[sp - 1] > 1.0) return false;
            double r = asin(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_ACOS: {
            if (sp < 1) return false;
            if (stk[sp - 1] < -1.0 || stk[sp - 1] > 1.0) return false;
            double r = acos(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_ATAN: {
            if (sp < 1) return false;
            double r = atan(stk[sp - 1]);
            stk[sp - 1] = deg_mode ? (r * r2d) : r;
            break;
        }
        case OP_SINH:
            if (sp < 1) return false;
            stk[sp - 1] = sinh(stk[sp - 1]);
            break;
        case OP_COSH:
            if (sp < 1) return false;
            stk[sp - 1] = cosh(stk[sp - 1]);
            break;
        case OP_TANH:
            if (sp < 1) return false;
            stk[sp - 1] = tanh(stk[sp - 1]);
            break;
        case OP_EXP:
            if (sp < 1) return false;
            stk[sp - 1] = exp(stk[sp - 1]);
            break;
        case OP_LN:
            if (sp < 1 || stk[sp - 1] <= 0.0) return false;
            stk[sp - 1] = log(stk[sp - 1]);
            break;
        case OP_LOG10:
            if (sp < 1 || stk[sp - 1] <= 0.0) return false;
            stk[sp - 1] = log10(stk[sp - 1]);
            break;
        case OP_SQRT:
            if (sp < 1 || stk[sp - 1] < 0.0) return false;
            stk[sp - 1] = sqrt(stk[sp - 1]);
            break;
        case OP_ABS:
            if (sp < 1) return false;
            stk[sp - 1] = fabs(stk[sp - 1]);
            break;
        case OP_FLOOR:
            if (sp < 1) return false;
            stk[sp - 1] = floor(stk[sp - 1]);
            break;
        case OP_CEIL:
            if (sp < 1) return false;
            stk[sp - 1] = ceil(stk[sp - 1]);
            break;
        case OP_SIGN:
            if (sp < 1) return false;
            stk[sp - 1] = (stk[sp - 1] > 0.0) ? 1.0 : ((stk[sp - 1] < 0.0) ? -1.0 : 0.0);
            break;
        default:
            return false;
        }
    }

    if (sp != 1 || !std::isfinite(stk[0])) {
        return false;
    }
    *y_out = stk[0];
    return true;
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalRpnAt(int slot, double x, bool deg_mode, double *y_out) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || m_rpn_len[slot] <= 0 || y_out == NULL) {
        return false;
    }

    return evalRpnProgram(m_rpn_op[slot], m_rpn_val[slot], m_rpn_len[slot],
                          x, deg_mode, y_out);
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalPlotPointFast(double x, bool deg_mode, double *y_out, int slot) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS ||
        !m_rpn_valid[slot] || m_rpn_len[slot] <= 0 || y_out == NULL) {
        return false;
    }
    return evalRpnProgram(m_rpn_op[slot], m_rpn_val[slot], m_rpn_len[slot],
                          x, deg_mode, y_out);
}

static void __attribute__((target("arm"), optimize("O2")))
refineRpnPlotEdges(const uint8_t *ops, const double *vals, int len,
                   double x_min, double dx, int samples, bool deg_mode,
                   CalcPlotData *out) {
    out->edge_count = 0;
    for (int i = 0; i < samples - 1; i++) {
        bool ok_a = std::isfinite(out->y[i]);
        bool ok_b = std::isfinite(out->y[i + 1]);
        if (ok_a == ok_b) continue;
        if (out->edge_count >= CALC_PLOT_MAX_EDGES) break;

        double x_good = x_min + dx * (double)(ok_a ? i : (i + 1));
        double x_bad  = x_min + dx * (double)(ok_a ? (i + 1) : i);
        double y_start = (double)(ok_a ? out->y[i] : out->y[i + 1]);
        (void)evalRpnProgram(ops, vals, len, x_good, deg_mode, &y_start);

        double x_start = x_good;
        double y_good  = y_start;
        double step_dy = 0.0;

        /* Stage 1: 14 bisections shrink domain boundary uncertainty by 1/16384 px */
        for (int k = 0; k < 14; k++) {
            double xm = 0.5 * (x_good + x_bad);
            double ym = 0.0;
            if (evalRpnProgram(ops, vals, len, xm, deg_mode, &ym) && fabs(ym) < 1e30) {
                step_dy = ym - y_good;
                x_good = xm;
                y_good = ym;
            } else {
                x_bad = xm;
            }
        }

        /* Stage 2: continue halving on diverging domain asymptotes (e.g. ln(x), 1/sqrt(x))
         * while bounded curves like sqrt(1-x^2) have decaying step_dy and stop above. */
        if (fabs(y_good - y_start) > 0.5 && fabs(step_dy) > 0.08 && fabs(y_good) < 1e4) {
            for (int k = 0; k < 44; k++) {
                double xm = 0.5 * (x_good + x_bad);
                if (xm == x_good || xm == x_bad) break;
                double ym = 0.0;
                if (evalRpnProgram(ops, vals, len, xm, deg_mode, &ym) && fabs(ym) < 1e4) {
                    step_dy = ym - y_good;
                    x_good = xm;
                    y_good = ym;
                    if (fabs(step_dy) <= 0.05) break;
                } else {
                    x_bad = xm;
                }
            }
        }

        CalcPlotEdge &e = out->edges[out->edge_count++];
        e.x0 = x_start;
        e.y0 = y_start;
        e.x1 = x_good;
        e.y1 = y_good;
    }
}

bool __attribute__((target("arm"), optimize("O2")))
CalcEngine::evalPlotFast(double x_min, double x_max, int samples, bool deg_mode,
                              CalcPlotData *out, int slot) const {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS || !m_rpn_valid[slot] || out == NULL) {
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
        bool ok = evalRpnProgram(ops, vals, len, xv, deg_mode, &yv) && fabs(yv) < 1e30;
        if (ok) {
            out->y[i] = (float)yv;
            finite_cnt++;
        } else {
            out->y[i] = NAN;
        }
        if (i > 0 && ok != prev_ok) {
            any_transition = true;
        }
        prev_ok = ok;
    }

    if (any_transition && finite_cnt > 0) {
        refineRpnPlotEdges(ops, vals, len, x_min, dx, samples, deg_mode, out);
    }

    computeAutoYRange(out->y, samples, &out->y_min_auto, &out->y_max_auto);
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
    m_plot_res.count = m_req_samples;
    for (int i = 0; i < CALC_PLOT_MAX_SAMPLES; i++) {
        m_plot_res.y[i] = NAN;
    }
    m_rpn_valid[slot] = false;
    m_rpn_len[slot] = 0;

    if (ctx == NULL) {
        strncpy(m_plot_res.err_msg, "CAS unavailable", sizeof(m_plot_res.err_msg) - 1U);
        m_busy = false;
        m_plot_ready = true;
        return;
    }

    giac::angle_radian(!m_req_deg, ctx);
    giac::approx_mode(false, ctx);
    giac::first_error_line(0, ctx);

    /* Strip leading "y=" or "f(x)=" if user typed an equation */
    const char *raw_expr = m_req_expr;
    while (*raw_expr == ' ') raw_expr++;
    if ((raw_expr[0] == 'y' || raw_expr[0] == 'Y') && raw_expr[1] == '=') {
        raw_expr += 2;
    } else if (strncmp(raw_expr, "f(x)=", 5) == 0 || strncmp(raw_expr, "F(x)=", 5) == 0) {
        raw_expr += 5;
    }

    /* Fast path check: if raw_expr already compiles to RPN and references no CAS commands,
     * still evaluate symbolically once so diff(...), user vars, or simplify work seamlessly. */
    giac::gen g(expandBareAns(raw_expr), ctx);
    bool syntax_err = (giac::first_error_line(ctx) != 0) && giac::is_undef(g);

    if (syntax_err) {
        strncpy(m_plot_res.simplified_expr, raw_expr, CALC_EXPR_MAX - 1U);
        strncpy(m_plot_res.err_msg, "Syntax error", sizeof(m_plot_res.err_msg) - 1U);
        m_busy = false;
        m_plot_ready = true;
        return;
    }

    giac::gen g_eval = wrapAutoSimplify(g, ctx);
    giac::gen ge = giac::eval(g_eval, 1, ctx);
    if (m_aborted || giac::ctrl_c || giac::interrupted) {
        m_plot_res.aborted = true;
        strncpy(m_plot_res.err_msg, "Interrupted", sizeof(m_plot_res.err_msg) - 1U);
        giac::ctrl_c = giac::interrupted = giac::kbd_interrupted = false;
        m_busy = false;
        m_plot_ready = true;
        return;
    }

    expression = ge;
    std::string simp_str = (!giac::is_undef(ge)) ? ge.print(ctx) : std::string(raw_expr);
    sanitizeText(simp_str, m_plot_res.simplified_expr, CALC_EXPR_MAX);

    /* Try compiling simplified expression into fast pure-C RPN (< 2 ms per 256-px redraw!) */
    if (compileRpn(slot, m_plot_res.simplified_expr) || compileRpn(slot, raw_expr)) {
        evalPlotFast(m_req_xmin, m_req_xmax, m_req_samples, m_req_deg, &m_plot_res, slot);
        m_busy = false;
        m_plot_ready = true;
        return;
    }

    /* Fallback: sample 64 points with Giac evalf_double(subst(ge, x, xv)) and interpolate */
    const int coarse_n = 64;
    float coarse_y[coarse_n];
    giac::identificateur x_id("x");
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
                m_plot_res.y[i] = coarse_y[coarse_n - 1];
            } else if (std::isfinite(coarse_y[idx]) && std::isfinite(coarse_y[idx + 1])) {
                m_plot_res.y[i] = coarse_y[idx] + frac * (coarse_y[idx + 1] - coarse_y[idx]);
            } else {
                m_plot_res.y[i] = NAN;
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

            CalcPlotEdge &e = m_plot_res.edges[m_plot_res.edge_count++];
            e.x0 = x_start;
            e.y0 = y_start;
            e.x1 = x_good;
            e.y1 = y_good;
        }
        computeAutoYRange(m_plot_res.y, out_n, &m_plot_res.y_min_auto, &m_plot_res.y_max_auto);
        m_plot_res.valid = (finite_cnt > 0);
        if (!m_plot_res.valid) {
            strncpy(m_plot_res.err_msg, "Cannot plot expression", sizeof(m_plot_res.err_msg) - 1U);
        }
    }

    giac::ctrl_c = false;
    giac::interrupted = false;
    giac::kbd_interrupted = false;
    m_busy = false;
    m_plot_ready = true;
}

void CalcEngine::runPlotRootJob(const giac::gen *expressions) {
    giac::context *ctx = static_cast<giac::context *>(m_ctx);
    const bool intersection = m_root_res.intersection;
    m_root_res.found = false;
    if (ctx != NULL) {
        giac::angle_radian(!m_req_deg, ctx);
        giac::identificateur x_id("x");
        auto eval = [&](int slot, double x, double &y) -> bool {
            if (m_aborted || giac::ctrl_c || giac::interrupted) return false;
            if (hasFastPlot(slot)) return evalPlotPointFast(x, m_req_deg, &y, slot);
            if (giac::is_undef(expressions[slot])) return false;

            giac::gen sub = giac::subst(expressions[slot], x_id, giac::gen(x), false, ctx);
            giac::gen val = giac::evalf_double(sub, 1, ctx);
            if (val.type == giac::_DOUBLE_) y = val._DOUBLE_val;
            else if (val.type == giac::_INT_) y = val.val;
            else return false;
            return std::isfinite(y);
        };
        auto sample = [&](CalcRootPoint &point) -> bool {
            if (!eval(0, point.x, point.y)) return false;
            double y2 = 0.0;
            if (intersection && !eval(1, point.x, y2)) return false;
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
    m_busy = false;
    m_root_ready = true;
}

void CalcEngine::computeAutoYRange(const float *y, int count,
                                   float *out_ymin, float *out_ymax) {
    if (out_ymin == NULL || out_ymax == NULL) return;
    if (y == NULL || count <= 0) {
        *out_ymin = -5.0f;
        *out_ymax = 5.0f;
        return;
    }

    int max_n = (count < CALC_PLOT_MAX_SAMPLES) ? count : CALC_PLOT_MAX_SAMPLES;
    float *vals = static_cast<float *>(malloc((size_t)max_n * sizeof(float)));
    if (vals == NULL) {
        /* Fallback: O(1)-space min/max scan without allocating on caller stack */
        float lo = 1e12f, hi = -1e12f;
        int n = 0;
        for (int i = 0; i < max_n; i++) {
            if (std::isfinite(y[i]) && fabsf(y[i]) < 1e12f) {
                if (y[i] < lo) lo = y[i];
                if (y[i] > hi) hi = y[i];
                n++;
            }
        }
        if (n == 0) {
            *out_ymin = -5.0f;
            *out_ymax = 5.0f;
        } else {
            float span = hi - lo;
            if (span < 1e-4f) {
                float mid = 0.5f * (lo + hi);
                lo = mid - 2.0f;
                hi = mid + 2.0f;
            } else {
                lo -= span * 0.15f;
                hi += span * 0.15f;
            }
            *out_ymin = (lo < -1e6f) ? -1e6f : lo;
            *out_ymax = (hi > 1e6f) ? 1e6f : hi;
        }
        return;
    }

    int n = 0;
    for (int i = 0; i < max_n; i++) {
        if (std::isfinite(y[i]) && fabsf(y[i]) < 1e12f) {
            vals[n++] = y[i];
        }
    }

    if (n == 0) {
        free(vals);
        *out_ymin = -5.0f;
        *out_ymax = 5.0f;
        return;
    }

    std::sort(vals, vals + n);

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

    if (lo < -1e6f) lo = -1e6f;
    if (hi > 1e6f) hi = 1e6f;
    free(vals);
    *out_ymin = lo;
    *out_ymax = hi;
}
