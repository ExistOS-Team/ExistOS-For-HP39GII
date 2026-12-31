#include "../sheet/SheetHost.h"
#include "CalcInternal.h"
#include "graphics/KeyHold.h"
#include "graphics/UI_build_stamp.h"
#include "CalcPaintInternal.h"
#include "CalcPageInput.h"
#include "CalcNaturalTokens.h"
#include "CalcLinearMath.h"
#include "CalcEquation.h"
#include "CalcResultRows.h"
#include "CalcHistoryCodec.h"
#include "CalcOptional.h"
#include "CalcEditorActions.h"
#include "CalcConstantTokens.h"
#include "CalcDirectoryCard.h"
#include "CalcPickerUi.h"
#include "CalcPopupUi.h"
#include "../surface/SurfaceApp.h"
#include "../workbench/InputAssist.h"
#include "../workbench/ComplexImport.h"
#include "FormulaArchive.h"
#include "CalcSession.h"
#include "CalcGraphStore.h"
#include "CalcGraphPrivate.h"
#include "CalcWorkbenchSession.h"
#include "CalcLabArchive.h"
extern "C" __attribute__((weak)) bool CalcPyTakePendingClipboard(char *dst, size_t cap);

#ifdef HP39_TIMING_CARD
uint32_t hp39_last_calc_ms = UINT32_MAX;
#endif

namespace calc_internal {

CalcState *hotCalc = nullptr;
uint8_t pythonMatrixSelection = 0;



// Lowercase for exactly one editor key. Never a persisted setting or a
// replacement for the original lower/upper locks (2 and 1 respectively).

void drainKeyFifo() {
    while (ll_vm_pop_key() != 0xFFFFFFFFU) {
    }
}

static bool repeatableKey(const CalcState *st,uint32_t key,bool shifted) {
    // Shift+arrows may jump, reorder, or change function. Only the actual
    // graph's Shift chords have an explicitly physical repeat meaning.
    if(shifted&&!(st->mode==MODE_PLOT&&(st->popup==POPUP_NONE||st->popup==POPUP_REGION)))return false;
    if(st->popup==POPUP_MIXED&&st->mixed&&st->mixed->manage)return false; // reorder is a deliberate tap
    if(key_hold::arrow(key))return !(st->popup==POPUP_CATALOG&&st->help_page);
    if(key==KEY_BACKSPACE)return !shifted&&(((st->popup==POPUP_CATALOG||st->popup==POPUP_HISTORY)&&st->cat_query_len)||(st->popup==POPUP_NONE&&
         ((st->mode==MODE_CALC&&st->hist_focus<0)||(st->mode==MODE_SYMB&&st->plot_editing_fx)))||
         (gridPopup(st->popup)&&st->grid.editing));
    return !shifted&&(key==KEY_PLUS||key==KEY_SUBTRACTION)&&st->mode==MODE_PLOT&&st->popup==POPUP_NONE;
}
static bool layerList(const CalcState *st) {
    return st->popup==POPUP_MIXED&&st->mixed&&!st->mixed->manage&&!st->mixed->editing&&
         !st->mixed->choosing&&!st->mixed->window&&!st->mixed->analysis&&!st->mixed->table;
}
static bool fastRepeat(const CalcState *st,unsigned key) {
    return key_hold::vertical(key)&&((st->popup==POPUP_NONE&&st->mode==MODE_CALC&&st->hist_focus>=0)||
        st->popup==POPUP_CATALOG||st->popup==POPUP_HISTORY||st->popup==POPUP_VARS||layerList(st));
}

void copyStrSafe(char *dst, size_t dst_sz, const char *src) {
    if (dst == NULL || dst_sz == 0U) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_sz) {
        n = dst_sz - 1U;
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

void refreshIndicators(CalcState *st, bool force) {
    if (st == NULL) return;
    int ind = 0;
    if (st->shift != 0) ind |= INDICATE_LEFT;
    const int alpha=st->popup==POPUP_HISTORY ?
        (st->cat_id==1 ? 2 : st->cat_id==2 ? 1 : 0) : st->alpha;
    if (alpha == 1 || alpha == ALPHA_UPPER_ONCE) ind |= INDICATE_A__Z;
    else if (alpha == 2 || alpha == ALPHA_ONCE) ind |= INDICATE_a__z;
    if (st->engine.isBusy()) ind |= INDICATE_BUSY;

    if (force || ind != st->last_ind_mask) {
        st->last_ind_mask = ind;
        ll_disp_set_indicator(ind, -1);
    }
}

// Selection feedback lives in the editor's status cell, never over a
// history card. The next key or a real toast takes priority. Test the
// active flag separately: millisecond wrap can make a valid deadline 0.
static void endCopyHint(CalcState *st) {
    st->copy_hint=false;
    st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
}

static void expireCopyHint(CalcState *st,uint32_t now) {
    if (st->copy_hint && (int32_t)(now-st->copy_until_ms)>=0) endCopyHint(st);
}

static const char *ramToast(bool view) {
    return view ? UI_TR("F3: view; variable RAM only", "F3 查看；新值仅在内存") :
                  UI_TR("New value only in RAM", "新值仅在内存");
}

void setToast(CalcState *st, const char *msg) {
    if (st == NULL || msg == NULL) return;
    if (st->copy_hint) endCopyHint(st);
    copyStrSafe(st->toast_msg, sizeof(st->toast_msg), msg);
#ifdef EXISTOS_UI_ZH
    // A generated diagnostic can exceed the local buffer. Retire a partial
    // UTF-8 tail rather than display an invalid glyph at the right edge.
    if(UIFontIsLabel(msg)&&strlen(msg)>=sizeof(st->toast_msg)){
        const char *p=UIFontLabelStart(msg),*end=msg+sizeof(st->toast_msg)-1,*last=p;
        while(p<end){(void)UIFontNext(p);if(p>end)break;last=p;}
        st->toast_msg[last-msg]=0;
    }
#endif
    st->toast_until_ms = ll_get_time_ms() + TOAST_DURATION_MS;
    st->dirty_mask |= CALC_DIRTY_HIST;
}

void resetCursorBlink(CalcState *st) {
    if (st == NULL) return;
    st->cursor_visible = true;
    st->last_blink_ms = ll_get_time_ms();
}

void formatCompactNum(double v, char *out, size_t out_sz) {
    if (out == NULL || out_sz == 0U) return;
    if (!isfinite(v)) {
        copyStrSafe(out, out_sz, "undef");
        return;
    }
    double av = fabs(v);
    if (av == 0.0) {
        copyStrSafe(out, out_sz, "0");
        return;
    }
    char value[32];
    calc_decimal::format(value, v, av >= 1e5 || av < 1e-3 ? 3 : 4);
    copyStrSafe(out, out_sz, value);
}





void closePopup(CalcState *st) {
    if (st == NULL) return;
    if (st->popup==POPUP_RECURRENCE) st->alpha=st->rec.savedAlpha;
    if (st->popup==POPUP_DESK) {
        st->form_damage=0;
        if(st->desk.page==study::Solver&&st->linearDraft)st->desk.sheet.snapshot(*st->linearDraft);
        study::releaseEngineering(st->desk);
    }
    st->shift = 0;
    st->popup = POPUP_NONE;
    st->calcTabs.clearFocus();
    st->dirty_mask = CALC_DIRTY_FULL;
}

// One horizontal formula editor serves native and mixed G objects.


// HOME/explicit tool switch parks the graph, not a Data/Desk/Grid form.
void returnToCalc(CalcState *st) {
    st->activeWork=0;
    if(st->mixed){
        const bool draft=st->mixed->overflowDraftWanted;
        cancelOverflow(st,false,true);
        st->mixed->scalarEdit=false;st->mixed->returnHistory=-1;st->mixed->historyEditorDirect=false;
        if(st->mixed->fieldEditor||draft)st->mixed->leaveEdit();
    }
    closePopup(st);
    st->alpha = 0;
    st->plot_editing_fx = false;
    st->mode = MODE_CALC;
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    resetCursorBlink(st);
    refreshIndicators(st, false);
}

// Never close an owning Desk while moving it into a pocket. The outgoing
// scene's persistent model and anchored draft pointers survive the transfer.
bool stashWork(CalcState *st) {
    if(!st->activeWork)return true;
    leaveGraphForRoot(st);
    const bool desk=st->popup==POPUP_DESK;
    const bool grid=gridPopup(st->popup);
    if(desk||grid) {
        const size_t bytes=desk?sizeof(study::Desk):sizeof(GridEditor);
        auto *p=static_cast<ScenePocket*>(malloc(offsetof(ScenePocket,payload)+bytes));
        if(!p){setToast(st,UI_TR("No RAM; work kept","内存不足，现场保留"));return false;}
        new(p) ScenePocket{};
        p->popup=st->popup;p->selection=st->popup_sel;p->alpha=st->alpha;
        if(desk)new(p->payload) study::Desk{};else new(p->payload) GridEditor{};
        memcpy(p->payload,desk?static_cast<void*>(&st->desk):static_cast<void*>(&st->grid),bytes);
        // Under normal ownership this slot is empty until the active scene moves.
        ScenePocket *&slot=st->scene[st->activeWork-1];
        if(slot){free(p);setToast(st,UI_TR("Work already parked","现场已保留"));return false;}
        slot=p;st->popup=POPUP_NONE;
    }
    st->activeWork=0;
    return true;
}
bool restoreWork(CalcState *st,unsigned route) {
    if(!route||route>8||!st->scene[route-1])return false;
    auto *p=st->scene[route-1];
    if(p->popup==POPUP_DESK){
        new (&st->desk) study::Desk{};
        memcpy(&st->desk,p->payload,sizeof(st->desk));
        st->form_damage=0;
    }
    else {new (&st->grid) GridEditor{};memcpy(&st->grid,p->payload,sizeof(st->grid));}
    st->popup=p->popup;st->popup_sel=p->selection;st->alpha=p->alpha;
    st->activeWork=route;
    st->scene[route-1]=nullptr;free(p);
    st->shift=0;st->ink.width=0;st->dirty_mask=CALC_DIRTY_FULL;refreshIndicators(st,true);
    return true;
}
bool rootReady(const CalcState *st) {
    return !st->engine.isBusy() && !st->eval_pending && !st->vars_pending &&
        !st->purge_pending&&!st->reset_pending&&!st->plot_pending&&!st->plot_compile_queue &&
        !(gridPopup(st->popup)&&st->grid.pending) &&
        !(st->popup==POPUP_DESK&&st->desk.page==study::Solver&&
          st->desk.sheet.importingLines()&&st->desk.sheet.cursor==2);
}

/* ============================================================================
 * Async CAS Evaluation Helpers
 * ============================================================================ */

bool startEval(CalcState *st, const char *expr, bool approx,
                      unsigned eq_target, const char *first,
                      const char *second, bool prepared_editor) {
    if (st == NULL || expr == NULL) return false;
    bool from_editor = prepared_editor || eq_target || expr == st->editor.buf;
    while (*expr == ' ') expr++;
    if (*expr == '\0') return false;

    if (!st->engine.isReady() && !st->engine.isDormant()) {
        setToast(st, UI_TR("CAS initializing...","CAS 正在启动…"));
        return false;
    }
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st, UI_TR("Busy - press [ON] to cancel","请等，按 ON 可取消"));
        return false;
    }

    if (!st->history_loaded) loadHistory(st); // before any result may be appended
    st->engine.setNumberDisplay(config_get_calc_digits(), config_get_calc_scientific());
    // Ordinary submissions only change the BUSY indicator and caret.
    // A live alternate, toast or history selection can change the height or
    // contents of an existing card as retireResultView releases its owner.
    const bool keepHistory=from_editor && st->mode==MODE_CALC &&
        st->popup==POPUP_NONE && st->hist_focus<0 && !st->toast_until_ms &&
        (!st->hist_count || (!st->hist[st->hist_count-1].canFlip() &&
                             !st->hist[st->hist_count-1].canPage()));
    const bool accepted = first ? st->engine.beginEquationEval(expr, approx, st->deg_mode, first, second)
                                : st->engine.beginEval(expr, approx, st->deg_mode);
    if (accepted) {
        // The retry fixed the incomplete draft; don't overlay its valid result.
        if (st->toast_until_ms &&
            (!strcmp(st->toast_msg,UI_TR("Fill the empty field","请先填此处")) ||
             !strncmp(UIFontLabelStart(st->toast_msg),ui_language_zh?"查找：":"Find:",ui_language_zh?9:5)))
            st->toast_until_ms=0;
        st->pending_eq_target = eq_target;
        copyStrSafe(st->pending_expr, sizeof(st->pending_expr), expr);
        retireResultView(st);
        st->eval_pending = true;
        st->eval_from_editor = from_editor;
    } else {
        st->eval_pending = false;
        setToast(st, UI_TR("CAS engine busy","CAS 正在计算"));
    }
    refreshIndicators(st, false);
    st->dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_ED;
    if (!accepted || !keepHistory) st->dirty_mask |= CALC_DIRTY_HIST;
    return st->eval_pending;
}

static bool equationHint(const calc_eq::Info &info, bool two_lines, bool auto_solve,
                         char *out, size_t cap) {
    // The status slot is about 100px in EXACT with a battery display.
    // Use names only if all fit in at most 84px, never a truncated name.
    const char *fallback=nullptr;
    if (!info.rows) {
        if (!two_lines) return false;
        fallback=UI_TR("Fill both eqs","补齐方程");
    } else if (!auto_solve) return false;
    else if (info.domainCheck) fallback=UI_TR("Check domain","检查定义域");
    else if (info.rows==1 && info.count==1) {
        if (strlen(info.vars[0])<=8) {
            const int n=snprintf(out,cap,UI_TR("Solve %.8s","求解 %.8s"),info.vars[0]);
            if (n>=0 && size_t(n)<cap) return true;
        }
        fallback=UI_TR("Solve eq.","求解方程");
    } else if (info.rows==2 && info.count==2) {
        if (strlen(info.vars[0])+strlen(info.vars[1])<=7) {
            const int n=snprintf(out,cap,UI_TR("Solve %.7s,%.7s","求解 %.7s,%.7s"),info.vars[0],info.vars[1]);
            if (n>=0 && size_t(n)<cap) return true;
        }
        fallback=UI_TR("Solve pair","解方程组");
    } else fallback=info.rows==1 ? UI_TR("Choose var.","选择变量") : UI_TR("Need two vars","需要两变量");
    const size_t bytes=strlen(fallback)+1;
    if (bytes>cap) {
        if (cap) out[0]='\0';
        return false;
    }
    memcpy(out,fallback,bytes);
    return true;
}

static bool equationMenu(CalcState *st) {
    if (!config_get_calc_natural() || !config_get_calc_auto_solve() ||
        !calc_eq::analyze(st->editor.buf).rows) return false;
    st->popup = POPUP_EQUATION;
    st->popup_sel = 0;
    st->shift = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

void submitEquation(CalcState *st, bool raw, int target) {
    char prepared[CALC_EXPR_MAX];
    int error;
    const char *expr=prepareMathDraft(st->editor,prepared,error,true);
    if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error)) return;
    const auto info = calc_eq::analyze(expr);
    const bool multiline = strchr(expr, '\n');
    if (multiline && info.rows != 2) {
        setToast(st,UI_TR("Complete both equations","请补齐两个方程"));
        return;
    }
    const bool auto_solve = config_get_calc_auto_solve() && !raw && info.rows;
    if (!auto_solve && !multiline) {
        startEval(st,expr,st->approx_mode,0,nullptr,nullptr,true);
        return;
    }
    if (auto_solve && info.domainCheck) {
        setToast(st,UI_TR("Check domain: Menu > Eq opts or CAS","需检查定义域，菜单→方程"));
        return;
    }
    if (auto_solve && target < 0) {
        if ((info.rows == 1 && info.count != 1) || (info.rows == 2 && info.count != 2)) {
            equationMenu(st);
            return;
        }
        target = 0;
    }
    const unsigned variable = target < 0 ? 0 : unsigned(target);
    char command[CALC_EXPR_MAX];
    if (!calc_eq::command(expr, info, variable, auto_solve, command, sizeof(command))) {
        setToast(st,UI_TR("No room for solve command","求解式超出编辑长度"));
        return;
    }
    // The command is copied to both the async request and the history
    // staging buffer. The editor still owns the original two-line draft.
    startEval(st, command, st->approx_mode, auto_solve ? variable + 1 : 255,
              auto_solve ? info.vars[variable] : nullptr,
              auto_solve && info.rows == 2 ? info.vars[1] : nullptr);
}

static bool evalDraftUnchanged(const CalcState *st) {
    char prepared[CALC_EXPR_MAX];
    EditorClosers omit;
    const auto &ed=st->editor;
    const char *current=ed.buf;
    if (calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit)) {
        calcCopyWithoutOptional(ed.buf,ed.len,omit,prepared);
        current=prepared;
    }
    if (st->pending_eq_target) {
        char command[CALC_EXPR_MAX];
        const bool solve = st->pending_eq_target != 255;
        return calc_eq::command(current, calc_eq::analyze(current),
                                solve ? st->pending_eq_target - 1 : 0, solve,
                                command, sizeof(command)) &&
               strcmp(command, st->pending_expr) == 0;
    }
    while (*current == ' ') ++current;
    return strcmp(current, st->pending_expr) == 0;
}


// F<>D is a display command, never a mode change, eval or history edit.
// The engine supplied both strings at the original evaluation. In DEC the
// second may be a genuine exact form; never rationalise rounded text.
static bool toggleResultView(CalcState *st, int idx) {
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st,UI_TR("F<>D: wait for result","F<>D: 请等待结果"));
        return false;
    }
    if (idx<0 || idx>=st->hist_count) {
        setToast(st,UI_TR("F<>D: calculate a result first","F<>D: 请先算出结果"));
        return false;
    }
    auto &e=st->hist[idx];
    if (idx!=st->hist_count-1 || e.view==CalcHistoryText::View::Archived) {
        setToast(st,idx!=st->hist_count-1 ? UI_TR("F<>D: latest result only","F<>D: 仅限最新结果") : UI_TR("F<>D: need a new result","F<>D: 请先算出新结果"));
        return false;
    }
    if (e.canPage()) {
        if (!calc_result_rows::View::open(st->live_matrix,st->live_shape).payload) {
            setToast(st,UI_TR("F<>D: rows unavailable","F<>D: 无可用结果行"));
            return false;
        }
        st->popup=POPUP_RESULT_ROWS;
        st->popup_sel=0;
        st->toast_until_ms=0;
        st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }
    if (e.matrix==MatrixPreview::Ready) {
        e.view=e.view==CalcHistoryText::View::Original ? CalcHistoryText::View::Other
                                                     : CalcHistoryText::View::Original;
        if (e.is_error) st->dirty_mask|=CALC_DIRTY_SOFT;
    } else if (!e.toggle(e.view)) {
        const char *why=e.is_approx ? UI_TR("F<>D: no exact form saved","F<>D: 未存精确式") : UI_TR("F<>D: no alternate form","F<>D: 无可切换形式");
        switch (e.matrix) {
        case MatrixPreview::NoExact: why=UI_TR("F<>D: no exact form saved","F<>D: 未存精确式"); break;
        case MatrixPreview::Shape: why=UI_TR("F<>D: size or nesting limit","F<>D: 过大或嵌套过深"); break;
        case MatrixPreview::Empty: why=UI_TR("F<>D: no values to convert","F<>D: 无可转换数值"); break;
        case MatrixPreview::Unsupported: why=UI_TR("F<>D: simple real cells only","F<>D: 仅支持简单实数项"); break;
        case MatrixPreview::TooLong: why=UI_TR("F<>D: preview too long","F<>D: 预览太长"); break;
        case MatrixPreview::Range: why=UI_TR("F<>D: unstable or out of range","F<>D: 不稳定或超出范围"); break;
        case MatrixPreview::NoChange: why=UI_TR("F<>D: already numeric","F<>D: 已是数值"); break;
        default: break;
        }
        setToast(st,why);
        return false;
    }
    // A panned input, toast or modal also needs pixels outside the answer.
    const bool isolated=st->mode==MODE_CALC && st->popup==POPUP_NONE &&
                        !st->hist_hscroll && !st->toast_until_ms;
    st->hist_hscroll=0;
    st->toast_until_ms=0;
    st->dirty_mask|=isolated ? CALC_DIRTY_RESULT : CALC_DIRTY_HIST;
    return true;
}

void handleResultView(CalcState *st) {
    toggleResultView(st,st->hist_focus<0 ? st->hist_count-1 : st->hist_focus);
}

void openVarsPopup(CalcState *st) {
    if (st == NULL) return;
    st->shift = 0;
    if (!st->engine.isReady() || st->engine.isBusy() || st->vars_pending ||
        st->purge_pending || !st->engine.beginListVars()) {
        setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        return;
    }
    st->vars_pending = true;
    st->vars_list.count = 0;
    st->popup = POPUP_VARS;
    st->popup_sel = 0;
    st->vars_scroll = 0;
    st->vars_kind=VAR_ALL;st->vars_panel=0;st->vars_select=0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

static bool switchVarsKind(CalcState *st,unsigned kind) {
    if(kind>=VAR_KIND_COUNT||st->vars_pending||st->purge_pending)return false;
    if(kind!=st->vars_kind){
        if(!st->engine.beginListVars(CalcVarKind(kind)))return false;
        st->vars_kind=kind;st->vars_pending=true;st->vars_list.count=0;
        st->popup_sel=st->vars_scroll=0;
    }
    st->vars_panel=0;st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;return true;
}

static void resetPrettyView(CalcState *st) {
    st->pretty_pan_x = st->pretty_pan_y = 0;
    st->pretty_bounds = {};
    st->dirty_mask = CALC_DIRTY_FULL;
}

void openPrettyPopup(CalcState *st, int hist_idx) {
    if (st == NULL || st->hist_count <= 0) {
        setToast(st, UI_TR("No result to view","没有可查看的结果"));
        return;
    }
    if (hist_idx < 0 || hist_idx >= st->hist_count) {
        hist_idx = st->hist_count - 1;
    }
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_PRETTY;
    st->pretty_hist_idx = hist_idx;
    st->pretty_view_mode = 0;
    resetPrettyView(st);
}

void openDesk(CalcState *st) {
    // Only enter from an idle editor or its menu. During the early startup
    // screen the worker may still be loading variables, but cannot produce
    // a VARS/grid reply. Do not reuse the union with any outstanding request.
    if (st->mode!=MODE_CALC || (st->popup!=POPUP_NONE && st->popup!=POPUP_MENU)) return;
    if (st->eval_pending || st->vars_pending || st->purge_pending || st->reset_pending ||
        st->plot_pending || st->plot_compile_queue || st->engine.isBusy()) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS")); return;
    }
    new (&st->desk) study::Desk{};
    st->desk.init(st->deg_mode);
    st->desk.engineeringResume=&st->engineeringResume;
    st->form_damage=0;
    st->popup=POPUP_DESK;
    st->shift=st->alpha=0;
    st->ink.width=0;
    st->toast_until_ms=0;
    refreshIndicators(st,false);
    st->dirty_mask=CALC_DIRTY_FULL;
}

// These transfers keep one confirmed local equation draft, never silently overwrite M.
bool ensureLineDraft(CalcState *st) {
    if(st->linearDraft)return true;
    void *p=malloc(sizeof(study::SolverDraft));
    if(!p){setToast(st,UI_TR("No RAM for equation draft","方程草稿内存不足"));return false;}
    st->linearDraft=new(p) study::SolverDraft{};
    st->linearDraft->init(2,0);
    formula_archive::load(st->linearDraft->formula.favorites);
    return true;
}
bool openLinearTarget(CalcState *st) {
    if(st->mode!=MODE_CALC||st->engine.isBusy()||st->eval_pending)return false;
    const bool prior=st->linearDraft!=nullptr;
    if(!ensureLineDraft(st))return false;
    // A matrix/history handoff targets the one actual Solver workspace.
    // Its anchored FormulaDraft must not be shared by two parked scenes.
    if(st->activeWork!=2){
        if(!stashWork(st))return false;
        closePopup(st);
        if(!restoreWork(st,2))openDesk(st);
    }else if(st->popup!=POPUP_DESK){closePopup(st);openDesk(st);}
    if(st->popup!=POPUP_DESK)return false;
    st->activeWork=2;st->desk.fromDesktop=true;
    st->desk.page=study::Solver;st->desk.sel=1;
    auto &e=st->desk.sheet;
    if(prior)e.restore(*st->linearDraft);
    else e.snapshot(*st->linearDraft);
    restoreWorkbench(2,st); // explicit matrix/history handoff may be the first cold open
    e.mode=study::Mode::Lines;e.move(0);
    if(!prior)e.snapshot(*st->linearDraft);
    return true;
}
static bool sendHistoryToSolver(CalcState *st,const char *value) {
    study::LineDraft trial{};
    if(!trial.fromText(value,10)){setToast(st,UI_TR("Need augmented matrix","需要增广矩阵"));return false;}
    const bool prior=st->linearDraft!=nullptr;
    if(!openLinearTarget(st))return false;
    auto &e=st->desk.sheet;
    if(prior){new(&e.lineImport) study::LineDraft(trial);e.cursor=3;}
    else e.restore(trial);
    st->dirty_mask=CALC_DIRTY_FULL;
    return true;
}
// Import a displayed matrix as an editable, unsaved destination draft.
// Parse only a finite rectangular numeric matrix, not arbitrary CAS code.
static study::Error insertStudyTextIn(CalcState *st,CalcEditor &ed,const char *value,uint8_t retreat,bool additive) {
    const int at=ed.cursor;
    const auto word=[](unsigned char ch) {
        return (ch>='a' && ch<='z') || (ch>='A' && ch<='Z') ||
               (ch>='0' && ch<='9') || ch=='_' || ch=='.' || ch>=128;
    };
    const char left=at ? ed.buf[at-1] : 0, right=ed.buf[at];
    bool quoted=false;
    for (int i=0;i<at;++i) {
        if (ed.buf[i]=='\\') ++i;
        else if (ed.buf[i]=='"') quoted=!quoted;
    }
    if (quoted || (word(left) && word(right))) return study::Error::Cursor;
    const bool a=word(left) || left==')' || left==']' || left=='!';
    const bool b=word(right) || right=='(' || right=='[';
    const bool group=!retreat && (additive || value[0]=='-' || strchr(value,'/') ||
                    strchr(value,'*') || strchr(value,'^') || strchr(value,'_'));
    const size_t n=strlen(value);
    const size_t total=n+a+b+2*group;
    // No reclamation of auto-generated closing delimiters, no truncation,
    // no mutation on rejection. Leave the tool open if the draft is full.
    if (total+ed.len>=sizeof(ed.buf) || total>=sizeof(st->scratch))
        return study::Error::Full;
    char *p=st->scratch;
    if (a) *p++='*';
    if (group) *p++='(';
    memcpy(p,value,n); p+=n;
    if (group) *p++=')';
    if (b) *p++='*';
    *p=0;
    const int back=retreat ? retreat+b : 0;
    return editorInsert(&ed,st->scratch,back,CALC_ED_VIS_CHARS) ?
        study::Error::None : study::Error::Full;
}

study::Error insertStudyText(CalcState *st,const char *value,uint8_t retreat,bool additive) {
    return insertStudyTextIn(st,st->editor,value,retreat,additive);
}
bool desktopBookSource(const CalcState *st){
    return st->activeWork==1&&st->popup==POPUP_LIST&&st->grid.role==GridRole::Workbook&&
           st->grid.returnTarget==DataReturnTarget::Desktop;
}
__attribute__((noinline)) study::Error handoffStudyText(CalcState *st,const char *value,uint8_t retreat,bool additive,bool raw){
    using E=study::Error;
    // Trial is fixed-size and stack-only. Keep every authored byte, cursor
    // and template marker if insertion fails or the pocket cannot allocate.
    CalcEditor trial=st->editor;
    const E outcome=raw
        ? (strlen(value)+trial.len<sizeof(trial.buf)&&editorInsert(&trial,value,retreat,CALC_ED_VIS_CHARS)?E::None:E::Full)
        : insertStudyTextIn(st,trial,value,retreat,additive);
    if(outcome!=E::None)return outcome;
    const bool keep=desktopBookSource(st)||(st->activeWork&&st->popup==POPUP_DESK&&st->desk.returnsToDesktop());
    if(keep&&!stashWork(st))return E::RestoreNoRoom;
    st->editor=trial;
    returnToCalc(st);
    return E::None;
}
void handoffFailure(CalcState *st,study::Error error){
    if(error==study::Error::Cursor)setToast(st,UI_TR("Check the Calc cursor","请检查计算光标"));
    else if(error==study::Error::Full)setToast(st,UI_TR("Calc draft full","计算草稿已满"));
    // stashWork already reported the allocation/ownership failure.
}
struct GuideList {
    static constexpr int rows=UI_Chrome::FullRows::count;
    guide::Token span;
    int n=0,legacy=0;
    uint8_t slot[CALC_VAR_MAX];
    CalcCatalogPrefixRange range{};
    uint32_t shown[(CALC_CATALOG_MAX+31)/32];
    mutable unsigned next=0;
    mutable int ranked=-1, resolved=-1;
    explicit GuideList(const CalcState *st) : span(guide::Token::get(st->editor.buf,
              st->editor.len,st->editor.cursor,true)) {
        if (!span.ok) return;
        if (st->guide_names) {
            if (st->vars_pending) return;
            for (int i=0;i<st->vars_list.count && i<CALC_VAR_MAX;++i) {
                const auto &a=st->vars_list.items[i];
                if (!a.truncated_name && span.matches(st->editor.buf,a.name)) slot[n++]=uint8_t(i);
            }
            return;
        }
        n=legacy=span.scan.options;
        if (!span.n) return; // the blank picker is still the original examples
        range=calcCatalogCompletionPrefix(st->editor.buf+span.start,span.n);
        if (!range.count) return;
        memset(shown,0,sizeof(shown));
        n+=range.count;
        for (int i=0;i<legacy;++i) {
            const unsigned id=calcCatalogGuideId(span.scan.first+i);
            const auto *e=calcCatalogGet(id);
            // Some examples use an alias (log shares ln help). Only omit
            // the canonical entry when that spelling belongs to this range.
            if (e && !duplicate(id) &&
                !guide::compareExamplePrefix(e->name,st->editor.buf+span.start,span.n,true)) {
                shown[id/32]|=UINT32_C(1)<<(id%32);
                --n;
            }
        }
    }
    bool duplicate(unsigned id) const {
        return id>=CALC_CATALOG_MAX || (shown[id/32] & (UINT32_C(1)<<(id%32)));
    }
    int id(int index) const {
        if (index<legacy) return calcCatalogGuideId(span.scan.first+index);
        index-=legacy;
        if (index<ranked) {next=0;ranked=-1;resolved=-1;}
        while (ranked<index && next<range.count) {
            const int v=calcCatalogCompletionId(range.begin+next++);
            if (!duplicate(v)) {++ranked;resolved=v;}
        }
        if (ranked==index) return resolved;
        return -1;
    }
    bool demo(int index) const {
        return index>=0 && index<legacy && !span.scan.forward;
    }
    int page(int sel) const {
        return sel>=0 && sel<n ? (sel/rows)*rows:0;
    }
    // Painting and direct keys use the same borrowed-row viewport.
    // A notification never turns a non-visible digit into an action.
    int visiblePosition(int index,int selected,bool toast) const {
        const int first=page(selected);
        const bool lift=toast && selected==first+rows-1;
        const int row=index-first-int(lift);
        return index>=0 && index<n && row>=0 &&
            row<(toast?CalcDirectoryCard::resultRows:rows) ? row : -1;
    }
};
void guideOpen(CalcState *st) {
    st->shift=0;
    if (st->engine.isBusy() || st->eval_pending || st->vars_pending || st->purge_pending ||
        st->reset_pending || st->plot_pending || st->plot_compile_queue) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return;
    }
    st->guide_names=false;
    st->guide_undo=0;
    st->popup=POPUP_GUIDE;st->popup_sel=0;st->help_page=0;
    st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
}
static void guideKey(CalcState *st,uint32_t key,bool repeat) {
    if (repeat && key!=KEY_LEFT && key!=KEY_RIGHT && key!=KEY_UP && key!=KEY_DOWN) return;
    const bool shifted=st->shift!=0;
    const uint8_t incoming=st->dirty_mask;
    const bool hadToast=st->toast_until_ms!=0;
    const bool delta=!shifted && !hadToast && !(incoming&~CALC_DIRTY_POPUP);
    const int before=incoming==CALC_DIRTY_POPUP ? st->old_focus : st->popup_sel;
    st->shift=0;
    st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
    if (st->vars_pending) {
        if ((key==KEY_ON || key==KEY_F6) && st->engine.isBusy()) st->engine.abortCurrent();
        return;
    }
    if(st->help_page){
        const GuideList g(st);
        const int id=g.n?g.id(st->popup_sel):-1;
        if(key==KEY_F6||key==KEY_ON){st->help_page=0;return;}
        if(key==KEY_F4||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){
            const unsigned pages=CalcDirectoryCard::helpPages(id);
            st->help_page=1+(st->help_page-1+pages+((key==KEY_LEFT||key==KEY_UP)?-1:1))%pages;return;
        }
        if(key!=KEY_F5&&key!=KEY_ENTER&&key!=KEY_APPS)return;
        st->help_page=0;
    }
    if (key==KEY_F6 || key==KEY_ON || key==KEY_APPS) {
        closePopup(st);refreshIndicators(st,false);return;
    }
    if(key==KEY_F4){
        if(shifted&&!st->guide_names){
            const GuideList g(st);
            if(g.n&&g.id(st->popup_sel)>=0)st->help_page=1;
        }else st->guide_mode=!st->guide_mode;
        return;
    }
    if (key==KEY_F3 || key==KEY_VARS) {
        if (st->guide_names) st->guide_names=false;
        else {
            if (!st->engine.isReady() || st->engine.isBusy() || st->purge_pending ||
                !st->engine.beginListVars()) {setToast(st,UI_TR("Wait for VARS","请等待变量读取"));return;}
            new (&st->vars_list) CalcVarList;
            st->vars_list.count=0;
            st->vars_pending=st->guide_names=true;
        }
        st->popup_sel=0;return;
    }
    auto &ed=st->editor;
    // The dedicated MATH key opens the real catalog, even here.
    // Opening it never touches the expression or caret.
    if (key==KEY_MATH) {
        openCatalogPopup(st);
        refreshIndicators(st,false);
        return;
    }
    if (key==KEY_F1 || key==KEY_F2) {
        const bool pair=key==KEY_F2 && shifted;
        if (!(pair?editorJumpPair(&ed,CALC_ED_VIS_CHARS):
                   editorJumpArgument(&ed,CALC_ED_VIS_CHARS,key==KEY_F2))) {
            setToast(st,pair?UI_TR("No matching bracket","没有匹配括号"):UI_TR("No adjacent argument","没有相邻参数"));return;
        }
        closePopup(st);resetCursorBlink(st);refreshIndicators(st,false);return;
    }
    const GuideList g(st);
    if (!g.n) return;
    int i=st->popup_sel;
    if (i<0 || i>=g.n) i=0;
    if (key==KEY_UP || key==KEY_DOWN) {
        st->popup_sel=study::cycle(i,key==KEY_UP?-1:1,g.n);
        if (delta && g.page(before)==g.page(st->popup_sel)) {
            st->old_focus=before;
            st->dirty_mask=before==st->popup_sel ? 0 : CALC_DIRTY_POPUP;
        }
        return;
    }
    if (key==KEY_LEFT || key==KEY_RIGHT) {
        const int first=g.page(i);
        const int count=GuideList::rows;
        st->popup_sel=key==KEY_LEFT?(first?first-count:g.page(g.n-1)):
                       first+count<g.n?first+count:0;
        return;
    }
    if (key!=KEY_F5 && key!=KEY_ENTER) {
        const int digit=study::digit(key);
        const int at=g.page(i)+digit-1;
        if (digit<1 || digit>GuideList::rows || g.visiblePosition(at,i,hadToast)<0) {
            // Preserve a previously queued valid focus delta, but do not
            // repaint from an unassigned number on a partially filled page.
            if (delta) st->dirty_mask=incoming;
            return;
        }
        i=at;
    }
    const char *name=nullptr, *example=nullptr;
    const CalcCatalogEntry *entry=nullptr;
    if (st->guide_names) name=st->vars_list.items[g.slot[i]].name;
    else if (i<g.legacy) {
        const auto &demo=guide::catalog[g.span.scan.first+i];
        name=demo.name;
        entry=calcCatalogGet(g.id(i));
        if (shifted && key==KEY_F5) {
            if (g.span.scan.forward) {setToast(st,UI_TR("Use F5 to keep existing arguments","按 F5 保留已有参数"));return;}
            example=demo.example;
        }
    } else if ((entry=calcCatalogGet(g.id(i)))) name=entry->name;
    if (!name) return;
    CalcCatalogRecipeBuffer storage;
    const char *recipe=entry?calcCatalogRecipe(g.id(i),storage):nullptr;
    const unsigned n=g.span.n;
    const unsigned start=g.span.start;
    const unsigned forward=g.span.scan.forward;
    if (entry && (entry->flags&CAT_FLAG_FORMULA)) {
        // A formula is a named insertion recipe, not a Giac function.
        // Replace only the lookup token; never append a fake command or
        // silently consume an existing call. Quoted subst variables in
        // the recipe isolate the calculation from saved CAS assignments.
        if (forward || !n || n>=sizeof(st->guide_formula_prefix)) {
            setToast(st,UI_TR("Use formula name alone","只输入公式名"));
            return;
        }
        const int length=int(strlen(recipe));
        if (ed.len-int(n)+length>=int(sizeof(ed.buf))) {
            setToast(st,UI_TR("Editor full","编辑区已满"));
            return;
        }
        const int at=ed.cursor, scroll=ed.scroll;
        memcpy(st->guide_formula_prefix,ed.buf+start,n);
        st->guide_formula_prefix[n]='\0';
        editorErase(&ed,start,n);
        ed.cursor=start;
        if (!editorInsert(&ed,recipe,entry->cursor_back,CALC_ED_VIS_CHARS,true)) {
            editorInsert(&ed,st->guide_formula_prefix,0,CALC_ED_VIS_CHARS);
            return;
        }
        st->guide_undo=128; // distinct from ordinary prefix_n+1 tags
        st->guide_inserted=length;
        ed.fresh={FreshEdit::Guide,uint8_t(at),uint8_t(scroll),0};
        returnToCalc(st);
        return;
    }
    const bool saved_function=st->guide_names&&!forward&&st->vars_list.items[g.slot[i]].kind==VAR_FUNCTION;
    const bool from_template=saved_function||(entry&&!example&&!forward);
    const char *text=example ? example : name;
    unsigned back=0;
    if(saved_function){
        strcpy(st->scratch,name);strcat(st->scratch,"()");text=st->scratch;back=1;
    }else if (from_template) {
        text=recipe;
        back=entry->cursor_back;
        // The legacy log example intentionally retains log, though its
        // help/template metadata is shared with ln.
        if (strcmp(name,entry->name)) {
            const char *body=text+strlen(entry->name);
            const unsigned size=strlen(name)+strlen(body);
            if (size>=sizeof(st->scratch)) return;
            strcpy(st->scratch,name);
            strcat(st->scratch,body);
            text=st->scratch;
        }
    }
    const unsigned length=strlen(text);
    if (length<n || back>length-n || ed.len+length-n>=sizeof(ed.buf)) {
        setToast(st,UI_TR("Editor full","编辑区已满"));return;
    }
    const unsigned inserted=length-n;
    uint32_t case_bits=0;
    for (unsigned j=0;j<n;++j) {
        const char have=ed.buf[start+j];
        if (have!=text[j]) {
            if (j>=32 || (have^text[j])!=32) return;
            case_bits|=UINT32_C(1)<<j;
        }
    }
    const int at=ed.cursor, scroll=ed.scroll;
    const bool had_intro=ed.intro.has(start);
    // Insert bytes only: deriving provenance from a tail like "(,x,,)"
    // would lose the operator owner (int) and its optional bounds.
    if (inserted && !editorInsert(&ed,text+n,0,CALC_ED_VIS_CHARS)) {
        setToast(st,UI_TR("Editor full","编辑区已满"));return;
    }
    if (case_bits) {
        memcpy(ed.buf+start,text,n);
        ed.changed(start);
    }
    if (from_template) {
        ed.cursor=at+inserted-back;
        ed.scroll=scroll;
        editorTemplateMarks(&ed,text,start,length,back,true);
        editorUpdateScroll(&ed,CALC_ED_VIS_CHARS);
    } else if (forward) editorMoveCursor(&ed,forward,CALC_ED_VIS_CHARS);
    if ((from_template || forward || case_bits) && (inserted || case_bits)) {
        const bool intro=from_template && n && !had_intro && ed.intro.has(start);
        st->guide_case_bits=case_bits;
        st->guide_undo=uint8_t((n+1)|(intro ? 128 : 0));
        st->guide_inserted=inserted;
        ed.fresh={FreshEdit::Guide,uint8_t(at),uint8_t(scroll),0};
    }
    st->alpha=0;
    returnToCalc(st);
}
// MATH is normally an explicit fresh insertion. The one exception is
// choosing the same complete command at its already present call opener:
// attaching a second template would produce two adjacent command names.
static bool catalogReuseCall(CalcState *st, CalcEditor *ed,const CalcCatalogEntry &entry,int width) {
    if (entry.flags&CAT_FLAG_FORMULA) return false;
    if (st->mode!=MODE_CALC || ed!=&st->editor || ed->cursor>=ed->len) return false;
    int right=ed->cursor;
    while (right<ed->len && guide::space(ed->buf[right])) ++right;
    if (right>=ed->len || ed->buf[right]!='(') return false;
    const auto span=guide::Token::get(ed->buf,ed->len,ed->cursor,true);
    const unsigned n=strlen(entry.name);
    if (!span.ok || !span.scan.forward || !n || n>32 || span.n!=n) return false;
    uint32_t changed=0;
    for (unsigned i=0;i<n;++i) {
        const char typed=ed->buf[span.start+i],canonical=entry.name[i];
        if (typed==canonical) continue;
        const int lower=canonical|32;
        if (lower<'a' || lower>'z' || (typed^canonical)!=32) return false;
        changed|=UINT32_C(1)<<i;
    }
    const int at=ed->cursor, scroll=ed->scroll;
    editorMoveCursor(ed,span.scan.forward,width);
    if (changed) {
        memcpy(ed->buf+span.start,entry.name,n);
        ed->changed(span.start);
        st->guide_case_bits=changed;
        st->guide_undo=uint8_t(n+1);
        st->guide_inserted=0;
        ed->fresh={FreshEdit::Guide,uint8_t(at),uint8_t(scroll),0};
    }
    return true;
}
static void guidePaint(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    const GuideList g(st);
    if(st->help_page&&!st->guide_names&&g.n){
        const int id=g.id(st->popup_sel);
        if(id>=0){
            disp->beginFrame();const unsigned pages=C::showHelp(disp,id,unsigned(st->help_page-1));
            const char *keys[6]={"","","",pages>1?UI_TR("Page","翻页"):"",UI_TR("Insert","插入"),UI_TR("Back","返回")};
            UI_SoftBar::paint(disp,keys);disp->endFrame();return;
        }
        st->help_page=0;
    }
    const auto &c=g.span.scan;
    const bool names=st->guide_names;
    const bool zh=ui_language_zh;
    const int selected=st->popup_sel<0 || st->popup_sel>=g.n?0:st->popup_sel;
    const auto &ed=st->editor;
    const int first=g.page(selected);
    const study::Paint p{disp};
    disp->resetClip();
    const bool demo=!names && g.demo(selected);
    if (moving && (!g.n || st->shift || st->toast_until_ms || g.page(st->old_focus)!=first))
        moving=false;

    if (!moving) {
        disp->beginFrame();
        C::detailFrame(disp);
        char field[16],line[72];
        if (names && st->vars_list.count && st->vars_list.items[0].more) {
            strcpy(line,UI_TR("Partial VARS list","部分变量"));
        } else if (c.field(field)) {
            const char *name=guide::catalog[c.call].name;
            if (zh) {
                // Only the label is localized. Completion still operates on
                // the exact ASCII catalog signature and its optional marks.
                static const struct { const char *key,*label; } labels[]={
                    {"value","数值"},{"angle","角度"},{"eq","方程"},{"var","变量"},{"expr","表达式"},
                    {"guess","初值"},{"lo","下限"},{"hi","上限"},{"lo?","下限可空"},{"hi?","上限可空"},
                    {"n?","阶数可空"},{"at","趋近值"},{"dir?","方向可空"},{"old","原值"},{"new","新值"}
                };
                const char *caption=field;
                for (const auto &a:labels) if (!strcmp(field,a.key)) {caption=a.label;break;}
                snprintf(line,sizeof(line),UI_UTF8_MARK "%s #%u：%s",name,unsigned(c.arg)+1,caption);
            } else snprintf(line,sizeof(line),"%s  #%u: %s",name,unsigned(c.arg)+1,field);
        } else if (g.span.ok && g.span.n) {
            // Show the suffix at the caret even on a long unmatched name.
            const unsigned n=g.span.n;
            const char *start=ed.buf+g.span.start;
            if(n>24) snprintf(line,sizeof(line),"...%.*s_",21,start+n-21);
            else snprintf(line,sizeof(line),"%.*s_",int(n),start);
        } else {
            line[0]=0;
        }
        constexpr int count=GuideList::rows;
        UI_Chrome::topBar(disp);
        const int stop=UI_Chrome::pagePill(disp,first/count+1,(g.n+count-1)/count,st->shift?227:251);
        const char *identity=names?UI_TR("Names","变量"):UI_TR("Complete","补全");
        UI_Chrome::titleStatus(disp,identity,line,stop);
        if(st->shift)UI_Chrome::modifier(disp,235,true);
        if (!g.n) {
            const char *msg=st->vars_pending?UI_TR("Reading VARS...","正在读取变量…"):
                !g.span.ok?UI_TR("Move the caret to the end of a name","将光标移到名称末尾"):
                names?UI_TR("No matching saved name","没有匹配的变量"):UI_TR("No matching command","没有匹配的命令");
            p.center(C::left,53,C::right-C::left,msg);
        }
        if(g.n>GuideList::rows)
            disp->drawListScroll(C::resultTop, GuideList::rows*C::resultPitch,g.n,GuideList::rows,first);
    }
    constexpr int x=C::left+20, end=C::right-8;
    // Keep ordinary completion at six selectable rows. A temporary error
    // borrows the last band; move the viewport rather than cover row six.
    for (int index=first;index<first+GuideList::rows && index<g.n;++index) {
        const int position=g.visiblePosition(index,selected,st->toast_until_ms!=0);
        if (position<0) continue;
        const int y=UI_Chrome::FullRows::at(position);
        const bool focused=index==selected;
        if (moving && !focused && index!=st->old_focus) continue;
        // Unshifted row text does not depend on focus. Leave its glyphs
        // untouched; repaint separately for odd dimensions or other clips.
        if (moving) disp->beginFrame();
        if (moving && disp->togglePickerRow(C::left,y,C::right-C::left-4,C::resultPitch,focused)) {
            disp->endFrame();
            continue;
        }
        C::resultFocus(disp,y,focused);
        UI_Chrome::index(disp,C::left+4,y+(C::resultPitch-11)/2,char('1'+index-first));
        if (names) {
            const auto &a=st->vars_list.items[g.slot[index]];
            // Names are not commands: preserve the old longer name column.
            constexpr int valueX=C::right-74;
            disp->draw_text_clipped(x,C::textAt(y,8),valueX-x-6,8,UI_COL_INK,-1,a.name);
            disp->draw_text_clipped(valueX,C::textAt(y,8),end-valueX,8,UI_COL_MUTED,-1,a.preview);
        } else if (demo && focused && st->shift) {
            disp->draw_text_clipped(x,C::textAt(y,8),end-x,8,UI_COL_INK,-1,
                                    guide::catalog[c.first+index].example);
        } else {
            const int id=g.id(index);
            if(calcCatalogGet(id)){
                const char *alias=index<g.legacy&&!strcmp(guide::catalog[c.first+index].name,"log")?"log()":nullptr;
                C::caption(disp,id,y,x,end,alias);
            }
        }
        if (moving) disp->endFrame();
    }
    // Explanations and examples are available through Shift+F4/F5.
    if(st->toast_until_ms)UI_Chrome::alertBand(disp,st->toast_msg,false);
    if (!moving) {
        p.softbar(UI_TR("<Arg","上项"),st->shift?UI_TR("Pair","跳括号"):UI_TR("Arg>","下项"),
                  names?UI_TR("Cmds","命令"):UI_TR("Names","变量"),
                  st->shift&&!names?UI_TR("Info","说明"):st->guide_mode?UI_TR("Hide","关闭"):UI_TR("Hints","提示"),
                  g.n?(st->shift && demo?UI_TR("Demo","示例"):UI_TR("Use","插入")):"",
                  UI_TR("Back","返回"),st->shift);
        disp->endFrame();
    }
}

void openCharsPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_CHARS;st->charColumn=false;st->calcTabs={};
    st->popup_sel = 0;
    st->help_page = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}


static const uint8_t kDisplayDigits[] = {0, 6, 9, 12, 13};

void openModesPopup(CalcState *st) {
    if (st == NULL) return;
    closePopup(st);
    st->shift = 0;
    st->popup = POPUP_MODES;st->calcTabs={};
    st->popup_sel = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

void openHelpPopup(CalcState *st) {
    if (!st || !calcHelpAvailable(st)) return;
    st->shift=0;
    st->keyHelpOverlay=1;
    st->dirty_mask=CALC_DIRTY_FULL;
}

/* ============================================================================
 * Rendering: Top Bar, Softkey Bar, Calc View, Popups, Plot View, Table View
 * ============================================================================ */






void invalidateModalBody(CalcState *st) {
    st->form_damage=0;
    // Do not promote a stale, occluded graph if an earlier key in this FIFO
    // batch opened a new dialog, moved the view or showed a validation error.
    if ((st->toast_until_ms && st->popup != POPUP_PLOT_CALC) ||
        (st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_POPUP)))
        st->dirty_mask = CALC_DIRTY_FULL;
    else st->dirty_mask |= CALC_DIRTY_POPUP;
}

// Preserve the union of fields touched by one hardware FIFO burst. Entry,
// a preset, async completion or an error already queued a broader update.
void invalidateFormFields(CalcState *st,unsigned fields) {
    if (st->toast_until_ms || (st->dirty_mask&~(CALC_DIRTY_TOP|CALC_DIRTY_POPUP)) ||
        ((st->dirty_mask&CALC_DIRTY_POPUP) && !st->form_damage)) {
        invalidateModalBody(st);
        return;
    }
    st->form_damage|=fields;
    st->dirty_mask|=CALC_DIRTY_POPUP;
}

static void drawModalToast(UI_Display *disp, const CalcState *st) {
    // Variables now occupy all six rows. Keep a retryable selection
    // visible when reporting an insertion / validation failure.
    if(st->popup==POPUP_VARS && !st->vars_panel && st->popup_sel-st->vars_scroll>=3) {
        disp->resetClip();
        UI_Chrome::alertBand(disp,st->toast_msg,true);
        return;
    }
    // An inline Symb editor can occupy row 1; keep its caret clear.
    if (st->mode==MODE_CALC && st->popup==POPUP_NONE) {
        drawCalcKeys(disp,st);return;
    }
    if(st->mode==MODE_SYMB&&st->popup==POPUP_NONE){UI_Chrome::descriptionBand(disp,st->toast_msg,nullptr,true);return;}
    if(gridPopup(st->popup)&&st->grid.dataModal==DataSubModal::None){
        // Dedicated non-inverted status strip; never cover headers or rows.
        disp->resetClip();UI_Chrome::descriptionBand(disp,st->toast_msg,nullptr,true);return;
    }
    disp->resetClip();UI_Chrome::descriptionBand(disp,st->toast_msg,nullptr,true);
}

// Reuse the ordinary confirmation gate for worksheet destructive actions.
// Only test fields in the active modal, never the dormant Calc union.
static void finishDecisionFrame(CalcState *st, uint8_t mask) {
    if (!(mask&CALC_DIRTY_HIST)) return;
    // Only touch the active member of the Grid / VARS union. The prompt
    // must actually reach the LCD before a fresh Enter or F5 can confirm.
    const bool grid=gridPopup(st->popup);
    if(grid&&st->grid.historyStage==2){drainKeyFifo();st->grid.historyStage=0;}
    if (!grid && st->popup!=POPUP_PURGE &&
        st->popup!=POPUP_CONFIRM && !st->var_gate) return;
    uint8_t &gate=grid ? st->grid.decisionGate : st->var_gate;
    const bool prompt=grid ? (gridNeedsDecision(st->grid.confirm)||bookDecisionPending(st)) :
                           st->popup==POPUP_PURGE || st->popup==POPUP_CONFIRM;
    if (gate==GRID_RETURNING) {
        drainKeyFifo();
        gate=0;
    } else if (prompt && !gate) {
        drainKeyFifo();
        gate=GRID_ARMED;
        if (ll_vm_is_key_down(KEY_F5)) gate|=GRID_HOLD_F5;
        if (ll_vm_is_key_down(KEY_ENTER)) gate|=GRID_HOLD_ENTER;
    }
}

// Generated charts belong to their source tool, not the user's function
// registry/window. Draw a native LCD frame and retain the source form unchanged.
static bool slotToolsSurface(const CalcState *st){
    return gridPopup(st->popup) && st->grid.ops.active && !st->grid.editing &&
        (!st->grid.pending||st->grid.ops.view==workbook::View::Saving) &&
        st->grid.dataModal==DataSubModal::None && !st->grid.confirm && !st->grid.inputError;
}
enum class ClockSurface : uint8_t { Hidden,Calc,Desk,Slot };
// Actual ownership follows renderScreen and drawTopBar, not the Calc mode
// behind an opaque command picker or graph. Hidden status has no damage.
static ClockSurface clockSurface(const CalcState *st){
    if(st->keyHelpOverlay)return ClockSurface::Calc;
    if(st->popup==POPUP_TRACE_LINE || (st->toolPlot&&st->toolPlot->active) ||
       (st->mixed&&st->mixed->paramSlot>=0&&st->mode==MODE_PLOT&&st->popup==POPUP_NONE))
        return ClockSurface::Hidden;
    if(slotToolsSurface(st))return ClockSurface::Slot;
    switch(st->popup){
    case POPUP_DESK:return ClockSurface::Desk;
    case POPUP_CHARS:case POPUP_VARS:case POPUP_INSPECT:case POPUP_MODES:
        return ClockSurface::Calc;
    case POPUP_GUIDE:case POPUP_REGION:case POPUP_MIXED:case POPUP_CATALOG:case POPUP_HISTORY:
    case POPUP_EQUATION:case POPUP_MENU:case POPUP_CAS:case POPUP_FUNC:
    case POPUP_PLOT_CALC:case POPUP_PLOT_SETUP:case POPUP_NUM_SETUP:
    case POPUP_RECURRENCE:case POPUP_RESULT_ROWS:case POPUP_PRETTY:
        return ClockSurface::Hidden;
    default:return st->mode==MODE_CALC &&
        !(st->popup==POPUP_NONE && (st->alpha||st->shift))?ClockSurface::Calc:ClockSurface::Hidden;
    }
}
static void clockChanged(UI_Display *d,CalcState *st,uint32_t hm,uint32_t dv,bool restored){
    const auto surface=clockSurface(st);
    const uint32_t oldhm=st->last_hm,olddv=st->last_batt_dv;
    st->last_hm=hm;st->last_batt_dv=dv; // hidden pages still update the next visible header
    if(surface==ClockSurface::Hidden)return;
    const bool workbench=surface==ClockSurface::Desk||surface==ClockSurface::Slot;
    if(!restored && !st->dirty_mask){
        if(drawClockDelta(d,oldhm,olddv,hm,dv,workbench))return;
        // Width transitions (USB, unknown/session time) really do move the
        // other header occupants. Re-layout the header, not the entire body.
        st->fixedHeader=0;
        d->resetClip();d->beginFrame();
        if(surface==ClockSurface::Desk)
            study::Paint{d}.clockHeader(st->desk,hm,dv,st->shift);
        else if(surface==ClockSurface::Slot)
            study::Paint{d}.slotHeader(st->grid.data,st->grid.ops,hm,dv,st->shift);
        else if(st->keyHelpOverlay)
            drawKeymapTitle(d,st->keyHelpOverlay-1,st->shift,st);
        else drawTopBar(d,st);
        d->endFrame();
        return;
    }
    // A pending state transition owns the next paint; do not draw onto
    // a previous opaque surface. Let its normal renderer settle it.
    st->fixedHeader=0;
    st->dirty_mask|=workbench?CALC_DIRTY_FULL:CALC_DIRTY_TOP;
}
static void renderScreen(UI_Display *disp, CalcState *st) {
    if (disp == NULL || !disp->hasBuffer() || st == NULL || st->dirty_mask == 0U) return;
    // A new surface or an explicit full repaint must not trust last frame's
    // title/clock pixels. Partial editor and cell redraws can keep them alive.
    if(st->dirty_mask==CALC_DIRTY_FULL || st->keyHelpOverlay || st->mode!=MODE_CALC ||
       (st->popup!=POPUP_NONE && st->popup!=POPUP_LIST))st->fixedHeader=0;
    if(st->keyHelpOverlay){
        const uint8_t damage=st->dirty_mask;st->dirty_mask=0;
        if(damage==CALC_DIRTY_FULL || (damage&CALC_DIRTY_TOP)){
            disp->resetClip();disp->beginFrame();
            if(damage==CALC_DIRTY_FULL){
                DrawCalcKeymapCard(disp,st->keyHelpOverlay-1);
                const char *keys[6]={UI_TR("Prev","前页"),UI_TR("Next","后页"),"","","",UI_TR("Back","返回")};
                UI_SoftBar::paint(disp,keys,-1,false,false);
            }
            drawKeymapTitle(disp,st->keyHelpOverlay-1,st->shift,st);
            disp->endFrame();
        }
        return;
    }
    if(st->popup==POPUP_TRACE_LINE){drawTraceLine(disp,st);return;}
    if(st->toolPlot&&st->toolPlot->active){drawToolPlot(disp,st);return;}
    if(st->mixed&&st->mixed->paramSlot>=0&&st->mode==MODE_PLOT&&st->popup==POPUP_NONE){drawParameterPlot(disp,st);return;}

    uint8_t mask = st->dirty_mask;
    if (naturalEditingWide(st)) {
        if (mask&CALC_DIRTY_HIST) mask|=CALC_DIRTY_ED;
        // A tall natural formula can share the top notification band.
        // When it changes or blinks, repaint the alert last just as in a
        // full frame. Otherwise a local paint cuts through the border.
        if(st->toast_until_ms && (mask&CALC_DIRTY_ED)) mask|=CALC_DIRTY_HIST;
    }
    if (st->natural && st->mode==MODE_CALC && !st->popup && st->hist_focus<0 &&
        (mask & CALC_DIRTY_ED) && (st->editor.changed_from!=255 || (mask&CALC_DIRTY_HIST))) {
        auto &n=*st->natural;
        char hint[sizeof n.hint]{};
        const char *draft=st->editor.buf;
        const bool two_lines=strchr(draft,'\n')!=nullptr;
        const bool auto_solve=config_get_calc_auto_solve();
        bool menu=false;
        if (two_lines || (auto_solve && strchr(draft,'='))) {
            const auto info=calc_eq::analyze(draft);
            menu=info.rows && auto_solve;
            equationHint(info,two_lines,auto_solve,hint,sizeof hint);
        }
        n.menu=menu;
        if (strcmp(hint,n.hint)) {
            copyStrSafe(n.hint,sizeof n.hint,hint);
            mask|=CALC_DIRTY_TOP;
        }
    }
    st->dirty_mask = 0U;
    if(st->popup==POPUP_HISTORY) {
        drawHistorySearch(disp,st,mask);
        return;
    }
    if (st->popup==POPUP_CATALOG) {
        paintCatalogScreen(disp,st,mask);
        if(st->toast_until_ms)drawModalToast(disp,st);
        return;
    }
    if (st->popup==POPUP_GUIDE) {
        guidePaint(disp,st,mask==CALC_DIRTY_POPUP);
        return;
    }
    if (st->guide_mode==1 && st->mode==MODE_CALC && st->hist_focus<0 &&
        st->popup==POPUP_NONE && (mask & (CALC_DIRTY_TOP|CALC_DIRTY_ED))) {
        const auto &e=st->editor;
        const auto previous=st->guide_hint;
        auto span=guide::Token::get(e.buf,e.len,e.cursor);
        if (!span.ok) span.scan.common=0;
        st->guide_hint=span.scan.obscured || e.wrap ? 0 : guide::prompt(span.scan);
        if (previous!=st->guide_hint && !(mask & CALC_DIRTY_TOP) &&
            !st->alpha && !st->shift && !st->copy_hint) mask|=CALC_DIRTY_HINT;
    }
    if (st->popup==POPUP_REGION) {
        drawRegion(disp,st,mask);return;
    }
    if (st->popup==POPUP_MIXED) {drawMixedPanel(disp,st);return;}
    if (slotToolsSurface(st)) {
        study::Paint{disp}.slotTools(st->grid.data,st->grid.ops,st->last_hm,st->last_batt_dv,
            st->shift,st->toast_until_ms?st->toast_msg:nullptr,st->grid.operationResult,st->grid.r,st->grid.c,st->grid.scroll);
        finishDecisionFrame(st,mask);
        return;
    }
    if (st->popup==POPUP_DESK) {
        const uint8_t formDamage=st->form_damage;
        st->form_damage=0;
        if (mask==CALC_DIRTY_POPUP && formDamage && !st->shift && !st->toast_until_ms &&
            st->desk.error==study::Error::None &&
            study::Paint{disp}.renderFormDamage(st->desk,formDamage,st->last_hm,st->last_batt_dv))
            return;
        if(mask==CALC_DIRTY_POPUP&&!st->shift&&!st->toast_until_ms&&st->desk.error==study::Error::None&&
           study::Paint{disp}.moveStudioMenu(st->desk,st->old_focus))return;
        if (mask==CALC_DIRTY_POPUP &&
            !st->shift && !st->toast_until_ms && st->desk.error==study::Error::None &&
            study::Paint{disp}.moveSystemCursor(st->desk,st->old_focus))
            return;
        // A test's source picker can show finite-column counts without
        // opening a file or rescanning on each arrow. The existing import
        // action remains the final validator of actual sample conditions.
        if(st->desk.page==study::Probability&&st->desk.stats.inference&&st->desk.sheet.inference.picking)
            st->desk.sheet.inference.previewAvailability(st->book);
        study::Paint{disp}.render(st->desk,st->last_hm,st->last_batt_dv,st->shift,
                                  st->toast_until_ms ? st->toast_msg : nullptr);
        if(st->desk.page==study::Solver&&st->desk.sheet.importingLines()&&(st->desk.sheet.cursor==3||st->desk.sheet.cursor==5)) {
            drainKeyFifo();++st->desk.sheet.cursor; // arm only after displayed
        }
        // Desktop-origin exit cancellation restores Desk rather than Calc.
        // Its full return frame must settle the same guarded key gate.
        if(st->var_gate==GRID_RETURNING)finishDecisionFrame(st,mask);
        return;
    }
    if (st->mode==MODE_CALC && (mask&CALC_DIRTY_HINT)) {
        mask&=~CALC_DIRTY_HINT;
        if (!(mask&~(CALC_DIRTY_ED|CALC_DIRTY_SOFT)) && st->fixedHeader==1 && st->edit_hint_x &&
            st->edit_hint_mod==uint8_t((st->alpha<<1)|bool(st->shift)) &&
            !(st->natural && st->natural->hint[0]) &&
            (!st->alpha || alphaOnce(st->alpha)) && st->popup==POPUP_NONE && st->hist_focus<0 && st->engine.isReady() &&
            !st->engine.isBusy() && !st->engine.varsReadFailed() && !st->history_read_failed) {
            const int x=st->edit_hint_x;
            disp->beginFrame();
            disp->fillBand(x,ui_language_zh ? 0 : 2,94,ui_language_zh ? 13 : 10,UI_COL_WHITE);
            drawEditStatus(disp,st,x,x+94);
            disp->endFrame();
            if (!mask) return;
        } else mask|=CALC_DIRTY_TOP;
    }
    if (st->mode == MODE_TABLE && (mask & (CALC_DIRTY_TABLE | CALC_DIRTY_HIST))) {
        const uint8_t digits = tableDigits(st, mask == CALC_DIRTY_TABLE ? st->table_delta : 0);
        if (mask == CALC_DIRTY_TABLE && (digits != st->table_digits ||
            (!digits && tableBand(st->table_row) != tableBand(st->table_row - st->table_delta))))
            mask = CALC_DIRTY_FULL;
        st->table_digits = digits;
    }

    disp->beginFrame();
    if ((mask & CALC_DIRTY_ED) && !(mask & ~(CALC_DIRTY_ED | CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) &&
        st->popup==POPUP_NONE && ((st->mode==MODE_CALC && st->hist_focus<0) ||
                                  (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed = activeEditor(st, &width);
        const bool visible = st->cursor_visible && (st->mode==MODE_SYMB || !st->engine.isBusy());
        const bool wrap=ed->wrap || (st->ink.width&128);
        const bool nat=st->natural && st->mode==MODE_CALC;
        const bool natural_key_guide=nat && !st->hist_count && !naturalEditingWide(st) &&
                                     bool(ed->wrap)!=st->natural->wrapPainted;
        if (nat) naturalPaint(disp,st,true);
        if (nat || (st->mode==MODE_SYMB && paintGraphEditorField(disp,st)) ||
            (wrap ? paintEditorDelta<true>(disp,ed,st->ink,width,visible) :
                   paintEditorDelta(disp,ed,st->ink,width,visible))) {
            disp->endFrame();
            if (natural_key_guide && !naturalEditingWide(st)) {
                // Update the empty-history guide only where it is visible.
                // Its last raster line is clipped above the Natural divider.
                disp->beginFrame();
                drawCalcKeys(disp,st);
                disp->endFrame();
            }
            if (mask&CALC_DIRTY_SOFT) {
                if (wrap && !nat) {
                    if (st->mode==MODE_CALC&&!st->hist_count) {
                        disp->beginFrame();
                        drawCalcKeys(disp,st);
                        disp->endFrame();
                    }
                }
                disp->beginFrame();
                drawSoftkeyBar(disp,st);
                disp->endFrame();
            }
            // Do not submit the entire screen between two small changed strips.
            if (mask & CALC_DIRTY_TOP) {
                disp->beginFrame();
                drawTopBar(disp, st);
                disp->endFrame();
            }
            return;
        }
    }
    // The latest dual-view card reserves a fixed result band. Do not
    // reuse surrounding pixels across a pan+flip burst, overlay or job.
    const bool flip=(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))==CALC_DIRTY_RESULT;
    const bool pan=(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))==CALC_DIRTY_PAN;
    if (st->mode==MODE_CALC && st->popup==POPUP_NONE && !st->toast_until_ms &&
        ((pan && st->hist_focus>=0 && st->hist_focus<st->hist_count) ||
         (flip && !naturalEditingWide(st) && st->hist_count>0 && (st->hist_focus<0 || st->hist_focus==st->hist_count-1))) &&
        !st->engine.isBusy()) {
        drawCalcHistory(disp,st,pan,flip);
        disp->endFrame();
        if (mask & CALC_DIRTY_TOP) {
            disp->beginFrame();
            drawTopBar(disp, st);
            disp->endFrame();
        }
        if (mask & CALC_DIRTY_SOFT) {
            disp->beginFrame();
            drawSoftkeyBar(disp, st);
            disp->endFrame();
        }
        return;
    }
    if ((mask & CALC_DIRTY_PAN) || (st->mode==MODE_CALC && (mask & CALC_DIRTY_RESULT)))
        mask |= CALC_DIRTY_HIST;
    // Leave the title and the input in Both mode untouched. Rendering
    // the input again may displace the panned result from the bounded arena.
    if ((mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP && st->popup == POPUP_PRETTY &&
        st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawPrettyBand(disp, st, st->hist[st->pretty_hist_idx], true);
        disp->endFrame();
        return;
    }
    // Only a single row event against an otherwise clean table is reusable.
    // Key bursts, overlays, unit changes and worker replies take the full path.
    if (mask == CALC_DIRTY_TABLE && st->mode == MODE_TABLE &&
        st->popup == POPUP_NONE && !st->toast_until_ms) {
        drawTableView(disp, st, st->table_delta);
        disp->endFrame();
        return;
    }
    // An ordinary Data grid can repaint exactly the cells changed by one
    // settled edit or move. Separate title and softkey transfers so they
    // cannot expand the LCD damage rectangle around an untouched sheet.
    if ((mask&CALC_DIRTY_POPUP) && !(mask&~(CALC_DIRTY_POPUP|CALC_DIRTY_TOP|CALC_DIRTY_SOFT)) &&
        st->popup==POPUP_LIST&&st->grid.role==GridRole::Workbook&&st->book&&st->grid.dataModal==DataSubModal::None&&!st->grid.pending&&!st->toast_until_ms){
        if(drawBookDelta(disp,st)){
            disp->endFrame();
            if(mask&CALC_DIRTY_TOP){disp->beginFrame();drawTopBar(disp,st);disp->endFrame();}
            if(mask&CALC_DIRTY_SOFT){disp->beginFrame();drawSoftkeyBar(disp,st);disp->endFrame();}
            return;
        }
        mask|=CALC_DIRTY_FULL;
    }
    // Entry includes SOFT; messages, expiry and worker replies set HIST.
    // Only cursor movement against an already painted panel can use rows.
    if (st->popup == POPUP_PLOT_CALC && (mask & ~CALC_DIRTY_TOP) == CALC_DIRTY_POPUP) {
        if (mask & CALC_DIRTY_TOP) drawTopBar(disp, st);
        drawAnalysisRows(disp, st, true);
        disp->endFrame();
        return;
    }
    // Movement inside an unchanged opaque overlay cannot affect the hidden
    // graph or history. A completion, dismissal, resize or toast wins instead.
    if ((mask & CALC_DIRTY_POPUP) && !(mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED | CALC_DIRTY_TRACE)) &&
        !(st->mode==MODE_PLOT&&plotForm(st->popup)&&(mask&CALC_DIRTY_SOFT)) &&
        (st->popup == POPUP_CHARS || st->popup == POPUP_RECURRENCE ||
         st->popup == POPUP_RESULT_ROWS || gridPopup(st->popup) || plotForm(st->popup) || picker(st))) {
        if ((st->popup == POPUP_PLOT_CALC || st->popup == POPUP_INTEGRAL || st->popup == POPUP_JUMP_X) && (mask & CALC_DIRTY_SOFT) && st->marker_x>=0) {
            disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
            markerPixels(disp, st, false);
            disp->resetClip();
            st->marker_x=-1;
        }
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp,st);
            if (st->popup==POPUP_MODES || st->popup==POPUP_EQUATION) {
                // Avoid paying for all unchanged rows between the clock and
                // the touched item. It is deliberately a separate LCD band.
                disp->endFrame();
                disp->beginFrame();
            }
        }
        // Keep transient forms strictly above the action strip.
        if (plotForm(st->popup)) disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W-1, UI_SOFTKEY_Y-1);
        drawCalcPopup(disp, st, true);
        if (plotForm(st->popup)) disp->resetClip();
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
        if (st->popup == POPUP_PLOT_CALC && st->toast_until_ms)
            drawModalToast(disp, st);
        disp->endFrame();
        return;
    }
    if (st->mode == MODE_CALC) {
        const bool pickerSheet=st->popup==POPUP_CHARS &&
                               (mask&(CALC_DIRTY_HIST|CALC_DIRTY_ED));
        if ((mask & CALC_DIRTY_TOP) && !pickerSheet) {
            drawTopBar(disp, st);
            if (mask == (CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) {
                disp->endFrame();
                disp->beginFrame();
            }
        }
        // Opaque sheets replace history and editor, rather than painting
        // two views and exposing fragments of expressions around the sheet.
        // The next close invalidates both. Never repaint margins on a pan.
        const bool sheet=st->popup!=POPUP_NONE;
        if (sheet && !pickerSheet && (mask & (CALC_DIRTY_HIST|CALC_DIRTY_ED)) &&
            !(mask==CALC_DIRTY_HIST && st->popup==POPUP_PRETTY))
            disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        const bool hist=mask&CALC_DIRTY_HIST;
        const bool natural=st->natural && ((mask&CALC_DIRTY_ED) || (hist && naturalEditingWide(st)));
        if (!sheet && hist && !natural) drawCalcHistory(disp,st);
        if (!sheet && natural) {
            naturalPaint(disp,st,false,hist);
        } else if (!sheet && (mask & CALC_DIRTY_ED)) {
            disp->draw_box(0, CALC_ED_Y0, LCD_PIX_W - 1, CALC_ED_Y1, -1, UI_COL_WHITE);
            bool ed_focused = (st->hist_focus < 0 && st->popup == POPUP_NONE);
            drawEditorBox(disp, &st->editor, st->ink,
                          CALC_ED_BOX_X, CALC_ED_BOX_Y, CALC_ED_BOX_W, CALC_ED_BOX_H,
                          CALC_ED_TEXT_X, CALC_ED_TEXT_Y, CALC_ED_VIS_CHARS,
                          ed_focused, st->cursor_visible && !st->engine.isBusy());
        }
        if (st->popup != POPUP_NONE && (mask & (CALC_DIRTY_HIST | CALC_DIRTY_ED))) {
            drawCalcPopup(disp, st);
        }
        if(!sheet && (hist || (mask & CALC_DIRTY_SOFT)))drawCalcKeys(disp,st);
        if (mask & CALC_DIRTY_SOFT) {
            drawSoftkeyBar(disp, st);
        }
    } else if (!(mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT))) {
        if (mask & CALC_DIRTY_TOP) {
            drawTopBar(disp, st);
            if (mask & CALC_DIRTY_SOFT) {
                disp->endFrame();
                disp->beginFrame();
            }
        }
        if (mask & CALC_DIRTY_SOFT) drawSoftkeyBar(disp, st);
    } else {
        FrameTrace trace;
        const bool graph = st->mode == MODE_PLOT && st->popup == POPUP_NONE;
        const bool soft = (mask & CALC_DIRTY_SOFT) != 0;
        const bool toggle = graph && (mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) == CALC_DIRTY_TRACE_MODE;
        const bool trace_only = toggle || (graph && (mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_SOFT)) == CALC_DIRTY_TRACE);
        drawTopBar(disp, st, &trace, trace_only && !(mask & CALC_DIRTY_TOP) && !st->shift);
        if (trace_only) {
            // Flush the header separately, avoiding the rectangle spanning
            // the entire screen width from the header down to the cursor.
            disp->endFrame();
            disp->beginFrame();
            if (toggle || soft) {
                // Keep the softkey and marker writes disjoint, too.
                drawSoftkeyBar(disp, st, toggle && !soft);
                disp->endFrame();
                disp->beginFrame();
            }
        } else if (st->mode == MODE_SYMB) {
            if (st->popup==POPUP_NONE) drawSymbView(disp,st);
            else disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        } else if (st->mode == MODE_TABLE) {
            if (!st->popup) drawTableView(disp, st);
            else disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        } else if(st->popup!=POPUP_PLOT_CALC) {
            drawPlotCanvas(disp, st);
        }
        if (st->popup != POPUP_NONE) drawCalcPopup(disp, st);
        else if (st->mode == MODE_PLOT) drawTraceMarker(disp, st, trace, trace_only);
        if (!trace_only) drawSoftkeyBar(disp, st);
    }
    // A live equation field redraw rebuilds the SYMB form, including row six.
    // Restore its still-visible validation message just as in a full frame.
    if (((mask & CALC_DIRTY_HIST) || (st->mode==MODE_SYMB && (mask&CALC_DIRTY_ED))) && st->toast_until_ms &&
        (st->popup != POPUP_NONE || st->mode == MODE_SYMB || st->mode == MODE_TABLE ||
         naturalEditingWide(st))) {
        drawModalToast(disp, st);
    }
    disp->endFrame();

    finishDecisionFrame(st,mask);
}

/* ============================================================================
 * Keymap Translation for Editor Input (Calc Editor & Plot f(x) Editor)
 * ============================================================================ */

// A transient toast is not enough in a data grid: another digit or F5
// could silently store a different number before the next paint.
void rejectFieldKey(CalcState *st, const char *msg) {
    if (!gridPopup(st->popup)) {
        setToast(st, msg);
        return;
    }
    st->grid.inputError = msg;
    st->grid.errorShown = false;
    st->dirty_mask = CALC_DIRTY_FULL;
}

bool handleSimpleCellInput(CalcState *st, char *buf, size_t cap, uint32_t key) {
    int alpha = st->alpha;
    if (buf == NULL || cap < 2U) return false;
    bool shifted = st->shift != 0;
    size_t len = strlen(buf);

    if (key == KEY_BACKSPACE) {
        if (shifted) {
            buf[0] = '\0';
            st->shift = 0;
        } else if (len > 0U) {
            buf[len - 1U] = '\0';
        }
        return true;
    }

    if (!shifted && alpha != 0) {
        char ch = mapAlphaChar(key, (alpha == 1));
        if (ch != 0) {
            if (len + 1U >= cap) { rejectFieldKey(st, UI_TR("Field full","输入栏已满")); return true; }
            buf[len] = ch;
            buf[len + 1U] = '\0';
            return true;
        }
    }

    const char *ins = NULL;
    if (shifted) {
        switch (key) {
        case KEY_3:      ins = "pi"; break;
        case KEY_XTPHIN: ins = "e"; break;
        case KEY_X2:     ins = "sqrt("; break;
        case KEY_2:      ins = "i"; break;
        default:         break;
        }
        if (ins != NULL) {
            st->shift = 0;
        } else {
            return false;
        }
    } else {
        switch (key) {
        case KEY_0:              ins = "0"; break;
        case KEY_1:              ins = "1"; break;
        case KEY_2:              ins = "2"; break;
        case KEY_3:              ins = "3"; break;
        case KEY_4:              ins = "4"; break;
        case KEY_5:              ins = "5"; break;
        case KEY_6:              ins = "6"; break;
        case KEY_7:              ins = "7"; break;
        case KEY_8:              ins = "8"; break;
        case KEY_9:              ins = "9"; break;
        case KEY_DOT:            ins = "."; break;
        case KEY_NEGATIVE:       ins = "-"; break;
        case KEY_SUBTRACTION:    ins = "-"; break;
        case KEY_PLUS:           ins = "+"; break;
        case KEY_MULTIPLICATION: ins = "*"; break;
        case KEY_DIVISION:       ins = "/"; break;
        case KEY_ABC:            ins = "/"; break;
        case KEY_X2:
            // As in Calc: append a postfix ^2, never replace the base.
            // A blank cell is not the last result, even when Ans exists.
            if (!gridPopup(st->popup)) return false;
            if (!len || strchr("(+-*/^", buf[len-1])) {
                rejectFieldKey(st, UI_TR("Square needs a value","请先输入值再平方"));
                return true;
            }
            ins = "^2";
            break;
        case KEY_XY:             ins = "^"; break;
        case KEY_LEFTBRACKET:    ins = "("; break;
        case KEY_RIGHTBRACKET:   ins = ")"; break;
        case KEY_XTPHIN:         ins = "x"; break;
        default:                 return false;
        }
    }

    size_t add = strlen(ins);
    if (len + add < cap) {
        memcpy(buf + len, ins, add + 1U);
    } else {
        rejectFieldKey(st, UI_TR("Field full","输入栏已满"));
    }
    return true;
}

/* Returns true if key was handled as text/editing input */
static bool insertAlpha(CalcState *st,CalcEditor *ed,char ch,int width) {
    const char text[3]={'*',ch,0};
    const bool implicit=st->natural && ed==&st->editor && st->mode==MODE_CALC &&
        ch!='e' && ch!='E' && ((ch>='a' && ch<='z') || (ch>='A' && ch<='Z')) &&
        naturalProductBefore(*ed,ed->cursor,false);
    return editorInsert(ed,text+(implicit ? 0 : 1),0,width);
}

bool handleEditorKey(CalcState *st, CalcEditor *ed, int vis_chars,
                            uint32_t key, bool allow_auto_ans) {
    bool shifted = (st->shift != 0);

    if (key == KEY_LEFT) {
        if (shifted) {
            ed->cursor = 0;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            const int target=ed->cursor && ed->buf[ed->cursor-1]==')' ? editorStructureArrow(*ed,-1) : -1;
            editorMoveCursor(ed,target<0 ? -1 : target-ed->cursor,vis_chars);
        }
        return true;
    }
    if (key == KEY_RIGHT) {
        if (shifted) {
            ed->cursor = ed->len;
            editorUpdateScroll(ed, vis_chars);
            st->shift = 0;
        } else {
            const int target=ed->buf[ed->cursor]==',' ? editorStructureArrow(*ed,1) : -1;
            editorMoveCursor(ed,target<0 ? 1 : target-ed->cursor,vis_chars);
        }
        return true;
    }
    if (key == KEY_BACKSPACE) {
        if (shifted) {
            editorClear(ed);
            st->shift = 0;
        } else {
            editorBackspace(ed, vis_chars);
        }
        return true;
    }

    /* Sticky ALPHA mode (when not overridden by one-shot SHIFT) */
    if (!shifted && st->alpha != 0) {
        char ch = mapAlphaChar(key, (st->alpha == 1));
        if (ch != 0) {
            if (!insertAlpha(st,ed,ch,vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            return true;
        }
    }

    const char *ins = NULL;
    int back = 0;
    bool auto_ans = false;

    if (shifted) {
        if (key == KEY_VARS) {
            openCharsPopup(st);
            return true;
        }
        if (key == KEY_MATH) {
            st->shift = 0;
            st->popup = POPUP_CAS;
            st->popup_sel = 0;
            st->dirty_mask = CALC_DIRTY_FULL;
            return true;
        }
        if (key == KEY_4 && ed == &st->editor) {
            openGrid(st, true);
            return true;
        }
        if (key == KEY_7 && ed == &st->editor) {
            openGrid(st, false);
            return true;
        }
        if (key == KEY_0 && ed == &st->editor) {
            openHelpPopup(st);
            return true;
        }
        if (key == KEY_LEFTBRACKET) { /* SHIFT+( = Copy */
            st->shift = 0;
            if (ed->len > 0) {
                copyStrSafe(st->clipboard, sizeof(st->clipboard), ed->buf);
                setToast(st, UI_TR("Copied editor","已复制输入式"));
            } else if (st->hist_count > 0 && !st->hist[st->hist_count - 1].displayError()) {
                const char *res = st->hist[st->hist_count - 1].visibleResult(st->live_matrix);
                if (strlen(res) >= sizeof(st->clipboard)) {
                    setToast(st, UI_TR("Result too long - use ans","结果太长，请用 ans"));
                } else {
                    copyStrSafe(st->clipboard, sizeof(st->clipboard), res);
                    setToast(st, UI_TR("Copied last result","已复制上次结果"));
                }
            } else {
                setToast(st, UI_TR("Nothing to copy","没有可复制的内容"));
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (key == KEY_RIGHTBRACKET) { /* SHIFT+) = Paste */
            st->shift = 0;
            if (CalcPyTakePendingClipboard) CalcPyTakePendingClipboard(st->clipboard, sizeof(st->clipboard));
            if (st->clipboard[0] != '\0') {
                if (strchr(st->clipboard,'\n') && (!st->natural || ed!=&st->editor || ed->len))
                    setToast(st,UI_TR("Paste equations in empty Natural","请在空白自然输入区粘贴"));
                else if (!editorInsert(ed, st->clipboard, 0, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            } else {
                setToast(st, UI_TR("Clipboard empty","没有可粘贴的内容"));
            }
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }
        if (key == KEY_COMMA) { /* SHIFT+, = Mem */
            st->shift = 0;
            uint32_t used_kb = getHeapAllocateSize() / 1024U;
            uint32_t tot_kb = (uint32_t)(getTotalHeapCapacity() / 1024U);
            uint32_t free_kb = (tot_kb > used_kb) ? (tot_kb - used_kb) : 0U;
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("RAM free: %lu/%lu KB","可用内存：%lu/%lu KB"),
                     (unsigned long)free_kb, (unsigned long)tot_kb);
            setToast(st, st->scratch);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return true;
        }

        switch (key) {
        case KEY_X2:             ins = "sqrt()";      back = 1; break;
        case KEY_XY:             ins = "^(1/)";       back = 1; break;
        case KEY_SIN:            ins = "asin()";      back = 1; break;
        case KEY_COS:            ins = "acos()";      back = 1; break;
        case KEY_TAN:            ins = "atan()";      back = 1; break;
        case KEY_LN:             ins = "exp()";       back = 1; break;
        case KEY_LOG:            ins = "10^()";       back = 1; break;
        case KEY_XTPHIN:         ins = "e";           break;
        case KEY_ABC:            ins = "*pi/180";     break;
        case KEY_NEGATIVE:       ins = "abs()";       back = 1; break;
        case KEY_DOT:            ins = "=";           break;
        case KEY_PLUS:           ins = kSumTemplate; back = kSumCursorBack; break;
        case KEY_SUBTRACTION:    ins = kPolarAngle;    break;
        case KEY_MULTIPLICATION: ins = "!";           break;
        case KEY_DIVISION:       ins = "^(-1)";       break;
        case KEY_1:              ins = ":=";          break;
        case KEY_2:              ins = "i";           break;
        case KEY_3:              ins = "pi";          break;
        case KEY_5:              ins = "[";           break;
        case KEY_6:              ins = "]";           break;
        case KEY_8:              ins = "{";           break;
        case KEY_9:              ins = "}";           break;
        case KEY_ENTER:          ins = "ans";         break;
        default:                 break;
        }
        if (ins != NULL) {
            st->shift = 0;
            if (!editorType(ed, ins, back, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            return true;
        }
        return false;
    }

    if (key == KEY_ABC && ed == &st->editor && ed->len == 0 && allow_auto_ans) {
        handleResultView(st);
        return true;
    }

    switch (key) {
    case KEY_0:              ins = "0"; break;
    case KEY_1:              ins = "1"; break;
    case KEY_2:              ins = "2"; break;
    case KEY_3:              ins = "3"; break;
    case KEY_4:              ins = "4"; break;
    case KEY_5:              ins = "5"; break;
    case KEY_6:              ins = "6"; break;
    case KEY_7:              ins = "7"; break;
    case KEY_8:              ins = "8"; break;
    case KEY_9:              ins = "9"; break;
    case KEY_DOT:            ins = "."; break;
    case KEY_COMMA:          ins = ","; break;
    case KEY_LEFTBRACKET:    ins = "("; break;
    case KEY_RIGHTBRACKET:   ins = ")"; break;
    case KEY_PLUS:           ins = "+"; auto_ans = true; break;
    case KEY_SUBTRACTION:    ins = "-"; auto_ans = true; break;
    case KEY_MULTIPLICATION: ins = "*"; auto_ans = true; break;
    case KEY_DIVISION:       ins = "/"; auto_ans = true; break;
    case KEY_ABC:            ins = "/"; break;
    case KEY_X2:             ins = "^2"; auto_ans = true; break;
    case KEY_XY:             ins = "^";  auto_ans = true; break;
    case KEY_SIN:            ins = "sin()";   back = 1; break;
    case KEY_COS:            ins = "cos()";   back = 1; break;
    case KEY_TAN:            ins = "tan()";   back = 1; break;
    case KEY_LN:             ins = "ln()";    back = 1; break;
    case KEY_LOG:            ins = "log10()"; back = 1; break;
    case KEY_XTPHIN:         ins = "x"; break;
    case KEY_NEGATIVE:       ins = "-"; break;
    default:                 return false;
    }

    if (auto_ans && allow_auto_ans && ed->len == 0 && st->engine.hasAnswer()) {
        editorInsert(ed, "ans", 0, vis_chars);
    }
    if (!editorType(ed, ins, back, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
    return true;
}

/* ============================================================================
 * Popup Action & Key Handling
 * ============================================================================ */

static void applyTemplatePopup(CalcState *st, int idx) {
    const CalcTemplateItem *items =
        templateBank(st->popup==POPUP_CAS);
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    if (idx < 0 || idx >= count) return;

    int vis_chars = CALC_ED_VIS_CHARS;
    CalcEditor *ed = activeEditor(st, &vis_chars);
    closePopup(st);
    st->hist_focus = -1;
    if (!editorInsert(ed, items[idx].text, items[idx].cursor_back, vis_chars,true))
        setToast(st, UI_TR("Editor full","编辑区已满"));
    resetCursorBlink(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

static void deleteHistoryCard(CalcState *st) {
    st->shift=0;const int i=st->hist_focus;
    if(i<0||i>=st->hist_count)return;
    if(i==st->hist_count-1)retireResultView(st);
    if(st->eng_card==i){st->eng_card=-1;st->eng_shift=0;}
    else if(st->eng_card>i)--st->eng_card;
    st->hist.erase(i,st->hist_count);--st->hist_count;
    st->history_dirty=true;st->hist_hscroll=0;
    st->hist_focus=std::min(i,st->hist_count-1);
    histEnsureVisible(st);st->dirty_mask=CALC_DIRTY_FULL;
}
// Popup-local query and match indices share the inactive catalog storage.
// The full history is bounded (64), and the literal query is at most 23
// bytes. No allocation, disk reads, worker evaluation, or editor edits.
static void historyFilter(CalcState *st,int selected=0) {
    st->cat_match_count=0;
    for(int i=st->hist_count-1;i>=0;--i) {
        const auto &e=st->hist[i];
        if(!st->cat_query_len) {
            st->hist_matches[st->cat_match_count++]=uint8_t(i);
            continue;
        }
        // Search only persisted values. A live matrix preview and an old
        // error's temporary alternate must never become a new answer.
        const bool primary=!e.is_error && strstr(e.result,st->cat_query);
        const bool other=!primary && !e.is_error && strstr(e.savedAlternate(),st->cat_query);
        if(primary||other||strstr(e.expr,st->cat_query))
            st->hist_matches[st->cat_match_count++]=uint8_t(i|(other?CalcState::HistoryAlternate:0U));
    }
    st->popup_sel=std::max(0,std::min(selected,int(st->cat_match_count)-1));
    st->cat_scroll=st->popup_sel>4?st->popup_sel-4:0;
    st->dirty_mask=CALC_DIRTY_FULL;
}
void openHistorySearch(CalcState *st) {
    if(st->eval_pending||st->engine.isBusy()) {
        setToast(st,UI_TR("Find: wait for calculation","查找：请等待计算"));return;
    }
    st->shift=0;st->toast_until_ms=0;
    st->popup=POPUP_HISTORY;st->cat_id=0;st->cat_query_len=0;st->cat_query[0]=0;
    historyFilter(st);
}
static const char *wrapPrefix(uint32_t key,bool shifted);
// A literal query is not an editor: insert the corresponding visible
// spelling/prefix with no auto-parentheses, hidden defaults or evaluation.
// Normal math and Shift legends are shared with the Calc editor; local
// ALPHA continues to override only unshifted keys.
static const char *historyQueryToken(uint32_t key,bool shifted) {
    switch(key) {
    case KEY_SIN:case KEY_COS:case KEY_TAN:case KEY_LN:case KEY_LOG:
        return wrapPrefix(key,shifted);
    case KEY_X2: return shifted ? "sqrt(" : "^2";
    case KEY_XY: return shifted ? "^(1/" : "^";
    case KEY_XTPHIN: return shifted ? "e" : "x";
    case KEY_NEGATIVE: return shifted ? "abs(" : "-";
    case KEY_DOT: return shifted ? "=" : ".";
    case KEY_PLUS: return shifted ? "sum(" : "+";
    case KEY_SUBTRACTION: return shifted ? nullptr : "-";
    case KEY_MULTIPLICATION: return shifted ? "!" : "*";
    case KEY_DIVISION: return shifted ? "^(-1)" : "/";
    case KEY_ABC: return shifted ? "*pi/180" : "/";
    case KEY_ENTER: return shifted ? "ans" : nullptr;
    case KEY_COMMA: return shifted ? nullptr : ",";
    case KEY_LEFTBRACKET: return shifted ? nullptr : "(";
    case KEY_RIGHTBRACKET: return shifted ? nullptr : ")";
    default:break;
    }
    if(shifted)switch(key) {
    case KEY_1:return ":=";
    case KEY_2:return "i";
    case KEY_3:return "pi";
    case KEY_5:return "[";
    case KEY_6:return "]";
    case KEY_8:return "{";
    case KEY_9:return "}";
    default:break;
    }
    return nullptr;
}
static void historySearchKey(CalcState *st,uint32_t key,bool repeat,bool shifted) {
    if(st->toast_until_ms){st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;}
    if(!repeat&&(key==KEY_ON||key==KEY_F6)){closePopup(st);return;}
    if(!repeat&&key==KEY_ALPHA){st->cat_id=(st->cat_id+1)%3;st->dirty_mask=CALC_DIRTY_FULL;return;}
    if(key==KEY_UP||key==KEY_DOWN){
        const int next=shifted ? (key==KEY_UP ? 0 : int(st->cat_match_count)-1) :
                                st->popup_sel+(key==KEY_UP ? -1 : 1);
        if(next>=0&&next<st->cat_match_count&&next!=st->popup_sel){
            const int old=st->popup_sel,scroll=st->cat_scroll;
            st->popup_sel=next;
            if(next<st->cat_scroll)st->cat_scroll=next;
            if(next>=st->cat_scroll+5)st->cat_scroll=next-4;
            if(st->cat_scroll==scroll && !(st->dirty_mask&~CALC_DIRTY_POPUP))
                markPopupMove(st,old,scroll);
            else st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }
    if(!repeat&&st->cat_match_count&&(key==KEY_F2||key==KEY_F3||(key==KEY_ENTER&&!shifted)||
                                           key==KEY_F4||key==KEY_F5)){
        const int i=int(st->historyMatchIndex(st->popup_sel));
        const auto &e=st->hist[i];
        if(key==KEY_F4){
            st->hist_focus=i;deleteHistoryCard(st);st->hist_focus=-1;
            historyFilter(st,st->popup_sel);return;
        }
        if(key==KEY_F5){
            // Insert the exact representation shown in the matched row,
            // without reviving an archived F<>D card as the live CAS answer.
            if(e.is_error||!insertEditorResult(st,st->historyMatchValue(st->popup_sel)))return;
            st->hist_focus=-1;
        }else if(key==KEY_F2){
            editorSetText(&st->editor,e.expr,CALC_ED_VIS_CHARS);
            st->hist_focus=-1;
        }else{
            st->hist_focus=i;st->hist_hscroll=0;
            st->eng_card=-1;st->eng_shift=0;histEnsureVisible(st);
        }
        closePopup(st);resetCursorBlink(st);return;
    }
    if(key==KEY_BACKSPACE||(!repeat&&key==KEY_F1)){
        if(st->cat_query_len){
            st->cat_query_len=(key==KEY_F1||shifted)?0:st->cat_query_len-1;
            st->cat_query[st->cat_query_len]=0;historyFilter(st);
        }
        return;
    }
    if(repeat)return;
    // ALPHA mode is local (numeric, lowercase, uppercase), so leaving the
    // sheet restores exactly the editor's original physical alpha latch.
    char ch=!shifted&&st->cat_id?mapAlphaChar(key,st->cat_id==2):0;
    const char *token=nullptr;
    if(!ch){
        if(!shifted){
            const int k=keyToDigitIndex(key);
            if(k>=0)ch=char('0'+(k+1)%10);
        }
        if(!ch) token=historyQueryToken(key,shifted);
    }
    if(ch){st->scratch[0]=ch;st->scratch[1]=0;token=st->scratch;}
    if(!token)return;
    const size_t n=strlen(token);
    if(st->cat_query_len+n>=sizeof(st->cat_query)){setToast(st,UI_TR("Search text is full","查找栏已满"));return;}
    memcpy(st->cat_query+st->cat_query_len,token,n+1);
    st->cat_query_len+=n;historyFilter(st);
}
static constexpr int MENU_DELETE_CARD=-1;
static void applyMenuAction(CalcState *st, int idx) {
    // History has explicit destructive actions (BS, Del, Clear History)
    // and never alters Ans or variables. Keep the confirmation only for
    // resetting the independent CAS state.
    if (idx==8 && st->popup!=POPUP_CONFIRM) {
        st->popup = POPUP_CONFIRM;
        st->popup_sel = idx;
        st->var_gate=0;
        st->toast_until_ms=0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    closePopup(st);
    switch (idx) {
    case MENU_DELETE_CARD:
        deleteHistoryCard(st);return;
    case 0: /* Apps */
        st->rootRequest=2;
        return;
    case 1: /* CAS Catalog */
        openCatalogPopup(st);
        return;
    case 2: /* Variables (VARS) */
        openVarsPopup(st);
        return;
    case 3: /* Matrix editor */
        openGrid(st, true);
        return;
    case 4: /* Plot objects (SYMB) */
        openMixed(st);
        return;
    case 5: /* 2D Math View */
        openPrettyPopup(st, (st->hist_focus >= 0) ? st->hist_focus : (st->hist_count - 1));
        return;
    case 6: /* Modes */
        openModesPopup(st);
        return;
    case 7: /* Clear History */
        retireResultView(st);
        st->hist.clear();
        st->hist_count = 0;
        st->hist_focus = -1;
        st->eng_card = -1; st->eng_shift = 0;
        st->hist_scroll = 0;
        st->hist_hscroll = 0;
        st->history_dirty = true;
        setToast(st, UI_TR("History cleared","已清空历史"));
        break;
    case 8: /* Restart CAS */
        if (st->engine.isBusy()) {
            setToast(st, UI_TR("Wait for CAS","请等待 CAS"));
        } else if (st->engine.beginReset()) {
            retireResultView(st);
            st->reset_pending = true;
            setToast(st, UI_TR("Resetting CAS...","正在重启 CAS…"));
        } else setToast(st, UI_TR("CAS not ready","CAS 未启动完成"));
        break;
    default:
        break;
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}

int keyToDigitIndex(uint32_t key) {
    switch (key) {
    case KEY_1: return 0;
    case KEY_2: return 1;
    case KEY_3: return 2;
    case KEY_4: return 3;
    case KEY_5: return 4;
    case KEY_6: return 5;
    case KEY_7: return 6;
    case KEY_8: return 7;
    case KEY_9: return 8;
    case KEY_0: return 9;
    default:    return -1;
    }
}

void markPopupMove(CalcState *st, int old_focus, int old_scroll) {
    if (!(st->dirty_mask & CALC_DIRTY_POPUP)) {
        st->old_focus = old_focus;
        st->old_scroll = old_scroll;
    }
    st->dirty_mask |= CALC_DIRTY_POPUP;
}



// Nothing in the graph raster depends on Trace vs Pan, even the legend
// retains the selected slot. Reuse only a clean, fully settled view and
// the marker's saved background. Never hide a queued full redraw.
static void openRecurrence(CalcState *st) {
    if (st->engine.isBusy() || !st->engine.isReady() || st->eval_pending ||
        st->vars_pending || st->purge_pending || st->reset_pending) {
        setToast(st,UI_TR("Wait for CAS","请等待 CAS"));
        return;
    }
    const CalcEditor &ed=st->editor;
    const int at=ed.cursor;
    if (editorInString(ed.buf,at) || (at && !strchr("([{,=+-*/^",ed.buf[at-1])) ||
        (at<ed.len && !strchr(")]},=+-*/^",ed.buf[at]))) {
        setToast(st,UI_TR("rsolve: place cursor in a free field","rsolve: 请将光标移到空参数"));
        return;
    }
    new (&st->rec) calc_rec::Form{};
    st->rec.second=true;
    for (int i=0;i<calc_rec::Count;++i)
        st->rec.cells[i][0]=i==calc_rec::C ? '0' : '1';
    st->popup=POPUP_RECURRENCE;
    st->popup_sel=0;
    st->rec.savedAlpha=st->alpha;
    if (st->alpha) st->dirty_mask|=CALC_DIRTY_TOP;
    st->alpha=0;
    st->rec.dirty=calc_rec::Form::Layout;
    invalidateModalBody(st);
    st->toast_until_ms=0;
    st->dirty_mask|=CALC_DIRTY_SOFT;
}

static void recurrenceKey(CalcState *st,uint32_t key) {
    using namespace calc_rec;
    Form &f=st->rec;
    int &pos=st->popup_sel;
    if (f.blocked) {
        // Never turn a mistyped "2*3" into 23. Acknowledge the rejected
        // key without deleting the preceding digit, or clear the field.
        if (key!=KEY_BACKSPACE && key!=KEY_F4) return;
        f.blocked=false;
        f.error=nullptr;
        f.dirty|=Form::Footer;
        invalidateModalBody(st);
        if (key==KEY_BACKSPACE && !st->shift) return;
    }
    if (key==KEY_F2 && !f.second) return;
    if (key==KEY_F1 || key==KEY_F2) {
        if (key==KEY_F1) f.second=!f.second;
        else f.startZero=!f.startZero;
        if (!f.visible(pos)) pos=pos==B ? A : First;
        f.editing=false;
        f.error=nullptr;
        f.dirty=Form::Layout;
        invalidateModalBody(st);
        st->dirty_mask|=CALC_DIRTY_SOFT;
        return;
    }

    const int old=pos;
    const char *error=nullptr;
    if (key==KEY_F5 || key==KEY_ENTER) {
        int bad=pos;
        if ((error=compose(f,bad,st->scratch,sizeof(st->scratch)))) {
            pos=bad;
            f.editing=false;
        } else if (!editorInsert(&st->editor,st->scratch,2,CALC_ED_VIS_CHARS)) {
            error=UI_TR("Editor full. F6 to keep original","编辑区满，F6 保留原式");
        } else {
            closePopup(st);
            resetCursorBlink(st);
            return; // Insert only. A separate ENTER submits the ordinary text.
        }
    } else if (key==KEY_UP || key==KEY_LEFT || key==KEY_DOWN || key==KEY_RIGHT) {
        const int step=key==KEY_UP || key==KEY_LEFT ? Count-1 : 1;
        do { pos=(pos+step)%Count; } while (!f.visible(pos));
        f.editing=false;
    } else {
        char *s=f.cells[pos];
        const size_t n=strlen(s);
        if (key==KEY_F4 || (key==KEY_BACKSPACE && st->shift)) *s=0;
        else if (key==KEY_BACKSPACE) { if (n) s[n-1]=0; }
        else if (key!=KEY_F3) {
            const int digit=keyToDigitIndex(key);
            const char ch=digit>=0 ? '0'+(digit+1)%10 :
                key==KEY_NEGATIVE || key==KEY_SUBTRACTION ? '-' :
                key==KEY_DIVISION || key==KEY_ABC ? '/' : key==KEY_DOT ? '.' : 0;
            if (!ch || st->shift) {
                f.blocked=true;
                f.error=UI_TR("Use digits, (-), /. BS to continue","输入数字、负号或 /，BS 继续");
                f.dirty|=Form::Footer;
                invalidateModalBody(st);
                return;
            }
            const size_t end=f.editing ? n : 0;
            if (end+1<sizeof(f.cells[0])) {
                s[end]=ch;
                s[end+1]=0;
            } else error=UI_TR("Field full. BS to correct","输入栏已满，BS 修改");
        }
        f.editing=true;
    }
    if (error!=f.error) f.dirty|=Form::Footer;
    f.error=error;
    f.dirty|=(1u<<old)|(1u<<pos);
    invalidateModalBody(st);
}

// Find uses the text before the cursor so a pending ')' after sin( does
// not become part of the query. Neither the draft nor any answer is copied.
void findHistoryInput(CalcState *st) {
    const auto &ed=st->editor;
    if (st->popup==POPUP_MENU) closePopup(st);
    if (ed.cursor>ed.len || ed.wrap) return;
    if (st->eval_pending || st->engine.isBusy()) {
        setToast(st,UI_TR("Find: wait for calculation","查找：请等待计算"));
        return;
    }
    if (!st->hist_count) {
        setToast(st,st->history_read_failed ? UI_TR("History read failed - session only","历史读取失败，仅本次") :
                 UI_TR("Find: history empty","查找：历史为空"));
        return;
    }
    const int previous=st->hist_focus;
    const int i=ed.cursor ? st->hist.findInput(st->hist_count,previous,ed.buf,ed.cursor,
                                   st->scratch,sizeof(st->scratch)) : st->hist_count-1;
    if (i<0 || i==previous) {
        setToast(st,i<0 ? UI_TR("Find: no input match","查找：未找到匹配输入") : UI_TR("Find: only match","查找：仅此一项匹配"));
        return;
    }
    if (st->toast_until_ms &&
        !strncmp(UIFontLabelStart(st->toast_msg),ui_language_zh?"查找：":"Find:",ui_language_zh?9:5)) st->toast_until_ms=0;
    st->hist_focus=i;
    st->hist_hscroll=0;
    histEnsureVisible(st);
    st->dirty_mask|=previous<0 ? CALC_DIRTY_FULL : CALC_DIRTY_HIST | CALC_DIRTY_SOFT;
}

static void toggleAlphaPreference(CalcState *st) {
    st->quick_alpha=!st->quick_alpha;
    config_set_calc_alpha_once(st->quick_alpha);
    st->alpha=0;
    refreshIndicators(st,false);
}

static void chooseInspect(CalcState *,unsigned);
void handlePopupKey(CalcState *st, uint32_t key) {
    if (gridPopup(st->popup)) {
        gridKey(st, key);
        return;
    }
    if(st->popup==POPUP_CATALOG&&st->help_page){
        if(key==KEY_F6||key==KEY_F3||key==KEY_ON){st->help_page=0;st->dirty_mask=CALC_DIRTY_FULL;return;}
        if(key==KEY_F4||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){
            const unsigned pages=CalcDirectoryCard::helpPages(st->cat_matches[st->popup_sel]);
            if(pages>1){
                st->help_page=1+(st->help_page-1+pages+((key==KEY_LEFT||key==KEY_UP)?-1:1))%pages;
                st->dirty_mask=CALC_DIRTY_FULL;
            }
            return;
        }
        if(key!=KEY_F5&&key!=KEY_ENTER)return;
        st->help_page=0;
    }
    if(st->popup==POPUP_VARS && st->vars_panel && (key==KEY_F6||key==KEY_ON)){
        st->vars_panel=0;st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    if (key == KEY_F6) {
        closePopup(st);
        return;
    }

    if (st->popup == POPUP_EQUATION) {
        const auto info=calc_eq::analyze(st->editor.buf);
        const unsigned count=calc_eq::choices(info), n=count+1+calc_eq::canAdd(st->editor.buf,info);
        const int digit=keyToDigitIndex(key);
        constexpr unsigned rows=UI_Chrome::MenuRows::count;
        const unsigned first=unsigned(st->popup_sel)/rows*rows;
        if(key==KEY_ON)closePopup(st);
        else if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT){
            const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:1;
            const unsigned next=st->shift&&(dir==-2||dir==2)?(dir<0?0:n-1):
                datum::PageCursor::movePaged(st->popup_sel,n,1,rows,dir).index;
            movePicker(st,next);
        } else if(key==KEY_F5||key==KEY_ENTER||(digit>=0&&unsigned(digit)<rows&&first+unsigned(digit)<n)){
            const unsigned which=digit>=0?first+unsigned(digit):unsigned(st->popup_sel);
            closePopup(st);
            if (which<=count) submitEquation(st,which==count,which);
            else {
                auto &ed=st->editor;
                if (ed.len+1>=int(sizeof ed.buf)) setToast(st,UI_TR("No room for another row","没有空间添加方程"));
                else {
                    ed.cursor=ed.len;
                    editorInsert(&ed,"\n",0,CALC_ED_VIS_CHARS);
                    resetCursorBlink(st);
                }
            }
        }
        return;
    }

    if (st->popup==POPUP_RESULT_ROWS) {
        if (key==KEY_F3) {
            const auto v=calc_result_rows::View::open(st->live_matrix,st->live_shape);
            if (v.payload && unsigned(st->popup_sel)<v.rows) {
                char rowBuf[96]; size_t pos=0;
                for (unsigned c=0; c<v.cols && pos+2<sizeof(rowBuf); ++c) {
                    char cell[16];
                    if (!v.cell(unsigned(st->popup_sel),c,cell)) break;
                    if (c) rowBuf[pos++]=',';
                    const size_t n=strlen(cell);
                    if (pos+n>=sizeof(rowBuf)) break;
                    memcpy(rowBuf+pos,cell,n); pos+=n;
                }
                rowBuf[pos]='\0';
                copyStrSafe(st->clipboard,sizeof(st->clipboard),rowBuf);
                setToast(st,UI_TR("Row copied","已复制该行"));
            }
        }
        else {
            const int last=(st->live_shape>>4)-1;
            const int before=st->popup_sel;
            int next=before;
            const int number=keyToDigitIndex(key);
            if(!st->shift && number>=0 && number<=last) next=number;
            if (key==KEY_F1 || key==KEY_UP) next=st->shift ? 0 : before-1;
            if (key==KEY_F2 || key==KEY_DOWN) next=st->shift ? last : before+1;
            if (next!=before && next>=0 && next<=last) {
                st->popup_sel=next;
                invalidateModalBody(st);
                if (!before || before==last || !next || next==last) st->dirty_mask|=CALC_DIRTY_SOFT;
            }
        }
        return; // no text, selections or expression/clipboard commands
    }
    if (st->popup==POPUP_RECURRENCE) {
        recurrenceKey(st,key);
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_0 && !st->shift) {
        closePopup(st);st->rootRequest=2;
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_F3 &&
        !st->shift && st->editor.cursor>0) {
        findHistoryInput(st);
        return;
    }
    if (st->popup==POPUP_MENU && st->mode==MODE_CALC && key==KEY_F4 && !st->shift) {
        equationMenu(st);
        return;
    }
    if (st->popup==POPUP_MENU && (key==KEY_F1 || key==KEY_F2)) {
        return;
    }
    if (st->popup==POPUP_CAS && st->mode==MODE_CALC && key==KEY_F3) {
        openRecurrence(st);
        return;
    }
    if (st->popup == POPUP_CHARS) {
        if (st->help_page != 0) {
            datum::MenuSource src{};
            src.count = UNIT_COUNT;
            src.layout = datum::MenuLayout::TwoCol;
            src.allowTopTabFocus = true;
            const auto res = datum::StandardMenu::handleKey(src, unsigned(st->popup_sel % UNIT_COUNT), key);
            if (res.action == datum::MenuAction::Cancelled) closePopup(st);
            else if (res.action == datum::MenuAction::Moved) markPopupMove(st, st->popup_sel);
            if (res.action == datum::MenuAction::Moved || res.action == datum::MenuAction::PageChanged) {
                st->popup_sel = int(res.index);
                if (res.action == datum::MenuAction::PageChanged) st->dirty_mask = CALC_DIRTY_FULL;
                else st->dirty_mask |= CALC_DIRTY_TOP;
            } else if (res.action == datum::MenuAction::Activated) {
                const char *tok = paletteToken(true,res.index);
                int vis_chars = CALC_ED_VIS_CHARS;
                CalcEditor *ed = activeEditor(st, &vis_chars);
                closePopup(st);
                st->hist_focus = -1;
                if (!editorInsert(ed, tok, 0, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
                resetCursorBlink(st);
            }
            return;
        }
        const int cols=CHARS_COLS, old=st->popup_sel;
        const bool wasColumn=st->charColumn;
        const int d=keyToDigitIndex(key);
        if(d>=0){
            if(!st->charColumn && d<CHARS_ROWS){st->popup_sel=d*cols;st->charColumn=true;st->dirty_mask=CALC_DIRTY_FULL;return;}
            if(st->charColumn && d<cols){st->popup_sel=(st->popup_sel/cols)*cols+d;st->charColumn=false;key=KEY_ENTER;}
            else return;
        }else if(st->charColumn){st->charColumn=false;st->dirty_mask=CALC_DIRTY_FULL;}
        if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){
            st->popup_sel=datum::PageCursor::movePaged(old,CHARS_COUNT,cols,CHARS_COUNT,key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-2:2).index;
            if(!wasColumn && old!=st->popup_sel)markPopupMove(st,old);
        } else if (key == KEY_ENTER || key == KEY_F5) {
            const char *tok = paletteToken(false,st->popup_sel);
            int vis_chars = CALC_ED_VIS_CHARS;
            CalcEditor *ed = activeEditor(st, &vis_chars);
            closePopup(st);
            st->hist_focus = -1;
            if (!editorInsert(ed, tok, 0, vis_chars)) setToast(st, UI_TR("Editor full","编辑区已满"));
            resetCursorBlink(st);
        }
        return;
    }

    if (handlePlotPopupKey(st, key)) return;

    if (st->popup == POPUP_MODES) {
        const int group=modeGroup(st->popup_sel);
        const int row=keyToDigitIndex(key);
        if(row>=0){
            if(st->shift || row>=kModeGroupStart[group+1]-kModeGroupStart[group])return;
            const int target=kModeGroupStart[group]+row;
            if(target!=st->popup_sel){st->popup_sel=target;st->dirty_mask=CALC_DIRTY_FULL;}
            key=KEY_ENTER; // numbered settings perform exactly the visible row's action once
        }
        if (key==KEY_UP || key==KEY_DOWN) {
            const int first=kModeGroupStart[group], end=kModeGroupStart[group+1];
            const int n=end-first;
            int next=key==KEY_UP ? -1 : 1;
            next=st->shift ? (key==KEY_UP ? first : end-1) :
                 first+(st->popup_sel-first+n+next)%n;
            const bool toggleLabel=!st->natural && next!=st->popup_sel &&
                (next==MODE_AUTO_SOLVE || st->popup_sel==MODE_AUTO_SOLVE);
            movePicker(st,next);
            if (toggleLabel) st->dirty_mask|=CALC_DIRTY_SOFT;
        } else if (key==KEY_ENTER || key==KEY_F5 || key==KEY_LEFT || key==KEY_RIGHT) {
            const uint8_t before=st->dirty_mask;
            bool redrawTop=false;
            switch (st->popup_sel) {
            case MODE_ANGLE:
                st->deg_mode = !st->deg_mode;
                config_set_calc_deg(st->deg_mode);
                if (st->mode == MODE_TABLE || st->mode == MODE_PLOT) {
                    resamplePlot(st);
                    st->dirty_mask=CALC_DIRTY_FULL;
                }
                redrawTop=true;
                break;
            case MODE_FORMAT:
                st->approx_mode = !st->approx_mode;
                config_set_calc_approx(st->approx_mode);
                redrawTop=true;
                break;
            case MODE_INPUT:
                if (!setNaturalInputMode(st, !st->natural)) return;
                break;
            case MODE_AUTO_SOLVE:
                if (!st->natural) return;
                config_set_calc_auto_solve(!config_get_calc_auto_solve());
                break;
            case MODE_ALPHA:
                toggleAlphaPreference(st);
                redrawTop=true;
                break;
            case MODE_LANGUAGE:
                config_set_language_zh(!ui_language_zh);
                st->toast_until_ms=0;
                st->dirty_mask=CALC_DIRTY_FULL;
                break;
            case MODE_PRETTY:
                st->pretty_mode = !st->pretty_mode;
                config_set_calc_pretty(st->pretty_mode);
                break;
            case MODE_CONTRAST: {
                int c = config_get_contrast();
                if (key == KEY_LEFT) c -= 1;
                else if (key == KEY_RIGHT) c += 1;
                else c = (c >= 100) ? 40 : (c + 10);
                if (c < 20) c = 20;
                if (c > 110) c = 110;
                config_set_contrast(c);
                ll_disp_set_contrast((uint32_t)c);
                break;
            }
            case MODE_NOTATION:
                config_set_calc_display(config_get_calc_digits(), !config_get_calc_scientific());
                break;
            case MODE_DIGITS: {
                const int count = sizeof(kDisplayDigits) / sizeof(kDisplayDigits[0]);
                const int digits = config_get_calc_digits();
                int i = 0;
                while (i<count && kDisplayDigits[i]!=digits) ++i;
                i = (i + (key == KEY_LEFT ? count-1 : 1)) % count;
                config_set_calc_display(kDisplayDigits[i], config_get_calc_scientific());
                break;
            }
            default:
                break;
            }
            // Preserve an already queued redraw. If the same batch also
            // changed focus, more than two rows could hold stale values.
            if (st->toast_until_ms || (before & ~CALC_DIRTY_TOP) || st->dirty_mask==CALC_DIRTY_FULL)
                st->dirty_mask=CALC_DIRTY_FULL;
            else {
                markPopupMove(st,st->popup_sel);
                if (redrawTop) st->dirty_mask|=CALC_DIRTY_TOP;
            }
        }
        return;
    }

    if (st->popup == POPUP_PRETTY) {
        const int idx = st->pretty_hist_idx;
        if (idx < 0 || idx >= st->hist_count) { closePopup(st); return; }
        const CalcHistEntry &entry = st->hist[idx];
        const bool input = st->pretty_view_mode == 2 || entry.displayError();
        const bool horizontal = key == KEY_LEFT || key == KEY_RIGHT;
        if (horizontal || key == KEY_UP || key == KEY_DOWN) {
            const int size = horizontal ? st->pretty_bounds.width : st->pretty_bounds.height;
            const int span = horizontal ? PRETTY_W : st->pretty_last_res_h;
            const int limit = size > span ? size - span + 8 : 0;
            const bool forward = key == KEY_RIGHT || key == KEY_DOWN;
            const int step = horizontal ? 16 : 12;
            int &pos = horizontal ? st->pretty_pan_x : st->pretty_pan_y;
            int next = st->shift ? (forward ? limit : 0) : pos + (forward ? step : -step);
            if (next < 0) next = 0;
            if (next > limit) next = limit;
            if (pos != next) {
                pos = next;
                invalidateModalBody(st);
            }
        } else if (key == KEY_F2) {
            st->pretty_view_mode = (st->pretty_view_mode + 1) % 3;
            resetPrettyView(st);
        } else if (key == KEY_F4 || key == KEY_F5) {
            const int next = idx + (key == KEY_F4 ? -1 : 1);
            if (next >= 0 && next < st->hist_count) {
                st->pretty_hist_idx = next;
                // Restore the viewed card on Back, but do not turn a
                // SHIFT+F4 preview from the editor into a history selection.
                if (st->hist_focus >= 0) {
                    st->hist_focus = next;
                    st->hist_hscroll = 0;
                    histEnsureVisible(st);
                }
                resetPrettyView(st);
            }
        } else if (key == KEY_F1 || key == KEY_ENTER) {
            // A syntax error leaves its editable draft in place. Recalling
            // that same input must not concatenate "1+" twice.
            const bool sameDraft = entry.displayError() && !strcmp(st->editor.buf,entry.expr);
            if (!sameDraft && !insertEditorResult(st, input ? entry.expr : entry.visibleResult(st->live_matrix),input)) return;
            closePopup(st);
            st->hist_focus = -1;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
        } else if (key == KEY_F3 && st->pretty_view_mode!=2 && entry.canFlip()) {
            if (toggleResultView(st, idx)) resetPrettyView(st);
        }
        return;
    }

    if(st->popup==POPUP_INSPECT){
        datum::MenuSource src{};src.count=5;src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,unsigned(st->popup_sel>=0&&st->popup_sel<5?st->popup_sel:0),key);
        if(res.action==datum::MenuAction::Cancelled)closePopup(st);
        else if(res.action==datum::MenuAction::Activated)chooseInspect(st,res.index);
        else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged){
            st->popup_sel=int(res.index);st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }
    if (st->popup == POPUP_VARS) {
        if (st->vars_pending || st->purge_pending) return;
        const int row=keyToDigitIndex(key);
        if(st->vars_panel==2){
            datum::MenuSource src{};src.count=VAR_KIND_COUNT;src.layout=datum::MenuLayout::TwoCol;
            const auto res=datum::StandardMenu::handleKey(src,st->vars_select,key);
            if(res.action==datum::MenuAction::Activated){switchVarsKind(st,res.index);return;}
            if(res.action==datum::MenuAction::Moved){st->vars_select=res.index;st->dirty_mask=CALC_DIRTY_FULL;}
            return;
        }
        if(st->vars_panel==1){
            if(key==KEY_F3){st->vars_panel=0;st->dirty_mask=CALC_DIRTY_FULL;return;}
            if(key!=KEY_F5&&key!=KEY_ENTER&&key!=KEY_F4&&key!=KEY_BACKSPACE)return;
        }else{
            if(key==KEY_F1){st->vars_panel=2;st->vars_select=st->vars_kind;st->dirty_mask=CALC_DIRTY_FULL;return;}
            if(key==KEY_LEFT||key==KEY_RIGHT){
                switchVarsKind(st,(st->vars_kind+VAR_KIND_COUNT+(key==KEY_LEFT?-1:1))%VAR_KIND_COUNT);return;
            }
            if(key==KEY_F3&&st->vars_list.count){st->vars_panel=1;st->dirty_mask=CALC_DIRTY_FULL;return;}
        }
        if (key==KEY_F5) key=KEY_ENTER;
        const int vis=UI_Chrome::FullRows::count;
        const int old=st->popup_sel,scroll=st->vars_scroll;
        if(!st->vars_panel&&row>=0&&row<vis&&scroll+row<st->vars_list.count){st->popup_sel=scroll+row;key=KEY_ENTER;}
        const bool valid=st->popup_sel>=0&&st->popup_sel<st->vars_list.count;
        if ((key==KEY_ENTER||key==KEY_BACKSPACE||key==KEY_F4) && valid &&
            st->vars_list.items[st->popup_sel].truncated_name) {
            setToast(st, UI_TR("Name too long for VARS","变量名过长，无法使用"));
            return;
        }
        if (!st->vars_panel&&(key==KEY_UP||key==KEY_DOWN)&&st->vars_list.count>0) {
            if(st->shift){
                st->popup_sel+=key==KEY_UP?-vis:vis;
                st->popup_sel=std::max(0,std::min(st->popup_sel,st->vars_list.count-1));
            }else{
                const auto nav=datum::PageCursor::movePaged(unsigned(st->popup_sel),unsigned(st->vars_list.count),
                                                            1,unsigned(vis),key==KEY_UP?-2:2,false,false);
                if(nav.moved)st->popup_sel=int(nav.index);
            }
            // Number keys and the page pill refer to the same fixed page.
            st->vars_scroll=uint8_t(st->popup_sel/vis*vis);
            if(st->popup_sel!=old){
                if(st->toast_until_ms||st->vars_scroll!=scroll)st->dirty_mask=CALC_DIRTY_FULL;
                else markPopupMove(st,old,scroll);
                if(st->vars_list.items[old].truncated_name!=st->vars_list.items[st->popup_sel].truncated_name)
                    st->dirty_mask|=CALC_DIRTY_SOFT;
            }
        } else if (key==KEY_ENTER && valid) {
            int vis_chars=CALC_ED_VIS_CHARS;
            CalcEditor *ed=activeEditor(st,&vis_chars);
            const auto &item=st->vars_list.items[st->popup_sel];
            char token[sizeof(item.name)+2];strcpy(token,item.name);
            const bool function=item.kind==VAR_FUNCTION;
            if(function)strcat(token,"()");
            if(!editorInsert(ed,token,function?1:0,vis_chars,function)){
                setToast(st,UI_TR("Editor full","编辑区已满"));return;
            }
            closePopup(st);st->hist_focus=-1;resetCursorBlink(st);
        } else if ((key==KEY_BACKSPACE||key==KEY_F4) && valid && !st->engine.isBusy()) {
            st->var_gate=0;st->vars_panel=0;st->popup=POPUP_PURGE;
            st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }

    if (st->popup == POPUP_CATALOG) {
        const int id=catalogKey(st,key);
        if(id<0)return;
        const CalcCatalogEntry *e=calcCatalogGet(id);CalcCatalogRecipeBuffer recipe;
        int vis_chars = CALC_ED_VIS_CHARS;
        CalcEditor *ed = activeEditor(st, &vis_chars);
        closePopup(st);
        st->hist_focus = -1;
        if (e != NULL) {
            if (!catalogReuseCall(st,ed,*e,vis_chars) &&
                !editorInsert(ed,calcCatalogRecipe(id,recipe),e->cursor_back,vis_chars,true))
                setToast(st, UI_TR("Editor full","编辑区已满"));
        }
        resetCursorBlink(st);
        return;
    }

    if (key == KEY_F1) {
        st->popup = (st->popup == POPUP_CAS) ? POPUP_NONE : POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        openCatalogPopup(st);
        return;
    }
    // F5 confirms a picker, just like Enter. The old template-to-menu
    // shortcut remains on Shift+F5 in Calc; SYMB never switches editors.
    if (key==KEY_F5) {
        if (st->shift && st->popup!=POPUP_MENU && !st->plot_editing_fx) {
            st->popup=POPUP_MENU;
            st->popup_sel=0;
            st->dirty_mask=CALC_DIRTY_FULL;
            return;
        }
        key=KEY_ENTER;
    }

    if (st->popup == POPUP_MENU) {
        datum::MenuSource src{};src.count=MENU_ITEM_COUNT;src.layout=datum::MenuLayout::TwoCol;
        const auto res=datum::StandardMenu::handleKey(src,unsigned(st->popup_sel),key);
        if(res.action==datum::MenuAction::Cancelled)closePopup(st);
        else if(res.action==datum::MenuAction::Activated)applyMenuAction(st,int(res.index));
        else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged)
            movePicker(st,int(res.index));
        return;
    }

    /* 2-column grid (POPUP_CAS / POPUP_FUNC) */
    int count = (st->popup == POPUP_CAS) ? CAS_TEMPLATE_COUNT : FUNC_TEMPLATE_COUNT;
    datum::MenuSource src{};src.count=unsigned(count);src.layout=datum::MenuLayout::TwoCol;
    const auto res=datum::StandardMenu::handleKey(src,unsigned(st->popup_sel),key);
    if(res.action==datum::MenuAction::Cancelled)closePopup(st);
    else if(res.action==datum::MenuAction::Activated)applyTemplatePopup(st,int(res.index));
    else if(res.action==datum::MenuAction::Moved||res.action==datum::MenuAction::PageChanged)
        movePicker(st,int(res.index));
}

/* ============================================================================
 * Calc Mode Key Handling
 * ============================================================================ */

static bool sendHistoryToSolver(CalcState *,const char *);
// Prefer the selected visible value. Exact symbolic constants may also
// carry a retained decimal alternative. No CAS reevaluation, no Ans alias.
static transfer::Read historyNumeric(CalcState *st,const CalcHistEntry &card,char (&value)[25],char (&token)[26],double &x) {
    const char *src=card.visibleResult(st->live_matrix);
    if(transfer::scalar(src,strlen(src),token,x))return transfer::field(src,value);
    if(!card.visibleApprox()&&card.view!=CalcPackedText::View::Other){
        src=card.savedAlternate();
        if(*src&&transfer::scalar(src,strlen(src),token,x)&&transfer::field(src,value)>=transfer::Read::ExactText)
            return transfer::Read::Approx;
    }
    return transfer::Read::Invalid;
}
static __attribute__((noinline,section(".ui_cold_text"))) bool captureSheet(UI_Display *d,CalcState *st) {
    char norm[2][96];
    auto sample=[&](int idx,int slot){
        const auto &h=st->hist[idx];
        char v[25],t[26];double x=NAN;
        const auto status=historyNumeric(st,h,v,t,x);
        // Flipping a rounded alternate cannot establish the original precision.
        const bool exact=status==transfer::Read::ExactText && !h.is_approx && !h.is_error &&
                         h.view!=CalcPackedText::View::Other;
        // Calc CAS dialect defines bare log() as natural log ln().
        const char *expr=sheet::normalize(h.expr,sheet::Graph,norm[slot],sizeof(norm[slot]))
                             ? norm[slot] : h.expr;
        return sheet::Sample{expr,x,exact};
    };
    const int i=st->hist_focus;
    const bool pair=st->historySheet==2&&i>0;
    st->historySheet=0;
    sheet::Capture h{sample(i,0),sample(pair?i-1:i,1),pair,sheet::Graph};
    return sheet::run(d,nullptr,&h);
}
// The first picker is Calc-owned. It does not touch the Desk union,
// current history focus, or editor until a tool is actually chosen.
static void chooseInspect(CalcState *st,unsigned choice) {
    if(choice>=5||st->hist_focus<0||st->hist_focus>=st->hist_count)return;
    if(choice>=3){
        closePopup(st);
        st->historySheet=choice==4&&st->hist_focus>0?2:1;
        return;
    }
    const auto &card=st->hist[st->hist_focus];
    char token[26],value[25];double x;
    const auto status=historyNumeric(st,card,value,token,x);
    if(status<transfer::Read::ExactText){setToast(st,UI_TR("Need a finite real number","需要有限实数"));return;}
    if(choice==1&&(status!=transfer::Read::ExactText||card.visibleApprox()||!transfer::integer(token))){
        setToast(st,UI_TR("Need an exact integer","需要整数原值"));return;
    }
    closePopup(st);openDesk(st);
    if(st->popup!=POPUP_DESK)return;
    auto &d=st->desk;
    const bool ok=choice==0?study::inspectUnits(d,value):choice==1?study::inspectInteger(d,token):study::inspectFloat(d,x);
    if(!ok){
        closePopup(st);st->popup=POPUP_INSPECT;st->popup_sel=choice;
        setToast(st,choice==1?UI_TR("Integer outside 64-bit range","整数超出64位范围"):choice==2?UI_TR("Outside float range","超出浮点范围"):UI_TR("Cannot convert this value","无法换算此数值"));
        return;
    }
    if(status==transfer::Read::Approx)setToast(st,transfer::feedback(status,ui_language_zh));
}
// Use only a fully retained result, not the original computation or Ans.
static __attribute__((noinline)) void inspectHistoryList(CalcState *st, const char *p) {
    ++p;double values[32];unsigned n=0;bool ok=true;
    do {
        const char *begin=p;while(*p&&*p!=','&&*p!=']')++p;
        char token[26];
        if(n==32||!transfer::scalar(begin,p-begin,token,values[n])){ok=false;break;}
        ++n;
        if(*p!=',')break;
        ++p;
    }while(true);
    if(ok&&n&&*p==']'&&!p[1]) {
        (void)importBookColumn(st,values,n);
    } else setToast(st,UI_TR("Need numeric list","需要数值列表"));
}
static __attribute__((noinline)) void inspectHistory(CalcState *st) {
    if(st->hist_focus<0||st->hist_focus>=st->hist_count)return;
    if(st->engine.isBusy()||st->eval_pending||st->vars_pending||st->purge_pending||st->reset_pending||
       st->plot_pending||st->plot_compile_queue){setToast(st,UI_TR("Wait for CAS","请等待 CAS"));return;}
    const auto &card=st->hist[st->hist_focus];
    const char *src=card.visibleResult(st->live_matrix);
    if(card.displayError()||!*src||card.canPage()||card.matrix==MatrixPreview::TooLong||strlen(src)>=CALC_OUT_MAX-1){
        setToast(st,UI_TR("Need a complete result","需要完整结果"));return;
    }
    const char *p=src;
    while(*p==' ')++p;
    if(!strncmp(p,"matrix",6)||(*p=='['&&p[1]=='[')) {
        if(sendHistoryToSolver(st,src)){st->desk.contextInspect=true;}
        else if(!sendHistoryToMatrix(st,src))setToast(st,UI_TR("Need a supported numeric matrix","需要支持的数值矩阵"));
        return;
    }
    if(!strncmp(p,"list",4))p+=4;
    if(*p=='[') { inspectHistoryList(st,p); return; }
    cpx_transfer::Pair pair;
    if(cpx_transfer::imaginaryName(src)&&cpx_transfer::read(src,pair)) {
        openDesk(st);if(st->popup!=POPUP_DESK)return;
        auto &d=st->desk;d.contextInspect=true;
        new (&d.sheet.cpx) study::ComplexPage{};
        d.sheet.cpx.degrees=st->deg_mode;d.page=study::Algebra;
        cpx_transfer::load(d.sheet.cpx,pair);
        return;
    }
    char value[25],token[26];double x;
    if(historyNumeric(st,card,value,token,x)>=transfer::Read::ExactText) {
        st->popup=POPUP_INSPECT;st->popup_sel=0;st->shift=0;
        st->toast_until_ms=0;st->dirty_mask=CALC_DIRTY_FULL;
        return;
    }
    const auto destination=history_card::graphView(src);
    if(destination==history_card::Graph::Surface){st->historySurface=true;return;}
    if(destination==history_card::Graph::Curve&&sendHistoryToPlot(st,src))return;
    setToast(st,UI_TR("Result has no supported view","此结果无可用视图"));
}

// Exactly the three F3 action labels. Only a class transition needs
// a softbar redraw when moving focus; Shift is independently repainted.
void formatEngResult(double x, int8_t shift, char *out, size_t cap) {
    if (!out || cap < 8) return;
    if (!isfinite(x)) { copyStrSafe(out, cap, "undef"); return; }
    if (x == 0.0) { copyStrSafe(out, cap, "0"); return; }
    int baseExp = (int)floor(log10(fabs(x)) / 3.0) * 3;
    int exp3 = baseExp + int(shift) * 3;
    if (exp3 < -30) exp3 = -30;
    if (exp3 > 30) exp3 = 30;
    const double scale = pow(10.0, (double)exp3);
    double mant = x / scale;
    if (!isfinite(mant)) mant = 0.0;
    char num[32];
    calc_decimal::format(num, mant, 7);
    static const char kSi[] = "fpnum kMGTP";
    if (exp3 >= -15 && exp3 <= 15 && exp3 != 0) {
        snprintf(out, cap, "%se%d [%c]", num, exp3, kSi[(exp3 + 15) / 3]);
    } else if (exp3 == 0) {
        snprintf(out, cap, "%s", num);
    } else {
        snprintf(out, cap, "%se%d", num, exp3);
    }
}
static inline unsigned historyAction(const CalcHistEntry &e){
    return e.canPage()?2u:e.canFlip()?1u:0u;
}
void handleHistoryBrowseKey(CalcState *st, uint32_t key) {
    bool shifted = (st->shift != 0);
    if(shifted&&key==KEY_VARS){openCharsPopup(st);return;}
    if (shifted && key==KEY_LEFTBRACKET){
        st->shift=0;
        const auto &e=st->hist[st->hist_focus];
        copyUiValue(st,e.displayError()?nullptr:e.visibleResult(st->live_matrix),UI_TR("Copied selected result","已复制所选结果"));
        return;
    }

    switch (key) {
    case KEY_UP:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus > 0) {
            const unsigned old=historyAction(st->hist[st->hist_focus]);
            st->hist_focus = shifted ? 0 : st->hist_focus-1;
            st->eng_card = -1; st->eng_shift = 0;
            if(old!=historyAction(st->hist[st->hist_focus]))st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
        }
        return;

    case KEY_DOWN:
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        if (st->hist_focus + 1 < st->hist_count || shifted) {
            const unsigned old=historyAction(st->hist[st->hist_focus]);
            st->hist_focus = shifted ? st->hist_count-1 : st->hist_focus+1;
            st->eng_card = -1; st->eng_shift = 0;
            if(old!=historyAction(st->hist[st->hist_focus]))st->dirty_mask|=CALC_DIRTY_SOFT;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
        } else {
            st->hist_focus = -1;
            st->eng_card = -1; st->eng_shift = 0;
            st->hist_hscroll = 0;
            resetCursorBlink(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;

    case KEY_LEFT:
    case KEY_RIGHT: {
        // Gem #2: SH+L/R steps ENG exponent by -3/+3 on focused numeric scalar card.
        if (shifted && st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
            const auto &e = st->hist[st->hist_focus];
            char tok[26]; double xv = 0.0;
            const char *res = e.visibleResult(st->live_matrix);
            if (!e.displayError() && (st->eng_card == st->hist_focus || st->hist_end == 0) &&
                transfer::scalar(res, strlen(res), tok, xv) && isfinite(xv)) {
                st->shift = 0;
                if (st->eng_card != st->hist_focus) {
                    st->eng_card = int16_t(st->hist_focus);
                    st->eng_shift = (key == KEY_RIGHT) ? 1 : -1;
                } else {
                    int ns = int(st->eng_shift) + (key == KEY_RIGHT ? 1 : -1);
                    if (ns < -10) ns = -10;
                    if (ns > 10) ns = 10;
                    st->eng_shift = int8_t(ns);
                }
                st->dirty_mask |= CALC_DIRTY_TOP|CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
                return;
            }
        }
        const int step = shifted ? 10 : 3;
        if (shifted) { st->shift = 0; st->dirty_mask |= CALC_DIRTY_TOP; }
        const bool stable = !(st->dirty_mask & ~(CALC_DIRTY_TOP | CALC_DIRTY_PAN));
        // A newly selected card can receive RIGHT in the same FIFO batch,
        // before layout has established its bounds. Clamp it during paint.
        const int end = stable ? st->hist_end : UINT16_MAX;
        int next = st->hist_hscroll + (key == KEY_RIGHT ? step : -step);
        if (next < 0) next = 0;
        if (next > end) next = end;
        if (next != st->hist_hscroll) {
            st->hist_hscroll = next;
            st->dirty_mask |= stable ? CALC_DIRTY_PAN : CALC_DIRTY_HIST;
        }
        return;
    }

    case KEY_F1: if(!shifted){inspectHistory(st);return;}
        /* fall through: original equation */
    case KEY_F2: {
        st->shift = 0;
        const char *stored = st->hist[st->hist_focus].expr;
        char original[CALC_EXPR_MAX];
        const bool equation = shifted && st->natural &&
                              calc_eq::restore(stored, original, sizeof(original));
        editorSetText(&st->editor, equation ? original : stored, CALC_ED_VIS_CHARS);
        st->hist_focus = -1;
        st->eng_card = -1; st->eng_shift = 0;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }

    case KEY_F5: /* Copy result */
        st->shift = 0;
        if (st->hist[st->hist_focus].displayError()) return;
        if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
        st->hist_focus = -1;
        st->eng_card = -1; st->eng_shift = 0;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_F3:
        st->shift = 0;
        if (shifted && st->editor.cursor>0) findHistoryInput(st);
        else if(!st->hist[st->hist_focus].canPage()&&!st->hist[st->hist_focus].canFlip()) {
            const auto &e = st->hist[st->hist_focus];
            char tok[26]; double xv = 0.0;
            const char *res = e.visibleResult(st->live_matrix);
            if (!e.displayError() && transfer::scalar(res, strlen(res), tok, xv) && isfinite(xv)) {
                if (st->eng_card == st->hist_focus) { st->eng_card = -1; st->eng_shift = 0; }
                else { st->eng_card = int16_t(st->hist_focus); st->eng_shift = 0; }
                st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
            } else if(!e.displayError()&&history_card::graphView(res)==history_card::Graph::Curve){
                if(!importHistoryCurve(st,res))setToast(st,UI_TR("Curve too long","曲线过长"));
            }else applyMenuAction(st,MENU_DELETE_CARD);
        } else {
            st->eng_card = -1; st->eng_shift = 0;
            handleResultView(st);
        }
        return;

    case KEY_F4: /* 2D Pretty-Print View or direct deletion */
        st->shift = 0;
        if(shifted)applyMenuAction(st,MENU_DELETE_CARD);
        else openPrettyPopup(st, st->hist_focus);
        return;

    case KEY_BACKSPACE:
        deleteHistoryCard(st);
        return;

    case KEY_F6: /* Edit */
        st->shift = 0;
        st->hist_focus = -1;
        st->eng_card = -1; st->eng_shift = 0;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_ENTER:
        if (shifted) {
            st->shift = 0;
            if (!st->hist[st->hist_focus].displayError()) {
                if (!insertEditorResult(st, st->hist[st->hist_focus].visibleResult(st->live_matrix))) return;
            }
        } else {
            editorSetText(&st->editor, st->hist[st->hist_focus].expr, CALC_ED_VIS_CHARS);
        }
        st->hist_focus = -1;
        st->eng_card = -1; st->eng_shift = 0;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;

    case KEY_SYMB:
        st->shift = 0;
        openMixed(st);
        return;

    case KEY_PLOT:
        enterPlotMode(st,shifted);
        return;

    case KEY_NUM:
        st->shift = 0;
        if(!ensureObjectRegistry(st))return;
        st->mixed->returnHistory=st->hist_focus;st->mixed->returnScroll=st->hist_hscroll;st->mixed->historyEditorDirect=false;
        enterTableMode(st);
        return;

    default:
        break;
    }

    /* Seamless return to editor if user starts typing while browsing history */
    st->hist_focus = -1;
    st->hist_hscroll = 0;
    if (handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (shifted) {
        st->shift = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
    }
}

// Match ordinary unclosed groups on ENTER. Use the UI scratch area for
// the complete input depth, then append all or none. Never interpret string
// contents as delimiters, or try to "fix" an already mismatched expression.
/* ============================================================================
 * Global Key Dispatch
 * ============================================================================ */

static const char *wrapPrefix(uint32_t key,bool shifted) {
    switch (key) {
    case KEY_SIN: return shifted ? "asin(" : "sin(";
    case KEY_COS: return shifted ? "acos(" : "cos(";
    case KEY_TAN: return shifted ? "atan(" : "tan(";
    case KEY_LN:  return shifted ? "exp(" : "ln(";
    case KEY_LOG: return shifted ? "10^(" : "log10(";
    default: break;
    }
    if (shifted) {
        if (key==KEY_X2) return "sqrt(";
        if (key==KEY_NEGATIVE) return "abs(";
        if (key==KEY_5) return "[";
        if (key==KEY_8) return "{";
    } else {
        if (key==KEY_LEFTBRACKET || key==KEY_F1 || key==KEY_ENTER) return "(";
        if (key==KEY_F2) return "[";
        if (key==KEY_F3) return "{";
        if (key==KEY_F4) return "sqrt(";
    }
    return nullptr;
}

// Mark a range, then wrap it or explicitly copy it with SHIFT+(. This
// mode cannot replace text, run Calc or save a SYMB formula. Only the
// active nonempty formula uses SHIFT+F1; all other shortcuts keep priority.
static void clearWrapToast(CalcState *st) {
    if (!st->toast_until_ms) return;
    // A bilingual Wrap failure can share this toast buffer with warnings
    // about variables and storage. Only retire our own previous status.
    const char *prefix=UI_TR("Wrap:","选区：");
    if (!strncmp(st->toast_msg,prefix,strlen(prefix))) {
        st->toast_until_ms=0;
        st->dirty_mask|=CALC_DIRTY_HIST;
    }
}

static bool handleWrapKey(CalcState *st,uint32_t key,bool repeat) {
    if (st->popup!=POPUP_NONE ||
        !((st->mode==MODE_CALC && st->hist_focus<0) ||
          (st->mode==MODE_SYMB && st->plot_editing_fx))) return false;
    int width;
    CalcEditor *ed=activeEditor(st,&width);
    const bool natural=ed==&st->editor && st->natural;
    if (natural) ed->cursor=CalcNaturalTokens::snap(ed->buf,ed->len,ed->cursor,false);
    const bool shifted=st->shift!=0, was=ed->wrap!=0;
    const char *error=nullptr;
    bool naturalAction=false;
    if (!was) {
        if (!shifted || key!=KEY_F1) return false;
        if (!ed->len) error=UI_TR("Wrap: type an expression first","选区：请先输入算式");
        else if (st->eval_pending || st->engine.isBusy()) error=UI_TR("Wrap: wait for calculation","选区：请等待计算");
        else ed->wrap=ed->cursor+1;
    } else if (shifted && key==KEY_PLOT && st->mode==MODE_CALC) {
        // Reopen saved curves without sending the editor or its selection.
        st->shift=st->alpha=0;
        if (plotSlotEnabled(st,st->plot_trace_fn) && plotSamplesMatchView(st,st->plot_trace_fn)) {
            st->mode=MODE_PLOT;
            resamplePlot(st);
        } else switchSymbToPlot(st);
        refreshIndicators(st,false);
        return true;
    } else if (shifted && key==KEY_HOME && st->mode==MODE_CALC) {
        // A display/input preference does not change the draft or its range.
        return false; // the global shortcut opens Modes
    } else if (key==KEY_HOME || key==KEY_APPS || (key==KEY_ON && st->engine.isBusy())) {
        ed->wrap=0;
        st->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_SOFT|CALC_DIRTY_ED;
        return false; // retain the system shortcut, never leave a hidden selection
    } else if (key==KEY_ON || key==KEY_F6 || (shifted && key==KEY_F1)) {
        ed->wrap=0;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) {
        editorMoveCursor(ed,(key==KEY_LEFT ? -1 : 1)*(shifted ? ed->len : 1),width);
    } else if (key==KEY_UP || key==KEY_DOWN) {
        if (!editorJumpArgument(ed,width,key==KEY_DOWN)) error=UI_TR("Wrap: no adjacent argument","选区：没有相邻参数");
    } else if (key==KEY_COMMA && !shifted && !st->alpha && !repeat && ed->wrap==ed->cursor+1) {
        // Explicit action only. Up followed by Right is an established
        // way to exclude a separator without dropping a leading minus.
        const int pos=editorBalanced(ed->buf,ed->len) ?
                      editorArgument(ed->buf,ed->len,ed->cursor,ArgMove::Field) : -1;
        if (pos<0) error=UI_TR("Wrap: mark a field edge","选区：光标须在参数首尾");
        else editorMoveCursor(ed,pos-ed->cursor,width);
    } else if (key==KEY_F2 && shifted) {
        if (!editorJumpPair(ed,width)) error=UI_TR("Wrap: no matching bracket","选区：没有配对括号");
    } else if (key==KEY_F5 && !shifted) {
        ed->wrap=1;
        ed->cursor=ed->len;
        editorUpdateScroll(ed,width);
    } else if ((key==KEY_LEFTBRACKET || key==KEY_F3) && shifted && !repeat) {
        error=editorCopyRange(ed,st->clipboard,sizeof st->clipboard,width);
        if (!error) {
            if (st->toast_until_ms) {
                // A queued select+copy can skip the marked frame. The
                // SYMB fallback redraws the entire body, so include any
                // live error in this repaint; only supersede old copies.
                if (!strncmp(st->toast_msg,"Copied ",7) ||
                    !strncmp(st->toast_msg,UI_UTF8_MARK "已复制",sizeof(UI_UTF8_MARK "已复制")-1)) st->toast_until_ms=0;
                st->dirty_mask|=CALC_DIRTY_HIST;
            }
            st->copy_hint=true;
            st->copy_until_ms=ll_get_time_ms()+TOAST_DURATION_MS;
        }
    } else if (st->mode==MODE_CALC && st->natural && !st->alpha && !repeat &&
               ((!shifted && (key==KEY_ABC || key==KEY_XY || key==KEY_X2)) ||
                (shifted && (key==KEY_X2 || key==KEY_NEGATIVE || key==KEY_MULTIPLICATION)))) {
        using K=CalcNaturalEdit::Kind;
        clearWrapToast(st);
        naturalAction=true;
        naturalInsert(st,shifted ? (key==KEY_X2 ? K::Root : key==KEY_NEGATIVE ? K::Abs : K::Factorial) :
                      key==KEY_ABC ? K::Fraction : key==KEY_X2 ? K::Square : K::Power);
    } else if (const char *prefix=wrapPrefix(key,shifted)) {
        error=editorWrap(ed,prefix,width);
    } else if (!repeat) error=UI_TR("Wrap: arrows, function or F6","选区：方向键选择或F6返回");
    if (natural) ed->cursor=CalcNaturalTokens::snap(ed->buf,ed->len,ed->cursor,
                                                   key==KEY_LEFT || key==KEY_UP);
    if (error) setToast(st,error);
    else if (!naturalAction) clearWrapToast(st);
    if (was!=bool(ed->wrap) || shifted) st->dirty_mask|=CALC_DIRTY_SOFT;
    if (was!=bool(ed->wrap) || shifted)
        st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
    if (shifted) {
        st->shift=0;
        refreshIndicators(st,false);
    }
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    return true;
}

// Outside a read-only history search, expire on intervening keys:
// Shift, help, focus changes,
// a failed insertion or a move back to the same position. Display blinks
// and redraws are not edits. Neither copied text nor a recalled formula
// can arm this. Holding BS cannot eat the text preceding the correction.
static bool freshKey(CalcState *st,uint32_t key,bool repeat) {
    CalcEditor *ed=activeEditor(st,nullptr);
    const FreshEdit old=ed->fresh;
    // Direct history and both Find routes are read-only. Postpone
    // expiry only on that route. Other menu actions, menu cancel, copies,
    // deletion and edits consume the old token exactly as before. Held
    // Backspace after an undo must never carry through this exception.
    if (old.added && old.added!=FreshEdit::Held && st->mode==MODE_CALC &&
        ed->cursor>0 && !ed->wrap && !st->home_wait && !st->eval_pending) {
        if (st->popup==POPUP_NONE && st->hist_focus>=0) {
            if (key==KEY_LEFT || key==KEY_RIGHT || key==KEY_UP || key==KEY_DOWN ||
                (!st->shift && (key==KEY_F6 || key==KEY_ON || key==KEY_SHIFT)) ||
                (st->shift && key==KEY_F3)) return false;
        } else if (!repeat && st->hist_focus<0) {
            if (st->popup==POPUP_NONE &&
                (st->shift ? key==KEY_F3 : key==KEY_SHIFT || key==KEY_F5)) return false;
            if (st->popup==POPUP_MENU && !st->shift && key==KEY_F3) return false;
        }
    }
    const unsigned guide_undo=st->guide_undo;
    st->guide_undo=0;
    st->editor.fresh.added=st->plot_edit.fresh.added=0;
    if (!old.added || key!=KEY_BACKSPACE) return false;
    if (old.added==FreshEdit::Held) {
        if (repeat) ed->fresh.added=FreshEdit::Held;
        return repeat;
    }
    if (repeat || st->shift || st->home_wait || st->popup!=POPUP_NONE ||
        st->eval_pending || st->engine.isBusy() ||
        !((st->mode==MODE_CALC && st->hist_focus<0) ||
          (st->mode==MODE_SYMB && st->plot_editing_fx))) return false;
    if (old.added==FreshEdit::Guide && guide_undo==128 && ed==&st->editor) {
        const int prefix_n=int(strlen(st->guide_formula_prefix));
        const int n=st->guide_inserted;
        if (prefix_n<=0 || prefix_n>old.cursor) return false;
        const int start=old.cursor-prefix_n;
        if (n<=0 || start+n>ed->len) return false;
        editorErase(ed,start,n);
        ed->cursor=start;
        if (!editorInsert(ed,st->guide_formula_prefix,0,CALC_ED_VIS_CHARS)) return false;
    } else if (old.added==FreshEdit::Guide && guide_undo && ed==&st->editor) {
        const unsigned prefix_n=(guide_undo&127)-1;
        const int n=st->guide_inserted;
        if (prefix_n>old.cursor || prefix_n>32 || old.cursor+n>ed->len) return false;
        const int start=old.cursor-prefix_n;
        if (n) editorErase(ed,old.cursor,n);
        if (guide_undo&128) ed->intro.leave(start);
        ed->changed(start);
        for (unsigned j=0;j<prefix_n;++j)
            if (st->guide_case_bits & (UINT32_C(1)<<j)) ed->buf[start+j]^=32;
    } else if (old.added>ed->len) return false;
    else if (old.wrap) {
        // Remove the confirmed closer first, then only the prefix. The
        // selected, possibly nested expression and both sets of pending
        // markers shift back to their exact previous offsets.
        const int anchor=old.wrap-1;
        const int a=anchor<old.cursor ? anchor : old.cursor;
        const int b=anchor<old.cursor ? old.cursor : anchor;
        if (a==b || ed->cursor!=b+old.added || ed->cursor>ed->len) return false;
        editorErase(ed,ed->cursor-1,1);
        editorErase(ed,a,old.added-1);
        st->dirty_mask|=CALC_DIRTY_SOFT|
                        (st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP);
    } else {
        if (old.cursor+old.added>ed->len || !ed->generated.has(old.cursor+old.added-1))
            return false;
        editorErase(ed,old.cursor,old.added);
    }
    ed->cursor=old.cursor;
    ed->scroll=old.scroll;
    ed->wrap=old.wrap;
    ed->fresh.added=FreshEdit::Held;
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    return true;
}

// A session option, never a timed chord: a scan can report an ALPHA
// release after an earlier-row press even when the keys did not overlap.
// Catalog, numeric fields, confirmation dialogs and Wrap own their keys.
static bool alphaEditor(const CalcState *st) {
    return !st->popup && ((st->mode==MODE_CALC && st->hist_focus<0 && !st->editor.wrap) ||
            (st->mode==MODE_SYMB && st->plot_editing_fx && !st->plot_edit.wrap));
}

// Consume the modifier even if insertion fails. A navigation key or
// shortcut should never carry it into another editor, menu or history.
// A quote deliberately starts the ordinary lower lock for continuous text.
static bool takeAlphaOnce(CalcState *st,uint32_t key) {
    const bool upper=st->alpha==ALPHA_UPPER_ONCE;
    st->alpha=0;
    st->dirty_mask|=st->mode==MODE_CALC ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
    bool handled=false;
    if (alphaEditor(st)) {
        const char ch=mapAlphaChar(key,upper);
        if (ch) {
            int width;
            CalcEditor *ed=activeEditor(st,&width);
            if (!insertAlpha(st,ed,ch,width)) setToast(st,UI_TR("Editor full","编辑区已满"));
            else if (ch=='"') st->alpha=2;
            resetCursorBlink(st);
            st->dirty_mask|=CALC_DIRTY_ED;
            handled=true;
        } else if (key==KEY_BACKSPACE || (key==KEY_ON && !st->engine.isBusy())) {
            handled=true; // cancel the pending letter, not the draft
        }
    }
    refreshIndicators(st,false);
    return handled;
}

static bool parkingWouldLoseDraft(const CalcState *st) {
    bool realPlot=false;
    for(int i=0;i<CALC_PLOT_SLOTS;++i)if(st->plot_expr[i][0])realPlot=true;
    for(auto *p:st->scene)if(p)return true;
    return realPlot||st->linearDraft||st->engineeringResume.system||st->engineeringResume.physical||
           (st->mixed&&st->mixed->orderN)||st->editor.len || (gridPopup(st->popup)&&st->grid.editing&&st->grid.dirty) ||
           (st->mixed&&st->mixed->editing) || (st->book&&(st->book->changed||st->book->dirty)) ||
           (st->parked && (st->parked->editor.len || (st->parked->activeB && st->editor.len)));
}

void finishCalcExit(CalcState *st,int how) {
    st->exit_code=how;
    if (how==CALC_EXIT_HOME && st->eval_pending && st->engine.isBusy()) {
        st->home_wait=true;
        st->home_cancel=false;
        SystemDrawCalcHome(KEY_HOME,false);
    } else st->running=false;
}

static bool calcTabKey(CalcState *st,uint32_t key,bool repeat) {
    const bool modes=st->popup==POPUP_MODES;
    if(!modes&&st->popup!=POPUP_CHARS)return false;
    if(key==KEY_ON||key==KEY_F6)return false;
    auto &tabs=st->calcTabs;
    const unsigned active=modes?unsigned(modeGroup(st->popup_sel)):unsigned(st->help_page!=0);
    const unsigned pos=modes?unsigned(st->popup_sel-kModeGroupStart[active]):unsigned(st->popup_sel);
    const bool switchTab=!st->shift&&(key==KEY_VIEWS||(tabs.focused&&(key==KEY_LEFT||key==KEY_RIGHT)));
    if(switchTab) {
        if(repeat)return true;
        tabs.remember(active,pos);
        const unsigned target=datum::DatumTabs::step(active,modes?3:2,key==KEY_LEFT?-1:1);
        if(modes)st->popup_sel=kModeGroupStart[target]+tabs.restore(target,kModeGroupStart[target+1]-kModeGroupStart[target]);
        else {st->help_page=target;st->charColumn=false;st->popup_sel=tabs.restore(target,target?UNIT_COUNT:CHARS_COUNT);}
        st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }
    if(tabs.focused) {
        // Let the established SHIFT+VIEWS policy consume the modifier.
        if(st->shift&&key==KEY_VIEWS)return false;
        if(!repeat&&!st->shift&&(key==KEY_DOWN||key==KEY_ENTER)) {
            tabs.clearFocus();st->dirty_mask=CALC_DIRTY_FULL;
        }
        if(st->shift){st->shift=0;st->dirty_mask|=CALC_DIRTY_TOP;}
        return true;
    }
    if(!st->shift&&key==KEY_UP&&(modes?pos==0:(st->help_page!=0?(pos<2):(!st->charColumn&&pos<CHARS_COLS)))){
        if(!repeat){tabs.focused=true;st->dirty_mask=CALC_DIRTY_FULL;}
        return true;
    }
    return false;
}
// Non-destructive help owns no underlying union or cursor. Draining the exit
// burst prevents F6/Enter followed by an already-queued action from leaking.
static bool calcHelpKey(CalcState *s,uint32_t key,bool repeat) {
    if(!s->keyHelpOverlay)return false;
    if(!repeat && ((!s->shift && (key==KEY_HOME||key==KEY_APPS)) ||
                   (s->shift && key==KEY_ON))) {
        s->keyHelpOverlay=0;
        s->dirty_mask=CALC_DIRTY_FULL;
        return false;
    }
    if(repeat)return true;
    if(key==KEY_SHIFT)s->shift=!s->shift;
    else {
        const bool shifted=s->shift;
        s->shift=0;
        if(key==KEY_F6||key==KEY_ON||key==KEY_ENTER||(key==KEY_VIEWS&&shifted)){
            s->keyHelpOverlay=0;drainKeyFifo();
        } else if(key==KEY_LEFT||key==KEY_UP||key==KEY_F1)
            s->keyHelpOverlay=uint8_t((s->keyHelpOverlay+1)%3+1);
        else if(key==KEY_RIGHT||key==KEY_DOWN||key==KEY_F2)
            s->keyHelpOverlay=uint8_t(s->keyHelpOverlay%3+1);
        else if(!shifted)return true;
    }
    refreshIndicators(s,false);s->dirty_mask=CALC_DIRTY_FULL;
    return true;
}
static void viewsKey(CalcState *s,bool repeat) {
    if(repeat)return;
    if(s->shift) {
        s->shift=0;
        if(calcHelpAvailable(s)){s->keyHelpOverlay=1;s->dirty_mask=CALC_DIRTY_FULL;}
        else s->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_SOFT;
        refreshIndicators(s,false);return;
    }
    if(s->home_wait||s->rootRequest||s->var_gate||(s->toolPlot&&s->toolPlot->active))return;
    if(calcDraftViews(s)){swapCalcDrafts(s);return;}
    if(workbookViewTabs(s)){
        // The return frame already shows the restored table. Its FIFO
        // barrier still rejects keys until that frame is on the panel.
        if(!s->grid.decisionGate)gridKey(s,KEY_VIEWS);
        return;
    }
    if(s->popup==POPUP_MODES||s->popup==POPUP_CHARS){calcTabKey(s,KEY_VIEWS,false);return;}
    if(s->popup==POPUP_DESK&&s->desk.hasRootTabs())deskKey(s,KEY_VIEWS,false);
    // No visible segmented control: no help/menu/back, and no redraw. In
    // particular, do not clear damage queued by other keys in this FIFO.
}
// In-flight confirmations and visible modal workspaces own the FIFO
// before ordinary editing. Keep their rarely entered code away from typing.
static __attribute__((noinline)) bool dispatchOwnedModal(CalcState *st,uint32_t key,bool is_repeat) {
    const bool manual_shutdown = !is_repeat && key == KEY_ON && st->shift != 0;

    // HOME can show the actual launcher without terminating a pending
    // expression. The current UI loop still owns the FIFO and CalcState.
    // Until completion only navigation, resume, cancel and SHIFT+ON are enabled.
    if (st->home_wait) {
        if (manual_shutdown) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->home_wait = false;
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if (key == KEY_1) {
            st->home_wait = false;
            refreshIndicators(st, true);
            st->dirty_mask = CALC_DIRTY_FULL;
        } else if (key == KEY_ON && !st->home_cancel && st->engine.isBusy()) {
            st->engine.abortCurrent();
            st->home_cancel = true;
            SystemDrawCalcHome(key, true);
        } else if (key == KEY_HOME || key == KEY_UP || key == KEY_DOWN ||
                   key == KEY_LEFT || key == KEY_RIGHT) {
            SystemDrawCalcHome(key, st->home_cancel);
        }
        return true;
    }

    // The displayed interval owns this bounded request until its reply.
    if (st->popup == POPUP_INTEGRAL && st->follow_root) {
        if (manual_shutdown) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if (!is_repeat && (key == KEY_ON || key == KEY_F6) && st->engine.isBusy())
            st->engine.abortCurrent();
        return true;
    }

    // VARS and Grid share a union. Keep the gate outside it so the exact
    // approved name and slot survive both the prompt and its cancellation.
    if (st->var_gate==GRID_RETURNING) {
        if (manual_shutdown) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
        }
        return true;
    }
    if (st->popup==POPUP_CONFIRM) {
        if (manual_shutdown) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if (is_repeat) return true;
        if (key==KEY_F5 || key==KEY_ENTER) {
            const uint8_t held=key==KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER;
            if ((st->var_gate&GRID_ARMED) && !(st->var_gate&held)) {
                applyMenuAction(st,st->popup_sel);
                st->var_gate=GRID_RETURNING;
            }
            return true;
        }
        if (key==KEY_F6 || (key==KEY_ON && !st->shift)) {
            closePopup(st);
            st->var_gate=GRID_RETURNING;
            return true;
        }
    }
    if (st->popup==POPUP_PURGE) {
        if (manual_shutdown) {
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if (is_repeat) return true;
        const bool yes=key==KEY_F5 || key==KEY_ENTER;
        if (yes) {
            if (!(st->var_gate&GRID_ARMED) ||
                (st->var_gate&(key==KEY_F5 ? GRID_HOLD_F5 : GRID_HOLD_ENTER))) return true;
            const auto &item=st->vars_list.items[st->popup_sel];
            if (!item.truncated_name && st->engine.beginPurgeVar(item.name)) st->purge_pending=true;
            else setToast(st,UI_TR("Variable unchanged","变量未改动"));
        } else if (key!=KEY_F6 && key!=KEY_ON && key!=KEY_APPS && key!=KEY_HOME) return true;
        st->popup=POPUP_VARS;
        st->var_gate=GRID_RETURNING;
        st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }

    // No queued digits, saves, shortcuts or repeats may pass a rejected
    // cell edit; dismiss only after its explanation has been drawn.
    if (gridPopup(st->popup) && st->grid.inputError) {
        if (manual_shutdown) {
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if (st->grid.errorShown && !is_repeat &&
            (key == KEY_F6 || key == KEY_ON)) {
            st->grid.inputError = nullptr;
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return true;
    }

    if(st->popup==POPUP_DESK&&st->desk.page==study::Solver&&st->desk.sheet.importingLines()&&st->desk.sheet.cursor==2) {
        if (manual_shutdown) {
            st->engine.abortCurrent();
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if(key==KEY_ON&&!st->shift)st->engine.abortCurrent();
        st->shift=0;return true;
    }
    // Pending I/O owns the mailbox. A key must not replace the active
    // editor or cause a second save before the first reply is consumed.
    if (gridPopup(st->popup) && st->grid.pending) {
        if (manual_shutdown) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->deferredGridKey = 0xffff;
            st->shift = 0;
            finishCalcExit(st, CALC_EXIT_SHUTDOWN);
            return true;
        }
        if(!is_repeat&&!st->shift&&st->grid.data.cmd==GRID_INDEX&&!st->grid.editing&&
           !st->grid.confirm&&st->grid.role==GridRole::SlotEditor&&
           (key==KEY_F3||key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT))
            st->deferredGridKey=uint16_t(key);
        if(key==KEY_ON)st->deferredGridKey=0xffff;
        if (key == KEY_ON && !st->shift &&
            (st->grid.data.cmd == GRID_SAVE || st->grid.data.cmd == GRID_STATS))
            st->engine.abortCurrent();
        st->shift = 0;
        return true;
    }
    if (!manual_shutdown && gridPopup(st->popup) && gridDecision(st, key, is_repeat)) return true;
    if (gridPopup(st->popup) && st->grid.editing && st->grid.dirty &&
        (key == KEY_APPS || key == KEY_HOME)) {
        st->shift = 0;
        // Never display "F5: Save" while F5 still means discard.
        st->grid.confirm = GRID_PROMPT_NONE;
        st->grid.after_save = 0;
        setToast(st, UI_TR("F5: Save    F6: Back","F5 保存 F6 返回"));
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP | CALC_DIRTY_SOFT;
        return true;
    }
    if (gridPopup(st->popup) && !st->shift && key == KEY_ON) {
        gridKey(st, KEY_ON);
        return true;
    }

    /* Global SHIFT + ON -> Shutdown (zero-interruption atomic auto-save) */
    if (!is_repeat && key == KEY_ON && st->shift != 0) {
        st->shift=0;
        finishCalcExit(st,CALC_EXIT_SHUTDOWN);
        return true;
    }

    if(st->popup==POPUP_HISTORY && key!=KEY_HOME && key!=KEY_APPS){
        if(key==KEY_SHIFT){if(!is_repeat)st->shift=!st->shift;st->dirty_mask=CALC_DIRTY_FULL;}
        else {
            const bool shifted=st->shift!=0;
            if(shifted){st->shift=0;st->dirty_mask=CALC_DIRTY_FULL;}
            historySearchKey(st,key,is_repeat,shifted);
        }
        refreshIndicators(st,false);return true;
    }
    if(st->mixed && st->mixed->paramSlot>=0 && parameterKey(st,key,is_repeat))return true;
    if(st->popup==POPUP_MIXED&&key!=KEY_SHIFT&&key!=KEY_HOME){mixedKey(st,key,is_repeat);return true;}
    if(st->popup==POPUP_MIXED&&st->shift&&key==KEY_HOME){st->shift=0;st->dirty_mask=CALC_DIRTY_FULL;refreshIndicators(st,false);return true;}
    if (st->popup==POPUP_DESK && key!=KEY_SHIFT && key!=KEY_HOME) {
        deskKey(st,key,is_repeat);
        return true;
    }
    if (st->popup==POPUP_DESK && st->shift && key==KEY_HOME) {
        st->shift=0;
        refreshIndicators(st,false);
        st->dirty_mask=CALC_DIRTY_FULL;
        return true;
    }
    if (st->popup==POPUP_REGION && key!=KEY_SHIFT && key!=KEY_HOME &&
        key!=KEY_APPS && key!=KEY_ON) {
        regionKey(st,key,is_repeat);return true;
    }
    if (st->popup==POPUP_GUIDE && key!=KEY_SHIFT && key!=KEY_HOME) {
        guideKey(st,key,is_repeat);return true;
    }
    if (st->popup==POPUP_GUIDE && key==KEY_HOME && st->shift) {
        st->shift=0;refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;return true;
    }
    return false;
}
// Physical ON after higher-priority help, confirmations and global modifiers.
static __attribute__((noinline)) void cancelActiveView(CalcState *st) {
    if(st->mixed&&st->mixed->overflowResult){
        cancelOverflow(st,true,true);setToast(st,UI_TR("Cancelling samples","正在取消采样"));return;
    }
    if (st->engine.isBusy()) {
        st->plot_compile_queue = 0U;
        st->plot_autocenter_pending = st->plot_autofit_pending = false;
        st->engine.abortCurrent();
        setToast(st, UI_TR("Cancelling...","正在取消…"));
    } else if(st->popup==POPUP_VARS&&st->vars_panel){
        st->vars_panel=0;st->dirty_mask=CALC_DIRTY_FULL;
    } else if(st->popup==POPUP_CATALOG&&st->help_page){
        st->help_page=0;st->dirty_mask=CALC_DIRTY_FULL;
    } else if (st->popup != POPUP_NONE) {
        closePopup(st);
    } else if (st->plot_editing_fx) {
        if(st->mixed)st->mixed->form.confirm=false;
        editorClear(&st->plot_edit);resetCursorBlink(st);
        st->dirty_mask=CALC_DIRTY_FULL;
    } else if (st->mode == MODE_CALC && st->hist_focus >= 0) {
        st->hist_focus = -1;
        st->hist_hscroll = 0;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    } else if (st->mode == MODE_CALC && st->editor.len > 0) {
        editorClear(&st->editor);
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
    } else if (st->mode==MODE_TABLE) {
        handleTableKey(st,KEY_F6);
    } else if (st->mode != MODE_CALC) {
        st->mode = MODE_CALC;
        resetCursorBlink(st);
        st->dirty_mask = CALC_DIRTY_FULL;
    }
}
// ALPHA is uncommon in arithmetic: keep the latches, one-shot editing and
// recurrence priority in their own owner, off the ordinary instruction path.
static __attribute__((noinline)) void toggleCalcAlpha(CalcState *st) {
    if (st->popup==POPUP_RECURRENCE) {
        st->shift=0;
        refreshIndicators(st,false);
        st->dirty_mask|=CALC_DIRTY_TOP;
        recurrenceKey(st,KEY_ALPHA);
        return;
    }
    const int oldAlpha=st->alpha;
    if (st->shift != 0) {
        /* SHIFT+ALPHA = lowercase alpha toggle */
        if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
        st->shift = 0;
        st->alpha = (st->alpha == 2) ? 0 : 2;
    } else {
        /* One-shot cycles lower → upper → off; locked mode keeps its original cycle. */
        if (!st->alpha) {
            st->alpha=2;
            if (st->quick_alpha && alphaEditor(st)) {
                const CalcEditor *ed=activeEditor(st,nullptr);
                if (!editorInString(ed->buf,ed->cursor)) st->alpha=ALPHA_ONCE;
            }
        } else if (st->alpha==ALPHA_ONCE) {
            st->alpha=ALPHA_UPPER_ONCE;
        } else {
            st->alpha=st->alpha==1 || st->alpha==ALPHA_UPPER_ONCE ? 0 : 1;
        }
    }
    refreshIndicators(st, false);
    const bool partial=st->mode==MODE_CALC &&
        (!oldAlpha || alphaOnce(oldAlpha)) && (!st->alpha || alphaOnce(st->alpha));
    st->dirty_mask |= partial ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
    if (st->plot_edit.wrap) st->dirty_mask |= CALC_DIRTY_ED | CALC_DIRTY_SOFT;
}
static void dispatchKey(CalcState *st, uint32_t key, bool is_repeat) {
    if(!st)return;
    if(st->keyHelpOverlay){SystemNotifyUserActivity();if(calcHelpKey(st,key,is_repeat))return;}
    if(key==KEY_VIEWS){SystemNotifyUserActivity();viewsKey(st,is_repeat);return;}
    if(st->mixed&&st->mixed->form.validating){
        SystemNotifyUserActivity();
        if(!is_repeat&&st->shift&&key==KEY_ON){
            st->mixed->form.cancelValidation=true;st->engine.abortCurrent();
            st->shift=0;finishCalcExit(st,CALC_EXIT_SHUTDOWN);return;
        }
        if(!is_repeat&&(key==KEY_ON||key==KEY_F6)){
            st->mixed->form.cancelValidation=true;st->engine.abortCurrent();
            setToast(st,UI_TR("Cancelling...","正在取消"));st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }
    // Physical navigation precedes every child view, including confirmation
    // cards. Pending mailbox work is settled before sharing its UI storage.
    if(!is_repeat&&!st->shift&&(key==KEY_HOME||key==KEY_APPS)){
        SystemNotifyUserActivity();
        if(!st->home_wait){
            st->rootRequest=key==KEY_HOME?1:2;
            if(rootReady(st)){
                st->rootRequest=0;st->deferredGridKey=0xffff;st->toast_until_ms=0;
                if(key==KEY_APPS){st->exit_code=CALC_EXIT_HOME;st->running=false;}
                else{leaveGraphForRoot(st);if(stashWork(st))returnToCalc(st);}
            }else setToast(st,UI_TR("Finishing operation","正在完成操作"));
        }
        return;
    }
    if(st->rootRequest){
        if(!is_repeat&&key==KEY_ON&&st->shift){
            st->rootRequest=0;st->engine.abortCurrent();st->shift=0;
            finishCalcExit(st,CALC_EXIT_SHUTDOWN);return;
        }
        if(!is_repeat&&key==KEY_ON&&!st->shift){
            st->rootRequest=0;st->engine.abortCurrent();st->dirty_mask=CALC_DIRTY_FULL;
        }
        return;
    }
    SystemNotifyUserActivity();
    if(st->toolPlot && st->toolPlot->active && toolPlotKey(st,key))return;
    if (st->copy_hint) endCopyHint(st);
    if (st->mode != MODE_PLOT) st->plot_trace_slope = false;
    // This advisory must not cover the next popup (especially VARS).
    if (st->toast_until_ms &&
        ((!is_repeat && st->mode==MODE_CALC && st->popup==POPUP_NONE &&
          (!strcmp(st->toast_msg,UI_TR("Cancelled","已取消")) ||
           !strcmp(st->toast_msg,UI_TR("Stopped; vars may have changed","已停止，变量可能已改动")))) ||
         !strcmp(st->toast_msg, ramToast(false)) || !strcmp(st->toast_msg, ramToast(true)))) {
        st->toast_until_ms = 0;
        st->dirty_mask |= CALC_DIRTY_HIST;
    }
    if (st->natural && st->natural->deleteBlocked && key==KEY_BACKSPACE) return;
    if (st->natural && st->natural->deleteStart>=0 &&
        (key!=KEY_BACKSPACE || st->shift || st->popup || st->mode!=MODE_CALC ||
         st->hist_focus>=0 || st->editor.wrap || st->engine.isBusy())) {
        clearNaturalDelete(st);
        // ON normally clears; F6 normally opens Plot. While the range is
        // marked, either physical key cancels just that pending deletion.
        if (!st->shift && (key==KEY_ON || key==KEY_F6)) {
            resetCursorBlink(st);
            return;
        }
    }
    // Modal decisions and view navigation precede editing-key retirement:
    // changing the caret or draft must not be mistaken for a text edit.
    if(!is_repeat && key==KEY_ON && st->shift){
        st->home_wait=false;
        st->shift=0;
        if(st->engine.isBusy())st->engine.abortCurrent();
        finishCalcExit(st,CALC_EXIT_SHUTDOWN);
        return;
    }
    if (st->natural && st->natural->armed && key!=KEY_SHIFT) {
        st->natural->armed=false;
        if (!is_repeat && key==KEY_BACKSPACE && !st->shift && !st->popup &&
            st->mode==MODE_CALC && st->hist_focus<0 && !st->engine.isBusy() && !st->eval_pending &&
            (st->natural->undo.wrap ||
             CalcNaturalEdit::completeAtomStart(st->editor.buf,st->editor.cursor,st->editor.len)<0)) {
            st->editor=st->natural->undo;
            st->editor.changed_from=0; st->editor.fresh.added=FreshEdit::Held;
            resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_SOFT|CALC_DIRTY_HINT;
            return;
        }
    }
    if ((st->editor.fresh.added || st->plot_edit.fresh.added) &&
        freshKey(st,key,is_repeat)) return;

    if ((st->home_wait || st->popup || st->var_gate || st->mixed || (st->shift && key==KEY_ON))
        && dispatchOwnedModal(st,key,is_repeat)) return;
    /* Modifiers */
    if (alphaOnce(st->alpha) && key!=KEY_ALPHA && takeAlphaOnce(st,key)) return;
    if (!is_repeat && key == KEY_SHIFT) {
        st->shift = (st->shift == 0) ? 1 : 0;
        if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
        refreshIndicators(st, false);
        st->dirty_mask |= st->mode==MODE_CALC && !st->popup && st->hist_focus<0 ?
                          CALC_DIRTY_HINT : CALC_DIRTY_TOP;
        return;
    }
    if(key==KEY_ALPHA && st->popup==POPUP_CATALOG){
        // Never let the picker change the editor's physical ALPHA latch.
        if(!is_repeat&&!st->help_page){st->cat_numbered=!st->cat_numbered;st->dirty_mask|=CALC_DIRTY_TOP;}
        if(st->shift){st->shift=0;st->dirty_mask|=CALC_DIRTY_TOP;}
        refreshIndicators(st,false);return;
    }
    if (!is_repeat && key==KEY_ALPHA) {toggleCalcAlpha(st);return;}

    if ((st->editor.wrap || st->plot_edit.wrap || (st->shift && key==KEY_F1)) &&
        handleWrapKey(st,key,is_repeat)) return;

    // Navigation cancels a late solver jump. Merely opening the analysis
    // menu (or attempting to copy while waiting) is not navigation. The
    // normal end-of-frame poll can still adopt the newly finished point.
    if (key != KEY_ON && st->follow_root &&
        !(st->mode == MODE_PLOT &&
          ((st->popup == POPUP_NONE && (key == KEY_MATH || (key == KEY_F4 && st->shift))) ||
           (st->popup == POPUP_PLOT_CALC && traceCopyKey(key)))))
        st->follow_root = false;

    // Never let an auxiliary shortcut free a draft behind the user's back.
    if (st->shift && key == KEY_HOME &&
        (st->popup == POPUP_MATRIX || st->popup == POPUP_LIST ||
         st->popup == POPUP_PLOT_SETUP || st->popup == POPUP_NUM_SETUP ||
         st->popup == POPUP_JUMP_X || st->popup == POPUP_INTEGRAL ||
         st->popup == POPUP_RECURRENCE)) {
        st->shift = 0;
        if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
        setToast(st, UI_TR("Finish editing or press F6","请完成编辑或按 F6"));
        refreshIndicators(st, false);
        st->dirty_mask |= CALC_DIRTY_TOP;
        return;
    }

    /* SHIFT+HOME retains the hardware Modes shortcut. Bare HOME is routed above. */
    if (!is_repeat && key == KEY_HOME) {
        if (st->shift != 0) {
            openModesPopup(st);
            refreshIndicators(st, false);
            return;
        }
        finishCalcExit(st,CALC_EXIT_HOME);
        return;
    }

    /* APPS selects the editor without reinitializing the CAS session. */
    if (!is_repeat && key == KEY_APPS) {
        if (st->shift != 0) {
            if (softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
            st->shift = 0;
            setToast(st, BUILD_STAMP " " DATUM_REFINEMENT_TAG " | Giac CAS");
            refreshIndicators(st, false);
            st->dirty_mask |= CALC_DIRTY_TOP;
            return;
        }
        returnToCalc(st);
        return;
    }

    if (!is_repeat && key==KEY_ON) {cancelActiveView(st);return;}

    if(calcTabKey(st,key,is_repeat)){refreshIndicators(st,false);return;}

    if (is_repeat && key == KEY_BACKSPACE &&
        (st->hist_focus >= 0 || st->popup == POPUP_VARS ||
         (st->mode == MODE_SYMB && !st->plot_editing_fx))) return;

    pageInput(st,key,is_repeat);
}

/* ============================================================================
 * Engine Result Polling
 * ============================================================================ */


static __attribute__((noinline)) void pollEquationMatrix(CalcState *st) {
    GridBox g;
    if(!g){st->desk.sheet.cursor=1;st->desk.sheet.writing=false;setToast(st,UI_TR("Out of memory","内存不足"));st->dirty_mask=CALC_DIRTY_FULL;return;}
    if(!st->engine.takeGrid(g.p))return;
    auto &s=st->desk.sheet;s.cursor=1;
    if(s.writing){
        s.writing=false;
        if(g->error==GRID_OK){s.lineSource=uint8_t(g->slot+1)|(s.lineSource&64);s.cursor=0;s.move(0);setToast(st,UI_TR("Matrix saved","矩阵已保存"));}
        else setToast(st,UI_TR("Matrix save failed; kept draft","保存失败，保留草稿"));
        st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    new(&s.lineImport) study::LineDraft{};
    if(g->error!=GRID_OK||!s.lineImport.fromGrid(*g,s.pick+1))
        setToast(st,UI_TR("Need augmented matrix; kept draft","需矩阵 [A|b]，保留草稿"));
    else if(s.lineSource)s.cursor=3;
    else {
        memcpy(s.system,s.lineImport.system,sizeof(s.system));s.dim=s.lineImport.dim;s.lineSource=s.lineImport.source;
        s.edit();s.move(0);
        setToast(st,s.lineSource&64?UI_TR("Imported approximate fields","已导入近似值"):UI_TR("Matrix copied; source unchanged","已复制矩阵，原值不变"));
    }
    st->dirty_mask=CALC_DIRTY_FULL;
}
static void pollEngineResults(CalcState *st) {
    if (st == NULL) return;
    // Once initial readiness has been observed there is no UI work on a
    // quiescent graph-free tick unless an engine mailbox is published.
    // Keep the exact take-and-clear path for every real reply. Graph
    // objects/queues may have work even without a worker notification.
    if ((st->cas_was_ready || st->engine.isDormant()) && !st->mixed && !st->plot_compile_queue &&
        !st->plot_pending && !st->follow_root && !st->engine.hasUiReply()) return;

    if(st->popup==POPUP_DESK&&st->desk.page==study::Solver&&st->desk.sheet.importingLines()&&st->desk.sheet.cursor==2)
        pollEquationMatrix(st);
    bool context_changed = false;
    if (gridPopup(st->popup) && st->grid.pending && st->engine.takeGrid(&st->grid.data))
        context_changed = finishGrid(st);
    if (st->engine.takeEvalResult(&st->tmp_eval)) {
#ifdef HP39_TIMING_CARD
        if (st->tmp_eval.status==CALC_OK)
            hp39_last_calc_ms=st->tmp_eval.elapsed_ms;
#endif
        if(gridPopup(st->popup)&&st->grid.ops.active&&st->grid.ops.view==workbook::View::Pending){
            slotResultReceive(st);context_changed=true;
        }else{
        // A result or cancellation can retire an in-flight editor job
        // without another key; never carry an auto-edit across that edge.
        st->editor.fresh.added=st->plot_edit.fresh.added=0;
        context_changed = true;
        st->eval_pending = false;
        if (!strncmp(st->toast_msg+(st->toast_msg[0]==UI_UTF8_MARK[0]),"F<>D:",5)) st->toast_until_ms=0;
        if (st->hist_focus>=0 || st->popup==POPUP_PRETTY) st->dirty_mask|=CALC_DIRTY_SOFT;
        if (st->tmp_eval.status == CALC_ERR_ABORTED) {
            setToast(st, st->engine.cancelledStoreHint() ?
                     UI_TR("Stopped; vars may have changed","已停止，变量可能已改动") : UI_TR("Cancelled","已取消"));
        } else if (st->tmp_eval.status == CALC_ERR_SOLVE_TARGET) {
            setToast(st, st->tmp_eval.output);
        } else {
            bool is_err = (st->tmp_eval.status != CALC_OK);
            const char *out_str = st->tmp_eval.output;
            if (out_str[0] == '\0') {
                if (st->tmp_eval.status == CALC_ERR_SYNTAX) out_str = "Syntax error";
                else if (st->tmp_eval.status == CALC_ERR_MEMORY) out_str = "Out of memory";
                else if (st->tmp_eval.status == CALC_ERR_EVAL) out_str = "Eval error";
                else out_str = "0";
            }

            const auto &out=st->tmp_eval;
            const bool pages=out.matrix==MatrixPreview::Paged;
            const bool matrix=out.matrix==MatrixPreview::Ready || pages;
            const bool recorded=histAppend(st, st->pending_expr, out_str, matrix ? st->engine.matrixView() : out.alternate,
                       is_err, out.is_approx, false, out.matrix, out.matrix_digits);
            if(!recorded){
                // The worker already owns this answer; never clear the editor
                // or persist a truncated history in response to a RAM refusal.
                setToast(st,UI_TR("Not added: history memory","内存不足，未加入历史"));
            }else{
            if (matrix) st->live_shape=out.matrix_shape;
            if (pages) st->dirty_mask|=CALC_DIRTY_SOFT;
            if (st->engine.ramHint()) setToast(st, ramToast(matrix && is_err));
            else if (matrix && is_err) setToast(st,pages ? UI_TR("F3: rows; Ans kept","F3 查看行，保留 Ans") : UI_TR("F3: preview; Ans kept","F3 预览，保留 Ans"));
            st->history_dirty = true;
            if (st->eval_from_editor && !is_err && evalDraftUnchanged(st))
                editorClear(&st->editor);
            }
        }
        resetCursorBlink(st);
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST | CALC_DIRTY_ED);
        }
    }

    // There is no second command in flight alongside a pending eval.
    // In launcher mode consume its result, but never queue a resample.
    if (st->home_wait) return;

    /* Detect async CAS context init completion */
    if (!st->cas_was_ready && st->engine.isReady()) {
        st->cas_was_ready = true;
        if (st->engine.varsReadFailed()) setToast(st, UI_TR("VARS read failed - session only","变量读取失败，仅本次有效"));
        st->dirty_mask |= CALC_DIRTY_TOP;
    }

    if (st->engine.takeVarsList((st->popup==POPUP_VARS ||
        (st->popup==POPUP_GUIDE&&st->guide_names))?&st->vars_list:nullptr)) {
        st->vars_pending = false;
        // A list reply can precede the next animation tick. Do not leave
        // BUSY in the status bar over an already interactive variable list.
        st->dirty_mask |= CALC_DIRTY_TOP;
        refreshIndicators(st, false);
        if (st->popup == POPUP_VARS && st->popup_sel >= st->vars_list.count) {
            st->popup_sel = (st->vars_list.count > 0) ? (st->vars_list.count - 1) : 0;
            constexpr int rows=UI_Chrome::FullRows::count;
            st->vars_scroll = uint8_t(st->popup_sel/rows*rows);
        }
        st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
    }

    if (st->engine.takePurgeDone()) {
        context_changed = true;
        st->purge_pending = false;
        st->dirty_mask |= CALC_DIRTY_TOP;
        refreshIndicators(st, false);
        if(st->popup==POPUP_VARS){
            st->vars_list.count=0;
            if(st->engine.beginListVars(CalcVarKind(st->vars_kind)))st->vars_pending=true;
        }
        st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_SOFT;
    }

    if (st->engine.takeResetDone()) {
        context_changed = true;
        st->reset_pending = false;
        for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) invalidatePlotSlot(st, slot);
        setToast(st, UI_TR("CAS restarted","CAS 已重启"));
        refreshIndicators(st, false);
        st->dirty_mask |= (CALC_DIRTY_TOP | CALC_DIRTY_HIST);
    }

    // Only a graph context change, queued/live object, or published worker
    // reply can do work here. Plain arithmetic and worksheet navigation
    // used to fault in the plot compiler, overflow dispatcher and root
    // mailbox on *each* key and idle tick. Do not infer this from the page:
    // hidden graph jobs and the worker mailbox must still be serviced.
    // Only live/context-dependent graph owners can observe an ordinary
    // evaluation. A restored but not-yet-compiled expression is read later
    // against the current context. Never suppress real mailbox or queue work.
    bool redrawContext=context_changed && (st->mode==MODE_PLOT || st->mode==MODE_TABLE);
    if (context_changed && !redrawContext && !st->mixed)
        for (int slot=0;slot<CALC_PLOT_SLOTS;++slot)
            if (st->engine.plotUsesCas(slot)) {redrawContext=true;break;}
    if (redrawContext || st->mixed || st->plot_pending || st->plot_compile_queue ||
        st->follow_root || st->engine.hasPlotReply())
        pollPlotResults(st, context_changed);
}

} // namespace calc_internal

using namespace calc_internal;

extern "C" bool CalcTakePowerConsent(void) { return false; }
extern "C" bool CalcHotHasUnsaved(void) {
    return hotCalc&&(parkingWouldLoseDraft(hotCalc)||hotCalc->history_dirty||hotCalc->engine.needsStore());
}
// The shell opens the existing plot, never the Calc editing buffer. This is
// intentionally not the Calc PLOT action, which imports the selected formula.
// Wave 3A-Part 2: CalcSession snapshot hooks (Tags 0x01, 0x02, 0x06) + dirty Book flush.
static bool captureParkedCalc(datum_session::Writer &w) {
    const CalcState *st = hotCalc;
    if (!st) return false;
    bool wrote = false;
    // Tag 0x01: CalcDraft (mode, flags, activeWork, hist scroll/focus, editor draft, optional parked draft)
    if (st->editor.len > 0 || st->parked || st->mode != MODE_CALC || st->hist_focus >= 0) {
        size_t lenOff = 0;
        if (w.beginTag(datum_session::Tag::CalcDraft, lenOff)) {
            const uint8_t flags = uint8_t((st->deg_mode ? 1U : 0U) |
                                          (st->approx_mode ? 2U : 0U) |
                                          (st->pretty_mode ? 4U : 0U) |
                                          (st->quick_alpha ? 8U : 0U) |
                                          (st->parked ? 16U : 0U) |
                                          (st->parked ? 32U : 0U) |
                                          (st->parked && st->parked->activeB ? 64U : 0U));
            w.putU8(uint8_t(st->mode));
            w.putU8(flags);
            w.putU8(st->mode==MODE_CALC?st->activeWork:0);
            w.putI16(int16_t(st->hist_focus));
            w.putI16(int16_t(st->hist_scroll));
            w.putI16(int16_t(st->editor.cursor));
            w.putStr16(st->editor.buf, CALC_EXPR_MAX - 1U);
            if (st->parked) {
                w.putI16(int16_t(st->parked->editor.cursor));
                w.putStr16(st->parked->editor.buf, CALC_EXPR_MAX - 1U);
            }
            if (w.endTag(lenOff)) wrote = true;
        }
    }
    // Tag 0x02: Plot2DState (viewport, enabled mask, trace fn/mode, table_x0/step, 4x plot_expr)
    { // Even an entirely empty native graph must suppress the factory sin(x).
        size_t lenOff = 0;
        if (w.beginTag(datum_session::Tag::Plot2DState, lenOff)) {
            // Only an untouched factory G1 may be replaced by the first import.
            // R9 left bit 6 unset: protect old user curves, never infer ownership from "sin(x)".
            uint8_t mask = uint8_t((st->plot_trace_fn & 3) << 4);
            for (int i = 0; i < CALC_PLOT_SLOTS; ++i) if (st->plot_enabled[i]) mask |= uint8_t(1U << i);
            w.putF64(st->plot_x_min);
            w.putF64(st->plot_x_max);
            w.putF64(st->plot_y_min);
            w.putF64(st->plot_y_max);
            w.putU8(mask);
            w.putU8(st->plot_trace_mode ? 1U : 0U);
            w.putF64(st->table_x0);
            w.putU8(uint8_t(st->table_step_idx));
            for (int i = 0; i < CALC_PLOT_SLOTS; ++i) w.putStr8(st->plot_expr[i], CALC_EXPR_MAX - 1U);
            if (w.endTag(lenOff)) wrote = true;
        }
    }
    if (calc_internal::writeGraphRegistry(w,st)) wrote=true;
    if (calc_internal::captureWorkbench(w,hotCalc)) wrote=true;
    // Tag 0x06 keeps the existing layout for older readers. New Data archives
    // own exclusions; the session retains cursor, tab and any uncommitted cell.
    if (st->book && !st->book->loadBlocked && (st->book->n || st->book->activeTab || st->book->model || st->book->dirty || st->book->editingCell)) {
        const auto &b = *st->book;
        size_t lenOff = 0;
        if (w.beginTag(datum_session::Tag::DataMeta, lenOff)) {
            w.putU8(b.activeTab);
            w.putU8(b.col);
            w.putU8(b.xcol);
            w.putU8(b.ycol);
            w.putU8(b.model);
            w.putU8(b.savedStatsSel);
            w.putU16(b.row);
            w.putU16(0); // R9 read but never used this process-local revision
            for (unsigned i = 0; i < sizeof(b.excluded); ++i) w.putU8(b.excluded[i]);
            w.putU8(1);w.putU8((b.storedId?1:0)|(b.editingCell?2:0)|(b.dirty?4:0)|(b.fresh&&b.editingCell?8:0));
            w.putU32(b.storedGeneration);w.putU32(b.storedCrc);w.putU16(b.n);
            if(b.editingCell||b.dirty){w.putU16(b.repeatRow);w.putStr8(b.raw,sizeof(b.raw)-1);}
            if (w.endTag(lenOff)) wrote = true;
        }
    }
    return wrote;
}

static bool flushParkedBook() {
    CalcState *st = hotCalc;
    if (!st || !st->book) return true;
    auto &b = *st->book;
    // A partially typed cell is *not* an observation. Persist confirmed
    // rows first, independently of the optional raw editor in session tag 06.
    if (!b.changed) return true;
    if (b.loadBlocked) return false;
    const auto res = lab_archive::save(b,true);
    if (res == lab_archive::SaveStatus::Confirmed) {
        b.changed = false;
        b.originTagLost = false;
        return true;
    }
    return false; // keep the most recent complete session, including on Auto-Off
}

static bool applyRestoredCalcDraft(datum_session::Reader &r, void *ctx) {
    CalcState *st = static_cast<CalcState *>(ctx);
    uint8_t mode = 0, flags = 0, work = 0;
    int16_t hfocus = -1, hscroll = 0, cur = 0;
    char buf[CALC_EXPR_MAX]{};
    if (!r.getU8(mode) || !r.getU8(flags) || !r.getU8(work) ||
        !r.getI16(hfocus) || !r.getI16(hscroll) || !r.getI16(cur) ||
        !r.getStr16(buf, sizeof(buf))) return false;
    if (mode <= uint8_t(MODE_SYMB)) st->mode = CalcMode(mode);
    // The launcher, not an opaque file field, establishes a live union owner.
    (void)work;
    if (buf[0]) {
        editorSetText(&st->editor, buf, CALC_ED_VIS_CHARS);
        if (cur >= 0 && cur <= st->editor.len) st->editor.cursor = cur;
        editorUpdateScroll(&st->editor, CALC_ED_VIS_CHARS);
    }
    if (flags & 16U) {
        int16_t pcur = 0;
        char pbuf[CALC_EXPR_MAX]{};
        if (r.getI16(pcur) && r.getStr16(pbuf, sizeof(pbuf))) {
            ParkedDraft *pd = static_cast<ParkedDraft *>(calloc(1, sizeof(ParkedDraft)));
            if (pd) {
                editorSetText(&pd->editor, pbuf, CALC_ED_VIS_CHARS);
                if (pcur >= 0 && pcur <= pd->editor.len) pd->editor.cursor = pcur;
                pd->activeB = !(flags & 32U) || (flags & 64U);
                st->parked = pd;
            }
        }
    }
    return true;
}

static bool applyRestoredPlot2D(datum_session::Reader &r, void *ctx) {
    CalcState *st = static_cast<CalcState *>(ctx);
    double x0, x1, y0, y1, tx0;
    uint8_t mask = 0, tmode = 0, tstep = 2;
    if (!r.getF64(x0) || !r.getF64(x1) || !r.getF64(y0) || !r.getF64(y1) ||
        !r.getU8(mask) || !r.getU8(tmode) || !r.getF64(tx0) || !r.getU8(tstep)) return false;
    // Validate all four native strings before replacing even the first slot.
    datum_session::Reader fields=r;
    for(int i=0;i<CALC_PLOT_SLOTS;++i){
        uint8_t n;if(!fields.getU8(n)||n>=sizeof(st->plot_expr[0])||!fields.has(n))return false;
        fields.pos+=n;
    }
    if (std::isfinite(x0) && std::isfinite(x1) && x1 > x0 &&
        std::isfinite(y0) && std::isfinite(y1) && y1 > y0) {
        st->plot_x_min = x0; st->plot_x_max = x1;
        st->plot_y_min = y0; st->plot_y_max = y1;
    }
    st->plot_trace_fn = (mask >> 4) & 3;
    st->plot_trace_mode = (tmode != 0);
    if (std::isfinite(tx0)) st->table_x0 = tx0;
    if (tstep < TABLE_STEP_COUNT) st->table_step_idx = tstep;
    for (int i = 0; i < CALC_PLOT_SLOTS; ++i) {
        (void)r.getStr8(st->plot_expr[i], sizeof(st->plot_expr[i]));
        st->plot_enabled[i] = st->plot_expr[i][0] && (mask & (1U << i)) != 0;
        invalidatePlotSlot(st, i);
    }
    // R10 recorded explicit ownership. R9 had no marker: never infer that
    // a saved user sine is disposable from its mathematical expression.
    if((mask & 0x40U) && st->plot_enabled[0] && !strcmp(st->plot_expr[0],"sin(x)")){
        st->plot_expr[0][0]=0;st->plot_enabled[0]=false;
    }
    return true;
}

static bool applyRestoredDataMeta(datum_session::Reader &r, void *ctx) {
    CalcState *st = static_cast<CalcState *>(ctx);
    uint8_t tab = 0, col = 0, xc = 0, yc = 1, model = 0, statsSel = 0;
    uint16_t row = 0, rev = 0;
    if (!r.getU8(tab) || !r.getU8(col) || !r.getU8(xc) || !r.getU8(yc) ||
        !r.getU8(model) || !r.getU8(statsSel) || !r.getU16(row) || !r.getU16(rev)) return false;
    uint8_t mask[sizeof(lab_book::Book::excluded)]{},flags=0;
    for(auto &v:mask)if(!r.getU8(v))return false;
    uint32_t generation=0,crc=0;uint16_t n=0,repeat=lab_book::rows;
    char draft[sizeof(lab_book::Book::raw)]{};const bool extended=r.pos<r.len;
    if(extended){
        uint8_t ver;
        if(!r.getU8(ver)||ver!=1||!r.getU8(flags)||flags>15||!r.getU32(generation)||
           !r.getU32(crc)||!r.getU16(n)||n>lab_book::rows)return false;
        if((flags&6)&&(!r.getU16(repeat)||repeat>lab_book::rows||!r.getStr8(draft,sizeof(draft))))return false;
        if(r.pos!=r.len)return false;
    }
    if(!ensureBook(st)||st->book->loadBlocked)return false;
    auto &b=*st->book;
    if(extended && (b.n!=n || b.storedId!=bool(flags&1) ||
       (b.storedId && (b.storedGeneration!=generation||b.storedCrc!=crc))))return true;
    if(tab<3){b.activeTab=tab;b.page=tab==1?12:tab==2?1:0;}
    if(col<lab_book::cols)b.col=col;
    // LDT2 is authoritative for model and axes, including after USB edits.
    if(row<lab_book::rows&&row<=b.n)b.focus(row,b.col);
    if(statsSel<9)b.savedStatsSel=statsSel;
    // Never let an older session resurrect a cleared or changed selection.
    // Old snapshots may supply a selection only with verified Data identity
    // and matching axes/model; the next real save migrates those bits.
    if(extended&&(flags&1)&&b.selection==lab_book::Selection::Legacy&&
       xc==b.xcol&&yc==b.ycol&&model==b.model&&
       lab_archive::fitRowsValid(reinterpret_cast<const char *>(mask),b.n)){
        memcpy(b.excluded,mask,sizeof mask);
        if(b.excludedCount())b.markSelectionEdited();
    }
    if(extended&&(flags&6)){
        strcpy(b.raw,draft);b.editingCell=true;b.dirty=flags&4;b.fresh=flags&8;
        b.repeatRow=repeat<b.n?repeat:lab_book::rows;b.page=b.activeTab=0;
    }
    b.fitCached=false;
    if(b.page==12)b.resultSel=b.savedStatsSel;
    if(b.page==1)(void)b.fit(); // populate the existing analysis cache after restoring its source-bound mask
    return true;
}

void calc_internal::restoreDataMetaOnFirstOpen(CalcState *st){
    datum_session::takePendingTag(datum_session::Tag::DataMeta,applyRestoredDataMeta,st);
}
struct SheetPlotReq {
    const char *expr;
    bool deg;
    double lo, hi;
    bool hasParamA;
    double paramA;
    const double (*scatter)[4];
    unsigned scatterRows;
    const uint8_t *excluded;
    double *outParamA, *outTraceX, *outTraceY;
};
static const SheetPlotReq *g_sheetPlot = nullptr;
static __attribute__((noinline,section(".ui_cold_text")))
int runSheetPlotLoop(UI_Display *disp,CalcState *st,const SheetPlotReq &req);
// A local app can hand a value or a draft back to Calc, or open the
// shared graph. The new destination, not a physical-key guess, establishes
// the dependency. Data/Desk and their tool graphs retain their local owner.
static bool localScene(const CalcState *st) {
    return st->mode==MODE_CALC &&
           (st->popup==POPUP_DESK ||
            (gridPopup(st->popup)&&st->grid.role==GridRole::Workbook) ||
            (st->toolPlot&&st->toolPlot->active));
}
static bool prepareForeground(CalcState *st) {
    if (!st->engine.isDormant() &&
        (st->history_loaded || localScene(st))) return true;
    if (localScene(st)) return true;
    loadHistory(st);
    return st->engine.isRunning() || st->engine.start();
}
static int runCalcView(UI_Display *disp, bool desk, unsigned shortcut=0,const char *dataFile=nullptr) {
    if (disp == NULL || !disp->hasBuffer()) {
        return CALC_EXIT_HOME;
    }

    /* Non-fatal malloc: avoids triggering fatal vApplicationMallocFailedHook if heap is tight */
    // A Sheet preview must not borrow or recompile the user's parked formulae,
    // trace, overlays, dirty draft or pending mailboxes. A tight heap may refuse
    // the preview; the in-Sheet plot remains usable and Calc is untouched.
    const bool resumed=hotCalc!=nullptr && g_sheetPlot==nullptr;
    void *raw = resumed ? static_cast<void*>(hotCalc) : malloc(sizeof(CalcState));
    if (raw == NULL) {
        if (g_sheetPlot) return -2;
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("Out of memory","内存不足"),
                           UI_TR("Returning...","正在返回…"));
        vTaskDelay(pdMS_TO_TICKS(1000));
        return CALC_EXIT_HOME;
    }

    CalcState *st = resumed?hotCalc:new(raw) CalcState();
    // Never wipe a suspended formula, input cursor, model, clipboard or modal.
    st->running=true;st->exit_code=CALC_EXIT_HOME;
    st->home_wait=st->home_cancel=false;
    if(!resumed){
    st->deg_mode = config_get_calc_deg();
    st->approx_mode = config_get_calc_approx();
    st->pretty_mode = config_get_calc_pretty();
    st->quick_alpha = config_get_calc_alpha_once();
    }

    // Direct entries for native Data/Solver/Systems/Probability/Ref do
    // not depend on Calc history or on the Giac context. Not even the
    // shared 28 KiB worker stack needs to be acquired for these pages.
    const bool graph=shortcut==KEY_PLOT||shortcut==KEY_SYMB||shortcut==KEY_NUM;
    unsigned route=graph?0:desk?(shortcut==KEY_4?1:shortcut==KEY_5?2:shortcut==KEY_6?3:
        shortcut==KEY_7?4:shortcut==KEY_8?5:shortcut==KEY_9?6:0):
        shortcut?(shortcut==KEY_4?7:8):0;
    const bool localRoute = route==1 || route==2 || route==4 || route==5 || route==6;
    const bool lazyLaunch = localRoute && rootReady(st);
    if (!lazyLaunch && !st->engine.start()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("CAS failed to start","CAS 启动失败"),
                           UI_TR("Returning...","正在返回…"));
        vTaskDelay(pdMS_TO_TICKS(1200));
        if(!resumed){st->~CalcState();free(st);}
        return CALC_EXIT_HOME;
    }

    if (g_sheetPlot) {
        const int pr = runSheetPlotLoop(disp, st, *g_sheetPlot);
        st->engine.stop(); st->~CalcState(); free(st);
        return pr;
    }
    hotCalc=nullptr;
    datum_session::registerCapture(datum_session::kSlotCalc, captureParkedCalc, flushParkedBook);
    if(!resumed){
        if(!lazyLaunch)loadHistory(st);
        if(config_get_calc_natural())setNaturalInputMode(st,true);
        datum_session::takePendingTag(datum_session::Tag::CalcDraft, applyRestoredCalcDraft, st);
        datum_session::takePendingTag(datum_session::Tag::Plot2DState, applyRestoredPlot2D, st);
    }
    st->dirty_mask=CALC_DIRTY_FULL;st->ink.width=0;
    st->toast_until_ms=0;st->cas_was_ready=false;
    drainKeyFifo();

    st->last_sec = UIClockSample();
    st->last_hm = UIClockMinute(st->last_sec);
    {
        uint32_t mv = ll_get_bat_voltage();
        st->last_batt_dv = (mv < 400U) ? 0U : (mv / 100U);
    }
    st->last_blink_ms = ll_get_time_ms();
    st->last_busy_ms = st->last_blink_ms;

    // Resolve the actual desktop destination; local routes do not wait
    // for an unrelated worker. Shifted legacy slots keep their own scene.
    if(!lazyLaunch&&!st->history_loaded)loadHistory(st);
    bool launchPending=true;
    refreshIndicators(st,true);
    if(!resumed && !route && !graph)renderScreen(disp,st);
    else if(!lazyLaunch&&!st->engine.isReady())UI_Modal::drawCard(disp,UI_TR("Opening app","正在打开应用"),UI_TR("Loading CAS","正在加载 CAS"),"");

    key_hold::Hold hold;

    while (st->running) {
        SystemUICheckSuspendPoint();
        if (!st->engine.isRunning() && !st->engine.isDormant()) {
            if (!launchPending && !st->cas_was_ready) {
                // Keep the already-open local page/draft if its first CAS
                // allocation failed. Join the worker before using its reply.
                st->engine.stop();
                pollEngineResults(st);
                setToast(st,UI_TR("CAS unavailable","CAS 不可用"));
            } else {
                UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("CAS unavailable","CAS 不可用"),
                                   UI_TR("Returning...","正在返回…"));
                vTaskDelay(pdMS_TO_TICKS(1200));
                break;
            }
        }

        if(launchPending&&(lazyLaunch||st->engine.isReady())&&rootReady(st)){
            launchPending=false;
            if(st->activeWork!=route || !route || (st->mode==MODE_CALC&&st->popup==POPUP_NONE)){
                leaveGraphForRoot(st);
                if(stashWork(st)){
                    if(!graph && !route && st->mode!=MODE_CALC) {
                        // Preserve cold-boot restored Plot/Table/Symb mode on Calc re-entry.
                        if(st->mode==MODE_PLOT)resamplePlot(st);
                    } else {
                        returnToCalc(st);
                    }
                    if(graph)openDesktopGraph(st,shortcut);
                    else if(route&&!restoreWork(st,route)){
                        if(route<=6){
                            openDesk(st);
                            if(st->popup==POPUP_DESK){
                                st->desk.fromDesktop=true;st->activeWork=route;
                                const auto action=study::openWorkspace(st->desk,route);
                                if(action==study::List)showBook(st,DataReturnTarget::Desktop);
                                else if(action==study::Matrix)openGrid(st,true,GridRole::SlotEditor,DataReturnTarget::Desktop);
                                else if(st->desk.page==study::Solver){
                                    if(st->linearDraft)st->desk.sheet.restore(*st->linearDraft);
                                    else if(ensureLineDraft(st))st->desk.sheet.snapshot(*st->linearDraft);
                                }
                            }
                        }else{
                            openGrid(st,route==7);
                            if(gridPopup(st->popup))st->activeWork=route;
                        }
                    }
                }
            }
            // Retrying a parked scene whose first decode ran out of heap must
            // use its original parked record, not commit a half-open tool.
            if(route&&route==st->activeWork&&st->popup==POPUP_DESK)restoreWorkbench(route,st);
            if(dataFile){
                const int imported=importFilesBook(disp,st,dataFile);
                dataFile=nullptr;
                if(imported<=0){finishCalcExit(st,imported<0?CALC_EXIT_SHUTDOWN:CALC_EXIT_HOME);continue;}
                refreshIndicators(st,true);
            }
            if(lazyLaunch && st->running && !prepareForeground(st))
                setToast(st,UI_TR("CAS unavailable","CAS 不可用"));
            st->dirty_mask=CALC_DIRTY_FULL;
            renderScreen(disp,st);
        }
        if(launchPending){pollEngineResults(st);vTaskDelay(pdMS_TO_TICKS(10));continue;}
        // UI_Resume restores an empty shared framebuffer. A cursor blink,
        // trace move or popup delta is not a valid base image after resume.
        const bool restored=UIForceRefresh;
        if (restored) {
            UIForceRefresh=false;
            hold.clear();
            refreshIndicators(st,true);
            if (st->home_wait) SystemDrawCalcHome(0,st->home_cancel);
        }

        /* Drain FIFO key events */
        uint32_t ev;
        while (st->running && (!lazyLaunch || st->engine.isReady() || st->engine.isBusy() ||
               !st->engine.isRunning() || localScene(st)) &&
               (ev = ll_vm_pop_key()) != 0xFFFFFFFFU) {
            uint32_t press = ev >> 16;
            uint32_t key = ev & 0xFFFFU;
            if (press != 0U) {
                if (((st->popup==POPUP_DESK && st->desk.page==study::Solver &&
                      st->desk.sheet.importingLines()&&st->desk.sheet.cursor==2) ||
                     (gridPopup(st->popup) && st->grid.pending) ||
                     (st->popup == POPUP_INTEGRAL && st->follow_root)) && !st->engine.isBusy())
                    pollEngineResults(st);
                CalcMode prev_mode = st->mode;
                CalcPopup prev_popup = st->popup;
                bool prev_plot_ed = st->plot_editing_fx;
                const bool wasShift=st->shift!=0, wasHistory=st->hist_focus>=0;
                const bool repeatable=repeatableKey(st,key,wasShift);
                // A held w/space must not turn into -/+ after the one-shot;
                // a held BS used to cancel it must not erase the draft.
                bool once = alphaOnce(st->alpha);

                // Analysis, NUM, switching tools and new presses in the
                // same FIFO burst always observe full-precision samples.
                if (st->plot_motion||st->mixed_motion) finishViewport(st);
                dispatchKey(st, key, false);
                if(lazyLaunch && st->running && !prepareForeground(st))
                    setToast(st,UI_TR("CAS unavailable","CAS 不可用"));
                if(st->historySheet){
                    const bool off=captureSheet(disp,st);
                    hold.clear();st->dirty_mask=CALC_DIRTY_FULL;refreshIndicators(st,true);
                    if(off)finishCalcExit(st,CALC_EXIT_SHUTDOWN);
                }
                if(st->historySurface){
                    st->historySurface=false;
                    const char *src=st->hist[st->hist_focus].visibleResult(st->live_matrix);
                    // Leave the dispatch stack before sampling. History and the
                    // independent parked 3D app remain untouched while preview runs.
                    const int outcome=RunHistorySurface(disp,src,st->deg_mode);
                    hold.clear();st->dirty_mask=CALC_DIRTY_FULL;refreshIndicators(st,true);
                    if(outcome==SURFACE_HOME)dispatchKey(st,KEY_APPS,false);
                    else if(outcome==SURFACE_CALC)returnToCalc(st);
                    else if(outcome==SURFACE_SHUTDOWN)finishCalcExit(st,CALC_EXIT_SHUTDOWN);else if(outcome==SURFACE_ANGLE)setToast(st,UI_TR("3D trigonometry needs RAD","三维三角函数需用弧度"));
                    else if(outcome==SURFACE_NO_MEMORY)setToast(st,UI_TR("No RAM for 3D preview","三维预览内存不足"));
                    else if(outcome==SURFACE_NO_POINTS)setToast(st,UI_TR("No surface in this range","当前范围没有可绘制的曲面"));
                    else if(outcome==SURFACE_INVALID)setToast(st,UI_TR("Unsupported 3D expression","不支持此三维表达式"));
                }


                if (st->running && repeatable && !(wasHistory&&st->hist_focus<0) &&
                    !(once && (key==KEY_SUBTRACTION || key==KEY_PLUS || key==KEY_BACKSPACE)) &&
                    !(gridPopup(st->popup) && (st->grid.decisionGate || gridNeedsDecision(st->grid.confirm)||bookDecisionPending(st))) &&
                    st->mode == prev_mode &&
                    st->popup == prev_popup &&
                    st->plot_editing_fx == prev_plot_ed) {
                    hold.arm(key,wasShift);
                } else hold.clear();
            } else {
                if (key==KEY_BACKSPACE && st->natural) {
                    st->natural->deleteBlocked=false;
                    if (st->natural->deleteStart>=0) st->natural->deleteReleased=true;
                }
                if (st->popup==POPUP_PURGE || st->popup==POPUP_CONFIRM) {
                    if (key==KEY_F5) st->var_gate&=~GRID_HOLD_F5;
                    if (key==KEY_ENTER) st->var_gate&=~GRID_HOLD_ENTER;
                }
                if (gridPopup(st->popup) && (gridNeedsDecision(st->grid.confirm)||bookDecisionPending(st))) {
                    if (key == KEY_F5) st->grid.decisionGate &= ~GRID_HOLD_F5;
                    if (key == KEY_ENTER) st->grid.decisionGate &= ~GRID_HOLD_ENTER;
                }
                hold.release(key);
            }
        }

        if (!st->running) break;
        // A release can be coalesced with a bitmap update. Requiring an
        // already presented range also prevents same-FIFO confirm.
        if (st->natural && (st->natural->deleteBlocked ||
            (st->natural->deleteStart>=0 && !st->natural->deleteReleased)) &&
            !ll_vm_is_key_down(KEY_BACKSPACE)) {
            st->natural->deleteBlocked=false;
            if (st->natural->deleteStart>=0) st->natural->deleteReleased=true;
        }

        // A long downward history scroll stops at the newest card; the
        // separate short Down press may deliberately return to the draft.
        const unsigned repeat=hold.poll(fastRepeat(st,hold.key));
        if(repeat!=key_hold::None) {
            if((repeat==KEY_DOWN&&st->mode==MODE_CALC&&st->popup==POPUP_NONE&&
                st->hist_focus>=0&&st->hist_focus+1>=st->hist_count)||
                (st->popup==POPUP_CATALOG&&!st->help_page&&key_hold::listEdge(st->popup_sel,st->cat_match_count,UI_Chrome::MenuRows::count,repeat))||
                (st->popup==POPUP_VARS&&!st->vars_panel&&key_hold::vertical(repeat)&&
                 key_hold::listEdge(st->popup_sel,st->vars_list.count,UI_Chrome::FullRows::count,repeat))||
                (layerList(st)&&key_hold::listEdge(st->mixed->row,st->mixed->orderN,objectListRows(st),repeat)))hold.clear();
            else if(repeatableKey(st,repeat,hold.shifted)) {
                const CalcMode mode=st->mode;
                const CalcPopup popup=st->popup;
                const bool editing=st->plot_editing_fx;
                dispatchKey(st,repeat,true);
                if(st->mode!=mode||st->popup!=popup||st->plot_editing_fx!=editing)hold.clear();
            } else hold.clear();
        }

        if (!st->running) break;

        // Also settle a dropped key-up when the physical line goes low.
        if (hold.key == key_hold::None && (st->plot_motion||st->mixed_motion)) finishViewport(st);
        /* Poll async CAS / Plot worker results */
        pollEngineResults(st);
        if(st->deferredGridKey!=0xffff &&
           (!gridPopup(st->popup)||!st->grid.pending)){
            const unsigned key=st->deferredGridKey;st->deferredGridKey=0xffff;
            if(!st->rootRequest&&gridPopup(st->popup)&&st->grid.data.cmd==GRID_INDEX&&
               st->grid.data.error==GRID_OK){
                renderScreen(disp,st);dispatchKey(st,key,false);
            }
        }
        if(st->rootRequest && rootReady(st)){
            const unsigned target=st->rootRequest;st->rootRequest=0;st->toast_until_ms=0;
            if(target==2){st->exit_code=CALC_EXIT_HOME;st->running=false;break;}
            leaveGraphForRoot(st);
            if(stashWork(st))returnToCalc(st);
            if(lazyLaunch && !prepareForeground(st))setToast(st,UI_TR("CAS unavailable","CAS 不可用"));
        }
        if (st->home_wait) {
            if (!st->eval_pending) break;
            vTaskDelay(pdMS_TO_TICKS(10));
            continue;
        }

        uint32_t now_ms = ll_get_time_ms();

        /* Expire transient toast */
        expireCopyHint(st,now_ms);
        if (st->toast_until_ms != 0U && (int32_t)(now_ms - st->toast_until_ms) >= 0) {
            st->toast_until_ms = 0U;
            st->dirty_mask |= CALC_DIRTY_HIST|CALC_DIRTY_ED;
        }

        /* Plot fallback keeps its progress animation. Ordinary Calc uses
         * the static BUSY notice, painted only by actual state transitions;
         * a long calculation no longer submits 4 duplicate header bands/s. */
        if (st->engine.isBusy() && st->mode!=MODE_CALC) {
            if ((uint32_t)(now_ms - st->last_busy_ms) >= BUSY_ANIM_MS) {
                st->last_busy_ms = now_ms;
                st->busy_anim = (uint8_t)((st->busy_anim + 1U) % 3U);
                st->dirty_mask |= CALC_DIRTY_TOP;
            }
        }

        // Blink through the regular dirty path even if a top-bar update is
        // already pending: the software and visible cursor must stay in sync.
        bool has_cursor =
            ((st->mode == MODE_CALC && st->hist_focus < 0 && st->popup == POPUP_NONE &&
              !st->engine.isBusy()) ||
             (st->mode == MODE_SYMB && st->plot_editing_fx && st->popup == POPUP_NONE));
        if (has_cursor && (uint32_t)(now_ms - st->last_blink_ms) >= CURSOR_BLINK_MS) {
            st->last_blink_ms = now_ms;
            st->cursor_visible = !st->cursor_visible;
            st->dirty_mask |= CALC_DIRTY_ED;
        }

        if (SystemCheckAutoPowerOff()) {
            if (st->engine.isBusy()) st->engine.abortCurrent();
            st->exit_code = CALC_EXIT_SHUTDOWN;
            st->running = false;
            break;
        }
        /* Only repaint the status bar when HH:MM, session mode or battery changes. */
        uint32_t cur_sec = UIClockSample();
        if (cur_sec != st->last_sec) {
            st->last_sec = cur_sec;
            {
                const uint32_t cur_hm = UIClockMinute(cur_sec);
                uint32_t mv = ll_get_bat_voltage();
                uint32_t cur_dv = (mv < 400U) ? 0U : (mv / 100U);
                if (cur_hm != st->last_hm || cur_dv != st->last_batt_dv) {
                    clockChanged(disp,st,cur_hm,cur_dv,restored);
                }
            }
        }

        // Apply after polling: a queued key or worker reply can otherwise
        // replace the full repaint with a delta in the very same tick.
        if (restored) st->dirty_mask=CALC_DIRTY_FULL;
        if (st->dirty_mask != 0U) {
            renderScreen(disp, st);
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    // A result may already be in the mailbox when HOME arrives between
    // dispatch and the next UI tick. Do not silently drop that history row.
    if (st->eval_pending && !st->engine.isBusy()) pollEngineResults(st);

    if((st->exit_code==CALC_EXIT_HOME||st->exit_code==CALC_EXIT_SHUTDOWN) &&
       (st->engine.isDormant()||st->engine.isRunning())){
        const bool hadWorker=st->engine.isRunning();
        if(st->exit_code==CALC_EXIT_SHUTDOWN && (st->engine.isBusy() || !st->engine.isReady())){
            st->engine.abortCurrent();
        }
        st->engine.park();
        if(!hadWorker||st->engine.parked()){
            // History serialization may borrow the shared stack only after park joined.
            saveHistory(st);config_flush_if_dirty();ll_disp_set_indicator(0,-1);
            drainKeyFifo();hotCalc=st;
            if(st->exit_code==CALC_EXIT_SHUTDOWN&&datum_session::activeApp()!=datum_session::AppId::Sheet){
                const auto app=st->mode!=MODE_CALC?datum_session::AppId::Plot2D:
                    st->activeWork==1||st->activeWork==8?datum_session::AppId::Data:
                    st->activeWork==2?datum_session::AppId::Solver:
                    st->activeWork==3||st->activeWork==7?datum_session::AppId::Matrix:
                    st->activeWork==4?datum_session::AppId::Systems:
                    st->activeWork==5?datum_session::AppId::Prob:
                    st->activeWork==6?datum_session::AppId::Ref:
                    datum_session::AppId::Calc;
                datum_session::setActiveApp(app,app==datum_session::AppId::Plot2D?
                   uint8_t(0x80|st->mode):uint8_t(app==datum_session::AppId::Calc?0:st->activeWork+2));
            }
            calcPrettyReleaseCache();return st->exit_code;
        }
    }
    /* Clean teardown: stop worker, persist history & config, reset LCD indicators, free heap */
    st->engine.stop();
    if (st->engine.varsUnsavedAfterStop()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("Variables not saved","变量未保存"),
                           st->engine.varsReadFailed() ? UI_TR("Read failed: check storage","读取失败，请检查存储") :
                                                       UI_TR("Check M/L size and storage","请检查 M/L 大小和存储"));
        vTaskDelay(pdMS_TO_TICKS(1500));
    } else if (st->engine.varsOmittedAfterStop()) {
        UI_Modal::drawCard(disp, UI_TR("Calculator", "计算"),
                           UI_TR("Some new values not saved", "部分新值未保存"),
                           UI_TR("Previously saved values kept", "原有记录保留"));
        vTaskDelay(pdMS_TO_TICKS(1500));
    }
    saveHistory(st);
    if (st->history_dirty) {
        UI_Modal::drawCard(disp, UI_TR("Calculator","计算"), UI_TR("History not saved","历史未保存"),
                           UI_TR("Check storage","请检查存储"));
        vTaskDelay(pdMS_TO_TICKS(1200));
    }
    config_flush_if_dirty();
    ll_disp_set_indicator(0, -1);
    drainKeyFifo();

    int ret = st->exit_code;
    free(st->natural);
    if (st->parked) {
        free(st->parked->undo);
        free(st->parked);
    }
    st->~CalcState();
    free(st);
    calcPrettyReleaseCache();
    return ret;
}

extern "C" int RunNativeCalc(UI_Display *disp) { return runCalcView(disp,false); }
extern "C" int RunCalcSlots(UI_Display *disp,bool matrix) {
    return runCalcView(disp,false,matrix ? KEY_4 : KEY_7);
}
extern "C" int RunCalcGraph(UI_Display *disp,unsigned key) {
    if(key!=KEY_PLOT&&key!=KEY_SYMB&&key!=KEY_NUM)return CALC_EXIT_HOME;
    return runCalcView(disp,false,key);
}
extern "C" int RunStudyTool(UI_Display *disp,unsigned shortcut) { return runCalcView(disp,true,shortcut); }
extern "C" int RunDataFileImport(UI_Display *disp,const char *path) { return runCalcView(disp,true,KEY_4,path); }
static __attribute__((noinline,section(".ui_cold_text")))
int runSheetPlotLoop(UI_Display *disp,CalcState *st,const SheetPlotReq &req) {
    // This state is private to the preview; there is nothing global to restore.
    for(int i=0;i<CALC_PLOT_SLOTS;++i){st->plot_expr[i][0]=0;st->plot_enabled[i]=false;invalidatePlotSlot(st,i);}
    copyStrSafe(st->plot_expr[0],sizeof(st->plot_expr[0]),req.expr);
    st->plot_enabled[0]=true;
    st->plot_compile_queue=0;
    if(st->mixed){st->mixed->paramSlot=-1;st->mixed->local[0].enabled=false;}
    st->deg_mode=req.deg;
    st->plot_x_min=(std::isfinite(req.lo)&&std::isfinite(req.hi)&&req.hi>req.lo)?req.lo:PLOT_DEFAULT_XMIN;
    st->plot_x_max=(std::isfinite(req.lo)&&std::isfinite(req.hi)&&req.hi>req.lo)?req.hi:PLOT_DEFAULT_XMAX;
    st->plot_y_fitted=false;st->plot_autofit_pending=true;st->plot_autocenter_pending=false;
    st->mode=MODE_PLOT;st->popup=POPUP_NONE;
    st->plot_trace_fn=0;st->plot_trace_mode=true;st->plot_editing_fx=false;
    st->shift=st->alpha=0;
    invalidatePlotSlot(st,0);
    resamplePlot(st);
    st->dirty_mask=CALC_DIRTY_FULL;
    renderScreen(disp,st);
    int exitCode=0;
    key_hold::Hold hold;
    for(;;){
        SystemUICheckSuspendPoint();
        pollEngineResults(st);
        uint32_t ev;
        bool needDraw=UIForceRefresh;UIForceRefresh=false;
        if(needDraw)hold.clear();
        while((ev=ll_vm_pop_key())!=~0U){
            unsigned k=ev&0xffffU;
            if(!(ev>>16)){hold.release(k);continue;}
            SystemNotifyUserActivity();
            hold.clear();
            if(st->plot_motion||st->mixed_motion)finishViewport(st);
            if(k==KEY_SHIFT){st->shift=!st->shift;needDraw=true;continue;}
            const bool sh=st->shift!=0;
            if(sh&&k==KEY_ON){exitCode=1;goto done;}
            if(k==KEY_F6||k==KEY_ON||k==KEY_APPS||k==KEY_HOME){goto done;}
            const CalcPopup popup=st->popup;
            handlePlotKey(st,k,false);
            st->shift=0;needDraw=true;
            if(st->popup==popup&&repeatableKey(st,k,sh))hold.arm(k,sh);
        }
        const unsigned repeat=hold.poll(false);
        if(repeat!=key_hold::None) {
            SystemNotifyUserActivity();
            const CalcPopup popup=st->popup;
            handlePlotKey(st,repeat,true);
            if(st->popup!=popup)hold.clear();
            needDraw=true;
        }
        if(hold.key==key_hold::None&&(st->plot_motion||st->mixed_motion))finishViewport(st);
        if(needDraw||st->dirty_mask)renderScreen(disp,st);
        if(SystemCheckAutoPowerOff()){exitCode=1;goto done;}
        vTaskDelay(pdMS_TO_TICKS(10));
    }
done:
    if (req.outParamA) *req.outParamA = req.paramA;
    if (req.outTraceX) *req.outTraceX = std::isfinite(st->measured_x) ? st->measured_x : 0.5 * (st->plot_x_min + st->plot_x_max);
    if (req.outTraceY) *req.outTraceY = std::isfinite(st->measured_y) ? st->measured_y : NAN;
    if(st->engine.isBusy())st->engine.abortCurrent();
    return exitCode;
}
__attribute__((noinline,section(".ui_cold_text")))
int sheet::openPlotPreviewEx(UI_Display *disp,const PlotPreviewReq &preq,
                             double &outParamA,double &outTraceX,double &outTraceY) {
    outParamA=preq.paramA;outTraceX=outTraceY=NAN;
    if(!disp||!disp->hasBuffer()||!preq.expr||!*preq.expr||strlen(preq.expr)>=CALC_EXPR_MAX)return -1;
    SheetPlotReq req{preq.expr,preq.degMode,preq.lo,preq.hi,preq.hasParamA,preq.paramA,
                     preq.scatter,preq.scatterRows,preq.excluded,&outParamA,&outTraceX,&outTraceY};
    g_sheetPlot=&req;
    const int ret=runCalcView(disp,false,0);
    g_sheetPlot=nullptr;
    return ret;
}
__attribute__((noinline,section(".ui_cold_text")))
int sheet::openPlotPreview(UI_Display *disp,const char *expr,bool degMode,double lo,double hi) {
    PlotPreviewReq preq{expr,degMode,lo,hi,false,NAN,nullptr,0,nullptr};
    double pa=NAN,tx=NAN,ty=NAN;
    return openPlotPreviewEx(disp,preq,pa,tx,ty);
}
