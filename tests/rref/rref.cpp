#include "../../Libs/src/khicas/small_rref.h"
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

int main() {
    small_rref m;
    auto keepGoing = []() { return false; };
    m.init();
    for (int d = 1; d < 32768; ++d) {
        m.init();
        if (m.set(0, 0, 1, d))
            assert(fabsl(value(m, 0, 0) - sqrtl(d)) < 1e-12L);
    }
    m.init();
    assert(!m.set(0, 0, INT32_MIN, 1));
    assert(!m.set(0, 0, INT32_MAX, 4));
    assert(!m.set(0, 0, 1, 2*3*5*7*11));
    m.init();
    assert(m.set(0, 0, INT32_MAX, 1) && m.set(0, 1, 1, 1));
    assert(m.set(1, 0, 1, 1) && m.set(1, 1, 2, 1));
    assert(!m.solve(2, 2, keepGoing));
    assert(!m.solve(2, 2, []() { return true; }));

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
