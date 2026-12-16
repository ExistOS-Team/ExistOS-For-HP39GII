#pragma once

#include "CalcEngine.h"
#include <string.h>

// Store two NUL-terminated strings back-to-back. Scalar alternates keep
// their original 63-byte-per-field policy. opt34 used the remaining card
// for a live matrix; opt35 reads that view from the Eval mailbox instead.
// The old packing limit is still exercised in the host ABI regression.
struct CalcHistoryText {
    static_assert(2 * CALC_CONVERSION_MAX <= CALC_OUT_MAX, "overlapping representations");
    char result[CALC_OUT_MAX];

    bool setResult(const char *text, const char *other, bool live_matrix=false) {
        size_t n = strlen(text);
        if (n >= sizeof(result)) return false;
        memcpy(result, text, n + 1);
        if (n + 1 < sizeof(result)) {
            char *alt = result + n + 1;
            size_t len = other ? strlen(other) : 0;
            if (len && len < sizeof(result)-n-1 &&
                (live_matrix || (n < CALC_CONVERSION_MAX && len < CALC_CONVERSION_MAX)))
                memcpy(alt, other, len + 1);
            else alt[0] = '\0';
        }
        return true;
    }

    const char *alternate() const {
        const size_t next = strlen(result) + 1;
        return next < sizeof(result) ? result + next : "";
    }

    // An ephemeral view, never a swap of the serialized fields. Restored
    // history and retired results cannot become the current answer again.
    enum class View : uint8_t { Archived, Original, Other };
    const char *shown(View v) const { return v==View::Other ? alternate() : result; }
    bool toggle(View &v) const {
        if (v==View::Archived || !*alternate()) return false;
        v=v==View::Original ? View::Other : View::Original;
        return true;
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

    // Search stored inputs as literal bytes, newest first or immediately
    // before the focused card. Wrap once. Only the caller's scratch changes.
    // A linear prefix table bounds a miss even for 20 long repeated strings.
    int findInput(unsigned count, int focus, const char *text, unsigned length,
                  char *scratch, unsigned room) const {
        if (!count || count > Capacity || focus < -1 || focus >= int(count) ||
            !text || !scratch || !length || length > room || length > 255 ||
            length >= sizeof(items[0].expr)) return -1;
        unsigned char *skip = reinterpret_cast<unsigned char *>(scratch);
        skip[0] = 0;
        unsigned n = 0;
        for (unsigned i = 1; i < length; ++i) {
            while (n && text[n] != text[i]) n = skip[n - 1];
            if (text[n] == text[i]) ++n;
            skip[i] = static_cast<unsigned char>(n);
        }
        unsigned index = focus < 0 ? count : unsigned(focus);
        for (unsigned left = count; left; --left) {
            if (!index) index = count;
            const auto &input = (*this)[--index].expr;
            n = 0;
            for (unsigned i = 0; i < sizeof(input) && input[i]; ++i) {
                while (n && text[n] != input[i]) n = skip[n - 1];
                if (text[n] == input[i] && ++n == length) return int(index);
            }
        }
        return -1;
    }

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
