// Exact short exponential-polynomial Laplace transforms. GPL-3.0-or-later.
// Internal pure arithmetic, included in namespace giac. No doubles, gen, heap
// or assumed convergence outside the classical half-plane Re(s)>shift.
namespace hp39_lap {
  typedef long long Wide;
  enum { max_order=10, plain=0, sine=1, cosine=2 };
  static bool narrow(Wide value,int &out) {
    if (value< -2147483647LL || value>2147483647LL) return false;
    out=int(value);
    return true;
  }
  struct Ratio { int num,den; };
  struct Term {
    Ratio scale,shift,freq;
    int power,kind;
  };
  struct Result {
    // N(s)/(scalar * D(s)^(power+1)).
    int N[max_order+2],D[3],scalar;
    bool compute(const Term &t) {
      if (t.scale.den<=0 || t.shift.den<=0 || t.freq.den<=0 ||
          t.power<0 || t.power>max_order || t.kind<plain || t.kind>cosine ||
          (t.kind!=plain && !t.freq.num) || (t.kind==plain && t.freq.num)) return false;
      // z=H*s-A, w=B, where H=shift.den*freq.den.
      // L[exp(a*t)] = H/z; L[exp(a*t)*(sin,cos)(b*t)]
      // = H*(w,z)/(z*z+w*w), with a=A/H,b=B/H.
      int H,A,B,scale;
      if (!narrow(Wide(t.shift.den)*t.freq.den,H) ||
          !narrow(Wide(t.shift.num)*t.freq.den,A) ||
          !narrow(Wide(t.freq.num)*t.shift.den,B) ||
          !narrow(Wide(H)*t.scale.num,scale)) return false;
      for (int i=0;i<=max_order+1;++i) N[i]=0;
      scalar=t.scale.den;
      if (t.kind==plain) {
        D[0]=-A; D[1]=H; D[2]=0;
        N[0]=scale;
      } else {
        if (!narrow(Wide(A)*A+Wide(B)*B,D[0]) ||
            !narrow(-2*Wide(H)*A,D[1]) || !narrow(Wide(H)*H,D[2])) return false;
        if (t.kind==sine) {
          if (!narrow(Wide(scale)*B,N[0])) return false;
        } else if (!narrow(-Wide(scale)*A,N[0]) || !narrow(Wide(scale)*H,N[1])) return false;
      }
      // L[t*f(t)]=-d/ds L[f(t)]. For N/D^k the next numerator is
      // k*D'*N - D*N'. Its degree grows by at most one. Bounded products:
      // narrow(a*b) BEFORE multiplying by (k*j-i), which can exceed two.
      for (int k=1;k<=t.power;++k) {
        int next[max_order+2]={};
        for (int i=0;i<=k;++i) {
          if (!N[i]) continue;
          for (int j=0;j<=2;++j) {
            const int m=k*j-i;
            if (!m || !D[j]) continue;
            const int idx=i+j-1;
            int term;
            if (!narrow(Wide(N[i])*D[j],term) ||
                !narrow(Wide(m)*term+next[idx],next[idx])) return false;
          }
        }
        for (int i=0;i<=k+1;++i) N[i]=next[i];
      }
      return true;
    }
  };
}
