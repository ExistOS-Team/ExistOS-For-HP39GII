#pragma once
#include "AnalysisFreq.h"
#include "AnalysisDynamics.h"
#include "AnalysisTransfer.h"
#include "../calc/CalcDecimal.h"
#include "Measures.h"
#include <math.h>
#include <string.h>

namespace study { namespace analysis {
enum View : uint8_t { Coefficients, Window, Menu, Result, Query, Tune, Probe, CoefficientImport };
enum class Source:uint8_t { Free, RC, Step, Zpk, Cascade, Pid };
// Count is the original seven-mode cycle. The existing menu item 8 remains
// Loop tuning; the transient paired chart is item 9, not a new saved mode.
enum Mode : uint8_t { Gain, Phase, Nyquist, Locus, Step, PoleZero, Margins, Count, Bode };
constexpr unsigned menuCount=Bode+1;
static_assert(Count==7&&Bode==8,"keep all existing menu and session numbers");
constexpr int bodeBandH=23,bodePhaseDy=29,bodeAxisY=83,bodeReadY=92,bodeMarginY=102;
constexpr unsigned samples=61, locusSamples=31;
constexpr int plotW=190,diagnosticH=52,ordinaryH=64;
struct PlotLayout {
    static constexpr int left=57,top=27;
    int h;
    int axisY()const{return top+h+2;}
    int readY()const{return axisY()+9;}
};
static_assert(PlotLayout::top+ordinaryH+2+9+8<=112,"all coordinate rows fit above the hardware softkeys");
static_assert(PlotLayout::top+diagnosticH+2+9+8<=99,"leave the diagnostic ribbon intact");
struct Bounds {
    double x0,x1,y0,y1;
    void init() { x0=y0=INFINITY;x1=y1=-INFINITY; }
    bool include(double x,double y) {
        if (!isfinite(x)||!isfinite(y)||fabs(x)>1e100||fabs(y)>1e100) return false;
        x0=fmin(x0,x);x1=fmax(x1,x);y0=fmin(y0,y);y1=fmax(y1,y);return true;
    }
    static void expand(double &a,double &b) {
        if (a==b) {const double d=fmax(fabs(a)*.1,1e-12);a-=d;b+=d;}
    }
    void finish() { expand(x0,x1);expand(y0,y1); }
    static uint8_t pixel(double x,double a,double b,int span) {
        return uint8_t(fmin(span,fmax(0.,(x-a)/(b-a)*span))+.5);
    }
    uint8_t x(double v) const {return pixel(v,x0,x1,plotW);}
    uint8_t y(double v,int h) const {return uint8_t(h-pixel(v,y0,y1,h));}
};
struct Point {uint8_t x,y;};
struct BodeCache {
    sys::Margin margins;
    double ratio,axisZero;
    uint8_t gainY[samples],phaseY[samples],phaseWrap[(samples+7)/8];
};
static_assert(sizeof(BodeCache)<=sizeof(double)*samples,"fit in the existing Systems scratch");
struct Cache {
    union {
        // The paired chart and one single-ordinate chart both fit in
        // the existing 61-double construction scratch. The other view
        // stores its exact axes and diagnostics, not rescaled pixels.
        struct {
            Point points[samples];
            BodeCache bode;
            Bounds otherBox;
            uint8_t otherBreaks[(samples+7)/8];
            bool otherGaps;
        };
        Point roots[locusSamples][3]; // independent points, never guessed branch connections
        double step[samples]; // also temporary y ordinates during autoscaling
        sys::Cx firstRoots[30]; // <= previous step buffer; no persistent RAM increase
        struct {sys::Roots poles,zeros;bool pok,zok;} pz;
        sys::Margin margins;
    };
    Bounds box;
    double lo,hi; // displayed independent-variable window (rad/s, gain, or seconds)
    bool valid,gaps;
    Mode otherMode;
    uint8_t discontinuity[(samples+7)/8];
};
static_assert(sizeof(Cache)==552,"paired views must not expand Systems RAM");
// Exact background of the last painted marker(s), not a second framebuffer.
// 3 x 9 pixels for up to three selected roots. A full repaint replaces it.
struct MarkerOverlay {
    Point at[3];
    uint8_t pixels[3][9],count,point,rootPick,height;
    Mode mode;
    bool valid,zh;
};
// Session-only resume token: original entered text, not sampled curves or
// derived roots. Keep invalid/incomplete drafts verbatim rather than quietly
// replacing them with a different default model.
struct ProbeDraft {
    char time[16]{};
    bool manual=false;
};
struct Draft {
    char text[2][4][16],window[4][16],gainText[16];
    Mode mode;
    bool tuning;
    ProbeDraft probe;
};
static_assert(sizeof(Draft)<=232,"bounded model resume");
struct State {
    char text[2][4][16];  // N(s),D(s) in ascending powers
    char window[4][16];    // wmin/wmax (rad/s), T, Kmax
    uint8_t row,col,field,point,rootPick,menu;
    View view;
    Mode mode;
    bool fresh,ready,windowFromResult,pzPlane;
    char gainText[16]; bool tuned,gainFresh; // explicit feedback views only
    // Occupy the two existing alignment bytes before the 8-byte-aligned cache.
    Mode bodeBase;            // old single-ordinate view, for PLOT and cold resume
    uint8_t bodeReturnPoint;  // <samples only while showing cached margin details
    Cache cache;
    mutable MarkerOverlay overlay;
    sys::Model model;
    // Linked source is derived from authoritative physical fields on entry.
    // Keep exact binary64 coefficients separate from the formatted read-only table.
    sys::Model linkedModel;
    Source source;uint8_t customWindow;
    bool linked()const{return source!=Source::Free;}
    // Single reversible import/preset snapshot, allocated only with Systems.
    char undoText[2][4][16],undoWindow[4][16];
    uint8_t undoScope; // 0 none, 1 numerator, 2 denominator, 3 preset
    Mode undoMode;
    char queryText[16];
    double queryA,queryB;
    uint8_t queryRoot,queryRoots;
    bool queryFresh,queryGood,queryPair;
    // The ordinary model gain stays untouched until Send/Views explicitly
    // accepts the probe. A cancelled probe has no persistent side effects.
    ProbeDraft savedProbe;
    char probeGain[16],probeTime[16];
    double probeDefault,probeStep,probePM,probeW;
    uint8_t probeFocus,probePick,probePMState; // 0 no crossing, 1 unique, 2 multiple, 3 uncertain
    bool probeFresh,probeManual,probeLoopOK,probeTimeOK,probeStepOK;

    Mode persistedMode() const {
        return mode==Bode||bodeDetails()?bodeBase:mode;
    }
    void capture(Draft &d) const {
        memcpy(d.text,text,sizeof(text));
        memcpy(d.window,window,sizeof(window));
        memcpy(d.gainText,gainText,sizeof(gainText));
        d.mode=persistedMode();d.tuning=view==Tune||tuned;d.probe=savedProbe;
    }
    void restore(const Draft &d) {
        memcpy(text,d.text,sizeof(text));
        memcpy(window,d.window,sizeof(window));
        memcpy(gainText,d.gainText,sizeof(gainText));
        mode=d.mode;menu=uint8_t(mode);tuned=d.tuning;savedProbe=d.probe;
        bodeBase=Gain;bodeReturnPoint=255;
        // Enter through normal coefficients screen; derived state is always
        // computed anew, and no expanded/tuned model replaces the source.
        ready=false;cache.valid=false;overlay.valid=false;
    }
    void rememberDraft(uint8_t scope) {
        undoScope=scope;undoMode=mode;
        if(scope==3) {
            memcpy(undoText,text,sizeof(text));memcpy(undoWindow,window,sizeof(window));
        } else memcpy(undoText[scope-1],text[scope-1],sizeof(text[0]));
    }
    bool undoImport() {
        if(linked()||!undoScope)return false;
        if(undoScope==3) {
            memcpy(text,undoText,sizeof(text));memcpy(window,undoWindow,sizeof(window));
            mode=undoMode;
        } else {
            row=undoScope-1;
            memcpy(text[row],undoText[row],sizeof(text[0]));
        }
        undoScope=0;ready=false;cache.valid=false;overlay.valid=false;fresh=true;
        view=Coefficients;return true;
    }
    void changedRow(unsigned r) {
        if(undoScope==3||undoScope==r+1)undoScope=0;
        ready=false;overlay.valid=false;
    }
    void changedWindow(bool preset=false) {
        if(undoScope==3)undoScope=0;
        // A preset replaces all four bounds. A manual edit replaces only
        // its field; other linked defaults must still follow the source.
        if(linked())customWindow|=preset?uint8_t(0x0f):uint8_t(1u<<field);
        overlay.valid=false;
    }
    transfer::Read importRow(const char *src) {
        if(linked())return transfer::Read::Invalid;
        char candidate[4][16];
        const auto result=readCoefficientRow(src,candidate);
        if(result<transfer::Read::ExactText)return result;
        sys::Model next;
        for(unsigned r=0;r<2;++r)for(unsigned i=0;i<4;++i) {
            double value;
            if(!parseDecimal(r==row?candidate[i]:text[r][i],value))return transfer::Read::Invalid;
            (r?next.a:next.b)[i]=value;
        }
        if(!sys::valid(next))return transfer::Read::Invalid;
        rememberDraft(uint8_t(row+1));memcpy(text[row],candidate,sizeof(candidate));
        ready=false;cache.valid=false;overlay.valid=false;fresh=true;return result;
    }
    bool exportRow(transfer::Clip &out) const {
        if(!linked())return writeCoefficientRow(text[row],out);
        const double *a=row?linkedModel.a:linkedModel.b;
        unsigned n=4;while(n>1&&a[n-1]==0)--n;
        char tmp[192],*p=tmp;*p++='[';
        for(unsigned i=n;i>0;--i) {
            if(i!=n)*p++=',';
            char exact[32];calc_decimal::format(exact,a[i-1],17);
            const size_t count=strlen(exact);
            if(size_t(p-tmp)+count+2>sizeof(tmp))return false;
            memcpy(p,exact,count);p+=count;
        }
        *p++=']';*p=0;strcpy(out,tmp);return true;
    }

    static bool put(char (&dst)[16],double v) {
        char tmp[32];
        for(int n=12;n>=6;--n) {
            calc_decimal::format(tmp,v,n);
            if (strlen(tmp)<sizeof(dst)) {strcpy(dst,tmp);return true;}
        }
        return false;
    }
    void init() {
        for (unsigned r=0;r<2;++r)for(unsigned c=0;c<4;++c)strcpy(text[r][c],c==0|| (r==1&&c==1)?"1":"0");
        strcpy(window[0],"0.01");strcpy(window[1],"100");strcpy(window[2],"8");strcpy(window[3],"10");
        row=0;col=0;field=0;point=0;rootPick=0;menu=0;view=Coefficients;mode=Gain;
        bodeBase=Gain;bodeReturnPoint=255;
        fresh=true;ready=false;windowFromResult=false;pzPlane=false;overlay.valid=false;
        strcpy(gainText,"1");tuned=false;gainFresh=true;
        source=Source::Free;customWindow=0;
        undoScope=0;queryText[0]=0;queryRoot=queryRoots=0;queryFresh=true;queryGood=queryPair=false;savedProbe=ProbeDraft{};
    }
    bool assignLinked(const sys::Model &m,double wlo,double whi,double T,Source from,Mode target) {
        if(from==Source::Free||!sys::valid(m)||!isfinite(wlo)||!isfinite(whi)||wlo<1e-6||whi>1e6||wlo>=whi||T<1e-6||T>1e6)return false;
        // Validate entire new model and formatted fields before mutation.
        char fields[2][4][16],w[3][16];
        for(unsigned i=0;i<4;++i)
            if(!put(fields[0][i],m.b[i])||!put(fields[1][i],m.a[i]))return false;
        if(!put(w[0],wlo)||!put(w[1],whi)||!put(w[2],T))return false;
        const bool same=source==from;
        if(!same){init();mode=target;menu=uint8_t(mode);}
        source=from;linkedModel=m;memcpy(text,fields,sizeof(text));
        for(unsigned i=0;i<3;++i)if(!(customWindow&(1u<<i)))strcpy(window[i],w[i]);
        undoScope=0;ready=false;cache.valid=false;overlay.valid=false;
        row=col=0;fresh=true;
        return true;
    }
    bool read(sys::Model &m) const {
        if(linked()){m=linkedModel;return sys::valid(m);}
        for(unsigned i=0;i<4;++i)
            if(!parseDecimal(text[0][i],m.b[i])||!parseDecimal(text[1][i],m.a[i]))return false;
        return sys::valid(m);
    }
    void tune() {view=Tune;gainFresh=true;overlay.valid=false;}
    // Nonnegative K is an absolute loop gain, not a multiplier of the previous
    // result. Retain the unscaled draft. Normalize *before* multiplication to
    // avoid coefficient overflow; refuse degree loss/algebraic-loop singularity.
    bool feedbackFor(const char *gain,sys::Model &loop,sys::Model &closed) const {
        double k;sys::Model base;
        if(!parseDecimal(gain,k)||k<0||k>1e12||!read(base)||!sys::normalize(base,loop))return false;
        int d=sys::order(loop.a);
        for(unsigned i=0;i<4;++i) {
            double n=loop.b[i]*k;
            if(loop.b[i]!=0&&k!=0&&n==0)return false;
            loop.b[i]=n;
            closed.b[i]=n;closed.a[i]=loop.a[i]+n;
        }
        // Avoid falsely reporting finite poles for a branch at infinity
        // when D+KN cancels the leading term or is numerically singular.
        if(fabs(closed.a[d])<=1e-13*(fabs(loop.a[d])+fabs(loop.b[d])))return false;
        return sys::order(closed.a)==d&&sys::valid(loop)&&sys::valid(closed);
    }
    bool feedback(sys::Model &loop,sys::Model &closed) const {return feedbackFor(gainText,loop,closed);}
    void evaluateProbe(bool loopChanged) {
        probeStepOK=false;
        sys::Model loop{},closed{};
        probeLoopOK=feedbackFor(probeGain,loop,closed);
        double t;probeTimeOK=parseDecimal(probeTime,t)&&t>=0&&t<=1e6;
        if(!probeLoopOK){probePMState=3;return;}
        if(loopChanged){
            // PM depends on the model and gain, never on the observation
            // time. Reuse the existing displayed result only during this
            // Probe; opening it or editing K always recomputes it.
            const auto margins=sys::margins(loop);const auto &g=margins.gainCross;
            probePMState=3;
            if(!g.uncertain&&!g.continuum){
                if(g.count==0)probePMState=0;
                else if(g.count!=1)probePMState=2;
                else if(isfinite(g.cross[0].margin)&&isfinite(g.cross[0].w)){
                    probePM=g.cross[0].margin;probeW=g.cross[0].w;probePMState=1;
                }
            }
        }
        if(probeTimeOK)probeStepOK=sys::stepPoint(closed,t,probeStep)&&isfinite(probeStep);
    }
    void defaultProbeTime() {
        // t=0 is the physical initial instant, not an invented time
        // constant. A source with a valid characteristic time retains it.
        strcpy(probeTime,"0");
        if(isfinite(probeDefault)&&probeDefault>0&&probeDefault<=1e6)put(probeTime,probeDefault);
        probeManual=false;probeFresh=true;
    }
    void startProbe(double automaticTime) {
        probeDefault=automaticTime;
        strcpy(probeGain,gainText);
        if(savedProbe.manual){strcpy(probeTime,savedProbe.time);probeManual=true;}
        else defaultProbeTime();
        probeFocus=0;probePick=0;probeFresh=true;view=Probe;overlay.valid=false;
        evaluateProbe(true);
    }
    void resetProbeTime() {defaultProbeTime();evaluateProbe(false);}
    bool probeValue(double &v)const {
        if(view!=Probe||!probeLoopOK)return false;
        if(probePick){if(probePMState!=1)return false;v=probePM;}
        else {if(!probeStepOK)return false;v=probeStep;}
        return true;
    }
    bool acceptProbe() {
        if(view!=Probe||!probeLoopOK)return false;
        strcpy(gainText,probeGain);
        if(probeTimeOK){savedProbe.manual=probeManual;strcpy(savedProbe.time,probeTime);}
        else if(!probeManual)savedProbe=ProbeDraft{}; // explicit reset to default
        ready=false;cache.valid=false;overlay.valid=false;return true;
    }
    enum Verdict:uint8_t { Uncertain, Hurwitz, NotHurwitz };
    static Verdict verdict(const sys::Model &closed) {
        // Routh-Hurwitz on *uncancelled characteristic polynomial*, not the
        // phase/gain margin sign. Only for real characteristic degree <=3.
        sys::Model norm;
        if(!sys::normalize(closed,norm))return Uncertain;
        int d=sys::order(norm.a);if(d<=0)return Uncertain;
        double sign=norm.a[d]<0?-1:1;
        for(int i=0;i<d;++i) {
            double c=norm.a[i]*sign;
            if(c < -1e-13)return NotHurwitz;
            if(c <= 1e-13)return Uncertain;
        }
        if(d==3) {
            double a=norm.a[2]*norm.a[1],b=norm.a[3]*norm.a[0];
            double limit=1e-12*(fabs(a)+fabs(b));
            if(a-b < -limit)return NotHurwitz;
            if(a-b <= limit)return Uncertain;
        }
        return Hurwitz;
    }
    bool closedView()const{return tuned&&(mode==Step||mode==PoleZero);}
    bool frequencyMode() const {return mode<=Nyquist||mode==Bode;}
    bool chartMode() const {return mode<PoleZero||mode==Bode;}
    bool bodeDetails() const {return mode==Margins&&bodeReturnPoint<samples;}
    const sys::Margin &marginData() const {
        return mode==Bode||bodeDetails()?cache.bode.margins:cache.margins;
    }
    bool range(double &lo,double &hi) const {
        lo=0;
        if(frequencyMode()) {
            return parseDecimal(window[0],lo)&&parseDecimal(window[1],hi)&&lo>=1e-6&&hi<=1e6&&hi>lo;
        }
        if(mode==Step) return parseDecimal(window[2],hi)&&hi>=1e-6&&hi<=1e6;
        if(mode==Locus) return parseDecimal(window[3],hi)&&hi>=1e-6&&hi<=1e6;
        return true;
    }
    // Gap detection finishes before conversion of raw samples to cached
    // pixels. No pixel stretch, second table or extra model evaluation.
    PlotLayout layout()const{return {cache.gaps?diagnosticH:ordinaryH};}
    int readY()const{return mode==Bode?bodeReadY:layout().readY();}
    unsigned count()const {return mode==Locus?locusSamples:samples;}
    double abscissa(unsigned i)const {
        if(i==0)return cache.lo;
        if(i+1==count())return cache.hi;
        double f=double(i)/(count()-1);
        if(mode==Bode) {
            // Same recurrence and exact endpoints as the render and sweep.
            double w=cache.lo;
            while(i--)w*=cache.bode.ratio;
            return w;
        }
        if(mode<=Nyquist)return exp(log(cache.lo)+f*(log(cache.hi)-log(cache.lo)));
        if(mode==Locus)return cache.hi*f*f; // concentrate positive gain samples near zero
        return cache.hi*f;
    }
    bool frequency(unsigned i,double &x,double &y)const {
        const double w=abscissa(i);sys::Cx h;
        if(!sys::freq(model,w,h))return false;
        if(mode==Nyquist){x=h.r;y=h.i;}
        else {
            x=log10(w);
            if (h.r==0&&h.i==0) return false;
            y=mode==Gain?20*log10(hypot(h.r,h.i)):atan2(h.i,h.r)*180/3.14159265358979323846;
        }
        return isfinite(x)&&isfinite(y);
    }
    static double axisFrequency(const double (&p)[4]) {
        double u;
        if(p[2]!=0)u=p[0]/p[2];
        else if(p[0]==0&&p[3]!=0)u=p[1]/p[3];
        else return -1;
        if(!(u>0)||!isfinite(u))return -1;
        const double r=p[0]-p[2]*u,i=p[1]-p[3]*u;
        const double rb=fabs(p[0])+fabs(p[2]*u),ib=fabs(p[1])+fabs(p[3]*u);
        return fabs(r)<=1e-10*rb&&fabs(i)<=1e-10*ib?sqrt(u):-1;
    }
    // Keep the same R1 61 frequencies and double precision. Fetch each response once,
    // then project it with the measured extents. No permanent second series.
    static double gainDb(double hr,double hi) {
        const double m=fmax(fabs(hr),fabs(hi));
        if(m>=1e-100&&m<=1e100)return 10.0*log10(hr*hr+hi*hi);
        const double xr=hr/m,xi=hi/m;
        return 20.0*log10(m)+10.0*log10(xr*xr+xi*xi);
    }
    static bool atAxisFrequency(double w,double zero) {
        // A geometrically spaced grid can land within accumulated binary64
        // roundoff of an actual zero. Do not show its roundoff residue as dB.
        return zero>0.&&fabs(w-zero)<=4e-14*zero;
    }
    static bool bodeOrdinates(sys::Cx h,double &gain,double &phase) {
        if(h.r==0&&h.i==0)return false; // no finite dB or phase
        gain=gainDb(h.r,h.i);
        phase=atan2(h.i,h.r)*(180./3.14159265358979323846);
        return isfinite(gain)&&isfinite(phase);
    }
    bool bodeAt(double w,double &gain,double &phase) const {
        sys::Cx h;
        return !atAxisFrequency(w,cache.bode.axisZero)&&sys::freq(model,w,h)&&bodeOrdinates(h,gain,phase);
    }
    static uint8_t bodeX(unsigned i) {
        return uint8_t((i*plotW+(samples-1)/2)/(samples-1));
    }
    __attribute__((noinline)) bool bodeCurve() {
        // The same response supplies both series. Take bounds from full
        // precision gain samples in the existing union scratch. Phase uses
        // the documented fixed principal-angle axis, never the dB axis.
        BodeCache pixels{};
        sys::Model normalized;
        if(!sys::normalize(model,normalized))return false;
        const double lo=cache.lo,hi=cache.hi,pole=axisFrequency(model.a);
        pixels.ratio=exp((log(hi)-log(lo))/double(samples-1));
        pixels.axisZero=axisFrequency(model.b);
        auto &box=cache.box;
        double w=lo,previousW=lo,previousPhase=NAN;unsigned good=0;
        for(unsigned i=0;i<samples;++i) {
            if(i==samples-1)w=hi;
            else if(i)w*=pixels.ratio;
            if(i&&((pole>=previousW&&pole<=w)||(pixels.axisZero>=previousW&&pixels.axisZero<=w))){
                cache.gaps=true;cache.discontinuity[i/8]|=1u<<(i%8);
            }
            previousW=w;cache.step[i]=NAN;pixels.phaseY[i]=255;
            sys::Cx z;double db,phase;
            if(atAxisFrequency(w,pixels.axisZero)||!sys::detail::freqNorm(normalized,w,z)||
               !bodeOrdinates(z,db,phase)||!box.include(0.,db)){
                cache.gaps=true;previousPhase=NAN;continue;
            }
            if(fabs(phase-previousPhase)>180.)pixels.phaseWrap[i/8]|=1u<<(i%8);
            previousPhase=phase;cache.step[i]=db;
            pixels.phaseY[i]=uint8_t(bodeBandH-Bounds::pixel(phase,-180.,180.,bodeBandH));++good;
        }
        if(good){
            box.x0=log10(lo);box.x1=log10(hi);box.include(box.x0,0.);
            // A nearly flat response should not look steep because the
            // automatic dB scale has magnified roundoff across 23 pixels.
            if(box.y1-box.y0<2.){const double mid=(box.y0+box.y1)*.5;box.y0=mid-1.;box.y1=mid+1.;}
            box.finish();
        }
        for(unsigned i=0;i<samples;++i){
            const double y=cache.step[i];
            pixels.gainY[i]=isfinite(y)?box.y(y,bodeBandH):255;
        }
        cache.bode=pixels;return good!=0;
    }
    __attribute__((noinline)) bool frequencyCurve() {
        float ab[samples]; sys::Model normalized;
        if(!sys::normalize(model,normalized))return false;
        auto &box=cache.box;
        const double start=log(cache.lo),span=log(cache.hi)-start;
        const double w_step=exp(span/double(samples-1));
        const double log10_lo=mode==Nyquist?0.0:log10(cache.lo);
        const double log10_hi=mode==Nyquist?0.0:log10(cache.hi);
        const double log10_span=log10_hi-log10_lo;
        const double pole=axisFrequency(model.a),zero=mode==Nyquist?-1:axisFrequency(model.b);
        double previous=cache.lo,w=cache.lo;unsigned good=0;
        for(unsigned i=0;i<samples;++i) {
            const double f=double(i)/(samples-1);
            if(i==0)w=cache.lo;
            else if(i==samples-1)w=cache.hi;
            else w*=w_step;
            if(i&&((pole>=previous&&pole<=w)||(zero>=previous&&zero<=w))){
                cache.gaps=true;cache.discontinuity[i/8]|=1u<<(i%8);
            }
            previous=w;cache.step[i]=NAN;sys::Cx h;
            if(!sys::detail::freqNorm(normalized,w,h)){cache.gaps=true;continue;}
            double x,y;
            if(mode==Nyquist){x=h.r;y=h.i;}
            else {
                if(h.r==0&&h.i==0){cache.gaps=true;continue;}
                x=log10_lo+f*log10_span;
                y=mode==Gain?gainDb(h.r,h.i):atan2(h.i,h.r)*180/3.14159265358979323846;
            }
            if(!box.include(x,y)){cache.gaps=true;continue;}
            ++good;ab[i]=float(x);cache.step[i]=y;
            if(mode==Nyquist)box.include(x,-y);
        }
        if(!good)return false;
        if(mode==Nyquist)box.include(-1,0);
        else {
            box.x0=log10_lo;box.x1=log10_hi;
            if(mode==Phase){box.y0=-180;box.y1=180;} else box.include(box.x0,0);
        }
        box.finish();
        for(unsigned i=0;i<samples;++i) {
            const double y=cache.step[i];
            cache.points[i]=isfinite(y)?Point{box.x(ab[i]),box.y(y,layout().h)}:Point{255,255};
        }
        return true;
    }
    // Cache the real number of branches, not three slots for every
    // sample. A first-order trace uses 30 existing cache entries and one
    // local Cx. For a 2nd/3rd-order model, the bounded tail is leased only
    // during construction (512/1008 B). It must never live on the 4 KiB
    // UI task stack while the binary64 root solver is running.
    // If allocation fails, recompute roots in a second pass; same numeric
    // solver, ordering, limits and projection, no permanent heap growth.
    __attribute__((noinline)) bool locusCurve() {
        static_assert(sizeof(cache.firstRoots)<=sizeof(cache.step),"reuse existing scratch");
        constexpr unsigned first=30;
        const int degree=sys::dyn::degree(model.a);
        if(degree<1||degree>3)return false;
        const unsigned order=unsigned(degree),total=locusSamples*order,extra=total>first?total-first:0;
        sys::Cx smallTail[1];
        sys::Cx *tail=extra<=1?smallTail:static_cast<sys::Cx*>(malloc(extra*sizeof(sys::Cx)));
        const bool keep=tail!=nullptr;
        Point pixels[locusSamples][3];auto &box=cache.box;
        unsigned good=0;
        for(unsigned i=0;i<locusSamples;++i) {
            sys::Roots r;bool ok=sys::locus(model,abscissa(i),r);
            if(!ok)cache.gaps=true;
            for(unsigned j=0;j<order;++j) {
                const unsigned n=order*i+j;
                const bool defined=ok&&j<r.count&&box.include(r.value[j].r,r.value[j].i);
                if(defined)++good;else if(ok&&j<r.count)cache.gaps=true;
                if(keep) {
                    sys::Cx &z=n<first?cache.firstRoots[n]:tail[n-first];
                    z=defined?r.value[j]:sys::Cx{NAN,0};
                }
            }
        }
        if(!good){if(extra>1)free(tail);return false;}
        box.include(0,0);box.finish();
        for(unsigned i=0;i<locusSamples;++i){
            sys::Roots redo;bool available=true;
            if(!keep)available=sys::locus(model,abscissa(i),redo);
            for(unsigned j=0;j<3;++j) {
                pixels[i][j]={255,255};
                if(j>=order)continue;
                const unsigned n=order*i+j;
                if(!keep&&(!available||j>=redo.count))continue;
                const sys::Cx z=keep?(n<first?cache.firstRoots[n]:tail[n-first]):redo.value[j];
                if(isfinite(z.r)&&isfinite(z.i)&&fabs(z.r)<=1e100&&fabs(z.i)<=1e100)
                    pixels[i][j]={box.x(z.r),box.y(z.i,layout().h)};
            }
        }
        if(extra>1)free(tail);
        memcpy(cache.roots,pixels,sizeof(pixels));return true;
    }
    bool curve() {
        auto &b=cache.box;b.init();cache.gaps=false;memset(cache.discontinuity,0,sizeof(cache.discontinuity));
        if(mode==Locus)return locusCurve();
        if(mode==Bode)return bodeCurve();
        if(mode<=Nyquist)return frequencyCurve();
        if(!sys::stepSamples(model,cache.hi,cache.step,samples))return false;
        for(unsigned i=0;i<samples;++i)if(!b.include(abscissa(i),cache.step[i]))return false;
        b.include(0,0);b.finish();return true;
    }
    bool breakBefore(unsigned i)const {return (cache.discontinuity[i/8]>>(i%8))&1u;}
    bool prepare(Mode next,bool feedbackView=false) {
        if(next==Bode&&mode!=Bode)bodeBase=mode==Phase?Phase:Gain;
        bodeReturnPoint=255;
        tuned=feedbackView;mode=next;menu=uint8_t(mode);point=0;rootPick=0;view=Result;pzPlane=false;overlay.valid=false;
        cache.otherMode=Count;cache.valid=false;cache.gaps=false;ready=read(model);
        if(!ready)return false;
        if(tuned&&mode!=Locus) {
            sys::Model loop,closed;ready=feedback(loop,closed);
            if(!ready)return false;
            model=closedView()?closed:loop;
        }
        if(mode==Margins) {cache.margins=sys::margins(model);cache.valid=true;return true;}
        if(mode==PoleZero) {
            cache.pz.pok=sys::poles(model,cache.pz.poles);
            cache.pz.zok=sys::zeros(model,cache.pz.zeros);
            cache.valid=true;return true;
        }
        if(!range(cache.lo,cache.hi))return false;
        cache.gaps=false;cache.valid=curve();
        if(mode==Bode&&cache.valid)cache.bode.margins=sys::margins(model);
        return cache.valid;
    }
    // Revalidate the authoritative model/range, including tuned gain;
    // only a presentation change may reuse resolved frequency pixels.
    bool sameFrequencyModel() const {
        sys::Model next,closed;
        double lo,hi;
        return (tuned?feedback(next,closed):read(next)) &&
               !memcmp(&next,&model,sizeof(next)) && range(lo,hi) &&
               lo==cache.lo && hi==cache.hi;
    }
    // Switching between the paired and single chart is not frequency
    // navigation. Borrow the construction scratch only on a cache miss;
    // keep one exact alternative there between switches, at no RAM cost.
    __attribute__((noinline)) void switchBode(Mode next) {
        const auto previousPoint=point;
        const Mode old=mode;
        if(!ready||!cache.valid||view!=Result||
           !((old==Bode&&(next==Gain||next==Phase))||
             (next==Bode&&(old==Gain||old==Phase)))||!sameFrequencyModel()) {
            if(prepare(next,tuned))point=previousPoint;
            return;
        }
        if(next==Bode)bodeBase=old;
        bodeReturnPoint=255;mode=next;menu=uint8_t(next);rootPick=0;pzPlane=false;overlay.valid=false;
        const Bounds oldBox=cache.box;
        const bool oldGaps=cache.gaps;
        uint8_t oldBreaks[sizeof(cache.discontinuity)];
        memcpy(oldBreaks,cache.discontinuity,sizeof(oldBreaks));
        if(cache.otherMode==next) {
            cache.box=cache.otherBox;cache.gaps=cache.otherGaps;
            memcpy(cache.discontinuity,cache.otherBreaks,sizeof(cache.discontinuity));
        } else if(old==Bode) {
            const BodeCache saved=cache.bode;
            cache.valid=curve();
            if(cache.valid)cache.bode=saved;
        } else {
            Point saved[samples];
            memcpy(saved,cache.points,sizeof(saved));
            cache.valid=curve();
            if(cache.valid) {
                cache.bode.margins=sys::margins(model);
                memcpy(cache.points,saved,sizeof(saved));
            }
        }
        cache.otherMode=cache.valid?old:Count;
        if(cache.valid) {
            cache.otherBox=oldBox;cache.otherGaps=oldGaps;
            memcpy(cache.otherBreaks,oldBreaks,sizeof(oldBreaks));
            point=previousPoint;
        } else point=0;
    }
    void openBodeMargins() {
        if(!ready||!cache.valid){prepare(Margins,tuned);return;}
        bodeReturnPoint=point;mode=Margins;menu=Margins;point=0;overlay.valid=false;
    }
    bool backBodeMargins(){
        if(!bodeDetails())return false;
        mode=Bode;menu=Bode;point=bodeReturnPoint;bodeReturnPoint=255;overlay.valid=false;
        return true;
    }
    // A specified point uses the model and actual typed coordinate, not
    // the nearest rendered grid point. It never changes chart/cache data.
    bool queryInside()const {
        if(!ready||!chartMode())return false;
        double q,lo,hi;
        return parseDecimal(queryText,q)&&range(lo,hi)&&q>=lo&&q<=hi;
    }
    void evaluateQuery() {
        queryGood=false;queryPair=false;queryRoots=0;
        if(!queryInside())return;
        double q;parseDecimal(queryText,q);
        if(mode==Step) {queryGood=sys::stepPoint(model,q,queryA);return;}
        if(mode==Bode) {queryPair=true;queryGood=bodeAt(q,queryA,queryB);return;}
        if(mode==Locus) {
            sys::Roots r;
            if(!sys::locus(model,q,r)||!r.count)return;
            queryRoots=uint8_t(r.count);
            if(queryRoot>=queryRoots)queryRoot=0;
            queryA=r.value[queryRoot].r;queryB=r.value[queryRoot].i;queryPair=true;
            queryGood=isfinite(queryA)&&isfinite(queryB);return;
        }
        sys::Cx h;
        if(!sys::freq(model,q,h))return;
        if(mode==Nyquist) {queryA=h.r;queryB=h.i;queryPair=true;}
        else {
            if(h.r==0&&h.i==0)return;
            queryA=mode==Gain?20*log10(hypot(h.r,h.i)):atan2(h.i,h.r)*180/3.14159265358979323846;
        }
        queryGood=isfinite(queryA)&&(!queryPair||isfinite(queryB));
    }
    bool startQuery() {
        double lo,hi;
        if(view!=Result||!chartMode()||!ready||!range(lo,hi))return false;
        const double q=cache.valid?abscissa(point):lo;
        if(!put(queryText,q))return false;
        // Rounded text may lie just beyond a decimal endpoint.
        if(!queryInside()) {
            if(frequencyMode())strcpy(queryText,window[point==0?0:1]);
            else if(point==0)strcpy(queryText,"0");
            else strcpy(queryText,window[mode==Step?2:3]);
        }
        queryRoot=rootPick;queryFresh=true;view=Query;overlay.valid=false;evaluateQuery();return true;
    }
    transfer::Read importQuery(const char *src) {
        char candidate[16];
        const auto status=transfer::field(src,candidate);
        if(status<transfer::Read::ExactText)return status;
        double q,lo,hi;
        if(!parseDecimal(candidate,q)||!range(lo,hi)||q<lo||q>hi)return transfer::Read::Invalid;
        strcpy(queryText,candidate);queryFresh=true;evaluateQuery();return status;
    }
    bool queryValue(double &a,double &b,bool &pair)const {
        if(view!=Query||!queryGood)return false;
        a=queryA;pair=queryPair;if(pair)b=queryB;return true;
    }
    void nextQueryRoot() {
        if(mode==Locus&&queryRoots) {queryRoot=(queryRoot+1)%queryRoots;evaluateQuery();}
    }
    unsigned cursorCode() const {return unsigned(rootPick)*256+point;}
    bool sweepAvailable()const {return view==Result&&ready&&cache.valid&&(frequencyMode()||mode==Step);}
    bool plotted() const {return view==Result&&chartMode()&&ready&&cache.valid;}
    bool overlayMatches(unsigned old,bool zh)const {
        return plotted()&&overlay.valid&&overlay.height==layout().h&&overlay.mode==mode&&overlay.zh==zh&&
            unsigned(overlay.rootPick)*256+overlay.point==old;
    }
    unsigned listCount() const {
        if(mode==PoleZero) return (cache.pz.pok?cache.pz.poles.count:0)+(cache.pz.zok?cache.pz.zeros.count:0);
        if(mode==Margins) return marginData().gainCross.count+marginData().phaseCross.count;
        return 0;
    }
    bool value(double &a,double &b,bool &pair)const {
        pair=false;
        if(!ready||!cache.valid)return false;
        if(mode==PoleZero) {
            unsigned n=cache.pz.pok?cache.pz.poles.count:0;
            const bool isPole=point<n;
            if(!isPole&&(!cache.pz.zok||point-n>=cache.pz.zeros.count))return false;
            sys::Cx z=isPole?cache.pz.poles.value[point]:cache.pz.zeros.value[point-n];
            a=z.r;b=z.i;pair=true;return true;
        }
        if(mode==Margins) {
            const auto &m=marginData();
            if(point<unsigned(m.gainCross.count)){a=m.gainCross.cross[point].margin;return isfinite(a);}
            unsigned i=point-m.gainCross.count;
            if(i>=unsigned(m.phaseCross.count))return false;
            a=m.phaseCross.cross[i].margin;return isfinite(a);
        }
        if(mode==Step){a=cache.step[point];return true;}
        if(mode==Bode){pair=true;return bodeAt(abscissa(point),a,b);}
        if(mode==Locus) {
            sys::Roots r;
            if(!sys::locus(model,abscissa(point),r)||rootPick>=r.count)return false;
            a=r.value[rootPick].r;b=r.value[rootPick].i;pair=true;return true;
        }
        double x,y;if(!frequency(point,x,y))return false;
        if(mode==Nyquist){a=x;b=y;pair=true;}
        else a=y;
        return true;
    }
};
} }
