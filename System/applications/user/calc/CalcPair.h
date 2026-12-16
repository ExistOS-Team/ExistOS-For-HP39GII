#pragma once
#include "hp_factorial_scope.h"

#if defined(HP39) && defined(__arm__)
// ARM nano's regular nothrow new[] can call throwing new[]. A private
// placement tag routes only this array to our checked scalar allocator.
// The compiler owns the cookie and imvector's ordinary delete[] still
// destroys the four gen elements and releases the same underlying heap.
namespace { struct HP39PairArray {}; }
inline void *operator new[](std::size_t n, HP39PairArray) noexcept {
    return ::operator new(n,std::nothrow);
}
inline void operator delete[](void *p, HP39PairArray) noexcept {
    ::operator delete(p);
}

#endif

// A bounded exact certificate for two ordinary real equations. No expression
// is evaluated until the complete grammar and a finite answer are proven.
namespace CalcPair {
using namespace giac;
using CalcPolynomial::Cut;
using CalcPolynomial::Points;
struct Row {
    int a,b,c,d,e,f; // a*x^2+b*x*y+c*y^2+d*x+e*y+f
    bool linear() const {return !a && !b && !c;}
    bool side(const char *&s,char x,char y,int dir) {
        if (*s=='+') return false;
        do {
            if (ctrl_c || interrupted) return false;
            const int sign=*s=='-' ? -dir : dir;
            if (*s=='+' || *s=='-') ++s;
            int m=1;
            bool var=true;
            if (*s>='0' && *s<='9') {
                if (*s=='0' && s[1]>='0' && s[1]<='9') return false;
                m=0;
                do {
                    m=m*10+*s++-'0';
                    if (m>63) return false;
                } while (*s>='0' && *s<='9');
                if (*s=='*') {if (!m) return false; ++s;}
                else var=false;
            }
            int *v=&f;
            if (var) {
                if (*s!=x && *s!=y) return false;
                const char first=*s++;
                v=first==x ? &d : &e;
                if (*s=='^') {
                    if (*++s!='2') return false;
                    ++s;v=first==x ? &a : &c;
                } else if (*s=='*') {
                    if (*++s!=x && *s!=y) return false;
                    v=*s++==first ? (first==x ? &a : &c) : &b;
                }
            }
            *v+=m*sign;
            if (*v< -63 || *v>63) return false;
        } while (*s=='+' || *s=='-');
        return true;
    }
    bool read(const char *&s,char x,char y) {
        if (!side(s,x,y,1)) return false;
        // An implicit zero RHS is legal. The only caller checks each
        // exact row terminator (comma, then final bracket) before use.
        if (*s!='=') return true;
        ++s;
        return side(s,x,y,-1);
    }
};
struct Answers {
    gen result;
    bool failed;
    bool refuse() {
        failed=true;
        HpFactorialScope::noteMemory();
        return false;
    }
    bool make(int p,int d,gen &out) {
        if (ctrl_c || interrupted || d<=0) return false;
        const int g=Cut::gcd(p,d);
        if (g>1) {p/=g;d/=g;}
        if (d==1) {out=p;return true;}
        // A fresh scalar has no prior owner. The usual Giac ref_fraction
        // deleter matches this ordinary nonthrowing allocation.
        auto *box=new (std::nothrow) ref_fraction(fraction(gen(p),gen(d)));
        if (!box) return refuse();
        out=0;out.__FRACptr=box;out.type=_FRAC;out.subtype=0;
        return true;
    }
    bool prepareFour() {
        return result._VECTptr->hpTryReserveFour([](std::size_t n) {
#if defined(HP39) && defined(__arm__)
            return new (HP39PairArray{}) gen[n];
#else
            // Native arrays must be released by their own allocator family.
            return new (std::nothrow) gen[n];
#endif
        }) || refuse();
    }
    bool pair(const gen &x,const gen &y) {
        if (ctrl_c || interrupted) return false;
        result._VECTptr->push_back(gen(makevecteur(x,y),0));return true;
    }
    bool direct(int p,int q,int d) {
        if (!d) return false;
        if (d<0) {d=-d;p=-p;q=-q;}
        gen x,y;
        return make(p,d,x) && make(q,d,y) && pair(x,y);
    }
    struct Both {
        gen r[2];
        int n;
    };
    bool roots(int p,int d,Both &z) {
        if (p<0 || !d) return false;
        if (!p) {z.n=1;z.r[0]=0;return true;}
        const int g=Cut::gcd(p,d);
        p/=g;d/=g;
        if (p>8191 || d>8191) return false;
        z.n=2;
        const int a=p*d,s=Points::square(a);
        if (s>=0) return make(s,d,z.r[0]) && make(-s,d,z.r[1]);
        int k,f;
        if (!Cut::reduce(a,k,f)) return false;
        const gen root=Cut::radical(f,1);
        for (int i=0;i<2;++i) {
            if (k==d) z.r[i]=i?gen(symbolic(at_neg,root)):root;
            else {
                gen factor;
                if (!make(i?-k:k,d,factor)) return false;
                z.r[i]=symbolic(at_prod,makesequence(factor,root));
            }
        }
        return true;
    }
    bool squares(const Row &s,const Row &t) {
        int d=s.a*t.c-s.c*t.a;
        if (!d) return false;
        int x=t.f*s.c-s.f*t.c,y=t.a*s.f-s.a*t.f;
        if (d<0){x=-x;y=-y;d=-d;}
        if (x<0 || y<0) return true;
        // If the source stage factors a zero-level row, Giac visits the
        // two rational lines first, not the four independent signs. Use
        // that order only when the other conic is not itself triangular.
        // x,y,d are <= 2*63^2; testing x*d for a square is safe in int.
        const Row &z=s.f ? t : s,&q=s.f ? s : t;
        const bool split=x && y && !z.f && z.a*z.c<0 &&
                         Points::square(-z.a*z.c)>=0;
        const bool tri=!s.a || !s.c || !t.a || !t.c;
        if (split && tri) return false;
        if ((split ? (q.a<0 || q.c<0) :
             tri && (s.a<0 || s.c<0 || t.a<0 || t.c<0)) &&
            (Points::square(x*d)<0 || Points::square(y*d)<0)) return false;
        Both X,Y;
        if (!roots(x,d,X) || !roots(y,d,Y)) return false;
        if (split) {
            // x=k*y then x=-k*y; the smaller absolute coefficient
            // (first on a tie) is eliminated. No axes coincide here.
            int i=x>=y;
            return prepareFour() && pair(X.r[0],Y.r[0]) && pair(X.r[1],Y.r[1]) &&
                   pair(X.r[i],Y.r[i^1]) && pair(X.r[i^1],Y.r[i]);
        }
        // A negative coefficient in either source of a mixed
        // resultant may reverse the final irrational root order.
        if ((s.a<0 || t.a<0) && X.r[0].type==_SYMB) return false;
        if (X.n==2 && Y.n==2 && !prepareFour()) return false;
        const bool xFirst=!s.c || (s.a && !t.c);
        for (int i=0;i<(xFirst?X.n:Y.n);++i)
            for (int j=0;j<(xFirst?Y.n:X.n);++j)
                if (!pair(X.r[xFirst?i:j],Y.r[xFirst?j:i])) return false;
        return true;
    }
    bool line(const Row &l,const Row &s) {
        if (!l.d && !l.e) return false;
        if (s.linear()) return direct(l.e*s.f-s.e*l.f,s.d*l.f-l.d*s.f,l.d*s.e-l.e*s.d);
        // gsolve tests the first variable first. A unit coefficient
        // always wins; else the second wins on lower absolute value or
        // opposite equal coefficients with the second one positive.
        const bool rev=!l.d || (l.e && (l.d>1 || l.d< -1) &&
            (l.e*l.e<l.d*l.d || (l.e==-l.d && l.e>0)));
        const int a=rev?l.e:l.d,b=rev?l.d:l.e,c=l.f;
        const int A=rev?s.c:s.a,C=rev?s.a:s.c,D=rev?s.e:s.d,E=rev?s.d:s.e;
        // Substitute x=(-b*y-c)/a; every term is a product of three
        // integers of magnitude <=63, and a nonzero a preserves domain.
        int u=A*b*b-s.b*a*b+C*a*a;
        int v=2*A*b*c-s.b*a*c-D*a*b+E*a*a;
        int w=A*c*c-D*a*c+s.f*a*a;
        if (!u && !v) return false;
        const int g=Cut::gcd(Cut::gcd(u,v<0?-v:v),w<0?-w:w);
        u/=g;v/=g;w/=g;
        if (!CalcPolynomial::Poly::small(u) || !CalcPolynomial::Poly::small(v) ||
            !CalcPolynomial::Poly::small(w)) return false;
        const int delta=v*v-4*u*w;
        if (delta<0) return true;
        const int r=Points::square(delta);
        if (r<0) {
            if (b || v || u<=0) return false;
            Both Y;
            gen x;
            if (!roots(-w,u,Y) || !make(a<0?c:-c,a<0?-a:a,x)) return false;
            for (int i=0;i<Y.n;++i)
                if (!(rev ? pair(Y.r[i],x) : pair(x,Y.r[i]))) return false;
            return true;
        }
        const int den=u?2*u:v;
        // A zero root is split off before primitive factors. Otherwise
        // sort by reduced denominator then by decreasing remaining root.
        int n=u ? -v+(u<0 ? -r : r) : -w;
        if (u && r) {
            const int m=-2*v-n,ab=den<0 ? -den : den;
            if (!m || (n && Cut::gcd(n,ab)<Cut::gcd(m,ab))) n=m;
        }
        for (int i=0;i<(u && r?2:1);++i) {
            const int m=i ? -2*v-n : n;
            const int x=-c*den-b*m,y=a*m;
            if (!direct(rev?y:x,rev?x:y,a*den)) return false;
        }
        return true;
    }
    bool symmetric(const Row &s,const Row &t) {
        // Remove x*y first, then split the unordered pair {x^2,y^2}.
        int d=s.a*t.b-s.b*t.a;
        if (!d) return false;
        int v=s.b*t.f-t.b*s.f,p=t.a*s.f-s.a*t.f;
        if (d<0){v=-v;p=-p;d=-d;}
        if (v<0 || v<2*(p<0?-p:p))return true;
        const bool r=s.b*s.b==4*s.a*s.a,h=t.b*t.b==4*t.a*t.a;
        if (!p) {
            // xy=0 splits into disjoint axes only off the origin. If
            // another row factors first, its traversal order may differ.
            const Row &z=s.f ? t : s,&q=s.f ? s : t;
            if (!v || z.a || z.f || r || h || (q.a<0 && Points::square(v*d)<0))
                return false;
            Both X;
            return roots(v,d,X) && prepareFour() &&
                   pair(X.r[0],0) && pair(X.r[1],0) && pair(0,X.r[0]) && pair(0,X.r[1]);
        }
        if (!s.f || !t.f) return false;
        if (r || h) {
            // An integral (x +/- y)^2 = n^2 is factored before
            // elimination. Visit +n, then -n; reuse the same linear
            // pivot, denominator and zero-root order on both branches.
            const Row &a=r ? s : t,&other=r ? t : s;
            const int m=v+(a.b==2*a.a ? 2*p : -2*p);
            if (!m || m%d) return false;
            const int n=Points::square(m/d);
            if (n<=0 || n>63) return false;
            Row l={0,0,0,1,a.b==2*a.a ? 1 : -1,-n};
            if (!prepareFour() || !line(l,other)) return false;
            l.f=n;return line(l,other);
        }
        const int b=Points::square(v*v-4*p*p);
        if (b<0) return false;
        Both X,Y;
        if (!roots(v-b,2*d,X)||!roots(v+b,2*d,Y))return false;
        if (X.r[0].type!=_INT_ || Y.r[0].type!=_INT_)return false;
        if (b && !prepareFour()) return false;
        const int i=p<0 ? 1 : 0;
        return pair(X.r[i],Y.r[0]) && (!b||pair(Y.r[i],X.r[0])) &&
               (!b||pair(Y.r[i^1],X.r[1])) && pair(X.r[i^1],Y.r[1]);
    }
    bool solve(const Row &s,const Row &t) {
        if (s.linear()) return line(s,t);
        if (t.linear()) {
            if (!s.b && ((!s.a && s.d)||(!s.c && s.e))) return false;
            return line(t,s);
        }
        if (s.d||s.e||t.d||t.e) return false;
        if (!s.b && !t.b) return squares(s,t);
        if (s.a==s.c && t.a==t.c) return symmetric(s,t);
        return false;
    }
};
static __attribute__((noinline)) bool literal(const char *s,gen &out,context *ctx) {
    if (strncmp(s,"solve([",7)) return false;
    // A space after a comma or beside an operator may be dropped.
    // Never coalesce separate numeric tokens or split the command name.
    char text[CALC_EXPR_MAX];
    if (strchr(s,' ')) {
        unsigned k=0;
        for (;*s;++s) {
            if (*s==' ') continue;
            if (k && s[-1]==' ' && text[k-1]>='0' && text[k-1]<='9' &&
                *s>='0' && *s<='9') return false;
            if (k+1>=sizeof(text)) return false;
            text[k++]=*s;
        }
        text[k]=0;s=text;
    }
    const unsigned n=strlen(s);
    if (n<18) return false;
    const char *z=s+n-8;
    if (z[0]!=']' || z[1]!=',' || z[2]!='[' || z[4]!=',' || z[6]!=']' || z[7]!=')') return false;
    char x=z[3],y=z[5];
    // The scanner reserves e and i; all remaining one-letter lower
    // case names must be distinct, with no value or assumption bound.
    const auto letter=[](char c){return c>='a' && c<='z' && c!='e' && c!='i';};
    if (x==y || !letter(x) || !letter(y)) return false;
    s+=7;
    Row a={},b={};
    if (!a.read(s,x,y) || *s++!=',' || !b.read(s,x,y) || s!=z) return false;
    const char xname[]={x,0},yname[]={y,0};
    if (!CalcArithmetic::ordinary(ctx) || approx_mode(ctx) || keep_algext(ctx) ||
        !convert_rootof(ctx) || ctx->tabptr->find(xname)!=ctx->tabptr->end() ||
        ctx->tabptr->find(yname)!=ctx->tabptr->end()) return false;
    // The HP39 slabs have 256/512/384 cells of 16/24/32 bytes.
    // Fewer than 240 occupied cells overall guarantees >=16 spare in
    // each size, enough for all pairs, display roots and their leaves.
    if (!tab16 || !tab24 || !tab32 || freeslotmem()<28u*1024u-240u*16u)
        return false;
    Answers ans={gen(vecteur(),_LIST__VECT),false};
    if (!ans.solve(a,b) || ctrl_c || interrupted)
        return ans.failed || ctrl_c || interrupted;
    if (ans.result._VECTptr->empty()) ans.result.subtype=0;
    out=ans.result;
    parsed_gen(gen(at_regrouper),ctx);
    return true;
}
} // namespace CalcPair
