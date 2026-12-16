#pragma once

// Include after giac.h. No neighbourhood/tolerance here: the native
// default and its *exact* gen-packed round trip are the only two values.
// Digits(n) calls _cas_setup(cas_setup(ctx)); on this target that turns
// 1e-12 into 9.999999999999965e-13, even without editing epsilon.
namespace giac {
inline bool hpDefaultEpsilon(const context *ctx) {
    const double value=epsilon(ctx);
    return value==1e-12 || value==gen(1e-12)._DOUBLE_val;
}
} // namespace giac
