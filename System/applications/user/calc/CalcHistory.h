#pragma once

#include "CalcEngine.h"
#include <string.h>

// The engine offers S<>D only when both representations fit in 64 bytes.
// Use the tail for that second string only then. All other results can use
// the full 256 bytes without growing the 20-entry history.
struct CalcHistoryText {
    static_assert(2 * CALC_CONVERSION_MAX <= CALC_OUT_MAX, "overlapping representations");
    char result[CALC_OUT_MAX];

    bool setResult(const char *text, const char *other) {
        size_t n = strlen(text);
        if (n >= sizeof(result)) return false;
        memcpy(result, text, n + 1);
        if (n < CALC_CONVERSION_MAX) {
            char *alt = result + CALC_CONVERSION_MAX;
            size_t len = other ? strlen(other) : 0;
            if (len && len < CALC_CONVERSION_MAX) memcpy(alt, other, len + 1);
            else alt[0] = '\0';
        }
        return true;
    }

    const char *alternate() const {
        return strlen(result) < CALC_CONVERSION_MAX ? result + CALC_CONVERSION_MAX : "";
    }

    bool toggle() {
        const char *alt = alternate();
        if (!*alt) return false;
        char old[CALC_CONVERSION_MAX];
        memcpy(old, result, strlen(result) + 1);
        return setResult(alt, old);
    }
};

// Moving slot numbers instead of the entries keeps full-history appends and
// deletions within one short index array. Logical order is oldest to newest.
template<class Entry, unsigned Capacity>
class CalcHistory {
    static_assert(Capacity > 0 && Capacity <= 256, "invalid history capacity");
    Entry items[Capacity];
    uint8_t order[Capacity];

public:
    CalcHistory() {
        for (unsigned i = 0; i < Capacity; ++i) order[i] = (uint8_t)i;
    }

    Entry &operator[](unsigned i) { return items[order[i]]; }
    const Entry &operator[](unsigned i) const { return items[order[i]]; }

    void erase(unsigned i, unsigned count) {
        if (i >= count || count > Capacity) return;
        uint8_t slot = order[i];
        if (i + 1 < count) memmove(order + i, order + i + 1, count - i - 1);
        order[count - 1] = slot;
    }
};

// Reject the whole insertion on overflow. A prefix of a decimal number or
// expression can be valid on its own and yield a silently different answer.
static inline bool insertCalcText(char *buf, size_t cap, int &len, int &cursor,
                                  const char *text, int cursor_back) {
    size_t n = strlen(text);
    if (!n || len < 0 || (size_t)len >= cap || n >= cap - (size_t)len) return false;
    if (cursor < 0) cursor = 0;
    if (cursor > len) cursor = len;
    memmove(buf + cursor + n, buf + cursor, (size_t)(len - cursor + 1));
    memcpy(buf + cursor, text, n);
    len += (int)n;
    cursor += (int)n - cursor_back;
    if (cursor < 0) cursor = 0;
    if (cursor > len) cursor = len;
    return true;
}
