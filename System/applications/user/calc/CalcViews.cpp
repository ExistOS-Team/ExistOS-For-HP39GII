// Actual VIEWS eligibility is shared by drawing and dispatch. Never bring up
// a sibling view while an editor, a worker, or a destructive decision owns it.
#include "CalcInternal.h"
namespace calc_internal {

bool calcDraftHeader(const CalcState *s) {
    return s->mode==MODE_CALC && s->popup==POPUP_NONE && s->hist_focus<0 &&
           !s->home_wait && !s->rootRequest && s->engine.isReady() &&
           (!s->natural || s->natural->deleteStart<0) && !(s->toolPlot && s->toolPlot->active);
}
__attribute__((noinline, used))
bool calcDraftViews(const CalcState *s) {
    // Worker keeps ownership of its input; its A/B label need not disappear.
    return calcDraftHeader(s) && !s->eval_pending && !s->engine.isBusy();
}
bool workbookViewTabs(const CalcState *s) {
    if(s->popup!=POPUP_LIST || s->grid.role!=GridRole::Workbook || !s->book ||
       s->grid.dataModal!=DataSubModal::None || s->grid.pending || s->grid.confirm ||
       s->grid.inputError || s->grid.ops.active || (s->grid.decisionGate & ~GRID_RETURNING) || s->book->drop ||
       s->book->offerY || s->book->editingCell) return false;
    const auto p=s->book->page;
    return p==0 || p==12 || p==1;
}
bool calcHelpAvailable(const CalcState *s) {
    if(s->home_wait || s->rootRequest || s->var_gate || s->eval_pending ||
       s->engine.isBusy() || (s->mixed && s->mixed->form.validating)) return false;
    if(s->popup==POPUP_CONFIRM || s->popup==POPUP_PURGE)return false;
    if(gridPopup(s->popup))
        return !s->grid.pending && !s->grid.confirm && !s->grid.inputError &&
               !s->grid.historyStage && !s->grid.decisionGate && !bookDecisionPending(s);
    if(s->popup==POPUP_DESK && s->desk.page==study::Solver && s->desk.sheet.importingLines() && s->desk.sheet.cursor==2) return false;
    if(s->popup==POPUP_DESK && s->desk.pickerOpen() &&
       s->desk.picker.menu==study::RefMenu::WidthConfirm) return false;
    if(s->popup==POPUP_MIXED && s->mixed && (s->mixed->deleting || s->mixed->form.confirm))return false;
    return true;
}

void swapCalcDrafts(CalcState *st) {
    if (st->eval_pending || st->engine.isBusy() || !st->engine.isReady()) {
        setToast(st,UI_TR("Wait for calculation","请等待计算"));
        return;
    }
    // Prepare all storage before touching the active draft or its undo.
    ParkedDraft *p=st->parked;
    if (!p) {
        void *memory=malloc(sizeof(ParkedDraft));
        if (memory) p=new (memory) ParkedDraft{};
    }
    NaturalSession *n=st->natural;
    if (p && n && n->armed && !p->undo)
        p->undo=static_cast<CalcEditor*>(malloc(sizeof(CalcEditor)));
    if (!p || (n && n->armed && !p->undo)) {
        if (p!=st->parked) free(p);
        setToast(st,UI_TR("No RAM for another draft","内存不足，草稿保留"));
        return;
    }
    st->parked=p;
    std::swap(st->editor,p->editor);
    const int oldAlpha=st->alpha;
    st->alpha=p->alpha;
    p->alpha=oldAlpha;
    p->activeB=!p->activeB;
    if (n) {
        if (n->armed && p->armed) std::swap(n->undo,*p->undo);
        else if (n->armed) *p->undo=n->undo;
        else if (p->armed) n->undo=*p->undo;
        std::swap(n->armed,p->armed);
        std::swap(n->expanded,p->expanded);
        std::swap(n->menu,p->menu);
        n->cursor=n->anchor=-1;
        n->hint[0]=0;
    } else {
        // A deliberate mode change can retire display-specific undo;
        // authoritative ASCII, caret and Wrap never depend on the mode.
        p->armed=p->expanded=p->menu=false;
    }
    if (!p->armed) { free(p->undo); p->undo=nullptr; }
    st->hist_focus=-1;
    st->hist_hscroll=0;
    st->editor.changed_from=0;
    st->toast_until_ms=0;
    resetCursorBlink(st);
    refreshIndicators(st,false);
    st->dirty_mask=CALC_DIRTY_FULL;
}

} // namespace calc_internal
