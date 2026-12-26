#include "../../System/applications/user/workbench/AnalysisDynamics.h"
using namespace study::sys;
extern "C" {
int analysis_roots(const double *p,double *out) {
    double a[4];for(int j=0;j<4;++j)a[j]=p[j];
    Roots r;if(!roots(a,r))return -1;
    for(unsigned j=0;j<r.count;++j){out[2*j]=r.value[j].r;out[2*j+1]=r.value[j].i;}
    return int(r.count);
}
int analysis_locus(const double *b,const double *a,double k,double *out) {
    Model m;for(int j=0;j<4;++j){m.a[j]=a[j];m.b[j]=b[j];}
    Roots r;if(!locus(m,k,r))return -1;
    for(unsigned j=0;j<r.count;++j){out[2*j]=r.value[j].r;out[2*j+1]=r.value[j].i;}
    return int(r.count);
}
int analysis_step(const double *b,const double *a,double t,double *out,unsigned n) {
    Model m;for(int j=0;j<4;++j){m.a[j]=a[j];m.b[j]=b[j];}
    return stepSamples(m,t,out,n);
}
}
