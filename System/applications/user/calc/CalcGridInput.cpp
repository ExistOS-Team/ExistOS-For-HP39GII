// Single state owner for matrix/list slot transactions: keyboard, command submission,
// and completion. Rendering and worksheet lifetime stay in CalcDataApp. No private
// slot helper or CAS polling state is exported just to split an include file.
#include "CalcInternal.h"
namespace calc_internal {
static void revealGridRow(GridEditor &ed) {
    if (ed.r < ed.scroll) ed.scroll = ed.r;
    if (ed.r >= ed.scroll+5) ed.scroll = ed.r-4;
}

static bool requestGrid(CalcState *st, CalcGridCommand cmd, bool omit = false) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    if (cmd == GRID_SAVE && !g.matrix && !omit) {
        int last = g.rows;
        while (last && !g.cells[last-1][0]) --last;
        if (!last) {
            ed.after_save = 0;
            setToast(st, UI_TR("List empty - enter a value","列表为空，请先输入值"));
            return false;
        }
        for (int i=0; i<last; ++i) if (!g.cells[i][0]) {
            ed.r = i;
            revealGridRow(ed);
            ed.confirm = GRID_PROMPT_OMIT;
            ed.omit_shown = false;
            st->dirty_mask = CALC_DIRTY_FULL;
            return false;
        }
    }
    ed.data.cmd = cmd;
    if (!st->engine.beginGrid(ed.data, st->deg_mode)) {
        ed.after_save = 0;
        setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        return false;
    }
    ed.pending = true;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

void openGrid(CalcState *st, bool matrix, GridRole role, DataReturnTarget ret) {
    closePopup(st);
    const unsigned root = matrix ? 7 : 8;
    if (role == GridRole::SlotEditor && ret == DataReturnTarget::Calc && !st->activeWork) {
        if (restoreWork(st, root)) return;
        st->activeWork = root;
    }
    st->grid = GridEditor{};
    st->grid.role = role;
    st->grid.returnTarget = ret;
    st->grid.data.matrix = matrix;
    st->grid.data.slot = st->last_slot[matrix];
    if (!requestGrid(st, GRID_INDEX)) return;
    st->alpha = 0;
    st->popup = matrix ? POPUP_MATRIX : POPUP_LIST;
    st->toast_until_ms = 0;
}

bool sendHistoryToMatrix(CalcState *st, const char *value) {
    GridBox draft;
    if (!draft) { setToast(st, UI_TR("Out of memory","内存不足")); return false; }
    draft->matrix = true;
    if (!transfer::grid(value, *draft)) return false;
    const unsigned rows = draft->rows, cols = draft->cols;
    if (st->mode != MODE_CALC || st->engine.isBusy() || st->eval_pending) return false;
    openGrid(st, true);
    if (st->popup != POPUP_MATRIX) return false;
    st->grid.historyStage = 1;
    st->grid.r = int(rows);
    st->grid.c = int(cols);
    memcpy(st->grid.data.cells, draft->cells, sizeof(draft->cells));
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

static bool slotResultParse(GridEditor &ed) {
    auto &g=ed.data;const uint8_t old=g.sizes[g.slot];g.sizes[g.slot]=0;
    const bool ok=transfer::grid(ed.operationResult,g);g.sizes[g.slot]=old;return ok;
}
void slotResultReceive(CalcState *st) {
    auto &ed=st->grid;auto &p=ed.ops;const auto &r=st->tmp_eval;
    st->eval_pending=false;st->eval_from_editor=false;
    p.view=workbook::View::Result;p.savable=false;p.approximate=r.is_approx;
    p.pane=0;ed.r=ed.c=ed.scroll=0;
    if(r.status==CALC_OK&&*r.output){
        copyStrSafe(ed.operationResult,sizeof(ed.operationResult),r.output);
        p.savable=slotResultParse(ed);
    }else{
        copyStrSafe(ed.operationResult,sizeof(ed.operationResult),r.status==CALC_ERR_ABORTED?
           UI_TR("Cancelled","已取消"):r.status==CALC_ERR_RESULT_TOO_LARGE?UI_TR("Result too large; use Calc","结果过大，请用计算"):UI_TR("Calculation failed","计算失败"));
        p.approximate=false;p.pane=1;
    }
    st->dirty_mask=CALC_DIRTY_FULL;refreshIndicators(st,false);
}
static bool emitBuiltMatrix(GridEditor &ed) {
    auto &g=ed.data;auto &p=ed.ops;char diagonal[26]="1";
    if(p.other==2){double v;if(!transfer::scalar(ed.operationResult,strlen(ed.operationResult),diagonal,v))return false;}
    const unsigned n=p.pane;g.rows=g.cols=uint8_t(n);if(n<1||n>5)return false;
    memset(g.cells,0,sizeof(g.cells));char *out=ed.operationResult;*out++='[';
    for(unsigned i=0;i<n;++i){
        if(i)*out++=',';*out++='[';
        for(unsigned j=0;j<n;++j){
            if(j)*out++=',';
            const char *v=i==j&&p.other!=1?diagonal:"0";
            strcpy(g.cell(i,j),v);const size_t k=strlen(v);
            if(size_t(out-ed.operationResult)+k+3>=sizeof(ed.operationResult))return false;
            memcpy(out,v,k);out+=k;
        }
        *out++=']';
    }
    *out++=']';*out=0;p.savable=true;p.approximate=false;p.pane=0;ed.r=ed.c=ed.scroll=0;p.view=workbook::View::Result;return true;
}
static inline bool moveSlot2x5(uint8_t &slot, uint32_t key) {
    const int dir = key == KEY_LEFT ? -1 : key == KEY_RIGHT ? 1 : key == KEY_UP ? -2 : key == KEY_DOWN ? 2 : 0;
    if (!dir) return false;
    slot = uint8_t(datum::PageCursor::movePaged(slot, 9, 2, 10, dir, false, false).index);
    return true;
}
__attribute__((noinline)) static bool slotOperationKey(CalcState *st,uint32_t key) {
    using View=workbook::View;
    auto &ed=st->grid;auto &p=ed.ops;auto &g=ed.data;
    st->dirty_mask=CALC_DIRTY_FULL;st->toast_until_ms=0;
    if(!p.active){p.start(g.slot);return false;}
    const int digit=study::digit(key);
    const bool back=key==KEY_F6||key==KEY_ON;
    if(p.view==View::Pending){if(key==KEY_ON&&st->engine.isBusy())st->engine.abortCurrent();return false;}
    if(p.view==View::Menu) {
        if(back){p.active=false;return false;}
        if(g.matrix&&key==KEY_F4){
            if(!g.sizes[g.slot]||g.sizes[g.slot]==255)setToast(st,UI_TR("Select a saved matrix","请先选择已保存矩阵"));
            else {CalcPySelectMatrix(g.slot+1);setToast(st,UI_TR("Set source. Open APPS 2","已选来源，打开应用2"));}
            return false;
        }
        if(key==KEY_F1||key==KEY_F2){p.turn(g.matrix,key==KEY_F1?-1:1);return false;}
        if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){
            p.moveMenu(g.matrix,key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-2:2);return false;
        }
        bool select=key==KEY_F5||key==KEY_ENTER;
        if(digit>=0&&digit<=9){unsigned slot=digit==0?9U:unsigned(digit-1);unsigned at=p.page(g.matrix)*10U+slot;if(at<p.count(g.matrix)){p.select(g.matrix,at);select=true;}}
        if(select){
            if(p.choice(g.matrix).rule==workbook::Rule::Generate){p.pane=0;p.view=View::BuildMenu;return false;}
            p.openOperands(g.matrix,g.slot);
            study::slotDefault(g,p,g.slot);
        }
        return false;
    }
    if(p.view==View::BuildMenu){
        if(back){p.view=View::Menu;return false;}
        if(key==KEY_LEFT||key==KEY_RIGHT)p.pane=(p.pane^(1U))%3U;
        else if(key==KEY_UP||key==KEY_DOWN)p.pane=uint8_t((p.pane+(key==KEY_UP?1U:2U))%3U);
        else if(digit>=1&&digit<=3){p.pane=uint8_t(digit-1);p.other=p.pane;p.pane=2;strcpy(ed.operationResult,"2");p.view=View::BuildForm;}
        else if(key==KEY_F5||key==KEY_ENTER){p.other=uint8_t(p.pane%3U);p.pane=2;strcpy(ed.operationResult,"2");p.view=View::BuildForm;}
        return false;
    }
    if(p.view==View::BuildForm){
        if(back){p.view=View::BuildMenu;return false;}
        if(key==KEY_F1||key==KEY_F2||key==KEY_LEFT||key==KEY_RIGHT){
            const int n=int(p.pane)+(key==KEY_F1||key==KEY_LEFT?-1:1);if(n>=1&&n<=5)p.pane=uint8_t(n);
        }else if(key==KEY_F5||key==KEY_ENTER){
            const uint8_t slot=g.slot;
            if(!emitBuiltMatrix(ed))setToast(st,UI_TR("Check size and diagonal","检查大小和对角值"));
            else p.other=uint8_t((slot+1)%9);
        }else if(p.other!=2&&digit>=1&&digit<=5)p.pane=uint8_t(digit);
        else if(p.other==2){
            char *v=ed.operationResult;const size_t n=strlen(v);
            if(key==KEY_BACKSPACE){if(n)v[n-1]=0;}
            else if(key==KEY_F3)v[0]=0;
            else if((digit>=0||key==KEY_DOT||key==KEY_NEGATIVE||key==KEY_SUBTRACTION)&&n<24){v[n]=digit>=0?char('0'+digit):key==KEY_DOT?'.':'-';v[n+1]=0;}
        }
        return false;
    }
    if(p.view==View::Destination){
        if(back){g.slot=p.pane&15;p.pane&=0xf0;p.view=View::Result;return false;}
        if(digit>=1&&digit<=9)g.slot=uint8_t(digit-1);
        else if(moveSlot2x5(g.slot,key)){}
        else if(key==KEY_F5||key==KEY_ENTER){
            if(!p.savable||!slotResultParse(ed)){setToast(st,UI_TR("Result cannot be stored","结果不可存入"));return false;}
            p.view=View::Saving;if(!requestGrid(st,GRID_SAVE)){p.view=View::Destination;return false;}
        }
        return false;
    }
    if(p.view==View::Result){
        if(key==KEY_F2&&p.savable&&g.matrix){p.toggleDetail();return false;}
        if(key==KEY_F4&&g.matrix&&p.savedResult()){
            g.slot=uint8_t(p.savedResult()-1);st->last_slot[true]=g.slot;
            p.start(g.slot);return false;
        }
        if(back||key==KEY_F4){p.pane=0;if(p.direct)p.active=false;else p.view=p.choice(g.matrix).rule==workbook::Rule::Generate?View::Menu:View::Operands;return false;}
        if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT){
            if(p.savable&&g.matrix){
                if(key==KEY_UP||key==KEY_DOWN)ed.r=(ed.r+g.rows+(key==KEY_UP?-1:1))%g.rows;
                else ed.c=(ed.c+g.cols+(key==KEY_LEFT?-1:1))%g.cols;
            }else{
                int pos=ed.scroll+(key==KEY_UP||key==KEY_LEFT?-40:40);
                ed.scroll=pos<0?0:pos>=int(strlen(ed.operationResult))?ed.scroll:pos;
            }
            return false;
        }
        if(p.resultDetail()==1&&!p.savable)return false;
        if(p.savable&&digit>=1&&digit<=9){
            const uint8_t original=g.slot;
            p.pane=uint8_t((p.pane&0xf0)|original);g.slot=uint8_t(digit-1);
            if(g.sizes[g.slot]){p.view=View::Destination;return false;}
            if(!slotResultParse(ed)){g.slot=original;p.pane&=0xf0;setToast(st,UI_TR("Result cannot be stored","结果不可存入"));return false;}
            p.view=View::Saving;
            if(!requestGrid(st,GRID_SAVE)){g.slot=original;p.pane&=0xf0;p.view=View::Result;}
            return false;
        }
        if(key==KEY_F1){copyUiValue(st,ed.operationResult,UI_TR("Result copied","已复制结果"));return false;}
        if(key==KEY_F3){
            if(insertStudyText(st,ed.operationResult,0)==study::Error::None)returnToCalc(st);
            else setToast(st,UI_TR("Editor full","编辑区已满"));
        }else if(key==KEY_F5&&p.savable){
            p.pane=uint8_t((p.pane&0xf0)|g.slot);p.view=View::Destination;g.slot=uint8_t((g.slot+1)%9);
            for(unsigned i=0;i<9;++i){const uint8_t j=uint8_t((unsigned(g.slot)+i)%9);if(!g.sizes[j]){g.slot=j;break;}}
        }
        return false;
    }
    if(p.view!=View::Operands)return false;
    const bool power=p.choice(g.matrix).rule==workbook::Rule::Power;
    if(power){
        if(key==KEY_F1){p.pane=p.pane?0:1;return false;}
        if(p.pane){
            int n=int(p.other)-99;
            if(key==KEY_ON||key==KEY_BACKSPACE){p.other=99;p.pane=1;return false;}
            if(key==KEY_NEGATIVE||key==KEY_SUBTRACTION){p.other=uint8_t(99-n);return false;}
            if(digit>=0){
                int magnitude=p.pane==1?digit:abs(n)*10+digit;
                if(magnitude<=99){p.other=uint8_t(99+(n<0?-magnitude:magnitude));p.pane=2;}
                else setToast(st,UI_TR("Exponent -99..99","指数限于 -99..99"));
                return false;
            }
            if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT){
                n+=key==KEY_UP||key==KEY_RIGHT?1:-1;if(n>=-99&&n<=99)p.other=uint8_t(99+n);
                return false;
            }
        }
    }
    if(back||key==KEY_MATH){p.pane=0;p.view=View::Menu;return false;}
    if(key==KEY_F1&&p.choice(g.matrix).two()){g.slot=p.flip(g.slot);return false;}
    if(key==KEY_F2){p.view=View::Menu;return false;}
    if(digit>=1&&digit<=9){g.slot=uint8_t(digit-1);return false;}
    if(moveSlot2x5(g.slot,key))return false;
    st->last_slot[g.matrix]=g.slot;
    if(key==KEY_F3){return true;} // edit the focused operand; retain the operation on save/back
    if(key!=KEY_F4&&key!=KEY_F5&&key!=KEY_ENTER)return false;
    const char *issue=study::slotIssue(g,p);if(issue){setToast(st,issue);return false;}
    if(g.matrix&&p.choice(true).rule==workbook::Rule::Augmented){
        if(key==KEY_F4)return false;const uint8_t slot=g.slot;
        if(!openLinearTarget(st))return false;auto &e=st->desk.sheet;e.pick=slot;e.cursor=1;
        GridBox request;if(!request){setToast(st,UI_TR("Out of memory","内存不足"));return false;}
        request->cmd=GRID_READ;request->matrix=true;request->slot=slot;
        if(st->engine.beginGrid(*request,st->deg_mode))e.cursor=2;else setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return false;
    }
    char text[32];
    if(!p.emit(g.matrix,g.slot,text)){setToast(st,UI_TR("Check slots","请检查各项输入"));return false;}
    if(key==KEY_F4){
        // pinv is a workspace command, not a reserved CAS identifier. A
        // formula inserted inside an existing expression would silently
        // become an unevaluated symbolic call. Evaluate first; the result
        // page can insert the actual matrix or save it into a slot.
        if(g.matrix&&p.item==17){setToast(st,UI_TR("Eval then insert result","求值后插入结果"));return false;}
        if(insertStudyText(st,text,0,strchr(text,'+')||strchr(text,'-'))==study::Error::None)returnToCalc(st);
        else setToast(st,UI_TR("Editor full","编辑区已满"));
    }else{p.pane=0;p.savable=false;if(startEval(st,text,st->approx_mode))p.view=View::Pending;}
    return false;
}


static void useGrid(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    const char *op = "";
    char name[3], expr[24];
    g.name(name);
    snprintf(expr, sizeof(expr), "%s%s%s", op, name, *op ? ")" : "");
    if (key == KEY_F4 && st->editor.len + strlen(expr) >= sizeof(st->editor.buf)) {
        setToast(st, UI_TR("Editor full","编辑区已满"));
        return;
    }
    if (ed.editing && (ed.dirty || !g.sizes[g.slot])) {
        ed.after_save = key;
        requestGrid(st, GRID_SAVE);
        return;
    }
    if (!g.sizes[g.slot]) { setToast(st, UI_TR("Empty slot","此槽为空")); return; }
    if (key == KEY_F4) {
        if (!editorInsert(&st->editor, expr, 0, CALC_ED_VIS_CHARS)) {
            setToast(st, UI_TR("Editor full","编辑区已满"));
            return;
        }
        returnToCalc(st);
    }else if(startEval(st,expr,st->approx_mode)){
        ed.editing=false;ed.ops.start(g.slot);ed.ops.direct=true;ed.ops.view=workbook::View::Pending;
        st->dirty_mask=CALC_DIRTY_FULL;
    }
}


bool finishGrid(CalcState *st) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    ed.pending = false;
    st->dirty_mask = CALC_DIRTY_FULL;
    refreshIndicators(st, false);
    if (ed.ops.active && ed.ops.view == workbook::View::Saving) {
        auto &p = ed.ops;
        const unsigned saved = g.slot;
        g.slot = p.pane & 15;
        p.pane &= 0xf0;
        p.view = workbook::View::Result;
        if (g.error == GRID_OK) {
            if (g.matrix) p.markSaved(saved);
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("%c%u saved","%c%u 已保存"), g.matrix ? 'M' : 'L', saved+1);
            setToast(st, st->scratch);
        } else setToast(st, UI_TR("Save failed; result kept","保存失败，保留结果"));
        p.savable = slotResultParse(ed);
        return true;
    }
    if (g.cmd == GRID_STATS && g.error != GRID_RESTORE_FAILED && g.error != GRID_CANCELLED) {
        if (g.error == GRID_OK) {
            memcpy(&ed.report, g.cells, sizeof(ed.report));
            if (ed.role == GridRole::ImportFromList) {
                double v[24];
                unsigned n = ed.report.n;
                for (unsigned i = 0; i < n; ++i) v[i] = ed.report.pair[i][0];
                // The shared transfer owns both the transaction and the
                // return to the worksheet, including a precise refusal.
                (void)importBookColumn(st, v, n);
                return false;
            }
            st->toast_until_ms = 0;
        } else {
            if (g.error == GRID_LENGTH)
                snprintf(st->scratch, sizeof(st->scratch), UI_TR("L%d: need same length as L%d","L%d 需与 L%d 等长"), g.cols, g.slot+1);
            else if (g.error == GRID_BAD_SHAPE)
                snprintf(st->scratch, sizeof(st->scratch), UI_TR("L%d: need 1-24 numbers","L%d 需含 1-24 个数"), g.cols);
            else
                snprintf(st->scratch, sizeof(st->scratch), g.error == GRID_PRECISION ?
                         UI_TR("L%d[%d]: outside precision","L%d[%d] 超出精度") :
                         UI_TR("L%d[%d]: need a finite real","L%d[%d] 需有限实数"), g.cols, g.rows);
            setToast(st, st->scratch);
        }
        return false;
    }
    if (g.error != GRID_OK) {
        ed.after_save = 0;
        if (g.cmd == GRID_INDEX) closePopup(st);
        setToast(st, g.error == GRID_RESTORE_FAILED ? UI_TR("VARS read failed - reopen Calc","变量读取失败，请重新打开") :
                     g.error == GRID_SLOT_LIMIT ? UI_TR("M/L too large - simplify or clear","M/L 太大，请简化或清空") :
                     g.error == GRID_NO_MEMORY ? UI_TR("Low memory - not saved","内存不足，未保存") :
                     g.error == GRID_IO ? UI_TR("Save failed - check storage","保存失败，检查存储") :
                     g.error == GRID_CANCELLED ? UI_TR("Cancelled","已取消") :
                     g.error == GRID_BAD_SHAPE ? UI_TR("Cannot edit - use VARS","无法编辑，请用 VARS") :
                     g.error == GRID_TOO_LONG ? UI_TR("Cell result too large","单元格结果过大") : UI_TR("Check cell values","请检查单元格数值"));
        return false;
    }
    st->toast_until_ms = 0;
    if (g.cmd == GRID_INDEX && (ed.role == GridRole::ImportFromList || ed.role == GridRole::ExportToList)) return false;
    if (g.cmd == GRID_READ) {
        ed.editing = true;
        ed.r = ed.c = ed.scroll = 0;
    }
    if (g.cmd == GRID_SAVE && ed.role == GridRole::ExportToList) {
        showBook(st);
        setToast(st, UI_TR("Saved to list","已保存至列表"));
        return false;
    }
    if (g.cmd != GRID_SAVE && g.cmd != GRID_CLEAR) return false;
    ed.dirty = ed.editing = false;
    if (g.cmd == GRID_SAVE && ed.after_save) {
        const uint32_t key = ed.after_save;
        ed.after_save = 0;
        useGrid(st, key);
    } else {
        snprintf(st->scratch, sizeof(st->scratch), g.cmd == GRID_SAVE ?
                 UI_TR("%c%d saved","%c%d 已保存") : UI_TR("%c%d cleared","%c%d 已清空"),
                 g.matrix ? 'M' : 'L', g.slot+1);
        setToast(st, st->scratch);
    }
    return true;
}

bool gridDecision(CalcState *st, uint32_t key, bool repeat) {
    GridEditor &ed = st->grid;
    if (ed.decisionGate == GRID_RETURNING) return true;
    const bool bookPrompt = bookDecisionPending(st);
    if (!gridNeedsDecision(ed.confirm) && !bookPrompt) return false;
    if (repeat) return true;
    const bool yes = key == KEY_F5 || key == KEY_ENTER;
    const bool leave = key == KEY_HOME || key == KEY_APPS;
    if (yes) {
        if (!(ed.decisionGate & GRID_ARMED) ||
            (ed.decisionGate & (key == KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER))) return true;
    } else if (!leave && key != KEY_F6 && key != KEY_ON) return true;

    ed.confirm = GRID_PROMPT_NONE;
    ed.decisionGate = GRID_RETURNING;
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (bookPrompt) {
        auto &b = *st->book;
        if (b.drop) { if (yes) b.erase(); else b.drop = false; }
        else if (b.page == 15) {
            if (yes && b.clearColumn()) { b.page = 0; setToast(st, UI_TR("Column cleared; undo in menu","已清列，菜单可撤销")); }
            else { b.page = 3; if (yes) setToast(st, UI_TR("No change; check RAM or lock","未改数据，请检查内存或锁定")); }
        } else if (b.page == 9) {
            if (yes) {
                if (b.applyFormula()) setToast(st, UI_TR("Column applied; undo in menu","列已应用，菜单可撤销"));
                else { b.page = b.columnState->method ? 17 : 8; setToast(st, UI_TR("No change; retry preview","未改数据，请重新预览")); }
            } else { b.columnState->discardPreview(); b.page = b.columnState->method ? 17 : 8; }
        }
        return true;
    }
    if (yes) {
        if (ed.editing) ed.dirty = ed.editing = false;
        else requestGrid(st, GRID_CLEAR);
    } else if (leave && ed.dirty) setToast(st, UI_TR("F5: Save    F6: Back","F5 保存 F6 返回"));
    return true;
}

// Import/export pickers explicitly own their different number-key contracts.
__attribute__((noinline)) static void listTransferKey(CalcState *st,uint32_t key){
    auto &ed=st->grid;auto &g=ed.data;
    if(key==KEY_F6||key==KEY_ON){showBook(st);return;}
    if(ed.role==GridRole::ExportToList){
        st->dirty_mask=CALC_DIRTY_FULL;st->toast_until_ms=0;
        int d=keyToDigitIndex(key);
        if(d>=0&&d<9)g.slot=d;
        else if(moveSlot2x5(g.slot,key)){}
        else if(key==KEY_F5||key==KEY_ENTER){
            if(g.sizes[g.slot]){setToast(st,UI_TR("Choose empty list","请选择空列表"));return;}
            auto &b=*st->book;if(!b.n||b.n>24){setToast(st,UI_TR("List accepts 1-24 rows","列表仅支持1-24行"));return;}
            for(unsigned i=0;i<b.n;++i){double v=b.value(i,b.col);if(!std::isfinite(v)){setToast(st,UI_TR("Column incomplete","本列不完整"));return;}char t[32];calc_decimal::format(t,v,17);if(strlen(t)>=sizeof(g.cells[i])){setToast(st,UI_TR("Value too long","数值过长"));return;}strcpy(g.cells[i],t);}
            g.rows=b.n;g.cols=1;requestGrid(st,GRID_SAVE);return;
        }return;
    }
    {
        const int d=keyToDigitIndex(key);
        const bool pick=d>=0&&d<9;
        // Imported slot badges do not change under SHIFT. A displayed
        // digit remains a source selection; non-numeric modifier actions
        // retain their existing handling.
        if(st->shift&&!pick)return;
        const bool move=key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN;
        if(move&&!st->toast_until_ms&&!(st->dirty_mask&~CALC_DIRTY_POPUP))
            markPopupMove(st,g.slot);
        else st->dirty_mask=CALC_DIRTY_FULL;
        st->toast_until_ms=0;
        if(pick)g.slot=uint8_t(d);
        else if(moveSlot2x5(g.slot,key)){}
        if(pick||key==KEY_F5||key==KEY_ENTER||key==KEY_NUM){
            // Refuse before issuing a CAS statistics job when the known
            // destination cannot accept any source. The common transaction
            // rechecks both constraints after reading a valid list.
            auto &b=*st->book;
            if(b.loadBlocked||b.dirty||b.editingCell||!b.emptyColumn(b.col)){
                const char *msg=b.loadBlocked?UI_TR("Read failed. Save locked","读取失败，不可保存"):
                    (b.dirty||b.editingCell)?UI_TR("Finish Data cell edit first","请先完成数据格编辑"):
                    UI_TR("Choose an empty table column","请选择空数据列");
                showBook(st);setToast(st,msg);return;
            }
            if(g.sizes[g.slot]<1||g.sizes[g.slot]>24)
                setToast(st,UI_TR("Need list of 1-24 numbers","需含1-24个数的列表"));
            else {st->last_slot[0]=g.slot;g.cols=0;requestGrid(st,GRID_STATS);}
        }
        return;
    }
}
// Structural row/column edits are distinct from selection, draw damage and commit.
__attribute__((noinline)) static void editGridCell(CalcState *st,uint32_t key){
    auto &ed=st->grid;auto &g=ed.data;
    if (g.matrix && (key == KEY_F1 || key == KEY_F2)) {
        uint8_t &n = key == KEY_F1 ? g.rows : g.cols;
        if (st->shift ? n == 1 : n == 5) {
            setToast(st, st->shift ? UI_TR("Minimum 1","至少保留一项") : UI_TR("Max 5 - SHIFT to shrink","最多 5 项，SH 删减"));
            return;
        }
        if (st->shift) {
            // Cropping removes cells from the draft. Expanding later in
            // the same edit must not silently resurrect their old values.
            --n;
            if (key == KEY_F1) {
                for (int col = 0; col < g.cols; ++col) g.cell(n, col)[0] = 0;
            } else {
                for (int row = 0; row < g.rows; ++row) g.cell(row, n)[0] = 0;
            }
        } else ++n;
        if (ed.r >= g.rows) ed.r = g.rows - 1;
        if (ed.c >= g.cols) ed.c = g.cols - 1;
        ed.dirty = true;
    } else if (!g.matrix && (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1))) {
        if (g.rows == 24) { setToast(st, UI_TR("Max 24 items","最多 24 项")); return; }
        if (key == KEY_F1 && st->shift) {
            memmove(g.cells[ed.r+1], g.cells[ed.r], (g.rows-ed.r)*sizeof(g.cells[0]));
            ++g.rows;
            g.cells[ed.r][0] = 0;
            ed.dirty = true;
        } else {
            g.cells[g.rows][0] = 0;
            ed.r = g.rows++;
        }
    } else if (!g.matrix && key == KEY_F2) {
        if (g.rows > 1) {
            --g.rows;
            memmove(g.cells[ed.r], g.cells[ed.r+1], (g.rows-ed.r)*sizeof(g.cells[0]));
            if (ed.r == g.rows) --ed.r;
            if (ed.scroll && ed.scroll+5 > g.rows) --ed.scroll;
        } else g.cells[0][0] = 0;
        ed.dirty = true;
    } else if (key == KEY_ENTER) {
        if (++ed.c >= g.cols) { ed.c = 0; ed.r = (ed.r+1)%g.rows; }
    } else if (st->shift && key == KEY_UP) ed.r = 0;
    else if (st->shift && key == KEY_DOWN) ed.r = g.rows-1;
    else if (!g.matrix && (key == KEY_LEFT || key == KEY_RIGHT)) {
        const int step = key == KEY_RIGHT ? 5 : -5;
        ed.r += step;
        if (ed.r < 0) ed.r = 0;
        if (ed.r >= g.rows) ed.r = g.rows-1;
        ed.scroll += step;
        if (ed.scroll > g.rows-5) ed.scroll = g.rows-5;
        if (ed.scroll < 0) ed.scroll = 0;
    } else if (key == KEY_RIGHT) ed.c = (ed.c+1)%g.cols;
    else if (key == KEY_LEFT) ed.c = (ed.c+g.cols-1)%g.cols;
    else if (key == KEY_UP) ed.r = (ed.r+g.rows-1)%g.rows;
    else if (key == KEY_DOWN) ed.r = (ed.r+1)%g.rows;
    else {
        char *cell = g.cell(ed.r, ed.c);
        size_t before = strlen(cell);
        if (handleSimpleCellInput(st, cell, sizeof(g.cells[0]), key)) {
            if (strlen(cell) != before) ed.dirty = true;
        } else if (key == KEY_SIN || key == KEY_COS || key == KEY_TAN ||
                   key == KEY_LN || key == KEY_LOG || key == KEY_COMMA ||
                   (st->shift && (key == KEY_XY || key == KEY_NEGATIVE || key == KEY_ABC ||
                    key == KEY_PLUS || key == KEY_SUBTRACTION || key == KEY_MULTIPLICATION ||
                    key == KEY_DIVISION || key == KEY_DOT || keyToDigitIndex(key) >= 0))) {
            // ALPHA mappings and supported SHIFT functions were handled above.
            rejectFieldKey(st, UI_TR("Not supported in cells","单元格不支持此操作"));
        }
    }
    revealGridRow(ed);
}
// Matrix/list slot dispatch. The sheet has its own independently linked owner.
void gridKey(CalcState *st, uint32_t key) {
    GridEditor &ed = st->grid;
    CalcGrid &g = ed.data;
    if (ed.pending) return;
    if(ed.historyStage==2)return; // preview must be presented before a save key
    if(ed.historyStage==1) {
        const int digit=keyToDigitIndex(key);
        if(key==KEY_F6||key==KEY_ON){closePopup(st);refreshIndicators(st,false);return;}
        if(digit>=0&&digit<9)g.slot=uint8_t(digit);
        else if(!st->shift){
            if(moveSlot2x5(g.slot,key)){}
            else if(key==KEY_F5||key==KEY_ENTER){
                g.rows=uint8_t(ed.r);g.cols=uint8_t(ed.c);ed.r=ed.c=ed.scroll=0;
                ed.historyStage=2;ed.editing=ed.dirty=true;
                st->last_slot[true]=g.slot;
                setToast(st,g.sizes[g.slot]?UI_TR("Preview only; Save replaces slot","仅预览；保存才替换矩阵"):UI_TR("Preview only; Save creates slot","仅预览；保存才创建矩阵"));
            }
        }
        st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    if(ed.role==GridRole::Workbook && st->book) { workbookKey(st,key); return; }
    if(ed.role==GridRole::ImportFromList||ed.role==GridRole::ExportToList){listTransferKey(st,key);return;}
    if (!ed.editing && !ed.confirm &&
        (ed.ops.active || ((key==KEY_MATH||key==KEY_F3||(!g.matrix&&key==KEY_NUM)) && !st->shift))) {
        if (!slotOperationKey(st,key==KEY_NUM?KEY_F3:key)) return;
        key=KEY_F1; // existing slot editor incl. read, save and confirmation
    }
    if(key==KEY_ON&&!ed.confirm){
        // ON clears a selected editable field (as in Calc). A slot
        // directory has no field to clear: return through its actual owner
        // just like F6, rather than trapping the user until Back is pressed.
        if(ed.editing){
            char *cell=g.cell(ed.r,ed.c);if(*cell){cell[0]=0;ed.dirty=true;st->dirty_mask=CALC_DIRTY_FULL;}
            return;
        }
        key=KEY_F6;
    }
    const bool advance = ed.editing && key == KEY_ENTER && (g.matrix || ed.r + 1 < g.rows);
    const bool move = advance || key == KEY_LEFT || key == KEY_RIGHT || key == KEY_UP || key == KEY_DOWN;
    // Once the unsaved marker is visible, typing affects only one cell.
    // A queued move may have changed a different cell in the same frame.
    const bool cell_edit = ed.editing && ed.dirty && !(st->dirty_mask & CALC_DIRTY_POPUP) &&
        key != KEY_F1 && key != KEY_F2 && key != KEY_F3 && key != KEY_F4 &&
        key != KEY_F5 && key != KEY_F6 && key != KEY_ENTER;
    // A single empty tail changes the length label, scrolling window
    // and selection. Existing cell contents and the plot below are intact.
    const bool append = ed.editing && !g.matrix && !st->shift && !st->dirty_mask &&
        (key == KEY_F1 || (key == KEY_ENTER && ed.r == g.rows-1));
    if ((move || cell_edit || append) && !ed.confirm && !st->toast_until_ms)
        markPopupMove(st, !ed.editing ? g.slot : g.matrix ? 5*ed.r + ed.c : ed.r, ed.scroll);
    else st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (ed.confirm == GRID_PROMPT_OMIT) {
        // ENTER normally advances. Never accept a second queued F5 until
        // the prompt has been presented between the two keypresses.
        if (key == KEY_F5 && ed.omit_shown) {
            ed.confirm = GRID_PROMPT_NONE;
            requestGrid(st, GRID_SAVE, true);
        } else if (key == KEY_F6 || key == KEY_ENTER) {
            ed.confirm = GRID_PROMPT_NONE;
            ed.after_save = 0;
        }
        return;
    }
    if (ed.confirm) return;  // destructive choices belong to gridDecision
    if (st->shift && !ed.editing && (key==KEY_F1 || key==KEY_F2 || key==KEY_RIGHTBRACKET)) {
        const char *src=key==KEY_F2 ? lastCard(st) : st->clipboard;
        if (g.sizes[g.slot]) setToast(st,UI_TR("Select an empty slot first","请先选一个空位"));
        else if (!*src) setToast(st,UI_TR("Nothing to import","没有可读取的内容"));
        else if (!transfer::grid(src,g))
            setToast(st,g.matrix?UI_TR("Need numeric matrix up to 5 x 5","需至多 5 x 5 的数值矩阵"):UI_TR("Need list of 1-24 numbers","需含 1-24 个数的列表"));
        else {
            ed.r=ed.c=ed.scroll=ed.op=0;
            ed.editing=ed.dirty=true;
            ed.after_save=0;
            st->alpha=0;
            setToast(st,UI_TR("Draft from text. F5 saves","已读取文本，按 F5 保存"));
        }
        return;
    }
    if (st->shift && ed.editing && key==KEY_LEFTBRACKET){
        copyUiValue(st,g.cell(ed.r,ed.c),UI_TR("Cell copied. Shift + ) to paste","已复制单元格，SH+) 粘贴"));
        return;
    }
    if (st->shift && ed.editing && key==KEY_RIGHTBRACKET) {
        char *cell=g.cell(ed.r,ed.c),token[26];
        st->dirty_mask=CALC_DIRTY_FULL;
        if (*cell) rejectFieldKey(st,UI_TR("Clear cell: SH+BS","SH+BS 清空此格"));
        else if (!transfer::cell(st->clipboard,strlen(st->clipboard),token,g.matrix))
            rejectFieldKey(st,g.matrix?UI_TR("Need real or complex number","需实数或复数"):UI_TR("Need number or fraction","请输入数值或分数"));
        else { strcpy(cell,token);ed.dirty=true; }
        return;
    }
    if (key == KEY_F6) {
        if (!ed.editing) {
            // An ordinary F6 leaves at the real owner, without constructing a phantom menu.
            if(ed.returnTarget==DataReturnTarget::Desktop)finishCalcExit(st,CALC_EXIT_HOME);
            else if(ed.returnTarget==DataReturnTarget::Plot)reopenDataGraph(st);
            else closePopup(st);
        }
        else if (ed.dirty) ed.confirm = GRID_PROMPT_DELETE;
        else ed.editing = false;
        return;
    }
    if(key==KEY_F3&&g.matrix&&ed.editing&&!st->shift){
        key=KEY_2;st->shift=1; // use the existing bounded imaginary-unit input
    }else if(key==KEY_F3||(g.matrix&&ed.editing&&key==KEY_MATH&&!st->shift&&!st->alpha)){
        if(ed.dirty||!g.sizes[g.slot])setToast(st,UI_TR("Save or cancel edit first","请先保存或取消编辑"));
        else {ed.editing=false;ed.ops.start(g.slot);st->dirty_mask=CALC_DIRTY_FULL;}
        return;
    }
    if (key == KEY_F4 || (key == KEY_F5 && (!ed.editing || st->shift))) {
        useGrid(st, key);
        return;
    }
    if (!ed.editing) {
        int digit = keyToDigitIndex(key);
        bool direct = digit >= 0 && digit < 9;
        if (direct) g.slot = digit;
        moveSlot2x5(g.slot, key);
        st->last_slot[g.matrix] = g.slot;
        if (key == KEY_F2 || key == KEY_BACKSPACE) {
            if (g.sizes[g.slot]) ed.confirm = GRID_PROMPT_DELETE;
            else setToast(st, UI_TR("Empty slot","此槽为空"));
        } else if (direct || key == KEY_ENTER || key == KEY_F1) {
            if (g.sizes[g.slot] == 255) setToast(st, UI_TR("Cannot edit - use VARS","无法编辑，请用 VARS"));
            else if (g.sizes[g.slot]) requestGrid(st, GRID_READ);
            else {
                memset(g.cells, 0, sizeof(g.cells));
                g.rows = g.cols = g.matrix ? 2 : 1;
                ed.editing = true;
                ed.r = ed.c = ed.scroll = 0;
            }
        }
        return;
    }
    if (key == KEY_F5) {
        ed.after_save = 0;
        if (ed.dirty || !g.sizes[g.slot]) requestGrid(st, GRID_SAVE);
        else ed.editing = false;
        return;
    }
    editGridCell(st,key);
}

} // namespace calc_internal
