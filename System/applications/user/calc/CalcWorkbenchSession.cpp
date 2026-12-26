// R10 session tag 05. Only author-entered material and its unit/meaning
// cross a cold boot. Recompute math, don't persist a pointer, bytecode,
// display cache, padding, stale enum union bytes or an archive of favorites.
#include "CalcInternal.h"
#include "CalcWorkbenchSession.h"
namespace calc_internal {
namespace {
using namespace study;
using datum_session::Reader;
using datum_session::Writer;
using datum_session::Tag;

// Conservative complete-envelope high water, counting legacy headers, all 31 unfinished
// data digits, every authored solver field, 5 linked-source preferences, E24 source,
// impedance doubles, UART+PWM and word-operation staging. See session_capacity.py.
static_assert(2556+3+1+3*3+1395+1557+141 <= datum_session::kMaxPayloadBytes,
              "full authored state must fit before autosave is offered");
struct Codec {
    Writer *w; Reader *r; bool good=true;
    uint8_t byte(unsigned v,unsigned max=255) {
        if(!good)return 0;
        uint8_t u=uint8_t(v);
        if(r){good=r->getU8(u)&&u<=max;}else good=v<=max&&w->putU8(u);
        return good?u:0;
    }
    uint64_t word(uint64_t v){
        if(good){if(r)good=r->getU64(v);else good=w->putU64(v);}
        return v;
    }
    void texts(char *p,size_t size,unsigned count=1){
        for(unsigned i=0;good&&i<count;++i,p+=size) {
            if(w){
                // Inputs may be incomplete, but every in-memory field is bounded.
                const size_t n=strnlen(p,size);
                good=n<size&&w->putStr8(p,size-1);
            }else{
                uint8_t n=0;
                good=r->getU8(n)&&n<size&&r->has(n)&&!memchr(r->buf+r->pos,0,n);
                if(good){memcpy(p,r->buf+r->pos,n);p[n]=0;r->pos+=n;}
            }
        }
    }
    template<size_t N> void str(char (&a)[N]){texts(a,N);}
    template<size_t N,size_t M> void strings(char (&a)[N][M]){texts(a[0],M,N);}
    bool done()const{return good&&(!r||r->pos==r->len);}
};
Desk *owner(CalcState *st,unsigned route) {
    if(st->activeWork==route&&st->popup==POPUP_DESK)return &st->desk;
    auto *p=st->scene[route-1];
    return p&&p->popup==POPUP_DESK?reinterpret_cast<Desk*>(p->payload):nullptr;
}
struct SolverFocus {uint8_t cursor;bool fresh;};
bool solverCodec(Codec &c,SolverDraft &s,SolverFocus &f){
    s.mode=Mode(c.byte(unsigned(s.mode),unsigned(Mode::Ode)));
    s.dim=c.byte(s.dim,4);s.degree=c.byte(s.degree,6);s.source=c.byte(s.source);
    s.field=c.byte(s.field,19);s.focus=c.byte(s.focus);
    f.cursor=c.byte(f.cursor);f.fresh=c.byte(f.fresh,1);
    if(s.dim<2||s.degree<1)return false;
    c.texts(s.system[0][0],16,20);c.strings(s.poly);c.strings(s.raw);c.strings(s.parm);
    auto &a=s.formula;
    c.str(a.raw);a.n=c.byte(a.n,8);a.unknown=c.byte(a.unknown);
    if(a.n && a.unknown>=a.n)return false;
    // In an unfinished formula (e.g. a dangling '=') the last accepted name
    // list still belongs to its values. Rescanning would silently rename/drop them.
    c.texts(a.names[0],sizeof(a.names[0]),a.n);c.texts(a.values[0],sizeof(a.values[0]),a.n);
    c.strings(a.limits);
    const uint8_t flags=c.byte((a.autoRange?1:0)|(a.fieldsCurrent?2:0)|(a.extra.second?4:0),7);
    a.autoRange=flags&1;a.fieldsCurrent=flags&2;a.extra.second=flags&4;
    c.strings(a.extra.triple);c.strings(a.extra.seed);c.str(a.extra.ode);c.strings(a.extra.param);
    return c.done();
}

// Taking families[group].n here would link a second 20-family conversion
// database into this cold translation unit. Materialize lengths only at compile time.
struct UnitCounts {uint8_t n[countOf(families)]{};
    constexpr UnitCounts(){for(unsigned i=0;i<countOf(families);++i)n[i]=families[i].n;}
};
static constexpr UnitCounts unitCounts{};
struct RefRecord {
    Quantity q{};Word w{};
    uint8_t tab=0,constant=0,flags=0,category=0;
    char text[65]{},second[16]{},timer[3][16]{};
};
bool refCodec(Codec &c,RefRecord &p){
    auto &q=p.q;auto &w=p.w;
    p.tab=c.byte(p.tab,2);p.constant=c.byte(p.constant,countOf(constants)-1);
    p.flags=c.byte(p.flags,3);p.category=c.byte(p.category,4);
    q.group=c.byte(q.group,countOf(families)-1);
    const unsigned units=unitCounts.n[q.group];
    q.src=c.byte(q.src,units-1);q.dst=c.byte(q.dst,units-1);
    q.focus=c.byte(q.focus,1);q.fromConstant=c.byte(q.fromConstant,countOf(constants));
    const auto f=c.byte(q.fresh|(q.chained<<1)|(q.reverseEdit<<2),7);
    q.fresh=f&1;q.chained=f&2;q.reverseEdit=f&4;
    q.anchorSrc=c.byte(q.chained?q.anchorSrc:0,units-1);c.str(q.raw);
    w.value=c.word(w.value);w.width=c.byte(w.width);w.row=c.byte(w.row,3);
    if(w.width!=8&&w.width!=16&&w.width!=32&&w.width!=64)return false;
    w.pending=Op(c.byte(unsigned(w.pending),unsigned(Op::Div)));
    w.pad=Pad(c.byte(unsigned(w.pad),unsigned(Pad::Timer)));
    auto bits=c.byte(w.signedView|(w.fresh<<1)|(w.negZero<<2)|(w.rhs<<3),15);
    w.signedView=bits&1;w.fresh=bits&2;w.negZero=bits&4;w.rhs=bits&8;
    if(w.pending!=Op::None)w.lhs=c.word(w.lhs);
    if(w.pad==Pad::Float||w.pad==Pad::FloatHex){
        w.floatBits=uint32_t(c.word(w.floatBits));
        const auto ff=c.byte(w.fp.hex|(w.fp.valid<<1),3);w.fp.hex=ff&1;w.fp.valid=ff&2;
        c.str(p.text);
    }else if(w.pad==Pad::Field||w.pad==Pad::Uart||w.pad==Pad::Timer){
        const bool sub=w.pad==Pad::Field;
        w.field.high=c.byte(w.field.high,sub?w.width-1:w.pad==Pad::Timer?3:1);
        w.field.low=c.byte(w.field.low,sub?w.width-1:15);
        w.field.focus=c.byte(w.field.focus,sub?2:1);
        if(sub)w.fieldValue=c.word(w.fieldValue);
        else {
            c.texts(p.text,16);c.str(p.second);
            if(c.r&&c.r->pos==c.r->len){strcpy(p.timer[0],"1000");strcpy(p.timer[1],"72");strcpy(p.timer[2],"25");}
            else {if(c.byte(1)!=1)return false;c.strings(p.timer);}
        }
    }
    return c.done();
}
bool reference(Codec &c,Desk &d){
    RefRecord p{};
    if(c.w){
        if(d.page<Units||d.page>Bits)return false;
        p.tab=unsigned(d.page)-Units;p.q=d.q;p.w=d.reg;p.constant=d.constant;
        p.flags=d.const_units|(d.unitFromConst<<1);p.category=d.picker.category;
        if(d.reg.pad==Pad::Float||d.reg.pad==Pad::FloatHex)copyStrSafe(p.text,sizeof(p.text),d.result);
        if(d.reg.pad==Pad::Uart||d.reg.pad==Pad::Timer){copyStrSafe(p.text,16,d.result);copyStrSafe(p.second,16,d.result+16);
            for(unsigned i=0;i<3;++i)copyStrSafe(p.timer[i],16,d.result+32+i*16);}
    }
    if(!refCodec(c,p))return false;
    if(c.r){
        d.selectReference(p.tab); d.q=p.q;d.reg=p.w;d.constant=p.constant;
        d.const_units=p.flags&1;d.unitFromConst=p.flags&2;d.picker.category=p.category;
        if(d.reg.pad==Pad::Float||d.reg.pad==Pad::FloatHex)strcpy(d.result,p.text);
        if(d.reg.pad==Pad::Uart||d.reg.pad==Pad::Timer){strcpy(d.result,p.text);strcpy(d.result+16,p.second);
            for(unsigned i=0;i<3;++i)strcpy(d.result+32+i*16,p.timer[i]);}
    }
    return true;
}

// Up to five different physical models can each own their chosen window,
// gain & probe preferences. The read-only formatted linked coefficients are
// intentionally never stored as their free editable counterpart.
void modelCodec(Codec &c,analysis::Draft &d){
    c.texts(d.text[0][0],16,8);c.strings(d.window);c.str(d.gainText);
    d.mode=analysis::Mode(c.byte(d.mode,analysis::Count-1));
    d.tuning=c.byte(d.tuning,1);d.probe.manual=c.byte(d.probe.manual,1);c.str(d.probe.time);
}
void physicalCodec(Codec &c,eng::PhysicalDraft &p){
    p.flags=c.byte(p.flags,31);c.strings(p.rcText);c.strings(p.rcDesign);c.strings(p.stepText);
    for(auto &f:p.forms){f.flags=c.byte(f.flags);c.strings(f.field);}
    for(auto &v:p.circuit){v.mode=c.byte(v.mode);c.strings(v.raw);}
    for(auto &l:p.link){
        l.live=c.byte(l.live,1);if(!l.live)continue;
        l.mode=analysis::Mode(c.byte(l.mode,analysis::Count-1));l.windowMask=c.byte(l.windowMask,15);
        l.tuned=c.byte(l.tuned,1);l.probe.manual=c.byte(l.probe.manual,1);
        c.str(l.probe.time);c.str(l.gainText);c.strings(l.window);
    }
}
struct SysSpot {
    uint8_t page=Engineering,menu=0,form=0,focus=0,control=0,circuit=1,source=0,meta=0;
    uint8_t row=0,col=0,field=0,view=0;
    char target[16]{};
};
bool spot(Codec &c,SysSpot &p){
    p.page=c.byte(p.page,Systems);p.menu=c.byte(p.menu,10);
    p.form=c.byte(p.form,unsigned(sources::Count)+unsigned(circuits::Count));
    p.focus=c.byte(p.focus);p.control=c.byte(p.control,10);p.circuit=c.byte(p.circuit,10);
    p.source=c.byte(p.source,unsigned(analysis::Source::Pid));p.meta=c.byte(p.meta,7);
    p.row=c.byte(p.row,1);p.col=c.byte(p.col,3);p.field=c.byte(p.field,3);
    p.view=c.byte(p.view,analysis::CoefficientImport);
    if(p.page==EngineeringForm&&p.form==unsigned(sources::Count)+unsigned(circuits::Count))c.str(p.target);
    return c.good&&p.page>=Engineering&&!eng::State::electronic(p.control)&&eng::State::electronic(p.circuit);
}

// A rectangular impedance edited into displayed magnitude/phase can incur
// display rounding. Keep the authoritative binary64 XY pair, not only the
// rounded tokens, so toggling back after power off is exactly reversible.
struct ZState {uint8_t mask=0,approx=0;plane::XY z[2]{};};
void impedanceCodec(Codec &c,ZState &z){
    z.mask=c.byte(z.mask,3);z.approx=c.byte(z.approx,3);
    for(unsigned j=0;j<2&&c.good;++j)if(z.mask&(1u<<j)){
        double *v[2]={&z.z[j].x,&z.z[j].y};
        for(auto p:v){uint64_t bits;memcpy(&bits,p,8);bits=c.word(bits);memcpy(p,&bits,8);
            if(!std::isfinite(*p))c.good=false;}
    }
}
template<class T> T *heap(){void *p=malloc(sizeof(T));return p?new(p) T{}:nullptr;}
bool writeSystems(Codec &c,CalcState &st,Desk *d){
    auto &resume=st.engineeringResume;SysSpot p;
    p.menu=resume.engineeringMenu;
    if(d){
        if(d->page<Engineering||d->page>Systems)return false;
        auto &e=d->sheet.engineering;p.page=d->page;p.menu=e.menu;p.control=e.lastControl;p.circuit=e.lastCircuit;
        p.form=e.formKind;p.focus=e.formFocus;p.meta=e.formFresh?1:0;
        if(d->page==Analog){p.focus=e.rc.focus;p.meta=(e.rc.fresh?1:0)|(e.rc.design?2:0);}
        else if(d->page==Control){p.focus=e.response.focus;p.meta=e.response.fresh?1:0;}
        else if(d->page==EngineeringForm&&e.e24MatchForm())copyStrSafe(p.target,sizeof(p.target),d->result);
        if(e.system){
            if(!e.system->linked()&&resume.system)e.system->capture(*resume.system);
            if(d->page==Systems){
                p.source=unsigned(e.system->source);p.row=e.system->row;p.col=e.system->col;
                p.field=e.system->field;p.view=e.system->view;p.meta=e.system->fresh?1:0;
            }
        }
        e.saveLink();e.savePhysical();
    }
    if(!spot(c,p))return false;
    if(c.byte(resume.system!=nullptr,1))modelCodec(c,*resume.system);
    if(c.byte(resume.physical!=nullptr,1))physicalCodec(c,*resume.physical);
    if(d && d->sheet.engineering.impMask){
        auto &e=d->sheet.engineering;ZState z{};z.mask=e.impMask;z.approx=e.impApprox;
        for(unsigned j=0;j<2;++j)if(z.mask&(1u<<j))z.z[j]=e.impCanonical.pair[j];
        c.byte(1);impedanceCodec(c,z); // optional v1 trailing extension
    }
    return c.done();
}
bool readSystems(Codec &c,CalcState &st,Desk &d){
    SysSpot p;if(!spot(c,p))return false;
    eng::Resume tmp{};
    if(c.byte(0,1)){
        if(!(tmp.system=heap<analysis::Draft>()))return false;
        modelCodec(c,*tmp.system);
    }
    if(c.byte(0,1)){
        if(!(tmp.physical=heap<eng::PhysicalDraft>())){free(tmp.system);return false;}
        physicalCodec(c,*tmp.physical);
    }
    ZState z{};
    if(c.good && c.r->pos<c.r->len){if(c.byte(0)!=1)c.good=false;else impedanceCodec(c,z);}
    if(!c.done() || (p.page!=Engineering&&p.page!=Systems&&!tmp.physical) ||
       (p.page==Systems && !(p.source?bool(tmp.physical):bool(tmp.system)))){
        free(tmp.system);free(tmp.physical);return false;
    }
    auto &resume=st.engineeringResume;auto &e=d.sheet.engineering;
    free(resume.system);free(resume.physical);resume.system=tmp.system;resume.physical=tmp.physical;
    resume.engineeringMenu=p.menu;e.init(&resume);e.lastControl=p.control;e.lastCircuit=p.circuit;
    d.page=Page(p.page);e.formKind=p.form;
    if(z.mask){new(&e.impCanonical) eng::State::ImpedanceCache{};e.impMask=z.mask;e.impApprox=z.approx;
        for(unsigned j=0;j<2;++j)if(z.mask&(1u<<j))e.impCanonical.pair[j]=z.z[j];}
    if(p.page==Systems&&!p.source){
        if(!e.ensureSystem()){d.page=Engineering;d.error=Error::RestoreNoRoom;return false;}
        auto &m=*e.system;m.row=p.row;m.col=p.col;m.field=p.field;m.fresh=p.meta&1;
        // Results/confirmation/unfinished imports re-open their editable inputs.
        m.view=p.view==analysis::Window?analysis::Window:analysis::Coefficients;
    } else if(p.page==Systems){ // regenerate from authoritative physical text
        const auto from=analysis::Source(p.source);
        if(from==analysis::Source::RC){e.menu=1;d.page=Analog;}
        else if(from==analysis::Source::Step){e.menu=2;d.page=Control;}
        else {e.formKind=uint8_t(p.source-unsigned(analysis::Source::Zpk));e.menu=3+e.formKind;d.page=EngineeringForm;}
        engineeringKey(d,KEY_F5);
        if(d.page!=Systems||!e.system||e.system->source!=from){
            // Original source is still pending, e.g. when materializing its derived
            // chart lacked RAM. Never replace this record with a half-open source.
            if(d.error==Error::Full)d.error=Error::RestoreNoRoom;
            free(e.system);e.system=nullptr;d.page=Engineering;return false;
        }
    } else if(p.page==Analog){e.rc.design=p.meta&2;e.rc.focus=p.focus<(e.rc.design?2:3)?p.focus:0;e.rc.fresh=p.meta&1;}
    else if(p.page==Control){e.response.focus=p.focus<e.response.fields()?p.focus:0;e.response.fresh=p.meta&1;}
    else if(p.page==EngineeringForm){
        if(e.e24MatchForm())strcpy(d.result,p.target);
        const unsigned n=e.e24MatchForm()?1:e.circuitForm()?e.circuitFields():e.formFields();
        e.formFocus=p.focus<n?p.focus:0;e.formFresh=p.meta&1;
    }
    return true;
}
} // namespace

bool captureWorkbench(Writer &w,CalcState *st){
    if(!st)return false;
    const size_t before=w.pos;size_t outer;
    if(!w.beginTag(Tag::WorkbenchMin,outer)||!w.putU8(1))return false;
    bool any=false;
    for(unsigned route=2;route<=6;route+=2){
        Desk *d=owner(st,route);
        const bool live=route==2?bool(st->linearDraft):route==4?(d || st->engineeringResume.system || st->engineeringResume.physical):bool(d);
        Reader old{};const bool still=datum_session::pendingWorkbenchPart(route,old);
        // A failed materialization (e.g. low heap) leaves its old draft pending;
        // never certify the half-initialized live owner's default as a new save.
        if(live&&still){w.overflow=true;return false;}
        if(!live&&!still)continue;
        size_t section;
        if(!w.beginTag(Tag(route),section))return false;
        Codec c{&w,nullptr};bool ok=true;
        if(!live){
            if(!w.overflow&&old.len<=w.cap-w.pos){memcpy(w.buf+w.pos,old.buf,old.len);w.pos+=old.len;}
            else ok=false;
        }else if(route==2){
            auto &s=*st->linearDraft;
            SolverFocus f{255,true};
            if(d&&d->page==Solver){d->sheet.snapshot(s);f={d->sheet.cursor,d->sheet.fresh};}
            ok=solverCodec(c,s,f);
        }else if(route==4)ok=writeSystems(c,*st,d);
        else ok=reference(c,*d);
        if(!ok||!w.endTag(section)){w.overflow=true;return false;}
        any=true;
    }
    if(!any){w.pos=before;return false;}
    return w.endTag(outer);
}

void restoreWorkbench(unsigned route,CalcState *st){
    Reader r{};if(!datum_session::pendingWorkbenchPart(route,r))return;
    Codec c{nullptr,&r};auto &d=st->desk;bool ok=false;
    if(route==2&&d.page==Solver&&st->linearDraft){
        // Stage before publishing. Formula favorites originate solely in FRM1.
        SolverDraft *tmp=heap<SolverDraft>();if(!tmp)return;
        SolverFocus f{255,true};
        if(solverCodec(c,*tmp,f)){
            tmp->formula.favorites=st->linearDraft->formula.favorites;
            free(st->linearDraft);st->linearDraft=tmp;d.sheet.restore(*tmp);
            if(d.sheet.editingExpr()&&f.cursor<=strlen(d.sheet.expression()))d.sheet.cursor=f.cursor;
            d.sheet.fresh=f.fresh;ok=true;
        }else free(tmp);
    }else if(route==4&&d.page==Engineering)ok=readSystems(c,*st,d);
    else if(route==6&&d.page>=Units&&d.page<=Bits)ok=reference(c,d);
    if(ok){
        // A successful retry clears only the diagnostic set by restore itself.
        // Ordinary Full/range/input errors belong to the user's active editor.
        if(d.error==Error::RestoreNoRoom)d.error=Error::None;
        datum_session::usedWorkbenchPart(route);
    }
}
} // namespace calc_internal
