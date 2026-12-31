#include "SheetExpr.h"
#include <stdlib.h>
namespace sheet {
static bool digit(char c) {
    return c >= '0' && c <= '9';
}
static bool letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static bool isIdBody(char c) {
    return letter(c) || digit(c) || c == '_';
}
bool identifier(const char *s) {
    if (!s || !letter(*s) || strlen(s) > 11)
        return false;
    while (*++s)
        if (!isIdBody(*s))
            return false;
    return true;
}
void Token::scan(const char *s, bool allowSi) {
    while (*s == ' ' || *s == '\t')
        s++;
    start = end = s;
    type = Bad;
    name[0] = 0;
    if (!*s) {
        type = End;
        return;
    }
    if (digit(*s) || *s == '.') {
        bool nonzero = false, any = false;
        for (int k = 0; k < 2; k++) {
            if (k) {
                if (*s != '.')
                    break;
                ++s;
            }
            while (digit(*s)) {
                any = true;
                nonzero |= *s++ != '0';
            }
        }
        if (!any)
            return;
        if (*s == 'e' || *s == 'E') {
            s++;
            if (*s == '+' || *s == '-')
                s++;
            if (!digit(*s))
                return;
            while (digit(*s))
                s++;
        }
        if (s - start > 32)
            return;
        char *p;
        value = strtod(start, &p);
        if (p != s)
            return;
        if (allowSi && *s && !isIdBody(s[1])) {
            static const char *const si = "fpnumkMGT";
            const char *u = strchr(si, *s);
            static constexpr double scale[] = {1e-15, 1e-12, 1e-9, 1e-6, .001, 1e3, 1e6, 1e9, 1e12};
            if (u) {
                value *= scale[u - si];
                s++;
            }
        }
        if (!isfinite(value) || (nonzero && value == 0))
            return;
        end = s;
        type = Literal;
        return;
    }
    if (letter(*s)) {
        while (isIdBody(*s))
            ++s;
        if (s - start >= int(sizeof name))
            return;
        memcpy(name, start, s - start);
        name[s - start] = 0;
        end = s;
        type = Name;
        return;
    }
    if (!strchr("+-*/^()<>=,&|!", *s))
        return;
    type = Operator;
    end = s + 1;
    if ((*s == '<' || *s == '>' || *s == '=' || *s == '!') && *end == '=')
        end++;
    else if ((*s == '&' && *end == '&') || (*s == '|' && *end == '|'))
        end++;
    else if (*s == '&' || *s == '|')
        type = Bad;
}
static bool applySiSuffix(char ch, double &val) {
    static const char *const si = "fpnumkMGT";
    const char *u = strchr(si, ch);
    if (!u)
        return false;
    static constexpr double scale[] = {1e-15, 1e-12, 1e-9, 1e-6, .001, 1e3, 1e6, 1e9, 1e12};
    val *= scale[u - si];
    return true;
}
bool number(const char *s, double &x) {
    bool neg = *s == '-';
    if (neg || *s == '+')
        s++;
    Token t;
    t.scan(s, true);
    if (t.type != Token::Literal || *t.end)
        return false;
    x = neg ? -t.value : t.value;
    return true;
}
bool normalize(const char *s, Source source, char *out, size_t cap) {
    if (!cap)
        return false;
    while (*s) {
        const char *p = s;
        size_t n = 1;
        if (letter(*s)) {
            do {
                s++;
            } while (isIdBody(*s));
            n = s - p;
            if (n == 3 && !memcmp(p, "log", 3)) {
                if (source != Graph && source != Data)
                    return false;
                p = source == Graph ? "ln" : "log10";
                n = strlen(p);
            }
        } else
            s++;
        if (n >= cap)
            return false;
        memcpy(out, p, n);
        cap -= n;
        out += n;
    }
    *out = 0;
    return true;
}
enum Code : uint8_t {
    Open,
    Or,
    And,
    LT,
    LE,
    GT,
    GE,
    EQ,
    NE,
    Add,
    Sub,
    Mul,
    Div,
    Neg,
    Not,
    Pow,
    Abs,
    Sqrt,
    Ln,
    Log10,
    Exp,
    Sin,
    Cos,
    Tan,
    Asin,
    Acos,
    Atan,
    Sinh,
    Cosh,
    Tanh,
    Cbrt,
    Floor,
    Ceil,
    Round,
    Sign,
    Min2,
    Max2,
    Mod2,
    Atan2,
    Clamp3,
    Call1,
    Call2,
    Jz,
    Jmp,
    SkipSub,
    DerivFn,
    IntegFn,
    DerivSub,
    IntegSub,
    SumSub,
    AggCol,
    AggPair,
    Constant,
    Load,
    Cell,
    Arg,
    Arg2,
    Slope,
    Intercept,
    Pi
};
static int prec(int c) {
    if (c == Open)
        return 0;
    if (c == Or)
        return 1;
    if (c == And)
        return 2;
    if (c <= NE)
        return 3;
    if (c <= Sub)
        return 4;
    if (c <= Div)
        return 5;
    if (c <= Not)
        return 6;
    if (c == Pow)
        return 7;
    return 8;
}
static int builtin1(const char *s) {
    static const char *const names[] = {"abs",  "sqrt", "ln",    "log10", "exp",  "sin",  "cos",
                                        "tan",  "asin", "acos",  "atan",  "sinh", "cosh", "tanh",
                                        "cbrt", "floor","ceil",  "round", "sign"};
    for (int i = Abs; i <= Sign; i++)
        if (!strcmp(s, names[i - Abs]))
            return i;
    return 0;
}
static int builtin2(const char *s) {
    static const char *const names[] = {"min", "max", "mod", "atan2"};
    for (int i = Min2; i <= Atan2; i++)
        if (!strcmp(s, names[i - Min2]))
            return i;
    return 0;
}
static int aggColOp(const char *s) {
    static const char *const names[] = {"count", "sum", "mean", "stdev", "minc", "maxc", "med", "ua"};
    for (int i = 0; i < 8; i++)
        if (!strcmp(s, names[i]))
            return i;
    return -1;
}
static int aggPairOp(const char *s) {
    static const char *const names[] = {"slope", "intercept", "r2", "rmse", "corr"};
    for (int i = 0; i < 5; i++)
        if (!strcmp(s, names[i]))
            return i;
    return -1;
}
static int field(const Book &b, const char *s) {
    for (int i = 0; i < b.width; i++)
        if (!strcmp(s, b.column[i]))
            return i;
    return -1;
}
static int resolveColRef(const Book &b, const char *id, uint64_t &deps) {
    int c = field(b, id);
    if (c >= 0)
        return c;
    int j = b.find(id);
    if (j >= 0 && b.rule[j].kind() == Column) {
        deps |= uint64_t(1) << j;
        return 0x80 | j;
    }
    return -1;
}
static bool reserved(const char *s) {
    return builtin1(s) || builtin2(s) || aggColOp(s) >= 0 || aggPairOp(s) >= 0 || !strcmp(s, "log") ||
           !strcmp(s, "pi") || !strcmp(s, "if") || !strcmp(s, "clamp") || !strcmp(s, "deriv") ||
           !strcmp(s, "integ") || !strcmp(s, "sumk");
}
static bool isDeclaredVar(const Book &b, const Rule &r, const char *localArg, const char *localArg2,
                          const char *id) {
    if ((localArg && !strcmp(id, localArg)) || (localArg2 && !strcmp(id, localArg2)))
        return true;
    if (r.kind() == Fn && (!strcmp(id, "x") || (r.aux == 2 && !strcmp(id, "y"))))
        return true;
    return b.find(id) >= 0 || field(b, id) >= 0;
}
static void patchTarget(Program::Op &op, uint16_t target) {
    op.code = uint8_t(target & 0xffu);
    op.arg = uint8_t(target >> 8);
}
static uint16_t readTarget(Program::Op op) {
    return uint16_t(op.code) | (uint16_t(op.arg) << 8);
}
static const char *parseSpan(Program &p, Book &b, int index, const char *&s, char stopChar,
                             const char *localArg, const char *localArg2, uint8_t depth) {
    if (depth > 4)
        return "ERR:space";
    auto &r = b.rule[index];
    Program::Op pending[24];
    int n = 0, pdepth = 0;
    uint16_t cmpMask = 0;
    bool operand = true;
    while (true) {
        Token t;
        t.scan(s, false);
        if (t.type == Token::Bad)
            return "ERR:token";
        if (p.size + n + 4 >= 768 || n >= 22)
            return "ERR:space";
        if (t.type == Token::End) {
            if (stopChar)
                return "ERR:syntax";
            break;
        }
        if (stopChar && pdepth == 0 && t.type == Token::Operator && *t.start == stopChar) {
            s = t.end;
            break;
        }
        if (t.type == Token::Operator && *t.start == ',')
            return "ERR:syntax";
        bool implicit = !operand && (t.type == Token::Name || *t.start == '(');
        if (!implicit)
            s = t.end;
        if (implicit || (t.type == Token::Operator && *t.start != '(' && *t.start != ')')) {
            char ch = implicit ? '*' : *t.start;
            size_t len = implicit ? 1 : size_t(t.end - t.start);
            if (operand && ch == '+' && len == 1)
                continue;
            if (operand && ch == '-' && len == 1) {
                pending[n++] = {Neg, 0};
                continue;
            }
            if (operand && ch == '!' && len == 1) {
                pending[n++] = {Not, 0};
                continue;
            }
            if (operand || (ch == '=' && len != 2) || (ch == '!' && len != 2))
                return "ERR:syntax";
            bool eq = len == 2;
            uint8_t op = ch == '|'   ? Or
                         : ch == '&' ? And
                         : ch == '+' ? Add
                         : ch == '-' ? Sub
                         : ch == '*' ? Mul
                         : ch == '/' ? Div
                         : ch == '^' ? Pow
                         : ch == '<' ? (eq ? LE : LT)
                         : ch == '>' ? (eq ? GE : GT)
                         : ch == '!' ? NE
                                     : EQ;
            if (op >= LT && op <= NE) {
                uint16_t bit = uint16_t(1u << (pdepth < 16 ? pdepth : 15));
                if (cmpMask & bit)
                    return "ERR:cmp";
                cmpMask |= bit;
            } else if (op == And || op == Or) {
                // A logical operator separates comparisons at this depth.
                // Keep rejecting a<b<c, but accept a<b && c<d without
                // unnecessary parentheses (same precedence as Studio).
                cmpMask &= uint16_t(~(1u << pdepth));
            }
            while (n && prec(pending[n - 1].code) >= prec(op) + (op == Pow))
                p.ops[p.size++] = pending[--n];
            pending[n++] = {op, 0};
            operand = true;
        } else if (*t.start == '(') {
            if (pdepth >= 15)
                return "ERR:space";
            pdepth++;
            cmpMask &= uint16_t(~(1u << pdepth));
            pending[n++] = {Open, 0};
        } else if (*t.start == ')') {
            if (operand)
                return "ERR:syntax";
            while (n && pending[n - 1].code != Open)
                p.ops[p.size++] = pending[--n];
            if (!n)
                return "ERR:paren";
            --n;
            cmpMask &= uint16_t(~(1u << pdepth));
            if (pdepth > 0)
                pdepth--;
            if (n && pending[n - 1].code >= Abs)
                p.ops[p.size++] = pending[--n];
        } else if (t.type == Token::Literal) {
            if (!operand || p.used >= 192)
                return "ERR:number";
            double val = t.value;
            if (*s && !isIdBody(s[1])) {
                char sym[2] = {*s, 0};
                if (!isDeclaredVar(b, r, localArg, localArg2, sym) && applySiSuffix(*s, val)) {
                    if ((val == 0 && t.value != 0) || !isfinite(val))
                        return "ERR:number";
                    s++;
                }
            }
            p.constants[p.used] = val;
            p.ops[p.size++] = {Constant, uint8_t(p.used++)};
            operand = false;
        } else {
            const char *id = t.name;
            if (!strcmp(id, "if")) {
                if (!operand)
                    return "ERR:syntax";
                while (*s == ' ')
                    s++;
                if (*s++ != '(')
                    return "ERR:call";
                if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                    return e;
                if (p.size + 4 >= 768)
                    return "ERR:space";
                uint16_t jzPos = p.size;
                p.ops[p.size++] = {Jz, 0};
                p.ops[p.size++] = {0, 0};
                if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                    return e;
                if (p.size + 4 >= 768)
                    return "ERR:space";
                uint16_t jmpPos = p.size;
                p.ops[p.size++] = {Jmp, 0};
                p.ops[p.size++] = {0, 0};
                patchTarget(p.ops[jzPos + 1], p.size);
                if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                    return e;
                patchTarget(p.ops[jmpPos + 1], p.size);
                operand = false;
                continue;
            }
            if (!strcmp(id, "clamp")) {
                if (!operand)
                    return "ERR:syntax";
                while (*s == ' ')
                    s++;
                if (*s++ != '(')
                    return "ERR:call";
                if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                    return e;
                if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                    return e;
                if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                    return e;
                p.ops[p.size++] = {Clamp3, 0};
                operand = false;
                continue;
            }
            if (int b2 = builtin2(id)) {
                if (!operand)
                    return "ERR:syntax";
                while (*s == ' ')
                    s++;
                if (*s++ != '(')
                    return "ERR:call";
                if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                    return e;
                if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                    return e;
                p.ops[p.size++] = {uint8_t(b2), 0};
                operand = false;
                continue;
            }
            int ac = aggColOp(id);
            if (ac >= 0) {
                if (!operand)
                    return "ERR:syntax";
                while (*s == ' ')
                    s++;
                if (*s++ != '(')
                    return "ERR:call";
                Token ct;
                ct.scan(s, false);
                if (ct.type != Token::Name)
                    return "ERR:col";
                int cr = resolveColRef(b, ct.name, p.deps[index]);
                if (cr < 0 || p.aggCount >= 16)
                    return "ERR:col";
                s = ct.end;
                while (*s == ' ')
                    s++;
                if (*s++ != ')')
                    return "ERR:call";
                uint8_t ai = p.aggCount++;
                p.aggs[ai] = {uint8_t(ac), uint8_t(cr), 0, 0};
                p.ops[p.size++] = {AggCol, ai};
                operand = false;
                continue;
            }
            int ap = aggPairOp(id);
            if (ap >= 0) {
                if (!operand)
                    return "ERR:syntax";
                const char *peek = s;
                while (*peek == ' ')
                    peek++;
                if (*peek == '(') {
                    s = peek + 1;
                    Token c1t, c2t;
                    c1t.scan(s, false);
                    if (c1t.type != Token::Name)
                        return "ERR:col";
                    int cr1 = resolveColRef(b, c1t.name, p.deps[index]);
                    s = c1t.end;
                    while (*s == ' ')
                        s++;
                    if (*s++ != ',')
                        return "ERR:call";
                    c2t.scan(s, false);
                    if (c2t.type != Token::Name)
                        return "ERR:col";
                    int cr2 = resolveColRef(b, c2t.name, p.deps[index]);
                    s = c2t.end;
                    while (*s == ' ')
                        s++;
                    if (*s++ != ')' || cr1 < 0 || cr2 < 0 || p.aggCount >= 16)
                        return "ERR:col";
                    uint8_t ai = p.aggCount++;
                    p.aggs[ai] = {uint8_t(ap), uint8_t(cr1), uint8_t(cr2), 1};
                    p.ops[p.size++] = {AggPair, ai};
                    operand = false;
                    continue;
                }
                if (ap == AggSlope || ap == AggIntercept) {
                    p.ops[p.size++] = {uint8_t(ap == AggSlope ? Slope : Intercept), 0};
                    operand = false;
                    continue;
                }
                return "ERR:call";
            }
            if (!strcmp(id, "deriv") || !strcmp(id, "integ") || !strcmp(id, "sumk")) {
                if (!operand)
                    return "ERR:syntax";
                bool isInteg = id[0] == 'i';
                bool isSum = id[0] == 's';
                while (*s == ' ')
                    s++;
                if (*s++ != '(')
                    return "ERR:call";
                if (!isSum) {
                    Token first;
                    first.scan(s, false);
                    const char *afterFirst = first.end;
                    while (*afterFirst == ' ')
                        afterFirst++;
                    int fnSlot = (first.type == Token::Name && *afterFirst == ',') ? b.find(first.name) : -1;
                    if (fnSlot >= 0 && b.rule[fnSlot].kind() == Fn && b.rule[fnSlot].aux != 2 &&
                        *afterFirst == ',') {
                        p.deps[index] |= uint64_t(1) << fnSlot;
                        s = afterFirst + 1;
                        if (auto e = parseSpan(p, b, index, s, isInteg ? ',' : ')', localArg, localArg2,
                                               depth + 1))
                            return e;
                        if (isInteg) {
                            if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                                return e;
                        }
                        p.ops[p.size++] = {uint8_t(isInteg ? IntegFn : DerivFn), uint8_t(fnSlot)};
                        operand = false;
                        continue;
                    }
                }
                if (p.subCount >= 8)
                    return "ERR:space";
                const char *q = s;
                int pd = 0;
                while (*q && !(pd == 0 && *q == ',')) {
                    if (*q == '(')
                        pd++;
                    else if (*q == ')' && pd > 0)
                        pd--;
                    q++;
                }
                if (*q != ',')
                    return "ERR:syntax";
                Token vt;
                vt.scan(q + 1, false);
                if (vt.type != Token::Name || !identifier(vt.name))
                    return "ERR:name";
                const char *afterVar = vt.end;
                while (*afterVar == ' ')
                    afterVar++;
                if (*afterVar != ',')
                    return "ERR:syntax";
                uint8_t si = p.subCount++;
                p.ops[p.size++] = {SkipSub, si};
                p.subs[si].begin = p.size;
                const char *subPtr = s;
                if (auto e = parseSpan(p, b, index, subPtr, ',', vt.name, nullptr, depth + 1))
                    return e;
                p.subs[si].end = p.size;
                s = afterVar + 1;
                if (auto e = parseSpan(p, b, index, s, (isInteg || isSum) ? ',' : ')', localArg, localArg2,
                                       depth + 1))
                    return e;
                if (isInteg || isSum) {
                    if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                        return e;
                }
                p.ops[p.size++] = {uint8_t(isSum ? SumSub : isInteg ? IntegSub : DerivSub), si};
                operand = false;
                continue;
            }
            int fn = builtin1(id), j = b.find(id), c = field(b, id);
            if (localArg && !strcmp(id, localArg))
                p.ops[p.size++] = {Arg, 0};
            else if (localArg2 && !strcmp(id, localArg2))
                p.ops[p.size++] = {Arg2, 0};
            else if (!localArg && r.kind() == Fn && !strcmp(id, "x"))
                p.ops[p.size++] = {Arg, 0};
            else if (!localArg && r.kind() == Fn && r.aux == 2 && !strcmp(id, "y"))
                p.ops[p.size++] = {Arg2, 0};
            else if (!strcmp(id, "pi"))
                p.ops[p.size++] = {Pi, 0};
            else if (c >= 0) {
                p.rowDependent[index] = true;
                p.ops[p.size++] = {Cell, uint8_t(c)};
            }
            else {
                if (j >= 0)
                    p.deps[index] |= uint64_t(1) << j;
                if (fn || (j >= 0 && b.rule[j].kind() == Fn)) {
                    while (*s == ' ')
                        s++;
                    if (*s++ != '(')
                        return "ERR:call";
                    if (!fn && b.rule[j].aux == 2) {
                        if (auto e = parseSpan(p, b, index, s, ',', localArg, localArg2, depth + 1))
                            return e;
                        if (auto e = parseSpan(p, b, index, s, ')', localArg, localArg2, depth + 1))
                            return e;
                        p.ops[p.size++] = {Call2, uint8_t(j)};
                        operand = false;
                        continue;
                    }
                    pending[n++] = {uint8_t(fn ? fn : int(Call1)), uint8_t(j < 0 ? 0 : j)};
                    if (pdepth >= 15)
                        return "ERR:space";
                    pdepth++;
                    cmpMask &= uint16_t(~(1u << pdepth));
                    pending[n++] = {Open, 0};
                    continue;
                }
                if (j < 0 || b.rule[j].kind() == Reference || b.rule[j].kind() == Note ||
                    b.rule[j].kind() == Section || b.rule[j].kind() == Matrix || b.rule[j].kind() == Check)
                    return "ERR:name";
                p.ops[p.size++] = {Load, uint8_t(j)};
            }
            operand = false;
        }
    }
    if (operand)
        return "ERR:syntax";
    while (n) {
        if (pending[n - 1].code == Open)
            return "ERR:paren";
        p.ops[p.size++] = pending[--n];
    }
    return nullptr;
}
static const char *parse(Program &p, Book &b, int index) {
    auto &r = b.rule[index];
    Kind k = r.kind();
    if (k != Calc && k != Fn && k != Assert && k != Column)
        return nullptr;
    const char *s = r.expr;
    return parseSpan(p, b, index, s, 0, nullptr, nullptr, 0);
}
const char *Program::compile(Book &b) {
    size = used = bad = subCount = aggCount = 0;
    agg.invalidate();
    aggReady = aggGood = aggPrefetched = 0;
    rangeDepth = 0;
    updating = false;
    if (b.count > Slots || b.width > MaxCols || b.angle == Unknown || b.angle > Deg)
        return "ERR:header";
    for (int i = 0; i < b.width; i++)
        if (!identifier(b.column[i]) || reserved(b.column[i]) || field(b, b.column[i]) != i)
            return "ERR:col";
    for (int i = 0; i < b.count; i++) {
        bad = i;
        auto &r = b.rule[i];
        begin[i] = size;
        deps[i] = 0;
        rowDependent[i] = false;
        if ((r.kind() == Fn && (!strcmp(r.name, "x") || (r.aux == 2 && !strcmp(r.name, "y")))) ||
            !identifier(r.name) || reserved(r.name) || field(b, r.name) >= 0 || b.find(r.name) != i)
            return "ERR:name";
        if (auto e = parse(*this, b, i))
            return e;
    }
    begin[b.count] = size;
    uint64_t done = 0;
    for (int k = 0; k < b.count; k++) {
        int i = 0;
        for (; i < b.count; i++)
            if (!(done & (uint64_t(1) << i)) && !(deps[i] & ~done))
                break;
        if (i == b.count)
            return "ERR:cyc";
        external[i] = b.rule[i].kind() == Strip;
        for (uint64_t refs = deps[i]; refs; refs &= refs - 1) {
            const int dep = __builtin_ctzll(refs);
            external[i] |= external[dep];
            rowDependent[i] |= rowDependent[dep];
        }
        order[k] = uint8_t(i);
        done |= uint64_t(1) << i;
    }
    b.rules = fingerprint(b);
    return nullptr;
}
static bool applyOp(uint8_t code, Angle angle, double a, double y, double &z) {
    static constexpr double kDeg2Rad = 0.017453292519943295;
    static constexpr double kRad2Deg = 57.295779513082320877;
    if (code >= Sin && code <= Tan && angle == Deg)
        a *= kDeg2Rad;
    switch (code) {
    case Or:
        z = (a != 0.0) || (y != 0.0);
        break;
    case And:
        z = (a != 0.0) && (y != 0.0);
        break;
    case LT:
        z = a < y;
        break;
    case LE:
        z = a <= y;
        break;
    case GT:
        z = a > y;
        break;
    case GE:
        z = a >= y;
        break;
    case EQ:
        z = a == y;
        break;
    case NE:
        z = a != y;
        break;
    case Add:
        z = a + y;
        break;
    case Sub:
        z = a - y;
        break;
    case Mul:
        z = a * y;
        break;
    case Div:
        if (!y)
            return false;
        z = a / y;
        break;
    case Neg:
        z = -a;
        break;
    case Not:
        z = (a == 0.0) ? 1.0 : 0.0;
        break;
    case Pow:
        z = y == 2 ? a * a : y == 3 ? a * a * a : pow(a, y);
        break;
    case Abs:
        z = fabs(a);
        break;
    case Sqrt:
        z = sqrt(a);
        break;
    case Ln:
        z = log(a);
        break;
    case Log10:
        z = log10(a);
        break;
    case Exp:
        z = exp(a);
        break;
    case Sin:
        z = sin(a);
        break;
    case Cos:
        z = cos(a);
        break;
    case Tan:
        if (fabs(cos(a)) < 1e-14)
            return false;
        z = tan(a);
        break;
    case Asin:
        if (a < -1.0 || a > 1.0)
            return false;
        z = angle == Deg ? asin(a) * kRad2Deg : asin(a);
        break;
    case Acos:
        if (a < -1.0 || a > 1.0)
            return false;
        z = angle == Deg ? acos(a) * kRad2Deg : acos(a);
        break;
    case Atan:
        z = angle == Deg ? atan(a) * kRad2Deg : atan(a);
        break;
    case Sinh:
        z = sinh(a);
        break;
    case Cosh:
        z = cosh(a);
        break;
    case Tanh:
        z = tanh(a);
        break;
    case Cbrt:
        z = cbrt(a);
        break;
    case Floor:
        z = floor(a);
        break;
    case Ceil:
        z = ceil(a);
        break;
    case Round:
        z = round(a);
        break;
    case Sign:
        z = a > 0.0 ? 1.0 : a < 0.0 ? -1.0 : 0.0;
        break;
    case Min2:
        z = fmin(a, y);
        break;
    case Max2:
        z = fmax(a, y);
        break;
    case Mod2:
        if (y == 0.0)
            return false;
        z = fmod(a, y);
        break;
    case Atan2:
        z = angle == Deg ? atan2(a, y) * kRad2Deg : atan2(a, y);
        break;
    default:
        return false;
    }
    return isfinite(z) && !(z == 0 && ((code == Mul && a && y) || (code == Div && a) || (code == Pow && a) ||
                                       code == Exp));
}
static bool isBinaryOp(uint8_t code) {
    return (code >= Or && code <= Div) || code == Pow || (code >= Min2 && code <= Atan2);
}
bool Program::aggregate(const Book &b, unsigned spec, bool pair, unsigned row, double &out) {
    if (spec >= aggCount)
        return false;
    const uint16_t bit = uint16_t(1u << spec);
    if (aggReady & bit) {
        out = aggValue[spec];
        return (aggGood & bit) != 0;
    }
    if ((aggPrefetched & bit) && !rangeDepth) {
        aggPrefetched &= ~bit;
        aggReady |= bit;
        out = aggValue[spec];
        return (aggGood & bit) != 0;
    }
    const auto &as = aggs[spec];
    bool ok = pair ? evalAggPair(*this, b, as.op, as.c1, as.c2, row, out)
                   : evalAggCol(*this, b, as.op, as.c1, row, out);
    ok = ok && isfinite(out);
    // Dependent computed aggregates may invoke evalRange recursively. Only
    // memoize after completion; compile() rejects rule dependency cycles.
    aggValue[spec] = out;
    aggPrefetched &= ~bit;
    aggReady |= bit;
    if (ok)
        aggGood |= bit;
    else
        aggGood &= ~bit;
    return ok;
}
Value Program::evalRange(const Book &b, uint16_t pcStart, uint16_t pcEnd, unsigned row, double x, double y) {
    const Value error = {NAN, Error};
    if (pcStart >= pcEnd || pcEnd > size || rangeDepth >= 4)
        return error;
    struct Depth {
        uint8_t &n;
        explicit Depth(uint8_t &n_) : n(n_) { ++n; }
        ~Depth() { --n; }
    } depth(rangeDepth);
    // Independent arenas: aggregate evaluation can nest through a computed
    // column. Never overwrite the calling row's VM stack or return addresses.
    double subStack[20], subArg[8], subArg2[8];
    uint16_t subRet[8], subEnd[8];
    int pc = pcStart, d = 0, sp = 0;
    subArg[0] = x;
    subArg2[0] = y;
    subEnd[0] = pcEnd;
    unsigned budget = 2048;
    while (budget--) {
        if (pc == subEnd[d]) {
            if (!d)
                break;
            pc = subRet[d--];
            continue;
        }
        Op o = ops[pc++];
        if (o.code == Jz) {
            uint16_t target = readTarget(ops[pc++]);
            if (!sp)
                return error;
            if (subStack[--sp] == 0.0)
                pc = target;
            continue;
        }
        if (o.code == Jmp) {
            pc = readTarget(ops[pc++]);
            continue;
        }
        if (o.code == SkipSub) {
            pc = subs[o.arg].end;
            continue;
        }
        if (o.code == AggCol || o.code == AggPair) {
            if (o.arg >= aggCount || sp >= 20)
                return error;
            double av = NAN;
            if (!aggregate(b, o.arg, o.code == AggPair, row, av))
                return {NAN, Stale};
            subStack[sp++] = av;
            continue;
        }
        if (o.code >= Constant) {
            if (sp == 20)
                return error;
            double a = 0;
            switch (o.code) {
            case Constant:
                a = constants[o.arg];
                break;
            case Load:
                // Cached values are for the selected observation, not the
                // observation currently being sampled by a table aggregate.
                if (rowDependent[o.arg]) {
                    if (d == 7 || begin[o.arg] == begin[o.arg + 1])
                        return error;
                    subArg[++d] = 0;
                    subArg2[d] = 0;
                    subRet[d] = pc;
                    subEnd[d] = begin[o.arg + 1];
                    pc = begin[o.arg];
                    continue;
                }
                if (!values[o.arg].usable())
                    return values[o.arg];
                a = values[o.arg].n;
                break;
            case Arg:
                a = subArg[d];
                break;
            case Arg2:
                a = subArg2[d];
                break;
            case Pi:
                a = 3.141592653589793;
                break;
            case Cell:
                if (row >= b.rows || !isfinite(a = b.cellAt(row, o.arg)))
                    return {NAN, Missing};
                break;
            default:
                if (!b.fit.fresh)
                    return {NAN, Stale};
                a = o.code == Slope ? b.fit.slope : b.fit.intercept;
            }
            subStack[sp++] = a;
            continue;
        }
        if (!sp || o.code >= DerivFn)
            return error;
        if (o.code == Clamp3) {
            if (sp < 3)
                return error;
            double hi = subStack[--sp], lo = subStack[--sp], xv = subStack[--sp];
            if (lo > hi || !isfinite(xv) || !isfinite(lo) || !isfinite(hi))
                return error;
            subStack[sp++] = fmin(fmax(xv, lo), hi);
            continue;
        }
        double ry = subStack[--sp];
        if (o.code == Call1 || o.code == Call2) {
            if (d == 7)
                return error;
            double rx = ry;
            if (o.code == Call2) {
                if (!sp)
                    return error;
                rx = subStack[--sp];
            }
            subArg[++d] = rx;
            subArg2[d] = o.code == Call2 ? ry : 0.0;
            subRet[d] = pc;
            subEnd[d] = begin[o.arg + 1];
            pc = begin[o.arg];
            continue;
        }
        bool binary = isBinaryOp(o.code);
        if (binary && !sp)
            return error;
        double a = binary ? subStack[--sp] : ry, z = 0;
        if (!applyOp(o.code, b.angle, a, ry, z))
            return error;
        subStack[sp++] = z;
    }
    if (sp != 1 || pc != subEnd[0] || d)
        return error;
    return {subStack[0], OK};
}
Value Program::evaluate(const Book &b, int slot, unsigned row, double x, double y) {
    const Value error = {NAN, Error};
    if (!updating)
        aggReady = aggGood = aggPrefetched = 0;
    if (slot < 0 || slot >= b.count)
        return error;
    auto &r = b.rule[slot];
    // A row-dependent assertion cannot certify an absent or excluded
    // observation. Scalar/aggregate checks still evaluate independently.
    if (r.kind() == Assert && rowDependent[slot]) {
        if (row >= b.rows) return {NAN, Missing};
        if (b.excludedAt(row)) return {NAN, Excluded};
    }
    if (begin[slot] == begin[slot + 1])
        return {r.value, isfinite(r.value) ? OK : r.kind() == Strip ? Stale : Missing};
    int pc = begin[slot], d = 0, sp = 0;
    arg[0] = x;
    arg2[0] = y;
    end[0] = begin[slot + 1];
    unsigned budget = 4096;
    while (budget--) {
        if (pc == end[d]) {
            if (!d)
                break;
            pc = ret[d--];
            continue;
        }
        Op o = ops[pc++];
        if (o.code == Jz) {
            uint16_t target = readTarget(ops[pc++]);
            if (!sp)
                return error;
            if (stack[--sp] == 0.0)
                pc = target;
            continue;
        }
        if (o.code == Jmp) {
            pc = readTarget(ops[pc++]);
            continue;
        }
        if (o.code == SkipSub) {
            pc = subs[o.arg].end;
            continue;
        }
        if (o.code == AggCol || o.code == AggPair) {
            if (o.arg >= aggCount || sp >= 64)
                return error;
            double av = NAN;
            if (!aggregate(b, o.arg, o.code == AggPair, row, av))
                return {NAN, Stale};
            stack[sp++] = av;
            continue;
        }
        if (o.code >= Constant) {
            if (sp == 64)
                return error;
            double a = 0;
            switch (o.code) {
            case Constant:
                a = constants[o.arg];
                break;
            case Load:
                if (!values[o.arg].usable())
                    return values[o.arg];
                a = values[o.arg].n;
                break;
            case Arg:
                a = arg[d];
                break;
            case Arg2:
                a = arg2[d];
                break;
            case Pi:
                a = 3.141592653589793;
                break;
            case Cell:
                if (row >= b.rows || !isfinite(a = b.cellAt(row, o.arg)))
                    return {NAN, Missing};
                break;
            default:
                if (!b.fit.fresh)
                    return {NAN, Stale};
                a = o.code == Slope ? b.fit.slope : b.fit.intercept;
            }
            stack[sp++] = a;
            continue;
        }
        if (o.code >= DerivFn && o.code <= SumSub) {
            bool isInteg = o.code == IntegFn || o.code == IntegSub;
            bool isSum = o.code == SumSub;
            bool isSub = o.code == DerivSub || o.code == IntegSub || o.code == SumSub;
            if (sp < ((isInteg || isSum) ? 2 : 1))
                return error;
            uint16_t s0 = isSub ? subs[o.arg].begin : begin[o.arg];
            uint16_t s1 = isSub ? subs[o.arg].end : begin[o.arg + 1];
            double z = 0;
            if (isSum) {
                double hi = stack[--sp], lo = stack[--sp];
                if (!isfinite(lo) || !isfinite(hi) || lo != floor(lo) || hi != floor(hi) ||
                    fabs(lo) > 9007199254740991.0 || fabs(hi) > 9007199254740991.0)
                    return error;
                if (hi < lo)
                    z = 0;
                else {
                    if (hi - lo > 512.0)
                        return error;
                    for (unsigned k = 0, count = unsigned(hi - lo) + 1; k < count; ++k) {
                        Value fv = evalRange(b, s0, s1, row, lo + k, arg2[d]);
                        if (!fv.usable())
                            return error;
                        z += fv.n;
                    }
                }
            } else if (!isInteg) {
                double x0 = stack[--sp];
                double h = 1e-4 * (1.0 + fabs(x0));
                Value fm2 = evalRange(b, s0, s1, row, x0 - 2 * h, arg2[d]);
                Value fm1 = evalRange(b, s0, s1, row, x0 - h, arg2[d]);
                Value fp1 = evalRange(b, s0, s1, row, x0 + h, arg2[d]);
                Value fp2 = evalRange(b, s0, s1, row, x0 + 2 * h, arg2[d]);
                if (!fm2.usable() || !fm1.usable() || !fp1.usable() || !fp2.usable())
                    return error;
                z = (-fp2.n + 8 * fp1.n - 8 * fm1.n + fm2.n) / (12 * h);
            } else {
                double hi = stack[--sp], lo = stack[--sp];
                if (!isfinite(lo) || !isfinite(hi))
                    return error;
                if (lo == hi)
                    z = 0;
                else {
                    double sign = hi < lo ? -1.0 : 1.0;
                    if (hi < lo) {
                        double t = lo;
                        lo = hi;
                        hi = t;
                    }
                    auto simpson = [&](int panels, double &out) {
                        double h = (hi - lo) / panels, acc = 0;
                        for (int k = 0; k <= panels; k++) {
                            Value fv = evalRange(b, s0, s1, row, lo + k * h, arg2[d]);
                            if (!fv.usable())
                                return false;
                            double w = (k == 0 || k == panels) ? 1.0 : (k & 1) ? 4.0 : 2.0;
                            acc += w * fv.n;
                        }
                        out = acc * h / 3.0;
                        return isfinite(out);
                    };
                    double s16 = 0, s32 = 0;
                    if (!simpson(16, s16))
                        return error;
                    z = s16;
                    if (simpson(32, s32) && fabs(s32 - s16) > 1e-8 * (1.0 + fabs(s32)))
                        z = s32;
                    z *= sign;
                }
            }
            if (!isfinite(z))
                return error;
            stack[sp++] = z;
            continue;
        }
        if (o.code == Clamp3) {
            if (sp < 3)
                return error;
            double hi = stack[--sp], lo = stack[--sp], xv = stack[--sp];
            if (lo > hi || !isfinite(xv) || !isfinite(lo) || !isfinite(hi))
                return error;
            stack[sp++] = fmin(fmax(xv, lo), hi);
            continue;
        }
        if (!sp)
            return error;
        double ry = stack[--sp];
        if (o.code == Call1 || o.code == Call2) {
            if (d == Slots)
                return error;
            double rx = ry;
            if (o.code == Call2) {
                if (!sp)
                    return error;
                rx = stack[--sp];
            }
            arg[++d] = rx;
            arg2[d] = o.code == Call2 ? ry : 0.0;
            ret[d] = pc;
            end[d] = begin[o.arg + 1];
            pc = begin[o.arg];
            continue;
        }
        bool binary = isBinaryOp(o.code);
        if (binary && !sp)
            return error;
        double a = binary ? stack[--sp] : ry, z = 0;
        if (!applyOp(o.code, b.angle, a, ry, z))
            return error;
        stack[sp++] = z;
    }
    if (sp != 1 || pc != end[0] || d)
        return error;
    return {stack[0], r.kind() == Assert && !stack[0] ? Limit : OK};
}
void Program::update(const Book &b, unsigned row) {
    aggReady = aggGood = aggPrefetched = 0;
    updating = true;
    for (int k = 0; k < b.count; k++) {
        int i = order[k];
        Kind kd = b.rule[i].kind();
        if (kd == Fn || kd == Section || kd == Matrix || kd == Note || kd == Reference || kd == Check)
            values[i] = {NAN, Missing};
        else
            values[i] = evaluate(b, i, row);
    }
    updating = false;
}
void Program::moveRow(const Book &b, unsigned row) {
    // The compiler propagates row dependence transitively, including through
    // functions. Aggregate bytecodes sample their own rows and can reuse the
    // current immutable batch's cached result. No cache survives mutation.
    updating = true;
    for (unsigned k = 0; k < b.count; ++k) {
        const unsigned i = order[k];
        if (rowDependent[i] && b.rule[i].kind() != Fn)
            values[i] = evaluate(b, i, row);
    }
    updating = false;
}
void Program::trialScalar(const Book &b, unsigned row, int slot, double value, uint64_t affected) {
    aggReady = aggGood = aggPrefetched = 0;
    updating = true;
    values[slot] = {value, isfinite(value) ? OK : Error};
    for (int k = 0; k < b.count; ++k) {
        int i = order[k];
        if (i == slot || !(affected & (uint64_t(1) << i))) continue;
        Kind kd = b.rule[i].kind();
        if (kd == Calc || kd == Column || kd == Assert)
            values[i] = evaluate(b, i, row);
    }
    updating = false;
}
} // namespace sheet
