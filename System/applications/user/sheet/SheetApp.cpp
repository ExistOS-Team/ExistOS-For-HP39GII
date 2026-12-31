#include "SheetApp.h"
#include "SheetScatter.h"
#include "graphics/KeyHold.h"
#include "SheetTemplates.h"
#include "../KeyChars.h"
#include "../surface/SurfaceApp.h"
#include "../calc/CalcSession.h"
#include "../calc/CalcApp.h"
#include "filesystem/fatfs/ff.h"
#include <stdio.h>
#include <stdlib.h>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" volatile bool UIForceRefresh;

namespace sheet {
namespace ds = datum_session;
static Book *retained;
static constexpr unsigned kMaxPacks = 32 + FavoriteFiles;
static_assert(BuiltInCount == FavoriteBuiltIns, "favorite bitmask");

struct Resume {
    uint32_t origin, rules, revision;
    uint16_t row;
    uint8_t view, focus, col, form, dirty;
    uint8_t foldMask[Slots / 8];
    char path[20];
};
static Resume resume;

static bool capture(ds::Writer &w) {
    return resume.path[0] && w.writeTag(ds::Tag::SheetRef, &resume, sizeof resume);
}
static bool restore(ds::Reader &r, void *ptr) {
    if (r.len != sizeof(Resume))
        return false;
    Resume old;
    memcpy(&old, r.buf, sizeof old);
    auto &b = *(Book *)ptr;
    if (old.origin == b.origin && old.rules == b.rules && old.revision == b.revision && old.row <= b.rows &&
        old.row < Rows && old.focus < b.count && old.view <= Packs && old.col < (b.width ? b.width : 1) &&
        old.form <= 1 && (b.width || old.view != Table)) {
        b.cursor.row = old.row;
        b.cursor.view = old.view;
        b.cursor.focus = old.focus;
        b.cursor.col = old.col;
        b.cursor.form = old.form;
        memcpy(b.foldMask, old.foldMask, sizeof b.foldMask);
    }
    r.pos = r.len;
    return true;
}
static bool flushRetained();
static void remember(Book &b) {
    auto &c = b.cursor;
    resume.origin = b.origin;
    resume.rules = b.rules;
    resume.revision = b.revision;
    resume.row = c.row;
    resume.view = c.view;
    resume.focus = c.focus;
    resume.col = c.col;
    resume.form = c.form;
    memcpy(resume.foldMask, b.foldMask, sizeof resume.foldMask);
    copy(resume.path, "/sheet");
    ds::registerCapture(ds::kSlotSheet, capture, flushRetained);
}
static bool flushRetained() {
    if (!retained)
        return true;
    if (save(*retained) != Success)
        return false;
    remember(*retained);
    retained->freeOwned();
    free(retained);
    retained = nullptr;
    return true;
}
static void freeBook(Book *&bk) {
    if (!bk)
        return;
    bk->freeOwned();
    free(bk);
    bk = nullptr;
}
static Book *allocBook() {
    auto *bk = (Book *)calloc(1, sizeof(Book));
    if (bk)
        reset(*bk);
    return bk;
}

bool App::persist() {
    if (blocked)
        return false;
    if (save(*b) != Success) {
        say(UI_TR("Save failed / kept in RAM", "保存失败，保留在内存"));
        return false;
    }
    dirty = false;
    remember(*b);
    return true;
}
bool App::archive() {
    if (!b->edited && b->originalRevision == b->revision && b->origin && !dirty && mode != Batch &&
        mode != Import && mode != NewSheet)
        return true;
    if (exportNew(*b, file) != Success) {
        say(UI_TR("Backup failed / kept original", "备份失败，保留原页"));
        return false;
    }
    return true;
}
static const char *trSectionTitle(const char *raw) {
    if (ui_language_zh || !raw)
        return raw;
    if (!strcmp(raw, "模型与参数")) return "Model & Params";
    if (!strcmp(raw, "符号、求解与绘图")) return "CAS, Solve & Plot";
    if (!strcmp(raw, "采样表与核查")) return "Samples & Checks";
    if (!strcmp(raw, "拟合与重力估算")) return "Fit & Gravity";
    if (!strcmp(raw, "原始记录与残差")) return "Records & Resid.";
    if (!strcmp(raw, "器件与容差")) return "Parts & Tol.";
    if (!strcmp(raw, "角点与频响")) return "Corners & Bode";
    if (!strcmp(raw, "电阻列表")) return "Resistor List";
    if (!strcmp(raw, "载荷与截面参数")) return "Load & Section";
    if (!strcmp(raw, "应力与系数")) return "Stress & SF";
    if (!strcmp(raw, "最小值反求")) return "Solve Min h";
    if (!strcmp(raw, "载荷谱校核")) return "Load Spectrum";
    if (!strcmp(raw, "矩阵与同步")) return "Matrix & Sync";
    if (!strcmp(raw, "不确定度估算")) return "Uncertainty";
    if (!strcmp(raw, "频谱、曲面与脚本")) return "FFT, 3D & Python";
    if (!strcmp(raw, "可逆性核查")) return "Invertibility";
    if (!strcmp(raw, "原生桥与脚本")) return "Engines & Py";
    return raw;
}
static bool builtIn(int i, Book &b, Program &p) {
    if (i < 0 || i >= int(BuiltInCount)) return false;
    // The same bounded 1024-byte codec scratch as readFile(), on demand:
    // never inflate the UI task's stack for the largest legal matrix/case.
    auto *d = static_cast<Decoder *>(malloc(sizeof(Decoder)));
    if (!d) return false;
    d->start(b);
    const bool decoded = d->feed(templates[i], strlen(templates[i])) && d->finish(p);
    free(d);
    if (!decoded) return false;
    if (!ui_language_zh) {
        for (unsigned j = 0; j < b.count; j++) {
            if (b.rule[j].kind() == Section)
                copy(b.rule[j].expr, trSectionTitle(b.rule[j].expr));
            else if (b.rule[j].kind() == Check) {
                if (!strcmp(b.rule[j].expr, "Plot2D 查看 [0,2] 根变化")) copy(b.rule[j].expr, "Plot roots on [0,2]");
                else if (!strcmp(b.rule[j].expr, "对比 a=1 与 a=2 积分")) copy(b.rule[j].expr, "Compare integral a=1,2");
                else if (!strcmp(b.rule[j].expr, "暂排第 6 行偏差点看 R2")) copy(b.rule[j].expr, "Mask row 6 & check R2");
                else if (!strcmp(b.rule[j].expr, "在 M1 核对结果")) copy(b.rule[j].expr, "Verify result in M1");
                else if (!strcmp(b.rule[j].expr, "运行前检查脚本内容")) copy(b.rule[j].expr, "Review script first");
            } else if (b.rule[j].kind() == Note) {
                if (!strcmp(b.rule[j].expr, "a=32/27 时 x=0.75 为二重根")) copy(b.rule[j].expr, "a=32/27: double root 0.75");
                else if (!strcmp(b.rule[j].expr, "回车开周期表；F2序数/ALPHA符号；F3反求"))
                    copy(b.rule[j].expr, "ENTER table; F2 Z/ALPHA Sym; F3 seek");
            }
        }
        static const char *const kEnTitles[BuiltInCount] = {
            "Calculus & Roots", "Periodic & Chem", "Lab Fit & Stats", "RC & E24 Design", "Matrix, Uncert & Py"
        };
        copy(b.title, kEnTitles[i]);
        const uint32_t oldRules = b.rules;
        b.rules = fingerprint(b);
        if (b.caseTable) {
            for (unsigned j = 0; j < b.caseTable->count; j++)
                if (b.caseTable->items[j].rules == oldRules)
                    b.caseTable->items[j].rules = b.rules;
        }
    }
    return true;
}
int App::dependentPlotParam(int fn,int preferred) const {
    if(fn<0||fn>=b->count)return -1;
    uint64_t visited=0,pending=p.deps[fn];
    while(pending){int slot=__builtin_ctzll(pending);uint64_t bit=uint64_t(1)<<slot;pending&=~bit;visited|=bit;pending|=p.deps[slot]&~visited;}
    if(preferred>=0)return (visited&(uint64_t(1)<<preferred))?preferred:-1;
    for(unsigned j=0;j<b->count;j++)if(b->rule[j].kind()==Param&&(visited&(uint64_t(1)<<j)))return int(j);
    return -1;
}
bool App::isRootsHero() const {
    return !strcmp(b->id, "roots") && b->find("a") >= 0 && b->rule[b->find("a")].kind() == Param &&
           cubicModel(*b);
}
void App::computePlotRange(int fnSlot, double &xl, double &xh) const {
    xl = INFINITY;
    xh = -INFINITY;
    if (b->width >= 1 && b->rows > 0) {
        for (unsigned i = 0; i < b->rows; i++) {
            double x = b->cellAt(i, 0);
            if (isfinite(x)) {
                xl = fmin(xl, x);
                xh = fmax(xh, x);
            }
        }
    }
    if (!(xh > xl)) {
        if (fnSlot >= 0 && cubicModel(*b)) {
            xl = 0.0;
            xh = 2.0;
        } else {
            xl = -5.0;
            xh = 5.0;
        }
    }
}
void App::openE24() {
    // Do not use an unrelated first parameter (e.g. the load on a beam)
    // as a resistance. Let the same unit-aware service handle the menu.
    StripSpec sp{};
    const char *spec=findParam(*b,"C")>=0?"circuit:e24,R,C":"circuit:e24,R";
    if (parseStrip(spec,sp)) openCircuit(sp);
}
void App::scan() {
    *packQuery = 0;
    packScan = {};
    files = 0;
    // Avoid permanently reserving forty filesystem records at Sheet entry.
    // A low-memory scan still leaves built-in packs accessible.
    if (!packList) packList = (PackEntry *)calloc(kMaxPacks, sizeof(PackEntry));
    if (!packList) {
        say(UI_TR("External list / RAM", "外置列表内存不足"));
        return;
    }
    files = int(listPacks(packList, kMaxPacks - FavoriteFiles));
    // Keep an unavailable favorite reachable for unpinning, even if the PC
    // removed/renamed its file or the bounded file list did not discover it.
    for (unsigned i = 0; i < FavoriteFiles && files < int(kMaxPacks); i++) {
        const char *path = favorites.paths[i];
        if (!*path)
            continue;
        bool found = false;
        for (int j = 0; j < files; j++)
            if (!strcasecmp(path, packList[j].path)) {
                found = true;
                break;
            }
        if (!found) {
            auto &entry = packList[files++];
            entry = {};
            if (!readPackEntry(entry,path)) {
                copy(entry.path,path);
                entry.origin=MissingPackOrigin;
            }
        }
    }
}
void App::findPacks(const char *query) {
    if (!query || !*query) { scan(); return; }
    copy(packQuery,query);
    packScan = {};
    if (!packList) packList = (PackEntry *)calloc(kMaxPacks,sizeof(PackEntry));
    if (!packList) {
        packScan.partial = true;
        files = 0;
        return;
    }
    files = int(listPacks(packList,kMaxPacks-FavoriteFiles,packQuery,&packScan,
                         []() -> bool { return ll_vm_is_key_down(KEY_ON); }));
    if (packScan.stopped) reportStopKey = true;
}

void App::open(int index, const char *path) {
    if (!next)
        next = allocBook();
    if (!next) {
        problem("RAM");
        return;
    }
    line = 0;
    if (path ? readFile(path, *next, p, line) != Success : !builtIn(index, *next, p)) {
        freeBook(next);
        p.compile(*b);
        snprintf(message, sizeof message, UI_TR("Read error / line %u", "读取失败 / 第 %u 行"), line);
        mode = Problem;
        return;
    }
    mode = conflict(*b, *next) ? Import : Replace;
    if (!strcmp(next->id, "lab") && linear(*next, next->fit))
        next->cursor.pin = 2;
    if (next->rule[0].kind() == Strip && !strncmp(next->rule[0].expr, "periodic:", 9))
        next->cursor.focus = 0;
    p.compile(*b);
}
// Create a staged, independent copy of all four parked Data columns.
// Never edit a parked worksheet or the current Book while preparing a preview.
void App::captureData() {
    uint8_t mask[32];
    const int n = dataMask(mask);
    if (n < 1 || n > int(Rows)) {
        problem(UI_TR("Open Data with samples first", "请先打开有记录的数据"));
        return;
    }
    freeBook(next);
    next = allocBook();
    if (!next) {
        problem("RAM");
        return;
    }
    initBlank(*next, "data", (ui_language_zh ? "数据快照" : "Data capture"));
    next->count = 1;
    copy(next->rule[0].expr, (ui_language_zh ? "收入数据记录" : "Copied from Data"));
    next->cursor.focus = 0;
    next->cursor.view = Table;
    next->width = 4;
    next->domain = DomResearch;
    copy(next->column[0], "X");
    copy(next->column[1], "Y");
    copy(next->column[2], "C3");
    copy(next->column[3], "C4");
    for (int i = 0; i < n; i++) {
        for (unsigned col = 0; col < MaxCols; col++) {
            double value = NAN;
            if (!CalcReadDataColumn(col, i, &value) || !next->setCellRaw(i, col, value)) {
                freeBook(next);
                problem(UI_TR("Data copy failed / kept original", "复制数据失败，保留原页"));
                return;
            }
        }
        next->ids[i] = next->nextId++;
        next->reason[i] = (mask[i / 8] & (1u << (i % 8))) ? 2 : 0;
    }
    next->rows = uint16_t(n);
    memcpy(next->excluded, mask, sizeof mask);
    if (p.compile(*next)) {
        freeBook(next);
        p.compile(*b);
        problem(UI_TR("Data snapshot invalid", "数据快照无效"));
        return;
    }
    p.compile(*b);
    mode = Replace;
}
void App::bind() {
    if (!next)
        next = allocBook();
    if (!next) {
        problem("RAM");
        return;
    }
    if (!locked)
        error = sel.build(*history, *next, p, angle);
    if (error) {
        reset(*next);
        copy(next->id, "history");
        copy(next->title, (ui_language_zh ? "只读参考" : "Reference"));
        auto &r = next->rule[next->count++];
        r.setKind(Reference);
        r.value = history->latest.answer;
        copy(r.name, "History");
        if (!copy(r.expr, history->latest.expression))
            copy(r.expr, (ui_language_zh ? "见计算历史" : "See Calc history"));
        if (!isfinite(r.value))
            r.value = NAN;
        next->readonly = 1;
        p.compile(*next);
    }
    p.compile(*b);
    mode = Bind;
}
void App::cancel() {
    freeBook(next);
    mode = Browse;
    alpha = false;
    alphaLock = false;
    kind = -1;
    offset = 0;
    headerFocus = false;
    // The input loop publishes updated values once after a committed
    // operation. Returning to Browse alone does not change the model.
}
void App::adopt() {
    if (!next || blocked)
        return;
    if (mode == Bind && !locked && error) {
        say(sel.trig && angle == Unknown                ? "F3 DEG / F4 RAD"
            : (sel.mode == Together && sel.changed > 1) ? UI_TR("F2 Split / < >", "F2 分开 / 左右选")
                                                        : error);
        return;
    }
    if (!archive())
        return;
    next->favorite = b->favorite;
    copy(next->favoritePath, b->favoritePath);
    auto *old = b;
    b = next;
    next = nullptr;
    p.compile(*b);
    if (b->cursor.pin) {
        p.update(*b, b->cursor.row);
        b->cursor.baseline = p.values[b->cursor.pin - 1].n;
    }
    if (!persist()) {
        freeBook(b);
        b = old;
        p.compile(*b);
        mode = Problem;
        return;
    }
    freeBook(old);
    repeat = false;
    which = b->first(Column);
    pack = 0;
    caseScroll = caseSel = caseInputScroll = 0;
    pageFirst = tableFirst = packFirst = packShown = 0;
    tableStats = false;
    caseInputs = caseDiffOnly = false;
    plotLo = plotHi = 0;
    cancel();
}
int App::output() const {
    const auto &c = b->cursor;
    if (c.view == Table && which >= 0)
        return which;
    if (c.focus < b->count && (b->rule[c.focus].kind() == Calc || b->rule[c.focus].kind() == Column))
        return c.focus;
    if (c.pin && c.pin - 1 < b->count)
        return c.pin - 1;
    // Prefer a Calc output that actually depends on the focused Param (e.g., Integral on roots instead of constant d_f0!).
    if (c.focus < b->count && b->rule[c.focus].kind() == Param) {
        const uint64_t bit = uint64_t(1) << c.focus;
        for (unsigned i = 0; i < b->count; i++)
            if (b->rule[i].kind() == Calc && !p.external[i] && (p.deps[i] & bit))
                return int(i);
    }
    return b->first(Calc);
}
double App::input() const {
    int i = b->first(Param);
    if (i >= 0)
        return b->rule[i].value;
    return b->cursor.row < b->rows ? b->cellAt(b->cursor.row, 0) : NAN;
}
void App::pin() {
    int i = output();
    auto &c = b->cursor;
    if (i < 0)
        return;
    if (c.pin == i + 1) {
        if (++c.style == 3) {
            c.pin = 0;
            c.style = 0;
        }
    } else {
        c.pin = uint8_t(i + 1);
        c.style = 0;
        c.baseline = p.values[i].n;
    }
}
static bool stop() {
    return ll_vm_is_key_down(KEY_ON);
}
void App::jump(bool pass) {
    auto &c = b->cursor;
    int a = -1;
    for (int i = b->count - 1; i >= 0; i--)
        if (b->rule[i].kind() == Assert) {
            a = i;
            break;
        }
    for (int step = 1; step <= b->rows && !stop(); step++) {
        int r = (c.row + step) % b->rows;
        p.moveRow(*b, r);
        bool hit = pass && a >= 0 && p.values[a].state == OK && !b->excludedAt(r);
        if (!pass) {
            for (int j = 0; j < b->width; j++)
                if (!isfinite(b->cellAt(r, j))) {
                    c.col = uint8_t(j);
                    hit = true;
                    break;
                }
            hit |= (a >= 0 && p.values[a].state != OK) || (which >= 0 && !p.values[which].usable());
        }
        if (hit) {
            c.row = uint16_t(r);
            return;
        }
    }
    p.moveRow(*b,c.row);
    say(UI_TR("No matching record", "未找到记录"));
}
void App::trial(int row) {
    serial = row;
    hasFit = linear(*b, fit, row);
    if (!hasFit && row < 0) {
        problem(UI_TR("Fit failed / need X,Y", "拟合失败，请检查数据"));
        return;
    }
    mode = FitTrial;
    int index = b->cursor.pin ? b->cursor.pin - 1 : b->find("Inverse");
    if (index < 0)
        index = output();
    was = index >= 0 ? p.values[index].n : NAN;
    auto old = b->fit;
    b->fit = hasFit ? fit : Fit{};
    p.update(*b, b->cursor.row);
    test = index >= 0 ? p.values[index].n : NAN;
    b->fit = old;
    p.update(*b, b->cursor.row);
}
void App::adjustSeek(int dx, int dy) {
    int &slot = dx ? in : out;
    for (int i = 1; i <= b->count; i++) {
        int nxt = (slot + (dx + dy) * i + b->count) % b->count;
        auto k = b->rule[nxt].kind();
        if (dx ? k == Param : k == Calc || k == Column) {
            slot = nxt;
            return;
        }
    }
}
void App::sensitivity() {
    int tgt = output();
    if (tgt < 0 || p.external[tgt] || !p.values[tgt].usable()) {
        problem(UI_TR("Select Calc output", "请选择有效计算结果"));
        return;
    }
    out = tgt;
    sensCount = int(sensitivityTop4(*b, p, tgt, b->cursor.row, sensTop));
    if (sensCount == 0) {
        problem(UI_TR("No sensitive param", "无有效参数"));
        return;
    }
    in = sensTop[0].paramSlot;
    was = p.values[tgt].n;
    test = sensTop[0].elasticity;
    mode = SensRadar;
}
void App::engine() {
    resultDetail=0;
    auto &r = b->rule[b->cursor.focus];
    StripSpec spec{};
    if (!parseStrip(r.expr, spec)) {
        problem(UI_TR("Unknown strip engine", "未知活块类型"));
        return;
    }
    switch (spec.engine) {
    case EngPeriodic:
        openPeriodic(spec);
        return;
    case EngUncertainty:
        openUncertainty(spec);
        return;
    case EngFit:
    case EngProb:
    case EngFft:
        if (spec.engine==EngProb && !strcmp(spec.sub,"normal") && !spec.argCount) {
            test=normal(input());out=b->cursor.focus;mode=ResultView;return;
        }
        openStudy(spec);
        return;
    case EngLegacyNormal:
        test = normal(input());
        out = b->cursor.focus;
        mode = ResultView;
        return;
    case EngLegacyRc: {
        int tR = findParam(*b, "tolR"), tC = findParam(*b, "tolC");
        int cIdx = findParam(*b, "C"), rIdx = findParam(*b, "R");
        double rTol = tR >= 0 ? b->rule[tR].value : 1.0;
        test = tC >= 0 ? b->rule[tC].value
                       : (findParam(*b, "tol") >= 0 ? b->rule[findParam(*b, "tol")].value : 5.0);
        if (rIdx >= 0 && cIdx >= 0 && rcCorners(b->rule[rIdx].value, b->rule[cIdx].value, rTol, test, low, high)) {
            mode = RcTrial;
            return;
        }
        problem(UI_TR("Invalid RC params", "RC 参数无效"));
        return;
    }
    case EngLegacyE24:
        openE24();
        return;
    case EngCircuit:
        openCircuit(spec);return;
    case EngLegacyBode: {
        int rIdx = findParam(*b, "R"), cIdx = findParam(*b, "C"), fIdx = findParam(*b, "freq");
        if (rIdx < 0 || cIdx < 0) {
            problem(UI_TR("Need R & C params", "需要 R 与 C 参数"));
            return;
        }
        targetFc = (fIdx >= 0 && b->rule[fIdx].value > 0) ? b->rule[fIdx].value : 1000.0;
        test = rcGainAt(b->rule[rIdx].value, b->rule[cIdx].value, targetFc);
        out = b->cursor.focus;
        mode = ResultView;
        return;
    }
    case EngLegacyCubic:
    case EngPlot2D: {
        int fn = spec.engine==EngLegacyCubic ? b->first(Fn) :
            spec.argCount>=1 ? b->find(spec.args[0]) : -1;
        if (fn<0 || b->rule[fn].kind()!=Fn || b->rule[fn].aux==2 ||
            (spec.engine==EngPlot2D && (spec.argCount>2 ||
             (spec.argCount==2 && strcmp(spec.args[1],"-") && findParam(*b,spec.args[1])<0)))) {
            problem(UI_TR("Check function / parameter","请检查函数或参数"));return;
        }
        plotFn=fn;
        plotParam=spec.engine==EngLegacyCubic||spec.argCount<2?dependentPlotParam(fn):
                  !strcmp(spec.args[1],"-")?-1:dependentPlotParam(fn,findParam(*b,spec.args[1]));
        if (spec.hasRange) {
            plotLo = spec.lo;
            plotHi = spec.hi;
        } else
            computePlotRange(fn, plotLo, plotHi);
        mode = Plot;
        trace = b->cursor.row < b->rows ? b->cursor.row : 0;
        return;
    }
    case EngPlot3D: {
        char expr[96];
        const char *raw = spec.argCount == 1 ? spec.args[0] : nullptr;
        if (!raw || !nativeExpr(raw, true, expr)) {
            problem(UI_TR("Check 3D expression", "请检查三维表达式"));
            return;
        }
        int res = RunHistorySurface(d, expr, b->angle == Deg);
        if (res >= SURFACE_INVALID)
            problem(UI_TR("Invalid 3D expr", "三维表达式无效"));
        return;
    }
    case EngSolver:
        if (!openSolver(spec))
            problem(UI_TR("Check equation / no root in range","请检查方程或区间内无解"));
        return;
    case EngCas: {
        static const char *const kOps[8] = {"diff","int","simplify","factor","expand","solve","limit","series"};
        int i=0;while(i<8 && strcmp(spec.sub,kOps[i])) i++;
        casStrip=true;
        if (i>=8 || !makeCas(CasOp(i))) {
            problem(UI_TR("Unsupported CAS expr","不支持的 CAS 表达式"));return;
        }
        casOp=CasOp(i);
        out = -1;
        mode = Run;
        return;
    }
    case EngMat: {
        int slot = spec.argCount >= 1 ? b->find(spec.args[0]) : b->first(Matrix);
        const InlineMatrix *m = slot >= 0 ? b->matrixAt(unsigned(slot)) : nullptr;
        if (!m) {
            problem(UI_TR("Matrix not found", "未找到矩阵块"));
            return;
        }
        if (!strcmp(spec.sub, "det")) {
            if (!matDet(*m, test)) {
                problem(UI_TR("Non-square matrix", "非方阵"));
                return;
            }
            out = b->cursor.focus;
            mode = ResultView;
            return;
        }
        ensureMatBuf();
        if (!matBuf) {
            problem("RAM");
            return;
        }
        bool ok = !strcmp(spec.sub, "inv") ? matInv(*m, *matBuf)
                  : !strcmp(spec.sub, "rref") ? matRref(*m, *matBuf)
                                              : (*matBuf = *m, true);
        if (!ok) {
            problem(UI_TR("Singular matrix", "奇异矩阵不可逆"));
            return;
        }
        matCursor = 0;
        mode = MatView;
        return;
    }
    case EngLegacyDet:
        test = det(*b, b->cursor.row);
        if (!isfinite(test)) {
            problem(UI_TR("Domain error", "计算越界或定义域错误"));
            return;
        }
        out = b->cursor.focus;
        mode = ResultView;
        return;
    case EngPy:
        out = b->cursor.focus;
        mode = Run;
        return;
    default:
        problem(UI_TR("Unknown strip engine", "未知活块类型"));
        return;
    }
}
void App::action(int i) {
    auto &c = b->cursor;
    mode = Browse;
    if (c.view == Table) {
        if (i == 10) { tableStats = !tableStats; return; }
        if (i == 11) { mode = Help; return; }
        switch (i) {
        case 0:
            jump(false);
            break;
        case 1:
            jump(true);
            break;
        case 2:
            fitModelSel=0;studyX=b->width?0:-1;studyY=b->width>1?1:-1;out=-1;
            updateStudy(EngFit);mode=FitModelView;
            break;
        case 3:
            if (c.row < b->rows)
                trial(c.row);
            break;
        case 4:
            if (b->width > 1) {
                repeat = !repeat;
                if (repeat && c.row == b->rows && b->rows > 0)
                    c.col = 1;
                say(repeat ? UI_TR("Repeat X on (enter Y)", "重复测量开：直填 Y")
                           : UI_TR("Repeat X off", "重复测量关"));
            }
            break;
        case 5:
            if (!b->insert(c.row))
                say(UI_TR("Table full", "表格已满"));
            else
                dirty = true;
            break;
        case 6:
            if (c.row < b->rows) {
                mode = Remove;
                preview();
                say(UI_TR("Record deleted", "已删除记录"));
            }
            break;
        case 7:
            mode = Batch;
            break;
        case 8:
            mode = Send;
            break;
        case 9: {
            uint8_t mask[32];
            const int n = dataMask(mask);
            if (n < 1 || n > int(Rows)) {
                problem(UI_TR("Open Data with samples first", "请先打开有记录的数据"));
                return;
            }
            if (unsigned(n) > Rows - b->rows || !b->nextId || unsigned(n) > 65536u - b->nextId) {
                problem(UI_TR("Not enough rows / IDs", "行数或编号不足"));
                return;
            }
            if (!b->width) {
                problem(UI_TR("Need raw columns", "需要原始数据列"));
                return;
            }
            dataPreviewRows = uint16_t(n);
            dataMapFocus = 0;
            for (unsigned c = 0; c < MaxCols; ++c)
                dataMap[c] = uint8_t(c);
            mode = Send;
            split = true;
            return;
        }
        }
        split = false;
        return;
    }
    switch (i) {
    case 0:
        mode = Add;
        menu = 0;
        break;
    case 1:
        reportFmtSel = 0;
        mode = ReportMenu;
        break;
    case 2:
        mode = Tool;
        break;
    case 3:
        saveNewCase();
        break;
    case 4:
        fitModelSel=0;studyX=b->width?0:-1;studyY=b->width>1?1:-1;out=-1;
        updateStudy(EngFit);
        mode = FitModelView;
        break;
    case 5:
        openE24();
        break;
    case 6:
        in = b->rule[c.focus].kind() == Fn ? c.focus : b->first(Fn);
        if (in < 0) {
            problem(UI_TR("Need a function row", "请先添加函数行"));
            return;
        }
        casOp = CasDiff; casStrip=false;
        if (!makeCas(casOp)) {
            problem(UI_TR("Unsupported CAS expr", "不支持的 CAS 表达式"));
            return;
        }
        out = -1;
        mode = Run;
        break;
    case 7:
        mode = Batch;
        break;
    case 8:
        mode = NewSheet;
        break;
    case 9:
        mode = Help;
        break;
    }
}
void App::startEdit(bool fresh, int newKind) {
    auto &c = b->cursor;
    kind = newKind;
    draft[0] = 0;
    if (newKind < 0 && !fresh) {
        auto &r = b->rule[c.focus];
        if (c.view == Page && r.kind() != Param) {
            if (r.kind() == Matrix) {
                ensureMatBuf();
                auto *m = b->matrixAt(c.focus);
                if (matBuf && m) {
                    *matBuf = *m;
                    matCursor = 0;
                    mode = MatView;
                }
                return;
            }
            if (r.kind() == Reference) {
                mode = Review;
                return;
            }
            copy(draft, r.expr);
        } else {
            double v = c.view == Table ? (c.row < b->rows ? b->cellAt(c.row, c.col) : NAN) : r.value;
            if (isfinite(v)) {
                char s[32];
                calc_decimal::format(s, v, 17);
                copy(draft, s);
            }
        }
    }
    editAt = uint8_t(strlen(draft));
    mode = Edit;
    Kind eff = newKind >= 0 ? Kind(newKind) : b->rule[c.focus].kind();
    alpha = (c.view == Page && (eff == Note || eff == Check || eff == Section));
    alphaLock = alpha;
}
void App::commit() {
    auto &c = b->cursor;
    if (mode == ParamMeta) {
        auto &r = b->rule[c.focus];
        if (metaField == 0) {
            if (*draft && strcmp(draft, r.name) && !renameRuleChecked(*b, p, c.focus, draft)) {
                say(UI_TR("Invalid name or dependency", "名称无效或被依赖"));
                return;
            }
        } else if (metaField == 1) {
            if (strcmp(draft, r.unit) && !renameRuleChecked(*b, p, c.focus, nullptr, draft)) {
                say(UI_TR("Invalid unit", "单位无效"));
                return;
            }
        } else if (metaField == 2 && r.kind() == Param) {
            double st = 0;
            if (!number(draft, st) || !(st > 0)) {
                say(UI_TR("Step must be > 0", "步长须大于 0"));
                return;
            }
            if (st != r.step && !renameRuleChecked(*b, p, c.focus, nullptr, nullptr, st)) {
                say(UI_TR("Invalid step", "步长无效"));
                return;
            }
        }
        dirty = true;
        draft[0] = 0;
        if (metaField < (r.kind() == Param ? 3 : 1)) {
            metaField++;
            if (metaField == 1)
                copy(draft, r.unit);
            else if (metaField == 2 && r.kind() == Param) {
                char s[32];
                calc_decimal::format(s, r.step, 10);
                copy(draft, s);
            }
            return;
        }
        cancel();
        return;
    }
    if (mode == Seek) {
        double x;
        if (!number(draft, x)) {
            say(UI_TR("Invalid number", "请输入有效数值"));
            return;
        }
        if (field == 0)
            target = x;
        else if (field == 1)
            lo = x;
        else
            hi = x;
        if (field < 2) {
            field++;
            draft[0] = 0;
            return;
        }
        if (!goal(*b, p, in, out, target, lo, hi, answers, stop, b->cursor.row)) {
            problem(UI_TR("Not found in interval", "本区间未找到"));
            return;
        }
        branch = 0;
        mode = Branches;
        return;
    }
    if (c.view == Table && kind < 0) {
        double v = NAN;
        if (*draft && !number(draft, v)) {
            say(UI_TR("Invalid number", "请输入有效数值"));
            return;
        }
        const bool same = repeat && c.row == b->rows && c.row > 0 && c.col > 0;
        if (!b->set(c.row, c.col, v)) {
            say(UI_TR("Table full", "表格已满"));
            return;
        }
        if (same)
            b->set(c.row, 0, b->cellAt(c.row - 1, 0));
        if (++c.col >= b->width) {
            c.col = 0;
            if (c.row < Rows - 1) {
                c.row++;
                if (repeat && b->width > 1 && c.row == b->rows)
                    c.col = 1;
            }
        }
    } else {
        if (kind >= 0 && b->count >= Slots) {
            say(UI_TR("Page full (64 max)", "已达 64 行上限"));
            return;
        }
        int i = kind >= 0 ? b->count : c.focus;
        Rule old = kind >= 0 ? Rule{} : b->rule[i];
        Rule r = old;
        if (kind >= 0) {
            r = {};
            r.setKind(Kind(kind));
            r.step = kind == Param ? 1 : 0;
            r.stepMode = StepLinear;
            snprintf(r.name, sizeof r.name, "%c%u",
                     kind == Fn      ? 'f'
                     : kind == Param ? 'p'
                     : kind == Section ? 's'
                                       : 'v',
                     unsigned(i + 1));
        }
        if (r.kind() == Param) {
            if (!number(draft, r.value)) {
                say(UI_TR("Invalid number", "请输入有效数值"));
                return;
            }
        } else if (!*draft || !copy(r.expr, draft)) {
            return;
        }
        if (r.kind()==Strip) {
            StripSpec spec{};
            if (!parseStrip(r.expr,spec)) {say(UI_TR("Invalid tool binding", "工具绑定格式错误"));return;}
            if (kind<0 && !strcmp(r.expr,old.expr)) {cancel();return;}
            r.value=NAN;
        }
        if (kind >= 0) {
            if (!b->addRule(unsigned(i), r)) {
                say(UI_TR("Page full (64 max)", "已达 64 行上限"));
                return;
            }
        } else
            b->rule[i] = r;
        const bool valueOnly = kind < 0 && r.kind() == Param && old.kind() == Param;
        if (auto e = valueOnly ? nullptr : p.compile(*b)) {
            if (kind >= 0)
                b->deleteRule(unsigned(i));
            else
                b->rule[i] = old;
            p.compile(*b);
            say(e);
            return;
        }
        c.focus = uint8_t(i);
        b->change();
        if (r.kind() == Column)
            which = i;
    }
    dirty = true;
    cancel();
}
void App::insertDraft(const char *s) {
    const size_t n=strlen(draft), m=strlen(s), pos=mode==Edit?editAt:n;
    if (pos>n || m+n>=sizeof draft || !m) return;
    memmove(draft+pos+m,draft+pos,n-pos+1);
    memcpy(draft+pos,s,m);
    if(mode==Edit)editAt=uint8_t(pos+m);
}
void App::edit(unsigned k, int digit) {
    bool isText = mode == CaseRename || (mode == ParamMeta && metaField <= 1) ||
                  (mode == Edit && ((kind == Note || kind == Check || kind == Section) ||
                                    (kind < 0 && b->cursor.view == Page &&
                                     (b->rule[b->cursor.focus].kind() == Note ||
                                      b->rule[b->cursor.focus].kind() == Check ||
                                      b->rule[b->cursor.focus].kind() == Section))));
    bool numeric = mode == Seek || (mode == ParamMeta && metaField == 2) ||
                   (mode == Edit &&
                    ((kind < 0 && (b->cursor.view == Table || b->rule[b->cursor.focus].kind() == Param)) ||
                     kind == Param));
    if (mode == ParamMeta && metaField == 3) {
        auto &r = b->rule[b->cursor.focus];
        int dx = (k == KEY_RIGHT) - (k == KEY_LEFT);
        if (dx || k == KEY_F2) {
            int nextMode = (int(r.stepMode) + (dx ? dx : 1) + 4) % 4;
            if (!renameRuleChecked(*b, p, b->cursor.focus, nullptr, nullptr, NAN,
                                   uint8_t(nextMode))) {
                say(UI_TR("Invalid step mode", "步进模式无效"));
                return;
            }
            dirty = true;
        } else if (k == KEY_F5 || k == KEY_ENTER) {
            cancel();
        }
        return;
    }
    if (mode == Seek && field == 0 && (k == KEY_LEFT || k == KEY_RIGHT || k == KEY_UP || k == KEY_DOWN)) {
        adjustSeek((k == KEY_RIGHT) - (k == KEY_LEFT), (k == KEY_DOWN) - (k == KEY_UP));
        return;
    }
    if(mode==Edit && (k==KEY_LEFT || k==KEY_RIGHT)) {
        const size_t n=strlen(draft);
        if(shifted()) editAt=uint8_t(k==KEY_LEFT?0:n);
        else if(k==KEY_LEFT && editAt) {do --editAt;while(editAt && (uint8_t(draft[editAt])&192)==128);}
        else if(k==KEY_RIGHT && editAt<n) {do ++editAt;while(editAt<n && (uint8_t(draft[editAt])&192)==128);}
        return;
    }
    if (k == KEY_VARS && !numeric && mode == Edit) {
        varSel = 0;
        mode = Vars;
        return;
    }
    if (k == KEY_F5 || (k == KEY_ENTER && (numeric || isText || mode == ParamMeta))) {
        if (mode == Seek && !draft[0] && field > 0)
            copy(draft, field == 1 ? "-10" : "10");
        commit();
        return;
    }
    size_t n = strlen(draft);
    if (k == KEY_BACKSPACE) {
        size_t pos=mode==Edit?editAt:n;
        if(pos) {
            size_t prev=pos;
            do --prev;while(prev && (uint8_t(draft[prev])&192)==128);
            memmove(draft+prev,draft+pos,n-pos+1);
            if(mode==Edit)editAt=uint8_t(prev);
        }
        return;
    }
    if(k==KEY_F4) {draft[0]=0;editAt=0;return;}
    if(mode==Edit && !numeric && !isText) {
        const bool strip=kind<0&&b->cursor.view==Page&&b->rule[b->cursor.focus].kind()==Strip;
        if(k==KEY_F1||k==KEY_COMMA){insertDraft(",");return;}
        if(k==KEY_F2){insertDraft("=");return;}
        if(k==KEY_F3){insertDraft(strip?":":(shifted()?"<=":">="));return;}
        if(strip && shifted() && (k==KEY_LEFTBRACKET || k==KEY_RIGHTBRACKET)){insertDraft(k==KEY_LEFTBRACKET?"[":"]");return;}
    }
    if(isText && k==KEY_F1){insertDraft(" ");return;}
    if(isText && k==KEY_F2){alphaLock=!alphaLock;alpha=alphaLock;return;}
    if (k == KEY_ALPHA) {
        if (shifted()) {
            alphaLock = !alphaLock;
            alpha = alphaLock;
        } else {
            alpha = !alpha;
            if (!alpha)
                alphaLock = false;
        }
        return;
    }
    const char *s = "";
    char ch[2] = {0};
    if (alpha && !numeric) {
        char mapped = mapAlphaChar(k, shifted());
        if (mapped) {
            ch[0] = mapped;
            s = ch;
            if (!alphaLock)
                alpha = false;
        } else if (digit >= 0) {
            ch[0] = char('0' + digit);
            s = ch;
        } else
            return;
    } else if (digit >= 0) {
        ch[0] = char('0' + digit);
        s = ch;
    } else
        switch (k) {
        case KEY_DOT:
            s = ".";
            break;
        case KEY_NEGATIVE:
        case KEY_SUBTRACTION:
            s = "-";
            break;
        case KEY_PLUS:
            s = "+";
            break;
        case KEY_XTPHIN:
            s = shifted() || numeric ? "e" : "x";
            break;
        case KEY_XY:
            s = "^";
            break;
        case KEY_X2:
            s = "^2";
            break;
        case KEY_MULTIPLICATION:
            s = "*";
            break;
        case KEY_DIVISION:
            s = "/";
            break;
        case KEY_LEFTBRACKET:
            s = "(";
            break;
        case KEY_RIGHTBRACKET:
            s = ")";
            break;
        case KEY_SIN:
            s = "sin(";
            break;
        case KEY_COS:
            s = "cos(";
            break;
        case KEY_LN:
            s = "ln(";
            break;
        case KEY_LOG:
            s = "log10(";
            break;
        case KEY_F1:
            s = numeric ? "e" : (isText ? " " : "A");
            break;
        case KEY_F2:
            if (isText) {
                alphaLock = !alphaLock;
                alpha = alphaLock;
                return;
            }
            s = numeric ? "-" : "B";
            break;
        case KEY_F3:
            if (!numeric && !isText) {
                s = shifted() ? "<=" : ">=";
                break;
            }
            return;
        case KEY_F4:
            draft[0] = 0;
            return;
        default:
            return;
        }
    insertDraft(s);
}

void App::preview() {
    auto &c = b->cursor;
    if (mode == Bind || mode == Replace || mode == Import) {
        adopt();
        return;
    }
    if (mode == Plot) {
        if (plotFn<0 && trace < b->rows) {
            c.view = Table;
            c.row = uint16_t(trace);
        }
        cancel();
        return;
    }
    if (mode == Export) {
        if (exportNew(*b, file) == Success) {
            say(file);
            cancel();
        } else
            problem(UI_TR("Export failed", "导出失败"));
        return;
    }
    if (mode == Tool) {
        if (exportNew(*b, file, true) == Success) {
            say(file);
            scan();
            cancel();
        } else
            problem(UI_TR("Cannot save tool", "无法保存工具"));
        return;
    }
    if (mode == NewSheet) {
        if (blocked)
            return;
        freeBook(next);
        next = allocBook();
        if (!next) {
            problem("RAM");
            return;
        }
        initBlank(*next, "sheet", (ui_language_zh ? "新建活页" : "New Sheet"));
        // adopt() first archives the old Book, and replaces it only after a
        // verified working snapshot is saved. Cancel or write failure keeps it.
        adopt();
        if (mode == Browse)
            say(UI_TR("Blank sheet created", "已创建空白活页"));
        return;
    }
    if (mode == CaseDelete) {
        if (b->deleteCase(unsigned(caseSel))) {
            if (caseSel >= b->caseCount() && caseSel > 0)
                caseSel--;
            if (caseScroll > caseSel)
                caseScroll = caseSel;
            dirty = true;
            say(UI_TR("Case deleted", "已删除方案"));
        }
        cancel();
        return;
    }
    if (mode == CaseLoad) {
        if (applyCase(*b, unsigned(caseSel))) {
            p.compile(*b);
            dirty = true;
            b->cursor.view = Page;
            say(UI_TR("Case loaded", "已载入方案"));
            cancel();
        } else {
            problem(UI_TR("Case cannot be applied", "该方案无法采用"));
        }
        return;
    }
    if (mode == DeleteRule) {
        if (deleteRuleChecked(*b, p, c.focus)) {
            which = b->first(Column);
            dirty = true;
            say(UI_TR("Row deleted", "已删除行"));
            cancel();
        } else {
            problem(UI_TR("Referenced or cannot delete", "该行被依赖或无法删除"));
        }
        return;
    }
    if (mode == E24View) {
        double converted=test/e24Scale;
        if (clampParam(*b,unsigned(in),converted)!=converted) {
            problem(UI_TR("Outside parameter range","超出参数范围"));return;
        }
        b->rule[in].value=converted;
        b->change();
        dirty = true;
        cancel();
        return;
    }
    if (mode == Run) {
        const char *expr = out < 0 ? nullptr : b->rule[out].expr;
        StripSpec sp{};
        if (expr && parseStrip(expr, sp) && sp.engine == EngPy) {
            ensurePyBuf();
            char kv[256];
            if (!pyRes || !formatParamKv(*b, kv, sizeof kv) || !executePyKv(sp.sub[0] ? sp.sub : sp.args[0], kv, *pyRes)) {
                // Fallback to legacy single-float execute().
                const char *pPath = sp.argCount > 0 ? sp.args[0] : expr;
                if (!execute(pPath, nullptr, input(), reply)) {
                    problem(UI_TR("Stopped or worker busy", "已停止或计算正忙"));
                    return;
                }
                if (!number(reply, test)) {
                    problem(UI_TR("Non-scalar result", "脚本未返回单一数值"));
                    return;
                }
                mode = ResultView;
                return;
            }
            mode = PyMultiView;
            return;
        }
        if (!execute(expr, expr ? nullptr : draft, input(), reply)) {
            problem(UI_TR("Stopped or worker busy", "已停止或计算正忙"));
            return;
        }
        if (expr && !number(reply, test)) {
            problem(UI_TR("Non-scalar result", "脚本未返回单一数值"));
            return;
        }
        mode = ResultView;
        return;
    }
    if (mode == Send) {
        if (split) {
            uint8_t mask[32];
            const int n = dataMask(mask);
            const unsigned before = b->rows;
            if (blocked || b->readonly || !b->width || n < 1 || n != int(dataPreviewRows) ||
                unsigned(n) > Rows - before || !b->nextId || unsigned(n) > 65536u - b->nextId) {
                problem(UI_TR("Data changed / kept original", "数据变化，保留原页"));
                return;
            }
            unsigned used = 0;
            for (unsigned col = 0; col < b->width; ++col) {
                if (dataMap[col] >= MaxCols || (used & (1u << dataMap[col]))) {
                    problem(UI_TR("Invalid column mapping", "列映射无效"));
                    return;
                }
                used |= 1u << dataMap[col];
            }
            // Stage every value before modifying any live row. Reuse the free
            // portion of the last block only after the complete read succeeds.
            auto *staged = (Record *)malloc(size_t(n) * sizeof(Record));
            if (!staged) {
                problem("RAM");
                return;
            }
            bool ok = true;
            for (int r = 0; r < n && ok; ++r) {
                for (unsigned col = 0; col < MaxCols; ++col) {
                    double x = NAN;
                    if (col < b->width && (!CalcReadDataColumn(dataMap[col], r, &x) || isinf(x))) {
                        ok = false;
                        break;
                    }
                    staged[r][col] = x;
                }
            }
            if (!ok) {
                free(staged);
                problem(UI_TR("Data read error", "读取数据列失败"));
                return;
            }
            const unsigned end = before + unsigned(n);
            uint16_t freshBlocks = 0;
            for (unsigned k = before / BlockRows; k <= (end - 1) / BlockRows; ++k) {
                if (!b->dataBlocks[k]) {
                    if (!b->ensureBlock(k * BlockRows)) {
                        for (unsigned j = 0; j < BlockCount; ++j)
                            if (freshBlocks & (1u << j)) {
                                free(b->dataBlocks[j]);
                                b->dataBlocks[j] = nullptr;
                            }
                        free(staged);
                        problem("RAM");
                        return;
                    }
                    freshBlocks |= uint16_t(1u << k);
                }
            }
            // All allocations, reads and checks succeeded. Commit only new rows.
            for (unsigned r = before; r < end; ++r) {
                const unsigned src = r - before;
                memcpy((*b->dataBlocks[r / BlockRows])[r % BlockRows],staged[src],sizeof(Record));
                b->ids[r] = b->nextId++;
                const bool excluded = (mask[src / 8] & (1u << (src % 8))) != 0;
                b->reason[r] = excluded ? 2 : 0;
                const uint8_t bit = uint8_t(1u << (r % 8));
                if (excluded)
                    b->excluded[r / 8] |= bit;
                else
                    b->excluded[r / 8] &= uint8_t(~bit);
            }
            free(staged);
            b->rows = uint16_t(end);
            b->change(true);
            c.row = uint16_t(before);
        } else {
            auto *v = (double *)malloc(sizeof(double) * b->rows);
            if (!v || !b->rows) {
                free(v);
                problem(UI_TR("RAM / empty", "内存不足或空表"));
                return;
            }
            for (int r = 0; r < b->rows; r++)
                v[r] = b->cellAt(unsigned(r), c.col);
            int code = CalcApplyDataColumn(c.col, v, b->rows);
            free(v);
            if (code) {
                problem(UI_TR("Data not ready / column in use", "数据未打开或列已用"));
                return;
            }
        }
        say(UI_TR("Data synced", "已同步数据"));
    } else if (mode == Remember) {
        saveNewCase();
    } else if (mode == Batch) {
        if (!archive())
            return;
        b->clearRows();
        repeat = false;
        memset(b->excluded, 0, sizeof b->excluded);
        memset(b->reason, 0, sizeof b->reason);
        memset(b->ids, 0, sizeof b->ids);
        if (b->caseTable)
            b->caseTable->count = 0;
        c.col = c.row = 0;
        b->change(true);
    } else if (mode == Remove)
        b->erase(c.row);
    else if (mode == FitTrial) {
        if (serial >= 0)
            b->exclude(serial, b->excludedAt(serial) ? 0 : 1);
        b->fit = hasFit ? fit : Fit{};
        b->revision++;
        b->edited = 1;
    } else if (mode == ResultView && out < 0) {
        kind = Fn;
        copy(draft, reply);
        commit();
        return;
    } else if (mode == ResultView && out >= 0) {
        b->rule[out].value = test;
        b->revision++;
        b->edited = 1;
    } else if (mode==Branches && in<0) {
        if (out<0 || out>=b->count || b->rule[out].kind()!=Strip) {cancel();return;}
        b->rule[out].value=answers.x[branch];b->revision++;b->edited=1;
    } else if (mode == Sweep || mode == Branches || mode == RcTrial) {
        if (mode == RcTrial) {
            int tC = findParam(*b, "tolC");
            in = tC >= 0 ? tC : findParam(*b, "tol");
            if (in < 0)
                return;
        }
        if (mode == Branches)
            test = answers.x[branch];
        if (!isfinite(test) || b->rule[in].kind() != Param)
            return;
        b->rule[in].value = clampParam(*b, unsigned(in), test);
        b->change();
    } else {
        cancel();
        return;
    }
    dirty = true;
    cancel();
}
// Drive distinguishes selection-only transitions from a data/model mutation.
static constexpr int CursorOnly = -2, TraceMove = -3, TraceIdle = -4;
int App::key(unsigned k) {
    if (k == KEY_SHIFT) {
        shift = !shifted();
        shiftChord = false;
        return -1;
    }
    const bool sh = shifted();
    if (mode != Problem)
        message[0] = 0;
    if (sh && k == KEY_ON)
        return 1;
    if (k == KEY_APPS || k == KEY_HOME)
        return 0;
    if (k == KEY_F6 || k == KEY_ON) {
        if (mode == PeriodicTable) {
            periodicKey(k, -1, 0, 0, sh);
            return -1;
        }
        if (mode == Vars) {
            mode = Edit;
            return CursorOnly;
        }
        if (mode == AddSub) {
            mode = Add;
            return -1;
        }
        if (mode == Add) {
            mode = Menu;
            return -1;
        }
        if (mode != Browse) {
            const bool draftOnly = mode == Edit;
            message[0] = 0;
            cancel();
            return draftOnly ? CursorOnly : -1;
        }
        if (headerFocus) {
            headerFocus = false;
            return -1;
        }
        if (b->cursor.view == Table && b->cursor.form) {
            b->cursor.form = 0;
            return -1;
        }
        if (b->cursor.view != Page) {
            b->cursor.view = Page;
            return -1;
        }
        return 0;
    }
    static constexpr unsigned digits[] = {KEY_0, KEY_1, KEY_2, KEY_3, KEY_4,
                                          KEY_5, KEY_6, KEY_7, KEY_8, KEY_9};
    int digit = -1;
    for (int i = 0; i < 10; i++)
        if (k == digits[i])
            digit = i;
    auto &c = b->cursor;
    auto &r = b->rule[c.focus];
    int dx = (k == KEY_RIGHT) - (k == KEY_LEFT), dy = (k == KEY_DOWN) - (k == KEY_UP);

    if (mode == PeriodicTable) {
        periodicKey(k, digit, dx, dy, sh);
        return -1;
    }
    if (mode == Menu || mode == Add) {
        auto res = datum::StandardMenu::handleKey(options(), menu, k);
        if (res.action == datum::MenuAction::Activated) {
            if (mode == Menu)
                action(res.index);
            else
                openAddSub(res.index);
        } else if (res.action == datum::MenuAction::Moved || res.action == datum::MenuAction::PageChanged)
            menu = res.index;
    } else if (mode == AddSub || mode == CaseRename || mode == ReportMenu || mode == FitModelView ||
               mode == ProbView || mode == FftView || mode == MatView || mode == PyMultiView ||
               mode == SyncGuide || mode == SensRadar || mode == CaptureMode || mode == UncertaintyView ||
               mode == PackFind || mode == PackDelete) {
        const bool library = mode == PackFind || mode == PackDelete;
        handleDialogKey(k, digit, dx, dy, sh);
        if (library) return CursorOnly;
    } else if (mode == Vars) {
        int ruleCnt = 0;
        for (int i = 0; i < b->count; i++) {
            auto kd = b->rule[i].kind();
            if (varRule(kd))
                ruleCnt++;
        }
        int total = ruleCnt + b->width + VarHelperCount;
        if (dy || dx) {
            const int next=varSel+(dy?dy:dx);
            if (!heldNav || (next>=0&&next<total))
                varSel=(next+total)%total;
        }
        else if (k == KEY_ENTER || k == KEY_F5) {
            const char *ins = nullptr;
            char callBuf[16];
            int idx = 0;
            for (int i = 0; i < b->count; i++) {
                auto kd = b->rule[i].kind();
                if (varRule(kd)) {
                    if (idx == varSel) {
                        if (kd == Fn && !(kind<0&&c.view==Page&&r.kind()==Strip)) {
                            snprintf(callBuf, sizeof callBuf, "%s(", b->rule[i].name);
                            ins = callBuf;
                        } else
                            ins = b->rule[i].name;
                        break;
                    }
                    idx++;
                }
            }
            if (!ins && varSel - idx < b->width)
                ins = b->column[varSel - idx];
            else if (!ins)
                ins = VarHelpers[varSel - idx - b->width];
            mode = Edit;
            if(ins)insertDraft(ins);
        }
        return CursorOnly;
    } else if (mode == Edit || mode == Seek || mode == ParamMeta) {
        // Draft text/cursor/catalogue keys cannot mutate the Book.
        // Keep ordinary modal paint; only a possible commit recalculates.
        const bool draftOnly = mode == Edit && k != KEY_F5 && k != KEY_ENTER;
        edit(k, digit);
        if (draftOnly) return CursorOnly;
    } else if (mode == Bind) {
        if (k == KEY_F5)
            preview();
        else if (!locked) {
            if (sel.trig && (k == KEY_F3 || k == KEY_F4))
                angle = k == KEY_F3 ? Deg : Rad;
            if (history->pair && k == KEY_F1)
                sel.mode = Together;
            if (history->pair && k == KEY_F2)
                sel.mode = Separate;
            if (dx) {
                sel.mode = One;
                sel.selected = (sel.selected + dx + sel.count) % sel.count;
            }
            bind();
        }
    } else if (mode != Browse) {
        if (k == KEY_F5 && mode != Problem && mode != Review && mode != Help && mode != Sensitivity)
            preview();
        else if (mode == Send && split && b->width) {
            if (dy)
                dataMapFocus = uint8_t((dataMapFocus + dy + b->width) % b->width);
            else if (dx || (digit >= 1 && digit <= int(MaxCols))) {
                const unsigned old = dataMap[dataMapFocus];
                const unsigned src = dx ? (old + MaxCols + dx) % MaxCols : unsigned(digit - 1);
                // If the source already belongs to another target, swap the two
                // assignments. All four columns can thus be reordered with no
                // duplicate source or temporary unmapped target.
                for (unsigned col = 0; col < b->width; ++col)
                    if (col != dataMapFocus && dataMap[col] == src)
                        dataMap[col] = uint8_t(old);
                dataMap[dataMapFocus] = uint8_t(src);
            }
        } else if (mode == Sweep && dx) {
            test = clampParam(*b, unsigned(in),
                              snapStep(test, dx, b->rule[in].step, StepMode(b->rule[in].stepMode)));
            computeSweepCurve();
        } else if (mode == E24View && dx)
            test = snapStep(test, dx, b->rule[in].step, StepE24);
        else if (mode == E24View && k == KEY_F2 && e24Sug.hasSeries)
            test = (fabs(test - e24Sug.single / 1000.0) < 1e-6) ? e24Sug.sVal / 1000.0 : e24Sug.single / 1000.0;
        else if (mode == E24View && k == KEY_F3 && e24Sug.hasParallel)
            test = e24Sug.pVal / 1000.0;
        else if (mode == Run && out < 0 && (dx || k == KEY_F2)) {
            int nextOp = (int(casOp) + (dx ? dx : 1) + 8) % 8;
            if (makeCas(CasOp(nextOp)))
                casOp = CasOp(nextOp);
            else
                say(UI_TR("Op unsupported", "当前函数不支持该操作"));
        } else if (mode == Branches && dx)
            branch = (branch + dx + answers.n) % answers.n;
        else if (mode == CaseLoad && (dx || dy)) {
            const unsigned mask = b->caseTable->items[caseSel].paramMask;
            int count = 0;
            for (unsigned j = 0; j < MaxCaseParams; j++) count += (mask >> j) & 1u;
            const int last = count ? ((count - 1) / 4) * 4 : 0;
            offset += (dx ? dx : dy) * 4;
            if (offset < 0) offset = 0;
            if (offset > last) offset = last;
        }
        else if (mode == Plot) {
            int fnSlot=plotFn;
            bool fnMode=fnSlot>=0;
            if (fnMode && k == KEY_F4) {
                char expr[96];
                if (nativeExpr(b->rule[fnSlot].expr, false, expr)) {
                    PlotPreviewReq req{};
                    req.expr = expr;
                    req.degMode = b->angle == Deg;
                    req.lo = plotLo;
                    req.hi = plotHi;
                    double outA=NAN;
                    const int pr = openPlotPreviewEx(d, req, outA, outTraceX, outTraceY);
                    if (pr == 1)
                        return 1;
                    if (pr < 0)
                        say(UI_TR("Plot unavailable / RAM", "绘图不可用或内存不足"));
                } else
                    say(UI_TR("Sheet graph only for this formula", "此公式请使用活页绘图"));
            } else if (fnMode && dx) {
                double span = (plotHi > plotLo ? plotHi - plotLo : 4.0) * 0.25;
                plotLo += dx * span;
                plotHi += dx * span;
            } else if (fnMode && (k == KEY_PLUS || k == KEY_SUBTRACTION)) {
                double mid = 0.5 * (plotLo + plotHi);
                double half = 0.5 * (plotHi - plotLo) * (k == KEY_PLUS ? 0.5 : 2.0);
                if (half > 1e-4 && half < 1e6) {
                    plotLo = mid - half;
                    plotHi = mid + half;
                }
            } else if (!fnMode && (dx || dy)) {
                const int before=trace;
                const int next=trace+dx+dy;
                if (b->rows && (!heldNav || (next>=0 && next<b->rows)))
                    trace=next<0 ? b->rows-1 : next>=b->rows ? 0 : next;
                return trace==before ? TraceIdle : TraceMove;
            }
        } else if (mode == RcTrial && (dx || k == KEY_F2)) {
            int rIdx = findParam(*b, "R"), cIdx = findParam(*b, "C"), tR = findParam(*b, "tolR");
            double rTol = tR >= 0 ? b->rule[tR].value : 1.0;
            test = test == 2 ? 5 : 2;
            if (rIdx >= 0 && cIdx >= 0)
                rcCorners(b->rule[rIdx].value, b->rule[cIdx].value, rTol, test, low, high);
        } else if (mode == Review && dx)
            offset = dx < 0 ? 0 : 36;
        else if (mode == FitTrial && serial >= 0 && dy && b->rows)
            trial((serial + dy + b->rows) % b->rows);
    } else if (headerFocus) {
        if (dx || k == KEY_VIEWS) {
            int step = dx ? dx : 1;
            int nv = (int(c.view) + step + 4) % 4;
            if (nv == Table && !b->width)
                nv = (nv + step + 4) % 4;
            c.view = uint8_t(nv);
            if (c.view == Packs) {
                scan();
                pack = 0;
            }
        } else if (k == KEY_DOWN || k == KEY_ENTER)
            headerFocus = false;
    } else if (sh && k == KEY_F1 && !blocked) {
        c.view=Packs;scan();packDomain=FavDomain;pack=0;
        if (!filteredPackCount()) packDomain=DomAll;
    } else if (sh && k == KEY_VIEWS)
        mode = Help;
    else if (k == KEY_VIEWS || k == KEY_NUM || k == KEY_SYMB || k == KEY_PLOT) {
        if (k == KEY_SYMB) {
            mode = Review;
            offset = 0;
        } else if (k == KEY_PLOT) {
            int fnSlot = b->rule[c.focus].kind() == Fn ? c.focus : b->first(Fn);
            plotFn = c.view==Table ? -1 : fnSlot;
            plotParam=dependentPlotParam(plotFn);
            if (plotFn>=0 && b->rule[plotFn].aux==2) {problem(UI_TR("Use a 3D plot strip","请使用三维绘图块"));return -1;}
            computePlotRange(plotFn, plotLo, plotHi);
            mode = Plot;
            trace = c.row < b->rows ? c.row : 0;
        } else if (k == KEY_NUM && c.view == Table)
            c.form = !c.form;
        else {
            c.view = k == KEY_NUM ? uint8_t(Table) : uint8_t((c.view + 1) % 4);
            if (c.view == Table && !b->width)
                c.view = uint8_t(Cases);
            if (c.view == Packs) {
                scan();
                pack = 0;
            }
        }
        return CursorOnly;
    } else if (blocked && k == KEY_F5) {
        {
            auto status = load(*b, p);
            if (status != Success) {
                if (!builtIn(0, *b, p)) {
                    initBlank(*b);
                    p.compile(*b);
                }
                problem(UI_TR("Read error / archive kept", "读取错误，保留存档"));
            } else {
                blocked = false;
                which = b->first(Column);
            }
        }
    } else if (c.view == Cases) {
        handleCasesKey(k, digit, dx, dy, sh);
    } else if (c.view == Packs) {
        handlePacksKey(k, digit, dx, dy, sh);
        if (dy && mode == Browse) return CursorOnly;
    } else if (k == KEY_F5) {
        if (persist())
            say(UI_TR("Working copy saved", "工作页已保存"));
    } else if (sh && k == KEY_F4 && c.view == Page && !b->readonly && !blocked)
        sensitivity();
    else if (sh && k == KEY_F4 && c.view == Table) {
        tableStats = !tableStats;
    } else if (k == KEY_F4) {
        if (c.view == Table) tableStats = false;
        pin();
    }
    else if (c.view == Page && sh && dy && !b->readonly && !blocked) {
        int dst = c.focus + dy;
        if (dst >= 0 && dst < b->count && b->moveRule(c.focus, unsigned(dst))) {
            c.focus = uint8_t(dst);
            p.compile(*b);
            dirty = true;
            say(UI_TR("Row moved", "已移动行"));
        }
    } else if (c.view == Page && dy) {
        int pos = visiblePagePos(c.focus);
        unsigned vcnt = visiblePageCount();
        if (dy < 0 && pos == 0) {
            if(!heldNav)headerFocus = true;
        }
        else if (vcnt > 0) {
            if(heldNav && (pos+dy<0 || pos+dy>=int(vcnt)))return CursorOnly;
            int npos = (pos + dy + int(vcnt)) % int(vcnt);
            int slot = visiblePageSlot(unsigned(npos));
            if (slot >= 0)
                c.focus = uint8_t(slot);
        }
        return CursorOnly;
    } else if (c.view == Table && dy) {
        if (dy < 0 && c.row == 0) {
            if(!heldNav)headerFocus = true;
            return CursorOnly;
        }
        // Shift traverses one currently visible page, except a transient toast.
        const int span = (c.pin || tableStats) ? 5 : 7;
        int i = c.row + dy * (sh ? span : 1);
        c.row = uint16_t(i < 0 ? 0 : i >= Rows ? 255 : i > b->rows ? b->rows : i);
        if (repeat && b->width > 1 && c.row == b->rows)
            c.col = 1;
        return CursorOnly;
    } else if (c.view == Table && dx) {
        const int next=c.col+dx;
        if(!heldNav||(next>=0&&next<b->width))c.col=uint8_t((next+b->width)%b->width);
        return CursorOnly;
    } else if (b->readonly && !blocked && k == KEY_F1)
        mode = Export;
    else if (b->readonly || blocked)
        say(UI_TR("Read only", "只读"));
    else if (k == KEY_F1) {
        mode = Menu;
        menu = 0;
    } else if (c.view == Table) {
        if (k == KEY_F3) {
            if (sh) {
                for (int i = 1; i <= b->count; i++) {
                    int j = (which + i) % b->count;
                    if (b->rule[j].kind() == Column) {
                        which = j;
                        say(b->rule[j].name);
                        break;
                    }
                }
            } else if (c.row < b->rows)
                trial(c.row);
        } else if (k == KEY_ENTER && repeat && b->width > 1 && c.row == b->rows && c.col == 0) {
            c.col = 1;
        } else if (k == KEY_F2 || k == KEY_ENTER) {
            startEdit(false);
            return CursorOnly;
        } else if (digit >= 0 || k == KEY_DOT || k == KEY_NEGATIVE) {
            if (repeat && b->width > 1 && c.row == b->rows && c.col == 0)
                c.col = 1;
            startEdit(true);
            edit(k, digit);
            return CursorOnly;
        } else if (k == KEY_BACKSPACE && c.row < b->rows) {
            if (sh) {
                mode = Remove;
                preview();
                say(UI_TR("Record deleted", "已删除记录"));
            } else {
                b->set(c.row, c.col, NAN);
                dirty = true;
            }
        }
    } else if (r.kind() == Section && dx) {
        b->toggleFold(c.focus);
        dirty = true;
    } else if (r.kind() == Check && dx) {
        r.value = !r.value;
        b->revision++;
        b->edited = 1;
        dirty = true;
    } else if (sh && dx && r.kind() == Param && isfinite(r.value)) {
        in = c.focus;
        test = clampParam(*b, unsigned(in), snapStep(r.value, dx, r.step, StepMode(r.stepMode)));
        was = r.value;
        computeSweepCurve();
        mode = Sweep;
    } else if (sh && k == KEY_F2) {
        captureCurrentMeta();
    } else if (k == KEY_BACKSPACE && b->count > 1) {
        mode = DeleteRule;
        preview();
    } else if (k == KEY_F3) {
        in = r.kind() == Param ? c.focus : b->first(Param);
        out = output();
        if (in < 0 || out < 0 || p.external[out]) {
            problem(UI_TR("Need Param & Calc row", "需要参数与计算行"));
            return -1;
        }
        field = 0;
        draft[0] = 0;
        mode = Seek;
    } else if (k == KEY_ENTER && r.kind() == Section) {
        b->toggleFold(c.focus);
        dirty = true;
    } else if (k == KEY_ENTER && r.kind() == Strip) {
        engine();
    } else if (k == KEY_ENTER && r.kind() == Matrix) {
        ensureMatBuf();
        auto *m = b->matrixAt(c.focus);
        if (matBuf && m) {
            *matBuf = *m;
            matCursor = 0;
            mode = MatView;
        }
    } else if (k == KEY_ENTER && r.kind() == Check) {
        r.value = !r.value;
        b->revision++;
        b->edited = 1;
        dirty = true;
    } else if (k == KEY_F2 || (k == KEY_ENTER && r.kind() == Param)) {
        startEdit(false);
        if (mode == Edit) return CursorOnly;
    } else if (k == KEY_ENTER)
        mode = Review;
    else if (r.kind() == Param && (digit >= 0 || k == KEY_DOT || k == KEY_NEGATIVE)) {
        startEdit(true);
        edit(k, digit);
        return CursorOnly;
    }
    return -1;
}

static bool repeatable(const App &a,unsigned k,bool sh) {
    using namespace key_hold;
    if(a.mode==Edit)return k==KEY_BACKSPACE&&!sh || (k==KEY_LEFT||k==KEY_RIGHT)&&!sh;
    if(!arrow(k))return false;
    if(a.mode==PeriodicTable)return !a.ptDigits && !a.ptAlpha;
    if(a.mode==Vars)return !sh;
    if(a.mode==Plot)return !sh;
    if(a.mode==Sweep||a.mode==E24View)return !sh&&(k==KEY_LEFT||k==KEY_RIGHT);
    if(a.mode!=Browse||a.headerFocus)return false;
    switch(a.b->cursor.view) {
    case Page:return !sh&&vertical(k);
    case Table:return !sh||vertical(k);
    case Packs:return !sh&&vertical(k);
    case Cases:return !sh;
    default:return false;
    }
}
static bool fastRepeat(const App &a,unsigned k) {
    return a.mode==Vars || (a.mode==Browse && !a.headerFocus && key_hold::vertical(k) &&
        (a.b->cursor.view==Page||a.b->cursor.view==Packs));
}
static int drive(App &a) {
    key_hold::Hold hold;
    a.paint();
    for (;;) {
        SystemUICheckSuspendPoint();
        const auto &c = a.b->cursor;
        const App::Move from{c.view == Packs ? a.pack : c.view == Page ? c.focus : c.row,
                             c.col, a.shifted()};
        bool redraw = UIForceRefresh;
        bool traceOnly = !redraw && a.mode == Plot && a.plotFn < 0 && !a.message[0];
        bool reuse = !redraw && a.mode == Browse && !a.headerFocus && !a.blocked &&
                     !a.message[0] &&
                     (c.view == Page || c.view == Packs || (c.view == Table && !c.form));
        unsigned actions = 0;
        UIForceRefresh = false;
        if(redraw)hold.clear();
        if (a.shiftChord && !ll_vm_is_key_down(KEY_SHIFT)) {
            a.shiftChord = false;
            redraw = true;
            traceOnly = false;
        }
        uint32_t ev;
        while ((ev = ll_vm_pop_key()) != ~0U) {
            unsigned k = ev & 0xffff;
            if (a.reportStopKey && k == KEY_ON) {
                if (!(ev >> 16)) a.reportStopKey = false;
                continue;
            }
            if (!(ev >> 16)) {
                hold.release(k);
                if (k == KEY_SHIFT && a.shiftChord) {
                    a.shiftChord = false;
                    redraw = true;
                    traceOnly = false;
                }
                continue;
            }
            SystemNotifyUserActivity();
            const bool usedShift = a.shifted(), hadMessage = a.message[0];
            const Mode oldMode=a.mode;
            const bool oldHeader=a.headerFocus;
            const unsigned oldView=a.b->cursor.view,oldRow=a.b->cursor.row;
            const bool arm=repeatable(a,k,usedShift);
            int ret = a.key(k);
            hold.clear();
            if (k != KEY_SHIFT) {
                a.shift = false;
                a.shiftChord = usedShift && ll_vm_is_key_down(KEY_SHIFT);
            }
            if (ret >= 0)
                return ret;
            if(arm&&a.mode==oldMode&&a.headerFocus==oldHeader&&a.b->cursor.view==oldView)
                hold.arm(k,usedShift);
            ++actions;
            reuse &= k == KEY_SHIFT || (ret == CursorOnly && key_hold::arrow(k));
            const bool trace = ret==TraceMove || ret==TraceIdle;
            traceOnly &= trace && !usedShift && !hadMessage;
            if (ret==CursorOnly) {
                if (oldRow!=a.b->cursor.row) a.p.moveRow(*a.b,a.b->cursor.row);
            } else if (!trace && k!=KEY_SHIFT) a.p.update(*a.b,a.b->cursor.row);
            redraw |= ret!=TraceIdle || hadMessage || usedShift;
        }
        if (a.reportStopKey && !ll_vm_is_key_down(KEY_ON))
            a.reportStopKey = false;
        const unsigned k=hold.poll(fastRepeat(a,hold.key));
        if(k!=key_hold::None&&repeatable(a,k,hold.shifted)) {
            const bool hadMessage=a.message[0];
            const unsigned oldRow=a.b->cursor.row;
            const Mode oldMode=a.mode;
            const bool oldHeader=a.headerFocus;
            const unsigned oldView=a.b->cursor.view;
            SystemNotifyUserActivity();
            a.heldNav=true;
            const int ret=a.key(k);
            a.heldNav=false;
            if(ret>=0)return ret;
            if(a.mode!=oldMode||a.headerFocus!=oldHeader||a.b->cursor.view!=oldView)hold.clear();
            ++actions;
            reuse &= ret == CursorOnly && key_hold::arrow(k);
            const bool trace=ret==TraceMove || ret==TraceIdle;
            traceOnly &= trace && !hadMessage;
            if(ret==CursorOnly) {if(oldRow!=a.b->cursor.row)a.p.moveRow(*a.b,a.b->cursor.row);}
            else if (!trace) a.p.update(*a.b,a.b->cursor.row);
            redraw |= ret!=TraceIdle || hadMessage;
        }
        if (redraw && !(traceOnly && a.paintScatterTrace())) {
            reuse &= actions <= 1 && !a.headerFocus && a.mode == Browse && !a.message[0];
            a.paint(reuse ? &from : nullptr);
        }
        if (SystemCheckAutoPowerOff())
            return 1;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
}

bool run(UI_Display *d, const char *path, const Capture *history) {
    auto *a = (App *)calloc(1, sizeof(App));
    auto *b = retained ? retained : allocBook();
    if (!a || !b) {
        free(a);
        if (b != retained)
            freeBook(b);
        UI_Modal::drawCard(d, "Sheet", "RAM", "");
        vTaskDelay(pdMS_TO_TICKS(750));
        return false;
    }
    auto prev = ds::activeApp();
    uint8_t sub = ds::activeSub();
    ds::setActiveApp(ds::AppId::Sheet);
    a->b = b;
    a->d = d;
    a->history = history;
    a->kind = a->plotFn = -1;
    a->targetFc = 1000.0;
    auto status = retained ? Success : load(*b, a->p);
    if (status != Success) {
        if (!builtIn(0, *b, a->p)) {
            initBlank(*b);
            a->p.compile(*b);
            a->say(UI_TR("Template unavailable", "模板不可用"));
        }
        if (status != Absent) {
            a->blocked = true;
            a->problem(UI_TR("Read error / archive kept", "读取错误，保留存档"));
        }
    } else {
        if (retained)
            a->p.compile(*b);
        else
            ds::takePendingTag(ds::Tag::SheetRef, restore, b);
    }
    retained = nullptr;
    if (b->count > 0 && b->cursor.focus == 0 && b->rule[0].kind() == Section) {
        int firstItem = a->visiblePageSlot(1);
        if (firstItem >= 0)
            b->cursor.focus = uint8_t(firstItem);
    }
    a->which = b->first(Column);
    favorite_store::load(a->favorites, *b);
    if (b->cursor.view == Packs)
        a->scan();
    a->p.update(*b, b->cursor.row);
    if (!a->blocked) {
        if (history) {
            a->error = a->sel.inspect(*history);
            a->locked = a->error;
            a->bind();
        } else if (path)
            a->open(-1, path);
    }
    int off = drive(*a);
    free(a->scatter); // release transient pixels before session allocation
    a->scatter=nullptr;
    if (!a->blocked) {
        if (off) {
            // Defer the single Sheet save to performShutdown's flushRetained()
            // so unwritable/aged NAND is never written twice or stalled 600 ms.
            retained = a->b;
            ds::registerCapture(ds::kSlotSheet, capture, flushRetained);
        } else if (!a->persist()) {
            retained = a->b;
            ds::registerCapture(ds::kSlotSheet, capture, flushRetained);
            a->paint();
            vTaskDelay(pdMS_TO_TICKS(600));
        } else {
            freeBook(a->b);
        }
    } else
        freeBook(a->b);
    freeBook(a->next);
    free(a->pyRes);
    free(a->matBuf);
    free(a->scatter);
    free(a->packList);
    free(a);
    if (!off)
        ds::setActiveApp(prev, sub);
    return off != 0;
}

bool runWithSnippet(UI_Display *d, const Snippet &snip, bool appendToActive) {
    // No live callers currently. Fail closed for unsupported table captures and
    // unsaved retained state; never replace either with a partial snippet.
    if (snip.hasTable || retained)
        return false;
    Book *bk = allocBook();
    Program *pg = (Program *)calloc(1, sizeof(Program));
    if (!bk || !pg) {
        freeBook(bk);
        free(pg);
        return false;
    }
    const auto status = load(*bk, *pg);
    bool ok = status == Success || status == Absent;
    if (ok && !appendToActive && status == Success) {
        char path[64];
        ok = exportNew(*bk, path) == Success;
    }
    if (ok && (!appendToActive || status == Absent)) {
        initBlank(*bk, "pin", (ui_language_zh ? "收入活页" : "Pinned Sheet"));
        bk->count = 1;
        bk->cursor.focus = 0;
    }
    if (ok) {
        Rule r{};
        r.setKind(snip.kind);
        ok = copy(r.name, snip.name) && copy(r.unit, snip.unit) && copy(r.expr, snip.expr);
        r.value = snip.value;
        if (snip.kind == Param) r.step = 1;
        ok = ok && bk->addRule(bk->count, r) && !pg->compile(*bk) && save(*bk) == Success;
    }
    freeBook(bk);
    free(pg);
    if (!ok) {
        UI_Modal::drawCard(d, "Sheet", UI_TR("Capture failed", "收入活页失败"), UI_TR("Original kept", "保留原页"));
        vTaskDelay(pdMS_TO_TICKS(750));
        return false;
    }
    return run(d, nullptr, nullptr);
}
} // namespace sheet
