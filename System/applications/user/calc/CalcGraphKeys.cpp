#include "CalcInternal.h"
#include "CalcPlotRender.h"
#include "CalcGraphPrivate.h"
#include "CalcLocalAnalysis.h"

namespace calc_internal {
// Interactive region setup and keys; the view never changes the viewport.
double regionY(const CalcState *st,int y) {
    if(y<=0)return st->plot_y_max;
    if(y>=PLOT_H-1)return st->plot_y_min;
    return st->plot_y_max-(double(y)/(PLOT_H-1))*(st->plot_y_max-st->plot_y_min);
}

static int8_t regionLevel(const CalcState *st,double value) {
    if(!isfinite(value))return int8_t(plotregion::Missing);
    if(value>st->plot_y_max)return int8_t(plotregion::Above);
    if(value<st->plot_y_min)return int8_t(plotregion::Below);
    int row=0;
    if(!plotMapY(value,st->plot_y_min,st->plot_y_max,&row))return int8_t(plotregion::Missing);
    return int8_t(row-PLOT_Y0);
}

void openRegion(CalcState *st,bool shade) {
    static_assert(sizeof(plotregion::Tool)<=sizeof(CalcVarList),"Re-use modal memory");
    static_assert(PLOT_W==plotregion::W && PLOT_H==plotregion::H && PLOT_X0==0,"fixed plot grid");
    static_assert(CALC_PLOT_SLOTS==int(plotregion::Slots),"slot shape");
    if(st->popup!=POPUP_NONE || st->mode!=MODE_PLOT || st->plot_motion ||
       st->plot_pending || st->plot_compile_queue || st->engine.isBusy() ||
       st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
       st->follow_root || st->plot_autofit_pending || st->plot_autocenter_pending) {
        setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;
    }
    if(!usableAxis(st->plot_x_min,st->plot_x_max) ||
       !usableAxis(st->plot_y_min,st->plot_y_max,PLOT_H)) {
        setToast(st,UI_TR("Use a wider window","请扩大绘图范围"));return;
    }
    auto &r=*new (&st->region) plotregion::Tool{};
    if(shade) {
        r.now.mode=plotregion::Axis;
        r.zero=regionLevel(st,0.);
        for(int i=0;i<CALC_PLOT_SLOTS;++i){
            const auto &v=st->plot_data[i];
            if(!plotSamplesMatchView(st,i) || v.is_implicit || v.count!=PLOT_W)continue;
            for(int x=0;x<PLOT_W;++x) {
                const int8_t y=regionLevel(st,v.sampleY(x));
                r.level[i][x]=y;
                if(y!=plotregion::Missing)r.available|=uint8_t(1U<<i);
            }
        }
        if(!r.available){setToast(st,UI_TR("Shade needs y=f(x)","填色需要曲线 y=f(x)"));return;}
        if(!r.choose(st->plot_trace_fn))r.choose(int(r.next(CALC_PLOT_SLOTS-1,1)));
    }
    st->popup=POPUP_REGION;
    st->shift=st->alpha=0;
    st->toast_until_ms=0;
    st->dirty_mask=CALC_DIRTY_FULL;
    refreshIndicators(st,false);
}

void regionKey(CalcState *st,unsigned key,bool repeated) {
    using namespace plotregion;
    auto &r=st->region;
    const bool wasWhole=r.now.whole();
    const bool shifted=st->shift || (repeated && ll_vm_is_key_down(KEY_SHIFT));
    st->shift=0;
    if(shifted)refreshIndicators(st,false);
    const auto action=r.press(key,repeated,shifted);
    if(action==Back){closePopup(st);return;}
    const plotregion::Window w=r.now;
    if(action==Zoom || action==Integral) {
        const double a=plotPixelToX(st,w.l), b=plotPixelToX(st,w.r);
        if(action==Zoom) {
            const double lo=regionY(st,w.b),hi=regionY(st,w.t);
            if(!usableAxis(a,b) || !usableAxis(lo,hi,CALC_PLOT_IMPL_H))
                r.message=BoxTooSmall;
            else {
                st->plot_x_min=a;st->plot_x_max=b;
                st->plot_y_min=lo;st->plot_y_max=hi;
                st->plot_y_fitted=true;
                st->plot_autofit_pending=st->plot_autocenter_pending=false;
                st->trace_px=PLOT_W/2;st->trace_needs_pick=false;st->trace_exact_x=NAN;
                closePopup(st);
                resamplePlot(st);
                return;
            }
        } else if(!plotRpnReady(st,w.slot) || st->engine.isImplicitPlot(w.slot))
            r.message=UseCalcIntegral;
        else if(!(a<b) || !isfinite(b-a))r.message=WidenInterval;
        else {
            closePopup(st);
            openIntegral(st,w.slot);
            if(st->popup==POPUP_INTEGRAL) {
                formatSetupValue(a,st->form_buf[0],sizeof(st->form_buf[0]));
                formatSetupValue(b,st->form_buf[1],sizeof(st->form_buf[1]));
            }
            st->dirty_mask=CALC_DIRTY_FULL;
            return;
        }
    }
    st->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_TRACE;
    if(wasWhole!=w.whole())st->dirty_mask|=CALC_DIRTY_SOFT;
    if(!repeated && (key==KEY_F1 || key==KEY_F2 || key==KEY_F3 || key==KEY_F4 ||
       key==KEY_F5 || key==KEY_ENTER || key==KEY_BACKSPACE))st->dirty_mask|=CALC_DIRTY_SOFT;
}

// PLOT, SYMB and NUM physical key dispatch and fit/window/trace controls.
/* ============================================================================
 * Plot Mode Key Handling
 * ============================================================================ */

void switchSymbToPlot(CalcState *st) {
    graphEnter(st,calc_graph::Page::Plot);
    if(st->mixed&&st->mode==MODE_SYMB&&!st->mixed->scalarFromPlot)st->mixed->plotFromSymb=true;
    closePopup(st);
    st->shift = 0;
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_PLOT;
    st->plot_trace_mode = true;
    st->trace_needs_pick = false;
    st->trace_exact_x = NAN;
    st->plot_trace_branch = 0;
    if(firstActivePlotSlot(st)<0) {
        if(dataActive(st))refreshLiveBook(st);
        st->plot_trace_mode=objectTraceLimit(st)>0;st->plot_trace_fn=-1;resamplePlot(st);
    } else if (requirePlotSlot(st)) resamplePlot(st);
    if(st->mixed&&st->mixed->trace>=0&&!objectTraceLimit(st))st->plot_trace_mode=false;
}

void commitScalarDraft(CalcState *st,const char *s,bool plot){
    const int slot=st->plot_edit_slot;auto &m=*st->mixed;
    m.keep(m.scalarIds[slot]);
    const bool wasLocal=m.local[slot].enabled;
    m.local[slot].enabled=m.form.localA;
    st->plot_editing_fx=false;
    const bool first=!m.orderN;
    const bool changed=strcmp(st->plot_expr[slot],s)!=0||m.local[slot].enabled!=wasLocal;
    const bool enabled=st->plot_expr[slot][0]?st->plot_enabled[slot]:true;
    if(changed){
        copyStrSafe(st->plot_expr[slot],sizeof(st->plot_expr[slot]),s);
        st->plot_enabled[slot]=enabled;invalidatePlotSlot(st,slot);
        if(enabled){
            if(first&&initialPlotWindow(st))st->plot_autocenter_pending=true;
            st->plot_trace_fn=slot;queuePlotCompile(st,slot);startQueuedPlotCompile(st);
        }else st->plot_compile_queue&=uint8_t(~(1u<<slot));
    }
    if(plot){m.scalarEdit=false;m.theoryReturn=false;m.form.clear();switchSymbToPlot(st);return;}
    if(returnMixedScalar(st))return;
    openMixed(st);
}
void handleSymbKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if(!st->plot_editing_fx){openMixed(st);return;}
    {
        if(st->mixed&&key!=KEY_F6&&st->mixed->form.confirm){st->mixed->form.confirm=false;st->toast_until_ms=0;}
        if(mixedFieldEditor(st)) {
            if(key==KEY_F6){cancelGraphForm(st);return;}
            if(key==KEY_F5||key==KEY_PLOT||(!st->shift&&(key==KEY_ENTER||key==KEY_UP||key==KEY_DOWN))){
                storeMixedField(st,key);return;
            }
            if(!st->shift&&!st->alpha&&key==KEY_XTPHIN&&mixedParameter(st)){
                if(!editorInsert(&st->plot_edit,"t",0,SYMB_VIS))setToast(st,UI_TR("Editor full","编辑区已满"));
                resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;return;
            }
        }
        if (key == KEY_F6) {
            cancelGraphForm(st);return;
        }
        if (key == KEY_F1) {
            editorClear(&st->plot_edit);
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED|CALC_DIRTY_TOP;
            return;
        }
        if (key == KEY_F2) {
            st->shift = 0;graphInsertMenu(st);
            return;
        }
        if (key == KEY_F3) {
            if (!editorInsert(&st->plot_edit, graphVariable(st), 0, SYMB_VIS)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED;
            return;
        }
        if (key == KEY_F4) {
            if (!editorInsert(&st->plot_edit, "=", 0, SYMB_VIS)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
            st->dirty_mask |= CALC_DIRTY_ED|CALC_DIRTY_TOP;
            return;
        }
        if (st->alpha == 0 && st->shift == 0) {
            if (key == KEY_MATH) {
                openCatalogPopup(st);
                return;
            }
            if (key == KEY_VARS) {
                openVarsPopup(st);
                return;
            }
        }
        if ((key == KEY_ENTER && st->shift == 0) || key == KEY_F5 || key==KEY_PLOT) {
            char prepared[CALC_EXPR_MAX];
            int error;
            const char *s=prepareMathDraft(st->plot_edit,prepared,error);
            if (showEmptyMathField(st,st->plot_edit,SYMB_VIS,error)) return;
            int slot = st->plot_edit_slot;
            while (*s == ' ') s++;
            if(!*s){setToast(st,UI_TR("Enter formula or press Back","请输入公式，或按返回"));return;}
            auto &m=*st->mixed;
            bool autoLocalA=false;
            if(m.form.localA){
                if(!st->engine.compileLocalPlot(slot,s,m.local[slot].value)){
                    setToast(st,UI_TR("Use a in a fast explicit formula","参数 a 需显式公式"));return;
                }
            }else if((strcmp(st->plot_expr[slot],s)||m.local[slot].enabled)&&!st->engine.fastPlotSyntax(s)){
                // Gem #3: Auto-detect standalone parameter 'a' on new/changed formula
                // when 'a' is not already defined as a user CAS variable.
                if(strcmp(st->plot_expr[slot],s)!=0 && hasStandaloneParamA(s) &&
                   !st->engine.hasUserVar("a") &&
                   st->engine.compileLocalPlot(slot,s,m.local[slot].value)){
                    m.form.localA=true;
                    autoLocalA=true;
                } else {
                    // Source remains old, including enabled state, G# and cache,
                    // until the parse-only worker result has been consumed.
                    if(st->plot_pending||st->plot_compile_queue||!st->engine.beginPlotValidate(s,slot,st->deg_mode)){
                        setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return;
                    }
                    copyStrSafe(m.edit.raw[0],sizeof(m.edit.raw[0]),s);
                    m.form.validating=true;m.form.cancelValidation=false;m.form.plotOnSave=key==KEY_PLOT;
                    setToast(st,UI_TR("Checking formula","检查公式"));st->dirty_mask=CALC_DIRTY_FULL;
                    return;
                }
            }
            commitScalarDraft(st,s,key==KEY_PLOT);
            if(autoLocalA)setToast(st,UI_TR("Param a=1 (PLOT SH+L/R tunes)","已启用参数 a=1，SH+左右调参"));
            return;
        }
        const bool wasEquation=strchr(st->plot_edit.buf,'=')!=nullptr;
        if (handleEditorKey(st,&st->plot_edit,SYMB_VIS,key,false)) {
            resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;
            if(wasEquation!=(strchr(st->plot_edit.buf,'=')!=nullptr))st->dirty_mask|=CALC_DIRTY_TOP;
        } else if (st->shift != 0) {
            st->shift = 0;
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        return;
    }

}

static __attribute__((noinline)) const char *copyTable(CalcState *st,int k) {
    const bool column=k>3, wantY=k!=1 && k!=4;
    const int slot=st->table_fn;
    if (column && st->table_detail) return UI_TR("NUM: open grid for six rows","NUM 回表格后可复制六行");
    if (!usableTable(st->table_x0,tableStep(st),st->table_row)) return "Table limit";
    if (wantY) {
        if (!plotSlotEnabled(st,slot) || st->plot_pending || st->plot_compile_queue ||
            st->engine.isBusy() || st->reset_pending) return UI_TR("Wait for active curve","请等当前曲线就绪");
        if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot))
            return "Use explicit y=f(x)";
    }
    // Do not copy truncated cells or x-Base. Recreate the exact same six
    // anchored coordinates as the grid, including after repeated scrolling.
    double value[6];
    const int count=column?6:1;
    for (int i=0;i<count;++i) {
        const double x=tableCoordinate(st->table_x0,tableStep(st),st->table_row+i);
        if (!wantY) value[i]=x;
        else {
            if (!plotRpnReady(st,slot) && !(slot==st->measured_slot && x==st->measured_x))
                return UI_TR("Cannot copy interpolated values","不能复制插值数值");
            if (k==3) value[0]=x;
            if (!plotEvalAtX(st,slot,x,&value[k==3?1:i])) return UI_TR("Undefined value: nothing copied","数值无定义，未复制");
        }
    }
    if (!transfer::numbers(st->clipboard,value,k==3?2:count)) return UI_TR("Calc loses detail. Rescale or step up","精度不足，请缩放或增大步长");
    return column ? "Copied six rows. Paste in Lists" : UI_TR("Copied. Shift + ) to paste","已复制，SH+) 粘贴");
}

void handleTableKey(CalcState *st, uint32_t key) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    bool shifted = (st->shift != 0);
    if (shifted) {
        st->shift = 0;
        // NUM's copied columns can go straight into Lists. These global
        // keypad chords open a modal over the saved table, not Calc.
        if (key==KEY_7 || key==KEY_4) { openGrid(st,key==KEY_4); return; }
        const int k=study::soft(key);
        if (k && k<6) {setToast(st,copyTable(st,k));return;}
        if (key==KEY_LEFTBRACKET){setToast(st,copyTable(st,3));return;}
        if (key==KEY_RIGHTBRACKET){setToast(st,UI_TR("Paste in Calc or a numeric field","请在计算页或数值栏粘贴"));return;}
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (!shifted && key == KEY_VARS) { insertTableX(st); return; }

    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        const int slot = keyToDigitIndex(key);
        if (plotSlotEnabled(st, slot)) tableChoose(st, slot, true);
        else setToast(st, UI_TR("Curve empty/off (SYMB)","曲线为空或未启用"));
        return;
    }
    switch (key) {
    case KEY_UP:
    case KEY_DOWN:
    case KEY_F1:
    case KEY_F2: {
        const int delta=key==KEY_UP ? (shifted ? -6 : -1) :
                        key==KEY_DOWN ? (shifted ? 6 : 1) : key==KEY_F1 ? -6 : 6;
        const int64_t next = (int64_t)st->table_row + delta;
        const double step = tableStep(st);
        if (next < INT32_MIN || next > INT32_MAX-6 ||
            !usableTable(st->table_x0, step, (int)next)) {
            setToast(st, UI_TR("Table limit","已到数表边界"));
            break;
        }
        st->table_row = (int)next;
        if ((delta == 1 || delta == -1) && st->dirty_mask == 0 && !st->toast_until_ms &&
            !st->plot_pending && !st->plot_compile_queue && !st->engine.isBusy()) {
            st->table_delta = delta;
            st->dirty_mask = CALC_DIRTY_TABLE;
        } else st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F3:
        st->table_x0 = 0.0;
        st->table_row = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_LEFT:
    case KEY_RIGHT:
    case KEY_F4: {
        const int delta = key == KEY_LEFT ? TABLE_STEP_COUNT - 1 : 1;
        const int next = (st->table_step_idx + delta) % TABLE_STEP_COUNT;
        const double x = tableX(st);
        if (!usableTable(x, kTableSteps[next])) {
            setToast(st, UI_TR("Table limit","已到数表边界"));
            break;
        }
        st->table_x0 = x;
        st->table_row = 0;
        st->table_custom_step = 0.0;
        st->table_step_idx = next;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }
    case KEY_F5: {
        int n = activePlotCount(st);
        if (n > 2 && st->table_detail) {
            tableChoose(st, nextActivePlotSlot(st, st->table_fn, 1));
        } else if (n > 2) {
            int slots[CALC_PLOT_SLOTS];const int count=activePlotSlots(st,slots);
            const int offset=(st->table_col_offset+1)%(count-1);
            tableChoose(st,slots[offset]);
        } else tableToPlot(st);
        break;
    }
    case KEY_SYMB:
        openMixed(st);
        break;
    case KEY_PLOT:
    case KEY_ENTER:
        tableToPlot(st);
        break;
    case KEY_NUM:
        st->table_detail = !st->table_detail;
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    case KEY_F6:
        if (st->table_detail) {
            st->table_detail = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            break;
        }
        if(graphBack(st))return;
        // Back cancels table navigation, including off-screen jumps.
        if(st->mixed&&st->mixed->tableFromCalc){st->mixed->tableFromCalc=false;if(!restorePlotHistory(st))returnToCalc(st);return;}
        st->mode = MODE_PLOT;
        if (requirePlotSlot(st)) resamplePlot(st);
        break;
    default:
        break;
    }
}

static void selectTrace(CalcState *st, int slot, int branch) {
    const bool fromOverlay=st->mixed&&st->mixed->trace!=-1;
    if(st->mixed)st->mixed->trace=-1;
    // An overlay marker has no saved native marker background, and a dense
    // identity legend can include its selected object. Repaint on crossing
    // backends; ordinary native-to-native trace shortcuts stay incremental.
    if(fromOverlay)st->dirty_mask=CALC_DIRTY_FULL;
    else if (!st->plot_trace_mode && plotSamplesMatchView(st, slot)) markTraceMode(st);
    else if (st->plot_trace_mode && !st->plot_pending && !st->plot_compile_queue &&
             !st->engine.isBusy() && !st->toast_until_ms)
        st->dirty_mask |= CALC_DIRTY_TRACE;
    else st->dirty_mask = CALC_DIRTY_FULL;
    // All visible curves share the same scale and abscissa. Keep the
    // original anchor (a rebase would introduce roundoff after a cycle);
    // measured y is always keyed separately by slot and x.
    st->plot_trace_mode = true;
    st->plot_trace_fn = slot;
    st->trace_needs_pick = false;
    st->plot_trace_branch = branch;
}

static bool objectTraceChoose(CalcState *st,int direction) {
    if(!ensureObjectRegistry(st))return false;
    auto &m=*st->mixed;
    const int n=m.orderN;if(!n)return false;
    const int base=m.trace==-2?m.rowOf(m.dataId):m.trace>=0&&unsigned(m.trace)<m.size?m.rowOf(m.ids[m.trace]):
        st->plot_trace_fn>=0&&st->plot_trace_fn<CALC_PLOT_SLOTS?m.rowOf(m.scalarIds[st->plot_trace_fn]):n;
    for(int step=1;step<=n;++step){
        const unsigned row=(base<n?base+n+direction*step:direction>0?step-1:n-step)%n;
        if(const int i=m.scalarAtRow(row);i>=0&&plotSlotEnabled(st,i)){
            const int branches=direction<0&&st->plot_data[i].is_implicit?
                plotGetImplicitBranchCount(st,i,st->trace_px):0;
            selectTrace(st,i,branches>1?branches-1:0);
            return true;
        }
        const int j=m.mixedAtRow(row);
        const int old=m.trace;
        const unsigned prior=m.dataId;
        if(j>=0)m.trace=int8_t(j);else if(m.dataAtRow(row)&&datasetAt(st,m.order[row])->enabled){selectDataset(st,m.order[row]);m.trace=-2;}else continue;
        const unsigned count=objectTraceLimit(st);
        if(!count){selectDataset(st,prior);m.trace=int8_t(old);continue;}
        // Carry the abscissa to another x-valued series instead of resetting
        // its marker to the first sample. Parametric/polar/data keep origin.
        m.point=m.trace>=0&&(m.kinds[m.trace]==calc_mixed::Kind::Explicit||
            m.kinds[m.trace]==calc_mixed::Kind::Implicit)?
            uint16_t((unsigned(st->trace_px)*(count-1)+127)/255):0;
        st->plot_trace_branch=0;st->plot_trace_mode=true;st->trace_needs_pick=false;
        st->trace_exact_x=NAN;st->plot_trace_slope=false;st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }
    return false;
}
static void loadParameterField(CalcState *st,unsigned field){
    auto &m=*st->mixed;m.paramConfig=uint8_t(field);m.paramFresh=true;
    formatSetupValue(field==1?m.paramCandidate.min:field==2?m.paramCandidate.max:m.paramCandidate.step,m.paramRaw,sizeof(m.paramRaw));
}
static bool storeParameterField(CalcState *st){
    auto &m=*st->mixed;char *end=nullptr;double x=strtod(m.paramRaw,&end);
    if(end==m.paramRaw||*end||!isfinite(x)){setToast(st,UI_TR("Enter finite number","请输入有限数值"));return false;}
    if(m.paramConfig==1)m.paramCandidate.min=x;
    else if(m.paramConfig==2)m.paramCandidate.max=x;else m.paramCandidate.step=x;
    return true;
}
static __attribute__((noinline)) void updateParamTrack(CalcState *st){
    if(!st->mixed||st->mixed->paramSlot<0)return;
    auto &m=*st->mixed;const int slot=m.paramSlot;
    m.paramTrackValid=false;m.paramTrackX=NAN;m.paramTrackY=NAN;
    if(!m.paramTrackMode)return;
    calc_local::Point pt{};
    const unsigned mode=unsigned(m.paramTrackMode-1);
    auto evalFn=[st,slot](double x,double &y)->bool{return plotEvalAtX(st,slot,x,&y);};
    if(calc_local::find(st->plot_x_min,st->plot_x_max,mode,evalFn,pathStop,pt,64,&m.crossings)&&isfinite(pt.x)&&isfinite(pt.y)){
        m.paramTrackValid=true;m.paramTrackX=pt.x;m.paramTrackY=pt.y;
        plotJumpTraceToX(st,pt.x);
    }
}
static bool changeParameter(CalcState *st,int slot,graph_form::Parameter next){
    auto &p=st->mixed->local[slot];const auto old=p;
    p=next;
    if(sampleLocalPlot(st,slot)){updateParamTrack(st);return true;}
    p=old;setToast(st,UI_TR("Wait for plot","请等待绘图完成"));return false;
}
bool parameterKey(CalcState *st,uint32_t key,bool repeat){
    if(!st->mixed||st->mixed->paramSlot<0||st->popup!=POPUP_NONE)return false;
    auto &m=*st->mixed;const int s=m.paramSlot;
    if(st->mode==MODE_TABLE){
        // The normal table owns the shifted copy/grid actions, even when
        // it was opened from the parameter screen.
        if(st->shift&&(key==KEY_F5||key==KEY_F6))return false;
        if(key==KEY_F6||key==KEY_ON||key==KEY_PLOT||key==KEY_ENTER||(key==KEY_F5&&activePlotCount(st)<=2)){
            if(key==KEY_ENTER){
                const double x=tableX(st);
                if(!(x>=st->plot_x_min&&x<=st->plot_x_max)){
                    setToast(st,UI_TR("Parameter view is fixed","参数视窗固定"));
                    return true;
                }
                plotJumpTraceToX(st,x);
            }
            // Collapse the NUM excursion. Leaving parameter mode should
            // not reveal an extra historical copy of this same plot.
            graphEnter(st,calc_graph::Page::Plot);
            st->mode=MODE_PLOT;st->dirty_mask=CALC_DIRTY_FULL;return true;}
        if(key==KEY_HOME||key==KEY_APPS||key==KEY_SYMB){setToast(st,UI_TR("Keep or cancel parameter","请保留或取消参数"));return true;}
        return false;
    }
    if(st->mode!=MODE_PLOT){m.paramSlot=-1;return false;}
    st->dirty_mask=CALC_DIRTY_FULL;st->toast_until_ms=0;
    if(m.paramConfig){
        if(key==KEY_F6){m.paramConfig=0;return true;}
        if(key==KEY_ON||key==KEY_F1){m.paramRaw[0]=0;m.paramFresh=false;return true;}
        if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER||key==KEY_F5){
            if(!storeParameterField(st))return true;
            const int i=m.paramConfig;
            if(key==KEY_F5||(key==KEY_ENTER&&i==3)){
                auto p=m.local[s];
                if(!p.setRange(m.paramCandidate.min,m.paramCandidate.max,m.paramCandidate.step)){
                    setToast(st,UI_TR("Check range and step","检查范围及步长"));return true;
                }
                if(changeParameter(st,s,p))m.paramConfig=0;
            }else loadParameterField(st,key==KEY_UP?(i>1?i-1:1):(i<3?i+1:3));
            return true;
        }
        if(study::decimal(m.paramRaw,m.paramFresh,key)!=study::Error::None)setToast(st,UI_TR("Check number","检查数值"));
        return true;
    }
    if(key==KEY_LEFT||key==KEY_RIGHT){
        auto p=m.local[s];
        const int dir=(key==KEY_LEFT?-1:1);
        if(m.paramStepScale==1){
            if(p.advance(dir))changeParameter(st,s,p);
        }else{
            const double scale=(m.paramStepScale==0?0.1:10.0);
            const double cand=fmax(p.min,fmin(p.max,p.value+double(dir)*p.step*scale));
            if(isfinite(cand)&&cand!=p.value){p.value=cand;changeParameter(st,s,p);}
        }
    }else if(key==KEY_UP){
        if(m.paramStepScale<2)++m.paramStepScale;
    }else if(key==KEY_DOWN){
        if(m.paramStepScale>0)--m.paramStepScale;
    }else if(!repeat){
        if(key==KEY_ENTER){m.paramTrackMode=uint8_t((m.paramTrackMode+1)&3);updateParamTrack(st);}
        else if(key==KEY_F1){auto p=m.local[s];p.value=fmax(p.min,fmin(p.max,1.));changeParameter(st,s,p);}
        else if(key==KEY_F2||key==KEY_F4){m.paramCandidate=m.local[s];loadParameterField(st,key==KEY_F2?1:3);}
        else if(key==KEY_F3||key==KEY_NUM){enterTableMode(st);}
        else if(key==KEY_MATH){openPlotAnalysisPopup(st);}
        else if(key==KEY_F5){m.paramSlot=-1;}
        else if(key==KEY_ON||key==KEY_F6){
            m.paramTrackMode=0;m.paramTrackValid=false;
            if(!changeParameter(st,s,m.paramBackup))return true;st->trace_px=m.paramTracePx;st->anchor_px=m.paramAnchor;
            st->trace_exact_x=m.paramTraceX;st->plot_trace_mode=m.paramTraceMode;st->plot_trace_slope=m.paramTraceSlope;
            st->trace_needs_pick=m.paramTracePick;m.paramSlot=-1;
        }else if(key==KEY_HOME||key==KEY_APPS||key==KEY_SYMB){setToast(st,UI_TR("Keep or cancel parameter","请保留或取消参数"));}
    }
    st->shift=0;return true;
}
void handlePlotKey(CalcState *st, uint32_t key, bool is_repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if(st->shift&&traceCopyKey(key)&&(!st->mixed||st->mixed->trace==-1)&&!is_repeat){
        st->shift=0;executeTraceCopy(st,key);return;
    }
    if(!st->shift){
        if(key==KEY_F5&&!is_repeat&&st->dataOverlay&&st->dataOverlay->liveBook()&&st->dataOverlay->enabled){
            openBookFromGraph(st,DataReturnTarget::Plot);return;
        }
        if(key==KEY_F5&&!is_repeat&&(!st->mixed||st->mixed->trace==-1)&&plotTraceCopyAvailable(st)){executeTraceCopy(st,KEY_F3);return;}
        if((key==KEY_F1||key==KEY_F3||key==KEY_MATH)&&firstActivePlotSlot(st)<0&&!overlayActive(st))return;
        if(key==KEY_F2&&!is_repeat){openMixed(st,false,true);return;}
        if(key==KEY_F4&&!is_repeat){openMixed(st,true);return;}
        if(key==KEY_F1&&!is_repeat){
            if(!st->plot_trace_mode&&((st->mixed&&st->mixed->trace>=0&&!objectTraceLimit(st))||(!plotSlotEnabled(st,st->plot_trace_fn)&&!objectTraceLimit(st)))){
                if(!objectTraceChoose(st,1))setToast(st,UI_TR("No traceable object","无可追踪对象"));
            }else{st->plot_trace_mode=!st->plot_trace_mode;st->dirty_mask=CALC_DIRTY_FULL;}
            st->plot_trace_slope=false;return;
        }
        if(st->plot_trace_mode&&overlayActive(st)&&(key==KEY_UP||key==KEY_DOWN)){
            const int dir=key==KEY_UP?-1:1,i=st->plot_trace_fn;
            if(st->mixed&&st->mixed->trace==-1&&plotSlotEnabled(st,i)&&st->plot_data[i].is_implicit){
                const int branches=plotGetImplicitBranchCount(st,i,st->trace_px),b=st->plot_trace_branch+dir;
                if(b>=0&&b<branches){selectTrace(st,i,b);return;}
            }
            objectTraceChoose(st,dir);return;
        }
        if(st->mixed&&st->mixed->trace!=-1){
            auto &m=*st->mixed;
            if(st->plot_trace_mode&&(key==KEY_LEFT||key==KEY_RIGHT)){
                unsigned n=objectTraceLimit(st);if(n){
                    int i=int(m.point)+(key==KEY_LEFT?-1:1);
                    const auto next=uint16_t(i<0?0:i>=int(n)?n-1:i);
                    // Stable layer, viewport and legends: this changes only
                    // the readout and the small marker, never the curve.
                    const bool settled=!st->dirty_mask&&!st->toast_until_ms&&
                        !st->plot_motion&&!st->mixed_motion&&!st->plot_pending&&
                        !st->plot_compile_queue&&!st->reset_pending&&!st->engine.isBusy()&&
                        !m.overflowResult&&!st->plot_autofit_pending&&!st->plot_autocenter_pending;
                    if(next==m.point&&settled)return;
                    m.point=next;
                    st->dirty_mask=settled?(CALC_DIRTY_TRACE|CALC_DIRTY_TOP):CALC_DIRTY_FULL;
                    return;}
            }
            if(key==KEY_NUM){enterObjectTable(st);return;}
            if(key==KEY_F3||key==KEY_MATH){
                m.analysis=true;m.result=false;m.crossings.count=0;m.notice=calc_mixed::Status::None;m.analysisChoice=0;m.table=m.window=false;st->popup=POPUP_MIXED;st->dirty_mask=CALC_DIRTY_FULL;return;
            }
            if(key==KEY_F5){
                copyObjectPoint(st);return;
            }
        }
        if(key==KEY_F3||key==KEY_MATH){openPlotAnalysisPopup(st);return;}
        if(overlayActive(st)&&firstActivePlotSlot(st)<0&&(key==KEY_NUM||key==KEY_F5)){
            if(objectTraceChoose(st,1)&&key==KEY_NUM)enterObjectTable(st);
            return;
        }
    }
    bool shifted = (st->shift != 0) || (is_repeat && ll_vm_is_key_down(KEY_SHIFT) != 0U);
    if (st->shift != 0) {
        st->shift = 0;
    }

    if (shifted) {
        if (key == KEY_PLOT) { openPlotSetupPopup(st); return; }
        if (key == KEY_NUM)  { openNumSetupPopup(st); return; }
        if (key == KEY_SYMB) { openModesPopup(st); return; }
    }

    if (!shifted && !is_repeat && key == KEY_0) {
        jumpPlotX(st,0.0);
        return;
    }
    if (!shifted && !is_repeat && key == KEY_6) {
        openJumpXPopup(st);
        return;
    }
    if (!shifted && !is_repeat && key == KEY_9) {
        runPlotAnalysis(st, 8);
        return;
    }
    // Numeric 5 is distinct from F5, Shift keys, and MATH -> 5.
    if (!shifted && !is_repeat && key == KEY_5) {
        st->plot_trace_slope = !st->plot_trace_slope;
        if (!st->plot_trace_mode || st->toast_until_ms) {
            markTraceMode(st);
            st->plot_trace_mode = true;
            st->toast_until_ms = 0;
        } else st->dirty_mask |= CALC_DIRTY_TOP;
        // F5 changes between CopyXY and Line with the derivative mode.
        // Publish the action label in the same key frame as the new readout.
        st->dirty_mask |= CALC_DIRTY_SOFT;
        return;
    }

    /* Legacy physical trace shortcuts select the four native backends. */
    if (!shifted && (key == KEY_1 || key == KEY_2 || key == KEY_3 || key == KEY_4)) {
        int s = (key == KEY_1) ? 0 : ((key == KEY_2) ? 1 : ((key == KEY_3) ? 2 : 3));
        if (plotSlotEnabled(st, s)) {
            selectTrace(st, s, 0);
        } else {
            setToast(st,UI_TR("No curve on this key; SYMB","此键无启用曲线，请用 SYMB"));
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }

    switch (key) {
    case KEY_F1:
        markTraceMode(st);
        st->plot_trace_mode = !st->plot_trace_mode;
        st->plot_trace_slope = false;
        break;

    case KEY_F2:
    case KEY_PLUS:
        zoomPlot(st, 0.65, is_repeat);
        break;

    case KEY_F3:
    case KEY_SUBTRACTION:
        zoomPlot(st, 1.54, is_repeat);
        break;

    case KEY_F4:
        openPlotAnalysisPopup(st);
        break;

    case KEY_BACKSPACE:
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        st->plot_y_fitted = false;
        applySquareYRange(st, 0.0);
        st->trace_px = PLOT_W / 2;
        st->trace_needs_pick = false;
        st->trace_exact_x = NAN;
        st->plot_autocenter_pending = true;
        resamplePlot(st);
        break;

    case KEY_MATH:
        openPlotAnalysisPopup(st);
        break;

    case KEY_NUM:
        enterTableMode(st);
        break;

    case KEY_F5:
    case KEY_SYMB:
        openMixed(st);
        break;

    case KEY_PLOT:
        // Same view: no hidden alternate plot.
        break;

    case KEY_F6:
        if(graphBack(st))return;
        if(st->mixed&&st->mixed->plotFromSymb){
            st->mixed->plotFromSymb=false;st->mixed->scalarFromPlot=false;
            st->mode=MODE_SYMB;openMixed(st);return;
        }
        if(restorePlotHistory(st))return;
        returnToCalc(st);st->dirty_mask=CALC_DIRTY_FULL;
        break;

    case KEY_LEFT:
        if (shifted && (!st->mixed || st->mixed->trace == -1)) {
            const int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
            if (fn >= 0 && localPlot(st, fn) && plotRpnReady(st, fn)) {
                auto p = st->mixed->local[fn];
                if (p.advance(-1)) changeParameter(st, fn, p);
                break;
            }
        }
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_needs_pick = false;
            st->trace_px -= step;
            if (st->trace_px < 0) st->trace_px = 0;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, -1)) {
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            moveViewport(st,is_repeat);
        }
        break;

    case KEY_RIGHT:
        if (shifted && (!st->mixed || st->mixed->trace == -1)) {
            const int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
            if (fn >= 0 && localPlot(st, fn) && plotRpnReady(st, fn)) {
                auto p = st->mixed->local[fn];
                if (p.advance(1)) changeParameter(st, fn, p);
                break;
            }
        }
        if (st->plot_trace_mode) {
            int step = shifted ? 10 : 1;
            st->trace_needs_pick = false;
            st->trace_px += step;
            if (st->trace_px >= PLOT_W) st->trace_px = PLOT_W - 1;
            st->dirty_mask |= CALC_DIRTY_TRACE;
        } else if (panAxis(st, st->plot_x_min, st->plot_x_max, 1)) {
            st->trace_needs_pick = false;
            st->trace_exact_x = NAN;
            moveViewport(st,is_repeat);
        }
        break;

    case KEY_UP:
    case KEY_DOWN: {
        int dir = (key == KEY_UP) ? -1 : 1;
        int cur = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
        if (!shifted && st->plot_trace_mode && cur >= 0) {
            const int branches = st->plot_data[cur].is_implicit
                                 ? plotGetImplicitBranchCount(st, cur, st->trace_px) : 0;
            if (branches > 1) {
                int b = (st->plot_trace_branch % branches + branches) % branches;
                if (b + dir >= 0 && b + dir < branches) {
                    selectTrace(st, cur, b + dir);
                    break;
                }
            }
            if (branches > 1 || activePlotCount(st) > 1) {
                // The order is f1 top→bottom, f2 top→bottom, ... . In
                // reverse, enter the previous curve at its LAST branch;
                // otherwise Up then Down does not recover the same point.
                int next = nextActivePlotSlot(st, cur, dir);
                if (next >= 0) {
                    int count = dir < 0 && st->plot_data[next].is_implicit
                              ? (next == cur ? branches : plotGetImplicitBranchCount(st, next, st->trace_px))
                              : 0;
                    selectTrace(st, next, count > 1 ? count - 1 : 0);
                    break;
                }
            }
        }
        if (!panAxis(st, st->plot_y_min, st->plot_y_max, key == KEY_UP ? 1 : -1, CALC_PLOT_IMPL_H)) break;
        if(overlayActive(st)){moveViewport(st,is_repeat);break;}
        if (anyPlotImplicit(st)) {
            resamplePlot(st);
            break;
        }
        st->dirty_mask = CALC_DIRTY_FULL;
        break;
    }

    default:
        if (shifted) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
        break;
    }
}


} // namespace calc_internal
