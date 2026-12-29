#include "CalcInternal.h"
#include "../../../graphics/UIAngleLabel.h"
#include "CalcPlotRender.h"
#include "CalcGraphPrivate.h"

namespace calc_internal {


void leaveGraphForRoot(CalcState *st) {
    if(st->mode==MODE_CALC&&!(st->toolPlot&&st->toolPlot->active))return;
    if(st->toolPlot&&st->toolPlot->active){st->toolPlot->active=false;st->dirty_mask=CALC_DIRTY_FULL;return;}
    while(st->mode!=MODE_CALC&&st->graphNav.depth&&graphBack(st,false)){}
    st->graphNav.clear();
}

bool widePlotValue(double v) {
    return fabs(v) >= 1e4 && isfinite(v);
}

void plotReadout(char (&out)[256], const char *name, double x, double y,
                        double xspan, double yspan, int cols, bool estimated,
                        bool shifted, bool toast) {
    char sx[32], sy[32];
    const bool wx=widePlotValue(x), wy=widePlotValue(y);
    if (wx) calc_decimal::format(sx,x,17);
    else formatCompactNum(x,sx,sizeof(sx));
    if (wy) calc_decimal::format(sy,y,17);
    else formatCompactNum(y,sy,sizeof(sy));
    const char eq=estimated ? '~' : '=';
    const int id=int(strlen(name)), nx=int(strlen(sx)), ny=int(strlen(sy));
    const int room=cols-id-6; // " x=" and " y="
    if (nx+ny<=room) {
        snprintf(out,sizeof(out),"%s x=%s y%c%s",name,sx,eq,sy);
        return;
    }
    if (wx!=wy) {
        // Keep the long axis visible beside an ordinary compact coordinate.
        // Leave space for its decimal point and possible sign.
        const double v=wx ? x:y;
        int digits=room-(wx ? ny:nx)-1-int(v<0.);
        char value[32];
        // Do not merge neighbouring columns on a narrow high-x view.
        if (digits>=10 && fabs(v)<1e16 &&
            (!wx || (digits>=13 && fabs(v)*2.56e-10<xspan))) {
            calc_decimal::format(value,v,digits);
            if (int(strlen(value))+(wx ? ny:nx)<=room) {
                snprintf(out,sizeof(out),"%s x=%s y%c%s",name,wx ? value:sx,eq,wy ? value:sy);
                return;
            }
        }
    } else if (wx && wy && !estimated) {
        // These are equalities of the original numbers, not of their labels.
        if ((x==y || x==-y) && id+5+nx+int(x!=y)<=cols) {
            snprintf(out,sizeof(out),"%s x=%sy=%s",name,x==y ? "":"-",sx);
            return;
        }
        // A compact absolute pair. Conservative upper bounds on decimal
        // rounding units must be below one column and one row respectively.
        const int digits=(cols-id-4-int(x<0.)-int(y<0.))/2;
        if (digits>=12 && digits<=16) {
            static const double rel[]={1e-11,1e-12,1e-13,1e-14,1e-15};
            const double unit=rel[digits-12];
            if (fabs(x)*(256.*unit)<xspan && fabs(y)*(100.*unit)<yspan) {
                char a[32], b[32];
                calc_decimal::format(a,x,digits);
                calc_decimal::format(b,y,digits);
                const int n=int(strlen(a)+strlen(b));
                if (strcmp(a,b) && id+2+n<=cols) {
                    // Keep both labels whenever these rounded numbers fit.
                    snprintf(out,sizeof(out),n<=room ? "%s x=%s y=%s" :
                             id+3+n<=cols ? "%s(%s,%s)" : "%s %s,%s",name,a,b);
                    return;
                }
            }
        }
        // Close to a signed power of ten, spell out the base twice. The
        // integer powers through 10^15 are exact; both small subtractions
        // are exact by Sterbenz. Four significant digits on |delta|<10
        // have a decimal rounding unit <= 0.001.
        if (xspan>.256 && yspan>.100 && fabs(x)<2e15 && fabs(y)<2e15) {
            const char *p=sx+int(x<0.);
            int k=int(strcspn(p,".")) - int(*p!='9');
            if (k>=4 && k<=15) {
                double base=1e4;
                for (int j=4;j<k;j++) base*=10.;
                const double dx=x-copysign(base,x), dy=y-copysign(base,y);
                if (fabs(dx)<10. && fabs(dy)<10.) {
                    char a[32], b[32];
                    calc_decimal::format(a,fabs(dx),4);
                    calc_decimal::format(b,fabs(dy),4);
                    const char *ax=a+int(a[0]=='0' && a[1]=='.');
                    const char *ay=b+int(b[0]=='0' && b[1]=='.');
                    if ((x<0.)!=(y<0.) || (dx<0.)!=(dy<0.) || strcmp(a,b)) {
                        const int count=snprintf(out,sizeof(out),"%s x=%s1e%d%s%s y=%s1e%d%s%s",
                            name,x<0. ? "-":"",k,dx<0. ? "-":dx>0. ? "+":"",dx==0. ? "":ax,
                            y<0. ? "-":"",k,dy<0. ? "-":dy>0. ? "+":"",dy==0. ? "":ay);
                        if (count>=0 && count<=cols) return;
                    }
                }
            }
        }
    }
    // A 17-digit binary64 string uses at most 24 ASCII cells. There are
    // 38 for a toast, 32 for Trace and 29 after its existing Shift pill.
    // No new key binding, state, or alternate value is needed.
    if (toast) snprintf(out,sizeof(out),"%s x=%s y:NUM",name,sx);
    else if (shifted) snprintf(out,sizeof(out),"%s y%c%s",name,eq,sy);
    else if (id+8+nx<=cols) snprintf(out,sizeof(out),"%s x=%s SH:y",name,sx);
    else snprintf(out,sizeof(out),"x=%s SH:y",sx);
}







void enterSymbMode(CalcState *st) {
    if (st == NULL) return;
    graphEnter(st,calc_graph::Page::Symb);
    if(st->mixed)st->mixed->scalarEdit=false;
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->hist_focus = -1;
    st->mode = MODE_SYMB;
    st->plot_editing_fx = false;
    if (st->symb_sel < 0 || st->symb_sel >= CALC_PLOT_SLOTS) st->symb_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

// Every entry path (including setup, history and SYMB) needs current samples.
bool requirePlotSlot(CalcState *st) {
    if (!plotSlotEnabled(st, st->plot_trace_fn)) {
        st->plot_trace_fn = firstActivePlotSlot(st);
        st->plot_trace_branch = 0;
    }
    if (st->plot_trace_fn >= 0) return true;
    openMixed(st);
    setToast(st, UI_TR("Enter or enable a curve","请先输入或启用曲线"));
    return false;
}

void enterTableMode(CalcState *st, bool explicit_setup) {
    closePopup(st);
    st->shift = st->alpha = 0;
    if(!ensureObjectRegistry(st))return;
    if (!requirePlotSlot(st)) return;
    if (!explicit_setup && st->mode == MODE_PLOT && st->plot_trace_mode) {
        const double x = traceX(st); // includes off-pixel exact roots and Jump X
        if (!usableTable(x, tableStep(st))) {
            setToast(st, UI_TR("Trace x needs larger dx: SH+NUM","请用 SH+NUM 调大 dx"));
            return;
        }
        st->table_x0 = x;
        st->table_row = 0;
    }
    graphEnter(st,calc_graph::Page::Num);
    st->hist_focus=-1;
    if(st->mode!=MODE_TABLE&&st->mixed)st->mixed->tableFromCalc=st->mode==MODE_CALC;
    if (st->mode != MODE_TABLE) st->table_detail = false;
    if (st->mode != MODE_TABLE || !plotSlotEnabled(st, st->table_fn)) {
        tableChoose(st, st->mode == MODE_SYMB && plotSlotEnabled(st, st->symb_sel) ?
                        st->symb_sel : st->plot_trace_fn);
    }
    st->mode = MODE_TABLE;
    resamplePlot(st);
}

// A table row may lie outside the old graph. Recenter only when necessary,
// and reject unrepresentable windows without destroying either view.
void tableToPlot(CalcState *st) {
    const double x = tableX(st);
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    const double half = (st->plot_x_max - st->plot_x_min) * 0.5;
    if (!isfinite(x) || (outside && !usableAxis(x - half, x + half))) {
        setToast(st, UI_TR("X needs a wider window","需要更宽的 x 范围"));
        return;
    }
    if (!requirePlotSlot(st)) return;
    if (outside) {
        st->plot_x_min = x - half;
        st->plot_x_max = x + half;
    }
    if (plotSlotEnabled(st, st->table_fn) && st->plot_trace_fn != st->table_fn) {
        st->plot_trace_fn = st->table_fn;
        st->plot_trace_branch = 0;
    }
    graphEnter(st,calc_graph::Page::Plot);
    st->mode = MODE_PLOT;
    plotJumpTraceToX(st, x);
    resamplePlot(st);
}

// Stable object IDs span three storage backends. Visibility is one decision at
// publication, never an instruction to erase expressions, snapshots or fit data.
unsigned visibleGraphCount(const CalcState *st){
    unsigned n=unsigned(activePlotCount(st))+visibleDataCount(st);
    if(st->mixed)for(unsigned i=0;i<st->mixed->size;++i)n+=st->mixed->at(i).enabled;
    return n;
}
void selectGraphLayer(CalcState *st,uint16_t id,bool solo){
    auto &m=*st->mixed;
    if(!id||m.rowOf(id)>=m.orderN)return;
    for(int i=0;i<CALC_PLOT_SLOTS;++i){
        const bool pick=m.scalarIds[i]==id;
        if(pick){st->plot_enabled[i]=true;st->plot_trace_fn=i;m.trace=-1;}
        else if(solo){st->plot_enabled[i]=false;st->plot_compile_queue&=uint8_t(~(1u<<i));}
    }
    for(unsigned i=0;i<m.size;++i){
        const bool pick=m.ids[i]==id;auto &l=m.at(i);
        if(pick){m.trace=int8_t(i);if(!l.enabled){m.selected=uint8_t(i);m.toggle(st->deg_mode);}}
        else if(solo&&l.enabled){l.enabled=false;l.touch();}
    }
    if(st->dataOverlay){
        selectDataset(st,id);
        if(solo)for(auto *p=m.savedData;p;p=p->next)p->o->enabled=false;
        if(m.dataId==id){st->dataOverlay->enabled=true;m.trace=-2;}
        else if(solo)st->dataOverlay->enabled=false;
    }
    m.row=uint8_t(m.rowOf(id));
    if(solo&&m.trace!=-1)st->plot_trace_fn=-1;
    if(m.trace>=0||m.trace==-2)m.point=0;
}
static void quickGraphWindow(CalcState *st){
    st->plot_x_min=PLOT_DEFAULT_XMIN;st->plot_x_max=PLOT_DEFAULT_XMAX;
    st->plot_y_min=PLOT_DEFAULT_YMIN;st->plot_y_max=PLOT_DEFAULT_YMAX;
    st->plot_y_fitted=false;st->plot_autofit_pending=false;st->plot_autocenter_pending=true;
    st->trace_px=PLOT_W/2;st->trace_exact_x=NAN;
}
void displayGraphImport(CalcState *st,uint16_t id,bool overlay,bool fresh){
    auto &m=*st->mixed;
    const unsigned row=m.rowOf(id);
    const int scalar=m.scalarAtRow(row),mixed=m.mixedAtRow(row);
    const bool enabled=(scalar>=0&&st->plot_enabled[scalar])||(mixed>=0&&m.at(mixed).enabled);
    const bool alreadySolo=enabled&&!fresh&&visibleGraphCount(st)==1;
    if(id){
        // An explicit comparison preserves the previous scratch curve.
        // A solo import replaces only that scratch curve, NEVER a manually
        // authored/SYMB-edited or explicitly compared layer.
        if(overlay)m.quickId=0;
        else{
            const uint16_t old=m.quickId;
            if(old&&old!=id){
                const unsigned row=m.rowOf(old);
                if(const int slot=m.scalarAtRow(row);slot>=0){clearPlotSlot(st,slot);syncObjectRegistry(st);}
                else if(const int obj=m.mixedAtRow(row);obj>=0)m.remove(unsigned(obj));
            }
            m.quickId=(fresh||old==id)?id:0;
        }
    }
    graphEnter(st,calc_graph::Page::Plot);
    if(st->mode==MODE_CALC){
        m.plotFromSymb=false;m.returnHistory=st->hist_focus;
        m.returnScroll=st->hist_hscroll;m.historyEditorDirect=false;
    }
    closePopup(st);st->shift=st->alpha=0;st->hist_focus=-1;st->plot_editing_fx=false;
    st->mode=MODE_PLOT;st->trace_needs_pick=false;st->trace_exact_x=NAN;
    st->plot_trace_branch=0;st->plot_trace_mode=true;
    if(id){selectGraphLayer(st,id,!overlay);if(!overlay&&!alreadySolo)quickGraphWindow(st);}
    if(firstActivePlotSlot(st)<0){
        st->plot_trace_fn=-1;st->plot_trace_mode=objectTraceLimit(st)>0;
    }else if(!plotSlotEnabled(st,st->plot_trace_fn))st->plot_trace_fn=firstActivePlotSlot(st);
    resamplePlot(st);st->dirty_mask=CALC_DIRTY_FULL;
}
// This also handles a fifth or later formula, through the existing mixed
// graph backend, rather than overwriting a disabled native slot.
static void importGraphSource(CalcState *st,const char *s,bool overlay,bool checked){
    auto &m=*st->mixed;int slot=-1;
    if(st->eval_pending||st->vars_pending||st->purge_pending||st->reset_pending||
       st->plot_pending||st->plot_compile_queue||st->engine.isBusy()){
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return;
    }
    bool impl=false;char norm[CALC_EXPR_MAX+5];
    if(!preparePlotEquation(s,norm,sizeof(norm),&impl)){setToast(st,UI_TR("Syntax error","语法错误"));return;}
    const auto k=impl?calc_mixed::Kind::Implicit:calc_mixed::Kind::Explicit;
    for(int i=0;i<CALC_PLOT_SLOTS;++i){
        bool otherImpl=false;char other[CALC_EXPR_MAX+5];
        if(st->plot_expr[i][0]&&(!strcmp(st->plot_expr[i],s)||
            (preparePlotEquation(st->plot_expr[i],other,sizeof(other),&otherImpl)&&impl==otherImpl&&!strcmp(norm,other)))){
            displayGraphImport(st,m.scalarIds[i],overlay);return;
        }
        if(slot<0&&!st->plot_expr[i][0])slot=i;
    }
    for(unsigned i=0;i<m.size;++i)if(m.kinds[i]==k&&!strcmp(m.at(i).draft.raw[0],norm)){
        displayGraphImport(st,m.ids[i],overlay);return;
    }
    int reusable=-1;
    if(!overlay&&m.quickId){
        const unsigned row=m.rowOf(m.quickId);
        const int scalar=m.scalarAtRow(row);
        if(scalar>=0)slot=scalar;
        else if(const int mixed=m.mixedAtRow(row);mixed>=0)reusable=mixed;
    }
    if(reusable>=0&&(m.orderN>=calc_mixed::maxCount||!m.nextId))slot=-1;
    if(slot<0&&reusable>=0&&m.kinds[reusable]!=k){
        // A different shape cannot use the old kind during async overflow.
        // The fixed-program path can still commit it without an extra slot.
        if(strlen(norm)>=sizeof(m.edit.raw[0])){setToast(st,UI_TR("Curve too long","曲线过长"));return;}
        auto &l=m.at(reusable);const bool wasSlow=l.slow;
        m.edit.preset(k,st->deg_mode);copyStrSafe(m.edit.raw[0],sizeof(m.edit.raw[0]),norm);
        const auto status=l.commit(k,m.edit,st->deg_mode,true,m.textLimit(reusable));
        if(status==calc_mixed::Status::Ready){
            if(wasSlow&&m.slowCount)--m.slowCount;
            m.kinds[reusable]=k;displayGraphImport(st,m.ids[reusable],false,true);return;
        }
        if(status!=calc_mixed::Status::Formula){setToast(st,UI_TR("Object memory full","对象内存不足"));return;}
        reusable=-1;
    }
    const bool reuseScalar=slot>=0&&st->plot_expr[slot][0];
    if(!reuseScalar&&(slot>=0||reusable<0)&&(m.orderN>=calc_mixed::maxCount||!m.nextId)){
        setToast(st,UI_TR("16 objects; remove one","对象已满，请先删除"));return;}
    if(slot>=0){
        // A new expression always receives a fresh local-parameter state.
        // CompileLocalPlot changes the engine only after successful parsing.
        const bool local=hasStandaloneParamA(s)&&!st->engine.hasUserVar("a")&&
                         st->engine.compileLocalPlot(slot,s,1.);
        if(!local&&!checked&&!st->engine.fastPlotSyntax(s)){
            if(st->plot_pending||st->plot_compile_queue||!st->engine.beginPlotValidate(s,slot,st->deg_mode)){
                setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;
            }
            copyStrSafe(m.edit.raw[0],sizeof(m.edit.raw[0]),s);st->plot_edit_slot=slot;
            m.importRequest=overlay?2:1;m.form.validating=true;m.form.cancelValidation=false;
            setToast(st,UI_TR("Checking formula","检查公式"));return;
        }
        m.local[slot]=graph_form::Parameter{};m.local[slot].enabled=local;
        copyStrSafe(st->plot_expr[slot],sizeof(st->plot_expr[slot]),s);
        invalidatePlotSlot(st,slot);syncObjectRegistry(st);
        displayGraphImport(st,m.scalarIds[slot],overlay,true);
        if(local)setToast(st,UI_TR("Param a=1 (PLOT SH+L/R tunes)","已启用参数 a=1，SH+左右调参"));
        return;
    }
    // The native backend is full. Edit an existing quick layer
    // transactionally, or stage a new layer before retiring the old quick one.
    if(strlen(norm)>=sizeof(m.edit.raw[0])){setToast(st,UI_TR("Curve too long","曲线过长"));return;}
    const unsigned prior=m.row;
    if(reusable>=0){m.selected=uint8_t(reusable);m.adding=false;}
    else{
        if(!m.add(k,st->deg_mode)){setToast(st,UI_TR("Object memory full","对象内存不足"));return;}
        m.priorSelected=prior;m.adding=true;
    }
    m.beginEdit();copyStrSafe(m.edit.raw[0],sizeof(m.edit.raw[0]),norm);
    const unsigned idx=m.selected;
    if(m.save(st->deg_mode)){displayGraphImport(st,m.ids[idx],overlay,true);return;}
    if(m.notice!=calc_mixed::Status::Formula){
        m.leaveEdit();setToast(st,UI_TR("Object memory full","对象内存不足"));return;
    }
    // The CAS fallback samples outside the UI task. Do not change the original
    // scene's visible set or window until the result is actually accepted.
    m.importRequest=overlay?4:3;
    const int hist=st->hist_focus;const unsigned scroll=st->hist_hscroll;
    graphEnter(st,calc_graph::Page::Symb);
    m.returnHistory=hist;m.returnScroll=scroll;st->hist_focus=-1;
    st->mode=MODE_SYMB;st->popup=POPUP_MIXED;st->shift=st->alpha=0;
    m.overflowDraftWanted=true;m.notice=calc_mixed::Status::Pending;startOverflow(st);st->dirty_mask=CALC_DIRTY_FULL;
}
bool importHistoryCurve(CalcState *st,const char *s){
    if(!s||!*s||strlen(s)>=CALC_EXPR_MAX)return false;
    if(!ensureObjectRegistry(st))return true;
    importGraphSource(st,s,false,false);return true;
}
void enterPlotMode(CalcState *st,bool overlay){
    if(!st)return;
    char prepared[CALC_EXPR_MAX];int error=-1;
    const char *s=st->hist_focus>=0&&st->hist_focus<st->hist_count?st->hist[st->hist_focus].expr:prepareMathDraft(st->editor,prepared,error);
    if(showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error))return;
    if(strchr(s,'\n')){setToast(st,UI_TR("Plot one equation at a time","一次只能绘制一条方程"));return;}
    st->shift=st->alpha=0;if(!ensureObjectRegistry(st))return;
    while(*s==' ')++s;
    if(!*s){displayGraphImport(st,0,true);return;}
    if(strstr(s,":=")||strchr(s,'[')){setToast(st,UI_TR("Plot needs one equation","请绘制单条方程"));return;}
    importGraphSource(st,s,overlay,false);
}

void zoomPlot(CalcState *st, double factor, bool repeat) {
    if (st == NULL) return;
    double cx = st->plot_x_min + 0.5 * (st->plot_x_max - st->plot_x_min);
    double cy = st->plot_y_min + 0.5 * (st->plot_y_max - st->plot_y_min);

    const bool objectTrace=st->plot_trace_mode&&st->mixed&&st->mixed->trace!=-1;
    // Zoom about the *selected* object, not the latent native curve.
    // A parametric path, polar curve or data point has its own index.
    // x-valued mixed curves instead need the corresponding new sample.
    unsigned objectRows=0;
    bool objectX=false;
    double objectAbscissa=NAN;
    if (objectTrace) {
        const auto &m=*st->mixed;
        track::Point p;double t;
        objectRows=objectTraceLimit(st);
        if(objectRows&&objectTracePoint(st,m.point,p,t)){
            if(p.x>=st->plot_x_min&&p.x<=st->plot_x_max)cx=p.x;
            if(p.y>=st->plot_y_min&&p.y<=st->plot_y_max)cy=p.y;
            objectX=m.trace>=0&&(m.kinds[m.trace]==calc_mixed::Kind::Explicit||
                                m.kinds[m.trace]==calc_mixed::Kind::Implicit);
            if(objectX)objectAbscissa=p.x;
        }
    } else if (st->plot_trace_mode) {
        double tx = cx;
        double ty = cy;
        if (plotGetTracePoint(st, &tx, &ty)) {
            cx = tx;
            if (ty >= st->plot_y_min && ty <= st->plot_y_max) {
                cy = ty;
            }
        } else {
            cx = tx;
        }
    }

    double hx = 0.5 * (st->plot_x_max - st->plot_x_min) * factor;
    double hy = 0.5 * (st->plot_y_max - st->plot_y_min) * factor;
    if (hx < 1e-6) hx = 1e-6;
    if (hx > 1e8) hx = 1e8;
    if (hy < 1e-6) hy = 1e-6;
    if (hy > 1e8) hy = 1e8;

    if (!usableAxis(cx - hx, cx + hx) || !usableAxis(cy - hy, cy + hy, CALC_PLOT_IMPL_H)) {
        setToast(st, UI_TR("Zoom: range/precision limit","缩放已达范围或精度上限"));
        return;
    }
    st->plot_x_min = cx - hx;
    st->plot_x_max = cx + hx;
    st->plot_y_min = cy - hy;
    st->plot_y_max = cy + hy;
    if(objectTrace){
        st->trace_exact_x=NAN;
        if(objectX&&objectRows>1&&isfinite(objectAbscissa)){
            const double ratio=(objectAbscissa-st->plot_x_min)/(st->plot_x_max-st->plot_x_min);
            st->mixed->point=uint16_t(lround(fmax(0.0,fmin(1.0,ratio))*(objectRows-1)));
        }
    } else if (st->plot_trace_mode) {
        // Even-width LCD: resetting to the sample under column 128
        // would walk a stationary cursor by half a pixel on every zoom.
        plotJumpTraceToX(st,cx);
    } else st->trace_exact_x = NAN; // Pan zoom changed the abscissa scale.
    st->plot_y_fitted = false;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    moveViewport(st,repeat);
}

/* ============================================================================
 * Async CAS Evaluation Helpers
 * ============================================================================ */




void formatSetupValue(double v, char *out, size_t size) {
    // Keep simple decimals readable and preserve the original double on OK.
    char value[32];
    calc_decimal::format(value, v, 12);
    if (strtod(value, NULL) != v) calc_decimal::format(value, v, 17);
    copyStrSafe(out, size, value);
}

void openPlotSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_PLOT_SETUP;
    st->form_sel = 0;
    st->form_damage=0;
    formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
    formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
    formatSetupValue(st->plot_y_min, st->form_buf[2], sizeof(st->form_buf[2]));
    formatSetupValue(st->plot_y_max, st->form_buf[3], sizeof(st->form_buf[3]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

void openNumSetupPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_NUM_SETUP;
    st->form_sel = 0;
    st->form_damage=0;
    double x = st->mode == MODE_PLOT && st->plot_trace_mode ? traceX(st) : tableX(st);
    formatSetupValue(x, st->form_buf[0], sizeof(st->form_buf[0]));
    double step = tableStep(st);
    formatSetupValue(step, st->form_buf[1], sizeof(st->form_buf[1]));
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A clean, settled graph can keep its image under a new overlay.
static bool canOverlayPlot(const CalcState *st, bool analysis = false) {
    const int slot = st->plot_trace_fn;
    // The broad analysis sheet now covers x=6..249 and y=14..111.
    // Keep the previous conservative toast reuse bound rather than infer
    // from bytes the width of a mixed-language label.
    return st->mode==MODE_PLOT && st->popup==POPUP_NONE &&
        (!st->toast_until_ms || (analysis && strlen(st->toast_msg) <= 31)) &&
        !(st->dirty_mask & ~CALC_DIRTY_TOP) && !st->plot_pending && !st->plot_compile_queue &&
        !st->engine.isBusy() && plotSlotEnabled(st,slot) && plotSamplesMatchView(st,slot);
}

void openIntegral(CalcState *st, int slot) {
    if (st->plot_pending || st->plot_compile_queue || st->engine.isBusy())
        setToast(st, UI_TR("Wait for calculation","请等待计算完成"));
    else if (!plotSamplesMatchView(st, slot))
        setToast(st, UI_TR("Active curve invalid","当前曲线无效"));
    else if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        setToast(st, UI_TR("Use explicit y=f(x)","请使用显式曲线 y=f(x)"));
    else if (!plotRpnReady(st, slot))
        setToast(st, UI_TR("Use Calc int(expr,x,a,b)","请在 Calc 使用 int(f,x,a,b)"));
    else {
        const bool clean = canOverlayPlot(st);
        st->popup = POPUP_INTEGRAL;
        st->form_sel = 0;
        st->form_damage=0;
        st->toast_until_ms = 0;
        st->follow_root = false;
        st->plot_root_slot1 = slot;
        formatSetupValue(st->plot_x_min, st->form_buf[0], sizeof(st->form_buf[0]));
        formatSetupValue(st->plot_x_max, st->form_buf[1], sizeof(st->form_buf[1]));
        st->form_buf[2][0] = 0;
        st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
        return;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

void openJumpXPopup(CalcState *st) {
    if (st == NULL) return;
    const bool clean = canOverlayPlot(st);
    st->shift = 0;
    st->popup = POPUP_JUMP_X;
    st->form_sel = 0;
    st->form_damage=0;
    st->form_buf[0][0] = '\0';
    st->dirty_mask = clean ? CALC_DIRTY_TOP | CALC_DIRTY_POPUP | CALC_DIRTY_SOFT : CALC_DIRTY_FULL;
}

// Native LCD canvas lives in its own translation unit.




__attribute__((noinline)) void drawCardPlotSetup(UI_Display *disp,CalcState *st,bool moving) {
    static const char *const kLabels[4] = { "Xmin", "Xmax", "Ymin", "Ymax" };
    constexpr int x=UI_Chrome::margin,w=LCD_PIX_W-2*x;
    using Rows=UI_Chrome::FullRows;
    const uint8_t damage=moving ? st->form_damage : 0;
    st->form_damage=0;
    if(!damage)disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    for(int i=0;i<4;++i) {
        if(damage && !(damage&(1u<<i)))continue;
        const int row=i+(i>=2);
        if(!damage) disp->draw_text_raw(x+3,Rows::glyph(row,8),8,UI_COL_TEXT,-1,kLabels[i]);
        paintFormValue(disp,x+44,Rows::at(row),w-47,15,st->form_buf[i],i==st->form_sel);
    }
    if(!damage) disp->draw_text_clipped(x+3,Rows::glyph(5,12),w-6,12,UI_COL_HELP,-1,
                       UI_TR("Bounds accept expressions: pi/2, 2*pi","边界可用表达式，如 pi/2、2*pi"));
}

__attribute__((noinline)) void drawCardNumericForm(UI_Display *disp,CalcState *st,bool moving) {
    const bool area=st->popup==POPUP_INTEGRAL;
    using C=UI_CompactCard;
    constexpr int x=C::x,y=C::y,w=C::w;
    const uint8_t damage=moving && !area ? st->form_damage : 0;
    st->form_damage=0;
    if (!damage) {
        C::frame(disp);
        if(area){
            char id[12];plotObjectLabel(st,st->plot_root_slot1,id);
            snprintf(st->scratch,sizeof(st->scratch),UI_TR("Signed integral of %s","%s 定积分"),id);
        }
        C::title(disp,area ? st->scratch : UI_TR("Table Setup","数表设置"),
                             area ? uiAngleLabel(st->deg_mode) : "SH+NUM");
    }
    for (int i=0;i<2;++i) {
        if (damage && !(damage&(1u<<i))) continue;
        using Rows=UI_RowBands<y+14,C::footer-3,2,16>;
        const int ry=Rows::at(i);
        if (!damage) {
            const char *label=area ? (i ? UI_TR("To","结束") : UI_TR("From","起点"))
                                   : (i ? UI_TR("Xstep","步长") : UI_TR("Xstart","起点"));
            disp->draw_text_clipped(x+8,ry+1,40,12,UI_COL_TEXT,-1,label);
        }
        static_assert(w-58-10 >= 26*6);
        paintFormValue(disp,x+50,ry,w-58,14,st->form_buf[i],i==st->form_sel);
    }
    if (damage) return;
    if (area) {
        const char *text=st->follow_root ? UI_TR("Integrating... ON:Cancel","积分中… ON 取消") :
            st->form_buf[2][0] ? st->form_buf[2] : UI_TR("Set bounds, ENTER for estimate","输入上下限，ENTER 估算");
        disp->draw_rect(x+5,C::footer-2,w-10,14,-1,UI_COL_CARD);
        disp->draw_text_centered(x+7,C::footer,w-14,12,UI_COL_HELP,-1,text);
    } else disp->draw_text_centered(x+6,C::footer,w-12,12,UI_COL_HELP,-1,
                                    UI_TR("UP/DN: Field    ENTER: Apply","上下键换项  ENTER 应用"));
}

__attribute__((noinline)) void drawCardJumpX(UI_Display *disp,CalcState *st,bool moving) {
    using C=UI_CompactCard;
    constexpr int x=C::x,y=C::y,w=C::w;
    const uint8_t damage=moving ? st->form_damage : 0;
    st->form_damage=0;
    if (!damage) {
        C::frame(disp);
        C::title(disp,UI_TR("Jump Trace to x","追踪跳到 x"));
    }
    paintFormValue(disp,x+8,y+27,w-16,15,st->form_buf[0],true);
    if (!damage)
        disp->draw_text_centered(x+6,C::footer,w-12,12,UI_COL_HELP,-1,
                                 UI_TR("Supports pi, e, /  [ENTER] Go","支持 pi、e、/  ENTER 跳转"));
}

__attribute__((noinline)) void drawCardPlotAnalysis(UI_Display *d,CalcState *st) {
    drawAnalysisRows(d,st,false);
}

bool plotForm(CalcPopup popup) {
    return popup == POPUP_PLOT_SETUP || popup == POPUP_NUM_SETUP ||
           popup == POPUP_JUMP_X || popup == POPUP_PLOT_CALC || popup == POPUP_INTEGRAL;
}

bool traceCopyKey(uint32_t key) {
    return key == KEY_F1 || key == KEY_F2 || key == KEY_F3;
}

// Trace coordinates are numerical, not exact roots or a symbolic answer.
// Match NUM detail, including off-column anchors, but keep even integers
// decimal in Calc. Do not let a subnormal vanish in Giac's packed double.
static bool traceLiteral(double value, char (&out)[32], unsigned digits = 17) {
    return transfer::literal(value,out,digits);
}

static const char *copyTrace(CalcState *st, uint32_t key, bool &chain) {
    if (!st->plot_trace_mode) return UI_TR("F1: Trace before copying","F1 进入追踪再复制");
    if (st->plot_pending || st->plot_compile_queue || st->plot_autofit_pending ||
        st->plot_autocenter_pending || st->reset_pending || st->eval_pending ||
        st->purge_pending || st->follow_root || st->engine.isBusy()) return "Wait for calculation";
    if (st->trace_needs_pick) return UI_TR("No result: move Trace to copy","移动追踪点后再复制");
    const int slot = plotSlotEnabled(st, st->plot_trace_fn) ?
                     st->plot_trace_fn : firstActivePlotSlot(st);
    if (slot < 0 || !plotSamplesMatchView(st, slot)) return "Active curve invalid";
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
        return "Use explicit y=f(x)";

    const double x = traceX(st);
    if (st->plot_trace_slope && key != KEY_F1) {
        if (!(x >= st->plot_x_min && x <= st->plot_x_max) || !plotRpnReady(st, slot))
            return UI_TR("Need fast curve: try MATH 5","需要快速曲线，可试 MATH 5");
        const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[slot],
                                                   st->deg_mode, x, &chain);
        if (!r.found || r.x != x || !isfinite(r.y) || !isfinite(r.slope))
            return UI_TR("No stable slope to copy","没有可复制的稳定斜率");
        char m[32], a[32], b[32];
        // A secant estimate is not a full-precision derivative. Suppress
        // its noisy tail; leave the sampled anchor coordinates unchanged.
        if (!traceLiteral(r.slope, m, chain ? 17 : 10)) return UI_TR("Too small for Calc","数值太小，无法复制");
        if (key == KEY_F2) {
            if (m[0] == '-') snprintf(st->clipboard, sizeof(st->clipboard), "(%s)", m);
            else copyStrSafe(st->clipboard, sizeof(st->clipboard), m);
            return nullptr;
        }
        if (!traceLiteral(x, a) || !traceLiteral(r.y, b)) return UI_TR("Too small for Calc","数值太小，无法复制");
        // Form m*(x-x0)+y0 without rounding a large intercept or ever
        // turning a negative coordinate into the ambiguous token "--".
        // Never edit a plot slot, submit an expression or overwrite Ans.
        static_assert(sizeof(st->clipboard) >= 3*sizeof(m)+16, "Trace tangent");
        const char *sign = r.y == 0. ? "" : (r.y < 0. ? "-" : "+");
        const char *offset = r.y == 0. ? "" : b + (b[0] == '-');
        if (x == 0.) snprintf(st->clipboard, sizeof(st->clipboard), "(%s*x%s%s)", m, sign, offset);
        else snprintf(st->clipboard, sizeof(st->clipboard), "(%s*(x%c%s)%s%s)",
                      m, x < 0. ? '+' : '-', a + (a[0] == '-'), sign, offset);
        return nullptr;
    }
    // A sample or an inferred branch is not a measurement. A slow-curve
    // measurement is keyed to this slot, its compiled view and this exact x.
    if (!plotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x))
        return UI_TR("Cannot copy interpolated point","不能复制插值点");
    double y;
    if (!(x >= st->plot_x_min && x <= st->plot_x_max) ||
        !plotEvalAtX(st, slot, x, &y) || !isfinite(y)) return UI_TR("Point undefined","该点无定义");

    char a[32], b[32];
    const bool pair = key == KEY_F3;
    if (!traceLiteral(key == KEY_F2 ? y : x, a) || (pair && !traceLiteral(y, b)))
        return UI_TR("Too small for Calc","数值太小，无法复制");
    // Commit only after both values are usable. A copied negative scalar
    // must still mean the same value when followed by X^2.
    static_assert(sizeof(st->clipboard) >= 2*sizeof(a) + 2, "Trace pair");
    if (pair) snprintf(st->clipboard, sizeof(st->clipboard), "[%s,%s]", a, b);
    else if (a[0] == '-') snprintf(st->clipboard, sizeof(st->clipboard), "(%s)", a);
    else copyStrSafe(st->clipboard, sizeof(st->clipboard), a);
    return nullptr;
}

void executeTraceCopy(CalcState *st,uint32_t key) {
    const bool slope=st->plot_trace_slope&&key!=KEY_F1;
    bool chain=false;
    if(const char *error=copyTrace(st,key,chain)){setToast(st,error);return;}
    returnToCalc(st);
    setToast(st,slope?UI_TR("Result copied","已复制结果"):UI_TR("Point copied","坐标已复制"));
}

// Explicit, read-only tangent/normal workspace. It never occupies a G slot,
// evaluates a CAS assignment, changes Ans, or samples during drawing.
static void openTraceLine(CalcState *st){
    auto &f=st->traceLine;f=trace_line::Frame{};
    const int slot=plotAnalysisSlot(st);
    if(slot>=0)plotObjectLabel(st,slot,f.id);
    if(slot<0||!plotSamplesMatchView(st,slot)||!plotRpnReady(st,slot)||
       st->plot_data[slot].is_implicit||st->engine.isImplicitPlot(slot)||
       (st->mixed&&st->mixed->trace!=-1))
        f.error=UI_TR("Need explicit fast y=f(x)","需要显式快速曲线 y=f(x)");
    else if(st->engine.isBusy()||st->plot_pending||st->plot_compile_queue||st->follow_root||
            st->plot_autofit_pending||st->plot_autocenter_pending||st->reset_pending)
        f.error=UI_TR("Wait for calculation","请等待计算完成");
    else{
        f.x=traceX(st);
        const auto r=st->engine.measureFastPlot(PLOT_SLOPE,st->plot_data[slot],st->deg_mode,f.x,&f.chain);
        if(!r.found||r.x!=f.x||!isfinite(r.y)||!isfinite(r.slope)||
           !(f.x>=st->plot_x_min&&f.x<=st->plot_x_max))
            f.error=UI_TR("No stable slope here","此处斜率不稳定");
        else{f.y=r.y;f.m=r.slope;}
    }
    st->popup=POPUP_TRACE_LINE;st->shift=0;st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
}
void drawTraceLine(UI_Display *d,CalcState *st){
    const auto &f=st->traceLine;char eq[130],ctx[42];
    const char *kind=f.normal?UI_TR("Normal","法线"):UI_TR("Tangent","切线");
    snprintf(ctx,sizeof(ctx),"%s %s",kind,f.id);
    d->beginFrame();d->resetClip();d->fillBand(0,0,256,127,UI_COL_WHITE);
    if(f.error)d->draw_text_centered(6,49,244,12,UI_COL_INK,-1,f.error);
    else if(f.detail){
        using R=UI_Chrome::FullRows;
        const char *k[]={"x0","y0","dy/dx"};const double v[]={f.x,f.y,f.m};
        for(unsigned i=0;i<3;++i){char buf[32];calc_decimal::format(buf,v[i],i==2&&!f.chain?10:17);
            int y=R::at(i);d->draw_text_clipped(7,y+3,47,12,UI_COL_SECONDARY,-1,k[i]);
            d->draw_text_clipped(63,y+3,188,12,UI_COL_INK,-1,buf);}
        d->draw_text_clipped(7,R::at(3)+3,242,12,UI_COL_INK,-1,f.normal?"(x-x0)+m*(y-y0)=0":"y-y0=m*(x-x0)");
        d->draw_text_clipped(7,R::at(4)+3,242,12,UI_COL_HELP,-1,f.chain?UI_TR("Point and slope: numerical","坐标与斜率为数值"):UI_TR("Slope estimated by sampling","斜率由采样估算"));
    }else{
        drawPlotCanvas(d,st,false);d->setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
        const double xmin=st->plot_x_min,xmax=st->plot_x_max,ymin=st->plot_y_min,ymax=st->plot_y_max;
        auto px=[&](double x){return PLOT_X0+plot_paper::nearest((x-xmin)/(xmax-xmin)*(PLOT_W-1));};
        auto py=[&](double y){return PLOT_Y0+plot_paper::nearest((ymax-y)/(ymax-ymin)*(PLOT_H-1));};
        trace_line::Point a{},b{};
        if(trace_line::segment(f,xmin,xmax,ymin,ymax,a,b)){
            int x=px(a.x),y=py(a.y),ex=px(b.x),ey=py(b.y);
            const int dx=abs(ex-x),sx=x<ex?1:-1,dy=-abs(ey-y),sy=y<ey?1:-1;
            int err=dx+dy,phase=0;
            for(;;){if((phase++%7)<4)d->draw_point(x,y,UI_COL_INK);if(x==ex&&y==ey)break;
                int e=2*err;if(e>=dy){err+=dy;x+=sx;}if(e<=dx){err+=dx;y+=sy;}}
        }
        if(f.x>=xmin&&f.x<=xmax&&f.y>=ymin&&f.y<=ymax){const int x=px(f.x),y=py(f.y);d->draw_rect(x-2,y-2,5,5,UI_COL_BLACK,-1);}
        d->resetClip();
    }
    if(!f.error&&trace_line::equation(f,eq,sizeof(eq),false)){
        if(f.detail)UI_Chrome::descriptionBand(d,eq);
        else{const size_t used=strlen(ctx);
            if(d->measure_text_px(eq,8)+d->measure_text_px(ctx,12)<183)
                snprintf(ctx+used,sizeof(ctx)-used,"  %s",eq);
        }
    }
    UI_Chrome::topBar(d);UI_Chrome::titleStatus(d,UI_TR("Plot","绘图"),ctx);
    const char *keys[]={f.error?"":UI_TR("Tan.","切线"),f.error?"":UI_TR("Normal","法线"),
        f.error?"":f.detail?UI_TR("Plot","绘图"):UI_TR("Values","详情"),"",
        f.error?"":f.copied?UI_TR("Copied","已复制"):UI_TR("Copy","复制"),UI_TR("Back","返回")};
    UI_SoftBar::paint(d,keys,f.error?-1:f.normal?1:0,false,false);d->endFrame();st->dirty_mask=0;
}
void openPlotAnalysisPopup(CalcState *st) {
    if(st->plot_pending||st->plot_compile_queue||st->engine.isBusy()){
        setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;
    }
    // Analysis owns the entire content pane, rather than overlaying an
    // orphaned plot caption. The retained plot session is not rebuilt.
    st->popup=POPUP_PLOT_CALC;
    st->popup_sel=0;st->analysis_paint=0xff;st->dirty_mask=CALC_DIRTY_FULL;
}


void drawToolPlot(UI_Display*d,CalcState *st){
    using K=calc_toolplot::Kind;
    auto &g=*st->toolPlot;
    d->beginFrame();d->fillBand(0,0,256,127,UI_COL_WHITE);
    const char *identity=g.pathKind()?UI_TR("Solver","求解"):UI_TR("Data","数据");
    const char *title=g.kind==K::Histogram?UI_TR("Histogram","直方图"):g.kind==K::Box?UI_TR("Box plot","箱线图"):
        g.kind==K::ODE?"RK4 y(x)":UI_TR("RK4 phase","RK4 相图");
    char t[64],u[32],v[32];
    if(g.pathKind())snprintf(t,sizeof t,"%s n=%u",title,g.n);
    else snprintf(t,sizeof t,"%s %c n=%u / %u",title,'A'+g.col,g.n,g.n+g.missing);
    UI_Chrome::topBar(d);
    UI_Chrome::titleStatus(d,identity,t);
    const int X=53,R=249,Y=19,B=84;
    auto px=[&](double x){return X+int((R-X)*(x-g.view.xmin)/(g.view.xmax-g.view.xmin)+.5);};
    auto py=[&](double y){return B-int((B-Y)*(y-g.view.ymin)/(g.view.ymax-g.view.ymin)+.5);};
    auto line=[&](int x,int y,int a,int b){d->draw_line(x,y,a,b,UI_COL_INK);};
    auto num=[&](int x,int y,int w,double val){char text[32];calc_decimal::format(text,val,6);d->draw_text_clipped(x,y,w,12,UI_COL_INK,-1,text);};
    if(g.page==1){
        d->draw_text_clipped(5,16,35,12,UI_COL_INK,-1,"#");
        d->draw_text_clipped(35,16,104,12,UI_COL_INK,-1,g.kind==K::Histogram?UI_TR("Bin center","组中值"):g.kind==K::Phase?"y":"x");
        d->draw_text_clipped(144,16,110,12,UI_COL_INK,-1,g.kind==K::Histogram?UI_TR("Count","频数"):g.kind==K::Box?UI_TR("Statistic","统计量"):g.kind==K::Phase?"y'":"y");
        unsigned start=g.point>=5?g.point-4:0;
        for(unsigned i=start;i<g.rows()&&i<start+5;++i){
            int y=29+14*(i-start);if(i==g.point)UI_Chrome::rowFocus(d,1,y-1,254,13,true);
            snprintf(t,sizeof t,"%u",i+1);d->draw_text_clipped(5,y,28,12,UI_COL_INK,-1,t);
            double x,z;if(g.locate(i,x,z)){num(35,y,106,x);if(g.kind==K::Box){const char* q[]={ "min","Q1","med","Q3","max"};d->draw_text_clipped(144,y,106,12,UI_COL_INK,-1,q[i]);}else num(144,y,106,z);}
        }
    }else{
        if(g.kind!=K::Box)line(X,Y,X,B);
        line(X,B,R,B);
        num(X,86,90,g.view.xmin);
        {char text[32];calc_decimal::format(text,g.view.xmax,6);int w=d->measure_text_px(text,12);if(w>90)w=90;d->draw_text_clipped(R-w,86,w,12,UI_COL_INK,-1,text);}
        if(g.kind!=K::Box){num(1,Y,50,g.view.ymax);num(1,B-12,50,g.view.ymin);}
        if(g.kind==K::Histogram){for(unsigned i=0;i<g.count;++i){int l=px(g.edge(i)),r=px(g.edge(i+1)),top=py(g.distribution.bins[i]);if(r>l&&B>top)d->draw_rect(l,top,r-l,B-top,UI_COL_INK,i==g.point&&g.trace?UI_COL_INK:UI_COL_SURFACE);}}
        else if(g.kind==K::Box){auto q=g.distribution.quantile;int x0=px(q[0]),x1=px(q[1]),x2=px(q[2]),x3=px(q[3]),x4=px(q[4]);int mid=48;line(x0,mid,x4,mid);line(x0,mid-8,x0,mid+8);line(x4,mid-8,x4,mid+8);if(x3>x1)d->draw_rect(x1,mid-13,x3-x1,26,UI_COL_INK,UI_COL_SURFACE);line(x2,mid-13,x2,mid+13);if(g.trace){int tx=px(q[g.point]);d->draw_rect(tx-2,mid+16,5,4,UI_COL_INK,UI_COL_INK);}}
        else for(unsigned i=1;i<g.count;++i)line(px(g.path.x[i-1]),py(g.path.y[i-1]),px(g.path.x[i]),py(g.path.y[i]));
    }
    double x,z;if(g.locate(g.point,x,z)&&g.trace){
        if(g.kind==K::Histogram){calc_decimal::format(u,g.edge(g.point),6);calc_decimal::format(v,g.edge(g.point+1),6);snprintf(t,sizeof t,"%s..%s  n=%u",u,v,unsigned(z));}
        else if(g.kind==K::Box){const char *q[]={"min","Q1","med","Q3","max"};calc_decimal::format(u,x,10);snprintf(t,sizeof t,"%s=%s",q[g.point],u);}
        else{calc_decimal::format(u,x,7);calc_decimal::format(v,z,7);snprintf(t,sizeof t,"%s=%s  %s=%s",g.kind==K::Phase?"y":"x",u,g.kind==K::Phase?"y'":"y",v);if(!g.page){int a=px(x),b=py(z);d->draw_rect(a-2,b-2,5,5,UI_COL_INK,-1);}}
        d->draw_text_clipped(3,99,250,12,UI_COL_INK,-1,t);
    }
    const char* keys[]={UI_TR("Trace","追踪"),UI_TR("Prev","上一"),UI_TR("Next","下一"),"",g.page?UI_TR("Plot","绘图"):UI_TR("Table","数表"),UI_TR("Back","返回")};
    UI_SoftBar::paint(d,keys,-1,false,false);d->endFrame();st->dirty_mask=0;
}
bool toolPlotKey(CalcState*st,uint32_t key){
    auto *g=st->toolPlot;if(!g||!g->active)return false;
    if(key==KEY_HOME||key==KEY_APPS||(key==KEY_ON&&st->shift))return false;
    if(key==KEY_F6||key==KEY_ON){if(g->page)g->page=0;else if(key==KEY_ON)g->trace=false;else g->active=false;}
    else if(key==KEY_NUM||key==KEY_F5||key==KEY_PLOT)g->page=key==KEY_PLOT?0:!g->page;
    else if(key==KEY_F1)g->trace=!g->trace;
    else if(key==KEY_LEFT||key==KEY_UP||key==KEY_F2){if(g->point)--g->point;g->trace=true;}
    else if(key==KEY_RIGHT||key==KEY_DOWN||key==KEY_F3){if(g->point+1<g->rows())++g->point;g->trace=true;}
    st->shift=st->alpha=0;st->dirty_mask=CALC_DIRTY_FULL;return true;
}

void insertTableX(CalcState *st) {
    if (!canInsertTableX(st)) {
        setToast(st,st->editor.wrap ? UI_TR("Finish Wrap first","请先结束选区") :
                                     UI_TR("Wait for calculation","请等待计算"));
        return;
    }
    const double x=tableX(st);
    char token[32],operand[36];
    if (!transfer::literal(x,token)) {setToast(st,UI_TR("Cannot insert this x","无法插入这个 x 值")); return;}
    if (token[0]=='-') snprintf(operand,sizeof operand,"(%s)",token);
    else strcpy(operand,token);
    if (strlen(operand)+st->editor.len>=sizeof(st->editor.buf) ||
        !editorInsert(&st->editor,operand,0,CALC_ED_VIS_CHARS)) {
        setToast(st,UI_TR("Editor full","编辑区已满")); return;
    }
    returnToCalc(st);
    return;
}


void markTraceMode(CalcState *st) {
    if (canOverlayPlot(st) && !st->plot_autofit_pending &&
        !st->plot_autocenter_pending && !st->follow_root) {
        st->dirty_mask |= CALC_DIRTY_TRACE_MODE;
        // This also covers a live d/dx -> PAN, or PAN -> d/dx.
        if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
    } else st->dirty_mask = CALC_DIRTY_FULL;
}

void jumpPlotX(CalcState *st, double x) {
    const bool outside = x < st->plot_x_min || x > st->plot_x_max;
    if(outside&&st->mixed&&st->mixed->paramSlot>=0){setToast(st,UI_TR("Parameter view is fixed","参数视窗固定"));return;}
    const double half = 0.5*(st->plot_x_max - st->plot_x_min);
    if (!isfinite(x) || (outside && !usableAxis(x-half, x+half))) {
        setToast(st, UI_TR("X needs a wider window","需要更宽的 x 范围"));
        return;
    }
    if (st->popup == POPUP_JUMP_X) closePopup(st);
    if (!st->plot_trace_mode && !outside) markTraceMode(st);
    else if (!st->plot_trace_mode || st->toast_until_ms || st->plot_pending ||
             st->plot_compile_queue || st->engine.isBusy()) st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (outside) {
        st->plot_x_min = x-half;
        st->plot_x_max = x+half;
        resamplePlot(st);
    }
    plotJumpTraceToX(st,x);
    st->dirty_mask |= CALC_DIRTY_TRACE;
}

// This modal shares scratch with the grid and VARS. Do not open it until
// any in-flight mailbox reply that can touch those bytes has been consumed.

bool handlePlotPopupKey(CalcState *st, uint32_t key) {
    if (st->popup == POPUP_PLOT_SETUP) {
        if (key == KEY_UP) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = (st->form_sel + 3) % 4;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_DOWN) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = (st->form_sel + 1) % 4;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_F1) { /* Std [-10,10] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-10");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "10");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-10");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "10");
            invalidateModalBody(st);
        } else if (key == KEY_F2) { /* Trig [-2*pi, 2*pi] */
            copyStrSafe(st->form_buf[0], sizeof(st->form_buf[0]), "-2*pi");
            copyStrSafe(st->form_buf[1], sizeof(st->form_buf[1]), "2*pi");
            copyStrSafe(st->form_buf[2], sizeof(st->form_buf[2]), "-2");
            copyStrSafe(st->form_buf[3], sizeof(st->form_buf[3]), "2");
            invalidateModalBody(st);
        } else if (key == KEY_F3) { /* 1:1 from Xmin..Xmax */
            double x0 = PLOT_DEFAULT_XMIN, x1 = PLOT_DEFAULT_XMAX;
            if (calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) &&
                calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &x1) && x1 > x0) {
                double hy = 0.5 * (x1 - x0) * PLOT_PIXEL_ASPECT;
                formatSetupValue(-hy, st->form_buf[2], sizeof(st->form_buf[2]));
                formatSetupValue(hy, st->form_buf[3], sizeof(st->form_buf[3]));
            }
            invalidateModalBody(st);
        } else if (key == KEY_F4) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double v[4];
            bool ok = true;
            for (int i = 0; i < 4; i++) {
                if (!calcEvalSimpleNumeric(st->form_buf[i], st->deg_mode, &v[i])) ok = false;
            }
            if (!ok || !(v[0]<v[1]) || !(v[2]<v[3]) ||
                !isfinite(v[1]-v[0]) || !isfinite(v[3]-v[2])) {
                setToast(st, UI_TR("Invalid window range","绘图范围无效"));
                return true;
            }
            if (!usableAxis(v[0], v[1])) { setToast(st, UI_TR("X too narrow: widen range","X 范围太小，请扩大")); return true; }
            if (!usableAxis(v[2], v[3], CALC_PLOT_IMPL_H)) {
                setToast(st, UI_TR("Y too narrow: widen range","Y 范围太小，请扩大"));
                return true;
            }
            st->plot_x_min = v[0];
            st->plot_x_max = v[1];
            st->plot_y_min = v[2];
            st->plot_y_max = v[3];
            st->plot_y_fitted = true;
            st->plot_autofit_pending = st->plot_autocenter_pending = false;
            st->trace_px = PLOT_W / 2;
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            closePopup(st);
            if (!overlayActive(st) && !requirePlotSlot(st)) return true;
            if(st->mixed&&st->mode==MODE_SYMB&&!st->mixed->scalarFromPlot)st->mixed->plotFromSymb=true;
            st->mode = MODE_PLOT;
            resamplePlot(st);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return true;
    }

    if (st->popup == POPUP_INTEGRAL) {
        char *cell = st->form_buf[st->form_sel];
        char *answer = st->form_buf[2];
        const size_t size = sizeof(st->form_buf[0]);
        if (key == KEY_UP || key == KEY_DOWN) {
            st->form_sel = 1 - st->form_sel;
            invalidateModalBody(st);
            return true;
        }
        if (key == KEY_F1) cell[0] = 0;
        else if (key == KEY_F2) formatSetupValue(traceX(st), cell, size);
        else if (key == KEY_F3) {
            copyStrSafe(st->form_buf[0], size, "0");
            copyStrSafe(st->form_buf[1], size, "1");
        } else if (key == KEY_F4) {
            for (size_t i=0; i<size; ++i) std::swap(st->form_buf[0][i],st->form_buf[1][i]);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double a, b;
            const int slot = st->plot_root_slot1;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &a) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &b) || !isfinite(b-a))
                copyStrSafe(answer, size, UI_TR("Invalid bounds","上下限有误"));
            else if (!plotSlotEnabled(st,slot) || !plotSamplesMatchView(st,slot) ||
                     !plotRpnReady(st,slot) ||
                     !st->engine.beginPlotMeasure(PLOT_INTEGRAL, slot, st->deg_mode, a, b, traceX(st)))
                copyStrSafe(answer, size, UI_TR("Curve unavailable","曲线不可用"));
            else {
                st->follow_root = true;
                answer[0] = 0;
            }
            invalidateModalBody(st);
            if (st->follow_root) {
                st->dirty_mask |= CALC_DIRTY_SOFT;
                if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
            }
            return true;
        } else if (!handleSimpleCellInput(st,cell,size,key)) return true;
        answer[0] = 0;
        invalidateModalBody(st);
        return true;
    }

    if (st->popup == POPUP_NUM_SETUP) {
        if (key == KEY_UP || key == KEY_DOWN) {
            const unsigned before=1u<<st->form_sel;
            st->form_sel = 1 - st->form_sel;
            invalidateFormFields(st,before|(1u<<st->form_sel));
        } else if (key == KEY_F1) {
            st->form_buf[st->form_sel][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double x0 = 0.0, dx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &x0) ||
                !calcEvalSimpleNumeric(st->form_buf[1], st->deg_mode, &dx) || !usableTable(x0, dx)) {
                setToast(st, UI_TR("Invalid table setup","数表设置无效"));
                return true;
            }
            st->table_x0 = x0;
            st->table_custom_step = dx;
            st->table_row = 0;
            enterTableMode(st, true);
        } else if (handleSimpleCellInput(st, st->form_buf[st->form_sel], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return true;
    }

    if (st->popup == POPUP_JUMP_X) {
        if (key == KEY_F1) {
            st->form_buf[0][0] = '\0';
            invalidateFormFields(st,1u<<st->form_sel);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            double tx = 0.0;
            if (!calcEvalSimpleNumeric(st->form_buf[0], st->deg_mode, &tx)) {
                setToast(st, UI_TR("Invalid x value","x 值无效"));
                return true;
            }
            jumpPlotX(st,tx);
        } else if (handleSimpleCellInput(st, st->form_buf[0], sizeof(st->form_buf[0]),
                                         key)) {
            invalidateFormFields(st,1u<<st->form_sel);
        }
        return true;
    }


    if(st->popup==POPUP_TRACE_LINE){
        auto &f=st->traceLine;
        if(key==KEY_ON||key==KEY_F6){closePopup(st);return true;}
        if(!f.error){
            if(key==KEY_F1||key==KEY_F2){f.normal=key==KEY_F2;f.copied=false;}
            else if(key==KEY_F3)f.detail=!f.detail;
            else if(key==KEY_F5){char temp[128];if(trace_line::equation(f,temp,sizeof(temp),true)){strcpy(st->clipboard,temp);f.copied=true;}
                else {f.error=UI_TR("Too small to copy into Calc","数值太小，无法复制");}}
        }
        st->dirty_mask=CALC_DIRTY_FULL;return true;
    }
    if (st->popup == POPUP_PLOT_CALC) {
        if(key==KEY_F2&&!st->shift){openTraceLine(st);return true;}
        uint8_t actions[PLOT_CALC_COUNT]{};
        const unsigned count=plotAnalysisActions(st,actions);
        if(unsigned(st->popup_sel)>=count)st->popup_sel=count?int(count)-1:0;
        datum::MenuSource src{};
        src.count=count;
        src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,unsigned(st->popup_sel),key);
        if(res.action==datum::MenuAction::Cancelled)closePopup(st);
        else if(res.action==datum::MenuAction::Activated){
            const int action=actions[res.index];
            closePopup(st);runPlotAnalysis(st,action);
        }else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){
            st->popup_sel=int(res.index);invalidateModalBody(st);
        }
        return true;
    }


    return false;
}



void openDesktopGraph(CalcState *st,unsigned key) {
    using P=calc_graph::Page;
    if(!ensureObjectRegistry(st))return;
    st->graphNav.clear();st->graphNav.restoring=true;
    if(key==KEY_SYMB)openMixed(st);
    else if(key==KEY_NUM&&firstActivePlotSlot(st)>=0)enterTableMode(st);
    else if(key==KEY_PLOT&&(firstActivePlotSlot(st)>=0||overlayActive(st)))switchSymbToPlot(st);
    else {
        st->mode=key==KEY_NUM?MODE_TABLE:MODE_PLOT;st->table_detail=false;
        st->plot_editing_fx=st->plot_trace_mode=false;st->dirty_mask=CALC_DIRTY_FULL;
    }
    st->graphNav.restoring=false;
    calc_graph::Frame from{};from.page=P::Apps;
    auto &m=*st->mixed;
    if(m.coldOrigin==1)from.page=P::Calc;
    else if(m.coldOrigin==2){from.page=P::Book;from.nav=m.coldNav;from.sub=m.coldPage;}
    else if(m.coldOrigin==3&&m.coldHistory<st->hist_count){from.page=P::History;from.history=m.coldHistory;from.scroll=m.coldScroll;}
    m.coldOrigin=0;st->graphNav.push(from);
}

void pollPlotResults(CalcState *st, bool &context_changed) {
    if (CalcPlotData *result = st->engine.takePlotResult()) {
        st->plot_pending = false;
        int slot = (result->slot >= 0 && result->slot < CALC_PLOT_SLOTS) ? result->slot : 0;
        if(st->mixed&&st->mixed->form.validating){
            auto &m=*st->mixed;
            const bool accepted=result->valid&&!result->aborted&&!m.form.cancelValidation&&slot==st->plot_edit_slot;
            const bool cancelled=result->aborted||m.form.cancelValidation;
            m.form.validating=m.form.cancelValidation=false;st->toast_until_ms=0;
            const unsigned request=m.importRequest;m.importRequest=0;
            if(accepted&&request)importGraphSource(st,m.edit.raw[0],request==2,true);
            else if(accepted)commitScalarDraft(st,m.edit.raw[0],m.form.plotOnSave);
            else{
                // The raw editor remains visible for correction; old formula
                // and engine slot were never published or touched.
                setToast(st,cancelled?UI_TR("Cancelled","已取消"):UI_TR("Syntax error","语法错误"));
            }
            refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;
        }else if (plotSlotEnabled(st, slot) && !plotSlotPending(st, slot) &&
            st->plot_pending_revision == st->plot_revision[slot]) {
            if (result->aborted) {
                setToast(st, UI_TR("Plot cancelled","已取消绘图"));
            } else if (st->plot_pending_deg == st->deg_mode &&
                       result->x_min == st->plot_x_min && result->x_max == st->plot_x_max &&
                       (!result->is_implicit ||
                        (result->y_min == st->plot_y_min && result->y_max == st->plot_y_max))) {
                if (slot == st->measured_slot) st->measured_slot = -1;
                st->plot_data[slot].adoptResult(*result);
                st->plot_deg_compiled[slot] = st->plot_pending_deg;
                if (!st->plot_data[slot].valid && st->plot_data[slot].err_msg[0] != '\0' &&
                    activePlotCount(st) > 1) {
                    char id[12];plotObjectLabel(st,slot,id);
                    snprintf(st->scratch,sizeof(st->scratch),"%s: %s",id,st->plot_data[slot].err_msg);
                    setToast(st, st->scratch);
                }
            } else if (st->plot_pending_deg == st->deg_mode) {
                /* Viewport changed while compiling (e.g. vertical pan on implicit plot) */
                queuePlotCompile(st, slot);
            }
        }
        settlePlotView(st);
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
    }

    CalcRootResult root;
    const bool got_root = st->engine.takePlotRoot(&root);
    if (got_root) {
        refreshIndicators(st, false);
        if (root.action == PLOT_INTEGRAL && st->popup == POPUP_INTEGRAL && st->follow_root) {
            invalidateModalBody(st);
            st->dirty_mask |= CALC_DIRTY_SOFT;
            if (st->plot_trace_slope) st->dirty_mask |= CALC_DIRTY_TOP;
        } else st->dirty_mask = CALC_DIRTY_FULL;
    }
    if (got_root && st->follow_root && st->mode == MODE_PLOT &&
        !st->plot_pending && st->plot_compile_queue == 0U &&
        plotSlotEnabled(st, st->plot_root_slot1) &&
        (root.action != PLOT_INTERSECTION || plotSlotEnabled(st, st->plot_root_slot2))) {
        showPlotAnalysis(st, st->plot_root_slot1, root);
    }
    if (got_root) st->follow_root = false;


    if (context_changed) {
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
            if (st->engine.plotUsesCas(slot))
                invalidatePlotSlot(st, slot);
        }
    }
    syncOverflowView(st,context_changed);
    finishOverflow(st);
    if (context_changed && (st->mode == MODE_PLOT || st->mode == MODE_TABLE))
        resamplePlot(st);
    else
        startQueuedPlotCompile(st);
    startOverflow(st);


}


} // namespace calc_internal
