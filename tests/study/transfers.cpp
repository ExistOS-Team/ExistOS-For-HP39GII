#include "Transfers.h"
#include "MeanTest.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <string>
#include <initializer_list>

extern "C" { bool ui_language_zh = false; }

namespace {
void transfers() {
    using namespace transfer;
    Clip clip="kept";
    assert(!number(clip,NAN) && !number(clip,INFINITY) && !number(clip,DBL_MIN/2));
    const double bad[]={2,3,4,5,6,-INFINITY};
    assert(!numbers(clip,bad,6) && !strcmp(clip,"kept"));
    const double narrow[]={1e14,1e14+.1},spread[]={1e14,1e14+.5};
    assert(!numbers(clip,narrow,2) && !strcmp(clip,"kept"));
    assert(numbers(clip,spread,2));
    assert(number(clip,-2) && !strcmp(clip,"(-2.0)"));
    CalcGrid g{};
    double extremes[]={DBL_MAX,DBL_MIN,-DBL_MAX,-DBL_MIN,0.,-0.};
    assert(numbers(clip,extremes,6) && grid(clip,g) && g.rows==6 && g.cols==1);
    for (int i=0;i<6;++i) {
        double x;
        assert(study::parseDecimal(g.cell(i,0),x) && x==extremes[i] &&
               std::signbit(x)==std::signbit(extremes[i]));
    }
    char field16[16]="kept";
    assert(field(nullptr,field16)==Read::Empty);
    for (auto s: {"()","(-)","2x","sqrt(2)","2.3.4","1e","0e+","3/0","-1/0","1/2/3",
                  "x:=1","0x10","nan","(-2)+(3)","1e-500","1e500","12345678901234567890123456"}) {
        assert(field(s,field16)==Read::Invalid && !strcmp(field16,"kept"));
    }
    assert(field(" (-2.0) ",field16)==Read::ExactText && !strcmp(field16,"-2.0"));
    assert(field("2E-03",field16)==Read::ExactText && !strcmp(field16,"2e-03"));
    assert(field("-1/4",field16)==Read::Approx && !strcmp(field16,"-0.25"));
    assert(field("1.2345678901234567e-30",field16)==Read::Approx);
    assert(std::fabs(std::strtod(field16,nullptr)/1.2345678901234567e-30-1)<1e-10);
    for (int mat=0;mat<2;++mat) {
        g.matrix=mat;
        for (int r=1;r<=(mat?5:24);++r) for (int c=1;c<=(mat?5:1);++c) {
            std::string s=mat?"matrix[":"list[";
            for (int i=0;i<r;++i) {
                if (i) s+=",";
                if (mat) s+="[";
                for (int j=0;j<c;++j) {
                    if (j) s+=",";
                    s+=std::to_string(i*5+j);
                }
                if (mat) s+="]";
            }
            s+="]";
            assert(grid(s.c_str(),g) && g.rows==r && g.cols==c);
            for (int i=0;i<r;++i) for (int j=0;j<c;++j)
                assert(g.cell(i,j)==std::to_string(i*5+j));
            g.sizes[g.slot]=1;
            assert(!grid(s.c_str(),g));g.sizes[g.slot]=0;
        }
        const auto old=g;
        for (auto s: {"","[]","[1,,2]","[1,2,]","[1,2]x","[1,2];","[a:=1]","[1,1/0]","[001]",
                      "[[1,2],[1]]","[[1],]","[[1,]]","[[1],[2],[3],[4],[5],[6]]",
                      "[[1,2,3,4,5,6]]","[1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25]",
                      "[12345678901234567890123456]","[[]]","[[[1]]]","matrix[2]","list[[2]]"}) {
            assert(!grid(s,g) && !memcmp(&old,&g,sizeof(g)));
        }
    }
    assert(grid(" [[ -1/3, (2E-8) ],[0,1234567890123456789012345]] ",g));
    assert(!strcmp(g.cell(0,0),"-1/3") && !strcmp(g.cell(0,1),"2e-8"));
    assert(!strcmp(g.cell(1,1),"1234567890123456789012345"));
    double x[]={1,2,3},y[]={1,-1,-3};
    CalcStats fit;
    assert(calc_stats::summarize(x,y,3,2,fit));
    assert(line(clip,fit) && !strcmp(clip,"(-2.0*x+3.0)"));
    fit.x.mean=1e14;fit.x.low=fit.x.mean-1;fit.x.high=fit.x.mean+1;
    assert(!line(clip,fit) && !strcmp(clip,"(-2.0*x+3.0)"));
}

// Independent Student CDF: t=sqrt(df)*tan(theta), so integrate
// cos(theta)^(df-1) using reduction by 2. No beta/gamma code here.
long double integral(int k,long double theta) {
    if (!k) return theta;
    const auto s=sinl(theta);
    if (k==1) return s;
    return (s*powl(cosl(theta),k-1)+(k-1)*integral(k-2,theta))/k;
}
long double cdf(int df,long double t) {
    return .5L+.5L*integral(df-1,atanl(t/sqrtl(df)))/integral(df-1,acosl(0));
}
int calls, stopAt;
bool stop() {return ++calls==stopAt;}
void meanTests() {
    using T=study::MeanTest;
    T f{};strcpy(f.nullMean,"0");
    CalcStats s{};
    assert(f.run(s,false,nullptr) && !f.result);
    int cases=0;
    for (int n=2;n<=24;++n) for (int scale: {-120,0,120}) {
        const double unit=std::pow(10.,scale);
        double x[24],y[24];
        for (int j=0;j<n;++j) {x[j]=(j-0.5*n)*unit;y[j]=x[j]*(-3);}
        assert(calc_stats::summarize(x,y,n,2,s));
        for (int j=0;j<2;++j) for (int i=0;i<3;++i) {
            const long double se=sqrtl((n+1)/12.L)*(j?-3:1)*unit;
            const long double mean=-.5L*unit*(j?-3:1);
            const long double t=mean/fabsl(se);
            const auto lower=cdf(n-1,t);
            const auto p=i==0 ? 2*cdf(n-1,-fabsl(t)) : i==1?lower:1-lower;
            assert(!f.run(s,j,nullptr) && f.result);
            assert(fabsl(f.t-t)<1e-12 && fabsl(f.p-p)<2e-12);
            assert(fabsl(cdf(n-1,(f.high-mean)/fabsl(se))-.975L)<1e-12);
            assert(fabsl(cdf(n-1,(f.low-mean)/fabsl(se))-.025L)<1e-12);
            f.next();++cases;
        }
    }
    // Cancel using the route's first and last observable checkpoints.
    // The fixed CI calculation no longer needs intermediate inverse probes.
    assert(!f.run(s,false,stop) && f.result && calls>=2);
    const int checkpoints=calls;
    for (int at : {1,checkpoints}) {
        calls=0;stopAt=at;
        const char *message=f.run(s,false,stop);
        assert(message && !strcmp(message,"Stopped. Inputs kept") && calls==at && !f.result);
        assert(!strcmp(f.nullMean,"0"));
    }
    assert(!f.run(s,false,nullptr));
    double x[]={1,1};assert(calc_stats::summarize(x,nullptr,2,0,s));
    assert(f.run(s,false,nullptr) && !f.result);
    double y[]={1,2,3};assert(calc_stats::summarize(y,nullptr,3,0,s));
    strcpy(f.nullMean,"2");assert(!f.run(s,false,nullptr) && f.t==0 && f.p==1);
    strcpy(f.nullMean,"1e");assert(f.run(s,false,nullptr) && !f.result);
    strcpy(f.nullMean,"2");assert(f.run(s,true,nullptr) && !f.result);
    printf("PASS 49 grid shapes, numeric transfer and atomic rejections, %d t tests + 95%% CI\n",cases);
}
}
int main() {transfers();meanTests();}
