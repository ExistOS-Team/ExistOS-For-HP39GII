#pragma once
#include <limits.h>

// A deliberately small proof about a whole Calc input, not a Giac lexer.
// No whitespace, prefixes, identifiers, implied multiplication, decimals,
// chained powers, commands or bindings. Fail without producing a partial value.
// beginEval already owns a NUL-terminated buffer shorter than CALC_EXPR_MAX.
namespace CalcArithmetic {
static_assert(INT_MAX==2147483647, "32-bit signed coefficient domain");
struct Ratio { int n,d; };
struct Parser {
    static constexpr unsigned depth=16;
    Ratio values[depth+1];
    char ops[depth];
    unsigned size=0,top=0;
    static unsigned priority(char c) {
        if (c=='*' || c=='/') return 2;
        return c=='+' || c=='-' ? 1 : 0;
    }
    static bool digit(char c) { return c>='0' && c<='9'; }

    static bool integer(const char *&s,int &n) {
        if (!digit(*s) || (*s=='0' && digit(s[1]))) return false;
        n=0;
        do {
            const int d=*s-'0';
            if (n>INT_MAX/10 || (n==INT_MAX/10 && d>INT_MAX%10)) return false;
            n=10*n+d;
        } while (digit(*++s));
        return true;
    }
    // A single unsigned exponent binds to the most recent atom. Preserve
    // unary sign precedence (-2^2 vs (-2)^2). Decline chains, 0^0, fractions
    // and overflows before the ordinary parser or any context is touched.
    static bool raiseInteger(Ratio &v,const char *&s) {
        int exponent;
        if (v.d!=1 || !integer(++s,exponent) || *s=='^' || exponent>31 ||
            (!exponent && !v.n)) return false;
        int base=v.n, result=1;
        while (exponent) {
            if ((exponent&1) && (__builtin_mul_overflow(result,base,&result) ||
                                 result==INT_MIN)) return false;
            exponent>>=1;
            if (exponent && __builtin_mul_overflow(base,base,&base)) return false;
        }
        v.n=result;
        return true;
    }
    bool reduce() {
        if (size<2 || !top) return false;
        const Ratio b=values[--size];
        Ratio &a=values[size-1];
        const char op=ops[--top];
        // |n| and d never exceed INT_MAX. On ARM926 even the sum of
        // the two cross products is strictly less than 2^63 in magnitude.
        // Decline negative divisors: Giac can preserve a signed denominator,
        // observable both in the result and in numer(ans) / denom(ans).
        long long n=a.n,d=a.d;
        bool alreadyReduced=false;
        if (op=='+' || op=='-') {
            // Both inputs are canonical, so adding or subtracting an
            // integer changes a fraction's numerator by a multiple of its
            // denominator. gcd(n + k*d, d) == gcd(n,d) == 1.
            alreadyReduced=(a.d==1 || b.d==1);
            n=n*b.d+d*(op=='+' ? b.n : -b.n);
            d*=b.d;
        } else if (op=='*') {
            n*=b.n;
            d*=b.d;
        } else if (op=='/' && b.n>0) {
            n*=b.d;
            d*=b.n;
        } else return false;
        if (d>INT_MAX || n>INT_MAX || n<-INT_MAX) return false;
        a={int(n),int(d)};
        if (!a.n) { a.d=1; return true; }
        if (!alreadyReduced && a.d!=1 && a.n!=1 && a.n!=-1) {
            int x=a.n<0 ? -a.n : a.n;
            int y=a.d;
            while (y) { const int r=x%y; x=y; y=r; }
            if (x!=1) { a.n/=x; a.d/=x; }
        }
        return true;
    }
    bool exact(const char *s,Ratio &out) {
        bool need=true;
        const char *begin=s;
        for (;;) {
            const char c=*s;
            if (need) {
                if (c=='(') {
                    if (top==depth) return false;
                    ops[top++]='(';
                } else if (c=='-' && (s==begin || s[-1]=='(')) {
                    if (top==depth || size==depth+1) return false;
                    values[size++]={0,1};
                    ops[top++]='-';
                } else {
                    int n;
                    if (size==depth+1 || !integer(s,n)) return false;
                    values[size++]={n,1};
                    need=false;
                    continue;
                }
            } else {
                if (c=='^') {
                    if (!size || !raiseInteger(values[size-1],s)) return false;
                    continue;
                }
                const unsigned p=priority(c);
                if (!p && c && c!=')') return false;
                while (top && ops[top-1]!='(' && priority(ops[top-1])>=p)
                    if (!reduce()) return false;
                if (!c) {
                    if (top || size!=1) return false;
                    out=values[0];
                    return true;
                }
                if (c==')') {
                    if (!top) return false;
                    --top;
                } else {
                    if (top==depth) return false;
                    ops[top++]=c;
                    need=true;
                }
            }
            ++s;
        }
    }
};
static_assert(sizeof(Parser)<=164,"bounded expression proof frame");
// A 191-byte request can hold at most 95 one-digit entries in brackets.
// Validate an entire fresh literal before allocating anything. Do not
// consume empty, ragged, typed or expression-bearing lists as data.
struct IntegerArray {
    int cell[95];
    unsigned count=0,cols=0;
    bool matrix=false;
    bool read(const char *s) {
        if (*s!='[') return false;
        matrix=s[1]=='[';
        if (matrix) ++s;
        for (;;) {
            if (*s!='[') return false;
            ++s;
            const unsigned begin=count;
            for (;;) {
                const bool negative=*s=='-';
                if (negative) ++s;
                int n;
                if (count==95 || !Parser::integer(s,n)) return false;
                cell[count++]=negative ? -n : n;
                if (*s!=',') break;
                ++s;
            }
            if (*s!=']') return false;
            ++s;
            if (cols && cols!=count-begin) return false;
            cols=count-begin;
            if (!matrix) return !*s;
            if (*s==']') return !s[1];
            if (*s!=',') return false;
            ++s;
        }
    }
};
static_assert(sizeof(IntegerArray)<=392,"bounded integer array frame");
#ifndef CALC_ARITHMETIC_PURE_TEST
static bool ordinary(giac::context *ctx) {
    using namespace giac;
    if (!ctx || ctx->previous || ctx->globalcontextptr!=ctx || !ctx->tabptr ||
        (ctx->quoted_global_vars && !ctx->quoted_global_vars->empty()) ||
        complex_mode(ctx) || complex_variables(ctx) || auto_assume(ctx) ||
        python_compat(ctx) || calc_mode(ctx) || xcas_mode(ctx) || rpn_mode(ctx) ||
        step_infolevel(ctx) || debug_infolevel ||
        (integer_format(ctx) && integer_format(ctx)!=10) ||
        autosimplify(ctx)!="regroup" || !hpDefaultEpsilon(ctx)) return false;
    return true;
}
static __attribute__((noinline)) bool arrayLiteral(const char *s,giac::gen &out,giac::context *ctx) {
    using namespace giac;
    IntegerArray a;
    if (!a.read(s) || !ordinary(ctx)) return false;
    vecteur rows;
    if (a.matrix) rows.reserve(a.count/a.cols);
    for (unsigned start=0;start<a.count;start+=a.cols) {
        vecteur row(a.cols);
        for (unsigned j=0;j<a.cols;++j) row[j]=a.cell[start+j];
        if (a.matrix) rows.push_back(gen(row,0));
        else out=gen(row,0);
    }
    if (a.matrix) out=gen(rows,0);
    parsed_gen(gen(at_regrouper),ctx);
    return true;
}
static __attribute__((noinline)) bool literal(const char *s,giac::gen &out,giac::context *ctx) {
    using namespace giac;
    Ratio q;
    Parser parser;
    if (!parser.exact(s,q)) return false;
    if (!ordinary(ctx)) return false;
    if (q.d==1) out=q.n;
    else out=fraction(gen(q.n),gen(q.d));
    // Preserve the last scratch token of default regroup(g) and release
    // any retained tree. No result is committed here.
    parsed_gen(gen(at_regrouper),ctx);
    return true;
}
#endif
} // namespace CalcArithmetic
