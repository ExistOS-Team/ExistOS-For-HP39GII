// Common pure scalar operations for quadrature and bisection.
// Included inside namespace giac. GPL-3.0-or-later.
#include "hp39_sample_plan.h"
  namespace hp39_samples {
    struct Scalar {
      const context *ctx;
      const gen &x;
      bool stop() const {
        return ctrl_c || interrupted || kbd_interrupted;
      }
      static bool finite(const gen &a) {
        return a.type==_DOUBLE_ && __builtin_isfinite(a._DOUBLE_val);
      }
      bool single(const gen &e,gen &a) const {
        const unary_function_ptr &op=e._SYMBptr->sommet;
        // Preserve the original callable and angle policy. Only real,
        // finite scalar samples may skip the full substitution machinery.
        if (op==at_sqrt && a._DOUBLE_val<0) return false;
        if (op==at_ln && !(a._DOUBLE_val>0)) return false;
        a=op(a,ctx);
        return finite(a);
      }
      bool binary(Op op,gen &a,const gen &b) const {
        if (op==plus) a=operator_plus(a,b,ctx);
        else if (op==product) a=operator_times(a,b,ctx);
        else {
          if (b.type==_FRAC && a._DOUBLE_val<0) return false;
          a=pow(a,b,ctx);
        }
        return finite(a);
      }
      // 1 = depends on x, 0 = literal, -1 = preserve Giac evaluation.
      int read(const gen &g,Plan<gen> &t,unsigned depth) const {
        if (!depth) return -1;
        if (g.type==_IDNT)
          return g==x && !g.subtype && t.emit(variable) ? 1 : -1;
        if ((g.type==_INT_ && !g.subtype) || finite(g))
          return t.emit(literal,&g) ? 0 : -1;
        if (g.type!=_SYMB || g.subtype) return -1;
        const unary_function_ptr &op=g._SYMBptr->sommet;
        if (op.quoted()) return -1;
        const gen &f=g._SYMBptr->feuille;
        if (op==at_neg || op==at_sqrt || op==at_cos || op==at_sin ||
            op==at_exp || op==at_ln || op==at_abs)
          return read(f,t,depth-1)==1 && t.emit(unary,&g) ? 1 : -1;
        if (f.type!=_VECT || f.subtype!=_SEQ__VECT || f._VECTptr->size()!=2) return -1;
        const gen &a=f._VECTptr->front(), &b=f._VECTptr->back();
        if (op==at_pow) {
          if (b.type==_FRAC) {
            const gen &p=b._FRACptr->num, &q=b._FRACptr->den;
            if (p.type!=_INT_ || q.type!=_INT_ || p.subtype || q.subtype ||
                p.val!=1 || q.val!=2) return -1;
          }
          else if (b.type!=_INT_ || b.subtype || b.val<2 || b.val>12) return -1;
          return read(a,t,depth-1)==1 && t.emit(literal,&b) && t.emit(power) ? 1 : -1;
        }
        if (op!=at_plus && op!=at_prod) return -1;
        const int l=read(a,t,depth-1);
        if (l<0) return -1;
        const int r=read(b,t,depth-1);
        if (r<0 || !(l|r)) return -1;
        return t.emit(op==at_plus ? plus : product) ? 1 : -1;
      }
      bool prepare(const gen &f,Plan<gen> &t,bool bracket=false) const {
        t.init();
        const bool allowed=ctx && !ctx->previous && ctx->globalcontextptr==ctx &&
          !debug_infolevel && !step_infolevel(ctx) && !complex_mode(ctx) &&
          !complex_variables(ctx) && x.type==_IDNT && !x.subtype &&
          f.type==_SYMB && !stop();
        if (!allowed) return false;
        if (bracket && !f.subtype && f.is_symb_of_sommet(at_plus) &&
            !f._SYMBptr->sommet.quoted()) {
          // _plus starts with operator_plus, then uses operator_plus_eq.
          // For a DOUBLE sum and an INT tail this dispatches back to
          // operator_plus. A DOUBLE tail has different packing: delegate.
          const gen &v=f._SYMBptr->feuille;
          if (v.type==_VECT && v.subtype==_SEQ__VECT && v._VECTptr->size()==3) {
            const vecteur &a=*v._VECTptr;
            return a[2].type==_INT_ && !a[2].subtype &&
                read(a[0],t,7)==1 && read(a[1],t,7)==1 && t.emit(plus) &&
                t.emit(literal,&a[2]) && t.emit(plus);
          }
        }
        return read(f,t,8)==1;
      }
    };
  }
