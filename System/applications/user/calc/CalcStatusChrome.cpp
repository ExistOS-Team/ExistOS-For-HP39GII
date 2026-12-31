#include "CalcInternal.h"
#include "CalcPaintInternal.h"
#include "CalcEquation.h"
#include "../workbench/InputAssist.h"
#include "CalcEditorActions.h"
#include "CalcNaturalTokens.h"
#include "CalcLinearMath.h"
#include "CalcHistoryCodec.h"
#include "CalcResultRows.h"
#include "CalcOptional.h"
#include "CalcConstantTokens.h"
#include "CalcDirectoryCard.h"
#include "CalcPickerUi.h"
#include "../../../graphics/UIAngleLabel.h"

namespace calc_internal {

const uint8_t kModeGroupStart[4]={MODE_ANGLE,MODE_INPUT,MODE_LANGUAGE,MODE_ROWS};
int modeGroup(int selected) {
    return selected < MODE_INPUT ? 0 : selected < MODE_LANGUAGE ? 1 : 2;
}
const char *modeGroupName(int group) {
    return group == 0 ? UI_TR("Calc","计算") :
           group == 1 ? UI_TR("Input","输入") : UI_TR("System","系统");
}
const char *varKindName(unsigned kind) {
    static const char *const en[]={"All","Numbers","Functions","Expressions","Lists","Matrices"};
    static const char *const zh[]={UI_UTF8_MARK "全部",UI_UTF8_MARK "数值",UI_UTF8_MARK "函数",UI_UTF8_MARK "表达式",UI_UTF8_MARK "列表",UI_UTF8_MARK "矩阵"};
    return (ui_language_zh?zh:en)[kind<VAR_KIND_COUNT?kind:VAR_ALL];
}
// Calc/2D mode headers and softkeys. Displays the actions which the workspace actually accepts.
void drawCurveSwatch(UI_Display *disp, int x, int y, int slot, bool enabled) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (enabled) {
        disp->draw_rect(x, y, 6, 6, UI_COL_INK, kPlotCurveCol[slot]);
    } else {
        disp->draw_rect(x, y, 6, 6, UI_COL_BORDER, UI_COL_WHITE);
    }
}

static int drawTopPill(UI_Display *disp, int x, int max_x, const char *text,
                       bool strong) {
    const bool mixed=text[0]==UI_UTF8_MARK[0];
    const int size=mixed ? 12 : 8;
    int tw = disp->measure_text_px(text, size);
    int pw = tw + 4;
    if (x + pw > max_x) return x;
    if (!strong)
        disp->draw_text_raw(x+2,mixed ? 0 : 3,size,UI_COL_SECONDARY,-1,text);
    else if (mixed) {
        disp->draw_round_rect(x,0,pw,13,UI_COL_INK,UI_COL_WHITE);
        disp->draw_text_raw(x+2,0,12,UI_COL_INK,-1,text);
    } else UI_Chrome::topBadge(disp,x,pw,text);
    return x + pw + 2;
}

int drawEditStatus(UI_Display *disp,const CalcState *st,int x,int end) {
    const bool wide=end-x>=94 && !st->alpha;
    if (st->copy_hint)
        return drawTopPill(disp,x,end,wide ? UI_TR("Range copied","已复制选区") : UI_TR("Copied","已复制"),true);
    if (st->editor.wrap)
        return drawTopPill(disp,x,end,UI_TR("Wrap","选区"),true);
    if (st->natural && st->natural->deleteStart>=0 && !st->popup && st->hist_focus<0)
        return drawTopPill(disp,x,end,wide ? UI_TR("BS: delete term","再按删除") : UI_TR("BS again","再按删除"),true);
    if (!st->shift) {
        if (st->natural && st->natural->hint[0] && !st->alpha && !st->popup && st->hist_focus<0)
            return drawTopPill(disp,x,end,st->natural->hint,false);
        if (st->guide_mode==1 && st->guide_hint && !st->alpha && !st->popup &&
            st->hist_focus<0 && end>=x+40) {
            char label[16];
            if (guide::caption(st->guide_hint,label,unsigned(end-x-4)/6))
                return drawTopPill(disp,x,end,label,false);
        }
        if (st->quick_alpha && !st->alpha && !st->popup && st->hist_focus<0)
            return drawTopPill(disp,x,end,"A:1x",false);
        return x;
    }
    return x;
}

// The right cluster is strictly the device clock, voltage and physical
// modifiers. CAS work and app-storage diagnostics belong to the left.
static void statusBatteryText(char (&out)[16],uint32_t dv){
    if(!dv)strcpy(out,"USB");
    else snprintf(out,sizeof(out),"%lu.%luV",(unsigned long)(dv/10U),(unsigned long)(dv%10U));
}
bool drawClockDelta(UI_Display *d,uint32_t oldhm,uint32_t olddv,
                    uint32_t hm,uint32_t dv,bool workbench) {
    char oldtime[7],time[7],oldbat[16],bat[16];
    const int len=UIClockMinuteText(time,hm);
    if(UIClockMinuteText(oldtime,oldhm)!=len)return false;
    statusBatteryText(oldbat,workbench&&olddv>99?0:olddv);
    statusBatteryText(bat,workbench&&dv>99?0:dv);
    const int blen=int(strlen(bat));
    if(int(strlen(oldbat))!=blen)return false;
    const int tx=UI_Chrome::right-6*len,bx=tx-6-6*blen;
    d->resetClip();
    auto cells=[&](const char *before,const char *after,int n,int x,int fg){
        // Group consecutive changed cells, but never send the untouched
        // gap between unrelated battery/time changes.
        for(int i=0;i<n;){
            if(before[i]==after[i]){++i;continue;}
            d->beginFrame();
            do{
                d->draw_char_ascii(x+6*i,3,after[i],8,fg,UI_COL_WHITE);
                ++i;
            }while(i<n&&before[i]!=after[i]);
            d->endFrame();
        }
    };
    cells(oldbat,bat,blen,bx,UI_COL_SECONDARY);
    cells(oldtime,time,len,tx,UI_COL_INK);
    return true;
}
static int calcSystemStatus(UI_Display *d,const CalcState *st,bool core=false) {
    char hm[7],bat[16];
    int rx=UI_Chrome::right;
    // The Calc workspace reserves angle/number and worker context first.
    // Physical modifiers temporarily replace optional electrical/clock text,
    // rather than compressing Han labels or shifting the A/B capsule.
    if(!core || (!st->alpha && !st->shift)) {
        rx-=6*UIClockMinuteText(hm,st->last_hm);
        d->draw_text_raw(rx,3,8,UI_COL_INK,-1,hm);
        statusBatteryText(bat,st->last_batt_dv);
        rx-=6+6*int(strlen(bat));
        d->draw_text_raw(rx,3,8,UI_COL_SECONDARY,-1,bat);
    }
    auto badge=[&](const char *label){
        const int w=6*int(strlen(label))+4;
        rx-=w+5;UI_Chrome::topBadge(d,rx,w,label);
    };
    if(st->alpha)
        badge(st->alpha==1?"A-Z":st->alpha==2?"a-z":st->alpha==ALPHA_ONCE?"a-z 1x":"A-Z 1x");
    if(st->shift){rx-=21;UI_Chrome::modifier(d,rx,true);}
    return rx-4;
}

static const char *calcWorkerNotice(const CalcState *st) {
    if(st->engine.isRunning()&&!st->engine.isReady())return "CAS...";
    if(st->engine.isBusy())return "BUSY";
    if(st->engine.varsReadFailed())return "VARS!";
    if(st->history_read_failed)return "HIST!";
    return nullptr;
}
int calcContextStop(const CalcState *st,int stop) {
    const char *notice=calcWorkerNotice(st);
    return notice?stop-6*int(strlen(notice))-8:stop;
}
// Preserve the exact existing diagnostic words, placed immediately after
// identity/context instead of beside the clock. Reserve them before any
// ellipsis; ordinary layout/geometry is byte-identical in healthy states.
__attribute__((noinline)) int calcHeader(UI_Display *d,const CalcState *st,const char *identity,const char *context,int stop) {
    const char *notice=calcWorkerNotice(st);
    const int end=notice?stop-6*int(strlen(notice))-8:stop;
    UI_Chrome::titleStatus(d,identity,context,end);
    int x=5+d->measure_text_px(identity,12)+7;
    if(context&&*context)x+=d->measure_text_px(context,UIFontIsLabel(context)?12:8)+5;
    else if(notice&&x<end)UI_Chrome::identitySplit(d,x-4);
    if(notice)return drawTopPill(d,x<end?x:end,stop,notice,true);
    return x;
}

void drawKeymapTitle(UI_Display *d,unsigned page,bool shift,const CalcState *st) {
    static const char *const en[]={"Pages","Editing","Plot and tools"};
    static const char *const zh[]={UI_UTF8_MARK "页面",UI_UTF8_MARK "编辑",UI_UTF8_MARK "绘图工具"};
    const unsigned i=page%3;char status[44];
    snprintf(status,sizeof(status),ui_language_zh?UI_UTF8_MARK "按键 %s %u/3":"Keys %s %u/3",UIFontLabelStart((ui_language_zh?zh:en)[i]),i+1);
    UI_Chrome::topBar(d);
    UI_Chrome::titleStatus(d,page?UI_TR("Calc","计算"):"ExistOS",status,st?calcSystemStatus(d,st):(shift?194:251));
    if(shift&&!st)UI_Chrome::modifier(d,210,true);
}
static void drawVarsTitle(UI_Display *d,const CalcState *st){
    UI_Chrome::topBar(d);int stop=calcSystemStatus(d,st);
    const char *identity=UI_TR("Variables","变量");
    if(st->vars_panel==2){calcHeader(d,st,identity,UI_TR("Category","分类"),stop);return;}
    if(st->vars_panel==1&&st->popup_sel>=0&&st->popup_sel<st->vars_list.count){
        calcHeader(d,st,identity,UI_TR("Preview","预览"),stop);return;
    }
    const int n=st->vars_list.count;
    constexpr unsigned rows=UI_Chrome::FullRows::count;
    if(n>int(rows))stop=UI_Chrome::pagePill(d,st->vars_scroll/rows+1,(n+rows-1)/rows,stop);
    char context[64];
    const int base=snprintf(context,sizeof(context),"%s %d%s",varKindName(st->vars_kind),n,
            n&&st->vars_list.items[0].more?"+":"");
    bool local=false;for(int i=0;i<n;++i)local|=st->vars_list.items[i].session_only;
    if(local||st->engine.varsReadFailed()){
        const char *status=st->engine.varsReadFailed()?UI_TR(" RAM only"," 仅内存"):UI_TR(" *RAM"," *仅内存");
        strcat(context,UIFontLabelStart(status));
        const int w=d->measure_text_px(identity,12)+7+d->measure_text_px(context,UIFontIsLabel(context)?12:8);
        if(w>calcContextStop(st,stop)-UI_Chrome::margin)context[base]=0;
    }
    calcHeader(d,st,identity,context,stop);
}
void drawCalcTabsTitle(UI_Display *d,const CalcState *st) {
    const bool symbols=st->popup==POPUP_CHARS;
    const char *const sym[]={UI_TR("Symbols","符号"),UI_TR("Units","单位")};
    const char *const modes[]={modeGroupName(0),modeGroupName(1),modeGroupName(2)};
    UI_Chrome::topBar(d);
    int maxR=calcSystemStatus(d,st);
    if(symbols && st->help_page!=0)
        maxR=UI_Chrome::pagePill(d,unsigned(st->popup_sel%UNIT_COUNT)/10U+1U,(UNIT_COUNT+9U)/10U,maxR);
    UI_Chrome::segmentedHeader(d,symbols?UI_TR("Calc","计算"):UI_TR("Set","设置"),
        symbols?sym:modes,symbols?2:3,
        symbols?unsigned(st->help_page!=0):unsigned(modeGroup(st->popup_sel)),
        st->calcTabs.focused,maxR);
}
void drawNativeAnalysisTitle(UI_Display *d,const CalcState *st) {
    const int fk=plotAnalysisSlot(st);
    char id[12]{};if(fk>=0)plotObjectLabel(st,fk,id);
    // Single-page 2x5 (10 canonical items): never render a 1/N page pill.
    calc_graph_menu::header(d,UI_TR("Analysis","分析"),id,uiAngleLabel(st->deg_mode),st->shift,nullptr);
}

void drawTopBar(UI_Display *disp, CalcState *st, FrameTrace *trace, bool plot_band) {
    const uint8_t lastPrefix=st->edit_hint_x;
    st->edit_hint_x=0;
    if(st->popup==POPUP_PLOT_CALC){drawNativeAnalysisTitle(disp,st);return;}
    if(st->popup==POPUP_CHARS){drawCalcTabsTitle(disp,st);return;}
    if(st->popup==POPUP_VARS){drawVarsTitle(disp,st);return;}
    if(st->popup==POPUP_INSPECT){
        UI_Chrome::topBar(disp);
        calcHeader(disp,st,UI_TR("Calc","计算"),UI_TR("Use result","处理结果"),calcSystemStatus(disp,st));
        return;
    }
    if(st->popup==POPUP_EQUATION){CalcDirectoryCard::resultTitle(disp,UI_TR("Calc","计算"),UI_TR("Equation","方程"));return;}
    if(st->popup==POPUP_MENU){CalcDirectoryCard::resultTitle(disp,UI_TR("Calc","计算"),UI_TR("Menu","菜单"));return;}
    if(st->popup==POPUP_CAS||st->popup==POPUP_FUNC){
        UI_Chrome::topBar(disp);
        UI_Chrome::titleStatus(disp,UI_TR("Calc","计算"),st->popup==POPUP_CAS?UI_TR("CAS templates","CAS 模板"):UI_TR("Common templates","常用模板"),st->shift?227:251);
        if(st->shift)UI_Chrome::modifier(disp,235,true);
        return;
    }
    if(st->popup==POPUP_PLOT_SETUP||st->popup==POPUP_NUM_SETUP||
       st->popup==POPUP_RECURRENCE||st->popup==POPUP_RESULT_ROWS||st->popup==POPUP_PRETTY){
        const bool graph=st->popup==POPUP_PLOT_SETUP||st->popup==POPUP_NUM_SETUP;
        const char *context=st->popup==POPUP_PLOT_SETUP?UI_TR("Window","窗口"):
            st->popup==POPUP_NUM_SETUP?UI_TR("Table setup","数表设置"):
            st->popup==POPUP_RECURRENCE?UI_TR("Recurrence","递推"):
            st->popup==POPUP_RESULT_ROWS?UI_TR("Result rows","分行查看"):UI_TR("2D view","二维显示");
        UI_Chrome::topBar(disp);
        UI_Chrome::titleStatus(disp,graph?UI_TR("Plot","绘图"):UI_TR("Calc","计算"),context,st->shift?207:(graph&&ui_language_zh?224:229));
        if(graph)disp->draw_text_raw(ui_language_zh?228:233,ui_language_zh?0:3,ui_language_zh?12:8,UI_COL_SECONDARY,-1,uiAngleLabel(st->deg_mode));
        if(st->shift)UI_Chrome::modifier(disp,210,true);
        return;
    }
    if(st->popup==POPUP_MODES){
        drawCalcTabsTitle(disp,st);
        return;
    }
    const bool draftPrefix=calcDraftHeader(st);
    const bool tabB=draftPrefix && st->parked && st->parked->activeB;
    // 1: plain Calc, 2: Data, 3..6: exact A/B + language variant.
    // fixedHeader is invalidated by full repaint, external surfaces,
    // clock/voltage changes, and checked against the physical modifiers.
    const uint8_t kind=st->mode!=MODE_CALC?0:st->popup==POPUP_NONE?
        (draftPrefix?uint8_t(3+unsigned(tabB)+2*unsigned(ui_language_zh)):1):
        st->popup==POPUP_LIST && st->grid.role==GridRole::Workbook && st->book && !st->book->page &&
        !st->grid.ops.active && !st->grid.pending && !st->grid.confirm && !st->grid.inputError &&
        st->grid.dataModal==DataSubModal::None?2:0;
    const uint8_t modifiers=uint8_t((st->alpha<<1)|bool(st->shift));
    const bool keep=kind && st->fixedHeader==kind && modifiers==st->edit_hint_mod;
    const bool retainedPrefix=keep && draftPrefix && !modifiers &&
        st->fixedEdge>=174 && lastPrefix && !calcWorkerNotice(st) &&
        !st->copy_hint && !st->editor.wrap;
    if (!plot_band) {
        // "Calc"/"Data" and their Han12 names occupy 24px. Leave their
        // actual ink alone only with ample room, when both capsule variants
        // keep the identity. The common right edge always leaves 4px quiet.
        const int left=retainedPrefix ? lastPrefix :
            keep && !modifiers && st->fixedEdge>=174 ? UI_Chrome::margin+24 : 0;
        disp->setClip(left, UI_TOPBAR_Y, keep ? st->fixedEdge : LCD_PIX_W-1, UI_TOPBAR_Y+UI_TOPBAR_H-1);
        UI_Chrome::topBar(disp);
    }

    if (st->mode == MODE_CALC) {
        const int max_left=keep?st->fixedEdge:calcSystemStatus(disp,st,st->popup==POPUP_NONE);
        st->edit_hint_mod=modifiers;st->fixedHeader=kind;st->fixedEdge=uint8_t(max_left);
        // Application identity and contextual state never erase the separately
        // drawn clock, battery, alpha or shift symbols.
        if(gridPopup(st->popup)){
            drawDataTopBar(disp,st,max_left);
            disp->resetClip();return;
        }
        const char *title=UI_TR("Calc","计算");
        const char *shown=st->deg_mode?
            (st->approx_mode?UI_TR("DEG DEC","角度 近似"):UI_TR("DEG EXACT","角度 精确")):
            (st->approx_mode?UI_TR("RAD DEC","弧度 近似"):UI_TR("RAD EXACT","弧度 精确"));
        int px;
        if(draftPrefix){
            // A/B tabs always have the same two labels, unlike general
            // segmented pages. Reserve the mode strip first; use a single
            // fixed 36px cue for VIEWS, worker states or the marked range.
            // Neither a background job nor two Alpha/Shift latches can
            // resize the tab capsule or replace the angle with punctuation.
            constexpr int tabX=UI_Chrome::margin+24+8;
            constexpr int tabW=14, modeX=tabX+2*tabW+5;
            constexpr int cueX=modeX+64, cueW=36;
            const char *cue=calcWorkerNotice(st);
            if(!cue && st->copy_hint)cue=UI_TR("Copy","复制");
            if(!cue && st->editor.wrap)cue=UI_TR("Wrap","选区");
            const bool status=cue!=nullptr;
            if(!retainedPrefix) {
                disp->draw_text_raw(UI_Chrome::margin,0,12,UI_COL_INK,-1,title);
                UI_Chrome::identitySplit(disp,tabX-5);
                for(unsigned i=0;i<2;++i){
                    const int tx=tabX+i*tabW;
                    const bool active=i==unsigned(tabB);
                    if(active){
                        disp->draw_round_rect(tx,0,tabW,13,-1,UI_COL_PILL_BG);
                        disp->draw_vline(tx,1,11,UI_COL_BORDER);
                        disp->draw_vline(tx+tabW-1,1,11,UI_COL_BORDER);
                        disp->draw_hline(tx+1,tx+tabW-2,13,UI_COL_INK);
                    }
                    disp->draw_text_raw(tx+4,0,12,active?UI_COL_INK:UI_COL_SECONDARY,-1,i?"B":"A");
                }
                if(cueX+cueW<=max_left){
                    if(!cue)cue="VIEWS";
                    const int size=UIFontIsLabel(cue)?12:8;
                    const int w=disp->measure_text_px(cue,size);
                    disp->draw_round_rect(cueX,size==12?0:2,cueW,size==12?13:10,
                        status?UI_COL_INK:UI_COL_BORDER,status?UI_COL_WHITE:UI_COL_ALT_ROW);
                    disp->draw_text_raw(cueX+(cueW-w)/2,size==12?0:3,size,
                        status?UI_COL_INK:UI_COL_SECONDARY,-1,cue);
                } else if(status)drawTopPill(disp,cueX,max_left,cue,true);
            }
            px=cueX+cueW<=max_left?cueX+cueW+2:cueX;
            // The angle/number ink is independent of temporary cues and
            // modifier widths. Draw it in the same full Han/ASCII slot.
            drawTopPill(disp,modeX,cueX,shown,false);
            if(!modifiers && !status && px<=max_left)st->edit_hint_x=uint8_t(px);
            if(!status)drawEditStatus(disp,st,px,max_left);
            disp->resetClip();return;
        }
        // Plain Calc gives the angle/number context the same place and
        // width while idle or busy. Notices only use the remaining area.
        UI_Chrome::titleStatus(disp,title,shown,max_left);
        px=5+disp->measure_text_px(title,12)+7+
            disp->measure_text_px(shown,UIFontIsLabel(shown)?12:8)+5;
        if(const char *notice=calcWorkerNotice(st))
            px=drawTopPill(disp,px,max_left,notice,true);
        const bool available=st->engine.isReady() && !st->engine.isBusy() &&
            !st->engine.varsReadFailed() && !st->history_read_failed;
        if (max_left-px>=94 && (!st->alpha || alphaOnce(st->alpha)) && available) st->edit_hint_x=px;
        if (st->editor.wrap || st->shift || alphaOnce(st->alpha) ||
            (st->natural && st->natural->deleteStart>=0 && !st->popup && st->hist_focus<0) ||
            (st->natural && st->natural->hint[0] && !st->popup && st->hist_focus<0 && !st->alpha && available) ||
            ((st->copy_hint || ((st->quick_alpha || (st->guide_mode==1 && st->guide_hint && !st->popup && st->hist_focus<0)) && !st->alpha)) && available))
            px=drawEditStatus(disp,st,px,max_left);
        // Preserve the warning and its position. Only use spare space
        // after it; the separate body error keeps its own expiry.
        if (st->copy_hint && !available)
            px=drawTopPill(disp,px,max_left,max_left-px>=40 ? "Copied" : "OK",true);
    } else if (st->mode == MODE_SYMB) {
        const char *title = UI_TR("Plot","绘图");
        int rx = LCD_PIX_W - 4;
        const char *ang=uiAngleLabel(st->deg_mode);
        const int face=ui_language_zh?12:8;
        rx-=disp->measure_text_px(ang,face)+4;
        disp->draw_text_raw(rx+2,ui_language_zh?0:3,face,UI_COL_SECONDARY,-1,ang);

        if(st->shift){rx-=21;UI_Chrome::modifier(disp,rx,true);}
        if (!st->shift && (st->alpha || (st->quick_alpha && st->plot_editing_fx &&
            !st->plot_edit.wrap && !st->popup && !st->copy_hint))) {
            const char *al = st->alpha==1 ? "A-Z" : st->alpha==2 ? "a-z" :
                             st->alpha==ALPHA_ONCE ? "a-z 1x" : st->alpha==ALPHA_UPPER_ONCE ? "A-Z 1x" : "A:1x";
            int aw = disp->measure_text_px(al, 8) + 4;
            rx -= (aw + 2);
            UI_Chrome::topBadge(disp,rx,aw,al);
        }

        if(st->plot_editing_fx&&st->mixed){
            const auto &m=*st->mixed;
            const unsigned id=mixedFieldEditor(st)?m.ids[m.selected]:
                (m.scalarIds[st->plot_edit_slot]?m.scalarIds[st->plot_edit_slot]:m.nextId);
            const char *type=nullptr;
            if(st->copy_hint)type=UI_TR("Copied","已复制");
            else if(st->plot_edit.wrap)type=UI_TR("Wrap","选区");
            else if(mixedFieldEditor(st)){type=mixedName(unsigned(m.kind()));
            }else type=m.form.localA?UI_TR("Function a","函数 a"):strchr(st->plot_edit.buf,'=')?UI_TR("Equation","方程"):UI_TR("Function","函数");
            const unsigned number=m.displayNumber(id);
            snprintf(st->scratch,sizeof(st->scratch),ui_language_zh?UI_UTF8_MARK "G%u %s":"G%u %s",
                     number?number:unsigned(m.orderN)+1,UIFontLabelStart(type));
            UI_Chrome::titleStatus(disp,title,st->scratch,rx-3);
        }else UI_Chrome::titleStatus(disp,title,UI_TR("Objects","对象"),rx-3);
    } else if (st->mode == MODE_TABLE) {
        const char *ang=uiAngleLabel(st->deg_mode);
        const int stop=st->shift?207:(ui_language_zh?224:229);
        disp->draw_text_raw(ui_language_zh?228:233,ui_language_zh?0:3,ui_language_zh?12:8,UI_COL_SECONDARY,-1,ang);
        if(st->shift)UI_Chrome::modifier(disp,210,true);
        if(st->table_detail){
            char id[12];plotObjectLabel(st,st->table_fn,id);
            snprintf(st->scratch,sizeof(st->scratch),UI_TR("Table row %s %s","数表 单行 %s %s"),id,plotRpnReady(st,st->table_fn)?"":"~");
        }else if(!st->table_digits){
            char base[32];calc_decimal::format(base,tableBase(st),17);
            snprintf(st->scratch,sizeof(st->scratch),UI_TR("Table Base=%s","数表 Base=%s"),base);
            if(disp->measure_text_px(st->scratch,ui_language_zh?12:8)>stop-36)
                snprintf(st->scratch,sizeof(st->scratch),"Base=%s",base);
        }else{
            char step[16];if(st->table_custom_step>0)formatCompactNum(st->table_custom_step,step,sizeof(step));
            else copyStrSafe(step,sizeof(step),kTableStepLabels[st->table_step_idx%TABLE_STEP_COUNT]);
            snprintf(st->scratch,sizeof(st->scratch),UI_TR("Table dx=%s","数表 dx=%s"),step);
        }
        UI_Chrome::titleStatus(disp,UI_TR("Plot","绘图"),st->scratch,stop);
    } else {
        /* Plot mode top bar */
        const bool slope = st->plot_trace_mode && st->plot_trace_slope;
        const char *title = UI_TR("Plot","绘图");

        /* Right angle pill */
        const char *ang=uiAngleLabel(st->deg_mode);
        const int face=ui_language_zh?12:8;
        int ang_w=disp->measure_text_px(ang,face)+4;
        int rx = LCD_PIX_W - 4 - ang_w;
        if (!plot_band) {
            disp->draw_text_raw(5, 0, 12, UI_COL_INK, -1, title);
            disp->draw_text_raw(rx+2,ui_language_zh?0:3,face,UI_COL_SECONDARY,-1,ang);
        }

        if (st->shift != 0) {
            int sw = disp->measure_text_px("SH", 8) + 4;
            rx -= (sw + 2);
            UI_Chrome::topBadge(disp,rx,sw,"SH");
        }
        // Reserve the same pixels in full/delta paints; long precision
        // readouts keep all original columns. G# stays beside the coordinates.
        if(st->mixed&&st->mixed->orderN&&(!st->plot_trace_mode||
           (!widePlotValue(traceX(st)) && fabs(st->plot_y_min)<1e4 && fabs(st->plot_y_max)<1e4))){
            char caption[10];snprintf(caption,sizeof(caption),"%u/%u",visibleGraphCount(st),unsigned(st->mixed->orderN));
            const int pw=disp->measure_text_px(caption,8)+6;rx-=pw+2;
            if(!plot_band)UI_Chrome::topBadge(disp,rx,pw,caption);
        }
        // Gem #3: Live [a=1.5] pill when active traced curve has local parameter a.
        if (!st->mixed || st->mixed->trace == -1) {
            const int pfn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
            if (pfn >= 0 && st->mixed && pfn < CALC_PLOT_SLOTS && st->mixed->local[pfn].enabled) {
                char av[32], pill[36];
                calc_decimal::format(av, st->mixed->local[pfn].value, 4);
                snprintf(pill, sizeof(pill), "a=%s", av);
                const int pw = disp->measure_text_px(pill, 8) + 6;
                if (rx - pw - 2 > 46) {
                    rx -= (pw + 2);
                    UI_Chrome::topBadge(disp, rx, pw, pill);
                }
            }
        }

        int info_x=5+disp->measure_text_px(title,12)+7;
        if (!plot_band) UI_Chrome::identitySplit(disp,info_x-4);
        int info_w = rx - info_x - 3;
        if (info_w > 12) {
            if (plot_band) {
                // Plot/Pan info occupies y=3..10 (PAN pill y=2..11).
                // Preserve the title and units only when neither has changed.
                const int end = info_x + info_w - 1;
                disp->setClip(info_x, 2, end, 11);
                disp->draw_box(info_x, 2, end, 11, -1, UI_COL_WHITE);
            }
            if(st->plot_trace_mode&&st->mixed&&st->mixed->trace!=-1){
                const auto &m=*st->mixed;
                track::Point p;double t;
                const bool defined=objectTracePoint(st,m.point,p,t);
                if(trace){
                    if(defined)trace->point=p;
                    trace->object_sampled=true;
                }
                if(defined){
                    char id[12],sx[20],sy[20];snprintf(id,sizeof(id),"G%u",m.displayNumber(m.trace==-2?m.dataId:m.ids[m.trace]));
                    formatCompactNum(p.x,sx,sizeof(sx));formatCompactNum(p.y,sy,sizeof(sy));
                    snprintf(st->scratch,sizeof(st->scratch),m.trace>=0&&(m.at(m.trace).slow||m.kinds[m.trace]==calc_mixed::Kind::Implicit)?"%s x=%s y~%s":"%s x=%s y=%s",id,sx,sy);
                }else snprintf(st->scratch,sizeof(st->scratch),"%s",UI_TR("Undefined","无定义"));
                disp->draw_text_clipped(info_x,3,info_w,8,UI_COL_INK,-1,st->scratch);
            }else if (st->plot_trace_mode) {
                const int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
                const double tx = traceX(st);
                double ty = NAN, derivative = NAN;
                bool from_chain = false;
                // Never run Giac from a paint or interpolate a derivative.
                // Even if the slope is absent, show any valid original point.
                if (slope && fn >= 0 && !st->plot_pending && !st->plot_compile_queue &&
                    !st->engine.isBusy() && plotSamplesMatchView(st, fn) &&
                    plotRpnReady(st, fn) && !st->plot_data[fn].is_implicit) {
                    const auto r = st->engine.measureFastPlot(PLOT_SLOPE, st->plot_data[fn],
                                                              st->deg_mode, tx, &from_chain);
                    if (r.found) { ty = r.y; derivative = r.slope; }
                }
                if (!isfinite(ty)) plotGetTracePoint(st, NULL, &ty);
                if (trace) trace->point.y = ty;
                // Mark interpolated and implicit readings, just as NUM
                // marks interpolation. Never present them as an RPN value.
                const bool estimated = !slope && fn >= 0 && isfinite(ty) &&
                    (st->plot_data[fn].is_implicit || (!plotRpnReady(st,fn) &&
                     !(st->measured_slot==fn && tx==st->measured_x)));
                char name[12];plotObjectLabel(st,fn,name);
                if (!slope && (widePlotValue(tx) || widePlotValue(ty))) {
                    plotReadout(st->scratch,name,tx,ty,st->plot_x_max-st->plot_x_min,
                                st->plot_y_max-st->plot_y_min,info_w/6,estimated,st->shift!=0,false);
                } else {
                    char sx[20], sy[20];
                    formatCompactNum(tx, sx, sizeof(sx));
                    formatCompactNum(slope ? derivative : ty, sy, sizeof(sy));
                    snprintf(st->scratch, sizeof(st->scratch), slope ?
                             (isfinite(derivative) && !from_chain ? "%s x=%s f'~%s" : "%s x=%s f'=%s") :
                             estimated ? "%s x=%s y~%s" : "%s x=%s y=%s",
                             name, sx, sy);
                }
                disp->draw_text_clipped(info_x, 3, info_w, 8, UI_COL_INK, -1, st->scratch);
            } else {
                int nx = drawTopPill(disp, info_x, rx - 3, "PAN",false);
                int rem_w = rx - nx - 3;
                if (rem_w > 12) {
                    int fn = firstActivePlotSlot(st);
                    if(fn<0) {
                        if(overlayActive(st))disp->draw_text_clipped(nx,ui_language_zh?0:3,rem_w,ui_language_zh?12:8,UI_COL_SECONDARY,-1,UI_TR("Layers","图层"));
                    } else {
                        char id[12];plotObjectLabel(st,fn,id);snprintf(st->scratch,sizeof(st->scratch),"%s=%s",id,st->plot_expr[fn]);
                        disp->draw_text_clipped(nx,3,rem_w,8,UI_COL_SECONDARY,-1,st->scratch);
                    }
                }
            }
        }
    }

    disp->resetClip();
}

bool softbarHasShift(const CalcState *st) {
    if (st->popup != POPUP_NONE) {
        return gridPopup(st->popup) ||
               ((st->popup==POPUP_CAS || st->popup==POPUP_FUNC) && !st->plot_editing_fx) ||
               st->popup == POPUP_CATALOG ||
               st->popup == POPUP_RESULT_ROWS;
    }
    if (st->editor.wrap || st->plot_edit.wrap) return true;
    if (st->mode == MODE_CALC) return true; // history Shift+F4 visibly deletes
    if (st->mode == MODE_SYMB) return st->plot_editing_fx;
    return st->mode == MODE_PLOT || st->mode == MODE_TABLE;
}

static __attribute__((noinline)) void tableCopyKeys(const CalcState *st,const char **labels) {

    labels[0]=UI_TR("Cp X","复制X");
    labels[2]=UI_TR("Cp XY","复制XY");
    if (!st->table_detail) labels[3]="X[6]";
    if (plotSlotEnabled(st,st->table_fn)) {
        labels[1]=UI_TR("Cp Y","复制Y");
        if (!st->table_detail)labels[4]="Y[6]";
    }
    labels[5]=st->table_detail?UI_TR("Grid","表格"):UI_TR("Back","返回");
}

bool canInsertTableX(const CalcState *st) {
    return st->mode==MODE_TABLE && !st->editor.wrap && !st->eval_pending && !st->engine.isBusy();
}

void drawHistorySearch(UI_Display *d,CalcState *st,uint8_t mask) {
    const int n=st->cat_match_count;
    const bool delta=mask==CALC_DIRTY_POPUP && !st->toast_until_ms &&
        st->old_scroll==st->cat_scroll && st->old_focus<n;
    d->resetClip();d->beginFrame();
    if(!delta){
    UI_Chrome::topBar(d);
    char count[20];snprintf(count,sizeof(count),"%u/%d",unsigned(st->cat_match_count),st->hist_count);
    UI_Chrome::titleStatus(d,UI_TR("History","历史"),st->history_read_failed?
        UI_TR("Session only","仅内存"):UI_TR("Find input/result","查找式与值"),208);
    d->draw_text_raw(251-d->measure_text_px(count,8),3,8,UI_COL_SECONDARY,-1,count);
    if(st->shift)UI_Chrome::modifier(d,202,true);
    d->fillBand(0,14,256,98,UI_COL_WHITE);
    d->fillBand(4,15,248,15,UI_COL_ALT_ROW);
    d->draw_text_raw(8,16,12,UI_COL_INK,-1,UI_TR("Find","查找"));
    const int qx=8+d->measure_text_px(UI_TR("Find","查找"),12)+5;
    d->draw_text_clipped(qx,18,190-qx,8,UI_COL_INK,-1,st->cat_query);
    const int caret=qx+6*st->cat_query_len;
    if(caret<190)d->draw_vline(caret,17,26,UI_COL_INK);
    d->draw_text_raw(193,18,8,UI_COL_SECONDARY,-1,
        st->cat_id==1?"ALPHA abc":st->cat_id==2?"ALPHA ABC":"ALPHA 123");
    if(!n) {
        d->draw_text_raw(7,46,12,UI_COL_SECONDARY,-1,
            st->cat_query_len?UI_TR("No matching records","没有匹配记录"):UI_TR("No history yet","尚无历史记录"));
    }
    }
    constexpr int firstY=32, rows=5;
    for(int r=0;r<rows && st->cat_scroll+r<n;++r) {
        const int i=st->cat_scroll+r,y=firstY+16*r;
        if(delta&&i!=st->old_focus&&i!=st->popup_sel)continue;
        const auto &e=st->historyMatchEntry(i);
        UI_Chrome::rowFocus(d,4,y,245,16,i==st->popup_sel);
        d->draw_text_clipped(9,y,238,8,UI_COL_INK,-1,e.expr);
        // Prefix the saved output; avoid ambiguously presenting a stored
        // error message or an ephemeral F<>D view as a fresh answer.
        d->draw_text_raw(9,y+8,8,UI_COL_SECONDARY,-1,
            e.is_error?"!":st->historyMatchApprox(i)?"~":"=");
        d->draw_text_clipped(21,y+8,226,8,UI_COL_SECONDARY,-1,st->historyMatchValue(i));
    }
    if(!delta&&n>rows)d->drawListScroll(firstY,16*rows,n,rows,st->cat_scroll);
    if(!delta||st->historyMatchEntry(st->old_focus).is_error!=
              st->historyMatchEntry(st->popup_sel).is_error){
    const char *keys[6]={st->cat_query_len?UI_TR("Clear","清空"):"",n?UI_TR("Recall","原式"):"",
        n?UI_TR("View","查看"):"",n?UI_TR("Del","删除"):"",
        n&&!st->historyMatchEntry(st->popup_sel).is_error?
            UI_TR("InsVal","插入值"):"",UI_TR("Back","返回")};
    UI_SoftBar::paint(d,keys,-1,false,false);
    }
    d->endFrame();
    // A rejected recall briefly borrows the query strip, not any record
    // row. The next key restores that strip before changing the query.
    if(st->toast_until_ms)UI_Chrome::alertBand(d,st->toast_msg,true);
}

void drawSoftkeyBar(UI_Display *disp, const CalcState *st, bool first_only) {
    const char *labels[UI_SOFTKEY_COUNT] = { "", "", "", "", "", "" };
    int active_idx = -1;

    if (st->popup == POPUP_EQUATION) {
        labels[4] = UI_TR("Apply","应用");
        labels[5] = UI_TR("Back","返回");
    } else if (st->popup == POPUP_RESULT_ROWS) {
        labels[0] = st->popup_sel>0 ? (st->shift ? UI_TR("First","首项") : UI_TR("Prev","上一项")) : "";
        labels[1] = unsigned(st->popup_sel+1)<(st->live_shape>>4) ? (st->shift ? UI_TR("Last","末项") : UI_TR("Next","下一项")) : "";
        labels[2] = UI_TR("Copy","复制");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup==POPUP_PURGE || st->popup==POPUP_CONFIRM) {
        labels[4] = st->popup==POPUP_PURGE ? UI_TR("Delete","删除") : UI_TR("Reset","重启");
        labels[5] = UI_TR("Cancel","取消");

    } else if (gridPopup(st->popup)) {
        fillDataSoftkeys(st, labels, active_idx);
    } else if (st->popup == POPUP_RECURRENCE) {
        labels[0] = st->rec.second ? UI_TR("1st","一阶") : UI_TR("2nd","二阶");
        labels[1] = !st->rec.second ? "" : st->rec.startZero ? "1,2" : "0,1";
        labels[2] = UI_TR("Edit","编辑");
        labels[3] = UI_TR("Clear","清空");
        labels[4] = UI_TR("Insert","插入");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_CHARS) {
        if (st->help_page != 0 && !st->calcTabs.focused) {
            labels[0] = UI_TR("<Pg","上页");
            labels[1] = UI_TR("Pg>","下页");
        }
        labels[4] = st->calcTabs.focused?"":UI_TR("Ins","插入");
        labels[5] = UI_TR("Close","关闭");

    } else if (st->popup == POPUP_PLOT_SETUP) {
        labels[0] = UI_TR("Std","标准");
        labels[1] = UI_TR("Trig","三角");
        labels[2] = "1:1";
        labels[3] = UI_TR("Clr","清空");
        labels[4] = UI_TR("Apply","应用");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_INTEGRAL) {
        if (st->follow_root) {
            labels[5] = UI_TR("Cancel","取消");

        } else {
            labels[0] = UI_TR("Clr","清空");
            labels[1] = UI_TR("Trace","追踪");
            labels[2] = "0..1";
            labels[3] = UI_TR("Swap","交换");
            labels[4] = UI_TR("Run","运行");
            labels[5] = UI_TR("Close","关闭");

        }
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_JUMP_X) {
        labels[0] = UI_TR("Clr","清空");
        labels[1] = "";
        labels[2] = "";
        labels[3] = "";
        labels[4] = st->popup == POPUP_NUM_SETUP ? UI_TR("Apply","应用") : UI_TR("Go","跳转");
        labels[5] = UI_TR("Cancel","取消");

    } else if (st->popup == POPUP_MODES) {
        if (!st->calcTabs.focused&&(st->popup_sel != MODE_AUTO_SOLVE || st->natural))
            labels[4] = UI_TR("Change","更改");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup == POPUP_PLOT_CALC) {
        labels[1] = UI_TR("Lines","切/法");
        labels[3] = "";
        labels[4] = UI_TR("Calc","计算");
        labels[5] = UI_TR("Back","返回");

    } else if (st->popup == POPUP_PRETTY) {
        // Header = current view. F2 names the destination. A failed
        // expression has no result to copy, but can be recalled for repair.
        static const char *const kNext[3] = { "Res", "In", "Both" };
        static const char *const kNextZh[3] = { "结果", "原式", "两者" };
        const int idx = st->pretty_hist_idx;
        const CalcHistEntry *e = idx >= 0 && idx < st->hist_count ? &st->hist[idx] : NULL;
        const bool input = st->pretty_view_mode == 2 || !e || e->displayError();
        labels[0] = input ? UI_TR("CopyE","复制式") : UI_TR("CopyR","复制值");
        labels[1] = (ui_language_zh ? kNextZh : kNext)[st->pretty_view_mode % 3];
        labels[2] = e && st->pretty_view_mode!=2 && e->canFlip() ? "F<>D" : "";
        labels[3] = (st->pretty_hist_idx > 0) ? UI_TR("<Prev","上页") : "";
        labels[4] = (st->pretty_hist_idx + 1 < st->hist_count) ? UI_TR("Next>","下页") : "";
        labels[5] = UI_TR("Close","关闭");

    } else if (st->popup==POPUP_INSPECT) {
        labels[4]=UI_TR("Open","打开");labels[5]=UI_TR("Cancel","取消");
    } else if (st->popup == POPUP_VARS) {
        const bool busy=st->vars_pending||st->purge_pending;
        if(!busy){
            if(st->vars_panel==2)labels[4]=UI_TR("Choose","选择");
            else{
                if(!st->vars_panel)labels[0]=UI_TR("Type","分类");
                if(st->vars_list.count){
                    const auto &item=st->vars_list.items[st->popup_sel];
                    labels[2]=st->vars_panel?UI_TR("List","列表"):UI_TR("View","查看");
                    if(!item.truncated_name){labels[3]=UI_TR("Del","删除");labels[4]=UI_TR("Insert","插入");}
                }
            }
        }
        labels[5]=UI_TR("Back","返回");

    } else if (st->popup != POPUP_NONE) {
        labels[0] = st->popup == POPUP_MENU ? "" : "CAS";
        labels[1] = st->popup == POPUP_MENU ? "" : UI_TR("Cat","目录");
        labels[2] = st->popup==POPUP_CAS && st->mode==MODE_CALC ? "rsolve" :
                    st->popup==POPUP_MENU && st->mode==MODE_CALC && st->editor.cursor>0 ?
                    UI_TR("Find","查找") : "";
        labels[3] = st->popup==POPUP_MENU && st->mode==MODE_CALC &&
                    st->natural && st->natural->menu ? UI_TR("Eq opts","方程") : "";
        labels[4] = st->popup==POPUP_MENU ? UI_TR("Open","打开") :
                    st->shift && !st->plot_editing_fx ? UI_TR("Menu","菜单") : UI_TR("Insert","插入");
        labels[5] = UI_TR("Back","返回");

    } else if ((st->mode==MODE_CALC && st->editor.wrap) ||
               (st->mode==MODE_SYMB && st->plot_editing_fx && st->plot_edit.wrap)) {
        if (st->shift) {
            labels[0]=UI_TR("Exit","退出");
            labels[1]=UI_TR("Pair","跳括号");
            labels[2]=UI_TR("Copy","复制");
            labels[3]="";
            labels[4]="";
            labels[5]=UI_TR("Cancel","取消");
        } else {
            labels[0]="( )";
            labels[1]="[ ]";
            labels[2]="{ }";
            labels[3]=UI_TR("sqrt","根号");
            labels[4]=UI_TR("All","全选");
            labels[5]=UI_TR("Cancel","取消");

        }
    } else if (st->mode == MODE_SYMB) {
        if(st->mixed&&st->mixed->form.validating)labels[5]=UI_TR("Cancel","取消");
        else if (st->plot_editing_fx) {
            labels[0] = st->shift ? UI_TR("Wrap","选区") : UI_TR("Clr","清空");
            labels[1] = st->shift ? UI_TR("Pair","跳括号") : UI_TR("Insert","插入");
            labels[2] = graphVariable(st);
            labels[3] = "=";
            labels[4] = UI_TR("Save","保存");
            labels[5] = UI_TR("Cancel","取消");

        }
    } else if (st->mode==MODE_TABLE && st->shift) {
        tableCopyKeys(st,labels);
    } else if (st->mode == MODE_TABLE) {
        labels[0] = UI_TR("PgUp","上页");
        labels[1] = UI_TR("PgDn","下页");
        labels[2] = "x=0";
        labels[3] = UI_TR("dx<>","步长");
        labels[4] = (activePlotCount(st) > 2) ? (st->table_detail ? UI_TR("Next","下一项") : UI_TR("Cols","列")) : UI_TR("Plot","绘图");
        labels[5] = st->mixed&&st->mixed->paramSlot>=0?UI_TR("Param","参数"):st->table_detail ? UI_TR("Grid","表格") : UI_TR("Back","返回");

    } else if (st->mode == MODE_PLOT) {
        const bool visible=firstActivePlotSlot(st)>=0||overlayActive(st);
        active_idx = visible?0:-1;
        labels[0] = visible?(st->plot_trace_mode ? UI_TR("Trace","追踪") : UI_TR("Pan","平移")):"";
        labels[1] = UI_TR("Objs","对象");
        labels[2] = visible?UI_TR("Math","分析"):"";
        labels[3] = UI_TR("View","视窗");
        labels[4] = st->dataOverlay&&st->dataOverlay->liveBook()&&st->dataOverlay->enabled?UI_TR("Data","数据"):st->mixed&&st->mixed->trace!=-1?UI_TR("Copy","复制"):plotTraceCopyAvailable(st)?(st->plot_trace_slope?UI_TR("Line","直线"):UI_TR("CopyXY","复制XY")):UI_TR("Symb","函数");
        labels[5] = UI_TR("Back","返回");
        if(st->shift&&(!st->mixed||st->mixed->trace==-1)){
            for(unsigned i=0;i<5;++i)labels[i]="";
            if(plotTraceCopyAvailable(st)){
                labels[0]=UI_TR("Copy X","复制X");
                labels[1]=st->plot_trace_slope?UI_TR("Copy m","复制m"):UI_TR("Copy Y","复制Y");
                labels[2]=st->plot_trace_slope?UI_TR("Line","直线"):UI_TR("CopyXY","复制XY");
            }
            labels[3]=UI_TR("Math","分析");
        }

    } else if (st->hist_focus >= 0) {
        const auto &entry=st->hist[st->hist_focus];
        char tok[26]; double xv=0.0;
        const bool isNum=!entry.displayError()&&!entry.canPage()&&!entry.canFlip()&&
                         transfer::scalar(entry.visibleResult(st->live_matrix),
                                          strlen(entry.visibleResult(st->live_matrix)),tok,xv)&&isfinite(xv);
        labels[0] = st->shift ? UI_TR("Eq","原式") : UI_TR("Use","处理");
        labels[1] = UI_TR("Recall","原式");
        labels[2] = (st->shift && st->editor.cursor > 0) ? UI_TR("Find","查找") :
                    entry.canPage() ? UI_TR("Rows","各行") : entry.canFlip() ? "F<>D" :
                    isNum ? (st->eng_card == st->hist_focus ? UI_TR("Norm","原值") : UI_TR("ENG","工程")) :
                    !entry.displayError()&&history_card::graphView(entry.visibleResult(st->live_matrix))==history_card::Graph::Curve?
                    UI_TR("Plot","绘图"):UI_TR("Del","删除");
        labels[3] = st->shift?UI_TR("Del","删除"):"2D";
        labels[4] = entry.displayError() ? "" : UI_TR("CopyR","复制值");
        labels[5] = UI_TR("Back","返回");
    } else if (st->shift) {
        labels[0] = UI_TR("Wrap","选区");
        labels[1] = UI_TR("Pair","跳括号");
        labels[2] = st->editor.cursor > 0 ? UI_TR("Find","查找") :
                    (st->hist_count && st->hist[st->hist_count-1].canPage() ? UI_TR("Rows","各行") : "F<>D");
        labels[3] = st->natural ? (st->natural->expanded ? UI_TR("Shrink","收起") : UI_TR("Expand","展开")) : "2D";
        labels[4] = UI_TR("Apps","应用");
        labels[5] = UI_TR("Comp.","补全");
    } else {
        labels[0] = "CAS";
        labels[1] = UI_TR("Func","常用");
        labels[2] = st->hist_count && st->hist[st->hist_count-1].canPage() ? UI_TR("Rows","各行") : "F<>D";
        labels[3] = UI_TR("Menu","菜单");
        labels[4] = UI_TR("Hist","历史");
        labels[5] = UI_TR("Plot","绘图");
    }

    disp->resetClip();
    UI_SoftBar::paint(disp,labels,active_idx,!first_only && st->shift && softbarHasShift(st),first_only);
}

// The normal scroll bar becomes a compact dark pointer on the side
// containing the off-screen partner. Both pixels stay inside the margin.

}
