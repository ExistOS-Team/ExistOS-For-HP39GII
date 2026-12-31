// The workbench owns transactions from its visible selection to the
// Calc draft, model clipboard, Data sheet or CAS worker. Nothing here
// is brought into the Calc drawing or everyday dispatch translation unit.
#include "CalcInternal.h"
#include "FormulaArchive.h"
#include "CalcResponseBridge.h"
#include "../workbench/DeskPaint.h"
namespace calc_internal {
// Adapters between typed workspaces and the Calc clipboard, CAS worker and draft.
const char *lastCard(const CalcState *st) {
    if (!st->hist_count) return "";
    const auto &h=st->hist[st->hist_count-1];
    return h.displayError() ? "" : h.visibleResult(st->live_matrix);
}

// Copy is all-or-nothing. A rejected source must not discard the prior
// clipboard, consume a saved slot or evaluate the text along the way.
__attribute__((noinline)) void copyUiValue(CalcState *st,const char *src,const char *ok) {
    if (!src || !*src) setToast(st,UI_TR("Nothing to copy","没有可复制的内容"));
    else if (strlen(src)>=sizeof(st->clipboard)) setToast(st,UI_TR("Copy too long","内容太长，无法复制"));
    else {
        strcpy(st->clipboard,src);
        setToast(st,ok);
    }
}

// Keep infrequent transfer paths out of the already profiled UI hot pages.
static __attribute__((noinline)) bool deskTransfer(CalcState *st,uint32_t key) {
    using namespace study;
    Desk &d=st->desk;
    // A shifted transfer must not accept/change a pending picker choice.
    if(d.pickerOpen()&&key!=KEY_ON&&key!=KEY_F6)return true;
    if(d.page==Solver&&d.sheet.importingLines())return key!=KEY_F6&&key!=KEY_ON;
    if(d.page==Probability&&d.stats.inference)return false;
    // Physical component/model parameter forms use the same numeric import
    // contract as unit and solver fields. Only explicit successful input
    // changes the focused draft (and invalidates a cached impedance).
    if(auto field=engineeringField(d)) {
        if(key==KEY_F1||key==KEY_F2)return true;
        if(key==KEY_F5||key==KEY_LEFTBRACKET){copyUiValue(st,*field,UI_TR("Copied field","已复制输入栏"));return true;}
        if(key==KEY_F3||key==KEY_RIGHTBRACKET||key==KEY_F4){
            const auto result=transfer::field(key==KEY_F4?lastCard(st):st->clipboard,*field);
            if(result>=transfer::Read::ExactText)engineeringFieldChanged(d);
            setToast(st,transfer::feedback(result,ui_language_zh));return true;
        }
        return false;
    }
    if(d.page==Systems) {
        auto &v=*d.sheet.engineering.system;
        using transfer::Read;
        if(v.view==analysis::Coefficients) {
            if(v.linked()&&(key==KEY_BACKSPACE||key==KEY_RIGHTBRACKET||key==KEY_F4)) {
                setToast(st,UI_TR("Derived model: edit physical parameters","计算模型，请编辑原参数"));
                return true;
            }
            if(key==KEY_BACKSPACE) {
                setToast(st,v.undoImport()?UI_TR("Previous draft restored","已恢复旧参数"):UI_TR("No import to undo","没有可撤销的导入"));
                return true;
            }
            if(key==KEY_LEFTBRACKET) {
                transfer::Clip out;
                if(!v.exportRow(out))setToast(st,UI_TR("Invalid row; kept clipboard","系数无效，保留剪贴板"));
                else copyUiValue(st,out,v.linked()?UI_TR("Copied derived coefficient list","已复制计算系数列表"):UI_TR("Copied descending coefficient list","已复制降幂系数列表"));
                return true;
            }
            if(key==KEY_RIGHTBRACKET||key==KEY_F4) {
                const auto r=v.importRow(key==KEY_F4?lastCard(st):st->clipboard);
                if(r==Read::Empty)setToast(st,UI_TR("Nothing to import","没有可导入的数值"));
                else if(r==Read::Invalid)setToast(st,UI_TR("Need valid list/model; D first","需有效列表或模型，先导入分母"));
                else if(r==Read::Approx)setToast(st,key==KEY_F4?UI_TR("Last result: approximate; SH+BS undo","最近结果：近似，SH+BS撤销"):UI_TR("Clipboard: approximate; SH+BS undo","剪贴板：近似，SH+BS撤销"));
                else setToast(st,key==KEY_F4?UI_TR("Last result imported; SH+BS undo","已导入最近结果，SH+BS撤销"):UI_TR("Clipboard imported; SH+BS undo","已导入剪贴板，SH+BS撤销"));
                return true;
            }
            return false;
        }
        if(v.view==analysis::Result&&key==KEY_F4) {
            if(!v.startQuery())setToast(st,UI_TR("Need a valid plot range","需要有效图形范围"));
            return true;
        }
        if(v.view==analysis::Query) {
            if(key==KEY_RIGHTBRACKET||key==KEY_F4) {
                auto r=v.importQuery(key==KEY_F4?lastCard(st):st->clipboard);
                if(r==Read::Invalid)setToast(st,UI_TR("Need a number in plot range","需要图形范围内的数值"));
                else if(r==Read::Empty)setToast(st,UI_TR("Nothing to import","没有可导入的数值"));
                else if(r==Read::Approx)setToast(st,key==KEY_F4?UI_TR("Last result: approximate","最近结果：近似"):UI_TR("Clipboard: approximate","剪贴板：近似"));
                else setToast(st,key==KEY_F4?UI_TR("Last result imported","已导入最近结果"):UI_TR("Clipboard imported","已导入剪贴板"));
                return true;
            }
            return false;
        }
        return false;
    }
    if (key==KEY_LEFTBRACKET && (d.page==Units || d.page==Constants)) key=KEY_F5;
    if (d.page==Constants) {
        if (key==KEY_RIGHTBRACKET) {setToast(st,UI_TR("Paste in Calc or a numeric field","请在计算页或数值栏粘贴"));return true;}
        if (key==KEY_F3) { d.constant=0; return true; }
        if (key==KEY_F4 || key==KEY_F5) {
            const Constant &item=constants[d.constant];
            const bool wantUnit=(key==KEY_F5) && d.const_units;
            char buf[64];
            if (!formatConstant(item,false,wantUnit,buf,sizeof(buf))) {
                d.error=Error::Full; return true;
            }
            if (*buf=='-' || strchr(buf,'_')) snprintf(st->clipboard,sizeof(st->clipboard),"(%s)",buf);
            else strcpy(st->clipboard,buf);
            setToast(st,wantUnit ? (item.giacUnit ? UI_TR("Copied with Giac unit","已复制 Giac 单位值")
                                                  : UI_TR("Copied decimal (no Giac unit)","已复制小数，无 Giac 单位"))
                                 : UI_TR("Copied decimal without units","已复制小数，不含单位"));
            return true;
        }
    }
    if (d.page==Units && (key==KEY_F1 || key==KEY_F2)) {
        if(d.q.group==15) {
            setToast(st,UI_TR("Temp delta: copy decimal only","温差仅支持复制数值"));
            return true;
        }
        const Measure &m=families[d.q.group].units[d.q.focus ? d.q.dst : d.q.src];
        if (!m.giacUnit) {
            setToast(st,UI_TR("No Giac unit","没有对应的 Giac 单位"));
            return true;
        }
        if (key==KEY_F1) {
            const auto result=handoffStudyText(st,m.giacUnit,0,false,true);
            if(result!=Error::None&&result!=Error::RestoreNoRoom)d.error=result;
            return true;
        }
        char val[32], buf[48];
        if (d.q.focus==0) {
            d.error=d.q.sourceText(val);
            if(d.error!=Error::None)return true;
            double x;
            d.error=quantityInput(d.q.group,d.q.src,val,x);
            if(d.error!=Error::None)return true;
        } else {
            d.error=d.q.answer(val);
            if (d.error!=Error::None) return true;
        }
        if (!formatQuantity(val,m,true,buf,sizeof(buf))) {
            d.error=Error::Full; return true;
        }
        const auto result=handoffStudyText(st,buf);
        if(result!=Error::None&&result!=Error::RestoreNoRoom)d.error=result;
        return true;
    }
    if (key==KEY_F5 && d.page==Units) {
        char buf[32];
        d.error=d.q.answer(buf);
        if (d.error!=Error::None) return true;
        if (*buf=='-') snprintf(st->clipboard,sizeof(st->clipboard),"(%s)",buf);
        else strcpy(st->clipboard,buf);
        setToast(st,UI_TR("Copied decimal without units","已复制小数，不含单位"));
        return true;
    }
    if (key==KEY_LEFTBRACKET) {
        const char *field=nullptr;
        if (d.page==Solver && !d.sheet.display)
            field=d.sheet.editingExpr()?d.sheet.expression():d.sheet.number();
        else if (d.page==Probability && !d.stats.result)
            field=d.stats.field(d.stats.focus);
        else return false;
        copyUiValue(st,field,UI_TR("Copied field. Shift + ) to paste","已复制输入栏，SH+) 粘贴"));
        return true;
    }
    if (key!=KEY_F3 && key!=KEY_RIGHTBRACKET && key!=KEY_F4) return false;
    const char *src=key==KEY_F4 ? lastCard(st) : st->clipboard;
    using transfer::Read;
    Read r;
    if (d.page==Units) {
        char trial[sizeof(d.q.raw)];
        r=transfer::field(src,trial);
        if(r>=Read::ExactText) {
            double x;
            d.error=quantityInput(d.q.group,d.q.src,trial,x);
            if(d.error!=Error::None)return true;
            strcpy(d.q.raw,trial);d.q.focus=0;d.q.fresh=true;d.q.clearAnchor();d.q.reverseEdit=false;
        }
    } else if (d.page==Solver && !d.sheet.display) {
        auto &s=d.sheet;
        if(s.mode==Mode::Lines&&src&&(*src=='['||!strncmp(src,"matrix",6))) {
            new(&s.lineImport) study::LineDraft{};
            if(!s.lineImport.fromText(src,key==KEY_F4?10:11)) {
                setToast(st,UI_TR("Need a real augmented matrix; kept draft","需实数矩阵 [A|b]，保留草稿"));return true;
            }
            if(s.lineSource)s.cursor=3; // confirm replacement of actual work
            else {
                memcpy(s.system,s.lineImport.system,sizeof(s.system));s.dim=s.lineImport.dim;s.lineSource=s.lineImport.source;
                s.edit();s.move(0);
                setToast(st,s.lineSource&64?UI_TR("Imported approximate fields","已导入近似值"):UI_TR("Matrix copied; source unchanged","已复制矩阵，原值不变"));
            }
            return true;
        }
        if (s.editingExpr()) {
            if (key==KEY_F4) return false; // keep symbolic Copy CAS
            s.why=Issue::OK;
            s.fromDraft(src);
            return true;
        }
        r=transfer::field(src,s.number());
        if (r>=Read::ExactText) { s.move(s.field);s.why=Issue::OK;if(s.mode==Mode::Lines)s.lineSource|=128; }
    } else if (d.page==Probability && !d.stats.result && !d.stats.inference) {
        auto &f=d.stats;
        r=transfer::field(src,f.field(f.focus));
        if (r>=Read::ExactText) { f.fresh=true;f.why=chance::Status::OK; }
    } else return false;
    setToast(st,transfer::feedback(r,ui_language_zh));
    return true;
}
// A partial menu frame is valid only for a focus movement in the same sheet.
static int studioMenuSelection(const study::Desk &d) {
    if(d.pickerOpen()||d.tabs.focused)return -1;
    if(d.page==study::Engineering)return d.sheet.engineering.menu;
    if(d.page==study::Systems && d.sheet.engineering.system &&
       d.sheet.engineering.system->view==study::analysis::Menu)return d.sheet.engineering.system->menu;
    return -1;
}
// Only the actual Solver import/export owns the ~665-byte mailbox copy.
// Keeping it out of deskKey prevents unrelated control plots, probability,
// unit and formula pages from reserving this stack on every keypress.
static __attribute__((noinline)) bool deskLineTransfer(CalcState *st,bool write) {
    auto &e=st->desk.sheet;GridBox request;
    if(!request){setToast(st,UI_TR("Out of memory","内存不足"));if(write)e.cursor=1;return false;}
    request->cmd=write?GRID_SAVE:GRID_READ;request->matrix=true;request->slot=e.pick;
    if(write){
        request->rows=e.dim;request->cols=e.dim+1;
        for(unsigned i=0;i<request->rows;++i)for(unsigned j=0;j<request->cols;++j) {
            double numeric;
            if(!study::parseDecimal(e.at(i,j),numeric)){setToast(st,UI_TR("Fill every coefficient","请填写所有系数"));e.cursor=1;return false;}
            strcpy(request->cell(i,j),e.at(i,j));
        }
    }
    if(st->engine.beginGrid(*request,st->deg_mode)){
        e.cursor=2;if(write)e.writing=true;
    } else {
        if(write)e.cursor=1;
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));
    }
    return true;
}
void deskKey(CalcState *st,uint32_t key,bool repeat) {
    const bool shifted=st->shift!=0;
    // Form damage is valid only against a settled form or a previously
    // queued form mask, never an unrelated menu/trace cursor transaction.
    const bool formPending=st->dirty_mask==CALC_DIRTY_POPUP&&st->form_damage;
    const study::FormDamage::Bits priorDamage=formPending?st->form_damage:0;
    const auto beforeForm=(!shifted&&!st->toast_until_ms&&(!st->dirty_mask||formPending))?
        study::FormDamage::capture(st->desk):study::FormDamage::Stamp{};
    st->form_damage=0;
    // Root-tab eligibility has already been matched to the drawn header.
    const auto menuPage=st->desk.page;
    const bool wasDataPicker=menuPage==study::Probability&&st->desk.stats.inference&&st->desk.sheet.inference.picking;
    const bool nav=key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_F1||key==KEY_F2;
    const int menuNow=nav&&!shifted&&!st->toast_until_ms&&st->desk.error==study::Error::None&&
        !(st->dirty_mask&~CALC_DIRTY_POPUP)?studioMenuSelection(st->desk):-1;
    const int menuBefore=st->dirty_mask==CALC_DIRTY_POPUP?st->old_focus:menuNow;
    // Same settled system plot only. A pending full frame, toast, modifier,
    // language change, or any other key path invalidates this delta.
    auto *analysis=st->desk.page==study::Systems?st->desk.sheet.engineering.system:nullptr;
    const bool cursorKey=key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN||
                         (analysis&&analysis->mode==study::analysis::Locus&&key==KEY_MATH);
    const unsigned prior=analysis?(st->dirty_mask==CALC_DIRTY_POPUP?st->old_focus:analysis->cursorCode()):0;
    const bool analysisMove=!shifted&&!st->toast_until_ms&&analysis&&cursorKey&&
        st->desk.error==study::Error::None&&!(st->dirty_mask&~CALC_DIRTY_POPUP)&&
        analysis->overlayMatches(prior,ui_language_zh);
    const bool rlcPage=menuPage==study::EngineeringForm&&st->desk.sheet.engineering.rlcSweep();
    const unsigned rlcPrior=rlcPage?(st->dirty_mask==CALC_DIRTY_POPUP?st->old_focus:st->desk.sheet.engineering.formFocus):0;
    const bool rlcMove=rlcPage&&!shifted&&!st->toast_until_ms&&(cursorKey||key==KEY_F3)&&
        st->desk.error==study::Error::None&&!(st->dirty_mask&~CALC_DIRTY_POPUP)&&
        st->desk.sheet.engineering.sweepOverlayMatches(rlcPrior,ui_language_zh);
    st->shift=0;
    st->toast_until_ms=0;
    st->dirty_mask=CALC_DIRTY_FULL;
    if (shifted && st->desk.page==study::Constants) {
        if (key==KEY_UP) key=KEY_LEFT;
        else if (key==KEY_DOWN) key=KEY_RIGHT;
    }
    if (analysis&&!repeat) {
        using namespace study::analysis;
        if(shifted&&analysis->sweepAvailable()&&(key==KEY_F1||key==KEY_F2)){
            using response_bridge::Status;
            const auto mode=analysis->mode;const bool csv=key==KEY_F2;
            if(!csv&&!ensureBook(st))return;
            char name[13];const auto stop=[](){return ll_vm_is_key_down(KEY_ON)!=0;};
            const auto result=csv?response_bridge::toCsv(*analysis,name,stop):response_bridge::toBook(*analysis,*st->book,stop);
            if(result==Status::OK){
                if(csv){char msg[42];snprintf(msg,sizeof(msg),UI_TR("Saved %s","已保存 %s"),name);setToast(st,msg);}
                else{
                    // Preserve the open Systems workspace or leave it in place. A parked
                    // Data modal is never replaced merely to navigate after a handoff.
                    if(st->activeWork==4&&!st->scene[0]&&stashWork(st)){
                        returnToCalc(st);if(showBook(st,DataReturnTarget::Desktop))st->activeWork=1;
                    }
                    setToast(st,mode==Step?UI_TR("Data: A=t(s) B=y","数据 A=t(s) B=y"):mode==Nyquist?
                        UI_TR("Data: A=rad/s B=Re C=Im","数据 A=rad/s B=Re C=Im"):
                        UI_TR("Data: A=rad/s B=dB C=deg","数据 A=rad/s B=dB C=deg"));
                }
            }else setToast(st,result==Status::Occupied?UI_TR("Need empty Data; try CSV","数据表非空，可另存 CSV"):
                result==Status::SlotsFull?UI_TR("All 9 file slots occupied","9 个文件位均已占用"):
                result==Status::Stopped?UI_TR("Stopped; source kept","已停止，保留原值"):
                result==Status::Memory?UI_TR("No RAM; data unchanged","内存不足，数据未改"):
                result==Status::Io?UI_TR("Write not confirmed","写入未确认"):UI_TR("Outside numeric range","超出数值范围"));
            return;
        }
        if(analysis->view==CoefficientImport) {
            if(!shifted&&(key==KEY_1||key==KEY_2||key==KEY_F5||key==KEY_ENTER)){
                const bool last=key==KEY_2||((key==KEY_F5||key==KEY_ENTER)&&analysis->field!=0);
                analysis->view=Coefficients;
                deskTransfer(st,last?KEY_F4:KEY_RIGHTBRACKET);refreshIndicators(st,false);return;
            }
            if(shifted&&key!=KEY_F6&&key!=KEY_ON&&key!=KEY_APPS){refreshIndicators(st,false);return;}
        }else if(!shifted&&analysis->view==Coefficients&&key==KEY_F2){
            deskTransfer(st,KEY_LEFTBRACKET);refreshIndicators(st,false);return;
        }
    }
    if (shifted && !repeat) {
        st->desk.error=study::Error::None;
        if (deskTransfer(st,key)) {refreshIndicators(st,false);return;}
    }
    // Result sheets already have a Copy soft action. Alias it only while
    // displaying a result, not when that key means editing or clearing.
    if (shifted && !repeat && key==KEY_LEFTBRACKET &&
        ((st->desk.page==study::Solver && st->desk.sheet.display) ||
         (st->desk.page==study::Probability && st->desk.stats.result) ||
         (st->desk.page==study::Algebra))) key=KEY_F4;
    if(menuPage==study::Solver&&st->linearDraft&&
       (key==KEY_F6||key==KEY_ON||key==KEY_APPS))st->desk.sheet.snapshot(*st->linearDraft);
    auto action=study::handle(st->desk,key,repeat);
    if(menuPage!=study::Solver&&st->desk.page==study::Solver) {
        if(st->linearDraft)st->desk.sheet.restore(*st->linearDraft);
        else if(ensureLineDraft(st))st->desk.sheet.snapshot(*st->linearDraft);
    }
    if(menuNow>=0&&action==study::Wait&&st->desk.page==menuPage&&
              st->desk.error==study::Error::None&&studioMenuSelection(st->desk)>=0) {
        st->old_focus=menuBefore;
        st->dirty_mask=menuBefore==studioMenuSelection(st->desk)?0:CALC_DIRTY_POPUP;
    } else if(analysisMove&&action==study::Wait&&st->desk.page==study::Systems&&
              st->desk.error==study::Error::None&&analysis->overlayMatches(prior,ui_language_zh)) {
        st->old_focus=prior;
        st->dirty_mask=prior==analysis->cursorCode()?0:CALC_DIRTY_POPUP;
    }
    else if(rlcMove&&action==study::Wait&&st->desk.page==study::EngineeringForm&&
              st->desk.error==study::Error::None&&st->desk.sheet.engineering.sweepOverlayMatches(rlcPrior,ui_language_zh)) {
        st->old_focus=rlcPrior;
        st->dirty_mask=rlcPrior==st->desk.sheet.engineering.formFocus?0:CALC_DIRTY_POPUP;
    }
    if (action==study::Adjust) {
        const auto previous=st->desk.sheet.mode;
        if(previous==study::Mode::Lines&&st->linearDraft&&key==KEY_F1&&!st->desk.sheet.display)
            st->desk.sheet.snapshot(*st->linearDraft);
        const bool exactRequest=!shifted&&key==KEY_F4&&!st->desk.sheet.display&&!st->desk.sheet.importingLines();
        action=study::solverKey(st->desk,key,shifted,st->editor.buf,
                                 [](){return ll_vm_is_key_down(KEY_ON)!=0;});
        if(exactRequest&&action==study::ToClipboard) {
            char expression[CALC_EXPR_MAX];strcpy(expression,st->desk.result);
            returnToCalc(st);startEval(st,expression,false);return;
        }
        if(!st->linearDraft) {
            void *p=malloc(sizeof(study::SolverDraft));
            if(!p){
                st->desk.sheet.mode=previous;st->desk.sheet.move(0);
                setToast(st,UI_TR("No RAM for equation draft","方程草稿内存不足"));
                action=study::Wait;
            } else {
                st->linearDraft=new(p) study::SolverDraft{};
                formula_archive::load(st->linearDraft->formula.favorites);
                st->desk.sheet.snapshot(*st->linearDraft);
            }
        }
    }
    if(action==study::LineWrite||action==study::LineRead){
        if(!deskLineTransfer(st,action==study::LineWrite))return;
        action=study::Wait;
    }
    if (action==study::PlotLaw) {
        auto &d=st->desk;
        if(d.stats.inference&&d.sheet.inference.picking&&key==KEY_F5){
            auto &m=d.sheet.inference;
            if(!ensureBook(st)||st->book->loadBlocked||st->book->dirty)m.why=chance::Status::Input;
            else {m.previewAvailability(st->book);if(!m.selectionReady())m.why=chance::Status::Input;
                else if(!m.sampleReady())m.why=chance::Status::Df;
                else m.importFrom(*st->book,[](){return ll_vm_is_key_down(KEY_ON)!=0;});}
            action=study::Wait;
        }else action=study::chanceKey(st->desk,key,shifted,[](){return ll_vm_is_key_down(KEY_ON)!=0;});
    }
    // A source picker may be the first request for Data in this session.
    // Load once on its key transition (not from draw), never commit a draft.
    if(!wasDataPicker&&st->desk.page==study::Probability&&st->desk.stats.inference&&st->desk.sheet.inference.picking){
        ensureBook(st);st->desk.sheet.inference.previewAvailability(st->book);st->dirty_mask=CALC_DIRTY_FULL;
    }
    if (action==study::AlgebraTap)
        action=study::algebraKey(st->desk,key,shifted);
    if(action==study::FormulaSave){
        auto &e=st->desk.sheet;auto &f=*e.formula;
        const bool saved=formula_archive::save(f.favorites,e.pick,f.raw);
        f.focus=3;
        setToast(st,saved?UI_TR("Favorite saved","收藏已保存"):UI_TR("Favorite not confirmed; storage protected","收藏未确认，保护原文件"));
        return;
    }
    if(action==study::OdeData){
        const auto &f=st->desk.sheet.formula->extra;
        if(!ensureBook(st))return;
        if(!f.phaseOK||!st->book->importODE(f.samples,f.rows)){
            setToast(st,UI_TR("Need an empty table; samples kept","需要空数据表，样点保留"));return;
        }
        // Preserve the source Solver table in its normal desktop pocket.
        // Never replace a parked Data modal (possibly a list draft).
        bool opened=false;
        if(st->activeWork==2&&!st->scene[0]&&stashWork(st)){
            returnToCalc(st);
            if(showBook(st,DataReturnTarget::Desktop)){st->activeWork=1;opened=true;}
        }
        setToast(st,opened?UI_TR("A=x B=y C=y'; save: F4,1","A=x B=y C=y'；F4,1保存"):
                           UI_TR("APPS 4: Data A=x B=y C=y'","APPS 4数据 A=x B=y C=y'"));
        return;
    }
    if(action==study::OdeGraph){
        const auto &f=st->desk.sheet.formula->extra;
        bool phase=st->desk.odePhase;showSolverODEPlot(st,f.samples[phase?1:0],f.samples[phase?2:1],f.rows,phase);
        return;
    }
    if(action==study::Wait&&!st->toast_until_ms&&beforeForm.kind!=study::FormDamage::None){
        study::FormDamage::Bits changed=0;
        if(study::FormDamage::compare(beforeForm,study::FormDamage::capture(st->desk),key,changed)){
            st->form_damage=priorDamage|changed;
            st->dirty_mask=st->form_damage?CALC_DIRTY_POPUP:0;
        }
    }
    if(action==study::ClockUse){
        study::clock_divider::Result r{};
        if(!study::clockResult(st->desk,r)){st->desk.error=study::Error::Range;return;}
        char value[44];
        if(st->desk.reg.pad==study::Pad::Timer)
            snprintf(value,sizeof(value),"[%lu,%lu]",(unsigned long)(r.ticks-1),(unsigned long)r.high);
        else snprintf(value,sizeof(value),"%lu",(unsigned long)r.ticks);
        const auto result=handoffStudyText(st,value);
        if(result!=study::Error::None&&result!=study::Error::RestoreNoRoom)st->desk.error=result;
        return;
    }
    if (action==study::Paste) {
        const bool complexOperand=st->desk.page==study::Algebra&&!st->desk.sheet.cpx.output&&
                                  strchr(st->desk.result,'i');
        const auto result=handoffStudyText(st,st->desk.result,st->desk.back,complexOperand);
        if(result!=study::Error::None&&result!=study::Error::RestoreNoRoom)st->desk.error=result;
    } else if (action==study::ToClipboard) {
        static_assert(sizeof(st->clipboard)>=sizeof(st->desk.result),"Clipboard capacity");
        strcpy(st->clipboard,st->desk.result);
        setToast(st,UI_TR("Copied. Calc: Shift + ) to paste","已复制，Calc 中按 SH+) 粘贴"));
    } else if (action==study::Leave) {
        if(st->desk.contextInspect){closePopup(st);st->dirty_mask=CALC_DIRTY_FULL;}
        else if(st->desk.fromDesktop&&key==KEY_F6){
            // Keep the live workspace so an ordinary revisit restores its inputs.
            
            finishCalcExit(st,CALC_EXIT_HOME);
            return;
        } else returnToCalc(st);
    }
    else if (action==study::Matrix || action==study::List) {
        // Grid and Desk share the modal mailbox. Do not read Desk after this call.
        const auto ret=st->desk.returnsToDesktop()?DataReturnTarget::Desktop:DataReturnTarget::Calc;
        if (action==study::List) showBook(st,ret);
        else openGrid(st,true,GridRole::SlotEditor,ret);
    }
    refreshIndicators(st,false);
}

// Only reached from a stable slot catalog. Keep all reads and writes in
// the original worker and all dirty-cell / confirmation paths in gridKey.

} // namespace calc_internal
