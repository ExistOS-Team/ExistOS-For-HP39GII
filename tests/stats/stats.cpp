#include "../../System/applications/user/calc/CalcResidual.h"
#include "../../System/applications/user/calc/CalcDecimal.h"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <cfloat>
#include <cstdio>
#include <limits>
#include <random>

static bool near(double got, long double ref, long double scale = 0) {
    return std::isfinite(got) && std::fabs(got-ref) <=
           2e-14L * std::max(std::fabs(ref), std::fabs(scale)) + 1e-322L;
}

static void boxOracle(const CalcStats &s, bool y) {
    double sorted[24];
    for (int i=0; i<s.n; ++i) sorted[i]=s.pair[i][y];
    std::sort(sorted,sorted+s.n);
    unsigned char before[sizeof s];
    memcpy(before,&s,sizeof s);
    calc_stats::Box b;
    assert(calc_stats::box(s,y,b));
    assert(!memcmp(&s,before,sizeof s));
    const long double ref[] = {sorted[int(std::ceil(s.n*0.25))-1],
        ((long double)sorted[s.n/2]+sorted[(s.n-1)/2])/2,
        sorted[int(std::ceil(s.n*0.75))-1]};
    assert(b.belowRange == (ref[1]!=0 && double(ref[1])==0));
    for (int i=0; i<3; ++i) {
        assert(b.value[i]==double(ref[i]));
        long double span=(long double)sorted[s.n-1]-sorted[0];
        long double pos=span ? (ref[i]-sorted[0])/span : .5L;
        assert(std::fabs(b.mark[i]-pos*255)<=0.50001L);
        if (i>0) assert(b.mark[i-1]<=b.mark[i]);
    }
}

static void boxes() {
    calc_stats::Box b;
    CalcStats s{};
    assert(!calc_stats::box(s,false,b));
    s.n=25;
    assert(!calc_stats::box(s,false,b));
    s.n=1; s.pair[0][0]=INFINITY;
    assert(!calc_stats::box(s,false,b) && !calc_stats::box(s,true,b));
    auto one=[&](std::initializer_list<double> list, double a, double m, double c) {
        double v[24];
        std::copy(list.begin(),list.end(),v);
        assert(calc_stats::summarize(v,nullptr,list.size(),0,s));
        assert(calc_stats::box(s,false,b));
        assert(!calc_stats::box(s,true,b));
        assert(b.value[0]==a && b.value[1]==m && b.value[2]==c);
        boxOracle(s,false);
    };
    one({4},4,4,4);
    one({2,1},1,1.5,2);
    one({3,1,2,4},1,2.5,3);
    one({1,1,1,1,1},1,1,1);
    one({1000,3,1,2,4},2,3,4);
    one({-DBL_MAX,DBL_MAX},-DBL_MAX,0,DBL_MAX);
    one({DBL_MAX,DBL_MAX/2},DBL_MAX/2,DBL_MAX*.75,DBL_MAX);
    for (double x : {0.,1.,std::ldexp(1.,50),-std::ldexp(1.,50)}) {
        double y=std::nextafter(x,INFINITY);
        one({y,x},x,(x+y)*.5,y);
        assert(b.mark[1]==128);
    }
}

// Independent long double reference around the first observation. This checks
// offsets, not just origin-centered data. Product exponents stay in ±850.
static void check(double x[], double y[], int n) {
    long double xm = 0, ym = 0;
    for (int i=0; i<n; ++i) {
        xm += (long double)x[i]-x[0];
        ym += (long double)y[i]-y[0];
    }
    xm /= n; ym /= n;
    long double xx=0, yy=0, xy=0;
    for (int i=0; i<n; ++i) {
        const long double dx = ((long double)x[i]-x[0])-xm;
        const long double dy = ((long double)y[i]-y[0])-ym;
        xx += dx*dx; yy += dy*dy; xy += dx*dy;
    }
    xm += x[0]; ym += y[0];
    const double xmin = *std::min_element(x,x+n), xmax = *std::max_element(x,x+n);
    const double ymin = *std::min_element(y,y+n), ymax = *std::max_element(y,y+n);
    CalcStats s;
    assert(calc_stats::summarize(x,y,n,2,s));
    assert(s.n == n && s.ySlot == 2);
    boxOracle(s,false); boxOracle(s,true);
    assert(xmin == s.x.low && xmax == s.x.high && ymin == s.y.low && ymax == s.y.high);
    assert(near(s.x.mean,xm,xmax-xmin) && near(s.y.mean,ym,ymax-ymin));
    assert(near(s.x.population,std::sqrt(xx/n)) && near(s.y.population,std::sqrt(yy/n)));
    if (n>1) {
        assert(near(s.x.sample,std::sqrt(xx/(n-1))));
        assert(near(s.y.sample,std::sqrt(yy/(n-1))));
    } else assert(std::isnan(s.x.sample) && std::isnan(s.y.sample));
    if (xx) {
        const long double m = xy/xx;
        assert(near(s.slope,m,std::sqrt(yy/xx)));
        assert(near(s.intercept,ym-m*xm,std::fabs(ym)+std::fabs(xm)*std::sqrt(yy/xx)+ymax-ymin));
        assert(s.line[0] <= s.line[2]);
    } else assert(std::isnan(s.slope) && std::isnan(s.intercept));
    if (xx && yy) {
        assert(near(s.r,xy/std::sqrt(xx*yy),1));
        assert(s.r >= -1 && s.r <= 1);
    } else assert(std::isnan(s.r));
    for (int i=0; i<n; ++i) {
        const double xp = xmin == xmax ? .5 : (s.pair[i][0]-xmin)/(xmax-xmin);
        const double yp = ymin == ymax ? .5 : (s.pair[i][1]-ymin)/(ymax-ymin);
        assert(std::fabs(s.point[i][0] - xp*255) <= 0.5001);
        assert(std::fabs(s.point[i][1] - yp*255) <= 0.5001);
    }
}

static void decimals() {
    unsigned total=0;
    auto compare=[&](double x,int digits) {
        char got[32],ref[32];
        calc_decimal::format(got,x,digits);
        int n=std::snprintf(ref,sizeof ref,"%.*g",digits,x);
        assert(n>0 && n<=24 && !std::strcmp(got,ref));
        ++total;
    };
    std::mt19937_64 bits(0x39);
    for (int i=0; i<50000; ++i) {
        double value;
        uint64_t b=bits();
        std::memcpy(&value,&b,8);
        compare(value,1+int(bits()%17));
    }
    for (double x : {0., -0., 1.25, 1.75, 123450., 999.5, 0.00009995, 1e-5, 1e-4,
                     DBL_MAX, -DBL_MAX, DBL_MIN, -DBL_MIN, std::numeric_limits<double>::denorm_min(),
                     9007199254740991., 9007199254740992., double(INFINITY), double(NAN)}) {
        for (int d=1; d<=17; ++d) {
            compare(x,d);
            compare(std::nextafter(x,INFINITY),d);
            compare(std::nextafter(x,-INFINITY),d);
        }
    }
    printf("PASS %u decimal UI strings vs %%g\n",total);
}

static void residualOracle() {
    using calc_stats::residuals;
    using calc_stats::summarize;
    calc_stats::Residuals r;
    CalcStats s={};
    assert(!residuals(s,r));
    double x[]={0,0,0,1},y[]={DBL_MAX,-DBL_MAX,-DBL_MAX,DBL_MAX};
    assert(summarize(x,y,4,1,s) && residuals(s,r));
    assert(r.peak==0 && !std::isfinite(r.value(0)) && r.raw[0]>0 && !r.uncertain(0));
    double u[]={0,0,1},v[]={0,std::numeric_limits<double>::denorm_min(),0};
    assert(summarize(u,v,3,1,s) && residuals(s,r));
    assert(r.peak==0 && r.raw[0]<0 && !r.value(0) && !r.uncertain(0));
    double x0[]={0,0}, y0[]={1,2};
    assert(summarize(x0,y0,2,1,s) && !residuals(s,r));
    assert(summarize(x0,y0,1,1,s) && !residuals(s,r));
    assert(summarize(x0,nullptr,2,0,s) && !residuals(s,r));
    std::mt19937 seed(2439);
    int exact=0, roundoff=0, tested=0;
    for (int test=0; test<7200; ++test) {
        const int n=2+int(seed()%23);
        double xs[24],ys[24];
        const int size=16384/n;
        constexpr double big=9007199254740992.0;
        for (int i=0; i<n; ++i) {
            const int a=i<2 ? (i ? size : 0) : int(seed()%(size+1));
            const int b=test%3 ? int(seed()%(size+1)) : size-a;
            switch(test%6) {
            case 0: xs[i]=a-big; ys[i]=big-b; break;
            case 1: xs[i]=big-a; ys[i]=b-big; break;
            case 2: xs[i]=a/13.0; ys[i]=b/11.0; break;
            case 3: xs[i]=a/7.0; ys[i]=.7*xs[i]+1.1; break;
            case 4: xs[i]=a*1e-300; ys[i]=b*1e290; break;
            default:xs[i]=a*1e290; ys[i]=b*1e-300; break;
            }
        }
        assert(summarize(xs,ys,n,1,s));
        CalcStats saved;
        memcpy(&saved,&s,sizeof(s));
        assert(residuals(s,r));
        assert(!memcmp(&saved,&s,sizeof(s)));
        // Pairwise differences instead of the implementation's centered
        // normal equations. Power scaling protects even narrow long doubles.
        int ex=0,ey=0;
        std::frexp(std::max(std::fabs(s.x.low),std::fabs(s.x.high)),&ex);
        std::frexp(std::max(std::fabs(s.y.low),std::fabs(s.y.high)),&ey);
        auto delta=[&](int i,int j,int axis) {
            const int scale=axis ? -ey : -ex;
            return std::ldexp((long double)s.pair[i][axis],scale)-
                   std::ldexp((long double)s.pair[j][axis],scale);
        };
        long double d=0,p=0;
        for (int i=0; i<n; ++i) for (int j=0; j<i; ++j) {
            d+=delta(i,j,0)*delta(i,j,0);
            p+=delta(i,j,0)*delta(i,j,1);
        }
        assert(d>0);
        const long double span=std::ldexp((long double)s.y.high,-ey)-
                               std::ldexp((long double)s.y.low,-ey);
        long double mx=0;
        int k=0;
        for (int i=0; i<n; ++i) {
            long double ref=0;
            for (int j=0; j<n; ++j)
                ref+=delta(i,j,1)-delta(i,j,0)*(p/d);
            ref/=n;
            assert(r.at(s,i)==r.raw[i]);
            assert(r.height(r.raw[i])>=36 && r.height(r.raw[i])<=78);
            const long double got=std::ldexp((long double)r.value(i),-ey);
            assert(std::fabs(got-ref)<3e-14L*span+1e-34L);
            if (std::fabs(ref)>mx) { mx=std::fabs(ref); k=i; }
            assert(std::fabs(r.raw[i])<=std::fabs(r.raw[r.peak]));
            if (test%6==0) assert(r.raw[i]==0);
        }
        const long double peak=std::ldexp(std::fabs((long double)r.value(r.peak)),-ey);
        if (k!=r.peak) assert(std::fabs(peak-mx)<6e-14L*span+1e-34L);
        if (r.denominator) ++exact;
        if (r.uncertain(r.peak)) ++roundoff;
        if (test%6==3 && n>2) assert(r.uncertain(r.peak));
        ++tested;
    }
    assert(exact>=2400 && roundoff>1000);
    printf("PASS %d independent residual projections, %d exact, %d near roundoff; no-fit, extremes and order\n",
           tested,exact,roundoff);
}

int main() {
    residualOracle();
    decimals();
    boxes();
    double x[24]={}, y[24]={};
    CalcStats s;
    using calc_stats::summarize;
    assert(!summarize(x,y,0,0,s) && !summarize(x,y,25,1,s));
    assert(!summarize(x,x,1,2,s) && !summarize(x,nullptr,1,2,s));
    assert(!summarize(x,y,1,10,s) && !summarize(nullptr,y,1,0,s));
    x[0] = INFINITY;
    assert(!summarize(x,y,1,0,s));
    x[0] = 0; y[0] = NAN;
    assert(!summarize(x,y,1,1,s));
    assert(summarize(x,nullptr,1,0,s) && std::isnan(s.x.sample) && !s.x.population);
    x[0] = DBL_MAX; x[1] = -DBL_MAX;
    assert(summarize(x,nullptr,2,0,s) && !s.x.mean && s.x.population == DBL_MAX);
    assert(std::isinf(s.x.sample));
    x[0] = 1e300; x[1] = 1e-200; x[2] = -1e300;
    assert(summarize(x,nullptr,3,0,s) && near(s.x.mean, 1e-200L/3));
    x[0] = 1.0; x[1] = std::nextafter(1.0,2.0);
    assert(summarize(x,nullptr,2,0,s) && s.x.population == DBL_EPSILON/2);
    x[0] = 0; x[1] = std::numeric_limits<double>::denorm_min();
    assert(summarize(x,nullptr,2,0,s) && std::isinf(s.x.population));
    for (int i=0; i<24; ++i) {
        x[i] = 1e15+i;
        y[i] = 3*x[i]+2;
    }
    assert(summarize(x,y,24,9,s) && s.intercept == 2 && s.slope == 3 && s.r == 1);
    std::mt19937 rng(39);
    for (int trial=0; trial<6000; ++trial) {
        const int n = 1+int(rng()%24);
        const int xe = int(rng()%801)-400, ye = int(rng()%801)-400;
        for (int i=0; i<n; ++i) {
            const int xi = trial%11 ? int(rng()%101)-50 : 0;
            const int yi = trial%13 ? int(rng()%101)-50 : 0;
            x[i] = std::ldexp((trial&1 ? 1e15 : 0.0)+xi,xe);
            y[i] = std::ldexp((trial&2 ? -1e15 : 0.0)+yi,ye);
        }
        check(x,y,n);
    }
    puts("PASS 12000 quartile columns, 6000 paired statistics, range, degeneracy, shift and trace cases");
}
