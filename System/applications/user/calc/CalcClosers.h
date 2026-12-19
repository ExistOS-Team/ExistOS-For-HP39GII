#pragma once

#include <stdint.h>
#include <string.h>
#include "CalcEngine.h"

// Provenance belongs to one edit buffer, never to clipboard, history or
// stored equations. One bit per byte, for generated delimiters and optional template commas.
struct EditorClosers {
    static_assert(CALC_EXPR_MAX<=255, "one-byte expression offsets");
    uint32_t bits[(CALC_EXPR_MAX+31)/32];
    uint8_t count;

    void clear() { memset(this,0,sizeof(*this)); }
    bool has(unsigned at) const { return count && (bits[at/32] & (1u<<(at%32))); }
    void add(unsigned at) { bits[at/32] |= 1u<<(at%32); ++count; }
    void remove(unsigned at) { bits[at/32] &= ~(1u<<(at%32)); --count; }

    // The editor has already checked capacity. Walk in memmove order.
    void insert(int at, int old_len, int n) {
        if (count) for (int i=old_len-1;i>=at;--i)
            if (has(i)) { remove(i); add(i+n); }
    }
    void erase(int at, int old_len, int n) {
        if (!count) return;
        for (int i=at;i<old_len;++i)
            if (has(i)) { remove(i); if (i>=at+n) add(i-n); }
    }
};

