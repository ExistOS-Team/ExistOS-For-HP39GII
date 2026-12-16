#include "../../Libs/src/khicas/small_rref.h"
#include "../../Libs/src/khicas/small_radical.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <random>

using giac::small_rref;

static long double value(const small_rref &m, int i, int j) {
    long double sum = 0;
    for (int k = 0; k < m.terms; ++k)
        sum += m.data[i][j].v[k] * sqrtl(m.rad[k]);
    return sum;
}

static void radicals() {
    using Field = giac::small_radical;
    Field f;
    Field::number x, y, z;
    auto keepGoing = []() { return false; };
    f.init();
    assert(!f.literal(x, INT32_MIN) && !f.literal(x, 1, 0));
    assert(!f.literal(x, 1, 1, 32768));
    assert(f.literal(x, 0) && !f.invert(x, keepGoing));
    assert(f.literal(x, INT32_MAX) && !f.multiply(x, x));
    assert(f.literal(x, INT32_MAX) && !f.add(x, x));
    assert(f.literal(x, 1, INT32_MAX) && f.literal(y, 1, 2) && !f.add(x, y));
    assert(f.literal(x, 1, 1, 2) && !f.invert(x, []() { return true; }));
    assert(f.literal(x, 1, 1, 3*5*7) && !f.literal(x, 1, 1, 11));
    assert(f.literal(x, -1) && !f.denest(x));
    // The leading sign must select the positive root even under cancellation.
    for (int sign: {-1, 1}) {
        f.init();
        assert(f.literal(x, 5) && f.literal(y, 2*sign, 1, 6) && f.add(x, y));
        assert(f.denest(x) && f.literal(y, 1, 1, 3) && f.literal(z, sign, 1, 2));
        assert(f.add(y, z) && x.den == y.den);
        for (int i = 0; i < f.terms; ++i) assert(x.num.v[i] == y.num.v[i]);
    }
    // Check each accepted inverse by exact multiplication. A representable
    // input need not have a representable intermediate during conjugation.
    std::mt19937 rng(3901);
    int passed = 0;
    const int roots[] = {1, 2, 3, 5, 6, 7, 10, 15};
    for (int test = 0; test < 2000; ++test) {
        f.init();
        assert(f.literal(x, 0));
        for (int i = 0; i < 4; ++i) {
            int a = int(rng()%7)-3, b = 1 + int(rng()%3), d = roots[rng()%8];
            assert(f.literal(y, a, b, d) && f.add(x, y));
        }
        if (f.zero(x.num)) {
            assert(!f.invert(x, keepGoing));
            continue;
        }
        y = x;
        if (!f.invert(y, keepGoing) || !f.multiply(x, y)) continue;
        assert(x.den == 1 && x.num.v[0] == 1);
        for (int i = 1; i < f.terms; ++i) assert(!x.num.v[i]);
        ++passed;
    }
    assert(passed > 1200);
    printf("PASS %d exact radical inverse identities plus bounds and cancellation\n", passed);
}

// Exercise the guarded forward-only path independently of the production
// dyadic gate: row exchange, late rejection, cancellation, rank deficiency,
// and a non-square system that must still return its nontrivial column.
static void guarded() {
    auto accept=[](const small_rref &, int, int, int){return true;};
    auto stop=[](){return false;};
    small_rref a;
    a.init();
    const int roots[2][2]={{2,3},{5,7}};
    for (int i=0;i<2;i++) for (int j=0;j<2;j++)
        assert(a.set(i,j,32767-i*2-j,roots[i][j]));
    assert(a.terms==16);
    small_rref b=a;
    assert(!b.solve(2,2,stop,[](const small_rref &,int,int col,int){return col==0;}));
    for (int cut=0;cut<4;cut++) {
        b=a;
        int n=0;
        assert(!b.solve(2,2,[&](){return n++==cut;},accept));
    }
    assert(a.solve(2,2,stop,accept));
    for (int i=0;i<2;i++) for (int j=0;j<2;j++) for (int k=0;k<a.terms;k++)
        assert(a.data[i][j].v[k]==(i==j && !k));
    a.init();
    assert(a.set(0,1,1,2) && a.set(1,0,1,3));
    assert(a.solve(2,2,stop,accept));
    assert(a.data[0][0].v[0]==1 && a.data[1][1].v[0]==1);
    a.init();
    for (int i=0;i<2;i++) assert(a.set(i,0,1,2) && a.set(i,1,1,3));
    assert(!a.solve(2,2,stop,accept));
    a.init();
    assert(a.set(0,0,1,2) && a.set(1,1,1,3) && a.set(1,2,2,3));
    assert(a.solve(2,3,stop,accept));
    assert(a.data[1][2].v[0]==2*a.data[1][1].v[0] && a.data[1][1].v[0]);
    puts("PASS guarded square/rectangular RREF, rejection, cancellation");
}

int main() {
    guarded();
    radicals();
    small_rref m;
    auto keepGoing = []() { return false; };
    m.init();
    for (int d = 1; d < 32768; ++d) {
        m.init();
        if (m.set(0, 0, 1, d))
            assert(fabsl(value(m, 0, 0) - sqrtl(d)) < 1e-12L);
    }
    m.init();
    assert(!m.set(-1, 0, 1, 1));
    assert(!m.set(0, small_rref::max_cols, 1, 1));
    assert(m.set(0, 0, 0, 2*3*5*7*11));
    assert(m.terms == 1 && m.zero(m.data[0][0]));
    assert(!m.solve(-1, 1, keepGoing));
    assert(!m.solve(1, small_rref::max_cols + 1, keepGoing));
    assert(!m.set(0, 0, INT32_MIN, 1));
    assert(!m.set(0, 0, INT32_MAX, 4));
    assert(!m.set(0, 0, 1, 2*3*5*7*11));
    m.init();
    assert(m.set(0, 0, INT32_MAX, 1) && m.set(0, 1, 1, 1));
    assert(m.set(1, 0, 1, 1) && m.set(1, 1, 2, 1));
    assert(!m.solve(2, 2, keepGoing));
    assert(!m.solve(2, 2, []() { return true; }));

    // Verify the exact row scaling used by the HP39 front end.
    m.init();
    small_rref::cell row[] = {{1,2,1}, {-3,4,2}, {1,3,1}};
    assert(m.set_row(0,3,row));
    assert(m.data[0][0].v[0]==6 && m.data[0][1].v[1]==-9 && m.data[0][2].v[0]==4);
    assert(m.solve(1,3,keepGoing));
    small_rref::cell large[] = {{1,INT32_MAX,1}, {-1,INT32_MAX,1}, {1,1,1}};
    assert(m.set_row(0,3,large));
    assert(m.data[0][2].v[0]==INT32_MAX);
    large[2].num=-2;
    assert(!m.set_row(0,3,large)); // scaled coefficient
    large[2].num=1;
    large[2].den=2;
    assert(!m.set_row(0,3,large)); // LCM
    large[2].den=0;
    assert(!m.set_row(0,3,large));
    large[2].den=-1;
    assert(!m.set_row(0,3,large));
    // Dividing the shared factor before multiplication keeps this LCM in range.
    small_rref::cell shared[] = {{1,1000000000,1}, {1,1500000000,1}};
    assert(!m.set_row(0,2,shared));
    shared[0].den=500000000;
    assert(m.set_row(0,2,shared));
    assert(m.data[0][0].v[0]==3 && m.data[0][1].v[0]==1);

    // Compare the exact integer coefficient kernel against independent
    // floating-point elimination with maximum-magnitude pivoting.
    std::mt19937 rng(39);
    const int roots[] = {1, 1, 1, 2, 3, 5, 6, 7, 10, 15};
    int completed = 0;
    for (int test = 0; test < 5000; ++test) {
        m.init();
        int rows = 1 + rng()%5, cols = 1 + rng()%6;
        long double a[5][6] = {};
        for (int i = 0; i < rows; ++i) {
            for (int j = 0; j < cols; ++j) {
                int root = roots[rng()%10], coeff = int(rng()%5)-2;
                assert(m.set(i, j, coeff, root));
                a[i][j] = coeff * sqrtl(root);
            }
        }
        if (!m.solve(rows, cols, keepGoing)) continue;
        ++completed;
        int rank = 0;
        for (int j = 0; j < cols && rank < rows; ++j) {
            int p = rank;
            for (int i = rank+1; i < rows; ++i)
                if (fabsl(a[i][j]) > fabsl(a[p][j])) p = i;
            if (fabsl(a[p][j]) < 1e-12L) continue;
            std::swap(a[p], a[rank]);
            long double v = a[rank][j];
            for (int k = 0; k < cols; ++k) a[rank][k] /= v;
            for (int i = 0; i < rows; ++i) {
                if (i == rank) continue;
                v = a[i][j];
                for (int k = 0; k < cols; ++k) a[i][k] -= v*a[rank][k];
            }
            ++rank;
        }
        for (int i = 0; i < rows; ++i) {
            int denom = 0;
            for (int j = 0; j < cols; ++j) {
                if (!denom && !m.zero(m.data[i][j])) {
                    denom = m.data[i][j].v[0];
                    assert(denom);
                    for (int k = 1; k < m.terms; ++k) assert(!m.data[i][j].v[k]);
                }
                long double result = denom ? value(m, i, j)/denom : 0;
                assert(fabsl(a[i][j]-result) < 1e-9L*(1+fabsl(result)));
            }
        }
    }
    assert(completed > 3000);
    printf("PASS RREF %d comparisons, %d checked fallbacks\n", completed, 5000-completed);
}
