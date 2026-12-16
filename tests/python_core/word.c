/* Host-only oracle for the actual VM dispatch adapter with the vendor's tag
 * macros. Uses the native tag range here. tests/arm/python_core.py tests the
 * distinct ARM int32 range, dynamic maps, attributes, AST and exceptions. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#define HP39_VM_WORDS 1
#include "hp39_vm_fast.h"
#undef mp_binary_op
struct _mp_obj_bool_t { uintptr_t sentinel; };
const struct _mp_obj_bool_t mp_const_true_obj = {1}, mp_const_false_obj = {2};
static mp_binary_op_t wantop;
static mp_obj_t wantx, wanty;
static unsigned fallbacks;
mp_obj_t mp_binary_op(mp_binary_op_t op, mp_obj_t lhs, mp_obj_t rhs) {
    assert(op == wantop && lhs == wantx && rhs == wanty);
    ++fallbacks;
    return MP_OBJ_NULL;
}
static void check(mp_binary_op_t op, mp_obj_t x, mp_obj_t y, mp_obj_t result) {
    wantop = op; wantx = x; wanty = y;
    const unsigned n = fallbacks;
    assert(hp39_fast_binary(op, x, y) == result);
    assert(fallbacks - n == (result == MP_OBJ_NULL));
}
static mp_obj_t exact(__int128 x) {
    return x >= MP_SMALL_INT_MIN && x <= MP_SMALL_INT_MAX
        ? MP_OBJ_NEW_SMALL_INT((mp_int_t)x) : MP_OBJ_NULL;
}
static void pair(mp_int_t a, mp_int_t b) {
    mp_obj_t x = MP_OBJ_NEW_SMALL_INT(a), y = MP_OBJ_NEW_SMALL_INT(b);
    assert(MP_OBJ_SMALL_INT_VALUE(x) == a && MP_OBJ_SMALL_INT_VALUE(y) == b);
    check(MP_BINARY_OP_LESS, x, y, mp_obj_new_bool(a < b));
    check(MP_BINARY_OP_LESS_EQUAL, x, y, mp_obj_new_bool(a <= b));
    check(MP_BINARY_OP_MORE, x, y, mp_obj_new_bool(a > b));
    check(MP_BINARY_OP_MORE_EQUAL, x, y, mp_obj_new_bool(a >= b));
    check(MP_BINARY_OP_EQUAL, x, y, mp_obj_new_bool(a == b));
    check(MP_BINARY_OP_NOT_EQUAL, x, y, mp_obj_new_bool(a != b));
    check(MP_BINARY_OP_ADD, x, y, exact((__int128)a+b));
    check(MP_BINARY_OP_INPLACE_ADD, x, y, exact((__int128)a+b));
    check(MP_BINARY_OP_SUBTRACT, x, y, exact((__int128)a-b));
    check(MP_BINARY_OP_INPLACE_SUBTRACT, x, y, exact((__int128)a-b));
    check(MP_BINARY_OP_MULTIPLY, x, y, exact((__int128)a*b));
    check(MP_BINARY_OP_INPLACE_MULTIPLY, x, y, exact((__int128)a*b));
    check(MP_BINARY_OP_XOR, x, y, MP_OBJ_NULL);
    check(MP_BINARY_OP_ADD, mp_const_true, y, MP_OBJ_NULL);
    check(MP_BINARY_OP_EQUAL, x, mp_const_false, MP_OBJ_NULL);
}
int main(void) {
    const mp_int_t nums[] = { MP_SMALL_INT_MIN, MP_SMALL_INT_MIN+1, -1073741824,
        -65536, -32768, -3, -2, -1, 0, 1, 2, 3, 32767, 32768, 65536,
        1073741823, MP_SMALL_INT_MAX-1, MP_SMALL_INT_MAX };
    for (size_t i=0; i<MP_ARRAY_SIZE(nums); ++i)
        for (size_t j=0; j<MP_ARRAY_SIZE(nums); ++j)
            pair(nums[i], nums[j]);
    uint64_t state=UINT64_C(0x293489ba6039f175);
    for (unsigned i=0; i<4096; i++) {
        state=state*UINT64_C(6364136223846793005)+1;
        mp_int_t a=(mp_int_t)(state>>2);
        state=state*UINT64_C(6364136223846793005)+1;
        mp_int_t b=(mp_int_t)(state>>2);
        pair((i&1) ? -a : a, (i&2) ? -b : b);
    }
    printf("VM tagged binary: 4420 pairs, %u delegated calls\n", fallbacks);
    return 0;
}
