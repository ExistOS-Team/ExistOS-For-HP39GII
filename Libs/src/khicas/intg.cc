// -*- mode:C++ ; compile-command: "g++ -I.. -g -c intg.cc -fno-strict-aliasing -DGIAC_GENERIC_CONSTANTS -DHAVE_CONFIG_H -DIN_GIAC " -*-
#include "giacPCH.h"
// #define LOGINT

/*
 *  Copyright (C) 2000,2014 B. Parisse, Institut Fourier, 38402 St Martin d'Heres
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation; either version 3 of the License, or
 *  (at your option) any later version.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
using namespace std;
#include <stdexcept>
#include "vector.h"
#include <cmath>
#include <cstdlib>
#include <limits>
#include "sym2poly.h"
#include "usual.h"
#include "intg.h"
#include "subst.h"
#include "derive.h"
#include "lin.h"
#include "vecteur.h"
#include "gausspol.h"
#include "plot.h"
#include "prog.h"
#include "modpoly.h"
#include "series.h"
#include "tex.h"
#include "ifactor.h"
#include "risch.h"
#include "solve.h"
#include "intgab.h"
#include "moyal.h"
#include "maple.h"
#include "rpn.h"
#include "modpoly.h"
#include "giacintl.h"
#ifdef HP39
#include "CalcDefaultEpsilon.h"
#include "hp_series.h"
#include "hp_sqrt_sum.h"
#include "hp_dec_stream.h"
#include "hp_log_sum.h"
#include "hp_harmonic.h"
#include "hp_reciprocal.h"
#include "hp_prefix90.h"
#endif
#ifdef HAVE_CONFIG_H
#include "config.h"
#endif
#ifdef HAVE_LIBGSL
#include <gsl/gsl_math.h>
#include <gsl/gsl_sf_gamma.h>
#include <gsl/gsl_sf_psi.h>
#include <gsl/gsl_sf_zeta.h>
#include <gsl/gsl_odeiv.h>
#include <gsl/gsl_errno.h>
#endif

#if defined HAVE_LIBBERNMM && !defined BF2GMP_H
#include <bern_rat.h>
#endif

#ifndef NO_NAMESPACE_GIAC
namespace giac {
#endif // ndef NO_NAMESPACE_GIAC

  // Two independent conditions gate a step display. With steps switched
  // off, gprintf would discard the entire payload, but eager construction
  // can compute an extra primitive, two linearizations or square-free
  // decomposition just to print it. Keep all actual math and all explicit
  // step calls; restrict this change to ordinary HP39 sessions.
  static inline bool integral_trace_enabled(int mode,GIAC_CONTEXT) {
    if (mode & 2) return false;
#ifdef HP39
    if (contextptr && !debug_infolevel && !step_infolevel(contextptr))
      return false;
#else
    (void)contextptr;
#endif
    return true;
  }

  // Left redimension p to degree n, i.e. size n+1
  void lrdm(modpoly & p,int n){
    int s=int(p.size());
    if (n+1>s)
      p=mergevecteur(vecteur(n+1-s),p);
  }

  struct pf1 {
    vecteur num;
    vecteur den;
    vecteur fact;
    int mult; // den=cste*fact^mult
    pf1():num(0),den(makevecteur(1)),fact(makevecteur(1)),mult(1) {}
    pf1(const pf1 & a) : num(a.num),  den(a.den), fact(a.fact),mult(a.mult) {}
    pf1(const vecteur &n, const vecteur & d, const vecteur & f,int m) : num(n), den(d), fact(f), mult(m) {};
    pf1(const polynome & n,const polynome & d,const polynome & f,int m): num(polynome2poly1(n,1)),den(polynome2poly1(d,1)),fact(polynome2poly1(f,1)),mult(m) {}
  };

  gen complex_subst(const gen & e,const vecteur & substin,const vecteur & substout,GIAC_CONTEXT){
    bool save_complex_mode=complex_mode(contextptr);
    complex_mode(true,contextptr);
    bool save_eval_abs=eval_abs(contextptr);
    eval_abs(false,contextptr);
    gen res=simplifier(eval(subst(e,substin,substout,false,contextptr),1,contextptr),contextptr); 
    // eval is used since after subst * are not flattened
    complex_mode(save_complex_mode,contextptr);
    eval_abs(save_eval_abs,contextptr);
    return res;
  }

  gen complex_subst(const gen & e,const gen & x,const gen & newx,GIAC_CONTEXT){
    bool save_complex_mode=complex_mode(contextptr);
    complex_mode(true,contextptr);
    bool save_eval_abs=eval_abs(contextptr);
    eval_abs(false,contextptr);
    gen res=subst(e,x,newx,false,contextptr);
    eval_abs(save_eval_abs,contextptr);
    // avoid rewrite of fractional powers
    vecteur v=lop(newx,at_pow);
    int i=0;
    for (;i<v.size();++i){
      gen tmp=v[i];
      if (tmp.is_symb_of_sommet(at_pow)){
	tmp=tmp._SYMBptr->feuille;
	if (tmp.type==_VECT && tmp._VECTptr->size()==2){
	  tmp=tmp._VECTptr->back();
	  if (tmp.type==_FRAC && tmp._FRACptr->den.type==_INT_ ){
	    tmp=tmp._FRACptr->den;
	    if (tmp.val % 2==1)
	      break;
	  }
	}
      }
    }				 
    complex_mode(save_complex_mode,contextptr);
    if (i==v.size()) 
      res=eval(res,1,contextptr);
    return res;
  }

  static bool has_nop_var(const vecteur & v){
    const_iterateur it=v.begin(),itend=v.end();
    for (;it!=itend;++it){
      if (contains(*it,at_nop))
	return true;
    }
    return false;
  }

  static gen nop_inv(const gen & e,GIAC_CONTEXT){
    return symbolic(at_nop,gen(symbolic(at_inv,e)));
  }
  static gen nop_pow(const gen & e,GIAC_CONTEXT){
    if ( (e.type!=_VECT) || (e._VECTptr->size()!=2))
      return symbolic(at_pow,e);
    if ( (e._VECTptr->back().type!=_INT_) || (e._VECTptr->back().val>=0) || ( (e._VECTptr->front().type==_SYMB) && (e._VECTptr->front()._SYMBptr->sommet==at_exp) ) )
      return symbolic(at_pow,change_subtype(e,_SEQ__VECT));
    return nop_inv(symbolic(at_pow,gen(makevecteur(e._VECTptr->front(),-e._VECTptr->back()),_SEQ__VECT)),contextptr);
  }

  static gen sin_over_cos(const gen & e,GIAC_CONTEXT){
    return rdiv(symb_sin(e),symb_cos(e),contextptr);
  }
  const gen_op_context invpowtan2_tab[]={nop_inv,nop_pow,sin_over_cos,0};
  // remove nop if nop() does not contain x
  gen remove_nop(const gen & g,const gen & x,GIAC_CONTEXT){
    if (g.type==_VECT){
      vecteur res(*g._VECTptr);
      iterateur it=res.begin(),itend=res.end();
      for (;it!=itend;++it){
	*it=remove_nop(*it,x,contextptr);
      }
      return gen(res,g.subtype);
    }
    if (g.type!=_SYMB)
      return g;
    if (g._SYMBptr->sommet!=at_nop)
      return symbolic(g._SYMBptr->sommet,remove_nop(g._SYMBptr->feuille,x,contextptr));
    if (is_zero(derive(g._SYMBptr->feuille,x,contextptr)))
      return g._SYMBptr->feuille;
    else
      return g;
  }
  vecteur lvarxwithinv(const gen &e,const gen & x,GIAC_CONTEXT){
    gen ee=subst(e,invpowtan_tab,invpowtan2_tab,false,contextptr);
    ee=remove_nop(ee,x,contextptr);
    vecteur v(lvarx(ee,x));
    return v; // to remove nop do a return *(eval(v)._VECTptr);
  }

  bool is_constant_wrt(const gen & e,const gen & x,GIAC_CONTEXT){
    if (e.type==_VECT){
      const_iterateur it=e._VECTptr->begin(),itend=e._VECTptr->end();
      for (;it!=itend;++it){
	if (!is_constant_wrt(*it,x,contextptr))
	  return false;
      }
      return true;
    }
    if (e==x)
      return false;
    if (e.type!=_SYMB)
      return true;
    return is_exactly_zero(derive(e,x,contextptr)); 
  }

  // return true if e=a*x+b
  bool is_linear_wrt(const gen & e,const gen &x,gen & a,gen & b,GIAC_CONTEXT){
    a=derive(e,x,contextptr);
    if (is_undef(a) || !is_constant_wrt(a,x,contextptr))
      return false;
    if (x*a==e)
      b=0;
    else
      b=ratnormal(e-a*x,contextptr);
    return lvarx(b,x).empty();
  }

  // return true if e=a*x+b
  bool is_quadratic_wrt(const gen & e,const gen &x,gen & a,gen & b,gen & c,GIAC_CONTEXT){
    gen tmp=derive(e,x,contextptr);
    if (is_undef(tmp) || !is_linear_wrt(tmp,x,a,b,contextptr))
      return false;
    a=ratnormal(rdiv(a,plus_two,contextptr),contextptr);
    c=ratnormal(e-a*x*x-b*x,contextptr);
    return true;
  }

  void decompose_plus(const vecteur & arg,const gen & x,vecteur & non_constant,gen & plus_constant,GIAC_CONTEXT){
    non_constant.clear();
    plus_constant=zero;
    const_iterateur it=arg.begin(),itend=arg.end();
    for (;it!=itend;++it){
      if (is_constant_wrt(*it,x,contextptr))
	plus_constant=plus_constant+(*it);
      else
	non_constant.push_back(*it);
    }
    // if (contains(plus_constant,x)) plus_constant=ratnormal(plus_constant,contextptr);
  }

  void decompose_prod(const vecteur & arg,const gen & x,vecteur & non_constant,gen & prod_constant,bool signcst,GIAC_CONTEXT){
    non_constant.clear();
    prod_constant=plus_one;
    const_iterateur it=arg.begin(),itend=arg.end();
    for (;it!=itend;++it){
      gen tst=*it;
      if (!signcst && it->is_symb_of_sommet(at_sign))
	tst=it->_SYMBptr->feuille;
      if (is_constant_wrt(tst,x,contextptr))
	prod_constant=prod_constant*(*it);
      else
	non_constant.push_back(*it);
    }
    // if (contains(prod_constant,x)) prod_constant=ratnormal(prod_constant,contextptr);
  }

  gen extract_cst(gen & u,const gen & x,GIAC_CONTEXT){
    if (!u.is_symb_of_sommet(at_prod) || u._SYMBptr->feuille.type!=_VECT)
      return 1;
    vecteur non_constant; gen prod_constant=1;
    decompose_prod(*u._SYMBptr->feuille._VECTptr,x,non_constant,prod_constant,false,contextptr);
    if (non_constant.size()==0)
      u=1;
    if (non_constant.size()==1)
      u=non_constant.front();
    if (non_constant.size()>1)
      u=symbolic(at_prod,gen(non_constant,_SEQ__VECT));
    return prod_constant;
  }

  // applies linearity of f. + & neg are distributed as well as * with respect
  // to terms that are constant w.r.t. x
  // e is assumed to be a scalar
  gen linear_apply(const gen & e,const gen & x,gen & remains, int intmode,GIAC_CONTEXT, gen (* f)(const gen &,const gen &,gen &,int,const context *)){
    if (is_constant_wrt(e,x,contextptr) || (e==x) )
      return f(e,x,remains,intmode,contextptr);
    // e must be of type _SYMB
    if (e.type==_VECT){
      vecteur v(*e._VECTptr);
      vecteur r(v.size());
      for (unsigned i=0;i<v.size();++i){
	v[i]=linear_apply(v[i],x,r[i],intmode,contextptr,f);
      }
      remains=r;
      return gen(v,e.subtype);
    }
    if (e.type!=_SYMB) return gensizeerr(gettext("in linear_apply"));
    unary_function_ptr u(e._SYMBptr->sommet);
    gen arg(e._SYMBptr->feuille);
    gen res;
    if (u==at_neg){
      res=-linear_apply(arg,x,remains,intmode,contextptr,f);
      remains=-remains;
      return res;
    } // end at_neg
    if (u==at_plus){
      if (arg.type!=_VECT)
	return linear_apply(arg,x,remains,intmode,contextptr,f);
      const_iterateur it=arg._VECTptr->begin(),itend=arg._VECTptr->end();
      for (gen tmp;it!=itend;++it){
	res = res + linear_apply(*it,x,tmp,intmode,contextptr,f);
	remains =remains + tmp;
      }
      return res;
    } // end at_plus
    if (u==at_prod){
      if (arg.type!=_VECT)
	return linear_apply(arg,x,remains,intmode,contextptr,f);
      // find all constant terms in the product
      vecteur non_constant;
      gen prod_constant;
      decompose_prod(*arg._VECTptr,x,non_constant,prod_constant,false,contextptr);
      if (non_constant.empty()) return gensizeerr(gettext("in linear_apply 2")); // otherwise the product would be constant
      if (non_constant.size()==1)
	res = linear_apply(non_constant.front(),x,remains,intmode,contextptr,f);
      else
	res = f(symbolic(at_prod,gen(non_constant,_SEQ__VECT)),x,remains,intmode,contextptr);
      remains = prod_constant * remains;
      return prod_constant * res;
    } // end at_prod
    return f(e,x,remains,intmode,contextptr);
  }

  gen lnabs(const gen & x,GIAC_CONTEXT){
    bool _lnabs=do_lnabs(contextptr);
    if (!complex_mode(contextptr) && _lnabs && !has_i(x))
      return ln(abs(x,contextptr),contextptr);
    else
      return ln(x,contextptr);
  }

  gen lnabs2(const gen & x,const gen & xvar,GIAC_CONTEXT){
    if (xvar.type!=_IDNT)
      return lnabs(x,contextptr);
    bool _lnabs=do_lnabs(contextptr);
    if (!complex_mode(contextptr) && _lnabs && !has_i(x)){
      return symbolic(at_ln,symbolic(at_abs,x));
    }
    else {
      if (is_positive(-x,contextptr))
	return symbolic(at_ln,-x);
      return symbolic(at_ln,x);
    }
  }

  static gen normal_norootof(const gen & g,GIAC_CONTEXT){
    gen res=normal(g,contextptr);
    if (!lop(res,at_rootof).empty())
      res=ratnormal(normalize_sqrt(g,contextptr),contextptr);
    return res;
  }

  // eval N at X=e with e=x*exp(i*dephasage*pi/n) and returns N*ln(X-e)+conj
  // A radius produced from exact rational data can itself be a
  // positive radical or a product of positive factors. Check only
  // this small literal grammar; never ask assumptions or evaluate it.
  static bool hpPositiveRadius(const gen &g,unsigned depth){
    if (!depth) return false;
    if (g.type==_INT_) return !g.subtype && g.val>0;
    if (g.type==_FRAC)
      return g._FRACptr->num.type==_INT_ && g._FRACptr->num.val>0 &&
             g._FRACptr->den.type==_INT_ && g._FRACptr->den.val>0;
    if (g.type!=_SYMB) return false;
    const gen &u=g._SYMBptr->feuille;
    if (g.is_symb_of_sommet(at_inv) || g.is_symb_of_sommet(at_sqrt))
      return hpPositiveRadius(u,depth-1);
    if (u.type!=_VECT || u.subtype!=_SEQ__VECT || u._VECTptr->size()!=2) return false;
    const vecteur &z=*u._VECTptr;
    if (g.is_symb_of_sommet(at_prod))
      return hpPositiveRadius(z.front(),depth-1) && hpPositiveRadius(z.back(),depth-1);
    return g.is_symb_of_sommet(at_pow) && z.back().type==_FRAC &&
           hpPositiveRadius(z.back(),depth-1) && hpPositiveRadius(z.front(),depth-1);
  }
  static gen substconj_(const gen & N,const gen & X,const gen & x,const gen & dephasage_,bool residue_only,GIAC_CONTEXT,bool real_phase=false){
    int mode=angle_mode(contextptr);
    gen pi=cst_pi;
    gen dephasage(dephasage_);
    if (mode==1){
      dephasage=ratnormal(gen(180)/cst_pi*dephasage,contextptr);
      pi=180;
    }
    if (mode==2){
      dephasage=ratnormal(gen(200)/cst_pi*dephasage,contextptr);
      pi=200;
    }
    gen c=cos(dephasage,contextptr);
    gen s=sin(dephasage,contextptr);
    if (c.is_symb_of_sommet(at_cos) && c._SYMBptr->feuille==dephasage){
      gen c2=cos(ratnormal(2*dephasage,contextptr),contextptr);
      if (!c2.is_symb_of_sommet(at_cos)){
	c=sign(c,contextptr)*sqrt((1+c2)/2,contextptr);
	s=sign(s,contextptr)*sqrt((1-c2)/2,contextptr);
      }
    }
    gen e=x*(c+cst_i*s);
    gen b=subst(N,X,e,false,contextptr),rb,ib;
    reim(b,rb,ib,contextptr);
    gen N2=normal_norootof(-2*ib,contextptr); // same
    if (residue_only)
      return N2*sign(s*x,contextptr);
    gen res=normal_norootof(rb,contextptr)*symbolic(at_ln,pow(X,2)+ratnormal(-2*c*x,contextptr)*X+x.squarenorm(contextptr)); 
    // A real root pair at a rational multiple of pi. The derivative
    // of atan in mode K carries K/pi, so the primitive needs pi/K.
    // Preserve mixed phases, symbolic radii and tan substitutions.
    const bool radians = real_phase && X.type==_IDNT && hpPositiveRadius(x,5);
    gen atanterm=(radians?cst_pi/pi:pi/cst_pi)*symbolic(at_atan,(X-c*x)/(s*x));
    if (X.is_symb_of_sommet(at_tan))
      atanterm += pi*sign(s*x,contextptr)*symbolic(at_floor,X._SYMBptr->feuille/pi+plus_one_half);
    res=res+N2*atanterm;
    return res;
  }

  static gen substconj(const gen & N,const gen & X,const gen & x,const gen & dephasage,bool residue_only,GIAC_CONTEXT,bool real_phase=false){
    if (has_i(N)){
      gen Nr,Ni;
      reim(N,Nr,Ni,contextptr);
      return substconj_(Nr,X,x,dephasage,residue_only,contextptr)+cst_i*substconj_(Ni,X,x,dephasage,residue_only,contextptr);
    }
    return substconj_(N,X,x,dephasage,residue_only,contextptr,real_phase);
  }

  gen surd(const gen & c,int n,GIAC_CONTEXT){
    if (is_exactly_zero(c))
      return c;
    if (n%2 && is_positive(-c,contextptr)){
      if (c.type==_FLOAT_)
	return -exp(ln(-c,contextptr)/n,contextptr);
      return -pow(-c,inv(n,contextptr),contextptr);
    }
    else {
      if (c.type==_FLOAT_)
	return exp(ln(c,contextptr)/n,contextptr);
      return pow(c,inv(n,contextptr),contextptr);
    }
  }

  gen _surd(const gen & args,GIAC_CONTEXT){
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type!=_VECT || args._VECTptr->size()!=2)
      return gensizeerr(contextptr);
    gen a=args._VECTptr->front(),aa,b=args._VECTptr->back(),c;
    if (a.is_symb_of_sommet(at_abs) || a.is_symb_of_sommet(at_exp))
      return pow(a,inv(b,contextptr),contextptr);
    if (is_equal(a)){
      gen a0=a._SYMBptr->feuille[0],a1=a._SYMBptr->feuille[1];
      return symbolic(at_equal,makesequence(_surd(makesequence(a0,b),contextptr),_surd(makesequence(a1,b),contextptr)));
    }
    if (is_undef(a)) return a;
    if (is_undef(b)) return b;
    if (is_inf(b)){
      if (is_inf(a) || is_zero(a))
	return undef;
      return 1;
    }
    if (is_zero(b))
      return undef;
    if (is_inf(a))
      return pow(a,inv(b,contextptr),contextptr);
    c=_floor(b,contextptr);
    if (c.type==_FLOAT_)
      c=get_int(c._FLOAT_val);
    if (!has_evalf(a,aa,1,contextptr)){
      if (c.type==_INT_ && c==b && (c.val %2 ==0 || (a.is_symb_of_sommet(at_pow) && a._SYMBptr->feuille[1].type==_INT_ && a._SYMBptr->feuille[1].val % c.val==0)) )
	return pow(a,inv(c,contextptr),contextptr);	
      return symbolic(at_NTHROOT,gen(makevecteur(b,a),_SEQ__VECT));
    }
    if (c.type==_INT_ && c==b)
      return surd(a,c.val,contextptr);
    else
      return pow(a,inv(b,contextptr),contextptr);
  }
  static const char _surd_s []="surd";
  static define_unary_function_eval (__surd,&_surd,_surd_s);
  define_unary_function_ptr5( at_surd ,alias_at_surd,&__surd,0,true);

  static gen makelnatan(const gen & N,const gen & X,const gen & c0,int n,bool residue_only,GIAC_CONTEXT,bool real_phase=false){
    gen c(c0),res(0);
    if (n%2){
      if (is_positive(-c,contextptr))
	c=-pow(-c,inv(n,contextptr),contextptr);
      else
	c=pow(c,inv(n,contextptr),contextptr);
      if (!residue_only)
	res += subst(N,X,c,false,contextptr)*lnabs(X-c,contextptr);
      for (int i=1;i<=n/2;++i)
	res += substconj(N,X,c,gen(2*i)/n*cst_pi,residue_only,contextptr,real_phase);
      return res;
    }
    if (is_positive(c,contextptr) ){
      if (n==2) 
	c=sqrt(c,contextptr);
      else
	c=pow(c,inv(n,contextptr),contextptr);
      if (!residue_only)
	res += normal_norootof(subst(N,X,c,false,contextptr),contextptr)*lnabs2(X-c,X,contextptr)+normal_norootof(subst(N,X,-c,false,contextptr),contextptr)*lnabs2(X+c,X,contextptr);
      for (int i=1;i<n/2;++i)
	res += substconj(N,X,c,gen(2*i)/n*cst_pi,residue_only,contextptr,real_phase);
    }
    else {
      if (n==2) 
	c=sqrt(-c,contextptr);
      else
	c=pow(-c,inv(n,contextptr),contextptr);
      for (int i=0;i<n/2;++i)
	res += substconj(N,X,c,gen(2*i+1)/n*cst_pi,residue_only,contextptr,real_phase);
    }
    return res;
  }

  gen symb_atan(const polynome & d_,const polynome & a_,const vecteur & l,GIAC_CONTEXT){
    polynome d(d_),a(a_);
    simplify(d,a);
    if (a.coord.empty())
      return 0;
    gen D=r2e(d,l,contextptr);
    if (is_positive(-D*a.coord.front().value,contextptr))
      return -symb_atan(r2e(-a,l,contextptr)/D);
    return symb_atan(r2e(a,l,contextptr)/D);
  }

  // im(ln(a+i*b)), a and b polynomials rewritten as sum of atan without denominators
  // im(ln(a+i*b)+ln(u-i*v))=im(ln(a*u+b*v)+i(b*u-a*v))
  gen ln2sumatan(const polynome & a,const polynome & b,const vecteur & l,GIAC_CONTEXT){
    if (a.lexsorted_degree()>b.lexsorted_degree())
      return -ln2sumatan(b,a,l,contextptr);
    polynome u,v,d;
    egcd(a,b,u,v,d);
    if (v.coord.empty()){ // a divides b
      return symb_atan(a,b,l,contextptr);
    }
    gen tmp=-ln2sumatan(v,u,l,contextptr);
    tmp += symb_atan(d,b*u-a*v,l,contextptr);
    return tmp;
  }
  gen ln2sumatan(const gen & a,const gen & b,const vecteur & l,GIAC_CONTEXT){
    //return symb_atan(b/a);
    gen A=e2r(a,l,contextptr),An,Ad;
    gen B=e2r(b,l,contextptr),Bn,Bd;
    fxnd(A,An,Ad);
    fxnd(B,Bn,Bd);
    An=Bd*An;
    Bn=Ad*Bn;
    if (An.type==_POLY && Bn.type==_POLY)
      return ln2sumatan(*An._POLYptr,*Bn._POLYptr,l,contextptr);
    if (Bn.type!=_POLY)
      return -symb_atan(a/b);
    return symb_atan(b/a);
  }

  static bool integrate_rothstein_trager(const polynome & num,const vecteur & v,const vecteur & l,const gen & X,gen & res,int intmode,GIAC_CONTEXT){
    // Improve: csolve for resultant(num-t*v',v)
    // Example a:=diff(atan((x^2-2x)/(x-1))); b:=int(a);
    // v=[1,-4,5,-2,1], roots for resultant +/-i/2
    // sum t*ln(gcd(n-t*d',d))
    // if t is complex and v real
    // t*ln()+conjugate=re(t)*ln(|gcd|^2)-im(t)*atan(im(gcd)/re(gcd))
    gen N=r2e(num,l,contextptr);
    vecteur Nv(lvar(N));
    if (1 || Nv==vecteur(1,X)){ // [commented: do it for univariate only]
      gen D=r2e(poly12polynome(v,1),l,contextptr),resadd;
#if 0
      gen Dprime=r2e(poly12polynome(derivative(v),1),l,contextptr);
      gen Dc=1;
#else
      gen Dc=_content(makesequence(D,X),contextptr);
      D=_quo(makesequence(D,Dc,X),contextptr);
      gen Dprime=derive(D,X,contextptr);
#endif
      int Ddeg=v.size()-1;
      gen tres(identificateur("tresultant"));
      gen R=_resultant(makesequence(N-tres*Dprime,D,X),contextptr);
      gen Rprime=derive(R,tres,contextptr);
      R=_quo(makesequence(R,gcd(R,Rprime,contextptr),tres),contextptr);
      gen Rdeg=_degree(makesequence(R,tres),contextptr);
      if (Rdeg.type==_INT_ && Rdeg.val==Ddeg){
	// it's easier to extract the roots of D
	gen racines=solve(D,X,1,contextptr);
	if (!has_i(racines) && racines.type==_VECT && racines._VECTptr->size()==Ddeg){
	  // apply sum_racines N/D'(racine)*log(x-racine)
	  gen ND=N/Dprime;
	  for (int i=0;i<Ddeg;++i){
	    gen racine=racines[i];
	    //if (has_op(normal(racine,contextptr),*at_rootof)) return false;
	    gen coeff=subst(ND,X,racine,false,contextptr);
	    resadd += coeff*symb_ln(X-racine);
	  }
	  res += resadd/Dc;
	  return true;
	}
      } // end Rdeg==Ddeg
      gen Rt=solve(R,tres,1,contextptr); // _cSolve(makesequence(R,tres),contextptr);
      if (Rdeg.type==_INT_ && Rt.type==_VECT && Rt._VECTptr->size()==Rdeg.val){
	vecteur w=*Rt._VECTptr;
	bool reel=vect_is_real(v,contextptr);
	if (!has_num_coeff(w)){
	  for (size_t wi=0;wi<w.size();++wi){
	    gen racine=w[wi],racinen=normal(racine,contextptr);
	    if (has_op(racinen,*at_rootof))
	      return false;
	    gen G;
#ifndef NO_STDEXCEPT
	    try {
#endif
	      G=_numer(gcd(N-racine*Dprime,D,contextptr),contextptr);
#ifndef NO_STDEXCEPT
	    }
	    catch (std::runtime_error & err){
	      return false;
	    }
#endif
	    if (reel){
	      gen racr,raci;
	      reim(racine,racr,raci,contextptr);
	      if (is_zero(raci,contextptr))
		resadd += racine*symb_ln(symb_abs(G));
	      else {
		// search conjugate
		size_t wj=wi+1; gen cwi=conj(w[wi],contextptr);
		for (;wj<w.size();++wj){
		  if (is_zero(ratnormal(cwi-w[wj],contextptr)))
		    break;
		}
		if (wj<w.size()){
		  gen gcdr,gcdi;
		  reim(G,gcdr,gcdi,contextptr);
		  resadd += racr*symb_ln(gcdr*gcdr+gcdi*gcdi)-2*raci*ln2sumatan(gcdr,gcdi,l,contextptr);
		  w.erase(w.begin()+wj);
		}
		else
		  resadd += racine*symb_ln(G);
	      }
	    }
	    else {
	      resadd += racine*symb_ln(G);
	    }
	  }
	  res += resadd/Dc;
	  return true;
	}
      }
    }
    return false;
  }

  // Private intmode opt-in; bits 0..3 are already in use.
  static const int REAL_PRIMITIVE_PHASE = 1 << 4;

  // integration of cyclotomic-type denominators
  static bool integrate_deno_length_2(const polynome & num,const vecteur & v,const vecteur & l,const vecteur & lprime,gen & res,bool residue_only,int intmode,GIAC_CONTEXT){
    if (v.size()<2)
      return false;
    const_iterateur it=v.begin()+1,itend=v.end()-1;
    for (;it!=itend;++it){
      if (!is_zero(*it))
	break;
    }
    int n=int(v.size())-1,d=int(it-v.begin()),deg;
    gen X=l.front();
    if (X.type==_VECT)
      X=X._VECTptr->front();
    gen a=r2e(v.front(),lprime,contextptr);
    gen b=r2e(v.back(),lprime,contextptr);
    // check for deno of type a*x^2n + A*x^n + b
    // FIXME: improve some simplifications of sin/cos(asin()/k) and remove test d==2
    if (d==2 && 2*d==n){
      ++it;
      for (;it!=itend;++it){
	if (!is_zero(*it))
	  break;
      }
      if (it==itend){ // ok!
	gen c=b;
	b=r2e(v[d],lprime,contextptr);
	gen delta=b*b-4*a*c;
	if (is_zero(delta)) // if (is_positive(-delta,contextptr)) 
	  return false;
	if ( (intmode &2)==0)
	  gprintf(step_ratfrac,gettext("Integration of a rational fraction with denominator %gen\nroots are obtained by solving the 2nd order equation %gen=0 then extracting nth-roots"),makevecteur(a*symb_pow(vx_var,2*n)+b*symb_pow(vx_var,n)+c,a*symb_pow(vx_var,2)+b*vx_var+c),contextptr);
	// int(num/(a*X^2d+b*X^d+c),X) = 
	// sum(x=rootof(deno),num*x/(+/-d*sqrt(delta))*ln(X-x))
	gen sqrtdelta=sqrt(delta,contextptr);
	gen c1=(-b-sqrtdelta)/2/a;
	gen c2=(-b+sqrtdelta)/2/a;
	gen N=r2e(num,l,contextptr)*X/d/sqrtdelta;
	if (is_zero(im(a,contextptr)) && is_zero(im(b,contextptr)) && is_zero(im(c,contextptr))){
	  if (!is_positive(-delta,contextptr)){
	    res += makelnatan(N/c2,X,c2,d,residue_only,contextptr);
	    res -= makelnatan(N/c1,X,c1,d,residue_only,contextptr);
	    return true;
	  }
	  else {
	    gen module=sqrt(c/a,contextptr);
	    gen argument=acos(normal(-b/a/2/module,contextptr),contextptr);
	    // roots are module^(1/d)*exp(i*argument/d)*exp(2*i*pi*k/d)
	    // for k=0..d-1 and conjugates
	    gen moduled=pow(c/a,inv(n,contextptr),contextptr);
	    for (int i=0;i<d;++i)
	      res += substconj_(N/c2,X,moduled,(argument+2*i*cst_pi)/d,residue_only,contextptr);
	  }
	  return true;
	}
	if (residue_only)
	  return true;
	gen c1s=surd(c1,d,contextptr);
	gen c2s=surd(c2,d,contextptr);
	for (int i=0;i<d;++i){
	  gen x=c1s*exp((2*i*cst_i*cst_pi)/d,contextptr);
	  res -= normal(subst(N,X,x,false,contextptr)/c1,contextptr)*ln(X-x,contextptr);
	  x=c2s*exp((2*i*cst_i*cst_pi)/d,contextptr);
	  res += normal(subst(N,X,x,false,contextptr)/c2,contextptr)*ln(X-x,contextptr);
	}
	return true;
      }
    } // end if d==2 and n==2d
    gen c=normal(-b/a,contextptr);
    if (n%d)
      return residue_only?false:integrate_rothstein_trager(num,v,l,X,res,intmode,contextptr);
    if (d!=n){ 
      // rescale and check cyclotomic
      gen tw=v.back()/pow(*it/v.front(),n/d);
      if (tw.type!=_INT_ && tw.type!=_POLY)
	return residue_only?false:integrate_rothstein_trager(num,v,l,X,res,intmode,contextptr);
      tw=r2e(v/v.front(),lprime,contextptr);
      if (tw.type!=_VECT)
	return residue_only?false:integrate_rothstein_trager(num,v,l,X,res,intmode,contextptr);
      vecteur w=*tw._VECTptr;
      vecteur w_copy=w;
      c=pow(r2e(*it/v.front(),lprime,contextptr),inv(d,contextptr),contextptr);
      iterateur jt=w.begin()+1,jtend=w.end();
      for (int k=1;jt!=jtend;++jt,++k){
	*jt=normal(*jt * pow(c,-k),contextptr);
	if (jt->type!=_INT_ && jt->type!=_POLY)
	  break;
      }
      deg=is_cyclotomic(w,epsilon(contextptr));
      if (!deg){
	w=w_copy;
	c=pow(r2e(-*it/v.front(),lprime,contextptr),inv(d,contextptr),contextptr);
	jt=w.begin()+1,jtend=w.end();
	for (int k=1;jt!=jtend;++jt,++k){
	  *jt=normal(*jt * pow(c,-k),contextptr);
	  if (jt->type!=_INT_ && jt->type!=_POLY)
	    break;
	}
	deg=is_cyclotomic(w,epsilon(contextptr));
      }
      if (!deg)
	return residue_only?false:integrate_rothstein_trager(num,v,l,X,res,intmode,contextptr);
      if ( (intmode &2)==0)
	gprintf(step_cyclotomic,gettext("Integrate rational fraction with denominator a cyclotomic polynomial, roots are primitive roots of %gen=0"),makevecteur(a*symb_pow(vx_var,deg)+b),contextptr);
      // int(num/(a*X^n+b),X)=sum(x=rootof(-b/a),num*x/(-n*b)*ln(X-x))
      vecteur vprime=derivative(v),V,Vprime,d;
      egcd(v,vprime,0,V,Vprime,d);
      if (d.size()!=1)
	return residue_only?false:integrate_rothstein_trager(num,v,l,X,res,intmode,contextptr);
      gen dd=d.front();
      // 1/vprime=Vprime/d      
      gen N=normal(_quorem(makesequence(r2e(num,l,contextptr)*horner(r2e(Vprime,lprime,contextptr),X),horner(r2e(v,lprime,contextptr),X),X),contextptr)[1]/r2e(dd,lprime,contextptr),contextptr);
      if (complex_mode(contextptr) && !residue_only){
	for (int i=1;i<deg;++i){
	  if (gcd(i,deg)!=1)
	    continue;
	  gen x=c*exp((2*i*cst_i*cst_pi)/deg,contextptr);
	  res += normal(subst(N,X,x,false,contextptr),contextptr)*ln(X-x,contextptr);
	}
      }
      else {
	for (int i=1;i<=deg/2;++i){
	  if (gcd(i,deg)!=1)
	    continue;
	  res += substconj(N,X,c,2*i*cst_pi/deg,residue_only,contextptr);
	}
      }
      return true;
    } // if (d!=n)
    else {
      if ( (intmode &2)==0)
	gprintf(step_nthroot,gettext("Integrate rational fraction with denominator %gen=0\nroots are deduced from nth-roots of unity"),makevecteur(a*symb_pow(vx_var,n)+b),contextptr);
      // int(num/(a*X^n+b),X)=sum(x=rootof(-b/a),num*x/(-n*b)*ln(X-x))
      gen N=r2e(num,l,contextptr)*X/(r2e(-n*b,l,contextptr));
      if (complex_mode(contextptr) && !residue_only){
	c=pow(c,inv(n,contextptr),contextptr);
	for (int i=0;i<n;++i){
	  gen x=c*exp((2*i*cst_i*cst_pi)/n,contextptr);
	  res += normal(subst(N,X,x,false,contextptr),contextptr)*ln(X-x,contextptr);
	}
	return true;
      }
      res += makelnatan(N,X,c,n,residue_only,contextptr,(intmode & REAL_PRIMITIVE_PHASE)!=0);
      return true;
    }
  }

  // tests if v is symmetric or antisymmetric
  // if it is, compute res such that res[t+-1/t]=v/t^[deg(v)/2]
  static int is_symmetric(const vecteur & v,vecteur & res,bool sym){
    if (v.empty())
      return 0;
    int n=int(v.size());
    vecteur w;
    if (n%2)
      w=v;
    else {
      if (!is_zero(v[n-1]))
	return 0;
      w=vecteur(v.begin(),v.end()-1);
      --n;
    }
    vecteur w1(w);
    reverse(w1.begin(),w1.end());
    if (!sym){
      for (int i=1;i<n;i+=2){
	w1[i] = -w1[i];
      }
    }
    int rescoeff=0;
    if (w==w1)
      rescoeff=1;
    if (w==-w1)
      rescoeff=-1;
    if (!rescoeff)
      return 0;
    // if antisym, n/2 is the number of power of (t^2-1), check if it is odd
    if (!sym && (n/2)%2)
      rescoeff = -rescoeff;
    vecteur test(makevecteur(1,0,sym?1:-1)),q,r;
    res.clear();
    for (n/=2;n>0;n--){
      DivRem(w,powmod(test,n,0,0),0,q,r);
      if (q.size()>1)
	return 0;
      w=r.empty()?r:vecteur(r.begin(),r.end()-1);
      res.push_back(q.empty()?0:q.front());
    }
    if (w.empty())
      res.push_back(0); // was return 0;
    else
      res.push_back(w.front());
    return rescoeff;
  }

  // n/d(x) -> newn/newd(t) with x=a/t, 
  // if dx is true multiplies by dx/dt=-a/t^2
  static void xtoinvx(const gen & a,const modpoly & n,const modpoly & d,modpoly & newn, modpoly & newd,bool dx){
    int ns=int(n.size()); int nd=int(d.size());
    newn=vecteur(ns); newd=vecteur(nd);
    gen ad(1);
    for (int i=ns-1;i>=0;--i){
      newn[ns-1-i]=ad*n[i];
      ad = ad*a;
    }
    ad=1;
    for (int i=nd-1;i>=0;--i){
      newd[nd-1-i]=ad*d[i];
      ad = ad*a;
    }
    if (dx){
      newn=operator_times(-a,newn,0);
      ns+=2;
    }
    trim(newn,0);
    trim(newd,0);
    for (;ns>nd;--ns){
      newd.push_back(0);
    }
    for (;nd>ns;--nd){
      newn.push_back(0);
    }
  }

  static gen integrate_rational(const gen & e, const gen & x, gen & remains_to_integrate,gen & xvar,int intmode,GIAC_CONTEXT);

  static void solve_aPprime_plus_P(const gen & anum,const gen & aden,const vecteur & Q,vecteur & R,gen & Pden){
    // a P+P'=Q, a=anum/aden, on cherche P sous la forme R/Pden
    // On a (k+1)p_(k+1)+ anum/aden*p_k=q_k
    // Donc p_k=aden/anum*(q_k-(k+1)p_(k+1))
    // n=deg[Q], on a donc Pden=anum^(n+1), puis on cherche R=P*anum^(n+1)
    // on multiplie donc Q par anum^(n+1) S=Q*anum^(n+1)/a
    // on a aR+R'=aS
    // on a donc par ordre decr. r_(n+1)=0 
    // r_k= s_k - (k+1)*r_(k+1)/a
    // avec des divisions sans creation de denominateurs
    // par ex. P'+3P=x^2+5x+7 -> r_2=9, r_1=39, r_0=50, a=3, n=2, a^n=9
    R.clear();
    if (Q.empty()){
      Pden=plus_one;
      return;
    }
    int n=int(Q.size())-1;
    R.reserve(n+1);
    Pden=pow(anum,n);
    vecteur S;
    multvecteur(Pden*aden,Q,S);
    Pden=Pden*anum;
    const_iterateur it=S.begin(),itend=S.end();
    R.push_back(*it);
    ++it;
    for (int k=n-1;it!=itend;++it,--k){
      R.push_back(*it-rdiv(gen(k+1)*R.back()*aden,anum,context0));
    }
    // should simplify R with Pden
  }

  static gen integrate_linearizable(const gen & e,const gen & gen_x,gen & remains_to_integrate,int intmode,bool do_risch,GIAC_CONTEXT){
    // exp linearization
    vecteur vexp;
    gen res;
    const identificateur & id_x=*gen_x._IDNTptr;
    lin(e,vexp,contextptr); // vexp = coeff, arg of exponential
    if ( integral_trace_enabled(intmode,contextptr) ){
      gen tmp=unlin(vexp,contextptr);
      if (vexp.size()>2 || !is_zero(ratnormal(tmp-e,contextptr)))
	gprintf(step_linearizable,gettext("Integrate linearizable expression %gen -> %gen"),makevecteur(e,tmp),contextptr);
    }
    const_iterateur it=vexp.begin(),itend=vexp.end();
    for (;it!=itend;){
      // trig linearization
      vecteur vtrig;
      gen coeff=*it;
      ++it; // it -> on the arg of the exp that must be linear
      gen rex2,rea,reb,reaxb=*it;
      ++it;
      if (!is_quadratic_wrt(reaxb,gen_x,rex2,rea,reb,contextptr)){
	// IMPROVE using int(exp(-x^a))=1/a*igamma(1/a,x^a)
	vecteur lv=lvarxwithinv(makevecteur(reaxb,coeff),gen_x,contextptr);
	if (lv.size()==1){
	  gen C=_coeff(makesequence(reaxb,gen_x),contextptr);
	  if (C.type==_VECT && C._VECTptr->size()>2){
	    vecteur Cv=*C._VECTptr;
	    int n=int(Cv.size())-1;
	    gen c=Cv[0];
	    gen a=-Cv[1]/(n*c);
	    // must be c*(x-a)^n
	    if (C==_coeff(makesequence(c*pow(gen_x-a,n,contextptr),gen_x),contextptr) && ((n%2) || is_positive(-c,contextptr))){
	      // c=surd(c,n,contextptr);
	      C=_coeff(makesequence(coeff,gen_x),contextptr);
	      C=_ptayl(makesequence(C,a,gen_x),contextptr);
	      if (C.type==_VECT){
		c=-c;
		gen ca=surd(c,n,contextptr);
		Cv=*C._VECTptr;
		int m=int(Cv.size())-1;
		gen ires=0;
		// 1/n*igamma(1/n+b/n,c*x^n)'=x^b*exp(-c*x^n)*c^(b+1)/n
		for (int b=0;b<=m;++b){
		  ires += Cv[m-b]*_lower_incomplete_gamma(makesequence(gen(b+1)/gen(n),c*pow(gen_x-a,n)),contextptr)/pow(ca,b+1,contextptr);
		}
		if (n%2==0){		  
		  ires=ires*abs(gen_x,contextptr)/gen_x; // sign(gen_x,contextptr);
		}
		ires=ires/n;
		res += ires;
		continue;
	      }
	    }
	  }
	}
	remains_to_integrate = remains_to_integrate + coeff*exp(reaxb,contextptr);
	continue;
      }
      if (!is_zero(rex2)){
	if (1 
	    //&&is_zero(im(rex2,contextptr)) 
	    //&& is_positive(-rex2,contextptr)
	    ){
	  const vecteur & vx2=lvarxpow(coeff,gen_x);
	  if ( vx2.size()>1 || (!vx2.empty() && vx2.front()!=gen_x) ){
	    remains_to_integrate = remains_to_integrate + coeff*exp(reaxb,contextptr);
	    continue;
	  }
	  // int(exp(rex2*x^2+rea*x+reb)*P(x),x)
	  gen decal=rea/rex2/2;
	  gen cst=normal(reb-rex2*decal*decal,contextptr);
	  // exp(cst)*int(exp(rex2*(x+decal)^2)*P(x),x)
	  coeff=quotesubst(coeff,gen_x,gen_x-decal,contextptr);
	  // exp(cst)*subst(int(exp(rex2*x^2)*coeff(x),x),x,x+decal)
	  vecteur les_var(1,gen_x); // insure x is the main var
	  lvar(makevecteur(coeff,rex2),les_var);
	  int les_vars=int(les_var.size());
	  gen in_coeff,in_coeffnum,in_coeffden,ina;
	  in_coeff=e2r(coeff,les_var,contextptr);
	  ina=e2r(rex2,vecteur(les_var.begin()+1,les_var.end()),contextptr);
	  fxnd(in_coeff,in_coeffnum,in_coeffden);
	  vecteur in_coeffnumv;
	  if (in_coeffnum.type==_POLY)
	    in_coeffnumv=polynome2poly1(*in_coeffnum._POLYptr,1);
	  else
	    in_coeffnumv.push_back(in_coeffnum);
	  // now find int(exp(ina*x^2)*P(x)), coeffs of P are in in_coeffnumv
	  int vs=int(in_coeffnumv.size())-1;
	  vecteur vres(vs+1);
	  // integration by part to decrease vs
	  for (int i=vs;i>=1;--i){ 
	    // i is the degree of the term to integrate
	    gen tmp=in_coeffnumv[vs-i]/ina/2;
	    vres[vs-(i-1)]=tmp;
	    if (i>1)
	      in_coeffnumv[vs-(i-2)] -= (i-1)*tmp;
	  }
	  gen vresden;
	  lcmdeno(vres,vresden,contextptr); // lcmdeno_converted?
	  gen ppart=subst(r2e(poly12polynome(vres,1,les_vars),les_var,contextptr),gen_x,gen_x+decal,false,contextptr)/r2e(vresden,vecteur(les_var.begin()+1,les_var.end()),contextptr)*exp(reaxb,contextptr);
	  // add erf part from the last coeff vres[vs]
	  gen a=-rex2; // r2e(-ina,les_var,contextptr);
	  gen sqrta=sqrt_noabs(a,contextptr);
	  gen erfpart=r2e(in_coeffnumv[vs],cdr_VECT(les_var),contextptr)*symbolic(at_sqrt,cst_pi)/sqrta*exp(cst,contextptr)/2*_erf(sqrta*(gen_x+decal),contextptr);
	  res += (ppart + erfpart)/r2e(in_coeffden,les_var,contextptr);
	  continue;
	}
	remains_to_integrate = remains_to_integrate + coeff*exp(reaxb,contextptr);
	continue;
      }
      gen reai=im(rea,contextptr),rebi=im(reb,contextptr);
      if (!is_zero(reai) || !is_zero(rebi)){
	gen reaxbi=reai*gen_x+rebi;
	coeff=coeff*(cos(reaxbi,contextptr)+cst_i*sin(reaxbi,contextptr));
	rea=re(rea,contextptr);
	reb=re(reb,contextptr);
	reaxb=rea*gen_x+reb;
      }
      tlin(coeff,vtrig,contextptr); // vtrig = coeff , sin/cos(arg)/1
      if ( integral_trace_enabled(intmode,contextptr) ){
	gen tmp=tunlin(vtrig,contextptr);
	if (vtrig.size()>2 || !is_zero(ratnormal(tmp-coeff,contextptr)))
	  gprintf(step_triglinearizable,gettext("Integrate trigonometric linearizable expression %gen -> %gen"),makevecteur(coeff,tmp),contextptr);
      }
      const_iterateur jt=vtrig.begin(),jtend=vtrig.end();
      for (;jt!=jtend;){
	// now check that each arg is linear and coeff polynomial
	coeff=*jt;
	++jt;
	gen ima,imb,imaxb=*jt;
	++jt;
	if (is_constant_wrt(imaxb,gen_x,contextptr)){
	  coeff = coeff*imaxb;
	  imaxb=1;
	}
	int trig_type=0; // 0 for 1, 1 for sin, 2 for cos
	if (imaxb.type==_SYMB){
	  if (imaxb._SYMBptr->sommet==at_sin)
	    trig_type=1;
	  if (imaxb._SYMBptr->sommet==at_cos)
	    trig_type=2;
	}
	else
	  imaxb=0;
	// check polynomial
	const vecteur vx2=lvarxpow(coeff,gen_x);
	bool coeffnotpoly=(vx2.size()>1) || ( (!vx2.empty()) && (vx2.front()!=gen_x));
	gen imc;
	bool quad=imaxb.type==_SYMB && is_quadratic_wrt(imaxb._SYMBptr->feuille,gen_x,ima,imb,imc,contextptr);
	if (!coeffnotpoly && quad && !is_zero(ima) && angle_radian(contextptr)){
	  imc=_trig2exp(coeff*exp(reaxb,contextptr)*imaxb,contextptr);
	  res += integrate_linearizable(imc,gen_x,remains_to_integrate,intmode,true,contextptr);
	  continue;
	}
	if ( coeffnotpoly || ( imaxb.type==_SYMB && !is_linear_wrt(imaxb._SYMBptr->feuille,gen_x,ima,imb,contextptr)) ) {
	  if (trig_type) imaxb=imaxb._SYMBptr->feuille;
	  gen tmp(plus_one);
	  if (trig_type==1)
	    tmp=sin(imaxb,contextptr);
	  if (trig_type==2)
	    tmp=cos(imaxb,contextptr);
	  remains_to_integrate = remains_to_integrate + coeff * exp(reaxb,contextptr) * tmp;
	  continue;
	}
	// everything OK coeff*exp(rea*x+reb)* 1/cos/sin(ima*x+imb)
	if (trig_type)
	  imaxb=imaxb._SYMBptr->feuille;
	else {
	  if (is_zero(rea)){
	    gen tmprem,xvar(gen_x);
	    res= res + exp(reb,contextptr)*integrate_rational(coeff,gen_x,tmprem,xvar,intmode,contextptr);
	    remains_to_integrate = remains_to_integrate+exp(reb,contextptr)*tmprem;
	    continue;
	  }
	}
	bool coeff_is_real=false;
	if (trig_type){
	  gen imcoeff=im(coeff,contextptr);
	  rewrite_with_t_real(imcoeff,gen_x,contextptr);
	  if (is_zero(imcoeff) && is_zero(im(rea,contextptr)) && is_zero(im(ima,contextptr)))
	    coeff_is_real=true;
	}
	// find vars of coeff,rea,reb,ima,imb
	vecteur les_var(1,gen_x); // insure x is the main var
	lvar(makevecteur(coeff,rea,ima),les_var);
	int les_vars=int(les_var.size());
	gen in_coeff,in_coeffnum,in_coeffden,in_rea,in_ima,in_anum,in_aden;
	in_coeff=e2r(coeff,les_var,contextptr);
	fxnd(in_coeff,in_coeffnum,in_coeffden);
	vecteur in_coeffnumv;
	if (in_coeffnum.type==_POLY)
	  in_coeffnumv=polynome2poly1(*in_coeffnum._POLYptr,1);
	else
	  in_coeffnumv.push_back(in_coeffnum);
	in_coeffden=firstcoefftrunc(in_coeffden);
	in_rea=firstcoefftrunc(e2r(rea,les_var,contextptr));
	in_ima=firstcoefftrunc(e2r(ima,les_var,contextptr));
	vecteur resnum;
	gen resden,resplus;
	fxnd(in_rea+cst_i*in_ima,in_anum,in_aden);
	solve_aPprime_plus_P(in_anum,in_aden,in_coeffnumv,resnum,resden);
	resplus=rdiv(r2e(poly12polynome(resnum,1,les_vars),les_var,contextptr),r2e(poly12polynome(vecteur(1,resden*in_coeffden),1,les_vars),les_var,contextptr),contextptr);
	if (step_infolevel(contextptr)){
	  gprintf(step_polyexp,gettext("Primitive of %gen is polynomial of same degree*same exponential %gen"),makevecteur(coeff*symb_exp(reaxb+cst_i*imaxb),resplus*symb_exp(reaxb+cst_i*imaxb)),contextptr);
	}
	if (!trig_type){
	  res = res + resplus*exp(reaxb,contextptr);
	  continue;
	}
	if (coeff_is_real){
	  gen resre=re(resplus,contextptr);
	  rewrite_with_t_real(resre,gen_x,contextptr);
	  gen resim=im(resplus,contextptr);
	  rewrite_with_t_real(resim,gen_x,contextptr);
	  if (trig_type==1)
	    res = res + exp(reaxb,contextptr)*(resim*cos(imaxb,contextptr)+resre*sin(imaxb,contextptr));
	  else
	    res = res + exp(reaxb,contextptr)*(resre*cos(imaxb,contextptr)-resim*sin(imaxb,contextptr));
	  continue;
	}
	fxnd(in_rea-cst_i*in_ima,in_anum,in_aden);
	solve_aPprime_plus_P(in_anum,in_aden,in_coeffnumv,resnum,resden);
	gen resmoins=rdiv(r2e(poly12polynome(resnum,1,les_vars),les_var,contextptr),r2e(poly12polynome(vecteur(1,resden*in_coeffden),1,les_vars),les_var,contextptr),contextptr);
	if (trig_type==1)
	  res = res + exp(reaxb,contextptr)*rdiv(resplus*exp(cst_i*imaxb,contextptr)-resmoins*exp(-cst_i*imaxb,contextptr),plus_two*cst_i,contextptr);
	else
	  res = res +  exp(reaxb,contextptr)*rdiv(resplus*exp(cst_i*imaxb,contextptr)+resmoins*exp(-cst_i*imaxb,contextptr),plus_two,contextptr);
      } // end for (jt)
    } // end for (it)
    if (do_risch){
      gen tmp=remains_to_integrate;
      remains_to_integrate=0;
      res=res+risch(tmp,id_x,remains_to_integrate,contextptr);
    }
    if (is_undef(res)){
      remains_to_integrate=e;
      return 0;
    }
    if (is_zero(im(e,contextptr)) &&has_i(res) && lop(res,at_erf).empty()){
      remains_to_integrate=re(remains_to_integrate,contextptr);
      res=ratnormal(re(res,contextptr),contextptr);
    }
    return res;
  } // end linearizable

  gen linear_integrate_nostep(const gen & e,const gen & x,gen & remains_to_integrate,int intmode,GIAC_CONTEXT);

  bool is_a_monomial(const gen & g,int & expo){
    expo=0;
    if (g.type!=_POLY) return true;
    const polynome & p=*g._POLYptr;
    expo=p.lexsorted_degree();
    vector< monomial<gen> >::const_iterator it=p.coord.begin(),itend=p.coord.end();
    for (;it!=itend;++it){
      if (it->index.front()!=expo)
	return false;
    }
    return true;
  }

  // return 1 if power is a fraction of int, 2 if a sqrt or more general exponent where x->1/x change of var can be tested
  static int integrate_sqrt(gen & e,const gen & gen_x,const vecteur & rvar,gen & res,gen & remains_to_integrate,int intmode,GIAC_CONTEXT){ // x and a power
    // subcase 1: power is a fraction of int
    // find rational parametrization if possible
    // subcase 2: 1st argument of power is linear, 2nd is constant && no inv
    gen argument=rvar.back()._SYMBptr->feuille._VECTptr->front();
    gen exposant=rvar.back()._SYMBptr->feuille._VECTptr->back();
    if (exposant.is_symb_of_sommet(at_inv) && exposant._SYMBptr->feuille.type==_INT_)
      exposant=fraction(1,exposant._SYMBptr->feuille);
    if ( (exposant.type==_FRAC) && (exposant._FRACptr->num.type==_INT_) && (exposant._FRACptr->den.type==_INT_) ){
      int d=exposant._FRACptr->den.val,exponum=exposant._FRACptr->num.val;
      gen a,b,c,tmprem,tmpres,tmpe;
      if (is_linear_wrt(argument,gen_x,a,b,contextptr)){
	// argument=(ax+b)=t^d -> x=(t^d-a)/b and dx=d/a*t^(d-1)*dt
	vecteur substin(makevecteur(argument,gen_x));
	vecteur substout(makevecteur(pow(gen_x,d),rdiv(pow(gen_x,d)-b,a,contextptr)));
	tmpe=complex_subst(e,substin,substout,contextptr)*pow(gen_x,d-1);
	tmpres=linear_integrate_nostep(tmpe,gen_x,tmprem,intmode,contextptr);
	gen fnc_inverse=pow(a*gen_x+b,fraction(1,d),contextptr);
	remains_to_integrate=rdiv(d,a,contextptr)*complex_subst(tmprem,gen_x,fnc_inverse,contextptr);
	res=rdiv(d,a,contextptr)*complex_subst(tmpres,gen_x,fnc_inverse,contextptr);
	return 2;
      }
      vecteur tmpv(1,gen_x);
      lvar(argument,tmpv);
      gen fr,fr_n,fr_np,fr_d,fr_dp,ap,bp;
      fr=e2r(argument,tmpv,contextptr);
      fxnd(fr,fr_np,fr_dp);
      int fr_nexpo,fr_dexpo;
      if (is_a_monomial(fr_np,fr_nexpo) && is_a_monomial(fr_dp,fr_dexpo)){
	gen pui=fraction((fr_nexpo-fr_dexpo)*exponum,d);
	res=e*gen_x/(pui+1);
	return 2;
      }
      fr_n=r2e(fr_np,tmpv,contextptr);
      fr_d=r2e(fr_dp,tmpv,contextptr);
      if (is_linear_wrt(fr_n,gen_x,a,b,contextptr) && is_linear_wrt(fr_d,gen_x,ap,bp,contextptr) ){
	// argument=(a*x+b)/(ap*x+bp)=t^d
	// -> x=(bp*t^d-b)/(a-ap*t^d) 
	// -> dx= d*(b*ap-a*bp)*t^(d-1)/(a-ap*t^d)^2
	vecteur substin(makevecteur(argument,gen_x));
	vecteur substout(makevecteur(pow(gen_x,d),rdiv(bp*pow(gen_x,d)-b,a-ap*pow(gen_x,d),contextptr)));
	tmpe=complex_subst(e,substin,substout,contextptr)*rdiv(pow(gen_x,d-1),pow(a-ap*pow(gen_x,d),2),contextptr);
	tmpres=linear_integrate_nostep(tmpe,gen_x,tmprem,intmode,contextptr);
	gen fnc_inverse=pow(rdiv(a*gen_x+b,ap*gen_x+bp,contextptr),fraction(1,d),contextptr);
	gen tmp=gen(d)*(a*bp-b*ap);
	remains_to_integrate=tmp*complex_subst(tmprem,gen_x,fnc_inverse,contextptr);
	res=tmp*complex_subst(tmpres,gen_x,fnc_inverse,contextptr);
	return 2;
      }
      bool frdconst=is_constant_wrt(fr_d,gen_x,contextptr);
      if (frdconst){
	// multiply denominator by conjugate
	identificateur tmpx(" x");
	// The extension variable satisfies t^2=argument.  An explicit
        // argument^(-1/2) is 1/t, not t. Keep inverse powers in the
        // denominator so the existing conjugate reduction can see them.
        gen e1=complex_subst(e,rvar.back(),d==2 && exponum==-1 ?
                             inv(gen(tmpx),contextptr) : gen(tmpx),contextptr);
	vecteur lv(1,tmpx);
	lvar(e1,lv);
	gen e2=e2r(e1,lv,contextptr),num,den;
	fxnd(e2,num,den);
	den=r2e(den,lv,contextptr);
	num=r2e(num,lv,contextptr);
	// multiply denominator of e2 by conjugate 
	gen pmini=pow(tmpx,d)-argument;
	gen C=_egcd(makesequence(den,pmini,tmpx),contextptr);
	if (is_undef(C)){
	  res=C;
	  return 2;
	}
	num=_rem(makesequence(num*C[0],pmini,tmpx),contextptr);
	if (is_undef(num)){
	  res= num;
	  return 2;
	}
	den=C[2];
	// int(num/den), den does not depend on y=tmpx, the fractional power
	// if num does not, then we can integrate
	if (is_constant_wrt(num,tmpx,contextptr)){
	  res=linear_integrate_nostep(num/den,gen_x,remains_to_integrate,intmode,contextptr);
	  return 1;
	}
	/* Possible improvement: remove multiplicities in denominator
	   for each monomial of num n*tmpx^deg, set gamma=deg/d
	   then make a partial fraction decomposition of n/den ->
	   int(n*y^gamma/D^(k+1)) for D squarefree and coprime with y
	   Bezout find U and V such that n=D*U+D'*y*V
	   let N=-V/k and r=U-(y*N'+(gamma+1)*N*y'), then
	   int(n*y^gamma/D^(k+1))=N*y^(gamma+1)/D^k+int(r*y^gamma/D^k)
	 */
	if (d==2){
	  // write e as alpha+beta*sqrt(argument)
	  /* ( * 	2nd order: dispatch for y=ax^2+bx+c	           * )
	     ( * 	a>0	->	x=[m^2-c]/[b-2*sqrt[a]*m]          * )
	     ( *			m=sqrt[y]-sqrt[a]*x	           * )
	     ( * 			dx/sqrt[y]=2*dm/[b-2*sqrt[a]*m]	   * )
	  */
	  gen alpha,beta,xvar(gen_x);
	  if (!is_linear_wrt(num,tmpx,beta,alpha,contextptr)){
	    res=gensizeerr(contextptr);
	    return 2;
	  }
	  alpha=integrate_rational(alpha/den,gen_x,remains_to_integrate,xvar,intmode,contextptr);
	  if (is_undef(alpha)){
	    res=alpha;
	    return 2;
	  }
	  /* Instead we should factor argument in den 
	     FIXME in usual.cc diff of ln should expand * and / and rm abs
	     write y=argument, P=beta
	     we want to integrate P*sqrt(y)/den=(P*y)/den* y^(-1/2)
	     *IF* den=y^l*D where D is prime with y (not always true...)
	     P/Dy^l = P_y/y^l + P_D/D <--> P = P_y*D + P_D*y^l,
	     find P_D and P_y by Bezout, find
	     g = Q*D+R*y^l then Pg = P*Q*D + P*R*y^l hence
	     P_D = P*R mod D/g  and  P_y = P*Q /g + [P*R div D] *y^l /g 
	  */
	  gen y=argument,P=beta,D=den; // P*y/den
	  C=_quorem(makesequence(D,y,gen_x),contextptr);
	  if (is_undef(C)){
	    res= C;
	    return 2;
	  }
	  int l=0;
	  if (is_zero(C[1])){ // P/(den/y)
	    D=C[0];
	    for (;;++l){
	      C=_quorem(makesequence(D,y,gen_x),contextptr);
	      if (is_undef(C)){
		res=C;
		return 2;
	      }
	      if (!is_zero(C[1]))
		break;
	      D=C[0];
	    }
	  }
	  else
	    P=P*y;
	  gen yl=pow(y,l);
	  C=_egcd(makesequence(D,yl,gen_x),contextptr);
	  if (is_undef(C)){
	    res= C;
	    return 2;
	  }
	  gen g=C[2],Q=C[0],R=C[1];
	  C=_quorem(makesequence(P*R,D,gen_x),contextptr);
	  if (is_undef(C)){
	    res=C;
	    return 2;
	  }
	  gen PD=C[1]/g;
	  // changed made for int(1/(sin(x)*sqrt(sin(2*x)^3)));
	  C=_quorem(makesequence(P*Q+C[0]*yl,g,gen_x),contextptr);
	  if (!is_zero(C[1]))
	    return 0;
	  gen Py=C[0];  
	  // gen Py=(P*Q+C[0]*yl)/g;
	  C=_quorem(makesequence(Py,y,gen_x),contextptr);
	  if (is_undef(C)){
	    res= C; 
	    return 2;
	  }
	  /*
	    int[ Py/y^l*y^-1/2 ] = Q*y^[1/2-l] + int[ C*y^-1/2 ]
	    degre[Py]=n, degre[y]=k, find Q degre[Q]=n+1-k and C degre[C]=k-2
	    so that Py = Q'*y + Q*y'*[1/2-l] + C y^l   
	    to do this we represent Q by a n+2-k-vector, C by a k-1-vector
	    gluing Q and C we get a n+1-vector that must be solution of a
	    n+1*n+1 linear system. Now we build the matrix of this system
	    The n+2-k first columns are				    
	    y'[1/2-l]  ...  x^alpha*y'*[1/2-l]+alpha*x^[alpha-1]*y ...    
	    The k-1 last columns are 
	    y^l  ...  x^beta*y^l 
	    Note 1: to avoid rational input in the matrix we multiply by 2
	    coef of Q and C are found in the reverse order
	    for l!=0 n is more precisely max[deg[Py],k[l+1]-2]
	    Note 2: at the end we integrate only (C+PD/D)*y^(-1/2)
	  */
	  gen tmpv=_e2r(makesequence(Py,gen_x),contextptr);
	  if (tmpv.type!=_VECT){
	    if (tmpv.type==_FRAC){
	      if (tmpv._FRACptr->den.type==_VECT){
		if (tmpv._FRACptr->den._VECTptr->size()!=1){
#ifndef HP39 /* HP39_PRUNED_WARN */
		  *logptr(contextptr) << "Internal error integrating sqrt" << '\n';
#else
		  (void)0;
#endif
		  return 0;
		}
		tmpv._FRACptr->den=tmpv._FRACptr->den._VECTptr->front();
	      }
	      if (tmpv._FRACptr->num.type==_VECT)
		tmpv=multvecteur(inv(tmpv._FRACptr->den,contextptr),*tmpv._FRACptr->num._VECTptr);
	    }
	    if (tmpv.type!=_VECT)
	      tmpv=vecteur(1,tmpv); // change 3/1/2013 for int(sqrt(1+x^2)/(-2*x^2))
	    // res= gensizeerr(contextptr);
	    // return 2;
	  }
	  vecteur colP=*tmpv._VECTptr;
	  int n=int(colP.size())-1;
	  tmpv=_e2r(makesequence(y,gen_x),contextptr);
	  if (tmpv.type!=_VECT){
	    res= gensizeerr(contextptr);
	    return 2;
	  }
	  int k=int(tmpv._VECTptr->size())-1;
	  n=giacmax(n,k*(l+1)-2);
	  n=giacmax(n,k-1);
	  if (n){
	    lrdm(colP,n);
	    gen yprime=(1-2*l)*derive(y,gen_x,contextptr);
	    if (is_undef(yprime)){
	      res= yprime;
	      return 2;
	    }
	    matrice sys;
	    tmpv=_e2r(makesequence(yprime,gen_x),contextptr);
	    if (tmpv.type!=_VECT){
	      res=gensizeerr(contextptr);
	      return 2;
	    }
	    vecteur col0(*tmpv._VECTptr);
	    vecteur col(col0);
	    lrdm(col,n);
	    sys.push_back(col);
	    col0.push_back(zero);
	    tmpv=_e2r(makesequence(2*y,gen_x),contextptr);
	    if (tmpv.type!=_VECT){ 
	      res=gensizeerr(contextptr);
	      return 2;
	    }
	    vecteur col1(*tmpv._VECTptr);
	    for (int i=1;i<n+2-k;++i){
	      col=col0+gen(i)*col1;
	      lrdm(col,n);
	      col0.push_back(zero);
	      col1.push_back(zero);
	      sys.push_back(col);
	    }
	    tmpv=_e2r(makesequence(2*yl,gen_x),contextptr);
	    if (tmpv.type!=_VECT){
	      res= gensizeerr(contextptr);
	      return 2;
	    }
	    col0=*tmpv._VECTptr;
	    for (int i=0;i<k-1;++i){
	      col=col0;
	      lrdm(col,n);
	      sys.push_back(col);
	      col0.push_back(zero);
	    }
	    sys=mtran(sys);
	    int st=step_infolevel(contextptr);
	    step_infolevel(contextptr)=0;
	    col0=linsolve(sys,colP,contextptr);
	    step_infolevel(contextptr)=st;
	    if (!col0.empty() && is_undef(col0.front())){
	      res= col0.front();
	      return 2;
	    }
	    if (col0.size()<k-1)
	      return 2;
	    reverse(col0.begin(),col0.end()); // C at the beginning, Q at the end
	    C=2*horner(vecteur(col0.begin(),col0.begin()+k-1),gen_x);
	    Q=2*horner(vecteur(col0.begin()+k-1,col0.end()),gen_x);
	    alpha=alpha+Q*sqrt(y,contextptr)/yl;
	  }
	  else
	    C=Py;
	  e=(C+PD/D)/sqrt(argument,contextptr);
	  if (is_quadratic_wrt(argument,gen_x,a,b,c,contextptr)){
	    if (!is_positive(-a,contextptr)){
	      gen sqrta(sqrt(a,contextptr));
	      identificateur id_m(" m");
	      gen m(id_m);
	      tmpe=eval(rdiv(complex_subst(e*sqrt(argument,contextptr),argument,pow(m+sqrta*gen_x,2),contextptr),b-plus_two*sqrta*m,contextptr),1,contextptr);
	      tmpe=ratnormal(complex_subst(tmpe,gen_x,rdiv(m*m-c,b-plus_two*sqrta*m,contextptr),contextptr),contextptr);
	      // factor?
	      //tmpe=_factor(tmpe,contextptr);
	      tmpres=linear_integrate_nostep(tmpe,m,tmprem,intmode | 2,contextptr);
	      remains_to_integrate=remains_to_integrate+complex_subst(plus_two*tmprem,m,sqrt(argument,contextptr)-sqrta*gen_x,contextptr);
	      res= alpha+complex_subst(plus_two*tmpres,m,sqrt(argument,contextptr)-sqrta*gen_x,contextptr);
	      return 2;
	    }
	    else {
	      gen D=b*b-gen(4)*a*c;
	      if (is_strictly_positive(-D,contextptr))
		return 0;
	      D=sqrt_noabs(D,contextptr);
	      gen sD=sign(D,contextptr);
	      if (is_minus_one(sD)){
		D=-D;
		sD=1;
	      }
	      /*
		( *	D=sqrt(b^2-4ac)                                    * )
		( * 	a<0 and D>0 ->	x=[D*2u/[1+u^2]-b]/2a		   * )
		( *			u=[D-2*sqrt[-a]*sqrt[y]]/[2ax+b]   * )
		( *			dx/sqrt[y]=-2*du/[sqrt[-a]*[1+u^2]] * )
	      */
	      gen sqrta(sqrt(-a,contextptr));
	      identificateur id_u(" u");
	      gen u(id_u),uu(u);
	      gen uasx=rdiv(D-plus_two*sqrta*sqrt(argument,contextptr),plus_two*a*gen_x+b,contextptr);
	      tmpe=ratnormal(e*sqrt(argument,contextptr),contextptr);
	      tmpe=complex_subst(tmpe,gen_x,rdiv(rdiv(plus_two*u*D,1+u*u,contextptr)-b,plus_two*a,contextptr),contextptr);
	      tmpe=-rdiv(plus_two,sqrta,contextptr)*tmpe/(1+u*u);
	      tmpres=integrate_rational(tmpe,u,tmprem,uu,intmode,contextptr);
	      // sqrt(a*x^2+b*x+c) -> a*[(x+b/2/a)^2-(D/a)^2]
	      // -> asin(a*x+b/2)
	      vecteur vin(makevecteur(u,symbolic(at_atan,u))),vout(makevecteur(uasx,inv(-2,contextptr)*sD*asin(ratnormal((-2*a*gen_x-b)/D,contextptr),contextptr)));
	      remains_to_integrate=remains_to_integrate+complex_subst(tmprem,vin,vout,contextptr);
	      res=alpha+complex_subst(tmpres,vin,vout,contextptr);
	      return 2;
	    }
	  } // end sqrt of quadratic
	  else {
	    remains_to_integrate=e;
	    res=alpha;
	    return 2;
	  }
	} // end if d==2 
      } // end if denominator of argument of frac power is constant
      int numdeg=0,numval=0,dendeg=0;
      if (fr_dp.type==_POLY) dendeg=fr_dp._POLYptr->lexsorted_degree();
      if (dendeg>0 || fr_np.type!=_POLY) return 1;
      numdeg=fr_np._POLYptr->lexsorted_degree();
      numval=fr_np._POLYptr->valuation(0);
      return numval>0?2:1;
    } // end exposant=fraction of integers
    return 0;
  } // end recusive var size==2 i.e. of integrate_sqrt 

  static gen integrate_piecewise(gen& e,const gen & piece,const gen & gen_x,gen & remains_to_integrate,GIAC_CONTEXT,int intmode){
    gen & piecef=piece._SYMBptr->feuille;
    if (piecef.type!=_VECT){
      e=subst(e,piece,piecef,false,contextptr);
      return integrate_id_rem(e,gen_x,remains_to_integrate,contextptr,intmode);
    }
    vecteur piecev=*piecef._VECTptr,remainsv(piecev);
    int nargs=int(piecev.size());
    bool addremains=false;
    for (int i=0;i<nargs/2;++i){
      remainsv[2*i+1]=0;
      gen tmp=subst(e,piece,piecev[2*i+1],false,contextptr);
      piecev[2*i+1]=integrate_id_rem(tmp,gen_x,remainsv[2*i+1],contextptr,intmode);
      addremains = addremains || !is_zero(remainsv[2*i+1]);
    }
    if (nargs%2){
      remainsv[nargs-1]=0;
      gen tmp=subst(e,piece,piecev[nargs-1],false,contextptr);
      piecev[nargs-1]=integrate_id_rem(tmp,gen_x,remainsv[nargs-1],contextptr,intmode);
      addremains = addremains || !is_zero(remainsv[nargs-1]);
    }
    if (addremains)
      remains_to_integrate=symbolic(at_piecewise,gen(remainsv,_SEQ__VECT));
    return symbolic(at_piecewise,gen(piecev,_SEQ__VECT));
    // FIXME: make the antiderivative continuous
  }

  static gen integrate_trig_fraction(gen & e,const gen & gen_x,vecteur & var,const gen & coeff_trig,int trig_fraction,gen& remains_to_integrate,int intmode,GIAC_CONTEXT){
    const_iterateur vart=var.begin(),vartend=var.end();
    vecteur substout;
    gen a,b,coeff_cst;
    is_linear_wrt(vart->_SYMBptr->feuille,gen_x,a,b,contextptr);
    coeff_cst=ratnormal(rdiv(a,coeff_trig,contextptr),contextptr)*b;
    // express all angles in vart as n*(coeff_trig*x+coeff_cst)+angle=a*x+b, 
    // t=coeff_trig*x+coeff_cst
    for (;vart!=vartend;++vart){
      is_linear_wrt(vart->_SYMBptr->feuille,gen_x,a,b,contextptr);
      gen n=ratnormal(rdiv(a,coeff_trig,contextptr),contextptr);
      if (n.type!=_INT_) return gensizeerr(gettext("trig_fraction"));
      gen angle=ratnormal(b-n*coeff_cst,contextptr);
      substout.push_back(symbolic(vart->_SYMBptr->sommet,n*gen_x+angle));
    }
    gen f=complex_subst(e,var,substout,contextptr); // should be divided by coeff_trig
    f=_texpand(f,contextptr);
    gen tmprem,tmpres;
    if (trig_fraction==4){ // everything depends on exp(x)
      f=complex_subst(f,exp(gen_x,contextptr),gen_x,contextptr)*inv(gen_x,contextptr);
      if ( (intmode &2)==0)
	gprintf(step_ratfracexp,gettext("Integrate rational fraction of exponential %gen by %gen change of variable, leading to integral of %gen"),makevecteur(e,exp(gen_x,contextptr),f),contextptr);
      tmpres=linear_integrate_nostep(f,gen_x,tmprem,intmode,contextptr);
      gen expx=exp(coeff_trig*gen_x+coeff_cst,contextptr);
      if ( (intmode & 2)==0)
	gprintf(step_backsubst,gettext("Back substitution %gen->%gen in %gen"),makevecteur(gen_x,expx,tmprem),contextptr);
      remains_to_integrate = inv(coeff_trig,contextptr)*complex_subst(tmprem,gen_x,expx,contextptr);
      return inv(coeff_trig,contextptr)*complex_subst(tmpres,gen_x,expx,contextptr);
    }
    f=halftan(f,contextptr); // now everything depends on tan(x/2)
    // t=tan(x/2), dt=1/2(1+t^2)*dx
    gen xsur2=rdiv(coeff_trig*gen_x+coeff_cst,plus_two,contextptr);
    gen tanxsur2=tan(xsur2,contextptr);
    f=complex_subst(f,tan(rdiv(gen_x,plus_two,contextptr),contextptr),gen_x,contextptr)*inv(plus_one+pow(gen_x,2),contextptr);
    if ( (intmode &2)==0)
      gprintf(step_ratfractrig,gettext("Integrate rational fraction of trigonometric %gen by %gen change of variable, leading to integral of %gen"),makevecteur(e,tanxsur2,f),contextptr);
    vecteur vf(1,gen_x);
    rlvarx(f,gen_x,vf);
    if (vf.size()<=1)
      tmpres=integrate_rational(f,gen_x,tmprem,tanxsur2,intmode,contextptr);
    else {
      tmpres=linear_integrate_nostep(f,gen_x,tmprem,intmode,contextptr);
      if ( (intmode & 2)==0)
	gprintf(step_backsubst,gettext("Back substitution %gen->%gen in %gen"),makevecteur(gen_x,tanxsur2,tmpres),contextptr);
      tmpres=complex_subst(tmpres,gen_x,tanxsur2,contextptr);
      // tmprem=complex_subst(tmprem,gen_x,tanxsur2,contextptr);
    }
    if (tmpres==0)
      remains_to_integrate = e;
    else
      remains_to_integrate = rdiv(plus_two,coeff_trig,contextptr)*tmprem*(1+pow(tanxsur2,2));
    return rdiv(plus_two,coeff_trig,contextptr)*tmpres;
  }

  // reduce g, a rational fraction wrt to x, to a sqff lnpart
  // and adds the non sqff integrated part to ratpart
  bool intgab_ratfrac(const gen & e,const gen & x,gen & value,GIAC_CONTEXT){
    vecteur l;
    l.push_back(x); // insure x is the main var
    l=vecteur(1,l);
    alg_lvar(e,l);
    int s=int(l.front()._VECTptr->size());
    if (!s){
      l.erase(l.begin());
      s=int(l.front()._VECTptr->size());
    }
    if (!s)
      return false;
    gen r=e2r(e,l,contextptr);
    gen r_num,r_den;
    fxnd(r,r_num,r_den);
    if (r_num.type==_EXT)
      return false;
    polynome num(s);
    if (r_num.type==_POLY)
      num=*r_num._POLYptr;
    else
      num=polynome(r_num,s);
    if (r_den.type!=_POLY){ // not convergent
      if (num.lexsorted_degree()%2)
	value=undef;
      else
	value=subst(r2e(r_num,l,contextptr),x,1,false,contextptr)/r2e(r_den,l,contextptr)*plus_inf;
      return true;
    }
    polynome den(*r_den._POLYptr);
    if (num.lexsorted_degree()>den.lexsorted_degree()-2){ // not convergent
      if ( (num.lexsorted_degree()-den.lexsorted_degree())%2 )
	value=undef;
      else
	value=subst(r2e(r_num,l,contextptr)/r2e(r_den,l,contextptr),x,1,false,contextptr)*plus_inf;
      return true;
    }
    l.front()._VECTptr->front()=x;
    vecteur lprime(l);
    if (lprime.front().type!=_VECT){ 
      value=gensizeerr(gettext("in intgab_rational"));
      return false;
    }
    lprime.front()=cdr_VECT(*(lprime.front()._VECTptr));
    // quick check for length 2 deno
    vecteur vtmp;
    polynome2poly1(den,1,vtmp);
    if (integrate_deno_length_2(num,vtmp,l,lprime,value,true,2/* no step info*/,contextptr)){
      value=ratnormal(value,contextptr)*cst_pi;
      return true;
    }
    polynome p_content(lgcd(den));
    factorization vden(sqff(den/p_content)); // first square-free factorization
    vector< pf<gen> > pfde_VECT;
    polynome ipnum(s),ipden(s),temp(s),tmp(s);
    partfrac(num,den,vden,pfde_VECT,ipnum,ipden);
    vector< pf<gen> >::iterator it=pfde_VECT.begin();
    vector< pf<gen> >::const_iterator itend=pfde_VECT.end();
    vector< pf<gen> > intdecomp,finaldecomp;
    for (;it!=itend;++it){
      pf<gen> single(intreduce_pf(*it,intdecomp,true));
      // Now final factorization for single.den, 
      // then compute single.num/single.den'(root) for roots with im>0
      // this is the residue
      // Example 1/(x^4+1) roots in C^+: exp(i*pi/4), exp(3*i*pi/4),
      // num/den'=1/4/x^3=-x/4 -> -1/4*exp(i*pi/4)-1/4*exp(3*i*pi/4)
      // -> -1/2*sin(pi/4)*i  [*2*i*pi -> sqrt(2)/2*pi]
      vden.clear();
      gen extra_div=1;
      factor(single.den,p_content,vden,false,false,false,1,extra_div);
      partfrac(single.num,single.den,vden,finaldecomp,temp,tmp);
    }
    it=finaldecomp.begin();
    itend=finaldecomp.end();
    gen lnpart(0),deuxaxplusb,sqrtdelta;
    polynome a(s),b(s),c(s);
    polynome d(s),E(s),lnpartden(s);
    polynome delta(s),atannum(s),alpha(s);
    for (;it!=itend;++it){
      int deg=it->fact.lexsorted_degree();
      // polynome & itnum=it->num;
      // polynome & itden=it->den;
      gen Delta;
      switch (deg) { 
      case 1: // 1st order
	value=undef;
	return true;
      case 2: // 2nd order
	findabcdelta(it->fact,a,b,c,delta);
	Delta=r2e(delta,lprime,contextptr);
	if (is_positive(Delta,contextptr)){
	  value=undef;
	  return true;
	}
	alpha=(it->den/it->fact).trunc1()*a*gen(2);
	findde(it->num,d,E);
	atannum=a*E*gen(2)-b*d;
	atannum=atannum*gen(2);
	simplify(atannum,alpha);
	sqrtdelta=normalize_sqrt(sqrt(-Delta,contextptr),contextptr);
	value += rdiv(r2e(atannum,lprime,contextptr),(r2e(alpha,lprime,contextptr))*sqrtdelta,contextptr);
	break; 
      default: // divide a*it->num =b*it->den.derivative()+c 
	it->num.TPseudoDivRem(it->den.derivative(),b,c,a);
	// remaining pf
	if (!c.coord.empty()){
	  vtmp=polynome2poly1(a*it->den,1);
	  if (!integrate_deno_length_2(c,vtmp,l,lprime,value,true,2/* no step info*/,contextptr))
	    return false;
	}
	break ;
      }
    }
    value=ratnormal(value,contextptr)*cst_pi;
    return true;
  }

  static gen integrate_rational_end(vector< pf<gen> >::iterator & it,vector< pf<gen> >::const_iterator & itend,const gen & x,const gen & xvar,const vecteur & l,const vecteur & lprime,const polynome & ipnum,const polynome & ipden,const gen & ratpart,gen & remains_to_integrate,int intmode,GIAC_CONTEXT){
    gen lnpart(0),deuxaxplusb,sqrtdelta;
    int s=ipnum.dim;
    polynome a(s),b(s),c(s);
    polynome d(s),E(s),lnpartden(s);
    polynome delta(s),atannum(s),alpha(s);
    bool uselog;
    remains_to_integrate=0;
    for (;it!=itend;++it){
      int deg=it->fact.lexsorted_degree();
      // polynome & itnum=it->num;
      // polynome & itden=it->den;
      gen Delta;
      switch (deg) { 
      case 1: // 1st order
	lnpart=lnpart+rdiv(r2e(it->num,l,contextptr),r2e(firstcoeff(it->den),l,contextptr),contextptr)*lnabs2(r2e(it->fact,l,contextptr),xvar,contextptr);
	break; 
      case 2: // 2nd order
	findabcdelta(it->fact,a,b,c,delta);
	Delta=r2e(delta,lprime,contextptr);
	uselog=is_positive(Delta,contextptr);
	alpha=(it->den/it->fact).trunc1()*a*gen(2);
	findde(it->num,d,E);
	atannum=a*E*gen(2)-b*d;
	// ln part d/alpha*ln(fact)
	lnpartden=alpha;
	simplify(d,lnpartden);
	lnpart=lnpart+rdiv(r2e(d,lprime,contextptr),r2e(lnpartden,lprime,contextptr),contextptr)*gen(uselog?lnabs2(r2e(it->fact,l,contextptr),xvar,contextptr):symbolic(at_ln,r2e(it->fact,l,contextptr)));
	// atan or _FUNCnd ln part
	deuxaxplusb=r2e(it->fact.derivative(),l,contextptr);
	if (uselog){
	  sqrtdelta=normalize_sqrt(sqrt(Delta,contextptr),contextptr);
	  simplify(atannum,alpha);
	  lnpart=lnpart+rdiv(r2e(atannum,lprime,contextptr),(r2e(alpha,lprime,contextptr))*sqrtdelta,contextptr)*lnabs2(rdiv(deuxaxplusb-sqrtdelta,deuxaxplusb+sqrtdelta,contextptr),xvar,contextptr);
	}
	else {
	  vecteur v=solve(x*x+Delta,x,0,contextptr);
	  if (v.size()==2 && !is_undef(v[0]) && !is_undef(v[1])){
	    if (is_positive(-v[0],contextptr))
	      sqrtdelta=v[1];
	    else
	      sqrtdelta=v[0];
	  }
	  else
	    sqrtdelta=normalize_sqrt(sqrt(-Delta,contextptr),contextptr);
	  atannum=atannum*gen(2);
	  simplify(atannum,alpha);
	  gen tmpatan=ratnormal(rdiv(deuxaxplusb,sqrtdelta,contextptr),contextptr);
	  gen residue;
	  if (tmpatan.is_symb_of_sommet(at_tan))
	    tmpatan=tmpatan._SYMBptr->feuille;
	  else {
	    // avoid floor if possible
	    // atan(beta*tan(theta)+gamma)+floor() for beta>0 and gamma>-1
	    // -> atan( cos(theta)*((beta-1)*sin(theta)+gamma*cos(theta))/
	    //          (cos(theta)^2+beta*sin(theta)^2+gamma*sin(theta)*cos()) )
	    gen beta,gamma;
	    if (  //0 && 
		  xvar.is_symb_of_sommet(at_tan) && is_linear_wrt(tmpatan,xvar,beta,gamma,contextptr) && is_strictly_greater(4*beta,gamma*gamma,contextptr) ){
	      gen argtan=ratnormal(2*xvar._SYMBptr->feuille,contextptr);
	      gen si=symbolic(at_sin,argtan),ci=symbolic(at_cos,argtan);
	      tmpatan=symbolic(at_atan,ratnormal(((beta-1)*si+gamma*(1+ci))/(1+beta+gamma*si+(1-beta)*ci),contextptr));
	      residue=xvar._SYMBptr->feuille;
	    }
	    else {
	      tmpatan=atan(tmpatan,contextptr);
	      if (xvar.is_symb_of_sommet(at_tan)){
		if (do_lnabs(contextptr)){
		  // add residue
		  residue=r2e(it->fact.derivative().derivative(),l,contextptr);
		  residue=cst_pi*sign(residue,contextptr)*_floor((xvar._SYMBptr->feuille/cst_pi+plus_one_half),contextptr);
		}
	      }
	      else {
		// if xvar has a singularity at 0 e.g. xvar =x+1/x or x-1/x, 
		// add the residue at 0
		if (xvar.type!=_IDNT){
		  // replacing tmpatan by atan(inv(tmpatan)) would avoid residue for int((x^2+1)/(x^4+3x^2+1)); but then it would not be continuous at 1 and -1
		  residue=ratnormal(limit(tmpatan,*x._IDNTptr,0,-1,contextptr)-limit(tmpatan,*x._IDNTptr,0,1,contextptr),contextptr);
		  residue=residue*sign(x,contextptr)/2;
		}
	      }
	    }
	  }
	  if (!angle_radian(contextptr)){
	    if (angle_degree(contextptr))
	      tmpatan=tmpatan*deg2rad_e;
	    //grad
	    else
	      tmpatan = tmpatan*grad2rad_e;
	  }
	  tmpatan += residue;
	  lnpart=lnpart+rdiv(r2e(atannum,lprime,contextptr),(r2e(alpha,lprime,contextptr))*sqrtdelta,contextptr)*tmpatan;
	} // end else uselof
	break; 
      default: // divide a*it->num =b*it->den.derivative()+c 
	it->num.TPseudoDivRem(it->den.derivative(),b,c,a);
	// remaining pf
	if (!c.coord.empty()){
	  vecteur vtmp=polynome2poly1(a*it->den,1);
	  if (!integrate_deno_length_2(c,vtmp,l,lprime,lnpart,false,intmode,contextptr))
	    remains_to_integrate += r2sym(vector< pf<gen> >(1,pf<gen>(c,a*it->den,it->fact,1)),l,contextptr);
	}
	// extract log part b/a*ln[fact]
	simplify(b,a);
	if (!is_zero(b))
	  lnpart=lnpart+rdiv(r2e(b,l,contextptr),r2e(a,l,contextptr),contextptr)*lnabs(r2e(it->fact,l,contextptr),contextptr);
	break ;
      }
    }
    return rdiv(r2e(ipnum.integrate(),l,contextptr),r2e(ipden,l,contextptr),contextptr)+ratpart+lnpart;
  }

  // integration of a rational fraction
  static gen integrate_rational(const gen & e, const gen & x, gen & remains_to_integrate,gen & xvar,int intmode,GIAC_CONTEXT){
    if (x.type!=_IDNT) return gensizeerr(contextptr); // see limit
    if (has_num_coeff(e)){
      gen ee=exact(e,contextptr);
      if (!has_num_coeff(ee)){
	ee=integrate_rational(ee,x,remains_to_integrate,xvar,intmode,contextptr);
	ee=evalf(ee,1,contextptr);
	remains_to_integrate=evalf(remains_to_integrate,1,contextptr);
	return ee;
      }
    }
    const vecteur & varx=lvarx(e,x);
    int varxs=int(varx.size());
    if (!varxs){
      remains_to_integrate=zero;
      return e*xvar;
    }
    if ( (varxs>1) || (varx.front()!=x) ) {
      remains_to_integrate = e;
      return zero;
    }
    vecteur l;
    l.push_back(x); // insure x is the main var
    l=vecteur(1,l);
    alg_lvar(e,l);
    vecteur l_orig=l;
    int s=int(l.front()._VECTptr->size());
    if (!s){
      l.erase(l.begin());
      s=int(l.front()._VECTptr->size());
    }
    if (!s)
      return gensizeerr(contextptr);
    vecteur lprime(l);
    if (lprime.front().type!=_VECT) return gensizeerr(gettext("in integrate_rational"));
    lprime.front()=cdr_VECT(*(lprime.front()._VECTptr));
    gen r=e2r(e,l,contextptr);
    // cout << "Int " << r << '\n';
    gen r_num,r_den;
    fxnd(r,r_num,r_den);
    if (r_num.type==_EXT){
      remains_to_integrate=e;
      return zero;
    }
    if (r_den.type!=_POLY){
      l.front()._VECTptr->front()=xvar;
      if (r_num.type==_POLY)
	return rdiv(r2e(r_num._POLYptr->integrate(),l,contextptr),r2sym(r_den,l,contextptr),contextptr);
      else 
	return e*xvar;
    }
    polynome den(*r_den._POLYptr),num(s);
    if (r_num.type==_POLY)
      num=*r_num._POLYptr;
    else
      num=polynome(r_num,s);
    // cyclotomic-like polys
    vecteur vtmp;
    if (den.coord.size()==2 && den.lexsorted_degree()!=1 && num.lexsorted_degree() < den.lexsorted_degree() && den.coord.back().index.is_zero() && xvar.type==_IDNT){
      polynome2poly1(den,1,vtmp);
      r=0;
      if (!integrate_deno_length_2(num,vtmp,l,lprime,r,false,intmode,contextptr))
	remains_to_integrate=e;
      return r;
    }
    // check for a t=x^aa change of variable: a divides deg(num)+1-deg(den)
    // as well as all differences of degrees in the poly num and den
    int den_deg=den.lexsorted_degree(),num_deg=num.lexsorted_degree();
    int aa=num_deg+1-den_deg,precedent,actuel;
    vector< monomial<gen> > ::const_iterator num_it=num.coord.begin(),num_itend=num.coord.end();
    if (num_itend-num_it>1){
      precedent=num_it->index.front(); 
      ++num_it;
      for (;num_it!=num_itend;++num_it){
	actuel=num_it->index.front();
	aa=gcd(aa,actuel-precedent);
	precedent=actuel;
      }
    }
    num_it=den.coord.begin(),num_itend=den.coord.end();
    if (num_itend-num_it>1){
      precedent=num_it->index.front(); 
      ++num_it;
      for (;num_it!=num_itend;++num_it){
	actuel=num_it->index.front();
	aa=gcd(aa,actuel-precedent);
	precedent=actuel;
      }
    }
    if (!aa)
      aa=den_deg;
    if (aa>1){ // Apply
      if ( (intmode & 2)==0)
	gprintf(step_ratfracpow,gettext("Integrate rational fraction %gen, change of variable %gen"),makevecteur(e,symb_equal(x,symb_pow(x,aa))),contextptr);
      int k=0;
      k=den_deg % aa;
      // shift num and den by x^k
      index_t k1(num.dim);
      k1.front()=k+1;
      num=(num.shift(k1)).dividedegrees(aa);
      index_t ka(num.dim);
      ka.front()=k+aa;
      den=gen(aa)*(den.shift(ka)).dividedegrees(aa);
      if (!(aa%2) && xvar.is_symb_of_sommet(at_tan)){
	// t=tan(x)^2: c=cos(2x)=(1-t^2)/(1+t^2) -> t^2=(1-c)/(1+c)
	xvar=symbolic(at_cos,ratnormal(2*xvar._SYMBptr->feuille,contextptr));
	xvar=(1-xvar)/(1+xvar);
	aa/=2;
      }
      xvar=pow(xvar,aa);
      return integrate_rational(r2e(fraction(num,den),l,contextptr),x,remains_to_integrate,xvar,intmode,contextptr);
    }
    int den_val=den.valuation(0),num_val=num.valuation(0);
    if (den_deg+den_val==num_deg+num_val+2){
      // now detect pattern that simplifies trig fraction integration
      /* cos is already detected by x^aa above with aa=2
       *
       * sin: if the fraction, including dt, is invariant by t->v=1/t 
       * e.g (1-t^2)/(1+t^2)^2 dt = v^2(v^2-1)/(v^2+1)^2*( -1/v^2) dv
       * or [equivalent] tF(t) must change sign
       * let u=t+1/t, du=(1-1/t^2)dt, F(t)dt= F(t) * t^2/(t^2-1) du
       * e.g. t^2/(1+t^2)^2 du
       * N/(t^2-1) and D must be symm
       * 
       * tan: if the fraction, including dt, is invariant by t->-1/t 
       * u=t-1/t, du=(1+1/t^2)dt, F(t)dt= F(t) * t^2/(t^2+1) du
       * N/(t^2+1) and D must be antism.
       */
      vecteur Nsave,Dsave,N,D,test(makevecteur(1,0,-1)),q,r;
      polynome2poly1(num,1,N);
      if (num_val && num_val<signed(N.size()))
	N=vecteur(N.begin(),N.begin()+N.size()-num_val);
      polynome2poly1(den,1,D);
      if (den_val && den_val<signed(D.size()))
	D=vecteur(D.begin(),D.begin()+D.size()-den_val);
      Nsave=N; Dsave=D;
      bool type=false;
      if (N.size()>=test.size() && DivRem(N,test,0,q,r) && r.empty()){
	r=D;
	if (is_symmetric(q,N,true)*is_symmetric(r,D,true)==1){
	  // yes!
	  type = (xvar.type==_SYMB) || D.size()>1;
	}
      }
      if (!type) {
	N=Nsave; D=Dsave;
      }
      if (!type && D.size()>=test.size() && DivRem(D,test,0,q,r) && r.empty()){
	r=N;
	if (is_symmetric(r,N,true)*is_symmetric(q,D,true)==1){
	  // yes!
	  type = (xvar.type==_SYMB) || D.size()>1;
	  if (type) 
	    D=operator_times(D,makevecteur(1,0,-4),0);
	}
      }
      if (type){
	if (xvar.is_symb_of_sommet(at_tan)){
	  q=N; r=D;
	  xtoinvx(2,q,r,N,D,true);
	  xvar=symbolic(at_sin,ratnormal(2*xvar._SYMBptr->feuille,contextptr));
	}
	else {
	  xvar=xvar+inv(xvar,contextptr);
	}
	num=poly12polynome(N,1,num.dim);
	den=poly12polynome(D,1,den.dim);
	return integrate_rational(r2e(fraction(num,den),l,contextptr),x,remains_to_integrate,xvar,intmode,contextptr);
      }
      test[2]=1;
      N=Nsave; D=Dsave;
      if (N.size()>=test.size() && DivRem(N,test,0,q,r) && r.empty()){
	r=D;
	if (is_symmetric(q,N,false)*is_symmetric(r,D,false)==1){
	  // yes!
	  type = (xvar.type==_SYMB) || D.size()>1;
	}
      }
      if (!type){
	N=Nsave; D=Dsave;
      }
      if (!type && D.size()>=test.size() && DivRem(D,test,0,q,r) && r.empty()){
	r=N;
	if (is_symmetric(r,N,false)*is_symmetric(q,D,false)==1){
	  // yes!
	  type = (xvar.type==_SYMB && xvar._SYMBptr->sommet!=at_tan) || D.size()>1;
	  if (type)
	    D=operator_times(D,makevecteur(1,0,4),0);
	}
      }
      if (type){
	if (xvar.is_symb_of_sommet(at_tan)){
	  q=N; r=D;
	  xtoinvx(-2,q,r,N,D,true);
	  xvar=symbolic(at_tan,ratnormal(2*xvar._SYMBptr->feuille,contextptr));
	}
	else
	  xvar=xvar-inv(xvar,contextptr);
	num=poly12polynome(N,1);
	den=poly12polynome(D,1);
	for (;den.dim!=num.dim;){
	  vector< monomial<gen> >::iterator dt,dtend;
	  if (den.dim<num.dim){
	    dt=den.coord.begin();
	    dtend=den.coord.end();
	    ++den.dim;
	  }
	  else {
	    dt=num.coord.begin();
	    dtend=num.coord.end();
	    ++num.dim;
	  }
	  for (;dt!=dtend;++dt){
	    index_t::const_iterator it=dt->index.begin(),itend=dt->index.end();
	    index_m new_i(itend-it+1);
	    index_t::iterator newit=new_i.begin();    
	    for (;it!=itend;++newit,++it)
	      *newit=*it;
	    *newit=0;
	    dt->index=new_i;
	  }
	}
	simplify(num,den);
	return integrate_rational(r2e(fraction(num,den),l,contextptr),x,remains_to_integrate,xvar,intmode,contextptr);
      }
    }
    if ( integral_trace_enabled(intmode,contextptr))
      gprintf(step_ratfracsqrfree,gettext("Integrate rational fraction %gen"),makevecteur(_sqrfree(e,contextptr)),contextptr);
    vecteur lf=*l.front()._VECTptr;
    lf.front()=xvar;
    l.front()=lf;
    // l.front()._VECTptr->front()=xvar;
    polynome p_content(lgcd(den));
    polynome primden(den/p_content);
    factorization vden(sqff(primden)); // first square-free factorization
    vector< pf<gen> > pfdecomp;
    polynome ipnum(s),ipden(s),temp(s),tmp(s);
    partfrac(num,den,vden,pfdecomp,ipnum,ipden);
    vector< pf<gen> >::iterator it=pfdecomp.begin();
    vector< pf<gen> >::const_iterator itend=pfdecomp.end();
    vector< pf<gen> > intdecomp,finaldecomp;
    for (;it!=itend;++it){
      if (it->den.lexsorted_degree()==0) 
	continue;
      const pf<gen> & single =intreduce_pf(*it,intdecomp);
      if ( (it->mult>1) && integral_trace_enabled(intmode,contextptr)){
	gen fact1=pow(r2e(it->fact,l,contextptr),it->mult,contextptr);
	gen fact2=it->den/pow(it->fact,it->mult);
	gprintf(step_ratfrachermite,gettext("Partial fraction %gen -> Hermite reduction -> integrate squarefree part %gen"),makevecteur(inv(r2sym(fact2,l,contextptr),contextptr)*r2e(it->num,l,contextptr)/fact1,r2e(single.num,l,contextptr)/r2e(single.den,l,contextptr)),contextptr);
      }
      // factor(single.den,p_content,vden,false,withsqrt(contextptr),complex_mode(contextptr));
      gen extra_div=1;
      factor(single.den,p_content,vden,false,false,false,1,extra_div);
      partfrac(single.num,single.den,vden,finaldecomp,temp,tmp);
    }
    if ( (intmode & 2)==0)
      gprintf(step_ratfracfinal,gettext("Partial fraction integration of %gen"),makevecteur(r2sym(finaldecomp,l_orig,contextptr)),contextptr);
    it=finaldecomp.begin();
    itend=finaldecomp.end();
    gen ratpart=r2sym(intdecomp,l,contextptr);
    // should remove constants in ratpart
    gen tmp1=_fxnd(ratpart,contextptr);
    if (xvar.type==_IDNT && tmp1.type==_VECT && tmp1._VECTptr->size()==2){
      gen tmp2=_quorem(makesequence(tmp1._VECTptr->front(),tmp1._VECTptr->back(),xvar),contextptr);
      if (tmp2.type==_VECT && tmp2._VECTptr->size()==2){
	gen q=tmp2._VECTptr->front(),r=tmp2._VECTptr->back();
	gen C=subst(q,xvar,0,false,contextptr);
	if (!is_zero(C)){
	  q=ratnormal(q-C,contextptr);
	  tmp1=tmp1._VECTptr->back();
	  tmp1=_collect(tmp1,contextptr);
	  tmp1=r*inv(tmp1,contextptr);
	  ratpart=q+tmp1;
	}
      }
    }
    return integrate_rational_end(it,itend,x,xvar,l,lprime,ipnum,ipden,ratpart,remains_to_integrate,intmode,contextptr);
  }

  // integration of e when linear operations have been applied
  static gen xln_x(const gen & x,GIAC_CONTEXT){
    return x*ln(x,contextptr)-x;
  }

  static gen int_exp(const gen & x,GIAC_CONTEXT){
    return exp(x,contextptr);
  }

  static gen int_sinh(const gen & x,GIAC_CONTEXT){
    return cosh(x,contextptr);
  }

  static gen int_cosh(const gen & x,GIAC_CONTEXT){
    return sinh(x,contextptr);
  }

  static gen int_sin(const gen & x,GIAC_CONTEXT){
    if (angle_radian(contextptr))
      return -cos(x,contextptr);
    else if(angle_degree(contextptr))
      return -cos(x,contextptr)*gen(180)/cst_pi;
    //grad
    else
      return -cos(x, contextptr)*gen(200) / cst_pi;
  }

  static gen int_cos(const gen & x,GIAC_CONTEXT){
    if (angle_radian(contextptr))
      return sin(x,contextptr);
    else if(angle_degree(contextptr))
      return sin(x,contextptr)*gen(180)/cst_pi;
    //grad
    else
      return sin(x, contextptr)*gen(200) / cst_pi;
  }

  static gen int_tan(const gen & x,GIAC_CONTEXT){
    gen g=-lnabs(cos(x,contextptr),contextptr);
    if (angle_radian(contextptr))
      return g;
    else if(angle_degree(contextptr))
      return g*gen(180)/cst_pi;
    //grad
    else
      return g*gen(200) / cst_pi;
  }

  static gen int_tanh(const gen & x,GIAC_CONTEXT){
    return -ln(cosh(x,contextptr),contextptr);
  }

  static gen int_asin(const gen & x,GIAC_CONTEXT){
    if (angle_radian(contextptr))
      return x*asin(x,contextptr)+sqrt(1-pow(x,2),contextptr);
    else if(angle_degree(contextptr))
      return x*asin(x,contextptr)*deg2rad_e+sqrt(1-pow(x,2),contextptr);
    //grad
    else
      return x*asin(x, contextptr)*grad2rad_e + sqrt(1 - pow(x, 2), contextptr);
  }

  static gen int_acos(const gen & x,GIAC_CONTEXT){
    if (angle_radian(contextptr))
      return x*acos(x,contextptr)-sqrt(1-pow(x,2),contextptr);
    else if(angle_degree(contextptr))
      return x*acos(x,contextptr)*deg2rad_e-sqrt(1-pow(x,2),contextptr);
    //grad
    else
      return x*acos(x, contextptr)*grad2rad_e - sqrt(1 - pow(x, 2), contextptr);
  }

  static gen int_atan(const gen & x,GIAC_CONTEXT){
    if (angle_radian(contextptr)) 
      return x*atan(x,contextptr)-rdiv(ln(pow(x,2)+1,contextptr),plus_two,contextptr);
    else if(angle_degree(contextptr))
      return x*atan(x,contextptr)*deg2rad_e-rdiv(ln(pow(x,2)+1,contextptr),plus_two,contextptr);
    //grad
    else
      return x*atan(x, contextptr)*grad2rad_e - rdiv(ln(pow(x, 2) + 1, contextptr), plus_two, contextptr);
  }

  static gen int_asinh(const gen & x,GIAC_CONTEXT){
    return x*asinh(x,contextptr)-sqrt(pow(x,2)+1,contextptr);
  }

  static gen int_acosh(const gen & x,GIAC_CONTEXT){
    return x*acosh(x,contextptr)-sqrt(pow(x,2)-1,contextptr);
  }

  static gen int_atanh(const gen & x,GIAC_CONTEXT){
    return x*atan(x,contextptr)-rdiv(ln(abs(pow(x,2)-1,contextptr),contextptr),plus_two,contextptr);
  }

  static const gen_op_context primitive_tab_primitive[]={int_sin,int_cos,int_tan,int_exp,int_sinh,int_cosh,int_tanh,int_asin,int_acos,int_atan,xln_x,int_asinh,int_acosh,int_atanh};

#if 0
  static void insure_real_deno(gen & n,gen & d,GIAC_CONTEXT){
    gen i=im(d,contextptr),c=conj(d,contextptr);
    if (!is_zero(i)){
      n=n*c;
      d=d*c;
    }
  }
#endif
  bool is_rewritable_as_f_of0(const gen & fu,const gen & u,gen & fx,const gen & gen_x,GIAC_CONTEXT);

  static bool in_is_rewritable_as_f_of(const gen & fu,const gen & u,gen & fx,const gen & gen_x,GIAC_CONTEXT){
    if (fu.type==_VECT){
      vecteur res;
      const_iterateur it=fu._VECTptr->begin(),itend=fu._VECTptr->end();
      gen tmp;
      for (;it!=itend;++it){
	if (!is_rewritable_as_f_of0(*it,u,tmp,gen_x,contextptr))
	  return false;
	res.push_back(tmp);
      }
      fx=gen(res,fu.subtype);
      return true;
    }
    if (fu.type==_IDNT){
      if (fu!=gen_x){
	fx=fu;
	return true;
      }
      return false;
    }
    if (fu.type!=_SYMB){
      fx=fu;
      return true;
    }
    // symbolic
    if (fu==u){
      fx=gen_x;
      return true;
    }
    // decompose
    unary_function_ptr s=fu._SYMBptr->sommet;
    gen f=fu._SYMBptr->feuille,tmpfx;
    if (in_is_rewritable_as_f_of(f,u,tmpfx,gen_x,contextptr)){
      fx=symbolic(s,tmpfx);
      return true;
    }
    // try special treatment for integral powers
    int fexp,uexp;
    if ( (u.type!=_SYMB) || (s!=at_pow) || (f._VECTptr->back().type!=_INT_) )
      return false;
    fexp=f._VECTptr->back().val;
    if ( (u._SYMBptr->sommet==at_pow) && (u._SYMBptr->feuille._VECTptr->back().type==_INT_) && (u._SYMBptr->feuille._VECTptr->front()==f._VECTptr->front()) ){
      uexp=u._SYMBptr->feuille._VECTptr->back().val;
      if (fexp%uexp)
	return false;
      fx=pow(gen_x,fexp/uexp);
      return true;
    }
    // trigonometric fcns to an even power
    f=f._VECTptr->front();
    if ( (fexp %2) || (f.type!=_SYMB) )
      return false;
    fexp=fexp/2;
    int ftrig=equalposcomp(primitive_tab_op,f._SYMBptr->sommet);
    if (!ftrig)
      return false;
    int utrig=equalposcomp(primitive_tab_op,u._SYMBptr->sommet);
    if (utrig==2 && u._SYMBptr->feuille==2*f._SYMBptr->feuille){
      // sin^2/cos^2/tan^2 in terms of cos(2x)
      switch (ftrig){
      case 1: // sin
	fx=pow((1-gen_x)/2,fexp);
	return true;
      case 2: // cos
	fx=pow((1+gen_x)/2,fexp);
	return true;
      case 3:
	fx=pow((1-gen_x)/(1+gen_x),fexp);
	return true;
      }
    }
    if (!utrig || f._SYMBptr->feuille!=u._SYMBptr->feuille)
      return false;
    switch (ftrig){
    case 1: // sin
      switch (utrig){
      case 2: // sin^2=1-cos^2
	fx=pow(1-pow(gen_x,2),fexp);
	return true;
      case 3: // sin^2=1-1/(tan^2+1)
	fx=pow(1-inv(pow(gen_x,2)+1,contextptr),fexp);
	return true;
      default:
	return false;
      }
    case 2: // cos
      switch (utrig){
      case 1: // cos^2=1-sin^2
	fx=pow(1-pow(gen_x,2),fexp);
	return true;
      case 3: // cos^2=1/(tan^2+1)
	fx=pow(pow(gen_x,2)+1,-fexp);
	return true;
      default:
	return false;
      }
    case 3: // tan
      switch (utrig){
      case 1: // tan^2=1/(1-sin^2)-1
	fx=pow(inv(1-pow(gen_x,2),contextptr)-1,fexp);
	return true;
      case 2: // tan^2=1/cos^2-1
	fx=pow(pow(gen_x,-2)-1,fexp);
	return true;
      default:
	return false;
      }
    }
    return false;
  }

  // try to rewrite fu(x), function of x as a fonction of u(x), if possible 
  // return fx(x) such that fu(x)=fx(u(x))
  // FIXME: should detect u=pow(.,inv(n)) with n integer
  bool is_rewritable_as_f_of0(const gen & fu,const gen & u,gen & fx,const gen & gen_x,GIAC_CONTEXT){
    gen a,b;
    if (is_linear_wrt(u,gen_x,a,b,contextptr)){
      fx=complex_subst(fu,gen_x,rdiv(gen_x-b,a,contextptr),contextptr);
      return false;// true?
    }
    // try first if u is a linear expression of something else
    if (u.type==_SYMB){
      if (u._SYMBptr->sommet==at_neg){
	gen tmpu=u._SYMBptr->feuille,tmpfx;
	if (!is_rewritable_as_f_of0(fu,tmpu,tmpfx,gen_x,contextptr))
	  return false;
	fx=complex_subst(tmpfx,gen_x,-gen_x,contextptr);
	return true;
      }
      if (u._SYMBptr->sommet==at_pow){
	gen tmpu=u._SYMBptr->feuille,tmpfx;
	if (tmpu.type==_VECT && tmpu._VECTptr->size()==2){
	  gen expo=ratnormal(inv(tmpu._VECTptr->back(),contextptr),contextptr);
	  tmpu=tmpu._VECTptr->front();
	  if (expo.type==_INT_){ 
	    if (is_linear_wrt(tmpu,gen_x,a,b,contextptr)){
	      fx=complex_subst(fu,makevecteur(u,gen_x),makevecteur(gen_x,rdiv(pow(gen_x,expo,contextptr)-b,a,contextptr)),contextptr);
	      return true;
	    }
	    if (is_rewritable_as_f_of0(fu,tmpu,fx,gen_x,contextptr)){
	      fx=complex_subst(fx,gen_x,pow(gen_x,expo,contextptr),contextptr);
	      return true;
	    }
	  }
	}
      }
      gen alpha;
      vecteur non_constant;
      if (u._SYMBptr->sommet==at_prod ){
	if (u._SYMBptr->feuille.type!=_VECT)
	  return is_rewritable_as_f_of0(fu,u._SYMBptr->feuille,fx,gen_x,contextptr);
	decompose_prod(*u._SYMBptr->feuille._VECTptr,gen_x,non_constant,alpha,true,contextptr);
	if (non_constant.empty()) return false; // setsizeerr(gettext("in is_rewritable_as_f_of_f"));
	if (!is_one(alpha)){
	  gen tmpu,tmpfx;
	  tmpu=_prod(non_constant,contextptr);
	  if (!is_rewritable_as_f_of0(fu,tmpu,tmpfx,gen_x,contextptr))
	    return false;
	  fx=complex_subst(tmpfx,gen_x,rdiv(gen_x,alpha,contextptr),contextptr);
	  return true;
	}
      }
      if (u._SYMBptr->sommet==at_plus){
	if (u._SYMBptr->feuille.type!=_VECT)
	  return is_rewritable_as_f_of0(fu,u._SYMBptr->feuille,fx,gen_x,contextptr);
	if (_is_polynomial(makesequence(fu,gen_x),contextptr)==1 && _is_polynomial(makesequence(u,gen_x),contextptr)==1){
	  gen FU=_symb2poly(makesequence(fu,gen_x),contextptr);
	  gen U=_symb2poly(makesequence(u,gen_x),contextptr);
	  if (FU.type==_VECT && U.type==_VECT){
	    vecteur vfu=*FU._VECTptr;
	    vecteur vu=*U._VECTptr;
	    int N=vfu.size()-1,M=vu.size()-1;
	    vecteur vfx(N/M+1);
	    for (;!vfu.empty();){
	      int n=vfu.size()-1,m=vu.size()-1;
	      if (n % m)
		break;
	      gen c=vfu[0]/pow(vu[0],n/m,contextptr);
	      vfx[N/M-n/m]=c;
	      vecteur vtmp;
	      gen cunm=_symb2poly(makesequence(c*pow(u,n/m),gen_x),contextptr);
	      submodpoly(vfu,gen2vecteur(cunm),vtmp);
	      vfu=*normal(vtmp,contextptr)._VECTptr;
	      vfu=trim(vfu,0);
	    }
	    if (vfu.empty()){
	      fx=_poly2symb(makesequence(vfx,gen_x),contextptr);
	      return true;
	    }
	  }
	}
	decompose_plus(*u._SYMBptr->feuille._VECTptr,gen_x,non_constant,alpha,contextptr);
	if (non_constant.empty()) return false; // setsizeerr(gettext("in is_rewritable_as_f_of_f 2"));
	if (!is_zero(alpha)){
	  gen tmpu,tmpfx;
	  tmpu=_plus(non_constant,contextptr);
	  if (!is_rewritable_as_f_of0(fu,tmpu,tmpfx,gen_x,contextptr))
	    return in_is_rewritable_as_f_of(fu,u,fx,gen_x,contextptr);;
	  fx=complex_subst(tmpfx,gen_x,gen_x-alpha,contextptr);
	  if (!has_i(fx)) // FIX for int(x^3/sqrt(1-x^2),x,-1,0);
	    return true;
	}
      }
    }
    return in_is_rewritable_as_f_of(fu,u,fx,gen_x,contextptr);
  }

  bool is_rewritable_as_f_of(const gen & fu_,const gen & u,gen & fx,const gen & gen_x,GIAC_CONTEXT){
    gen tempu=identificateur(" u");
    gen fu=complex_subst(fu_,u,tempu,contextptr);
    if (is_undef(fu) || !is_rewritable_as_f_of0(fu,u,fx,gen_x,contextptr))
      return false;
    fx=complex_subst(fx,tempu,gen_x,contextptr);
    return true;
  }    

  gen firstcoefftrunc(const gen & e){
    if (e.type==_FRAC)
      return fraction(firstcoefftrunc(e._FRACptr->num),firstcoefftrunc(e._FRACptr->den));
    if (e.type==_POLY)
      return firstcoeff(*e._POLYptr).trunc1();
    return e;
  }

  // special version of lvarx that does not remove cst powers
  vecteur lvarxpow(const gen &e,const gen & x){
    const vecteur & v=lvar(e);
    vecteur res;
    vecteur::const_iterator it=v.begin(),itend=v.end();
    for (;it!=itend;++it){
      if (contains(*it,x))
	res.push_back(*it);
    }
    // do lvar again to comprim the first arg of ^
    return lvar(res);
  }

  gen invexptoexpneg(const gen& g,GIAC_CONTEXT){
    if (g.type==_SYMB && g._SYMBptr->sommet==at_exp)
      return exp(-g._SYMBptr->feuille,contextptr);
    else
      return symb_inv(g);
  }

  gen integrate_gen_rem(const gen & e_orig,const gen & x_orig,gen & remains_to_integrate,int intmode,GIAC_CONTEXT){
    if (x_orig.type!=_IDNT){
      identificateur x(" x");
      gen e=subst(e_orig,x_orig,x,false,contextptr);
      e=integrate_id_rem(e,x,remains_to_integrate,contextptr,intmode);
      remains_to_integrate=quotesubst(remains_to_integrate,x,x_orig,contextptr);
      return quotesubst(e,x,x_orig,contextptr);
    }
    return integrate_id_rem(e_orig,x_orig,remains_to_integrate,contextptr,intmode);
  }

  static bool integrate_step0(gen & e,const gen & gen_x,vecteur & l1,vecteur & m1,gen & res,gen & remains_to_integrate,GIAC_CONTEXT,int intmode){
    const identificateur & id_x=*gen_x._IDNTptr;
    vecteur l2,m2,l3,l4;
    const_iterateur it=l1.begin(),itend=l1.end();
    int i=0;
    for (;it!=itend;++it,++i){
      gen tmp=it->_SYMBptr->feuille;
      identificateur tmpi(" s"+print_INT_(i));
      l2.push_back(tmpi*tmp);
      l3.push_back(tmpi);
      l4.push_back(symbolic(at_sign,tmp));
    }
    it=m1.begin(),itend=m1.end();
    for (;it!=itend;++it,++i){
      l1.push_back(*it);
      gen tmp=it->_SYMBptr->feuille;
      identificateur tmpi(" s"+print_INT_(i));
      l2.push_back(tmpi);
      l3.push_back(tmpi);
      l4.push_back(*it);
    }      
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("Warning, integration of abs or sign assumes constant sign by intervals (correct if the argument is real):\nCheck ") << l1 << '\n';
#else
    (void)0;
#endif
    e=complex_subst(e,l1,l2,contextptr);
    res=integrate_id_rem(e,gen_x,remains_to_integrate,contextptr,intmode);
    gen resadd;
    if (is_undef(res)) return true;
    // check what happens when si==0
    for (int j=0;j<i;++j){
      gen val=l4[j],a,b,r;
      if (val.is_symb_of_sommet(at_sign)){
	gen val2=val._SYMBptr->feuille;
	if (val2.is_symb_of_sommet(at_sin) || val2.is_symb_of_sommet(at_tan))
	  val2=val2._SYMBptr->feuille;
	bool warn=true;
	if (is_linear_wrt(val2,gen_x,a,b,contextptr) && ((has_evalf(a,r,1,contextptr) && has_evalf(b,r,1,contextptr)) || lvar(res)==lidnt(res))){
	  warn=val._SYMBptr->feuille!=val2;
	  r=-b/a;
	  vecteur l5(l4);
#if 1
	  l5[j]=1;
	  gen limsup=subst(res,l3,l5,false,contextptr);
	  l5[j]=-1;
	  gen liminf=subst(res,l3,l5,false,contextptr);
#else
	  l5[j]=1;
	  bool dolim=l3.size()==1 && l5.size()==1 && l3.front().type==_IDNT;
	  gen limsup=dolim?limit(res,*l3.front()._IDNTptr,l5.front(),0,contextptr):subst(res,l3,l5,false,contextptr);
	  l5[j]=-1;
	  gen liminf=dolim?limit(res,*l3.front()._IDNTptr,l5.front(),0,contextptr):subst(res,l3,l5,false,contextptr);
#endif
	  gen tmp=ratnormal((limit(liminf,id_x,r,-1,contextptr)-limit(limsup,id_x,r,1,contextptr))/2,contextptr)*val;
	  if (is_undef(tmp) || is_inf(tmp))
#ifndef HP39 /* HP39_PRUNED_WARN */
	    *logptr(contextptr) << gettext("Unable to cancel step at ")+r.print(contextptr) + " of " << limsup << "-" << liminf << '\n';
#else
	    (void)0;
#endif
	  else
	    resadd += tmp;
	}
	if (warn)
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << gettext("Discontinuities at zeroes of ") << val._SYMBptr->feuille << " were not checked" << '\n';
#else
	  (void)0;
#endif
      }
    }
    remains_to_integrate=complex_subst(remains_to_integrate,l3,l4,contextptr);
    res=resadd+complex_subst(res,l3,l4,contextptr);
    return true;
  }

  static bool detect_inv_trigln(gen & e,vecteur & rvar,const gen & gen_x,gen & res,gen & remains_to_integrate,bool additional_check,int intmode,GIAC_CONTEXT){
    const_iterateur rvt=rvar.begin(),rvtend=rvar.end();
    for (;rvt!=rvtend;++rvt){
      if (rvt->type!=_SYMB)
	continue;
      int rvtt=equalposcomp(inverse_tab_op,rvt->_SYMBptr->sommet);
      if (!rvtt || rvtt==3 || rvtt==7) // exclude atan and atanh
	continue;
      rvtt=equalposcomp(primitive_tab_op,rvt->_SYMBptr->sommet);
      if (rvtt>7){
	unary_function_ptr inverse_sommet=primitive_tab_op[rvtt-8];
	gen feuille=rvt->_SYMBptr->feuille,a,b;
	if (!is_linear_wrt(feuille,gen_x,a,b,contextptr))
	  continue;
	if (additional_check){
	  // Additionaly check that e is polynomial wrt x
	  identificateur tmpidnt(" t");
	  gen tmpcheck=subst(e,*rvt,tmpidnt,false,contextptr);
	  vecteur vx2(rlvarx(tmpcheck,gen_x));
	  if ( vx2.size()>1)
	    continue;
	  if (vx2.size()){
	    lvar(tmpcheck,vx2);
	    fraction ftemp=sym2r(tmpcheck,vx2,contextptr);
	    if (ftemp.den.type==_POLY && ftemp.den._POLYptr->lexsorted_degree())
	      continue;
	  }
	}
	// make the change of var ln[ax+b]=t -> x=rdiv(exp(t)-b,a)
	gen tmprem,tmpres,tmpe,xt,dxt,sqrtxt;
	xt=rdiv(symbolic(inverse_sommet,gen_x)-b,a,contextptr);
	dxt=derive(xt,gen_x,contextptr);
	if (is_undef(dxt)){
	  res=dxt;
	  return true;
	}
	// should add sqrt(1-.^2)
	vecteur substin(makevecteur(gen_x,*rvt));
	vecteur substout(makevecteur(xt,gen_x));
	if ((rvtt==8 || rvtt==9)){
	  vecteur tmpv=lop(e,at_pow);
	  for (unsigned tmpi=0;tmpi<tmpv.size();++tmpi){
	    gen tmpvi=tmpv[tmpi]._SYMBptr->feuille;
	    if (tmpvi.type==_VECT && tmpvi._VECTptr->size()==2){
	      gen tmpvi0=tmpvi._VECTptr->front();
	      if (ratnormal(tmpvi0-1+pow(a*gen_x+b,2,contextptr),contextptr)==0){
		substin.push_back(tmpv[tmpi]);
		substout.push_back(pow(symbolic(rvtt==8?at_cos:at_sin,gen_x),2*tmpvi._VECTptr->back(),contextptr));
	      }
	    }
	  }
	}
	tmpe=ratnormal(complex_subst(e,substin,substout,contextptr)*dxt,contextptr);
	if ( (intmode & 2)==0)
	  gprintf(step_ratfracchgvar,gettext("Integrate %gen, change of variable %gen->%gen, new integral %gen"),makevecteur(e,gen_x,xt,tmpe),contextptr);
	tmpres=linear_integrate_nostep(tmpe,gen_x,tmprem,intmode,contextptr);
	if ( (intmode & 2)==0)
	  gprintf(step_backsubst,gettext("Back substitution %gen->%gen in %gen"),makevecteur(gen_x,*rvt,tmpres),contextptr);
	remains_to_integrate=complex_subst(rdiv(tmprem,dxt,contextptr),gen_x,*rvt,contextptr);
	// replace tan(asin/2) or tan(acos/2) and cos(asin) and sin(acos)
	if ((rvtt==8 || rvtt==9) && has_op(tmpres,*at_tan))
	  tmpres=tan2sincos2(tmpres,contextptr);
	tmpres=_texpand(tmpres,contextptr);
	res=complex_subst(tmpres,substout,substin,contextptr);
	return true;
      }
    }
    return false;
  }

  gen integrate_id_rem(const gen & e_orig,const gen & gen_x,gen & remains_to_integrate,GIAC_CONTEXT){
    return integrate_id_rem(e_orig,gen_x,remains_to_integrate,contextptr,0);
  }

  gen add_lnabs(const gen & g,GIAC_CONTEXT){
    return symbolic(at_ln,abs(g,contextptr));
  }

  void surd2pow(const gen & e,vecteur & subst1,vecteur & subst2,GIAC_CONTEXT){
    vecteur l1surd(lop(e,at_surd));
    vecteur l2surd(l1surd);
    for (unsigned i=0;i<l1surd.size();++i){
      gen & g=l2surd[i];
      if (g._SYMBptr->feuille.type==_VECT && g._SYMBptr->feuille._VECTptr->size()==2){
	vecteur gv=*g._SYMBptr->feuille._VECTptr;
	gv=makevecteur(gv[0],inv(gv[1],contextptr));
	g=_pow(gen(gv,_SEQ__VECT),contextptr);//symbolic(at_pow,gen(gv,_SEQ__VECT));
      }
    }
    vecteur l1NTHROOT(lop(e,at_NTHROOT));
    vecteur l2NTHROOT(l1NTHROOT);
    for (unsigned i=0;i<l1NTHROOT.size();++i){
      gen & g=l2NTHROOT[i];
      if (g._SYMBptr->feuille.type==_VECT && g._SYMBptr->feuille._VECTptr->size()==2){
	vecteur gv=*g._SYMBptr->feuille._VECTptr;
#if defined GIAC_GGB
	  gv=makevecteur(subst(gv[1],l1NTHROOT,l2NTHROOT,false,contextptr),inv(gv[0],contextptr));
#else
	  gv=makevecteur(gv[1],inv(gv[0],contextptr));
#endif
	g=_pow(gen(gv,_SEQ__VECT),contextptr);//symbolic(at_pow,gen(gv,_SEQ__VECT));
      }
    }
    subst1=mergevecteur(l1surd,l1NTHROOT);
    subst2=mergevecteur(l2surd,l2NTHROOT);
    if (!subst1.empty())
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("Temporary replacing surd/NTHROOT by fractional powers") << '\n';
#else
      (void)0;
#endif
  }

  bool is_elementary(const vecteur & v,const gen & x){
    const_iterateur it=v.begin(),itend=v.end();
    for (;it!=itend;++it){
      if (*it==x)
	continue;
      if (!it->is_symb_of_sommet(at_exp) && (!it->is_symb_of_sommet(at_ln)) )
	return false;
    }
    return true;
  }

  bool when2sign(gen &e,const gen &gen_x,GIAC_CONTEXT){
    vecteur lwhen(lop(e,at_when));
    if (!lwhen.empty()) lwhen=lvarx(lwhen,gen_x);
    if (!lwhen.empty()){
      vecteur l2;
      const_iterateur it=lwhen.begin(),itend=lwhen.end();
      int i=0;
      for (;it!=itend;++it,++i){
	gen tmp=it->_SYMBptr->feuille,repl;
	if (tmp.type!=_VECT || tmp._VECTptr->size()!=3)
	  return false;
	vecteur & whenargs = *tmp._VECTptr;
	tmp = whenargs[0];
	if ( (tmp.is_symb_of_sommet(at_superieur_strict) || 
	     tmp.is_symb_of_sommet(at_superieur_egal) ) &&
	     (repl=tmp._SYMBptr->feuille).type==_VECT && repl._VECTptr->size()==2){
	  repl=repl._VECTptr->back()-repl._VECTptr->front();
	  repl=(symbolic(at_sign,repl)+1)/2;
	}
	else {
	  repl=symbolic(at_same,gen(makevecteur(tmp,0),_SEQ__VECT));
	  repl=symbolic(at_sign,repl);
	}
	l2.push_back(whenargs[1]+repl*(whenargs[2]-whenargs[1]));
      }
      e=complex_subst(e,lwhen,l2,contextptr);      
    }
    return true;
  }

  // intmode bit 0 is used for sqrt int control, bit 1 control step/step info
  // bit 2 = 1 to avoid Risch call
  gen integrate_id_rem(const gen & e_orig,const gen & gen_x,gen & remains_to_integrate,GIAC_CONTEXT,int intmode){
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate id_rem ") << e_orig << '\n';
#else
    (void)0;
#endif
#endif
    remains_to_integrate=0;
    gen e(e_orig);
    // Additional check: atan/asin in degree/grad
    if (angle_mode(contextptr)){
      if (has_op(e,*at_asin)|| has_op(e,*at_atan) || has_op(e,*at_acos))
	return undeferr("Inverse trigonometric functions are supported in radian mode only.");
    }
    // Step -3: replace when by piecewise
    e=when2piecewise(e,contextptr);
    e=Heavisidetopiecewise(e,contextptr); // e=Heavisidetosign(e,contextptr);
    if (is_constant_wrt(e,gen_x,contextptr) && lop(e,at_sign).empty())
      return e*gen_x;
    if (e.type!=_SYMB) {
      remains_to_integrate=zero;
      if (e==gen_x)
	return rdiv(pow(e,2),plus_two,contextptr);
      else
	return e*gen_x;
    }
    // Step -2: piecewise
    vecteur lpiece(lop(e,at_piecewise));
    if (!lpiece.empty()) lpiece=lvarx(lpiece,gen_x);
    if (!lpiece.empty()){
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("Warning: piecewise indefinite integration does not return a continuous antiderivative") << '\n';
#else
      (void)0;
#endif
      gen piece=lpiece.front();
      if (piece.is_symb_of_sommet(at_piecewise))
	return integrate_piecewise(e,piece,gen_x,remains_to_integrate,contextptr,intmode);
    }
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate step -2 ") << e << '\n';
#else
    (void)0;
#endif
#endif
    // Step -1: replace ifte(a,b,c) by b+sign(a==0)*(c-b)
    // if a is A1>A2 or A1>=A2 condition, the sign(a==0) is replaced by (sign(A2-A1)+1)/2
    if (!when2sign(e,gen_x,contextptr))
      return gensizeerr(gettext("Bad when ")+e.print(contextptr));
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate step 0 ") << e << '\n';
#else
    (void)0;
#endif
#endif
    // Step 0: replace abs(var_dep_x) with sign*var_dep_x
    // and then sign() with a constant
    gen res;
    vecteur l1(lop(e,at_abs)),m1(lop(e,at_sign));
    if (!l1.empty()) l1=lvarx(l1,gen_x); 
    if (!m1.empty()) m1=lvarx(m1,gen_x);
    if (!l1.empty() || !m1.empty()){
      if (integrate_step0(e,gen_x,l1,m1,res,remains_to_integrate,contextptr,intmode))
	return res;
    }
    // Step1: detection of some unary_op[linear fcn]
    if (e.is_symb_of_sommet(at_inv) && e._SYMBptr->feuille.is_symb_of_sommet(at_pow)){
      gen f=e._SYMBptr->feuille._SYMBptr->feuille;
      if (f.type==_VECT && f._VECTptr->size()==2){
	gen b=f._VECTptr->back();
	if (!is_integer(b) && b.type!=_FRAC)
	  e=symbolic(at_pow,makevecteur(f._VECTptr->front(),-b));
      }
    }
    unary_function_ptr u=e._SYMBptr->sommet;
    gen f=e._SYMBptr->feuille,a,b;
    // particular case for ^, _FUNCnd arg must be constant
    if ( ((intmode & 4)==0) && u==at_pow && f[0].is_symb_of_sommet(at_pow)){
      e=symbolic(at_pow,makesequence(f[0]._SYMBptr->feuille[0],f[0]._SYMBptr->feuille[1]*f[1]));
      return integrate_id_rem(e,gen_x,remains_to_integrate,contextptr,intmode);
    }
    if ( (u==at_pow) && is_constant_wrt(f._VECTptr->back(),gen_x,contextptr) && is_linear_wrt(f._VECTptr->front(),gen_x,a,b,contextptr) ){
      if ( (intmode & 2)==0)
	gprintf(step_linear,gettext("Integrate %gen, a linear expression u=%gen to a constant power n=%gen,\nIf n=-1 then ln(u)/a else u^(n+1)/((n+1)*%gen)"),makevecteur(e,a*gen_x+b,f._VECTptr->back(),a),contextptr);
      b=f._VECTptr->back();
      if (is_minus_one(b))
	return rdiv(lnabs(f._VECTptr->front(),contextptr),a,contextptr);
      return rdiv(pow(f._VECTptr->front(),b+plus_one,contextptr),a*(b+plus_one),contextptr);
    }
    if ( (u==at_surd) && is_constant_wrt(f._VECTptr->back(),gen_x,contextptr) && is_linear_wrt(f._VECTptr->front(),gen_x,a,b,contextptr) ){
      if ( (intmode & 2)==0)
	gprintf(step_linear,gettext("Integrate %gen, a linear expression u=%gen to a constant power n=1/%gen,\nIf n=-1 then ln(u)/a else u^(n+1)/((n+1)*%gen)"),makevecteur(e,a*gen_x+b,f._VECTptr->front(),a),contextptr);
      b=f._VECTptr->back();
      if (is_minus_one(b))
	return rdiv(lnabs(f._VECTptr->front(),contextptr),a,contextptr);
      return f._VECTptr->front()*symbolic(at_surd,f)/(a+a/b);
    }
    if ( (u==at_NTHROOT) && is_constant_wrt(f._VECTptr->front(),gen_x,contextptr) && is_linear_wrt(f._VECTptr->back(),gen_x,a,b,contextptr) ){
      if ( (intmode & 2)==0)
	gprintf(step_linear,gettext("Integrate %gen, a linear expression u=%gen to a constant power n=1/%gen,\nIf n=-1 then ln(u)/a else u^(n+1)/((n+1)*%gen)"),makevecteur(e,a*gen_x+b,f._VECTptr->front(),a),contextptr);
      b=f._VECTptr->front();
      if (is_minus_one(b))
	return rdiv(lnabs(f._VECTptr->back(),contextptr),a,contextptr);
      return f._VECTptr->back()*symbolic(at_NTHROOT,f)/(a+a/b);
    }
#if 1 // ndef EMCC // re-enabled Aug. 2015 for integrate(1/surd(x^2,3),x,-1,1)
    if (has_op(e,*at_surd) || has_op(e,*at_NTHROOT)){
      vecteur subst1,subst2;
      surd2pow(e,subst1,subst2,contextptr);
      gen g=subst(e,subst1,subst2,false,contextptr);
      g=integrate_id_rem(g,gen_x,remains_to_integrate,contextptr,intmode | 4);
      remains_to_integrate=subst(remains_to_integrate,subst2,subst1,false,contextptr);
      g=subst(g,subst2,subst1,false,contextptr);
      return g;
    }
#endif
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate step 1 ") << e << '\n';
#else
    (void)0;
#endif
#endif
    if (u==at_sum && f.type==_VECT && f._VECTptr->size()==4){
      vecteur & fv=*f._VECTptr;
      if (!is_zero(derive(fv[1],gen_x,contextptr)))
	return gensizeerr("Mute variable of sum depends on integration variable");
      if (!is_zero(derive(fv[2],gen_x,contextptr)) || !is_zero(derive(fv[3],gen_x,contextptr)) )
	return gensizeerr("Boundaries of sum depends on integration variables");
      if (is_inf(fv[2])||is_inf(fv[3]))
#ifndef HP39 /* HP39_PRUNED_WARN */
	*logptr(contextptr) << "Warning: assuming integration and sum commutes" << '\n';
#else
	(void)0;
#endif
      gen res=integrate_id_rem(fv[0],gen_x,remains_to_integrate,contextptr,intmode);
      res=_sum(makesequence(res,fv[1],fv[2],fv[3]),contextptr);
      if (!is_zero(remains_to_integrate))
	remains_to_integrate=_sum(makesequence(remains_to_integrate,fv[1],fv[2],fv[3]),contextptr);
      return res;
    }
    // unary op only
    int s=equalposcomp(primitive_tab_op,u);
    if (s && is_linear_wrt(f,gen_x,a,b,contextptr) ){
      if ( integral_trace_enabled(intmode,contextptr))
	gprintf(step_funclinear,gettext("Integrate %gen: function %gen applied to a linear expression u=%gen, result %gen"),makevecteur(e,primitive_tab_op[s-1],a*gen_x+b,primitive_tab_primitive[s-1](a*gen_x+b,contextptr)/a),contextptr);      
      return rdiv(primitive_tab_primitive[s-1](f,contextptr),a,contextptr);
    }
    // Step2: detection of f(u)*u' 
    vecteur v(1,gen_x);
    rlvarx(e,gen_x,v);
    // detect constants and gcd for linear args
    gen curgcd(v.size()<=2?1:0); bool allsame=true;
    for (int i=1;i<v.size();++i){
      if (v[i].type!=_SYMB)
	continue;
      gen vf=v[i]._SYMBptr->feuille;
      gen vf1=derive(vf,gen_x,contextptr);
      vf1=ratnormal(vf1,contextptr);
      if (is_zero(vf1) && gen_x.type==_IDNT){
	vf=limit(vf,*gen_x._IDNTptr,0,1,contextptr);
	if (!is_undef(vf)){
	  gen e1=complex_subst(e,v[i],v[i]._SYMBptr->sommet(vf,contextptr),contextptr);
	  vecteur w(1,gen_x);
	  rlvarx(e1,gen_x,w);
	  if (w.size()<v.size()){
	    v=w;
	    e=e1;
	  }
	}
      }
      if (!is_constant_wrt(vf1,gen_x,contextptr)){
	curgcd=1;
	break;
      }
      if (vf1.type==_VECT) 
	vf1=_gcd(vf1,contextptr);
      if (curgcd!=0 && vf1!=curgcd){
	allsame=false;
      }
      curgcd=gcd(vf1,curgcd);
    }
    if (!allsame && curgcd==1){ // translate if exists b!=0 with f(x+b)
      for (int i=1;i<v.size();++i){
	if (v[i].type!=_SYMB)
	  continue;
	gen vf=v[i]._SYMBptr->feuille,a,b;
	if (is_linear_wrt(vf,gen_x,a,b,contextptr) && (a==1||a==-1)){ 
	  if (b==0) break; // 
	  gen e1=complex_subst(e,gen_x,a*(gen_x-b),contextptr);
	  gen E1=integrate_id_rem(e1,gen_x,remains_to_integrate,contextptr,intmode);
	  remains_to_integrate=complex_subst(remains_to_integrate,gen_x,a*gen_x+b,contextptr);
	  E1=complex_subst(E1,gen_x,a*gen_x+b,contextptr);
	  return a*E1/curgcd;
	}
      }
    }
    if (!allsame && curgcd!=0 && curgcd!=1){
      gen e1=complex_subst(e,gen_x,inv(curgcd,contextptr)*gen_x,contextptr);
      v=vecteur(1,gen_x);
      rlvarx(e1,gen_x,v);
      vecteur vrep(v);
      for (int i=1;i<v.size();++i){
	if (v[i].type!=_SYMB)
	  continue;
	gen vf=expand(ratnormal(v[i]._SYMBptr->feuille,contextptr),contextptr);
	vrep[i]=symbolic(v[i]._SYMBptr->sommet,vf);
      }
      if (v!=vrep) e1=complex_subst(e1,v,vrep,contextptr);
      gen E1=integrate_id_rem(e1,gen_x,remains_to_integrate,contextptr,intmode);
      remains_to_integrate=complex_subst(remains_to_integrate,gen_x,curgcd*gen_x,contextptr);
      E1=complex_subst(E1,gen_x,curgcd*gen_x,contextptr);
      return E1/curgcd;
    }
    if (!lop(v,at_rootof).empty()){
      remains_to_integrate=e_orig;
      return 0;
    }
    int rvarsize=int(v.size());
    if (rvarsize>1){
      gen e2=_texpand(e,contextptr);
      if (is_undef(e2))
	e2=e;
      vecteur v2(1,gen_x);
      rlvarx(e2,gen_x,v2);
      if (v2.size()<rvarsize){
	e=e2;
	v=v2;
	rvarsize=int(v2.size());
      }
      if (rvarsize==2){
	e2=simplifier(e,contextptr);
	v2.clear();
	v2.push_back(gen_x);
	rlvarx(e2,gen_x,v2);
	if (v2.size()==1 || (v2.size()==2 && taille(v2[1],100)<taille(v[1],100))){
	  e=e2;
	  v=v2;
	}
      }
    }
    // gen_sort_f(v.begin(),v.end(),islesscomplexthanf);      
    vecteur rvar=v;
    gen fu,fx;
    bool chkevenodd=true; int evenodd=-1;
    if (rvarsize<=TRY_FU_UPRIME){ // otherwise no hope
      const_iterateur it=v.begin()+1,itend=v.end();
      for (int pos=1;pos<=v.size();++it,++pos){
	gen u;
	if (pos==v.size()){
	  if (!chkevenodd || rvar.size()==1)
	    break;
	  if (evenodd==-1)
	    evenodd=is_even_odd(e,gen_x,contextptr); 
	  if (evenodd!=2)
	    break;
	  u=pow(gen_x,2);
	}
	else
	  u=*it;
	if (u.is_symb_of_sommet(at_fsolve) || u.is_symb_of_sommet(at_equal) || u.is_symb_of_sommet(at_of))
	  continue;
	if (!u.is_symb_of_sommet(at_pow))
	  chkevenodd=false;
	u=lvar_ratnormal(u,contextptr);
	gen df=derive(u,gen_x,contextptr);
	gen tmprem;
	fu=rdiv(e,df,contextptr);
	{
	  gen e2=_texpand(ratnormal(fu,contextptr),contextptr);
	  if (!is_undef(e2)){
	    vecteur v2=lvarx(e2,gen_x),vf=lvarx(fu,gen_x); 
	    if (v2.size()<vf.size())
	      fu=e2;
	  }
	}
	fu=ratnormal(recursive_ratnormal(fu,contextptr),contextptr);
	fu=eval(fu,1,contextptr);
	if ((is_undef(fu) || is_inf(fu)) && is_zero(ratnormal(df,contextptr))){
	  // u is constant -> find the value
	  tmprem=subst(u,gen_x,zero,false,contextptr);
	  e=subst(e,u,tmprem,false,contextptr);
	  return integrate_id_rem(e,gen_x,remains_to_integrate,contextptr,intmode | 2);
	}
	if (is_undef(fu) || is_inf(fu))
	  continue;
	bool issin=u.is_symb_of_sommet(at_sin),iscos=u.is_symb_of_sommet(at_cos);
	if (iscos)
	  fu=_trigcos(tan2sincos(fu,contextptr),contextptr);
	if (issin)
	  fu=_trigsin(tan2sincos(fu,contextptr),contextptr);
	if (u.is_symb_of_sommet(at_tan))
	  fu=_trigtan(fu,contextptr);
	if (u.is_symb_of_sommet(at_atan) 
	    // ?additional check with contains to avoid recursion in int by part
	    && !equalposcomp(lvar(e),u) 	  
	    ){
	  // ? change of variable with argument of atan
	  gen argatan=u._SYMBptr->feuille,a,b;
	  if (is_linear_wrt(argatan,gen_x,a,b,contextptr)){
	    // t=atan(a*gen_x+b), gen_x=(tan(t)-b)/a
	    gen ck=subst(fu,makevecteur(u,gen_x,sqrt(pow(a*gen_x+b,2)+1,contextptr)),makevecteur(gen_x,(symbolic(at_sin,gen_x)/symbolic(at_cos,gen_x)-b)/a,symb_inv(symb_cos(gen_x))),false,contextptr);
	    // gen xval=assumeeval(gen_x,contextptr);
	    // giac_assume(symb_and(symb_superieur_egal(gen_x,0),symb_inferieur_egal(gen_x,cst_pi_over_2)),contextptr);
	    ck=linear_integrate_nostep(ck,gen_x,tmprem,intmode,contextptr);
	    // restorepurge(xval,gen_x,contextptr);
	    if (is_zero(tmprem)){
	      ck=complex_subst(ck,gen_x,u,contextptr);
	      return ck;
	    }
	  }
	}
	bool tst=is_rewritable_as_f_of(fu,u,fx,gen_x,contextptr);
	if (tst && (issin || iscos)){
	  gen fx1=ratnormal(fx/2/gen_x),fx2,fx21;
	  if (is_rewritable_as_f_of(fx1,pow(gen_x,2),fx2,gen_x,contextptr)){ // attempt with cos^2 or sin^2
	    fx2=recursive_ratnormal(fx2,contextptr);
	    gen fx21=recursive_ratnormal(subst(-fx2,gen_x,1-gen_x,false,contextptr),contextptr);
	    int t1=taille(fx2,256),t2=taille(fx21,256);
	    if (t2<0.7*t1){
	      if (issin) u=symb_cos(u._SYMBptr->feuille); else u=symb_sin(u._SYMBptr->feuille);
	      fx2=fx21;
	    }
	    u=pow(u,2); fx=fx2;
	  }
	}
	if (tst){
	  if (taille(fx,256)>taille(e,255)){
	    vecteur fxv=lvarx(fx,gen_x);
	    if (has_op(fxv,*at_ln) || has_op(fxv,*at_atan))
	      tst=false;
	  }
	}
	if (tst){
	  if ( (intmode & 2)==0)
	    gprintf(step_fuuprime,gettext("Integration of %gen: f(u)*u' where f=%gen->%gen and u=%gen"),makevecteur(e,gen_x,fx,u),contextptr);
#if 0
	  // no abs, for integrate(cot(ln(x))/x,x), but has side effect...
	  // would be better to add implicit assumptions
	  bool save_do_lnabs=do_lnabs(contextptr);
	  do_lnabs(false,contextptr);
	  e=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
	  do_lnabs(save_do_lnabs,contextptr);
	  remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,*it,contextptr)*df;
	  e=complex_subst(e,gen_x,u,contextptr);
	  if (save_do_lnabs){
	    vector<const unary_function_ptr *> ln_tab(1,at_ln);
	    vector<gen_op_context> lnabs_tab(1,add_lnabs);
	    e=subst(e,ln_tab,lnabs_tab,true,contextptr);
	  }
	  return e;
#else
	  // ln() in integration should not be ln(abs()) if complex change of variable, example a:=-2/(2*i*exp(2*i*x)+2*i)*exp(2*i*x); b:=int(a); simplify(diff(b)-a);
	  bool b=do_lnabs(contextptr);
	  if (has_i(u)) do_lnabs(false,contextptr);
	  e=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
	  do_lnabs(b,contextptr);
	  remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,u,contextptr)*df;
	  bool batan=atan_tan_no_floor(contextptr);
	  atan_tan_no_floor(true,contextptr);
	  e=complex_subst(e,gen_x,u,contextptr);
	  atan_tan_no_floor(batan,contextptr);
	  // additional check for integrals like
	  // int(sqrt (1+x^(-2/3)),x,-1,0)
	  if (u.is_symb_of_sommet(at_pow)){
	    gen powarg=u[1],powa,powb;
	    if (is_linear_wrt(powarg,gen_x,powa,powb,contextptr) && !is_zero(powa)){
	      gen powx=-powb/powa;
	      // check derivative at powx+-1
	      gen check=derive(e,gen_x,contextptr)/e_orig;
	      check=ratnormal(check,contextptr);
	      gen chkplus=subst(check,gen_x,powx+1.0,false,contextptr);
	      gen chkminus=subst(check,gen_x,powx-1.0,false,contextptr);
	      bool tstplus=is_zero(chkplus+1,contextptr);		
	      bool tstminus=is_zero(chkminus+1,contextptr);		
	      if (tstplus){
		if (tstminus)
		  e=-e;
		else
		  e=-sign(gen_x,contextptr)*e;
	      }
	      else {
		if (tstminus)
		  e=sign(gen_x,contextptr)*e;
	      }
	    }
	  }
	  if (!lop(lvarx(remains_to_integrate,gen_x),at_rootof).empty()){
	    remains_to_integrate=e_orig;
	    return 0;
	  }
	  return e;
#endif
	}
	if (pos<v.size() && u.is_symb_of_sommet(at_pow)){ // no check with u=gen_x^2
	  v[it-v.begin()]=powexpand(*it,contextptr);
	  gen uit=lvar_ratnormal(*it,contextptr);
	  bool tst=is_rewritable_as_f_of(powexpand(fu,contextptr),uit,fx,gen_x,contextptr);
	  if (tst){
	    if (taille(fx,256)>taille(e,255)){
	      vecteur fxv=lvarx(fx,gen_x);
	      if (has_op(fxv,*at_ln) || has_op(fxv,*at_atan))
		tst=false;
	    }
	  }
	  if (tst){
	    if ( (intmode & 2)==0)
	      gprintf(step_fuuprime,gettext("Integration of %gen: f(u)*u' where f=%gen->%gen and u=%gen"),makevecteur(e,gen_x,fx,uit),contextptr);
	    e=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
	    remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,*it,contextptr)*df;
	    return complex_subst(e,gen_x,uit,contextptr);
	  }
	}
	if (u.type!=_SYMB)
	  continue;
	f=ratnormal(u._SYMBptr->feuille,contextptr); 
	// ratnormal added otherwise infinite recursion for int(1/sin(x^-1))
	if ( (f.type==_VECT) && (!f._VECTptr->empty()) )
	  f=f._VECTptr->front();
	if (f.type!=_SYMB)
	  continue;
	if (is_linear_wrt(f,gen_x,a,b,contextptr))
	  continue;
	df=derive(f,gen_x,contextptr);
	// if rvarsize==2 and f=(a*gen_x+b)/(c*gen_x+d), make the change of var
	// inf recurs will not happen, e=RAT(gen_x,function(RAT[gen_x]))
	// will be replaced with RAT(RAT[f],function(f))*RAT[f]
	// a simpler integral  
	gen A,B,C;
	if (rvarsize==2 && is_quadratic_wrt(inv(df,contextptr),gen_x,A,B,C,contextptr)&&is_zero(ratnormal(B*B-4*A*C,contextptr))){
	  A=2*A;
	  C=ratnormal(f*(A*gen_x+B),contextptr);
	  // f=C/(2*A*gen_x+B)
	  gen a,b;
	  if (is_linear_wrt(C,gen_x,a,b,contextptr)){ // always true
	    // f=(a*gen_x+b)/(A*gen_x+B)
	    C=gcd(gcd(a,b),gcd(A,B));
	    if (is_positive(-A,contextptr))
	      C=-C;
	    a=ratnormal(a/C); b=ratnormal(b/C); A=ratnormal(A/C); B=ratnormal(B/C);
	    // let f=x, gen_x=(B*x-b)/(-A*x+a)
	    e=subst(e,makevecteur(gen_x,f),makevecteur((B*gen_x-b)/(-A*gen_x+a),gen_x),false,contextptr)*(-A*b+B*a)/pow(gen_x*A-a,2);
	    e=linear_integrate_nostep(e,gen_x,tmprem,intmode,contextptr);
	    remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,f,contextptr);
	    return complex_subst(e,gen_x,f,contextptr);
	    
	  }
	}
	fu=recursive_ratnormal(rdiv(e,df,contextptr),contextptr); // changed from ratnormal, made 30/06/2021 for int((4/x^5)*cos((1/x^4)-6) );
	if (is_rewritable_as_f_of(fu,f,fx,gen_x,contextptr) && !is_undef(fx)){
	  if ( (intmode & 2)==0)
	    gprintf(step_fuuprime,gettext("Integration of %gen: f(u)*u' where f=%gen->%gen and u=%gen"),makevecteur(e,gen_x,fx,f),contextptr);
	  e=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
	  remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,f,contextptr)*df;
	  return complex_subst(e,gen_x,f,contextptr);
	}	  
      }
    }
#ifdef LOGINT
    *logptr(contextptr) << gettext("integrate step 2 ") << e << '\n';
#endif
    if (e.type!=_SYMB){
      if (e==gen_x)
	return pow(gen_x,2,contextptr)/2;
      else
	return e*gen_x;
    }
    // try with argument of the product or of a power
    v.clear();
    bool est_puissance;
    if (e._SYMBptr->sommet==at_pow){
      v=vecteur(1,e._SYMBptr->feuille._VECTptr->front());
      fu=pow(e._SYMBptr->feuille._VECTptr->front(),e._SYMBptr->feuille._VECTptr->back()-plus_one,contextptr);
      est_puissance=true;
    }
    else {
      if ( (e._SYMBptr->sommet==at_prod) && (e._SYMBptr->feuille.type==_VECT))
	v=*e._SYMBptr->feuille._VECTptr;
      est_puissance=false;
    }
    const_iterateur vt=v.begin(),vtend=v.end();
    for (int i=0;(i<TRY_FU_UPRIME) && (vt!=vtend);++vt,++i){
      gen tmprem,u=linear_integrate_nostep(*vt,gen_x,tmprem,intmode|2,contextptr);
      if (is_undef(u) || !is_zero(tmprem)){
	gen tst=*vt;
	if ((intmode&8)==0 && tst.is_symb_of_sommet(at_pow)){
	  gen vtbase=tst._SYMBptr->feuille[0],vtexpo=inv(tst._SYMBptr->feuille[1],contextptr);
	  if (vtexpo.type==_INT_ && vtexpo.val==4){
	    if (evenodd==-1)
	      evenodd=is_even_odd(e,gen_x,contextptr); 
	    if (evenodd==1){
	      gen tmp=complex_subst(e,gen_x,inv(gen_x,contextptr),contextptr);
	      gen root=complex_subst(tst,gen_x,inv(gen_x,contextptr),contextptr);
	      gen sroot=simplify(root,contextptr);
	      if (is_even_odd(sroot,gen_x,contextptr)){
		tmp=complex_subst(tmp,root,sroot,contextptr);
		tmp=-linear_integrate_nostep(tmp*pow(gen_x,-2,contextptr),gen_x,tmprem,intmode|2|8,contextptr);
		if (!is_undef(tmp) && is_zero(tmprem)){
		  tmp=simplifier(tmp,contextptr);
		  tmp=complex_subst(tmp,gen_x,inv(gen_x,contextptr),contextptr);
		  vecteur v=lop(tmp,at_pow);
		  vecteur w=gen2vecteur(simplify(v,contextptr));
		  tmp=complex_subst(tmp,v,w,contextptr);
		  return tmp;
		}
	      }
	    }
	  } 
	}
	continue;
      }
      if (!est_puissance){
	vecteur vv(v);
	vv.erase(vv.begin()+i,vv.begin()+i+1);
	fu=symbolic(at_prod,gen(vv,_SEQ__VECT));
      }
      gen cst=extract_cst(u,gen_x,contextptr);
      bool recur=rvarsize>2 && gen_x.type==_IDNT && strcmp(gen_x._IDNTptr->id_name,"t_nostep")==0 && u.is_symb_of_sommet(at_pow); // workaround for some stupid integrals like integrate(sin((d*x + c)^(2/3)*b + a)/(f*x + E),x);
      if (!recur && 
	  is_rewritable_as_f_of(fu,u,fx,gen_x,contextptr)){
	fx=cst*fx;
	if ( (intmode & 2)==0)
	  gprintf(step_fuuprime,gettext("Integration of %gen: f(u)*u' where f=%gen->%gen and u=%gen"),makevecteur(e,gen_x,fx,u),contextptr);
	gen e1=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
#if 1 // changed 2020 dec 13 for integrate(exp(t)*(t+1)^-2,t);
	if (is_zero(tmprem))
	  return complex_subst(e1,gen_x,u,contextptr);
#else
	remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,u,contextptr)*derive(u,gen_x,contextptr);
	return complex_subst(e1,gen_x,u,contextptr);
#endif
      }
      if (vt->is_symb_of_sommet(at_pow)){
	gen vtbase=vt->_SYMBptr->feuille[0],vtexpo=vt->_SYMBptr->feuille[1];
	if (vtexpo.type==_INT_ && vtexpo.val %2){ 
	  // for example *vt=x^9, retry with *vt=x^4
	  u=linear_integrate_nostep(pow(vtbase,vtexpo.val/2,contextptr),gen_x,tmprem,intmode|2,contextptr);
	  if (is_undef(u) || !is_zero(tmprem))
	    continue;
	  if (!est_puissance){
	    vecteur vv(v);
	    vv.erase(vv.begin()+i,vv.begin()+i+1);
	    fu=symbolic(at_prod,gen(vv,_SEQ__VECT));
	  }
	  cst=extract_cst(u,gen_x,contextptr);
	  fu=fu*pow(vtbase,vtexpo.val-vtexpo.val/2,contextptr);
	  if (is_rewritable_as_f_of(fu,u,fx,gen_x,contextptr)){
	    fx=cst*fx;
	    if ( (intmode & 2)==0)
	      gprintf(step_fuuprime,gettext("Integration of %gen: f(u)*u' where f=%gen->%gen and u=%gen"),makevecteur(e,gen_x,fx,u),contextptr);
	    e=linear_integrate_nostep(fx,gen_x,tmprem,intmode,contextptr);
	    remains_to_integrate=remains_to_integrate+complex_subst(tmprem,gen_x,u,contextptr)*derive(u,gen_x,contextptr);
	    return complex_subst(e,gen_x,u,contextptr);
	  }	  
	}
      }
    }
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate step 3 ") << e << '\n';
#else
    (void)0;
#endif
#endif
    // Step3: rational fraction?
    if (rvarsize==1){
      gen xvar(gen_x);
      return integrate_rational(e,gen_x,remains_to_integrate,xvar,intmode,contextptr);
    }
    bool do_risch=true;
    if (intmode & 4) do_risch=false;
    for (size_t i=0;i<rvar.size();++i){
      if (rvar[i].is_symb_of_sommet(at_pow)){
	do_risch=false;
	break;
      }
    }
    // minimal support for LambertW
    if (has_op(rvar,*at_LambertW)){
      vecteur vw(lop(rvar,at_LambertW));
      gen a,b;
      if (vw.size()==1 && is_linear_wrt(vw[0]._SYMBptr->feuille,gen_x,a,b,contextptr)){
	// W(ax+b) inside, change of variables ax+b=z*exp(z)
	// W(ax+b)=z, dx=(z+1)*exp(z)*dz/a
	vecteur substin(makevecteur(vw[0],gen_x));
	vecteur substout(makevecteur(gen_x,(gen_x*symbolic(at_exp,gen_x))));
	gen tmpe=complex_subst(e,substin,substout,contextptr)*(gen_x+1)*symbolic(at_exp,gen_x)/a,tmprem;
	gen tmpres=linear_integrate_nostep(tmpe,gen_x,tmprem,intmode,contextptr);
	substout[1]=symbolic(at_exp,gen_x); substin[1]=(a*gen_x+b)/vw[0];
	remains_to_integrate=complex_subst(tmprem,substout,substin,contextptr);
	res=complex_subst(tmpres,substout,substin,contextptr);
	return res;
      }
    }
    // square roots
    if ( (rvarsize==2) && (rvar.back().type==_SYMB) && (rvar.back()._SYMBptr->sommet==at_pow) ){
      // FIXME remove ==2, requires adding intmode parameter everywhere...
      if (integrate_sqrt(e,gen_x,rvar,res,remains_to_integrate,intmode,contextptr)==2){
	if ( (intmode & 1)==0 && is_zero(res)){
	  // try again with x->1/x?
	  gen e2=normal(-complex_subst(e,gen_x,inv(gen_x,contextptr),contextptr)/gen_x/gen_x,contextptr);
	  gen remains_to_integrate2,res2=integrate_id_rem(e2,gen_x,remains_to_integrate2,contextptr,1);
	  if (!is_zero(res2)){
	    res=complex_subst(res2,gen_x,inv(gen_x,contextptr),contextptr);
	    remains_to_integrate=-complex_subst(remains_to_integrate2,gen_x,inv(gen_x,contextptr),contextptr)/gen_x/gen_x;
	    return res;
	  }
	  remains_to_integrate=e;
	}
	return res;
      }
    }
    // detection of inv of trig or ln of a linear expression
    if (detect_inv_trigln(e,rvar,gen_x,res,remains_to_integrate,true,intmode,contextptr))
      return res;

    // integration by part?
    if ( (e._SYMBptr->sommet==at_prod) && (e._SYMBptr->feuille.type==_VECT)){
      const_iterateur ibp=e._SYMBptr->feuille._VECTptr->begin(),ibpend=e._SYMBptr->feuille._VECTptr->end();
      for (int j=0;ibp!=ibpend;++ibp,++j){
	int test;
	if (ibp->type!=_SYMB)
	  continue;
	if ( (ibp->_SYMBptr->sommet==at_pow) &&
	     (ibp->_SYMBptr->feuille._VECTptr->front().type==_SYMB) &&  
	     (ibp->_SYMBptr->feuille._VECTptr->back().type==_INT_) && 
	     (ibp->_SYMBptr->feuille._VECTptr->back().val>0) )
	  test=equalposcomp(inverse_tab_op,ibp->_SYMBptr->feuille._VECTptr->front()._SYMBptr->sommet);
	else
	  test=equalposcomp(inverse_tab_op,ibp->_SYMBptr->sommet);
	if (!test)
	  continue;
	vecteur ibpv(*e._SYMBptr->feuille._VECTptr);
	ibpv.erase(ibpv.begin()+j);
	gen ibpe=_prod(ibpv,contextptr);
#if 1
	gen tmpres,tmprem,tmpprimitive,tmp;
	tmpprimitive=linear_integrate_nostep(ibpe,gen_x,tmp,intmode|2,contextptr);
	if (is_zero(tmp)){ 
	  vecteur tmpv=rlvarx(tmpprimitive,gen_x);
	  unsigned tmpi=0;
	  for (;tmpi<tmpv.size();++tmpi){
	    if (tmpv[tmpi].type==_SYMB && equalposcomp(inverse_tab_op,tmpv[tmpi]._SYMBptr->sommet))
	      break;
	  }
	  if (tmpi==tmpv.size()){
	    if ( (intmode & 2)==0)
	      gprintf(step_bypart,gettext("Integration of %gen: by part, u*v'=%gen*(%gen)'"),makevecteur(e,*ibp,tmpprimitive),contextptr);
	    tmpres=tmpprimitive*derive(*ibp,gen_x,contextptr);
	    tmpres=recursive_normal(tmpres,true,contextptr);
	    tmpres=linear_integrate_nostep(tmpres,gen_x,tmprem,intmode,contextptr);
	    remains_to_integrate=-tmprem;
	    return tmpprimitive*(*ibp)-tmpres;
	  }
	}
#else
	vecteur tmpv(1,gen_x);
	lvar(ibpe,tmpv);
	tmpv.erase(tmpv.begin());
	if (lvarx(tmpv,gen_x).empty()){
	  gen tmpres,tmprem,tmpprimitive,tmp,xvar(gen_x);
	  tmpprimitive=integrate_rational(ibpe,gen_x,tmp,xvar,intmode,contextptr);
	  if (is_zero(tmp) && lvarx(tmpprimitive,gen_x)==vecteur(1,gen_x)){
	    tmpres=tmpprimitive*derive(*ibp,gen_x,contextptr);
	    tmpres=recursive_normal(tmpres,true,contextptr);
	    tmpres=linear_integrate_nostep(tmpres,gen_x,tmprem,intmode,contextptr);
	    remains_to_integrate=-tmprem;
	    return tmpprimitive*(*ibp)-tmpres;
	  }
	}
#endif
      }
    }
    else { // check for u'=1
      int test;
      if ( (e._SYMBptr->sommet==at_pow) && (e._SYMBptr->feuille._VECTptr->front().type==_SYMB) && (e._SYMBptr->feuille._VECTptr->back().type==_INT_) && (e._SYMBptr->feuille._VECTptr->back().val>0) )
	test=equalposcomp(inverse_tab_op,e._SYMBptr->feuille._VECTptr->front()._SYMBptr->sommet);
      else
	test=equalposcomp(inverse_tab_op,e._SYMBptr->sommet);
      if (test){
	if ( (intmode & 2)==0)
	  gprintf(step_bypart1,gettext("Integration of %gen by part of u*v' where u=1 and v=%gen'"),makevecteur(e,e),contextptr);
	gen tmpres,tmprem;
	tmpres=normal(derive(e,gen_x,contextptr),contextptr);
	tmpres=linear_integrate_nostep(gen_x*tmpres,gen_x,tmprem,intmode,contextptr);
	if (!has_i(e) && has_i(tmpres)){
	  remains_to_integrate=e;
	  return 0;
	}
	remains_to_integrate=-tmprem;
	return gen_x*e-tmpres;
      }
    }
    // additional check on e for f:= x*(x + 1)*(2*x*(x - (2*x**3 + 2*x**2 + x + 1)*log(x + 1))*exp(3*x**2) + (x**2*exp(2*x**2) - log(x + 1)**2)**2)/((x + 1)*log(x + 1)**2 - (x**3 + x**2)*exp(2*x**2))**2
    if (!is_elementary(rvar,gen_x) && detect_inv_trigln(e,rvar,gen_x,res,remains_to_integrate,false,intmode,contextptr))
      return res;

    // rewrite inv(exp)
    vector<const unary_function_ptr *> vsubstin(1,at_inv);
    vector<gen_op_context> vsubstout(1,invexptoexpneg);
    e=subst(e,vsubstin,vsubstout,true,contextptr); // changed to true for numint of programs (otherwise e becomes undef)
    // detection of denominator=independent of x
    v=lvarxwithinv(e,gen_x,contextptr);
    // search for nop (for nop[inv])
    if (!has_nop_var(v)){
      // additional check for non integer powers
      v=lop(lvar(e),at_pow);
      vecteur vx=lvarx(v,gen_x);
      if (vx.empty() || vx==vecteur(1,gen_x))
	return integrate_linearizable(e,gen_x,remains_to_integrate,intmode,true,contextptr);
      // second try with ^ rewritten as exp(ln)
      gen etmp=pow2expln(e,contextptr);
      v=lvarxwithinv(etmp,gen_x,contextptr);
      // search for nop (for nop[inv])
      if (!has_nop_var(v)){
	// additional check for non integer powers
	v=lop(lvar(etmp),at_pow);
	vecteur vx=lvarx(v,gen_x);
	if (vx.empty() || vx==vecteur(1,gen_x))
	  return integrate_linearizable(etmp,gen_x,remains_to_integrate,intmode,true,contextptr);
      }
    }
    // trigonometric fraction (or exp _FRAC), rewrite all elemnts of rvar as
    // tan of the common half angle, i.e. tan([coeff_trig*x+b]/2)
    int trig_fraction=-1; 
    gen coeff_trig;
    vecteur var(lvarx(e,gen_x));
    const_iterateur vart=var.begin(),vartend=var.end();
    for (;vart!=vartend;++vart){
      if (vart->type!=_SYMB){
	trig_fraction=false;
	continue;
      }
      int vartt=equalposcomp(primitive_tab_op,vart->_SYMBptr->sommet);
      if ( (!vartt) || (vartt>4) )
	trig_fraction=0;
      if (trig_fraction==-1){
          trig_fraction=vartt;
      }
      else {
          if (trig_fraction==4){
              if (vartt!=4)
                  trig_fraction=0;
          }
          else {
              if (vartt==4)
                  trig_fraction=0;
          }
      }
      if (trig_fraction ){ // trig of linear?
	gen a,b;
	if (!is_linear_wrt(vart->_SYMBptr->feuille,gen_x,a,b,contextptr)){
	  trig_fraction=false;
	  continue;
	}
	if (is_zero(coeff_trig))
	  coeff_trig=a;
	else {
	  gen quotient=ratnormal(rdiv(a,coeff_trig,contextptr),contextptr);
	  if (quotient.type==_INT_)
	    continue;
	  if ( (quotient.type==_FRAC) && (quotient._FRACptr->num.type==_INT_) && (quotient._FRACptr->den.type==_INT_) ){
	    coeff_trig=ratnormal(rdiv(coeff_trig,quotient._FRACptr->den,contextptr),contextptr);
	    continue;
	  }
	  if ( (quotient.type==_SYMB) && (quotient._SYMBptr->sommet==at_inv) && (quotient._SYMBptr->feuille.type==_INT_)){
	    coeff_trig=ratnormal(rdiv(coeff_trig,quotient._SYMBptr->feuille,contextptr),contextptr);
	    continue;
	  }
	  trig_fraction=false;
	}
      } // end if (trig_fraction)
    }
    if (trig_fraction){
      bool b=do_lnabs(contextptr);
      if (has_i(e))
	do_lnabs(false,contextptr);
      res=integrate_trig_fraction(e,gen_x,var,coeff_trig,trig_fraction,remains_to_integrate,intmode,contextptr);
      do_lnabs(b,contextptr);
      return res;
    }
    if (!do_risch){
      // Propfrac step
      gen nd=_fxnd(e,contextptr);
      if (nd.type==_VECT && nd._VECTptr->size()==2){
	gen num=nd[0],den=nd[1];
	vecteur propf=lvarx(den,gen_x);
	gen_sort_f(propf.begin(),propf.end(),islesscomplexthanf);
	nd=_quorem(makesequence(num,den,propf.back()),contextptr);
	if (nd.type==_VECT && nd._VECTptr->size()==2){
	  gen q=nd[0],r=nd[1];
	  if (!is_zero(q) && !is_zero(r)){
	    gen tmprem=0,tmpres;
	    tmpres = integrate_id_rem(q,*gen_x._IDNTptr,tmprem,contextptr,1);
	    // remains_to_integrate += tmprem; tmprem=0;
	    if (is_zero(tmprem)){
	      tmpres += integrate_id_rem(r/den,*gen_x._IDNTptr,tmprem,contextptr,1);	    
	      // remains_to_integrate += tmprem;
	      if (is_zero(tmprem))
		return res+tmpres;
	    }
	  }
	}
      }
      remains_to_integrate+=e;
      return 0;
    }
    // finish by calling the Risch algorithm
    if ( (intmode & 2)==0)
      gprintf(step_risch,gettext("Integrate %gen, no heuristic found, running Risch algorithm"),makevecteur(e),contextptr);
    res=risch(e,*gen_x._IDNTptr,remains_to_integrate,contextptr);
    if (!is_zero(remains_to_integrate) && taille(e,100)>taille(remains_to_integrate,100)){
      e=remains_to_integrate;
      res += integrate_id_rem(e,*gen_x._IDNTptr,remains_to_integrate,contextptr,0);
    }
    return res;
  }

  gen linear_integrate(const gen & e,const gen & x,gen & remains_to_integrate,int intmode,GIAC_CONTEXT){
    gen ee(normalize_sqrt(e,contextptr));
    return linear_apply(ee,x,remains_to_integrate,intmode,contextptr,integrate_gen_rem);
  }

  gen linear_integrate_nostep(const gen & e,const gen & x,gen & remains_to_integrate,int intmode,GIAC_CONTEXT){
    int step_infolevelsave=step_infolevel(contextptr);
    if ((intmode & 2)==2) 
      step_infolevel(contextptr)=0;
    // temporarily remove assumptions by changing integration variable
    identificateur t("t_nostep");
    gen tt(t);
    gen ee=quotesubst(e,x,tt,contextptr);
    ee=normalize_sqrt(ee,contextptr);
    gen res=linear_apply(ee,tt,remains_to_integrate,intmode,contextptr,integrate_gen_rem);
    step_infolevel(contextptr)=step_infolevelsave;
    res=quotesubst(res,tt,x,contextptr);
    remains_to_integrate=quotesubst(remains_to_integrate,tt,x,contextptr);
    return res;
  }

  gen min2abs(const gen & g,GIAC_CONTEXT){
    if (g.type!=_VECT || g._VECTptr->size()!=2)
      return symbolic(at_min,g);
    gen a=g._VECTptr->front(),b=g._VECTptr->back();
    return (a+b-abs(a-b,contextptr))/2;
  }

  gen max2abs(const gen & g,GIAC_CONTEXT){
    if (g.type!=_VECT || g._VECTptr->size()!=2)
      return symbolic(at_min,g);
    gen a=g._VECTptr->front(),b=g._VECTptr->back();
    return (a+b+abs(a-b,contextptr))/2;
  }

  gen rewrite_minmax(const gen & e,bool quotesubst,GIAC_CONTEXT){
    vector<const unary_function_ptr *> vu;
    vu.push_back(at_min); 
    vu.push_back(at_max); 
    vector <gen_op_context> vv;
    vv.push_back(min2abs);
    vv.push_back(max2abs);
    return subst(e,vu,vv,quotesubst,contextptr);
  }

  gen integrate_id(const gen & e,const identificateur & x,GIAC_CONTEXT){
    if (e.type==_VECT){
      vecteur w;
      vecteur::const_iterator it=e._VECTptr->begin(),itend=e._VECTptr->end();
      for (;it!=itend;++it)
	w.push_back(integrate_id(*it,x,contextptr));
      return w;
    }
    gen remains_to_integrate;
    gen ee=rewrite_hyper(e,contextptr);
    ee=rewrite_minmax(ee,true,contextptr);
    gen res=_simplifier(linear_integrate(ee,x,remains_to_integrate,0,contextptr),contextptr);
    if (is_zero(remains_to_integrate))
      return res;
    else
      return res+symbolic(at_integrate,gen(makevecteur(remains_to_integrate,x),_SEQ__VECT));
  }

  static gen integrate0_(const gen & e,const identificateur & x,gen & remains_to_integrate,GIAC_CONTEXT,int intmode){
    if (step_infolevel(contextptr))
      gprintf(step_integrate_header,gettext("===== Step/step primitive of %gen with respect to %gen ====="),makevecteur(e,x),contextptr);
    if (e.type==_VECT){
      vecteur w;
      vecteur::const_iterator it=e._VECTptr->begin(),itend=e._VECTptr->end();
      for (;it!=itend;++it)
	w.push_back(integrate_id(*it,x,contextptr));
      return w;
    }
    gen ee=rewrite_hyper(e,contextptr),tmprem;
    ee=rewrite_minmax(ee,true,contextptr);
    gen res=linear_integrate(ee,x,tmprem,intmode,contextptr);
    if (!is_zero(tmprem)){
      ee = tmprem;
      gen k=extract_cst(ee,x,contextptr);
      if (ee.is_symb_of_sommet(at_plus)){
	res += k*integrate_gen_rem(ee,x,tmprem,0,contextptr);
	tmprem = k*tmprem;
      }
    }
    remains_to_integrate=remains_to_integrate+tmprem;
    if (step_infolevel(contextptr) && is_zero(remains_to_integrate))
      gprintf(gettext("Hence primitive of %gen with respect to %gen is %gen"),makevecteur(e,x,res),contextptr);
    return res;
  }

  static gen integrate0(const gen & e,const identificateur & x,gen & remains_to_integrate,GIAC_CONTEXT,int intmode){
    bool b_acosh=keep_acosh_asinh(contextptr);
    keep_acosh_asinh(true,contextptr);
    gen res=integrate0_(e,x,remains_to_integrate,contextptr,intmode);
    keep_acosh_asinh(b_acosh,contextptr);
    return res;
  }

  gen integrate_gen(const gen & e,const gen & f,GIAC_CONTEXT){
    if (f.type!=_IDNT){
      identificateur x(" x");
      gen e1=subst(e,f,x,false,contextptr);
      return quotesubst(integrate_id(e1,x,contextptr),x,f,contextptr);
    }
    return integrate_id(e,*f._IDNTptr,contextptr);
  }

  bool adjust_int_sum_arg(vecteur & v,int & s){
    if (s<2)
      return false; // setsizeerr(contextptr);
    if ( (s==2) && (v[1].type==_SYMB) && (v[1]._SYMBptr->sommet==at_equal || v[1]._SYMBptr->sommet==at_equal2 || v[1]._SYMBptr->sommet==at_same)){
      v.push_back(v[1]._SYMBptr->feuille._VECTptr->back());
      v[1]=v[1]._SYMBptr->feuille._VECTptr->front();
      if ( (v[2].type!=_SYMB) || (v[2]._SYMBptr->sommet!=at_interval) )
	return false; // settypeerr(contextptr);
      v.push_back(v[2]._SYMBptr->feuille._VECTptr->back());
      v[2]=v[2]._SYMBptr->feuille._VECTptr->front();
      s=4;
    }
    return true;
  }

  static int ggb_intcounter=0;

  gen ck_int_numerically(const gen & f,const gen & x,const gen & a,const gen &b,const gen & exactvalue,GIAC_CONTEXT){
    if (is_inf(a) || is_inf(b))
      return exactvalue;
    gen tmp=evalf_double(exactvalue,1,contextptr);
#if defined HAVE_LIBMPFR && !defined NO_STDEXCEPT
    if ( (tmp.type==_DOUBLE_ || tmp.type==_CPLX) 
	 && !has_i(lop(exactvalue,at_erf)) // otherwise it's slow
	 ){
      try {
	tmp=evalf_double(accurate_evalf(exactvalue,256),1,contextptr);
      } catch (std::runtime_error & err){
	last_evaled_argptr(contextptr)=NULL;
      }
    }
#endif
    if (tmp.type!=_DOUBLE_ && tmp.type!=_CPLX)
      return exactvalue;
    if (debug_infolevel)
      *logptr(contextptr) << gettext("Checking exact value of integral with numeric approximation")<<'\n';
    gen tmp2;
    if (!tegral(f,x,a,b,1e-6,(1<<10),tmp2,true,contextptr))
      return exactvalue;
    tmp2=evalf_double(tmp2,1,contextptr);
    if ( (tmp2.type!=_DOUBLE_ && tmp2.type!=_CPLX) || 
	 (abs(tmp,contextptr)._DOUBLE_val<1e-8 && abs(tmp2,contextptr)._DOUBLE_val<1e-8) || 
	 abs(tmp-tmp2,contextptr)._DOUBLE_val<=1e-3*abs(tmp2,contextptr)._DOUBLE_val
	 )
      return simplifier(exactvalue,contextptr);
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("Error while checking exact value with approximate value, returning both!") << '\n';
#else
    (void)0;
#endif
    return makevecteur(exactvalue,tmp2);
  }

  void comprim(vecteur & v){
    vecteur w;
    for (unsigned i=0;i<v.size();++i){
      if (!equalposcomp(w,v[i]))
	w.push_back(v[i]);
    }
    v=w;
  }

  gen assumeeval(const gen & x,GIAC_CONTEXT){
    if (x.type!=_IDNT)
      return x.eval(1,contextptr);
    gen evaled;
    if (x._IDNTptr->in_eval(1,x,evaled,contextptr))
      return evaled;
    return x;
  }

  void restorepurge(const gen & xval,const gen & x,GIAC_CONTEXT){
    if (xval==x 
	// || (xval.type==_VECT && xval.subtype==_ASSUME__VECT && xval._VECTptr->size()==1 && xval._VECTptr->front().val==_SYMB)
	)
      purgenoassume(x,contextptr);
    else
      sto(xval,x,contextptr);
  }

#if !defined USE_GMP_REPLACEMENTS && !defined BF2GMP_H
  // small utility for ggb floats looking like fractions
  void ggb_num_coeff(gen & g){
    if (g.type!=_FRAC || g._FRACptr->den.type!=_ZINT)
      return;
    mpz_t t; mpz_init_set(t,*g._FRACptr->den._ZINTptr);
    while (mpz_divisible_ui_p(t,2)){
      mpz_divexact_ui(t,t,2);
      continue;
    }
    while (mpz_divisible_ui_p(t,5)){
      mpz_divexact_ui(t,t,5);
      continue;
    }
    if (mpz_cmp_ui(t,1)==0)
      g=evalf(g,1,context0);
    mpz_clear(t);
  }
#endif

  // Only literal integers and nonzero-denominator fractions. Cross products
  // of two such components fit in signed 32 bits without approximation.
  static bool hpLiteral(const gen &g){
    return g.type==_INT_ && !g.subtype && g.val>=-32767 && g.val<=32767;
  }
  static const vecteur *hpBinary(const gen &g,const unary_function_ptr *op){
    if (!g.is_symb_of_sommet(op)) return 0;
    const gen &v=g._SYMBptr->feuille;
    return v.type==_VECT && v.subtype==_SEQ__VECT && v._VECTptr->size()==2?v._VECTptr:0;
  }
  static bool hpEndpoint(const gen &g,int &num,int &den){
    if (hpLiteral(g)){ num=g.val; den=1; return true; }
    const vecteur *q=hpBinary(g,at_division);
    if (!q || !hpLiteral(q->front()) || !hpLiteral(q->back())) return false;
    num=q->front().val;
    den=q->back().val;
    return den>0;
  }

  // Inspect the original four-argument AST, before evaluation, mode changes
  // or interval assumptions can mask a binding. No symbolic predicates.
  // c/(m^2+x^2) is regular on R; c/sqrt(m^2-x^2) requires -m<a,b<m.
  // A proof for a whole interval also covers its two subsets. Propagate
  // it only across a checked exact interior split, not across substitutions.
  static bool hpRealSplit(const gen &lo,const gen &mid,const gen &hi){
    int n[3],d[3];
    const gen *v[]={&lo,&mid,&hi};
    for (int j=0;j<3;++j){
      const gen &x=*v[j];
      if (hpLiteral(x)){n[j]=x.val;d[j]=1;}
      else {
        if (x.type!=_FRAC || !hpLiteral(x._FRACptr->num) ||
            !hpLiteral(x._FRACptr->den) || x._FRACptr->den.val<=0) return false;
        n[j]=x._FRACptr->num.val;d[j]=x._FRACptr->den.val;
      }
    }
    return n[0]*d[1]<n[1]*d[0] && n[1]*d[2]<n[2]*d[1];
  }
#ifdef HP39
  static bool hpRealArea(const gen &,const gen &,const gen &,char);
#endif
  static bool hpRealInterval(const gen &args,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT ||
        !contextptr || contextptr->previous || !contextptr->tabptr) return false;
    const int mode=angle_mode(contextptr);
    if ((mode!=1 && mode!=2) || approx_mode(contextptr) || complex_mode(contextptr) ||
        complex_variables(contextptr) || auto_assume(contextptr) || calc_mode(contextptr) ||
        xcas_mode(contextptr) || python_compat(contextptr)) return false;
    const vecteur &v=*args._VECTptr;
    const vecteur *eq=v.size()==2?hpBinary(v[1],at_equal):0;
    const vecteur *range=eq?hpBinary(eq->back(),at_interval):0;
    if (!range && v.size()!=4) return false;
    const gen &x=range?eq->front():v[1];
    if (x.type!=_IDNT || x.subtype) return false;
    const char *name=x._IDNTptr->id_name;
    if (!name || *name<'a' || *name>'z' || *name=='e' || *name=='i' || name[1] ||
        contextptr->tabptr->find(name)!=contextptr->tabptr->end()) return false;
#ifdef HP39
    if (!step_infolevel(contextptr) && autosimplify(contextptr)=="regroup" &&
        hpRealArea(v[0],range?range->front():v[2],range?range->back():v[3],*name)) return true;
#endif
    if (range) return false;
    const vecteur *ratio=hpBinary(v[0],at_division);
    if (!ratio || !hpLiteral(ratio->front()) || !ratio->front().val) return false;
    const gen &d=ratio->back();
    const bool root=d.is_symb_of_sommet(at_sqrt);
    const vecteur *sum=hpBinary(root?d._SYMBptr->feuille:d,at_plus);
    if (!sum) return false;
    // Also x^2+m^2, by inspecting the two original children only.
    const bool swapped=!root && hpLiteral(sum->back());
    const gen &constant=swapped?sum->back():sum->front();
    if (!hpLiteral(constant)) return false;
    const int square=constant.val;
    int m=1;
    while (m<=32 && m*m<square) ++m;
    if (m>32 || m*m!=square) return false;
    const gen &term=swapped?sum->front():sum->back();
    if (root && !term.is_symb_of_sommet(at_neg)) return false;
    const vecteur *p=hpBinary(root?term._SYMBptr->feuille:term,at_pow);
    if (!p || p->front().type!=_IDNT || p->front().subtype ||
        !hpLiteral(p->back()) || p->back().val!=2) return false;
    const char *var=p->front()._IDNTptr->id_name;
    if (!var || *var!=*name || var[1]) return false;
    int a,b,r,s;
    if (!hpEndpoint(v[2],a,r) || !hpEndpoint(v[3],b,s) || a*s==b*r ||
        (root && (a<=-m*r || a>=m*r || b<=-m*s || b>=m*s))) return false;
    return autosimplify(contextptr)=="regroup";
  }
#ifdef HP39
  // Exact, single-variable polynomial certificate. No calls or arithmetic
  // on user expressions. Each accepted subtree represents a*x^2+b*x+c.
  // |coefficient| <=8191: three products fit int32; |D| <=5*8191^2.
  struct HpIntegralQuad { int a,b,c; };
  static bool hpIntegralQuad(const gen &g,char x,HpIntegralQuad &out,unsigned depth,unsigned &left){
    if (!left || !depth) return false;
    --left;
    if (hpLiteral(g)){
      if (g.val < -8191 || g.val>8191) return false;
      out={0,0,g.val};
      return true;
    }
    if (g.type==_IDNT && !g.subtype){
      const char *s=g._IDNTptr->id_name;
      if (!s || *s!=x || s[1]) return false;
      out={0,1,0};
      return true;
    }
    if (g.type!=_SYMB) return false;
    HpIntegralQuad p,q;
    if (g.is_symb_of_sommet(at_neg)){
      if (!hpIntegralQuad(g._SYMBptr->feuille,x,p,depth-1,left)) return false;
      out={-p.a,-p.b,-p.c};
      return true;
    }
    const bool plus=g.is_symb_of_sommet(at_plus), square=g.is_symb_of_sommet(at_pow);
    const vecteur *args=hpBinary(g,plus?at_plus:(square?at_pow:at_prod));
    if (!args || !hpIntegralQuad(args->front(),x,p,depth-1,left)) return false;
    if (square){
      if (!hpLiteral(args->back()) || args->back().val!=2) return false;
      q=p;
    } else if (!hpIntegralQuad(args->back(),x,q,depth-1,left)) return false;
    if (plus) out={p.a+q.a,p.b+q.b,p.c+q.c};
    else {
      if ((p.a && (q.a || q.b)) || (q.a && p.b)) return false;
      out={p.a*q.c+p.b*q.b+p.c*q.a,p.b*q.c+p.c*q.b,p.c*q.c};
    }
    return out.a>=-8191 && out.a<=8191 && out.b>=-8191 && out.b<=8191 &&
      out.c>=-8191 && out.c<=8191;
  }
  // A literal rational endpoint or its exactly representable dyadic.
  // Values outside the proven bounds remain on the usual Giac path.
  static bool hpPoleEndpoint(const gen &g,int &p,int &q){
    if (hpEndpoint(g,p,q)) return true;
    if (g.type==_FRAC && hpLiteral(g._FRACptr->num) &&
        hpLiteral(g._FRACptr->den) && g._FRACptr->den.val>0){
      p=g._FRACptr->num.val; q=g._FRACptr->den.val;
      return true;
    }
    if (g.type!=_DOUBLE_) return false;
    const double n=g._DOUBLE_val*32768.;
    if (!(n>=-1073741824. && n<=1073741824.)) return false;
    p=int(n); q=32768;
    return n==p;
  }

  // Ordinary numerical integration, not a Cauchy principal value:
  // if the closed, nonzero interval meets the affine root and at least
  // one net pole order survives cancellation, a one-sided integral
  // diverges. Inspect a bounded literal AST only; never sample/simplify.
  static __attribute__((noinline)) bool hpProvedAffinePole(
      const gen &args,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT || !contextptr ||
        !contextptr->tabptr || complex_mode(contextptr) ||
        complex_variables(contextptr) || auto_assume(contextptr) ||
        calc_mode(contextptr) || xcas_mode(contextptr) ||
        python_compat(contextptr) || step_infolevel(contextptr) ||
        ctrl_c || interrupted) return false;
    const vecteur &v=*args._VECTptr;
    const gen *x,*a,*b;
    if (v.size()==4){
      x=&v[1]; a=&v[2]; b=&v[3];
    } else if (v.size()==2){
      const vecteur *eq=hpBinary(v[1],at_equal);
      if (!eq) return false;
      const vecteur *range=hpBinary(eq->back(),at_interval);
      if (!range) return false;
      x=&eq->front(); a=&range->front(); b=&range->back();
    } else return false;
    if (!approx_mode(contextptr) && a->type!=_DOUBLE_ && b->type!=_DOUBLE_) return false;
    if (x->type!=_IDNT || x->subtype) return false;
    const char *name=x->_IDNTptr->id_name;
    if (!name || *name<'a' || *name>'z' || *name=='e' || *name=='i' || name[1] ||
        contextptr->tabptr->find(name)!=contextptr->tabptr->end()) return false;
    int p,q,r,t;
    if (!hpPoleEndpoint(*a,p,q) || !hpPoleEndpoint(*b,r,t) ||
        (long long)p*t==(long long)r*q) return false;
    const gen *f=&v.front(), *den=nullptr, *num=nullptr;
    if (f->is_symb_of_sommet(at_neg)) f=&f->_SYMBptr->feuille;
    int order=1;
    if (const vecteur *ratio=hpBinary(*f,at_division)){
      num=&ratio->front(); den=&ratio->back();
      if (const vecteur *power=hpBinary(*den,at_pow)){
        if (!hpLiteral(power->back()) || power->back().val<1) return false;
        order=power->back().val; den=&power->front();
      }
    } else if (f->is_symb_of_sommet(at_inv)){
      den=&f->_SYMBptr->feuille;
    } else if (const vecteur *power=hpBinary(*f,at_pow)){
      const gen &exponent=power->back();
      const gen &mag=exponent.is_symb_of_sommet(at_neg) ?
                     exponent._SYMBptr->feuille : exponent;
      if (!hpLiteral(mag)) return false;
      order=exponent.is_symb_of_sommet(at_neg) ? mag.val : -mag.val;
      if (order<1) return false;
      den=&power->front();
    } else return false;

    HpIntegralQuad d,n={0,0,1};
    unsigned left=32;
    if (!hpIntegralQuad(*den,*name,d,8,left) || d.a || !d.b) return false;
    const long long lo=(long long)d.b*p+(long long)d.c*q;
    const long long hi=(long long)d.b*r+(long long)d.c*t;
    if (lo && hi && (lo<0)==(hi<0)) return false;
    if (num && !hpIntegralQuad(*num,*name,n,8,left)) return false;
    if (!n.a && !n.b && !n.c) return false;
    // At x=-d.c/d.b, multiply N and N' by the denominator squared
    // and by the denominator respectively; these are exact integers.
    const long long value=(long long)n.a*d.c*d.c-(long long)n.b*d.c*d.b+
                          (long long)n.c*d.b*d.b;
    if (value) return true;
    const long long slope=(long long)n.b*d.b-2LL*n.a*d.c;
    return order>(slope ? 1 : 2);
  }
  // A local real-domain proof for angle-independent algebraic integrands.
  // This does NOT integrate the expression. It grants the ordinary rational
  // integrator permission to use pi/K * atan(...) for real conjugate pairs.
  // No symbolic properties, substitutions or assumptions are invoked here.
  struct HpRealArea {
    char x;
    int a,r,b,t;
    unsigned left;
    bool phase,edge;
    static long long value(const HpIntegralQuad &q,int p,int d){
      // |q| <=8191; |p|,|d| <=32767. Each sum fits signed 64 bits.
      return (long long)q.a*p*p+(long long)q.b*p*d+(long long)q.c*d*d;
    }
    bool root(const gen &g,bool inverse=false){
      HpIntegralQuad q;
      if (!hpIntegralQuad(g,x,q,7,left) || q.a>=0) return false;
      // Strict concavity + nonnegative endpoints proves positivity on
      // the open interval. A zero at either end is necessarily simple.
      const long long lo=value(q,a,r),hi=value(q,b,t);
      if (lo<0 || hi<0) return false;
      // A reciprocal is integrable at a simple zero, not necessarily
      // its square or a product of several such reciprocal factors.
      if (inverse && (!lo || !hi)){
        if (edge) return false;
        edge=true;
      }
      phase=true;
      return true;
    }
    bool divisor(const gen &g){
      if (hpLiteral(g)) return g.val!=0;
      if (g.is_symb_of_sommet(at_sqrt)) return root(g._SYMBptr->feuille,true);
      HpIntegralQuad q;
      if (hpIntegralQuad(g,x,q,7,left)){
        if (q.a>0 && 4*q.a*q.c>q.b*q.b){phase=true;return true;}
        if (q.a) return false;
        const long long lo=value(q,a,r),hi=value(q,b,t);
        return (lo>0 && hi>0) || (lo<0 && hi<0);
      }
      const vecteur *sum=hpBinary(g,at_plus);
      if (!sum) return false;
      const bool first=hpLiteral(sum->front());
      const gen &c=first?sum->front():sum->back();
      if (!hpLiteral(c) || c.val<=0) return false;
      const vecteur *pw=hpBinary(first?sum->back():sum->front(),at_pow);
      if (!pw || !hpLiteral(pw->back()) || pw->back().val!=4 ||
          !hpIntegralQuad(pw->front(),x,q,5,left) || q.a) return false;
      phase=true;
      return true;
    }
    bool safe(const gen &g,unsigned depth){
      if (!depth || !left || ctrl_c || interrupted) return false;
      --left;
      if (hpLiteral(g)) return true;
      if (g.type==_IDNT && !g.subtype){
        const char *s=g._IDNTptr->id_name;
        return s && *s==x && !s[1];
      }
      if (g.type!=_SYMB) return false;
      if (g.is_symb_of_sommet(at_neg)) return safe(g._SYMBptr->feuille,depth-1);
      if (g.is_symb_of_sommet(at_sqrt)) return root(g._SYMBptr->feuille);
      if (const vecteur *v=hpBinary(g,at_pow)){
        if (hpLiteral(v->back()) && v->back().val>=1 && v->back().val<=6){
          const bool before=edge;
          return safe(v->front(),depth-1) && (v->back().val==1 || edge==before);
        }
        const vecteur *exp=hpBinary(v->back(),at_division);
        if (!exp || !hpLiteral(exp->front()) || !hpLiteral(exp->back()) ||
            (exp->front().val!=1 && exp->front().val!=-1) || exp->back().val!=2) return false;
        return root(v->front(),exp->front().val<0);
      }
      if (const vecteur *v=hpBinary(g,at_division))
        return divisor(v->back()) && safe(v->front(),depth-1);
      if (const vecteur *v=hpBinary(g,g.is_symb_of_sommet(at_plus)?at_plus:at_prod))
        return safe(v->front(),depth-1) && safe(v->back(),depth-1);
      return false;
    }
  };
  static bool hpRealArea(const gen &f,const gen &lo,const gen &hi,char x){
    HpRealArea p={};p.x=x;p.left=40;
    return hpEndpoint(lo,p.a,p.r) && hpEndpoint(hi,p.b,p.t) &&
           p.a*p.t!=p.b*p.r && p.safe(f,7) && p.phase;
  }
  static int hpIntegralSquare(int value){
    if (value<=0) return 0;
    int lo=1,hi=32767;
    while (lo<=hi){
      const int m=(lo+hi)/2, sq=m*m;
      if (sq==value) return m;
      if (sq<value) lo=m+1;
      else hi=m-1;
    }
    return 0;
  }
  static bool hpInverseHalf(const gen &g){
    if (g.type==_FRAC){
      const fraction &f=*g._FRACptr;
      return hpLiteral(f.num) && hpLiteral(f.den) && f.num.val==-1 && f.den.val==2;
    }
    const bool neg=g.is_symb_of_sommet(at_neg);
    const vecteur *v=hpBinary(neg?g._SYMBptr->feuille:g,at_division);
    if (!v || !hpLiteral(v->back()) || v->back().val!=2) return false;
    return hpLiteral(v->front()) && v->front().val==(neg?1:-1);
  }
  // For a=-n^2<0, D=b^2-4ac=s^2>0 and u=(2n^2*x-b)/s, we have
  // 1-u^2=4n^2*Q/s^2. For a>0, s^2=4ac-b^2>0, u=(2a*x+b)/s,
  // 1+u^2=4a*Q/s^2. Only positive constant square roots are removed.
  // Choose the same centered primitive as the general real integrator.
  __attribute__((noinline)) static gen hpCertifiedPrimitive(int a,int b,int k,int s,int n,const gen &x,GIAC_CONTEXT){
    // For a shifted primitive keep the reduced common denominator
    // outside the linear expression, just as regroup would print it.
    const int p=2*a,d=b?gcd(gcd(p,b<0?-b:b),s):p;
    const gen u=rdiv(d,s,contextptr)*((p/d)*x+(b/d));
    // u is non-constant, real-affine in an unbound identifier. Its value
    // is not an exceptional algebraic constant. Do not start the general
    // inverse-trigonometric recognizer on it.
    return (n?rdiv(k,n,contextptr):rdiv(2*k,s,contextptr)) *
      symbolic(n?at_asin:at_atan,u);
  }
  // For rational endpoints the only rational arguments with rational
  // multiples of pi needed here are 0, +/-1/2, +/-1 (asin), 0, +/-1 (atan).
  // Encode those in twelfths of pi. 7 denotes an unevaluated inverse angle.
  static int hpAreaPhase(int p,int d,bool root){
    if (!p) return 0;
    const int z=p<0?-1:1;
    if (z*p==d) return z*(root?6:3);
    if (root && z*2*p==d) return z*2;
    return 7;
  }
  static gen hpAreaAngle(int p,int d,int phase,bool root,int mode,GIAC_CONTEXT){
    if (phase!=7) return rdiv(phase,12,contextptr)*cst_pi;
    const gen t=symbolic(root?at_asin:at_atan,rdiv(p<0?-p:p,d,contextptr));
    // A definite integral of an algebraic integrand cannot change with
    // the angle unit. Convert only the remaining unevaluated inverse.
    const gen r=mode?rdiv(cst_pi,mode==1?180:200,contextptr)*t:t;
    return p<0?-r:r;
  }
  // u(lo)=a/r, u(hi)=b/t. Monotonicity proves the whole interval is
  // inside the real branch. At u=+/-1 take the finite one-sided limits;
  // at no point is the singular integrand evaluated at the endpoint.
  __attribute__((noinline)) static gen hpCertifiedArea(int a,int r,int b,int t,int k,int s,int n,GIAC_CONTEXT){
    const int lo=hpAreaPhase(a,r,n),hi=hpAreaPhase(b,t,n);
    const int m=n?k:2*k,d=n?n:s;
    if (lo!=7 && hi!=7)
      return rdiv(m*(hi-lo),12*d,contextptr)*cst_pi;
    const int mode=angle_mode(contextptr);
    return rdiv(m,d,contextptr)*
      (hpAreaAngle(b,t,hi,n,mode,contextptr)-hpAreaAngle(a,r,lo,n,mode,contextptr));
  }
  // For -A*x^2+B*x+C=Q, A=n^2>0, D=B^2+4*A*C=s^2>0 and
  // u=(2*A*x-B)/s, Q=D*(1-u^2)/(4*A). Thus
  // integral sqrt(Q) dx = D/(8*n^3) * (asin(u)+u*sqrt(1-u^2)).
  // An endpoint term here is on the positive real branch, in radians.
  // With a reduced |p|<=d<=32767 all products in this helper fit int32.
  static gen hpArcEdge(int p,int d,GIAC_CONTEXT){
    if (!p || p==d || p==-d) return 0;
    const int diff=d*d-p*p,m=hpIntegralSquare(diff);
    if (m) return rdiv(p*m,d*d,contextptr);
    return rdiv(p,d*d,contextptr)*symbolic(at_sqrt,diff);
  }
  static bool hpArcUnit(int &p,int &d,int a,int b,int s){
    // Unreduced numerator <=3*8191*32767, denominator <=18315*32767.
    p=2*a*p-b*d;d*=s;
    const int g=gcd(p<0?-p:p,d);
    p/=g;d/=g;
    return d<=32767 && p>=-d && p<=d;
  }
  static const gen *hpRootBody(const gen &g,bool &inverse){
    if (g.is_symb_of_sommet(at_sqrt)) return &g._SYMBptr->feuille;
    const vecteur *p=hpBinary(g,at_pow);
    if (!p) return 0;
    if (hpInverseHalf(p->back())){
      if (inverse) return 0;
      inverse=true;return &p->front();
    }
    if (p->back().type==_FRAC){
      const fraction &f=*p->back()._FRACptr;
      if (hpLiteral(f.num) && hpLiteral(f.den) && f.num.val==1 && f.den.val==2)
        return &p->front();
      return 0;
    }
    const vecteur *v=hpBinary(p->back(),at_division);
    if (!v || !hpLiteral(v->front()) || v->front().val!=1 ||
        !hpLiteral(v->back()) || v->back().val!=2) return 0;
    return &p->front();
  }
  // For two nearby endpoints on the same side of zero, evaluating
  // asin(u1)-asin(u0) and then subtracting the two edge terms can lose
  // several displayed digits. With vi=sqrt(1-ui^2) and
  // z=(u1-u0)/(v0+v1)=tan((asin(u1)-asin(u0))/2), the *same exact*
  // difference is 2 atan(z)+z*(1+v0*v1-u0^2-u1^2-u0*u1).
  // Here |ui|<=1, the endpoints differ, and v0+v1>0. Neither inverse
  // angle crosses a branch. All raw products have factors <=32767.
  __attribute__((noinline)) static gen hpShortArc(int p,int d,int q,int t,GIAC_CONTEXT){
    const int a=d*d-p*p,b=t*t-q*q;
    const gen y=a?symbolic(at_sqrt,a):gen(0),w=b?symbolic(at_sqrt,b):gen(0);
    const gen z=rdiv(q*d-p*t,t*y+d*w,contextptr);
    const gen u=rdiv(a,d*d,contextptr)-rdiv(q*q,t*t,contextptr)+
      rdiv(y*w-p*q,d*t,contextptr);
    const int mode=angle_mode(contextptr);
    const gen scale=mode?rdiv(cst_pi,mode==1?90:100,contextptr):gen(2);
    return scale*symbolic(at_atan,z)+z*u;
  }
  // DEC definite areas need no symbolic substitution or adaptive quadrature.
  // Q=-A*x^2+B*x+C, D=B^2+4*A*C. For u_i=(2*A*x_i-B)/sqrt(D),
  // v_i=sqrt(1-u_i^2), theta_i=asin(u_i), let h=theta_1-theta_0.
  // h=2*atan2(u1-u0,v0+v1), including (-1,1) and reversed.
  // h+u1*v1-u0*v0=(h-sin h)+(1-u0*u1+v0*v1)*sin h.
  // Form the small positive terms from *integer* differences before any
  // conversion. No loss of the cap near a tangent or nearly equal limits.
  // |A,B,C|<=8191, |p,d,q,t|<=32767. D*d*t and 4*A*Q*d^2 fit int64,
  // as does the difference D*d*t-(2*A*p-B*d)*(2*A*q-B*t).
  __attribute__((noinline)) static double hpArcDecimal(const HpIntegralQuad &f,
                               int p,int d,int q,int t,bool inv){
    const int a=-f.a,b=f.b,D=b*b+4*a*f.c;
    const int x=2*a*p-b*d,y=2*a*q-b*t;
    const double r=std::sqrt(double(4*a*HpRealArea::value(f,p,d)));
    const double s=std::sqrt(double(4*a*HpRealArea::value(f,q,t)));
    const double dy=2.*a*(q*d-p*t),dx=t*r+d*s;
    const double h=2*std::atan2(dy,dx),n=std::sqrt(double(a));
    if (inv) return h/n;
    const double sh=2*dx*dy/(dx*dx+dy*dy);
    const long long dt=(long long)D*d*t;
    const double c=(double(dt-(long long)x*y)+r*s)/double(dt);
    double rem=h-sh;
    if (h>=-1 && h<=1){
      // Through h^17: the omitted alternating tail is <=|h|^19/19!.
      const double h2=h*h;
      rem=h*h2*(1./6-h2*(1./120-h2*(1./5040-h2*(1./362880-h2*
         (1./39916800-h2*(1./6227020800.-h2*(1./1307674368000.-
          h2/355687428096000.)))))));
    }
    return D/(8.*a*n)*(rem+c*sh);
  }
  static bool hpArcArea(const vecteur &v,gen &out,GIAC_CONTEXT,
                        double *preview=0,bool known_inverse=false){
    const vecteur *eq=v.size()==2?hpBinary(v[1],at_equal):0;
    const vecteur *range=eq?hpBinary(eq->back(),at_interval):0;
    if (!range && v.size()!=4) return false;
    const gen &x=range?eq->front():v[1];
    if (x.type!=_IDNT || x.subtype) return false;
    const gen *p=&v[0];
    int k=1,m=1;
    bool inv=false;
    if (p->is_symb_of_sommet(at_neg)){k=-1;p=&p->_SYMBptr->feuille;}
    if (const vecteur *prod=hpBinary(*p,at_prod)){
      const bool first=hpLiteral(prod->front());
      const gen &c=first?prod->front():prod->back();
      if (!hpLiteral(c) || !c.val) return false;
      k*=c.val;p=first?&prod->back():&prod->front();
    } else if (const vecteur *ratio=hpBinary(*p,at_division)){
      if (hpLiteral(ratio->front()) && ratio->front().val){
        inv=true;k*=ratio->front().val;p=&ratio->back();
      } else {
        if (!hpLiteral(ratio->back()) || ratio->back().val<1) return false;
        m=ratio->back().val;p=&ratio->front();
      }
    }
    if (p->is_symb_of_sommet(at_neg)){k=-k;p=&p->_SYMBptr->feuille;}
    const gen *q=hpRootBody(*p,inv);
    if (!q || !contextptr || contextptr->previous || !contextptr->tabptr ||
        (unsigned)angle_mode(contextptr)>2 ||
        complex_mode(contextptr) || complex_variables(contextptr) ||
        auto_assume(contextptr) || calc_mode(contextptr) || xcas_mode(contextptr) ||
        python_compat(contextptr) || step_infolevel(contextptr) ||
        autosimplify(contextptr)!="regroup" || ctrl_c || interrupted) return false;
    const char *name=x._IDNTptr->id_name;
    if (!name || *name<'a' || *name>'z' || *name=='e' || *name=='i' || name[1] ||
        contextptr->tabptr->find(name)!=contextptr->tabptr->end()) return false;
    int p0,d0,p1,d1;unsigned left=22;
    HpIntegralQuad f;
    if (!hpEndpoint(range?range->front():v[2],p0,d0) ||
        !hpEndpoint(range?range->back():v[3],p1,d1) || p0*d1==p1*d0 ||
        !hpIntegralQuad(*q,*name,f,7,left) || f.a>=0) return false;
    if (HpRealArea::value(f,p0,d0)<0 || HpRealArea::value(f,p1,d1)<0){
      // Keep the numerical complex integral and the native RAD branch.
      if (preview || !angle_mode(contextptr) || approx_mode(contextptr)) return false;
      out=gensizeerr("Non-real interval: use RAD");return true;
    }
    if (approx_mode(contextptr)){
      if (preview || decimal_digits(contextptr)>14 || ctrl_c || interrupted) return false;
      sto(vecteur(),identificateur("assumptions"),contextptr);
      out=(double(k)/m)*hpArcDecimal(f,p0,d0,p1,d1,inv);
      return true;
    }
    if (inv && !(preview && known_inverse)) return false; // own exact path
    const int raw0=p0,raw1=p1,den0=d0,den1=d1;
    const int a=-f.a,n=hpIntegralSquare(a),s=hpIntegralSquare(f.b*f.b+4*a*f.c);
    if (!n || !s || !hpArcUnit(p0,d0,a,f.b,s) || !hpArcUnit(p1,d1,a,f.b,s) ||
        ctrl_c || interrupted) return false;
    if (preview){
      *preview=(double(k)/m)*hpArcDecimal(f,raw0,den0,raw1,den1,inv);
      return true;
    }
    sto(vecteur(),identificateur("assumptions"),contextptr);
    const gen scale=rdiv(k,m,contextptr)*rdiv(s*s,8*n*n*n,contextptr);
    const int delta=p1*d0-p0*d1;
    if (p0*p1>0 && (long long)(delta<0?-delta:delta)*64<=d0*d1)
      out=scale*hpShortArc(p0,d0,p1,d1,contextptr);
    else {
      const gen angle=hpCertifiedArea(p0,d0,p1,d1,1,1,1,contextptr);
      const gen edges=hpArcEdge(p1,d1,contextptr)-hpArcEdge(p0,d0,contextptr);
      out=scale*(angle+edges);
    }
    return true;
  }
  // For an unconverted direct EXACT answer only. Re-prove from the raw
  // expression, without parsing a displayed string or mutating history.
  bool hpArcPreview(const gen &args,bool known_inverse,double &value,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT) return false;
    gen unused;
    return hpArcArea(*args._VECTptr,unused,contextptr,&value,known_inverse);
  }
  bool hpQuadraticPrimitive(const gen &args,gen &out,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT ||
        (args._VECTptr->size()!=2 && args._VECTptr->size()!=4) ||
        !contextptr || contextptr->previous || !contextptr->tabptr ||
        (unsigned)angle_mode(contextptr)>2 || (args._VECTptr->size()==2 && angle_mode(contextptr)) ||
        approx_mode(contextptr) || complex_mode(contextptr) ||
        complex_variables(contextptr) ||
        auto_assume(contextptr) || calc_mode(contextptr) || xcas_mode(contextptr) ||
        python_compat(contextptr) || step_infolevel(contextptr) || ctrl_c || interrupted) return false;
    const vecteur &v=*args._VECTptr;
    const gen &x=v[1];
    if (x.type!=_IDNT || x.subtype) return false;
    const char *name=x._IDNTptr->id_name;
    if (!name || *name<'a' || *name>'z' || *name=='i' || *name=='e' || name[1] ||
        contextptr->tabptr->find(name)!=contextptr->tabptr->end()) return false;
    const gen *p=&v[0];
    int k=1;
    if (p->is_symb_of_sommet(at_neg)){k=-1;p=&p->_SYMBptr->feuille;}
    bool root=false;
    if (const vecteur *ratio=hpBinary(*p,at_division)){
      if (!hpLiteral(ratio->front()) || !ratio->front().val) return false;
      k*=ratio->front().val;
      p=&ratio->back();
      if (p->is_symb_of_sommet(at_sqrt)){root=true;p=&p->_SYMBptr->feuille;}
    } else {
      const vecteur *power=hpBinary(*p,at_pow);
      if (!power || !hpInverseHalf(power->back())) return false;
      root=true;p=&power->front();
    }
    unsigned nodes=22;
    HpIntegralQuad q;
    if (!hpIntegralQuad(*p,*name,q,7,nodes) || (root?q.a>=0:q.a<=0)) return false;
    const int n=root?hpIntegralSquare(-q.a):0;
    if (root && !n) return false;
    const int d=q.b*q.b-4*q.a*q.c, s=hpIntegralSquare(root?d:-d);
    if (!s || autosimplify(contextptr)!="regroup" || ctrl_c || interrupted) return false;
    if (v.size()==4){
      int a,r,b,t;
      if (!hpEndpoint(v[2],a,r) || !hpEndpoint(v[3],b,t)) return false;
      if (a*t==b*r){ // includes a degenerate interval at a root
        sto(vecteur(),identificateur("assumptions"),contextptr);
        out=0;
        return true;
      }
      // Linear numerator <=3*8191*32767, including the sign; even
      // doubling for the half-angle test fits int32. s<=18315.
      const int p=root?-2*q.a:2*q.a,h=root?-q.b:q.b;
      a=p*a+h*r; r*=s;
      b=p*b+h*t; t*=s;
      if (root && (a < -r || a>r || b < -t || b>t)){
        // A real interval certificate does not license continuation
        // through a branch point. The generic complex logarithm path
        // uses radian phases; its DEG/GRAD answer may be near zero.
        if (!angle_mode(contextptr)) return false;
        out=gensizeerr("Non-real interval: use RAD");
        return true;
      }
      sto(vecteur(),identificateur("assumptions"),contextptr);
      out=hpCertifiedArea(a,r,b,t,k,s,n,contextptr);
      return true;
    }
    // hpIntegrate clears the recorded auto-assumptions even when disabled.
    // This user-visible effect must still occur for successful proofs.
    sto(vecteur(),identificateur("assumptions"),contextptr);
    out=hpCertifiedPrimitive(root?-q.a:q.a,root?-q.b:q.b,k,s,n,x,contextptr);
    return true;
  }
#endif


  // Internal rewrites start without permission. Only the numeric interval
  // branch and its strict interior split at zero can carry the proof.
  static gen hpIntegrate(const gen &args,GIAC_CONTEXT,bool real_interval=false);
#ifdef NO_STDEXCEPT
  inline gen protect_integrate(const gen & args,GIAC_CONTEXT,bool real_interval=false){
    return hpIntegrate(args,contextptr,real_interval);
  }
#else
  gen protect_integrate(const gen & args,GIAC_CONTEXT,bool real_interval=false){
    gen res;
    try {
      res=hpIntegrate(args,contextptr,real_interval);
    } catch (std::runtime_error & err){
      last_evaled_argptr(contextptr)=NULL;
      res=string2gen(err.what(),false);
      res.subtype=-1;
    }
    return res;
  }
#endif
  gen integrate_chknum(const gen & v0,const gen & x,gen & rem,GIAC_CONTEXT,int intmode=0){
    gen primitive;
    if (has_num_coeff(v0)){
      primitive=integrate0(exact(v0,contextptr),*x._IDNTptr,rem,contextptr,intmode);
      primitive=evalf(primitive,1,contextptr);
      rem=evalf(rem,1,contextptr);
    }
    else 
      primitive=integrate0(v0,*x._IDNTptr,rem,contextptr,intmode);
    return primitive;
  }

  // auto-assumptions assuming g is real-defined
  // if an assumption is already made on a variable, it is ignored
  vecteur autoassume(const gen & g_,const gen & x_,GIAC_CONTEXT){
    gen g=eval(g_,1,contextptr),x=eval(x_,1,contextptr);
    vecteur v(rlvar(g,false));
    vecteur ass,res,bases; // list of assumptions and assumed idnt
    for (int i=0;i<v.size();++i){
      if (v[i].type!=_SYMB)
	continue;
      gen f=v[i]._SYMBptr->feuille;
      const unary_function_ptr & u=v[i]._SYMBptr->sommet;
      gen base,expo;
      if (u==at_pow && f.type==_VECT && f._VECTptr->size()==2){
	base=f[0];
	expo=f[1];
      }
      if (u==at_sqrt || u==at_ln){
	base=f;
	expo=plus_one_half;
      }
      if (expo!=0){
	if (equalposcomp(bases,base))
	  continue;
	bases.push_back(base);
	if (is_assumed_integer(expo,contextptr))
	  continue;
	if (expo.type==_FRAC && expo._FRACptr->den.type==_INT_ && (expo._FRACptr->den.val%2==1))
	  continue;
	vecteur varbase(lvar(base));
	if (varbase.size()>=1){
	  vecteur lid=lidnt(base);
	  if (!lid.empty()){
	    gen var=lid[0],a,b,c,hyp,varval;
	    if (equalposcomp(lid,x))
	      var=x;
	    bool addi=equalposcomp(res,var); // additional hyp?
	    if (!addi)
	      varval=assumeeval(var,contextptr);
	    if (addi || varval==var){	 
	      if (var.type==_IDNT && is_linear_wrt(base,var,a,b,contextptr) && !is_zero(a)){
		int as=fastsign(a,contextptr);
		gen avar,aa,ab; vecteur av;
		if (as==0){
		  av=lidnt(a);
		  if (av.size()==1 && !equalposcomp(res,av[0]) && is_linear_wrt(a,av[0],aa,ab,contextptr)){
		    as=fastsign(aa,contextptr);
		    if (as==1)
		      hyp=symb_superieur_strict(av[0],-ab/aa);
		    else if (as==-1)
		      hyp=symb_inferieur_strict(av[0],-ab/aa);
		    if (as){
		      res.push_back(av[0]);
		      ass.push_back(hyp);
		      giac_assume(hyp,contextptr);
		      as=1;
		    }
		  }
		}
		if (as){
		  av=lidnt(b);
		  if (av.size()==1 && !equalposcomp(res,av[0]) && is_linear_wrt(b,av[0],aa,ab,contextptr)){
		    as=fastsign(aa,contextptr);
		    if (as==1)
		      hyp=symb_superieur_strict(av[0],-ab/aa);
		    else if (as==-1)
		      hyp=symb_inferieur_strict(av[0],-ab/aa);
		    if (as){
		      res.push_back(av[0]);
		      ass.push_back(hyp);
		      giac_assume(hyp,contextptr);
		      as=1;
		      b=0;
		    }
		  }
		}
		if (as==1)
		  hyp=symb_superieur_strict(var,-b/a);
		else if (as==-1)
		  hyp=symb_inferieur_strict(var,-b/a);
	      } // end linear case
	      else {
		if (var.type==_IDNT && is_quadratic_wrt(base,var,a,b,c,contextptr) && !is_zero(a)){
		  int as=fastsign(a,contextptr);
		  gen avar,aa,ab; vecteur av;
		  if (as==0){
		    av=lidnt(a);
		    if (av.size()==1 && !equalposcomp(res,av[0]) && is_linear_wrt(a,av[0],aa,ab,contextptr)){
		      as=fastsign(aa,contextptr);
		      if (as==1)
			hyp=symb_superieur_strict(av[0],-ab/aa);
		      else if (as==-1)
			hyp=symb_inferieur_strict(av[0],-ab/aa);
		      if (as){
			res.push_back(av[0]);
			ass.push_back(hyp);
			giac_assume(hyp,contextptr);
		      }
		    }
		  } // end as==0
		} // end quadratic
		varbase=lvarx(base,var);
		if (varbase.size()==1 && lidnt(base).size()==1){
		  gen var0=varbase[0],addhyp;
		  bool dosolve=false;
		  if (var0.type==_IDNT)
		    dosolve=true;
		  if (var0.type==_SYMB){
		    const unary_function_ptr & u=var0._SYMBptr->sommet;
		    gen varf=var0._SYMBptr->feuille;
		    if (varf.type!=_VECT && is_linear_wrt(varf,var,a,b,contextptr)){ // f(a*x+b), if f is trig assume in a*x+b in a period
		      int as=fastsign(a,contextptr);
		      if (as){
			if (u==at_sin || u==at_cos)
			  addhyp=cst_pi;
			else if (u==at_tan)
			  addhyp=cst_pi/2;
			else
			  addhyp=0;
			if (addhyp!=0){
			  if (as==1)
			    addhyp=symb_and(symb_superieur_strict(var,(-addhyp-b)/a),symb_inferieur_strict(var,(addhyp-b)/a));
			  else if (as==-1)
			    addhyp=symb_and(symb_inferieur_strict(var,(-addhyp-b)/a),symb_superieur_strict(var,(addhyp-b)/a));
			}
			dosolve=true;
		      }
		    }
		  }
		  if (dosolve){
		    if (!is_zero(addhyp)){
		      ass.push_back(addhyp);
		      if (addi)
			giac_additionally(addhyp,contextptr);
		      else {
			res.push_back(var);
			giac_assume(addhyp,contextptr);
			addi=true;
		      }
		    }
		    hyp=symbolic(at_solve,makesequence(symb_superieur_strict(base,0),var));
		    hyp=protecteval(hyp,1,contextptr);
		  }
		}
	      }
	    }
	    if (hyp.type==_SYMB){
	      ass.push_back(hyp);
	      if (addi)
		giac_additionally(hyp,contextptr);
	      else {
		res.push_back(var);
		giac_assume(hyp,contextptr);
	      }
	    }
	    if (hyp.type==_VECT){
	      vecteur hypv=*hyp._VECTptr;
	      for (int j=hypv.size()-1;j>=0;--j){
		// j decreasing will give "simpler" auto-assumptions for trig
		gen curhyp=hypv[j];
		if (curhyp.type!=_SYMB)
		  continue;
		const unary_function_ptr & u=curhyp._SYMBptr->sommet;
		if (u!=at_and && u!=at_ou && 
		    u!=at_superieur_strict && u!=at_superieur_egal &&
		    u!=at_inferieur_strict && u!=at_inferieur_egal)
		  continue;
		ass.push_back(curhyp);
		if (addi || j)
		  giac_additionally(curhyp,contextptr);
		else {
		  res.push_back(var);
		  giac_assume(curhyp,contextptr);
		  addi=true;
		}
		break; // solve will return different intervals, we select one
	      }
	    } // end hyp.type==_VECT
	  } // end if lidnt(base) not empty
	} // end if lvar(base).size()>=1
      } // end if expo!=0
    }
    if (!ass.empty())
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << "Auto-assuming " << ass << "\n";
#else
      (void)0;
#endif
    return res;
  }

  gen abs2piecewise(const gen & x,GIAC_CONTEXT){
    return symbolic(at_piecewise,makesequence(symbolic(at_inferieur_strict,x,0),-x,x));
  }

  gen min2piecewise(const gen & g,GIAC_CONTEXT){
    if (g.type!=_VECT || g._VECTptr->size()!=2)
      return symbolic(at_min,g);
    gen a=g._VECTptr->front(),b=g._VECTptr->back();
    return symbolic(at_piecewise,makesequence(symbolic(at_inferieur_strict,a,b),a,b));
  }

  gen max2piecewise(const gen & g,GIAC_CONTEXT){
    if (g.type!=_VECT || g._VECTptr->size()!=2)
      return symbolic(at_min,g);
    gen a=g._VECTptr->front(),b=g._VECTptr->back();
    return symbolic(at_piecewise,makesequence(symbolic(at_inferieur_strict,a,b),b,a));
  }

  gen whenmaxmin2piecewise(const gen & g,GIAC_CONTEXT){
    vector<const unary_function_ptr *> vu;
    vu.push_back(at_min); 
    vu.push_back(at_max); 
    vector <gen_op_context> vv;
    vv.push_back(min2piecewise);
    vv.push_back(max2piecewise);
    gen r=subst(g,vu,vv,true,contextptr);
    r=when2piecewise(r,contextptr);
    return r;
  }

#if defined(HP39) && defined(__GNUC__)
  static inline bool hp39_osc_stop() { return ctrl_c || interrupted || kbd_interrupted; }
#include "hp39_osc_primitive.h"

  namespace hp39_osc {
    static bool word(const gen &g) {
      return g.type==_INT_ && !g.subtype && g.val>=-2147483647;
    }
    static bool scalar(const gen &g,Q &z) {
      if (word(g)) { z=Q{g.val,1}; return true; }
      if (g.type!=_FRAC || g.subtype || !word(g._FRACptr->num) ||
          !word(g._FRACptr->den) || g._FRACptr->den.val<=0) return false;
      z=Q{g._FRACptr->num.val,g._FRACptr->den.val};
      return true;
    }
    static bool seq(const gen &f) {
      return f.type==_VECT && f.subtype==_SEQ__VECT && f._VECTptr->size()>=2;
    }
    struct Reader {
      const gen &x;
      unsigned budget;
      const gen *envelope,*phase;
      Q a,b;
      bool sine;
      Polynomial p;
      explicit Reader(const gen &v) : x(v),budget(72),envelope(0),phase(0),
        a{0,1},b{0,1},sine(false),p(1) {}
      bool variable(const gen &g) const { return g.type==_IDNT && !g.subtype && g==x; }
      bool monomial(const gen &g,Q &c,int &k,unsigned depth) {
        if (!depth || !budget || hp39_osc_stop()) return false;
        --budget;
        if (variable(g)) return ++k<=max_degree;
        Q t;
        if (scalar(g,t)) return mul(t,c,c);
        if (g.type!=_SYMB) return false;
        const gen &f=g._SYMBptr->feuille;
        const unary_function_ptr &op=g._SYMBptr->sommet;
        if (op==at_neg) { c=minus(c); return monomial(f,c,k,depth-1); }
        if (op==at_inv && scalar(f,t) && t.n)
          return mul(t.n<0?Q{-t.d,-t.n}:Q{t.d,t.n},c,c);
        if (!seq(f)) return false;
        const vecteur &v=*f._VECTptr;
        if (op==at_pow && v.size()==2 && variable(v.front()) && word(v.back())) {
          const int d=v.back().val;
          if (d<=0 || d>max_degree-k) return false;
          k+=d;
          return true;
        }
        if (op!=at_prod) return false;
        for (const gen &e:v)
          if (!monomial(e,c,k,depth-1)) return false;
        return true;
      }
      bool slope(const gen &arg,Q &z) {
        z=Q{1,1}; int k=0;
        return monomial(arg,z,k,6) && k==1 && z.n;
      }
      bool add_term(const gen &g,Polynomial &r) {
        Q c={1,1}; int k=0;
        return monomial(g,c,k,6) && r.accumulate(k,c);
      }
      bool factor(const gen &g) {
        if (!budget || hp39_osc_stop()) return false;
        --budget;
        if (g.is_symb_of_sommet(at_exp)) {
          if (envelope || !slope(g._SYMBptr->feuille,a)) return false;
          envelope=&g;
          return true;
        }
        if (g.is_symb_of_sommet(at_sin) || g.is_symb_of_sommet(at_cos)) {
          if (phase || !slope(g._SYMBptr->feuille,b)) return false;
          phase=&g._SYMBptr->feuille;
          sine=g.is_symb_of_sommet(at_sin);
          return true;
        }
        Polynomial r;
        if (g.is_symb_of_sommet(at_plus)) {
          const gen &f=g._SYMBptr->feuille;
          if (!seq(f)) return false;
          for (const gen &term:*f._VECTptr)
            if (!add_term(term,r)) return false;
        }
        else if (!add_term(g,r)) return false;
        return p.multiply(r);
      }
      bool read(const gen &g) {
        const gen &f=g._SYMBptr->feuille;
        if (!seq(f)) return false;
        for (const gen &fac:*f._VECTptr)
          if (!factor(fac)) return false;
        return (envelope || phase) && (p.degree || p.coeff[0].n);
      }
    };
    static gen emit(const Q *p,int n,const gen &x,GIAC_CONTEXT) {
      gen value=0;
      for (int i=n;i>=0;--i) if (p[i].n) {
        gen term=p[i].d==1?gen(p[i].n):rdiv(gen(p[i].n),gen(p[i].d),contextptr);
        if (i) term=term*(i==1?x:gen(symb_pow(x,i)));
        value=value+term;
      }
      return value;
    }
    static __attribute__((noinline)) bool primitive(const gen &g,const gen &x,gen &out,GIAC_CONTEXT) {
      if (!contextptr || contextptr->previous || contextptr->globalcontextptr!=contextptr ||
          !contextptr->tabptr || hp39_osc_stop() ||
          (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()) ||
          approx_mode(contextptr) || complex_mode(contextptr) || complex_variables(contextptr) ||
          auto_assume(contextptr) || step_infolevel(contextptr) || debug_infolevel ||
          calc_mode(contextptr) || xcas_mode(contextptr) || rpn_mode(contextptr) ||
          python_compat(contextptr) || keep_algext(contextptr) || !convert_rootof(contextptr) ||
          !hpDefaultEpsilon(contextptr) || autosimplify(contextptr)!="regroup" ||
          !angle_radian(contextptr) || x.type!=_IDNT || x.subtype ||
          !tab16 || !tab24 || !tab32 || freeslotmem()<20u*1024u) return false;
      const char *name=x._IDNTptr->id_name;
      if (!name || !*name || *name==' ' || contextptr->tabptr->find(name)!=contextptr->tabptr->end())
        return false;
      Reader r(x);
      Primitive plan;
      if (!r.read(g) || !plan.compute(r.p.coeff,r.p.degree,r.a,r.b)) return false;
      // The exact certificate is complete before constructing a Giac object.
      gen value=emit(plan.re,r.p.degree,x,contextptr);
      if (r.phase) {
        const gen sym=emit(plan.im,r.p.degree,x,contextptr);
        const gen c=cos(*r.phase,contextptr),s=sin(*r.phase,contextptr);
        value=r.sine ? sym*c+value*s : value*c-sym*s;
      }
      if (r.envelope) value=(*r.envelope)*value;
      if (hp39_osc_stop()) return false;
      out=value;
      return true;
    }
  }
#endif

#ifdef HP39
  // On a symmetric finite interval, classify sin(x)/(x^(2k)+c)
  // before splitting at the base of the power. Do not apply oddness
  // blindly: a negative offset can hide two non-central real poles.
  static int hpSineDenominator(const gen &g,const gen &x,const gen &b){
    const vecteur *q=hpBinary(g,at_division);
    if (!q || !q->front().is_symb_of_sommet(at_sin) ||
        q->front()._SYMBptr->feuille!=x) return 0;
    const vecteur *s=hpBinary(q->back(),at_plus);
    if (!s) return 0;
    const bool first=s->front().is_symb_of_sommet(at_pow);
    const vecteur *p=hpBinary(first?s->front():s->back(),at_pow);
    if (!p || p->front()!=x || !hpLiteral(p->back()) ||
        p->back().val<=0 || (p->back().val&1)) return 0;
    const gen &c=first?s->back():s->front();
    const bool neg=c.is_symb_of_sommet(at_neg);
    int n,d;
    if (!hpEndpoint(neg?c._SYMBptr->feuille:c,n,d)) return 0;
    if (neg) n=-n;
    if (n>0) return 1; // strictly positive denominator everywhere on R
    // For 0 < -c <= 1 <= b, both roots are simple and in [-b,b].
    // sin is nonzero there in all supported angle units.
    return n<0 && -n<=d && hpLiteral(b) && b.val>=1 ? -1 : 0;
  }
#endif

#ifdef HP39
  static bool hpPolynomialArea(const vecteur &v,const gen &x,gen &result,GIAC_CONTEXT);
  static bool hpPolynomialSequence(const vecteur &v,const gen &step,gen &result,GIAC_CONTEXT);
#endif
  static gen _integrate_(const gen &args,GIAC_CONTEXT,bool real_interval){
#ifdef LOGINT
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("integrate begin") << '\n';
#else
    (void)0;
#endif
#endif
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    vecteur v(gen2vecteur(args));
    if (v.size()==1){
      gen a,b,c=eval(args,1,contextptr);
      if (c.type==_SPOL1){
	sparse_poly1 res=*c._SPOL1ptr;
	sparse_poly1::iterator it=res.begin(),itend=res.end();
	for (;it!=itend;++it){
	  gen e=it->exponent+1;
	  if (e==0)
	    return sparse_poly1(1,monome(undef,undef));
	  it->coeff=it->coeff/e;
	  it->exponent=e;
	}
	return res;
      }
      if (c.type==_VECT && c.subtype==_POLY1__VECT){
	vecteur v=*c._VECTptr;
	reverse(v.begin(),v.end());
	v=integrate(v,1);
	reverse(v.begin(),v.end());      
	v.push_back(0);
	return gen(v,_POLY1__VECT);
      }
      if (is_algebraic_program(c,a,b) && a.type!=_VECT)
	return symbolic(at_program,makesequence(a,0,hpIntegrate(gen(makevecteur(b,a),_SEQ__VECT),contextptr)));
      if (calc_mode(contextptr)==1)
	v.push_back(ggb_var(v.front()));
      else
	v.push_back(vx_var);
    }
    int s=int(v.size());
    if (!adjust_int_sum_arg(v,s))
      return gensizeerr(contextptr);
    if (s>=4 && complex_mode(contextptr)){
      complex_mode(false,contextptr);
      gen res=hpIntegrate(args,contextptr);
      complex_mode(true,contextptr);
      return res;
    }
    if (s==1)
      return gentoofewargs("integrate");
    if (s==3){ 
      if (calc_mode(contextptr)!=1)
	// indefinite integration with constant of integration
	return hpIntegrate(gen(makevecteur(v[0],v[1]),_SEQ__VECT),contextptr)+v[2];
      v.insert(v.begin()+1,ggb_var(eval(v.front(),1,contextptr)));
      ++s;
    }
    if (s>6)
      return gentoomanyargs("integrate");
    gen x=v[1];
    if (x.is_symb_of_sommet(at_unquote))
      x=eval(x,1,contextptr);
    if (storcl_38 && x.type==_IDNT && storcl_38(x,0,x._IDNTptr->id_name,undef,false,contextptr,NULL,false)){
      identificateur t("t_");
      x=v[1];
      v[0]=quotesubst(v[0],x,t,contextptr);
      v[1]=t;
      gen res=hpIntegrate(gen(v,_SEQ__VECT),contextptr);
      return quotesubst(res,t,x,contextptr);
    }
    if (x.type!=_IDNT){
      if (x.type<_IDNT)
	return gensizeerr(contextptr);
      if (abs_calc_mode(contextptr)==38 && x.type!=_SYMB)
	return gensizeerr(contextptr);
      if (x.type==_SYMB && x._SYMBptr->sommet!=at_of && x._SYMBptr->sommet!=at_at)
	return gensizeerr(contextptr);
      identificateur t(" t");
      v[0]=quotesubst(v[0],x,t,contextptr);
      v[1]=t;
      gen res=hpIntegrate(gen(v,_SEQ__VECT),contextptr);
      return quotesubst(res,t,x,contextptr);
    }
    int quoted=0;
    if (x._IDNTptr->quoted){
      quoted=*x._IDNTptr->quoted;
      *x._IDNTptr->quoted=1;
    }
    for (int i=2;i<s;++i){
      v[i]=eval(v[i],eval_level(contextptr),contextptr);
      if (v[i].is_symb_of_sommet(at_pnt))
	return gensizeerr(contextptr);
    }
#ifdef HP39
    if (s==4 && args.subtype==_SEQ__VECT){
      gen area;
      if (hpPolynomialArea(v,x,area,contextptr)){
        if (x._IDNTptr->quoted) *x._IDNTptr->quoted=quoted;
        return area;
      }
    }
#endif
#if 0 // ndef USE_GMP_REPLACEMENTS
    if (calc_mode(contextptr)==1){
      if (s>2) 
	ggb_num_coeff(v[2]);
      if (s>3) 
	ggb_num_coeff(v[3]);
    }
#endif
    int bound_mode=0;
    if (s>=4){ // take care of boundaries when evaluating
      if (v.back()==at_assume){
        if (real_interval && s==5) bound_mode=REAL_PRIMITIVE_PHASE;
	--s;
	v.pop_back();
      }
      else {
	gen xval=assumeeval(x,contextptr);
	gen a(v[2]),b(v[3]);
	if (evalf_double(a,1,contextptr).type==_DOUBLE_ && evalf_double(b,1,contextptr).type==_DOUBLE_){
	  bool neg=false;
	  if (is_greater(v[2],v[3],contextptr)){
	    a=v[3]; b=v[2];
	    neg=true;
	    v[2]=a; v[3]=b;
	  }
	  vecteur lv=lop(lvarx(v[0],v[1]),at_pow);
	  lv=mergevecteur(lv,lop(lvarx(v[0],v[1]),at_surd));
	  lv=mergevecteur(lv,lop(lvarx(v[0],v[1]),at_NTHROOT));
#ifdef HP39
          // A positive integer power of sine has no branch at its zeros.
          // Splitting there can turn a removable singularity (e.g. sin(x)^2/x)
          // into two separately unrepresentable endpoint evaluations.
          if (lv.size()==1 && lv[0].is_symb_of_sommet(at_pow) && a==-b){
            const int regular=hpSineDenominator(v[0],x,b);
            if (regular<0){
              if (x._IDNTptr->quoted) *x._IDNTptr->quoted=quoted;
              return undef;
            }
            const gen &f=lv[0]._SYMBptr->feuille;
            if (regular) lv.clear();
            else if (f.type==_VECT && f._VECTptr->size()==2 &&
                f._VECTptr->front().is_symb_of_sommet(at_sin) &&
                f._VECTptr->back().type==_INT_ && f._VECTptr->back().val>0){
              // Only certify sin(k*x); e.g. sin(1/x) is not analytic at 0.
              const gen &arg=f._VECTptr->front()._SYMBptr->feuille;
              gen k,d;
              if (is_linear_wrt(arg,x,k,d,contextptr) && k.type==_INT_ && k.val && is_zero(d))
                lv.clear();
            }
          }
#endif
	  if (lv.size()==1 && v[1].type==_IDNT){
	    gen powarg=lv[0][1];
	    if (lv[0][0]==at_NTHROOT)
	      powarg=lv[0][2];
	    lv=protect_solve(powarg,*v[1]._IDNTptr,0,contextptr);
	    for (int i=0;i<int(lv.size());++i){
	      if (is_strictly_greater(lv[i],a,contextptr) && is_strictly_greater(b,lv[i],contextptr)){
		v[3]=lv[i];
		const bool child=real_interval && hpRealSplit(a,lv[i],b);
		gen res1=hpIntegrate(v,contextptr,child);
		v[3]=b;
		v[2]=lv[i];
		gen res2=hpIntegrate(v,contextptr,child);
		res2=res1+res2;
		return neg?-res2:res2;
	      }
	    }
	  }
	  giac_assume(symb_and(symb_superieur_egal(x,a),symb_inferieur_egal(x,b)),contextptr);
	  v.push_back(at_assume);
	  gen res=protect_integrate(gen(v,_SEQ__VECT),contextptr,real_interval);
	  restorepurge(xval,x,contextptr);
	  return neg?-res:res;
	}
	if (is_greater(b,a,contextptr)){
	  if (x==b)
	    giac_assume(symb_superieur_egal(x,a),contextptr);
	  else
	    giac_assume(symb_and(symb_superieur_egal(x,a),symb_inferieur_egal(x,b)),contextptr);
	  v.push_back(at_assume);
	  gen res=protect_integrate(gen(v,_SEQ__VECT),contextptr);
	  restorepurge(xval,x,contextptr);
	  return res;
	}
	else {
	  if (is_greater(a,b,contextptr)){
	    giac_assume(symb_and(symb_superieur_egal(x,b),symb_inferieur_egal(x,a)),contextptr);
	    v.push_back(at_assume);
	    gen res=protect_integrate(gen(v,_SEQ__VECT),contextptr);
	    restorepurge(xval,x,contextptr);
	    return res;
	  }
	}
      }
    }
    bool b_acosh=keep_acosh_asinh(contextptr);
    keep_acosh_asinh(true,contextptr);
#ifdef NO_STDEXCEPT
    if (contextptr && contextptr->quoted_global_vars && !is_assumed_real(x,contextptr)){
      contextptr->quoted_global_vars->push_back(x);
      gen tmp=eval(v[0],eval_level(contextptr),contextptr); 
      tmp=Heavisidetopiecewise(tmp,contextptr);
      if (!is_undef(tmp)) v[0]=tmp;
      contextptr->quoted_global_vars->pop_back();
    }
    else {
      gen tmp=eval(v[0],eval_level(contextptr),contextptr); 
      tmp=Heavisidetopiecewise(tmp,contextptr);
      if (!is_undef(tmp)) v[0]=tmp;
    }
#else
    try {
      if (contextptr && contextptr->quoted_global_vars && !is_assumed_real(x,contextptr)){
	contextptr->quoted_global_vars->push_back(x);
	gen tmp=eval(v[0],eval_level(contextptr),contextptr); 
	tmp=Heavisidetopiecewise(tmp,contextptr);
	if (!is_undef(tmp)) v[0]=tmp;
	contextptr->quoted_global_vars->pop_back();
      }
      else {
	gen tmp=eval(v[0],eval_level(contextptr),contextptr); 
	tmp=Heavisidetopiecewise(tmp,contextptr);
	if (!is_undef(tmp)) v[0]=tmp;
      }
    } catch (std::runtime_error & err){
      last_evaled_argptr(contextptr)=NULL;
      CERR << "Unable to eval " << v[0] << ": " << err.what() << '\n';
    }
#endif
    keep_acosh_asinh(b_acosh,contextptr);
    if (x._IDNTptr->quoted)
      *x._IDNTptr->quoted=quoted;    
    if (s>4 || (approx_mode(contextptr) && (s==4)) ){
      v[1]=x;
      return intnum(gen(v,_SEQ__VECT),false,contextptr,true);
    }
    gen rem,borne_inf,borne_sup,res,v0orig,aorig,borig;
    if (s==4){
#ifndef POCKETCAS
      if ( (has_num_coeff(v[0]) ||
	    v[2].type==_FLOAT_ || v[2].type==_DOUBLE_ || v[2].type==_REAL ||
	    v[3].type==_FLOAT_ || v[3].type==_DOUBLE_ || v[3].type==_REAL)){
	vecteur ld=makevecteur(unsigned_inf,cst_pi);
	// should first remove mute variables inside embedded sum/int/fsolve
	lidnt(makevecteur(true_lidnt(v[0]),evalf_double(v[2],1,contextptr),evalf_double(v[3],1,contextptr)),ld,false);
	ld.erase(ld.begin());
	ld.erase(ld.begin());
	if (ld==vecteur(1,v[1]) || ld.empty())
	  return intnum(gen(makevecteur(v[0],v[1],v[2],v[3]),_SEQ__VECT),false,contextptr,true);
      }
#endif
      v0orig=v[0];
      aorig=borne_inf=v[2];
      borig=borne_sup=v[3];
      if (borne_inf==borne_sup)
	return 0;
      v[0]=ceil2floor(v[0],contextptr,true);
      vecteur lfloor(lop(v[0],at_floor));
      lfloor=lvarx(lfloor,x);
      if (!lfloor.empty()){
	gen a,b,l,cond=lfloor.front()._SYMBptr->feuille,tmp;
	if (lvarx(cond,x).size()>1 || !is_linear_wrt(cond,x,a,b,contextptr) ){
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << gettext("Floor definite integration: can only handle linear < or > condition") << '\n';
#else
	  (void)0;
#endif
	  if (!tegral(v0orig,x,aorig,borig,1e-12,(1<<10),res,true,contextptr))
	    return undef;
	  return res;
	}
	if (is_inf(borne_inf) || is_inf(borne_sup)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << gettext("Floor definite integration: unable to handle infinite boundaries") << '\n';
#else
	  (void)0;
#endif
	}
	else {
	  // find integers of the form a*x+b in [borne_inf,borne_sup]
	  gen n1=_floor(a*borne_inf+b,contextptr);
	  // n1=a*x+b -> x=(n1-b)/a
	  gen stepx,stepn;
	  if (is_positive(a,contextptr)){
	    stepx=inv(a,contextptr);
	    stepn=1;
	  }
	  else {
	    stepx=-inv(a,contextptr);
	    stepn=-1;
	  }
	  gen cur=borne_inf,next=(n1+stepn-b)/a,res=0;
	  if (stepn==-1 && n1==a*borne_inf+b)
	    n1 -= 1;
	  for (;is_greater(borne_sup,next,contextptr); cur=next,next+=stepx,n1+=stepn){
	    tmp=quotesubst(v[0],lfloor.front(),n1,contextptr);
	    res += hpIntegrate(makesequence(tmp,x,cur,next),contextptr);
#ifdef TIMEOUT
	    control_c();
#endif
	    if (ctrl_c || interrupted) { 
	      interrupted = true; ctrl_c=false;
	      gensizeerr(gettext("Stopped by user interruption."),res);
	      return res;
	    }
	    if (is_undef(res))
	      return res;
	  }
	  tmp=quotesubst(v[0],lfloor.front(),n1,contextptr);
	  res += hpIntegrate(makesequence(tmp,x,cur,borne_sup),contextptr);
	  return ck_int_numerically(v0orig,x,aorig,borig,res,contextptr);
	}
      }
      v[0]=whenmaxmin2piecewise(v[0],contextptr);
      vecteur lpiece(lop(v[0],at_piecewise));
      lpiece=lvarx(lpiece,x);
      if (!lpiece.empty()){
	bool chsign=is_strictly_greater(borne_inf,borne_sup,contextptr);
	if (chsign)
	  swapgen(borne_inf,borne_sup);
	res=0;
	gen piece=lpiece.front();
	if (!piece.is_symb_of_sommet(at_piecewise))
	  return gensizeerr(contextptr);
	gen piecef=piece._SYMBptr->feuille;
	if (piecef.type!=_VECT || piecef._VECTptr->size()<2)
	  return gensizeerr(contextptr);
	vecteur & piecev = *piecef._VECTptr;
	// check conditions: they must be linear wrt x
	int vs=int(piecev.size());
	for (int i=0;i<vs/2;++i){
	  bool unable=true;
	  gen cond=piecev[2*i];
	  if (is_zero(cond))
	    continue;
	  if (is_one(cond)){
	    gen tmp=quotesubst(v[0],piece,piecev[2*i+1],contextptr);
	    res += hpIntegrate(gen(makevecteur(tmp,x,borne_inf,borne_sup),_SEQ__VECT),contextptr);
	    return ck_int_numerically(v0orig,x,aorig,borig,(chsign?-res:res),contextptr);
	  }
	  if (is_equal(cond) || cond.is_symb_of_sommet(at_same)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	    *logptr(contextptr) << gettext("Assuming false condition ") << cond << '\n';
#else
	    (void)0;
#endif
	    continue;
	  }
	  if (cond.is_symb_of_sommet(at_different)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	    *logptr(contextptr) << gettext("Assuming true condition ") << cond << '\n';
#else
	    (void)0;
#endif
	    v[0]=quotesubst(v[0],piece,piecev[2*i+1],contextptr);
	    res += hpIntegrate(gen(makevecteur(v[0],x,borne_inf,borne_sup),_SEQ__VECT),contextptr);
	    return ck_int_numerically(v0orig,x,aorig,borig,(chsign?-res:res),contextptr);
	  }
	  if (cond.is_symb_of_sommet(at_superieur_strict) || cond.is_symb_of_sommet(at_superieur_egal)){
	    cond=cond._SYMBptr->feuille[0]-cond._SYMBptr->feuille[1];
	    unable=false;
	  }
	  if (cond.is_symb_of_sommet(at_inferieur_strict) || cond.is_symb_of_sommet(at_inferieur_egal)){
	    cond=cond._SYMBptr->feuille[1]-cond._SYMBptr->feuille[0];
	    unable=false;
	  }
	  gen a,b,l;
	  if (unable || !is_linear_wrt(cond,x,a,b,contextptr)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	    *logptr(contextptr) << gettext("Piecewise definite integration: can only handle linear < or > condition") << '\n';
#else
	    (void)0;
#endif
	    if (!tegral(v0orig,x,aorig,borig,1e-12,(1<<10),res,true,contextptr))
	      return undef;
	    return res;
	  }
	  // check if a*x+b>0 on [borne_inf,borne_sup]
	  l=-b/a;
	  bool positif=ck_is_greater(a,0,contextptr);
	  gen tmp=quotesubst(v[0],piece,piecev[2*i+1],contextptr);
	  if (ck_is_greater(l,borne_sup,contextptr)){
	    // borne_inf < borne_sup <= l
	    if (positif) // test is false, continue
	      continue;
	    // test is true we can compute the integral
	    res += hpIntegrate(gen(makevecteur(tmp,x,borne_inf,borne_sup),_SEQ__VECT),contextptr);
	    return ck_int_numerically(v0orig,x,aorig,borig,(chsign?-res:res),contextptr);
	  }
	  if (ck_is_greater(borne_inf,l,contextptr)){
	    // l <= borne_inf < borne_sup
	    if (!positif) // test is false, continue
	      continue;
	    // test is true we can compute the integral
	    res += hpIntegrate(gen(makevecteur(tmp,x,borne_inf,borne_sup),_SEQ__VECT),contextptr);
	    return ck_int_numerically(v0orig,x,aorig,borig,(chsign?-res:res),contextptr);
	  }
	  // borne_inf<l<borne_sup
	  if (positif){
	    // compute integral between l and borne_sup
	    res += hpIntegrate(gen(makevecteur(tmp,x,l,borne_sup),_SEQ__VECT),contextptr);
	    borne_sup=l; // continue with integral from borne_inf to l
	    continue;
	  }
	  // compute integral between borne_inf and l
	  res += hpIntegrate(gen(makevecteur(tmp,x,borne_inf,l),_SEQ__VECT),contextptr);
	  borne_inf=l; // continue with integral from l to borne_sup
	}
	if (vs%2){
	  v[0]=quotesubst(v[0],piece,piecev[vs-1],contextptr);
	  res += hpIntegrate(gen(makevecteur(v[0],x,borne_inf,borne_sup),_SEQ__VECT),contextptr);
	}
	return ck_int_numerically(v0orig,x,aorig,borig,(chsign?-res:res),contextptr); // return chsign?-res:res;
      } // end piecewise
      if (intgab(v[0],x,borne_inf,borne_sup,res,contextptr)){
	// additional check for singularities in ggb mode
	if (calc_mode(contextptr)==1 || abs_calc_mode(contextptr)==38){
	  bool ordonne=is_greater(borne_sup,borne_inf,contextptr);
	  vecteur sp=protect_find_singularities(v[0],*x._IDNTptr,false,contextptr);
	  int sps=int(sp.size());
	  for (int i=0;i<sps;i++){
	    if ( (ordonne && is_strictly_greater(sp[i],borne_inf,contextptr) && is_strictly_greater(borne_sup,sp[i],contextptr) ) || 
		 (!ordonne && is_strictly_greater(sp[i],borne_sup,contextptr) && is_strictly_greater(borne_inf,sp[i],contextptr) )
		 ){
	      if (!is_zero(limit(v[0]*(sp[i]-x),*x._IDNTptr,sp[i],0,contextptr)))
		return undef;
	    }   
	  }
	}
      	return res;
      }
    }
    gen primitive;
    // fast check if we are integrating over a period
    // if so we can shift integration to
    // simplify one of the functions
    if (s==4 && !is_inf(borne_sup) && !is_inf(borne_inf)){
      gen v0ab=subst(v[0],x,x+borne_sup-borne_inf,false,contextptr)-v[0];
      gen tmpv0ab=recursive_ratnormal(v0ab,contextptr);
      if (!contains(tmpv0ab,undef)) 
	v0ab=tmpv0ab;
      if (is_zero(v0ab)){
	vecteur l(rlvarx(v[0],x));
	unsigned i=0; gen a,b;
	for (;i<l.size();++i){
	  if (l[i].type==_SYMB && is_linear_wrt(l[i]._SYMBptr->feuille,x,a,b,contextptr) && !is_zero(a) && !is_zero(b))
	    break;
	}
	if (i<l.size()){
	  vecteur vin=makevecteur(x,l[i]),vout=makevecteur(x-b/a,l[i]._SYMBptr->sommet(a*x,contextptr));
	  v[0]=subst(v[0],vin,vout,false,contextptr);
	}
      }
    }
    if (s==2){
#if defined(HP39) && defined(__GNUC__)
      if (v[0].is_symb_of_sommet(at_prod)) {
        if (hp39_osc::primitive(v[0],x,primitive,contextptr)) return primitive;
        if (hp39_osc_stop()) return undef;
      }
#endif
      // Check the original variable before a root substitution introduces
      // a fresh dummy. Definite integrals must prove eligibility earlier.
      const int mode=angle_mode(contextptr);
      bool real_phase=false;
      if ((mode==1 || mode==2) && contextptr && !contextptr->previous &&
          contextptr->tabptr && !complex_mode(contextptr) && !complex_variables(contextptr) &&
          x.type==_IDNT && !x.subtype &&
          contextptr->tabptr->find(x._IDNTptr->id_name)==contextptr->tabptr->end() &&
          taille(v[0],64)<64 && !has_i(v[0])){
        // Before linear_apply can pull out an unverified parameter.
        const vecteur names=lidnt(v[0]);
        real_phase=names.size()==1 && names.front()==x;
      }
      primitive=integrate_chknum(v[0],x,rem,contextptr,real_phase?REAL_PRIMITIVE_PHASE:0);
      if (calc_mode(contextptr)==1){
	++ggb_intcounter;
	primitive += diffeq_constante(ggb_intcounter,contextptr);
      }
      if (is_zero(rem))
	return primitive;
      return primitive + symbolic(at_integrate,gen(makevecteur(rem,x),_SEQ__VECT));
    }
    // here s==4
    bool ordonne=is_greater(borne_sup,borne_inf,contextptr);
    bool desordonne=false;
#ifdef NO_STDEXCEPT
    if (ordonne){
      gen xval=assumeeval(x,contextptr);
      giac_assume(symb_and(symb_superieur_egal(x,borne_inf),symb_inferieur_egal(x,borne_sup)),contextptr);
      primitive=integrate_chknum(v[0],x,rem,contextptr,bound_mode);
      primitive=eval(primitive,1,contextptr);
      restorepurge(xval,x,contextptr);
      res=limit(primitive,*x._IDNTptr,borne_sup,-1,contextptr)-limit(primitive,*x._IDNTptr,borne_inf,1,contextptr);
    }
    else {
      if ( (desordonne=is_greater(borne_inf,borne_sup,contextptr) )){
	gen xval=assumeeval(x,contextptr);
	giac_assume(symb_and(symb_superieur_egal(x,borne_sup),symb_inferieur_egal(x,borne_inf)),contextptr);
	primitive=integrate_chknum(v[0],x,rem,contextptr);
	primitive=eval(primitive,1,contextptr);
	restorepurge(xval,x,contextptr);
	res=limit(primitive,*x._IDNTptr,borne_sup,1,contextptr)-limit(primitive,*x._IDNTptr,borne_inf,-1,contextptr) ;
      }
      else {
	primitive=integrate_chknum(v[0],x,rem,contextptr);
	res=limit(primitive,*x._IDNTptr,borne_sup,0,contextptr)-limit(primitive,*x._IDNTptr,borne_inf,0,contextptr);
      }
    }
#else
    try {
      if (ordonne){
	gen xval=assumeeval(x,contextptr);
	giac_assume(symb_and(symb_superieur_egal(x,borne_inf),symb_inferieur_egal(x,borne_sup)),contextptr);
	primitive=integrate_chknum(v[0],x,rem,contextptr,bound_mode);
	primitive=eval(primitive,1,contextptr);
	restorepurge(xval,x,contextptr);
	gen ri=limit(primitive,*x._IDNTptr,borne_inf,1,contextptr);
	gen rs=limit(primitive,*x._IDNTptr,borne_sup,-1,contextptr);
	res=rs-ri;
      }
      else {
	if ( (desordonne=is_greater(borne_inf,borne_sup,contextptr) )){
	  gen xval=assumeeval(x,contextptr);
	  giac_assume(symb_and(symb_superieur_egal(x,borne_sup),symb_inferieur_egal(x,borne_inf)),contextptr);
	  primitive=integrate_chknum(v[0],x,rem,contextptr);
	  primitive=eval(primitive,1,contextptr);
	  restorepurge(xval,x,contextptr);
	  res=limit(primitive,*x._IDNTptr,borne_sup,1,contextptr)-limit(primitive,*x._IDNTptr,borne_inf,-1,contextptr) ;
	}
	else {
	  primitive=integrate_chknum(v[0],x,rem,contextptr);
	  res=limit(primitive,*x._IDNTptr,borne_sup,0,contextptr)-limit(primitive,*x._IDNTptr,borne_inf,0,contextptr);
	}
      }
    } catch (std::runtime_error & e){
      last_evaled_argptr(contextptr)=NULL;
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << "Error trying to find limit of " << primitive << '\n';
#else
      (void)0;
#endif
      return symbolic(at_integrate,makesequence(v[0],x,borne_inf,borne_sup));
    }
#endif
    if (!lop(res,at_bounded_function).empty())
      res=undef;
    if (is_undef(res)){
      if (res.type==_STRNG && abs_calc_mode(contextptr)==38)
	return res;
      res=subst(primitive,*x._IDNTptr,borne_sup,false,contextptr)-subst(primitive,*x._IDNTptr,borne_inf,false,contextptr);
    }
    vecteur sp;
    gen prim2(primitive);
    // remove multiplicative constants to compute sp
    if (prim2.is_symb_of_sommet(at_prod)){
      gen primf=prim2._SYMBptr->feuille;
      if (primf.type==_VECT){
	vecteur primv=*primf._VECTptr,primv2;
	for (int i=0;i<primv.size();++i){
	  if (contains(lidnt(primv[i]),x))
	    primv2.push_back(primv[i]);
	}
	prim2=symbolic(at_prod,gen(primv2,_SEQ__VECT));
      }
    }
    sp=lidnt(evalf(makevecteur(prim2,borne_inf,borne_sup),1,contextptr));
    if (sp.size()>1){
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("No checks were made for singular points of antiderivative ")+primitive.print(contextptr)+gettext(" for definite integration in [")+borne_inf.print(contextptr)+","+borne_sup.print(contextptr)+"]" << '\n' ;
#else
      (void)0;
#endif
      sp.clear();
    }
    else {
      if ((is_inf(borne_inf) || evalf_double(borne_inf,1,contextptr).type==_DOUBLE_)
	  && (is_inf(borne_sup) || evalf_double(borne_sup,1,contextptr).type==_DOUBLE_)){
	gen xval=assumeeval(x,contextptr);
	if (is_greater(borne_sup,borne_inf,contextptr))
	  giac_assume(symb_and(symb_superieur_egal(x,borne_inf),symb_inferieur_egal(x,borne_sup)),contextptr);
	else
	  giac_assume(symb_and(symb_superieur_egal(x,borne_sup),symb_inferieur_egal(x,borne_inf)),contextptr);
	sp=protect_find_singularities(primitive,*x._IDNTptr,2,contextptr);
	restorepurge(xval,x,contextptr);
	if (!lidnt(evalf_double(sp,1,contextptr)).empty())
	  return gensizeerr("Unable to handle singularities of "+ primitive.print(contextptr)+" at "+gen(sp).print(contextptr));
      }
      else
	sp=protect_find_singularities(primitive,*x._IDNTptr,0,contextptr);
      if (is_undef(sp)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	*logptr(contextptr) << gettext("Unable to find singular points of antiderivative") << '\n' ;
#else
	(void)0;
#endif
	if (!tegral(v0orig,x,aorig,borig,1e-12,(1<<10),res,true,contextptr))
	  return undef;
	return res;
      }
    }
    // FIXME if v depends on an integer parameter, find values in inf,sup
    comprim(sp);
    int sps=int(sp.size());
    for (int i=0;i<sps;i++){
      if (sp[i].type==_DOUBLE_ || sp[i].type==_REAL || has_op(sp[i],*at_rootof)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	*logptr(contextptr) << gettext("Unable to handle approx. or algebraic extension singular point ")+sp[i].print(contextptr)+gettext(" of antiderivative");
#else
	(void)0;
#endif
	if (!tegral(v0orig,x,aorig,borig,1e-12,(1<<10),res,true,contextptr))
	  return undef;
	return res;
      }
      if ( (ordonne && is_strictly_greater(sp[i],borne_inf,contextptr) && is_strictly_greater(borne_sup,sp[i],contextptr) ) || 
	   (desordonne && is_strictly_greater(sp[i],borne_sup,contextptr) && is_strictly_greater(borne_inf,sp[i],contextptr) )
	   )
	res += limit(primitive,*x._IDNTptr,sp[i],-1,contextptr)-limit(primitive,*x._IDNTptr,sp[i],1,contextptr);
    }
    if (!is_zero(rem)){
      if (is_inf(res))
	return symbolic(at_integrate,gen(makevecteur(v[0],x,v[2],v[3]),_SEQ__VECT));
      if (ordonne || !desordonne)
	res = res + symbolic(at_integrate,gen(makevecteur(rem,x,v[2],v[3]),_SEQ__VECT));
      else
	res = res - symbolic(at_integrate,gen(makevecteur(rem,x,v[3],v[2]),_SEQ__VECT));
      return res;
    }
    return ck_int_numerically(v0orig,x,aorig,borig,res,contextptr);
  }
  // "unary" version
#ifdef HP39
  // With bounds, a raw negative half power enters the interval splitter
  // differently from 1/sqrt(Q) and can confuse its numerical cross-check.
  // In the exact grammar below both have the same principal branch away
  // from the zeros of Q; Giac still decides limits and singularities.
  static bool hpCanonicalBoundRoot(const gen &args,gen &out,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=4 ||
        !contextptr || contextptr->previous || !contextptr->tabptr ||
        approx_mode(contextptr) || complex_mode(contextptr) || complex_variables(contextptr) ||
        auto_assume(contextptr) || calc_mode(contextptr) || xcas_mode(contextptr) ||
        python_compat(contextptr) || step_infolevel(contextptr) || ctrl_c || interrupted) return false;
    const vecteur &v=*args._VECTptr;
    const vecteur *power=hpBinary(v[0],at_pow);
    if (!power || !hpInverseHalf(power->back()) || v[1].type!=_IDNT || v[1].subtype) return false;
    const char *s=v[1]._IDNTptr->id_name;
    if (!s || *s<'a' || *s>'z' || *s=='e' || *s=='i' || s[1] ||
        contextptr->tabptr->find(s)!=contextptr->tabptr->end()) return false;
    unsigned left=22;
    HpIntegralQuad q;
    int a,r,b,t;
    if (!hpIntegralQuad(power->front(),*s,q,7,left) || q.a>=0 ||
        !hpEndpoint(v[2],a,r) || !hpEndpoint(v[3],b,t) ||
        autosimplify(contextptr)!="regroup" || ctrl_c || interrupted) return false;
    const gen root=symbolic(at_sqrt,power->front());
    const gen ratio=symbolic(at_division,makesequence(1,root));
    out=makesequence(ratio,v[1],v[2],v[3]);
    return true;
  }
#endif
#ifdef HP39
  // Explicit, exact real line integral over a continuous elementary path.
  static bool hpLineExpr(const gen &g,const gen &x,const gen &y,unsigned depth,unsigned &left){
    if (!depth || !left || ctrl_c || interrupted) return false;
    --left;
    if (g.type==_INT_ && !g.subtype) return true;
    if (g.type==_IDNT) return g==x || g==y || g==cst_pi;
    if (g.type==_FRAC) return hpLineExpr(g._FRACptr->num,x,y,depth-1,left) && g._FRACptr->den.type==_INT_ && g._FRACptr->den.val!=0;
    if (g.type!=_SYMB) return false;
    const unary_function_ptr &u=g._SYMBptr->sommet; const gen &f=g._SYMBptr->feuille;
    if (u==at_neg || u==at_sin || u==at_cos) return hpLineExpr(f,x,y,depth-1,left);
    if (f.type!=_VECT || f._VECTptr->empty()) return false;
    const vecteur &v=*f._VECTptr;
    if (u==at_pow || u==at_division){
      if (v.size()!=2 || v[1].type!=_INT_ || v[1].subtype) return false;
      if (u==at_division ? v[1].val==0 : (v[1].val<0 || v[1].val>12)) return false;
      return hpLineExpr(v[0],x,y,depth-1,left);
    }
    if (u!=at_plus && u!=at_prod) return false;
    for (unsigned i=0;i<v.size();++i) if (!hpLineExpr(v[i],x,y,depth-1,left)) return false;
    return true;
  }
  static bool hpLineVar(const gen &g,GIAC_CONTEXT){ return g.type==_IDNT && g!=cst_pi && eval(g,1,contextptr)==g; }
  static gen hpLineIntegral(const vecteur &v,GIAC_CONTEXT){
    if (v[0].type!=_VECT || v[1].type!=_VECT || v[0]._VECTptr->size()!=2 || v[1]._VECTptr->size()!=2) return gensizeerr("Line integral requires two field components and two variables");
    const vecteur &w=*v[0]._VECTptr, &xy=*v[1]._VECTptr; const gen &t=v[4];
    if (!angle_radian(contextptr) || complex_mode(contextptr) || complex_variables(contextptr) || approx_mode(contextptr) || auto_assume(contextptr) || !hpLineVar(xy[0],contextptr) || !hpLineVar(xy[1],contextptr) || !hpLineVar(t,contextptr) || xy[0]==xy[1] || t==xy[0] || t==xy[1]) return gensizeerr("Line integral requires exact real radians and three distinct unassigned variables");
    unsigned left=128;
    if (!hpLineExpr(w[0],xy[0],xy[1],12,left) || !hpLineExpr(w[1],xy[0],xy[1],12,left) || !hpLineExpr(v[2],t,undef,12,left) || !hpLineExpr(v[3],t,undef,12,left) || !hpLineExpr(v[5],undef,undef,12,left) || !hpLineExpr(v[6],undef,undef,12,left)) return gensizeerr("Unsupported or non-continuous line-integral expression");
    gen a=eval(v[5],1,contextptr),b=eval(v[6],1,contextptr),af=evalf_double(a,1,contextptr),bf=evalf_double(b,1,contextptr);
    if (af.type!=_DOUBLE_ || bf.type!=_DOUBLE_ || !std::isfinite(af._DOUBLE_val) || !std::isfinite(bf._DOUBLE_val)) return gensizeerr("Line integral requires finite real endpoints");
    if (a==b) return 0;
    const vecteur path=makevecteur(v[2],v[3]);
    gen f=subst(w[0],xy,path,false,contextptr)*derive(v[2],t,contextptr)+subst(w[1],xy,path,false,contextptr)*derive(v[3],t,contextptr);
    if (ctrl_c || interrupted || is_undef(f) || is_inf(f)) return undef;
    gen r=normal(_integrate(makesequence(f,t,a,b),contextptr),contextptr);
    unsigned result_left=128;
    if (!hpLineExpr(r,undef,undef,12,result_left)) return gensizeerr("Exact elementary line integral unavailable");
    return r;
  }
#endif
  gen _integrate(const gen & args,GIAC_CONTEXT){
#ifdef HP39
    if (args.type==_VECT && args.subtype==_SEQ__VECT && args._VECTptr->size()==7 && (args._VECTptr->front().type==_VECT || (*args._VECTptr)[1].type==_VECT)) return hpLineIntegral(*args._VECTptr,contextptr);
#endif
#ifdef HP39
    if (hpProvedAffinePole(args,contextptr)) return undef;
    if (args.type==_VECT && args.subtype==_SEQ__VECT){
      gen area;
      if (hpArcArea(*args._VECTptr,area,contextptr)) return area;
    }
    if (args.type==_VECT && args._VECTptr->size()==4){
      gen root;
      if (hpCanonicalBoundRoot(args,root,contextptr))
        return hpIntegrate(root,contextptr,hpRealInterval(root,contextptr));
    }
#endif
    return hpIntegrate(args,contextptr,hpRealInterval(args,contextptr));
  }
  static gen hpIntegrate(const gen &args,GIAC_CONTEXT,bool real_interval){
    if (complex_variables(contextptr))
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("Warning, complex variables is set, this can lead to fairly complex answers. It is recommended to switch off complex variables in the settings or by complex_variables:=0; and declare individual variables to be complex by e.g. assume(a,complex).") << '\n';
#else
      (void)0;
#endif
    vecteur ass;
    if (auto_assume(contextptr)){
      if (args.type==_VECT && args._VECTptr->size()>=2)
	ass=autoassume(args._VECTptr->front(),(*args._VECTptr)[1],contextptr);
      else if (args.type==_SYMB || args.type==_IDNT)
	ass=autoassume(args,vx_var,contextptr);
    }
    if (!ass.empty())
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << "Run purge(" << ass << "); or purge(unquote(assumptions)) to clear auto-assumptions\n" ;
#else
      (void)0;
#endif
    sto(ass,identificateur("assumptions"),contextptr);
    gen res=_integrate_(args,contextptr,real_interval);
    if (0){
      for (int i=0;i<ass.size();++i){
	purgenoassume(ass[i],contextptr);
      }
    }
    return res;
  }
  static const char _integrate_s []="integrate";
  static string texprintasintegrate(const gen & g,const char * s_orig,GIAC_CONTEXT){
    string s("\\int ");
    if (g.type!=_VECT)
      return s+gen2tex(g,contextptr);
    vecteur v(*g._VECTptr);
    int l(int(v.size()));
    if (!l)
      return s;
    if (l==1)
      return s+gen2tex(v.front(),contextptr);
    if (l==2)
      return s+gen2tex(v.front(),contextptr)+"\\, d"+gen2tex(v.back(),contextptr);
    if (l==4)
      return s+"_{"+gen2tex(v[2],contextptr)+"}^{"+gen2tex(v[3],contextptr)+"}"+gen2tex(v.front(),contextptr)+"\\, d"+gen2tex(v[1],contextptr);
    return s;
  }
  static define_unary_function_eval4_quoted (__integrate,&_integrate,_integrate_s,0,&texprintasintegrate);
  define_unary_function_ptr5( at_integrate ,alias_at_integrate,&__integrate,_QUOTE_ARGUMENTS,true);

  // called by approx_area
  double rombergo(const gen & f0,const gen & x, const gen & a_orig, const gen & b_orig, int n,GIAC_CONTEXT){
    //f est l'expression a integrer, x le nom de la variable, a et b les bornes
    // n si on veut faire 2^n subdivisions
    gen f=eval(f0,1,context0); // otherwise int(1/sqrt(x),x,0,1) fails on 38
    vector<double> T(n+1);
    //ligne du triangle de romberg avec T(n)=aire avec "pts du milieu" 
    //avec 2^n subdivisions
    double  h;
    gen at;
    //at sert a faire les substitutions c'est un gen = au debut a f((a+b)/2)
    //et en cours de prog egal a f(am)
    gen a=a_orig,b=b_orig;
    a=a.evalf(1,contextptr).evalf_double(1,contextptr);
    b=b.evalf(1,contextptr).evalf_double(1,contextptr);
    h=b._DOUBLE_val-a._DOUBLE_val;
    if (h==0)
      return 0;
    //h est la longueur de la subdivision
    //T[0] est l'aire du premier rectangle "pt milieu" f((a+b)/2)*(b-a)
    //puis T[j] = aire des rectangles "pt milieu" pour 2^j subdivisions
    double pui4;
    for (int j=0;j<=n;j++){
      //chaque fois que j augmente de 1 on double le nombre de subdivisions
    
      double ss;
      //ss est la somme provenant des valeurs de f aux points am ainsi rajoutes
      ss=0;
      gen am;
    
      am=a+gen(h/2);
      if (is_exactly_zero(am-a)){
	n=j-1;
	break;
      }
      while (is_greater(b,am,contextptr)){
	at=subst(f,x,am,false,contextptr).evalf(1,contextptr);
	ss=ss+at._DOUBLE_val;
	am=am+gen(h);
      }
      //T[j] est la nouvelle valeur de l'aire calculee avec les "pts  milieu"
      T[j]=ss*h;
    
      h=h/2;
    }
    //pui4 est la valeur de 4^k
    pui4=1;
    for (int j=1;j<=n;j++){ 
      pui4=pui4*4;
      for (int k=0;k<=n-j;k++){
	//on calcule T[k] en appliquant la formule de rec. de romberg
	//avec T[j] qui contient a chaque etape l'integrale par les pts milieu
	T[k]=(pui4*T[k+1]-T[k])/(pui4-1);
     
      }
      //on vient de remplir la kieme ligne on recommence avec j=j+1
      //on doit calculer les "pts du milieu" pour le nouv. j et le mettre ds T[j]
    }
 

    //c'est donc T[0] la meilleur approx de l'integrale
    return(T[0]);
  }

  // Not linked currently
  double rombergt(const gen & f,const gen & x, const gen & a, const gen & b, int n,GIAC_CONTEXT){
    //f est l'expression a integrer, x le nom de la variable, a et b les bornes
    // n si on veut faire 2^n subdivisions
    vector<double> T(n+1);
    //ligne du triangle de romberg avec T(n)=trapezes avec 2^n subdivisions
    double  h;
    gen at;
    //at sert a faire les substitutions c'est un gen egal au debut a f(a)+f(b)
    //et en cours de prog egal a f(am)
    h=b.evalf(1,contextptr)._DOUBLE_val-a.evalf(1,contextptr)._DOUBLE_val;
    if (h==0)
      return 0;
    //h est la longueur de la subdivision
    at=subst(f,x,b,false,contextptr).evalf(1,contextptr)+subst(f,x,a,false,contextptr).evalf(1,contextptr);
    T[0]=at._DOUBLE_val*h/2;
    //T[0] est l'aire du premier trapeze (f(a)+f(b))*(b-a)/2
    //puis T[j] = aire des trapezes pour 2^j subdivisions
    double pui4;
    for (int j=1;j<=n;j++){
      //chaque fois que j augmente de 1 on double le nombre de subdivisions
      h=h/2;
      double ss;
      //ss est la somme provenant des valeurs de f aux points am ainsi rajoutes
      ss=0;
      gen am;
      am=a+gen(h); 
      if (is_exactly_zero(am-a)){
	n=j-1;
	break;
      }
      while (is_greater(b,am,contextptr)){
	at=subst(f,x,am,false,contextptr).evalf(1,contextptr);
	ss=ss+at._DOUBLE_val;
	am=am+gen(2*h);
      }
      //T[j] est la nouvelle valeur de l'aire des trapezes
      T[j]=T[j-1]/2+ss*h;
      //pui4 est la valeur de 4^k
      pui4=1;
      for (int k=j-1;k>=0;k--){
	pui4=pui4*4;
	//on calcule T[k] en appliquant la formule de rec. de romberg
	//avec T[j] qui contient a chaque etape l'integrale par les trapezes
	T[k]=(pui4*T[k+1]-T[k])/(pui4-1);
      }
      //on vient de remplir la kieme ligne on recommence avec j=j+1
      //on doit calculer les trapezes pour le nouveau j et le mettre ds T[j]
    }
    //c'est donc T[0] la meilleur approx de l'integrale
    return(T[0]);
  }

  // find approx value of int(f) using Gauss quadrature with s=15 (order 30)
  // returns approx value of int(f), of int(abs(f)) and error estimate
  // error estimated using embedded order 14 and 6 method as
  // err1=abs(i30-i14); err2=abs(i30-i6); err1*(err1/err2)^2
#if 0
  static bool tegral_util(const gen & f,const gen &x, const gen &a,const gen &b,gen & i30,gen & i30abs, gen &err,GIAC_CONTEXT){
    gen h=evalf_double(b-a,1,contextptr),i14,i6;
    int s30=15,s14=14,s6=6;
    long_double c30[]={0.60037409897572857552e-2,0.31363303799647047846e-1,0.75896708294786391900e-1,0.13779113431991497629,0.21451391369573057623,0.30292432646121831505,0.39940295300128273885,0.50000000000000000000,0.60059704699871726115,0.69707567353878168495,0.78548608630426942377,0.86220886568008502371,0.92410329170521360810,0.96863669620035295215,0.99399625901024271424};
    long_double b30[]={0.15376620998058634177e-1,0.35183023744054062355e-1,0.53579610233585967506e-1,0.69785338963077157224e-1,0.83134602908496966777e-1,0.93080500007781105513e-1,0.99215742663555788228e-1,0.10128912096278063644,0.99215742663555788228e-1,0.93080500007781105514e-1,0.83134602908496966777e-1,0.69785338963077157224e-1,0.53579610233585967507e-1,0.35183023744054062355e-1,0.15376620998058634177e-1};
    long_double b14[]={0.21474028217339757006e-1,0.14373155100418764102e-1,0.92599218105237092609e-1,0.11827741709315709983e-1,0.15847003639679458478,0.38429189419875016111e-2,0.19741290152890658991,0.19741290152890658991,0.38429189419875016111e-2,0.15847003639679458478,0.11827741709315709983e-1,0.92599218105237092608e-1,0.14373155100418764102e-1,0.21474028217339757006e-1};
    long_double b6[]={0.10715760948621577132,0.31130901929813818033e-1,0.36171148858397041065,0,0.36171148858397041065,0.31130901929813818033e-1,0.10715760948621577132};
    vecteur v30(15),v30abs(15);
    for (int i=0;i<15;i++){
      v30[i]=evalf_double(subst(f,x,a+double(c30[i])*h,false,contextptr),1,contextptr);
      v30abs[i]=_l2norm(v30[i],contextptr);
      if (v30abs[i].type!=_DOUBLE_)
	return false;
    }
    i30abs=i30=i14=i6=0;
    for (int i=0;i<15;i++){
      i30 += double(b30[i])*v30[i];
      i30abs += double(b30[i])*v30abs[i];
    }
    for (int i=0;i<=6;i++){
      i14 += double(b14[i])*v30[i];
    }
    for (int i=8;i<=14;i++){
      i14 += double(b14[i-1])*v30[i];
    }
    for (int i=1;i<15;i+=2){
      if (i==7)
	continue;
      i6 += double(b6[(i-1)/2])*v30[i];
    }
    i30 = i30*h;
    i30abs = i30abs*h;
#if defined(HP39) && defined(__GNUC__)
    // Only the absolute norm uses |h|: reversing limits must not make
    // ERR/I30ABS negative and accept the first panel unconditionally.
    if (h.type==_DOUBLE_ && h._DOUBLE_val<0 && __builtin_isfinite(h._DOUBLE_val))
      i30abs=-i30abs;
#endif
    i14 = i14*h;
    i6 = i6*h;
    gen err1=_l2norm(i30-i14,contextptr);
    gen err2=_l2norm(i30-i6,contextptr);
    // check if err1 and err2 corresponds to errors in h^14 and h^6
    if (is_greater(abs(14./6.-ln(err1,contextptr)/ln(err2,contextptr)),.1,contextptr))
      err=err1;
    else {
      err=err1/err2;
      err=err1*(err*err);
    }
    return true;
  }
#else // using -1..1 scaling instead of 0..1
#if defined(HP39) && defined(__GNUC__)
#include "hp39_scalar_sample.h"
#endif


  static bool tegral_util(const gen & f,const gen &x, const gen &a,const gen &b,gen & i30,gen & i30abs, gen &err,GIAC_CONTEXT){
    gen h=evalf_double(b-a,1,contextptr),i14,i6;
    //int s30=15,s14=14,s6=6;
    long_double c30[]={-0.98799251802048542849,-0.93727339240070590430,-0.84820658341042721620,-0.72441773136017004742,-0.57097217260853884754,-0.39415134707756336990,-0.20119409399743452230,0.00000000000000000000,0.20119409399743452230,0.39415134707756336990,0.57097217260853884754,0.72441773136017004742,0.84820658341042721620,0.93727339240070590430,0.98799251802048542849};
    long_double b30[]={0.15376620998058634177e-1,0.35183023744054062355e-1,0.53579610233585967506e-1,0.69785338963077157224e-1,0.83134602908496966777e-1,0.93080500007781105513e-1,0.99215742663555788228e-1,0.10128912096278063644,0.99215742663555788228e-1,0.93080500007781105514e-1,0.83134602908496966777e-1,0.69785338963077157224e-1,0.53579610233585967507e-1,0.35183023744054062355e-1,0.15376620998058634177e-1};
    long_double b14[]={0.21474028217339757006e-1,0.14373155100418764102e-1,0.92599218105237092609e-1,0.11827741709315709983e-1,0.15847003639679458478,0.38429189419875016111e-2,0.19741290152890658991,0.19741290152890658991,0.38429189419875016111e-2,0.15847003639679458478,0.11827741709315709983e-1,0.92599218105237092608e-1,0.14373155100418764102e-1,0.21474028217339757006e-1};
    long_double b6[]={0.10715760948621577132,0.31130901929813818033e-1,0.36171148858397041065,0,0.36171148858397041065,0.31130901929813818033e-1,0.10715760948621577132};
    vecteur v30(15),v30abs(15);
#if defined(HP39) && defined(__GNUC__)
    hp39_samples::Plan<gen> tape;
    const hp39_samples::Scalar scalar={contextptr,x};
    bool compiled=scalar.prepare(f,tape);
#endif
    for (int i=0;i<15;i++){
#if defined(HP39) && defined(__GNUC__)
      const gen point=((a+b)+double(c30[i])*h)/2;
      if (compiled && scalar.finite(point) && tape.sample(point,v30[i],scalar)) {
        // Keep the original norm calculation, summation and error estimate.
      }
      else {
        compiled=false;
        v30[i]=evalf_double(eval(subst(f,x,point,false,contextptr),1,contextptr),1,contextptr);
      }
#else
      v30[i]=evalf_double(eval(subst(f,x,((a+b)+double(c30[i])*h)/2,false,contextptr),1,contextptr),1,contextptr);
#endif
      v30abs[i]=_l2norm(v30[i],contextptr);
      if (v30abs[i].type!=_DOUBLE_)
	return false;
    }
    i30abs=i30=i14=i6=0;
    for (int i=0;i<=7;i++){
      i30 += double(b30[i])*v30[i];
      if (i<7)
	i30 += double(b30[14-i])*v30[14-i];
      i30abs += double(b30[i])*v30abs[i];
      if (i<7)
	i30abs += double(b30[14-i])*v30abs[14-i];
    }
    for (int i=0;i<=6;i++){
      i14 += double(b14[i])*v30[i];
    }
    for (int i=8;i<=14;i++){
      i14 += double(b14[i-1])*v30[i];
    }
    for (int i=1;i<15;i+=2){
      if (i==7)
	continue;
      i6 += double(b6[(i-1)/2])*v30[i];
    }
    i30 = i30*h;
    i30abs = i30abs*h;
#if defined(HP39) && defined(__GNUC__)
    // Only the absolute norm uses |h|: reversing limits must not make
    // ERR/I30ABS negative and accept the first panel unconditionally.
    if (h.type==_DOUBLE_ && h._DOUBLE_val<0 && __builtin_isfinite(h._DOUBLE_val))
      i30abs=-i30abs;
#endif
    i14 = i14*h;
    i6 = i6*h;
    gen err1=_l2norm(i30-i14,contextptr);
    gen err2=_l2norm(i30-i6,contextptr);
    if (is_exactly_zero(err1) || is_exactly_zero(err2))
      err=0;
    else {
      // check if err1 and err2 corresponds to errors in h^14 and h^6
      if (is_greater(abs(14./6.-ln(err1,contextptr)/ln(err2,contextptr)),.1,contextptr))
	err=err1;
      else {
	err=err1/err2;
	err=err1*(err*err);
      }
    }
    return true;
  }
#endif

  bool approxint_exact(const gen &f,const gen &x,GIAC_CONTEXT){
    if (!lop(f,at_when).empty() || !lop(f,at_piecewise).empty())
      return false;
    if (!loptab(Heavisidetosign(f,contextptr),sign_floor_ceil_round_tab).empty() )
      return false;
    if (f.type!=_SYMB || is_constant_wrt(f,x,contextptr))
      return true;
    unary_function_ptr & u=f._SYMBptr->sommet;
    gen g=f._SYMBptr->feuille,a,b,c;
    if (u==at_exp)
      return is_quadratic_wrt(g,x,a,b,c,contextptr);
    if (u==at_sin || u==at_cos)
      return is_linear_wrt(g,x,a,b,contextptr);
    if (g.type!=_VECT) return false;
    const_iterateur it=g._VECTptr->begin(),itend=g._VECTptr->end();
    if (u==at_plus){
      for (;it!=itend;++it){
	if (!approxint_exact(*it,x,contextptr))
	  return false;
      }
      return true;
    }
    if (u==at_prod){
      for (;it!=itend;++it){
	if (is_constant_wrt(*it,x,contextptr))
	  continue;
	if (!is_zero(a))
	  return false;
	a=*it;
      }
      return approxint_exact(a,x,contextptr);
    }
    return false;
  }

  // nmax=max number of subdivisions (may be 1000 or more...)
  bool tegral(const gen & f,const gen & x,const gen & a_,const gen &b_,const gen & eps,int nmax,gen & value,bool exactcheck,GIAC_CONTEXT){
    gen a=evalf(a_,1,contextptr),b=evalf(b_,1,contextptr);
    if (a==b){
      value=0.0;
      return true;
    }
    if (exactcheck){
      vecteur vf(1,x);
      rlvarx(f,x,vf);
      if (0 && vf.size()<=1){ // dangerous
	gen r,F=linear_integrate(exact(f,contextptr),x,r,0,contextptr);
	value=_limit(makesequence(F,x,exact(b,contextptr),-1),contextptr)-_limit(makesequence(F,x,exact(a,contextptr),1),contextptr);
	value=evalf(value,1,contextptr);
	return true;
      }
      if (approxint_exact(f,x,contextptr)){
	gen r,F=linear_integrate(f,x,r,0,contextptr);
	if (is_zero(r)){
	  value=subst(F,x,b,false,contextptr)-subst(F,x,a,false,contextptr);
	  return true;
	}
      }
    }
    // adaptive integration, cf. Hairer
    gen i30,i30abs,err,maxerr,ERR,I30ABS;
    int maxerrpos;
    if (!tegral_util(f,x,a,b,i30,i30abs,err,contextptr))
      return false;
    vecteur v(1,makevecteur(a,b,i30,i30abs,err));
    for (;int(v.size())<nmax;){
      // sum of errors, check for end
      i30=I30ABS=ERR=maxerr=0;
      maxerrpos=0;
      for (unsigned i=0;i<v.size();++i){
	if (v[i].type!=_VECT || v[i]._VECTptr->size()<5)
	  return false;
#if defined(HP39)
        const vecteur &w=*v[i]._VECTptr;
#else
	vecteur w=*v[i]._VECTptr;
#endif
	i30 = i30+w[2]; // += does not work in emscripten
	I30ABS = I30ABS+w[3];
	ERR = ERR+w[4];
	if (is_strictly_greater(w[4],maxerr,contextptr)){
	  maxerrpos=i;
	  maxerr=w[4];
	}
      }
      value=i30;
      // could add a minimal number of intervals for integrals like
      // integrate(when(x > 2, 1,2),x,0,2.01) or int(frac(x),x,0,6.01)
      // but one will always find intervals where this would fail
      if (!is_undef(ERR) && is_greater(eps,ERR/I30ABS,contextptr)) 
	return true;
      // cut interval at maxerrpos in 2 parts
      vecteur & w = *v[maxerrpos]._VECTptr;
      gen A=w[0],B=w[1],C=(A+B)/2;
      if (A==C || B==C){
	// can not subdivise anymore
	if (is_greater(1e-4,ERR/I30ABS,contextptr)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << "Low accuracy, error estimate " << ERR/I30ABS << "\nError might be underestimated if initial boundary was +/-infinity" << '\n';
#else
	  (void)0;
#endif
	  return true;
	}
	return false; 
      }
      if (!tegral_util(f,x,A,C,i30,i30abs,err,contextptr)){
	if (is_greater(1e-4,ERR/I30ABS,contextptr)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << "Low accuracy, error estimate " << ERR/I30ABS << "\nError might be underestimated if initial boundary was +/-infinity" << '\n';
#else
	  (void)0;
#endif
	  return true;
	}
	return false;
      }
      v[maxerrpos]=makevecteur(A,C,i30,i30abs,err);
      if (!tegral_util(f,x,C,B,i30,i30abs,err,contextptr)){
	if (is_greater(1e-4,ERR/I30ABS,contextptr)){
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << "Low accuracy, error estimate " << ERR/I30ABS << "\nError might be underestimated if initial boundary was +/-infinity" << '\n';
#else
	  (void)0;
#endif
	  return true;
	}
	return false;
      }
      v.push_back(makevecteur(C,B,i30,i30abs,err));
    }
    return false; // too many iterations
  }

  gen romberg(const gen & f0,const gen & x0,const gen & a,const gen &b,const gen & eps,int nmax,GIAC_CONTEXT){
    return evalf_int(f0,x0,a,b,eps,nmax,true,contextptr,false);
  }
  gen evalf_int(const gen & f0,const gen & x0,const gen & a,const gen &b,const gen & eps,int nmax,bool romberg_method,GIAC_CONTEXT,bool exactcheck){
    gen x(x0),f(f0);
    if (x.type!=_IDNT){
      x=identificateur(" x");
      f=subst(f,x0,x,false,contextptr);
    }
    gen value=undef;
    if (!romberg_method && tegral(f,x,a,b,eps,(1 << nmax),value,exactcheck,contextptr))
      return value;
    if (!romberg_method)
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << "Adaptive method failure, will try with Romberg, last approximation was " << value << '\n';
#else
      (void)0;
#endif
    // a, b and eps should be evalf-ed, and eps>0
    gen h=b-a;
    vecteur old_line,cur_line;
#ifdef NO_STDEXCEPT
    old_line.push_back(evalf(h*(limit(f,*x._IDNTptr,a,1,contextptr)+limit(f,*x._IDNTptr,b,-1,contextptr))/2,eval_level(contextptr),contextptr));
#else
    try {
      old_line.push_back(evalf(h*(limit(f,*x._IDNTptr,a,1,contextptr)+limit(f,*x._IDNTptr,b,-1,contextptr))/2,eval_level(contextptr),contextptr));
    } catch (std::runtime_error & ){
      last_evaled_argptr(contextptr)=NULL;
      old_line=vecteur(1,undef);
    }
#endif
    if (is_inf(old_line[0])|| is_undef(old_line[0]) || !lop(old_line[0],at_bounded_function).empty()){
      // FIXME middle point in arbitrary precision
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("Infinity or undefined limit at bounds.\nUsing middle point Romberg method") << '\n';
#else
      (void)0;
#endif
      gen y=(a+b)/2;
      gen fy=subst(f,x,y,false,contextptr);
      // Workaround for undefined middle point
      if (is_undef(fy) || is_inf(fy)){
	fy=limit(f,*x._IDNTptr,y,0,contextptr);
	if (is_undef(fy) || is_inf(fy))
	  return undef;
      }
      old_line=vecteur(1,fy*h);
      // At the i-th step of the loop compute the middle approx of the integral
      // and use old_line to compute cur_line
      nmax=int(2.*nmax/3.+0.5);
      int n=3;
      h=(b-a)/3;
      for (int i=0;i<nmax;++i){
	cur_line.clear();
	// compute trapeze
	gen y=a+h/2,sum;
	if (is_exactly_zero(y-a))
	  return old_line;
	for (int j=0;j<n;++j){
	  if (j%3==1){
	    y=y+h; // skip, already computed
	    continue;
	  }
	  gen fy=subst(f,x,y,false,contextptr);
	  // Workaround if fy undefined
	  if (is_undef(fy) || is_inf(fy)){
	    fy=limit(f,*x._IDNTptr,y,0,contextptr);
	    if (is_undef(fy) || is_inf(fy))
	      return undef;
	  }
	  sum=sum+evalf(fy,eval_level(contextptr),contextptr);
	  y=y+h;
	}
	cur_line.push_back(old_line[0]/3+sum*h); 
	h=h/3;
	n = 3*n ;
	gen pui9=1;
	for (int j=0;j<=i;++j){
	  pui9=9*pui9;
	  cur_line.push_back((pui9*cur_line[j]-old_line[j])/(pui9-1));
	}
	gen err=abs(old_line[i]-cur_line[i+1],contextptr);
	if (i>nmax/2 && (ck_is_greater(eps,err,contextptr)
			 || ck_is_greater(eps*abs(cur_line[i+1],contextptr),err,contextptr)) )
	  return (old_line[i]+cur_line[i+1])/2;
	if (i!=nmax-1)
	  old_line=cur_line;
      }
      if (calc_mode(contextptr)==1)
	return undef;
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << gettext("Unable to find numeric integral using Romberg method, returning the last approximations") << '\n';
#else
      (void)0;
#endif
      cur_line=is_undef(value)?makevecteur(old_line.back(),cur_line.back()):makevecteur(cur_line.back(),value);
      return cur_line;
      // return rombergo(f,x,a,b,nmax,contextptr);
    }
    int n=1;
    // At the i-th step of the loop compute the trapeze approx of the integral
    // and use old_line to compute cur_line
    for (int i=0;i<nmax;++i){
      cur_line.clear();
      // compute trapeze
      gen y=a+h/2,sum;
      if (is_exactly_zero(y-a))
	return old_line;
      for (int j=0;j<n;++j){
	gen fy=subst(f,x,y,false,contextptr);
	// Workaround for romberg((1-cos(x))/x^2,x,-1,1)?
	if (is_undef(fy) || is_inf(fy)){
	  fy=limit(f,*x._IDNTptr,y,0,contextptr);
	  if (is_undef(fy) || is_inf(fy))
	    return undef;
	}
	sum=sum+evalf(fy,eval_level(contextptr),contextptr);
	y=y+h;
      }
      h=h/2;
      cur_line.push_back(old_line[0]/2+sum*h); 
      n = 2*n ;
      gen pui4=1;
      for (int j=0;j<=i;++j){
	pui4=4*pui4;
	cur_line.push_back((pui4*cur_line[j]-old_line[j])/(pui4-1));
      }
      gen err=abs(old_line[i]-cur_line[i+1],contextptr);
      if (i>nmax/2 && (ck_is_greater(eps,err,contextptr)
		       || ck_is_greater(eps*abs(cur_line[i+1],contextptr),err,contextptr)) )
	return (old_line[i]+cur_line[i+1])/2;
      if (i!=nmax-1)
	old_line=cur_line;
    }
    if (calc_mode(contextptr)==1)
      return undef;
#ifndef HP39 /* HP39_PRUNED_WARN */
    *logptr(contextptr) << gettext("Unable to find numeric integral using Romberg method, returning the last approximations") << '\n';
#else
    (void)0;
#endif
    cur_line=is_undef(value)?makevecteur(old_line.back(),cur_line.back()):makevecteur(cur_line.back(),value);
    return cur_line;
  }
  gen ggb_var(const gen & f){
    vecteur l=lidnt(makevecteur(cst_pi,unsigned_inf,undef,f));
    l=vecteur(l.begin()+3,l.end());
    if (l.empty() || equalposcomp(l,vx_var))
      return vx_var;
    const_iterateur it=l.begin(),itend=l.end();
    for (;it!=itend;++it){
      string s=it->print(context0);
      if (s[s.size()-1]=='x')
	return *it;
    }
    return l.front();
  }
  gen intnum(const gen & args,bool romberg_method,GIAC_CONTEXT,bool exactcheck){
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if ( (args.type!=_VECT) || (args._VECTptr->size()<2) )
      return gensizeerr(contextptr);
    const_iterateur it=args._VECTptr->begin(),itend=args._VECTptr->end();
    gen f=*it;
    ++it;
    gen x=*it,a,b;
    if (it<itend-1){
      ++it;
      a=*it;
      ++it;
      if (it<itend)
	b=*it;
      else {
	b=a;
	a=x;
	x=ggb_var(f);
	--it;
      }
    }
    else {
      bool ok=false;
      if (is_equal(x)){
	a=x._SYMBptr->feuille;
	if (a.type==_VECT && a._VECTptr->size()==2){
	  x=a._VECTptr->front();
	  a=a._VECTptr->back();
	  if (a.is_symb_of_sommet(at_interval)){
	    a=a._SYMBptr->feuille;
	    if (a.type==_VECT && a._VECTptr->size()==2){
	      b=a._VECTptr->back();
	      a=a._VECTptr->front();
	      ok=true;
	    }
	  }
	} 
      }
      if (!ok)
	return symbolic(at_integrate,args);
    }
    if (is_inf(a) || is_inf(b)){ // change of variables x=tan(t), t=atan(x)
      gen tanx(tan(x,contextptr));
      f=subst(f,x,tanx,false,contextptr)*(1+pow(tanx,2));
      a=atan(a,contextptr);
      b=atan(b,contextptr);
      gen res=intnum(makesequence(f,x,a,b),romberg_method,contextptr,exactcheck);
      if (!angle_radian(contextptr))
      {
	if(angle_degree(contextptr))
          res=deg2rad_d*res; 
        //grad
        else 
          res = grad2rad_d*res;
      }
      return res;
    }
    a=a.evalf(1,contextptr);
    b=b.evalf(1,contextptr);
    if (a.type==_FLOAT_) a=evalf_double(a,1,contextptr);
    if (b.type==_FLOAT_) b=evalf_double(b,1,contextptr);
    ++it;
    gen eps(epsilon(contextptr));
    int n=11;
    if (it!=itend){
      eps=evalf(abs(*it,contextptr),1,contextptr);
      ++it;
      if (it!=itend && it->type==_INT_)
	n=it->val;
    }
    if (eps.type!=_DOUBLE_ && eps.type!=_FLOAT_ && eps.type!=_REAL)
      eps=epsilon(contextptr);
    if ( x.type!=_IDNT || 
	 (a.type!=_DOUBLE_ && a.type!=_REAL) 
	 || (b.type!=_DOUBLE_ && b.type!=_REAL) 
	 )
      return symbolic(at_integrate,args);
    return evalf_int(f,x,a,b,eps,n,romberg_method,contextptr,exactcheck);
  }
  gen _romberg(const gen & args,GIAC_CONTEXT) {
    return intnum(args,true,contextptr,false);
  }
  static const char _romberg_s []="romberg";
  static define_unary_function_eval (__romberg,&_romberg,_romberg_s);
  define_unary_function_ptr5( at_romberg ,alias_at_romberg,&__romberg,0,true);

  gen _gaussquad(const gen & args,GIAC_CONTEXT) {
    return intnum(args,false,contextptr,false);
  }
  static const char _gaussquad_s []="gaussquad";
  static define_unary_function_eval (__gaussquad,&_gaussquad,_gaussquad_s);
  define_unary_function_ptr5( at_gaussquad ,alias_at_gaussquad,&__gaussquad,0,true);

/**********************************************************************
* Desc:		Solve P(x+1)-P(x)=Q(x)
* Algo:		degree of P=degree of Q+1, constant coeff 0
*		If P=Sigma a_k x^k then write linear system for a_k
*		Columns of the matrix of the system are lines
*		of the Pascal triangle without the first element
*		(since we must subtract identity matrix to the triangle)
*		a_1 a_2 a_3 ... a_n+1		coeff of Q
*		1   1   1	1	X^0
*		0   2	3	n+1	X^1
*		0   0	3	...	X^2
*		0   0	0	n+1     X^n
**********************************************************************/
  static vecteur solveP_x_plus_1_minus_P_x(const vecteur & Q){
      vecteur v(1,plus_one);
      matrice m;
      int n=int(Q.size());
      for (int i=0;i<n;++i){
          v=pascal_next_line(v);
          vecteur v_copy(v);
	  if (i!=n-1){
	    v_copy[i+1]=zero;
	    for (int j=0;j<n-i-2;j++)
	      v_copy.push_back(zero);
	  }
	  else
	    v_copy.pop_back();
          m.push_back(v_copy);
      }
      vecteur Q_copy(Q);
      reverse(Q_copy.begin(),Q_copy.end());
      m.push_back(Q_copy);
      m=mtran(m);
          // reduce matrix, solution P are diag coeff in reverse order
      m=mrref(m,context0); // ok
      vecteur res(n+1);
      for (int i=0;i<n;++i)
          res[n-i-1]=rdiv(m[i][n],m[i][i],context0);
      return res;
      
  }

  // true if v2[x]=v1[x-n], false otherwise
  static bool is_shift_of(const vecteur & v1,const vecteur &v2,int & n){
    int s1=int(v1.size()),s2=int(v2.size());
    if (s1!=s2 || v1[0]!=v2[0])
      return false;
    if (s1<2)
      return false; // setsizeerr(contextptr);
    gen e=(v1[1]-v2[1])/v1[0];
    if (e.type!=_INT_)
      return false;
    if (e.val % (s1-1))
      return false;
    n=e.val / (s1-1);
    return v1==taylor(v2,n);
  }

  bool rational_sum(const gen & e,const gen & x,gen & res,gen& remains_to_sum,bool allow_psi,GIAC_CONTEXT){
    // first detect rational fraction
    vecteur v(lvarxpow(e,x));
    if (v.empty()){
      res = e*x;
      remains_to_sum = 0;
      return true;
    }
    if ( (v.size()!=1) || (v.front()!=x) ){
      remains_to_sum=e;
      return false;
    }
    lvar(e,v);
    gen r=e2r(e,v,contextptr),r_num,r_den;
    fxnd(r,r_num,r_den);
    if (r_num.type==_EXT){
      remains_to_sum=e;
      return false;
    }
    if ((r_den.type!=_POLY) || (!r_den._POLYptr->lexsorted_degree())){ // polynomial w.r.t. x
      vecteur Q;
      if (r_num.type!=_POLY){
	res=r_num*v.front()/r2e(r,v,contextptr);
	return true;
      }
      Q=polynome2poly1(*r_num._POLYptr,1);
      vecteur P(solveP_x_plus_1_minus_P_x(Q));
      gen den;
      lcmdeno(P,den,contextptr); // lcmdeno_converted?
      r_num=poly12polynome(P,1,r_num._POLYptr->dim);
      r=rdiv(r_num,r_den*den,contextptr);
      res=r2e(r,v,contextptr);
      return true;
    }
    // rational fraction wrt x
    int s=r_den._POLYptr->dim;
    polynome den(*r_den._POLYptr),num(s);
    if (r_num.type==_POLY)
      num=*r_num._POLYptr;
    else
      num=polynome(r_num,s);
    polynome p_content(s);
    // partial fraction decomposition
    factorization vden;
    gen extra_div=1;
    factor(den,p_content,vden,false,/* withsqrt */false,/* complex */ true,1,extra_div); 
    vector< pf<gen> > pfdecomp;
    polynome ipnum(s),ipden(s);
    partfrac(num,den,vden,pfdecomp,ipnum,ipden);
    // discrete antiderivative of integral part
    vecteur Q(polynome2poly1(ipnum,1));
    vecteur P(solveP_x_plus_1_minus_P_x(Q));
    ipnum=poly12polynome(P,1,ipnum.dim);
    r=rdiv(ipnum,ipden,contextptr);
    res=r2e(r,v,contextptr);
    int vdim=int(v.size());
    // detect integral shifted denominators
    vector<pf1> shiftfree_pfdecomp;
    vector< pf<gen> >::iterator it=pfdecomp.begin();
    vector< pf<gen> >::const_iterator itend=pfdecomp.end();
    for (;it!=itend;++it){
      vecteur it_fact(polynome2poly1(it->fact,1));
      vector<pf1>::iterator jt=shiftfree_pfdecomp.begin();
      vector<pf1>::const_iterator jtend=shiftfree_pfdecomp.end();
      int k;
      for (;jt!=jtend;++jt){
	if (is_shift_of(it_fact,jt->fact,k))
	  break;
      }
      if (jt==jtend)
	shiftfree_pfdecomp.push_back(pf1(it->num,it->den,it->fact,it->mult));
      else { // it_fact is the shift of jt->fact
	vecteur it_num(polynome2poly1(it->num,1)),it_den(polynome2poly1(it->den,1));
	// check which one has the highest multiplicity
	if (jt->mult<it->mult){ // we must swap to keep highest mult in *jt
	  std::swap(jt->num,it_num);
	  std::swap(jt->den,it_den);
	  std::swap(jt->fact,it_fact);
	  std::swap(jt->mult,it->mult);
	  k=-k;
	}
	// do the shift (this will modify jt->num and the result res)
	int decal;
	if (k<0){
	  decal=1;
	  k=-k;
	}
	else
	  decal=-1;
	for (int j=0;j<k;++j){
	  if (decal>0)
	    res=res-rdiv(r2e(poly12polynome(it_num,1,vdim),v,contextptr),r2e(poly12polynome(it_den,1,vdim),v,contextptr),contextptr);
	  it_num=taylor(it_num,decal);
	  it_den=taylor(it_den,decal);
	  if (decal<0)
	    res=res+rdiv(r2e(poly12polynome(it_num,1,vdim),v,contextptr),r2e(poly12polynome(it_den,1,vdim),v,contextptr),contextptr);
	}
	modpoly constante=jt->den/it_den;
	gen const_den;
	lcmdeno(constante,const_den,contextptr); // lcmdeno_converted?
	// should check if constante is a fraction
	jt->num=constante*it_num+const_den*jt->num;
	jt->den=const_den*jt->den;
      } // end else
    } // end for (;it!=itend;++it)
    // now add psi parts for every element of the shiftfree decomposition
    vector<pf1>::iterator jt=shiftfree_pfdecomp.begin();
    vector<pf1>::const_iterator jtend=shiftfree_pfdecomp.end();
    for (;jt!=jtend;++jt){
      vecteur & jtfact = jt->fact;
      // vecteur & jtnum = jt->num;
      vecteur & jtden = jt->den;
      if (jtfact.size()!=2){ // add to remains_to_sum
	remains_to_sum=remains_to_sum+rdiv(r2e(poly12polynome(jt->num,1,vdim),v,contextptr),r2e(poly12polynome(jt->den,1,vdim),v,contextptr),contextptr);
      }
      else {
	gen racine=-rdiv(jtfact.back(),jtfact.front(),contextptr);
	vecteur dec=taylor(jt->num,racine);
	vecteur vv=cdr_VECT(v);
	gen coeff(plus_one);
	int decal=int(jt->mult-dec.size());
	for (int i=0;i<jt->mult;++i){
	  if (i>=decal){
	    if (!allow_psi)
	      return false;
	    res=res+r2e(rdiv(dec[i-decal],coeff*jtden.front(),contextptr),vv,contextptr)*Psi(x-r2e(racine,vv,contextptr),i,contextptr);
	  }
	  coeff=gen(-i-1)*coeff;
	}
      }
    } // end for(;jt!=jtend;++jt)
    return true; // end non constant denominator
  } // end rational fraction or polynomial

  polynome taylor(const polynome & P,const gen & g){
    vecteur v(polynome2poly1(P,1));
    v=taylor(v,g);
    return poly12polynome(v,1,P.dim);
  }


  vecteur decalage_(const polynome & A,const polynome & B){
    int s=A.dim;
    // find integer roots of resultant of A(x),B(x+t) with respect to x
    vecteur l(s);
    for (int i=0;i<s;++i)
      l[i]=identificateur("x"+print_INT_(i));
    int adeg=A.lexsorted_degree();
    int bdeg=B.lexsorted_degree(); // total degree of B(x+t) is bdeg, total degree of A is adeg
    // therefore total degree of resultant is <= adeg*bdeg
    vecteur y(adeg*bdeg+1),x(adeg*bdeg+1);
    vecteur bb(polynome2poly1(B,1));
    for (int i=0;i<=adeg*bdeg;++i){
      x[i]=i;
      polynome b=poly12polynome(bb,1,s);
      y[i]=r2e(Tresultant<gen>(A,b),l,context0);
      bb=taylor(bb,1);
    }
    gen resu=_lagrange(makesequence(x,y,l.front()),context0);
    resu=e2r(resu,l,context0);
    if (resu.type!=_POLY)
      return vecteur(0);
    polynome pres=*resu._POLYptr;
    // Make the list of the positive integer roots k in t of the resultant
    return iroots(pres);
  }
  // IMPROVE: eval A and B at other variables to detect possible integer roots
  // then try gcd(A(x),B(x+t))
  vecteur decalage(const polynome & A,const polynome & B){
    int s=A.dim;
    if (s==1)
      return decalage_(A,B);
    vecteur l(s),L(s);
    for (int i=0;i<s;++i)
      l[i]=identificateur("x"+print_INT_(i));
    gen a=r2e(A,l,context0);
    gen b=r2e(B,l,context0);
    gen t=identificateur("t");
    gen r=_sylvester(makesequence(a,subst(b,l[0],l[0]+t,false,context0),l[0]),context0);
    L[0]=l[0];
    gen r0=_det(subst(r,l,L,false,context0),context0);
    if (is_zero(derive(r0,t,context0))){
      int essai=0;
      for (;essai<s;++essai){
	L=vranm(s,0,0); // find random evaluation
	L[0]=l[0];
	r0=_det(subst(r,l,L,false,context0),context0);
	if (!is_zero(derive(r0,t,context0)))
	  break;
      }
      if (essai==s)
	return decalage_(A,B);
    }
    r0=e2r(r0,vecteur(1,t),context0);
    if (r0.type!=_POLY)
      return decalage_(A,B);
    vecteur v=iroots(*r0._POLYptr);
    vecteur res;
    for (int i=0;i<v.size();++i){
      gen ti=v[i];
      gen bti=subst(b,l[0],l[0]+ti,false,context0);
      gen g=gcd(a,bti,context0);
      if (!is_zero(derive(g,l[0],context0)))
	res.push_back(ti);
    }
    return res;
  }

  // Write a fraction A/B as E[P]/P*Q/E[R] where E[P]=subst(P,x,x+1)
  // and Q and all positive shifts of R are prime together
  void AB2PQR(const polynome & A,const polynome & B,polynome & P,polynome & Q, polynome & R){
    int s=A.dim;
    // First find integer roots of resultant of A(x),B(x+t) with respect to x
#if 1
    std::vector< facteur< tensor<gen> > > vA(Tsqff_char0(A)),vB(Tsqff_char0(B));
    std::vector< facteur< tensor<gen> > >::const_iterator itA=vA.begin(),itAend=vA.end(),itB=vB.begin(),itBend=vB.end();
    vecteur racines;
    for (;itA!=itAend;++itA){
      for (;itB!=itBend;++itB){
	racines=mergeset(racines,decalage(itA->fact,itB->fact));
      }
    }
#else    
    polynome a(A.untrunc1()); // add the t parameter
    polynome b(B.untrunc1());
    // exchange var 1 (parameter t) and 2 (x variable)
    vector<int> i=transposition(0,1,s+1);
    a.reorder(i);
    b.reorder(i);
    // now translate b by t
    vecteur bb(polynome2poly1(b,1));
    polynome t(monomial<gen>(plus_one,1,1,s));
    bb=taylor(bb,t);
    b=poly12polynome(bb,1,s+1);
    polynome pres=Tresultant<gen>(a,b);
    pres=pres.trunc1();
    // Make the list of the positive integer roots k in t of the resultant
    vecteur racines(iroots(pres));
#endif
    // The algorithm begins with P0=1 Q0=A R0=B
    P=polynome(monomial<gen>(plus_one,s));
    Q=A;
    R=B;
    int d=int(racines.size());
    for (int i=0;i<d;++i){
      gen k=racines[i];
      if (k.type!=_INT_ || k.val<=0)
	continue;
      // Then compute Pi Qi Ri so that E[Pi]/Pi*Qi/Ri=A/B
      // for each positive integer root k 
      // gcd[Qi,E^k[Ri]]=Y!=1 then Qi=Y*Q_{i+1}, Ri=E^-k[Y]*R_{i+1}
      // hence Qi/Ri=Q_{i+1}/R_{i+1}* Y/E^[-k]Y 
      polynome Y=gcd(Q,taylor(R,k));
      Q=Q/Y;
      polynome Yk=taylor(Y,-k);
      R=R/Yk;
      // therefore P_{i+1}=Pi*E^[-k]Y*...*E^[-1]Y 
      for (int j=-k.val;j<0;++j){
	P=P*Yk;
	Yk=taylor(Yk,plus_one);
      }
    }
    // At the end R=E^[-1] R_i
    R=taylor(R,minus_one);
  }

  // Solve P = Q E[Y] - R Y for Y
  // return true if there is a solution Y (solution is more precisely Y/deno)
  bool gosper(const polynome & P,const polynome & Q,const polynome & R,polynome & Y,gen & deno,GIAC_CONTEXT){
    // First find degree of Y
    // if q>r then y=p-q, if q<r then y=p-r, (if y<0 return false)
    // if q==r then y=p-q or p (p only if same leading coeff in Q,R)
    int p=P.lexsorted_degree(),q=Q.lexsorted_degree(),r=R.lexsorted_degree(),y;
    vecteur vP(polynome2poly1(P,1)),vQ(polynome2poly1(Q,1)),vR(polynome2poly1(R,1));
    gen qq=Tfirstcoeff<gen>(Q),rr=Tfirstcoeff<gen>(R);
    if (q==r && qq==rr){ // cancellation
      ++p;
      y=p-giacmax(q,r);
      if (q>0){
	vecteur vq=polynome2poly1(Q,1),vr=polynome2poly1(R,1);
	gen ydeg=(vr[1]-vq[1])/qq;//gen ydeg=(vr[q-1]-vq[q-1])/qq;
	if (ydeg.type==_INT_ && ydeg.val>y){
	  y=ydeg.val;
	  p=y+q-1;
	}
      }
    }
    else
      y=p-giacmax(q,r);
    if (y<0)
      return false;
    // Then solve a linear system with p+1 equations and y+1 unknowns
    // (p+1 rows, y+1 columns)
    // built the matrix of the system column by column
    // the column i is (X+1)^i*Q-X^i*R
    vecteur v(1,plus_one); // this will contain (X+1)^i using pascal_next_line
    vecteur w(v); // this is X^i
    matrice m;
    for (int i=0;i<=y;++i){
      vecteur current=v*vQ-w*vR;
      // adjust current size to p
      lrdm(current,p);
      m.push_back(current);
      v=pascal_next_line(v);
      w.push_back(zero);
    }
    reverse(m.begin(),m.end()); // higher coeff at the beginning
    // last column is P
    lrdm(vP,p);
    m.push_back(vP);
    m=mtran(m);
    int st=step_infolevel(contextptr);
    step_infolevel(contextptr)=0;
    m=mrref(m,contextptr);
    step_infolevel(contextptr)=st;
    vecteur res(y+1);
    for (int i=0;i<=y;++i){
      if (is_zero(m[i][i]))
	return false;
      res[i]=m[i][y+1]/m[i][i];
    }
    lcmdeno(res,deno,contextptr); // lcmdeno_converted?
    Y=poly12polynome(res,1,P.dim);
    return p==y || is_zero(m[y+1]);
    // Or alternatively do a Rothstein-Trager like method if Q non constant
    // Let P = Q U + R V with deg(V)<deg(Q)
    // then Q(E(Y)-U)=R(Y+V)
    // hence Q divides Y+V
    // If we know that deg(Y)<deg(Q) then check that Y=-V is solution
    // Otherwise let Y+V=Qy
    // Then QE(Qy-V) -R(Qy-V)=P=QU+RV
    // hence E(Qy-V)-Ry=U
    // we are reduced to solve E(Q)y-Ry=U+E(V) with deg(y)=deg(Y)-deg(Q)
  }

  // Check for hypergeometric e, if true
  // write e(x+1)/e(x) as P(n+1)/P(n)*Q(x)/R(x+1) 
  bool is_hypergeometric(const gen & e,const identificateur &x,vecteur &v,polynome & P,polynome & Q,polynome & R,GIAC_CONTEXT){
    v=lvarx(e,x);
    if (!loptab(v,sincostan_tab).empty() || !loptab(v,asinacosatan_tab).empty() || !lop(v,at_Psi).empty())
      return false;
    // if v contains a non linear exp abort
    int vs=int(v.size());
    gen a,b;
    for (int i=0;i<vs;++i){
      if (v[i].is_symb_of_sommet(at_exp) && !is_linear_wrt(v[i]._SYMBptr->feuille,x,a,b,contextptr))
	return false;
    }
    gen ratio=simplify(subst(e,x,x+1,false,contextptr)/e,contextptr);
    if (is_undef(ratio))
      return false;
    v=lvarx(makevecteur(ratio,x),x);
    if ( (v.size()!=1) || (v.front()!=x) ){
      ratio=simplify(_texpand(ratio,contextptr),contextptr);
      v=lvarx(makevecteur(ratio,x),x);
      if ( (v.size()!=1) || (v.front()!=x) )
	return false;
    }
    lvar(ratio,v);
    for (unsigned i=1;i<v.size();++i){
      if (!is_zero(derive(v[i],x,contextptr)))
	return false;
    }
    int s=int(v.size());
    gen f=e2r(ratio,v,contextptr);
    polynome A(s),B(s);
    if (f.type==_FRAC){
      A=gen2poly(f._FRACptr->num,s);
      B=gen2poly(f._FRACptr->den,s);
    }
    else {
      A=gen2poly(f,s);
      B=gen2poly(plus_one,s);
    }
    AB2PQR(A,B,P,Q,R); // A/B as E[P]/P*Q/E[R]
    return true;
  }

  static gen inner_sum(const gen & e,const gen & x,gen & remains_to_sum,int intmode,GIAC_CONTEXT){
    gen res;
    if (rational_sum(e,x,res,remains_to_sum,true,contextptr))
      return res;
    polynome P,Q,R;
    vecteur v;
    if (!is_hypergeometric(e,*x._IDNTptr,v,P,Q,R,contextptr)){
      remains_to_sum=e;
      return zero;
    }
    int s=int(v.size());
    gen deno;
    polynome Y(s);
    if (!gosper(P,Q,R,Y,deno,contextptr)){
      remains_to_sum=e;
      return zero;
    }
    remains_to_sum=zero;
    gen facteur=r2e(Y*R,v,contextptr)/r2e(P,v,contextptr)/r2e(deno,vecteur(v.begin()+1,v.end()),contextptr);
    return simplify(e*facteur,contextptr);
  }

  // discrete antiderivative
  gen sum(const gen & e,const gen & x,gen & remains_to_sum,GIAC_CONTEXT){
    if (x.type!=_IDNT)
      return gensizeerr(contextptr);
    vecteur v=lvarx(e,x);
    v=loptab(v,sincostan_tab);
    // keep only sincostan which are linear wrt x
    vecteur newv(v);
    v.clear();
    int s=int(newv.size());
    for (int i=0;i<s;++i){
      gen a,b;
      if (is_linear_wrt(newv[i]._SYMBptr->feuille,x,a,b,contextptr))
	v.push_back(newv[i]);
    }
    if (!v.empty()){
      gen w=trig2exp(v,contextptr);
      gen e1=_lin(subst(e,v,*w._VECTptr,true,contextptr),contextptr);
      return _simplify(_evalc(linear_apply(e1,x,remains_to_sum,0,contextptr,inner_sum),contextptr),contextptr); 
    }
    else
      return linear_apply(e,x,remains_to_sum,0,contextptr,inner_sum); 
  }
  
  static bool shortSumSpan(int a,int b,int limit){
    const longlong delta=longlong(b)-a;
    return delta<limit && -delta<limit;
  }

  // discrete antiderivative evaluated
  gen sum_loop(const gen & e,const gen & x,int i,int j,GIAC_CONTEXT){
    gen f(e),res;
    if (i>j){
      int tmp=j;
      j=i-1;
      i=tmp+1;
      f=-e;
    }
    for (;i<=j;++i){
      if (ctrl_c || interrupted) return undef;
      res=res+subst(f,x,i,false,contextptr).eval(eval_level(contextptr),contextptr);
      if (i==j) break;
    }
    return res;
  }

  gen sum(const gen & e,const gen & x,const gen & a,const gen &b,GIAC_CONTEXT){
    if ( (a.type==_INT_) && (b.type==_INT_) && (shortSumSpan(a.val,b.val,100)) )
      return sum_loop(e,x,a.val,b.val,contextptr);
    gen res;
    if ( sumab(e,x,a,b,res,true,contextptr) )
      return res;
    gen remains_to_sum;
#if defined EMCC || defined GIAC_HAS_STO_38
    res=sum(e,x,remains_to_sum,contextptr);
#else
    gen oldx=eval(x,1,contextptr),X(x);
    if (!assume_t_in_ab(X,a,b,false,false,contextptr))
      return gensizeerr(contextptr);
    res=sum(e,x,remains_to_sum,contextptr);
    sto(oldx,X,contextptr);
#endif
    gen tmp1=( (is_inf(b) && x.type==_IDNT)?limit(res,*x._IDNTptr,b,0,contextptr):subst(res,x,b+1,false,contextptr));
    gen tmp2=(is_inf(a) && x.type==_IDNT)?limit(res,*x._IDNTptr,a,0,contextptr):subst(res,x,a,false,contextptr);
    res=tmp1-tmp2;
    if (is_zero(remains_to_sum))
      return res;
    if ( (a.type==_INT_) && (b.type==_INT_) && (shortSumSpan(a.val,b.val,max_sum_add(contextptr))) )
      return res+sum_loop(remains_to_sum,x,a.val,b.val,contextptr);
    return symbolic(at_sum,gen(makevecteur(e,x,a,b),_SEQ__VECT));
  }
  
  gen prodsum(const gen & g,bool isprod){
    if (g.type!=_VECT)
      return gensizeerr(gettext("prodsum"));
    vecteur v=*g._VECTptr;
    int s=int(v.size());
    if (!s)
      return isprod?1:0;
    int debut=1,fin=s;
    if (v[0].type==_VECT && g.subtype==_SEQ__VECT && s>1 && v[1].type==_INT_){
      debut=giacmax(1,v[1].val);
      if (s>2 && v[2].type==_INT_)
	fin=v[2].val;
      v=*v[0]._VECTptr;
      s=int(v.size());
      fin=giacmin(s,fin);
    }
    gen res;
    if (isprod){
      res=plus_one;
      for (--debut;debut<fin;++debut){
	res=matrix_apply(res,v[debut],prod);
      }
    }
    else {
      for (--debut;debut<fin;++debut){
	res=matrix_apply(res,v[debut],somme);
      }
    }
    return res;
  }

#if 0
  static void local_sto(const gen & value,const identificateur & i,GIAC_CONTEXT){
    if (contextptr)
      (*contextptr->tabptr)[i.id_name]=value;
    else 
      i.localvalue->back()=value;
  }

  static void local_sto_increment(const gen & value,const identificateur & i,GIAC_CONTEXT){
    if (contextptr)
      (*contextptr->tabptr)[i.id_name] += value;
    else
      i.localvalue->back() += value;
  }

  static void local_sto_int(int value,const identificateur & i,GIAC_CONTEXT){
    if (contextptr)
      (*contextptr->tabptr)[i.id_name].val=value;
    else
      i.localvalue->back().val=value;
  }

  static void local_sto_int_increment(int value,const identificateur & i,GIAC_CONTEXT){
    if (contextptr)
      (*contextptr->tabptr)[i.id_name].val += value;
    else
      i.localvalue->back().val += value;
  }
#endif

  // type=0 for seq, 1 for prod, 2 for sum
  gen seqprod(const gen & g,int type,GIAC_CONTEXT){
    vecteur v(gen2vecteur(g));
    if (v.size()==1)
      v=gen2vecteur(eval(g,contextptr));
    if (v.size()<4){
      gen v2;
      if (v.size()==3)
	v2=eval(v[2],1,contextptr);
      if (type==0 && v.size()==3 && v2.type==_VECT){
	// for example seq(2^k,k,[1,2,5])
	gen f=_unapply(makesequence(v[0],v[1]),contextptr);
	return _map(makesequence(v2,f),contextptr);
      }
      if (v.size()==3 && v[1].is_symb_of_sommet(at_equal) && v[1]._SYMBptr->feuille[1].is_symb_of_sommet(at_interval)){
	gen f=v[1]._SYMBptr->feuille;
	gen v1=f[0];
	gen v2=f[1]._SYMBptr->feuille[0],v3=f[1]._SYMBptr->feuille[1];
	return change_subtype(seqprod(makevecteur(v[0],v1,v2,v3,v[2]),type,contextptr),_SEQ__VECT);
      }
      if (v.size()==3 && !v[1].is_symb_of_sommet(at_equal) && g.subtype==_SEQ__VECT)
	return change_subtype(seqprod(gen(makevecteur(symb_interval(v[0],v[1]),v[2]),_SEQ__VECT),type,contextptr),0);
      if (type==0)
	return _dollar(g,contextptr);
      if (type==1)
	return prodsum(v,true);	
      if (type==2)
	return prodsum(v,false);
      return gentoofewargs("");
    }
    // v[1]=eval(v[1]);
    v[2]=eval(v[2],contextptr);
    v[3]=eval(v[3],contextptr);
    gen step=1;
    gen tmp;
    if (v.size()==5)
      step=eval(v[4],contextptr);
    if (is_zero(step))
      return gensizeerr(contextptr);
    if (!is_integral(v[3]) || !is_integral(v[2])){
      if (v.size()==4 && g.subtype==_SEQ__VECT)
	return gentypeerr(contextptr);
      if (type==1 && (g.subtype!=_SEQ__VECT || v.size()!=5))
	return prodsum(v,true);
      if (type==2 && (g.subtype!=_SEQ__VECT || v.size()!=5))
	return prodsum(v,false);
    }
    // This will not work if v[0] has auto-quoting functions inside
    // because arguments are not evaled, hence replacement of v[1] by value
    // is not done inside arguments.
    // Example Ya:=desolve([y'+x*y=0,y(0)=a]); seq(plot(Ya),a,1,3); 
    gen debut=v[2],fin=v[3];
    if (is_greater(abs(fin-debut),LIST_SIZE_LIMIT,contextptr)){
#ifdef HP39
      if (type==2) return gendimerr("sum: list limit");
#endif
      return gendimerr(contextptr);
    }
#ifdef HP39
    if (type==0 && g.subtype==_SEQ__VECT && (v.size()==4 || v.size()==5)){
      gen result;
      if (hpPolynomialSequence(v,step,result,contextptr)) return result;
    }
#endif
    vecteur res;
    if (is_strictly_greater(debut,fin,contextptr)){
      if (is_positive(step,contextptr))
	step=-step;
      for (;!ctrl_c && !interrupted && is_greater(debut,fin,contextptr);debut=debut+step){
#ifdef TIMEOUT
	control_c();
#endif
	tmp=quotesubst(v[0],v[1],debut,contextptr);
	tmp=eval(tmp,contextptr);
	tmp=quotesubst(tmp,v[1],debut,contextptr);
#ifdef RTOS_THREADX
	tmp=evalf(tmp,1,contextptr);
#endif
	res.push_back(tmp);
      }
    }
    else {
      if (!is_greater(fin,debut,contextptr))
	return gensizeerr((gettext("Unable to sort boundaries ")+debut.print(contextptr))+(","+fin.print(contextptr)));
      if (is_positive(-step,contextptr))
	step=-step;
      for (;!ctrl_c && !interrupted && is_greater(fin,debut,contextptr);debut=debut+step){
#ifdef TIMEOUT
	control_c();
#endif
	tmp=quotesubst(v[0],v[1],debut,contextptr);
	tmp=eval(tmp,contextptr);
	tmp=quotesubst(tmp,v[1],debut,contextptr);
#ifdef RTOS_THREADX
	tmp=evalf(tmp,1,contextptr);
#endif
	res.push_back(tmp);
      }
    }
    if (type==1)
      return _prod(res,contextptr);
    if (type==2)
      return _plus(res,contextptr);
    return res;// return gen(res,_SEQ__VECT);
  }

#if 0
  static identificateur independant_identificateur(const gen & g){
    string xname(" x"+g.print(context0));
    identificateur x(xname);
    return x;
  }

  // type=0 for seq, 1 for prod, 2 for sum
  static gen seqprod2(const gen & g,int type,GIAC_CONTEXT){
    vecteur v(gen2vecteur(g));
    if (v.size()==1)
      v=gen2vecteur(eval(g,eval_level(contextptr),contextptr));
    if (v.size()<4){
      if (type==0)
	return _dollar(g,contextptr);
      if (type==1)
	return prodsum(v,true);	
      if (type==2)
	return prodsum(v,false);
      return gentoofewargs("");
    }
    // v[1]=eval(v[1]);
    v[2]=eval(v[2],eval_level(contextptr),contextptr);
    v[3]=eval(v[3],eval_level(contextptr),contextptr);
    gen step=1;
    gen tmp;
    if (v.size()==5)
      step=eval(v[4],eval_level(contextptr),contextptr);
    if (is_zero(step))
      return gensizeerr(contextptr);
    if (v[3].type!=_INT_ || v[2].type!=_INT_){
      if (type==1)
	return prodsum(v,true);
      if (type==2)
	return prodsum(v,false);
    }
    gen debut=v[2],fin=v[3];
    vecteur res;
    gen nstep=evalf_double((fin-debut)/step,1,contextptr);
    if (nstep.type!=_DOUBLE_)
      return gensizeerr(gettext("Bad step"));
    res.reserve(int(absdouble(nstep._DOUBLE_val))+1);
    identificateur x=independant_identificateur(v[0]);
    tmp=quotesubst(v[0],v[1],x,contextptr);
    gen tmpev=eval(tmp,eval_level(contextptr),contextptr);
    gen a,b;
    if (is_linear_wrt(tmpev,x,a,b,contextptr)){
      if (is_strictly_greater(debut,fin,contextptr)){
	if (is_positive(step,contextptr)) // correct pos step to -
	  step=-step;
	for (;is_greater(debut,fin,contextptr);debut+=step){
	  res.push_back(a*debut+b);
	}
      }
      else {
	if (is_positive(-step,contextptr)) // correct negative step to +
	  step=-step;
	if (step.type==_INT_){
	  int D=debut.val,F=fin.val,S=step.val;
	  for (;D<=F;D+=S){
	    res.push_back(D*a+b);	    
	  }
	}
	else {
	  for (;is_greater(fin,debut,contextptr);debut+=step){
	    res.push_back(a*debut+b);
	  }
	}
      }
    }
    else {
      int level=eval_level(contextptr);
      context * newcontextptr= (context *) contextptr;
      vecteur localvar(1,x);
      int protect=bind(vecteur(1,debut),localvar,newcontextptr);
      if (is_strictly_greater(debut,fin,newcontextptr)){
	if (is_positive(step,newcontextptr)) // correct pos step to -
	  step=-step;
	if (step.type==_INT_){
	  int D=debut.val,F=fin.val,S=step.val;
	  for (;D>=F;D+=S){
	    res.push_back(tmp.eval(level,newcontextptr));
	    local_sto_int_increment(S,x,newcontextptr);
	  }
	}
	else {
	  for (;is_greater(debut,fin,newcontextptr);debut+=step){
	    local_sto(debut,x,newcontextptr);
	    res.push_back(tmp.eval(level,newcontextptr));
	  }
	}
      }
      else {
	if (is_positive(-step,newcontextptr)) // correct negative step to +
	  step=-step;
	if (step.type==_INT_){
	  int D=debut.val,F=fin.val,S=step.val;
	  for (;D<=F;D+=S){
	    res.push_back(tmp.eval(level,newcontextptr));
	    local_sto_int_increment(S,x,newcontextptr);
	  }
	}
	else {
	  for (;is_greater(fin,debut,newcontextptr);debut+=step){
	    local_sto(debut,x,newcontextptr);
	    res.push_back(tmp.eval(level,newcontextptr));
	  }
	}
      }
      leave(protect,localvar,newcontextptr);
    } // end is_linear
    if (type==1)
      return _prod(res,contextptr);
    if (type==2)
      return _plus(res,contextptr);
    return res;// return gen(res,_SEQ__VECT);
  }
#endif

  bool maple_sum_product_unquote(vecteur & v,GIAC_CONTEXT){
    bool res=false;
    int s=int(v.size());
    if (s<2)
      return false; // setsizeerr(contextptr);
    if (v[0].is_symb_of_sommet(at_quote))
      v[0]=v[0]._SYMBptr->feuille;
    if (v[1].type!=_IDNT){
      if (is_equal(v[1]) && v[1]._SYMBptr->feuille.type==_VECT){
	res=true;
	vecteur tmp =*v[1]._SYMBptr->feuille._VECTptr;
	if (tmp.size()==2){
	  if (tmp[0].is_symb_of_sommet(at_quote))
	    tmp[0]=tmp[0]._SYMBptr->feuille;
	  v[1]=symbolic(at_equal,gen(makevecteur(tmp[0],eval(tmp[1],eval_level(contextptr),contextptr)),_SEQ__VECT));
	}
      }
      else
	v[1]=eval(v[1],eval_level(contextptr),contextptr);
    }
    for (int i=2;i<s;++i)
      v[i]=eval(v[i],eval_level(contextptr),contextptr);
    return res;
  }

#ifdef HP39
  // Match the quoted Giac tree, not rendered text. No eval of the body,
  // user bindings, side effects, plots or strings in these shortcuts.
  static int hpIndexPower(const gen & f,const gen & x){
    if (f.type==_IDNT && f==x) return 1;
    if (!f.is_symb_of_sommet(at_pow) && !f.is_symb_of_sommet(at_prod)) return 0;
    const gen & leaf=f._SYMBptr->feuille;
    if (leaf.type!=_VECT || leaf._VECTptr->size()!=2) return 0;
    const vecteur & a=*leaf._VECTptr;
    if (a[0].type!=_IDNT || a[0]!=x) return 0;
    if (f.is_symb_of_sommet(at_prod)) return a[1].type==_IDNT && a[1]==x ? 2 : 0;
    return a[1].type==_INT_ && !a[1].subtype ? a[1].val : 0;
  }

  static gen hpPowerPrefix(longlong n,int p){
    // n is an int32 endpoint, or the lower endpoint minus one.
    // n*(n+1) fits in signed 64 bits. Promote before higher powers.
    const gen t(n*(n+1)/2);
    if (p==1) return t;
    if (p==2) return iquo(t*gen(2*n+1),3);
    if (p==3) return t*t;
    if (p==4) return iquo(t*gen(2*n+1)*(6*t-1),15);
    if (p==5) return iquo(t*t*(4*t-1),3);
    return iquo(t*gen(2*n+1)*(12*t*t-6*t+1),21);
  }

  static bool hpBound(const gen & a,int & n){
    if (a.type==_INT_ && !a.subtype){ n=a.val; return true; }
    // 1e3 and 1000.0 denote the same endpoint as 1000. Check the
    // range before the cast and never round fractional bounds.
    if (a.type!=_DOUBLE_) return false;
    const double d=a._DOUBLE_val;
    if (!(d>=-2147483648. && d<=2147483647.)) return false;
    n=int(d);
    return d==n;
  }

  // A flat sum of at most eight literal integer monomials, not a
  // simplifier. In particular never cancel a pole, a call or a binding.
  static bool hpPolynomial(const gen & f,const gen & x,int lo,int hi,gen & out){
    const gen *terms=&f;
    unsigned size=1;
    if (f.is_symb_of_sommet(at_plus)){
      const gen & list=f._SYMBptr->feuille;
      if (list.type!=_VECT || list._VECTptr->empty() || list._VECTptr->size()>8) return false;
      terms=&list._VECTptr->front();
      size=list._VECTptr->size();
    }
    longlong c[4]={0,0,0,0};
    for (unsigned j=0;j<size;++j){
      const bool neg=terms[j].is_symb_of_sommet(at_neg);
      const gen & term=neg ? terms[j]._SYMBptr->feuille : terms[j];
      int power=hpIndexPower(term,x);
      longlong factor=1;
      if (term.type==_INT_ && !term.subtype){
        power=0;
        factor=term.val;
      } else {
        if (!power && term.is_symb_of_sommet(at_prod)){
          const gen & leaf=term._SYMBptr->feuille;
          if (leaf.type!=_VECT || leaf._VECTptr->size()!=2) return false;
          const vecteur & a=*leaf._VECTptr;
          const int k=a[0].type==_INT_ ? 0 : 1;
          if (a[k].type!=_INT_ || a[k].subtype) return false;
          factor=a[k].val;
          power=hpIndexPower(a[1-k],x);
        }
        if (power<1 || power>3) return false;
      }
      c[power]+=neg ? -factor : factor;
    }
    for (int p=0;p<=3;++p){
      if (!c[p]) continue;
      gen sum=p ? hpPowerPrefix(hi,p)-hpPowerPrefix(longlong(lo)-1,p) : gen(longlong(hi)-lo+1);
      out=out+(c[p]==1 ? sum : sum*gen(c[p]));
    }
    return true;
  }

  // Optional second pass for products and powers of small polynomials.
  // No substitution, evaluation of names or cancellation of denominators.
  struct hpSumPoly {
    enum { limit=6 };
    int c[limit+1];
    hpSumPoly():c{}{}

    bool add(const hpSumPoly &q){
      for (int j=0;j<=limit;++j){
        const longlong w=longlong(c[j])+q.c[j];
        if (w>INT32_MAX || w< -INT32_MAX) return false;
        c[j]=int(w);
      }
      return true;
    }
    bool multiply(const hpSumPoly &q){
      hpSumPoly result;
      for (int i=0;i<=limit;++i){
        if (!c[i]) continue;
        for (int j=0;j<=limit;++j){
          if (!q.c[j]) continue;
          if (i+j>limit) return false;
          const longlong w=longlong(c[i])*q.c[j]+result.c[i+j];
          if (w>INT32_MAX || w< -INT32_MAX) return false;
          result.c[i+j]=int(w);
        }
      }
      *this=result;
      return true;
    }
    bool read(const gen &f,const gen &x,unsigned depth,unsigned &budget){
      if (!depth || !budget || ctrl_c || interrupted) return false;
      --budget;
      if (f.type==_INT_ && !f.subtype && f.val!=INT32_MIN){ c[0]=f.val; return true; }
      if (f.type==_IDNT && f==x){ c[1]=1; return true; }
      if (f.type!=_SYMB) return false;
      const gen &a=f._SYMBptr->feuille;
      if (f.is_symb_of_sommet(at_neg)){
        if (!read(a,x,depth-1,budget)) return false;
        for (int j=0;j<=limit;++j) c[j]=-c[j];
        return true;
      }
      if (a.type!=_VECT || a._VECTptr->size()<2) return false;
      const vecteur &v=*a._VECTptr;
      if (f.is_symb_of_sommet(at_pow)){
        if (v.size()!=2 || v[1].type!=_INT_ || v[1].subtype || v[1].val<=0 ||
            v[1].val>limit || !read(v[0],x,depth-1,budget)) return false;
        const hpSumPoly base=*this;
        for (int j=1;j<v[1].val;++j) if (!multiply(base)) return false;
        return true;
      }
      const bool plus=f.is_symb_of_sommet(at_plus);
      if (!plus && !f.is_symb_of_sommet(at_prod)) return false;
      if (!read(v[0],x,depth-1,budget)) return false;
      for (unsigned i=1;i<v.size();++i){
        hpSumPoly t;
        if (!t.read(v[i],x,depth-1,budget) || !(plus ? add(t) : multiply(t))) return false;
      }
      return true;
    }
  };

  // For an unbound upper index, keep the factored Faulhaber formulas.
  static gen hpSymbolPrefix(const gen &n,int p,GIAC_CONTEXT){
    if (!p) return n;
    const gen t=rdiv(n*(n+1),2,contextptr);
    if (p==1) return t;
    if (p==2) return rdiv(t*(2*n+1),3,contextptr);
    if (p==3) return t*t;
    if (p==4) return rdiv(t*(2*n+1)*(6*t-1),15,contextptr);
    if (p==5) return rdiv(t*t*(4*t-1),3,contextptr);
    return rdiv(t*(2*n+1)*(12*t*t-6*t+1),21,contextptr);
  }

  static __attribute__((noinline)) bool hpExpandedSum(const gen &f,const gen &x,int lo,
                                                     const gen &hi,gen &out,GIAC_CONTEXT){
    hpSumPoly q;
    unsigned budget=48;
    if (!q.read(f,x,7,budget)) return false;
    const longlong before=longlong(lo)-1;
    for (int p=0;p<=q.limit;++p){
      if (!q.c[p]) continue;
      const gen high=hi.type==_IDNT ? hpSymbolPrefix(hi,p,contextptr) :
                     (p ? hpPowerPrefix(hi.val,p) : hi);
      const gen low=p ? hpPowerPrefix(before,p) : gen(before);
      out=out+q.c[p]*(high-low);
    }
    return true;
  }

  static bool hpSumLiteralInt(const gen &g){
    return g.type==_INT_ && !g.subtype && g.val!=INT32_MIN;
  }

  // Read already exact constants, including a literal p/q in the raw
  // tree. This is a syntax check only: no evaluation, substitutions, or
  // resolving a stored name whose current value happens to be rational.
  static bool hpSumRationalConstant(const gen &g,gen &p,gen &q){
    if (hpSumLiteralInt(g)){
      p=g; q=plus_one; return true;
    }
    if (g.type==_FRAC && !g.subtype){
      const gen & a=g._FRACptr->num, & b=g._FRACptr->den;
      if (!hpSumLiteralInt(a) || !hpSumLiteralInt(b) || !b.val) return false;
      p=a; q=b; return true;
    }
    if (!g.is_symb_of_sommet(at_division)) return false;
    const gen &leaf=g._SYMBptr->feuille;
    if (leaf.type!=_VECT || leaf.subtype!=_SEQ__VECT || leaf._VECTptr->size()!=2) return false;
    const vecteur &a=*leaf._VECTptr;
    if (!hpSumLiteralInt(a[0]) || !hpSumLiteralInt(a[1]) || !a[1].val) return false;
    p=a[0]; q=a[1]; return true;
  }

  // Share the integer-polynomial accumulator. There is at most one
  // polynomial body and four signed-int32 constants, so multiplying the
  // exact coefficients does not create an unbounded denominator tree.
  static __attribute__((noinline)) bool hpRationalPolynomialSum(
      const gen &f,const gen &x,int lo,int hi,gen &out,GIAC_CONTEXT){
    const gen *form=&f, *poly=0;
    gen p=plus_one,q=plus_one;
    if (form->is_symb_of_sommet(at_neg)){
      p=-plus_one; form=&form->_SYMBptr->feuille;
    }
    const bool quotient=form->is_symb_of_sommet(at_division);
    if (!quotient && !form->is_symb_of_sommet(at_prod)) return false;
    const gen &leaf=form->_SYMBptr->feuille;
    if (leaf.type!=_VECT || leaf.subtype!=_SEQ__VECT) return false;
    const vecteur &a=*leaf._VECTptr;
    if (quotient){
      gen num,den;
      if (a.size()!=2 || !hpSumRationalConstant(a[1],num,den) || is_exactly_zero(num))
        return false; // in particular, do not hide an actual zero denominator
      poly=&a[0]; p=p*den; q=num;
    } else {
      if (a.size()<2 || a.size()>4) return false;
      bool fraction=false;
      for (unsigned i=0;i<a.size();++i){
        gen num,den;
        if (hpSumRationalConstant(a[i],num,den)){
          p=p*num; q=q*den;
          fraction=fraction || den!=plus_one;
        } else {
          if (poly) return false;
          poly=&a[i];
        }
      }
      if (!poly || !fraction) return false;
    }
    if (hpExpandedSum(*poly,x,lo,gen(hi),out,contextptr)){
      out=(ctrl_c || interrupted)?undef:rdiv(p*out,q,contextptr);
      return true;
    }
    if (ctrl_c || interrupted){ out=undef; return true; }
    return false;
  }

  static bool hpSumLetter(const gen &x){
    if (x.type!=_IDNT || x.subtype) return false;
    const char *id=x._IDNTptr->id_name;
    return id && *id>='a' && *id<='z' && !id[1] && *id!='e' && *id!='i';
  }

  // One read-only, finite integer polynomial certificate serves both
  // finite intervals and sequences. Never evaluate locals or user calls.
  static bool hpWordPolynomial(const vecteur &v,const gen &x,hpSumPoly &poly,
                               const context *contextptr){
    if (!hpSumLetter(x) || approx_mode(contextptr)
        || step_infolevel(contextptr) || complex_variables(contextptr)
        || auto_assume(contextptr) ||
        !hpSumLiteralInt(v[2]) || !hpSumLiteralInt(v[3]) ||
        v[2].val < -64 || v[2].val > 64 || v[3].val < -64 || v[3].val > 64)
      return false;
    unsigned budget=40;
    if (!poly.read(v[0],x,7,budget)) return false;
    const int bound = absint(v[2].val)<=32 && absint(v[3].val)<=32 ? 32767 : 1024;
    for (int d=0;d<=poly.limit;++d)
      if (poly.c[d] < -bound || poly.c[d] > bound) return false;
    return true;
  }

  static __attribute__((noinline)) bool hpPolynomialArea(
      const vecteur &v,const gen &x,gen &result,GIAC_CONTEXT){
    hpSumPoly poly;
    if (!hpWordPolynomial(v,x,poly,contextptr)) return false;
    // lcm(1, ..., 7)=420. Evaluate 420*F(x) by Horner before a single
    // exact division. Both ranges satisfy
    // 420*max_coefficient*2*max_abs_endpoint^7 < 2^62,
    // so even the difference of the endpoints fits in int64.
    longlong a=0,b=0;
    for (int d=poly.limit;d>=0;--d){
      const int c=poly.c[d]*(420/(d+1));
      a=a*v[2].val+c;
      b=b*v[3].val+c;
    }
    const longlong n=b*v[3].val-a*v[2].val;
    result=(ctrl_c || interrupted || kbd_interrupted) ? undef : rdiv(gen(n),420,contextptr);
    return true;
  }

  static __attribute__((noinline)) bool hpPolynomialSequence(
      const vecteur &v,const gen &step,gen &result,GIAC_CONTEXT){
    if (!hpSumLiteralInt(step) || !step.val || step.val < -64 || step.val > 64)
      return false;
    hpSumPoly poly;
    if (!hpSumLiteralInt(v[2]) || !hpSumLiteralInt(v[3])) return false;
    const int a=v[2].val,b=v[3].val;
    const int n=a>b ? -absint(step.val) : absint(step.val);
    int degree=poly.limit;
    if (!hpWordPolynomial(v,v[1],poly,contextptr)){
      // Keep the old fast path unchanged. The additional range retains
      // the same syntax whitelist, output cap, and ordinary exact context.
      if ((a>=-64 && a<=64 && b>=-64 && b<=64)
          || !hpSumLetter(v[1]) || approx_mode(contextptr)
          || step_infolevel(contextptr) || complex_variables(contextptr)
          || auto_assume(contextptr))
        return false;
      poly=hpSumPoly();
      unsigned budget=40;
      if (!poly.read(v[0],v[1],7,budget)) return false;
      while (degree>0 && !poly.c[degree]) --degree;
      // For |c|<=32767 and |k|<=max_endpoint, every Horner
      // intermediate has magnitude bounded by 32767 * sum(|k|^j).
      // The largest such bound below is at 128^6 (<2^58 total).
      const int max_endpoint=degree<=1 ? (1<<30) :
                             degree==2 ? (1<<16) :
                             degree==3 ? (1<<10) : 128;
      if (absint(a)>max_endpoint || absint(b)>max_endpoint) return false;
      for (int d=0;d<=poly.limit;++d)
        if (poly.c[d]<-32767 || poly.c[d]>32767) return false;
    }
    // Keep the original 129-element allocation cap; only divide
    // after the span is certified to fit in a machine word.
    const longlong span=a>b ? longlong(a)-b : longlong(b)-a;
    if (span>=129*absint(n)) return false;
    const int count=int(span)/absint(n)+1;
    vecteur r;
    r.reserve(count);
    for (int i=0,k=a;i<count;++i,k+=n){
      if (ctrl_c || interrupted || kbd_interrupted) { result=undef; return true; }
      longlong value=0;
      for (int d=degree;d>=0;--d) value=value*k+poly.c[d];
      r.push_back(gen(value));
    }
    result=r;
    return true;
  }

  // Called only on a sum/product. Match one ordinary integer and the
  // other operand, without evaluating bindings, stores or user calls.
  static const gen *hpSeriesOperand(const gen &g,int &n){
    const gen &leaf=g._SYMBptr->feuille;
    if (leaf.type!=_VECT || leaf.subtype!=_SEQ__VECT || leaf._VECTptr->size()!=2) return 0;
    const vecteur &a=*leaf._VECTptr;
    const unsigned i=hp_radical::integer(a[0]) ? 0 : 1;
    if (!hp_radical::integer(a[i])) return 0;
    n=a[i].val;
    return &a[1-i];
  }

  // First moment of a finite geometric series. Top-level Calc only.
  // For B(j)=((q-1)*j-q)*q^j, B(j+1)-B(j)=(q-1)^2*j*q^j.
  // The signed endpoint difference also covers H=lo-1 and H<lo-1.
  // q=2..16, lo=0..32: the lower numerator is below 2^137.
  static __attribute__((noinline)) bool hpWeightedSum(const vecteur &v,const gen &hi,
                int delta,int slope,gen &out,GIAC_CONTEXT){
    const gen &x=v[1], &args=v[0]._SYMBptr->feuille;
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=2)
      return false;
    const vecteur &a=*args._VECTptr;
    const int i=a[0].type==_IDNT ? 0 : 1;
    if (a[i].type!=_IDNT || a[i].subtype || a[i]!=x || !a[1-i].is_symb_of_sommet(at_pow))
      return false;
    const gen &power=a[1-i]._SYMBptr->feuille;
    if (power.type!=_VECT || power.subtype!=_SEQ__VECT || power._VECTptr->size()!=2)
      return false;
    const gen &base=power._VECTptr->front(), &exponent=power._VECTptr->back();
    if (exponent.type!=_IDNT || exponent.subtype || exponent!=x ||
        !hp_radical::integer(base) || base.val<2 || base.val>16 ||
        contextptr->globalcontextptr!=contextptr ||
        (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()) ||
        complex_mode(contextptr) || complex_variables(contextptr) || python_compat(contextptr) ||
        calc_mode(contextptr) || xcas_mode(contextptr) ||
        (integer_format(contextptr) && integer_format(contextptr)!=10) ||
        contextptr->tabptr->find(x._IDNTptr->id_name)!=contextptr->tabptr->end())
      return false;

    if (ctrl_c || interrupted){ out=undef; return true; }
    const int q=base.val, lo=v[2].val, d=(q-1)*(q-1);
    const gen j=hp_series::shifted(hi,slope,delta+1);
    const gen p=pow(base,j,contextptr);
    const gen upper=(q-1)*j*p-q*p;
    // Keep the same promotion boundary as the generic antiderivative.
    // The first product can require a bignum even if the difference fits int.
    const gen lowpow=pow(base,static_cast<unsigned long>(lo));
    const gen lower=(q-1)*lo*lowpow-q*lowpow;
    if (ctrl_c || interrupted){ out=undef; return true; }
    // Collect the proven expression in Giac's own term order, including
    // exact fractions and the original sorted-vector subtypes.
    const gen result=d==1 ? upper-lower : upper*gen(symb_inv(d))-rdiv(lower,d,contextptr);
    const gen grouped=simplifier(result,contextptr);
    if (ctrl_c || interrupted){ out=undef; return true; }
    // The product q*q^j can generate a second literal in the exponent
    // (m+1+1). Collect that exponent only; preserve all other factors.
    if (j.is_symb_of_sommet(at_plus)){
      const gen step=j+1;
      out=quotesubst(grouped,step,collect(step,contextptr),contextptr);
    } else out=grouped;
    return true;
  }

  // Top-level Calc only. _sum quotes the body and index, but evaluates
  // its limits. Only a free letter, an optional literal multiplier and
  // an optional integer displacement are safe here. The result is a
  // formal finite sum for integer endpoints, not a rounding operation.
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
  // Keep the existing exact list bound. No evaluation of the body, names,
  // assignments, fractional bounds, steps, reversed ranges or poles here.
  static bool hpExactReciprocal(const vecteur &v,gen &out,GIAC_CONTEXT){
    const gen &f=v[0],&x=v[1];
    if (f.type!=_SYMB || !hpSumLetter(x) || v[2].type!=_INT_ || v[2].subtype ||
        v[3].type!=_INT_ || v[3].subtype) return false;
    const int lo=v[2].val,hi=v[3].val;
    const longlong n=longlong(hi)-lo+1;
    if (n<8 || n>LIST_SIZE_LIMIT || (lo<=0 && hi>=0) ||
        lo< -int(hp39series::lastLimit) || hi>int(hp39series::lastLimit)) return false;
    int e=hpIndexPower(f,x);
    if (!e && f.is_symb_of_sommet(at_division)){
      const gen &a=f._SYMBptr->feuille;
      if (a.type!=_VECT || a.subtype!=_SEQ__VECT || a._VECTptr->size()!=2) return false;
      const gen &num=a._VECTptr->front();
      if (num.type!=_INT_ || num.subtype || num.val!=1) return false;
      const int q=hpIndexPower(a._VECTptr->back(),x);
      if (q!=1 && q!=2) return false;
      e=-q;
    }
    if ((e!=-1 && e!=-2) || !contextptr || contextptr->previous ||
        contextptr->globalcontextptr!=contextptr || !contextptr->tabptr ||
        approx_mode(contextptr) || step_infolevel(contextptr) ||
        autosimplify(contextptr)!="regroup" || complex_mode(contextptr) ||
        complex_variables(contextptr) || python_compat(contextptr) ||
        xcas_mode(contextptr) || calc_mode(contextptr) ||
        (integer_format(contextptr) && integer_format(contextptr)!=10) ||
        (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()) ||
        contextptr->tabptr->find(x._IDNTptr->id_name)!=contextptr->tabptr->end())
      return false;
    out=hp39ScaledHarmonic(hi<0 ? -hi : lo,1,unsigned(n),contextptr,e==-2,hi<0 && e==-1);
    return true;
  }
#endif
  bool hpClosedSeries(const gen &args,gen &out,GIAC_CONTEXT){
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=4)
      return false;
    const vecteur &v=*args._VECTptr;
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
    if (hpExactReciprocal(v,out,contextptr)) return true;
#endif
    const gen *name=&v[3];
    int delta=0,slope=1;
    if (name->is_symb_of_sommet(at_plus)){
      name=hpSeriesOperand(*name,delta);
      if (!name || !delta || delta< -32 || delta>32) return false;
    }
    if (name->is_symb_of_sommet(at_prod)){
      name=hpSeriesOperand(*name,slope);
      if (!name || slope<2 || slope>16) return false;
    }
    if (!hpSumLetter(*name) || !hpSumLetter(v[1]) || *name==v[1] ||
        v[2].type!=_INT_ || v[2].subtype || v[2].val<0 || v[2].val>32 ||
        v[0].type!=_SYMB || hpIndexPower(v[0],v[1]) ||
        !contextptr || contextptr->previous || !contextptr->tabptr ||
        autosimplify(contextptr)!="regroup" || approx_mode(contextptr) ||
        abs_calc_mode(contextptr)==38 || step_infolevel(contextptr) ||
        keep_algext(contextptr) || !convert_rootof(contextptr) ||
        contextptr->tabptr->find(name->_IDNTptr->id_name)!=contextptr->tabptr->end())
      return false;
    if (v[0].is_symb_of_sommet(at_prod) &&
        hpWeightedSum(v,*name,delta,slope,out,contextptr)) return true;
    // The bounded matcher must actually construct an exact geometric
    // sum. A syntactic match alone never disables regroup.
    return hpGeometricSum(v[0],v[1],v[2].val,*name,out,contextptr,delta,slope);
  }

  // A finite literal sin/cos progression has a three-factor formula.
  // Only use these integer bounds AFTER the regular unquote/evaluation;
  // no extra execution or float conversion of a bound is allowed here.
  static bool hpTrigInteger(const gen &b){
    // For the packed DOUBLE representation the subtype byte is part of
    // the number. Only INT/ZINT use it as a semantic tag here.
    if (b.type==_DOUBLE_)
      return std::isfinite(b._DOUBLE_val) && std::floor(b._DOUBLE_val)==b._DOUBLE_val;
    return !b.subtype && (b.type==_INT_ || b.type==_ZINT);
  }

  static bool hpTrigLimit(const gen & b,unsigned bits){
    if (b.type!=_ZINT) return b.type==_INT_;
#ifdef USE_GMP_REPLACEMENTS
    // The radix-string size includes a trailing NUL and possibly a minus.
    return unsigned(mp_count_bits((mp_int *)b._ZINTptr))<=bits;
#else
    return mpz_sizeinbase(*b._ZINTptr,2)<=bits;
#endif
  }

  static double hpTrigIntDouble(const gen & b){
    return b.type==_INT_ ? double(b.val) : mpz_get_d(*b._ZINTptr);
  }

  // Integers here count half-degrees; reduce before conversion to radians.
  // This also gives exact zeros at the half-turns, not sin(rounded pi).
  static double hpTrigHalfDegrees(int u){
    u=(u%720+720)%720;
    int r=u%360;
    if (r>180) r=360-r;
    const double s=std::sin(r*0.0087266462599716478846);
    return u>=360 ? -s : s;
  }

  static __attribute__((noinline)) bool hpWideTrigSum(const vecteur & v,gen &out,GIAC_CONTEXT){
    const gen & f=v[0], & x=v[1], & a=v[2], & b=v[3];
    const bool cosine=f.is_symb_of_sommet(at_cos);
    if ((!cosine && !f.is_symb_of_sommet(at_sin)) || !hpSumLetter(x) ||
        f._SYMBptr->feuille.type!=_IDNT || f._SYMBptr->feuille!=x ||
        !contextptr || contextptr->previous || contextptr->globalcontextptr!=contextptr ||
        (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()) ||
        complex_mode(contextptr) || complex_variables(contextptr) || python_compat(contextptr) ||
        calc_mode(contextptr) || xcas_mode(contextptr) || step_infolevel(contextptr) ||
        !hpTrigInteger(a) || !hpTrigInteger(b))
      return false;
    const bool degrees=angle_degree(contextptr);
    if (!degrees && !angle_radian(contextptr)) return false;
    const bool numeric=approx_mode(contextptr) || a.type==_DOUBLE_ || b.type==_DOUBLE_;
    int lo,hi;
    if (hpBound(a,lo) && hpBound(b,hi)){
      const longlong span=longlong(hi)-lo+1;
      const int limit=numeric ? 10000 : LIST_SIZE_LIMIT;
      if (span>=-limit && span<=limit) return false;
    }

    if (ctrl_c || interrupted){ out=undef; return true; }
    // Do not turn imprecise user decimal literals into exact endpoints.
    // Ordinary integral int32-valued floats keep their existing meaning;
    // wider endpoints must arrive as actual exact Giac integers.
    if ((a.type==_DOUBLE_ && !hpBound(a,lo)) ||
        (b.type==_DOUBLE_ && !hpBound(b,hi))){
      out=gendimerr("sum: enter exact integer bounds");
      return true;
    }
    const gen first=a.type==_DOUBLE_ ? gen(lo) : a;
    const gen final=b.type==_DOUBLE_ ? gen(hi) : b;
    if (!hpTrigLimit(first,512) || !hpTrigLimit(final,512)){
      out=gendimerr("sum: trig bounds too large");
      return true;
    }
    // Signed inclusive term count. H=L-1 is empty; H<L-1 represents
    // minus the sum over H+1 .. L-1. No int overflow, rounding or trim.
    gen count=final-first+plus_one;
    if (is_exactly_zero(count)){ out=zero; return true; }
    if (numeric && !degrees && (!hpTrigLimit(first,52) || !hpTrigLimit(final,52))){
      out=gendimerr("sum: DEC angles too large; use EXACT");
      return true;
    }
    gen middle=first+final;
    if (degrees){
      count=smod(count,gen(720));
      middle=smod(middle,gen(720));
      if (count.type!=_INT_ || middle.type!=_INT_){
        out=gendimerr("sum: degree reduction");
        return true;
      }
    }
    // S = sin(N/2) * sin((L+H)/2)/sin(1/2) [cos at the midpoint for
    // cos sums]. The product identity is valid also for N<0.
    if (ctrl_c || interrupted){ out=undef; return true; }
    if (numeric){
      double v;
      if (degrees)
        v=hpTrigHalfDegrees(count.val)*hpTrigHalfDegrees(middle.val+(cosine ? 180 : 0))/
          hpTrigHalfDegrees(1);
      else {
        // |L|,|H| <= 2^52-1 implies L+H and N fit exactly in binary64
        // and division by two is exact. No loss of one-step alternation.
        const double mid=0.5*hpTrigIntDouble(middle);
        v=std::sin(0.5*hpTrigIntDouble(count))*(cosine ? std::cos(mid) : std::sin(mid))/
          std::sin(0.5);
      }
      out=v ? gen(v) : zero;
    } else if (is_exactly_zero(count) || (!cosine && is_exactly_zero(middle))) {
      out=zero;
    } else {
      const gen step=rdiv(plus_one,plus_two,contextptr);
      // Keep exact angles. In particular, do not evaluate or reconstruct
      // giant radian phases from their binary64 approximations.
      const gen oscillation(symbolic(at_sin,rdiv(count,plus_two,contextptr)));
      const gen center=cosine && is_exactly_zero(middle) ? plus_one :
                        gen(symbolic(cosine ? at_cos : at_sin,rdiv(middle,plus_two,contextptr)));
      out=rdiv(oscillation*center,gen(symbolic(at_sin,step)),contextptr);
    }
    if (ctrl_c || interrupted) out=undef;
    return true;
  }

  // A restricted syntax matcher for literal integer k*x+c. Do not
  // normalize products, evaluate bindings or follow a quoted user call.
  static bool hpTrigAffineSlope(const gen &arg,const gen &x,int &k){
    const gen *p=&arg;
    int sign=1;
    if (p->is_symb_of_sommet(at_neg)){
      p=&p->_SYMBptr->feuille;
      sign=-1;
    }
    if (*p==x){ k=sign; return true; }
    if (!p->is_symb_of_sommet(at_prod)) return false;
    const gen &a=p->_SYMBptr->feuille;
    if (a.type!=_VECT || a.subtype!=_SEQ__VECT || a._VECTptr->size()!=2) return false;
    const vecteur &v=*a._VECTptr;
    const unsigned i=v[0].type==_INT_?0:1;
    if (v[i].type!=_INT_ || v[i].subtype || v[i].val==INT32_MIN || v[1-i]!=x)
      return false;
    k=sign*v[i].val;
    return true;
  }

  static bool hpTrigAffinePhase(const gen &a,const gen &x,int &k,gen &c){
    if (a==x) return false; // keep the original plain sin(x)/cos(x) route
    c=0;
    if (hpTrigAffineSlope(a,x,k)) return true;
    if (!a.is_symb_of_sommet(at_plus)) return false;
    const gen &b=a._SYMBptr->feuille;
    if (b.type!=_VECT || b.subtype!=_SEQ__VECT || b._VECTptr->size()!=2) return false;
    const vecteur &v=*b._VECTptr;
    const unsigned i=(v[0].type==_INT_ || v[0].type==_ZINT)?0:1;
    if ((v[i].type!=_INT_ && v[i].type!=_ZINT) || v[i].subtype ||
        !hpTrigAffineSlope(v[1-i],x,k)) return false;
    c=v[i];
    return true;
  }

  // Return twice the exactly known value, or 3 for a general angle.
  // The cosine case is the same period with a 90 degree shift.
  static int hpTrigAffineDegreeKnown(int half,bool cosine){
    const int p=((half+(cosine?180:0))%720+720)%720;
    if (p==0 || p==360) return 0;
    if (p==180) return 2;
    if (p==540) return -2;
    if (p==60 || p==300) return 1;
    if (p==420 || p==660) return -1;
    return 3;
  }

  static gen hpTrigAffineExactDegree(int half,bool cosine,GIAC_CONTEXT){
    const int known=hpTrigAffineDegreeKnown(half,cosine);
    if (known!=3) return rdiv(gen(known),plus_two,contextptr);
    // Keep generic exact-result F<>D away from cancellation at 180/360
    // degrees: an equivalent acute sine has stable relative evaluation.
    const int phase=((half+(cosine?180:0))%720+720)%720;
    int acute=phase%360;
    if (acute>180) acute=360-acute;
    const gen term(symbolic(at_sin,rdiv(gen(acute),plus_two,contextptr)));
    return phase>=360?-term:term;
  }

  static double hpTrigAffineDecDegree(int half,bool cosine){
    const int known=hpTrigAffineDegreeKnown(half,cosine);
    return known!=3 ? known*0.5 : hpTrigHalfDegrees(half+(cosine?180:0));
  }

  static __attribute__((noinline)) bool hpAffineTrigSum(const vecteur &v,gen &out,GIAC_CONTEXT){
    const gen &f=v[0], &x=v[1], &a=v[2], &b=v[3];
    const bool cosine=f.is_symb_of_sommet(at_cos);
    if ((!cosine && !f.is_symb_of_sommet(at_sin)) || !hpSumLetter(x) ||
        !contextptr || contextptr->previous || contextptr->globalcontextptr!=contextptr ||
        (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()) ||
        complex_mode(contextptr) || complex_variables(contextptr) || python_compat(contextptr) ||
        calc_mode(contextptr) || xcas_mode(contextptr) || step_infolevel(contextptr) ||
        !hpTrigInteger(a) || !hpTrigInteger(b))
      return false;
    int k; gen c;
    if (!hpTrigAffinePhase(f._SYMBptr->feuille,x,k,c)) return false;
    const bool degree=angle_degree(contextptr);
    if (!degree && !angle_radian(contextptr)) return false;
    const bool dec=approx_mode(contextptr) || a.type==_DOUBLE_ || b.type==_DOUBLE_;
    int lo,hi;
    if (hpBound(a,lo) && hpBound(b,hi)){
      const longlong n=longlong(hi)-lo+1;
      const int small=dec?10000:LIST_SIZE_LIMIT;
      if (n>=-small && n<=small) return false;
    }
    if (ctrl_c || interrupted){ out=undef; return true; }
    if ((a.type==_DOUBLE_ && !hpBound(a,lo)) || (b.type==_DOUBLE_ && !hpBound(b,hi))){
      out=gendimerr("sum: enter exact integer bounds"); return true;
    }
    const gen L=a.type==_DOUBLE_?gen(lo):a, H=b.type==_DOUBLE_?gen(hi):b;
    if (!hpTrigLimit(L,512) || !hpTrigLimit(H,512) || !hpTrigLimit(c,512)){
      out=gendimerr("sum: trig bounds too large"); return true;
    }
    const gen N=H-L+plus_one;
    if (is_exactly_zero(N)){ out=zero; return true; }

    if (degree){
      const gen bias=smod(c,gen(360));
      if (bias.type!=_INT_){ out=gendimerr("sum: degree reduction"); return true; }
      const int step=k%720, shift=2*bias.val;
      // k an integral full revolution: the entire progression is the
      // same value. Never enter the quotient with a zero denominator.
      if (k%360==0){
        if (dec){
          const double v=hpTrigAffineDecDegree(shift,cosine)*hpTrigIntDouble(N);
          out=v?gen(v):zero;
        } else out=N*hpTrigAffineExactDegree(shift,cosine,contextptr);
      } else {
        const gen n=smod(N,gen(720)), m=smod(L+H,gen(720));
        if (n.type!=_INT_ || m.type!=_INT_){
          out=gendimerr("sum: degree reduction"); return true;
        }
        // Exact small modular products; signed N keeps reversed semantics.
        const int count=(step*n.val)%720, mid=(step*m.val+shift)%720;
        if (dec){
          const double v=hpTrigAffineDecDegree(count,false)*hpTrigAffineDecDegree(mid,cosine)/
                         hpTrigAffineDecDegree(step,false);
          out=v?gen(v):zero;
        } else {
          const gen q=hpTrigAffineExactDegree(count,false,contextptr)*hpTrigAffineExactDegree(mid,cosine,contextptr);
          out=is_exactly_zero(q)?zero:rdiv(q,hpTrigAffineExactDegree(step,false,contextptr),contextptr);
        }
      }
    } else if (!k) {
      if (dec){
        if (!hpTrigLimit(c,52)){
          out=gendimerr("sum: DEC angles too large; use EXACT"); return true;
        }
        const double angle=hpTrigIntDouble(c);
        const double v=(cosine?std::cos(angle):std::sin(angle))*hpTrigIntDouble(N);
        out=v?gen(v):zero;
      } else out=N*(is_exactly_zero(c)?(cosine?plus_one:zero):
                                     gen(symbolic(cosine?at_cos:at_sin,c)));
    } else {
      const gen count=gen(k)*N, mid=gen(k)*(L+H)+plus_two*c;
      if (ctrl_c || interrupted){ out=undef; return true; }
      if (!cosine && is_exactly_zero(mid)){ out=zero; return true; }
      if (dec){
        // Verify the expanded half-angle numerators, not merely endpoints.
        // Each must be exact when converted to binary64 before the /2.
        if (!hpTrigLimit(count,53) || !hpTrigLimit(mid,53)){
          out=gendimerr("sum: DEC angles too large; use EXACT"); return true;
        }
        // For these integral slopes, dist(k/2, pi*Z) >= 0.13; see
        // the checked rational pi bracket. Avoid an ill-scaled quotient.
        const int absK=k<0?-k:k;
        if (absK>32 || absK==19 || absK==25){
          out=gendimerr("sum: DEC trig slope; use EXACT"); return true;
        }
        const double den=std::sin(0.5*double(k));
        if (!(std::fabs(den)>=0.125)){
          out=gendimerr("sum: DEC trig slope; use EXACT"); return true;
        }
        const double center=0.5*hpTrigIntDouble(mid);
        const double u=std::sin(0.5*hpTrigIntDouble(count));
        const double w=cosine?std::cos(center):std::sin(center);
        const double value=(u*w)/den;
        if (!value || !std::isfinite(value)){
          out=gendimerr("sum: DEC trig phase; use EXACT"); return true;
        }
        out=gen(value);
      } else {
        const gen osc(symbolic(at_sin,rdiv(count,plus_two,contextptr)));
        const gen center=cosine && is_exactly_zero(mid)?plus_one:
                  gen(symbolic(cosine?at_cos:at_sin,rdiv(mid,plus_two,contextptr)));
        const gen divisor(symbolic(at_sin,rdiv(gen(k),plus_two,contextptr)));
        out=rdiv(osc*center,divisor,contextptr);
      }
    }
    if (ctrl_c || interrupted) out=undef;
    return true;
  }

  // DEC reverses a finite sum using a floating first index.  A gen
  // double can be more compact than binary64; test the actual round trip.
  static bool hpExactDecIndex(const gen & x){
    if (!hpTrigLimit(x,52)) return false;
    const double d=hpTrigIntDouble(x);
    return gen(d)._DOUBLE_val==d;
  }

  static bool hpDecReverseBoundary(const vecteur & v,gen & out,GIAC_CONTEXT){
    if (!approx_mode(contextptr) || v[1].type!=_IDNT) return false;
    const gen & a=v[2], & b=v[3];
    if (a.subtype || b.subtype ||
        (a.type!=_ZINT && b.type!=_ZINT) ||
        (a.type!=_INT_ && a.type!=_ZINT) || (b.type!=_INT_ && b.type!=_ZINT) ||
        !is_strictly_greater(a,b,contextptr)) return false;
    if (ctrl_c || interrupted){ out=undef; return true; }
    if (a-b==plus_one){ out=zero; return true; }
    if (hpExactDecIndex(a) && hpExactDecIndex(b) &&
        hpExactDecIndex(a-plus_one) && hpExactDecIndex(b+plus_one)) return false;
    out=gendimerr("sum: DEC reversed bounds; use EXACT");
    return true;
  }

  static bool hpSqrtSumStopped(){ return ctrl_c || interrupted; }

  static __attribute__((noinline)) gen hpCertifiedSqrtSum(int lo,int hi){
    hp_sqrt_sum::Box enclosure(0);
    if (hp_sqrt_sum::enclose(lo,hi,enclosure,hpSqrtSumStopped)){
      const gen packed((enclosure.lo+enclosure.hi)*0.5);
      if (hp_sqrt_sum::certifiesDisplay(enclosure,packed._DOUBLE_val))
        return hpSqrtSumStopped()?undef:packed;
    }
    return hpSqrtSumStopped()?undef:gendimerr("sum: sqrt rounding uncertain");
  }

#ifdef HP39_AUDITED_SQRT_STREAM
  static __attribute__((noinline)) bool hpTrySqrtStream(int lo,int hi,gen &out){
    hp_sqrt_sum::Box enclosure(0);
    if (hp_sqrt_sum::encloseImpl<true>(lo,hi,enclosure,hpSqrtSumStopped)){
      // Audited libm is faithful to one ulp. The old Neumaier loop,
      // including the final addition, is strictly within 6u of the
      // mathematical sum for at most 10000 nonnegative terms (u=2^-53).
      // For positive numbers Giac's packing is monotone: pack the two
      // outward bounds to include *every possible* legacy stored value.
      const double radius=3*std::numeric_limits<double>::epsilon();
      const double low=gen(hp_sqrt_sum::down(enclosure.lo*(1-radius)))._DOUBLE_val;
      const double high=gen(hp_sqrt_sum::up(enclosure.hi*(1+radius)))._DOUBLE_val;
      const hp_sqrt_sum::Box both(low<enclosure.lo?low:enclosure.lo,
                                 high>enclosure.hi?high:enclosure.hi);
      double selected=low;
      bool choose=low==high;
      // If these packed numbers are adjacent, the midpoint is the only
      // switch of the closest value. Compensated legacy errors cannot put
      // the old result outside [low,high]. Refuse when distance ordering
      // is uncertain rather than changing a more accurate DEC Ans.
      if (!choose && gen(std::nextafter(high,low))._DOUBLE_val==low){
        const double middle=low+(high-low)*0.5;
        if (enclosure.hi<=hp_sqrt_sum::down(middle)) choose=true;
        else if (enclosure.lo>=hp_sqrt_sum::up(middle)){
          selected=high;
          choose=true;
        }
      }
      if (choose && hp_sqrt_sum::certifiesDisplay(both,selected,4)){
        out=hpSqrtSumStopped()?undef:gen(selected);
        return true;
      }
    }
    if (hpSqrtSumStopped()){ out=undef; return true; }
    // A close rounding boundary still uses the original numeric stream.
    return false;
  }
#endif

  static bool hpFiniteSum(const vecteur & v,gen & out,GIAC_CONTEXT){
    const gen & f=v[0], & x=v[1];
    int lo,hi;
    if (!hpSumLetter(x) || !hpBound(v[2],lo)) return false;
    const bool dec=approx_mode(contextptr);
    const bool exactBounds=v[2].type==_INT_ && v[3].type==_INT_ && !v[3].subtype;
    if (!dec && v[2].type==_INT_ && v[3].type==_IDNT && !v[3].subtype && v[3]!=x){
      // Named constants (pi, oo, undef, ...) are not free upper indices.
      if (!hpSumLetter(v[3])) return false;
      if (hpExpandedSum(f,x,lo,v[3],out,contextptr)) return true;
      return hpGeometricSum(f,x,lo,v[3],out,contextptr);
    }
    if (!hpBound(v[3],hi)) return false;
    const longlong count=longlong(hi)-lo+1;
    if (hi>=lo && (hpPolynomial(f,x,lo,hi,out) ||
        (exactBounds && hpExpandedSum(f,x,lo,v[3],out,contextptr)) ||
        (exactBounds && hpGeometricSum(f,x,lo,v[3],out,contextptr)))){
      if (dec) out=evalf(out,1,contextptr);
      return true;
    }
    if (exactBounds && (count>=1000 || count<=-1000) &&
        hpRationalPolynomialSum(f,x,lo,hi,out,contextptr)){
      if (dec && !ctrl_c && !interrupted && !is_undef(out)) out=evalf(out,1,contextptr);
      return true;
    }
    if (hi<lo) return false;
    const int p=hpIndexPower(f,x);

    // Stream only demonstrably real unary sums in DEC. Leave reversed
    // ranges, singularities, symbolic powers and custom steps to Giac.
    enum Kind { Sine, Cosine, Root, Inverse, InverseSquare };
    Kind kind;
    if (f.is_symb_of_sommet(at_division)){
      const gen & leaf=f._SYMBptr->feuille;
      if (leaf.type!=_VECT || leaf._VECTptr->size()!=2) return false;
      const vecteur & a=*leaf._VECTptr;
      if (a[0].type!=_INT_ || a[0].subtype || a[0].val!=1) return false;
      const int q=hpIndexPower(a[1],x);
      if (q!=1 && q!=2) return false;
      kind=q==1 ? Inverse : InverseSquare;
    } else if (p==-1 || p==-2) {
      kind=p==-1 ? Inverse : InverseSquare;
    } else {
      if (f.type!=_SYMB || f._SYMBptr->feuille.type!=_IDNT || f._SYMBptr->feuille!=x)
        return false;
      if (f.is_symb_of_sommet(at_sin)) kind=Sine;
      else if (f.is_symb_of_sommet(at_cos)) kind=Cosine;
      else if (f.is_symb_of_sommet(at_sqrt)) kind=Root;
      else return false;
    }
    if ((kind==Root && lo<0) || (kind>=Inverse && lo<=0 && hi>=0)) return false;
    const bool degrees=angle_degree(contextptr);
    if (kind<=Cosine && !degrees && !angle_radian(contextptr)) return false;
    // Larger symbolic ranges can have closed forms. Do not disable them,
    // and never raise the global allocation bound used by seq/product.
    const int maxTerms=10000;
    if (!dec || count>maxTerms){
      // The only admission change is the positive-index literal square root
      // that would otherwise enter general symbolic fallback.  The old bounded
      // DEC stream, smaller dispatch, and all proved closed forms stay above.
      if (kind==Root && count>maxTerms && count>max_sum_add(contextptr)){
        out=dec ? hpCertifiedSqrtSum(lo,hi) :
                ((ctrl_c || interrupted) ? undef : gendimerr("sum: sqrt range too long"));
        return true;
      }
      if (count>LIST_SIZE_LIMIT && count<=max_sum_add(contextptr)){
        out=gendimerr(count<=maxTerms ? "sum: try DEC" : "sum: DEC limit 10000");
        return true;
      }
      return false;
    }
#ifdef HP39_AUDITED_SQRT_STREAM
    if (kind==Root && exactBounds && count>=1000 && hpTrySqrtStream(lo,hi,out)) return true;
#endif
    double total=0, correction=0;
    for (int i=lo;;++i){
      if (ctrl_c || interrupted){ out=undef; return true; }
      const double d=i;
      double term;
      if (kind==Root) term=std::sqrt(d);
      else if (kind==Inverse) term=1.0/d;
      else if (kind==InverseSquare) term=1.0/(d*d);
      else if (!degrees) term=kind==Sine ? std::sin(d) : std::cos(d);
      else {
        // Reduce integral degrees first. Quadrants cancel exactly, even
        // when the original angle is very large and represented near INT_MAX.
        int a=(i%360+360+(kind==Cosine ? 90 : 0))%360;
        int r=a%180;
        if (r>90) r=180-r;
        term=std::sin(r*0.01745329251994329577);
        if (a>=180) term=-term;
      }
      // Neumaier summation, with a single conversion to packed gen at end.
      const double next=total+term;
      correction+=std::fabs(total)>=std::fabs(term) ? (total-next)+term : (term-next)+total;
      total=next;
      if (i==hi) break; // don't increment INT_MAX
    }
    out=gen(total+correction);
    return true;
  }

  // Only the top-level Calc DEC job is eligible. Do not turn a nested
  // sum/user call into a multiplied work allowance. Never probe by eval.
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
  static bool hpReciprocalMode(GIAC_CONTEXT){
    return contextptr && !contextptr->previous && contextptr->globalcontextptr==contextptr &&
      contextptr->tabptr && approx_mode(contextptr) && autosimplify(contextptr)=="regroup" &&
      !step_infolevel(contextptr) && !complex_mode(contextptr) && !complex_variables(contextptr) &&
      !python_compat(contextptr) && !xcas_mode(contextptr) && !calc_mode(contextptr) &&
      (angle_degree(contextptr) || angle_radian(contextptr)) &&
      (!integer_format(contextptr) || integer_format(contextptr)==10) &&
      (!contextptr->quoted_global_vars || contextptr->quoted_global_vars->empty());
  }

  // Integer prefixes are common, including a,b at either side of
  // a decimal half cell. The proof checks the actual Giac storage grid,
  // not a binary64 value whose low bits would later be overwritten.
  static bool hpPackedPrefix(unsigned n,bool square,bool negative,gen &out){
    if (!hp_reciprocal::strict() || hpSqrtSumStopped()) return false;
    unsigned whole;hp39prefix::Q r;double v;
    if (!hp39prefix::fixed(n,square,whole,r) || !hp39prefix::pack(whole,r,v)) return false;
    if (negative) v=-v;
    const gen packed(v);
    if (packed._DOUBLE_val!=v) return false;
    out=hpSqrtSumStopped()?undef:packed;
    return true;
  }
  static bool hpStoredReciprocal(const hp_reciprocal::Box &b,bool negative,gen &out){
    const double v=.5*(b.lo+b.hi);
    const gen packed(negative?-v:v);
    if (!hp_reciprocal::stable(b,negative?-packed._DOUBLE_val:packed._DOUBLE_val)) return false;
    out=hpSqrtSumStopped()?undef:packed;
    return true;
  }

  // Called only for a literal top-level DEC request: never turn an exact
  // intermediate into a floating argument of numer, denom, assignment etc.
  bool hp39DecHarmonic(const gen &call,gen &out,GIAC_CONTEXT){
    const bool psi=call.is_symb_of_sommet(at_Psi);
    if ((!psi && !call.is_symb_of_sommet(at_harmonic)) || !hpReciprocalMode(contextptr))
      return false;
    const gen &arg=call._SYMBptr->feuille;
    int n=0,e=1;
    if (arg.type==_INT_ && !arg.subtype) n=arg.val;
    else {
      const gen *pair=&arg;
      if (psi){
        if (!arg.is_symb_of_sommet(at_division)) return false;
        pair=&arg._SYMBptr->feuille;
      }
      if (pair->type!=_VECT || pair->subtype!=_SEQ__VECT ||
          pair->_VECTptr->size()!=2) return false;
      const gen &a=pair->_VECTptr->front(),&b=pair->_VECTptr->back();
      if (a.type!=_INT_ || a.subtype || b.type!=_INT_ || b.subtype) return false;
      n=psi?a.val:b.val;e=psi?b.val:a.val;
    }
    hp_reciprocal::Box box(0);
    if (psi){
      if (n<96 || e<=0 || e>12 || !hp_reciprocal::psi(n,e,box)) return false;
    } else {
      if (n<128 || n>=10000000 || (e!=1 && e!=2)) return false;
      return hpPackedPrefix(unsigned(n),e==2,false,out);
    }
    return hpStoredReciprocal(box,false,out);
  }

  // Only index powers previously evaluated by the bounded DEC stream.
  static bool hpDecReciprocal(const gen &x,int e,int lo,int hi,longlong count,
                              gen &out,GIAC_CONTEXT){
    if ((e!=1 && e!=2) || count<128 || count>10000 || (lo<=0 && hi>=0) ||
        !hpReciprocalMode(contextptr)) return false;
    const auto saved=contextptr->tabptr->find(x._IDNTptr->id_name);
    if (saved!=contextptr->tabptr->end() &&
        !(saved->second.type==_INT_ && !saved->second.subtype) &&
        !(saved->second.type==_DOUBLE_ && std::isfinite(saved->second._DOUBLE_val)))
      return false;
    hp_reciprocal::Box box(0);
    const unsigned first=hi<0 ? unsigned(-longlong(hi)) : unsigned(lo);
    const bool negative=hi<0 && e==1;
    if (first==1) return hpPackedPrefix(unsigned(count),e==2,negative,out);
    if (!hp_reciprocal::enclose(first,1,unsigned(count),e==2,box,hpSqrtSumStopped))
      return false;
    return hpStoredReciprocal(box,negative,out);
  }
#endif
  bool hpDecExpressionSum(const gen &args,gen &out,GIAC_CONTEXT){
#if defined(__FAST_MATH__)
    return false;
#endif
    if (!std::numeric_limits<double>::is_iec559 ||
        std::numeric_limits<double>::digits!=53 || args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=4)
      return false;
    const vecteur &v=*args._VECTptr;
    const gen &f=v[0],&x=v[1];
    int lo,hi;
    if (f.type!=_SYMB || !hpSumLetter(x) || !hpBound(v[2],lo) || !hpBound(v[3],hi))
      return false;
    const longlong count=longlong(hi)-lo+1;
    // Preserve the existing closed forms and audited special streams.
    if (f.is_symb_of_sommet(at_sin) || f.is_symb_of_sommet(at_cos)) return false;
    const gen &a=f._SYMBptr->feuille;
    if (f.is_symb_of_sommet(at_sqrt) && a.type==_IDNT && a==x) return false;
    const int p=hpIndexPower(f,x);
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
    if (p==-1 || p==-2) return hpDecReciprocal(x,-p,lo,hi,count,out,contextptr);
#endif
    if (p) return false;
    if (f.is_symb_of_sommet(at_division) && a.type==_VECT && a._VECTptr->size()==2){
      const gen &num=a._VECTptr->front();
      if (num.type==_INT_ && !num.subtype && num.val==1){
        const int q=hpIndexPower(a._VECTptr->back(),x);
        if (q==1 || q==2){
#if defined(HP39) && defined(USE_GMP_REPLACEMENTS) && defined(MP_28BIT)
          return hpDecReciprocal(x,q,lo,hi,count,out,contextptr);
#else
          return false;
#endif
        }
      }
    }
    const bool logBase10=f.is_symb_of_sommet(at_log10);
    const bool logarithm=logBase10 || f.is_symb_of_sommet(at_ln);
    if (count<32 || (count>10000 && !logarithm) || !contextptr || contextptr->previous ||
        contextptr->globalcontextptr!=contextptr || !contextptr->tabptr || !approx_mode(contextptr) ||
        autosimplify(contextptr)!="regroup" || step_infolevel(contextptr) ||
        complex_mode(contextptr) || complex_variables(contextptr) ||
        python_compat(contextptr) || xcas_mode(contextptr) || calc_mode(contextptr) ||
        (!angle_degree(contextptr) && !angle_radian(contextptr)) ||
        (integer_format(contextptr) && integer_format(contextptr)!=10) ||
        (contextptr->quoted_global_vars && !contextptr->quoted_global_vars->empty()))
      return false;
    // A scalar assignment is shadowed by sum's formal index. Leave
    // assumptions, indirect and non-scalar bindings entirely to Giac.
    const auto saved=contextptr->tabptr->find(x._IDNTptr->id_name);
    if (saved!=contextptr->tabptr->end() &&
        !(saved->second.type==_INT_ && !saved->second.subtype) &&
        !(saved->second.type==_DOUBLE_ && std::isfinite(saved->second._DOUBLE_val)))
      return false;
    hp_dec_stream::Plan plan;
    if (!plan.read(f,x,hp_dec_stream::MaxDepth) || plan.stack!=1 ||
        !plan.nonlinear || !plan.variables) return false;
    if (logarithm && count>=256){
      int k=1;
      gen shift(0);
      if (((a.type==_IDNT && a==x) || hpTrigAffinePhase(a,x,k,shift)) &&
          shift.type==_INT_ && !shift.subtype){
        hp_log_sum::Box enclosure(0);
        if (hp_log_sum::enclose(lo,hi,k,shift.val,logBase10,enclosure,hpSqrtSumStopped)){
          const gen packed((enclosure.lo+enclosure.hi)*.5);
          if (hp_log_sum::stable(enclosure,packed._DOUBLE_val)){
            out=hpSqrtSumStopped()?undef:packed;
            return true;
          }
        }
        if (hpSqrtSumStopped()){ out=undef; return true; }
      }
    }
    if (count>10000 || count*plan.weight>240000) return false;
    return hp_dec_stream::sum(plan,lo,hi,angle_degree(contextptr),out);
  }

  // Prove the summand stays zero for every integer the trimming loop
  // will visit. This says nothing about the original sum on a reversed
  // interval, so never turn it into a numeric zero.
  static bool hpZeroFactor(const gen &f,const gen &x,int n,bool up,GIAC_CONTEXT){
    const bool sine=f.is_symb_of_sommet(at_sin);
    if (!sine && !f.is_symb_of_sommet(at_pow)) return false;
    const gen &arg=f._SYMBptr->feuille;
    if (sine && (!angle_radian(contextptr) || !simplify_sincosexp_pi || !arg.is_symb_of_sommet(at_prod))) return false;
    const gen &pair=sine ? arg._SYMBptr->feuille : arg;
    if (pair.type!=_VECT || pair.subtype!=_SEQ__VECT || pair._VECTptr->size()!=2) return false;
    const gen &a=pair._VECTptr->front(),&b=pair._VECTptr->back();
    if (sine)
      return (a==cst_pi && b==x) || (a==x && b==cst_pi);
    if (!hp_radical::integer(a) || a.val) return false;
    return up ? (n>0 && b==x) :
           (n<0 && b.is_symb_of_sommet(at_neg) && b._SYMBptr->feuille==x);
  }

  // Only after observing an actual leading/trailing zero. The opposite
  // endpoint is fixed: integer stepping cannot equal a symbolic tree or
  // a non-integral literal, nor can a reversed pair ever meet. Don't cap
  // arbitrary runs: floor(n/100) legitimately starts with ninety-nine zeros.
  static __attribute__((noinline)) bool hpStalledZero(const vecteur &v,bool up,GIAC_CONTEXT){
    const gen &here=v[up ? 2 : 3], &other=v[up ? 3 : 2], &f=v[0], &x=v[1];
    // sum quotes the body in both modes. Still require exact integer
    // steps and an exact zero, never a numeric near-zero.
    if (!hp_radical::integer(here) || !hpSumLetter(x)) return false;
    if (hp_radical::integer(other)){
      if (up ? here.val<=other.val : here.val>=other.val) return false;
    } else if (other.type==_DOUBLE_){
      const double d=other._DOUBLE_val;
      if (!(d>-1e6 && d<1e6) || int(d)==d) return false;
    } else if (other.type==_FRAC){
      const gen &a=other._FRACptr->num,&b=other._FRACptr->den;
      if (!hp_radical::integer(a) || !hp_radical::integer(b) || b.val<=1 || !(a.val%b.val)) return false;
    } else if (other.type!=_IDNT && other.type!=_SYMB) return false;
    if (hpZeroFactor(f,x,here.val,up,contextptr)) return true;
    if (!f.is_symb_of_sommet(at_prod)) return false;
    const gen &args=f._SYMBptr->feuille;
    if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=2) return false;
    const vecteur &a=*args._VECTptr;
    const int i=hpZeroFactor(a[0],x,here.val,up,contextptr) ? 0 : 1;
    if (i && !hpZeroFactor(a[1],x,here.val,up,contextptr)) return false;
    hpSumPoly poly;
    unsigned budget=12;
    return poly.read(a[1-i],x,4,budget);
  }

  // A quoted ans() does not contain the formal index. Reflecting a
  // nonpositive interval by x -> -x before reading history therefore
  // silently sums f(+j). Expose just one read-only history value when
  // both it and the surrounding expression are pure arithmetic in x.
  // Never evaluate a call, store, index expression or another binding.
  struct hpSignedHistory {
    const gen *use,*value;
    unsigned left;
    bool depends,powers;
    hpSignedHistory():use(0),value(0),left(96),depends(false),powers(false){}

    bool read(const gen &g,const gen &x,unsigned depth,bool prior,GIAC_CONTEXT){
      if (!depth || !left || ctrl_c || interrupted) return false;
      --left;
      if (g.type==_IDNT){
        if (g.subtype || g!=x) return false;
        if (prior) depends=true;
        return true;
      }
      if (hp_radical::integer(g)) return true;
      if (g.type==_DOUBLE_) return std::isfinite(g._DOUBLE_val);
      if (g.type==_FRAC)
        return hp_radical::integer(g._FRACptr->num) && hp_radical::integer(g._FRACptr->den);
      if (g.type==_VECT){
        // regroup marks a sorted argument list, e.g. the + in n+1.
        if ((g.subtype && g.subtype!=_SEQ__VECT && g.subtype!=_SORTED__VECT) ||
            g._VECTptr->empty()) return false;
        for (const gen &t:*g._VECTptr)
          if (!read(t,x,depth-1,prior,contextptr)) return false;
        return true;
      }
      if (g.type!=_SYMB) return false;
      const gen &a=g._SYMBptr->feuille;
      if (g.is_symb_of_sommet(at_ans) || g.is_symb_of_sommet(at_at)){
        if (prior) return false;
        const vecteur &history=history_out(contextptr);
        if (history.empty()) return false;
        const gen *call=&g;
        value=&history.back();
        if (g.is_symb_of_sommet(at_at)){
          if (a.type!=_VECT || a._VECTptr->size()!=2 || array_start(contextptr)!=0 ||
              value->type!=_VECT || value->subtype) return false;
          const gen &i=a._VECTptr->back();
          if (!hp_radical::integer(i) || i.val<0 || unsigned(i.val)>=value->_VECTptr->size())
            return false;
          call=&a._VECTptr->front();
          value=&(*value->_VECTptr)[i.val];
        }
        if (!call->is_symb_of_sommet(at_ans)) return false;
        const gen &args=call->_SYMBptr->feuille;
        if (args.type!=_VECT || !args._VECTptr->empty()) return false;
        if (value->type==_VECT && value->subtype) return false;
        if (use && *use!=g) return false;
        use=&g;
        return read(*value,x,depth-1,true,contextptr);
      }
      // Leave a demonstrably even use of the index untouched. It
      // cannot be the reason a reflection needs its sign corrected.
      if (prior && g.is_symb_of_sommet(at_cos) && a.type==_IDNT && a==x)
        return true;
      if (g.is_symb_of_sommet(at_pow)){
        if (a.type!=_VECT || a._VECTptr->size()!=2) return false;
        const gen &p=a._VECTptr->back();
        if ((p.type==_IDNT && p==x) ||
            (p.is_symb_of_sommet(at_neg) && p._SYMBptr->feuille==x)) powers=true;
        else if (p.is_symb_of_sommet(at_plus)){
          // Only a small integer shift of the index, not nested powers.
          const gen &v=p._SYMBptr->feuille;
          if (v.type!=_VECT || v._VECTptr->size()!=2) return false;
          const gen &k=v._VECTptr->front(),&c=v._VECTptr->back();
          if (k.type!=_IDNT || k!=x || !hp_radical::integer(c) || absint(c.val)>12)
            return false;
          powers=true;
        } else if (hp_radical::integer(p)){
          if (prior && !(p.val&1) && a._VECTptr->front().type==_IDNT &&
              a._VECTptr->front()==x) return true;
          if (p.val< -12 || p.val>12) return false;
        } else if (p.type!=_FRAC || !hp_radical::integer(p._FRACptr->num) ||
                   !hp_radical::integer(p._FRACptr->den) ||
                   absint(p._FRACptr->num.val)>12 || p._FRACptr->den.val>12)
          return false;
      }
      if (g.is_symb_of_sommet(at_exp)){
        // A small decimal base may be stored as exp(c*n), with a
        // complex coefficient for a negative base. Keep that exact AST
        // for Giac; do not recover or round the original base.
        if (a.type!=_IDNT || a!=x){
          if (!a.is_symb_of_sommet(at_prod)) return false;
          const gen &v=a._SYMBptr->feuille;
          if (v.type!=_VECT || v._VECTptr->size()!=2) return false;
          const gen &c=v._VECTptr->front(),&k=v._VECTptr->back();
          if (k.type!=_IDNT || k!=x) return false;
          const gen *terms=c.type==_CPLX ? c._CPLXptr : &c;
          for (int j=0;j<(c.type==_CPLX ? 2 : 1);++j){
            const gen &t=terms[j];
            if (hp_radical::integer(t) ? absint(t.val)>16 :
                t.type!=_DOUBLE_ || !(std::fabs(t._DOUBLE_val)<=16)) return false;
          }
        }
        powers=true;
        if (prior) depends=true;
        return true;
      }
      if (!g.is_symb_of_sommet(at_plus) && !g.is_symb_of_sommet(at_neg) &&
          !g.is_symb_of_sommet(at_prod) && !g.is_symb_of_sommet(at_division) &&
          !g.is_symb_of_sommet(at_inv) && !g.is_symb_of_sommet(at_pow) &&
          !g.is_symb_of_sommet(at_sqrt) && !g.is_symb_of_sommet(at_sin) &&
          !g.is_symb_of_sommet(at_cos) && !g.is_symb_of_sommet(at_ln)) return false;
      return read(a,x,depth-1,prior,contextptr);
    }
  };

  static __attribute__((noinline)) bool hpSignedGeometric(const gen &f,const gen &x,
                                                           int lo,int hi,bool numeric,gen &out,GIAC_CONTEXT){
    hp_series work;
    return work.sum(f,x,lo,gen(hi),out,contextptr,numeric);
  }

  // Called precisely at reflection, after pole, ceiling/floor, empty
  // and reversed-interval handling. Literal and unproved bodies stay put.
  static bool hpSignedBody(vecteur &v,bool numeric,gen &out,GIAC_CONTEXT){
    if (v[0].type!=_SYMB || !hpSumLetter(v[1]) || !contextptr || contextptr->previous)
      return false;
    hpSignedHistory h;
    const bool match=h.read(v[0],v[1],20,false,contextptr) && h.depends;
    if (ctrl_c || interrupted){ out=undef; return true; }
    if (!match) return false;
    int lo,hi;
    if (!hpBound(v[2],lo) || !hpBound(v[3],hi) || lo>=0 || hi>0 || hi<lo){
      out=gendimerr("sum: signed bounds");
      return true;
    }
    v[0]=h.use==&v[0] ? *h.value : quotesubst(v[0],*h.use,*h.value,contextptr);
    gen saved;
    const bool wrap=v[0].type==_VECT && !v[0].subtype && v[0]._VECTptr->size()==1;
    if (wrap){
      saved=v[0];
      v[0]=saved._VECTptr->front();
    }
    if (hpSignedGeometric(v[0],v[1],lo,hi,numeric,out,contextptr) ||
        hpFiniteSum(v,out,contextptr)){
      if (numeric && out.type!=_DOUBLE_ && !is_undef(out)) out=evalf(out,1,contextptr);
      if (wrap && !is_undef(out)) out=makevecteur(out);
      // Calc discards history for oversized trees. Report a bounded
      // failure first, retaining the last usable answer instead.
      if (taille(out,256)>256) out=gendimerr("sum: result too large");
      return true;
    }
    if (ctrl_c || interrupted){ out=undef; return true; }
    if (wrap) v[0]=saved;
    // The original literal reflection is suitable for small inputs.
    // Do not hand long negative power series to general simplification.
    if (h.powers ? lo>=-8 : longlong(hi)-lo<32) return false;
    out=gendimerr("sum: smaller signed range");
    return true;
  }
#endif

  gen _sum(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type==_VECT && args.subtype!=_SEQ__VECT)
      return prodsum(args.eval(eval_level(contextptr),contextptr),false);
    if ( (args.type!=_VECT) || (args._VECTptr->size()<2) )
      return prodsum(args.eval(eval_level(contextptr),contextptr),false);
    vecteur v(*args._VECTptr);
    if (v.size()>1 && v[1].is_symb_of_sommet(at_unquote))
      v[1]=eval(v[1],1,contextptr);
    maple_sum_product_unquote(v,contextptr);
    int s=int(v.size());
#ifdef HP39
    if (s==4){
      gen result;
      if (hpWideTrigSum(v,result,contextptr) || hpAffineTrigSum(v,result,contextptr) ||
          hpFiniteSum(v,result,contextptr)) return result;
    }
#endif
    if (is_zero(ratnormal(v[0],contextptr)))
      return 0;
    if (!adjust_int_sum_arg(v,s))
      return gensizeerr(contextptr);
    if (v[1].type==_INT_){
      v[0]=eval(v[0],eval_level(contextptr),contextptr);
      return prodsum(v,false);
    }
    if (s==5)
      return seqprod(gen(v,_SEQ__VECT),2,contextptr);
    if (s==4) {
      if (v[1]==cst_i)
	return gensizeerr(gettext("i=sqrt(-1), please use a valid identifier name"));
#ifdef HP39
      gen reverseBoundary;
      if (hpDecReverseBoundary(v,reverseBoundary,contextptr)) return reverseBoundary;
#endif
      gen af=evalf_double(v[2],1,contextptr),bf=evalf_double(v[3],1,contextptr);
      if (v[1].type==_IDNT && (is_inf(af) || af.type==_DOUBLE_) && (is_inf(bf) || bf.type==_DOUBLE_)){
	vecteur w;
#if !defined FXCG && !defined NSPIRE
	my_ostream * ptr=logptr(contextptr);
	logptr(0,contextptr);
#endif
#ifdef NO_STDEXCEPT
	gen v0=eval(v[0],1,contextptr);
	if (is_undef(v0)) 
	  v0=v[0];
	if (!has_num_coeff(v0))
	  w=protect_find_singularities(v0,*v[1]._IDNTptr,0,contextptr);
#else
	  gen v0=v[0];
	try {
#ifndef EMCC
	  v0=eval(v[0],1,contextptr);
#endif
	  if (!has_num_coeff(v0))
	    w=protect_find_singularities(v0,*v[1]._IDNTptr,0,contextptr);
	} catch (std::runtime_error & e){
	  last_evaled_argptr(contextptr)=NULL;
	  v0=v[0];
	}
#endif
#if !defined FXCG && !defined NSPIRE
	logptr(ptr,contextptr);
#endif
	for (unsigned i=0;i<w.size();++i){
	  if (is_integer(w[i]) && is_greater((v[3]-w[i])*(w[i]-v[2]),0,contextptr)) {
	    gen v0w=limit(v0,*v[1]._IDNTptr,w[i],0,contextptr);// gen v0w=subst(v0,v[1],w[i],false,contextptr);
	    if (is_undef(v0w) || is_inf(v0w))
	      return gensizeerr("Pole at "+w[i].print(contextptr));
	  }
	}
      }
      // test must be done twice for example for sum(sin(k),k,1,0)
      if (is_zero(v[2]-v[3]-1))
	return zero;
      bool numeval=(!is_integer(v[2]) && v[2].type!=_FRAC) || (!is_integer(v[3]) && v[3].type!=_FRAC) || approx_mode(contextptr);
      if (is_integral(v[2])){
	while (!ctrl_c && !interrupted && is_exactly_zero(subst(v[0],v[1],v[2],false,contextptr))){
	  if (v[2]==v[3])
	    return 0;
#ifdef HP39
          if (hpStalledZero(v,true,contextptr)) return undeferr("sum: zero scan stalled");
#endif
	  v[2]+=1;
	}
      }
      else {
	gen tmp;
	if (has_evalf(v[2],tmp,1,contextptr))
	    v[2]=_ceil(v[2],contextptr);
      }
      if (is_integral(v[3])){
	while (!ctrl_c && !interrupted && is_exactly_zero(subst(v[0],v[1],v[3],false,contextptr))){
	  if (v[2]==v[3])
	    return 0;
#ifdef HP39
          if (hpStalledZero(v,false,contextptr)) return undeferr("sum: zero scan stalled");
#endif
	  v[3]-=1;
	}
      }
      else {
	gen tmp;
	if (has_evalf(v[3],tmp,1,contextptr))
	    v[3]=_floor(v[3],contextptr);
      }
      if (ctrl_c || interrupted) return undef;
      if (is_zero(v[2]-v[3]-1))
	return zero;
      if (is_positive(v[2]-v[3]-1,contextptr))
	return -_sum(gen(makevecteur(v[0],v[1],v[3]+(numeval?gen(1.0):plus_one),v[2]-1),_SEQ__VECT),contextptr);
      if (is_strictly_positive(-v[2],contextptr) && is_positive(-v[3],contextptr)){
#ifdef HP39
        gen signedResult;
        if (hpSignedBody(v,numeval,signedResult,contextptr)) return signedResult;
#endif
	gen tmp=quotesubst(v[0],v[1],-v[1],contextptr);
	return _sum(gen(makevecteur(tmp,v[1],-v[3],(numeval?evalf_double(-v[2],1,contextptr):-v[2])),args.subtype),contextptr);
      }
      if (v[2].type==_INT_ && v[3].type==_INT_ && shortSumSpan(v[2].val,v[3].val,max_sum_add(contextptr))){
	gen res=seqprod(v,2,contextptr);
	return (numeval || has_num_coeff(res))?evalf(res,1,contextptr):ratnormal(res,contextptr);
      }
    } // end if s==4
    const_iterateur it=v.begin(),itend=v.end();
    gen f=*it;
    ++it;
    gen x=*it;
    if (x.type==_IDNT){ 
      // quote x for evaluation of f
      if (contextptr && contextptr->quoted_global_vars){
	contextptr->quoted_global_vars->push_back(x);
	f=eval(f,eval_level(contextptr),contextptr);
	contextptr->quoted_global_vars->pop_back();
      }
      else {
	if (it->_IDNTptr->quoted){
	  int savequote=*it->_IDNTptr->quoted;
	  *it->_IDNTptr->quoted=1;
	  f=eval(f,eval_level(contextptr),contextptr);    
	  *it->_IDNTptr->quoted=savequote;
	}
	else
	  f=eval(f,eval_level(contextptr),contextptr);    
      }
    }
    ++it;
    if (it==itend){
      gen rem,res;
      res=sum(f,x,rem,contextptr);
      if (is_zero(rem))
	return res;
      else
	return res+symbolic(at_sum,makesequence(rem,x));
    }
    gen a=*it;
    ++it;
    if (it==itend)
      return prodsum(gen(v).eval(eval_level(contextptr),contextptr),false);
    gen b=*it;
    ++it;
    if ( (x.type!=_IDNT) )
      return prodsum(gen(v).eval(eval_level(contextptr),contextptr),false);
    return sum(f,x,a,b,contextptr);
  }

  static const char _somme_s []="somme";
  static define_unary_function_eval_quoted (__somme,&_sum,_somme_s);
  define_unary_function_ptr5( at_somme ,alias_at_somme,&__somme,_QUOTE_ARGUMENTS,true);

  // innert form
  gen _Sum(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    return symbolic(at_sum,args);
  }  
  static const char _Sum_s []="Sum";
  static define_unary_function_eval_quoted (__Sum,&_Sum,_Sum_s);
  define_unary_function_ptr5( at_Sum ,alias_at_Sum,&__Sum,_QUOTE_ARGUMENTS,true);

  void fourier_assume(const gen &n,GIAC_CONTEXT){
    if (n.type==_IDNT && eval(n,1,contextptr)==n){
#ifndef HP39 /* HP39_PRUNED_WARN */
      *logptr(contextptr) << "Running assume(" << n << ",integer)" << '\n';
#else
      (void)0;
#endif
      sto(gen(makevecteur(change_subtype(2,1)),_ASSUME__VECT),n,contextptr);
    }
  }

  gen _wz_certificate(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    gen F,dF,G,n(n__IDNT_e),k(k__IDNT_e);
    if (args.type==_VECT){
      int s=args._VECTptr->size();
      const vecteur & v=*args._VECTptr;
      if (s==0 || s>4) return gensizeerr(contextptr);
      if (s==1) F=v[0];
      if (s==2) F=v[0]/v[1];
      if (s==3){ F=v[0]; n=v[1]; k=v[2]; }
      if (s==4){ F=v[0]/v[1]; n=v[2]; k=v[3]; }
    }
    else
      F=args;
    fourier_assume(n,contextptr);
    fourier_assume(k,contextptr);
    dF=simplify(subst(F,n,n+1,false,contextptr)-F,contextptr);
    G=_sum(makesequence(dF,k),contextptr);
    if (lop(G,at_sum).empty()){
      gen R=G/subst(F,k,k-1,false,contextptr);
      R=_eval(simplify(R,contextptr),contextptr);
      return _factor(R,contextptr);
    }
    return 0;
  }  
  static const char _wz_certificate_s []="wz_certificate";
  static define_unary_function_eval_quoted (__wz_certificate,&_wz_certificate,_wz_certificate_s);
  define_unary_function_ptr5( at_wz_certificate ,alias_at_wz_certificate,&__wz_certificate,0,true);

  // sum does also what maple add does
  /*
  gen _add(const gen & args,GIAC_CONTEXT) {
  if ( args.type==_STRNG && args.subtype==-1) return  args;
    int & elevel =eval_level(contextptr);
    int el=elevel;
    elevel=1;
    gen res;
    try {
      res=_sum(args,contextptr);
    }
    catch (std::runtime_error & e){
		  last_evaled_argptr(contextptr)=NULL;
      elevel=el;
      throw(e);
    }
    elevel=el;
    return res;
  } 
  */ 
  static const char _add_s []="add";
  static define_unary_function_eval_quoted (__add,&_sum //&_add
			    ,_add_s);
  define_unary_function_ptr5( at_add ,alias_at_add,&__add,_QUOTE_ARGUMENTS,true);

  gen bernoulli(const gen & x){
    if (x.type==_VECT && x._VECTptr->size()==2){
      gen a=x._VECTptr->front(),y=x._VECTptr->back();
      if (a.type!=_INT_)
	return gensizeerr(gettext("bernoulli"));
      bool all=a.val<0;
      int n=absint(a.val);
      if (n==0)
	return plus_one;
      if (n==1)
	return y+minus_one_half;
      gen bi=bernoulli(-n);
      if (bi.type!=_VECT)
	return gensizeerr(gettext("bernoulli"));
      vecteur biv=*bi._VECTptr;
      if (biv.size()<=n)
	biv.push_back(0);
      // bernoulli polynomials B_n=n*int(B_n-1)+bi[n]
      vecteur allv;
      vecteur cur(1,1);
      if (all)
	allv.push_back((y.type==_VECT?cur:plus_one));
      for (int i=1;i<=n;++i){
	cur=multvecteur(i,integrate(cur,1));
	cur.insert(cur.begin(),biv[i]);
	if (all){
	  vecteur tmp(cur);
	  reverse(tmp.begin(),tmp.end());
	  if (y.type==_VECT)
	    allv.push_back(tmp);
	  else
	    allv.push_back(symb_horner(tmp,y));
	}
      }
      reverse(cur.begin(),cur.end());
      return all?allv:(y.type==_VECT?cur:symb_horner(cur,y));
    }
    if (x.type!=_INT_)
      return gensizeerr(gettext("bernoulli"));
    bool all=x.val<0;
    int n=absint(x.val);
    if (!n)
      return plus_one;
    if (n==1)
      return all?vecteur(1,minus_one_half):minus_one_half;
    if (n%2){
      if (!all)
	return zero;
      --n;
    }
    if (!all){
      if (n==2)
	return inv(6,context0);
      if (0)
	return bernoulli_rat(n);
#if defined HAVE_LIBBERNMM && !defined BF2GMP_H
      if (n>=
#ifdef HAVE_LIBPARI
	  1e5
#else
	  0
#endif
	  ){
	mpq_t resq;
	mpq_init(resq);
	bernmm::bern_rat(resq,x.val,threads);
	mpz_t num,den;
	mpz_init(num); mpz_init(den);
	mpq_get_num(num,resq);
	mpq_get_den(den,resq);
	mpq_clear(resq);
	gen numer(num),denom(den);
	mpz_clear(num); mpz_clear(den);
	return numer/denom;
      }
#endif
#ifdef HAVE_LIBPARI
      return _pari(makesequence(string2gen("bernfrac",false),n),context0);
#endif
      return bernoulli_rat(n);
    }
    gen a(plus_one);
    gen b(rdiv(1-n,plus_two,context0));
    vecteur bi(makevecteur(plus_one,minus_one_half));
    int i=2;
    for (; i< n-1; i+=2){
      // compute bernoulli(i)
      gen A=1;
      gen B=gen(1-i)/2;
      for (int j=2; j<i-1;j+=2){
	A=iquo( A*gen(i+3-j)*gen(i+2-j),(j-1)*j);
	B=B+A* bi[j];
      }
      bi.push_back(-B/gen(i+1));
      bi.push_back(0);
      a=iquo( (a*gen(n+3-i)*gen(n+2-i)),((i-1)*i));
      b=b+a* bi[i];
    }
    if (all){
      bi.push_back(rdiv(-b,n+1,context0));
      return bi;
    }
    return rdiv(-b,n+1,context0);
  }
  gen _bernoulli(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type==_VECT && args._VECTptr->size()==2 && args._VECTptr->back().type!=_INT_)
      return bernoulli(args);
    return apply(args,bernoulli);
  }
  static const char _bernoulli_s []="bernoulli";
  static define_unary_function_eval (__bernoulli,&_bernoulli,_bernoulli_s);
  define_unary_function_ptr5( at_bernoulli ,alias_at_bernoulli,&__bernoulli,0,true);

  vecteur double2vecteur(const double * y,int dim){
    vecteur ye;
    ye.reserve(dim);
    for (int i=0;i<dim;++i)
      ye.push_back(y[i]);
    return ye;
  }

#ifdef HAVE_LIBGSL
  struct odesolve_param {
    gen odesolve_t;
    vecteur odesolve_f,odesolve_ft,odesolve_y;
    matrice odesolve_fy;
    gsl_odeiv_system odesolve_system;
    const context * contextptr;
  };

  double m_undef = numeric_limits<double>::infinity();

  static int gsl_odesolve_function(double t, const double y[], double dydt[], void * params){
    odesolve_param * par =(odesolve_param *) params;
#ifndef NO_STDEXCEPT
    try{
#endif
      gen res=subst(par->odesolve_f,par->odesolve_t,t,false,par->contextptr);
      vecteur vtmp=double2vecteur(y,par->odesolve_system.dimension);
      res=subst(res,par->odesolve_y,vtmp,false,par->contextptr);
      res=res.evalf(1,par->contextptr);
      // store result
      if ( (res.type!=_VECT) || (res._VECTptr->size()!=par->odesolve_system.dimension)){
#ifdef NO_STDEXCEPT
	return 1; 
#else
	setsizeerr(par->contextptr);
#endif
      }
      const_iterateur it=res._VECTptr->begin(),itend=res._VECTptr->end();
      for (double * dydt_it=dydt;it!=itend;++it,++dydt_it){
	if (it->type==_DOUBLE_)
	  *dydt_it=it->_DOUBLE_val;
	else {
#ifdef NO_STDEXCEPT
	  return 1; 
#else
	  setsizeerr(par->contextptr);
#endif
	}
      }
#ifndef NO_STDEXCEPT
    }
    catch (std::runtime_error & err){
      CERR << err.what() << '\n';
      int n=par->odesolve_system.dimension,i=0;
      for (double * dydt_it=dydt;i<n;++i,++dydt_it){
	*dydt_it=m_undef;
      }
    }
#endif
    return 0;
  }


  static int gsl_odesolve_jacobian (double t, const double y[], double * dfdy, double dfdt[], void * params){
    // compute
    odesolve_param * par =(odesolve_param *) params;
#ifndef NO_STDEXCEPT
    try {
#endif
      vecteur yv(double2vecteur(y,par->odesolve_system.dimension));
      gen res=subst(par->odesolve_ft,par->odesolve_t,t,false,par->contextptr);
      res=subst(res,par->odesolve_y,yv,false,par->contextptr).evalf(1,par->contextptr);
      // store result
      if ( (res.type!=_VECT) || (res._VECTptr->size()!=par->odesolve_system.dimension)){
#ifdef NO_STDEXCEPT
	return 1; 
#else
	setsizeerr(par->contextptr);
#endif
      }
      const_iterateur it=res._VECTptr->begin(),itend=res._VECTptr->end();
      for (double * dfdt_it=dfdt;it!=itend;++it,++dfdt_it){
	if (it->type==_DOUBLE_)
	  *dfdt_it=it->_DOUBLE_val;
	else {
#ifdef NO_STDEXCEPT
	  return 1; 
#else
	  setsizeerr(par->contextptr);
#endif
	}
      }
      res=subst(par->odesolve_fy,par->odesolve_t,t,false,par->contextptr);
      res=subst(res,par->odesolve_y,yv,false,par->contextptr).evalf(1,par->contextptr);
      // store result
      if ( (res.type!=_VECT) || (res._VECTptr->size()!=par->odesolve_system.dimension)){
#ifdef NO_STDEXCEPT
	return 1; 
#else
	setsizeerr(par->contextptr);
#endif
      }
      it=res._VECTptr->begin();
      itend=res._VECTptr->end();
      for (double * dfdy_it=dfdy;it!=itend;++it){
	if (it->type!=_VECT){
#ifdef NO_STDEXCEPT
	  return 1; 
#else
	  setsizeerr(par->contextptr);
#endif
      }
	const_iterateur jt=it->_VECTptr->begin(),jtend=it->_VECTptr->end();
	for (;jt!=jtend;++jt,++dfdy_it){
	  if (jt->type==_DOUBLE_)
	    *dfdy_it=it->_DOUBLE_val;
	  else {
#ifdef NO_STDEXCEPT
	    return 1; 
#else
	    setsizeerr(par->contextptr);
#endif
	  }
	}
      }    
#ifndef NO_STDEXCEPT
    }
    catch (std::runtime_error & err){
      CERR << err.what() << '\n';
      int n=par->odesolve_system.dimension,i=0;
      for (double * dydt_it=dfdt;i<n;++i,++dydt_it){
	*dydt_it=m_undef;
      }
      i=0;
      for (double * dydt_it=dfdy;i<n;++i,++dydt_it){
	*dydt_it=m_undef;
      }
    }
#endif
    return 0;
  }
#endif // HAVE_LIBGSL

  double rk_error(const vecteur & v,const vecteur & w_final,const vecteur & w_init,GIAC_CONTEXT){
    double err=0,derr;
    unsigned dim=unsigned(v.size());
    for (unsigned i=0;i<dim;++i){
      gen wf=w_final[i],wi=w_init[i];
      double wfa=abs(wf,contextptr)._DOUBLE_val; 
      double wia=abs(wi,contextptr)._DOUBLE_val;
      double sci=1+((wfa<wia)?wia:wfa);
      derr = abs(wf-v[i],contextptr)._DOUBLE_val/sci;
      derr *= derr;
      err += derr;
    }
    err = std::sqrt(err/dim);
    return err;
  }

  // solve dy/dt=f(t,y) with initial value y(t0)=y0 to final value t1
  // returns by default y[t1] or a vector of [t,y[t]]
  // if return_curve is true stop as soon as y is outside ymin,ymax
  // f is eitheir a prog (t,y) -> f(t,y) or a _VECT [f(t,y) t y]
  gen odesolve(const gen & t0orig,const gen & t1orig,const gen & f,const gen & y0orig,double tstep,bool return_curve,double * ymin,double * ymax,int maxstep,GIAC_CONTEXT){
    bool iscomplex=false; 
    // switch to false if GSL is installed or true to force using giac code for real ode
    gen t0_e=evalf_double(t0orig.evalf(1,contextptr),1,contextptr);
    gen t1_e=evalf_double(t1orig.evalf(1,contextptr),1,contextptr);
    // Now accept t0 and t1 complex!
    if ( (t0_e.type!=_DOUBLE_ && t0_e.type!=_CPLX)|| (t1_e.type!=_DOUBLE_ && t1_e.type!=_CPLX))
      return gensizeerr(contextptr);
    gen y0=evalf_double(y0orig.evalf(1,contextptr),1,contextptr);
    if (y0.type!=_VECT)
      y0=vecteur(1,y0);
    vecteur y0v=*y0._VECTptr;
    int dim=int(y0v.size());
    if (tstep==0){
      if (dim==2)
	tstep=(gnuplot_xmax-gnuplot_xmin)/100;
      else {
	if (return_curve && abs(t1_e,contextptr)._DOUBLE_val>1e300)
	  tstep=abs(t0_e,contextptr)._DOUBLE_val/100;
	else
	  tstep=abs(t1_e-t0_e,contextptr)._DOUBLE_val/100;
      }
    }
    if (tstep>abs(t1_e-t0_e,contextptr)._DOUBLE_val)
      tstep=abs(t1_e-t0_e,contextptr)._DOUBLE_val;
#if 1
    ALLOCA(double, y, dim*sizeof(double));// double * y =(double *)alloca(dim*sizeof(double));
#else
    double * y=new double[dim];
#endif
    for (int i=0;i<dim;i++){
      if (y0v[i].type!=_DOUBLE_ && y0v[i].type!=_CPLX)
	return gensizeerr(contextptr);
      if (y0v[i].type==_DOUBLE_)
	y[i]=y0v[i]._DOUBLE_val;
      else
	iscomplex=true;
    }
    identificateur t_id(" odesolve_t");
    vecteur yv;
    gen tmp;
    if (f.type==_VECT){
      vecteur tmpv(*f._VECTptr);
      if (tmpv.size()!=3)
	return gensizeerr(contextptr);
      tmp=tmpv[0];
      if (tmpv[1].type!=_IDNT)
	return gensizeerr(contextptr);
      t_id=*tmpv[1]._IDNTptr;
      if (tmpv[2].type!=_VECT){
	yv=vecteur(1,tmpv[2]);
      }
      else
	yv=*tmpv[2]._VECTptr;
      if (signed(yv.size())!=dim)
	return gendimerr(contextptr);
    }
    else {
      for (int i=0;i<dim;++i)
	yv.push_back(identificateur(" y"+print_INT_(i)));
      tmp=f(gen(makevecteur(t_id,yv),_SEQ__VECT),contextptr);
    }
    vecteur resv; // contains the curve
    if (return_curve)
      resv.push_back(makevecteur(t0_e,y0v));
#if 0 //def HAVE_LIBGSL
    if (!iscomplex && t0_e.type==_DOUBLE_ && t1_e.type==_DOUBLE_ && is_zero(im(tmp,contextptr))){
      double t0=t0_e._DOUBLE_val;
      double t1=t1_e._DOUBLE_val;
      bool time_reverse=(t1<t0);
      if (time_reverse){
	t0=-t0;
	t1=-t1;
      }
      double t=t0;
      if (time_reverse)
	tmp=-subst(tmp,t_id,-t_id,false,contextptr);
      vecteur odesolve_f;
      if (tmp.type!=_VECT) 
	odesolve_f=vecteur(1,tmp);
      else
	odesolve_f=*tmp._VECTptr;
      if (signed(odesolve_f.size())!=dim)
	return gendimerr(contextptr);
      // N.B.: GSL implementation uses Dormand-Prince method of orders 8/9
      // which is explicit and does not require Jacobian...
      gen diff1=derive(odesolve_f,yv,contextptr),diff2=derive(odesolve_f,t_id,contextptr);
      if (is_undef(diff1) || diff1.type!=_VECT || is_undef(diff2) || diff2.type!=_VECT)
	return diff1+diff2;
      odesolve_param * par=new odesolve_param;
      par->odesolve_t=t_id;
      par->odesolve_y=yv;
      par->contextptr=contextptr;
      par->odesolve_f=odesolve_f;
      par->odesolve_fy=*diff1._VECTptr;
      par->odesolve_ft=*diff2._VECTptr;
      par->odesolve_system.function=gsl_odesolve_function;
      par->odesolve_system.dimension=dim;
      par->odesolve_system.jacobian=gsl_odesolve_jacobian;
      par->odesolve_system.params=par;
      // GSL call
      const gsl_odeiv_step_type * T = gsl_odeiv_step_rk8pd;    
      gsl_odeiv_step * s   = gsl_odeiv_step_alloc (T, dim);
      gsl_odeiv_control * c = gsl_odeiv_control_y_new (1e-7, 1e-7);
      gsl_odeiv_evolve * e = gsl_odeiv_evolve_alloc (dim);
      double h;
      if (return_curve){
	h=fabs(t);
	if (h<1e-4)
	  h=1e-4;
      }
      else
	h=(t1-t)/1e4;
      double oldt=t0;
      bool do_while=true;
      for (int nstep=0;nstep<maxstep && do_while && t<t1;++nstep) {
	if (h>tstep)
	  h=tstep;
	int status = gsl_odeiv_evolve_apply (e, c, s,
					     &par->odesolve_system,
					     &t, t1, &h,
					     y);
	if (status != GSL_SUCCESS)
	  return gensizeerr(gettext("RK8 evolve not successful"));
	if (debug_infolevel>5)
	  CERR << nstep << ":" << t << ",y5=" << double2vecteur(y,dim) << '\n';
	if (return_curve)  {
	  if ( (t-oldt)> tstep/2 || t==t1){
	    oldt=t;
	    if (time_reverse)
	      resv.push_back(makevecteur(-t,double2vecteur(y,dim)));
	    else
	      resv.push_back(makevecteur(t,double2vecteur(y,dim)));
	  }
	  for (int i=0;i<dim;++i){
	    // CERR << y[i] << '\n';
	    if ( ymin && ymax && ( y[i]<ymin[i] || y[i]>ymax[i]) )
	      do_while=false;
	  }
	}
      }
      gsl_odeiv_evolve_free(e);
      gsl_odeiv_control_free(c);
      gsl_odeiv_step_free(s);
      delete par;
      if (return_curve)
	return resv;
      else {
	if (t!=t1)
	  return makevecteur(t,double2vecteur(y,dim));
	return double2vecteur(y,dim);
      }
    }
#endif // HAVE_LIBGSL
    vecteur odesolve_f;
    if (tmp.type!=_VECT) 
      odesolve_f=vecteur(1,tmp);
    else
      odesolve_f=*tmp._VECTptr;
    if (signed(odesolve_f.size())!=dim)
      return gendimerr(contextptr);
    // solve vector ode y'=f(t,y) with respect to time variable t_id in t0..t1
    // f is stored in odesolve_f, symbolic y in yv, initial value in a double array y
    /* Butcher tableau for Dormand/Prince 4/5
       0      |
       1/5    | 1/5
       3/10   | 3/40 	      9/40
       4/5    | 44/45 	      −56/15 	  32/9
       8/9    | 19372/6561  −25360/2187  64448/6561 	−212/729
       1      | 9017/3168    −355/33 	 46732/5247 	49/176 	       −5103/18656
       1      | 35/384 	        0 	  500/1113 	125/192 	−2187/6784 	11/84 
       ===============================================================================	
       RK5    |  35/384 	0 	500/1113 	125/192 	−2187/6784 	11/84 	0
       RK4      5179/57600 	0 	7571/16695 	393/640 	−92097/339200 	187/2100 	1/40
       RK4 is used for computation of the tstep variable 
       RK4 error being estimated by |RK5-RK4|
       Step is determined by the following algorithm 
       (cf. Ernst Hairer http://www.unige.ch/~hairer/poly/chap3.pdf, p.67 in French)
       initialization: use h=tstep
       compute RK5_final and RK4_final, then 
       err=|| RK5-RK4 || = sqrt(1/dim*sum(((RK5[i]-RK4[i])/(1+max(RK5[i]_init,RK5[i]_final)))^2,i=1..dim))
       and hoptimal = 0.9*h*(tolerance/||RK5-RK4||)^(1/5)
       if (err<=hoptimal) then time += h; y_init=RK5_final; h=min(hoptimal,t_final-t_current)
       else h=hoptimal
     */
#ifdef KHICAS
    gen tolerance=epsilon(contextptr)>1e-9?epsilon(contextptr):1e-9;
#else
    gen tolerance=epsilon(contextptr)>1e-12?epsilon(contextptr):1e-12;
#endif
    vecteur yt(dim+1),ytvar(yv);
    for (int i=0;i<dim;++i)
      yt[i]=y0v[i];
    gen t_e(t0_e);
    yt[dim]=t_e;
    vecteur yt1(dim+1);
    ytvar.push_back(t_id);
    bool do_while=true;
    double butcher_c[]={0,0.2,0.3,4./5,8./9,1.,1.};
    double butcher_a[]={1./5,
			3./40,9./40,
			44./45,-56./15,32./9,
			19372./6561,-25360./2187,64448./6561,-212./729,
			9017./3168,-355./33,46732./5247,49./176,-5103./18656,
			35./384,0,500./1113,125./192,-2187./6784,11./84};
    // double butcher_b5[]={35./384,0,500./1113,125./192,-2187./6784,11./84,0};
    double butcher_b4[]={5179./57600,0,7571./16695,393./640,-92097./339200,187./2100,1./40};
    vecteur y_final5(yt.begin(),yt.begin()+dim),y_final4(dim);
    vecteur butcher_k(7);
    for (int i=0;i<7;++i)
      butcher_k[i]=vecteur(dim);
    vecteur firsteval=subst(odesolve_f,ytvar,yt,false,contextptr),lasteval;
    gen direction=t1_e-t0_e;
    double temps_total=abs(direction,contextptr)._DOUBLE_val,temps=0;
    direction=direction/temps_total;
    for (int nstep=0;do_while && nstep<maxstep && temps<temps_total;++nstep) {
      gen dt=tstep*direction;
      // compute next step
      vecteur & bk0=*butcher_k[0]._VECTptr;
      bk0=firsteval;
      if (is_undef(bk0))
	return bk0;
      multvecteur(dt,bk0,bk0);
      int butcher_a_shift=0;
      for (int j=1;j<=6;j++){
	// compute butcher_k[j]
	for (int i=0;i<dim;++i){
	  yt1[i]=yt[i];
	}
	if (dim==1){
	  gen & yt10=yt1[0];
	  for (int k=0;k<j;k++){
	    type_operator_plus_times(butcher_a[butcher_a_shift+k],butcher_k[k]._VECTptr->front(),yt10); 
	  }
	}
	else {
	  for (int k=0;k<j;k++){
	    gen bak=butcher_a[butcher_a_shift+k];
	    const vecteur & bkk=(*butcher_k[k]._VECTptr);
	    for (int i=0;i<dim;++i){
	      type_operator_plus_times(bak,bkk[i],yt1[i]); //yt1[i] += bak*bkk[i];
	    }
	  }
	}
	butcher_a_shift += j;
	yt1[dim]=yt[dim];
	type_operator_plus_times(butcher_c[j],dt,yt1[dim]);
	vecteur & bkj = *butcher_k[j]._VECTptr;
	if (j<6)
	  bkj=subst(odesolve_f,ytvar,yt1,false,contextptr);
	else
	  bkj=lasteval=subst(odesolve_f,ytvar,yt1,false,contextptr);
	if (is_undef(bkj))
	  return bkj;
	multvecteur(dt,bkj,bkj);
      }
      for (int i=0;i<dim;++i){
	y_final5[i]=yt1[i];
	y_final4[i]=yt[i];
      }
      for (int j=0;j<7;++j){
	vecteur & bkj=*butcher_k[j]._VECTptr;
	// gen bb5j=butcher_b5[j];
	gen bb4j=butcher_b4[j];
	for (int i=0;i<dim;i++){
	  // y_final5[i] += bb5j*bkj[i];
	  type_operator_plus_times(bb4j,bkj[i],y_final4[i]);//y_final4[i] += bb4j*bkj[i];
	}
      }
      // accept or reject current step and compute dt
      double err=rk_error(y_final4,y_final5,yt,contextptr);
      gen hopt=err==0?tstep:.9*tstep*pow(tolerance/err,.2,contextptr);
      if (is_undef(hopt))
	break;
      if (debug_infolevel>5)
	CERR << nstep << ":" << t_e << ",y5=" << y_final5 << ",y4=" << y_final4 << " " << tstep << " tstep (optimal)=" << hopt << " err=" << err << '\n';
      if (is_strictly_greater(err,tolerance,contextptr)){
	// reject step
	tstep=hopt._DOUBLE_val;
      }
      else { // accept
	swap(firsteval,lasteval);
	for (int i=0;i<dim;++i)
	  yt[i]=y_final5[i];
	t_e += dt;
	yt[dim]=t_e;
	temps += tstep;
	tstep=abs(t1_e-t_e,contextptr)._DOUBLE_val;
	if (hopt._DOUBLE_val<tstep)
	  tstep=hopt._DOUBLE_val;
	if (return_curve)
	  resv.push_back(makevecteur(t_e,y_final5));
	if (!iscomplex){
	  // check boundaries for y_final5
	  for (int i=0;i<dim;++i){
	    // CERR << y[i] << '\n';
	    if ( ymin && ymax && ( y_final5[i]._DOUBLE_val< ymin[i] || y_final5[i]._DOUBLE_val>ymax[i]) )
	      do_while=false;
	  }
	}
      }
    } // end integration loop
    if (return_curve)
      return resv;
    else {
      if (t_e!=t1_e)
	return makevecteur(t_e,y_final5);
      return y_final5;
    }    
  }
  // note that params is not used

  // standard format is expression,t=t0..t1,vars,init_values
  // also accepted 
  // t0..t1,function,init_values
  // expression,t,vars,init_values,t=tmin..tmax
  // expression,[t,vars],[t0,init_values],t1
  static gen odesolve(const vecteur & w,GIAC_CONTEXT){
    vecteur v(w);
    int vs=int(v.size());
    if (vs<3)
      return gendimerr(contextptr);
    // convert expression,[t,vars],[t0,init_values],t1
    gen t0t=v[0],t0,t1,f,t,y0;
    if (v[1].type==_VECT && v[2].type==_VECT && v[2]._VECTptr->size()==v[1]._VECTptr->size() && vs>3){
      if (v[1]._VECTptr->size()<2)
	return gendimerr(contextptr);
      t0=v[2]._VECTptr->front();
      t1=v[3];
      gen newv1=symbolic(at_equal,v[1]._VECTptr->front(),symb_interval(v[2]._VECTptr->front(),v[3]));
      gen newv2=vecteur(v[1]._VECTptr->begin()+1,v[1]._VECTptr->end());
      gen newv3=vecteur(v[2]._VECTptr->begin()+1,v[2]._VECTptr->end());
      v[1]=newv1;
      v[2]=newv2;
      v[3]=newv3;
    }
    int maxstep=1000,vstart=0;
    double tstep=0;
    if ( t0t.is_symb_of_sommet(at_interval)){ // functional form
      t0=t0t._SYMBptr->feuille._VECTptr->front(); 
      t1=t0t._SYMBptr->feuille._VECTptr->back(); 
      f=v[1];
      y0=v[2];
      vstart=3;
    }
    else { // expression,t=tmin..tmax,y,y0
      if (vs<4)
	return gentypeerr(contextptr);
      y0=v[3];
      gen t=readvar(v[1]);
      f=makevecteur(v[0],t,v[2]);
      bool tminmax_defined,tstep_defined;
      double tmin(-1e300),tmax(1e300);
      vstart=1;
      read_tmintmaxtstep(v,t,vstart,tmin,tmax,tstep,tminmax_defined,tstep_defined,contextptr);
      if (t0!=t1){
	if (tstep==0)
	  tstep=evalf_double(abs(t1-t0,contextptr),1,contextptr)._DOUBLE_val/30;
      }
      else {
	if (tmin>0 || tmax<0 || tmin>tmax || tstep<=0)
#ifndef HP39 /* HP39_PRUNED_WARN */
	  *logptr(contextptr) << gettext("Warning time reversal") << '\n';
#else
	  (void)0;
#endif
	t0=tmin;
	t1=tmax;
      }
      // if (tminmax_defined && tstep_defined) maxstep=2*int((tmax-tmin)/tstep)+1;
      // commented since the real step is used is smaller than tstep most of the time!
      vstart=3;
    }
    double ym[2]={gnuplot_xmin,gnuplot_ymin},yM[2]={gnuplot_xmin,gnuplot_ymin};
    double *ymin=0,*ymax=0;
    vs=int(v.size());
    bool curve=false;
    for (int i=vstart;i<vs;++i){
      if (readvar(v[i])==x__IDNT_e){
	if (readrange(v[i],gnuplot_xmin,gnuplot_xmax,v[i],ym[0],ym[1],contextptr)){
	  ymin=ym;
	  ymax=yM;
	  v.erase(v.begin()+i);
	  --vs;
	}
      }
      if (readvar(v[i])==y__IDNT_e){
	if (readrange(v[i],gnuplot_xmin,gnuplot_xmax,v[i],yM[0],yM[1],contextptr)){
	  ymin=ym;
	  ymax=yM;
	  v.erase(v.begin()+i);
	  --vs;
	}
      }
      if (v[i]==at_curve)
	curve=true;
    }
    return odesolve(t0,t1,f,y0,tstep,curve,ymin,ymax,maxstep,contextptr);
  }
  // odesolve(t0..t1,f,y0) or odesolve(f(t,y),t,y,t0,y0,t1)
  gen _odesolve(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if ( (args.type!=_VECT) || (args._VECTptr->size()<3 ) )
      return symbolic(at_odesolve,args);
    vecteur v(*args._VECTptr);
    return odesolve(v,contextptr);
  }
  static const char _odesolve_s []="odesolve";
  static define_unary_function_eval (__odesolve,&_odesolve,_odesolve_s);
  define_unary_function_ptr5( at_odesolve ,alias_at_odesolve,&__odesolve,0,true);

  gen preval(const gen & f,const gen & x,const gen & a,const gen & b,GIAC_CONTEXT){
    if (x.type!=_IDNT)
      return gentypeerr(contextptr);
    gen res;
    if (is_greater(b,a,contextptr))
      res=limit(f,*x._IDNTptr,b,-1,contextptr)-limit(f,*x._IDNTptr,a,1,contextptr);
    else {
      if (is_greater(a,b,contextptr))
	res=limit(f,*x._IDNTptr,b,1,contextptr)-limit(f,*x._IDNTptr,a,-1,contextptr) ;
      else
	res=limit(f,*x._IDNTptr,b,0,contextptr)-limit(f,*x._IDNTptr,a,0,contextptr);
    }
    return res;
  }

  // args=[u'*v,u] or [[F,u'*v],u] -> [F+u*v,-u*v']
  // a third argument would be the integration var
  // if u=cste returns F+integrate(u'*v,x)
  gen _ibpdv(const gen & args,GIAC_CONTEXT) {
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if ( (args.type!=_VECT) || (args._VECTptr->size()<2) )
      return symbolic(at_ibpdv,args);
    vecteur & w=*args._VECTptr;
    gen X(vx_var),x(vx_var),a,b;
    bool bound=false;
    if (w.size()>=3)
      x=X=w[2];
    if (is_equal(x))
      x=x._SYMBptr->feuille[0];
    if (w.size()>=5)
      X=symb_equal(x,symb_interval(w[3],w[4]));
    if (is_equal(X) && X._SYMBptr->feuille[1].is_symb_of_sommet(at_interval)){
      a=X._SYMBptr->feuille[1]._SYMBptr->feuille[0];
      b=X._SYMBptr->feuille[1]._SYMBptr->feuille[1];
      bound=true;
    }
    gen u(w[1]),v,uprimev,F;
    if (w.front().type==_VECT){
      vecteur & ww=*w.front()._VECTptr;
      if (ww.size()!=2)
	return gensizeerr(contextptr);
      F=ww.front();
      uprimev=ww.back();
    }
    else 
      uprimev=w.front();
    gen uprime(derive(u,x,contextptr));
    if (is_zero(uprime)){
      gen tmp=integrate_gen(uprimev,x,contextptr);
      if (bound)
	tmp=preval(tmp,x,a,b,contextptr);      
      return tmp+F;
    }
    v=normal(rdiv(uprimev,derive(u,x,contextptr),contextptr),contextptr);
    if (bound)
      F += preval(u*v,x,a,b,contextptr);    
    else
      F += u*v;
    return makevecteur(F,normal(-u*derive(v,x,contextptr),contextptr));
  }
  static const char _ibpdv_s []="ibpdv";
  static define_unary_function_eval (__ibpdv,&_ibpdv,_ibpdv_s);
  define_unary_function_ptr5( at_ibpdv ,alias_at_ibpdv,&__ibpdv,0,true);

  gen fourier_an(const gen & f,const gen & x,const gen & T,const gen & n,const gen & a,GIAC_CONTEXT){
    gen primi,iT=inv(T,contextptr);
    gen omega=2*cst_pi*iT;
    fourier_assume(n,contextptr);
    primi=_integrate(gen(makevecteur(f*cos(omega*n*x,contextptr),x,a,ratnormal(a+T,contextptr)),_SEQ__VECT),contextptr);
    gen an=iT*primi;
    if (n!=0) 
      an=2*an;
    return has_num_coeff(an)?an:recursive_normal(an,contextptr);
  }
  bool get_fourier(vecteur & v){
    if (v.size()<2) return false;
    if (v.size()==2) 
      v=makevecteur(v[0],vx_var,cst_two_pi,v[1],-cst_pi);
    if (v.size()==3) 
      v=makevecteur(v[0],v[1],cst_two_pi,v[2],-cst_pi);
    if (v.size()==4) v.push_back(0);
    if (equalposcomp(lidnt(v[3]),v[1]))
      return false;
    return v.size()==5;
  }
  gen _fourier_an(const gen & args,GIAC_CONTEXT){
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type!=_VECT) return gensizeerr(contextptr);
    vecteur v(*args._VECTptr);
    if (!get_fourier(v)) return gensizeerr(contextptr);
    return fourier_an(v[0],v[1],v[2],v[3],v[4],contextptr);
    //gen f=v[0],x=v[1],T=v[2],n=v[3],a=v[4];
    //return fourier_an(f,x,T,n,a,contextptr);
  }
  static const char _fourier_an_s []="fourier_an";
  static define_unary_function_eval (__fourier_an,&_fourier_an,_fourier_an_s);
  define_unary_function_ptr5( at_fourier_an ,alias_at_fourier_an,&__fourier_an,0,true);


  gen fourier_bn(const gen & f,const gen & x,const gen & T,const gen & n,const gen & a,GIAC_CONTEXT){
    fourier_assume(n,contextptr);
    gen primi,iT=inv(T,contextptr);
    gen omega=2*cst_pi*iT;
    primi=_integrate(gen(makevecteur(f*sin(omega*n*x,contextptr),x,a,ratnormal(a+T,contextptr)),_SEQ__VECT),contextptr);
    gen an=2*iT*primi;
    return has_num_coeff(an)?an:recursive_normal(an,contextptr);
  }
  gen _fourier_bn(const gen & args,GIAC_CONTEXT){
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type!=_VECT) return gensizeerr(contextptr);
    vecteur v(*args._VECTptr);
    if (!get_fourier(v)) return gensizeerr(contextptr);
    return fourier_bn(v[0],v[1],v[2],v[3],v[4],contextptr);
    // gen f=v[0],x=v[1],T=v[2],n=v[3],a=v[4];
    // return fourier_bn(f,x,T,n,a,contextptr);
  } 
  static const char _fourier_bn_s []="fourier_bn";
  static define_unary_function_eval (__fourier_bn,&_fourier_bn,_fourier_bn_s);
  define_unary_function_ptr5( at_fourier_bn ,alias_at_fourier_bn,&__fourier_bn,0,true);
  
  gen fourier_cn(const gen & f,const gen & x,const gen & T,const gen & n,const gen & a,GIAC_CONTEXT){
    fourier_assume(n,contextptr);
    gen primi,iT=inv(T,contextptr);
    gen omega=2*cst_pi*iT;
    primi=_integrate(gen(makevecteur(f*exp(-cst_i*omega*n*x,contextptr),x,a,ratnormal(a+T,contextptr)),_SEQ__VECT),contextptr);
    gen cn=iT*primi;
    return has_num_coeff(cn)?cn:recursive_normal(cn,contextptr);
  }
  gen _fourier_cn(const gen & args,GIAC_CONTEXT){
    if ( args.type==_STRNG && args.subtype==-1) return  args;
    if (args.type!=_VECT) return gensizeerr(contextptr);
    vecteur v(*args._VECTptr);
    if (!get_fourier(v)) return gensizeerr(contextptr);
    return fourier_cn(v[0],v[1],v[2],v[3],v[4],contextptr);
    // gen f=v[0],x=v[1],T=v[2],n=v[3],a=v[4];
    // return fourier_cn(f,x,T,n,a,contextptr);
  } 

  static const char _fourier_cn_s []="fourier_cn";
  static define_unary_function_eval (__fourier_cn,&_fourier_cn,_fourier_cn_s);
  define_unary_function_ptr5( at_fourier_cn ,alias_at_fourier_cn,&__fourier_cn,0,true);

#if defined FXCG || !defined USE_GMP_REPLACEMENTS
  // periodic by Luka Marohnić
  // example f:=periodic(x^2,x,-1,1); plot(f,x=-5..5)
  gen _periodic(const gen & g,GIAC_CONTEXT) {
    if (g.type==_STRNG && g.subtype==-1) return g;
    if (g.type!=_VECT || g.subtype!=_SEQ__VECT)
      return gentypeerr(contextptr);
    vecteur & gv = *g._VECTptr;
    if (gv.size()!=4 && gv.size()!=2)
      return gensizeerr(contextptr);
    gen & e=gv[0],x,a,b;
    //if (e.type!=_SYMB && e.type!=_IDNT) return gentypeerr(contextptr);
    vecteur vars(*_lname(e,contextptr)._VECTptr);
    if (vars.empty())
      return e;
    if (gv.size()==2) {
      if (!gv[1].is_symb_of_sommet(at_equal))
	return gentypeerr(contextptr);
      vecteur & fl=*gv[1]._SYMBptr->feuille._VECTptr;
      if ((x=fl[0]).type!=_IDNT || !fl[1].is_symb_of_sommet(at_interval))
	return gentypeerr(contextptr);
      vecteur & ab=*fl[1]._SYMBptr->feuille._VECTptr;
      a=ab[0];
      b=ab[1];
    }
    else {
      x=gv[1];
      if (x.type!=_IDNT)
	return gentypeerr(contextptr);
      if (find(vars.begin(),vars.end(),x)==vars.end())
	return e;
      a=gv[2];
      b=gv[3];
    }
    gen T(b-a);
    if (!is_strictly_positive(T,contextptr))
      return gentypeerr(contextptr);
    gen p(subst(e,x,x-T*_floor((x-a)/T,contextptr),false,contextptr));
    return p;// _unapply(makesequence(p,x),contextptr);
  }
  static const char _periodic_s []="periodic";
  static define_unary_function_eval (__periodic,&_periodic,_periodic_s);
  define_unary_function_ptr5(at_periodic,alias_at_periodic,&__periodic,0,true);  
#endif

#ifndef NO_NAMESPACE_GIAC
} // namespace giac
#endif // ndef NO_NAMESPACE_GIAC

