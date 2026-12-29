#include "CalcInternal.h"
#include "graphics/KeyHold.h"
#include "CalcFrozenGraph.h"
#include "../workbench/PlotMeasure.h"
#include "CalcPlotRender.h"
#include "CalcGraphStore.h"
#include "CalcLocalAnalysis.h"
#include "CalcGraphPrivate.h"

namespace calc_internal {
// Mixed-object registry, editors, analysis and navigation; owns no separate application state.
void switchSymbToPlot(CalcState *st);
static void beginMixedField(CalcState *st,bool clear=false);
const char *mixedName(unsigned i);
void syncObjectRegistry(CalcState *st) {
    if(!st->mixed)return;
    unsigned mask=0;
    for(unsigned j=0;j<CALC_PLOT_SLOTS;++j)if(st->plot_expr[j][0])mask|=1u<<j;
    st->mixed->syncCatalog(mask,st->dataOverlay!=nullptr);
}
bool ensureObjectRegistry(CalcState *st) {
    if(!st->mixed&&!restoreGraphRegistry(st)){setToast(st,UI_TR("Cannot restore graphs; retry","无法恢复图层，请重试"));return false;}
    if(!st->mixed) {
        void *mem=malloc(sizeof(calc_mixed::Layers));
        if(!mem){setToast(st,UI_TR("Object memory full","对象内存不足"));return false;}
        st->mixed=new(mem) calc_mixed::Layers(st->deg_mode);
    }
    syncObjectRegistry(st);return true;
}
unsigned objectCount(const CalcState *st) {return st->mixed?st->mixed->orderN:0;}
int scalarObject(const CalcState *st,unsigned row) {
    return st->mixed?st->mixed->scalarAtRow(row):-1;
}
int mixedObject(const CalcState *st,unsigned row) {
    return st->mixed?st->mixed->mixedAtRow(row):-1;
}
bool dataObject(const CalcState *st,unsigned row) {
    return st->mixed&&st->dataOverlay&&st->mixed->dataAtRow(row);
}
static unsigned scalarRow(const CalcState *st,int slot) {
    const auto &m=*st->mixed;
    return slot>=0&&slot<CALC_PLOT_SLOTS?m.rowOf(m.scalarIds[slot]):m.orderN;
}

bool restorePlotHistory(CalcState *st) {
    if(!st->mixed||st->mixed->returnHistory<0)return false;
    const int hist=st->mixed->returnHistory;const unsigned scroll=st->mixed->returnScroll;
    st->mixed->returnHistory=-1;st->mixed->historyEditorDirect=false;returnToCalc(st);
    if(hist<st->hist_count){st->hist_focus=hist;st->hist_hscroll=scroll;histEnsureVisible(st);}
    st->dirty_mask=CALC_DIRTY_FULL;return true;
}
bool mixedFieldEditor(const CalcState *st) {
    return st->mixed&&st->mixed->fieldEditor&&st->plot_editing_fx;
}
const char *graphVariable(const CalcState *st){
    return mixedFieldEditor(st)&&
        (st->mixed->kind()==calc_mixed::Kind::Param||st->mixed->kind()==calc_mixed::Kind::Polar)?"t":
        strchr(st->plot_edit.buf,'=')||(mixedFieldEditor(st)&&st->mixed->kind()!=calc_mixed::Kind::Explicit)?"y":"x";
}
bool mixedParameter(const CalcState *st) {
    return st->mixed&&(st->mixed->kind()==calc_mixed::Kind::Param||st->mixed->kind()==calc_mixed::Kind::Polar);
}
static void returnMixedField(CalcState *st) {
    st->mixed->fieldEditor=false;st->plot_editing_fx=false;
    st->mode=MODE_SYMB;st->popup=POPUP_MIXED;
    st->alpha=st->shift=0;st->ink.width=0;st->dirty_mask=CALC_DIRTY_FULL;
    refreshIndicators(st,false);
}
bool returnMixedScalar(CalcState *st,bool cancel) {
    if(st->mixed&&st->mixed->fieldEditor){returnMixedField(st);return true;}
    if(!st->mixed||!st->mixed->scalarEdit)return false;
    if(cancel&&st->mixed->historyEditorDirect&&restorePlotHistory(st))return true;
    syncObjectRegistry(st);
    if(st->mixed->theoryReturn){
        st->mixed->theoryReturn=false;st->mixed->scalarEdit=false;
        st->mixed->trace=-1;switchSymbToPlot(st);return true;
    }
    st->mixed->scalarEdit=false;st->popup=POPUP_MIXED;st->mode=MODE_SYMB;
    syncObjectRegistry(st);
    if(!cancel){st->mixed->historyEditorDirect=false;const unsigned r=scalarRow(st,st->plot_edit_slot);if(r<objectCount(st))st->mixed->row=uint8_t(r);}
    const unsigned n=objectCount(st);if(st->mixed->row>=n)st->mixed->row=n?n-1:0;
    st->dirty_mask=CALC_DIRTY_FULL;return true;
}
bool pathStop() {return ll_vm_is_key_down(KEY_ON)!=0;}

void openMixed(CalcState *st,bool windows) {openMixed(st,windows,false);}
void openMixed(CalcState *st,bool windows,bool inspect) {
    const bool background=st->mixed&&st->mixed->overflowResult&&!st->mixed->overflowDraftActive;
    if(background)cancelOverflow(st,false);
    if (st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
        st->plot_pending || st->plot_compile_queue || (st->engine.isBusy()&&!background)) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return;
    }
    if(st->plot_motion||st->mixed_motion)finishViewport(st);
    refreshLiveBook(st);
    if(!ensureObjectRegistry(st))return;
    if(st->mode==MODE_CALC&&st->hist_focus>=0){
        st->mixed->returnHistory=st->hist_focus;st->mixed->returnScroll=st->hist_hscroll;st->mixed->historyEditorDirect=false;
    }
    // A mixed-object numeric table uses the plot renderer, but is a NUM source.
    if(!windows)graphEnter(st,calc_graph::Page::Symb,inspect);
    st->mixed->syncAngle(st->deg_mode);
    st->mixed->scalarEdit=false;
    st->mixed->leaveEdit();
    st->mixed->window=windows;st->mixed->table=false;st->mixed->analysis=false;st->mixed->manage=false;
    syncObjectRegistry(st);
    if(!windows){
        if(st->mode==MODE_PLOT&&st->plot_trace_mode){
            auto &m=*st->mixed;uint16_t id=0;
            if(m.trace>=0&&unsigned(m.trace)<m.size)id=m.ids[m.trace];
            else if(m.trace==-2)id=m.dataId;
            else if(st->plot_trace_fn>=0&&st->plot_trace_fn<CALC_PLOT_SLOTS)id=m.scalarIds[st->plot_trace_fn];
            const unsigned r=m.rowOf(id);
            if(r<m.orderN)m.row=uint8_t(r);
        }
        if(st->mode!=MODE_SYMB)st->mixed->scalarFromPlot=st->mode==MODE_PLOT||st->mode==MODE_TABLE;
        st->mode=MODE_SYMB;
    }
    if(st->mixed->row>=objectCount(st))st->mixed->row=0;
    st->popup=POPUP_MIXED;st->shift=st->alpha=0;
    st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
    refreshIndicators(st,false);
}

static void applyDataWindow(CalcState *st,const calc_data::Bounds &b) {
    st->plot_x_min=b.xmin;st->plot_x_max=b.xmax;st->plot_y_min=b.ymin;st->plot_y_max=b.ymax;
    st->plot_autocenter_pending=st->plot_autofit_pending=false;st->plot_y_fitted=true;
    st->plot_trace_mode=false;
    resamplePlot(st);
}
// A single viewport derived from finite samples of ENABLED objects.
// Unbounded fields/regions have no intrinsic extent. For unbounded functions
// use the current x interval; implicit bounds are only the visible contour,
// never a promise that all branches are present.
static bool sampledSceneWindow(CalcState *st,calc_data::Bounds &result){
    struct Extent{
        double x0=INFINITY,x1=-INFINITY,y0=INFINITY,y1=-INFINITY;
        void add(double x,double y){if(!isfinite(x)||!isfinite(y))return;
            x0=fmin(x0,x);x1=fmax(x1,x);y0=fmin(y0,y);y1=fmax(y1,y);}
    } e;
    if(dataActive(st)){
        refreshLiveBook(st);
        auto collect=[&](const calc_data::Overlay &o){if(o.enabled)for(unsigned i=0;i<dataCount(o);++i){
            track::Point q;if(dataPointOf(st,o,i,q))e.add(q.x,q.y);}};
        if(st->dataOverlay)collect(*st->dataOverlay);
        if(st->mixed)for(auto *p=st->mixed->savedData;p;p=p->next)collect(*p->o);
    }
    for(int j=0;j<CALC_PLOT_SLOTS;++j){
        if(!st->plot_enabled[j]||!st->plot_expr[j][0]||!plotSamplesMatchView(st,j))continue;
        const auto &p=st->plot_data[j];
        if(!p.is_implicit&&p.count>1){
            for(int k=0;k<p.count;++k)
                e.add(p.x_min+(p.x_max-p.x_min)*(double(k)/(p.count-1)),p.sampleY(k));
        }else if(p.is_implicit&&p.implicit_bits){
            for(int y=0;y<CALC_PLOT_IMPL_H;++y){
                if(!(y&7)&&pathStop())return false;
                const uint8_t *row=p.implicit_bits+y*(CALC_PLOT_IMPL_W/8);
                for(int by=0;by<CALC_PLOT_IMPL_W/8;++by)if(row[by])for(int bit=0;bit<8;++bit){
                    int x=8*by+bit;
                    if(calcPlotImplTestBit(p.implicit_bits,x,y))
                        e.add(p.x_min+(p.x_max-p.x_min)*(double(x)/(CALC_PLOT_IMPL_W-1)),p.y_max-(p.y_max-p.y_min)*(double(y)/(CALC_PLOT_IMPL_H-1)));
                }
            }
        }
    }
    if(st->mixed){auto &m=*st->mixed;using K=calc_mixed::Kind;
        const calc_mixed::View current{st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max,PLOT_W,PLOT_SAMPLE_H};
        m.prepare(current,st->deg_mode,pathStop);
        for(unsigned i=0;i<m.size;++i){
            const auto k=m.kinds[i];auto &l=m.at(i);
            if(!l.enabled||!l.compiled||k==K::Region||k==K::Field)continue;
            if(l.slow){
                if(!overflowPictureCurrent(st,l))continue;
                auto &pic=*l.picture;
                if(pic.implicit){
                    struct Edges{Extent &e;const calc_mixed::View &v;void line(track::Segment s){
                        auto a=v.at(s.x,s.y),b=v.at(s.u,s.v);e.add(a.x,a.y);e.add(b.x,b.y);
                    }} out{e,pic.view};
                    pic.replayRaster(out);
                }else for(unsigned j=0;j<pic.count;++j){track::Point p;if(pic.sample(j,p))e.add(p.x,p.y);}
                continue;
            }
            if(k==K::Implicit){
                struct Edges{Extent &e;const calc_mixed::View &v;void line(track::Segment s){
                    auto a=v.at(s.x,s.y),b=v.at(s.u,s.v);e.add(a.x,a.y);e.add(b.x,b.y);}};
                auto *t=m.getTape(i,pathStop);if(t){Edges q{e,current};t->replay(q);}if(pathStop())return false;continue;
            }
            const track::Span domain=k==K::Explicit?track::Span{st->plot_x_min,st->plot_x_max}:l.span;
            if(!domain.good())continue;
            for(unsigned j=0;j<=128;++j){
                if(!(j&7u)&&pathStop())return false;
                track::Point q;if(l.position(k,domain.at(j,128),st->deg_mode,q))e.add(q.x,q.y);
            }
        }
    }
    return calc_data::fitAxis(e.x0,e.x1,PLOT_W,result.xmin,result.xmax)&&calc_data::fitAxis(e.y0,e.y1,PLOT_SAMPLE_H,result.ymin,result.ymax)
        &&result.good(PLOT_W,PLOT_SAMPLE_H);
}
void reopenDataGraph(CalcState *st) {
    syncObjectRegistry(st);
    if(st->mixed&&st->mixed->dataId)st->mixed->row=uint8_t(st->mixed->rowOf(st->mixed->dataId));
    closePopup(st);st->mode=MODE_PLOT;st->alpha=0;st->hist_focus=-1;st->plot_editing_fx=false;
    if(firstActivePlotSlot(st)<0)st->plot_trace_mode=objectTraceLimit(st)>0;
    // The current world window and other layers remain authoritative.
    st->plot_autocenter_pending=st->plot_autofit_pending=false;st->plot_y_fitted=true;
    st->toast_until_ms=0;resamplePlot(st);refreshIndicators(st,false);
    if(st->dataOverlay&&st->dataOverlay->liveBook()){
        const auto &o=*st->dataOverlay;
        if(!o.liveN)setToast(st,UI_TR("No plottable XY pairs","没有可绘制的XY配对"));
        else if(o.fitted.xmin<st->plot_x_min||o.fitted.xmax>st->plot_x_max||o.fitted.ymin<st->plot_y_min||o.fitted.ymax>st->plot_y_max)
            setToast(st,UI_TR("XY outside; F4: Fit data","XY 超出视窗，F4 适配数据"));
    }
}
bool plotBook(CalcState *st) {
    if(!st->book||!st->book->commit()){
        setToast(st,UI_TR("Complete current cell first","请先完成当前单元格"));return false;}
    bool pair=false;for(unsigned i=0;i<st->book->n;++i)if(st->book->paired(i)){pair=true;break;}
    if(!pair){setToast(st,UI_TR("Need at least one XY pair","需要至少一组XY配对"));return false;}
    if(!ensureObjectRegistry(st))return false;
    auto &m=*st->mixed;
    for(auto *p=m.savedData;p;p=p->next)if(p->o->liveBook()){selectDataset(st,p->id);break;}
    const bool newLayer=!st->dataOverlay||!st->dataOverlay->liveBook();
    calc_mixed::Layers::SavedData *park=nullptr;
    if(newLayer){
        if(!m.nextId||m.orderN>=calc_mixed::maxCount){setToast(st,UI_TR("16 objects; remove one","对象已满，请先删除"));return false;}
        auto *mem=malloc(sizeof(calc_data::Overlay));if(!mem){setToast(st,UI_TR("No RAM for plot","绘图内存不足"));return false;}
        if(st->dataOverlay){
            if(m.spare()>=sizeof(*park)+sizeof(calc_data::Overlay))park=static_cast<calc_mixed::Layers::SavedData*>(malloc(sizeof(*park)));
            if(!park){free(mem);setToast(st,UI_TR("No RAM for plot","绘图内存不足"));return false;}
            new(park) calc_mixed::Layers::SavedData{m.savedData,st->dataOverlay,m.frozen,m.dataId};
            m.frozen=nullptr;m.dataId=0;
        }
        st->dataOverlay=new(mem) calc_data::Overlay{};
        st->dataOverlay->original={st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max};
        st->dataOverlay->setLiveBook(true);st->dataOverlay->fitEnabled=true;
    }
    refreshLiveBook(st);
    auto &o=*st->dataOverlay;
    if(!o.liveN){
        if(newLayer){o.~Overlay();free(st->dataOverlay);st->dataOverlay=nullptr;
            if(park){st->dataOverlay=park->o;m.frozen=park->frozen;m.dataId=park->id;free(park);}}
        setToast(st,UI_TR("Data range invalid","数据范围无效"));return false;
    }
    if(park)m.savedData=park;
    graphEnter(st,calc_graph::Page::Plot);
    syncObjectRegistry(st);
    selectGraphLayer(st,st->mixed->dataId,true);
    o.fitEnabled=true;
    // A second visit is a fresh Data action too, never inherit a Calc window.
    st->plot_x_min=o.fitted.xmin;st->plot_x_max=o.fitted.xmax;
    st->plot_y_min=o.fitted.ymin;st->plot_y_max=o.fitted.ymax;
    st->mixed->point=0;st->plot_trace_mode=true;
    reopenDataGraph(st);return true;
}
static bool activateToolPlot(CalcState *st,const calc_toolplot::Snapshot &snapshot){
    if(!st->toolPlot){void *mem=malloc(sizeof(calc_toolplot::Snapshot));if(mem)st->toolPlot=new(mem) calc_toolplot::Snapshot;}
    if(!st->toolPlot){setToast(st,UI_TR("No RAM for plot","绘图内存不足"));return false;}
    *st->toolPlot=snapshot;st->toolPlot->active=true;st->shift=st->alpha=0;st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;return true;
}
bool plotBookDistribution(CalcState *st,bool box,unsigned col){
    lab_book::ColumnSummary summary;
    if(!st->book||!st->book->commit()||!lab_book::columnSummary(*st->book,col,summary)||!summary.n){
        setToast(st,UI_TR("No finite data","没有有效数据"));return false;}
    calc_toolplot::Snapshot fresh;
    if(!fresh.fitDistribution(box,col,summary.n,summary.missing,summary.low,summary.q1,summary.median,summary.q3,summary.high))return false;
    if(!box){for(unsigned i=0;i<st->book->n;++i){double v=st->book->value(i,col);if(std::isfinite(v)&&!fresh.push(v))return false;}if(!fresh.finishHistogram())return false;}
    return activateToolPlot(st,fresh);
}
bool showSolverODEPlot(CalcState *st,const float*x,const float*y,unsigned n,bool phase){
    calc_toolplot::Snapshot fresh;if(!fresh.fitPath(x,y,n,phase)){setToast(st,UI_TR("No finite path","没有有效曲线"));return false;}return activateToolPlot(st,fresh);
}
static void editScalarObject(CalcState *st,int slot,bool implicit=false) {
    auto &m=*st->mixed;
    enterSymbMode(st);st->symb_sel=slot;m.scalarEdit=true;m.form.clear();m.form.localA=m.local[slot].enabled;
    st->plot_edit_slot=slot;
    editorSetText(&st->plot_edit,st->plot_expr[slot],SYMB_VIS);
    if(implicit&&!st->plot_edit.len)editorSetText(&st->plot_edit,"x^2+y^2=1",SYMB_VIS);
    st->plot_editing_fx=true;st->ink.width=0;st->dirty_mask=CALC_DIRTY_FULL;
    resetCursorBlink(st);
}
static void toggleScalarObject(CalcState *st,int slot) {
    if(slot<0||slot>=CALC_PLOT_SLOTS||!st->plot_expr[slot][0])return;
    st->plot_enabled[slot]=!st->plot_enabled[slot];
    if(st->plot_enabled[slot]&&!plotSamplesMatchView(st,slot)){
        queuePlotCompile(st,slot);startQueuedPlotCompile(st);
    }else if(!st->plot_enabled[slot]){
        st->plot_compile_queue&=uint8_t(~(1u<<slot));
        if(st->plot_trace_fn==slot)st->plot_trace_fn=firstActivePlotSlot(st);
    }
    st->dirty_mask=CALC_DIRTY_FULL;
}
bool compareBookTheory(CalcState *st) {
    if(!plotBook(st))return false;
    if(!st->mixed){void *p=malloc(sizeof(calc_mixed::Layers));if(!p){setToast(st,UI_TR("Object memory full","对象内存不足"));return false;}st->mixed=new(p) calc_mixed::Layers(st->deg_mode);}
    auto &m=*st->mixed;
    syncObjectRegistry(st);
    if(objectCount(st)>=calc_mixed::maxCount){setToast(st,UI_TR("16 objects; remove one","对象已满，请先删除"));return false;}
    int slot=-1;
    for(int i=0;i<CALC_PLOT_SLOTS;++i)if(!st->plot_expr[i][0]){slot=i;break;}
    if(slot<0){
        // Keep the live graph as source; a fifth explicit item remains
        // available in SYMB's fast editor, but never replace existing curves.
        const unsigned prior=m.row;
        if(!m.add(calc_mixed::Kind::Explicit,st->deg_mode)){setToast(st,UI_TR("Object limit","对象已满"));return false;}
        m.priorSelected=prior;m.theoryReturn=true;m.adding=true;m.beginEdit();m.edit.raw[0][0]=0;beginMixedField(st);return true;
    }
    m.theoryReturn=true;m.scalarFromPlot=true;m.trace=-1;
    editScalarObject(st,slot);editorClear(&st->plot_edit);resetCursorBlink(st);
    st->dirty_mask=CALC_DIRTY_FULL;return true;
}
bool sendHistoryToPlot(CalcState *st,const char *expr) {
    if(!expr||!*expr||strlen(expr)>=CALC_EXPR_MAX)return false;
    char saved[CALC_EXPR_MAX];copyStrSafe(saved,sizeof(saved),expr);
    const int history=st->hist_focus;const unsigned scroll=st->hist_hscroll;
    openMixed(st);
    if(st->popup!=POPUP_MIXED)return false;
    st->mixed->returnHistory=history;st->mixed->returnScroll=scroll;st->mixed->historyEditorDirect=true;
    int slot=-1;
    for(int i=0;i<CALC_PLOT_SLOTS;++i)if(!st->plot_expr[i][0]){slot=i;break;}
    if(slot<0){
        auto &m=*st->mixed;
        const unsigned prior=m.row;
        if(strlen(saved)>=sizeof(m.edit.raw[0])||!m.add(calc_mixed::Kind::Explicit,st->deg_mode)){
            setToast(st,UI_TR("Object limit","对象已满"));return false;
        }
        m.priorSelected=prior;m.adding=true;m.beginEdit();strcpy(m.edit.raw[0],saved);m.focus(0);beginMixedField(st);return true;
    }
    editScalarObject(st,slot);
    editorSetText(&st->plot_edit,saved,SYMB_VIS);
    return true;
}
static bool crossTarget(const CalcState *st,int slot) {
    return plotSlotEnabled(st,slot)&&plotRpnReady(st,slot)&&!st->engine.isImplicitPlot(slot);
}
static int nextCrossTarget(const CalcState *st,int slot) {
    for(int i=1;i<=CALC_PLOT_SLOTS;++i){int j=(slot+CALC_PLOT_SLOTS+i)%CALC_PLOT_SLOTS;if(crossTarget(st,j))return j;}
    return -1;
}
// Lease the existing native SYMB editor to one formula field. Keep
// object drafts separate and never exchange or overwrite the Calc draft.
static void beginMixedField(CalcState *st,bool clear) {
    auto &m=*st->mixed;if(!m.editing||!m.isFormula())return;
    editorSetText(&st->plot_edit,clear?"":m.expression(),SYMB_VIS);
    st->plot_edit_slot=0;st->plot_editing_fx=true;m.fieldEditor=true;
    st->popup=POPUP_NONE;st->mode=MODE_SYMB;st->alpha=st->shift=0;
    st->ink.width=0;st->dirty_mask=CALC_DIRTY_FULL;resetCursorBlink(st);
    refreshIndicators(st,false);
}
bool storeMixedField(CalcState *st,uint32_t key) {
    char prepared[CALC_EXPR_MAX];int error;
    const char *text=prepareMathDraft(st->plot_edit,prepared,error);
    if(showEmptyMathField(st,st->plot_edit,SYMB_VIS,error))return false;
    auto &m=*st->mixed;
    if(!*text){setToast(st,UI_TR("Fill formula","请输入公式"));return false;}
    copyStrSafe(m.expression(),sizeof(m.expression()),text);
    const bool commit=key==KEY_F5||key==KEY_PLOT||(key==KEY_ENTER&&m.field+1U==m.fields());
    returnMixedField(st);
    if(commit){
        const bool theory=m.theoryReturn;
        if(saveMixedObject(st)&&(theory||key==KEY_PLOT)){m.theoryReturn=false;m.trace=m.selected;switchSymbToPlot(st);return true;}
    }else{
        m.focus(graph_form::step(graph_form::Shape(m.kind()),m.field,key==KEY_UP?-1:1));
        if(m.isFormula())beginMixedField(st);
    }
    syncObjectRegistry(st);
    return true;
}
static bool graphDraftChanged(const CalcState *st){
    const auto &m=*st->mixed;
    if(m.scalarEdit)return m.form.localA!=m.local[st->plot_edit_slot].enabled||strcmp(st->plot_edit.buf,st->plot_expr[st->plot_edit_slot])!=0;
    if(!m.editing||m.selected>=m.size)return false;
    const auto &old=m.at(m.selected).draft;
    for(unsigned i=0;i<m.formulas();++i){
        const char *value=m.fieldEditor&&i==m.field?st->plot_edit.buf:m.edit.raw[i];
        if(strcmp(value,old.raw[i]))return true;
    }
    return memcmp(m.edit.bound,old.bound,sizeof(m.edit.bound))!=0;
}
void cancelGraphForm(CalcState *st){
    auto &m=*st->mixed;
    if(graphDraftChanged(st)&&!m.form.confirm){
        m.form.confirm=true;setToast(st,UI_TR("F6 again to discard","再次F6放弃修改"));return;
    }
    m.form.confirm=false;st->toast_until_ms=0;
    if(m.fieldEditor||m.editing){
        if(m.fieldEditor)returnMixedField(st);
        const bool theory=m.theoryReturn;m.theoryReturn=false;
        m.leaveEdit();
        if(m.historyEditorDirect&&restorePlotHistory(st))return;
        if(theory){switchSymbToPlot(st);return;}
        st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    st->plot_editing_fx=false;m.form.clear();
    if(returnMixedScalar(st,true))return;
    openMixed(st);
}
void graphInsertMenu(CalcState *st){
    auto &m=*st->mixed;m.form.tools=true;m.form.tool=0;
    st->popup=POPUP_MIXED;st->dirty_mask=CALC_DIRTY_FULL;
}
unsigned mixedAnalysisCount(const calc_mixed::Layers &m){
    if(m.trace<0)return 1;
    const auto k=m.kinds[m.trace];const bool slow=m.at(m.trace).slow;
    if(k==calc_mixed::Kind::Explicit)return slow?4:7;
    if(k==calc_mixed::Kind::Implicit)return 4;
    return slow||k==calc_mixed::Kind::Region?1:k==calc_mixed::Kind::Field?2:4;
}
int mixedLocalAction(const calc_mixed::Layers &m,unsigned choice){
    if(m.trace<0)return -1;
    const auto k=m.kinds[m.trace];
    if(k==calc_mixed::Kind::Implicit)return choice>=1&&choice<=3?int(choice)-1:-1;
    if(k==calc_mixed::Kind::Explicit){unsigned first=m.at(m.trace).slow?1:4;if(choice>=first&&choice<first+3)return choice-first;}
    return -1;
}
static bool mixedAnalysisPending(const calc_mixed::Layers &m){
    // Do not read worker-owned result while in flight; phase=2 denotes analysis.
    return m.overflowResult&&m.overflowPhase==2;
}
static void runMixedLocal(CalcState *st,int action){
    auto &m=*st->mixed;auto &l=m.at(m.trace);bool implicit=m.kinds[m.trace]==calc_mixed::Kind::Implicit;
    m.crossings.count=0;m.result=false;
    if(!l.slow){
        calc_local::Point p;
        const bool branch=implicit&&action!=0;
        auto f=[&](double x,double y,double &z){return l.code[0].value(x,y,st->deg_mode,z);};
        bool found=calc_local::find(st->plot_x_min,st->plot_x_max,unsigned(action),
                [&](double x,double &y){return branch?calc_local::implicitY(x,st->plot_y_min,st->plot_y_max,f,pathStop,y):f(x,0,y);},pathStop,p,branch?24:64);
        if(found&&branch){double residual;found=f(p.x,p.y,residual)&&fabs(residual)<=1e-9;if(found)p.residual=fabs(residual);}
        if(found){
            m.crossings.points[0]={p.x,p.x,implicit&&!branch?0.:p.y,p.residual};m.crossings.count=1;m.result=true;
        }else setToast(st,UI_TR("No verified local candidate","未找到已核验局部候选"));
        return;
    }
    syncOverflowView(st,false);
    if(m.overflowResult||st->engine.isBusy()||m.overflowEpochExhausted){setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;}
    if(m.spare()<sizeof(CalcOverflowResult)){setToast(st,UI_TR("Analysis memory full","分析内存不足"));return;}
    auto *r=static_cast<CalcOverflowResult*>(malloc(sizeof(CalcOverflowResult)));
    if(!r){setToast(st,UI_TR("Analysis memory full","分析内存不足"));return;}
    const auto &v=m.overflowView;
    const CalcOverflowTicket t{m.ids[m.trace],l.revision,m.overflowViewSerial,m.overflowContext,st->deg_mode};
    const CalcOverflowRequest req{t,implicit?CalcOverflowKind::ImplicitAnalysis:CalcOverflowKind::ExplicitAnalysis,v.xmin,v.xmax,v.ymin,v.ymax,uint16_t(action),l.draft.raw[0]};
    if(!st->engine.beginPlotOverflow(req,*r)){free(r);setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;}
    m.overflowResult=r;m.overflowTicket=t;m.overflowRequestView=v;m.overflowDraftActive=false;m.overflowCancelled=false;m.overflowPhase=2;
    m.notice=calc_mixed::Status::Pending;refreshIndicators(st,false);
}
void graphEnter(CalcState *st,calc_graph::Page target,bool inspect){
    using P=calc_graph::Page;
    calc_graph::Frame f{};
    const bool objectTable=st->popup==POPUP_MIXED&&st->mixed&&st->mixed->table;
    f.page=objectTable?P::Num:st->mode==MODE_PLOT?P::Plot:st->mode==MODE_SYMB?P::Symb:st->mode==MODE_TABLE?P::Num:
        st->popup==POPUP_LIST&&st->grid.role==GridRole::Workbook?P::Book:st->hist_focus>=0?P::History:P::Calc;
    f.history=st->hist_focus;f.scroll=st->hist_hscroll;
    if(f.page==P::Book&&st->book){f.nav=uint8_t(st->grid.returnTarget);f.sub=st->book->page;}
    if(st->mixed){
        auto &m=*st->mixed;f.row=m.row;f.point=m.point;
        if(m.row<m.orderN)f.id=m.order[m.row];
        f.traceId=m.trace==-2?m.dataId:m.trace>=0&&unsigned(m.trace)<m.size?m.ids[m.trace]:
            st->plot_trace_fn>=0&&st->plot_trace_fn<CALC_PLOT_SLOTS?m.scalarIds[st->plot_trace_fn]:0;
    }
    f.tableRow=st->table_row;f.tableFn=st->table_fn;f.tableCol=st->table_col_offset;
    f.tracePx=st->trace_px;f.branch=st->plot_trace_branch;
    f.flags=(st->plot_trace_mode?1:0)|(st->table_detail?2:0)|(objectTable?4:0)|
        (st->plot_trace_slope?8:0);
    st->graphNav.enter(f,target,inspect);
}
bool graphBack(CalcState *st,bool returnToDesktop){
    using P=calc_graph::Page;
    calc_graph::Frame f{};if(!st->graphNav.pop(f))return false;
    st->graphNav.restoring=true;
    closePopup(st);st->plot_editing_fx=false;
    if(st->mixed)st->mixed->table=false;
    if(f.page==P::Apps){returnToCalc(st);if(returnToDesktop)finishCalcExit(st,CALC_EXIT_HOME);}
    else if(f.page==P::Book){st->mode=MODE_CALC;if(DataReturnTarget(f.nav)==DataReturnTarget::Desktop)st->activeWork=1;showBook(st,DataReturnTarget(f.nav));if(st->book)st->book->page=f.sub;}
    else if(f.page==P::Symb){
        st->mode=MODE_SYMB;openMixed(st);
        if(st->mixed){auto &m=*st->mixed;const auto r=m.rowOf(f.id);m.row=r<m.orderN?r:f.row<m.orderN?f.row:0;}
    }
    else if(f.page==P::Plot||(f.page==P::Num&&(f.flags&4))){
        st->mode=MODE_PLOT;st->plot_trace_mode=f.flags&1;st->trace_px=f.tracePx;st->plot_trace_branch=f.branch;
        st->plot_trace_slope=f.flags&8;
        if(st->mixed){
            auto &m=*st->mixed;const auto r=m.rowOf(f.traceId);
            m.trace=m.dataAtRow(r)&&selectDataset(st,m.order[r])?-2:m.mixedAtRow(r);
            const int scalar=m.scalarAtRow(r);if(scalar>=0)st->plot_trace_fn=scalar;
            m.point=f.point;
            if(f.page==P::Num){
                if(objectTraceLimit(st)){m.table=true;st->popup=POPUP_MIXED;}
                else {openMixed(st);setToast(st,UI_TR("No valid rows","无有效数值"));}
            }
        }
        if(st->mode==MODE_PLOT)resamplePlot(st);
    }
    else if(f.page==P::Num){st->mode=MODE_TABLE;st->table_row=f.tableRow;st->table_fn=f.tableFn;st->table_col_offset=f.tableCol;st->table_detail=f.flags&2;resamplePlot(st);}
    else {returnToCalc(st);if(f.page==P::History&&f.history>=0&&f.history<st->hist_count){st->hist_focus=f.history;st->hist_hscroll=f.scroll;histEnsureVisible(st);}}
    st->graphNav.restoring=false;st->dirty_mask=CALC_DIRTY_FULL;return true;
}
// Direct handoff: NUM must not first open PLOT and collapse its caller frame.
void enterObjectTable(CalcState *st) {
    auto &m=*st->mixed;const unsigned n=objectTraceLimit(st);
    if(!n){setToast(st,UI_TR("No valid rows","无有效数值"));return;}
    graphEnter(st,calc_graph::Page::Num);
    if(m.point>=n)m.point=n-1;
    m.table=true;m.window=m.analysis=false;st->mode=MODE_PLOT;
    st->popup=POPUP_MIXED;st->dirty_mask=CALC_DIRTY_FULL;
}
void openBookFromGraph(CalcState *st,DataReturnTarget nav){
    // Opening Data from a trace point selects the corresponding source Y
    // cell, including when earlier worksheet rows lack complete XY pairs.
    int row=-1;const auto *o=st->dataOverlay;
    if(nav==DataReturnTarget::Plot&&st->plot_trace_mode&&st->mixed&&st->mixed->trace==-2&&o&&o->liveBook()&&st->mixed->point<o->liveN)
        row=o->liveRows[st->mixed->point];
    graphEnter(st,calc_graph::Page::Book);
    const int history=st->mixed?st->mixed->returnHistory:-1;const unsigned scroll=st->mixed?st->mixed->returnScroll:0;
    returnToCalc(st);showBook(st,nav);
    if(gridPopup(st->popup)){
        if(row>=0&&st->book&&unsigned(row)<st->book->n){st->book->focus(unsigned(row),st->book->ycol);st->book->page=0;}
    }
    if(st->mixed){st->mixed->returnHistory=history;st->mixed->returnScroll=scroll;}
}
// A plain object registry is a six-line list. Reserve the tray once for
// the whole registry when a local parameter / sample / live source needs
// provenance: moving the cursor must not resize page two under the user.
unsigned objectListRows(const CalcState *st) {
    const auto &m=*st->mixed;
    if(m.notice!=calc_mixed::Status::None||st->toast_until_ms||
       st->dataOverlay)return calc_graph_menu::detailRows;
    for(unsigned i=0;i<CALC_PLOT_SLOTS;++i)
        if(st->plot_expr[i][0]&&m.local[i].enabled)return calc_graph_menu::detailRows;
    for(unsigned i=0;i<m.size;++i)if(m.at(i).slow)return calc_graph_menu::detailRows;
    return calc_graph_menu::fullRows;
}
static __attribute__((noinline)) void freezeLiveBookOverlay(CalcState *st) {
    refreshLiveBook(st);
    auto &o=*st->dataOverlay;auto &m=*st->mixed;
    if(!st->book||!o.liveN||o.liveN>24){setToast(st,UI_TR("Freeze needs 1..24 XY pairs","快照限1至24组配对"));return;}
    if(m.spare()<256u){setToast(st,UI_TR("No RAM","内存不足"));return;}
    auto *snap=static_cast<calc_data::ModelSnapshot*>(malloc(sizeof(calc_data::ModelSnapshot)));
    if(!snap){setToast(st,UI_TR("No RAM","内存不足"));return;}
    new(snap) calc_data::ModelSnapshot{};if(auto *fit=st->book->currentFit())snap->fit=*fit;
    const unsigned n=o.liveN;
    // Capture every source row before writing into the overlapping pair union.
    // Partial workbook rows are absent; excluded pairs retain their hollow ink.
    memcpy(snap->sourceRow,o.liveRows,n);
    for(unsigned i=0;i<n;++i){
        unsigned row=snap->sourceRow[i];
        o.pair[i][0]=st->book->value(row,o.liveX);o.pair[i][1]=st->book->value(row,o.liveY);
        if(st->book->isExcluded(row))snap->excluded|=1u<<i;
    }
    o.setLiveBook(false);o.n=n;o.liveN=0;o.fromTable=false;o.ySlot=0;
    o.rDefined=false;o.hasFit=snap->fit.valid;o.fitEnabled=o.fitEnabled&&o.hasFit;
    m.frozen=snap;setToast(st,UI_TR("Snapshot saved","已定格数据"));
}
static __attribute__((noinline)) void mixedAnalysisRun(CalcState *st) {
    using calc_mixed::Kind;using calc_mixed::Status;
    auto &m=*st->mixed;
    const bool implicit=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Implicit;
    const bool region=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Region;
    const bool field=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Field;
    const bool sampled=m.trace>=0&&m.at(m.trace).slow;
    const int local=mixedLocalAction(m,m.analysisChoice);
    m.measured=NAN;m.result=false;
    if(local>=0){runMixedLocal(st,local);return;}
    if(sampled){
        track::Point p;double t;
        if(objectTracePoint(st,m.point,p,t)){m.measured=p.y;m.result=true;}
    }else if(region||field){
        const double x=st->plot_x_min*.5+st->plot_x_max*.5,y=st->plot_y_min*.5+st->plot_y_max*.5;
        m.result=m.at(m.trace).code[field?m.analysisChoice:0].value(x,y,st->deg_mode,m.measured);
    }else if(implicit){
        track::Point p;double t;
        if(objectTracePoint(st,m.point,p,t))m.result=m.at(m.trace).code[0].value(p.x,p.y,st->deg_mode,m.measured);
    }else if(m.trace==-2){
        const auto &o=*st->dataOverlay;
        if(o.liveBook()&&st->book){if(auto *fit=st->book->currentFit())m.measured=fit->r2;}else if(m.frozen)m.measured=m.frozen->fit.r2;else if(o.rDefined)m.measured=o.r*o.r;
        m.result=isfinite(m.measured);
    }else if(objectTraceLimit(st)&&m.trace>=0){
        const auto &l=m.at(m.trace);auto k=m.kinds[m.trace];
        const auto span=k==Kind::Explicit?track::Span{st->plot_x_min,st->plot_x_max}:l.span;
        struct Source {
            const calc_mixed::Layer &l;Kind k;bool deg;
            bool eval(double t,track::Point &p){return l.position(k,t,deg,p);}
            bool stop(){return pathStop();}
        }src{l,k,st->deg_mode};
        if(m.analysisChoice<2){
            track::Measure measured;
            if(track::measure(src,span,measured)==track::Status::OK){
                m.measured=m.analysisChoice?measured.area:measured.length;m.result=true;
            }
        }else if(m.analysisChoice==3){
            const int target=m.targetSlot;
            m.crossingRow=0;m.crossings={};
            if(crossTarget(st,target)){
                auto eval=[&](double t,double &x,double &y,double &targetY)->bool{
                    track::Point p;if(!src.eval(t,p))return false;
                    x=p.x;y=p.y;
                    if(x<st->plot_x_min||x>st->plot_x_max||y<st->plot_y_min||y>st->plot_y_max)return false;
                    return plotEvalAtX(st,target,x,&targetY);
                };
                calc_cross::find(span.lo,span.hi,eval,m.crossings,pathStop);
                m.result=m.crossings.count>0;
                if(!m.result)setToast(st,m.crossings.cancelled?UI_TR("Cancelled","已取消"):m.crossings.overlap?UI_TR("Possible overlap","可能重合"):UI_TR("No verified crossing","未找到已核验交点"));
            }else setToast(st,UI_TR("Need enabled explicit RPN curve","需开启快速显式函数"));
        }else{
            track::Tangent tangent;double t=span.at(m.point,256);
            if(track::slope(src,span,t,tangent)==track::Status::OK&&tangent.rate.x!=0){
                m.measured=tangent.rate.y/tangent.rate.x;m.result=isfinite(m.measured);
            }
        }
    }
    if(!m.result&&m.analysisChoice!=3)setToast(st,UI_TR("Unresolved or undefined","未收敛或无定义"));
}
static void deleteGraphObject(CalcState *st){
    auto &m=*st->mixed;
    if(!m.orderN||m.row>=m.orderN)return;
    if(dataObject(st,m.row)){
        selectDataset(st,m.order[m.row]);
        st->dataOverlay->~Overlay();free(st->dataOverlay);st->dataOverlay=nullptr;free(m.frozen);m.frozen=nullptr;
        m.eraseId(m.dataId);m.dataId=0;
        if(m.savedData){auto *p=m.savedData;m.savedData=p->next;
            st->dataOverlay=p->o;m.dataId=p->id;m.frozen=p->frozen;free(p);}
        if(m.trace==-2)m.trace=-1;
    }else if(const int slot=scalarObject(st,m.row);slot>=0)clearPlotSlot(st,slot);
    else if(const int obj=mixedObject(st,m.row);obj>=0)m.remove(unsigned(obj));
    syncObjectRegistry(st);
    const unsigned n=objectCount(st);if(m.row>=n)m.row=n?n-1:0;
}
void mixedKey(CalcState *st,uint32_t key,bool repeat) {
    using calc_mixed::Kind;using calc_mixed::Status;
    auto &m=*st->mixed;const bool sh=st->shift!=0;
    const unsigned listRows=objectListRows(st);
    st->shift=0;st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
    const int digit=study::digit(key)-1;
    if(repeat&&key!=KEY_UP&&key!=KEY_DOWN&&key!=KEY_LEFT&&key!=KEY_RIGHT&&key!=KEY_BACKSPACE)return;
    if(m.form.tools){
        const unsigned n=m.scalarEdit?6:5;
        datum::MenuSource src{};src.count=n;src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,m.form.tool,key);
        if(res.action==datum::MenuAction::Cancelled){m.form.tools=false;st->popup=POPUP_NONE;return;}
        if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){m.form.tool=uint8_t(res.index);return;}
        if(res.action!=datum::MenuAction::Activated)return;
        const unsigned tool=res.index;m.form.tool=uint8_t(tool);m.form.tools=false;st->popup=POPUP_NONE;
        if(tool==0){openCatalogPopup(st);return;}
        if(tool==1){st->popup=POPUP_FUNC;st->popup_sel=0;return;}
        if(tool==2){openCharsPopup(st);return;}
        if(tool==3){const char *draft=st->editor.buf;if(*draft)editorSetText(&st->plot_edit,draft,SYMB_VIS);return;}
        if(tool==5&&m.scalarEdit){
            m.form.localA=!m.form.localA;
            if(m.form.localA){
                if(!st->plot_edit.len)editorSetText(&st->plot_edit,"a*sin(x)",SYMB_VIS);
                else if(!editorInsert(&st->plot_edit,"a",0,SYMB_VIS))setToast(st,UI_TR("Editor full","编辑区已满"));
            }return;
        }
        if(m.fieldEditor){m.edit.preset(m.kind(),st->deg_mode);m.customRange=false;returnMixedField(st);m.focus(0);beginMixedField(st);}
        else editorSetText(&st->plot_edit,strchr(st->plot_edit.buf,'=')?"x^2+y^2=1":"x^2",SYMB_VIS);
        return;
    }
    if(m.overflowDraftWanted){
        if(key==KEY_ON||key==KEY_F6||key==KEY_APPS){
            cancelOverflow(st,true,true);m.leaveEdit();
            if(key==KEY_APPS)returnToCalc(st);else if(m.historyEditorDirect)restorePlotHistory(st);
        }
        return;
    }
    if(key==KEY_APPS){m.leaveEdit();returnToCalc(st);return;}
    if(m.analysis){
        const bool sampled=m.trace>=0&&m.at(m.trace).slow;
        const unsigned n=mixedAnalysisCount(m);
        if(mixedAnalysisPending(m)){
            if(key==KEY_ON||key==KEY_F6){cancelOverflow(st,false);m.notice=Status::None;m.analysis=false;closePopup(st);}
            return;
        }
        if(key==KEY_F4){m.analysis=false;closePopup(st);openRegion(st,false);return;}
        const int local=mixedLocalAction(m,m.analysisChoice);
        if(local<0&&m.analysisChoice==3&&(key==KEY_F1||key==KEY_F2||(sh&&(key==KEY_LEFT||key==KEY_RIGHT)))){
            const int step=(key==KEY_F1||key==KEY_LEFT)?-1:1;
            if(m.result&&m.crossings.count)m.crossingRow=(m.crossingRow+m.crossings.count+step)%m.crossings.count;
            else m.targetSlot=nextCrossTarget(st,m.targetSlot);
            return;
        }
        if(key==KEY_F5&&m.result&&(local>=0||m.analysisChoice==3)&&m.crossings.count){
            const auto &p=m.crossings.points[m.crossingRow];
            // Copy the complete finite numerical candidate rather than
            // rounding it to the screen text (or to 14 significant digits).
            // This is still a bounded numerical measurement, not a proof.
            if(sampled)snprintf(st->clipboard,sizeof(st->clipboard),"[%.7g,%.7g]",p.x,p.y);
            else {
                char sx[32],sy[32];calc_decimal::format(sx,p.x,17);calc_decimal::format(sy,p.y,17);
                snprintf(st->clipboard,sizeof(st->clipboard),"[%s,%s]",sx,sy);
            }
            setToast(st,UI_TR("Approx point copied","已复制近似坐标"));
            return;
        }
        if(key==KEY_F5&&m.result&&isfinite(m.measured)){
            snprintf(st->clipboard,sizeof(st->clipboard),sampled?"%.7g":"%.14g",m.measured);setToast(st,sampled?UI_TR("Approx sample copied","已复制近似采样"):UI_TR("Result copied","已复制结果"));
            return;
        }
        datum::MenuSource src{};src.count=n;src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,m.analysisChoice,key);
        if(res.action==datum::MenuAction::Cancelled){m.analysis=false;closePopup(st);return;}
        if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){
            m.analysisChoice=uint8_t(res.index);m.result=false;m.crossings.count=0;
            if(m.analysisChoice==3)m.targetSlot=nextCrossTarget(st,-1);
        }else if(res.action==datum::MenuAction::Activated){
            if(res.index!=m.analysisChoice){
                m.analysisChoice=uint8_t(res.index);m.result=false;m.crossings.count=0;
                if(m.analysisChoice==3)m.targetSlot=nextCrossTarget(st,-1);
            }
            mixedAnalysisRun(st);
        }
    }else if(m.table){
        unsigned n=objectTraceLimit(st);
        if(key==KEY_F3&&n&&m.trace>=0&&m.kinds[m.trace]==Kind::Implicit){
            const auto &l=m.at(m.trace);calc_mixed::View v{st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max,PLOT_W,PLOT_SAMPLE_H};
            track::Point p;unsigned branches=0;
            const double x=st->plot_x_min+(st->plot_x_max-st->plot_x_min)*double(m.point)/256.;
            if(l.slow){if(overflowPictureCurrent(st,l))l.picture->contour(m.point,0,p,&branches);}
            else l.implicitPoint(v,x,0,st->deg_mode,p,&branches);
            if(branches)st->plot_trace_branch=(st->plot_trace_branch+1)%branches;
            else setToast(st,UI_TR("No verified branch here","此处未找到有效分支"));
        }else if((key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT)&&n){
            int step=(key==KEY_UP?-1:key==KEY_DOWN?1:key==KEY_LEFT?-5:5);
            int pos=int(m.point)+step;m.point=uint16_t(pos<0?0:pos>=int(n)?n-1:pos);
        }else if(key==KEY_PLOT||key==KEY_F6||key==KEY_ON){
            if(key!=KEY_PLOT&&graphBack(st))return;
            if(key==KEY_PLOT)graphEnter(st,calc_graph::Page::Plot);
            m.table=false;closePopup(st);st->mode=MODE_PLOT;st->plot_trace_mode=true;resamplePlot(st);
        }else if(key==KEY_SYMB){openMixed(st);}
        else if(key==KEY_F5){track::Point p;double t;if(objectTracePoint(st,m.point,p,t)){
            snprintf(st->clipboard,sizeof(st->clipboard),m.trace>=0&&m.at(m.trace).slow?"[%.7g,%.7g]":"[%.14g,%.14g]",p.x,p.y);setToast(st,m.trace>=0&&m.at(m.trace).slow?UI_TR("Approx point copied","已复制近似坐标"):UI_TR("Point copied","坐标已复制"));
        }}
    }else if(m.window) {
        datum::MenuSource src{};src.count=7;src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,m.windowChoice,key);
        if(res.action==datum::MenuAction::Cancelled){m.window=false;if(st->mode==MODE_SYMB)openMixed(st);else closePopup(st);}
        else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){
            m.windowChoice=uint8_t(res.index);
        }else if(res.action==datum::MenuAction::Activated){
            unsigned ch=res.index;m.windowChoice=uint8_t(ch);m.window=false;closePopup(st);
            if(ch==6){openRegion(st,false);return;}
            if(ch==4){openPlotSetupPopup(st);return;}
            if(ch==3){
                if(dataPointCount(st))applyDataWindow(st,st->dataOverlay->fitted);
                else setToast(st,UI_TR("No valid data","无有效数据"));
            }else if(ch==2){
                calc_data::Bounds b{};
                if(sampledSceneWindow(st,b))applyDataWindow(st,b);
                else setToast(st,UI_TR("No finite sample; window kept","无有限采样，保留视窗"));
            }else if(ch==5){
                const double x=st->deg_mode?360.:2.*M_PI;
                applyDataWindow(st,{-x,x,-1.25,1.25});
            }else{
                if(ch==0){st->plot_x_min=PLOT_DEFAULT_XMIN;st->plot_x_max=PLOT_DEFAULT_XMAX;}
                applySquareYRange(st,ch==0?0.0:(st->plot_y_max+st->plot_y_min)*.5,ch==1);
                resamplePlot(st);
            }
            if(st->mode==MODE_SYMB)openMixed(st);
        }
    } else if(m.choosing) {
        const bool example=key==KEY_F4;
        datum::MenuSource src{};src.count=7;src.layout=datum::MenuLayout::TwoCol;
        const auto res=example?datum::MenuKeyResult{datum::MenuAction::Activated,m.chooser}
                              :datum::StandardMenu::handleKey(src,m.chooser,key);
        if(res.action==datum::MenuAction::Cancelled)m.choosing=false;
        else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged)m.chooser=uint8_t(res.index);
        else if(res.action==datum::MenuAction::Activated) {
            m.chooser=uint8_t(res.index);
            if(objectCount(st)>=calc_mixed::maxCount && !(m.chooser==6 && st->dataOverlay)){
                m.choosing=false;setToast(st,UI_TR("16 objects; remove one","对象已满，请先删除"));st->dirty_mask=CALC_DIRTY_FULL;return;
            }
            if(m.chooser==0||m.chooser==1){
                int slot=-1;for(int j=0;j<CALC_PLOT_SLOTS;++j)if(!st->plot_expr[j][0]){slot=j;break;}
                if(slot<0){
                    bool imp=m.chooser==1;
                    m.choosing=false;
                    if(m.add(imp?Kind::Implicit:Kind::Explicit,st->deg_mode)){m.adding=true;m.beginEdit();beginMixedField(st);return;}
                    else{m.notice=Status::Memory;setToast(st,UI_TR("Object limit","对象已满"));}
                }else{bool imp=m.chooser==1;m.choosing=false;editScalarObject(st,slot,imp);if(example)editorSetText(&st->plot_edit,imp?"x^2+y^2=1":"x^2",SYMB_VIS);return;}
            }else if(m.chooser==6){
                m.choosing=false;openBookFromGraph(st,DataReturnTarget::Symb);return;
            }else if(m.add(m.chooser==5?Kind::Region:Kind(m.chooser-2),st->deg_mode)){m.choosing=false;m.adding=true;m.beginEdit();beginMixedField(st);return;}
            else {m.choosing=false;m.notice=Status::Memory;}
        }
    } else if(m.manage) {
        if(key==KEY_F1||key==KEY_UP){m.keep(m.currentId());m.moveRow(-1);}
        else if(key==KEY_F2||key==KEY_DOWN){m.keep(m.currentId());m.moveRow(1);}
        else if(key==KEY_F3||key==KEY_BACKSPACE){if(!repeat)deleteGraphObject(st);m.manage=false;}
        else if(key==KEY_F6||key==KEY_ON||key==KEY_F5||key==KEY_ENTER)m.manage=false;
    } else if(!m.editing) {
        m.notice=Status::None;
        const unsigned total=objectCount(st);
        const calc_graph_menu::Page page{total,m.row,listRows};
        const int choice=page.choice(digit);
        if(choice>=0){m.row=uint8_t(choice);key=KEY_ENTER;}
        const bool data=dataObject(st,m.row);
        if(data&&(key==KEY_ENTER||key==KEY_F5||key==KEY_F2||key==KEY_F4||key==KEY_PLOT||key==KEY_NUM))selectDataset(st,m.order[m.row]);
        const int slot=scalarObject(st,m.row);
        const int obj=mixedObject(st,m.row);
        if((key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN)&&total){
            if(repeat&&key_hold::listEdge(m.row,total,listRows,key))return;
            const int dir=key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-2:2;
            const auto nav=datum::PageCursor::movePaged(m.row,total,1,listRows,dir,false,false);
            if(nav.moved)m.row=uint8_t(nav.index);
        }
        else if(key==KEY_F1||(!total&&key==KEY_ENTER)){m.chooser=0;m.priorSelected=m.row;m.choosing=true;}
        else if(total&&sh&&key==KEY_F2){
            m.keep(m.currentId());selectGraphLayer(st,m.order[m.row],true);
        }else if(total&&(key==KEY_ENTER||key==KEY_F5||key==KEY_F2)) {
            if(key==KEY_F2)m.keep(m.currentId());
            if(data) {
                auto &o=*st->dataOverlay;
                if(key==KEY_F2)o.enabled=!o.enabled;
                else if(o.liveBook()){openBookFromGraph(st,DataReturnTarget::Symb);return;}
                else if(o.listSource()){returnToCalc(st);openGrid(st,false,GridRole::SlotEditor,DataReturnTarget::Plot);return;}
                else setToast(st,UI_TR("Read-only snapshot","只读快照"));
            } else if(slot>=0) {
                st->symb_sel=slot;
                if(key==KEY_F2)toggleScalarObject(st,slot);
                else {editScalarObject(st,slot);return;}
            } else if(obj>=0){
                m.selected=uint8_t(obj);
                if(key==KEY_F2)m.toggle(st->deg_mode);else{m.beginEdit();beginMixedField(st);return;}
            }
        } else if(key==KEY_F3&&total)m.manage=true;
        else if(key==KEY_BACKSPACE&&total){if(!repeat)deleteGraphObject(st);}
        else if(key==KEY_F4){
            if(data){
                auto &o=*st->dataOverlay;
                if(sh&&o.liveBook())freezeLiveBookOverlay(st);
                else o.toggleFit();
            }
            else if(total)deleteGraphObject(st);
        }else if(key==KEY_PLOT||key==KEY_NUM){
            m.trace=data&&st->dataOverlay->enabled?-2:obj>=0&&m.at(obj).enabled?obj:-1;
            if(slot>=0&&st->plot_enabled[slot])st->plot_trace_fn=slot;
            m.point=(m.trace>=0&&m.kinds[m.trace]==Kind::Implicit)?128:0;
            if(key==KEY_NUM){
                if(m.trace!=-1)enterObjectTable(st);
                else if(slot>=0&&plotSlotEnabled(st,slot)){st->symb_sel=slot;enterTableMode(st);}
                else setToast(st,UI_TR("No numeric rows for this object","该对象无数值表"));
            }else {
                switchSymbToPlot(st);
                const unsigned rows=objectTraceLimit(st);if(rows&&m.point>=rows)m.point=rows-1;
            }
        }else if(key==KEY_ON||key==KEY_F6){
            if(graphBack(st))return;
            if(restorePlotHistory(st))return;
            if(m.scalarFromPlot&&(firstActivePlotSlot(st)>=0||overlayActive(st)))switchSymbToPlot(st);
            else returnToCalc(st);
            return;
        }
    } else {
        m.notice=Status::None;
        if(key==KEY_F6){cancelGraphForm(st);return;}
        m.form.confirm=false;
        if(m.isFormula()){
            beginMixedField(st);st->shift=sh;
            if(key==KEY_ON||key==KEY_F1)editorClear(&st->plot_edit);
            else if(key==KEY_ALPHA){st->alpha=2;refreshIndicators(st,false);}
            else handleSymbKey(st,key);
            return;
        }
        if(key==KEY_ON||key==KEY_F1){m.number()[0]=0;m.customRange=true;m.fresh=false;}
        else if(key==KEY_F5||key==KEY_PLOT||(key==KEY_ENTER&&m.field+1U==m.fields())){
            if(saveMixedObject(st)&&key==KEY_PLOT){m.trace=m.selected;switchSymbToPlot(st);return;}
        }else if(key==KEY_F2){m.edit.preset(m.kind(),st->deg_mode);m.customRange=false;m.focus(0);beginMixedField(st);return;}
        else if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER||key==KEY_LEFT||key==KEY_RIGHT){
            m.focus(graph_form::step(graph_form::Shape(m.kind()),m.field,(key==KEY_UP||key==KEY_LEFT)?-1:1));if(m.isFormula()){beginMixedField(st);return;}
        }else{
            if(study::decimal(m.number(),m.fresh,key)!=study::Error::None)m.notice=Status::Range;
            else m.customRange=true;
        }
    }
    refreshIndicators(st,false);
}

} // namespace calc_internal
