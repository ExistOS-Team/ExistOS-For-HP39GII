#include "SheetExtract.h"
namespace sheet {
// Combine leading unary '-' with a numeric literal when in operand position,
// unless immediately followed by '^' (so -2^2 stays -(2^2) while 2*(-3) matches 2*3).
static Token scanExprToken(const char *s, bool operand) {
    Token t;
    t.scan(s, true);
    if (operand && t.type == Token::Operator && *t.start == '-') {
        Token next;
        next.scan(t.end, true);
        if (next.type == Token::Literal) {
            Token after;
            after.scan(next.end, true);
            if (!(after.type == Token::Operator && *after.start == '^')) {
                next.start = t.start;
                next.value = -next.value;
                return next;
            }
        }
    }
    return t;
}
static bool isOperandAfter(const Token &t) {
    if (t.type == Token::Operator)
        return *t.start != ')';
    return false;
}
const char *Selection::inspect(const Capture &h) {
    memset(this, 0, sizeof(*this));
    const char *s = h.latest.expression, *p = h.pair ? h.previous.expression : s;
    if (!s || !p || !h.latest.exact || (h.pair && !h.previous.exact))
        return "REF: precision";
    bool opA = true, opB = true;
    while (true) {
        Token a = scanExprToken(s, opA);
        Token b = scanExprToken(p, opB);
        if (a.type == Token::Bad || a.type != b.type)
            return "REF: syntax";
        if (a.type == Token::End)
            break;
        if (a.type == Token::Literal) {
            if (count == 32)
                return "REF: length";
            if (a.value != b.value)
                diff[changed++] = count;
            count++;
        } else {
            if (a.type == Token::Name) {
                // No free variables, random generators, assignments or engine state.
                const char *n = a.name;
                if (!strcmp(n, "sin") || !strcmp(n, "cos") || !strcmp(n, "tan"))
                    trig = true;
                else if (strcmp(n, "pi") && strcmp(n, "sqrt") && strcmp(n, "abs") && strcmp(n, "ln") &&
                         strcmp(n, "log10") && strcmp(n, "exp") && strcmp(n, "round") && strcmp(n, "floor"))
                    return "REF: context";
            }
            if (*a.start == '=' || a.end - a.start != b.end - b.start ||
                memcmp(a.start, b.start, a.end - a.start))
                return "REF: structure";
        }
        opA = isOperandAfter(a);
        opB = isOperandAfter(b);
        s = a.end;
        p = b.end;
    }
    if (!count || (h.pair && !changed))
        return "REF: no change";
    selected = changed ? diff[0] : 0;
    mode = !changed ? One : Together;
    return nullptr;
}
static bool render(const Selection &sel, Book &b, const char *s, unsigned row, char *expr) {
    unsigned num = 0, j = 0, n = 0;
    bool operand = true;
    while (*s) {
        Token t = scanExprToken(s, operand);
        if (t.type == Token::End)
            break;
        if (t.type == Token::Bad)
            return false;
        const char *p = t.start;
        size_t len = t.end - p;
        if (t.type == Token::Literal) {
            bool diff = j < sel.changed && sel.diff[j] == num;
            if (sel.mode == One ? sel.selected == num : diff) {
                unsigned col = sel.mode == Separate ? j : 0;
                if (col >= 4)
                    return false;
                if (!sel.changed && sel.mode != One)
                    return false;
                double prev = b.cellAt(row, col);
                if (isfinite(prev) && prev != t.value)
                    return false;
                if (!b.setCellRaw(row, col, t.value))
                    return false;
                static const char *const var[] = {"(A)", "(B)", "(C)", "(D)"};
                p = var[col];
                len = 3;
            }
            if (diff)
                j++;
            num++;
        }
        if (n + len >= 96)
            return false;
        memcpy(expr + n, p, len);
        n += len;
        operand = isOperandAfter(t);
        s = t.end;
    }
    expr[n] = 0;
    return true;
}
const char *Selection::build(const Capture &h, Book &b, Program &p, Angle angle) const {
    if (trig && angle == Unknown)
        return "DEG / RAD ?";
    reset(b);
    b.angle = angle == Unknown ? Rad : angle;
    b.source = History;
    copy(b.id, "repeat");
    copy(b.title, "Repeat");
    b.width = mode == Separate ? changed : 1;
    if (!b.width || b.width > 4)
        return "ERR: 4 inputs";
    for (int c = 0; c < b.width; c++)
        b.column[c][0] = 'A' + c;
    Rule &r = b.rule[b.count++];
    r.setKind(Column);
    copy(r.name, "out");
    bool both = h.pair && (mode != One || changed == 1);
    if (both)
        b.insert(0);
    b.insert(b.rows);
    if (!render(*this, b, h.latest.expression, b.rows - 1, r.expr))
        return "ERR: split inputs";
    if (both) {
        char old[96];
        if (!render(*this, b, h.previous.expression, 0, old))
            return "ERR: split inputs";
    }
    if (auto e = p.compile(b))
        return e;
    for (int i = 0; i < b.rows; i++) {
        p.update(b, i);
        Value v = p.values[0];
        double expected = i == b.rows - 1 ? h.latest.answer : h.previous.answer;
        if (!v.usable() || !isfinite(expected) || fabs(v.n - expected) > 1e-9 * (1.0 + fabs(expected)))
            return "REF: replay";
    }
    b.cursor.view = Table;
    b.cursor.row = b.rows;
    return nullptr;
}
static void makeUniqueRuleName(const Book &b, const char *base, char (&out)[12]) {
    const char *src = (base && identifier(base)) ? base : "pin";
    if (b.find(src) < 0) {
        copy(out, src);
        return;
    }
    for (unsigned k = 2; k <= 99; k++) {
        char cand[12];
        size_t bl = strlen(src);
        unsigned digits = k >= 10 ? 2 : 1;
        if (bl + digits >= sizeof cand)
            bl = sizeof cand - 1 - digits;
        memcpy(cand, src, bl);
        cand[bl] = digits == 2 ? char('0' + k / 10) : char('0' + k);
        if (digits == 2)
            cand[bl + 1] = char('0' + k % 10);
        cand[bl + digits] = 0;
        if (b.find(cand) < 0) {
            copy(out, cand);
            return;
        }
    }
    copy(out, "pin99");
}
bool appendSnippet(Book &b, Program &p, const Snippet &snip) {
    if (b.count >= Slots)
        return false;
    Rule r{};
    r.setKind(snip.kind);
    r.value = snip.value;
    r.step = 1.0;
    r.aux = snip.kind == Fn ? 1 : 0;
    makeUniqueRuleName(b, snip.name, r.name);
    if (snip.unit[0])
        copy(r.unit, snip.unit);
    if (snip.expr[0])
        copy(r.expr, snip.expr);
    if (snip.kind == Param && !isfinite(r.value))
        r.value = 0;
    if (snip.hasTable && snip.width > 0 && snip.width <= MaxCols && snip.rows <= Rows && snip.data) {
        if (!b.width) {
            b.width = snip.width;
            for (unsigned c = 0; c < snip.width; c++) {
                if (snip.cols && snip.cols[c][0] && identifier(snip.cols[c]))
                    copy(b.column[c], snip.cols[c]);
                else {
                    b.column[c][0] = char('A' + c);
                    b.column[c][1] = 0;
                }
            }
            b.clearRows();
            for (unsigned i = 0; i < snip.rows; i++) {
                if (!b.insert(i))
                    break;
                for (unsigned c = 0; c < snip.width; c++)
                    b.setCellRaw(i, c, snip.data[i][c]);
                if (snip.excluded && ((snip.excluded[i >> 3] >> (i & 7)) & 1))
                    b.exclude(i, 1);
            }
        }
    }
    unsigned at = b.count;
    if (!b.addRule(at, r))
        return false;
    if (p.compile(b)) {
        b.deleteRule(at);
        p.compile(b);
        return false;
    }
    p.update(b, b.cursor.row);
    return true;
}
bool newFromSnippet(Book &b, Program &p, const Snippet &snip) {
    initBlank(b, "pin", snip.name[0] ? snip.name : "Pinned");
    b.count = 0;
    memset(b.rule, 0, sizeof(b.rule));
    return appendSnippet(b, p, snip);
}
} // namespace sheet
