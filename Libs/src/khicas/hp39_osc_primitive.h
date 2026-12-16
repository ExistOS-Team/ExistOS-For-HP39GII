// Exact primitive of P(x) exp((a+i b)x), rational coefficients.
// Use only with a real unbound variable, radian convention, and no
// integration conditions. A failed plan changes no caller-visible values.
// GPL-3.0-or-later.
namespace hp39_osc {
  enum { max_degree=10 };
  typedef long long Wide;
  typedef unsigned long long UWide;
  struct Q { int n,d; };
  static inline bool fits(Wide x) { return x>=-2147483647LL && x<=2147483647LL; }
  static inline bool valid(const Q &x) { return x.d>0 && fits(x.n); }
  static inline unsigned gcd(unsigned a,unsigned b) {
    while (b) { const unsigned r=a%b; a=b; b=r; }
    return a;
  }
  static bool reduce(Wide n,Wide d,Q &z) {
    if (d<=0) return false;
    if (!n) { z=Q{0,1}; return true; }
    if (d!=1) {
      UWide x=n<0 ? UWide(0)-UWide(n) : UWide(n),y=UWide(d);
      while ((x>0xffffffffu || y>0xffffffffu) && y) {
        const UWide r=x%y; x=y; y=r;
      }
      const Wide g=Wide(y ? gcd(unsigned(x),unsigned(y)) : x);
      n/=g; d/=g;
    }
    if (!fits(n) || !fits(d)) return false;
    z=Q{int(n),int(d)};
    return true;
  }
  // A product or a sum of two signed word products fits signed 64 bits,
  // since INT_MIN and non-positive denominators are excluded on entry.
  static bool mul(Q a,Q b,Q &z) {
    if (!a.n || !b.n) { z=Q{0,1}; return true; }
    if (a.d==1 && (a.n==1 || a.n==-1)) {
      z=Q{a.n*b.n,b.d}; return true;
    }
    return reduce(Wide(a.n)*b.n,Wide(a.d)*b.d,z);
  }
  static bool add(Q a,Q b,Q &z) {
    if (!a.n) { z=b; return true; }
    if (!b.n) { z=a; return true; }
    if (a.d==b.d) return reduce(Wide(a.n)+b.n,a.d,z);
    return reduce(Wide(a.n)*b.d+Wide(b.n)*a.d,Wide(a.d)*b.d,z);
  }
  static inline Q minus(Q a) { return Q{-a.n,a.d}; }
  struct Primitive {
    Q re[max_degree+1],im[max_degree+1];
    bool compute(const Q *p,int degree,Q a,Q b) {
      if (!p || degree<0 || degree>max_degree || !valid(a) || !valid(b) ||
          (!a.n && !b.n)) return false;
      const int g=int(gcd(unsigned(a.d),unsigned(b.d)));
      const Wide A=Wide(a.n)*(b.d/g),B=Wide(b.n)*(a.d/g);
      const Wide D=Wide(a.d/g)*b.d;
      if (!fits(A) || !fits(B) || !fits(D)) return false;
      const Wide norm=A*A+B*B;
      Q u,v;
      if (!reduce(A*D,norm,u) || !reduce(-B*D,norm,v)) return false;
      Q x={0,1},y={0,1};
      // Solve (a+i b)Q_k+(k+1)Q_{k+1}=P_k downwards. The diagonal
      // is nonzero, hence the exact polynomial primitive is unique.
      for (int k=degree;k>=0;--k) {
        if (!valid(p[k]) || hp39_osc_stop()) return false;
        const Q coef={-(k+1),1};
        Q r,j,t,w,pk;
        if (!reduce(p[k].n,p[k].d,pk) || !mul(coef,x,t) || !add(pk,t,r) || !mul(coef,y,j)) return false;
        if (!mul(u,r,t) || !mul(v,j,w) || !add(t,minus(w),x)) return false;
        if (!mul(v,r,t) || !mul(u,j,w) || !add(t,w,y)) return false;
        re[k]=x; im[k]=y;
      }
      return !hp39_osc_stop();
    }
  };
}
namespace hp39_osc {
  // Ascending powers. A bounded product either publishes every coefficient
  // together or leaves the previous polynomial intact.
  struct Polynomial {
    int degree;
    Q coeff[max_degree+1];
    explicit Polynomial(int c=0) : degree(0) {
      for (int k=0;k<=max_degree;++k) coeff[k]=Q{0,1};
      coeff[0]=Q{c,1};
    }
    bool accumulate(int power,Q scalar) {
      if (power<0 || power>max_degree || !valid(scalar) ||
          !add(coeff[power],scalar,coeff[power])) return false;
      if (power>degree) degree=power;
      while (degree && !coeff[degree].n) --degree;
      return true;
    }
    bool multiply(const Polynomial &p) {
      if (degree+p.degree>max_degree) return false;
      Polynomial next;
      for (int i=0;i<=degree;++i) {
        if (hp39_osc_stop()) return false;
        if (coeff[i].n) for (int j=0;j<=p.degree;++j) {
          if (!p.coeff[j].n) continue;
          Q c;
          if (!mul(coeff[i],p.coeff[j],c) || !next.accumulate(i+j,c)) return false;
        }
      }
      *this=next;
      return true;
    }
  };
}
