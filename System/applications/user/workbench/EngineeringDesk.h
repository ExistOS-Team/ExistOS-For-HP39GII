#pragma once
#include "EngineeringMath.h"
#include "Measures.h"
#include "AnalysisUI.h"
#include "AnalysisSources.h"
#include "EngineeringCircuits.h"
#include "../calc/CalcDecimal.h"
#include <string.h>
#include <stdlib.h>
#include <new>

namespace study { namespace eng {
enum class RCMetric:uint8_t {Gain,Cutoff,Decibels,Phase,Tau,Resistance,Capacitance,Count};
struct RCState {
    char text[3][16]; // R(kOhm), C(uF), f(Hz)
    char designText[2][16]; // known component, target fc
    bool designLive;
    uint8_t focus,metric;
    bool fresh,high,results,design,designC,e12;
    void init() {
        strcpy(text[0],"1");strcpy(text[1],"1");strcpy(text[2],"159.154943");
        focus=metric=0;fresh=true;high=results=design=designC=designLive=e12=false;
    }
    bool result(RCResult &value,double *frequency=nullptr) const {
        double r,c,f;
        if (!parseDecimal(text[0],r)||!parseDecimal(text[1],c)||!parseDecimal(text[2],f)||
            !rcResponse(r,c,f,high,value)) return false;
        if (frequency) *frequency=f;
        return true;
    }
    bool coefficients(sys::Model &m,double &tau) const {
        double r,c;RCResult zero;
        // The entered f is a measurement coordinate, not a model coefficient.
        if(!parseDecimal(text[0],r)||!parseDecimal(text[1],c)||!rcResponse(r,c,0,high,zero))return false;
        tau=zero.tau;m=sys::Model{};m.a[0]=1;m.a[1]=tau;
        if(high)m.b[1]=tau;else m.b[0]=1;
        return sys::valid(m);
    }
    void openDesign() {
        if(!designLive){strcpy(designText[0],text[designC?0:1]);strcpy(designText[1],text[2]);designLive=true;}
    }
    void chooseDesign(bool c) {
        if(c!=designC){designC=c;strcpy(designText[0],text[c?0:1]);}
        focus=0;fresh=true;
    }
    bool designValue(double &value,double &actual,double &deviation) const {
        double known,target;
        return parseDecimal(designText[0],known)&&parseDecimal(designText[1],target)&&
               rcDesign(known,target,e12,value,actual,deviation);
    }
    static bool metricValue(const RCResult &r,RCMetric item,double &value) {
        switch(item) {
        case RCMetric::Gain:value=r.gain;break;
        case RCMetric::Cutoff:value=r.cutoff;break;
        case RCMetric::Decibels:value=r.db;break;
        case RCMetric::Phase:if(!r.phaseDefined)return false;value=r.phase;break;
        case RCMetric::Tau:value=r.tau;break;
        default:return false;
        }
        return finite(value);
    }
    bool readMetric(RCMetric item,double &value) const {
        RCResult r;return result(r)&&metricValue(r,item,value);
    }
};

struct ControlState {
    char text[5][16]; // K, tau(s), w(rad/s), damping, T(s)
    uint8_t focus;
    bool fresh,second;
    void init() {
        strcpy(text[0],"1");strcpy(text[1],"1");strcpy(text[2],"1");
        strcpy(text[3],"0.5");strcpy(text[4],"8");
        focus=0;fresh=true;second=false;
    }
    unsigned fields() const {return second?4:3;}
    unsigned fieldIndex(unsigned i) const {return i==0?0:i==fields()-1?4:second?i+1:1;}
    bool params(ControlParams &p) const {
        double k,w,z=0,t;
        if (!parseDecimal(text[0],k)||!parseDecimal(text[second?2:1],w)||
            (second&&!parseDecimal(text[3],z))||!parseDecimal(text[4],t)) return false;
        p={k,w,z,t,second};return p.valid();
    }
    // Coefficients used by both the physical Step preset and the Systems graph.
    // First order uses a time constant; second order uses natural frequency.
    static sys::Model modelFor(const ControlParams &p) {
        sys::Model m{};m.a[0]=1;m.b[0]=p.gain;
        if(p.second){m.a[1]=2*p.damping/p.scale;m.a[2]=1/(p.scale*p.scale);}
        else m.a[1]=p.scale;
        return m;
    }
    bool current(ControlParams &p,double &time,double &value) const {
        if (!params(p)) return false;
        time=p.duration;return stepResponse(p,time,value);
    }
};

// On-demand session-only physical drafts: entered text, flags and per-source
// manually chosen ranges/mode/feedback gain. No sampled chart or exact derived
// model persists here. Invalid drafts remain editable, not silently defaulted.
struct LinkPrefs {
    char window[4][16],gainText[16];
    analysis::Mode mode;
    uint8_t windowMask;
    bool live,tuned;
    analysis::ProbeDraft probe;
};
struct PhysicalDraft {
    char rcText[3][16],rcDesign[2][16],stepText[5][16];
    uint8_t flags;
    LinkPrefs link[5];
    sources::Draft forms[sources::Count];
    circuits::Draft circuit[ circuits::Count ];
};
static_assert(sizeof(PhysicalDraft)<=1280,"bounded physical session draft");
struct Resume {
    analysis::Draft *system;
    PhysicalDraft *physical;
    uint8_t referenceTab,engineeringMenu;
};

struct State {
    uint8_t formKind,formFocus;bool formFresh,formResult,formMenu;
    RCState rc;
    ControlState response;
    analysis::State *system;
    Resume *resume;
    uint8_t menu,lastControl,lastCircuit;bool returnSource;
    // Mutually exclusive intensive scratch: E24 suggestion while on its
    // result view, or canonical XY while working on the impedance form.
    // This keeps even the host-side original modal scratch bound intact.
    struct ImpedanceCache {plane::XY pair[2];};
    union {circuits::E24Pair suggested;ImpedanceCache impCanonical;};
    uint8_t impMask,impApprox;
    circuits::SweepChart *rlcChart;
    void rememberE24(const circuits::E24Pair &value){
        impMask=impApprox=0;new(&suggested) circuits::E24Pair(value);
    }
    void invalidateImpedance(unsigned field) {
        impMask&=uint8_t(~(1u<<(field/2)));impApprox&=uint8_t(~(1u<<(field/2)));
        circuit().mode&=uint8_t(~(1u<<(3+field)));
    }
    static bool electronic(unsigned i){return i==1||i>=6;}
    static constexpr unsigned menuCount=5;
    static unsigned menuCountFor(bool elec){return elec?6:5;}
    static unsigned menuAt(bool elec,unsigned i){static constexpr uint8_t control[]={0,3,4,2,5},electronics[]={1,6,8,7,9,10};return elec?electronics[i]:control[i];}
    static unsigned menuPos(unsigned id){const unsigned n=menuCountFor(electronic(id));for(unsigned i=0;i<n;++i)if(menuAt(electronic(id),i)==id)return i;return 0;}
    void switchTab(){
        if(electronic(menu)){lastCircuit=menu;menu=lastControl;}
        else {lastControl=menu;menu=lastCircuit;}
    }
    bool specialCircuit()const{return formMenu&&formResult;} // sweep or E24 recommendation
    void init(Resume *saved=nullptr) {
        menu=saved&&saved->engineeringMenu<11?saved->engineeringMenu:0;
        lastControl=electronic(menu)?0:menu;lastCircuit=electronic(menu)?menu:1;returnSource=false;impMask=impApprox=0;rlcChart=nullptr;
        formKind=formFocus=0;formFresh=true;formResult=formMenu=false;rc.init();response.init();system=nullptr;resume=saved;
        if(resume&&resume->physical) {
            const auto &p=*resume->physical;
            memcpy(rc.text,p.rcText,sizeof(rc.text));
            memcpy(rc.designText,p.rcDesign,sizeof(rc.designText));
            memcpy(response.text,p.stepText,sizeof(response.text));
            rc.high=p.flags&1;rc.designLive=p.flags&2;rc.designC=p.flags&4;rc.e12=p.flags&8;
            response.second=p.flags&16;
        }
    }
    void savePhysical() {
        if(!resume||!resume->physical)return;
        auto &p=*resume->physical;
        memcpy(p.rcText,rc.text,sizeof(rc.text));
        if(rc.designLive)memcpy(p.rcDesign,rc.designText,sizeof(rc.designText));
        memcpy(p.stepText,response.text,sizeof(response.text));
        p.flags=(rc.high?1:0)|(rc.designLive?2:0)|(rc.designC?4:0)|(rc.e12?8:0)|(response.second?16:0);
    }
    bool ensurePhysical() {
        if(!resume||resume->physical)return true;
        auto p=static_cast<PhysicalDraft*>(malloc(sizeof(PhysicalDraft)));
        if(!p)return false;
        resume->physical=new(p) PhysicalDraft{};
        for(unsigned i=0;i<sources::Count;++i)sources::init(resume->physical->forms[i],sources::Kind(i));
        for(unsigned i=0;i<circuits::Count;++i)resume->physical->circuit[i].init(circuits::Kind(i));
        savePhysical();return true;
    }
    LinkPrefs *prefs(analysis::Source from) const {
        return resume&&resume->physical&&from!=analysis::Source::Free?
            &resume->physical->link[unsigned(from)-1]:nullptr;
    }
    bool e24MatchForm()const{return formKind==unsigned(sources::Count)+unsigned(circuits::Count);}
    bool circuitForm()const{return formKind>=sources::Count&&!e24MatchForm();}
    unsigned circuitKind()const{return formKind-sources::Count;}
    circuits::Draft &circuit()const{return resume->physical->circuit[circuitKind()];}
    bool impedanceForm()const{return circuitKind()==circuits::Impedance;}
    bool complexResult()const{return circuitKind()==circuits::Rlc||impedanceForm();}
    unsigned circuitFields()const{return complexResult()?4:circuitKind()==circuits::Levels?2:3;}
    unsigned circuitModes()const{return circuitKind()==circuits::Rlc?2:circuitKind()==circuits::Levels?4:3;}
    unsigned circuitResults()const{return circuitKind()==circuits::Rlc?6:impedanceForm()?4:circuitKind()==circuits::Levels?5:2;}
    // Reuse the existing result selection byte; no persistent flags, heap
    // state or resume-format changes. Ordinary RLC results use indices 0..5.
    static constexpr unsigned rlcBandBase=6, rlcBandCount=5;
    bool rlcBandPage()const{return circuitForm()&&circuitKind()==circuits::Rlc&&
        formResult&&!formMenu&&formFocus>=rlcBandBase;}
    unsigned rlcBandFocus()const{return formFocus-rlcBandBase;}
    bool bandResult(circuits::Result &out)const {
        double p[3];
        for(unsigned i=0;i<3;++i)if(!parseDecimal(circuit().raw[i],p[i]))return false;
        return circuits::rlcBand(p[0],p[1],p[2],circuit().mode!=0,out);
    }
    bool readImpedance(unsigned operand,plane::XY &z)const {
        if(impMask&(1u<<operand)){z=impCanonical.pair[operand];return true;}
        const unsigned first=operand*2;double x,y;
        return parseDecimal(circuit().raw[first],x)&&parseDecimal(circuit().raw[first+1],y)&&
            circuits::impedanceOperand(x,y,circuit().mode&(2u<<operand),z);
    }
    circuits::ZStatus impedanceValue(circuits::Result &out)const {
        plane::XY a,b;
        if(!readImpedance(0,a)||!readImpedance(1,b))return circuits::ZStatus::Input;
        unsigned mode=circuit().mode;
        if((impMask&1)&&!(impApprox&1))mode&=~(3u<<3);
        if((impMask&2)&&!(impApprox&2))mode&=~(3u<<5);
        return circuits::impedanceXY(a,b,mode,out);
    }
    bool flipImpedance() {
        auto &draft=circuit();const unsigned operand=formFocus/2,first=operand*2,bit=2u<<operand;
        plane::XY z;const bool polar=(draft.mode&bit)!=0;
        if(!readImpedance(operand,z))return false;
        const double values[]={polar?z.x:z.modulus(),polar?z.y:z.phase(true)};
        char raw[2][32];unsigned approximate=0;
        for(unsigned i=0;i<2;++i){
            int digits=14;
            do {calc_decimal::format(raw[i],values[i],digits--);}
            while(strlen(raw[i])>=sizeof(draft.raw[0])&&digits>=8);
            double v;
            if(strlen(raw[i])>=sizeof(draft.raw[0])||!parseDecimal(raw[i],v)||!plane::valid(v))return false;
            if(v!=values[i])approximate|=1u<<(3+first+i);
        }
        // A cache sourced from a previously resumed rounded draft cannot
        // silently claim exact original coordinates.
        const unsigned mask=1u<<operand;
        const bool priorApprox=(impMask&mask)?(impApprox&mask):(draft.mode&(3u<<(3+first)));
        if(priorApprox){approximate|=3u<<(3+first);impApprox|=mask;}
        strcpy(draft.raw[first],raw[0]);strcpy(draft.raw[first+1],raw[1]);
        draft.mode=uint8_t(((draft.mode^bit)&~(3u<<(3+first)))|approximate);
        if(!impMask)new(&impCanonical) ImpedanceCache{};
        impCanonical.pair[operand]=z;impMask|=mask;
        formFresh=true;return true;
    }
    bool circuitResult(circuits::Result &out)const {
        if(impedanceForm())return impedanceValue(out)==circuits::ZStatus::Finite;
        double p[4]={};
        for(unsigned i=0;i<circuitFields();++i)if(!parseDecimal(circuit().raw[i],p[i]))return false;
        const unsigned kind=circuitKind(),mode=circuit().mode;
        return kind==circuits::Rlc?circuits::rlc(p[0],p[1],p[2],p[3],mode!=0,out):
               kind==circuits::Levels?circuits::levels(p[0],p[1],mode,out):circuits::divider(p[0],p[1],p[2],mode,out);
    }
    sources::Draft &form() const {return resume->physical->forms[formKind];}
    bool pidSecond()const{return formKind==sources::Pid&&(form().flags&1);}
    unsigned formFields()const{return formKind==sources::Zpk?7:formKind==sources::Cascade?4:pidSecond()?6:5;}
    unsigned formIndex(unsigned i)const{return pidSecond()&&i>=4?i+1:i;}
    char (&formField(unsigned i)const)[16]{return form().field[formIndex(i)];}
    bool sweepPlan(circuits::SweepPlan &plan) const {
        double p[3];for(unsigned i=0;i<3;++i)if(!parseDecimal(circuit().raw[i],p[i]))return false;
        return plan.prepare(p[0],p[1],p[2],circuit().mode!=0);
    }
    void releaseSweep(){free(rlcChart);rlcChart=nullptr;}
    bool beginSweep(){
        releaseSweep();
        circuits::SweepPlan plan;
        if(!sweepPlan(plan))return false;
        // Ordinary operation keeps only compact chart geometry. On a low
        // memory path the same deterministic chart is rendered on demand.
        if(void *mem=malloc(sizeof(circuits::SweepChart))) {
            rlcChart=new(mem) circuits::SweepChart{};
            rlcChart->plan=plan;
        }
        formFocus=uint8_t(plan.resonance);
        return true;
    }
    bool sweep(unsigned point,circuits::Result &out,double &f)const {
        if(rlcChart)return rlcChart->plan.at(point,out,f);
        circuits::SweepPlan plan;return sweepPlan(plan)&&plan.at(point,out,f);
    }
    unsigned resonancePoint()const {
        if(rlcChart)return rlcChart->plan.resonance;
        circuits::SweepPlan plan;return sweepPlan(plan)?plan.resonance:20;
    }
    bool rlcSweep()const{return circuitForm()&&specialCircuit()&&circuitKind()==circuits::Rlc;}
    bool sweepOverlayMatches(unsigned previous,bool zh)const {
        return rlcSweep()&&rlcChart&&rlcChart->valid&&rlcChart->phase==formFresh&&
            rlcChart->marker.valid&&rlcChart->marker.point==previous&&rlcChart->marker.zh==zh;
    }
    const circuits::SweepChart *chart(circuits::SweepChart &fallback)const{
        circuits::SweepChart *cache=rlcChart;
        if(!cache){
            cache=&fallback;
            if(!sweepPlan(cache->plan))return nullptr;
        }
        return cache->render(formFresh)?cache:nullptr;
    }
    bool e24(circuits::E24Pair &out)const {
        double r1,r2;return parseDecimal(circuit().raw[1],r1)&&parseDecimal(circuit().raw[2],r2)&&circuits::recommend(r1,r2,circuit().mode,out);
    }
    analysis::Source formSource()const{return analysis::Source(unsigned(analysis::Source::Zpk)+formKind);}
    bool formModel(sys::Model &m) const {
        double v[7]={};
        for(unsigned i=0;i<formFields();++i) {
            if(formKind==sources::Zpk&&!sources::activeSlot(form().flags,i))continue;
            if(!parseDecimal(formField(i),v[formIndex(i)])||!isfinite(v[formIndex(i)]))return false;
        }
        return formKind==sources::Zpk?sources::zpk(v,form().flags,m):formKind==sources::Cascade?sources::cascade(v,m):sources::pid(v,m,pidSecond());
    }
    void saveLink() {
        if(!system||!system->linked())return;
        auto p=prefs(system->source);if(!p)return;
        memcpy(p->window,system->window,sizeof(p->window));
        memcpy(p->gainText,system->gainText,sizeof(p->gainText));
        p->mode=system->persistedMode();p->windowMask=system->customWindow;p->live=true;p->tuned=system->tuned;p->probe=system->savedProbe;
    }
    bool allocateSystem() {
        if(system)return true;
        void *mem=malloc(sizeof(analysis::State));if(!mem)return false;
        system=new(mem) analysis::State{};system->init();return true;
    }
    bool ensureSystem() {
        returnSource=false;
        const bool fresh=!system;
        if(!allocateSystem())return false;
        const bool linked=system->linked();
        analysis::Draft *before=resume?resume->system:nullptr;
        if(resume&&!before){
            auto p=static_cast<analysis::Draft*>(malloc(sizeof(analysis::Draft)));
            if(!p){if(fresh){free(system);system=nullptr;}return false;}
            resume->system=new(p) analysis::Draft{};
        }
        if(linked){saveLink();system->init();}
        if((fresh||linked)&&before)system->restore(*before);
        else if(resume&&!before)system->capture(*resume->system);
        return true;
    }
    bool linkSystem(const sys::Model &m,double lo,double hi,double T,analysis::Source from,analysis::Mode target) {
        // A newly allocated State contains factory coefficients, not unsaved user edits.
        // It must not replace a free model already parked in Resume when a link is rebuilt.
        const bool hadFree=system&&!system->linked();
        if(!allocateSystem())return false;
        const bool same=system->source==from;
        // Preserve the independent editable draft; a derived model never
        // replaces it. Store only preferences if changing physical source.
        if(hadFree&&resume&&resume->system)system->capture(*resume->system);
        else if(!same)saveLink();
        if(!system->assignLinked(m,lo,hi,T,from,target))return false;
        returnSource=true;
        if(!same) {
            const auto p=prefs(from);
            if(p&&p->live) {
                system->mode=p->mode;system->tuned=p->tuned;system->savedProbe=p->probe;
                system->customWindow=p->windowMask;
                memcpy(system->gainText,p->gainText,sizeof(p->gainText));
                for(unsigned i=0;i<4;++i)if(p->windowMask&(1u<<i))
                    strcpy(system->window[i],p->window[i]);
            }
        }
        return true;
    }
    void releaseSystem() {
        releaseSweep();
        if(resume)resume->engineeringMenu=menu;
        savePhysical();saveLink();
        if(system){
            if(!system->linked()&&resume&&resume->system)system->capture(*resume->system);
            free(system);system=nullptr;
        }
    }

};
} }
