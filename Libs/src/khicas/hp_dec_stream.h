// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include <limits>

namespace giac {
namespace hp_dec_stream {

// A quoted, argument-free scalar kernel. No arbitrary Giac calls, no
// substitution/eval of a name and no heap in the loop. A rejected plan
// has not touched the context; the ordinary CAS is still authoritative.
enum Op : unsigned char {
  Index, Plus, Times, Divide, Negate, Inverse, Square, Absolute,
  Log, Log10, LogOnePlus, Root, Exp, Atan, Sine, Cosine, Literal
};
enum { MaxOps=32, MaxStack=8, MaxConstants=10, MaxDepth=9 };
struct Plan {
  double constants[MaxConstants];
  unsigned char op[MaxOps];
  unsigned size,used,stack,weight,variables,decimals;
  bool nonlinear;
  Plan():size(0),used(0),stack(0),weight(0),variables(0),decimals(0),nonlinear(false){}

  bool emit(unsigned code){
    if (size==MaxOps) return false;
    if (code==Index || code>=Literal){
      if (++stack>MaxStack) return false;
      if (code==Index) ++variables;
    } else if (code==Plus || code==Times || code==Divide){
      if (stack<2) return false;
      --stack;
    } else if (!stack) return false;
    weight+=code==Sine || code==Cosine ? 18 : code>=Log && code<Literal ? 12 :
            code==Divide || code==Inverse ? 5 : 1;
    op[size++]=code;
    return true;
  }

  bool read(const gen &g,const gen &x,unsigned depth){
    if (!depth || size==MaxOps) return false;
    if (g.type==_IDNT) return !g.subtype && g==x && emit(Index);
    if ((g.type==_INT_ && !g.subtype) || g.type==_DOUBLE_){
      if (used==MaxConstants) return false;
      if (g.type==_DOUBLE_){
        const double d=g._DOUBLE_val;
        if (!(std::fabs(d)<=1e100) || (d!=0 && std::fabs(d)<1e-100)) return false;
        constants[used]=d;
        decimals|=1u<<used;
      } else constants[used]=g.val;
      return emit(Literal+used++);
    }
    if (g.type!=_SYMB || g.subtype) return false;
    const gen &a=g._SYMBptr->feuille;
    const unsigned before=variables;
    if (a.type==_VECT){
      if (a.subtype!=_SEQ__VECT) return false;
      const vecteur &v=*a._VECTptr;
      if (v.size()<2 || v.size()>MaxOps) return false;
      if (g.is_symb_of_sommet(at_pow)){
        if (v.size()!=2 || v[1].type!=_INT_ || v[1].subtype ||
            !read(v[0],x,depth-1)) return false;
        const int p=v[1].val;
        if (p==2 || p==-2){
          if (!emit(Square)) return false;
        } else if (p!=-1 && p!=1) return false;
        if (p>=0) return true;
        nonlinear|=variables!=before;
        return emit(Inverse);
      }
      const bool div=g.is_symb_of_sommet(at_division);
      const bool add=g.is_symb_of_sommet(at_plus);
      if (div ? v.size()!=2 : !add && !g.is_symb_of_sommet(at_prod)) return false;
      if (!read(v[0],x,depth-1)) return false;
      const unsigned afterFirst=variables;
      for (unsigned i=1;i<v.size();++i){
        if (!read(v[i],x,depth-1) || !emit(div ? Divide : add ? Plus : Times))
          return false;
      }
      nonlinear|=div && variables!=afterFirst;
      return true;
    }
    Op code;
    if (g.is_symb_of_sommet(at_neg)) code=Negate;
    else if (g.is_symb_of_sommet(at_inv)) code=Inverse;
    else if (g.is_symb_of_sommet(at_abs)) code=Absolute;
    else if (g.is_symb_of_sommet(at_ln)){
      // Avoid losing a small increment in ln(1+u), e.g. ln(1+1/x).
      if (a.is_symb_of_sommet(at_plus)){
        const gen &args=a._SYMBptr->feuille;
        if (args.type==_VECT && args.subtype==_SEQ__VECT && args._VECTptr->size()==2){
          const vecteur &v=*args._VECTptr;
          for (unsigned i=0;i<2;++i){
            if (v[i].type!=_INT_ || v[i].subtype || v[i].val!=1) continue;
            if (!read(v[1-i],x,depth-1)) return false;
            nonlinear|=variables!=before;
            return emit(LogOnePlus);
          }
        }
      }
      code=Log;
    }
    else if (g.is_symb_of_sommet(at_log10)) code=Log10;
    else if (g.is_symb_of_sommet(at_sqrt)) code=Root;
    else if (g.is_symb_of_sommet(at_exp)) code=Exp;
    else if (g.is_symb_of_sommet(at_atan)) code=Atan;
    else if (g.is_symb_of_sommet(at_sin)) code=Sine;
    else if (g.is_symb_of_sommet(at_cos)) code=Cosine;
    else return false;
    if (!read(a,x,depth-1)) return false;
    nonlinear|=code!=Negate && variables!=before;
    return emit(code);
  }
};
static_assert(sizeof(Plan)<=144,"DEC sum plan grew");

// A coarse conditioning and domain screen per short block, not an
// assertion that device libm is correctly rounded. 'error' is an
// absolute roundoff estimate in units of DBL_EPSILON. Integers through
// 2^52 stay exact until a noninteger operation. No speculative evaluation
// of a log, root or quotient before checking the entire operand range.
struct Range {
  double lo,hi,error;
  double size() const { return std::max(std::fabs(lo),std::fabs(hi)); }
  double nearest() const {
    return lo>0 ? lo : hi<0 ? -hi : 0;
  }
  bool safe() const {
    return lo>=-1e120 && hi<=1e120 && lo<=hi &&
           (lo==0 || std::fabs(lo)>=1e-120) &&
           (hi==0 || std::fabs(hi)>=1e-120) && error>=0 && error<=1e140;
  }
};
static const double eps=std::numeric_limits<double>::epsilon();
static const double degree=57.295779513082320877;

inline Range corners(double a,double b,double c,double d){
  Range r={std::min(std::min(a,b),std::min(c,d)),
           std::max(std::max(a,b),std::max(c,d)),0};
  return r;
}

inline bool binary(Range &a,const Range &b,unsigned op){
  Range r;
  const double ae=a.error,be=b.error;
  if (op==Divide){
    const double margin=b.nearest()-be*eps;
    if (!(margin>0)) return false;
    r=corners(a.lo/b.lo,a.lo/b.hi,a.hi/b.lo,a.hi/b.hi);
    r.error=(ae+r.size()*be)/margin+r.size();
  } else {
    if (op==Plus){
      r.lo=a.lo+b.lo; r.hi=a.hi+b.hi;
      r.error=ae+be;
    } else {
      if (op==Square){
        r.lo=a.nearest()*a.nearest(); r.hi=a.size()*a.size();
      } else {
        r=corners(a.lo*b.lo,a.lo*b.hi,a.hi*b.lo,a.hi*b.hi);
      }
      r.error=ae*b.size()+be*a.size()+eps*ae*be;
    }
    if (ae || be || r.size()>4503599627370496.) r.error+=r.size();
  }
  a=r;
  return r.safe();
}

inline double unary(double d,unsigned op,bool degrees){
  switch(op){
  case Log: return std::log(d);
  case Log10: return std::log10(d);
  case LogOnePlus: return std::log1p(d);
  case Sine:
  case Cosine:
    if (!degrees) return op==Sine ? std::sin(d) : std::cos(d);
    if (d>=-1e6 && d<=1e6 && d==int(d)){
      int a=(int(d)%360+360+(op==Cosine ? 90 : 0))%360;
      int r=a%180;
      if (r>90) r=180-r;
      const double s=std::sin(r*0.01745329251994329577);
      return a>=180 ? -s : s;
    }
    return op==Sine ? std::sin(d/degree) : std::cos(d/degree);
  case Root: return std::sqrt(d);
  case Exp: return std::exp(d);
  default: return degrees ? degree*std::atan(d) : std::atan(d);
  }
}

inline bool bound(Range &a,unsigned op,bool degrees){
  if (op==Square) return binary(a,a,op);
  if (op==Inverse){
    Range r={1,1,0};
    if (!binary(r,a,Divide)) return false;
    a=r; return true;
  }
  if (op==Absolute){
    const double m=a.size();
    a.lo=a.nearest(); a.hi=m; return true;
  }
  if (op==Negate){
    const double h=-a.lo;
    a.lo=-a.hi; a.hi=h; return true;
  }
  if (op==Sine || op==Cosine){
    // Only used inside a larger expression; a divisor or log depending
    // on a possibly zero/negative trig result will fail the same guards.
    if (a.size()>1e6) return false;
    if (degrees) a.error=(a.error+2*a.size())/degree;
    a.error+=6; a.lo=-1; a.hi=1;
    return a.safe();
  }
  const double m=a.lo-eps*a.error;
  if (op==LogOnePlus && !(m> -1)) return false;
  if (op==Root ? m<0 : (op==Log || op==Log10) && !(m>0)) return false;
  if (op==Exp && (m < -275 || a.hi+eps*a.error>275 || eps*a.error>0.01))
    return false;
  a.lo=unary(a.lo,op,degrees); a.hi=unary(a.hi,op,degrees);
  if (a.error){
    if (op==Root){
      if (!(a.lo>0)) return false;
      a.error/=a.lo;
    } else if (op==Log || op==Log10) a.error/=m;
    else if (op==LogOnePlus) a.error/=(1+m);
    else if (op==Exp) a.error*=1.02*a.hi;
    else if (degrees) a.error*=degree;
  }
  a.error+=6*a.size();
  return a.safe();
}

static bool bounds(const Plan &p,int first,int last,bool deg,double &cost){
  Range stack[MaxStack];
  unsigned n=0;
  for (unsigned i=0;i<p.size;++i){
    const unsigned op=p.op[i];
    if (op==Index) stack[n++]=Range{double(first),double(last),0};
    else if (op>=Literal){
      const double k=p.constants[op-Literal];
      const bool decimal=(p.decimals & (1u<<(op-Literal)))!=0;
      stack[n++]=Range{k,k,decimal ? 32*std::fabs(k) : 0};
    } else if (op==Plus || op==Times || op==Divide){
      --n;
      if (!binary(stack[n-1],stack[n],op)) return false;
    } else if (!bound(stack[n-1],op,deg)) return false;
  }
  cost+=(last-first+1)*stack[0].error;
  return true;
}

static double term(const Plan &p,double x,bool deg){
  double a[MaxStack];
  unsigned n=0;
  for (unsigned i=0;i<p.size;++i){
    const unsigned op=p.op[i];
    switch (op){
    case Index: a[n++]=x; break;
    case Plus: --n; a[n-1]+=a[n]; break;
    case Times: --n; a[n-1]*=a[n]; break;
    case Divide: --n; a[n-1]/=a[n]; break;
    case Inverse: a[n-1]=1/a[n-1]; break;
    case Square: a[n-1]*=a[n-1]; break;
    case Negate: a[n-1]=-a[n-1]; break;
    case Absolute: a[n-1]=std::fabs(a[n-1]); break;
    default:
      if (op>=Literal) a[n++]=p.constants[op-Literal];
      else a[n-1]=unary(a[n-1],op,deg);
    }
  }
  return a[0];
}

// Only called after the complete AST, stack and work bounds have passed.
// An uncertain result or domain falls back, never a partial success.
static bool sum(const Plan &p,int lo,int hi,bool deg,gen &out){
  double total=0,compensation=0,cost=0;
  const bool direct=p.size==2 && p.op[0]==Index && p.op[1]>=Log;
  for (int first=lo;;){
    if (ctrl_c || interrupted){ out=undef; return true; }
    const int span=first>=-31 && first<=31 ? 7 : 63;
    const int last=longlong(hi)-first>span ? first+span : hi;
    if (!bounds(p,first,last,deg,cost)) return false;
    for (int i=first;;++i){
      if (ctrl_c || interrupted){ out=undef; return true; }
      const double t=direct ? unary(double(i),p.op[1],deg) : term(p,double(i),deg);
      if (!(t>=-1e120 && t<=1e120)) return false;
      const double next=total+t;
      compensation+=std::fabs(total)>=std::fabs(t) ? (total-next)+t : (t-next)+total;
      total=next;
      if (i==last) break;
    }
    if (last==hi) break; // neither increment nor add a block to INT_MAX
    first=last+1;
  }
  const double answer=total+compensation;
  if (!(cost*eps <= 1e-13*std::fabs(answer))) return false;
  out=gen(answer);
  return true;
}

} // namespace hp_dec_stream
} // namespace giac
