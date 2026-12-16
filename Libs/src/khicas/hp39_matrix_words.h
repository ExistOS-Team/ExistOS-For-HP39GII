// Bounded characteristic polynomial and inverse certificate over Q. The
// reader supplies reduced word fractions with positive denominators. No gen
// construction and no mutation of the input. GPL-3.0-or-later.
namespace hp39_matrix_words {
  enum { order_limit=8 };
  typedef long long Wide;
  struct Entry { int num,den; };
  static inline bool fits(Wide a) { return a>=-2147483647LL && a<=2147483647LL; }
  static inline unsigned mag(int a) { return a<0 ? 0u-unsigned(a) : unsigned(a); }
  static inline unsigned gcd(unsigned a,unsigned b) {
    while (b) { unsigned carry=a%b; a=b; b=carry; }
    return a;
  }
  struct Certificate {
    int B[order_limit][order_limit],c[order_limit+1],scale;
    unsigned n;
    // det(X I - M) = sum_{k=0}^n c[k] X^(n-k) where M=scale*A.
    // B is the frozen last adjugate coefficient: M*B = -c[n] I.
    template<class Reader> bool build(unsigned size,const Reader &source) {
      if (size<2 || size>order_limit) return false;
      n=size;scale=1;c[0]=1;
      for (unsigned i=0;i<n;++i) for (unsigned j=0;j<n;++j) {
        Entry e;
        if (!source.read(i,j,e) || !fits(e.num) || e.den<=0) return false;
        const int g=int(gcd(unsigned(e.den),unsigned(scale)));
        const Wide L=Wide(scale/g)*e.den;
        if (!fits(L)) return false;
        scale=int(L);
      }
      int matrix[order_limit][order_limit],column[order_limit];
      for (unsigned i=0;i<n;++i) for (unsigned j=0;j<n;++j) {
        Entry e;
        if (!source.read(i,j,e) || !fits(e.num) || e.den<=0 || scale%e.den) return false;
        const Wide x=Wide(scale/e.den)*e.num;
        if (!fits(x)) return false;
        matrix[i][j]=int(x);
        B[i][j]=(i==j);
      }
      for (unsigned k=1;k<=n;++k) {
        Wide trace=0;
        for (unsigned j=0;j<n;++j) {
          if (source.stop()) return false;
          for (unsigned i=0;i<n;++i) {
            Wide z=0;
            for (unsigned t=0;t<n;++t)
              if (__builtin_add_overflow(z,Wide(matrix[i][t])*B[t][j],&z)) return false;
            if (!fits(z)) return false;
            column[i]=int(z);
          }
          trace+=column[j];
          if (k<n) {
            for (unsigned i=0;i<n;++i) B[i][j]=column[i];
          } else {
            // Preserve B for an exact inverse, not a fresh pivot search.
            for (unsigned i=0;i<n;++i) if (i!=j && column[i]) return false;
            if (trace!=Wide(j+1)*column[j]) return false;
          }
        }
        if (trace%int(k)) return false;
        const Wide ck=-trace/int(k);
        if (!fits(ck)) return false;
        c[k]=int(ck);
        if (k<n) for (unsigned i=0;i<n;++i) {
          const Wide h=Wide(B[i][i])+ck;
          if (!fits(h)) return false;
          B[i][i]=int(h);
        }
      }
      return !source.stop();
    }
    bool coefficient(unsigned k,Entry &value) const {
      if (k>n) return false;
      int p=c[k],q=1;
      if (p && scale!=1) for (unsigned j=0;j<k;++j) {
        const int g=int(gcd(mag(p),unsigned(scale)));
        p/=g;
        const Wide den=Wide(q)*(scale/g);
        if (!fits(den)) return false;
        q=int(den);
      }
      value=Entry{p,q};
      return true;
    }
    bool determinant(Entry &value) const {
      if (!coefficient(n,value)) return false;
      if (n&1u) value.num=-value.num;
      return true;
    }
    bool inverse(unsigned i,unsigned j,Entry &value) const {
      if (i>=n || j>=n || !c[n]) return false;
      int q=int(mag(c[n])),p=c[n]>0 ? -B[i][j] : B[i][j];
      int g=int(gcd(mag(p),unsigned(q)));
      p/=g;q/=g;
      g=int(gcd(unsigned(scale),unsigned(q)));
      const Wide num=Wide(p)*(scale/g);
      if (!fits(num)) return false;
      value=Entry{int(num),q/g};
      return true;
    }
  };
}
