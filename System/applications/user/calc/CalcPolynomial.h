#pragma once
#include "CalcDefaultEpsilon.h"

// Pure top-level Calc solve only. This header is local to CalcEngine.cpp:
// it never replaces csolve, nested Giac operations, bindings or assumptions.
//
// The legacy solver can evaluate != to a Boolean before solving. Squaring
// its difference (as in Giac 2.1) still loses some singleton boundaries.
// Instead, prove a small real polynomial grammar before any evaluation.
// A finite rational equality is checked directly; otherwise partition R
// at all exact roots and test every point and open interval. Construct
// regular Giac lists, not text, before the worker's usual DEC/F<>D path.
namespace CalcPolynomial {
using namespace giac;
struct Poly {
    int a,b,c,d; // (a*x^2 + b*x + c)/d, with d positive
    static bool small(int v) {return v>=-8191 && v<=8191;}
    bool bounded() const {return small(a)&&small(b)&&small(c)&&d>0&&d<=8191;}
    // At most three products of two bounded inputs: fits signed int32.
    bool add(const Poly &q,int sign) {
        if (d==q.d) {
            a+=sign*q.a; b+=sign*q.b; c+=sign*q.c;
            return bounded();
        }
        a=a*q.d+sign*d*q.a; b=b*q.d+sign*d*q.b;
        c=c*q.d+sign*d*q.c; d*=q.d;
        return bounded();
    }
    bool multiply(const Poly &q) {
        if ((a && (q.a || q.b)) || (b && q.a)) return false;
        *this={a*q.c+b*q.b+c*q.a,b*q.c+c*q.b,c*q.c,d*q.d};
        return bounded();
    }
};
enum Op { EQ, NE, LT, LE, GT, GE };
struct Row {
    Poly p;
    Op op;
    long long at(int n,int d) const {
        // d>0, |n|<=40958 and d<=16382: each term <2^44.
        return ((long long)p.a*n+(long long)p.b*d)*n+(long long)p.c*d*d;
    }
    bool test(int n,int d) const { return accept(at(n,d)); }
    bool accept(long long z) const {
        switch (op) {
        case EQ:return z==0;
        case NE:return z!=0;
        case LT:return z<0;
        case LE:return z<=0;
        case GT:return z>0;
        case GE:return z>=0;
        }
        return false;
    }
};


// Return false on a nonsquare discriminant; the general sign table then
// takes over. Otherwise return every real root in increasing order.
struct Points {
    int lo,hi,d; // d==0 only for a negative discriminant.
    static int square(int z) {
        unsigned s=0;
        for (unsigned bit=16384;bit;bit>>=1) {
            const unsigned m=s|bit;
            if (m*m<=unsigned(z)) s=m;
        }
        return s*s==unsigned(z)?int(s):-1;
    }
    bool roots(const Row &r) {
        const Poly &p=r.p;
        if (!p.a) {
            if (!p.b) return false;
            d=p.b;lo=hi=-p.c;
        } else {
            // |D| <= 5*8191^2 < 2^29.
            const int z=p.b*p.b-4*p.a*p.c;
            if (z<0) { d=0;return true; }
            const int s=square(z);
            if (s<0) return false;
            lo=-p.b-s;hi=-p.b+s;d=2*p.a;
        }
        if (d<0) {const int t=lo;lo=-hi;hi=-t;d=-d;}
        return !r.at(lo,d) && (lo==hi || !r.at(hi,d));
    }
    static bool make(int n,int d,gen &out,context *ctx) {
        if (ctrl_c || interrupted) return false;
        out=rdiv(gen(n),gen(d),ctx);
        if (out.type==_INT_ && !out.subtype) return (long long)out.val*d==n;
        if (out.type!=_FRAC) return false;
        const gen &a=out._FRACptr->num,&b=out._FRACptr->den;
        return a.type==_INT_ && !a.subtype && b.type==_INT_ && !b.subtype && b.val>1 &&
               (long long)a.val*d==(long long)n*b.val;
    }
};

// A cut is rational n/d, or (n + t*sqrt(rad))/d for t = -1 or +1
// and a positive nonsquare discriminant. d is always positive. No
// floating approximation, numerical epsilon or squaring of a predicate.
struct Cut {
    int n,d,t,rad;
    const Poly *origin;
    using U64=unsigned long long;
    static int sign(long long x) {return (x>0)-(x<0);}
    // The only wider comparison needed is A^2 vs B^2*rad. |A|<2^42,
    // |B|<2^27, rad<2^29; each side needs at most 84 bits. Split off
    // the low 32 bits and compare the remaining 52 at most. Products and
    // additions below are unsigned and individually fit uint64.
    static int signSurd(long long a,int b,int r) {
        const int sa=sign(a),sb=sign(b);
        if (!sa || !sb || sa==sb) return sa?sa:sb;
        const U64 x=sa<0?-a:a, y=(long long)b*b;
        const U64 l=uint32_t(x),h=x>>32;
        const U64 left=l*l,right=U64(uint32_t(y))*unsigned(r);
        const U64 hi=(h*h<<32)+2*h*l+(left>>32);
        const U64 hj=(y>>32)*unsigned(r)+(right>>32);
        if (hi!=hj) return hi>hj?sa:sb;
        if (uint32_t(left)==uint32_t(right)) return 0;
        return uint32_t(left)>uint32_t(right)?sa:sb;
    }
    int linear(int u,int v) const {
        const long long a=(long long)u*n+(long long)v*d;
        return t?signSurd(a,u*t,rad):sign(a);
    }
    int value(const Row &r) const {
        if (!t) return sign(r.at(n,d));
        // If q(x)=0, q.a*r(x)=B*x+C. Reducing first keeps the
        // coefficients small; applying the exact sign restores q.a.
        const Poly &q=*origin,&p=r.p;
        const int b=q.a*p.b-p.a*q.b,c=q.a*p.c-p.a*q.c;
        return sign(q.a)*linear(b,c);
    }
    int compare(const Cut &y) const {
        if (!y.t) return linear(y.d,-y.n);
        // Compare to the vertex, then to the indicated side of the
        // quadratic. For a right-hand root, outside means greater.
        const int side=linear(y.d,-y.n);
        if (side!=y.t) return -y.t;
        const Row ref={*y.origin,EQ};
        return y.t*sign(y.origin->a)*value(ref);
    }
    bool test(const Row &r,bool right) const {
        int s=value(r);
        if (!s && right) {
            s=linear(2*r.p.a,r.p.b);
            if (!s) s=sign(r.p.a);
        }
        return r.accept(s);
    }
    static int gcd(int a,int b) {
        if (a<0) a=-a;
        while (b) {const int t=a%b; a=b; b=t;}
        return a;
    }
    // rad=k^2*f. Stop when the unprocessed part has at most two
    // prime factors: only a perfect square can still contribute to k.
    static bool reduce(int rad,int &k,int &f) {
        k=1; f=1;
        int u=rad;
        for (int p=2;p*p*p<=u;p+=p==2?1:2) {
            if (ctrl_c || interrupted) return false;
            if (u%p) continue;
            bool odd=false;
            do {u/=p;odd=!odd;if (!odd) k*=p;} while (!(u%p));
            if (odd) f*=p;
        }
        const int s=Points::square(u);
        if (s>0) k*=s;else f*=u;
        return f>1 && (long long)k*k*f==rad;
    }
    // With opposite signs, the conventional numerator can lose
    // several decimal digits in the CAS number type. If b^2 is at
    // least 8*|4ac|, render the smaller root with the equivalent
    // conjugate-product identity. Its denominator is then an ADDITION.
    // Even 32*8191^2 = 2146959392 is below INT32_MAX.
    static bool risk(const Poly &p) {
        const int ac=p.a*p.c;
        return p.b*p.b>=32*(ac<0?-ac:ac);
    }
    // Rounded estimates for a DISPLAY veto only. Nothing below can
    // change root membership, order, endpoint inclusion or exact Ans.
    double estimate() const {
        if (!t) return double(n)/d;
        const double w=t*std::sqrt(double(rad));
        if (n*t<0) return (2.*sign(origin->a)*origin->c)/(n-w);
        return (n+w)/d;
    }
    static gen radical(int f,int k) {
        const gen root=symbolic(at_pow,makesequence(gen(f),plus_one_half));
        if (k==1) return root;
        return symbolic(at_prod,makesequence(gen(k),root));
    }
    bool make(gen &out,context *ctx) const {
        if (!t) return Points::make(n,d,out,ctx);
        int k,f;
        if (!reduce(rad,k,f)) return false;
        if (n*t<0 && risk(*origin)) {
            const int a=2*sign(origin->a)*sign(n)*origin->c,b=n<0?-n:n;
            const int g=gcd(gcd(a,k),b);
            const gen sum=symbolic(at_plus,makesequence(radical(f,k/g),gen(b/g)));
            const gen inv=symbolic(at_inv,sum);
            if (a==g) out=inv;
            else if (a==-g) out=symbolic(at_neg,inv);
            else out=symbolic(at_prod,makesequence(gen(a/g),inv));
            return true;
        }
        const int g=gcd(gcd(n,k),d), num=n/g,den=d/g;
        k/=g;
        gen term=radical(f,num?k:1);
        if (!num) {
            gen m;
            if (!Points::make(t*k,den,m,ctx)) return false;
            if (t*k==-den) term=symbolic(at_neg,term);
            else if (t*k!=den) term=symbolic(at_prod,makesequence(m,term));
        } else {
            if (t<0) term=symbolic(at_neg,term);
            term=symbolic(at_plus,makesequence(term,gen(num)));
            if (den>1) {
                gen m;
                if (!Points::make(1,den,m,ctx)) return false;
                term=symbolic(at_prod,makesequence(m,term));
            }
        }
        out=term;
        return true;
    }
};

struct Reader {
    Row row[6];
    unsigned n,left;
    char var;
    const gen *variable;
    bool exclusion,empty,keepExact;
    int digits;
    // Two distinct cuts can round into a spurious empty interval, or
    // make singleton solutions look repeated. A true nonzero root in
    // this grammar is in [1/8192,8192] by the Cauchy bound and reversal.
    // Within one displayed unit (plus a small rounding margin), err on
    // the side of keeping this one card exact. No unbounded rescaling.
    static bool crowded(double lo,double hi,int cap) {
        if (!(lo<hi)) return true;
        if (lo<=0 && hi>=0) return false;
        double m=hi<0?-lo:hi;
        double unit=1;
        for (int j=0;j<5 && m>=10;++j) {m*=.1;unit*=10;}
        for (int j=0;j<5 && m<1;++j) {m*=10;unit*=.1;}
        for (int j=1;j<cap && j<13;++j) unit*=.1;
        return hi-lo<=unit*1.01;
    }
    bool read(const gen &g,Poly &p,unsigned depth) {
        if (!depth || !left || ctrl_c || interrupted) return false;
        --left;
        if (g.type==_INT_ && !g.subtype && Poly::small(g.val)) {
            p={0,0,g.val,1}; return true;
        }
        if (g.type==_IDNT && !g.subtype) {
            if (!variable) {
                var=CalcLinear::System::letter(g);
                if (!var) return false;
                variable=&g;
            }
            const char *s=g._IDNTptr->id_name;
            p={0,1,0,1};return s && *s==var && !s[1];
        }
        if (g.type!=_SYMB) return false;
        const gen &v=g._SYMBptr->feuille;
        if (g.is_symb_of_sommet(at_neg)) {
            if (!read(v,p,depth-1)) return false;
            p.a=-p.a;p.b=-p.b;p.c=-p.c;return true;
        }
        if (v.type!=_VECT || v.subtype!=_SEQ__VECT) return false;
        const vecteur &f=*v._VECTptr;
        if (f.size()<2 || f.size()>8 || !read(f.front(),p,depth-1)) return false;
        if (g.is_symb_of_sommet(at_pow))
            return f.size()==2 && f.back().type==_INT_ && !f.back().subtype &&
                   f.back().val==2 && p.multiply(p);
        if (g.is_symb_of_sommet(at_division)) {
            const gen &d=f.back();
            if (f.size()!=2 || d.type!=_INT_ || d.subtype || !Poly::small(d.val) || !d.val)
                return false;
            if (d.val<0) {p.a=-p.a;p.b=-p.b;p.c=-p.c;}
            p.d*=d.val<0?-d.val:d.val;
            return p.bounded();
        }
        const bool plus=g.is_symb_of_sommet(at_plus);
        if (!plus && !g.is_symb_of_sommet(at_prod)) return false;
        for (unsigned j=1;j<f.size();++j) {
            Poly q;
            if (!read(f[j],q,depth-1) || !(plus?p.add(q,1):p.multiply(q))) return false;
        }
        return true;
    }

    bool collect(const gen &g,unsigned depth) {
        if (!depth || !left || n==6 || ctrl_c || interrupted) return false;
        --left;
        const bool conjunction=g.is_symb_of_sommet(at_and);
        if (conjunction || (depth==6 && g.type==_VECT && !g.subtype)) {
            const gen &args=conjunction?g._SYMBptr->feuille:g;
            if (args.type!=_VECT || (conjunction && args.subtype!=_SEQ__VECT)) return false;
            const vecteur &v=*args._VECTptr;
            if (v.empty() || v.size()>6) return false;
            for (const auto &term:v) if (!collect(term,depth-1)) return false;
            return true;
        }
        Row &r=row[n];
        bool bare=false;
        if (g.is_symb_of_sommet(at_different)) { r.op=NE; exclusion=true; }
        else if (g.is_symb_of_sommet(at_inferieur_strict)) r.op=LT;
        else if (g.is_symb_of_sommet(at_inferieur_egal)) r.op=LE;
        else if (g.is_symb_of_sommet(at_superieur_strict)) r.op=GT;
        else if (g.is_symb_of_sommet(at_superieur_egal)) r.op=GE;
        else {r.op=EQ;bare=!g.is_symb_of_sommet(at_equal);}
        if (bare) {
            if (!read(g,r.p,8)) return false;
        } else {
            const gen &args=g._SYMBptr->feuille;
            if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=2)
                return false;
            Poly q;
            if (!read(args._VECTptr->front(),r.p,8) || !read(args._VECTptr->back(),q,8) ||
                !r.p.add(q,-1)) return false;
        }
        if (!r.p.a && !r.p.b) {
            if (!r.test(0,1)) empty=true;
        } else ++n;
        return true;
    }

    __attribute__((noinline)) bool finite(const Row &eq,gen &out,context *ctx) {
        Points z;
        if (!z.roots(eq)) return false;
        if (!z.d) {out=gen(vecteur(0));return true;}
        vecteur roots;
        for (unsigned j=0;j<(z.lo==z.hi?1u:2u);++j) {
            const int v=j?z.hi:z.lo;
            unsigned i=0;
            while (i<n && row[i].test(v,z.d)) ++i;
            if (i!=n) continue;
            gen t;
            if (!Points::make(v,z.d,t,ctx)) return false;
            roots.push_back(t);
        }
        if (digits<5 && roots.size()==2)
            keepExact=crowded(double(z.lo)/z.d,double(z.hi)/z.d,digits);
        out=gen(roots,roots.empty()?0:_LIST__VECT);
        return true;
    }

    bool allow(const Cut *cut,bool right) const {
        for (unsigned i=0;i<n;++i) {
            if (cut) {
                if (!cut->test(row[i],right)) return false;
            } else if (!row[i].accept(row[i].p.a?row[i].p.a:-row[i].p.b)) return false;
        }
        return true;
    }
    // Every predicate is constant on each open component left by the
    // ordered union of all roots. At a root evaluate the polynomial
    // itself; immediately to the right use its first nonzero derivative.
    __attribute__((noinline)) bool intervals(const gen &x,gen &out,context *ctx) {
        if (!n) return false;
        Cut cuts[12];
        unsigned m=0;
        for (unsigned i=0;i<n;++i) {
            if (ctrl_c || interrupted) return false;
            const Poly &p=row[i].p;
            Points z;
            const bool rational=z.roots(row[i]);
            if (rational && !z.d) continue;
            const int rad=p.b*p.b-4*p.a*p.c;
            if (!rational && (!p.a || rad<=0 ||
                              Points::square(rad)>=0)) return false;
            const int dir=p.a<0?-1:1;
            for (unsigned j=0;j<(rational && z.lo==z.hi?1u:2u);++j) {
                const Cut v=rational?Cut{j?z.hi:z.lo,z.d,0,0,nullptr}:
                                      Cut{-dir*p.b,dir*2*p.a,j?1:-1,rad,&p};
                unsigned k=0;
                while (k<m && cuts[k].compare(v)<0) ++k;
                if (k<m && !cuts[k].compare(v)) continue;
                if (m==12) return false;
                for (unsigned h=m++;h>k;--h) cuts[h]=cuts[h-1];
                cuts[k]=v;
            }
        }
        bool ok[25];
        ok[0]=allow(nullptr,false);
        for (unsigned i=0;i<m;++i) {
            ok[2*i+1]=allow(cuts+i,false);
            ok[2*i+2]=allow(cuts+i,true);
            // Preserve Giac's two touching regions for x^2>=0.
            if (!exclusion && n==1 && ok[2*i] && ok[2*i+1] && ok[2*i+2]) return false;
        }
        // A single quadratic's distinct same-sign roots have relative
        // gap >=1/8191 (integer discriminant >=1, |b|<=8191). Only
        // multiple predicates or a low digit cap need this extra pass.
        if (n>1 || digits<5) {
            const Cut *prev=nullptr;
            for (unsigned i=0;i<m;++i) {
                // Ignore completely internal and completely hidden cuts.
                if (ok[2*i]==ok[2*i+1] && ok[2*i+1]==ok[2*i+2]) continue;
                if (prev && crowded(prev->estimate(),cuts[i].estimate(),digits)) {
                    keepExact=true;
                    break;
                }
                prev=cuts+i;
            }
        }
        gen point[12];
        for (unsigned i=0;i<m;++i)
            if ((ok[2*i] || ok[2*i+1] || ok[2*i+2]) && !cuts[i].make(point[i],ctx))
                return false;
        vecteur parts;
        for (unsigned j=0;j<=2*m;++j) {
            if (!ok[j]) continue;
            const unsigned lo=j;
            while (j<2*m && ok[j+1]) ++j;
            if (lo==j && (j&1)) {parts.push_back(point[j/2]);continue;}
            if (!lo && j==2*m) {parts.push_back(x);break;}
            gen lower,upper;
            if (lo) lower=symbolic((lo&1)?at_superieur_egal:at_superieur_strict,
                                   makesequence(x,point[(lo-1)/2]));
            if (j<2*m) upper=symbolic((j&1)?at_inferieur_egal:at_inferieur_strict,
                                     makesequence(x,point[j/2]));
            if (!lo) parts.push_back(upper);
            else if (j==2*m) parts.push_back(lower);
            else parts.push_back(symbolic(at_and,makesequence(lower,upper)));
        }
        out=gen(parts,parts.empty()?0:_LIST__VECT);
        return true;
    }

    bool solve(const gen &args,gen &out,context *ctx) {
        // A single expression may omit the variable. Require exactly one
        // identifier in its proved AST; never evaluate to guess its name.
        const bool implicit=args.type!=_VECT;
        if (!implicit) {
            if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=2) return false;
            variable=&args._VECTptr->back();
            var=CalcLinear::System::letter(*variable);
            if (!var) return false;
        }
        if (!ctx || ctx->previous || ctx->globalcontextptr!=ctx || !ctx->tabptr ||
            (ctx->quoted_global_vars && !ctx->quoted_global_vars->empty()) ||
            complex_mode(ctx) || complex_variables(ctx) || auto_assume(ctx) ||
            python_compat(ctx) || calc_mode(ctx) || xcas_mode(ctx) || step_infolevel(ctx) ||
            (integer_format(ctx) && integer_format(ctx)!=10) ||
            autosimplify(ctx)!="regroup" || !hpDefaultEpsilon(ctx) ||
            keep_algext(ctx) || !convert_rootof(ctx)) return false;
        left=72;
        if (!collect(implicit?args:args._VECTptr->front(),6) || !variable)
            return false;
        const gen &x=*variable;
        if (ctx->tabptr->find(x._IDNTptr->id_name)!=ctx->tabptr->end()) return false;
        if ((empty || !n) && exclusion) {
            out=empty?gen(vecteur(0)):gen(vecteur(1,x),_LIST__VECT);
            return true;
        }
        // Filter before decimal conversion. The worker converts the
        // complete result; no numeric tolerance decides membership.
        if (!empty) {
            for (unsigned i=0;i<n;++i)
                if (row[i].op==EQ && finite(row[i],out,ctx)) return true;
            if (intervals(x,out,ctx)) return true;
        }
        return false;
    }
};
static __attribute__((noinline)) bool exact(const gen &args,gen &out,context *ctx,
                                            int digits,bool &keepExact) {
    Reader r={};
    r.digits=digits?digits:decimal_digits(ctx);
    const bool ok=r.solve(args,out,ctx);
    if (ctrl_c || interrupted) {out=undef;return true;}
    keepExact=ok && r.keepExact;
    return ok;
}

// A later bare ans/ans[k] can request a second DEC conversion. Inspect
// only a *completed* list or interval; don't capture a previous answer,
// evaluate a stored expression, look up a binding or mutate a setting.
// The existing bounded radical reader rejects inexact/effectful cells.
struct Replay {
    const gen *last;
    double value;
    unsigned left;
    int digits;
    char id;
    bool narrow;
    bool offer(const gen &v) {
        if (last && last->type==v.type) {
            // A hole e.g. x!=1 has two references to the same cut.
            if (v.type==_INT_ && !v.subtype && v.val==last->val) return true;
            if (v.type==_SYMB && v._SYMBptr==last->_SYMBptr) return true;
            if (v.type==_FRAC && v._FRACptr==last->_FRACptr) return true;
        }
        calc_radical::Number z;
        if (calc_radical::read(v,z,8,left)!=calc_radical::Status::Ready) return false;
        const double m=std::fabs(z.value);
        if (m && (m<1./8192 || m>8192)) return false;
        if (last) {
            // Plain lists may intentionally repeat a value. Distinct
            // finite solutions under the low-cap check have a gap much
            // larger than binary64 rounding, unlike interval endpoints.
            if (z.value<value || (!id && z.value==value)) return false;
            if (Reader::crowded(value,z.value,digits)) narrow=true;
        }
        last=&v;
        value=z.value;
        return true;
    }
    bool term(const gen &g) {
        if (!(g.is_symb_of_sommet(at_inferieur_strict) ||
              g.is_symb_of_sommet(at_inferieur_egal) ||
              g.is_symb_of_sommet(at_superieur_strict) ||
              g.is_symb_of_sommet(at_superieur_egal))) return offer(g);
        const gen &p=g._SYMBptr->feuille;
        if (p.type!=_VECT || p._VECTptr->size()!=2) return false;
        const vecteur &u=*p._VECTptr;
        char c=CalcLinear::System::letter(u.front());
        const bool first=c!=0;
        if (!first) c=CalcLinear::System::letter(u.back());
        if (!c || (id && c!=id)) return false;
        id=c;
        return offer(first?u.back():u.front());
    }
    bool clause(const gen &g) {
        const vecteur *v=calc_radical::pair(g,at_and);
        return v?(term(v->front()) && term(v->back())):term(g);
    }
};
static __attribute__((noinline)) bool protectReplay(const gen &request,const gen &result,
                                                    context *ctx,int cap) {
    const gen *q=&request;
    if (const vecteur *v=calc_radical::pair(*q,at_at)) {
        if (v->back().type!=_INT_ || v->back().subtype) return false;
        q=&v->front();
    }
    if (!q->is_symb_of_sommet(at_ans)) return false;
    Replay r={};
    r.left=256;
    r.digits=cap?cap:decimal_digits(ctx);
    if (result.type==_VECT && result.subtype==_LIST__VECT) {
        const auto &v=*result._VECTptr;
        if (v.size()>13) return false;
        for (const auto &part:v) if (!r.clause(part)) return false;
    } else if (!result.is_symb_of_sommet(at_and) || !r.clause(result)) return false;
    return r.narrow && (r.id || r.digits<5);
}
} // namespace CalcPolynomial
