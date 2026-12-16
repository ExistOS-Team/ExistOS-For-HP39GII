// GPL-3.0-or-later
#pragma once
#include "hp_radical.h"

namespace giac {

// Exact finite geometric sums. The input may be a literal tree or an
// actual ans()/ans()[0] tree. Do not keep a cache keyed on the previous
// command: a copied, reassigned or unrelated answer has to prove the same
// algebraic identities. No user expression is evaluated for this probe.
struct hp_series : hp_radical {
  struct term { number coeff,base; };
  term t[2];
  number offset;
  unsigned size;
  bool signedRange;
  int budget;

  bool rational(const number &v) const {
    for (int i=1;i<terms;++i) if (v.num.v[i]) return false;
    return true;
  }
  bool small(const number &v) const {
    return rational(v) && v.num.v[0]>=-127 && v.num.v[0]<=127 && v.den<=127;
  }

  bool factor(const gen &f,const gen &x,term &v,bool &power,unsigned depth){
    if (!depth || !left || stopped()) return false;
    --left;
    if (f.is_symb_of_sommet(at_neg)){
      negate(v.coeff);
      return factor(f._SYMBptr->feuille,x,v,power,depth-1);
    }
    if (f.is_symb_of_sommet(at_prod)){
      const gen &a=f._SYMBptr->feuille;
      if (a.type!=_VECT || a._VECTptr->empty()) return false;
      for (const gen &p:*a._VECTptr)
        if (!factor(p,x,v,power,depth-1)) return false;
      return true;
    }
    if (f.is_symb_of_sommet(at_pow)){
      const gen &a=f._SYMBptr->feuille;
      if (a.type==_VECT && a._VECTptr->size()==2 && a._VECTptr->back()==x){
        if (power){
          // On an integral interval only, combine products with the same
          // exponent: regroup may print (-2)^n as (-1)^n*2^n.
          number next;
          return signedRange && read(a._VECTptr->front(),next) && !zero(next.num) &&
                 multiply(v.base,next) && !zero(v.base.num);
        }
        if (!read(a._VECTptr->front(),v.base) || zero(v.base.num)) return false;
        power=true;
        return true;
      }
    }
    number c;
    return read(f,c) && multiply(v.coeff,c);
  }

  bool append(const gen &f,const gen &x){
    term v;
    bool power=false;
    if (!literal(v.coeff,1) || !factor(f,x,v,power,5)) return false;
    if (!power) return add(offset,v.coeff);
    if (size==2) return false;
    t[size++]=v;
    return true;
  }

  // Accept precisely the read-only history access used by Calc. The
  // no-argument ans() and the zero-based vector index are both checked.
  static const gen *body(const gen &f,bool &wrap,GIAC_CONTEXT){
    const gen *call=&f;
    const bool indexed=f.is_symb_of_sommet(at_at);
    if (indexed){
      const gen &a=f._SYMBptr->feuille;
      if (a.type!=_VECT || a._VECTptr->size()!=2 || array_start(contextptr)!=0) return 0;
      const gen &i=a._VECTptr->back();
      if (!integer(i) || i.val) return 0;
      call=&a._VECTptr->front();
    }
    if (!call->is_symb_of_sommet(at_ans)) return indexed ? 0 : &f;
    const gen &args=call->_SYMBptr->feuille;
    if (args.type!=_VECT || !args._VECTptr->empty()) return 0;
    const vecteur &history=history_out(contextptr);
    if (history.empty()) return 0;
    const gen &v=history.back();
    if (v.type!=_VECT) return indexed ? 0 : &v;
    if (v.subtype || v._VECTptr->size()!=1) return 0;
    wrap=!indexed;
    return &v._VECTptr->front();
  }

  // Keep intermediates bounded before the first bignum multiplication.
  // |a|+|b| bounds the maximum growth of two consecutive absolute terms.
  static bool bounded(int n,int growth,int budget){
    if (n<0 || n>4096) return false;
    int bits=0;
    for (int m=growth-1;m>0;m>>=1) ++bits;
    return n*bits<=budget;
  }

  // Return v(k) for v(j+2)=a*v(j+1)+b*v(j). At every bit c+d*X
  // equals X^prefix modulo X^2-aX-b. No approximate Binet powers.
  static gen nth(int a,int b,const gen &v0,const gen &v1,int k){
    if (!k) return v0;
    int bit=1;
    while (bit<=k/2) bit<<=1;
    gen c=0,d=1;
    for (bit>>=1;bit;bit>>=1){
      if (stopped()) return undef;
      gen s=c*c+b*(d*d),t=d*(2*c+a*d);
      if (k&bit){ c=b*t; d=s+a*t; }
      else { c=s; d=t; }
    }
    return c*v0+d*v1;
  }

  // The roots are nonzero. For a negative endpoint put W(j)=b^j T(-j).
  // Then W(0)=T(0), W(1)=T(1)-aT(0), W(j+2)=-aW(j+1)+bW(j).
  // Only integer powers are used, retaining the sign of negative b.
  static gen backward(int a,int b,const gen &t0,const gen &w1,int j,GIAC_CONTEXT){
    if (!j) return t0;
    gen w=nth(-a,b,t0,w1,j);
    if (stopped()) return undef;
    if (b==1) return w;
    if (b==-1) return j&1 ? -w : w;
    return rdiv(w,pow(gen(b),static_cast<unsigned long>(j)),contextptr);
  }

  // Keep the full affine exponent, including its sign, inside pow.
  // Never replace r^(k*m) by (r^k)^m, or infer anything about m.
  static gen shifted(const gen &hi,int slope,int d){
    return slope==1 ? hi+d : slope*hi+d;
  }

  bool pair(const gen &hi,int lo,gen &out,GIAC_CONTEXT,int delta,int slope){
    // Both bases must solve one monic quadratic over the integers.
    // The two initial values must independently reduce to rationals.
    number ar=t[0].base,br=ar,u0=t[0].coeff,u1=u0,last=t[1].coeff;
    if (!add(ar,t[1].base) || !multiply(br,t[1].base) ||
        !small(ar) || ar.den!=1 || !small(br) || br.den!=1 ||
        !add(u0,t[1].coeff) || !multiply(u1,t[0].base) ||
        !multiply(last,t[1].base) || !add(u1,last) || !rational(u0) || !rational(u1))
      return false;
    const int a=ar.num.v[0],b=-br.num.v[0],den=a+b-1;
    const bool symbolic=hi.type==_IDNT;
    const int k=lo<0 ? -lo : symbolic ? lo : hi.val+1;
    if (!den || !b || !bounded(k,absint(a)+absint(b),budget)) return false;
    // T(j)=u(j+1)+(1-a)u(j) satisfies the same recurrence, with
    // T(j+1)-T(j)=(a+b-1)u(j). Thus two endpoints suffice.
    const gen first=write(u0,contextptr),second=write(u1,contextptr);
    const gen v0=second+(1-a)*first,v1=second+b*first;
    gen upper;
    if (lo<0){
      const gen w1=v1-a*v0;
      upper=hi.val ? backward(a,b,v0,w1,-hi.val-1,contextptr) : v1;
      if (stopped()){ out=undef; return true; }
      out=rdiv(upper-backward(a,b,v0,w1,-lo,contextptr),gen(den),contextptr);
      return true;
    }
    if (!symbolic) upper=nth(a,b,v0,v1,hi.val+1);
    else {
      // For H=k*m+delta use T(H+1); when a=1 this is u(H+2).
      const gen exponent=shifted(hi,slope,delta+(a==1 ? 2 : 1));
      // When u(0)=0 the two coefficients are exact opposites. Factor
      // them once to keep the longer scaled exponent within the card.
      if (slope!=1 && a==1 && zero(u0.num)){
        // u(1) = c0*(r0-r1). Their difference cannot be zero:
        // the discriminant 1+4*b is odd. Keep a single denominator.
        number difference=t[1].base;
        negate(difference);
        if (!add(difference,t[0].base) || zero(difference.num)) return false;
        const gen left=symb_pow(write(t[0].base,contextptr),exponent);
        const gen right=symb_pow(write(t[1].base,contextptr),exponent);
        upper=rdiv(second*(left-right),write(difference,contextptr),contextptr);
      } else for (int i=0;i<2;++i){
        number w=t[i].coeff;
        if (a!=1){
          number shift;
          if (!literal(shift,1-a) || !add(shift,t[i].base) || !multiply(w,shift)) return false;
        }
        const gen r=write(t[i].base,contextptr);
        upper=upper+write(w,contextptr)*(slope==1 ? pow(r,exponent,contextptr) :
                                                    symb_pow(r,exponent));
      }
    }
    out=rdiv(upper-nth(a,b,v0,v1,lo),gen(den),contextptr);
    return true;
  }

  bool single(const gen &hi,int lo,gen &out,GIAC_CONTEXT,int delta,int slope){
    const number &q=t[0].base;
    if (!small(q) || !rational(t[0].coeff)) return false;
    const bool symbolic=hi.type==_IDNT;
    // Nonzero rational q: k=-j maps [lo,hi] to [-hi,-lo] in 1/q.
    const int k=lo<0 ? 1-lo : symbolic ? lo : hi.val+1;
    if (!q.num.v[0] || !bounded(k,giacmax(absint(q.num.v[0]),q.den),budget)) return false;
    const gen r=lo<0 ? rdiv(gen(q.den),gen(q.num.v[0]),contextptr) : write(q,contextptr);
    const gen coeff=write(t[0].coeff,contextptr);
    if (is_one(r))
      out=coeff*((delta || slope!=1) ? shifted(hi,slope,delta+1-lo) : hi+1-lo);
    else {
      // Leave symbolic negative bases to Giac's branch conventions.
      if (symbolic && q.num.v[0]<0) return false;
      gen upper=(delta || slope!=1) ? symb_pow(r,shifted(hi,slope,delta+1)) :
                                      pow(r,lo<0 ? gen(k) : hi+1,contextptr);
      gen lower=pow(r,gen(lo<0 ? -hi.val : lo),contextptr);
      if ((!symbolic && upper.type==_SYMB) || lower.type==_SYMB) return false;
      out=coeff*rdiv(upper-lower,r-1,contextptr);
    }
    return true;
  }

  bool sum(const gen &f,const gen &x,int lo,const gen &hi,gen &out,GIAC_CONTEXT,
           bool numeric=false,int delta=0,int slope=1){
    if (lo<0 && (lo< -4095 || hi.type!=_INT_ || hi.subtype || hi.val<lo || hi.val>0))
      return false;
    signedRange=lo<0;
    // In a numeric request leave room for rational seeds and products
    // of two endpoint denominators before the one final conversion.
    budget=signedRange && numeric ? 384 : 4096;
    bool wrap=false;
    const gen *expr=body(f,wrap,contextptr);
    if (!expr || !literal(offset,0)) return false;
    size=0;
    // Recognise a common exact multiplier around the entire sum, even
    // when CopyR/re-entry reorders the factors. Never distribute a power
    // depending on the index as if it were a constant.
    number scale;
    if (!literal(scale,1)) return false;
    if (expr->is_symb_of_sommet(at_prod) && expr->_SYMBptr->feuille.type==_VECT){
      const vecteur &v=*expr->_SYMBptr->feuille._VECTptr;
      const gen *sum=0;
      for (const gen &p:v){
        if (p.is_symb_of_sommet(at_plus)){
          if (sum) return false;
          sum=&p;
        }
      }
      if (sum){
        for (const gen &p:v){
          if (&p==sum) continue;
          number k;
          if (!read(p,k) || !multiply(scale,k)) return false;
        }
        expr=sum;
      }
    } else if (expr->is_symb_of_sommet(at_division) && expr->_SYMBptr->feuille.type==_VECT){
      const vecteur &v=*expr->_SYMBptr->feuille._VECTptr;
      if (v.size()!=2 || !read(v[1],scale) || !invert(scale,stopped)) return false;
      expr=&v[0];
    }
    if (expr->is_symb_of_sommet(at_plus)){
      const gen &args=expr->_SYMBptr->feuille;
      if (args.type!=_VECT || args._VECTptr->size()>4) return false;
      for (const gen &arg:*args._VECTptr)
        if (!append(arg,x)) return false;
    } else if (!append(*expr,x)) return false;
    if (!size || !multiply(offset,scale) || !rational(offset)) return false;
    for (unsigned i=0;i<size;++i)
      if (!multiply(t[i].coeff,scale)) return false;
    if (!(size==2 ? pair(hi,lo,out,contextptr,delta,slope) :
                    single(hi,lo,out,contextptr,delta,slope))) return false;
    if (!zero(offset.num))
      out=out+write(offset,contextptr)*((delta || slope!=1) ? shifted(hi,slope,delta+1-lo) : hi+1-lo);
    if (wrap) out=makevecteur(out);
    return true;
  }
};

static __attribute__((noinline)) bool hpGeometricSum(const gen &f,const gen &x,int lo,
                                                     const gen &hi,gen &out,GIAC_CONTEXT,int delta=0,int slope=1){
  if ((delta || slope!=1) && (hi.type!=_IDNT || delta< -32 || delta>32 || slope<1 || slope>16))
    return false;
  if (lo<0 || lo>4096 || (hi.type!=_IDNT && (hi.type!=_INT_ || hi.subtype ||
      hi.val<lo || hi.val>=4096)) || (hi.type==_IDNT && (hi==x || hi.subtype))) return false;
  hp_series work;
  return work.sum(f,x,lo,hi,out,contextptr,false,delta,slope);
}

} // namespace giac
