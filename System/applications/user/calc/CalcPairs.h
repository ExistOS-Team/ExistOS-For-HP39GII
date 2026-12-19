#pragma once

#include "CalcClosers.h"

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

// A range may be wrapped only when both boundaries are outside
// strings and the range itself has no unclosed or crossing groups.
// Caller checks the first boundary and the editor's 191-byte limit.
static __attribute__((noinline)) bool editorBalanced(const char *s,int n) {
    char stack[CALC_EXPR_MAX];
    unsigned depth=0;
    bool quote=false;
    for (int i=0;i<n;++i) {
        const char c=s[i];
        if (c=='"') quote=!quote;
        else if (quote) {
            if (c=='\\') ++i;
        } else if (const char closer=editorClose(c)) stack[depth++]=closer;
        else if (editorRight(c) && (!depth || stack[--depth]!=c)) return false;
    }
    return !quote && !depth;
}

// A bare opener is useful for grouping an existing operand, but only
// when no outer closer can be captured. A complete nested call is safe.
static bool editorCanWrap(const char *s,int n) {
    const char c=*s;
    return ((c>='0' && c<='9') || (c>='a' && c<='z') ||
            (c>='A' && c<='Z') || c=='_' || c=='.' || c=='"') && editorBalanced(s,n);
}

// Deliberate range wrapping must never turn 1.2e-3 into 1.2e-(3), or
// sin(x) into s(in)(x) or sinsqrt((x)). Do not grow the selection behind
// the user's back. This is a lexical boundary check, not a Giac parser.
// The caller has already excluded endpoints inside a quoted string.
static bool editorCutsToken(const char *s,int at) {
    if (!at || !s[at]) return false;
    const auto digit=[](char c){ return c>='0' && c<='9'; };
    const auto alpha=[](char c){ return (c>='a' && c<='z') || (c>='A' && c<='Z') || c=='_'; };
    for (int i=0;i<at;) {
        const char c=s[i++];
        if (alpha(c)) {
            while (alpha(s[i]) || digit(s[i])) ++i;
            if (i==at && editorClose(s[i])) return true;
        } else if (digit(c) || c=='.') {
            // Keep even adjacent decimal points together during repair.
            while (digit(s[i]) || s[i]=='.') ++i;
            if ((s[i]=='e' || s[i]=='E') && (digit(s[i+1]) || s[i+1]=='+' || s[i+1]=='-')) {
                ++i;
                if (s[i]=='+' || s[i]=='-') ++i;
                while (digit(s[i]) || s[i]=='.') ++i;
            }
        }
        if (i>at) return true;
    }
    return false;
}

enum class ArgMove : uint8_t { Previous, Next, Field };

// SHIFT+Up/Down: end of the previous/next argument in the nearest
// enclosing comma-separated group. A unary call does not hide an outer
// template. A nested multi-argument group owns both directions, including
// its first/last boundary. Never cross an invalid pair or a quoted caret.
static __attribute__((noinline)) int editorArgument(const char *s,int len,int cursor,ArgMove move) {
    // A balanced group cannot be deeper than half the input length.
    struct Level { uint8_t open, previous; } path[CALC_EXPR_MAX/2];
    unsigned depth=0;
    int owner=-1, first=-1, next=-1;
    bool quote=false;
    for (int i=0;i<len;++i) {
        const char c=s[i];
        if (quote && i==cursor) return -1;
        if (c=='"') quote=!quote;
        else if (quote) {
            if (c=='\\' && ++i==cursor) return -1;
        } else if (editorClose(c)) {
            if (depth>=CALC_EXPR_MAX/2) return -1;
            path[depth++]={uint8_t(i),0};
        } else if (c==',' && depth) {
            Level &here=path[depth-1];
            if (i<cursor) here.previous=i;
            else if (here.open<cursor) {
                // First following comma starts the next argument; its
                // end is the second such comma or the matching closer.
                if (owner<0) { owner=here.open; first=i; }
                else if (owner==here.open && next<0) next=i;
            }
        } else if (editorRight(c)) {
            if (!depth) return -1;
            const Level &here=path[--depth];
            if (editorClose(s[here.open])!=c) return -1;
            if (here.open<cursor && cursor<=i && (owner==here.open || here.previous)) {
                if (move==ArgMove::Field) {
                    // The mark must already be on an edge. Do not guess
                    // which side of an interior caret the user intended.
                    const int begin=(here.previous ? here.previous : here.open)+1;
                    const int end=owner==here.open ? first : i;
                    if (cursor!=begin && cursor!=end) return -1;
                    int j=begin;
                    while (j<end && s[j]==' ') ++j;
                    return j==end ? -1 : cursor==begin ? end : begin;
                }
                if (move==ArgMove::Previous) return here.previous ? here.previous : -1;
                return owner==here.open ? (next<0 ? i : next) : -1;
            }
        }
    }
    return -1;
}

// In an argument jump, an untouched generated empty list is an input
// scaffold, not a completed value. Type inside its brackets without
// requiring a surprise extra LEFT; use the normal end for literal or
// nonempty lists and for a list that is only part of the argument.
static inline int editorFieldCaret(const char *s,int end,const EditorClosers &generated) {
    if (end<3 || !generated.count) return end;
    int q=end;
    while (q>0 && (s[q-1]==' ' || s[q-1]=='\t')) --q;
    if (q<3 || s[q-2]!='[' || s[q-1]!=']' || !generated.has(q-1)) return end;
    int l=q-2;
    while (l>0 && (s[l-1]==' ' || s[l-1]=='\t')) --l;
    if (!l || (s[l-1]!='(' && s[l-1]!=',' && s[l-1]!='[' && s[l-1]!='{')) return end;
    return q-1;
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

// A filled generated list can contain its own commas. At the pending
// closing bracket old next-arg navigation stops at that innermost
// boundary. Leave it only when it is a complete outer call argument and
// a following comma proves another argument exists.
static inline int editorListArgumentExit(const char *s,int len,int cursor,const EditorClosers &generated) {
    if (cursor<0 || cursor>=len || s[cursor]!=']' || !generated.has(cursor)) return -1;
    int right=cursor+1;
    while (right<len && (s[right]==' ' || s[right]=='\t')) ++right;
    if (right>=len || s[right]!=',') return -1;
    const int open=editorMate(s,len,cursor);
    if (open<=0 || s[open]!='[') return -1;
    int left=open;
    while (left>0 && (s[left-1]==' ' || s[left-1]=='\t')) --left;
    if (!left || (s[left-1]!='(' && s[left-1]!=',')) return -1;
    const int call=editorEnclosing(s,open);
    return call>=0 && s[call]=='(' ? cursor+1 : -1;
}

struct EditorMarks {
    int8_t first, second; // -2 missing; -3/-4 mate off left/right
    bool operator!=(EditorMarks m) const { return first!=m.first || second!=m.second; }
    bool touches(int i) const { return first==i || second==i; }
    int style(int i,bool range=false) const {
        if (range) return first<=i && i<second ? 2 : 0;
        return !touches(i) ? 0 : second==-2 ? 2 : 1;
    }
};
