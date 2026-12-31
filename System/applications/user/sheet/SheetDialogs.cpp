#include "SheetApp.h"
#include "SheetTemplates.h"
#include "../KeyChars.h"
#include "../surface/SurfaceApp.h"
#include "../calc/CalcSession.h"
#include "../calc/CalcApp.h"
#include "../calc/CalcPyMatrix.h"
#include <stdio.h>
#include <stdlib.h>

namespace sheet {

static bool dialogStop() {
    return ll_vm_is_key_down(KEY_ON);
}

void App::ensurePyBuf() {
    if (!pyRes)
        pyRes = (PyKvResult *)calloc(1, sizeof(PyKvResult));
}

void App::ensureMatBuf() {
    if (!matBuf)
        matBuf = (InlineMatrix *)calloc(1, sizeof(InlineMatrix));
}

// A section row is always visible. Walk each preceding section only
// once, including transitions from a folded section to another section.
static int visible(const Book &b, unsigned end, int target = -1) {
    bool folded = false;
    int n = 0;
    for (unsigned i=0; i<end; ++i) {
        const auto &r = b.rule[i];
        if (r.kind() == Section) folded = r.folded();
        else if (folded) continue;
        if (n++ == target) return int(i);
    }
    return target < 0 ? n : -1;
}
unsigned App::visiblePageCount() const { return visible(*b, b->count); }
int App::visiblePageSlot(unsigned index) const {
    return index < b->count ? visible(*b, b->count, int(index)) : -1;
}
int App::visiblePagePos(int slot) const {
    return unsigned(slot) < b->count ? visible(*b, slot) : 0;
}

static Domain builtInDomain(int idx) {
    static constexpr Domain kDom[BuiltInCount] = {DomMath, DomResearch, DomResearch, DomEE, DomPlugin};
    return (idx >= 0 && idx < int(BuiltInCount)) ? kDom[idx] : DomAll;
}

bool App::isFavoritePack(int raw) const {
    if (raw < 0 || raw >= int(BuiltInCount) + files)
        return false;
    return raw < int(BuiltInCount) ? favorites.contains(raw, nullptr) :
           favorites.contains(-1, packList[raw - BuiltInCount].path);
}
int App::filteredPackCount() const {
    if (*packQuery) return files;
    int n = 0;
    for (unsigned i = 0; i < BuiltInCount; i++)
        if (packDomain == FavDomain ? isFavoritePack(int(i)) :
            (packDomain == DomAll || builtInDomain(int(i)) == packDomain))
            n++;
    for (int i = 0; i < files; i++) {
        const auto &entry = packList[i];
        if (packDomain == FavDomain ? isFavoritePack(int(BuiltInCount) + i) :
            (entry.origin != MissingPackOrigin && (packDomain == DomAll ||
             entry.domain == packDomain || (packDomain == DomPlugin && entry.origin == 2))))
            n++;
    }
    return n;
}

int App::filteredPackAt(int visIdx) const {
    if (*packQuery) return visIdx>=0 && visIdx<files ? int(BuiltInCount)+visIdx : -1;
    int n = 0;
    static constexpr uint8_t order[BuiltInCount] = {0, 1, 2, 3, 4};
    for (unsigned pos = 0; pos < BuiltInCount; pos++) {
        unsigned i = order[pos];
        if (packDomain == FavDomain ? isFavoritePack(int(i)) :
            (packDomain == DomAll || builtInDomain(int(i)) == packDomain)) {
            if (n == visIdx)
                return int(i);
            n++;
        }
    }
    for (int i = 0; i < files; i++) {
        const auto &entry = packList[i];
        if (packDomain == FavDomain ? isFavoritePack(int(BuiltInCount) + i) :
            (entry.origin != MissingPackOrigin && (packDomain == DomAll ||
             entry.domain == packDomain || (packDomain == DomPlugin && entry.origin == 2)))) {
            if (n == visIdx)
                return int(BuiltInCount) + i;
            n++;
        }
    }
    return -1;
}

void App::computeSweepCurve() {
    sweepIdx = 8;
    for (int i = 0; i < 17; i++)
        sweepCurve[i] = NAN;
    int outSlot = output();
    if (in < 0 || in >= b->count || outSlot < 0 || b->rule[in].kind() != Param || p.external[outSlot])
        return;
    double savedVal = b->rule[in].value;
    double cur = test;
    for (int i = 0; i < 17; i++) {
        int off = i - 8;
        double xv = cur;
        if (off < 0)
            for (int s = 0; s < -off; s++)
                xv = snapStep(xv, -1, b->rule[in].step, StepMode(b->rule[in].stepMode));
        else if (off > 0)
            for (int s = 0; s < off; s++)
                xv = snapStep(xv, 1, b->rule[in].step, StepMode(b->rule[in].stepMode));
        xv = clampParam(*b, unsigned(in), xv);
        b->rule[in].value = xv;
        p.update(*b, b->cursor.row);
        sweepCurve[i] = p.values[outSlot].usable() ? p.values[outSlot].n : NAN;
    }
    b->rule[in].value = savedVal;
    p.update(*b, b->cursor.row);
}

void App::saveNewCase() {
    uint8_t watch[MaxCaseWatch] = {255, 255, 255, 255};
    unsigned wc = 0;
    for (unsigned i = 0; i < b->count && wc < MaxCaseWatch; i++) {
        auto k = b->rule[i].kind();
        if (k == Calc || k == Strip)
            watch[wc++] = uint8_t(i);
    }
    if (b->cursor.pin && wc < MaxCaseWatch) {
        bool seen = false;
        for (unsigned j = 0; j < wc; j++)
            if (watch[j] == b->cursor.pin - 1)
                seen = true;
        if (!seen)
            watch[wc++] = uint8_t(b->cursor.pin - 1);
    }
    if (b->caseCount() >= MaxCases) {
        problem(UI_TR("Cases full (8 max)", "方案已满（最多 8 组）"));
        return;
    }
    char cname[16];
    for (unsigned serial = 1; serial <= MaxCases; serial++) {
        snprintf(cname, sizeof cname, "C%u", serial);
        bool used = false;
        for (unsigned j = 0; j < b->caseCount(); j++)
            if (!strcmp(b->caseTable->items[j].name, cname)) used = true;
        if (!used) break;
    }
    if (captureCase(*b, p, cname, watch, wc, b->cursor.row)) {
        const uint32_t prev = b->revision++;
        for (unsigned j = 0; j < b->caseCount(); ++j)
            if (b->caseTable->items[j].revision == prev)
                b->caseTable->items[j].revision = b->revision;
        b->edited = 1;
        dirty = true;
        say(cname);
    } else
        problem(UI_TR("Cases full (8 max)", "方案已满（最多 8 组）"));
}

void App::openAddSub(int groupIdx) {
    // 2x5 Insert menu groups:
    // 0:Param  1:Fn  2:Calc  3:Assert  4:Sec/Note  5:Check  6:Col/Mat  7:Plot/Solv  8:Fit/Prob/CAS  9:Circ/FFT/Py
    switch (groupIdx) {
    case 0:
        startEdit(true, Param);
        return;
    case 1:
        startEdit(true, Fn);
        return;
    case 2:
        startEdit(true, Calc);
        return;
    case 3:
        startEdit(true, Assert);
        return;
    case 5:
        startEdit(true, Check);
        return;
    case 4:
    case 6:
    case 7:
    case 8:
    case 9:
        subMenuKind = groupIdx;
        addSubChoice = 0;
        mode = AddSub;
        return;
    default:
        return;
    }
}

void App::handleAddSub(unsigned k, int digit) {
    int count = (subMenuKind==4||subMenuKind==6)?2:(subMenuKind==8||subMenuKind==9)?4:3;
    int dy = (k == KEY_DOWN) - (k == KEY_UP);
    if (dy) {
        addSubChoice = (addSubChoice + dy + count) % count;
        return;
    }
    if (digit >= 1 && digit <= count)
        addSubChoice = digit - 1;
    else if (k != KEY_ENTER && k != KEY_F5)
        return;

    int choice = addSubChoice;
    auto insertStrip = [&](const char *nm, const char *ex) {
        Rule r{};
        r.setKind(Strip);
        copy(r.name, nm);
        auto exists=[&](){if(b->find(r.name)>=0)return true;for(unsigned i=0;i<b->width;i++)if(!strcmp(b->column[i],r.name))return true;return false;};
        for (unsigned suffix=2;exists();suffix++) snprintf(r.name,sizeof r.name,"%.8s%u",nm,suffix);
        if(!copy(r.expr, ex)){problem(UI_TR("Tool binding too long", "工具绑定过长"));return;}
        StripSpec spec{};if(!parseStrip(r.expr,spec)){problem(UI_TR("Invalid tool binding", "工具绑定格式错误"));return;}
        r.value=NAN;
        unsigned at = b->count;
        if (!b->addRule(at, r)) {
            problem(UI_TR("Page full (64 max)", "已达 64 行上限"));
            return;
        }
        p.compile(*b);
        b->cursor.focus = uint8_t(at);
        dirty = true;
        cancel();
    };

    switch (subMenuKind) {
    case 4: // Section / Note
        startEdit(true, choice == 0 ? Section : Note);
        return;
    case 6: // Column / Matrix
        if (choice == 0) {
            startEdit(true, Column);
            return;
        }
        {
            int matIdx = b->allocMatrix(2, 2, 1);
            if (matIdx < 0) {
                problem(UI_TR("Matrix pool full", "矩阵槽已满（最多 4）"));
                return;
            }
            Rule r{};
            r.setKind(Matrix);
            r.aux = uint8_t(matIdx);
            snprintf(r.name, sizeof r.name, "M%d", matIdx + 1);
            copy(r.expr, "2x2");
            auto *m = b->matPool ? &b->matPool->items[matIdx] : nullptr;
            if (m) {
                m->values[0] = 1;
                m->values[3] = 1;
            }
            unsigned at = b->count;
            if (!b->addRule(at, r)) {
                problem(UI_TR("Page full (64 max)", "已达 64 行上限"));
                return;
            }
            p.compile(*b);
            b->cursor.focus = uint8_t(at);
            dirty = true;
            cancel();
        }
        return;
    case 7: // Plot2D / Plot3D / Solver
        if (choice == 0) {
            int fn=b->rule[b->cursor.focus].kind()==Fn?b->cursor.focus:b->first(Fn);
            if(fn<0||b->rule[fn].aux==2){problem(UI_TR("Create a 1D function first", "请先添加一元函数"));return;}
            char ex[96];
            snprintf(ex,sizeof ex,"plot2d:%s,-,[-2,2]",b->rule[fn].name);
            insertStrip("Plot", ex);
        } else if (choice == 1) {
            insertStrip("Surf", "plot3d:x^2-y^2");
        } else {
            int fn=b->rule[b->cursor.focus].kind()==Fn?b->cursor.focus:b->first(Fn);
            char ex[96];
            if(fn>=0 && b->rule[fn].aux!=2)snprintf(ex,sizeof ex,"solver:0=%s(x),x,-5,5",b->rule[fn].name);
            else snprintf(ex,sizeof ex,"solver:0=x^2-2,x,-5,5");
            insertStrip("Solve", ex);
        }
        return;
    case 8: // Fit / Prob / CAS / Uncertainty
        if (choice == 3) {
            insertUncertainty();
            return;
        }
        if (choice==0 || choice==1) {
            if(b->width<(choice==0?2u:1u)){problem(UI_TR("Need source data columns", "请先设置原始数据列"));return;}
            char ex[96];
            if(choice==0)snprintf(ex,sizeof ex,"fit:linear,%s,%s",b->column[0],b->column[1]);
            else snprintf(ex,sizeof ex,"prob:one,%s",b->column[0]);
            insertStrip(choice==0?"Fit":"Test",ex);
        } else {
            int fn = b->first(Fn);
            char ex[96];
            snprintf(ex, sizeof ex, "cas:diff,%s,x", fn >= 0 ? b->rule[fn].expr : "x^3-2*x+1");
            insertStrip("Cas", ex);
        }
        return;
    case 9: // Circuit / FFT / Py
        if (choice == 0)
            insertStrip("E24", "circuit:e24,R,C");
        else if(choice==1) {
            if(b->width<2){problem(UI_TR("Need time and signal columns", "请先设置时间与信号列"));return;}
            char ex[96];snprintf(ex,sizeof ex,"fft:%s,%s",b->column[0],b->column[1]);insertStrip("FFT",ex);
        } else if (choice == 2)
            insertStrip("Py", "py:/packs/buck_design.py");
        else
            insertStrip("Elements","periodic:table");
        return;
    }
}

void App::captureCurrentMeta() {
    auto &r = b->rule[b->cursor.focus];
    metaField = 0;
    copy(draft, r.name);
    alpha = true;
    alphaLock = true;
    mode = ParamMeta;
}

double App::caseParamValue(unsigned scenario, unsigned ordinal) const {
    if (!b->caseTable || scenario >= b->caseCount() || ordinal >= MaxCaseParams)
        return NAN;
    const auto &cs = b->caseTable->items[scenario];
    // Never use a stale rule ordinal to label a different parameter value.
    if (cs.rules != b->rules || !(cs.paramMask & (1u << ordinal)) || !isfinite(cs.params[ordinal]))
        return NAN;
    return cs.params[ordinal];
}
bool App::showCaseParam(unsigned ordinal, int visCols) const {
    if (!caseDiffOnly || visCols <= 1)
        return true;
    const double first = caseParamValue(unsigned(caseScroll), ordinal);
    if (!isfinite(first))
        return true;
    for (int j = 1; j < visCols; j++) {
        const double value = caseParamValue(unsigned(caseScroll + j), ordinal);
        if (!isfinite(value) || value != first)
            return true;
    }
    return false;
}
int App::caseInputRows(int visCols) const {
    unsigned ord = 0;
    int rows = 0;
    for (unsigned i = 0; i < b->count && ord < MaxCaseParams; i++)
        if (b->rule[i].kind() == Param) {
            if (showCaseParam(ord, visCols)) rows++;
            ord++;
        }
    return rows;
}
void App::handleCasesKey(unsigned k, int digit, int dx, int dy, bool sh) {
    int cnt = b->caseCount();
    if (k == KEY_UP && caseSel == 0 && (!caseInputs || !caseInputScroll)) {
        if(!heldNav)headerFocus = true;
        return;
    }
    if (k == KEY_F1) {
        if (b->readonly || blocked) return;
        saveNewCase();
        return;
    }
    if (k == KEY_F4 && cnt) {
        caseInputScroll = 0;
        if (sh) {
            caseInputs = !caseInputs;
            say(caseInputs ? UI_TR("Recorded inputs / n/a missing", "方案参数 · n/a 未记录") : UI_TR("Recorded outputs", "方案结果"));
        } else {
            caseDiffOnly = !caseDiffOnly;
            say(caseDiffOnly ? UI_TR("Diff rows only", "仅显示差异项") : UI_TR("All rows", "显示全部项"));
        }
        return;
    }
    if (!cnt)
        return;
    if (dx) {
        if(heldNav&&(caseSel+dx<0||caseSel+dx>=cnt))return;
        const int oldScroll = caseScroll;
        caseSel = (caseSel + dx + cnt) % cnt;
        if (caseSel < caseScroll)
            caseScroll = caseSel;
        else if (caseSel >= caseScroll + 3)
            caseScroll = caseSel - 2;
        if (caseDiffOnly && caseScroll != oldScroll) caseInputScroll = 0;
        return;
    }
    if (caseInputs && dy) {
        const int cols = cnt - caseScroll > 3 ? 3 : cnt - caseScroll;
        const int n = caseInputRows(cols);
        const int last = n ? ((n - 1) / 4) * 4 : 0;
        caseInputScroll += 4 * dy;
        if (caseInputScroll < 0) caseInputScroll = 0;
        if (caseInputScroll > last) caseInputScroll = last;
        return;
    }
    if (dy) {
        if(heldNav&&(caseSel+dy<0||caseSel+dy>=cnt))return;
        caseSel = (caseSel + dy + cnt) % cnt;
        if (caseSel < caseScroll)
            caseScroll = caseSel;
        else if (caseSel >= caseScroll + 3)
            caseScroll = caseSel - 2;
        return;
    }
    if (digit >= 1 && digit <= cnt) {
        caseSel = digit - 1;
        if (caseSel < caseScroll) caseScroll = caseSel;
        else if (caseSel >= caseScroll + 3) caseScroll = caseSel - 2;
        caseInputScroll = 0;
        return;
    }
    if (b->readonly || blocked) return;
    if (k == KEY_F2) {
        copy(draft, b->caseTable->items[caseSel].name);
        alpha = true;
        alphaLock = true;
        mode = CaseRename;
        return;
    }
    if (k == KEY_F3 || k == KEY_BACKSPACE) {
        mode = CaseDelete;
        preview();
        return;
    }
    if (k == KEY_F5 || k == KEY_ENTER) {
        if (caseApplicable(*b, unsigned(caseSel))) {
            offset = 0;
            mode = CaseLoad;
        } else
            problem(UI_TR("Case stale / save a new case", "方案过期或无效，请重新记案"));
    }
}

void App::handlePacksKey(unsigned k, int digit, int dx, int dy, bool sh) {
    (void)dx;
    if (blocked) {
        problem(UI_TR("Read error / archive kept", "读取错误，保留存档"));
        return;
    }
    int count = filteredPackCount();
    if ((sh && k==KEY_F5) || k==KEY_ALPHA) {
        copy(draft,packQuery);
        alphaLock = true;
        editAt = uint8_t(strlen(draft));
        mode = PackFind;
        return;
    }
    if (k == KEY_UP && pack == 0) {
        if(!heldNav)headerFocus = true;
        return;
    }
    if (k == KEY_F1) {
        mode = NewSheet;
        return;
    }
    if (k == KEY_F2) {
        reportFmtSel = 0;
        mode = sh ? SyncGuide : ReportMenu;
        return;
    }
    if (k == KEY_F3) {
        if (*packQuery) {
            scan();
            packDomain = DomAll;
            pack = 0;
            return;
        }
        packDomain = sh ? uint8_t(packDomain == FavDomain ? DomAll : FavDomain) :
                          uint8_t((packDomain + 1) % (FavDomain + 1));
        pack = 0;
        return;
    }
    if (sh && k == KEY_F4) {
        menu = 0;
        mode = CaptureMode;
        return;
    }
    if (k == KEY_F4) {
        if (count > 0 && pack < count) {
            int raw = filteredPackAt(pack);
            if (raw < 0)
                return;
            bool wasFavorite = isFavoritePack(raw);
            const char *path = raw < int(BuiltInCount) ? nullptr :
                               packList[raw - BuiltInCount].path;
            Result result = favorite_store::toggle(favorites, raw, path);
            if (result == Success) {
                say(wasFavorite ? UI_TR("Favorite removed", "已取消常用") :
                                  UI_TR("Added to favorites", "已设为常用"));
                int n = filteredPackCount();
                if (pack >= n)
                    pack = n > 0 ? n - 1 : 0;
            } else if (result == Exists)
                say(UI_TR("8 file favorites; remove one", "常用文件已满，请先取消"));
            else
                say(UI_TR("Favorite save failed", "常用保存失败"));
        }
        return;
    }
    if (k == KEY_BACKSPACE && count > 0 && pack < count) {
        int raw = filteredPackAt(pack);
        if (raw >= int(BuiltInCount) && packList[raw - BuiltInCount].origin != MissingPackOrigin &&
            !strncmp(packList[raw - BuiltInCount].path, "/packs/", 7)) {
            // Backspace may remove a single history entry instantly, but an
            // external worksheet is an original file, not an undoable row.
            // Resolve and display the complete path before a separate action.
            copy(file,packList[raw-BuiltInCount].path);
            mode = PackDelete;
        }
        return;
    }
    if (count && dy) {
        if(heldNav&&(pack+dy<0||pack+dy>=count))return;
        pack = (pack + dy + count) % count;
        return;
    }
    if (k == KEY_ENTER || k == KEY_F5 || digit >= 0) {
        if (digit >= 0) {
            if (digit < 1 || digit > LibraryPageRows)
                return;
            const int idx = (pack / LibraryPageRows) * LibraryPageRows + digit - 1;
            if (idx >= packFirst && idx < packFirst + packShown && idx < count)
                pack = idx;
            else
                return;
        }
        if (pack < count) {
            int raw = filteredPackAt(pack);
            if (raw >= 0 && raw < int(BuiltInCount))
                open(raw, nullptr);
            else if (raw >= int(BuiltInCount)) {
                // A favorite omitted from the bounded list may still be
                // readable by exact path; never assume it is deleted.
                open(raw, packList[raw - BuiltInCount].path);
            }
        }
    }
}

struct ExportStatus {
    App &app;
    unsigned last = unsigned(-1);
    static bool advance(void *arg, unsigned done, unsigned total) {
        auto &ui = *static_cast<ExportStatus *>(arg);
        if (dialogStop()) {
            ui.app.reportStopKey = true;
            return false;
        }
        const unsigned rows = total / 2;
        const bool verify = done >= rows;
        const unsigned row = verify ? done - rows : done;
        if (done != ui.last && done < total && !(row % 32)) {
            ui.last = done;
            char status[56];
            snprintf(status,sizeof status,verify ? UI_TR("Verify %u/%u","回读校验 %u/%u") :
                         UI_TR("Writing %u/%u","写入结果 %u/%u"),row,rows);
            UI_Display *d = ui.app.d;
            d->beginFrame();
            if (!done) ui.app.keys("","","","","","");
            UI_Chrome::descriptionBand(d,status,UI_TR("ON stop","ON 停止"));
            d->endFrame();
        }
        return true;
    }
};

void App::handleDialogKey(unsigned k, int digit, int dx, int dy, bool sh) {
    (void)sh;
    switch (mode) {
    case PackFind: {
        if (k==KEY_ALPHA || k==KEY_F3) {alphaLock=!alphaLock;return;}
        if (k==KEY_F4) {*draft=0;editAt=0;return;}
        if (k==KEY_F5 || k==KEY_ENTER) {
            if (!*draft) return;
            // The foreground scan only opens directory entries, does not read
            // observations, nor change the selected book. Display progress
            // before the potentially slow physical volume enumeration.
            d->beginFrame();
            keys("","","","","","");
            UI_Chrome::descriptionBand(d,UI_TR("Finding filenames","查找文件名"),UI_TR("ON stop","ON 停止"));
            d->endFrame();
            findPacks(draft);
            pack = 0;
            packDomain = DomAll;
            alphaLock = alpha = false;
            mode = Browse;
            return;
        }
        size_t n=strlen(draft);
        if (k==KEY_BACKSPACE) {
            if (n) draft[--n]=0;
            return;
        }
        char ch = k==KEY_F1 ? '_' : k==KEY_F2 ? '-' : alphaLock ? mapAlphaChar(k,false) :
                  digit>=0 ? char('0'+digit) : k==KEY_DOT ? '.' : 0;
        if (ch && (ch=='_' || ch=='-' || ch=='.' || ch==' ' ||
                   (ch>='a'&&ch<='z') || (ch>='0'&&ch<='9'))) {
            if (n+1<sizeof(packQuery)) {draft[n]=ch;draft[n+1]=0;}
            else say(UI_TR("Filename search limit","查找字数已满"));
        }
        return;
    }
    case PackDelete:
        if (k==KEY_F5) {
            if (deletePack(file)==Success) {
                if (*packQuery) findPacks(packQuery); else scan();
                const int n=filteredPackCount();
                if (pack>=n) pack=n>0?n-1:0;
                mode=Browse;
                say(UI_TR("Pack deleted","已删除外置卡"));
            } else problem(UI_TR("Delete failed","删除失败"));
        }
        return;
    case AddSub:
        handleAddSub(k, digit);
        return;
    case CaseRename:
        if (k == KEY_F5 || k == KEY_ENTER) {
            if (*draft && b->renameCase(unsigned(caseSel), draft)) {
                dirty = true;
                say(UI_TR("Case renamed", "已重命名"));
            }
            cancel();
            return;
        }
        edit(k, digit);
        return;
    case ReportMenu: {
        const int count = int(reportMenuCount(*b));
        if (k == KEY_F2) {
            mode = SyncGuide;
        } else if (dy || dx) {
            reportFmtSel = uint8_t((reportFmtSel + (dy ? dy : dx) + count) % count);
        } else if (digit >= 1 && digit <= count) {
            reportFmtSel = uint8_t(digit - 1);
        } else if (k == KEY_F5 || k == KEY_ENTER) {
            if (blocked) {
                problem(UI_TR("Read error / archive kept", "读取错误，保留存档"));
                return;
            }
            ExportStatus status{*this};
            Result result = reportFmtSel == 0 ? exportNew(*b, file) :
                            exportReport(*b, p, ReportFmt(reportFmtSel - 1), file,
                                         ExportStatus::advance, &status);
            if (result == Success) {
                say(file);
                cancel();
            } else if (result == Cancelled) {
                say(UI_TR("Export stopped / files kept", "导出已停止，保留原文件"));
            } else if (result == Exists) {
                say(UI_TR("Names occupied / files kept", "文件名已占用，保留原文件"));
            } else {
                say(UI_TR("Export failed / files kept", "导出失败，保留原文件"));
            }
        }
        return;
    }
    case FitModelView:
        if (dy || dx || k==KEY_F2) {
            fitModelSel = uint8_t((fitModelSel + (dy ? dy : dx ? dx : 1) + 7) % 7);
            updateStudy(EngFit);
        } else if (digit >= 1 && digit <= 7) {
            fitModelSel = uint8_t(digit - 1);
            updateStudy(EngFit);
        } else if (k == KEY_F5 || k == KEY_ENTER) {
            if (fitSum.valid) {
                adoptStudyFit();
                say(UI_TR("Fit applied", "已采用拟合"));
            }
            if (fitSum.valid) cancel();
        }
        return;
    case ProbView:
        if (dy || dx || k==KEY_F2) {
            if (studyY<0) {say(UI_TR("Two columns needed for other tests","其他检验需要两列数据"));return;}
            probKindSel = uint8_t((probKindSel + (dy ? dy : dx ? dx : 1) + 4) % 4);
            updateStudy(EngProb);
        } else if (k == KEY_F5) {
            if (out >= 0 && out < b->count && isfinite(probP)) {
                b->rule[out].value = probP;
                b->revision++;
                b->edited = 1;
                dirty = true;
            }
            cancel();
        }
        return;
    case UncertaintyView:
        if (dx || k == KEY_F2)
            uncertaintyDetail = !uncertaintyDetail;
        else if (k == KEY_F5) {
            if (out < 0 || out >= b->count || b->rule[out].kind() != Strip ||
                !isfinite(uncertaintyResult.combined)) {
                problem(UI_TR("Result stale","结果已过期"));return;
            }
            b->rule[out].value = uncertaintyResult.combined;
            b->revision++;
            b->edited = 1;
            dirty = true;
            cancel();
        }
        return;
    case FftView:
        if (dx || k == KEY_F2) {
            fftWinSel = uint8_t((fftWinSel + 1) % 2);
            updateStudy(EngFft);
        } else if (k == KEY_F5) {
            if (out >= 0 && out < b->count && isfinite(test)) {
                b->rule[out].value = test;
                b->revision++;
                b->edited = 1;
                dirty = true;
            }
            cancel();
        }
        return;
    case MatView:
        if (matBuf) {
            const unsigned total = unsigned(matBuf->rows) * unsigned(matBuf->cols);
            const uint8_t slot = matBuf->slot;
            if ((dx || dy) && total)
                matCursor = (matCursor + (dx ? dx : dy * matBuf->cols) + int(total)) % int(total);
            else if (k == KEY_F2 && slot >= 1 && slot <= 9) {
                // InlineMatrix, codec, and native matrix mailbox all agree
                // on compact row-major values. Slot remains one-based here.
                const int st = matrixSyncWrite(slot, matBuf->values, matBuf->rows, matBuf->cols);
                char notice[64];
                if (st == PYMAT_OK)
                    snprintf(notice, sizeof notice, UI_TR("Written M%u", "已写入 M%u"), unsigned(slot));
                else if (st == PYMAT_OCCUPIED)
                    snprintf(notice, sizeof notice, UI_TR("M%u occupied; kept", "M%u 已占用，保留原值"), unsigned(slot));
                else if (st == PYMAT_PRECISION)
                    snprintf(notice, sizeof notice, "%s", UI_TR("Precision loss; not written", "将损失精度，未写入"));
                else if (st == PYMAT_TYPE)
                    snprintf(notice, sizeof notice, "%s", UI_TR("Unsupported matrix", "不支持此矩阵格式"));
                else
                    snprintf(notice, sizeof notice, "%s", UI_TR("Matrix sync failed", "同步矩阵失败"));
                say(notice);
            } else if (k == KEY_F3 && slot >= 1 && slot <= 9) {
                uint8_t mr = 0, mc = 0;
                double v[25];
                const int st = matrixSyncRead(slot, v, mr, mc);
                if (st == PYMAT_OK && mr >= 1 && mr <= MaxMatDim && mc >= 1 && mc <= MaxMatDim) {
                    matBuf->rows = mr;
                    matBuf->cols = mc;
                    memcpy(matBuf->values, v, sizeof matBuf->values);
                    matCursor = 0;
                    char notice[32];
                    snprintf(notice, sizeof notice, UI_TR("Read M%u; apply to keep", "读 M%u，采用后保留"), unsigned(slot));
                    say(notice);
                } else
                    say(st == PYMAT_EMPTY ? UI_TR("Matrix slot empty", "矩阵槽为空") :
                        UI_TR("Matrix invalid / precision", "矩阵无效或精度不符"));
            } else if (k == KEY_F4 && matBuf->rows == matBuf->cols) {
                auto *inverse = static_cast<InlineMatrix *>(malloc(sizeof(InlineMatrix)));
                if (!inverse) { say("RAM"); return; }
                if (matInv(*matBuf, *inverse)) {
                    *matBuf = *inverse;
                    say(UI_TR("Inverse preview", "逆矩阵预览"));
                } else
                    say(UI_TR("Inverse unavailable", "无法求逆"));
                free(inverse);
            } else if (k == KEY_F5 || k == KEY_ENTER) {
                auto *dst = !blocked && !b->readonly ? b->matrixAt(b->cursor.focus) : nullptr;
                if (dst && (dst->rows != matBuf->rows || dst->cols != matBuf->cols || dst->slot != matBuf->slot ||
                    memcmp(dst->values, matBuf->values, total * sizeof(double)))) {
                    *dst = *matBuf;
                    dirty = true;
                    b->edited = 1;
                    b->revision++;
                }
                cancel();
            }
        }
        return;
    case PyMultiView:
        if (k == KEY_F5 && pyRes && out >= 0 && out < b->count) {
            for (unsigned i = 0; i < pyRes->count; i++) {
                int slot = findParam(*b, pyRes->keys[i]);
                if (slot < 0)
                    slot = b->find(pyRes->keys[i]);
                if (slot >= 0)
                    b->rule[slot].value = pyRes->values[i];
            }
            if (pyRes->count)
                b->rule[out].value = pyRes->values[0];
            b->revision++;
            b->edited = 1;
            dirty = true;
            cancel();
        }
        return;
    case SyncGuide:
        if (k == KEY_F5 || k == KEY_ENTER)
            mode = ReportMenu;
        return;
    case SensRadar:
        return;
    case CaptureMode:
        if (dy || dx)
            menu = (menu + (dy ? dy : dx) + 3) % 3;
        else if (digit >= 1 && digit <= 3)
            menu = digit - 1;
        else if (k == KEY_F5 || k == KEY_ENTER) {
            if (menu == 0)
                say(UI_TR("Calc history: UP, F1, 4 or 5", "Calc 历史：上键 F1 4 或 5"));
            else if (menu == 1)
                captureData();
            else
                mode = NewSheet;
        }
        return;
    default:
        return;
    }
}

} // namespace sheet
