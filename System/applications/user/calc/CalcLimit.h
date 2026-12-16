#pragma once
#include "CalcDefaultEpsilon.h"

// Removable real limits only, in the direct Calc worker. For x=a+h*t,
// store the exact derivatives wrt t at 0, not rounded function samples.
// If D^j Q=0 for j<k but D^k Q!=0, and all lower derivatives of P
// also vanish, lim P/Q = D^k P / D^k Q. A proved analytic neighbourhood
// and a finite nonzero leading denominator are mandatory. Never extend
// this to poles, variable powers, approximate constants or branch cuts.
namespace CalcLimit {
using namespace giac;
struct Jet {
    // Binomial weights sum to at most 64. Promote before *either*
    // multiplication. Then 64*bound^2+bound < 2^62 and even the
    // unweighted sum of two coefficients fits a signed int.
    static constexpr int order=6,bound=268435455;
    int v[order+1];
    static bool store(int &dst,long long n) {
        if (n < -bound || n > bound) return false;
        dst=int(n);return true;
    }
    static int binom(unsigned n,unsigned j) {
        static const unsigned char row[7][7]={
            {1},{1,1},{1,2,1},{1,3,3,1},{1,4,6,4,1},
            {1,5,10,10,5,1},{1,6,15,20,15,6,1}};
        return row[n][j];
    }
    // offset=1 uses the derivative of the first factor. All callers
    // keep n+offset<=order. First and past are inclusive/exclusive.
    long long product(const Jet &q,unsigned n,unsigned first,unsigned past,unsigned offset=0) const {
        long long z=0;
        for (unsigned j=first;j<past;++j) {
            const int a=v[j+offset],b=q.v[n-j];
            if (a && b) z+=(long long)a*b*binom(n,j);
        }
        return z;
    }
    bool multiply(const Jet &q,unsigned n) {
        // Descend, so a square reads exactly the original coefficients.
        for (int j=int(n);j>=0;--j)
            if (!store(v[j],product(q,j,0,j+1))) return false;
        return true;
    }
    bool add(const Jet &q,unsigned n) {
        for (unsigned j=0;j<=n;++j)
            if (!store(v[j],v[j]+q.v[j])) return false;
        return true;
    }
    void negate(unsigned n) {for (unsigned j=0;j<=n;++j)v[j]=-v[j];}
    static bool divide(int &dst,long long top,int d,unsigned &retry) {
        if (!d) return false;
        if (d==1) return store(dst,top);
        if (d==-1) return store(dst,-top);
        if (top%d) {
            // A single exact change of coordinate can absorb small
            // denominators (e.g. sqrt(1+x), sin(x/3)). Never round.
            if (d>=-64 && d<=64) retry=d==2 || d==-2 ? 4 : d<0?-d:d;
            return false;
        }
        return store(dst,top/d);
    }
    bool quotient(const Jet &q,unsigned n,unsigned &retry) {
        if (!q.v[0]) return false;
        for (unsigned j=0;j<=n;++j)
            if (!divide(v[j],v[j]-q.product(*this,j,1,j+1),q.v[0],retry)) return false;
        return true;
    }
    bool root(unsigned n,unsigned &retry) {
        // The positive real branch at +1. At 0 or a negative value,
        // analyticity is not certified; return to Giac.
        if (v[0]!=1) return false;
        for (unsigned j=1;j<=n;++j)
            if (!divide(v[j],v[j]-product(*this,j,1,j),2,retry)) return false;
        return true;
    }
    // y' q = u', q(0)=1, y(0)=0. u is this jet before replacement.
    bool primitive(const Jet &q,unsigned n) {
        if (q.v[0]!=1) return false;
        v[0]=0;
        for (unsigned j=1;j<=n;++j)
            if (!store(v[j],v[j]-product(q,j-1,0,j-1,1))) return false;
        return true;
    }
    bool exponential(unsigned n) {
        if (v[0]) return false;
        Jet y={};y.v[0]=1;
        for (unsigned j=1;j<=n;++j)
            if (!store(y.v[j],product(y,j-1,0,j,1))) return false;
        *this=y;return true;
    }
    __attribute__((noinline)) bool pair(unsigned n,bool hyper,bool cosine,bool tangent,unsigned &retry) {
        if (v[0]) return false;
        Jet s={},c={};c.v[0]=1;
        for (unsigned j=1;j<=n;++j) {
            if (!store(s.v[j],product(c,j-1,0,j,1)) ||
                !store(c.v[j],product(s,j-1,0,j,1))) return false;
            if (!hyper)c.v[j]=-c.v[j];
        }
        if (tangent && !s.quotient(c,n,retry)) return false;
        *this=cosine?c:s;return true;
    }
    __attribute__((noinline)) bool unary(const unary_function_ptr &op,unsigned n,
                                          bool rad,unsigned &retry) {
        if (op==at_neg) {negate(n);return true;}
        if (op==at_exp) return exponential(n);
        if (op==at_ln) {const Jet z=*this;return primitive(z,n);}
        if (op==at_sqrt) return root(n,retry);
        if (op==at_sin || op==at_cos || op==at_tan)
            return rad && pair(n,false,op==at_cos,op==at_tan,retry);
        if (op==at_sinh || op==at_cosh || op==at_tanh)
            return pair(n,true,op==at_cosh,op==at_tanh,retry);
        if (v[0]) return false;
        const bool arcsin=op==at_asin, arcsinh=op==at_asinh;
        if (!((rad && (arcsin || op==at_atan)) || arcsinh || op==at_atanh)) return false;
        Jet q=*this;
        if (!q.multiply(q,n)) return false;
        if (arcsin || op==at_atanh) q.negate(n);
        q.v[0]=1;
        if ((arcsin || arcsinh) && !q.root(n,retry)) return false;
        return primitive(q,n);
    }
};
struct Reader {
    char var;
    int center,step;
    unsigned left,retry;
    bool rad;
    static bool integer(const gen &g) {
        return g.type==_INT_ && !g.subtype && g.val>=-Jet::bound && g.val<=Jet::bound;
    }
    __attribute__((noinline)) bool read(const gen &g,Jet &v,unsigned n,unsigned depth) {
        if (!depth || !left || ctrl_c || interrupted) return false;
        --left;
        if (integer(g)) {
            v={};v.v[0]=g.val;return true;
        }
        if (CalcLinear::System::letter(g)==var) {
            v={};v.v[0]=center;v.v[1]=step;return true;
        }
        if (g.type!=_SYMB) return false;
        const auto &op=g._SYMBptr->sommet;
        const gen &arg=g._SYMBptr->feuille;
        if (op!=at_plus && op!=at_prod && op!=at_division && op!=at_pow)
            return read(arg,v,n,depth-1) && v.unary(op,n,rad,retry);
        if (arg.type!=_VECT || arg.subtype!=_SEQ__VECT) return false;
        const vecteur &f=*arg._VECTptr;
        if (f.size()<2 || f.size()>8) return false;
        if (op==at_pow) {
            if (f.size()!=2 || !integer(f.back()) || f.back().val<1 || f.back().val>6) return false;
            const unsigned exponent=f.back().val;
            const unsigned need=exponent>=n ? 1 : n;
            if (!read(f.front(),v,need,depth-1)) return false;
            if (!v.v[0] && exponent>=n) {
                // If u(0)=0, every coefficient of u^e through order
                // e-1 is zero, and its e-th derivative is e!*u'(0)^e.
                // Checked before every multiply; even the last temporary
                // is at most 6*bound^2 and fits signed 64 bits.
                int z=0;
                if (exponent==n) {
                    z=1;
                    for (unsigned j=1;j<=n;++j)
                        if (!Jet::store(z,(long long)z*int(j)*v.v[1])) return false;
                }
                v={};v.v[n]=z;
                return true;
            }
            // A nonzero base still needs a full expansion. Charge both
            // traversals against the same hard cap, including nested powers.
            if (need<n && !read(f.front(),v,n,depth-1)) return false;
            const Jet a=v;
            for (int i=1;i<f.back().val;++i) if (!v.multiply(a,n)) return false;
            return true;
        }
        if ((op==at_division && f.size()!=2) || !read(f.front(),v,n,depth-1)) return false;
        for (unsigned i=1;i<f.size();++i) {
            Jet q;
            if (!read(f[i],q,n,depth-1)) return false;
            if (op==at_division) return v.quotient(q,n,retry);
            if (!(op==at_plus?v.add(q,n):v.multiply(q,n))) return false;
        }
        return true;
    }
    bool ratio(const vecteur &eq,gen &out,context *ctx) {
        Jet b,a;
        retry=0;
        // Read only the denominator derivatives that can matter. Even
        // if sin(1000*x)'s fifth derivative would overflow, its nonzero
        // first derivative settles the denominator. A vanishing power
        // cannot lead before its positive integer exponent.
        unsigned k=1;
        if (const vecteur *p=calc_radical::pair(eq.back(),at_pow)) {
            if (!integer(p->back()) || p->back().val<1 || p->back().val>Jet::order) return false;
            k=p->back().val;
        }
        for (;k<=Jet::order;++k) {
            // A shifted analytic quotient often wraps an elementary
            // function around a signed polynomial (nine AST levels
            // with infix syntax). One pass still has a strict bound.
            left=80;
            if (!read(eq.back(),b,k,12) || b.v[0]) return false;
            if (b.v[k]) break;
        }
        if (k>Jet::order || !read(eq.front(),a,k,12)) return false;
        for (unsigned i=0;i<k;++i) if (a.v[i] || b.v[i]) return false;
        int p=a.v[k],q=b.v[k];
        if (q<0) {p=-p;q=-q;}
        return CalcPolynomial::Points::make(p,q,out,ctx);
    }
    bool apply(const gen &args,gen &out,context *ctx) {
        if (args.type!=_VECT || args.subtype!=_SEQ__VECT) return false;
        const vecteur &v=*args._VECTptr;
        if (v.size()<2 || v.size()>4) return false;
        const vecteur *eq=calc_radical::pair(v[0],at_division);
        if (!eq || v[0]._SYMBptr->feuille.subtype!=_SEQ__VECT) return false;
        const gen *x=&v[1],*point=v.size()>2?&v[2]:nullptr;
        const gen *direction=v.size()==4?&v[3]:nullptr;
        if (v.size()<=3 && x->is_symb_of_sommet(at_equal)) {
            direction=point;
            const vecteur *p=calc_radical::pair(*x,at_equal);
            if (!p) return false;
            x=&p->front();point=&p->back();
        }
        var=CalcLinear::System::letter(*x);
        if (!var || (point && !integer(*point))) return false;
        if (direction && (!integer(*direction) || direction->val < -1 || direction->val>1)) return false;
        if (!ctx || ctx->previous || ctx->globalcontextptr!=ctx || !ctx->tabptr ||
            ctx->tabptr->find(x->_IDNTptr->id_name)!=ctx->tabptr->end() ||
            (ctx->quoted_global_vars && !ctx->quoted_global_vars->empty()) ||
            complex_mode(ctx) || complex_variables(ctx) || auto_assume(ctx) ||
            python_compat(ctx) || calc_mode(ctx) || xcas_mode(ctx) || step_infolevel(ctx) ||
            (integer_format(ctx) && integer_format(ctx)!=10) ||
            autosimplify(ctx)!="regroup" || !hpDefaultEpsilon(ctx) ||
            keep_algext(ctx) || !convert_rootof(ctx) || series_flags(ctx)!=3) return false;
        center=point?point->val:0;
        rad=angle_radian(ctx);step=1;
        if (ratio(*eq,out,ctx)) return true;
        if (!retry || ctrl_c || interrupted) return false;
        step=int(retry);
        return ratio(*eq,out,ctx);
    }
};
static __attribute__((noinline)) bool exact(const gen &args,gen &out,context *ctx) {
    Reader r={};
    const bool ok=r.apply(args,out,ctx);
    if (ctrl_c || interrupted) {out=undef;return true;}
    return ok;
}
} // namespace CalcLimit
