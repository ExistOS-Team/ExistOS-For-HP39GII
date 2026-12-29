#include "SheetCodec.h"
#include "SheetHost.h"
#include "graphics/FileName.h"
#include "../calc/CalcDecimal.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <strings.h>
namespace sheet {
static const char *const kinds[] = {"@param", "@fn",    "@calc",   "@assert", "@check", "@note",
                                    "@strip", "@column", "@ref",   "@section", "@mat"};
static const char *const sources[] = {"native", "graph", "data", "history"};
static const char *const domains[] = {"all", "math", "research", "ee", "mech", "plugin"};
bool isFile(const char *s) {
    return s && strlen(s) > 7 && !strcasecmp(s + strlen(s) - 7, ".dnb.md");
}
bool safePath(const char *s) { return filename::validPath(s); }
static bool safeId(const char *s) {
    // Keep the exact legacy document-ID grammar independent of filenames.
    if(!s||!*s||strstr(s,"..")||strlen(s)>127)return false;
    for(;*s;++s) if(*s<' '||*s>'~'||strchr(":*?\"<>|\\",*s))return false;
    return true;
}
static bool utf8(const char *p) {
    const auto *s = (const uint8_t *)p;
    while (*s) {
        unsigned a = *s++;
        if (a < 128) {
            if (a < 32 && a != 9)
                return false;
            continue;
        }
        unsigned n = a >= 240 ? 3 : a >= 224 ? 2 : 1;
        if (a < 194 || a > 244 || (a == 224 && *s < 160) || (a == 237 && *s >= 160) ||
            (a == 240 && *s < 144) || (a == 244 && *s >= 144))
            return false;
        while (n--)
            if ((*s++ & 192) != 128)
                return false;
    }
    return true;
}
static char *word(char *&s) {
    while (*s == ' ')
        s++;
    char *p = s;
    while (*s && *s != ' ')
        s++;
    if (*s)
        *s++ = 0;
    return p;
}
static int lookup(const char *s, const char *const *list, int n) {
    for (int i = 0; i < n; i++)
        if (!strcmp(s, list[i]))
            return i;
    return -1;
}
static bool integer(const char *s, uint32_t &n) {
    n = 0;
    if (!*s)
        return false;
    while (*s) {
        unsigned d = *s++ - '0';
        if (d > 9 || n > (UINT32_MAX - d) / 10)
            return false;
        n = n * 10 + d;
    }
    return true;
}
static bool numeric(const char *s, double &x) {
    if (!strcmp(s, "?")) {
        x = NAN;
        return true;
    }
    return number(s, x);
}
static bool unit(char (&u)[10], const char *s) {
    return *s && copy(u, !strcmp(s, "-") ? "" : s);
}
static const char *splitLegacyAssertLabel(char *s) {
    // Strip optional trailing human label after a completed @assert expression
    // while keeping spaced expressions like "a >= 1.5" intact.
    const char *p = s;
    bool prevOp = true;
    int pd = 0;
    while (*p) {
        while (*p == ' ' || *p == '\t')
            p++;
        if (!*p)
            break;
        if (!prevOp && pd == 0 && (uint8_t(*p) >= 128 || (isalpha(uint8_t(*p)) || *p == '_'))) {
            // Terminate only the inferred legacy expression. Preserve label bytes.
            const char *label=p;
            while (p > s && (p[-1] == ' ' || p[-1] == '\t')) p--;
            if (p==label) return nullptr; // no token separator
            s[p-s]=0;
            return label;
        }
        if (*p == '(') {
            pd++;
            prevOp = true;
            p++;
        } else if (*p == ')') {
            if (pd > 0)
                pd--;
            prevOp = false;
            p++;
        } else if (strchr("+-*/^<>=&|!,", *p)) {
            prevOp = true;
            p++;
            while (*p && strchr("=&|", *p))
                p++;
        } else {
            prevOp = false;
            while (*p && *p != ' ' && *p != '\t' && !strchr("()+-*/^<>=&|!,", *p))
                p++;
        }
    }
    return nullptr;
}
static bool isFnBodyChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
static bool remapFnArgs(const char *expr, const char *a1, const char *a2, char (&out)[96]) {
    bool map1 = a1 && *a1 && strcmp(a1, "x");
    bool map2 = a2 && *a2 && strcmp(a2, "y");
    if (!map1 && !map2)
        return copy(out, expr);
    size_t pos = 0;
    const char *s = expr;
    while (*s) {
        if ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z')) {
            const char *p = s;
            while (isFnBodyChar(*s))
                s++;
            size_t len = size_t(s - p);
            const char *rep = p;
            if (map1 && len == strlen(a1) && !memcmp(p, a1, len)) {
                rep = "x";
                len = 1;
            } else if (map2 && len == strlen(a2) && !memcmp(p, a2, len)) {
                rep = "y";
                len = 1;
            }
            if (pos + len >= sizeof out)
                return false;
            memcpy(out + pos, rep, len);
            pos += len;
        } else {
            if (pos + 1 >= sizeof out)
                return false;
            out[pos++] = *s++;
        }
    }
    out[pos] = 0;
    return true;
}
void Decoder::start(Book &b) {
    book = &b;
    reset(b);
    hash = 2166136261u;
    lineNo = length = phase = sheetVer = 0;
}
bool Decoder::feed(const char *s, size_t n) {
    while (n--) {
        char c = *s++;
        if (!c || length >= sizeof(line) - 1)
            return false;
        // Keep the ordinary line-size contract, extending only bounded,
        // structured records. No arbitrary increase to notes/extra data.
        if (length >= 253 && c != '\r' && c != '\n' &&
            !(phase == 2 && (!memcmp(line, "@mat ", 5) ||
                            !memcmp(line, "@case2 ", 7) ||
                            !memcmp(line, "@case3 ", 7))))
            return false;
        hash = (hash ^ uint8_t(c)) * 16777619u;
        line[length++] = c;
        if (c == '\n') {
            if (!parse())
                return false;
            length = 0;
        }
    }
    return true;
}
bool Decoder::parse() {
    auto &b = *book;
    lineNo++;
    char *s = line;
    unsigned len = length;
    if (len && s[len - 1] == '\n')
        len--;
    if (len && s[len - 1] == '\r')
        len--;
    char last = s[len];
    s[len] = 0;
    if (!utf8(s))
        return false;
    if (lineNo == 1 && len >= 3 && uint8_t(s[0]) == 239 && uint8_t(s[1]) == 187 && uint8_t(s[2]) == 191)
        s += 3;
    if (!strcmp(s, "\x60\x60\x60"
                   "datum-sheet")) {
        if (phase != 0)
            return false;
        phase = 1;
        return true;
    }
    if ((phase == 1 || phase == 2) && !strcmp(s, "\x60\x60\x60")) {
        if (phase != 2)
            return false;
        phase = 3;
        return true;
    }
    char *end = strchr(s, ' ');
    if (end)
        *end = 0;
    int k = lookup(s, kinds, 11);
    bool known = k >= 0 || !strcmp(s, "@sheet") || !strcmp(s, "@domain") || !strcmp(s, "@table") ||
                 !strcmp(s, "@row") || !strcmp(s, "@case") || !strcmp(s, "@case2") ||
                 !strcmp(s, "@case3") || !strcmp(s, "@next") || !strcmp(s, "@label");
    if (end)
        *end = ' ';
    if (phase == 0 || phase == 3 || !known) {
        line[len] = last;
        if (!b.appendExtraBytes(line, length))
            return false;
        if (!phase)
            b.prefix = b.inner = b.total;
        else if (phase != 3) {
            b.inner = b.total;
            b.readonly = 1;
        }
        return true;
    }
    const char *type = word(s);
    if (!strcmp(type, "@sheet")) {
        if (phase != 1)
            return false;
        const char *ver = word(s);
        if (!strcmp(ver, "1"))
            sheetVer = 1;
        else if (!strcmp(ver, "2"))
            sheetVer = 2;
        else if (!strcmp(ver, "3"))
            sheetVer = 3;
        else if (!strcmp(ver, "4"))
            sheetVer = 4;
        else
            return false;
        if (!copy(b.id, word(s)) || !b.id[0] || !safeId(b.id) || strchr(b.id, '/') ||
            !integer(word(s), b.revision))
            return false;
        const char *a = word(s);
        b.angle = !strcmp(a, "deg") ? Deg : !strcmp(a, "rad") ? Rad : Unknown;
        int src = lookup(word(s), sources, 4);
        if (src < 0 || !b.angle)
            return false;
        b.source = Source(src);
        phase = 2;
        return *s && copy(b.title, s);
    }
    if (phase != 2)
        return false;
    if (!strcmp(type, "@label")) {
        // Canonical v4 annotation comes after its assertion. Duplicate,
        // orphaned and legacy-version labels are invalid, never ignored.
        if (sheetVer != 4) return false;
        const int i=b.find(word(s));
        return i>=0 && b.setAssertLabel(unsigned(i),s);
    }
    if (!strcmp(type, "@domain")) {
        int d = lookup(word(s), domains, 6);
        if (d < 0 || *s)
            return false;
        b.domain = Domain(d);
        return true;
    }
    if (!strcmp(type, "@table")) {
        if (b.width)
            return false;
        while (*s) {
            char *name = word(s);
            char *u = strchr(name, ':');
            if (!u || b.width >= MaxCols)
                return false;
            *u++ = 0;
            if (!copy(b.column[b.width], name) || !unit(b.unit[b.width], u))
                return false;
            b.width++;
        }
        return b.width != 0;
    }
    if (!strcmp(type, "@next")) {
        uint32_t n;
        if (!integer(word(s), n) || n > 65535 || *s)
            return false;
        uint32_t minNext = 1;
        for (unsigned j = 0; j < b.rows; j++)
            if (b.ids[j] >= minNext)
                minNext = b.ids[j] + 1;
        if (n && n < minNext)
            return false;
        b.nextId = uint16_t(n ? n : minNext);
        return true;
    }
    if (!strcmp(type, "@row")) {
        unsigned i = b.rows;
        uint32_t id, why;
        if (!b.width || i >= Rows || !integer(word(s), id) || !id || id > 65535 || !integer(word(s), why) ||
            why > 255)
            return false;
        // nextId is maintained above every accepted ID, including explicit
        // @next declarations (zero denotes exhausted 16-bit ID space).
        // Increasing IDs are unique by construction. Preserve the duplicate
        // check for reordered rows, explicit high nextId and exhaustion.
        if (!b.nextId || id < b.nextId)
            for (unsigned j = 0; j < i; j++)
                if (b.ids[j] == id)
                    return false;
        if (!b.ensureBlock(i))
            return false;
        b.ids[i] = uint16_t(id);
        if (b.nextId && id >= b.nextId)
            b.nextId = uint16_t(id + 1);
        b.rows++;
        b.reason[i] = uint8_t(why);
        if (why)
            b.excluded[i / 8] |= uint8_t(1u << (i % 8));
        for (unsigned c = 0; c < MaxCols; c++) {
            double x = NAN;
            if (c < b.width && !numeric(word(s), x))
                return false;
            b.setCellRaw(i, c, x);
        }
        return !*s;
    }
    if (!strcmp(type, "@case")) {
        if (!b.ensureCases() || b.caseTable->count >= MaxCases)
            return false;
        CaseSnapshot &c = b.caseTable->items[b.caseTable->count++];
        memset(&c, 0, sizeof(c));
        if (!copy(c.name, word(s)) || !identifier(c.name))
            return false;
        for (unsigned j = 0; j + 1 < b.caseTable->count; j++)
            if (!strcmp(b.caseTable->items[j].name, c.name))
                return false;
        double inVal = NAN, outVal = NAN;
        if (!integer(word(s), c.rules) || !integer(word(s), c.revision) || !numeric(word(s), inVal) ||
            !numeric(word(s), outVal) || *s)
            return false;
        c.params[0] = inVal;
        c.paramMask = 1u;
        c.outputs[0] = outVal;
        c.watchCount = 1;
        return true;
    }
    if (!strcmp(type, "@case2") || !strcmp(type, "@case3")) {
        const bool v3 = !strcmp(type, "@case3");
        if ((v3 && sheetVer < 3) || !b.ensureCases() || b.caseTable->count >= MaxCases)
            return false;
        CaseSnapshot &c = b.caseTable->items[b.caseTable->count++];
        memset(&c, 0, sizeof(c));
        for (unsigned w = 0; w < MaxCaseWatch; w++)
            c.outputs[w] = NAN;
        const char *name = word(s);
        if (v3) {
            // Hex-encoded UTF-8 preserves spaces and localised display names
            // without confusing the named-value grammar or consuming quotes.
            auto hex = [](char ch) -> int {
                if (ch >= '0' && ch <= '9') return ch - '0';
                if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
                if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
                return -1;
            };
            const size_t n = strlen(name);
            if (!n || (n & 1) || n / 2 >= sizeof c.name)
                return false;
            for (size_t j = 0; j < n; j += 2) {
                int hi = hex(name[j]), lo = hex(name[j+1]);
                if (hi < 0 || lo < 0 || !(hi || lo))
                    return false;
                c.name[j / 2] = char((hi << 4) | lo);
            }
            if (!utf8(c.name))
                return false;
        } else if (!copy(c.name, name) || !identifier(c.name))
            return false;
        for (unsigned j = 0; j + 1 < b.caseTable->count; j++)
            if (!strcmp(b.caseTable->items[j].name, c.name))
                return false;
        if (!integer(word(s), c.rules) || !integer(word(s), c.revision))
            return false;
        if (v3) {
            uint32_t verdict, rowId;
            if (!integer(word(s), verdict) || verdict > 3 || !integer(word(s), rowId) || rowId > 65535)
                return false;
            c.setVerdict(CaseVerdict(verdict), uint16_t(rowId));
        }
        while (*s == ' ')
            s++;
        char *bar = strchr(s, '|');
        char *pPart = s;
        char *oPart = nullptr;
        if (bar) {
            *bar = 0;
            oPart = bar + 1;
        }
        uint8_t outputMask = 0;
        // Parse comma-separated name=val pairs for params.
        while (*pPart) {
            while (*pPart == ' ' || *pPart == ',')
                pPart++;
            if (!*pPart)
                break;
            char *comma = strchr(pPart, ',');
            if (comma)
                *comma = 0;
            char *eq = strchr(pPart, '=');
            if (!eq)
                return false;
            *eq++ = 0;
            size_t el = strlen(eq);
            while (el && (eq[el - 1] == ' ' || eq[el - 1] == '\t'))
                eq[--el] = 0;
            double v = NAN;
            if (!numeric(eq, v))
                return false;
            unsigned ord = 0;
            bool found = false;
            for (unsigned i = 0; i < b.count && ord < MaxCaseParams; i++) {
                if (b.rule[i].kind() != Param)
                    continue;
                if (!strcmp(b.rule[i].name, pPart)) {
                    if (c.paramMask & (1u << ord))
                        return false;
                    c.params[ord] = v;
                    c.paramMask |= uint16_t(1u << ord);
                    found = true;
                    break;
                }
                ord++;
            }
            if (!found)
                return false;
            if (!comma)
                break;
            pPart = comma + 1;
        }
        if (oPart) {
            while (*oPart) {
                while (*oPart == ' ' || *oPart == ',')
                    oPart++;
                if (!*oPart)
                    break;
                char *comma = strchr(oPart, ',');
                if (comma)
                    *comma = 0;
                char *eq = strchr(oPart, '=');
                if (!eq)
                    return false;
                *eq++ = 0;
                size_t el = strlen(eq);
                while (el && (eq[el - 1] == ' ' || eq[el - 1] == '\t'))
                    eq[--el] = 0;
                double v = NAN;
                if (!numeric(eq, v))
                    return false;
                // A legacy v1 output has a numeric value but no rule identity.
                // A renamed legacy snapshot may need v3 name escaping; keep
                // its anonymous evidence without pretending it belongs to a rule.
                if (v3 && !strcmp(oPart, "-")) {
                    if (comma || outputMask || b.caseTable->watchSlot[0] != 255)
                        return false;
                    c.outputs[0] = v;
                    c.watchCount = 1;
                    break;
                }
                int slot = b.find(oPart);
                if (slot < 0)
                    return false;
                {
                    int wi = -1;
                    for (unsigned w = 0; w < MaxCaseWatch; w++) {
                        if (b.caseTable->watchSlot[w] == uint8_t(slot)) {
                            wi = int(w);
                            break;
                        }
                        if (b.caseTable->watchSlot[w] == 255) {
                            b.caseTable->watchSlot[w] = uint8_t(slot);
                            wi = int(w);
                            break;
                        }
                    }
                    if (wi < 0 || (outputMask & (1u << wi)))
                        return false;
                    outputMask |= uint8_t(1u << wi);
                    c.outputs[wi] = v;
                    if (unsigned(wi) + 1 > c.watchCount)
                        c.watchCount = uint8_t(wi + 1);
                }
                if (!comma)
                    break;
                oPart = comma + 1;
            }
        }
        return true;
    }
    if (k < 0 || b.count >= Slots)
        return false;
    unsigned idx = b.count++;
    Rule &r = b.rule[idx];
    memset(&r, 0, sizeof(r));
    r.setKind(Kind(k));
    r.value = NAN;
    char *nameTok = word(s);
    if (k == Fn) {
        char arg1[12] = {}, arg2[12] = {};
        char *lp = strchr(nameTok, '(');
        if (lp) {
            char *rp = strchr(lp, ')');
            if (!rp || rp[1] != 0)
                return false;
            *lp++ = 0;
            *rp = 0;
            char *cm = strchr(lp, ',');
            if (cm) {
                *cm++ = 0;
                if (!copy(arg1, lp) || !copy(arg2, cm) || !identifier(arg1) || !identifier(arg2))
                    return false;
                r.aux = 2;
            } else {
                if (!copy(arg1, lp) || !identifier(arg1))
                    return false;
                r.aux = 1;
            }
        } else {
            r.aux = 1;
        }
        if (!copy(r.name, nameTok) || !*s)
            return false;
        char remapped[96];
        if (!remapFnArgs(s, arg1, arg2, remapped))
            return false;
        return normalize(remapped, b.source, r.expr, sizeof r.expr);
    }
    if (!copy(r.name, nameTok))
        return false;
    if (k == Section) {
        uint32_t folded = 0;
        if (!integer(word(s), folded) || folded > 1 || !*s)
            return false;
        r.value = double(folded);
        r.setFolded(folded != 0);
        if (folded)
            b.foldMask[idx / 8] |= uint8_t(1u << (idx % 8));
        return copy(r.expr, s);
    }
    if (k == Matrix) {
        char *dim = word(s);
        char *xp = strchr(dim, 'x');
        if (!xp)
            xp = strchr(dim, 'X');
        if (!xp)
            return false;
        *xp++ = 0;
        uint32_t mr = 0, mc = 0;
        if (!integer(dim, mr) || !integer(xp, mc) || !mr || !mc || mr > MaxMatDim || mc > MaxMatDim)
            return false;
        uint8_t linkSlot = 0;
        char *tok = word(s);
        if (!strcmp(tok, "-")) {
            tok = word(s);
        } else if ((tok[0] == 'M' || tok[0] == 'm') && tok[1] >= '1' && tok[1] <= '9' && !tok[2]) {
            linkSlot = uint8_t(tok[1] - '0');
            tok = word(s);
        }
        int mi = b.allocMatrix(uint8_t(mr), uint8_t(mc), linkSlot);
        if (mi < 0)
            return false;
        r.aux = uint8_t(mi);
        InlineMatrix &m = b.matPool->items[mi];
        char *p = tok;
        for (unsigned i = 0; i < mr * mc; i++) {
            if (!*p)
                return false;
            char *cm = strchr(p, ',');
            // Require precisely rows*cols comma-separated finite values:
            // both surplus entries and an empty final entry are invalid.
            if (!!cm != (i + 1 < mr * mc))
                return false;
            if (cm)
                *cm = 0;
            double v = 0;
            if (!number(p, v) || !isfinite(v))
                return false;
            m.values[i] = v;
            if (!cm) {
                p = p + strlen(p);
                if (i + 1 < mr * mc)
                    return false;
            } else
                p = cm + 1;
        }
        return !*s;
    }
    if (k == Param) {
        if (!numeric(word(s), r.value))
            return false;
        char *stepTok = word(s);
        r.stepMode = StepLinear;
        char *colon = strchr(stepTok, ':');
        if (colon) {
            *colon++ = 0;
            if (!strcmp(colon, "e24") || !strcmp(colon, "E24"))
                r.stepMode = StepE24;
            else if (!strcmp(colon, "e12") || !strcmp(colon, "E12"))
                r.stepMode = StepE12;
            else if (!strcmp(colon, "125") || !strcmp(colon, "1-2-5"))
                r.stepMode = Step125;
            else
                return false;
        }
        if (!number(stepTok, r.step) || !(r.step > 0) || !unit(r.unit, word(s)))
            return false;
        if (*s) {
            char *bnd = word(s);
            char *dots = strstr(bnd, "..");
            if (!dots || *s)
                return false;
            *dots = 0;
            double lo = NAN, hi = NAN;
            if ((*bnd && !number(bnd, lo)) || (dots[2] && !number(dots + 2, hi)))
                return false;
            if (!b.setParamBounds(idx, lo, hi))
                return false;
        }
        return true;
    }
    if ((k == Calc || k == Column) && !unit(r.unit, word(s)))
        return false;
    if ((k == Check || k == Reference) && !numeric(word(s), r.value))
        return false;
    if (!*s)
        return false;
    if (k == Assert) {
        // v4 has unambiguous independent labels; only versions 1..3
        // use the historical suffix convention.
        const char *label=sheetVer<4 ? splitLegacyAssertLabel(s) : nullptr;
        return (!label || b.setAssertLabel(idx,label)) &&
               normalize(s,b.source,r.expr,sizeof r.expr);
    }
    if (k == Check || k == Reference || k == Note || k == Strip)
        return copy(r.expr, s);
    return normalize(s, b.source, r.expr, sizeof r.expr);
}
bool Decoder::finish(Program &p) {
    if ((length && !parse()) || phase != 3 || !book->count || p.compile(*book))
        return false;
    // Legacy/builtin textual snapshots use a zero fingerprint as a template
    // marker. Their parameter names were validated against this exact book.
    if (book->caseTable)
        for (unsigned i = 0; i < book->caseTable->count; ++i)
            if (!book->caseTable->items[i].rules)
                book->caseTable->items[i].rules = book->rules;
    book->origin = hash;
    book->originalRevision = book->revision;
    int i = book->first(Param);
    if (i >= 0)
        book->cursor.focus = uint8_t(i);
    else if (book->width && book->first(Strip) < 0)
        book->cursor.view = Table;
    return true;
}
static const char *tag(const char *s) {
    return *s ? s : "-";
}
static const char *fmt(char (&s)[32], double x) {
    if (!isfinite(x))
        return "?";
    calc_decimal::format(s, x, 17);
    return s;
}
static bool usesV2Features(const Book &b) {
    if (b.domain != DomAll || b.count > 32)
        return true;
    if (b.matPool && b.matPool->usedMask)
        return true;
    if (b.bounds) {
        for (unsigned i = 0; i < b.count; i++)
            if (b.rule[i].flags & FlagHasBounds)
                return true;
    }
    if (b.caseTable && b.caseTable->count > 6)
        return true;
    if (b.caseTable) {
        for (unsigned i = 0; i < b.caseTable->count; i++) {
            const auto &c = b.caseTable->items[i];
            if (c.paramMask != 1 || c.watchCount > 1)
                return true;
        }
    }
    for (unsigned i = 0; i < b.count; i++) {
        Kind k = b.rule[i].kind();
        if (k == Section || k == Matrix || (k == Fn && b.rule[i].aux == 2))
            return true;
    }
    return false;
}
bool encode(const Book &b, Emit put, void *ctx, bool blank) {
    struct EncBuf {
        char line[224], v[32], w[32], bl[32], bh[32];
    };
    auto *eb = static_cast<EncBuf *>(malloc(sizeof(EncBuf)));
    if (!eb)
        return false;
    char (&line)[224] = eb->line;
    char (&v)[32] = eb->v;
    char (&w)[32] = eb->w;
    bool res = false;
    auto send = [&](int n) { return n >= 0 && size_t(n) < sizeof line && put(ctx, line, size_t(n)); };
    bool v2 = usesV2Features(b);
    // R5 must reject new scenario evidence explicitly, rather than treating
    // an unknown @case3 as a harmless extension and losing historical data.
    const bool v3 = !blank && b.caseTable && b.caseTable->count;
    const bool v4 = b.labelBytes()!=0;
    if (!blank && b.prefix && b.extra && !put(ctx, b.extra, b.prefix))
        goto out;
    if (!send(snprintf(line, sizeof line,
                       "\x60\x60\x60"
                       "datum-sheet\n@sheet %d %s %lu %s %s %s\n",
                       v4 ? 4 : v3 ? 3 : v2 ? 2 : 1, b.id, (unsigned long)b.revision, b.angle == Deg ? "deg" : "rad",
                       sources[b.source], b.title)))
        goto out;
    if (v2 && b.domain != DomAll && !send(snprintf(line, sizeof line, "@domain %s\n", domains[b.domain])))
        goto out;
    for (unsigned i = 0; i < b.count; i++) {
        auto &r = b.rule[i];
        Kind k = r.kind();
        auto type = kinds[k];
        int n = 0;
        if (blank && (k == Note || k == Reference))
            continue;
        if (k == Param) {
            const char *modeTag = r.stepMode == StepE24   ? ":e24"
                                  : r.stepMode == StepE12 ? ":e12"
                                  : r.stepMode == Step125 ? ":125"
                                                          : "";
            double lo = NAN, hi = NAN;
            if (b.getParamBounds(i, lo, hi)) {
                n = snprintf(line, sizeof line, "%s %s %s %s%s %s %s..%s\n", type, r.name,
                             blank ? "?" : fmt(v, r.value), fmt(w, r.step), modeTag, tag(r.unit),
                             isfinite(lo) ? fmt(eb->bl, lo) : "", isfinite(hi) ? fmt(eb->bh, hi) : "");
            } else {
                n = snprintf(line, sizeof line, "%s %s %s %s%s %s\n", type, r.name,
                             blank ? "?" : fmt(v, r.value), fmt(w, r.step), modeTag, tag(r.unit));
            }
        } else if (k == Fn) {
            n = snprintf(line, sizeof line, r.aux == 2 ? "%s %s(x,y) %s\n" : "%s %s(x) %s\n", type, r.name,
                         r.expr);
        } else if (k == Section) {
            n = snprintf(line, sizeof line, "%s %s %d %s\n", type, r.name, r.folded() ? 1 : 0, r.expr);
        } else if (k == Matrix) {
            const InlineMatrix *m = b.matrixAt(i);
            if (!m)
                continue;
            char sl[6] = "-";
            if (m->slot >= 1 && m->slot <= 9) {
                sl[0] = 'M';
                sl[1] = char('0' + m->slot);
                sl[2] = 0;
            }
            if (!send(snprintf(line, sizeof line, "%s %s %ux%u %s ", type, r.name, unsigned(m->rows),
                               unsigned(m->cols), sl)))
                goto out;
            for (unsigned e = 0; e < unsigned(m->rows) * m->cols; e++) {
                if (!isfinite(m->values[e]))
                    goto out;
                if (!send(snprintf(line, sizeof line, "%s%s", e ? "," : "", fmt(v, m->values[e]))))
                    goto out;
            }
            if (!put(ctx, "\n", 1))
                goto out;
            continue;
        } else if (k == Check || k == Reference) {
            n = snprintf(line, sizeof line, "%s %s %s %s\n", type, r.name, blank ? "0" : fmt(v, r.value),
                         r.expr);
        } else if (k == Calc || k == Column) {
            n = snprintf(line, sizeof line, "%s %s %s %s\n", type, r.name, tag(r.unit), r.expr);
        } else {
            n = snprintf(line, sizeof line, "%s %s %s\n", type, r.name, r.expr);
        }
        if (!send(n))
            goto out;
        if (const char *label=b.assertLabel(i))
            if (!send(snprintf(line,sizeof line,"@label %s %s\n",r.name,label)))
                goto out;
    }
    if (b.width) {
        if (!put(ctx, "@table", 6))
            goto out;
        for (int i = 0; i < b.width; i++)
            if (!send(snprintf(line, sizeof line, " %s:%s", b.column[i], tag(b.unit[i]))))
                goto out;
        if (!put(ctx, "\n", 1))
            goto out;
    }
    if (!blank) {
        for (unsigned i = 0; i < b.rows; i++) {
            if (!send(snprintf(line, sizeof line, "@row %u %u", unsigned(b.ids[i]), unsigned(b.reason[i]))))
                goto out;
            for (unsigned j = 0; j < b.width; j++)
                if (!send(snprintf(line, sizeof line, " %s", fmt(v, b.cellAt(i, j)))))
                    goto out;
            if (!put(ctx, "\n", 1))
                goto out;
        }
        if (!send(snprintf(line, sizeof line, "@next %u\n", unsigned(b.nextId))))
            goto out;
        if (b.caseTable) {
            for (unsigned i = 0; i < b.caseTable->count; i++) {
                const auto &c = b.caseTable->items[i];
                // The legacy two-number snapshot has no output identity.
                // Preserve its original evidence without inventing a name.
                if (c.paramMask == 1 && c.watchCount == 1 &&
                    b.caseTable->watchSlot[0] == 255 && c.verdict() == CaseUnknown &&
                    identifier(c.name)) {
                    if (!send(snprintf(line, sizeof line, "@case %s %lu %lu %s %s\n", c.name,
                                       (unsigned long)c.rules, (unsigned long)c.revision, fmt(v, c.params[0]),
                                       fmt(w, c.outputs[0]))))
                        goto out;
                } else {
                    static const char hex[] = "0123456789abcdef";
                    char name[2 * sizeof c.name];
                    unsigned pos = 0;
                    for (const unsigned char *p = (const unsigned char *)c.name; *p; p++) {
                        name[pos++] = hex[*p >> 4];
                        name[pos++] = hex[*p & 15];
                    }
                    name[pos] = 0;
                    if (!send(snprintf(line, sizeof line, "@case3 %s %lu %lu %u %u", name,
                                       (unsigned long)c.rules, (unsigned long)c.revision, unsigned(c.verdict()),
                                       unsigned(c.verdictRowId()))))
                        goto out;
                    unsigned ord = 0;
                    bool first = true;
                    for (unsigned r = 0; r < b.count && ord < MaxCaseParams; r++) {
                        if (b.rule[r].kind() != Param)
                            continue;
                        if (c.paramMask & (1u << ord)) {
                            if (!send(snprintf(line, sizeof line, "%s%s=%s", first ? " " : ",", b.rule[r].name,
                                               fmt(v, c.params[ord]))))
                                goto out;
                            first = false;
                        }
                        ord++;
                    }
                    bool anyOut = false;
                    if (c.watchCount == 1 && b.caseTable->watchSlot[0] == 255) {
                        if (!send(snprintf(line, sizeof line, " | -=%s", fmt(v, c.outputs[0]))))
                            goto out;
                        anyOut = true;
                    }
                    for (unsigned wi = 0; wi < c.watchCount && wi < MaxCaseWatch; wi++) {
                        uint8_t ws = b.caseTable->watchSlot[wi];
                        if (ws < b.count) {
                            if (!send(snprintf(line, sizeof line, "%s%s=%s", anyOut ? "," : " | ",
                                               b.rule[ws].name, fmt(v, c.outputs[wi]))))
                                goto out;
                            anyOut = true;
                        }
                    }
                    if (!put(ctx, "\n", 1))
                        goto out;
                }
            }
        }
        if (b.inner > b.prefix && b.extra && !put(ctx, b.extra + b.prefix, b.inner - b.prefix))
            goto out;
    }
    res = put(ctx, "\x60\x60\x60\n", 4) &&
          (blank || b.inner == b.total || !b.extra || put(ctx, b.extra + b.inner, b.total - b.inner));
out:
    free(eb);
    return res;
}
template <size_t N> static bool terminated(const char (&s)[N]) {
    return memchr(s, 0, N) && utf8(s);
}
bool valid(const Book &b) {
    if (b.magic != Magic || b.rows > Rows || b.width > MaxCols || !b.count || b.count > Slots ||
        b.source > History || b.domain > DomPlugin || b.angle < Rad || b.angle > Deg ||
        b.cursor.view > Packs || b.cursor.focus >= b.count || b.cursor.row > b.rows || b.cursor.row >= Rows ||
        b.cursor.col >= (b.width ? b.width : 1) || (!b.width && (b.cursor.view == Table || b.rows)) ||
        b.cursor.pin > b.count || b.prefix > b.inner || b.inner > b.total || b.total > MaxExtraBytes ||
        (b.total && !b.extra) || (b.favorite > 6 && b.favorite != 255) || !terminated(b.favoritePath) || !terminated(b.id) ||
        !terminated(b.title) || b.cursor.style > 2 || b.cursor.form > 1 || b.readonly > 1 || b.edited > 1 ||
        b.fit.fresh > 1 || b.fit.model > 6 ||
        (b.fit.fresh && (!isfinite(b.fit.slope) || !isfinite(b.fit.intercept) || b.fit.count > b.rows)))
        return false;
    for (unsigned i = 0; i < b.count; i++) {
        const auto &r = b.rule[i];
        if (!terminated(r.name) || !terminated(r.expr) || !terminated(r.unit) || r.kindRaw > Matrix ||
            r.stepMode > Step125 || isinf(r.value) || !isfinite(r.step))
            return false;
    }
    if (b.assertLabels) {
        for (unsigned i=0; i<Slots; ++i)
            if (b.assertLabels[i] && (i>=b.count || b.rule[i].kind()!=Assert ||
                                    !validAssertLabel(b.assertLabels[i])))
                return false;
        if (b.labelBytes()>MaxAssertLabelBytes) return false;
    }
    for (unsigned i = 0; i < MaxCols; i++)
        if (!terminated(b.column[i]) || !terminated(b.unit[i]))
            return false;
    if (b.caseTable) {
        if (b.caseTable->count > MaxCases)
            return false;
        for (unsigned i = 0; i < b.caseTable->count; i++) {
            if (!terminated(b.caseTable->items[i].name))
                return false;
            for (unsigned k = 0; k < i; k++)
                if (!strcmp(b.caseTable->items[i].name, b.caseTable->items[k].name))
                    return false;
        }
    }
    if (b.matPool) {
        for (unsigned i = 0; i < MaxMats; i++) {
            if (b.matPool->usedMask & (1u << i)) {
                const auto &m = b.matPool->items[i];
                if (!m.rows || !m.cols || m.rows > MaxMatDim || m.cols > MaxMatDim || m.slot > 9)
                    return false;
                for (unsigned j = 0; j < unsigned(m.rows) * m.cols; ++j)
                    if (!isfinite(m.values[j]))
                        return false;
            }
        }
    }
    // One bit per low byte rejects no valid ID: only a collision
    // needs an exact comparison. Consecutive IDs never collide in 256 rows.
    uint32_t seen[8] = {};
    for (unsigned i = 0; i < b.rows; i++) {
        if (!b.ids[i] || (b.nextId && b.ids[i] >= b.nextId) || bool(b.reason[i]) != b.excludedAt(i))
            return false;
        const unsigned low = uint8_t(b.ids[i]);
        const uint32_t bit = 1U << (low & 31U);
        if (seen[low >> 5] & bit)
            for (unsigned k = 0; k < i; k++)
                if (b.ids[i] == b.ids[k])
                    return false;
        seen[low >> 5] |= bit;
        for (unsigned c = 0; c < MaxCols; c++)
            if (isinf(b.cellAt(i, c)))
                return false;
    }
    return b.rules == fingerprint(b);
}
// Tagged DHS2 binary encoder/decoder (deterministic, zero raw pointers).
static bool binaryFields(const Book &b, Emit put, void *ctx, size_t &size) {
    auto putBytes = [&](const void *p, size_t n) {
        if (!put) { size += n; return true; }
        return !n || put(ctx, (const char *)p, n);
    };
    unsigned labelCount=0;
    b.labelBytes(&labelCount);
    uint32_t hdr[5] = {labelCount?MagicLabels:Magic, b.revision, b.rules, b.origin, b.originalRevision};
    if (!putBytes(hdr, sizeof hdr) || !putBytes(b.id, sizeof b.id) || !putBytes(b.title, sizeof b.title) ||
        !putBytes(b.favoritePath, sizeof b.favoritePath))
        return false;
    uint8_t meta[12] = {b.favorite,
                        uint8_t(b.angle),
                        uint8_t(b.source),
                        uint8_t(b.domain),
                        b.count,
                        b.width,
                        b.readonly,
                        b.edited,
                        uint8_t(b.rows & 0xff),
                        uint8_t(b.rows >> 8),
                        uint8_t(b.nextId & 0xff),
                        uint8_t(b.nextId >> 8)};
    if (!putBytes(meta, sizeof meta) || !putBytes(&b.cursor, sizeof b.cursor) ||
        !putBytes(&b.fit, sizeof b.fit) || !putBytes(b.column, sizeof b.column) ||
        !putBytes(b.unit, sizeof b.unit) || !putBytes(b.foldMask, sizeof b.foldMask))
        return false;
    if (!putBytes(b.rule, b.count * sizeof(Rule)))
        return false;
    uint16_t extHdr[4] = {b.prefix, b.inner, b.total, b.dataRev};
    if (!putBytes(extHdr, sizeof extHdr))
        return false;
    if (b.total && !putBytes(b.extra, b.total))
        return false;
    if (!put) size += b.rows * (3U + sizeof(Record));
    else for (unsigned i = 0; i < b.rows; i++) {
        uint16_t id = b.ids[i];
        uint8_t why = b.reason[i];
        double rowCells[MaxCols];
        for (unsigned c = 0; c < MaxCols; c++)
            rowCells[c] = b.cellAt(i, c);
        if (!putBytes(&id, 2) || !putBytes(&why, 1) || !putBytes(rowCells, sizeof rowCells))
            return false;
    }
    if (b.bounds) {
        uint8_t tag[4] = {0x01, 0, 0, 0};
        if (!putBytes(tag, 4) || !putBytes(b.bounds, MaxCaseParams * sizeof(ParamBounds)))
            return false;
    }
    if (b.caseTable && b.caseTable->count) {
        uint8_t tag[4] = {0x02, b.caseTable->count, 0, 0};
        if (!putBytes(tag, 4) || !putBytes(b.caseTable->watchSlot, MaxCaseWatch) ||
            !putBytes(b.caseTable->items, b.caseTable->count * sizeof(CaseSnapshot)))
            return false;
    }
    if (b.matPool && b.matPool->usedMask) {
        uint8_t tag[4] = {0x03, b.matPool->usedMask, 0, 0};
        if (!putBytes(tag, 4))
            return false;
        for (unsigned i = 0; i < MaxMats; i++) {
            if (b.matPool->usedMask & (1u << i))
                if (!putBytes(&b.matPool->items[i], sizeof(InlineMatrix)))
                    return false;
        }
    }
    if (labelCount) {
        uint8_t tag[4]={4,uint8_t(labelCount),0,0};
        if (!putBytes(tag,4)) return false;
        for (unsigned i=0; i<b.count; ++i)
            if (const char *label=b.assertLabel(i)) {
                const uint8_t item[2]={uint8_t(i),uint8_t(strlen(label))};
                if (!putBytes(item,2) || !putBytes(label,item[1])) return false;
            }
    }
    return true;
}
size_t binarySize(const Book &b) {
    size_t size = 0;
    return valid(b) && binaryFields(b, nullptr, nullptr, size) ? size : 0;
}
bool encodeBinary(const Book &b, Emit put, void *ctx) {
    size_t unused = 0;
    return put && valid(b) && binaryFields(b, put, ctx, unused);
}
// Legacy DHS1 binary layout (exact match to r12-sheet-v2 / d9657d1).
struct LegacyV1Rule {
    double value, step;
    uint8_t kind, stepMode;
    char name[12], unit[10], expr[96];
};
struct LegacyV1Fit {
    double slope, intercept;
    uint16_t count;
    uint8_t fresh;
};
struct LegacyV1Case {
    uint32_t rules, revision;
    double input, result;
    char name[12];
};
struct LegacyV1Book {
    uint32_t magic, revision, rules, origin, originalRevision;
    char id[24], title[60], favoritePath[64];
    uint8_t favorite, angle, source, count, width, cases, readonly, edited;
    uint16_t rows, nextId;
    Cursor cursor;
    LegacyV1Rule rule[32];
    char column[4][12], unit[4][10];
    LegacyV1Fit fit;
    LegacyV1Case saved[6];
    char extra[4096];
    uint16_t prefix, inner, total;
    uint8_t excluded[32], reason[256];
    uint16_t ids[256];
};
static bool decodeLegacyV1(const uint8_t *buf, size_t len, Book &b) {
    constexpr size_t kHdr = sizeof(LegacyV1Book);
    if (len < kHdr)
        return false;
    auto *v1 = static_cast<LegacyV1Book *>(malloc(kHdr));
    if (!v1)
        return false;
    memcpy(v1, buf, kHdr);
    size_t expect = kHdr + size_t(v1->rows) * sizeof(Record);
    if (v1->magic != MagicV1 || v1->rows > Rows || len != expect || v1->count > 32 || !v1->count ||
        v1->width > MaxCols || v1->cases > 6 || v1->total > 4096 || v1->prefix > v1->inner ||
        v1->inner > v1->total) {
        free(v1);
        return false;
    }
    reset(b);
    b.magic = Magic;
    b.revision = v1->revision;
    b.origin = v1->origin;
    b.originalRevision = v1->originalRevision;
    memcpy(b.id, v1->id, sizeof b.id);
    memcpy(b.title, v1->title, sizeof b.title);
    memcpy(b.favoritePath, v1->favoritePath, sizeof b.favoritePath);
    b.favorite = v1->favorite;
    b.angle = Angle(v1->angle);
    b.source = Source(v1->source);
    b.domain = DomAll;
    b.count = v1->count;
    b.width = v1->width;
    b.readonly = v1->readonly;
    b.edited = v1->edited;
    b.rows = v1->rows;
    b.nextId = v1->nextId;
    b.cursor = v1->cursor;
    if (b.cursor.view == 2)
        b.cursor.view = Packs; // old Packs enum value 2 -> v3 Packs=3
    memcpy(b.column, v1->column, sizeof b.column);
    memcpy(b.unit, v1->unit, sizeof b.unit);
    b.fit.slope = v1->fit.slope;
    b.fit.intercept = v1->fit.intercept;
    b.fit.count = v1->fit.count;
    b.fit.fresh = v1->fit.fresh;
    for (unsigned i = 0; i < v1->count; i++) {
        Rule &r = b.rule[i];
        r.value = v1->rule[i].value;
        r.step = v1->rule[i].step;
        r.setKind(Kind(v1->rule[i].kind));
        r.stepMode = v1->rule[i].stepMode;
        r.aux = (r.kind() == Fn) ? 1 : 0;
        memcpy(r.name, v1->rule[i].name, sizeof r.name);
        memcpy(r.unit, v1->rule[i].unit, sizeof r.unit);
        memcpy(r.expr, v1->rule[i].expr, sizeof r.expr);
    }
    // A failed migration must not silently commit a partial workbook.
    if (v1->cases) {
        if (!b.ensureCases()) { free(v1); return false; }
        b.caseTable->count = v1->cases;
        for (unsigned i = 0; i < v1->cases; i++) {
            auto &dst = b.caseTable->items[i];
            dst.rules = v1->saved[i].rules;
            dst.revision = v1->saved[i].revision;
            dst.params[0] = v1->saved[i].input;
            dst.paramMask = 1;
            dst.outputs[0] = v1->saved[i].result;
            dst.watchCount = 1;
            if (!terminated(v1->saved[i].name)) { free(v1); return false; }
            copy(dst.name, v1->saved[i].name);
        }
    }
    if (v1->total) {
        if (!b.setExtraBytes(v1->extra, v1->total)) { free(v1); return false; }
        b.prefix = v1->prefix;
        b.inner = v1->inner;
    }
    memcpy(b.excluded, v1->excluded, sizeof b.excluded);
    memcpy(b.reason, v1->reason, sizeof b.reason);
    memcpy(b.ids, v1->ids, sizeof b.ids);
    const uint8_t *tail = buf + kHdr;
    for (unsigned i = 0; i < v1->rows; i++) {
        Record rec;
        memcpy(&rec, tail + i * sizeof(Record), sizeof(Record));
        for (unsigned c = 0; c < MaxCols; c++)
            if (!b.setCellRaw(i, c, rec[c])) { free(v1); return false; }
    }
    free(v1);
    b.rules = fingerprint(b);
    return valid(b);
}
bool decodeBinary(const uint8_t *buf, size_t len, Book &b) {
    if (!buf || len < 4)
        return false;
    uint32_t mag = 0;
    memcpy(&mag, buf, 4);
    if (mag == MagicV1)
        return decodeLegacyV1(buf, len, b);
    if (mag != Magic && mag != MagicLabels)
        return false;
    reset(b);
    size_t pos = 0;
    auto take = [&](void *dst, size_t n) {
        if (pos + n > len)
            return false;
        if (n)
            memcpy(dst, buf + pos, n);
        pos += n;
        return true;
    };
    uint32_t hdr[5];
    uint8_t meta[12];
    if (!take(hdr, sizeof hdr) || !take(b.id, sizeof b.id) || !take(b.title, sizeof b.title) ||
        !take(b.favoritePath, sizeof b.favoritePath) || !take(meta, sizeof meta) ||
        !take(&b.cursor, sizeof b.cursor) || !take(&b.fit, sizeof b.fit) ||
        !take(b.column, sizeof b.column) || !take(b.unit, sizeof b.unit) ||
        !take(b.foldMask, sizeof b.foldMask))
        return false;
    b.magic = Magic; // wire magic selects layout, in-memory invariant unchanged
    b.revision = hdr[1];
    b.rules = hdr[2];
    b.origin = hdr[3];
    b.originalRevision = hdr[4];
    b.favorite = meta[0];
    b.angle = Angle(meta[1]);
    b.source = Source(meta[2]);
    b.domain = Domain(meta[3]);
    b.count = meta[4];
    b.width = meta[5];
    b.readonly = meta[6];
    b.edited = meta[7];
    b.rows = uint16_t(meta[8] | (uint16_t(meta[9]) << 8));
    b.nextId = uint16_t(meta[10] | (uint16_t(meta[11]) << 8));
    if (!b.count || b.count > Slots || b.rows > Rows || b.width > MaxCols)
        return false;
    if (!take(b.rule, b.count * sizeof(Rule)))
        return false;
    uint16_t extHdr[4];
    if (!take(extHdr, sizeof extHdr))
        return false;
    b.prefix = extHdr[0];
    b.inner = extHdr[1];
    b.total = extHdr[2];
    b.dataRev = extHdr[3];
    if (b.total > MaxExtraBytes || b.prefix > b.inner || b.inner > b.total)
        return false;
    if (b.total) {
        if (pos + b.total > len)
            return false;
        b.extra = static_cast<char *>(malloc(b.total));
        if (!b.extra)
            return false;
        memcpy(b.extra, buf + pos, b.total);
        b.extraCap = b.total;
        pos += b.total;
    }
    for (unsigned i = 0; i < b.rows; i++) {
        uint16_t id = 0;
        uint8_t why = 0;
        double rowCells[MaxCols];
        if (!take(&id, 2) || !take(&why, 1) || !take(rowCells, sizeof rowCells) || !b.ensureBlock(i))
            return false;
        b.ids[i] = id;
        b.reason[i] = why;
        if (why)
            b.excluded[i / 8] |= uint8_t(1u << (i % 8));
        for (unsigned c = 0; c < MaxCols; c++)
            if (!b.setCellRaw(i, c, rowCells[c])) return false;
    }
    unsigned sections = 0;
    while (pos < len) {
        uint8_t tag[4];
        if (!take(tag, 4) || tag[0] < 1 || tag[0] > (mag==MagicLabels?4:3) ||
            (sections & (1U << tag[0])))
            return false;
        sections |= 1U << tag[0];
        if (tag[0] == 0x01) {
            if (!b.ensureBounds() || !take(b.bounds, MaxCaseParams * sizeof(ParamBounds)))
                return false;
        } else if (tag[0] == 0x02) {
            if (tag[1] > MaxCases || !b.ensureCases())
                return false;
            b.caseTable->count = tag[1];
            if (!take(b.caseTable->watchSlot, MaxCaseWatch) ||
                !take(b.caseTable->items, tag[1] * sizeof(CaseSnapshot)))
                return false;
        } else if (tag[0] == 0x03) {
            if (tag[1] >= (1U << MaxMats) || !b.ensureMats())
                return false;
            b.matPool->usedMask = tag[1];
            for (unsigned i = 0; i < MaxMats; i++) {
                if (tag[1] & (1u << i))
                    if (!take(&b.matPool->items[i], sizeof(InlineMatrix)))
                        return false;
            }
        } else if (tag[0]==4) {
            if (!tag[1] || tag[1]>Slots || tag[2] || tag[3]) return false;
            for (unsigned j=0; j<tag[1]; ++j) {
                uint8_t item[2];
                char label[MaxAssertLabel+1];
                if (!take(item,2) || !item[1] || item[1]>MaxAssertLabel ||
                    !take(label,item[1]) || memchr(label,0,item[1])) return false;
                label[item[1]]=0;
                if (!b.setAssertLabel(item[0],label)) return false;
            }
        } else {
            return false;
        }
    }
    return (mag!=MagicLabels || (sections & (1U<<4))) && valid(b);
}
bool conflict(const Book &a, const Book &b) {
    return !strcmp(a.id, b.id) &&
           (a.edited || a.origin != b.origin || a.revision != b.revision || a.rules != b.rules);
}
} // namespace sheet
