// An authored graph is not a cache: expressions, stable IDs, order, visibility,
// local parameters and data sources survive, never worker pointers or pixels.
#include "CalcInternal.h"
#include "CalcFrozenGraph.h"
#include "CalcGraphStore.h"
#include "CalcGraphPrivate.h"
#include <utility>
namespace calc_internal {
namespace {
using R=datum_session::Reader;using W=datum_session::Writer;
using M=calc_mixed::Layers;using K=calc_mixed::Kind;
constexpr auto tag=datum_session::Tag::GraphRegistry;
bool writeBox(W &w,const calc_data::Bounds &b){
    return w.putF64(b.xmin)&&w.putF64(b.xmax)&&w.putF64(b.ymin)&&w.putF64(b.ymax);
}
bool readBox(R &r,calc_data::Bounds &b){
    return r.getF64(b.xmin)&&r.getF64(b.xmax)&&r.getF64(b.ymin)&&r.getF64(b.ymax)&&b.good(PLOT_W,PLOT_H);
}
template<size_t N>bool string(R &r,char (&s)[N]){
    if(!r.has(1)||r.buf[r.pos]>=N||!r.has(1+r.buf[r.pos]))return false;
    if(memchr(r.buf+r.pos+1,0,r.buf[r.pos]))return false;
    return r.getStr8(s,N);
}
bool parameterChanged(const graph_form::Parameter &p){
    return p.enabled||p.value!=1.||p.min!=-3.||p.max!=3.||p.step!=.5;
}
uint16_t provisional(const M &m){return m.adding&&m.selected<m.size?m.ids[m.selected]:0;}
uint16_t traceId(const CalcState *st,const M &m){
    if(m.trace==-2)return m.dataId;
    if(m.trace>=0&&unsigned(m.trace)<m.size)return m.ids[m.trace];
    return st->plot_trace_fn>=0&&st->plot_trace_fn<CALC_PLOT_SLOTS?m.scalarIds[st->plot_trace_fn]:0;
}
bool writeData(W &w,const calc_data::Overlay &o,const calc_data::ModelSnapshot *snapshot){
    unsigned mode=o.liveBook()?1:0;
    if(!w.putU8(mode|(o.fitEnabled?2:0)|(o.fromTable?4:0)|(snapshot?32:0)|(!mode&&o.hasFit?8:0)|(!mode&&o.rDefined?16:0))||
       !writeBox(w,o.original))return false;
    if(mode)return true;
    if(!w.putU8(o.xSlot)||!w.putU8(o.ySlot)||!w.putU8(o.n)||!writeBox(w,o.fitted))return false;
    for(unsigned i=0;i<o.n;++i)if(!w.putF64(o.pair[i][0])||!w.putF64(o.pair[i][1]))return false;
    if(snapshot){
        const auto &f=snapshot->fit;
        if(!w.putU8(unsigned(f.model))||!w.putU32(snapshot->excluded))return false;
        for(unsigned i=0;i<o.n;++i)if(!w.putU8(snapshot->sourceRow[i]))return false;
        if(!o.hasFit)return true;
        if(!w.putF64(o.fitX0)||!w.putF64(o.fitX1)||!w.putF64(f.r2)||!w.putF64(f.center)||!w.putF64(f.scale)||!w.putF64(f.yScale))return false;
        for(unsigned i=0;i<lab_model::parameterCount(f.model);++i)if(!w.putF64(f.beta[i]))return false;
        return true;
    }
    return (!o.hasFit||(w.putF64(o.fitX0)&&w.putF64(o.fitX1)&&w.putF64(o.fitY0)&&w.putF64(o.fitY1)))
         &&(!o.rDefined||w.putF64(o.r));
}
bool readData(R &r,calc_data::Overlay &o,M &m,calc_data::ModelSnapshot *&frozen){
    uint8_t f;if(!r.getU8(f)||f>63||!readBox(r,o.original))return false;
    o.fitEnabled=f&2;o.fromTable=f&4;o.hasFit=f&8;o.rDefined=f&16;
    if(f&1){if(f&60)return false;o.setLiveBook(true);return true;}
    if(!r.getU8(o.xSlot)||!r.getU8(o.ySlot)||!r.getU8(o.n)||!o.n||o.n>24||!readBox(r,o.fitted))return false;
    if(!(o.listSource()||o.xSlot==255||(o.fromTable&&o.xSlot<4)))return false;
    for(unsigned i=0;i<o.n;++i)for(double &v:o.pair[i])if(!r.getF64(v)||!isfinite(v))return false;
    if(f&32){
        if(o.fromTable||o.rDefined||o.xSlot!=255||m.spare()<256u)return false;
        auto *mem=malloc(sizeof(calc_data::ModelSnapshot));if(!mem)return false;
        auto &s=*(frozen=new(mem)calc_data::ModelSnapshot{});auto &fit=s.fit;
        uint8_t model;if(!r.getU8(model)||model>=lab_model::modelCount||!r.getU32(s.excluded)||(s.excluded>>o.n))return false;
        fit.model=lab_model::Model(model);
        for(unsigned i=0;i<o.n;++i)if(!r.getU8(s.sourceRow[i])||(i&&s.sourceRow[i]<=s.sourceRow[i-1]))return false;
        if(!o.hasFit)return true;
        if(!r.getF64(o.fitX0)||!r.getF64(o.fitX1)||!std::isfinite(o.fitX0)||!std::isfinite(o.fitX1)||o.fitX0>o.fitX1||
            !r.getF64(fit.r2)||std::isinf(fit.r2)||!r.getF64(fit.center)||!std::isfinite(fit.center)||
            !r.getF64(fit.scale)||!std::isfinite(fit.scale)||!(fit.scale>0)||!r.getF64(fit.yScale)||!std::isfinite(fit.yScale)||!(fit.yScale>0))return false;
        for(unsigned i=0;i<lab_model::parameterCount(fit.model);++i)if(!r.getF64(fit.beta[i])||!std::isfinite(fit.beta[i]))return false;
        fit.valid=true;return true;
    }
    if(o.hasFit&&(!r.getF64(o.fitX0)||!r.getF64(o.fitX1)||!r.getF64(o.fitY0)||!r.getF64(o.fitY1)||
       !isfinite(o.fitX0)||!isfinite(o.fitX1)||!isfinite(o.fitY0)||!isfinite(o.fitY1)||!(o.fitX0<o.fitX1)))return false;
    return !o.rDefined||(r.getF64(o.r)&&isfinite(o.r)&&fabs(o.r)<=1.);
}
struct Lease{
    M *m=nullptr;calc_data::Overlay *data=nullptr;
    ~Lease(){if(m){m->~Layers();free(m);}if(data){data->~Overlay();free(data);}}
};
bool decode(R &r,void *opaque){
    auto *st=static_cast<CalcState*>(opaque);
    uint8_t version,flags,n;uint16_t next,rowId,trace,point;
    if(!r.getU8(version)||(version<1||version>4)||!r.getU8(flags)||flags>(version==1?1:7)||!r.getU8(n)||n>calc_mixed::maxCount||
       !r.getU16(next)||!r.getU16(rowId)||!r.getU16(trace)||!r.getU16(point))return false;
    Lease lease;void *p=malloc(sizeof(M));if(!p)return false;
    lease.m=new(p) M(st->deg_mode);auto &m=*lease.m;
    m.coldOrigin=flags>>1;
    if(m.coldOrigin==2&&(!r.getU8(m.coldNav)||m.coldNav>3||!r.getU8(m.coldPage)))return false;
    if(m.coldOrigin==3&&(!r.getI16(m.coldHistory)||m.coldHistory<0||!r.getU16(m.coldScroll)))return false;
    // RC1 inline v4 remains readable. Normal v6 uses the old row format
    // and a separately checked optional envelope role, so v5 can read it.
    const uint16_t role=version>=4?0:datum_session::pendingGraphQuickId();
    if(version>=4&&!r.getU16(m.quickId))return false;
    if(version<4)m.quickId=role;
    for(unsigned j=0;j<n;++j){
        uint8_t typ,opts;uint16_t id;
        if(!r.getU8(typ)||typ>(version>=3?11:10)||!r.getU8(opts)||opts>15||!r.getU16(id)||!id||
           (next&&id>=next)||m.rowOf(id)!=m.orderN)return false;
        if(typ<4){
            if(!st->plot_expr[typ][0]||m.scalarIds[typ]||st->plot_enabled[typ]!=bool(opts&1)||(opts&12))return false;
            if(opts&2){
                uint8_t on;auto &a=m.local[typ];
                if(!r.getU8(on)||on>1||!r.getF64(a.value)||!r.getF64(a.min)||!r.getF64(a.max)||!r.getF64(a.step)||!a.valid())return false;
                a.enabled=on;
            }
            m.newId();m.scalarIds[typ]=id;
        }else if(typ>=10){
            if(opts&14)return false;
            M::SavedData *node=nullptr;
            if(typ==11){if(m.spare()<sizeof(M::SavedData)+sizeof(calc_data::Overlay))return false;
                p=malloc(sizeof(M::SavedData));if(!p)return false;node=new(p) M::SavedData{m.savedData,nullptr,nullptr,id};m.savedData=node;}
            else if(lease.data)return false;
            auto &data=node?node->o:lease.data;auto &snap=node?node->frozen:m.frozen;
            p=malloc(sizeof(calc_data::Overlay));if(!p)return false;data=new(p)calc_data::Overlay{};
            if(!readData(r,*data,m,snap))return false;data->enabled=opts&1;m.newId();if(!node)m.dataId=id;
        }else{
            if(opts&2)return false;
            K k=K(typ-4);if(!m.add(k,st->deg_mode))return false;
            unsigned idx=m.selected;m.ids[idx]=id;auto &l=m.at(idx);
            l.draft.load(m.edit);const auto shape=graph_form::Shape(k);
            for(unsigned i=0;i<graph_form::formulaCount(shape);++i)if(!string(r,m.edit.raw[i])||!m.edit.raw[i][0])return false;
            bool path=k==K::Param||k==K::Polar;
            if(path&&!(opts&4)&&(!string(r,m.edit.bound[0])||!string(r,m.edit.bound[1])))return false;
            if(opts&8){
                if(k==K::Field||k==K::Region||!l.draft.set(m.edit,m.textLimit(idx)))return false;
                if(path&&(!study::parseDecimal(m.edit.bound[0],l.span.lo)||!study::parseDecimal(m.edit.bound[1],l.span.hi)||!l.span.good()))return false;
                l.slow=l.compiled=true;l.defaultRange=opts&4;++m.slowCount;
            }else if(l.commit(k,m.edit,st->deg_mode,opts&4,m.textLimit(idx))!=calc_mixed::Status::Ready)return false;
            l.enabled=opts&1;
        }
        m.order[j]=id;
    }
    for(unsigned i=0;i<4;++i)if(bool(st->plot_expr[i][0])!=bool(m.scalarIds[i]))return false;
    if(r.pos!=r.len||(rowId&&m.rowOf(rowId)>=n)||(trace&&m.rowOf(trace)>=n))return false;
    if(m.quickId){
        const unsigned row=m.rowOf(m.quickId);const int mix=m.mixedAtRow(row);
        if(m.scalarAtRow(row)<0&&(mix<0||(m.kinds[mix]!=K::Implicit&&m.kinds[mix]!=K::Explicit))){
            // A wrong optional role must not hide or invalidate authored
            // graphs. Fall back to a conservative fully retained registry.
            m.quickId=0;
        }
    }
    // Load the live worksheet only for a scene actually linked to it. Do
    // not install a partial registry if a heap lease or durable read failed.
    unsigned live=unsigned(lease.data&&lease.data->liveBook());
    for(auto *p=m.savedData;p;p=p->next)live+=unsigned(p->o->liveBook());
    if((m.savedData&&!lease.data)||live>1||(live&&(!ensureBook(st)||st->book->loadBlocked)))return false;
    m.row=rowId?m.rowOf(rowId):0;m.nextId=next;m.point=point;
    if(trace){unsigned t=m.rowOf(trace);
        m.trace=m.dataAtRow(t)?-2:m.mixedAtRow(t);
        if(auto s=m.scalarAtRow(t);s>=0)st->plot_trace_fn=s;else st->plot_trace_fn=-1;
    }
    st->plot_y_fitted=flags&1;st->mixed=lease.m;lease.m=nullptr;
    st->dataOverlay=lease.data;lease.data=nullptr;
    if(m.trace==-2)selectDataset(st,trace);return true;
}
}
bool restoreGraphRegistry(CalcState *st){
    // A failed allocation leaves the original tag unconsumed and retryable.
    return !datum_session::hasPendingGraph()||datum_session::takePendingTag(tag,decode,st);
}
bool writeGraphRegistry(W &w,const CalcState *st){
    if(!st->mixed)return false;
    const auto &m=*st->mixed;const uint16_t skip=provisional(m);const unsigned n=m.orderN-unsigned(skip!=0);
    // An unused empty registry has the same future identity as a fresh one.
    if(!n&&m.nextId==(skip?2:1)&&!st->plot_y_fitted)return false;
    const uint16_t first=skip&&m.priorSelected<n?m.order[m.priorSelected]:m.currentId();
    const uint16_t target=traceId(st,m);
    const auto *src=(st->mode!=MODE_CALC&&st->graphNav.depth)?st->graphNav.frames:nullptr;
    using G=calc_graph::Page;
    const unsigned origin=!src?0:src->page==G::Calc?1:src->page==G::Book?2:src->page==G::History?3:0;
    size_t off=0;if(!w.beginTag(tag,off)||!w.putU8(m.savedData?3:2)||!w.putU8(unsigned(st->plot_y_fitted)|(origin<<1))||!w.putU8(n)||
       !w.putU16(skip&&uint16_t(skip+1)==m.nextId?skip:m.nextId)||!w.putU16(first==skip?0:first)||
       !w.putU16(target==skip?0:target)||!w.putU16(m.point))return false;
    if(origin==2&&(!w.putU8(src->nav)||!w.putU8(src->sub)))return false;
    if(origin==3&&(!w.putI16(src->history)||!w.putU16(src->scroll)))return false;
    for(unsigned i=0;i<m.orderN;++i){
        unsigned id=m.order[i];if(id==skip)continue;
        int s=m.scalarAtRow(i),j=m.mixedAtRow(i);
        if(s>=0){
            const auto &a=m.local[s];bool local=parameterChanged(a);
            if(!w.putU8(s)||!w.putU8(unsigned(st->plot_enabled[s])|(local?2:0))||!w.putU16(id))return false;
            if(local&&(!w.putU8(a.enabled)||!w.putF64(a.value)||!w.putF64(a.min)||!w.putF64(a.max)||!w.putF64(a.step)))return false;
        }else if(j>=0){
            const auto &l=m.at(j);auto k=m.kinds[j];const auto shape=graph_form::Shape(k);
            if(!w.putU8(4+unsigned(k))||!w.putU8(unsigned(l.enabled)|(l.defaultRange?4:0)|(l.slow?8:0))||!w.putU16(id))return false;
            for(unsigned f=0;f<graph_form::formulaCount(shape);++f)if(!w.putStr8(l.draft.raw[f],191))return false;
            if((k==K::Param||k==K::Polar)&&!l.defaultRange)for(auto &b:l.draft.bound)if(!w.putStr8(b,23))return false;
        }else if(m.dataAtRow(i)&&st->dataOverlay){
            auto *node=m.dataset(id);const auto *o=node?node->o:st->dataOverlay;
            if(!w.putU8(node?11:10)||!w.putU8(o->enabled)||!w.putU16(id)||!writeData(w,*o,node?node->frozen:m.frozen))return false;
        }else {w.overflow=true;return false;}
    }
    return w.endTag(off);
}
}
extern "C" uint16_t CalcGraphQuickId(){
    using namespace calc_internal;
    if(!hotCalc||!hotCalc->mixed)return 0;
    const auto &m=*hotCalc->mixed;
    const unsigned r=m.rowOf(m.quickId);
    const int mixed=m.mixedAtRow(r);
    if(m.scalarAtRow(r)>=0||(mixed>=0&&(m.kinds[mixed]==calc_mixed::Kind::Explicit||m.kinds[mixed]==calc_mixed::Kind::Implicit)))
        return m.quickId;
    return 0;
}
extern "C" size_t CalcGraphSaveAllowance(){
    using namespace calc_internal;
    if(!hotCalc||!hotCalc->mixed)return 0;
    const auto &m=*hotCalc->mixed;
    // 11-byte fixed record, four row metadata bytes, each scalar may own
    // four binary64s; every mixed path may own two 23-byte bounds.
    size_t n=20u+m.orderN*4u;
    for(unsigned i=0;i<4;++i)if(m.scalarIds[i]&&parameterChanged(m.local[i]))n+=33u;
    for(unsigned j=0;j<m.size;++j){
        auto &a=m.at(j);n+=2u+strlen(a.draft.raw[0])+strlen(a.draft.raw[1])+48u;
    }
    for(auto *p=m.savedData;p;p=p->next)n+=512u+(p->frozen?128u:0);
    return n+(hotCalc->dataOverlay?512u:0u)+(m.frozen?128u:0u);
}
