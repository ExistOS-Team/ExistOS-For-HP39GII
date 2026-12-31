// Worksheet actions presented by a shared menu. Does not edit active cells.
#include "CalcInternal.h"
#include "CalcWorkbookRoutes.h"
#include "CalcLabArchive.h"
#include "CalcLabCsv.h"
#include "CalcSpectrumApp.h"
#include "CalcLabBookPaint.h"
namespace calc_internal {
static void exchangeCsv(CalcState *st,lab_book::Book &b,unsigned slot){
    using S=lab_csv::Status;const bool writing=b.page==24;
    auto r=lab_csv::exchange(b,slot,writing,[](){return ll_vm_is_key_down(KEY_ON)!=0;});
    const char *msg=nullptr;
    switch(r.status){
    case S::OK:
        snprintf(st->scratch,sizeof(st->scratch),writing?UI_TR("Exported DATA%u.CSV","已导出 DATA%u.CSV"):UI_TR("Read DATA%u.CSV; unsaved","已导入 DATA%u.CSV，未保存"),unsigned((slot+1)%10));b.page=0;msg=st->scratch;break;
    case S::NoFile:msg=UI_TR("CSV not found","未找到 CSV 文件");break;
    case S::Exists:msg=UI_TR("CSV or TMP exists; pick another","CSV 或 TMP 已存在，请换槽");break;
    case S::Io:msg=UI_TR("File I/O not confirmed","读写未确认");break;
    case S::Format:
        if(r.col)snprintf(st->scratch,sizeof(st->scratch),UI_TR("CSV: check row %u col %u","CSV：检查第%u行 第%u列"),r.row,r.col);
        else if(r.row)snprintf(st->scratch,sizeof(st->scratch),UI_TR("CSV: check row %u","CSV：检查第%u行"),r.row);
        else {msg=UI_TR("CSV: invalid number","CSV：数值无效");break;}
        msg=st->scratch;break;
    case S::Full:msg=UI_TR("CSV too large (256 x 4)","CSV 过大，最多 256 x 4");break;
    case S::Memory:msg=UI_TR("Not enough RAM","内存不足");break;
    case S::Protected:msg=writing?UI_TR("Table protected; finish edit first","表受保护，请先结束编辑"):
                                    UI_TR("Need a clean empty table to read","导入需要已保存的空表");break;
    case S::Empty:msg=UI_TR("No data rows","没有数据行");break;
    case S::Stopped:msg=UI_TR("Cancelled; table kept","已取消，保留数据");break;
    }
    setToast(st,msg);
}

static bool saveBookToStorage(CalcState *st, lab_book::Book &b) {
    using Save = lab_archive::SaveStatus;
    const auto result = (!b.commit() || st->engine.isBusy() || b.loadBlocked) ? Save::Protected : lab_archive::save(b);
    if (result == Save::Confirmed) { b.changed = false; b.originTagLost = false; setToast(st, UI_TR("Data saved","数据已保存")); return true; }
    if (result == Save::ModelUnconfirmed) { b.changed = true; setToast(st, UI_TR("Cells saved; model unconfirmed","数据已存，模型未确认")); }
    else if (result == Save::ModelConflict) { b.changed = true; setToast(st, UI_TR("Cells saved; model unsaved: labmodel.dat","数据已存，模型未存 labmodel.dat")); }
    else if (result == Save::FitConflict) { b.changed = true; setToast(st, UI_TR("Fit file protected; fit unsaved","排除文件受保护，排除未保存")); }
    else if (result == Save::FitUnconfirmed) { b.changed = true; setToast(st, UI_TR("Fit save not confirmed","排除未确认保存")); }
    else if (result == Save::FitUnavailable) { setToast(st, UI_TR("Fit unreadable; see F4,5","排除读取失败，见 F4、5")); }
    else if (result == Save::Unconfirmed) { b.changed = true; setToast(st, UI_TR("Save unconfirmed; RAM kept","保存未确认，数据保留")); }
    else setToast(st, UI_TR("Save blocked; data kept","不可保存，保留数据"));
    return false;
}

void openBookComparison(CalcState *st,lab_book::Book &b){
    if(b.compareModels([](){return ll_vm_is_key_down(KEY_ON)!=0;})){b.menuSel=b.model;b.page=18;}
    else setToast(st,UI_TR("Compare stopped or data invalid","已停止或数据无效"));
}
void workbookMenuKey(CalcState *st,uint32_t key){
    auto &b=*st->book;auto &ed=st->grid;
    if (b.page == 10 && key == KEY_F2) {
        openBookComparison(st,b);
        return;
    }
    if (b.page == 3) {
        if (key == KEY_F1) { if (b.row < b.n) { b.page = 0; b.drop = true; ed.decisionGate = 0; } return; }
        if (key == KEY_F3) { bool ok = b.copyColumn(st->clipboard, b.col); setToast(st, ok ? UI_TR("Copied column","已复制本列") : UI_TR("Incomplete or too long","空值或过长")); return; }
        if (key == KEY_F4) { if (b.undoFormula()) setToast(st, UI_TR("Column restored","已恢复原列")); return; }
        if (key == KEY_VARS) { b.page = 0; openGrid(st, false, GridRole::ImportFromList, ed.returnTarget); return; }
        if (key == KEY_NUM) { b.page = 0; openGrid(st, false, GridRole::ExportToList, ed.returnTarget); return; }
    }
    if (b.page == 18 && key == KEY_F4) {
        if (b.studyState && b.studyState->compareReady && b.studyState->fits[b.menuSel].valid) {
            b.selectModel(b.menuSel); b.analysis = b.fit(); b.page = 19; b.resultSel = 0;
        } else setToast(st, UI_TR("Need valid fit","需要有效拟合"));
        return;
    }
    if (b.page == 18 && key == KEY_F3) {
        if (b.studyState && b.studyState->compareReady && b.studyState->fits[b.menuSel].valid) {
            b.selectModel(b.menuSel); b.analysis = b.fit();
            if (plotBook(st)) b.page = 0;
        } else setToast(st, UI_TR("Need valid fit","需要有效拟合"));
        return;
    }
    const auto src = lab_book::menuForPage(b);
    const auto r = datum::StandardMenu::handleKey(src, b.menuSel, key);
    if (r.action == datum::MenuAction::Moved || r.action == datum::MenuAction::PageChanged) {
        b.menuSel = uint8_t(r.index);
        return;
    }
    if (r.action == datum::MenuAction::Cancelled) {
        if (b.page == 23 || b.page == 24) { b.menuSel=b.page==23?5:6; b.page=21; }
        else if (b.page == 16) { b.page = 3; b.menuSel = 6; }
        else if (b.page == 22) { b.page = 3; b.menuSel = 8; }
        else if (b.page == 10 || b.page == 18) b.page = 1;
        else b.page = 0;
        return;
    }
    if (r.action == datum::MenuAction::Activated) {
        const unsigned sel = r.index;
        b.menuSel = uint8_t(sel);
        if (b.page == 3) {
            if (sel == 0 || sel == 1) { b.setAxisFromColumn(sel == 0); b.page = 0; }
            else if (sel == 2) { if (!b.startFormula()) setToast(st, UI_TR("Need data or RAM","需要数据或内存")); }
            else if (sel == 3) { b.page = 0; if (!b.startRepeat()) setToast(st, UI_TR("Need X and free row","需要X和空行")); }
            else if (sel == 4 || sel == 5) { b.page = 0; openGrid(st, false, sel == 4 ? GridRole::ImportFromList : GridRole::ExportToList, ed.returnTarget); }
            else if (sel == 6) { if (b.n > 1) { b.page = 16; b.menuSel = 0; } else setToast(st, UI_TR("Need two rows","至少需要两行")); }
            else if (sel == 7) { if (b.n) { b.page = 15; ed.decisionGate = 0; } else setToast(st, UI_TR("Column is empty","当前列为空")); }
            else if (sel == 8) { if (!b.startColumn(true)) setToast(st, UI_TR("Need data or RAM","需要数据或内存")); else b.page = 22; }
        } else if (b.page == 20) {
            if (sel == 0) { b.page = 0; if (!b.insertRow()) setToast(st, UI_TR("Table full or locked","表已满或未提交")); else setToast(st, UI_TR("Row inserted","已插入空行")); }
            else if (sel == 1) { b.page = 0; if (b.row < b.n) { b.drop = true; ed.decisionGate = 0; } }
            else if (sel == 2) { b.page = 0; if (!b.startRepeat()) setToast(st, UI_TR("Need X and free row","需要X和空行")); }
            else if (sel == 3) { b.page = 0; b.focus(0, b.col); }
            else if (sel == 4) { b.page = 0; b.focus(b.n < lab_book::rows ? b.n : lab_book::rows - 1, b.col); }
        } else if (b.page == 21) {
            if(sel==5||sel==6){b.page=uint8_t(23+sel-5);b.menuSel=0;}
            else if (sel == 0) { b.page = 0; saveBookToStorage(st, b); }
            else if (sel == 1 || sel == 2) { b.page = 0; openGrid(st, false, sel == 1 ? GridRole::ImportFromList : GridRole::ExportToList, ed.returnTarget); }
            else if (sel == 3) { b.page = 0; bool ok = b.copyColumn(st->clipboard, b.col); setToast(st, ok ? UI_TR("Copied column","已复制本列") : UI_TR("Incomplete or too long","空值或过长")); }
            else if (sel == 4) {
                b.page=0;
                if(b.restoreAllPoints())setToast(st,UI_TR("All points included; not saved","已纳入全部点，未保存"));
                else setToast(st,UI_TR("No excluded points","当前无排除点"));
            }
        } else if(b.page==23||b.page==24){exchangeCsv(st,b,sel);
        } else if (b.page == 13) {
            if (sel == 0) { if (plotBook(st)) b.page = 0; }
            else if (sel <= 2) plotBookDistribution(st, sel == 2, b.col);
            else if(sel==4)openSpectrum(st);
            else { b.analysis = b.fit(); if (b.chooseResidual()) { b.residParent = 13; b.page = 14; } else setToast(st, UI_TR("Need valid fit","需要有效拟合")); }
        } else if (b.page == 16) {
            if (b.sortColumn(sel == 0)) { b.page = 0; setToast(st, UI_TR("Rows sorted together","整行排序完成")); }
            else setToast(st, UI_TR("Sort blocked; data kept","排序失败，数据保留"));
        } else if (b.page == 22) {
            if (b.columnState) { b.columnState->method = uint8_t(sel + 1); b.columnState->field = 0; b.columnState->failed = 0; }
            b.page = 17;
        } else if (b.page == 10 || b.page == 18) {
            if (b.page == 18 && (!b.studyState || !b.studyState->compareReady || !b.studyState->fits[sel].valid)) {
                setToast(st, UI_TR("Need valid fit","需要有效拟合"));
                return;
            }
            b.selectModel(sel); b.analysis = b.fit(); b.page = 1; b.activeTab = 2; b.choice = 0; b.resultSel = 0;
        }
    }
    return;
}
} // namespace calc_internal
