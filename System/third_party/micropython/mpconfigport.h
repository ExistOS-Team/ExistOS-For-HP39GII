/* MicroPython v1.28.0 embed-port configuration for the HP39gII. */
#include <port/mpconfigport_common.h>

#define MICROPY_CONFIG_ROM_LEVEL (MICROPY_CONFIG_ROM_LEVEL_MINIMUM)
#define MICROPY_ENABLE_COMPILER (1)
#define MICROPY_ENABLE_GC (1)
#define MICROPY_PY_GC (1)
#define MICROPY_PY_SYS (0)
#define MICROPY_FLOAT_IMPL (MICROPY_FLOAT_IMPL_DOUBLE)
#define MICROPY_PY_MATH (1)
#define MICROPY_PY_MATH_SPECIAL_FUNCTIONS (0)
#define MICROPY_LONGINT_IMPL (MICROPY_LONGINT_IMPL_MPZ)
#define MICROPY_STACK_CHECK (1)
#define MICROPY_ENABLE_SOURCE_LINE (1)
#define MICROPY_KBD_EXCEPTION (1)
#define MICROPY_ENABLE_VM_ABORT (1)
#define MICROPY_ENABLE_EXTERNAL_IMPORT (0)
#define MICROPY_READER_POSIX (0)
#define MICROPY_READER_VFS (0)
#define MICROPY_PERSISTENT_CODE_LOAD (0)
#define MICROPY_PY_BUILTINS_OPEN (0)
// Use upstream input() with a bounded, foreground-owned HP39 line editor.
// The vendor port has no console, POSIX, VFS or interrupt-driven key reader.
#define MICROPY_PY_BUILTINS_INPUT (1)
#define mp_hal_readline hp39_mpy_readline
struct _vstr_t;
int hp39_mpy_readline(struct _vstr_t *line, const char *prompt);
// Result plots and explicit, staged local worksheet transfer.
extern const struct _mp_obj_fun_builtin_var_t hp39_show_data_obj;
extern const struct _mp_obj_fun_builtin_fixed_t hp39_data_col_obj, hp39_write_col_obj, hp39_matrix_get_obj, hp39_matrix_set_obj;
#define MICROPY_PORT_BUILTINS \
    { MP_ROM_QSTR(MP_QSTR_show_data), MP_ROM_PTR(&hp39_show_data_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_data_col), MP_ROM_PTR(&hp39_data_col_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_write_col), MP_ROM_PTR(&hp39_write_col_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_matrix_get), MP_ROM_PTR(&hp39_matrix_get_obj) }, \
    { MP_ROM_QSTR(MP_QSTR_matrix_set), MP_ROM_PTR(&hp39_matrix_set_obj) },
#define MICROPY_GCREGS_SETJMP (1)
#define MICROPY_VM_HOOK_INIT hp39_mpy_checkpoint();
#define MICROPY_VM_HOOK_LOOP hp39_mpy_checkpoint();
void hp39_mpy_checkpoint(void);

#ifdef HP39_VM_QSTR_HINT
// The upstream map.c implementation remains authoritative on every miss.
#define MICROPY_WRAP_MP_MAP_LOOKUP(f) hp39_map_uncached
#endif
