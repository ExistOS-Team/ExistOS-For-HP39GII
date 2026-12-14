#pragma once

#include <stdint.h>
#include <string.h>
#include "CalcEngine.h"

// Provenance belongs to one edit buffer, never to clipboard, history or
// stored equations. One bit per byte, only for synthesized right delimiters.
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

static inline char editorClose(char c) {
    return c=='(' ? ')' : c=='[' ? ']' : c=='{' ? '}' : 0;
}
static inline bool editorRight(char c) { return c==')' || c==']' || c=='}'; }

// Giac strings use double quotes; backslash escapes exactly one next byte.
// Apostrophes are also CAS operators and are not string delimiters.
static bool editorInString(const char *s,int n) {
    bool quote=false;
    for (int i=0;i<n;++i) {
        if (s[i]=='"') quote=!quote;
        else if (quote && s[i]=='\\') ++i;
    }
    return quote;
}

// Return the partner index, -1 for an unmatched delimiter, or -2 inside
// quoted text. Never match across a malformed nesting boundary.
static __attribute__((noinline)) int editorMate(const char *s,int len,int at) {
    uint8_t stack[CALC_EXPR_MAX];
    unsigned depth=0;
    bool quote=false;
    for (int i=0;i<len;++i) {
        const char c=s[i];
        if (c=='"') quote=!quote;
        else if (quote) {
            if (at==i) return -2;
            if (c=='\\' && ++i==at) return -2;
        } else if (editorClose(c)) stack[depth++]=i;
        else if (editorRight(c)) {
            if (!depth || editorClose(s[stack[depth-1]])!=c) {
                if (i>=at) return -1;
                depth=0;
            } else {
                const int opening=stack[--depth];
                if (opening==at) return i;
                if (i==at) return opening;
            }
        }
    }
    return -1;
}

// Between delimiters, find the innermost opener. Called only on a
// deliberate jump; regular text and caret blinks do not pay for a scan.
static __attribute__((noinline)) int editorEnclosing(const char *s,int cursor) {
    uint8_t stack[CALC_EXPR_MAX];
    unsigned depth=0;
    bool quote=false;
    for (int i=0;i<cursor;++i) {
        const char c=s[i];
        if (c=='"') quote=!quote;
        else if (quote) {
            if (c=='\\') ++i;
        } else if (editorClose(c)) stack[depth++]=i;
        else if (editorRight(c)) {
            if (!depth || editorClose(s[stack[depth-1]])!=c) depth=0;
            else --depth;
        }
    }
    return quote ? -2 : depth ? stack[depth-1] : -1;
}

struct EditorMarks {
    int8_t first, second; // -2 missing; -3/-4 mate off left/right
    bool operator!=(EditorMarks m) const { return first!=m.first || second!=m.second; }
    bool touches(int i) const { return first==i || second==i; }
    int style(int i) const { return !touches(i) ? 0 : second==-2 ? 2 : 1; }
};
