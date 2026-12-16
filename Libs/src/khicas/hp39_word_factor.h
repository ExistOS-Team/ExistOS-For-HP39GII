// Private to gausspol.cc inside namespace giac. GPL-3.0-or-later.
// A partial *decision procedure*, not a guessed factorization. Inputs are
// ordinary integer coefficients in increasing degree. Only rational linear
// and irreducible quadratic factors are emitted. Any uncertainty delegates.
namespace hp39_factor {
  typedef long long Wide;
  typedef unsigned long long UWide;
  enum { max_degree=12 };
  struct Piece { int a,b,c,m; }; // a*x^2 + b*x + c; positive leading term
  static inline unsigned mag(int z) { return z<0 ? 0u-unsigned(z) : unsigned(z); }
  static inline bool fits(Wide z) { return z>=-2147483647LL && z<=2147483647LL; }
  static unsigned common(unsigned a,unsigned b) {
    while (b) { const unsigned t=a%b; a=b; b=t; }
    return a;
  }
  // Restoring integer square root. The final zero remainder is the proof.
  static bool square(UWide n,unsigned &root) {
    UWide r=0,step=UWide(1)<<62;
    while (step>n) step>>=2;
    while (step) {
      if (n>=r+step) { n-=r+step; r=(r>>1)+step; }
      else r>>=1;
      step>>=2;
    }
    root=unsigned(r);
    return n==0;
  }
  // Split a*t^2+b*t+c into primitive positive-leading linear factors.
  // Return 1 for a split, 0 for an impossible split in Q, -1 to delegate.
  static int split(int a,int b,int c,Piece &l,Piece &r,bool allow_irreal) {
    const UWide bb=UWide(mag(b))*mag(b);
    const UWide ac=4*UWide(a)*mag(c);
    if (c>0 && ac>bb) return 0;
    if (c<0 && ~UWide(0)-bb<ac) return -1;
    const UWide disc=c<0 ? bb+ac : bb-ac;
    unsigned s;
    if (!square(disc,s)) return allow_irreal ? 0 : -1;
    const Wide num=Wide(s)-b;
    const unsigned den=2u*unsigned(a);
    const UWide nabs=num<0 ? UWide(-num) : UWide(num);
    const unsigned g=common(den,unsigned(nabs%den));
    const Wide u=den/g, v=-(num/Wide(g));
    if (!fits(u) || !fits(v) || a%u) return -1;
    const Wide w=a/u,q=Wide(b)-v*w;
    if (q%u || !fits(q/u) || v*(q/u)!=c) return -1;
    l=Piece{0,int(u),int(v),1};
    r=Piece{0,int(w),int(q/u),1};
    return 1;
  }
  struct Plan {
    Piece terms[max_degree];
    unsigned count;
    bool radicals;
    int budget;
    bool append(int a,int b,int c) {
      for (unsigned i=0;i<count;++i) {
        Piece &e=terms[i];
        if (e.a==a && e.b==b && e.c==c) { ++e.m; return true; }
      }
      if (count>=max_degree) return false;
      terms[count++]=Piece{a,b,c,1};
      return true;
    }
    bool quadratic(int a,int b,int c) {
      Piece l,r;
      const int k=split(a,b,c,l,r,!radicals);
      if (k<0) return false;
      if (!k) return append(a,b,c);
      return append(0,l.b,l.c) && append(0,r.b,r.c);
    }
    // First split in t=x^2. If not possible, try the conjugate norm
    // (u*x^2+v)^2 - (w*x)^2. Each identity is exact over the integers.
    bool even4(int a,int b,int c) {
      Piece l,r;
      const int k=split(a,b,c,l,r,true);
      if (k>0) return quadratic(l.b,0,l.c) && quadratic(r.b,0,r.c);
      unsigned u,v;
      if (k<0 || c<=0 || !square(unsigned(a),u) || !square(unsigned(c),v)) return false;
      for (int sign=1;sign>=-1;sign-=2) {
        const int z=sign*int(v);
        const Wide d=2*Wide(u)*z-b;
        unsigned w;
        if (d>=0 && square(UWide(d),w))
          return quadratic(int(u),int(w),z) && quadratic(int(u),-int(w),z);
      }
      return false;
    }
    // Exact synthetic division by (den*x-num); all intermediate products
    // are int32 x int32 plus int32 and fit signed 64 bits. No mutation on miss.
    static bool divide(const int *p,int n,int num,int den,int *q) {
      Wide t=p[n];
      for (int j=n;j;--j) {
        if (den!=1) {
          if (!fits(t)) { if (t%den) return false; t/=den; }
          else { const int v=int(t); if (v%den) return false; t=v/den; }
        }
        if (!fits(t)) return false;
        q[j-1]=int(t);
        t=Wide(p[j-1])+t*num;
      }
      return t==0;
    }
    // A budget limits divisor enumeration, not a set of admissible roots.
    // Missing a root simply leaves the original Giac computation in charge.
    bool extract(int *p,int n) {
      int q[max_degree];
      const unsigned top=unsigned(p[n]),bot=mag(p[0]);
      for (unsigned i=1;i*i<=bot;++i) {
        if (--budget<0 || hp39_factor_stop()) return false;
        if (bot%i) continue;
        for (unsigned j=1;j*j<=top;++j) {
          if (--budget<0) return false;
          if (top%j) continue;
          for (unsigned mask=0;mask<4;++mask) {
            const int num=int(mask&1?bot/i:i),den=int(mask&2?top/j:j);
            if (((mask&1) && num==int(i)) || ((mask&2) && den==int(j))) continue;
            if (common(unsigned(num),unsigned(den))!=1) continue;
            if (--budget<0 || hp39_factor_stop()) return false;
            for (int sign=1;sign>=-1;sign-=2) {
              if (!divide(p,n,sign*num,den,q)) continue;
              for (int h=0;h<n;++h) p[h]=q[h];
              return append(0,den,-sign*num);
            }
          }
        }
      }
      return false;
    }
    bool verify(const int *p,int n) const {
      int product[max_degree+1]={1};
      int d=0;
      for (unsigned k=0;k<count;++k) {
        const Piece &e=terms[k];
        for (int h=0;h<e.m;++h) {
          d+=e.a?2:1;
          if (d>n) return false;
          for (int j=d;j>=0;--j) {
            Wide t=Wide(e.c)*product[j];
            if (j) t+=Wide(e.b)*product[j-1];
            if (j>1 && __builtin_add_overflow(t,Wide(e.a)*product[j-2],&t)) return false;
            if (!fits(t)) return false;
            product[j]=int(t);
          }
        }
      }
      if (d!=n) return false;
      for (int i=0;i<=n;++i) if (p[i]!=product[i]) return false;
      return true;
    }
    bool factor(const int *input,int degree,bool with_sqrt) {
      count=0; budget=320; radicals=with_sqrt;
      if (degree<2 || degree>max_degree || input[degree]<=0) return false;
      int p[max_degree+1];
      unsigned content=0;
      for (int j=0;j<=degree;++j) {
        p[j]=input[j];
        if (!fits(p[j])) return false;
        if (content!=1) content=common(content,mag(p[j]));
      }
      if (content!=1) return false;
      int n=degree;
      while (n>2) {
        if (hp39_factor_stop()) return false;
        if (!p[0]) {
          if (!append(0,1,0)) return false;
          --n;
          for (int j=0;j<=n;++j) p[j]=p[j+1];
          continue;
        }
        if (n==4 && !p[1] && !p[3]) {
          if (!even4(p[4],p[2],p[0])) return false;
          n=0;
          break;
        }
        if (!extract(p,n)) return false;
        --n;
      }
      if (n==2 && !quadratic(p[2],p[1],p[0])) return false;
      return !hp39_factor_stop() && verify(input,degree);
    }
  };
}

namespace hp39_factor {
  // For a real monic quadratic irreducible over Q, a further split over
  // Q(i) exists iff 4c-b^2 = s^2 > 0. Then b and s are both even modulo 2,
  // and the two Gaussian-integer factors have constants b/2 +/- (s/2)i.
  // These products are int32*int32 plus a signed 34-bit term in int64.
  static bool gaussian(const Piece &e,int &re,int &im) {
    if (e.a!=1) return false;
    const Wide d=4*Wide(e.c)-Wide(e.b)*e.b;
    unsigned s;
    if (d<=0 || !square(UWide(d),s) || (s&1u) || (e.b%2)) return false;
    re=e.b/2;
    im=int(s/2);
    return 2*Wide(re)==e.b && Wide(re)*re+Wide(im)*im==e.c;
  }
}
