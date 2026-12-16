// GPL-3.0-or-later
#pragma once
#include "small_radical.h"

namespace giac {

// This adapter reads the *evaluated* tree. It never calls eval on a
// subexpression, so rejecting a case cannot replay a store or other call.
struct hp_radical : small_radical {
  unsigned left;
  hp_radical():left(64){ init(); }
  static bool stopped(){ return ctrl_c || interrupted; }
  static bool integer(const gen &g){
    return g.type==_INT_ && !g.subtype && g.val!=INT32_MIN;
  }
  static bool half(const gen &g){
    return g.type==_FRAC && integer(g._FRACptr->num) && g._FRACptr->num.val==1 &&
           integer(g._FRACptr->den) && g._FRACptr->den.val==2;
  }

  bool read(const gen &g,number &x,unsigned depth=9){
    if (!depth || !left || stopped()) return false;
    --left;
    if (integer(g)) return literal(x,g.val);
    if (g.type==_FRAC){
      const gen &a=g._FRACptr->num,&b=g._FRACptr->den;
      return integer(a) && integer(b) && literal(x,a.val,b.val);
    }
    if (g.type!=_SYMB) return false;
    const gen &args=g._SYMBptr->feuille;
    if (g.is_symb_of_sommet(at_neg)){
      if (!read(args,x,depth-1)) return false;
      negate(x);
      return true;
    }
    if (g.is_symb_of_sommet(at_inv)) return read(args,x,depth-1) && invert(x,stopped);
    if (g.is_symb_of_sommet(at_sqrt)) return read(args,x,depth-1) && denest(x);
    if (args.type!=_VECT || args._VECTptr->size()<2) return false;
    const vecteur &v=*args._VECTptr;
    if (g.is_symb_of_sommet(at_pow)){
      if (v.size()!=2) return false;
      if (half(v[1])) return read(v[0],x,depth-1) && denest(x);
      if (!integer(v[1]) || v[1].val< -12 || v[1].val>12 || !v[1].val) return false;
      int p=v[1].val;
      number base;
      if (!read(v[0],base,depth-1)) return false;
      if (p<0){
        if (!invert(base,stopped)) return false;
        p=-p;
      }
      if (!literal(x,1)) return false;
      for (;;){
        if ((p&1) && !multiply(x,base)) return false;
        if (!(p>>=1)) return true;
        if (!multiply(base,base) || stopped()) return false;
      }
    }
    const bool sum=g.is_symb_of_sommet(at_plus),div=g.is_symb_of_sommet(at_division);
    if ((div && v.size()!=2) || (!sum && !div && !g.is_symb_of_sommet(at_prod))) return false;
    if (!read(v[0],x,depth-1)) return false;
    for (unsigned j=1;j<v.size();++j){
      number y;
      if (!read(v[j],y,depth-1) || (div && !invert(y,stopped))) return false;
      if (!(sum ? add(x,y) : multiply(x,y))) return false;
    }
    return true;
  }

  gen write(const number &x,GIAC_CONTEXT) const {
    gen r=x.num.v[0];
    for (int k=1;k<terms;++k){
      if (stopped()) return undef;
      if (x.num.v[k])
        r=r+gen(x.num.v[k])*sqrt(gen(rad[k]),contextptr);
    }
    return rdiv(r,gen(x.den),contextptr);
  }
};

bool hpSimplifyRadical(const gen &g,gen &out,GIAC_CONTEXT);

} // namespace giac
