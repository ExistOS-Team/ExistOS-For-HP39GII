#include "../../System/applications/user/workbench/AnalysisUI.h"
#include <cassert>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <initializer_list>
using namespace study;
using namespace study::analysis;
using transfer::Read;
static unsigned checks;
static void near(double a,double b,double tol=5e-11) {
    assert(isfinite(a)&&fabs(a-b)<=tol*fmax(1.,fabs(b)));++checks;
}
int main(){
    State s{};s.init();sys::Model m;
    assert(s.read(m));s.row=1;
    assert(s.importRow("[1,3,2]")==Read::ExactText);
    assert(s.read(m)&&m.a[0]==2&&m.a[1]==3&&m.a[2]==1&&m.a[3]==0);
    transfer::Clip clip;assert(s.exportRow(clip)&&!strcmp(clip,"[1,3,2]"));
    char before[4][16];memcpy(before,s.text[1],sizeof(before));
    for(const char *bad: {"[]","[1,]","[1,a]","[1,[2]]","[1,2,3,4,5]","[0]","[1/0,2]","[1,2]x","[1e-100,1]","1","[1_(m),2]","[1,inf]","[1,2;3]"}) {
        assert(s.importRow(bad)==Read::Invalid);
        for(unsigned i=0;i<4;++i)assert(!strcmp(before[i],s.text[1][i]));
        assert(s.undoScope==2);++checks;
    }
    assert(s.importRow("")==Read::Empty&&s.undoScope==2);
    assert(s.undoImport()&&s.read(m)&&m.a[0]==1&&m.a[1]==1&&m.a[2]==0);
    assert(!s.undoImport());
    s.row=0;
    assert(s.importRow("[1,2,3]")==Read::Invalid&&!s.undoScope); // denominator first
    s.row=1;assert(s.importRow("list[1,0,1]")==Read::ExactText);
    s.row=0;assert(s.importRow("[3/2,1/3]")==Read::Approx);
    assert(s.read(m));near(m.b[1],1.5);near(m.b[0],1./3,1e-10);
    assert(s.exportRow(clip)&&clip[0]=='[');
    assert(s.undoImport());assert(s.read(m)&&m.b[0]==1&&m.b[1]==0);
    s.changedRow(1);assert(!s.undoImport());
    // Explicit preset backup restores previous N/D and user windows.
    strcpy(s.window[2],"9");const sys::Model custom=m;
    const sys::Model lp={{1,0,0,0},{1,1,0,0}};
    assert(s.assign(lp,.01,100,8,Gain)&&s.read(m)&&m.a[1]==1);
    assert(s.undoImport()&&s.read(m)&&m.a[2]==custom.a[2]&&!strcmp(s.window[2],"9"));
    s.init();
    const double w=1.234567,q=.731,K=3.14159;
    double a,b;bool pair;
    assert(s.prepare(Gain));s.point=17;const auto old=s.cursorCode();
    assert(s.startQuery()&&s.view==Query&&s.cursorCode()==old);
    assert(s.importQuery("1.234567")==Read::ExactText&&s.queryValue(a,b,pair)&&!pair);
    near(a,-10*log10(1+w*w));
    const double previous=a;
    assert(s.importQuery("0.00001")==Read::Invalid&&s.queryValue(a,b,pair));
    near(a,previous);assert(!strcmp(s.queryText,"1.234567"));
    assert(s.importQuery("[1,2]")==Read::Invalid);
    strcpy(s.queryText,"not a number");s.evaluateQuery();assert(!s.queryValue(a,b,pair));
    s.view=Result;assert(s.cursorCode()==old);
    assert(s.prepare(Phase)&&s.startQuery());assert(s.importQuery("1.234567")==Read::ExactText);assert(s.queryValue(a,b,pair));
    near(a,-atan(w)*180/3.14159265358979323846);
    assert(s.prepare(Nyquist)&&s.startQuery());assert(s.importQuery("1.234567")==Read::ExactText);assert(s.queryValue(a,b,pair)&&pair);
    near(a,1/(1+w*w));near(b,-w/(1+w*w));
    assert(s.prepare(Step)&&s.startQuery());assert(s.importQuery("0.731")==Read::ExactText);assert(s.queryValue(a,b,pair)&&!pair);
    near(a,-expm1(-q));
    double sample[61],endpoint=-99;
    assert(sys::stepSamples(lp,q,sample,61)&&sys::stepPoint(lp,q,endpoint));near(endpoint,sample[60],0.);
    assert(!sys::stepPoint(lp,1000,endpoint));near(endpoint,sample[60],0.);
    assert(s.prepare(Locus)&&s.startQuery());assert(s.importQuery("3.14159")==Read::ExactText);assert(s.queryValue(a,b,pair)&&pair);
    near(a,-1-K);near(b,0);
    const sys::Model oscill={{1,0,0,0},{1,0,1,0}};
    assert(s.assign(oscill,.01,100,8,Locus));assert(s.prepare(Locus)&&s.startQuery());
    assert(s.importQuery("1.75")==Read::ExactText&&s.queryValue(a,b,pair)&&pair);
    near(a,0);near(b,-sqrt(2.75));s.nextQueryRoot();
    assert(s.queryValue(a,b,pair));near(b,sqrt(2.75));
    assert(s.prepare(Nyquist)&&s.startQuery());
    assert(s.importQuery("1")==Read::ExactText&&!s.queryValue(a,b,pair));
    std::printf("PASS engineering draft/import/query: %u independent numeric/transaction checks; mode/query and invalid input assertions passed\n",checks);
}
