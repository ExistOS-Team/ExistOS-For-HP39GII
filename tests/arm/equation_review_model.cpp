// Standalone check of componentwise residual; not an ARM UI test.
#include "../../System/applications/user/workbench/EquationMath.h"
#include <cassert>
#include <cstdio>
#include <random>
using namespace study;
int main() {
    double a[4][5]={{.01,-1e-5,1e8},{100,0,1e-8}};
    EquationWork w{}; Answers out{};
    assert(linear(a,2,w,out)==Issue::OK);
    printf("Old solver accepted x=%.17g y=%.17g, absolute max residual %.17g\n",out.x[0],out.x[1],out.error[0]);
    LineCheck c;
    assert(checkLine(a[1],out.x,2,c));
    printf("Row 2 substituted LHS %.17g RHS %.17g residual %.17g relative %.17g\n",c.lhs,c.rhs,c.residual,c.relative);
    assert(out.x[0]==0&&c.relative==1.0);
    double zeros[]={1.,0.,0.};double x0[]={0.,0.};
    assert(checkLine(zeros,x0,2,c)&&c.zeroScale&&c.residual==0);
    double nonzero[]={1.,0.,2.};assert(checkLine(nonzero,x0,2,c)&&!c.zeroScale&&c.relative==1);
    double system[]={2,1,-1,8},x[]={2,3,-1};
    assert(checkLine(system,x,3,c)&&c.residual==0&&c.relative==0);
    for(double f:{1e-6,1e6}) {
      double row[4]; for(unsigned i=0;i<4;++i)row[i]=system[i]*f;
      assert(checkLine(row,x,3,c)&&fabs(c.relative)<2e-16);
    }
    // Display-rounded pi and terms: compensate low product words. An
    // internal arithmetic residual of zero is not an exactness claim.
    double cancellation[]={1e8,1.23456789,1e8};double s[]={1.,1e-10};
    assert(checkLine(cancellation,s,2,c));
    assert(fabs(c.residual-1.23456789e-10)<1e-25);
    double bad[]={1e101,0};
    assert(!checkLine(nonzero,bad,2,c));
    std::mt19937 gen(20261223);std::uniform_real_distribution<double> d(-10,10);
    for(unsigned i=0;i<1000;++i) {
        const unsigned n=2+i%3;
        double row[5],sol[4];
        long double reference=0,den=0;
        for(unsigned j=0;j<n;++j) {
            row[j]=d(gen);sol[j]=d(gen);reference+=(long double)row[j]*sol[j];den+=fabs((long double)row[j]*sol[j]);
        }
        row[n]=d(gen);reference-=row[n];den+=fabs((long double)row[n]);
        assert(checkLine(row,sol,n,c));
        assert(fabs((long double)c.residual-reference)<2e-13L);
        assert(fabs((long double)c.relative-fabsl(reference)/den)<2e-15L);
    }
    puts("PASS: componentwise model: counterexample, zero scale, nonzero RHS, row scaling, cancellation, range and 1000 randomized rows");
}
