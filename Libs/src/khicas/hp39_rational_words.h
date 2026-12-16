// Exact canonical signed rational words. GPL-3.0-or-later.
// Arguments to arithmetic must be reduced pairs with positive denominator.
// On failure, caller abandons the local calculation and uses general Giac.
#ifndef HP39_RATIONAL_WORDS_H
#define HP39_RATIONAL_WORDS_H
namespace hp39_word_q {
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
    if (fits(n) && fits(d)) {
      const unsigned a=n<0 ? 0u-unsigned(n) : unsigned(n);
      const int g=d==1 ? 1 : int(gcd(a,unsigned(d)));
      z=Q{int(n)/g,int(d)/g}; return true;
    }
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
    if (b.d==1 && (b.n==1 || b.n==-1)) {
      z=Q{a.n*b.n,a.d}; return true;
    }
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
  static inline bool sub(Q a,Q b,Q &z) { return add(a,minus(b),z); }
  static inline bool divide(Q a,Q b,Q &z) {
    if (!b.n) return false;
    return mul(a,b.n<0 ? Q{-b.d,-b.n} : Q{b.d,b.n},z);
  }
  static inline bool same(Q a,Q b) { return a.n==b.n && a.d==b.d; }
  static inline bool canonical(Q a,Q &out) { return valid(a) && reduce(a.n,a.d,out); }
}
#endif
