#include "CalcInternal.h"
#include "CalcWorkbookRoutes.h"
#include "CalcSpectrumApp.h"
#include "CalcLabBookPaint.h"

namespace calc_internal {
// Matrix/list/book editing and archive transfer entry. No duplicated numeric/storage kernel.
// Snapshot only geometry and the two changing labels. One unpainted key,
// a shift, a toast, a different view or a scroll invalidates damage reuse.
struct BookCellDamage {
    unsigned focus,n;bool eligible,unsaved,wasEdit;
    BookCellDamage(const CalcState *st,const lab_book::Book &b):focus(b.row*lab_book::cols+b.col),n(b.n),
        eligible(!st->dirty_mask&&!st->toast_until_ms&&!st->shift&&!st->alpha&&!b.page&&!b.tabFocused&&!b.offerY&&!lab_book::cellRibbon(b)),
        unsaved(b.changed||b.dirty),wasEdit(b.editingCell){}
    void finish(CalcState *st,const lab_book::Book &b)const{
        if(!eligible||st->toast_until_ms||b.page||b.tabFocused||b.offerY||lab_book::cellRibbon(b)||n>b.n||b.n-n>1)return;
        const unsigned previous=focus/lab_book::cols,start=previous>=6?previous-5:0;
        if(start!=(b.row>=6?unsigned(b.row)-5:0))return;
        st->old_focus=uint16_t(focus);st->old_scroll=n;
        st->dirty_mask=CALC_DIRTY_POPUP;
        if(wasEdit!=b.editingCell)st->dirty_mask|=CALC_DIRTY_TOP|CALC_DIRTY_SOFT;
        if(b.editingCell && (n!=b.n||unsaved!=(b.changed||b.dirty)))st->dirty_mask|=CALC_DIRTY_TOP;
    }
};

static bool switchDataTab(CalcState *st, int dir) {
    auto &b = *st->book;
    if (b.editingCell) {
        if (!b.commit()) { setToast(st, UI_TR("Check number","请检查数值")); return false; }
        b.editingCell = false;
    } else if (b.dirty) {
        if (!b.commit()) { setToast(st, UI_TR("Check number","请检查数值")); return false; }
    }
    const unsigned cur = b.page == 12 ? 1U : b.page == 1 ? 2U : 0U;
    const unsigned next = datum::DatumTabs::step(cur, 3, dir);
    b.activeTab = uint8_t(next);
    if (next == 0) b.page = 0;
    else if (next == 1) { b.page = 12; b.resultSel = b.savedStatsSel < 9 ? b.savedStatsSel : 1; }
    else { b.analysis = b.fit(); b.page = 1; b.choice = 0; b.resultSel = 0; }
    return true;
}

void leaveBook(CalcState *st, GridEditor &ed, lab_book::Book &b) {
    if (b.repeating()) { if (b.commit()) b.leaveRepeat(); return; }
    if (!b.commit()) { setToast(st, UI_TR("Check number","请检查数值")); return; }
    b.editingCell = false;
    b.tabFocused = false;
    const auto target = ed.returnTarget;
    if (target == DataReturnTarget::Plot || target == DataReturnTarget::Symb) {
        if (graphBack(st)) return;
        if (target == DataReturnTarget::Symb) { closePopup(st); st->mode = MODE_SYMB; openMixed(st); }
        else reopenDataGraph(st);
        return;
    }
    if (target == DataReturnTarget::Desktop) { finishCalcExit(st, CALC_EXIT_HOME); return; }
    closePopup(st);
}


// A cell edit is a transaction: F5 commits, F6 restores the previous value.
__attribute__((noinline)) static void cellEditKey(CalcState *st,lab_book::Book &b,uint32_t key,const BookCellDamage &damage){
    const bool back=key==KEY_F6;
    if (back) {
        const unsigned r=b.repeatRow;b.focus(b.row,b.col);b.editingCell=false;
        if(r<b.n)b.repeatRow=r;
        damage.finish(st,b);return;
    }
    if (key == KEY_F1) { study::decimal(b.raw, b.fresh, KEY_NEGATIVE); b.dirty = true; damage.finish(st,b); return; }
    if (key == KEY_F2) {
        const auto e = study::decimal(b.raw, b.fresh, KEY_XY);
        if (e == study::Error::None) { b.dirty = true; damage.finish(st,b); }
        else setToast(st, UI_TR("Invalid exponent","指数输入无效"));
        return;
    }
    if (key == KEY_F3) { b.raw[0] = 0; b.fresh = true; b.dirty = true; if (!b.commit()) setToast(st, UI_TR("No memory","内存不足")); b.editingCell = false; damage.finish(st,b); return; }
    if (key == KEY_F4) { b.raw[0] = 0; b.fresh = true; b.dirty = true; damage.finish(st,b); return; }
    if (key == KEY_F5 || key == KEY_ENTER) {
        if (!b.commit()) { setToast(st, UI_TR("Check number or memory","检查数值或内存")); return; }
        b.editingCell = false;
        if (b.repeating()) {
            if (b.row >= b.n || !std::isfinite(b.value(b.row, b.ycol))) { setToast(st, UI_TR("Enter Y","请输入Y")); return; }
            b.advanceRepeat();
            return;
        }
        if (key == KEY_ENTER) {
            auto r = unsigned(b.row), c = unsigned(b.col);
            if (c == b.xcol) c = b.ycol;
            else if (c == b.ycol && r < lab_book::rows - 1) { c = b.xcol; ++r; }
            else if (r < lab_book::rows - 1) ++r;
            b.focus(r, c);
        }
        damage.finish(st,b);return;
    }
    if (key == KEY_UP || key == KEY_DOWN || key == KEY_LEFT || key == KEY_RIGHT) {
        if (!b.commit()) { setToast(st, UI_TR("Check number or memory","检查数值或内存")); return; }
        b.editingCell = false;
        auto r = unsigned(b.row), c = unsigned(b.col);
        if (key == KEY_UP) { if (r) --r; }
        else if (key == KEY_DOWN) { if (r < lab_book::rows - 1) ++r; }
        else c = (c + (key == KEY_LEFT ? 3 : 1)) % 4;
        b.focus(r, c);
        damage.finish(st,b);return;
    }
    if (key == KEY_BACKSPACE) {
        size_t n = strlen(b.raw);
        if (st->shift) { b.raw[0] = 0; st->shift = 0; }
        else if (n) b.raw[n - 1] = 0;
        b.fresh = false; b.dirty = true; damage.finish(st,b); return;
    }
    if (study::numericEditKey(key) && !b.atEnd) {
        auto e = study::decimal(b.raw, b.fresh, key);
        if (e == study::Error::None) { b.dirty = true; damage.finish(st,b); }
        else setToast(st, UI_TR("Invalid or full field","输入无效或已满"));
    }
    return;
}

// Only dispatched for a live workbook after the common pending/history gates.
void workbookKey(CalcState *st, uint32_t key) {
    auto &ed=st->grid;
    if(ed.dataModal==DataSubModal::Calibration){calibrationKey(st,key);return;}
    if(ed.dataModal==DataSubModal::RepFit){repFitKey(st,key);return;}
    auto &b=*st->book;const BookCellDamage damage(st,b);st->dirty_mask=CALC_DIRTY_FULL;st->toast_until_ms=0;
    if(b.page==25||b.page==26){spectrumKey(st,key);return;}
    const bool back=key==KEY_F6;

    // Top-bar segmented VIEWS capsule navigation on Table (0), Stats (12), Fit (1).
    if (lab_book::isTopTabPage(b)) {
        if (!b.editingCell && key == KEY_VIEWS) {
            const int dir = 1;
            st->shift = 0;
            b.tabFocused = false;
            switchDataTab(st, dir);
            return;
        }
        if (b.tabFocused) {
            if (key == KEY_LEFT || key == KEY_RIGHT) {
                switchDataTab(st, key == KEY_LEFT ? -1 : 1);
                return;
            }
            if (key == KEY_DOWN || key == KEY_ENTER || key == KEY_F5) {
                b.tabFocused = false;
                return;
            }
            if (back || key == KEY_ON) {
                b.tabFocused = false;
                if (back) leaveBook(st, ed, b);
                return;
            }
            return;
        }
    }

    // StandardMenu already treats ON and Back equally, including correct
    // return to the parent slot (e.g. CSV import -> File -> Table). Do not
    // swallow ON before it reaches that menu. Actual editors retain Clear.
    if(key==KEY_ON&&!lab_book::isDatumMenuPage(b.page)){
        if(b.page==8&&b.columnState){b.columnState->formula[0]=0;b.columnState->failed=0;return;}
        if(b.page==4){b.raw[0]=0;b.fresh=true;return;}
        if(b.page==17){b.columnState->failed=0;return;}
        if(!b.page){
            if(b.editingCell||b.dirty){
                const unsigned r=b.repeatRow;b.focus(b.row,b.col);b.editingCell=false;
                if(r<b.n)b.repeatRow=r;
            }
            damage.finish(st,b);return;
        }
        return;
    }
    if(!b.page&&b.editingCell){cellEditKey(st,b,key,damage);return;}
    if(lab_book::isDatumMenuPage(b.page)){workbookMenuKey(st,key);return;}
    switch(b.page){case 8:case 12:case 17:case 4:case 1:case 19:case 5:case 14:case 2:
        workbookStudyKey(st,key);return;}
    // Tab 1: Data Table — stable non-morphing nav softkeys:
    //   F1 列操作 | F2 行操作 | F3 绘图 | F4 文件 | F5 编辑 | F6 返回
    if(back){leaveBook(st,ed,b);return;}
    if(st->shift&&key==KEY_F1){if(b.repeating()){if(b.commit())b.leaveRepeat();}else b.startRepeat();return;}
    if(st->shift&&key==KEY_F2){openBookColumn(st,true);return;}
    if(st->shift&&key==KEY_F3){if(b.commit()){b.analysis=b.fit();b.page=1;b.activeTab=2;b.choice=0;b.resultSel=0;}return;}
    if(key==KEY_F1){if(b.commit()){b.page=3;b.menuSel=0;}return;}
    if(key==KEY_F2){if(b.commit()){b.page=20;b.menuSel=0;}return;}
    if(key==KEY_F3){if(b.commit()){b.page=13;b.menuSel=0;}return;}
    if(key==KEY_F4){if(b.commit()){b.page=21;b.menuSel=0;}return;}
    if(key==KEY_F5){
        if(b.repeating()){
            if(!b.commit()||b.row>=b.n||!std::isfinite(b.value(b.row,b.ycol))){setToast(st,UI_TR("Enter Y reading","请输入Y"));return;}
            b.leaveRepeat();return;
        }
        if(!b.atEnd){b.editingCell=true;b.fresh=true;}
        return;
    }
    if(key==KEY_PLOT){if(b.commit())plotBook(st);return;}
    if(key==KEY_VARS){if(b.commit())openGrid(st,false,GridRole::ImportFromList,ed.returnTarget);return;}
    if(key==KEY_UP && b.row == 0 && !b.repeating()){b.tabFocused=true;return;}
    if(key==KEY_ENTER||key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT){
        if(!b.commit()){setToast(st,UI_TR("Check number or memory","检查数值或内存"));return;}
        if(key==KEY_ENTER&&b.repeating()){if(b.row>=b.n||!std::isfinite(b.value(b.row,b.ycol))){setToast(st,UI_TR("Enter Y","请输入Y"));return;}b.advanceRepeat();return;}
        auto r=unsigned(b.row),c=unsigned(b.col);
        if(key==KEY_ENTER){if(c==b.xcol)c=b.ycol;else if(c==b.ycol&&r<lab_book::rows-1){c=b.xcol;++r;}else if(r<lab_book::rows-1)++r;}
        else if(key==KEY_UP){if(r)--r;}else if(key==KEY_DOWN){if(r<lab_book::rows-1)++r;}
        else c=(c+(key==KEY_LEFT?3:1))%4;
        b.focus(r,c);damage.finish(st,b);return;
    }
    if(key==KEY_BACKSPACE){
        size_t n=strlen(b.raw);if(st->shift){b.raw[0]=0;st->shift=0;}else if(n)b.raw[n-1]=0;
        b.fresh=false;b.dirty=true;b.editingCell=true;damage.finish(st,b);return;
    }
    if(study::numericEditKey(key)&&!b.atEnd){
        auto e=study::decimal(b.raw,b.fresh,key);
        if(e==study::Error::None){b.dirty=true;b.editingCell=true;damage.finish(st,b);}
        else setToast(st,UI_TR("Invalid or full field","输入无效或已满"));
    }return;
}

} // namespace calc_internal
