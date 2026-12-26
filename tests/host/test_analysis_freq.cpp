#include "../../System/applications/user/workbench/AnalysisFreq.h"
#include <stdio.h>
#include <assert.h>
#include <initializer_list>
#include <string.h>
using namespace study::sys;
static bool close(double a,double b,double t=1e-7) {return fabs(a-b)<=t*fmax(1.,fabs(b));}
int main(int argc,char **argv) {
    if(argc>1 && !strcmp(argv[1],"batch")) {
        Model m;
        while(scanf("%lf%lf%lf%lf%lf%lf%lf%lf",&m.b[0],&m.b[1],&m.b[2],&m.b[3],&m.a[0],&m.a[1],&m.a[2],&m.a[3])==8) {
            if(!valid(m)) {puts("invalid");continue;}
            Margin r=margins(m);
            printf("%d %d %d %d %d %d %d",r.complete,r.gainCross.count,r.gainCross.continuum,r.gainCross.uncertain,r.phaseCross.count,r.phaseCross.continuum,r.phaseCross.uncertain);
            for(int j=0;j<r.gainCross.count;++j)printf(" %.17g %.17g",r.gainCross.cross[j].w,r.gainCross.cross[j].margin);
            for(int j=0;j<r.phaseCross.count;++j)printf(" %.17g %.17g",r.phaseCross.cross[j].w,r.phaseCross.cross[j].margin);
            for(double w: {0.,1e-6,.001,.3,1.,3.,100.,1e6,1e12}) {
                Cx z;if(freq(m,w,z))printf(" %.17g %.17g",z.r,z.i);else printf(" nan nan");
            }
            putchar('\n');
        }
        return 0;
    }
    Cx z; Margin m;
    Model low={{2,0,0,0},{1,1,0,0}};
    assert(valid(low)&&freq(low,1,z)&&close(z.r,1)&&close(z.i,-1));
    assert(freq(low,1e6,z)&&close(z.i,-2e-6,1e-12)&&close(z.r,2e-12,1e-15));
    m=margins(low); assert(m.complete && m.gainCross.count==1 && close(m.gainCross.cross[0].w,sqrt(3.))&&close(m.gainCross.cross[0].margin,120.)&&m.phaseCross.count==0);
    Model integrator={{2,0,0,0},{0,1,0,0}};
    m=margins(integrator);assert(!m.complete&&m.gainCross.count==1&&close(m.gainCross.cross[0].w,2.)&&close(m.gainCross.cross[0].margin,90.));
    Model third={{20,0,0,0},{1,3,3,1}};
    m=margins(third);assert(m.complete&&m.gainCross.count==1&&m.phaseCross.count==1&&close(m.phaseCross.cross[0].w,sqrt(3.))&&close(m.phaseCross.cross[0].margin,-20*log10(20./8)));
    Model tangent={{4,0,0,0},{5,2,1,0}};
    m=margins(tangent);assert(!m.complete&&m.gainCross.uncertain&&m.gainCross.count==1&&close(m.gainCross.cross[0].w,sqrt(3.)));
    Model two={{4.5,0,0,0},{5,2,1,0}};
    m=margins(two);assert(m.gainCross.count==2&&m.gainCross.cross[0].w<m.gainCross.cross[1].w);
    Model three={{sqrt(37.),sqrt(-46+2*sqrt(37.*17)),sqrt(17.),0},{1,3,3,1}};
    m=margins(three);assert(m.gainCross.count==3&&close(m.gainCross.cross[0].w,1.)&&close(m.gainCross.cross[1].w,2.)&&close(m.gainCross.cross[2].w,3.));
    Model positive={{2,0,0,0},{1,0,0,0}};
    m=margins(positive);assert(m.complete&&m.phaseCross.count==0&&!m.phaseCross.continuum);
    Model negative={{-2,0,0,0},{1,0,0,0}};
    m=margins(negative);assert(!m.complete&&m.phaseCross.continuum);
    Model allpass={{1,-1,0,0},{1,1,0,0}};
    m=margins(allpass);assert(!m.complete&&m.gainCross.continuum);
    Model zero={{0,0,0,0},{1,1,0,0}};
    m=margins(zero);assert(m.complete&&m.phaseCross.count==0&&m.gainCross.count==0);
    Model outside={{2,0,0,0},{1,1e-9,0,0}};
    m=margins(outside);assert(!m.complete&&m.gainCross.uncertain&&m.gainCross.count==0);
    Model inside={{2,0,0,0},{1,1e8,0,0}};
    m=margins(inside);assert(!m.complete&&m.gainCross.uncertain&&m.gainCross.count==0);
    Model pole={{1,0,0,0},{1,0,1,0}};
    assert(!freq(pole,1,z));m=margins(pole);assert(!m.complete);
    Model improper={{1,1,0,0},{1,0,0,0}};assert(!valid(improper));
    Model invalid={{1,0,0,0},{0,0,0,0}};assert(!valid(invalid));
    Model tooWide={{1e-25,0,0,0},{1,1,0,0}};assert(!valid(tooWide));
    Model scale={{2e100,0,0,0},{1e100,1e100,0,0}};
    assert(valid(scale)&&freq(scale,1,z)&&close(z.r,1)&&close(z.i,-1));
    puts("frequency and explicit margin edge tests PASS");return 0;
}
