// GPL-3.0-or-later
#pragma once

#include <stdint.h>

namespace giac {

// Fraction-free Gauss-Jordan in Q(sqrt(p0), ..., sqrt(p3)) for distinct
// primes. Index k represents the product of roots selected by its set bits.
// The basis is linearly independent, so zero detection is exact. Each row has
// an implicit common denominator. A false return always means retry with the
// original Giac matrix, which this scratch computation never modifies.
struct small_rref {
  enum { max_rows=5, max_cols=6, max_terms=16 };
  struct element { int v[max_terms]; };
  element data[max_rows][max_cols];
  int rad[max_terms]; // square-free radicand of each basis element
  int terms;

  void init(){
    terms=1;
    rad[0]=1;
  }

  bool set(int row,int col,int coeff,int root){
    if (coeff==INT32_MIN || root<1 || root>32767) return false;
    int index=0;
    for (int p=2; root>1; ++p){
      if (p*p>root) p=root;
      if (root%p) continue;
      root/=p;
      if (root%p==0){
        // A repeated factor belongs in the rational coefficient.
        root/=p;
        if (coeff>INT32_MAX/p || coeff< -INT32_MAX/p) return false;
        coeff*=p;
        --p;
        continue;
      }
      int bit=1;
      while (bit<terms && rad[bit]!=p) bit*=2;
      if (bit==terms){
        if (terms==max_terms || rad[terms-1]>INT32_MAX/p) return false;
        for (int i=0;i<terms;++i) rad[i+terms]=rad[i]*p;
        terms*=2;
      }
      index|=bit;
    }
    element &e=data[row][col];
    e=element{};
    e.v[index]=coeff;
    return true;
  }

  bool zero(const element &a) const {
    for (int i=0;i<terms;++i) if (a.v[i]) return false;
    return true;
  }

  // sqrt(a)*sqrt(b) contributes the common primes as a rational
  // multiplier. Bound each intermediate before the next multiplication.
  bool accumulate(element &dst,const element &a,const element &b,int sign) const {
    for (int i=0;i<terms;++i){
      if (!a.v[i]) continue;
      for (int j=0;j<terms;++j){
        if (!b.v[j]) continue;
        int64_t x=int64_t(a.v[i])*b.v[j];
        if (x>INT32_MAX || x< -INT32_MAX) return false;
        x=dst.v[i^j]+sign*x*rad[i&j];
        if (x>INT32_MAX || x< -INT32_MAX) return false;
        dst.v[i^j]=int(x);
      }
    }
    return true;
  }

  void reduce(element *row,int cols) const {
    int d=0;
    for (int j=0;j<cols;++j){
      for (int k=0;k<terms;++k){
        int b=row[j].v[k];
        if (b<0) b=-b;
        while (b){ int t=d%b; d=b; b=t; }
        if (d==1) return;
      }
    }
    if (d>1)
      for (int j=0;j<cols;++j)
        for (int k=0;k<terms;++k) row[j].v[k]/=d;
  }

  template<class Stop>
  bool solve(int rows,int cols,const Stop &stop){
    int pivots[max_rows];
    int rank=0;
    for (int c=0;c<cols && rank<rows;++c){
      if (stop()) return false;
      int pivot=rank;
      while (pivot<rows && zero(data[pivot][c])) ++pivot;
      if (pivot==rows) continue;
      if (pivot!=rank){
        for (int j=0;j<cols;++j){
          element tmp=data[pivot][j];
          data[pivot][j]=data[rank][j];
          data[rank][j]=tmp;
        }
      }
      pivots[rank]=c;
      for (int r=0;r<rows;++r){
        if (r==rank || zero(data[r][c])) continue;
        const element factor=data[r][c];
        for (int j=0;j<cols;++j){
          element v={};
          if (j!=c && (!accumulate(v,data[rank][c],data[r][j],1) ||
                       !accumulate(v,factor,data[rank][j],-1))) return false;
          data[r][j]=v;
        }
        reduce(data[r],cols);
      }
      ++rank;
    }
    // Multiply the row by each needed conjugate. This removes one
    // generator at a time from the pivot, leaving an integer denominator.
    for (int r=0;r<rank;++r){
      if (stop()) return false;
      int c=pivots[r];
      bool onlyPivot=true;
      for (int j=c+1;j<cols;++j)
        if (!zero(data[r][j])) { onlyPivot=false; break; }
      if (onlyPivot){
        data[r][c]=element{};
        data[r][c].v[0]=1;
        continue;
      }
      for (int bit=1;bit<terms;bit*=2){
        element conjugate=data[r][c];
        bool needed=false;
        for (int k=bit;k<terms;++k){
          if ((k&bit) && conjugate.v[k]){
            conjugate.v[k]=-conjugate.v[k];
            needed=true;
          }
        }
        if (!needed) continue;
        for (int j=c;j<cols;++j){
          element v={};
          if (!accumulate(v,data[r][j],conjugate,1)) return false;
          data[r][j]=v;
        }
        reduce(data[r]+c,cols-c);
      }
      if (!data[r][c].v[0]) return false;
    }
    return true;
  }
};

} // namespace giac
