// Exact f-adic partial fractions in Q[X] with linears and quadratics.
// Input polynomials and all factor coefficients are in ascending degree.
// The result is only published if the entire factorization was verified.
// No direct Giac or storage dependencies. GPL-3.0-or-later.
#ifndef HP39_PART_WORDS_H
#define HP39_PART_WORDS_H
#include "hp39_rational_words.h"
namespace hp39_parts {
  using namespace hp39_word_q;
  enum { max_degree=12 };
  struct Factor { int a[3]; unsigned char degree,exponent; };
  struct Residue { Q constant,linear; };
  struct Local {
    Q m[2][2],B,C;
    int d;
    bool remainder(const Q *p,int degree,Q &u,Q &v) const {
      u=Q{0,1}; v=u;
      for (int i=degree;i>=0;--i) {
        Q t;
        if (d==1) {
          if (!mul(B,u,t) || !sub(p[i],t,u)) return false;
        } else {
          Q w;
          if (!mul(C,v,t) || !mul(B,v,w) || !sub(u,w,v) || !sub(p[i],t,u))
            return false;
        }
      }
      return true;
    }
    // Invert the map E -> H*E mod f on the 1- or 2-dimensional quotient.
    bool prepare(const Factor &f,const Q *h,int deg) {
      d=f.degree;
      if (!reduce(f.a[d-1],f.a[d],B) || !reduce(f.a[0],f.a[d],C)) return false;
      Q r,s,one={1,1};
      if (!remainder(h,deg,r,s)) return false;
      if (!s.n) {
        if (!divide(one,r,m[0][0])) return false;
        m[1][1]=m[0][0];
        m[0][1]=m[1][0]=Q{0,1};
        return true;
      }
      Q z,u,t,det;
      return mul(B,s,z) && sub(r,z,u) && mul(C,s,t) && mul(u,r,z) &&
        mul(t,s,det) && add(z,det,det) &&
        divide(u,det,m[0][0]) && divide(t,det,m[0][1]) &&
        divide(minus(s),det,m[1][0]) && divide(r,det,m[1][1]);
    }
    bool solve(const Q *p,int degree,Residue &z) const {
      Q u,v,a,b;
      return remainder(p,degree,u,v) &&
        mul(m[0][0],u,a) && mul(m[0][1],v,b) && add(a,b,z.constant) &&
        mul(m[1][0],u,a) && mul(m[1][1],v,b) && add(a,b,z.linear);
    }
  };
  struct Result {
    Q polynomial[max_degree+1];
    Residue term[max_degree];
    int poly_degree,count;
    // Divide by f (in place) and require zero remainder. At most 12 terms.
    static bool exact(Q *v,int &degree,const Factor &f) {
      const int d=f.degree;
      for (int i=degree;i>=d;--i) {
        Q q;
        if (!divide(v[i],Q{f.a[d],1},q)) return false;
        v[i]=q;
        for (int j=0;j<d;++j) {
          Q t;
          if (!mul(q,Q{f.a[j],1},t) || !sub(v[i-d+j],t,v[i-d+j])) return false;
        }
      }
      for (int i=0;i<d && i<=degree;++i) if (v[i].n) return false;
      degree-=d;
      for (int i=0;i<=degree;++i) v[i]=v[i+d];
      return true;
    }
    template<class Stop> bool decompose(const Q *num,int n,const Q *den,int m,
                                       const Factor *f,int length,Stop stop) {
      if (!num || !den || !f || n<0 || n>max_degree || m<1 || m>max_degree ||
          length<1 || length>m || !valid(den[m]) || !den[m].n || stop()) return false;
      Q full[max_degree+1],rem[max_degree+1],h[max_degree+1],p[max_degree+1];
      full[0]=Q{1,1};
      int degree=0;
      for (int k=0;k<length;++k) {
        const int d=f[k].degree,ex=f[k].exponent;
        if ((d!=1 && d!=2) || !ex || degree+d*ex>m || f[k].a[d]<=0) return false;
        for (int j=0;j<=d;++j) if (!fits(f[k].a[j])) return false;
        for (int power=0;power<ex;++power) {
          for (int i=degree+d;i>=0;--i) {
            Q a={0,1},b;
            for (int j=0;j<=d;++j) if (j<=i && i-j<=degree)
              if (!mul(full[i-j],Q{f[k].a[j],1},b) || !add(a,b,a)) return false;
            full[i]=a;
          }
          degree+=d;
          if (stop()) return false;
        }
      }
      if (degree!=m) return false;
      // Recover the missing unit and prove the denominator, coefficient by coefficient.
      Q s,t;
      if (!canonical(den[m],s) || !divide(s,full[m],s)) return false;
      for (int i=0;i<=m;++i) {
        Q u;
        if (!canonical(den[i],t) || !mul(full[i],s,u) || !same(u,t)) return false;
      }
      for (int i=0;i<=n;++i)
        if (!canonical(num[i],t) || !divide(t,s,rem[i])) return false;
      for (int i=n+1;i<m;++i) rem[i]=Q{0,1};
      poly_degree=-1;
      for (int i=n;i>=m;--i) {
        Q q;
        if (!divide(rem[i],full[m],q)) return false;
        polynomial[i-m]=q;
        if (q.n && poly_degree<0) poly_degree=i-m;
        for (int j=0;j<m;++j)
          if (!mul(q,full[j],t) || !sub(rem[i-m+j],t,rem[i-m+j])) return false;
      }
      count=0;
      for (int k=0;k<length;++k) {
        const Factor &g=f[k];
        int u=m,v=m-1;
        for (int j=0;j<=m;++j) h[j]=full[j];
        for (int j=0;j<m;++j) p[j]=rem[j];
        for (int j=0;j<g.exponent;++j) if (!exact(h,u,g)) return false;
        Local inv;
        if (!inv.prepare(g,h,u)) return false;
        // For each pole, H=D/f^e. The next numerator E (mod f) is
        // (P mod f)/(H mod f). Then (P-E*H)/f has one fewer pole.
        for (int j=g.exponent;j>0;--j) {
          Residue &z=term[count++];
          if (stop() || !inv.solve(p,v,z)) return false;
          if (j==1) break;
          for (int l=0;l<=u;++l) {
            if (!mul(z.constant,h[l],t) || !sub(p[l],t,p[l])) return false;
            if (g.degree==2 && (!mul(z.linear,h[l],t) || !sub(p[l+1],t,p[l+1])))
              return false;
          }
          if (!exact(p,v,g)) return false;
        }
      }
      return !stop();
    }
  };
}
#endif
