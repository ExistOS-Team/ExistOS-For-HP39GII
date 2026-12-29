#include "SheetBridge.h"
#include "SheetCodec.h"
#include "../calc/CalcDecimal.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"
#include "sys_llapi.h"
#include "filesystem/fatfs/ff.h"
#include "hp39_mpy.h"
#include <stdlib.h>
#include <stdio.h>
extern "C" bool SystemAcquireCasStack(StackType_t **, uint32_t *, StaticTask_t **);
extern "C" void SystemReleaseCasStack(void);
namespace sheet {
void interruptCAS();
bool evaluateCAS(const char *query, char (&out)[96]);
bool formatParamKv(const Book &b, char *out, size_t cap) {
    if (!out || !cap)
        return false;
    size_t pos = 0;
    out[0] = 0;
    for (unsigned i = 0; i < b.count; i++) {
        if (b.rule[i].kind() != Param || !isfinite(b.rule[i].value))
            continue;
        char num[32];
        calc_decimal::format(num, b.rule[i].value, 12);
        int n = snprintf(out + pos, cap - pos, "%s=%s\n", b.rule[i].name, num);
        if (n <= 0 || pos + size_t(n) >= cap)
            return pos > 0;
        pos += size_t(n);
    }
    return true;
}
static bool parseKvLines(const char *raw, PyKvResult &res) {
    memset(&res, 0, sizeof(res));
    if (!raw)
        return false;
    size_t rl = strlen(raw);
    if (rl >= sizeof res.raw)
        rl = sizeof res.raw - 1;
    memcpy(res.raw, raw, rl);
    res.raw[rl] = 0;
    const char *p = raw;
    while (*p && res.count < PyKvResult::MaxOut) {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
            p++;
        if (!*p)
            break;
        const char *eol = strchr(p, '\n');
        size_t len = eol ? size_t(eol - p) : strlen(p);
        while (len && p[len - 1] == '\r')
            len--;
        if (len > 5 && !strncmp(p, "@out ", 5)) {
            char line[64];
            size_t sl = len - 5;
            if (sl < sizeof line) {
                memcpy(line, p + 5, sl);
                line[sl] = 0;
                char *eq = strchr(line, '=');
                if (eq) {
                    *eq++ = 0;
                    double val = 0;
                    if (identifier(line) && number(eq, val)) {
                        copy(res.keys[res.count], line);
                        res.values[res.count] = val;
                        res.count++;
                    }
                }
            }
        }
        if (!eol)
            break;
        p = eol + 1;
    }
    return true;
}
struct Task {
    char *source;
    const char *query;
    size_t length;
    char input[512];
    char output[320];
    size_t inPos;
    size_t expectEcho;
    char expectBuf[64];
    size_t echoPos;
    bool kvMode;
    bool eofSent;
    void *arena;
    uint32_t start;
    volatile bool stop, done;
    bool success, overflow;
    static int poll(void *p) {
        Task &j = *(Task *)p;
        if (ll_get_time_ms() - j.start >= 5000 || ll_vm_is_key_down(KEY_ON) || ll_vm_is_key_down(KEY_F6))
            j.stop = true;
        return j.stop ? 2 : 0;
    }
    static int in(void *p, char *s, size_t n) {
        Task &j = *(Task *)p;
        if (j.eofSent)
            return -1;
        if (!j.kvMode) {
            size_t il = strlen(j.input);
            if (j.inPos || il > n)
                return -1;
            if (j.output[0])
                j.overflow = true;
            j.inPos = il;
            j.eofSent = true;
            memcpy(s, j.input, il);
            j.expectEcho = il < sizeof(j.expectBuf) ? il : sizeof(j.expectBuf);
            memcpy(j.expectBuf, j.input, j.expectEcho);
            j.echoPos = 0;
            return int(il);
        }
        const char *cur = j.input + j.inPos;
        if (!*cur) {
            // Send blank terminator line so loops checking "if not ln.strip(): break" exit cleanly.
            j.eofSent = true;
            j.expectEcho = 0;
            j.echoPos = 0;
            return 0;
        }
        const char *nl = strchr(cur, '\n');
        size_t len = nl ? size_t(nl - cur) : strlen(cur);
        if (len > n)
            return -1;
        memcpy(s, cur, len);
        j.inPos += nl ? len + 1 : len;
        j.expectEcho = len < sizeof(j.expectBuf) ? len : sizeof(j.expectBuf);
        memcpy(j.expectBuf, cur, j.expectEcho);
        j.echoPos = 0;
        return int(len);
    }
    static void out(void *p, const char *s, size_t n) {
        Task &j = *(Task *)p;
        if (!j.kvMode && j.inPos > 0 && j.echoPos <= j.expectEcho) {
            const char *wanted = j.echoPos ? "\n" : j.expectBuf;
            size_t wl = j.echoPos ? 1 : j.expectEcho;
            if (n != wl || memcmp(s, wanted, n))
                j.overflow = true;
            j.echoPos += n;
            return;
        }
        if (j.kvMode && j.inPos > 0 && j.echoPos <= j.expectEcho) {
            if (j.echoPos < j.expectEcho && n <= j.expectEcho - j.echoPos &&
                !memcmp(s, j.expectBuf + j.echoPos, n)) {
                j.echoPos += n;
                return;
            }
            if (j.echoPos == j.expectEcho && n == 1 && s[0] == '\n') {
                j.echoPos++;
                return;
            }
            j.echoPos = j.expectEcho + 1;
        }
        size_t i = strlen(j.output);
        if (i + n >= sizeof j.output || memchr(s, 0, n)) {
            j.overflow = true;
            return;
        }
        memcpy(j.output + i, s, n);
        j.output[i + n] = 0;
    }
    static void work(void *p) {
        Task &j = *(Task *)p;
        if (j.source) {
            unsigned line = 0;
            int status = hp39_mpy_run_transfer(j.source, j.length, j.arena, 16384, &j, out, poll, in,
                                               nullptr, &line, nullptr, nullptr, nullptr, nullptr);
            j.success = !status && !j.overflow;
        } else {
            char small[96] = {};
            j.success = evaluateCAS(j.query, small);
            if (j.success)
                strcpy(j.output, small);
        }
        taskENTER_CRITICAL();
        j.done = true;
        taskEXIT_CRITICAL();
        for (;;)
            vTaskSuspend(nullptr);
    }
    bool load(const char *path) {
        if (!safePath(path) || strncmp(path, "/packs/", 7) || strlen(path) < 11 ||
            strcmp(path + strlen(path) - 3, ".py"))
            return false;
        auto f = (FIL *)calloc(1, sizeof(FIL));
        if (!f)
            return false;
        bool ok = false;
        if (f_open(f, path, FA_READ) == FR_OK) {
            length = f_size(f);
            UINT n = 0;
            if (length && length <= 8192 && (source = (char *)malloc(length)) && (arena = malloc(16384)))
                ok = f_read(f, source, length, &n) == FR_OK && n == length;
            if (f_close(f) != FR_OK)
                ok = false;
        }
        free(f);
        return ok;
    }
};
static bool runTask(Task *j, bool isPy) {
    StackType_t *stack = nullptr;
    StaticTask_t *tcb = nullptr;
    uint32_t words = 0;
    if (SystemAcquireCasStack(&stack, &words, &tcb)) {
        j->start = ll_get_time_ms();
        auto task = xTaskCreateStatic(Task::work, "Sheet", words, j, configMAX_PRIORITIES - 3, stack, tcb);
        if (task) {
            while (!j->done) {
                if (ll_vm_is_key_down(KEY_ON) || ll_vm_is_key_down(KEY_F6) ||
                    ll_get_time_ms() - j->start >= 5000) {
                    j->stop = true;
                    if (!isPy)
                        interruptCAS();
                }
                vTaskDelay(1);
            }
            vTaskDelete(task);
        }
        SystemReleaseCasStack();
    }
    return j->done && j->success && !j->stop;
}
bool execute(const char *path, const char *query, double input, char (&output)[96]) {
    if ((!path && !query) || (path && !isfinite(input)))
        return false;
    auto j = (Task *)calloc(1, sizeof(Task));
    if (!j)
        return false;
    j->query = query;
    j->kvMode = false;
    bool ok = false;
    if (!path || j->load(path)) {
        char num[32];
        calc_decimal::format(num, input, 17);
        strcpy(j->input, num);
        ok = runTask(j, path != nullptr);
    }
    if (ok) {
        size_t n = strlen(j->output);
        while (n && (j->output[n - 1] == '\r' || j->output[n - 1] == '\n'))
            j->output[--n] = 0;
        ok = copy(output, j->output);
    }
    free(j->arena);
    free(j->source);
    free(j);
    return ok;
}
bool executePyKv(const char *path, const char *kvInput, PyKvResult &out) {
    memset(&out, 0, sizeof(out));
    if (!path)
        return false;
    auto j = (Task *)calloc(1, sizeof(Task));
    if (!j)
        return false;
    j->kvMode = true;
    bool ok = false;
    if (j->load(path)) {
        if (kvInput) {
            size_t il = strlen(kvInput);
            if (il >= sizeof j->input)
                il = sizeof j->input - 1;
            memcpy(j->input, kvInput, il);
            j->input[il] = 0;
        }
        ok = runTask(j, true);
    }
    if (ok)
        ok = parseKvLines(j->output, out);
    free(j->arena);
    free(j->source);
    free(j);
    return ok;
}
} // namespace sheet
