/* HP39 vm.c-only dispatch adapters. Include after configuration/prototypes;
 * never redefine public runtime symbols or rewrite bytecode. All misses go
 * straight to the pinned MicroPython implementation. */
#ifndef HP39_VM_SPECIALISE_H
#define HP39_VM_SPECIALISE_H
#include "py/runtime.h"
#include "py/smallint.h"

#if defined(HP39_VM_WORDS) && MICROPY_OBJ_REPR == MICROPY_OBJ_REPR_A
#if defined(__arm__) && defined(__GNUC__) && !defined(__clang__)
__attribute__((target("arm"),optimize("O2"),noinline))
#endif
static mp_obj_t hp39_fast_binary(mp_binary_op_t op, mp_obj_t lhs, mp_obj_t rhs) {
    if (mp_obj_is_small_int(lhs) && mp_obj_is_small_int(rhs)) {
        const mp_int_t a = MP_OBJ_SMALL_INT_VALUE(lhs);
        const mp_int_t b = MP_OBJ_SMALL_INT_VALUE(rhs);
        mp_int_t n;
        /* Each signed operand has one tag bit removed. Addition and
         * subtraction fit mp_int_t; a result outside the tag range must
         * go back to the original operation, never truncate to a tag. */
        switch (op) {
            case MP_BINARY_OP_LESS: return mp_obj_new_bool(a < b);
            case MP_BINARY_OP_MORE: return mp_obj_new_bool(a > b);
            case MP_BINARY_OP_LESS_EQUAL: return mp_obj_new_bool(a <= b);
            case MP_BINARY_OP_MORE_EQUAL: return mp_obj_new_bool(a >= b);
            case MP_BINARY_OP_EQUAL: return mp_obj_new_bool(a == b);
            case MP_BINARY_OP_NOT_EQUAL: return mp_obj_new_bool(a != b);
            case MP_BINARY_OP_ADD:
            case MP_BINARY_OP_INPLACE_ADD: n = a + b; break;
            case MP_BINARY_OP_SUBTRACT:
            case MP_BINARY_OP_INPLACE_SUBTRACT: n = a - b; break;
            case MP_BINARY_OP_MULTIPLY:
            case MP_BINARY_OP_INPLACE_MULTIPLY:
                if (__builtin_mul_overflow(a, b, &n)) {
                    return mp_binary_op(op, lhs, rhs);
                }
                break;
            default: return mp_binary_op(op, lhs, rhs);
        }
        if (MP_SMALL_INT_FITS(n)) {
            return MP_OBJ_NEW_SMALL_INT(n);
        }
    }
    return mp_binary_op(op, lhs, rhs);
}
#define mp_binary_op(op, a, b) hp39_fast_binary((op), (a), (b))
#endif

#if defined(HP39_VM_NAMES)
mp_obj_t hp39_name_hit(qstr qst, bool global);
void hp39_name_put(qstr qst, mp_obj_t value, bool global);
#define mp_load_name(qst) hp39_name_hit((qst), false)
#define mp_load_global(qst) hp39_name_hit((qst), true)
#define mp_store_name(qst, value) hp39_name_put((qst), (value), false)
#define mp_store_global(qst, value) hp39_name_put((qst), (value), true)
#endif
#endif
