// A deliberately conservative, side-effect-free recognizer for Calc Auto Solve.
// This is an intent classifier, not a replacement for the Giac parser.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace calc_eq {

struct Info {
    char vars[4][16] = {};
    uint8_t count = 0, rows = 0;
    bool domainCheck = false;
};

inline bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
inline bool digit(char c) { return c >= '0' && c <= '9'; }
inline bool space(char c) { return c == ' ' || c == '\t'; }

inline bool word(const char *p, size_t n, const char *const *table, size_t size) {
    for (size_t i = 0; i < size; ++i)
        if (strlen(table[i]) == n && memcmp(table[i], p, n) == 0) return true;
    return false;
}

// Accept only a literal, optionally signed and enclosed in whole groups.
// The exponent bound plus the editor's 191-byte bound rules out a decimal
// denominator that would round to zero or overflow, without FP or CAS work.
inline bool safeLiteral(const char *p, bool positiveInteger) {
    const auto skip = [](const char *q) {
        while (space(*q)) ++q;
        return q;
    };
    p = skip(p);
    unsigned depth = 0;
    bool negative = false;
    while (depth <= 24 && (*p == '(' || *p == '+' || *p == '-')) {
        if (*p == '(') ++depth;
        else if (*p == '-') negative = !negative;
        p = skip(p + 1);
    }
    if (depth > 24 || (positiveInteger && negative)) return false;
    bool nonzero = false;
    while (digit(*p)) {
        nonzero |= *p != '0';
        ++p;
    }
    if (*p == '.' && !positiveInteger) {
        ++p;
        while (digit(*p)) {
            nonzero |= *p != '0';
            ++p;
        }
    }
    if (!nonzero) return false;
    if (!positiveInteger && (*p == 'e' || *p == 'E')) {
        ++p;
        if (*p == '+' || *p == '-') ++p;
        if (!digit(*p)) return false;
        unsigned magnitude = 0;
        do {
            magnitude = magnitude * 10 + unsigned(*p++ - '0');
            if (magnitude > 100) return false;
        } while (digit(*p));
    }
    p = skip(p);
    while (depth) {
        if (*p != ')') return false;
        p = skip(p + 1);
        --depth;
    }
    // Never mistake a prefix of a power, decimal, or identifier for the
    // literal operand. A following close/comma belongs to the outer term.
    return !*p || (strchr("+-*/=),\n", *p) && !(p[0] == '*' && p[1] == '*'));
}

inline Info analyze(const char *p) {
    static const char *const constants[] = {"pi","e","i","ans","infinity","oo"};
    static const char *const functions[] = {
        "sqrt","abs","exp","ln","log","log10","sin","cos","tan","asin","acos","atan","atan2",
        "sinh","cosh","tanh"
    };
    Info result;
    unsigned depth = 0;
    bool operand = false, equality = false;
    uint32_t function_frames = 0;
    for (; *p; ++p) {
        const char c = *p;
        if (space(c)) continue;
        if (digit(c) || c == '.') {
            if (operand) return {};
            const char *q = p;
            while (digit(*q)) ++q;
            if (*q == '.') { ++q; while (digit(*q)) ++q; }
            if (q == p || (c == '.' && q == p + 1)) return {};
            if (*q == 'e' || *q == 'E') {
                ++q;
                if (*q == '+' || *q == '-') ++q;
                const char *first = q;
                while (digit(*q)) ++q;
                if (q == first) return {};
            }
            p = q - 1;
            operand = true;
        } else if (letter(c)) {
            if (operand) return {}; // no implicit multiplication
            const char *q = p + 1;
            while (letter(*q) || digit(*q) || *q == '_') ++q;
            const size_t len = q - p;
            const char *tail = q;
            while (space(*tail)) ++tail;
            if (*tail == '(') {
                if (!word(p, len, functions, sizeof(functions)/sizeof(*functions))
                    || depth == 24) return {};
                // Principal/periodic branch choices and domains are an
                // explicit CAS operation, not an unqualified Auto result.
                if (len != 3 || memcmp(p, "abs", 3)) result.domainCheck = true;
                function_frames |= 1u << depth++;
                p = tail;
                continue;
            }
            if (!word(p, len, constants, sizeof(constants)/sizeof(*constants))) {
                if (len >= sizeof(result.vars[0])) return {};
                // Only lowercase ASCII identifiers are unambiguous in this subset.
                for (size_t i=0; i<len; ++i)
                    if ((p[i] < 'a' || p[i] > 'z') && !digit(p[i])) return {};
                unsigned k = 0;
                while (k < result.count && !(strlen(result.vars[k]) == len &&
                       memcmp(result.vars[k], p, len) == 0)) ++k;
                if (k == result.count) {
                    if (k >= sizeof(result.vars)/sizeof(*result.vars)) return {};
                    memcpy(result.vars[k], p, len);
                    ++result.count;
                }
            }
            p = q - 1;
            operand = true;
        } else if (c == '(') {
            if (operand || depth == 24) return {};
            ++depth;
        } else if (c == ')') {
            if (!operand || !depth) return {};
            --depth;
            function_frames &= ~(1u << depth);
        } else if (c == ',') {
            if (!operand || !depth || !(function_frames & (1u << (depth - 1)))) return {};
            operand = false;
        } else if (c == '+' || c == '-') {
            if (p[1] == c) return {}; // not a CAS increment/decrement token
            operand = false; // prefix or infix
        } else if (c == '*' || c == '/' || c == '^') {
            if (!operand) return {};
            const bool power = c == '^' || (c == '*' && p[1] == '*');
            if (c == '*' && power) ++p;
            if ((c == '/' || power) && !result.domainCheck &&
                !safeLiteral(p + 1, power)) result.domainCheck = true;
            operand = false;
        } else if (c == '=') {
            if (!operand || depth || equality) return {};
            equality = true;
            operand = false;
        } else if (c == '\n') {
            if (depth || !equality || !operand || result.rows) return {};
            result.rows = 1;
            equality = operand = false;
        } else return {};
    }
    if (!operand || depth || !equality || !result.count) return {};
    // Names that Giac may interpret as built-in commands or constants are
    // validated again from the parsed worker-side variable list.
    ++result.rows;
    return result;
}

inline bool requiresDomainCheck(const char *draft) {
    return analyze(draft).domainCheck;
}

inline bool command(const char *expr, const Info &info, unsigned target,
                    bool solve, char *out, size_t capacity) {
    if (!capacity) return false;
    size_t pos = 0;
    const auto add = [&](const char *s) {
        const size_t n = strlen(s);
        if (n >= capacity - pos) return false;
        memcpy(out + pos, s, n);
        pos += n;
        return true;
    };
    if (!info.rows || info.rows > 2 || (solve && target >= info.count)) return false;
    if (solve && !add("solve(")) return false;
    if (info.rows == 2 && !add("[")) return false;
    for (; *expr; ++expr) {
        if (capacity - pos <= 1) return false;
        out[pos++] = *expr == '\n' ? ',' : *expr;
    }
    if (info.rows == 2 && !add("]")) return false;
    if (solve) {
        if (info.rows == 1) {
            if (!add(",") || !add(info.vars[target]) || !add(")")) return false;
        } else {
            if (info.count != 2 || !add(",[") || !add(info.vars[0]) ||
                !add(",") || !add(info.vars[1]) || !add("])")) return false;
        }
    }
    out[pos] = 0;
    return true;
}

// Explicit "Edit original" history action. Round-trip only the exact solve
// spellings the UI itself can generate, never an arbitrary solve command.
inline bool restore(const char *stored, char *draft, size_t capacity,
                    Info *restored = nullptr, unsigned *target = nullptr,
                    uint8_t *label = nullptr) {
    if (strncmp(stored, "solve(", 6) != 0) return false;
    const char *p = stored + 6;
    const bool multi = *p == '[';
    if (multi) ++p;
    unsigned depth = 0, row_breaks = 0;
    size_t pos = 0;
    if (!capacity) return false;
    for (; *p; ++p) {
        if (!depth && (*p == (multi ? ']' : ','))) break;
        if (*p == '\n') return false; // stored solve commands use commas, never literal row breaks
        if (*p == '(') ++depth;
        if (*p == ')') {
            if (!depth) return false;
            --depth;
        }
        if (pos >= capacity - 1) return false;
        if (multi && *p == ',' && !depth) {
            if (row_breaks++) return false;
            draft[pos++] = '\n';
        } else draft[pos++] = *p;
    }
    if (!*p) return false;
    draft[pos] = 0;
    const Info info = analyze(draft);
    if (info.rows != (multi ? 2u : 1u)) return false;
    // The part before the separator was copied exactly, except the
    // system comma that command() turns back from a newline. Validate only
    // the canonical suffix rather than rebuilding up to four whole commands.
    if (strlen(stored) >= 192) return false;
    unsigned index = 0;
    const char *vars = p + 1;
    if (multi) {
        if (info.count != 2 || strncmp(vars, ",[", 2)) return false;
        vars += 2;
        const size_t n = strlen(info.vars[0]), m = strlen(info.vars[1]);
        if (strncmp(vars, info.vars[0], n) || vars[n] != ',' ||
            strncmp(vars + n + 1, info.vars[1], m) ||
            strcmp(vars + n + 1 + m, "])")) return false;
    } else {
        const char *end = strchr(vars, ')');
        if (!end || end[1]) return false;
        const size_t n = end - vars;
        while (index < info.count && (strlen(info.vars[index]) != n ||
               memcmp(vars, info.vars[index], n))) ++index;
        if (index == info.count) return false;
    }
    if (restored) *restored = info;
    if (target) *target = index;
    if (label) *label = uint8_t(vars - stored);
    return true;
}

// A label is a nonzero byte offset into an immutable history expression.
// 0 is the lazy-cache marker; 255 is a cached negative result.
inline uint8_t displayLabel(const char *stored) {
    if (strncmp(stored, "solve(", 6)) return 255;
    char draft[192];
    Info info;
    uint8_t label;
    return restore(stored, draft, sizeof(draft), &info, nullptr, &label) &&
           !info.domainCheck ? label : 255;
}

// Compose display text only. Unrecognized/conditional Giac shapes are still
// shown verbatim. The raw result remains the only Ans/copy/history value.
inline bool resultText(const char *stored, const char *answer, bool approximate,
                       char *out, size_t cap, uint8_t *cache = nullptr) {
    if (!cap) return false;
    const bool empty = strcmp(answer, "[]") == 0;
    if (!empty && strncmp(answer, "list[", 5) != 0) return false;
    const uint8_t label = cache && *cache ? *cache : displayLabel(stored);
    if (cache) *cache = label;
    if (label == 255) return false;
    const bool multi = stored[6] == '[';
    const char *var = stored + label;
    const char *end = strchr(var, multi ? ']' : ')');
    const size_t labelSize = end - var; // validated by restore()
    const char *items = answer + (empty ? 1 : 5);
    const size_t n = strlen(items);
    if (!n || items[n-1] != ']') return false;
    size_t i = 0, commas = 0;
    unsigned depth = 0;
    if (!multi) {
        for (; i < n-1; ++i) {
            const char c = items[i];
            if (c == '(' || c == '[') ++depth;
            else if (c == ')' || c == ']') {
                if (!depth) return false;
                --depth;
            } else if (c == ',' && !depth) ++commas;
            else if (c == '=' || c == '<' || c == '>' || c == ';' || c == '"') return false;
        }
        if (depth) return false;
    }
    const bool identity = n == labelSize+1 && !memcmp(items,var,n-1);
    const bool scalar = !multi && !commas && !empty && !identity;
    const bool set = !multi && commas;
    size_t pos = 0;
    const auto put = [&](const char *s, size_t len) {
        if (len >= cap - pos) return false;
        memcpy(out+pos,s,len);
        pos += len;
        return true;
    };
    const auto add = [&](const char *s) { return put(s,strlen(s)); };
    if ((multi && !add("(")) || !put(var,labelSize) || (multi && !add(")"))) return false;
    if (!add(scalar ? (approximate ? " ~ " : " = ") :
                     (set ? (approximate ? " ~in {" : " in {") : ": [")) ||
        !put(items,n-1) ||
        (!scalar && !add(set ? "}" : "]"))) return false;
    out[pos] = 0;
    return true;
}


inline bool canAdd(const char *expr, const calc_eq::Info &info) {
    return info.rows == 1 && !strchr(expr, '\n');
}

inline unsigned choices(const calc_eq::Info &info) {
    if (info.domainCheck) return 0;
    return info.rows == 1 ? info.count : (info.rows == 2 && info.count == 2 ? 1 : 0);
}

} // namespace calc_eq
