// GPL-3.0-or-later
#pragma once

#include <stdint.h>

namespace hp_tiny_inverse {
constexpr int order_limit=5;
constexpr int coefficient_limit=31;
constexpr int32_t minor_limit=1600000000;
using Matrix=int32_t[order_limit][order_limit];
enum Result {Fallback,Done,Stopped};

// Fraction-free Gauss-Jordan on [A|I]. The pivot row is kept; every
// other row is replaced by (pivot*row - a[row,pivotcol]*pivotrow)/previous.
// The sign of prior pivots is retained, and swaps include the right side.
// Caller still verifies A*B == denominator*I before constructing a result.
template<class Stop>
Result solve(const Matrix &input,int n,Matrix &inverse,int32_t &denominator,
             const Stop &stop) {
  if (n<2 || n>order_limit) return Fallback;
  int32_t a[order_limit][2*order_limit];
  for (int i=0;i<n;++i) {
    for (int j=0;j<n;++j) {
      if (input[i][j]<-coefficient_limit || input[i][j]>coefficient_limit)
        return Fallback;
      a[i][j]=input[i][j];
      a[i][j+n]=int(i==j);
    }
  }
  int32_t previous=1;
  for (int k=0;k<n;++k) {
    if (stop()) return Stopped;
    int row=k;
    for (;row<n && !a[row][k];++row) {}
    if (row==n) return Fallback;
    if (row!=k) for (int col=0;col<2*n;++col) {
      const int32_t t=a[row][col];
      a[row][col]=a[k][col];a[k][col]=t;
    }
    const int32_t pivot=a[k][k];
    for (int i=0;i<n;++i) {
      if (i==k) continue;
      if (stop()) return Stopped;
      const int32_t leading=a[i][k];
      if (!leading && pivot==previous) continue;
      for (int j=0;j<2*n;++j) {
        if (j==k) continue;
        // |pivot|, |a[i][j]|, |leading| and |a[k][j]| <= minor_limit.
        // Twice its square is < INT64_MAX. Guard the resulting minor
        // on *every* write, not merely the initial matrix entries.
        const int64_t v=int64_t(pivot)*a[i][j]-int64_t(leading)*a[k][j];
        int64_t q;
        if (previous==1) q=v;
        else if (previous==-1) q=-v;
        else if (v>=-INT32_MAX && v<=INT32_MAX) q=int32_t(v)/previous;
        else q=v/previous;
        if (q<-minor_limit || q>minor_limit || q*previous!=v) return Fallback;
        a[i][j]=int32_t(q);
      }
      a[i][k]=0;
    }
    previous=pivot;
  }
  // More than a check on divisibility: verify the original, unmodified
  // input. A false result must never expose partial arithmetic.
  for (int i=0;i<n;++i) {
    if (stop()) return Stopped;
    for (int j=0;j<n;++j) {
      if (a[i][j]!=(i==j ? previous : 0)) return Fallback;
      int64_t x=0;
      for (int k=0;k<n;++k)
        x+=int64_t(input[i][k])*a[k][j+n];
      if (x!=(i==j ? previous : 0)) return Fallback;
    }
  }
  if (stop()) return Stopped;
  for (int i=0;i<n;++i)
    for (int j=0;j<n;++j)
      inverse[i][j]=a[i][j+n];
  denominator=previous;
  return Done;
}
} // namespace hp_tiny_inverse

