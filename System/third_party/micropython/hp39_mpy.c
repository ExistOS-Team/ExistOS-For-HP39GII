#include "hp39_mpy.h"

#include <stdint.h>
#include <math.h>
#include <string.h>

#include "py/compile.h"
#include "py/gc.h"
#include "py/runtime.h"
#include "py/cstack.h"
#include "shared/runtime/gchelper.h"
#include "shared/readline/readline.h"

#define VM_BUDGET 1000000u
#define STACK_LIMIT (12u * 1024u)

static struct {
    void *ctx;
    void (*out)(void *, const char *, size_t);
    int (*poll)(void *);
    int (*read_line)(void *, char *, size_t);
    int (*show_data)(void *, const double *, const double *, size_t);
    unsigned remaining;
    const char *stop;
    bool active;
#ifdef HP39_VM_QSTR_HINT
    uint8_t map_slot[16];
#endif
} runner;

#ifdef HP39_VM_QSTR_HINT
mp_map_elem_t *hp39_map_uncached(mp_map_t *, mp_obj_t, mp_map_lookup_kind_t);

// Indexed only by interned-string ID. A hint is an integer, never a map,
// key, value or arena pointer, and is checked against the current table.
// A collision, rehash or deletion is a miss unless the key is still there.
// This saves a software remainder on hits, unlike a slot % alloc cache.
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
mp_map_elem_t *mp_map_lookup(mp_map_t *map, mp_obj_t index, mp_map_lookup_kind_t kind) {
    if (mp_obj_is_qstr(index) && kind <= MP_MAP_LOOKUP_ADD_IF_NOT_FOUND &&
        map->all_keys_are_qstrs && !map->is_ordered && !map->is_fixed) {
        const size_t id = MP_OBJ_QSTR_VALUE(index) % sizeof(runner.map_slot);
        const size_t pos = runner.map_slot[id];
        if (pos < map->alloc && map->table[pos].key == index) {
            return map->table + pos;
        }
        mp_map_elem_t *found = hp39_map_uncached(map, index, kind);
        if (found) {
            // Insertion can change map->table. Use the post-lookup base;
            // a slot above 255 is valid, but cannot fit in the hint.
            size_t off = found - map->table;
            if (off <= UINT8_MAX) {
                runner.map_slot[id] = (uint8_t)off;
            }
        }
        return found;
    }
    return hp39_map_uncached(map, index, kind);
}
#endif

void mp_hal_stdout_tx_strn_cooked(const char *s, size_t len) {
    if (runner.out) {
        runner.out(runner.ctx, s, len);
    }
}

void hp39_mpy_checkpoint(void) {
    if (runner.remaining == 0) {
        runner.stop = "Execution budget exhausted.\n";
        nlr_jump_abort();
    }
    --runner.remaining;
    int action = runner.poll ? runner.poll(runner.ctx) : 0;
    if (action >= 2) {
        runner.stop = "Execution stopped.\n";
        nlr_jump_abort();
    }
    if (action == 1) {
        /* Use the VM's preallocated exception, even with a full heap. */
        mp_sched_keyboard_interrupt();
        mp_handle_pending(MP_HANDLE_PENDING_CALLBACKS_AND_EXCEPTIONS);
    }
}

// modbuiltins.c prints the prompt and creates the Python str. Only the
// foreground application consumes keys. Escape aborts the whole VM, even
// if a script wraps input() in a broad except clause.
int hp39_mpy_readline(vstr_t *line, const char *prompt) {
    (void)prompt;
    char buf[HP39_MPY_INPUT_MAX];
    hp39_mpy_checkpoint();
    int n = runner.read_line ? runner.read_line(runner.ctx, buf, sizeof(buf)) : -1;
    if (n < 0) mp_hal_stdout_tx_strn_cooked("\n", 1);
    if (n == -1) return CHAR_CTRL_D;
    if (n < 0 || (size_t)n > sizeof(buf)) {
        runner.stop = "Execution stopped.\n";
        nlr_jump_abort();
    }
    hp39_mpy_checkpoint();
    vstr_add_strn(line, buf, (size_t)n);
    if (n) mp_hal_stdout_tx_strn_cooked(buf, (size_t)n);
    mp_hal_stdout_tx_strn_cooked("\n", 1);
    return 0;
}

// Accept only built-in data types: no iterators, conversions via user code,
// references into the GC arena, commands, file paths or Calc slot names.
static mp_obj_t hp39_show_data(size_t argc, const mp_obj_t *argv) {
    hp39_mpy_checkpoint();
    double values[2][HP39_MPY_ROWS];
    size_t rows = 0;
    for (size_t j = 0; j < argc; ++j) {
        mp_obj_t *items;
        size_t n;
        mp_obj_get_array(argv[j], &n, &items);
        if (!n || n > HP39_MPY_ROWS || (j && n != rows)) {
            mp_raise_ValueError(MP_ERROR_TEXT("expected 1..24 rows, same length"));
        }
        rows = n;
        for (size_t i = 0; i < n; ++i) {
            mp_obj_t item = items[i];
            bool integer = mp_obj_is_int(item);
            if (!integer && !mp_obj_is_float(item)) {
                mp_raise_TypeError(MP_ERROR_TEXT("expected int or float"));
            }
            double x = mp_obj_get_float(item);
            // Strictly less than 2^53: an adjacent, out-of-range integer can
            // itself round to 2^53. Floats explicitly request approximation.
            if (integer && fabs(x) >= 9007199254740992.0) {
                mp_raise_msg(&mp_type_OverflowError, MP_ERROR_TEXT("need abs(int) < 2**53"));
            }
            if (!isfinite(x)) {
                mp_raise_ValueError(MP_ERROR_TEXT("expected finite numbers"));
            }
            values[j][i] = x;
        }
    }
    if (!runner.show_data) {
        mp_raise_msg(&mp_type_RuntimeError, MP_ERROR_TEXT("data view disabled"));
    }
    if (!runner.show_data(runner.ctx, values[0], argc == 2 ? values[1] : NULL, rows)) {
        mp_raise_msg(&mp_type_MemoryError, MP_ERROR_TEXT("data view allocation"));
    }
    return mp_const_none;
}
MP_DEFINE_CONST_FUN_OBJ_VAR_BETWEEN(hp39_show_data_obj, 1, 2, hp39_show_data);

void gc_collect(void) {
    gc_collect_start();
    gc_helper_collect_regs_and_stack();
    gc_collect_end();
}

void nlr_jump_fail(void *val) {
    (void)val;
    /* Every entry is protected. Reaching this means runtime corruption, not
     * a recoverable script exception. Do not continue on a damaged stack. */
    __builtin_trap();
}

static void print_exception(void *exc, unsigned *error_line) {
    nlr_buf_t guard;
    if (nlr_push(&guard) == 0) {
        mp_obj_t obj = MP_OBJ_FROM_PTR(exc);
        if (error_line && mp_obj_is_exception_instance(obj)) {
            // v1.28: (file, line, block) triples, innermost first; see
            // mp_obj_print_exception. Ignore generated code and user text.
            size_t n, *frames;
            mp_obj_exception_get_traceback(obj, &n, &frames);
            if (n >= 3 && n % 3 == 0 && frames[0] == MP_QSTR__lt_stdin_gt_
                && frames[1] <= HP39_MPY_SOURCE_MAX) {
                *error_line = (unsigned)frames[1];
            }
        }
        mp_obj_print_exception(&mp_plat_print, obj);
        nlr_pop();
    } else {
        static const char text[] = "Python exception (unable to display traceback).\n";
        mp_hal_stdout_tx_strn_cooked(text, sizeof(text) - 1);
    }
}

int hp39_mpy_run(const char *src, size_t len, void *heap, size_t bytes, void *ctx,
                 void (*out)(void *, const char *, size_t), int (*poll)(void *),
                 int (*read_line)(void *, char *, size_t),
                 int (*show_data)(void *, const double *, const double *, size_t),
                 unsigned *error_line) {
    if (error_line) *error_line = 0;
    if (!src || !heap || len > HP39_MPY_SOURCE_MAX || bytes < 16u * 1024u ||
        bytes > 24u * 1024u || ((uintptr_t)heap & 7u) || runner.active) {
        return -1;
    }
    int stack_top;
    nlr_buf_t nlr;
    runner.active = true;
    runner.ctx = ctx;
    runner.out = out;
    runner.poll = poll;
    runner.read_line = read_line;
    runner.show_data = show_data;
    runner.remaining = VM_BUDGET;
    memset(&mp_state_ctx, 0, sizeof(mp_state_ctx));
    mp_cstack_init_with_top(&stack_top, STACK_LIMIT);
    gc_init(heap, (uint8_t *)heap + bytes);

    int result;
    if (nlr_push(&nlr) == 0) {
        mp_init();
        MP_STATE_VM(nlr_abort) = &nlr;
        hp39_mpy_checkpoint();
        mp_lexer_t *lex = mp_lexer_new_from_str_len(MP_QSTR__lt_stdin_gt_, src, len, 0);
        qstr source_name = lex->source_name;
        mp_parse_tree_t tree = mp_parse(lex, MP_PARSE_FILE_INPUT);
        mp_call_function_0(mp_compile(&tree, source_name, false));
        mp_deinit();
        nlr_pop();
        result = 0;
    } else {
        if (runner.stop) {
            mp_hal_stdout_tx_strn_cooked(runner.stop, strlen(runner.stop));
            result = 2;
        } else {
            print_exception(nlr.ret_val, error_line);
            result = 1;
        }
        mp_deinit();
    }
    memset(&mp_state_ctx, 0, sizeof(mp_state_ctx));
    memset(&runner, 0, sizeof(runner));
    return result;
}

#if defined(HP39_VM_NAMES) && defined(HP39_VM_QSTR_HINT)
/* Existing, live mutable locals/globals only. No cold lookup or insertion
 * here: a changed map, stale hint, masked builtin or delete always resolves
 * through the normal runtime. The sole retained state is the old slot byte. */
static inline mp_map_elem_t *hp39_live_slot(mp_obj_dict_t *dict, qstr qst) {
    mp_map_t *map = &dict->map;
    const size_t pos = runner.map_slot[qst % sizeof(runner.map_slot)];
    if (map->all_keys_are_qstrs && !map->is_ordered && !map->is_fixed &&
        pos < map->alloc && map->table[pos].key == MP_OBJ_NEW_QSTR(qst)) {
        return map->table + pos;
    }
    return NULL;
}
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
mp_obj_t hp39_name_hit(qstr qst, bool global) {
    const mp_map_elem_t *e = hp39_live_slot(global ? mp_globals_get() : mp_locals_get(), qst);
    if (e) {
        return e->value;
    }
    return global ? mp_load_global(qst) : mp_load_name(qst);
}
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"), optimize("O2")))
#endif
void hp39_name_put(qstr qst, mp_obj_t value, bool global) {
    mp_map_elem_t *e = hp39_live_slot(global ? mp_globals_get() : mp_locals_get(), qst);
    if (e) {
        e->value = value;
    } else if (global) {
        mp_store_global(qst, value);
    } else {
        mp_store_name(qst, value);
    }
}
#endif
