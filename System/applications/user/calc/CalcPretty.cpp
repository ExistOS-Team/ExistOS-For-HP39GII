#include "CalcPretty.h"
#include "../../../graphics/UIMathGlyph.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

namespace {

static const int PRETTY_MAX_NODES = 192;
static const int PRETTY_MAX_PARSE_DEPTH = 12;
static const int PRETTY_MAX_LAYOUT_DEPTH = 12;
static const int PRETTY_MATRIX_COLUMNS = 8;

enum NodeKind : uint8_t {
    NK_TEXT = 0,
    NK_LIT,
    NK_SYM,
    NK_UNARY,
    NK_POSTFIX,
    NK_BINOP,
    NK_FRAC,
    NK_POW,
    NK_SUB,
    NK_SQRT,    /* a = radicand, b = optional n-th root index (-1 for sqrt) */
    NK_ABS,
    NK_PAREN,
    NK_FUNC,    /* text_off/text_len = name, a = arg list */
    NK_CALL,    /* a = callee node, b = arg list (e.g. f'(x), log_10(x)) */
    NK_INDEX,   /* a = base node, b = bracketed index/container node */
    NK_LIST,    /* [a, b, ...] */
    NK_SET,     /* {a, b, ...} */
    NK_MATRIX,  /* [[...], [...]] */
    NK_INT,     /* a = body, b = var (-1 if none), c = lo (-1), d = hi (-1) */
    NK_BIGOP,   /* sym_or_op: 0=sum, 1=prod; a = body, b = var, c = lo, d = hi */
    NK_LIMIT,   /* sym_or_op: 0=none, 1='+', 2='-'; a = body, b = var, c = pt */
    NK_DIFF,    /* a = body, b = var, c = order (-1 for 1) */
    NK_BINOM    /* a = n, b = k */
};

enum SymId : uint8_t {
    SYM_PI = 0,
    SYM_INF,
    SYM_THETA,
    SYM_ALPHA,
    SYM_BETA,
    SYM_GAMMA,
    SYM_DELTA,
    SYM_UDELTA,
    SYM_LAMBDA,
    SYM_MU,
    SYM_SIGMA,
    SYM_OMEGA,
    SYM_LE,
    SYM_GE,
    SYM_NE,
    SYM_PM,
    SYM_DOT,
    SYM_ARROW,
    SYM_TIMES,
    SYM_ANGLE,
    SYM_COUNT
};

/* Multi-char / special binop tags stored in sym_or_op (0x00 = implicit mul,
 * 0x01..0x7F = ASCII char or tag, 0x80|SymId = symbol glyph) */
enum BinOpTag : uint8_t {
    OP_IMPLICIT = 0,
    OP_ASSIGN   = 1, /* := */
    OP_EQEQ     = 2, /* == */
    OP_RANGE    = 3, /* .. */
    OP_AND      = 4, /* and */
    OP_OR       = 5, /* or */
    OP_SEMI     = 6, /* ; */
    OP_COMMA    = 7  /* , */
};

enum LitId : uint8_t {
    LIT_E = 0,
    LIT_D,
    LIT_LIM,
    LIT_LOG,
    LIT_10,
    LIT_PLUS,
    LIT_MINUS,
    LIT_COUNT
};

static const char *const kLits[LIT_COUNT] = {
    "e", "d", "lim", "log", "10", "+", "-"
};

// The draw width equals the advance: no hidden overhang.
static constexpr int symbolWidth(uint8_t sym) {
    return sym==SYM_INF ? ui_math_ink::InfinityWidth : ui_math_ink::Width;
}
static const uint8_t kOtherSymGlyphs[SYM_COUNT-SYM_THETA][10] = {
    /* theta */  { 0x00, 0x70, 0x88, 0x88, 0xF8, 0x88, 0x88, 0x70, 0x00, 0x00 },
    /* alpha */  { 0x00, 0x00, 0x64, 0x98, 0x88, 0x88, 0x98, 0x64, 0x00, 0x00 },
    /* beta */   { 0x00, 0x70, 0x88, 0x88, 0xF0, 0x88, 0x88, 0xF0, 0x80, 0x80 },
    /* gamma */  { 0x00, 0x00, 0x88, 0x88, 0x50, 0x50, 0x20, 0x20, 0x20, 0x00 },
    /* delta */  { 0x00, 0x30, 0x40, 0x30, 0x48, 0x88, 0x88, 0x70, 0x00, 0x00 },
    /* Delta */  { 0x00, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0xF8, 0x00, 0x00 },
    /* lambda */ { 0x00, 0x40, 0x20, 0x20, 0x50, 0x50, 0x88, 0x88, 0x00, 0x00 },
    /* mu */     { 0x00, 0x00, 0x88, 0x88, 0x88, 0x88, 0xD8, 0xA4, 0x80, 0x80 },
    /* sigma */  { 0x00, 0x00, 0x7C, 0x88, 0x88, 0x88, 0x88, 0x70, 0x00, 0x00 },
    /* omega */  { 0x00, 0x00, 0x88, 0x88, 0xA8, 0xA8, 0xA8, 0x50, 0x00, 0x00 },
    /* <= */     { 0x00, 0x10, 0x20, 0x40, 0x20, 0x10, 0x00, 0x78, 0x00, 0x00 },
    /* >= */     { 0x00, 0x40, 0x20, 0x10, 0x20, 0x40, 0x00, 0x78, 0x00, 0x00 },
    /* != */     { 0x00, 0x08, 0x10, 0xF8, 0x20, 0xF8, 0x40, 0x80, 0x00, 0x00 },
    /* +- */     { 0x00, 0x20, 0x20, 0xF8, 0x20, 0x20, 0x00, 0xF8, 0x00, 0x00 },
    /* dot */    { 0x00, 0x00, 0x00, 0x00, 0x30, 0x30, 0x00, 0x00, 0x00, 0x00 },
    /* -> */     { 0x00, 0x00, 0x10, 0x08, 0xFC, 0x08, 0x10, 0x00, 0x00, 0x00 },
    /* times */  { 0x00, 0x00, 0x88, 0x50, 0x20, 0x50, 0x88, 0x00, 0x00, 0x00 },
    /* angle */  { 0x00, 0x00, 0x08, 0x10, 0x20, 0x40, 0x80, 0xFC, 0x00, 0x00 }
};

// The shared masters retain the original Pretty baseline. Start after
// one blank row for the full mask, and two more for the small mask.
static const uint8_t *symbolRows(uint8_t sym) {
    if (sym==SYM_PI) return ui_math_ink::pi()+1;
    if (sym==SYM_INF) return ui_math_ink::infinity()+1;
    return kOtherSymGlyphs[sym-SYM_THETA];
}

// An eight-row cell cannot hold both loops and a two-pixel descender
// of the nine-row beta. Retain the two bowls and one row below the line.
static const uint8_t kSmallBeta[8] = {0x70,0x88,0x88,0xf0,0x88,0x88,0xf0,0x80};

struct PrettyNode {
    uint8_t kind;
    uint8_t sym_or_op;
    int16_t a;
    int16_t b;
    int16_t c;
    int16_t d;
    int16_t next;
    int16_t w, h, base;
    uint16_t text_off;
    uint16_t text_len;
};

// Lower limits share a baseline. The tallest child need not be the one
// with the longest descender, e.g. x_1 opposite x^4 under a summation.
static int joinedHeight(const PrettyNode &a, const PrettyNode &b) {
    const int da=a.h-a.base, db=b.h-b.base;
    return (a.base>b.base ? a.base : b.base) + (da>db ? da : db);
}

struct PrettyCtx {
    const char *src;
    const char *p;
    PrettyNode nodes[PRETTY_MAX_NODES];
    int count;
    int depth;
    bool err;
    uint8_t saved_count;
    int16_t cached_root;

    // Tiny append-only cache, NOT four arenas. Nodes and the owned, NUL-
    // terminated text key for each tree occupy consecutive whole slots.
    // A miss that cannot fit beside old layouts retries on the full arena.
    // Nothing is moved; clearing saved_count drops all keys together.
    struct Saved { int16_t root; uint8_t key; bool small; };
    static constexpr int MAX_SAVED=8;
    static_assert(PRETTY_MAX_NODES<=256,"one-byte text slot");
    Saved saved[MAX_SAVED];
    uint16_t retired_len;
    uint8_t retired_slots;

    char *keyAt(int slot) {
        return reinterpret_cast<char *>(&nodes)+slot*sizeof(PrettyNode);
    }
    void clear(bool replacing=false) {
        // If two large trees keep alternating without fitting together,
        // don't first parse half a tree on every switch. Length alone is
        // only an eviction hint; cache hits always compare the entire text.
        if (replacing && saved_count==1) {
            retired_slots=(uint8_t)count;
            retired_len=(uint16_t)strlen(keyAt(saved[0].key));
        } else {
            retired_slots=0;
            retired_len=0;
        }
        saved_count=0;
        count=0;
        cached_root=-1;
        src=p=NULL;
    }

    int layout(const char *expr, bool small) {
        for (int i=saved_count-1; i>=0; --i) {
            Saved &s=saved[i];
            if (strcmp(expr,keyAt(s.key))) continue;
            src=keyAt(s.key);
            cached_root=s.root;
            // Matrix cells always use the compact face, at either root size.
            if (small!=s.small && nodes[cached_root].kind!=NK_MATRIX) {
                measure(cached_root,small);
                s.small=small;
            }
            return cached_root;
        }

        cached_root=-1;
        size_t len=strlen(expr);
        if (len>4096U) return -1;
        const int slots=(int)(len/sizeof(PrettyNode))+1; // includes NUL
        if (saved_count==MAX_SAVED || count+slots>=PRETTY_MAX_NODES ||
            (len==retired_len && count+retired_slots>PRETTY_MAX_NODES)) clear(true);
        for (;;) {
            const int first=count;
            src=p=expr;
            depth=0;
            err=false;
            int root=parseAll(first);
            p=NULL;
            if (first && (count>=PRETTY_MAX_NODES ||
                          (root>=0 && count+slots>PRETTY_MAX_NODES))) {
                count=first;
                clear(true);
                continue; // first == 0 on the only possible retry
            }
            if (root<0) {
                count=first;
                return -1;
            }
            measure(root,small);
            if (count+slots<=PRETTY_MAX_NODES) {
                char *key=keyAt(count);
                memcpy(key,expr,len+1);
                src=key;
                cached_root=(int16_t)root;
                saved[saved_count++]={cached_root,(uint8_t)count,small};
                count+=slots;
            } else {
                // Up to all 192 nodes are legal even without key space.
                // The caller draws synchronously; release drops borrowed src.
                count=first;
            }
            return root;
        }
    }

    int alloc(NodeKind k) {
        if (err || count >= PRETTY_MAX_NODES) {
            err = true;
            return -1;
        }
        int id = count++;
        memset(&nodes[id], 0, sizeof(PrettyNode));
        nodes[id].kind = k;
        nodes[id].a = -1;
        nodes[id].b = -1;
        nodes[id].c = -1;
        nodes[id].d = -1;
        nodes[id].next = -1;
        return id;
    }

    int allocLit(LitId lit) {
        int n = alloc(NK_LIT);
        if (n >= 0) nodes[n].sym_or_op = (uint8_t)lit;
        return n;
    }

    int allocSym(SymId sym) {
        int n = alloc(NK_SYM);
        if (n >= 0) nodes[n].sym_or_op = (uint8_t)sym;
        return n;
    }

    void skipWs() {
        while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    }

    static bool matchWord(const char *s, size_t n, const char *lit) {
        return strlen(lit) == n && strncmp(s, lit, n) == 0;
    }

    static bool isWordBoundary(char ch) {
        return !(isalnum((unsigned char)ch) || ch == '_');
    }

    bool peekKeyword(const char *kw) const {
        size_t n = strlen(kw);
        return strncmp(p, kw, n) == 0 && isWordBoundary(p[n]);
    }

    int unwrapParen(int id) const {
        while (id >= 0 && nodes[id].kind == NK_PAREN && nodes[id].a >= 0) {
            id = nodes[id].a;
        }
        return id;
    }

    static bool isSimpleAtom(const PrettyNode &node) {
        uint8_t k = node.kind;
        return (k == NK_TEXT || k == NK_LIT || k == NK_SYM || k == NK_PAREN ||
                k == NK_ABS || k == NK_SQRT || k == NK_POW || k == NK_SUB ||
                k == NK_FUNC || k == NK_CALL || k == NK_INDEX);
    }

    bool canIndexNode(int id) const {
        if (id < 0) return false;
        uint8_t k = nodes[id].kind;
        if (k == NK_TEXT && nodes[id].text_len > 0) {
            unsigned char c = (unsigned char)src[nodes[id].text_off];
            return isalpha(c) || c == '_';
        }
        return (k == NK_FUNC || k == NK_CALL || k == NK_LIST ||
                k == NK_PAREN || k == NK_INDEX || k == NK_SUB || k == NK_SYM);
    }

    bool isOneNode(int id) const {
        id = unwrapParen(id);
        if (id < 0 || nodes[id].kind != NK_TEXT) return false;
        return nodes[id].text_len == 1 && src[nodes[id].text_off] == '1';
    }

    bool isTwoNode(int id) const {
        id = unwrapParen(id);
        if (id < 0 || nodes[id].kind != NK_TEXT) return false;
        return nodes[id].text_len == 1 && src[nodes[id].text_off] == '2';
    }

    /* Check if next bytes are a UTF-8 math/Greek symbol (defense-in-depth for legacy strings) */
    int peekUtf8Sym(int *byte_len) const {
        const unsigned char *u = (const unsigned char *)p;
        if (u[0] < 0x80U) return -1;
        unsigned char b0 = u[0], b1 = u[1];
        unsigned char b2 = (b1 != 0U) ? u[2] : 0U;
        if (b0 == 0xCEU && b1 != 0U) {
            *byte_len = 2;
            if (b1 == 0x94U) return SYM_UDELTA;
            if (b1 == 0xB1U) return SYM_ALPHA;
            if (b1 == 0xB2U) return SYM_BETA;
            if (b1 == 0xB3U) return SYM_GAMMA;
            if (b1 == 0xB4U) return SYM_DELTA;
            if (b1 == 0xB8U) return SYM_THETA;
            if (b1 == 0xBBU) return SYM_LAMBDA;
            if (b1 == 0xBCU) return SYM_MU;
        } else if (b0 == 0xCFU && b1 != 0U) {
            *byte_len = 2;
            if (b1 == 0x80U) return SYM_PI;
            if (b1 == 0x83U) return SYM_SIGMA;
            if (b1 == 0x89U) return SYM_OMEGA;
        } else if (b0 == 0xE2U && b1 == 0x88U && b2 == 0x9EU) {
            *byte_len = 3;
            return SYM_INF;
        }
        return -1;
    }

    bool isUtf8Sqrt() const {
        const unsigned char *u = (const unsigned char *)p;
        return (u[0] == 0xE2U && u[1] == 0x88U && u[2] == 0x9AU);
    }

    bool isUtf8Minus() const {
        const unsigned char *u = (const unsigned char *)p;
        return (u[0] == 0xE2U && u[1] == 0x88U && u[2] == 0x92U);
    }

    int parseAll(int first) {
        skipWs();
        if (*p == '\0') return -1;
        int r = parseStmt();
        skipWs();
        if (*p != '\0') err = true;
        return !err && r >= 0 && layoutFitsStack(r,first) ? r : -1;
    }

    bool layoutFitsStack(int root,int first) const {
        /* Children precede their parent in the arena. Compute their depth
         * without recursing, including the siblings of argument/list nodes. */
        uint8_t levels[PRETTY_MAX_NODES];
        // Earlier entries include text key bytes, never child nodes.
        for (int i = first; i <= root; i++) {
            const PrettyNode &nd = nodes[i];
            const int children[] = { nd.a, nd.b, nd.c, nd.d };
            int max_level = 0;
            for (int child : children) {
                if (child >= i || (child>=0 && child<first)) return false;
                if (child >= 0 && levels[child] > max_level) max_level = levels[child];
            }

            int list = -1;
            switch (nd.kind) {
            case NK_FUNC: case NK_LIST: case NK_SET: case NK_MATRIX:
                list = nd.a;
                break;
            case NK_DIFF:
                if (nd.a < 0 || nd.b < 0) return false;
                break;
            case NK_CALL:
                list = nd.b;
                break;
            default:
                break;
            }
            for (int child = list; child >= 0; child = nodes[child].next) {
                if (child >= i || child<first) return false;
                if (levels[child] > max_level) max_level = levels[child];
            }
            levels[i] = (uint8_t)(1 + max_level);
        }
        return levels[root] <= PRETTY_MAX_LAYOUT_DEPTH;
    }

    int parseStmt() {
        int left = parseSeq();
        while (!err && left >= 0) {
            skipWs();
            if (*p == ';') {
                p++;
                skipWs();
                if (*p == '\0' || *p == ')' || *p == ']' || *p == '}') break;
                int right = parseSeq();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = OP_SEMI;
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    int parseSeq() {
        int left = parseRelation();
        while (!err && left >= 0) {
            skipWs();
            if (*p == ',') {
                p++;
                skipWs();
                if (*p == '\0' || *p == ';' || *p == ')' || *p == ']' || *p == '}') break;
                int right = parseRelation();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = OP_COMMA;
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    int parseRelation() {
        if (++depth > PRETTY_MAX_PARSE_DEPTH) { err = true; return -1; }
        int left = parseRange();
        while (!err && left >= 0) {
            skipWs();
            const unsigned char *u = (const unsigned char *)p;
            uint8_t op = 0;
            bool is_sym = false;
            bool matched = false;

            if (p[0] == ':' && p[1] == '=') { p += 2; op = OP_ASSIGN; matched = true; }
            else if (p[0] == '=' && p[1] == '=') { p += 2; op = OP_EQEQ; matched = true; }
            else if (p[0] == '<' && p[1] == '=') { p += 2; op = SYM_LE; is_sym = true; matched = true; }
            else if (p[0] == '>' && p[1] == '=') { p += 2; op = SYM_GE; is_sym = true; matched = true; }
            else if (p[0] == '!' && p[1] == '=') { p += 2; op = SYM_NE; is_sym = true; matched = true; }
            else if (p[0] == '+' && p[1] == '-') { p += 2; op = SYM_PM; is_sym = true; matched = true; }
            else if (p[0] == '-' && p[1] == '>') { p += 2; op = SYM_ARROW; is_sym = true; matched = true; }
            else if (u[0] == 0xE2U && u[1] == 0x89U && u[2] == 0xA4U) { p += 3; op = SYM_LE; is_sym = true; matched = true; }
            else if (u[0] == 0xE2U && u[1] == 0x89U && u[2] == 0xA5U) { p += 3; op = SYM_GE; is_sym = true; matched = true; }
            else if (u[0] == 0xE2U && u[1] == 0x89U && u[2] == 0xA0U) { p += 3; op = SYM_NE; is_sym = true; matched = true; }
            else if (u[0] == 0xC2U && u[1] == 0xB1U) { p += 2; op = SYM_PM; is_sym = true; matched = true; }
            else if (u[0] == 0xE2U && u[1] == 0x86U && u[2] == 0x92U) { p += 3; op = SYM_ARROW; is_sym = true; matched = true; }
            else if (p[0] == '=' || p[0] == '<' || p[0] == '>') { op = (uint8_t)*p++; matched = true; }
            else if (peekKeyword("and")) { p += 3; op = OP_AND; matched = true; }
            else if (peekKeyword("or")) { p += 2; op = OP_OR; matched = true; }

            if (!matched) break;
            int right = parseRange();
            int n = alloc(NK_BINOP);
            if (n < 0) break;
            nodes[n].a = (int16_t)left;
            nodes[n].b = (int16_t)right;
            nodes[n].sym_or_op = is_sym ? (uint8_t)(0x80U | op) : op;
            left = n;
        }
        depth--;
        return left;
    }

    int parseRange() {
        int left = parseAdd();
        while (!err && left >= 0) {
            skipWs();
            if (p[0] == '.' && p[1] == '.') {
                p += 2;
                int right = parseAdd();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = OP_RANGE;
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    int parseAdd() {
        int left = parsePolar();
        while (!err && left >= 0) {
            skipWs();
            if (p[0] == '+' && p[1] == '-') break; /* let parseRelation handle +- */
            if (p[0] == '-' && p[1] == '>') break; /* let parseRelation handle -> */
            if (*p == '+' || *p == '-' || isUtf8Minus()) {
                char op = '+';
                if (*p == '+') { p++; op = '+'; }
                else if (*p == '-') { p++; op = '-'; }
                else { p += 3; op = '-'; }
                int right = parsePolar();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = (uint8_t)op;
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    int parsePolar() {
        int left = parseMul();
        while (!err && left >= 0) {
            skipWs();
            const unsigned char *u = (const unsigned char *)p;
            if (p[0] == '|' && p[1] == '_') {
                p += 2;
            } else if (u[0] == 0xE2U && u[1] == 0x88U && (u[2] == 0xA1U || u[2] == 0xA2U)) {
                p += 3;
            } else {
                break;
            }
            int right = parseMul();
            int n = alloc(NK_BINOP);
            if (n < 0) break;
            nodes[n].a = (int16_t)left;
            nodes[n].b = (int16_t)right;
            nodes[n].sym_or_op = (uint8_t)(0x80U | SYM_ANGLE);
            left = n;
        }
        return left;
    }

    bool startsImplicitMul() const {
        char c = *p;
        if (c == '(' || c == '[' || c == '{') return true;
        if (isalpha((unsigned char)c) || c == '_') {
            if (peekKeyword("and") || peekKeyword("or")) return false;
            return true;
        }
        int blen = 0;
        if (peekUtf8Sym(&blen) >= 0 || isUtf8Sqrt()) return true;
        return false;
    }

    int parseMul() {
        int left = parseUnary();
        while (!err && left >= 0) {
            skipWs();
            const unsigned char *u = (const unsigned char *)p;
            if (*p == '*' || (u[0] == 0xC3U && u[1] == 0x97U) || (u[0] == 0xC2U && u[1] == 0xB7U)) {
                bool is_times = (u[0] == 0xC3U && u[1] == 0x97U);
                if (*p == '*') p++;
                else p += 2;
                int right = parseUnary();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = (uint8_t)(0x80U | (is_times ? SYM_TIMES : SYM_DOT));
                left = n;
            } else if (*p == '/') {
                p++;
                int right = parseUnary();
                int n = alloc(NK_FRAC);
                if (n < 0) break;
                nodes[n].a = (int16_t)unwrapParen(left);
                nodes[n].b = (int16_t)unwrapParen(right);
                left = n;
            } else if (startsImplicitMul()) {
                int right = parseUnary();
                int n = alloc(NK_BINOP);
                if (n < 0) break;
                nodes[n].a = (int16_t)left;
                nodes[n].b = (int16_t)right;
                nodes[n].sym_or_op = OP_IMPLICIT;
                left = n;
            } else {
                break;
            }
        }
        return left;
    }

    int parseUnary() {
        if (++depth > PRETTY_MAX_PARSE_DEPTH) { err = true; return -1; }
        skipWs();
        if (*p == '-' || *p == '+' || isUtf8Minus()) {
            char op = '+';
            if (*p == '+') { p++; op = '+'; }
            else if (*p == '-') { p++; op = '-'; }
            else { p += 3; op = '-'; }
            int sub = parseUnary();
            int n = alloc(NK_UNARY);
            if (n >= 0) {
                nodes[n].a = (int16_t)sub;
                nodes[n].sym_or_op = (uint8_t)op;
            }
            depth--;
            return n;
        }
        if (isUtf8Sqrt()) {
            p += 3;
            int sub = parseUnary();
            int n = alloc(NK_SQRT);
            if (n >= 0) {
                nodes[n].a = (int16_t)unwrapParen(sub);
                nodes[n].b = -1;
            }
            depth--;
            return n;
        }
        int r = parsePow();
        depth--;
        return r;
    }

    int parsePow() {
        int base = parsePostfix();
        skipWs();
        if (!err && base >= 0 && (*p == '^' || (p[0] == '*' && p[1] == '*'))) {
            p += (*p == '^') ? 1 : 2;
            int expo = parseUnary();
            int eu = unwrapParen(expo);
            /* Render x^(1/2) as sqrt(x) and x^(1/n) as n-th root when n is compact */
            if (!err && eu >= 0 && nodes[eu].kind == NK_FRAC && isOneNode(nodes[eu].a)) {
                int den = unwrapParen(nodes[eu].b);
                if (den >= 0 && (nodes[den].kind == NK_TEXT || nodes[den].kind == NK_SYM) &&
                    (nodes[den].kind != NK_TEXT || nodes[den].text_len <= 2)) {
                    int n = alloc(NK_SQRT);
                    if (n >= 0) {
                        nodes[n].a = (int16_t)unwrapParen(base);
                        nodes[n].b = isTwoNode(den) ? -1 : (int16_t)den;
                        base = n;
                    }
                    return base;
                }
            }
            int n = alloc(NK_POW);
            if (n >= 0) {
                nodes[n].a = (int16_t)base;
                nodes[n].b = (int16_t)eu;
                base = n;
            }
        }
        return base;
    }

    int parseArgList(int *out_argc) {
        p++; /* consume '(' */
        int first = -1, last = -1, argc = 0;
        skipWs();
        if (*p != ')') {
            for (;;) {
                int arg = parseRelation();
                if (err || arg < 0) { err = true; return -1; }
                if (first < 0) first = arg;
                else nodes[last].next = (int16_t)arg;
                last = arg;
                argc++;
                skipWs();
                if (*p == ',') { p++; continue; }
                break;
            }
        }
        skipWs();
        if (*p != ')') { err = true; return -1; }
        p++;
        if (out_argc) *out_argc = argc;
        return first;
    }

    int parsePostfix() {
        int node = parsePrimary();
        while (!err && node >= 0) {
            skipWs();
            if (*p == '!' && p[1] != '=') {
                p++;
                int n = alloc(NK_POSTFIX);
                if (n < 0) break;
                nodes[n].a = (int16_t)node;
                nodes[n].sym_or_op = '!';
                node = n;
            } else if (*p == '\'') {
                p++;
                int n = alloc(NK_POSTFIX);
                if (n < 0) break;
                nodes[n].a = (int16_t)node;
                nodes[n].sym_or_op = '\'';
                node = n;
                /* Support f'(x) call immediately after prime */
                skipWs();
                if (*p == '(') {
                    int argc = 0;
                    int args = parseArgList(&argc);
                    if (err) break;
                    int c = alloc(NK_CALL);
                    if (c < 0) break;
                    nodes[c].a = (int16_t)node;
                    nodes[c].b = (int16_t)args;
                    node = c;
                }
            } else if (*p == '[' && canIndexNode(node)) {
                int idx_node = parseBracketCollection('[', ']', NK_LIST, false);
                if (err || idx_node < 0) break;
                int idx_wrap = alloc(NK_INDEX);
                if (idx_wrap < 0) break;
                nodes[idx_wrap].a = (int16_t)node;
                nodes[idx_wrap].b = (int16_t)idx_node;
                node = idx_wrap;
            } else {
                break;
            }
        }
        return node;
    }

    int parseBracketCollection(char open_ch, char close_ch, NodeKind base_kind, bool allow_matrix) {
        if (*p != open_ch) { err = true; return -1; }
        p++;
        int first = -1, last = -1;
        int elem_count = 0;
        int matrix_columns = 0;
        bool compact_matrix = allow_matrix;
        skipWs();
        if (*p != close_ch) {
            for (;;) {
                int elem = parseRelation();
                if (err || elem < 0) { err = true; return -1; }
                if (compact_matrix) {
                    int columns = 0;
                    if (nodes[elem].kind == NK_LIST) {
                        for (int col = nodes[elem].a; col >= 0; col = nodes[col].next) {
                            columns++;
                        }
                    }
                    compact_matrix = columns > 0 && columns <= PRETTY_MATRIX_COLUMNS &&
                                     (matrix_columns == 0 || columns == matrix_columns);
                    matrix_columns = columns;
                }
                if (first < 0) first = elem;
                else nodes[last].next = (int16_t)elem;
                last = elem;
                elem_count++;
                skipWs();
                if (*p == ',') { p++; continue; }
                break;
            }
        }
        skipWs();
        if (*p != close_ch) { err = true; return -1; }
        p++;

        /* Wide and ragged rows use list layout so every cell remains scrollable. */
        NodeKind kind = (compact_matrix && elem_count >= 2) ? NK_MATRIX : base_kind;
        int n = alloc(kind);
        if (n >= 0) {
            nodes[n].a = (int16_t)first;
        }
        return n;
    }

    int parseListOrMatrix() {
        return parseBracketCollection('[', ']', NK_LIST, true);
    }

    int parseSet() {
        return parseBracketCollection('{', '}', NK_SET, false);
    }

    /* Unpack optional Giac `x=a..b` syntax into var, lo, hi */
    bool unpackRangeAssign(int arg, int *out_var, int *out_lo, int *out_hi) const {
        if (arg < 0 || nodes[arg].kind != NK_BINOP || nodes[arg].sym_or_op != '=') return false;
        int rhs = nodes[arg].b;
        if (rhs < 0 || nodes[rhs].kind != NK_BINOP || nodes[rhs].sym_or_op != OP_RANGE) return false;
        *out_var = nodes[arg].a;
        *out_lo = nodes[rhs].a;
        *out_hi = nodes[rhs].b;
        return true;
    }

    int buildSpecialFunc(const char *start, size_t len, int first, int argc) {
        int a[4] = { -1, -1, -1, -1 };
        int idx = 0;
        for (int c = first; c >= 0 && idx < 4; c = nodes[c].next) {
            a[idx++] = c;
        }

        if (argc == 1 && matchWord(start, len, "sqrt")) {
            int n = alloc(NK_SQRT);
            if (n >= 0) { nodes[n].a = (int16_t)unwrapParen(a[0]); nodes[n].b = -1; }
            return n;
        }
        if (argc == 2 && matchWord(start, len, "surd")) {
            int n = alloc(NK_SQRT);
            if (n >= 0) { nodes[n].a = (int16_t)unwrapParen(a[0]); nodes[n].b = (int16_t)unwrapParen(a[1]); }
            return n;
        }
        if (argc == 2 && (matchWord(start, len, "root") || matchWord(start, len, "NTHROOT"))) {
            int n = alloc(NK_SQRT);
            if (n >= 0) { nodes[n].a = (int16_t)unwrapParen(a[1]); nodes[n].b = (int16_t)unwrapParen(a[0]); }
            return n;
        }
        if (argc == 1 && matchWord(start, len, "abs")) {
            int n = alloc(NK_ABS);
            if (n >= 0) nodes[n].a = (int16_t)unwrapParen(a[0]);
            return n;
        }
        if (argc == 1 && matchWord(start, len, "exp")) {
            int e_nd = allocLit(LIT_E);
            int n = alloc(NK_POW);
            if (n >= 0) { nodes[n].a = (int16_t)e_nd; nodes[n].b = (int16_t)unwrapParen(a[0]); }
            return n;
        }
        if (argc == 2 && matchWord(start, len, "polar_complex")) {
            int n = alloc(NK_BINOP);
            if (n >= 0) {
                nodes[n].a = (int16_t)a[0];
                nodes[n].b = (int16_t)a[1];
                nodes[n].sym_or_op = (uint8_t)(0x80U | SYM_ANGLE);
            }
            return n;
        }
        const bool is_int = matchWord(start, len, "int");
        const bool base_conversion = is_int && argc == 2 && nodes[a[0]].kind == NK_TEXT &&
                                     src[nodes[a[0]].text_off] == '"';
        /* Preserve overloads whose arguments do not match the integral layout. */
        if ((argc == 1 || argc == 2 || argc == 4) && !base_conversion &&
            (is_int || matchWord(start, len, "integrate"))) {
            int n = alloc(NK_INT);
            if (n >= 0) {
                nodes[n].a = (int16_t)a[0];
                if (argc == 2) {
                    int v, lo, hi;
                    if (unpackRangeAssign(a[1], &v, &lo, &hi)) {
                        nodes[n].b = (int16_t)v;
                        nodes[n].c = (int16_t)lo;
                        nodes[n].d = (int16_t)hi;
                    } else {
                        nodes[n].b = (int16_t)a[1];
                    }
                } else if (argc == 4) {
                    nodes[n].b = (int16_t)a[1];
                    nodes[n].c = (int16_t)a[2];
                    nodes[n].d = (int16_t)a[3];
                }
            }
            return n;
        }
        if ((argc == 2 || argc == 4) &&
            (matchWord(start, len, "sum") || matchWord(start, len, "product") || matchWord(start, len, "prod"))) {
            bool is_prod = (start[0] == 'p');
            int n = alloc(NK_BIGOP);
            if (n >= 0) {
                nodes[n].sym_or_op = is_prod ? 1 : 0;
                nodes[n].a = (int16_t)a[0];
                if (argc == 2) {
                    int v, lo, hi;
                    if (unpackRangeAssign(a[1], &v, &lo, &hi)) {
                        nodes[n].b = (int16_t)v;
                        nodes[n].c = (int16_t)lo;
                        nodes[n].d = (int16_t)hi;
                    } else {
                        nodes[n].b = (int16_t)a[1];
                    }
                } else {
                    nodes[n].b = (int16_t)a[1];
                    nodes[n].c = (int16_t)a[2];
                    nodes[n].d = (int16_t)a[3];
                }
            }
            return n;
        }
        if ((argc >= 2 && argc <= 4) && matchWord(start, len, "limit")) {
            int var = -1, pt = -1;
            uint8_t dir = 0;
            if (argc == 2 && a[1] >= 0 && nodes[a[1]].kind == NK_BINOP && nodes[a[1]].sym_or_op == '=') {
                var = nodes[a[1]].a;
                pt = nodes[a[1]].b;
            } else if (argc >= 3) {
                var = a[1];
                pt = a[2];
                if (argc == 4 && a[3] >= 0) {
                    int d3 = unwrapParen(a[3]);
                    if (nodes[d3].kind == NK_UNARY && nodes[d3].sym_or_op == '-') dir = 2;
                    else if (nodes[d3].kind == NK_TEXT && nodes[d3].text_len == 1 && src[nodes[d3].text_off] == '1') dir = 1;
                    else if (nodes[d3].kind == NK_UNARY && nodes[d3].sym_or_op == '+') dir = 1;
                }
            }
            if (var >= 0 && pt >= 0) {
                int n = alloc(NK_LIMIT);
                if (n >= 0) {
                    nodes[n].sym_or_op = dir;
                    nodes[n].a = (int16_t)a[0];
                    nodes[n].b = (int16_t)var;
                    nodes[n].c = (int16_t)pt;
                }
                return n;
            }
        }
        if ((argc == 2 || argc == 3) &&
            (matchWord(start, len, "diff") || matchWord(start, len, "derive"))) {
            int n = alloc(NK_DIFF);
            if (n >= 0) {
                nodes[n].a = (int16_t)a[0];
                nodes[n].b = (int16_t)a[1];
                nodes[n].c = (argc == 3) ? (int16_t)unwrapParen(a[2]) : -1;
            }
            return n;
        }
        if (argc == 2 && (matchWord(start, len, "comb") || matchWord(start, len, "binomial"))) {
            int n = alloc(NK_BINOM);
            if (n >= 0) {
                nodes[n].a = (int16_t)unwrapParen(a[0]);
                nodes[n].b = (int16_t)unwrapParen(a[1]);
            }
            return n;
        }
        if (argc == 1 && matchWord(start, len, "log10")) {
            int log_nd = allocLit(LIT_LOG);
            int ten_nd = allocLit(LIT_10);
            int sub = alloc(NK_SUB);
            int call = alloc(NK_CALL);
            if (sub >= 0 && call >= 0) {
                nodes[sub].a = (int16_t)log_nd;
                nodes[sub].b = (int16_t)ten_nd;
                nodes[call].a = (int16_t)sub;
                nodes[call].b = (int16_t)a[0];
                nodes[a[0]].next = -1;
            }
            return call;
        }
        if (argc == 2 && matchWord(start, len, "logb")) {
            int log_nd = allocLit(LIT_LOG);
            int sub = alloc(NK_SUB);
            int call = alloc(NK_CALL);
            if (sub >= 0 && call >= 0) {
                nodes[sub].a = (int16_t)log_nd;
                nodes[sub].b = (int16_t)unwrapParen(a[1]);
                nodes[call].a = (int16_t)sub;
                nodes[call].b = (int16_t)a[0];
                nodes[a[0]].next = -1;
            }
            return call;
        }

        return -1;
    }

    int parsePrimary() {
        skipWs();
        if (err || *p == '\0') { err = true; return -1; }

        if (*p == '(') {
            p++;
            int inner = parseRelation();
            skipWs();
            if (*p != ')') { err = true; return -1; }
            p++;
            int n = alloc(NK_PAREN);
            if (n >= 0) nodes[n].a = (int16_t)inner;
            return n;
        }

        if (*p == '[') {
            return parseListOrMatrix();
        }

        if (*p == '{') {
            return parseSet();
        }

        if (*p == '"') {
            const char *start = p++;
            while (*p != '\0' && *p != '"') {
                if (*p == '\\' && p[1] != '\0') p++;
                p++;
            }
            if (*p == '"') p++;
            int n = alloc(NK_TEXT);
            if (n >= 0) {
                nodes[n].text_off = (uint16_t)(start - src);
                nodes[n].text_len = (uint16_t)(p - start);
            }
            return n;
        }

        /* Raw UTF-8 Greek/math symbol fallback */
        {
            int blen = 0;
            int sym = peekUtf8Sym(&blen);
            if (sym >= 0) {
                p += blen;
                return allocSym((SymId)sym);
            }
        }

        if ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] != '.')) {
            const char *start = p;
            while ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] != '.')) p++;
            if ((*p == 'e' || *p == 'E') && (p[1] == '+' || p[1] == '-' || isdigit((unsigned char)p[1]))) {
                p++;
                if (*p == '+' || *p == '-') p++;
                while (isdigit((unsigned char)*p)) p++;
            }
            int n = alloc(NK_TEXT);
            if (n >= 0) {
                nodes[n].text_off = (uint16_t)(start - src);
                nodes[n].text_len = (uint16_t)(p - start);
            }
            return n;
        }

        if (isalpha((unsigned char)*p) || *p == '_') {
            const char *start = p;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            size_t len = (size_t)(p - start);
            const char *ident_end = p;
            skipWs();

            if (*p == '(') {
                int argc = 0;
                int first = parseArgList(&argc);
                if (err) return -1;

                int special = buildSpecialFunc(start, len, first, argc);
                if (special >= 0 || err) return special;

                int n = alloc(NK_FUNC);
                if (n >= 0) {
                    nodes[n].text_off = (uint16_t)(start - src);
                    nodes[n].text_len = (uint16_t)len;
                    nodes[n].a = (int16_t)first;
                }
                return n;
            }

            if (p == ident_end && *p == '[') {
                if (matchWord(start, len, "list")) {
                    return parseBracketCollection('[', ']', NK_LIST, false);
                }
                if (matchWord(start, len, "matrix")) {
                    return parseBracketCollection('[', ']', NK_LIST, true);
                }
                if (matchWord(start, len, "set")) {
                    return parseBracketCollection('[', ']', NK_SET, false);
                }
            }

            /* Special math/Greek symbols */
            int sym = -1;
            if (matchWord(start, len, "pi")) sym = SYM_PI;
            else if (matchWord(start, len, "infinity") || matchWord(start, len, "inf") ||
                     matchWord(start, len, "oo")) sym = SYM_INF;
            else if (matchWord(start, len, "theta")) sym = SYM_THETA;
            else if (matchWord(start, len, "alpha")) sym = SYM_ALPHA;
            else if (matchWord(start, len, "beta")) sym = SYM_BETA;
            else if (matchWord(start, len, "gamma")) sym = SYM_GAMMA;
            else if (matchWord(start, len, "delta")) sym = SYM_DELTA;
            else if (matchWord(start, len, "Delta")) sym = SYM_UDELTA;
            else if (matchWord(start, len, "lambda")) sym = SYM_LAMBDA;
            else if (matchWord(start, len, "mu")) sym = SYM_MU;
            else if (matchWord(start, len, "sigma")) sym = SYM_SIGMA;
            else if (matchWord(start, len, "omega")) sym = SYM_OMEGA;

            if (sym >= 0) {
                return allocSym((SymId)sym);
            }

            /* Compact numeric subscript for single-letter_digits (e.g. x_0, c_1) */
            if (len >= 3 && isalpha((unsigned char)start[0]) && start[1] == '_') {
                bool all_dig = true;
                for (size_t i = 2; i < len; i++) {
                    if (!isdigit((unsigned char)start[i])) { all_dig = false; break; }
                }
                if (all_dig) {
                    int base = alloc(NK_TEXT);
                    int sub = alloc(NK_TEXT);
                    int n = alloc(NK_SUB);
                    if (base >= 0 && sub >= 0 && n >= 0) {
                        nodes[base].text_off = (uint16_t)(start - src);
                        nodes[base].text_len = 1;
                        nodes[sub].text_off = (uint16_t)((start + 2) - src);
                        nodes[sub].text_len = (uint16_t)(len - 2);
                        nodes[n].a = (int16_t)base;
                        nodes[n].b = (int16_t)sub;
                    }
                    return n;
                }
            }

            int n = alloc(NK_TEXT);
            if (n >= 0) {
                nodes[n].text_off = (uint16_t)(start - src);
                nodes[n].text_len = (uint16_t)len;
            }
            return n;
        }

        err = true;
        return -1;
    }

    /* ==================== Measurement ==================== */

    static int binOpWidth(uint8_t op) {
        if (op == OP_IMPLICIT) return 2;
        if (op == OP_COMMA) return 6;
        if (op == (uint8_t)(0x80U | SYM_DOT)) return 4;
        if (op == OP_ASSIGN || op == OP_EQEQ || op == OP_RANGE) return 14;
        if (op == OP_AND) return 22;
        if (op == OP_OR) return 16;
        if (op == OP_SEMI) return 10;
        return 10;
    }

    void measure(int id, bool small) {
        if (id < 0) return;
        PrettyNode &nd = nodes[id];
        int ch_h = small ? 8 : 12;
        int ch_base = small ? 6 : 9;

        switch (nd.kind) {
        case NK_TEXT:
            nd.w = (int16_t)(nd.text_len * 6);
            nd.h = (int16_t)ch_h;
            nd.base = (int16_t)ch_base;
            break;

        case NK_LIT: {
            const char *s = (nd.sym_or_op < LIT_COUNT) ? kLits[nd.sym_or_op] : "";
            nd.w = (int16_t)(strlen(s) * 6);
            nd.h = (int16_t)ch_h;
            nd.base = (int16_t)ch_base;
            break;
        }

        case NK_SYM:
            nd.w = (int16_t)symbolWidth(nd.sym_or_op);
            nd.h = (int16_t)ch_h;
            nd.base = (int16_t)ch_base;
            break;

        case NK_UNARY:
            measure(nd.a, small);
            nd.w = (int16_t)(6 + nodes[nd.a].w);
            nd.h = nodes[nd.a].h;
            nd.base = nodes[nd.a].base;
            break;

        case NK_POSTFIX:
            measure(nd.a, small);
            nd.w = (int16_t)(nodes[nd.a].w + ((nd.sym_or_op == '\'') ? 4 : 6));
            nd.h = nodes[nd.a].h;
            nd.base = nodes[nd.a].base;
            break;

        case NK_BINOP: {
            measure(nd.a, small);
            measure(nd.b, small);
            int op_w = binOpWidth(nd.sym_or_op);
            int above = (nodes[nd.a].base > nodes[nd.b].base) ? nodes[nd.a].base : nodes[nd.b].base;
            int ba = nodes[nd.a].h - nodes[nd.a].base;
            int bb = nodes[nd.b].h - nodes[nd.b].base;
            int below = (ba > bb) ? ba : bb;
            nd.w = (int16_t)(nodes[nd.a].w + op_w + nodes[nd.b].w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_FRAC: {
            measure(nd.a, true);
            measure(nd.b, true);
            int mw = (nodes[nd.a].w > nodes[nd.b].w) ? nodes[nd.a].w : nodes[nd.b].w;
            int bar_above_base = small ? 3 : 4;
            nd.w = (int16_t)(mw + 4);
            nd.base = (int16_t)(nodes[nd.a].h + 2 + bar_above_base);
            nd.h = (int16_t)(nodes[nd.a].h + 5 + nodes[nd.b].h);
            break;
        }

        case NK_POW: {
            measure(nd.a, small);
            measure(nd.b, true);
            int lift = (nodes[nd.a].base > ch_base + 2) ? (nodes[nd.a].base - 4) : (small ? 3 : 5);
            int exp_above = nodes[nd.b].h + lift;
            int above = (nodes[nd.a].base > exp_above) ? nodes[nd.a].base : exp_above;
            int below = nodes[nd.a].h - nodes[nd.a].base;
            nd.w = (int16_t)(nodes[nd.a].w + nodes[nd.b].w + 1);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_SUB: {
            measure(nd.a, small);
            measure(nd.b, true);
            int drop = small ? 2 : 3;
            int above = nodes[nd.a].base;
            if (nodes[nd.b].base - drop > above) above = nodes[nd.b].base - drop;
            int ba = nodes[nd.a].h - nodes[nd.a].base;
            int bb = drop + (nodes[nd.b].h - nodes[nd.b].base);
            int below = (ba > bb) ? ba : bb;
            nd.w = (int16_t)(nodes[nd.a].w + nodes[nd.b].w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_SQRT: {
            measure(nd.a, small);
            int idx_w = 0;
            int extra_top = 3;
            if (nd.b >= 0) {
                measure(nd.b, true);
                idx_w = (nodes[nd.b].w > 3) ? (nodes[nd.b].w - 2) : 1;
                // The index ends six pixels above the bottom of the hook.
                int need_top = nodes[nd.b].h + 6 - nodes[nd.a].h;
                if (need_top > extra_top) extra_top = need_top;
            }
            nd.w = (int16_t)(idx_w + nodes[nd.a].w + 9);
            nd.h = (int16_t)(nodes[nd.a].h + extra_top);
            nd.base = (int16_t)(nodes[nd.a].base + extra_top);
            break;
        }

        case NK_ABS:
            measure(nd.a, small);
            nd.w = (int16_t)(nodes[nd.a].w + 6);
            nd.h = nodes[nd.a].h;
            nd.base = nodes[nd.a].base;
            break;

        case NK_PAREN:
            measure(nd.a, small);
            nd.w = (int16_t)(nodes[nd.a].w + 8);
            nd.h = (int16_t)(nodes[nd.a].h + 2);
            nd.base = (int16_t)(nodes[nd.a].base + 1);
            break;

        case NK_FUNC: {
            int arg_w = 0, above = ch_base, below = ch_h - ch_base;
            for (int c = nd.a; c >= 0; c = nodes[c].next) {
                measure(c, small);
                if (c != nd.a) arg_w += 6;
                arg_w += nodes[c].w;
                if (nodes[c].base > above) above = nodes[c].base;
                int b = nodes[c].h - nodes[c].base;
                if (b > below) below = b;
            }
            nd.w = (int16_t)(nd.text_len * 6 + 8 + arg_w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_CALL: {
            measure(nd.a, small);
            int arg_w = 0, above = nodes[nd.a].base, below = nodes[nd.a].h - nodes[nd.a].base;
            for (int c = nd.b; c >= 0; c = nodes[c].next) {
                measure(c, small);
                if (c != nd.b) arg_w += 6;
                arg_w += nodes[c].w;
                if (nodes[c].base > above) above = nodes[c].base;
                int b = nodes[c].h - nodes[c].base;
                if (b > below) below = b;
            }
            nd.w = (int16_t)(nodes[nd.a].w + 8 + arg_w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_INDEX: {
            measure(nd.a, small);
            measure(nd.b, small);
            int above = (nodes[nd.a].base > nodes[nd.b].base) ? nodes[nd.a].base : nodes[nd.b].base;
            int ba = nodes[nd.a].h - nodes[nd.a].base;
            int bb = nodes[nd.b].h - nodes[nd.b].base;
            int below = (ba > bb) ? ba : bb;
            nd.w = (int16_t)(nodes[nd.a].w + nodes[nd.b].w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_LIST:
        case NK_SET: {
            int pad = (nd.kind == NK_SET) ? ((nd.a < 0) ? 12 : 10) : 8;
            int tot_w = pad, above = ch_base, below = ch_h - ch_base;
            for (int c = nd.a; c >= 0; c = nodes[c].next) {
                measure(c, small);
                if (c != nd.a) tot_w += 6;
                tot_w += nodes[c].w;
                if (nodes[c].base > above) above = nodes[c].base;
                int b = nodes[c].h - nodes[c].base;
                if (b > below) below = b;
            }
            nd.w = (int16_t)tot_w;
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_MATRIX:
            measureMatrix(id);
            break;

        case NK_INT: {
            measure(nd.a, small);
            if (nd.b >= 0) measure(nd.b, small);
            if (nd.c >= 0) measure(nd.c, true);
            if (nd.d >= 0) measure(nd.d, true);

            int sym_w = 8;
            int lim_w = 0;
            if (nd.c >= 0 && nodes[nd.c].w > lim_w) lim_w = nodes[nd.c].w;
            if (nd.d >= 0 && nodes[nd.d].w > lim_w) lim_w = nodes[nd.d].w;
            if (lim_w > 0) lim_w += 1;

            int min_above = small ? 10 : 13;
            int min_below = small ? 7 : 9;
            int above = (nodes[nd.a].base > min_above) ? nodes[nd.a].base : min_above;
            int below = ((nodes[nd.a].h - nodes[nd.a].base) > min_below)
                            ? (nodes[nd.a].h - nodes[nd.a].base)
                            : min_below;
            if (nd.d >= 0 && nodes[nd.d].h + 3 > above) above = nodes[nd.d].h + 3;
            if (nd.c >= 0 && nodes[nd.c].h + 1 > below) below = nodes[nd.c].h + 1;
            if (nd.b >= 0) {
                if (nodes[nd.b].base > above) above = nodes[nd.b].base;
                int bb = nodes[nd.b].h - nodes[nd.b].base;
                if (bb > below) below = bb;
            }
            int diff_w = (nd.b >= 0) ? (3 + 6 + nodes[nd.b].w) : 0;
            nd.w = (int16_t)(sym_w + lim_w + 2 + nodes[nd.a].w + diff_w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_BIGOP: {
            measure(nd.a, small);
            if (nd.b >= 0) measure(nd.b, true);
            if (nd.c >= 0) measure(nd.c, true);
            if (nd.d >= 0) measure(nd.d, true);

            int op_w = small ? 9 : 11;
            int op_half_up = small ? 6 : 8;
            int op_half_dn = small ? 4 : 5;

            int lo_w = 0, lo_h = 0;
            if (nd.b >= 0 && nd.c >= 0) {
                lo_w = nodes[nd.b].w + 6 + nodes[nd.c].w;
                lo_h = joinedHeight(nodes[nd.b],nodes[nd.c]);
            } else if (nd.b >= 0) {
                lo_w = nodes[nd.b].w;
                lo_h = nodes[nd.b].h;
            }
            int hi_w = (nd.d >= 0) ? nodes[nd.d].w : 0;
            int hi_h = (nd.d >= 0) ? nodes[nd.d].h : 0;

            int col_w = op_w;
            if (lo_w > col_w) col_w = lo_w;
            if (hi_w > col_w) col_w = hi_w;

            int op_above = op_half_up + ((hi_h > 0) ? (hi_h + 1) : 0);
            int op_below = op_half_dn + ((lo_h > 0) ? (lo_h + 1) : 0);
            int above = (op_above > nodes[nd.a].base) ? op_above : nodes[nd.a].base;
            int ba = nodes[nd.a].h - nodes[nd.a].base;
            int below = (op_below > ba) ? op_below : ba;

            nd.w = (int16_t)(col_w + 3 + nodes[nd.a].w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_LIMIT: {
            measure(nd.a, small);
            measure(nd.b, true);
            measure(nd.c, true);

            int lim_w = 18; /* "lim" = 3*6 */
            int sub_w = nodes[nd.b].w + 8 + nodes[nd.c].w + ((nd.sym_or_op != 0) ? 5 : 0);
            int sub_h = joinedHeight(nodes[nd.b],nodes[nd.c]);
            if (nd.sym_or_op != 0) sub_h += 1;
            int col_w = (lim_w > sub_w) ? lim_w : sub_w;

            int above = (ch_base > nodes[nd.a].base) ? ch_base : nodes[nd.a].base;
            int lim_below = (ch_h - ch_base) + 1 + sub_h;
            int ba = nodes[nd.a].h - nodes[nd.a].base;
            int below = (lim_below > ba) ? lim_below : ba;

            nd.w = (int16_t)(col_w + 3 + nodes[nd.a].w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_DIFF: {
            measure(nd.a, small);
            measure(nd.b, true);
            int ord_w = 0, ord_h = 0, ord_base = 0;
            if (nd.c >= 0) {
                measure(nd.c, true);
                ord_w = nodes[nd.c].w;
                ord_h = nodes[nd.c].h;
                ord_base = nodes[nd.c].base;
            }
            int ord_above = (nd.c >= 0 && ord_base > 4) ? (ord_base - 4) : ((ord_h > 0) ? 2 : 0);
            int num_w = 6 + ord_w;
            int num_h = 8 + ord_above;
            int den_w = 6 + nodes[nd.b].w + ord_w;
            int den_h = nodes[nd.b].h + ord_above;
            int frac_w = ((num_w > den_w) ? num_w : den_w) + 4;
            int bar_above_base = small ? 3 : 4;
            int frac_base = num_h + 2 + bar_above_base;
            int frac_below = (num_h + 5 + den_h) - frac_base;

            bool need_p = !isSimpleAtom(nodes[nd.a]);
            int body_w = nodes[nd.a].w + (need_p ? 8 : 0);
            int body_base = nodes[nd.a].base + (need_p ? 1 : 0);
            int body_below = (nodes[nd.a].h - nodes[nd.a].base) + (need_p ? 1 : 0);

            int above = (frac_base > body_base) ? frac_base : body_base;
            int below = (frac_below > body_below) ? frac_below : body_below;

            nd.w = (int16_t)(frac_w + 2 + body_w);
            nd.base = (int16_t)above;
            nd.h = (int16_t)(above + below);
            break;
        }

        case NK_BINOM: {
            measure(nd.a, true);
            measure(nd.b, true);
            int mw = (nodes[nd.a].w > nodes[nd.b].w) ? nodes[nd.a].w : nodes[nd.b].w;
            int tot_h = nodes[nd.a].h + 3 + nodes[nd.b].h + 2;
            nd.w = (int16_t)(mw + 10);
            nd.h = (int16_t)tot_h;
            nd.base = (int16_t)(tot_h / 2 + (small ? 2 : 3));
            break;
        }
        }
    }

    /* ==================== Vector Primitives & Drawing ==================== */

    void drawSymGlyph(UI_Display *disp, int x, int baseline, uint8_t sym, bool small, uint8_t col) const {
        if (sym >= SYM_COUNT) return;
        const uint8_t *g = symbolRows(sym);
        // The small cell starts at baseline-6, not baseline-7. Keep row 1
        // when it has ink (theta, delta, ...); otherwise take rows 2..9
        // so that pi stays put and mu retains its descender.
        if (small) g = sym==SYM_BETA ? kSmallBeta : g + (g[1] ? 1 : 2);
        disp->draw_math_glyph(x, baseline - (small ? 6 : 8), g,
                              symbolWidth(sym), small ? 8 : 10, col);
    }

    void drawTextSpan(UI_Display *disp, int x, int y, uint16_t off, uint16_t len, uint8_t fsz, uint8_t col) const {
        for (uint16_t i = 0; i < len; i++) {
            disp->draw_char_ascii(x + (int)i * 6, y, src[off + i], fsz, col, -1);
        }
    }

    void drawLitStr(UI_Display *disp, int x, int y, const char *s, uint8_t fsz, uint8_t col) const {
        for (int i = 0; s[i] != '\0'; i++) {
            disp->draw_char_ascii(x + i * 6, y, s[i], fsz, col, -1);
        }
    }

    void drawBracket(UI_Display *disp, int x, int y, int h, bool right, uint8_t col) const {
        if (h < 3) h = 3;
        if (!right) {
            disp->draw_vline(x, y, y + h - 1, col);
            disp->draw_hline(x, x + 2, y, col);
            disp->draw_hline(x, x + 2, y + h - 1, col);
        } else {
            disp->draw_vline(x + 2, y, y + h - 1, col);
            disp->draw_hline(x, x + 2, y, col);
            disp->draw_hline(x, x + 2, y + h - 1, col);
        }
    }

    /* Crisp 4px-wide vector curved parentheses for ALL heights (zero overlap in small/normal) */
    void drawParen(UI_Display *disp, int x, int y, int h, bool right, uint8_t col) const {
        if (h < 5) h = 5;
        if (h <= 10) {
            if (!right) {
                disp->draw_point((uint32_t)(x + 2), (uint32_t)y, col);
                disp->draw_vline(x + 1, y + 1, y + h - 2, col);
                disp->draw_point((uint32_t)(x + 2), (uint32_t)(y + h - 1), col);
            } else {
                disp->draw_point((uint32_t)(x + 1), (uint32_t)y, col);
                disp->draw_vline(x + 2, y + 1, y + h - 2, col);
                disp->draw_point((uint32_t)(x + 1), (uint32_t)(y + h - 1), col);
            }
            return;
        }
        if (!right) {
            disp->draw_vline(x + 1, y + 2, y + h - 3, col);
            disp->draw_point((uint32_t)(x + 2), (uint32_t)(y + 1), col);
            disp->draw_point((uint32_t)(x + 3), (uint32_t)y, col);
            disp->draw_point((uint32_t)(x + 2), (uint32_t)(y + h - 2), col);
            disp->draw_point((uint32_t)(x + 3), (uint32_t)(y + h - 1), col);
        } else {
            disp->draw_vline(x + 2, y + 2, y + h - 3, col);
            disp->draw_point((uint32_t)(x + 1), (uint32_t)(y + 1), col);
            disp->draw_point((uint32_t)x, (uint32_t)y, col);
            disp->draw_point((uint32_t)(x + 1), (uint32_t)(y + h - 2), col);
            disp->draw_point((uint32_t)x, (uint32_t)(y + h - 1), col);
        }
    }

    /* Crisp 5px-wide vector curly braces for sets {a, b} */
    void drawBrace(UI_Display *disp, int x, int y, int h, bool right, uint8_t col) const {
        if (h < 7) h = 7;
        int mid = y + h / 2;
        if (!right) {
            disp->draw_point((uint32_t)(x + 3), (uint32_t)y, col);
            disp->draw_vline(x + 2, y + 1, mid - 1, col);
            disp->draw_point((uint32_t)(x + 1), (uint32_t)mid, col);
            disp->draw_vline(x + 2, mid + 1, y + h - 2, col);
            disp->draw_point((uint32_t)(x + 3), (uint32_t)(y + h - 1), col);
        } else {
            disp->draw_point((uint32_t)(x + 1), (uint32_t)y, col);
            disp->draw_vline(x + 2, y + 1, mid - 1, col);
            disp->draw_point((uint32_t)(x + 3), (uint32_t)mid, col);
            disp->draw_vline(x + 2, mid + 1, y + h - 2, col);
            disp->draw_point((uint32_t)(x + 1), (uint32_t)(y + h - 1), col);
        }
    }

    /* Tall curved vector integral sign ∫ inside [x..x+7, y0..y1] */
    void drawIntegralSign(UI_Display *disp, int x, int y0, int y1, uint8_t col) const {
        if (y1 - y0 < 12) y1 = y0 + 12;
        int stem_x = x + 3;
        /* Top-right hook */
        disp->draw_point((uint32_t)(stem_x + 3), (uint32_t)(y0 + 1), col);
        disp->draw_point((uint32_t)(stem_x + 2), (uint32_t)y0, col);
        disp->draw_point((uint32_t)(stem_x + 1), (uint32_t)y0, col);
        disp->draw_point((uint32_t)(stem_x + 1), (uint32_t)(y0 + 1), col);
        /* Vertical stem (slight italic lean) */
        disp->draw_vline(stem_x + 1, y0 + 1, y0 + 3, col);
        disp->draw_vline(stem_x, y0 + 3, y1 - 3, col);
        disp->draw_vline(stem_x - 1, y1 - 3, y1 - 1, col);
        /* Bottom-left hook */
        disp->draw_point((uint32_t)(stem_x - 1), (uint32_t)y1, col);
        disp->draw_point((uint32_t)(stem_x - 2), (uint32_t)y1, col);
        disp->draw_point((uint32_t)(stem_x - 3), (uint32_t)(y1 - 1), col);
    }

    /* Vector Sigma ∑ or Pi ∏ centered at [x..x+w-1, y0..y1] */
    void drawBigOp(UI_Display *disp, int x, int y0, int w, int h, bool is_prod, uint8_t col) const {
        int y1 = y0 + h - 1;
        int x1 = x + w - 1;
        if (is_prod) {
            disp->draw_hline(x, x1, y0, col);
            disp->draw_vline(x + 2, y0, y1, col);
            disp->draw_vline(x1 - 2, y0, y1, col);
            disp->draw_hline(x + 1, x + 3, y1, col);
            disp->draw_hline(x1 - 3, x1 - 1, y1, col);
        } else {
            int mid = y0 + h / 2;
            disp->draw_hline(x, x1, y0, col);
            disp->draw_point((uint32_t)x1, (uint32_t)(y0 + 1), col);
            disp->draw_line((uint32_t)x, (uint32_t)y0, (uint32_t)(x + w / 2), (uint32_t)mid, col);
            disp->draw_line((uint32_t)(x + w / 2), (uint32_t)mid, (uint32_t)x, (uint32_t)y1, col);
            disp->draw_hline(x, x1, y1, col);
            disp->draw_point((uint32_t)x1, (uint32_t)(y1 - 1), col);
        }
    }

    __attribute__((noinline)) void measureMatrix(int id) {
        PrettyNode &nd = nodes[id];
        int col_w[PRETTY_MATRIX_COLUMNS] = {0};
        int ncols = 0, tot_h = 0, nrows = 0;
        for (int r = nd.a; r >= 0; r = nodes[r].next) {
            int above = 0, below = 0, ci = 0;
            for (int e = nodes[r].a; e >= 0; e = nodes[e].next, ci++) {
                measure(e, true);
                const PrettyNode &cell = nodes[e];
                if (ci < PRETTY_MATRIX_COLUMNS && cell.w > col_w[ci]) col_w[ci] = cell.w;
                if (cell.base > above) above = cell.base;
                if (cell.h-cell.base > below) below = cell.h-cell.base;
            }
            // The highest numerator and the deepest denominator need not
            // belong to the same cell. Cache their shared row geometry.
            nodes[r].base = (int16_t)above;
            nodes[r].h = (int16_t)(above+below);
            if (ci > ncols) ncols = ci;
            tot_h += above+below;
            nrows++;
        }
        if (ncols > PRETTY_MATRIX_COLUMNS) ncols = PRETTY_MATRIX_COLUMNS;
        if (nrows > 1) tot_h += (nrows - 1) * (nrows >= 3 ? 2 : 3);
        int tot_w = 10;
        for (int ci = 0; ci < ncols; ci++) {
            if (ci > 0) tot_w += 6;
            tot_w += col_w[ci];
        }
        nd.w = (int16_t)tot_w;
        nd.h = (int16_t)(tot_h + ((nrows >= 3) ? 2 : 4));
        nd.base = (int16_t)(nd.h / 2 + 3);
    }

    __attribute__((noinline)) void drawMatrix(UI_Display *disp, int id, int x, int top_y, uint8_t col) const {
        const PrettyNode &nd = nodes[id];
        int col_w[PRETTY_MATRIX_COLUMNS] = {0};
        int nrows = 0;
        for (int r = nd.a; r >= 0; r = nodes[r].next, nrows++) {
            int ci = 0;
            for (int e = nodes[r].a; e >= 0; e = nodes[e].next, ci++) {
                if (ci < PRETTY_MATRIX_COLUMNS && nodes[e].w > col_w[ci]) col_w[ci] = nodes[e].w;
            }
        }
        int row_gap = (nrows >= 3) ? 2 : 3;
        drawBracket(disp, x, top_y, nd.h, false, col);
        int ry = top_y + ((nrows >= 3) ? 1 : 2);
        for (int r = nd.a; r >= 0; r = nodes[r].next) {
            const int rh = nodes[r].h, rbase = nodes[r].base;
            int cx = x + 5;
            int ci = 0;
            for (int e = nodes[r].a; e >= 0; e = nodes[e].next, ci++) {
                int cw = (ci < PRETTY_MATRIX_COLUMNS) ? col_w[ci] : nodes[e].w;
                int ex = cx + (cw - nodes[e].w) / 2;
                draw(disp, e, ex, ry + rbase, true, col);
                cx += cw + 6;
            }
            ry += rh + row_gap;
        }
        drawBracket(disp, x + nd.w - 3, top_y, nd.h, true, col);
    }

    void draw(UI_Display *disp, int id, int x, int baseline_y, bool small, uint8_t col) const {
        if (id < 0) return;
        const PrettyNode &nd = nodes[id];
        uint8_t fsz = small ? 8 : 12;
        int ch_base = small ? 6 : 9;
        int top_y = baseline_y - nd.base;

        switch (nd.kind) {
        case NK_TEXT:
            drawTextSpan(disp, x, top_y, nd.text_off, nd.text_len, fsz, col);
            break;

        case NK_LIT:
            if (nd.sym_or_op < LIT_COUNT) {
                drawLitStr(disp, x, top_y, kLits[nd.sym_or_op], fsz, col);
            }
            break;

        case NK_SYM:
            drawSymGlyph(disp, x, baseline_y, nd.sym_or_op, small, col);
            break;

        case NK_UNARY:
            disp->draw_char_ascii(x, baseline_y - ch_base, (char)nd.sym_or_op, fsz, col, -1);
            draw(disp, nd.a, x + 6, baseline_y, small, col);
            break;

        case NK_POSTFIX:
            draw(disp, nd.a, x, baseline_y, small, col);
            if (nd.sym_or_op == '\'') {
                int px = x + nodes[nd.a].w + 1;
                int py = baseline_y - ch_base;
                disp->draw_vline(px, py, py + 2, col);
            } else {
                disp->draw_char_ascii(x + nodes[nd.a].w, baseline_y - ch_base, (char)nd.sym_or_op, fsz, col, -1);
            }
            break;

        case NK_BINOP: {
            draw(disp, nd.a, x, baseline_y, small, col);
            int ox = x + nodes[nd.a].w;
            int op_w = binOpWidth(nd.sym_or_op);
            if (nd.sym_or_op == OP_IMPLICIT) {
                /* Tight 2px implicit multiplication space */
            } else if (nd.sym_or_op == (uint8_t)(0x80U | SYM_DOT)) {
                int dy = baseline_y - (small ? 3 : 4);
                disp->draw_rect(ox + 1, dy, 2, 2, -1, col);
            } else if (nd.sym_or_op & 0x80U) {
                const uint8_t sym = nd.sym_or_op & 0x7FU;
                drawSymGlyph(disp, ox + (op_w - symbolWidth(sym)) / 2, baseline_y, sym, small, col);
            } else if (nd.sym_or_op == OP_ASSIGN) {
                drawLitStr(disp, ox + 1, baseline_y - ch_base, ":=", fsz, col);
            } else if (nd.sym_or_op == OP_EQEQ) {
                drawLitStr(disp, ox + 1, baseline_y - ch_base, "==", fsz, col);
            } else if (nd.sym_or_op == OP_RANGE) {
                drawLitStr(disp, ox + 1, baseline_y - ch_base, "..", fsz, col);
            } else if (nd.sym_or_op == OP_AND) {
                drawLitStr(disp, ox + 2, baseline_y - ch_base, "and", fsz, col);
            } else if (nd.sym_or_op == OP_OR) {
                drawLitStr(disp, ox + 2, baseline_y - ch_base, "or", fsz, col);
            } else if (nd.sym_or_op == OP_SEMI) {
                disp->draw_char_ascii(ox + 1, baseline_y - ch_base, ';', fsz, col, -1);
            } else if (nd.sym_or_op == OP_COMMA) {
                disp->draw_char_ascii(ox, baseline_y - ch_base, ',', fsz, col, -1);
            } else {
                disp->draw_char_ascii(ox + 2, baseline_y - ch_base, (char)nd.sym_or_op, fsz, col, -1);
            }
            draw(disp, nd.b, ox + op_w, baseline_y, small, col);
            break;
        }

        case NK_FRAC: {
            int bar_above_base = small ? 3 : 4;
            int bar_y = baseline_y - bar_above_base;
            int nx = x + (nd.w - nodes[nd.a].w) / 2;
            int dx = x + (nd.w - nodes[nd.b].w) / 2;
            int n_base = bar_y - 2 - (nodes[nd.a].h - nodes[nd.a].base);
            int d_base = bar_y + 3 + nodes[nd.b].base;
            draw(disp, nd.a, nx, n_base, true, col);
            disp->draw_hline(x + 1, x + nd.w - 2, bar_y, col);
            draw(disp, nd.b, dx, d_base, true, col);
            break;
        }

        case NK_POW: {
            draw(disp, nd.a, x, baseline_y, small, col);
            int lift = (nodes[nd.a].base > ch_base + 2) ? (nodes[nd.a].base - 4) : (small ? 3 : 5);
            int exp_base = baseline_y - lift - (nodes[nd.b].h - nodes[nd.b].base);
            draw(disp, nd.b, x + nodes[nd.a].w + 1, exp_base, true, col);
            break;
        }

        case NK_SUB: {
            draw(disp, nd.a, x, baseline_y, small, col);
            int drop = small ? 2 : 3;
            draw(disp, nd.b, x + nodes[nd.a].w, baseline_y + drop, true, col);
            break;
        }

        case NK_SQRT: {
            int idx_w = 0;
            if (nd.b >= 0) {
                idx_w = (nodes[nd.b].w > 3) ? (nodes[nd.b].w - 2) : 1;
            }
            int rx = x + idx_w;
            int oy = top_y;
            int by = top_y + nd.h - 1;
            int hook_y = by - 4;
            if (hook_y < oy + 3) hook_y = oy + 3;
            if (nd.b >= 0) {
                int ibase = hook_y - 1 - (nodes[nd.b].h - nodes[nd.b].base);
                draw(disp, nd.b, x, ibase, true, col);
            }
            disp->draw_line((uint32_t)rx, (uint32_t)hook_y, (uint32_t)(rx + 2), (uint32_t)hook_y, col);
            disp->draw_line((uint32_t)(rx + 2), (uint32_t)hook_y, (uint32_t)(rx + 4), (uint32_t)by, col);
            disp->draw_line((uint32_t)(rx + 4), (uint32_t)by, (uint32_t)(rx + 7), (uint32_t)oy, col);
            disp->draw_hline(rx + 7, x + nd.w - 1, oy, col);
            draw(disp, nd.a, rx + 8, baseline_y, small, col);
            break;
        }

        case NK_ABS:
            disp->draw_vline(x + 1, top_y, top_y + nd.h - 1, col);
            draw(disp, nd.a, x + 3, baseline_y, small, col);
            disp->draw_vline(x + nd.w - 2, top_y, top_y + nd.h - 1, col);
            break;

        case NK_PAREN:
            drawParen(disp, x, top_y, nd.h, false, col);
            draw(disp, nd.a, x + 4, baseline_y, small, col);
            drawParen(disp, x + nd.w - 4, top_y, nd.h, true, col);
            break;

        case NK_FUNC: {
            drawTextSpan(disp, x, baseline_y - ch_base, nd.text_off, nd.text_len, fsz, col);
            int cx = x + (int)nd.text_len * 6;
            drawParen(disp, cx, top_y, nd.h, false, col);
            cx += 4;
            for (int c = nd.a; c >= 0; c = nodes[c].next) {
                if (c != nd.a) {
                    disp->draw_char_ascii(cx, baseline_y - ch_base, ',', fsz, col, -1);
                    cx += 6;
                }
                draw(disp, c, cx, baseline_y, small, col);
                cx += nodes[c].w;
            }
            drawParen(disp, cx, top_y, nd.h, true, col);
            break;
        }

        case NK_CALL: {
            draw(disp, nd.a, x, baseline_y, small, col);
            int cx = x + nodes[nd.a].w;
            drawParen(disp, cx, top_y, nd.h, false, col);
            cx += 4;
            for (int c = nd.b; c >= 0; c = nodes[c].next) {
                if (c != nd.b) {
                    disp->draw_char_ascii(cx, baseline_y - ch_base, ',', fsz, col, -1);
                    cx += 6;
                }
                draw(disp, c, cx, baseline_y, small, col);
                cx += nodes[c].w;
            }
            drawParen(disp, cx, top_y, nd.h, true, col);
            break;
        }

        case NK_INDEX:
            draw(disp, nd.a, x, baseline_y, small, col);
            draw(disp, nd.b, x + nodes[nd.a].w, baseline_y, small, col);
            break;

        case NK_LIST: {
            drawBracket(disp, x, top_y, nd.h, false, col);
            int cx = x + 4;
            for (int c = nd.a; c >= 0; c = nodes[c].next) {
                if (c != nd.a) {
                    disp->draw_char_ascii(cx, baseline_y - ch_base, ',', fsz, col, -1);
                    cx += 6;
                }
                draw(disp, c, cx, baseline_y, small, col);
                cx += nodes[c].w;
            }
            drawBracket(disp, cx + 1, top_y, nd.h, true, col);
            break;
        }

        case NK_SET: {
            drawBrace(disp, x, top_y, nd.h, false, col);
            int cx = x + 5;
            if (nd.a < 0) cx += 2;
            for (int c = nd.a; c >= 0; c = nodes[c].next) {
                if (c != nd.a) {
                    disp->draw_char_ascii(cx, baseline_y - ch_base, ',', fsz, col, -1);
                    cx += 6;
                }
                draw(disp, c, cx, baseline_y, small, col);
                cx += nodes[c].w;
            }
            drawBrace(disp, cx, top_y, nd.h, true, col);
            break;
        }

        case NK_MATRIX:
            drawMatrix(disp, id, x, top_y, col);
            break;

        case NK_INT: {
            int int_y0 = top_y;
            int int_y1 = top_y + nd.h - 1;
            drawIntegralSign(disp, x, int_y0, int_y1, col);
            int lim_w = 0;
            if (nd.d >= 0) {
                if (nodes[nd.d].w > lim_w) lim_w = nodes[nd.d].w;
                draw(disp, nd.d, x + 8, int_y0 + nodes[nd.d].base, true, col);
            }
            if (nd.c >= 0) {
                if (nodes[nd.c].w > lim_w) lim_w = nodes[nd.c].w;
                int lo_base = int_y1 - (nodes[nd.c].h - nodes[nd.c].base) + 1;
                draw(disp, nd.c, x + 7, lo_base, true, col);
            }
            if (lim_w > 0) lim_w += 1;
            int bx = x + 8 + lim_w + 2;
            draw(disp, nd.a, bx, baseline_y, small, col);
            if (nd.b >= 0) {
                int dx = bx + nodes[nd.a].w + 3;
                disp->draw_char_ascii(dx, baseline_y - ch_base, 'd', fsz, col, -1);
                draw(disp, nd.b, dx + 6, baseline_y, small, col);
            }
            break;
        }

        case NK_BIGOP: {
            int op_w = small ? 9 : 11;
            int op_half_up = small ? 6 : 8;
            int op_half_dn = small ? 4 : 5;
            int op_h = op_half_up + op_half_dn;
            int op_y0 = baseline_y - op_half_up;

            int lo_w = 0;
            if (nd.b >= 0 && nd.c >= 0) lo_w = nodes[nd.b].w + 6 + nodes[nd.c].w;
            else if (nd.b >= 0) lo_w = nodes[nd.b].w;
            int hi_w = (nd.d >= 0) ? nodes[nd.d].w : 0;

            int col_w = op_w;
            if (lo_w > col_w) col_w = lo_w;
            if (hi_w > col_w) col_w = hi_w;

            drawBigOp(disp, x + (col_w - op_w) / 2, op_y0, op_w, op_h, (nd.sym_or_op != 0), col);
            if (nd.d >= 0) {
                int hx = x + (col_w - hi_w) / 2;
                int hbase = op_y0 - 1 - (nodes[nd.d].h - nodes[nd.d].base);
                draw(disp, nd.d, hx, hbase, true, col);
            }
            if (nd.b >= 0) {
                int lx = x + (col_w - lo_w) / 2;
                int lo_top = op_y0 + op_h + 1;
                int lbase = lo_top + nodes[nd.b].base;
                if (nd.c >= 0 && nodes[nd.c].base > nodes[nd.b].base) {
                    lbase = lo_top + nodes[nd.c].base;
                }
                draw(disp, nd.b, lx, lbase, true, col);
                if (nd.c >= 0) {
                    disp->draw_char_ascii(lx + nodes[nd.b].w, lbase - 6, '=', 8, col, -1);
                    draw(disp, nd.c, lx + nodes[nd.b].w + 6, lbase, true, col);
                }
            }
            draw(disp, nd.a, x + col_w + 3, baseline_y, small, col);
            break;
        }

        case NK_LIMIT: {
            int lim_w = 18;
            int sub_w = nodes[nd.b].w + 8 + nodes[nd.c].w + ((nd.sym_or_op != 0) ? 5 : 0);
            int col_w = (lim_w > sub_w) ? lim_w : sub_w;

            drawLitStr(disp, x + (col_w - lim_w) / 2, baseline_y - ch_base, "lim", fsz, col);
            int sx = x + (col_w - sub_w) / 2;
            int sub_top = baseline_y + (small ? 2 : 3) + 1;
            int sbase = sub_top + ((nodes[nd.b].base > nodes[nd.c].base) ? nodes[nd.b].base : nodes[nd.c].base);
            draw(disp, nd.b, sx, sbase, true, col);
            drawSymGlyph(disp, sx + nodes[nd.b].w + 1, sbase, SYM_ARROW, true, col);
            int px = sx + nodes[nd.b].w + 8;
            draw(disp, nd.c, px, sbase, true, col);
            if (nd.sym_or_op != 0) {
                int dx = px + nodes[nd.c].w;
                int dy = sbase - 6;
                disp->draw_hline(dx + 1, dx + 3, dy + 1, col);
                if (nd.sym_or_op == 1) {
                    disp->draw_vline(dx + 2, dy, dy + 2, col);
                }
            }
            draw(disp, nd.a, x + col_w + 3, baseline_y, small, col);
            break;
        }

        case NK_DIFF: {
            int ord_w = (nd.c >= 0) ? nodes[nd.c].w : 0;
            int ord_h = (nd.c >= 0) ? nodes[nd.c].h : 0;
            int ord_base = (nd.c >= 0) ? nodes[nd.c].base : 0;
            int ord_above = (nd.c >= 0 && ord_base > 4) ? (ord_base - 4) : ((ord_h > 0) ? 2 : 0);
            int num_w = 6 + ord_w;
            int den_w = 6 + nodes[nd.b].w + ord_w;
            int frac_w = ((num_w > den_w) ? num_w : den_w) + 4;
            int bar_y = baseline_y - (small ? 3 : 4);

            /* Numerator: d or d^n */
            int nx = x + (frac_w - num_w) / 2;
            int n_base = bar_y - 4;
            disp->draw_char_ascii(nx, n_base - 6, 'd', 8, col, -1);
            if (nd.c >= 0) {
                draw(disp, nd.c, nx + 6, n_base - 2, true, col);
            }
            /* Bar */
            disp->draw_hline(x + 1, x + frac_w - 2, bar_y, col);
            /* Denominator: dx or dx^n */
            int dx = x + (frac_w - den_w) / 2;
            int d_base = bar_y + 3 + nodes[nd.b].base + ord_above;
            disp->draw_char_ascii(dx, d_base - 6, 'd', 8, col, -1);
            draw(disp, nd.b, dx + 6, d_base, true, col);
            if (nd.c >= 0) {
                draw(disp, nd.c, dx + 6 + nodes[nd.b].w, d_base - 2, true, col);
            }

            /* Body */
            int bx = x + frac_w + 2;
            bool need_p = !isSimpleAtom(nodes[nd.a]);
            if (need_p) {
                int ph = nodes[nd.a].h + 2;
                int py = baseline_y - nodes[nd.a].base - 1;
                drawParen(disp, bx, py, ph, false, col);
                draw(disp, nd.a, bx + 4, baseline_y, small, col);
                drawParen(disp, bx + 4 + nodes[nd.a].w, py, ph, true, col);
            } else {
                draw(disp, nd.a, bx, baseline_y, small, col);
            }
            break;
        }

        case NK_BINOM: {
            drawParen(disp, x, top_y, nd.h, false, col);
            int inner_w = nd.w - 10;
            int nx = x + 5 + (inner_w - nodes[nd.a].w) / 2;
            int kx = x + 5 + (inner_w - nodes[nd.b].w) / 2;
            int ny = top_y + 1;
            int ky = ny + nodes[nd.a].h + 3;
            draw(disp, nd.a, nx, ny + nodes[nd.a].base, true, col);
            draw(disp, nd.b, kx, ky + nodes[nd.b].base, true, col);
            drawParen(disp, x + nd.w - 4, top_y, nd.h, true, col);
            break;
        }
        }
    }
};

static PrettyCtx *s_scratch_ctx = NULL;
static bool s_scratch_in_use = false;

static PrettyCtx *acquirePrettyCtx(bool *out_owned) {
    *out_owned = false;
    if (!s_scratch_in_use && s_scratch_ctx != NULL) {
        s_scratch_in_use = true;
        return s_scratch_ctx;
    }
    PrettyCtx *ctx = (PrettyCtx *)malloc(sizeof(PrettyCtx));
    if (ctx == NULL) return NULL;
    ctx->clear();
    if (s_scratch_in_use) {
        *out_owned = true;
    } else {
        s_scratch_ctx = ctx;
        s_scratch_in_use = true;
    }
    return ctx;
}

static void releasePrettyCtx(PrettyCtx *ctx, bool owned) {
    if (ctx == NULL) return;
    if (owned) {
        free(ctx);
    } else if (ctx == s_scratch_ctx) {
        if (ctx->cached_root < 0) ctx->src = NULL;
        s_scratch_in_use = false;
    }
}

static bool matchIdentInList(const char *tok, size_t len,
                             const char *const *list, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (strncmp(tok, list[i], len) == 0 && list[i][len] == '\0') {
            return true;
        }
    }
    return false;
}

static __attribute__((noinline)) void
renderPrettyPlainFallback(UI_Display *disp, const char *expr,
                          int vx, int vy, int vw, int vh,
                          int pan_x, CalcPrettyAlign align,
                          bool small_root, uint8_t fg,
                          CalcPrettyBounds *out_bounds) {
    uint8_t fsz = small_root ? 8 : 12;
    char plain[256];
    calcFormatPlainDisplay(expr, plain, sizeof(plain));
    int tw = disp->measure_text_px(plain, fsz);
    if (out_bounds != NULL) {
        out_bounds->width = tw;
        out_bounds->height = (int)fsz;
        out_bounds->baseline = small_root ? 6 : 9;
        out_bounds->ok = false;
    }
    int draw_x = vx - pan_x;
    if (tw <= vw) {
        if (align == PRETTY_ALIGN_CENTER) draw_x = vx + (vw - tw) / 2;
        else if (align == PRETTY_ALIGN_RIGHT) draw_x = vx + vw - tw;
        else draw_x = vx;
    } else if (align == PRETTY_ALIGN_CENTER) {
        draw_x = vx + 4 - pan_x;
    }
    disp->draw_text_raw(draw_x, vy + (vh - (int)fsz) / 2, fsz, fg, -1, plain);
}

} /* namespace */

bool calcPrettyHasRichMath(const char *expr) {
    if (expr == NULL || expr[0] == '\0') return false;
    static const char *const kWordSyms[] = {
        "oo", "pi", "infinity", "theta", "alpha", "beta", "gamma",
        "delta", "Delta", "lambda", "mu", "sigma", "omega", "inf"
    };
    static const char *const kBracketTags[] = { "list", "matrix", "set" };
    static const char *const kFuncTags[] = {
        "sqrt", "surd", "root", "NTHROOT", "abs", "exp",
        "int", "integrate", "sum", "product", "prod",
        "limit", "diff", "derive", "comb", "binomial",
        "log10", "logb", "polar_complex"
    };

    for (const char *p = expr; *p != '\0'; ) {
        unsigned char c = (unsigned char)*p;
        if (c == '/' || c == '^' || c == '!' || c == '\'' || c == '{' || c >= 0x80U) {
            return true;
        }
        if (c == '[' && p[1] == '[') return true;
        if (c == '*' && p[1] == '*') return true;
        if ((c == '<' || c == '>' || c == '!') && p[1] == '=') return true;
        if (c == '+' && p[1] == '-') return true;
        if (c == '-' && p[1] == '>') return true;
        if (c == '|' && p[1] == '_') return true;

        if (isalpha(c) || c == '_') {
            const char *start = p++;
            while (isalnum((unsigned char)*p) || *p == '_') p++;
            size_t len = (size_t)(p - start);
            if (*p == '(') {
                if (matchIdentInList(start, len, kFuncTags, sizeof(kFuncTags) / sizeof(kFuncTags[0]))) {
                    return true;
                }
            } else if (*p == '[') {
                if (matchIdentInList(start, len, kBracketTags, sizeof(kBracketTags) / sizeof(kBracketTags[0]))) {
                    return true;
                }
            }
            if (matchIdentInList(start, len, kWordSyms, sizeof(kWordSyms) / sizeof(kWordSyms[0]))) {
                return true;
            }
            continue;
        }
        p++;
    }
    return false;
}

bool calcPrettyMeasure(const char *expr, bool small_root, CalcPrettyBounds *out_bounds) {
    if (out_bounds != NULL) {
        out_bounds->width = 0;
        out_bounds->height = 0;
        out_bounds->baseline = 0;
        out_bounds->ok = false;
    }
    if (expr == NULL || expr[0] == '\0') return false;

    bool owned = false;
    PrettyCtx *ctx = acquirePrettyCtx(&owned);
    if (ctx == NULL) return false;

    int root = ctx->layout(expr, small_root);
    if (root >= 0 && out_bounds != NULL) {
        out_bounds->width = ctx->nodes[root].w;
        out_bounds->height = ctx->nodes[root].h;
        out_bounds->baseline = ctx->nodes[root].base;
        out_bounds->ok = true;
    }
    releasePrettyCtx(ctx, owned);
    return root >= 0;
}

void calcPrettyRenderEx(UI_Display *disp, const char *expr,
                        int vx, int vy, int vw, int vh,
                        int pan_x, int pan_y,
                        CalcPrettyAlign align, bool small_root, uint8_t fg,
                        CalcPrettyBounds *out_bounds) {
    if (out_bounds != NULL) {
        out_bounds->width = 0;
        out_bounds->height = 0;
        out_bounds->baseline = 0;
        out_bounds->ok = false;
    }
    if (disp == NULL || expr == NULL || expr[0] == '\0' || vw <= 0 || vh <= 0) {
        return;
    }

    bool owned = false;
    PrettyCtx *ctx = acquirePrettyCtx(&owned);
    // Keep long plain text scrollable even when the AST arena did not fit.
    int root = ctx ? ctx->layout(expr, small_root) : -1;
    disp->setClip(vx, vy, vx + vw - 1, vy + vh - 1);

    if (root >= 0) {
        int rw = ctx->nodes[root].w;
        int rh = ctx->nodes[root].h;
        int rb = ctx->nodes[root].base;
        if (out_bounds != NULL) {
            out_bounds->width = rw;
            out_bounds->height = rh;
            out_bounds->baseline = rb;
            out_bounds->ok = true;
        }
        int draw_x = vx - pan_x;
        if (rw <= vw) {
            if (align == PRETTY_ALIGN_CENTER) draw_x = vx + (vw - rw) / 2;
            else if (align == PRETTY_ALIGN_RIGHT) draw_x = vx + vw - rw;
            else draw_x = vx;
        } else if (align == PRETTY_ALIGN_CENTER) {
            draw_x = vx + 4 - pan_x;
        }
        int draw_top = (rh <= vh) ? (vy + (vh - rh) / 2) : (vy + 2 - pan_y);
        ctx->draw(disp, root, draw_x, draw_top + rb, small_root, fg);
    } else {
        renderPrettyPlainFallback(disp, expr, vx, vy, vw, vh, pan_x, align,
                                  small_root, fg, out_bounds);
    }

    disp->resetClip();
    releasePrettyCtx(ctx, owned);
}

void calcPrettyRender(UI_Display *disp, const char *expr,
                      int vx, int vy, int vw, int vh,
                      int pan_x, int pan_y,
                      CalcPrettyBounds *out_bounds) {
    calcPrettyRenderEx(disp, expr, vx, vy, vw, vh, pan_x, pan_y,
                       PRETTY_ALIGN_CENTER, false, UI_COL_INK, out_bounds);
}

void calcPrettyReleaseCache(void) {
    if (!s_scratch_in_use && s_scratch_ctx != NULL) {
        free(s_scratch_ctx);
        s_scratch_ctx = NULL;
    }
}

static bool isIdentCharPlain(char c) {
    unsigned char uc = (unsigned char)c;
    return isalnum(uc) || uc == '_';
}

static bool findBalancedPolarArgs(const char *arg_start, const char **out_comma, const char **out_end) {
    int depth = 0;
    const char *comma = NULL;
    for (const char *q = arg_start; *q != '\0'; q++) {
        if (*q == '"') {
            q++;
            while (*q != '\0' && *q != '"') {
                if (*q == '\\' && q[1] != '\0') q++;
                q++;
            }
            if (*q == '\0') return false;
            continue;
        }
        if (*q == '(' || *q == '[' || *q == '{') {
            depth++;
        } else if (*q == ')' || *q == ']' || *q == '}') {
            if (depth == 0) {
                if (*q == ')' && comma != NULL) {
                    *out_comma = comma;
                    *out_end = q;
                    return true;
                }
                return false;
            }
            depth--;
        } else if (*q == ',' && depth == 0) {
            if (comma != NULL) return false; /* more than 2 args */
            comma = q;
        }
    }
    return false;
}

void calcFormatPlainDisplay(const char *src, char *dst, size_t cap) {
    if (dst == NULL || cap == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }

    size_t out = 0U;
    auto emitChar = [&](char ch) {
        if (out + 1U < cap) {
            dst[out++] = ch;
        }
    };

    char br_stack[16];
    int br_sp = 0;
    bool in_str = false;

    const char *p = src;
    while (*p != '\0') {
        if (in_str) {
            char ch = *p++;
            emitChar(ch);
            if (ch == '\\' && *p != '\0') {
                emitChar(*p++);
            } else if (ch == '"') {
                in_str = false;
            }
            continue;
        }

        if (*p == '"') {
            in_str = true;
            emitChar(*p++);
            continue;
        }

        bool word_start = (p == src) || !isIdentCharPlain(p[-1]);
        if (word_start) {
            if (strncmp(p, "list[", 5U) == 0) {
                p += 5;
                if (br_sp < 16) br_stack[br_sp++] = ']';
                emitChar('[');
                continue;
            }
            if (strncmp(p, "matrix[", 7U) == 0) {
                p += 7;
                if (br_sp < 16) br_stack[br_sp++] = ']';
                emitChar('[');
                continue;
            }
            if (strncmp(p, "set[", 4U) == 0) {
                p += 4;
                if (br_sp < 16) br_stack[br_sp++] = '}';
                emitChar('{');
                continue;
            }
            if (strncmp(p, "polar_complex(", 14U) == 0) {
                const char *comma = NULL;
                const char *endp = NULL;
                if (findBalancedPolarArgs(p + 14, &comma, &endp)) {
                    for (const char *q = p + 14; q < comma; q++) {
                        emitChar(*q);
                    }
                    emitChar('|');
                    emitChar('_');
                    for (const char *q = comma + 1; q < endp; q++) {
                        emitChar(*q);
                    }
                    p = endp + 1;
                    continue;
                }
            }
        }

        if (*p == '[') {
            if (br_sp < 16) br_stack[br_sp++] = ']';
            emitChar(*p++);
            continue;
        }
        if (*p == ']') {
            char close_ch = (br_sp > 0) ? br_stack[--br_sp] : ']';
            emitChar(close_ch);
            p++;
            continue;
        }

        emitChar(*p++);
    }

    dst[out] = '\0';
}
