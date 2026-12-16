#pragma once
#include <cfloat>

// Included by CalcEngine.cpp after the target Giac configuration. Inspect a
// finished gen, never text, the user's variable table or an input program.
namespace calc_radical {

enum class Status { Ready, Unsupported, Unstable };
struct Number { double value, error; };

// Reject ill-conditioned sums, unsafe inverses, and intermediate underflow.
// A conservative first-order screen, not arbitrary-precision arithmetic.
// 2^-51 allows two binary64 epsilons for a step. Zero from a nontrivial
// operation must have been simplified by Giac before being trusted.
static bool stable(Number &a) {
    const double m = std::fabs(a.value);
    a.error += m * (2*DBL_EPSILON);
    return m >= DBL_MIN && std::isfinite(m) && a.error <= m * 2e-13;
}

static bool reciprocal(Number &a) {
    const double x = std::fabs(a.value);
    if (x <= 2*a.error) return false;
    a.value = 1/a.value;
    a.error = (a.error/x)*std::fabs(a.value)*2;
    return stable(a);
}

// Count mathematical operations instead of the alternating _SYMB / _VECT
// implementation wrappers. The bound applies even to a shared sub-tree
// visited more than once. No application of a Giac operator occurs here.
static Status read(const giac::gen &g, Number &out, unsigned depth, unsigned &left) {
    if (!left || giac::ctrl_c || giac::interrupted) return Status::Unsupported;
    --left;
    if (g.type==giac::_INT_ && !g.subtype) {
        out = {double(g.val),0};
        return Status::Ready;
    }
    if (g.type==giac::_ZINT && mpz_sizeinbase(*g._ZINTptr,2)<=1023) {
        out={mpz_get_d(*g._ZINTptr),0};
        return stable(out) ? Status::Ready : Status::Unstable;
    }
    if (g.type==giac::_IDNT && g==giac::cst_pi) {
        out = {3.14159265358979323846,(2*DBL_EPSILON)};
        return Status::Ready;
    }
    if (g.type==giac::_FRAC) {
        const auto &n=g._FRACptr->num, &d=g._FRACptr->den;
        if (n.type!=giac::_INT_ || n.subtype || d.type!=giac::_INT_ || d.subtype ||
            !d.val || left<2) return Status::Unsupported;
        left-=2;
        out = {double(n.val)/d.val,0};
        return stable(out) ? Status::Ready : Status::Unstable;
    }
    if (!depth || g.type!=giac::_SYMB) return Status::Unsupported;
    const auto &op=g._SYMBptr->sommet;
    const auto &arg=g._SYMBptr->feuille;
    if (op==giac::at_neg || op==giac::at_inv || op==giac::at_sqrt) {
        const auto s=read(arg,out,depth-1,left);
        if (s!=Status::Ready) return s;
        if (op==giac::at_neg) { out.value=-out.value; return Status::Ready; }
        if (op==giac::at_inv) return reciprocal(out) ? Status::Ready : Status::Unstable;
    } else {
        if ((op!=giac::at_prod && op!=giac::at_plus && op!=giac::at_pow) ||
            arg.type!=giac::_VECT || (arg.subtype && arg.subtype!=giac::_SEQ__VECT &&
            arg.subtype!=giac::_SORTED__VECT))
            return Status::Unsupported;
        const auto &v=*arg._VECTptr;
        if (v.size()<2 || v.size()>16) return Status::Unsupported;
        const auto s=read(v.front(),out,depth-1,left);
        if (s!=Status::Ready) return s;
        if (op!=giac::at_pow) {
            for (unsigned i=1;i<v.size();++i) {
                Number b;
                const auto t=read(v[i],b,depth-1,left);
                if (t!=Status::Ready) return t;
                if (op==giac::at_plus) {
                    out.value+=b.value;
                    out.error+=b.error;
                } else {
                    out.error=std::fabs(out.value)*b.error +
                              (std::fabs(b.value)+b.error)*out.error;
                    out.value*=b.value;
                }
                if (!stable(out)) return Status::Unstable;
            }
            return Status::Ready;
        }
        if (v.size()!=2 || v[1].type!=giac::_FRAC || left<3) return Status::Unsupported;
        const auto &n=v[1]._FRACptr->num, &d=v[1]._FRACptr->den;
        if (n.type!=giac::_INT_ || n.subtype || n.val!=1 ||
            d.type!=giac::_INT_ || d.subtype || d.val!=2) return Status::Unsupported;
        left-=3;
    }
    // Direct sqrt or Giac's canonical power with exponent exactly 1/2.
    if (out.value<=out.error) return Status::Unstable;
    out.value=std::sqrt(out.value);
    out.error/=out.value;
    return stable(out) ? Status::Ready : Status::Unstable;
}

static Status inspect(const giac::gen &g, double &value) {
    Number x;
    unsigned budget=80;
    const auto status=read(g,x,8,budget);
    if (status==Status::Ready) value=x.value;
    return status;
}

// A completed scalar from normal/simplify can suffer catastrophic
// cancellation at the *last* evalf, even if its exact algebra is correct.
// Admit only a flat sum of <=4 integer-weighted roots with one common
// integer divisor. No calls, variables, approximate terms or parsing.
static const giac::vecteur *pair(const giac::gen &g,const giac::unary_function_ptr *op) {
    if (!g.is_symb_of_sommet(op)) return nullptr;
    const auto &v=g._SYMBptr->feuille;
    return v.type==giac::_VECT && v._VECTptr->size()==2 ? v._VECTptr : nullptr;
}

static bool integer(const giac::gen &g) {
    return (g.type==giac::_INT_ && !g.subtype) || g.type==giac::_ZINT;
}

static bool bounded(const giac::gen &g) {
    return g.type==giac::_INT_ ? g.val!=INT32_MIN :
           mpz_sizeinbase(*g._ZINTptr,2)<=128;
}

static giac::gen coefficient(const giac::gen &g, bool neg, bool &over) {
    if (!bounded(g)) {
        over=true;
        return 0;
    }
    return neg ? -g : g;
}

static bool term(const giac::gen &arg, giac::gen &weight, int &root, bool &over) {
    const bool neg=arg.is_symb_of_sommet(giac::at_neg);
    const giac::gen *g=neg ? &arg._SYMBptr->feuille : &arg;
    if (integer(*g)) {
        weight=coefficient(*g,neg,over);
        root=1;
        return true;
    }
    weight=neg ? -1 : 1;
    if (const auto *v=pair(*g,giac::at_prod)) {
        const int i=integer(v->front()) ? 0 : 1;
        if (!integer((*v)[i])) return false;
        weight=coefficient((*v)[i],neg,over);
        g=&(*v)[1-i];
    }
    const auto *v=pair(*g,giac::at_pow);
    if (!v || v->back().type!=giac::_FRAC) return false;
    const auto &f=*v->back()._FRACptr;
    if (f.num.type!=giac::_INT_ || f.num.subtype || f.num.val!=1 ||
        f.den.type!=giac::_INT_ || f.den.subtype || f.den.val!=2 ||
        v->front().type!=giac::_INT_ || v->front().subtype) return false;
    root=v->front().val;
    if (root>32767) over=true;
    return root>0;
}

static __attribute__((noinline)) Status rounded(const giac::gen &g,double &value) {
    const giac::gen *sum=&g;
    giac::gen divisor=1;
    if (const auto *v=pair(g,giac::at_prod)) {
        const int i=v->front().is_symb_of_sommet(giac::at_plus) ? 0 : 1;
        const auto &scale=(*v)[1-i];
        if (scale.is_symb_of_sommet(giac::at_inv)) divisor=scale._SYMBptr->feuille;
        else if (scale.type==giac::_FRAC && giac::is_one(scale._FRACptr->num))
            divisor=scale._FRACptr->den;
        else return Status::Unsupported;
        if (!integer(divisor)) return Status::Unsupported;
        sum=&(*v)[i];
    }
    if (!sum->is_symb_of_sommet(giac::at_plus) ||
        sum->_SYMBptr->feuille.type!=giac::_VECT) return Status::Unsupported;
    const auto &terms=*sum->_SYMBptr->feuille._VECTptr;
    if (terms.size()<2 || terms.size()>4) return Status::Unsupported;
    bool over=false;
    giac::gen w[4];
    int root[4];
    for (unsigned i=0;i<terms.size();++i)
        if (!term(terms[i],w[i],root[i],over)) return Status::Unsupported;
    if (over || !bounded(divisor) || !giac::is_strictly_positive(divisor,giac::context0))
        return Status::Unstable;

    // Before multiplying: <=128-bit weights and divisor; four <=15-bit
    // radicands. At most 527 bits per isqrt input, 264 per root, 394
    // for their weighted sum. No recursive walk or precision retry.
    // q <= 2^256 sqrt(r) < q+1; verify the integer inequalities before
    // using either bound and reverse the endpoints for a negative term.
    giac::gen unit=65536;
    for (int i=0;i<4;++i) unit=unit*unit;
    const giac::gen square=unit*unit;
    giac::gen low=0,high=0;
    for (unsigned i=0;i<terms.size();++i) {
        if (giac::ctrl_c || giac::interrupted) return Status::Unstable;
        if (root[i]==1) {
            const giac::gen c=w[i]*unit;
            low=low+c;
            high=high+c;
            continue;
        }
        const giac::gen d=root[i]*square,q=giac::isqrt(d),next=q+1;
        if (q.type!=giac::_ZINT || !giac::is_strictly_positive(q,giac::context0) ||
            !giac::is_positive(d-q*q,giac::context0) ||
            !giac::is_strictly_positive(next*next-d,giac::context0)) return Status::Unstable;
        const giac::gen n=w[i]*q;
        low=low+n;
        high=high+n;
        if (giac::is_positive(w[i],giac::context0)) high=high+w[i];
        else low=low+w[i];
    }
    // Integer division may truncate either way. Widen by one quantum
    // and verify the outward bounds by exact cross multiplication.
    if (giac::ctrl_c || giac::interrupted) return Status::Unstable;
    const giac::gen lo=giac::iquo(low,divisor)-1, hi=giac::iquo(high,divisor)+1;
    if (lo.type!=giac::_ZINT || hi.type!=giac::_ZINT ||
        !giac::is_positive(low-lo*divisor,giac::context0) ||
        !giac::is_positive(hi*divisor-high,giac::context0)) return Status::Unstable;
    // Each accepted endpoint is a nonzero integer times 2^-256.
    // Round guard/sticky bits to even, then scale exactly: both
    // binary exponents are in [-256,139], far from subnormals.
    const double a=hp39_scaled_double(*lo._ZINTptr,256);
    const double b=hp39_scaled_double(*hi._ZINTptr,256);
    if (a!=b || !std::isfinite(a) || std::fabs(a)<DBL_MIN) return Status::Unstable;
    // Giac's packed gen still uses its usual reduced precision on store.
    value=a;
    return Status::Ready;
}

} // namespace calc_radical
