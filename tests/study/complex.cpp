#include "ComplexMath.h"
#include <cassert>
#include <complex>
#include <cstdio>
#include <random>
using namespace plane;
using C=std::complex<long double>;
static long double peak;
static void same(XY z,C expected) {
    const C got(z.x,z.y);
    const long double e=std::abs(got-expected),ref=std::abs(expected);
    const long double limit=4e-14L*ref+1e-295L;
    if (e>limit) {
        std::printf("got %.17g %.17g expected %.21Lg %.21Lg err %.12Lg lim %.12Lg\n",
            z.x,z.y,expected.real(),expected.imag(),e,limit);
        std::fflush(stdout);assert(false);
    }
    if (ref && e/ref>peak) peak=e/ref;
    assert((z.x!=0 || !std::signbit(z.x)) && (z.y!=0 || !std::signbit(z.y)));
    assert(std::fabs(z.modulus()-std::abs(got))<3e-15L*std::abs(got)+1e-295L);
    if (!z.zero()) {
        assert(std::fabs(z.phase(true)-std::arg(got)*180/acosl(-1.L))<1e-11L);
        assert(std::fabs(z.phase(false)-std::arg(got))<1e-13L);
    }
}
static XY xy(double x,double y) {
    Operand a{};unsigned bad=0;const double v[2]={x,y};
    assert(a.read(v,false,bad)==Why::OK);
    return a.z;
}
static XY rt(double r,double t,bool deg) {
    Operand a{};a.polarInput=true;unsigned bad=0;const double v[2]={r,t};
    assert(a.read(v,deg,bad)==Why::OK);
    return a.z;
}
static void invalid(double x,double y,bool pol,Why w,unsigned which) {
    Operand a{};a.polarInput=pol;unsigned bad=0;const double v[2]={x,y};
    assert(a.read(v,true,bad)==w && bad==which && !a.ready);
}
int main() {
    XY z{};
    assert(xy(1e-45,1e45).x==1e-45);
    invalid(1e-46,1,false,Why::Scale,0);invalid(1,1e46,false,Why::Scale,1);
    invalid(NAN,1,false,Why::Scale,0);invalid(1,INFINITY,false,Why::Scale,1);
    invalid(-1,10,true,Why::Radius,0);invalid(1,360001,true,Why::Angle,1);
    invalid(1,NAN,true,Why::Scale,1);invalid(1,1e-46,true,Why::Scale,1);
    assert(rt(1,90+1e-10,true).x<0 && rt(1,90-1e-10,true).x>0);
    for (int k=-4000;k<=4000;++k) {
        z=rt(7,k*90.,true);
        const int j=(k+4000)%4;
        assert(z.x==(j==0?7:j==2?-7:0) && z.y==(j==1?7:j==3?-7:0));
    }
    for (int k=-3;k<=3;++k) {
        z=rt(7,k*(pi/2),false);
        const int j=(k+4)%4;
        assert(z.x==(j==0?7:j==2?-7:0) && z.y==(j==1?7:j==3?-7:0));
    }
    assert(eval(Action::Divide,{1,0},{0,0},z)==Why::Zero);
    assert(eval(Action::Reciprocal,{0,0},{1,0},z)==Why::Zero);
    assert(eval(Action::Root,{-16,-0.},{},z)==Why::OK && z.x==0 && z.y==4);
    assert(eval(Action::Root,{-16,-1e-45},{},z)==Why::OK && z.x>0 && z.y==-4);
    assert(eval(Action::Convert,{-2,-0.},{},z)==Why::OK && z.phase(true)==180);
    assert(eval(Action::Root,{0,0},{},z)==Why::OK && z.zero());
    assert(eval(Action::Divide,{1e45,1e-45},{1e45,1e-45},z)==Why::OK && z.x==1 && z.y==0);
    for (int k=-4000;k<=4000;++k) if (k<-4 || k>4) {
        const double phi=k*(pi/2);
        same(rt(1,phi,false),std::polar(1.L,(long double)phi));
    }
    // Signed paths, unlike the complex worksheet, allow negative radii.
    // Exact odd half-quadrants must match the continuous one-sided limits.
    for (int turns=-3999; turns<=3999; ++turns) {
        double phi=turns*90.+45.;
        const auto pos=polar(2,phi,true), neg=polar(-2,phi,true);
        assert(neg.x==-pos.x && neg.y==-pos.y);
    }
    const auto diag=rt(19,135,true);
    assert(diag.x==-diag.y);
    Operand tiny{};tiny.polarInput=true;
    unsigned at=0;const double small[2]={1e-45,1e-45},only[2]={0,NAN};
    assert(tiny.read(small,true,at)==Why::OK && tiny.z.y>0);
    tiny.flip(true);tiny.change(0);
    assert(tiny.read(only,true,at)==Why::Scale && !tiny.ready && at==0);
    std::mt19937_64 rng(0x53cfdfb455ULL);
    const auto coordinate=[&](){
        const int mant=int(rng()%2001)-1000,exp=int(rng()%81)-40;
        return mant*std::pow(10.,double(exp));
    };
    size_t n=0;
    for(int t=0;t<30000;++t) {
        const double ax=coordinate(),ay=coordinate(),bx=coordinate(),by=coordinate();
        XY a=xy(ax,ay),b=xy(bx,by);
        if (a.zero() || b.zero()) {--t;continue;}
        C u(a.x,a.y),v(b.x,b.y);
        C want[]={u,u+v,u-v,u*v,u/v,std::conj(u),1.L/u,u*u,std::sqrt(u)};
        for (unsigned i=0;i<sizeof(want)/sizeof(*want);++i) {
            assert(eval(Action(i),a,b,z)==Why::OK);
            same(z,want[i]);++n;
        }
        const double theta=(int(rng()%720001)-360000)*.001;
        const double r=fabs(coordinate());
        same(rt(r,theta,true),std::polar((long double)r,theta*acosl(-1.L)/180));++n;
        const double rad=theta*17.1;
        same(rt(r,rad,false),std::polar((long double)r,(long double)rad));++n;
        Operand sheet{};unsigned bad=0;const double opts[2]={a.x,a.y},unused[2]={NAN,NAN};
        const bool deg=(t&1)!=0;
        assert(sheet.read(opts,deg,bad)==Why::OK);
        for (int j=0;j<12;++j) {
            sheet.flip(deg);assert(sheet.read(unused,deg,bad)==Why::OK);
            assert(sheet.z.x==a.x && sheet.z.y==a.y);
        }
        sheet.change(0);const double edit[2]={bx,NAN};
        assert(sheet.read(edit,deg,bad)==Why::OK && sheet.z.x==bx && sheet.z.y==ay);
    }
    std::printf("Complex: %zu references; peak %.3Lg; 8008 axes, principal branch, zero, 360000 view changes and 30000 edits\n",n,peak);
}
