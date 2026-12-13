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

} // namespace calc_radical
