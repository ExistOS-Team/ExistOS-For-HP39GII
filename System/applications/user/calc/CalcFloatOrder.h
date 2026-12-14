#pragma once

#include <cstdint>
#include <cstring>
#include <limits>

// Numeric order for finite IEEE binary32 samples without an ARM soft-float
// call per comparison. Access the representation with memcpy, not aliasing.
static inline uint32_t calcFloatBits(float value) {
    static_assert(sizeof(float) == sizeof(uint32_t) &&
                  std::numeric_limits<float>::is_iec559, "binary32 required");
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static inline uint32_t calcFloatKey(uint32_t bits) {
    // Flip the sign bit for positive values; reverse order for negatives.
    return bits ^ ((0U - (bits >> 31)) | 0x80000000U);
}
