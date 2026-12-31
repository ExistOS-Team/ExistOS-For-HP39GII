#include "../sheet/SheetHost.h"
#include "CalcPyMatrix.h"
#include "CalcInternal.h"
#include "CalcWorkbenchSession.h"
#include "CalcDataPreview.h"
#include "CalcSpectrumApp.h"
#include "CalcCalibration.h"
#include "CalcReplicateFit.h"
#include "CalcLabBookPaint.h"
#include "CalcLabArchive.h"
#include "CalcLabCsv.h"
#include "CalcCsvInspect.h"
#include <initializer_list>

namespace calc_internal {

static_assert(sizeof(CalQuery) <= sizeof(GridEditor::modalScratch), "CalQuery fits in modalScratch");
static_assert(sizeof(calc_stats::RepFit) <= sizeof(GridEditor::modalScratch), "RepFit fits in modalScratch");

bool ensureBook(CalcState *st) {
    if (!st->book) {
        void *p = malloc(sizeof(lab_book::Book));
        if (!p) { setToast(st, UI_TR("No RAM for worksheet","数据表内存不足")); return false; }
        st->book = new(p) lab_book::Book{};
        st->book->loadBlocked = lab_archive::load(*st->book) == CalcLoadStatus::Failed;
        if(!st->book->loadBlocked)restoreDataMetaOnFirstOpen(st);
    }
    return true;
}

bool showBook(CalcState *st, DataReturnTarget ret) {
    if (!ensureBook(st)) return false;
    closePopup(st);
    st->grid = GridEditor{};
    st->grid.role = GridRole::Workbook;
    st->grid.returnTarget = ret;
    st->popup = POPUP_LIST;
    st->shift = st->alpha = 0;
    st->toast_until_ms = 0;
    if (st->book->loadBlocked) setToast(st, UI_TR("Read failed. Save locked","读取失败，不可保存"));
    else if (st->book->selection==lab_book::Selection::Unavailable)
        setToast(st, UI_TR("Fit selection unreadable","排除记录读取失败"));
    else if (st->book->originTagLost && st->book->model == unsigned(lab_model::Model::Linear))
        setToast(st, UI_TR("Model tag unavailable; linear","模型标记异常，使用线性"));
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

bool showBook(CalcState *st) {
    DataReturnTarget ret = DataReturnTarget::Calc;
    if (st->popup == POPUP_DESK)
        ret = st->desk.returnsToDesktop() ? DataReturnTarget::Desktop : DataReturnTarget::Calc;
    else if (gridPopup(st->popup))
        ret = st->grid.returnTarget;
    return showBook(st, ret);
}

// Keep Files preview outside GridEditor's union: cancel/refuse cannot wipe
// a pending Data draft or another tool's parked scene. Only a fully parsed
// stage and an explicit F5/ENTER may move observations into the empty book.
static bool filesTargetReady(CalcState *st){
    return st->activeWork==1&&st->popup==POPUP_LIST&&st->grid.role==GridRole::Workbook&&
           st->book&&st->book->acceptsFreshTable()&&!st->grid.pending&&
           st->grid.dataModal==DataSubModal::None&&!st->book->drop&&
           (!st->book->columnState||(!st->book->columnState->preview&&!st->book->columnState->undo));
}
// Files may open a previously parked empty Data book after a PC has
// changed the virtual/physical volume. Verify its on-disk identity again
// before accepting a RAM stage; never assume an old empty view is current.
static lab_csv::Status verifyFilesTarget(const lab_book::Book &b){
    using S=lab_csv::Status;
    auto *current=new(std::nothrow) lab_book::Book{};
    if(!current)return S::Memory;
    const auto status=lab_archive::load(*current);
    const bool same=status!=CalcLoadStatus::Failed&&!current->n&&
       b.storedId==current->storedId&&(!b.storedId||
       (b.storedGeneration==current->storedGeneration&&b.storedCrc==current->storedCrc));
    delete current;return same?S::OK:S::Protected;
}
const char *filesImportError(lab_csv::Report r,char (&msg)[80]){
    using S=lab_csv::Status;
    switch(r.status){
    case S::NoFile:return UI_TR("File not found","未找到源文件");
    case S::Io:return UI_TR("File read not confirmed","文件读取未确认");
    case S::Full:return UI_TR("Limit: 256 rows, 4 columns","上限：256 行，4 列");
    case S::Memory:return UI_TR("Not enough RAM","内存不足");
    case S::Protected:return UI_TR("Need a saved, empty Data table","需要已保存的空数据表");
    case S::Empty:return UI_TR("No numeric observations","没有数值观测");
    case S::Stopped:return UI_TR("Read stopped; table kept","读取已停止，数据保留");
    case S::Format:
        if(r.col)snprintf(msg,sizeof(msg),ui_language_zh?UI_UTF8_MARK "格式或数值错误：第%u行 第%u列":"Format/number: row %u col %u",unsigned(r.row),unsigned(r.col));
        else if(r.row)snprintf(msg,sizeof(msg),ui_language_zh?UI_UTF8_MARK "格式或数值错误：第%u行":"Format/number: row %u",unsigned(r.row));
        else return UI_TR("Need .csv or .tsv","需 .csv 或 .tsv 文件");
        return msg;
    default:return UI_TR("Import unavailable","无法导入");
    }
}
static void drawFilesImport(UI_Display *d,const lab_book::Book *stage,lab_csv::Report r,
                            const lab_csv::Preview &info,unsigned column,bool rangeAllowed,bool rangeOom){
    using S=lab_csv::Status;
    char line[80],val[32];
    d->beginFrame();d->fillBand(0,0,256,127,UI_COL_WHITE);UI_Chrome::topBar(d);
    UI_Chrome::titleStatus(d,UI_TR("Files > Data","文件 > 数据"),UI_TR("Preview","预览"));
    const bool ready=r.status==S::OK&&stage;
    if(ready){
        snprintf(line,sizeof(line),ui_language_zh?UI_UTF8_MARK "%u行 %u列 / %u缺测":"%u rows x %u cols / %u missing",unsigned(stage->n),unsigned(info.width),unsigned(info.missing));
        d->draw_text_raw(5,16,12,UI_COL_INK,-1,line);
        snprintf(line,sizeof(line),ui_language_zh?UI_UTF8_MARK "空表 A-%c  当前列 %c (%u/%u)":"Empty Data A-%c   %c (%u/%u)",char('A'+info.width-1),char('A'+column),column+1,unsigned(info.width));
        d->draw_text_raw(5,30,12,UI_COL_INK,-1,line);
        unsigned lines=1;
        if(info.header){
            // Tagged Unicode label, wrapped on glyph boundaries. At most 64
            // UTF-8 bytes fits three lines; short titles give remaining space
            // to actual data, not to a gray placeholder or a clipped title.
            line[0]=0x1f;strcpy(line+1,info.label[column]);
            const char *header=*info.label[column]?line:UI_TR("(blank header)","（空标题）");
            lines=0;UI_Chrome::flowText(nullptr,header,12,UI_COL_INK,8,42,240,12,lines,0,3);
            if(lines>3)lines=3;if(!lines)lines=1;
            UI_Chrome::rowFocus(d,4,42,248,12*lines,true);
            unsigned drawn=0;UI_Chrome::flowText(d,header,12,UI_COL_INK,8,42,240,12,drawn,0,lines);
        }else{
            UI_Chrome::rowFocus(d,4,42,248,12,true);
            d->draw_text_raw(8,42,12,UI_COL_INK,-1,UI_TR("Row 1 = data (no header)","第1行是数据，无标题"));
        }
        for(unsigned i=0;i<4-lines&&i<stage->n;++i){
            const double v=stage->value(i,column);
            if(std::isnan(v))strcpy(val,"--");else calc_decimal::format(val,v,17);
            if(!i)snprintf(line,sizeof(line),ui_language_zh?UI_UTF8_MARK "首值: %s":"First: %s",val);
            else snprintf(line,sizeof(line),ui_language_zh?UI_UTF8_MARK "第%u行: %s":"Row %u: %s",i+1,val);
            d->draw_text_raw(5,45+12*(lines+i),12,UI_COL_INK,-1,line);
        }
        UI_Chrome::descriptionBand(d,info.header?UI_TR("Row 1 labels/units: source only","首行标题、单位仅留源文件"):
                                      UI_TR("Blank fields remain missing","空字段仍为缺测"),nullptr,false);
    }else{
        char why[80];unsigned lines=0;
        UI_Chrome::flowText(d,filesImportError(r,why),12,UI_COL_INK,8,34,240,13,lines,0,3,true);
        if(r.status==S::Format)d->draw_text_centered(4,63,248,12,UI_COL_MUTED,-1,
            UI_TR("Decimals; quotes; fields <=64 bytes","十进制数、引号、字段最多64字节"));
        if(info.width)d->draw_text_centered(4,78,248,12,UI_COL_MUTED,-1,info.header?
            UI_TR("Row 1 treated as header","第1行按标题处理"):UI_TR("Row 1 treated as data","第1行按数据处理"));
        UI_Chrome::descriptionBand(d,UI_TR("Source and current Data kept","源文件与现有数据均保留"),nullptr,true);
    }
    if(rangeOom)UI_Chrome::descriptionBand(d,UI_TR("No RAM; Data unchanged","内存不足，现有数据未改变"),nullptr,true);
    const char *keys[]={info.width?UI_TR("Header","标题"):nullptr,
        ready&&column?UI_TR("Prev","前列"):nullptr,
        ready&&column+1<info.width?UI_TR("Next","后列"):nullptr,rangeAllowed?UI_TR("Range","范围"):nullptr,
        ready?UI_TR("Import","导入"):nullptr,UI_TR("Cancel","取消")};
    UI_SoftBar::paint(d,keys);d->endFrame();
}
__attribute__((noinline,section(".ui_cold_text")))
int importFilesBook(UI_Display *disp,CalcState *st,const char *path){
    using namespace lab_csv;
    auto *stage=filesTargetReady(st)?new(std::nothrow) lab_book::Book{}:nullptr;
    Report report{filesTargetReady(st)?Status::Memory:Status::Protected,0,0};
    Preview info{};Header mode=Header::Automatic;unsigned column=0;
    const uint32_t mediaEpoch=UIMediaResumeEpoch;bool stale=false;
    auto parse=[&](){report=preview(*stage,path,mode,info,[](){SystemUICheckSuspendPoint();return ll_vm_is_key_down(KEY_ON)!=0U;});column=0;};
    if(stage)parse();
    bool shifted=false,rangeOom=false;int result=0;
    drawFilesImport(disp,stage,report,info,column,!stale&&SystemFSIsMounted(),rangeOom);
    for(;;){
        SystemUICheckSuspendPoint();
        if(SystemCheckAutoPowerOff()){result=-1;break;}
        const bool mediaChanged=!stale&&(UIMediaResumeEpoch!=mediaEpoch||!SystemFSIsMounted());
        if(mediaChanged){
            // A real lifecycle resume can include a removable-media handoff.
            // A simple screen refresh must not discard a valid stage.
            stale=true;if(stage)stage->clear();info=Preview{};report={Status::Io,0,0};column=0;
        }
        if(UIForceRefresh||mediaChanged){UIForceRefresh=false;drawFilesImport(disp,stage,report,info,column,!stale&&SystemFSIsMounted(),rangeOom);}
        const uint32_t ev=ll_vm_pop_key();
        if(ev==0xffffffffU){vTaskDelay(pdMS_TO_TICKS(10));continue;}
        if(!(ev>>16))continue;
        const unsigned key=ev&0xffffU;SystemNotifyUserActivity();
        if(key==KEY_SHIFT){shifted=!shifted;continue;}
        if(key==KEY_ON||key==KEY_F6||key==KEY_APPS||key==KEY_HOME){if(key==KEY_ON&&shifted)result=-1;break;}
        shifted=false;rangeOom=false;
        if(key==KEY_F4&&!stale&&SystemFSIsMounted()){
            const auto ret=inspectCsv(disp,path,report.status==Status::OK?stage:nullptr,info,column,mode);
            rangeOom=ret==CsvReturn::Memory;
            if(ret==CsvReturn::Files||ret==CsvReturn::Shutdown){result=ret==CsvReturn::Shutdown?-1:0;break;}
            if(ret==CsvReturn::Stale){
                stale=true;if(stage)stage->clear();info=Preview{};report={Status::Io,0,0};column=0;
            }else if(UIMediaResumeEpoch!=mediaEpoch||!SystemFSIsMounted())continue;
        }else if(stage&&info.width&&key==KEY_F1){mode=info.header?Header::None:Header::First;parse();}
        else if(report.status==Status::OK){
            if((key==KEY_F2||key==KEY_LEFT)&&column)--column;
            else if((key==KEY_F3||key==KEY_RIGHT)&&column+1<info.width)++column;
            else if(key==KEY_F5||key==KEY_ENTER){
                // Apply the identical staged snapshot that was presented;
                // no second file read, no disk writes, no implicit cell commit.
                if(!SystemFSIsMounted())report={Status::Io,0,0};
                else if(!filesTargetReady(st))report={Status::Protected,0,0};
                else {
                    report={verifyFilesTarget(*st->book),0,0};
                    if(report.status==Status::OK&&SystemFSIsMounted()&&UIMediaResumeEpoch==mediaEpoch){
                        st->book->takeFreshTable(*stage);setToast(st,UI_TR("Imported; unsaved","已导入，未保存"));result=1;break;
                    }
                    if(report.status==Status::OK)report={Status::Io,0,0};
                    // After a target identity mismatch or media change the
                    // user must return to Files; neither F1 nor F5 can retry
                    // against the same stale workspace.
                    stage->clear();info=Preview{};column=0;
                }
            }else continue;
        }else continue;
        drawFilesImport(disp,stage,report,info,column,!stale&&SystemFSIsMounted(),rangeOom);
    }
    delete stage;
    while(ll_vm_pop_key()!=0xffffffffU){}
    return result;
}

bool importBookColumn(CalcState *st, const double *v, unsigned count) {
    const bool fromPicker = st->popup == POPUP_LIST && st->grid.role == GridRole::ImportFromList;
    // Return from the list picker with the reason for refusal, rather than
    // replacing every error with "choose empty column".
    auto refuse = [st,fromPicker](const char *msg) {
        if (fromPicker) showBook(st);
        setToast(st,msg);
        return false;
    };
    if (!v || !count || count > lab_book::rows)
        return refuse(UI_TR("Need numeric list","需要数值列表"));
    if (!ensureBook(st)) return false;
    auto &b = *st->book;
    if (b.loadBlocked) return refuse(UI_TR("Read failed. Save locked","读取失败，不可保存"));
    // A parked Data draft is not an observation. In particular, invoking
    // "Use" on a Calc history card must not perform an implicit cell commit.
    if (b.dirty || b.editingCell)
        return refuse(UI_TR("Finish Data cell edit first","请先完成数据格编辑"));
    // Native lists and complete Calc results contain finite real values.
    // Keep that source contract although the shared transaction also supports
    // explicitly missing Python observations.
    for (unsigned i = 0; i < count; ++i)
        if (!std::isfinite(v[i])) return refuse(UI_TR("Need numeric list","需要数值列表"));
    if (!b.emptyColumn(b.col))
        return refuse(UI_TR("Choose an empty table column","请选择空数据列"));
    // Same atomic path as Python: never overwrite observations and reset
    // stale Type-B uncertainty for this new series of measurements only.
    if (!b.importEmptyColumn(b.col,v,count))
        return refuse(UI_TR("No RAM; data unchanged","内存不足，数据未改"));
    return showBook(st);
}

bool openBookColumn(CalcState *st, bool group) {
    auto &b = *st->book;
    if (!b.commit() || !b.n) return false;
    const unsigned r = b.repeating() ? b.repeatRow : b.row, c = group ? b.ycol : b.col;
    if (group && (r >= b.n || !std::isfinite(b.value(r, b.xcol)))) return false;
    lab_model::Moments m{};
    for (unsigned i = 0; i < b.n; ++i) {
        if (group && b.value(i, b.xcol) != b.value(r, b.xcol)) continue;
        double v = b.value(i, c);
        if (std::isfinite(v) && !lab_model::admissible(v)) {
            setToast(st, UI_TR("Outside safe measurement range","超出测量范围"));
            return false;
        }
        m.add(v);
    }
    b.measures = m.finish(b.ub[c]);
    b.choice = c;
    b.page = 2;
    b.resultSel = 3;
    b.measureGrouped = group;
    st->dirty_mask = CALC_DIRTY_FULL;
    return true;
}

bool bookDecisionPending(const CalcState *st) {
    return st->popup == POPUP_LIST && st->grid.role == GridRole::Workbook &&
           st->grid.dataModal == DataSubModal::None && st->book &&
           (st->book->drop || st->book->page == 9 || st->book->page == 15);
}

bool drawBookDelta(UI_Display *disp, CalcState *st) {
    if (st->popup == POPUP_LIST && st->grid.role == GridRole::Workbook &&
        st->grid.dataModal == DataSubModal::None && st->book &&
        !st->grid.pending && !st->toast_until_ms) {
        return lab_book::gridDelta(disp, *st->book, st->old_focus, st->old_scroll);
    }
    return false;
}

static const char *calStatus(calc_stats::CalStatus status) {
    using S = calc_stats::CalStatus;
    switch (status) {
    case S::Ok: return UI_TR("In fitted range","拟合范围内");
    case S::Outside: return UI_TR("Extrapolation: outside fitted range","超出拟合范围");
    case S::Invalid: return UI_TR("Enter a real number","请输入实数");
    case S::NoFit: return UI_TR("Need distinct X values","X至少两个不同值");
    case S::NoInverse: return UI_TR("No stable inverse (zero slope)","斜率为零或过小");
    default: return UI_TR("Outside numeric range","超出数值范围");
    }
}

// The worksheet prediction is from the selected model, X/Y columns and
// temporary exclusions. The compensated small OLS path remains available
// for its exact linear domain. It is never substituted for a quadratic,
// through-origin or transformed fit.
static bool smallNativeLine(const lab_book::Book &b) {
    return b.model==unsigned(lab_model::Model::Linear) && b.n<=24 && !b.excludedCount();
}

static bool invertibleModel(const lab_book::Book &b) {
    return b.model==unsigned(lab_model::Model::Linear) || b.model==unsigned(lab_model::Model::Origin);
}

static calc_stats::CalStatus calibrationValue(const CalcState *st, const CalQuery &q, double &value) {
    using S=calc_stats::CalStatus;
    double input;
    if (!study::parseDecimal(q.input,input)) return S::Invalid;
    if(q.nativeLine)return calc_stats::calibrate(st->grid.report,q.inverse,input,value);
    const auto &f=st->book->analysis;
    if(!f.valid)return S::NoFit;
    if(!q.inverse){
        value=f.predict(input);
    }else{
        const bool origin=lab_model::throughOrigin(f.model);
        const double m=origin?f.beta[0]:f.beta[1], offset=origin?0:f.beta[0];
        if(!invertibleModel(*st->book)||m==0||(!origin&&fabs(m)<=64*DBL_EPSILON*fabs(offset)))return S::NoInverse;
        value=f.center+f.scale*((input/f.yScale-offset)/m);
    }
    if(!std::isfinite(value))return S::Range;
    const double x=q.inverse?value:input;
    return x<q.xMin||x>q.xMax?S::Outside:S::Ok;
}

__attribute__((noinline)) void startBookCalibration(CalcState *st) {
    auto &ed=st->grid;
    if(!st->book)return;
    auto &b=*st->book; CalQuery q{};
    q.nativeLine=smallNativeLine(b)&&b.readReport(ed.report);
    if(q.nativeLine){q.xMin=ed.report.x.low;q.xMax=ed.report.x.high;}
    else{
        if(!b.analysis.valid){setToast(st,UI_TR("Need valid fit","需要有效拟合"));return;}
        q.xMin=HUGE_VAL;q.xMax=-HUGE_VAL;
        for(unsigned i=0;i<b.n;++i)if(!b.isExcluded(i)&&b.paired(i)){
            const double x=b.value(i,b.xcol);q.xMin=fmin(q.xMin,x);q.xMax=fmax(q.xMax,x);
        }
    }
    q.fresh=true;
    memcpy(ed.modalScratch, &q, sizeof(q));
    ed.dataModal = DataSubModal::Calibration;
    st->alpha = 0;
    st->toast_until_ms = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

__attribute__((noinline)) void calibrationKey(CalcState *st, uint32_t key) {
    auto &ed = st->grid;
    CalQuery q;
    memcpy(&q, ed.modalScratch, sizeof(q));
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (key == KEY_F6 || key == KEY_ON) { ed.dataModal = DataSubModal::None; return; }
    if (key == KEY_F1 || key == KEY_F2) {
        const bool next = key == KEY_F2;
        if (next && !invertibleModel(*st->book)) return;
        if (q.inverse != next) { q.inverse = next; q.input[0] = 0; q.fresh = true; }
    } else if (key == KEY_F3 || (st->shift && key == KEY_RIGHTBRACKET)) {
        const auto r = transfer::field(key == KEY_F3 ? lastCard(st) : st->clipboard, q.input);
        if (r >= transfer::Read::ExactText) q.fresh = true;
        setToast(st, transfer::feedback(r, ui_language_zh));
    } else if (key == KEY_F4 || key == KEY_F5 || key == KEY_ENTER || (st->shift && key == KEY_LEFTBRACKET)) {
        double value;
        const auto status = calibrationValue(st, q, value);
        if (status != calc_stats::CalStatus::Ok && status != calc_stats::CalStatus::Outside) {
            setToast(st, calStatus(status));
            return;
        }
        if (key == KEY_F4 || key == KEY_LEFTBRACKET) {
            setToast(st, transfer::number(st->clipboard, value) ? UI_TR("Copied","已复制") : UI_TR("Outside Calc range","超出计算范围"));
        } else {
            char token[32];
            if (!transfer::literal(value, token)) setToast(st, UI_TR("Outside Calc range","超出计算范围"));
            else handoffFailure(st,handoffStudyText(st,token));
        }
        return;
    } else {
        const auto e = study::decimal(q.input, q.fresh, key);
        if (e != study::Error::None)
            setToast(st, e == study::Error::Full ? UI_TR("Field full","输入栏已满") : UI_TR("Check number","请检查数值"));
    }
    memcpy(ed.modalScratch, &q, sizeof(q));
}

__attribute__((noinline)) void startBookRepFit(CalcState *st) {
    auto &ed = st->grid;
    if(!st->book)return;
    auto &b=*st->book;
    calc_stats::RepFit v;
    if(smallNativeLine(b)&&b.readReport(ed.report)){
        v=calc_stats::replicateFit(ed.report);
    }else{
        const auto &f=b.analysis;
        if(!f.valid){setToast(st,UI_TR("Need valid fit","需要有效拟合"));return;}
        if(lab_model::logY(f.model)){
            setToast(st,UI_TR("F test needs original-Y fit","此模型不适用失拟F"));return;
        }
        v.groups=f.groups;v.rows=f.used;v.worst=f.worstLevel;
        v.parameters=uint8_t(lab_model::parameterCount(f.model));
        if(std::isfinite(f.noise))v.noise=sqrt(f.noise);
        if(std::isfinite(f.lack))v.lack=sqrt(f.lack);
        using S=calc_stats::RepStatus;
        if(v.groups<=v.parameters)v.state=S::Levels;
        else if(v.rows<=v.groups)v.state=S::Repeats;
        else if(!std::isfinite(v.noise)||!std::isfinite(v.lack))v.state=S::Range;
        else if(v.noise==0)v.state=S::NoNoise;
        else if(!std::isfinite(f.f))v.state=S::Range;
        else if(f.worstLevel==256&&v.lack!=0)v.state=S::Near;
        else{
            chance::Distribution law;chance::Tails tails;
            if(law.init(chance::Law::Fisher,v.groups-v.parameters,v.rows-v.groups)&&law.tails(f.f,tails)&&tails.upper>0){
                v.f=f.f;v.p=tails.upper;v.state=S::Ok;
            }
        }
    }
    memcpy(ed.modalScratch, &v, sizeof(v));
    ed.dataModal = DataSubModal::RepFit;
    st->toast_until_ms = 0;
    st->dirty_mask = CALC_DIRTY_FULL;
}

__attribute__((noinline)) void repFitKey(CalcState *st, uint32_t key) {
    auto &ed = st->grid;
    calc_stats::RepFit v;
    memcpy(&v, ed.modalScratch, sizeof(v));
    st->dirty_mask = CALC_DIRTY_FULL;
    st->toast_until_ms = 0;
    if (key == KEY_F6 || key == KEY_ON) {
        if (v.help) v.help = false;
        else { ed.dataModal = DataSubModal::None; return; }
    } else if (key == KEY_F1) {
        v.help = !v.help;
    } else if (!v.help && (key == KEY_DOWN || key == KEY_F2 || key == KEY_UP)) {
        v.focus = study::cycle(v.focus, key == KEY_UP ? -1 : 1, 4);
    } else if (!v.help && key == KEY_F5 && st->book && v.worst < st->book->n) {
        st->book->focus(v.worst, st->book->ycol);
        st->book->page = 0;
        ed.dataModal = DataSubModal::None;
        return;
    } else if (!v.help && (key == KEY_F4 || key == KEY_ENTER)) {
        const double val = v.selected();
        if (!std::isfinite(val)) { setToast(st, UI_TR("No valid result","无有效结果")); return; }
        if (key == KEY_F4) {
            setToast(st, transfer::number(st->clipboard, val) ? UI_TR("Copied","已复制") : UI_TR("Outside Calc range","超出计算范围"));
            return;
        }
        char t[32];
        if (!transfer::literal(val, t))setToast(st, UI_TR("Outside Calc range","超出计算范围"));
        else handoffFailure(st,handoffStudyText(st,t));
        return;
    }
    memcpy(ed.modalScratch, &v, sizeof(v));
}

static __attribute__((noinline)) void drawCalibration(UI_Display *disp, const CalcState *st) {
    const auto &ed=st->grid;
    CalQuery q;
    memcpy(&q, ed.modalScratch, sizeof(q));
    char low[32], high[32], range[72], out[32];
    double value;
    const auto status = calibrationValue(st, q, value);
    const bool ok = status == calc_stats::CalStatus::Ok || status == calc_stats::CalStatus::Outside;
    if (ok) calc_decimal::format(out, value, 17);
    else strcpy(out, "·");
    calc_decimal::format(low, q.xMin, 8);
    calc_decimal::format(high, q.xMax, 8);
    snprintf(range, sizeof(range), "X: %s .. %s", low, high);
    const datum::FieldSpec fields[3] = {
        {q.inverse ? "Y =" : "X =", q.input, "", true, q.fresh, int(strlen(q.input))},
        {q.inverse ? "X =" : "Y =", out, "", false, false, -1},
        {UI_TR("Domain","范围"), range, "", false, false, -1}
    };
    datum::FormView::drawForm(disp, fields, 3, 0, 0, 52, calStatus(status), status != calc_stats::CalStatus::Ok);
}

static __attribute__((noinline)) void drawRepFit(UI_Display *d, const GridEditor &ed) {
    calc_stats::RepFit v;
    memcpy(&v, ed.modalScratch, sizeof(v));
    study::Paint a{d};
    char t[72];
    using R = UI_Chrome::FullRows;
    d->fillBand(0, 14, 256, 98, UI_COL_WHITE);
    if (v.help) {
        const char *row[] = {
            UI_TR("Use known, identical X values","相同已知X数值为一组"),
            UI_TR("Independent Y; common variance","Y重复测量独立且等方差"),
            UI_TR("Normal errors for F and p","F与p需正态误差"),
            UI_TR("Small p: evidence against model","p小提示模型不合适"),
            UI_TR("No auto-rejection of any row","不会自动删除数据")
        };
        for (unsigned j = 0; j < 5; ++j) a.label(8, R::at(j)+2, 240, row[j], UI_COL_INK, 12);
        return;
    }
    snprintf(t, sizeof(t), UI_TR("%u X / %u rows","%u组 / %u行"), unsigned(v.groups), unsigned(v.rows));
    a.label(8, R::at(0)+2, 240, t, UI_COL_TEXT);
    const char *tag[] = {UI_TR("Repeat SD","组内标准差"), UI_TR("Lack-of-fit RMS","失拟均方根"), "F", UI_TR("p (upper)","p (右尾)")};
    const double values[] = {v.noise, v.lack, v.f, v.p};
    for (unsigned j = 0; j < 4; ++j) {
        const int y = R::at(j+1);
        UI_Chrome::rowFocus(d, 4, y, 248, 16, j == v.focus);
        if (j == 2) {
            if (v.groups > v.parameters && v.rows > v.groups) snprintf(t, sizeof(t), "F (%d,%u)", int(v.groups)-v.parameters, unsigned(v.rows-v.groups));
            else strcpy(t, "F (n/a)");
            a.label(8, y+2, 114, t, UI_COL_HELP, 12);
        } else a.label(8, y+2, 114, tag[j], UI_COL_HELP, 12);
        char value[32];
        if (std::isfinite(values[j])) calc_decimal::format(value, values[j], 12);
        else strcpy(value, "·");
        a.label(126, y+2, 121, value, UI_COL_INK, 12);
    }
    using S = calc_stats::RepStatus;
    const char *hint =
        v.state == S::Levels ? UI_TR("Need more distinct X levels","需要更多不同X组") :
        v.state == S::Repeats ? UI_TR("Need a repeated measurement at X","需要同一X的重复读数") :
        v.state == S::NoNoise ? UI_TR("Zero repeat scatter: F undefined","组内标准差为零，F无定义") :
        v.state == S::Near ? UI_TR("Near rounding limit: F withheld","接近舍入精度，不报告F") :
        v.state == S::Range ? UI_TR("Outside numeric range","超出数值范围") :
        UI_TR("Replicated observations at same X","相同X的重复观测");
    UI_Chrome::descriptionBand(d,hint);
}

static __attribute__((noinline)) bool drawCardGridSlots(UI_Display *disp, CalcState *st, bool moving) {
    const GridEditor &ed = st->grid;
    const CalcGrid &g = ed.data;
    const bool canPick = !ed.confirm && !ed.pending && !ed.inputError;
    if (!canPick) moving = false;
    const bool loading = ed.pending && g.cmd == GRID_INDEX;
    if (loading) {
        disp->fillBand(0, 14, 256, 98, UI_COL_WHITE);
        disp->draw_text_centered(0, 52, 256, 12, UI_COL_MUTED, -1, UI_TR("Reading slots...","正在读取…"));
        return true;
    }
    using M = datum::MenuMetrics;
    if (!moving) {
        disp->fillBand(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, UI_COL_WHITE);
        disp->draw_vline(M::col2DivX, M::top + 2, M::top + 5 * M::rowH - 3, UI_COL_GROUP);
    }
    if(moving) {disp->endFrame();disp->beginFrame();}
    const int old=st->old_focus,cur=g.slot;
    const bool far=moving&&old>=0&&old<9&&abs((old>>1)-(cur>>1))+abs((old&1)-(cur&1))>1;
    for (unsigned i = 0; i < 9; ++i) {
        if (moving && int(i) != old && i != g.slot) continue;
        const int col = int(i & 1), row = int(i >> 1);
        const int x = col ? M::col2RightX : M::col2LeftX;
        const int y = M::rowAt(row);
        const bool sel = (i == g.slot && canPick);
        char name[4] = { char(g.matrix ? 'M' : 'L'), char('1' + i), 0 };
        char right[12];
        const unsigned size = g.sizes[i];
        if (!size) strcpy(right, "--");
        else if (size == 255) strcpy(right, "?");
        else if (g.matrix) snprintf(right, sizeof(right), "%ux%u", size / 8, size % 8);
        else snprintf(right, sizeof(right), "%u", size);
        datum::StandardMenu::drawRow(disp, x, y, M::col2W, sel, canPick ? char('1' + i) : 0, name, right);
        if(far&&int(i)==(old<cur?old:cur)){disp->endFrame();disp->beginFrame();}
    }
    if(moving) {disp->endFrame();disp->beginFrame();}
    const unsigned size = g.sizes[g.slot];
    char desc[48];
    const char *description =
        ed.role == GridRole::ExportToList ? UI_TR("Empty list destination","空列表目标") :
        ed.role == GridRole::ImportFromList ? UI_TR("Source list","来源列表") :
        ed.historyStage ? UI_TR("Preview before save","保存前预览") :
        size == 255 ? UI_TR("Outside editor limits","超出编辑范围") : nullptr;
    if (!description) {
        if (!size) {
            description = g.matrix
                ? UI_TR("Empty matrix (F5/1-9 to create)","空矩阵槽（按 F5 或 1-9 新建）")
                : UI_TR("Empty list (F5/1-9 to create)","空列表槽（按 F5 或 1-9 新建）");
        } else if (g.matrix) {
            snprintf(desc, sizeof(desc), UI_TR("M%u: %ux%u (max 5x5)","M%u：%ux%u（最多 5x5）"),
                     unsigned(g.slot) + 1, size / 8, size % 8);
            description = desc;
        } else {
            snprintf(desc, sizeof(desc), UI_TR("L%u: %u item(s) (max 24)","L%u：%u 项（最多 24）"),
                     unsigned(g.slot) + 1, size);
            description = desc;
        }
    }
    UI_Chrome::descriptionBand(disp, description, nullptr, false);
    if(moving) {disp->endFrame();disp->beginFrame();}
    return false;
}

// Matrix focus, exact-value band, and bracket geometry are independent.
// Restore only the cells whose focus/value changed; neighbouring cells
// share one damage rectangle, separated cells do not. The value band is
// drawn first so an independent header update can naturally join it.
static __attribute__((noinline)) void drawMatrixCell(UI_Display *disp,const GridEditor &m,unsigned r,unsigned c,unsigned base,bool selected) {
    using R=UI_Chrome::FullRows;
    constexpr int inner=7,width=242;
    const CalcGrid &g=m.data;
    const int x=inner+int(c)*width/g.cols,end=inner+int(c+1)*width/g.cols;
    const int cw=end-x,y=R::at(r-base+1);
    UI_Chrome::rowFocus(disp,x,y,cw-1,15,selected);
    const char *v=g.cells[5*r+c][0]?g.cells[5*r+c]:"0";
    char shortValue[42];
    const char *visible=study::Paint::numberViewport(v,cw-6,shortValue);
    const int len=int(strlen(visible))*6;
    disp->draw_text_raw(end-3-len,y+4,8,UI_COL_INK,-1,visible);
}

static __attribute__((noinline)) void drawCardMatrix(UI_Display *disp,CalcState *st,bool moving) {
    using R=UI_Chrome::FullRows;
    const GridEditor &m=st->grid;
    const CalcGrid &g=m.data;
    const bool blocked=m.confirm||m.pending||m.inputError;
    const unsigned base=st->toast_until_ms&&g.rows==5&&m.r==4?1:0,limit=st->toast_until_ms?4:5;
    const unsigned shown=g.rows-base<limit?g.rows-base:limit;
    constexpr int left=3,right=252;
    if(st->toast_until_ms||blocked) moving=false;
    if(!moving) {
        disp->fillBand(0,14,256,98,UI_COL_WHITE);
        if(shown) {
            const int top=R::at(1)+1,bottom=R::at(shown)+13;
            disp->draw_vline(left,top,bottom,UI_COL_INK);
            disp->draw_vline(right,top,bottom,UI_COL_INK);
            disp->draw_hline(left,left+3,top,UI_COL_INK);
            disp->draw_hline(right-3,right,top,UI_COL_INK);
            disp->draw_hline(left,left+3,bottom,UI_COL_INK);
            disp->draw_hline(right-3,right,bottom,UI_COL_INK);
        }
    }
    // Selected coordinate plus original, unclipped input, not the cell
    // approximation. No live CAS evaluation on cursor movement.
    disp->fillBand(0,R::at(0),256,15,UI_COL_SURFACE);
    const char *v=g.cells[5*m.r+m.c];
    snprintf(st->scratch,sizeof(st->scratch),"(%d,%d)  %s",m.r+1,m.c+1,*v?v:"0");
    disp->draw_text_clipped(7,R::glyph(0,8),242,8,UI_COL_INK,-1,st->scratch);
    if(moving) {
        disp->endFrame();disp->beginFrame();
        const int oldr=st->old_focus/5,oldc=st->old_focus%5;
        if(st->old_focus>=0&&oldr<g.rows&&oldc<g.cols&&
           (oldr!=m.r||oldc!=m.c)) {
            drawMatrixCell(disp,m,unsigned(oldr),unsigned(oldc),0,false);
            // A one-cell gap or diagonal spans at least twice the idle
            // pixels of a neighbouring pair of cells.
            if(abs(oldr-m.r)+abs(oldc-m.c)>1) {
                disp->endFrame();disp->beginFrame();
            }
        }
        drawMatrixCell(disp,m,unsigned(m.r),unsigned(m.c),0,true);
        // The caller may also be changing the softkey strip (e.g. SHIFT).
        // Do not stretch the cell damage rectangle across untouched rows.
        disp->endFrame();disp->beginFrame();
    } else {
        for(unsigned r=base;r<base+shown;++r)
            for(unsigned c=0;c<g.cols;++c)
                drawMatrixCell(disp,m,r,c,base,int(r)==m.r&&int(c)==m.c&&!blocked);
    }
}

static __attribute__((noinline)) void drawCardList(UI_Display *disp, CalcState *st, bool moving) {
    GridEditor &l = st->grid;
    const auto &g = l.data;
    constexpr int y0 = UI_Chrome::FullRows::at(1), pitch = UI_Chrome::FullRows::pitch, h = pitch-1, n = 5;
    const bool reflow = !moving || l.painted_rows != g.rows || st->old_scroll != l.scroll;
    l.painted_rows = g.rows;
    if (reflow) {
        disp->fillBand(0, UI_CONTENT_Y, 256, UI_CONTENT_H, UI_COL_WHITE);
        snprintf(st->scratch, sizeof(st->scratch), "L%u%s (%u)", unsigned(g.slot)+1, l.dirty ? "*" : "", unsigned(g.rows));
        disp->draw_text_raw(5, 15, 12, UI_COL_INK, -1, st->scratch);
        disp->draw_text_clipped(108, 15, 143, 12, UI_COL_MUTED, -1, UI_TR("F1 add; F2 delete","F1 添加 F2 删除"));
    }
    for (int i = 0; i < n; ++i) {
        const int idx = l.scroll + i, y = y0 + i*pitch;
        if (idx >= g.rows) break;
        const bool sel = idx == l.r && !l.confirm && !l.pending && !l.inputError;
        if (!reflow && !sel && idx != st->old_focus) continue;
        UI_Chrome::rowFocus(disp, 5, y, 242, h, sel);
        snprintf(st->scratch, sizeof(st->scratch), "[%d]  %s", idx+1, *g.cells[idx] ? g.cells[idx] : "_");
        disp->draw_text_clipped(9, y+3, 232, 8, UI_COL_INK, -1, st->scratch);
    }
    if (g.rows > n && reflow) disp->drawListScroll( y0, pitch*n, g.rows, n, l.scroll);
}

void drawDataTopBar(UI_Display *disp, const CalcState *st, int max_left) {
    const GridEditor &ed = st->grid;
    if (st->popup == POPUP_LIST && ed.role == GridRole::Workbook && st->book) {
        const char *identity = UI_TR("Data","数据");
        if (ed.dataModal != DataSubModal::None) {
            const char *title = ed.dataModal == DataSubModal::Calibration ? UI_TR("Query","拟合求值") : UI_TR("Fit check","重复失拟");
            char context[48];
            const char *model=lab_book::modelLabel(st->book->model);
            // UI_TR owns the single leading UTF-8 mark; do not embed a second marker between words.
            if(UIFontIsLabel(model)) model=UIFontLabelStart(model);
            snprintf(context, sizeof(context), "%s %s n=%u", title,model,unsigned(st->book->analysis.used));
            calcHeader(disp, st, identity, context, max_left);
            return;
        }
        const auto &b = *st->book;
        if (workbookViewTabs(st)) {
            const char *tabs[3] = {UI_TR("Table","数据表"), UI_TR("Stats","统计"), UI_TR("Fit","拟合")};
            const unsigned active = b.page == 12 ? 1U : b.page == 1 ? 2U : 0U;
            UI_Chrome::segmentedHeader(disp, identity, tabs, 3, active, b.tabFocused, max_left);
            return;
        }
        // Most typing transitions land right here. Page zero has only
        // one compact status string; do not format/measure it three times.
        if(!b.page){
            char status[48];lab_book::status(b,status);
            calcHeader(disp,st,identity,status,max_left);return;
        }
        int pillRight = max_left;
        if (lab_book::isDatumMenuPage(b.page)) {
            const auto src = lab_book::menuForPage(b);
            pillRight = datum::StandardMenu::drawPagePill(disp, src, b.menuSel, max_left);
        }
        char status[48], context[80];
        lab_book::status(b, status);
        const char *page = lab_book::title(b);
        if (*status) snprintf(context, sizeof(context), "%s %s", page, status[0] == 0x1f ? status+1 : status);
        else snprintf(context, sizeof(context), "%s", page);
        int budget = calcContextStop(st, pillRight) - UI_Chrome::margin - 7 - disp->measure_text_px(identity, 12);
        const char *shown = context;
        if (disp->measure_text_px(context, UIFontIsLabel(context) ? 12 : 8) > budget)
            shown = (b.page==3||b.page==5||b.page==14||b.page==12||b.page==18||b.page==19||!b.page) && *status ? status : page;
        calcHeader(disp, st, identity, shown, pillRight);
        return;
    }
    const bool matrixPage = st->popup == POPUP_MATRIX;
    const char *title = matrixPage ? UI_TR("Matrix","矩阵") : UI_TR("List","列表");
    char context[32]{};
    if (matrixPage && ed.editing) {
        const auto &g = ed.data;
        snprintf(context, sizeof(context), "M%u%s %ux%u", unsigned(g.slot)+1, ed.dirty ? "*" : "", unsigned(g.rows), unsigned(g.cols));
    }
    calcHeader(disp, st, title, context, max_left);
}

void fillDataSoftkeys(const CalcState *st, const char **labels, int &active_idx) {
    (void)active_idx;
    const GridEditor &ed = st->grid;
    const bool mat = ed.data.matrix;
    if (ed.role == GridRole::Workbook && !ed.confirm && !ed.inputError && st->book) {
        if (ed.dataModal == DataSubModal::RepFit) {
            calc_stats::RepFit v;
            memcpy(&v, ed.modalScratch, sizeof(v));
            labels[0] = v.help ? UI_TR("Result","结果") : UI_TR("Help","说明");
            if (!v.help) {
                labels[1] = UI_TR("Next","下项");
                if (std::isfinite(v.selected())) labels[3] = UI_TR("Copy","复制");
                if (v.worst < st->book->n) labels[4] = UI_TR("Row","原行");
            }
            labels[5] = UI_TR("Back","返回");
            return;
        }
        if (ed.dataModal == DataSubModal::Calibration) {
            labels[0] = "X>Y";
            if(invertibleModel(*st->book)) labels[1] = "Y>X";
            labels[2] = UI_TR("Last","末项");
            labels[3] = UI_TR("Copy","复制");
            labels[4] = UI_TR("ToCalc","到计算");
            labels[5] = UI_TR("Back","返回");
            return;
        }
        const auto &b = *st->book;
        labels[5] = UI_TR("Back","返回");
        if (b.drop) { labels[4] = UI_TR("Delete","删除"); labels[5] = UI_TR("Cancel","取消"); }
        else if (b.page == 15) { labels[4] = UI_TR("Clear","清空"); labels[5] = UI_TR("Cancel","取消"); }
        else if (b.page==25){spectrumSoftkeys(b,labels);}
        else if (b.page==26){labels[4]=UI_TR("Save","保存");}
        else if (b.page == 16) { labels[4] = UI_TR("Sort","排序"); }
        else if (b.page == 22) { labels[4] = UI_TR("Open","打开"); }
        else if (b.page == 20 || b.page == 21 || b.page == 23 || b.page == 24) { labels[4] = UI_TR("Open","打开"); }
        else if (b.page == 1) {
            if(b.selection==lab_book::Selection::Unavailable)return;
            // Zero-maze flat Fit dashboard softkeys
            labels[0]=UI_TR("Model","换模型");
            labels[1]=UI_TR("Comp.","横评");
            labels[2]=UI_TR("SE","参数SE");
            labels[3]=UI_TR("Resid","残差");
            labels[4]=UI_TR("Graph","绘图");
        }
        else if (b.page == 10) { labels[1]=UI_TR("Comp.","横评"); labels[4]=UI_TR("Use","选用"); }
        else if (b.page == 12) {
            labels[0]=UI_TR("Col","换列");
            labels[1]=UI_TR("Uncert","测量");
            labels[2]=UI_TR("Test","检验");
            labels[3]=UI_TR("Graph","绘图");
            labels[4]=UI_TR("Calc","计算");
        }
        else if (b.page == 17) { labels[4]=UI_TR("Check","预览"); }
        else if (b.page == 18) {
            if (b.studyState && b.studyState->fits[b.menuSel].valid) {
                labels[2]=UI_TR("Graph","绘图");
                labels[3]=UI_TR("SE","参数SE");
                labels[4]=UI_TR("Use","选用");
            }
        }
        else if (b.page == 19) {
            labels[0]=UI_TR("Query","求值");
            if(!lab_model::logY(b.analysis.model))labels[1]=UI_TR("RepFit","失拟");
            labels[4]=st->shift?UI_TR("Define","定义"):UI_TR("ToCalc","到计算");
        }
        else if (b.page == 13) { labels[4]=UI_TR("Open","打开"); }
        else if (b.page == 2) { labels[0]=b.measureGrouped?UI_TR("Column","整列"):UI_TR("Model","模型"); labels[1]=UI_TR("At X","固定X"); labels[2]=UI_TR("Test","检验"); labels[3]=UI_TR("Set uB","设uB"); labels[4]=UI_TR("Send","发送"); }
        else if (b.page == 3) { if(b.row<b.n)labels[0]=UI_TR("DelRow","删行"); labels[2]=UI_TR("Copy","复制列"); if(b.columnState&&b.columnState->undo)labels[3]=UI_TR("Undo","撤销"); labels[4]=UI_TR("Open","打开"); }
        else if (b.page == 8) { labels[0]="A"; labels[1]="B"; labels[2]="C"; labels[3]="D"; labels[4]=UI_TR("Check","预览"); }
        else if (b.page == 9 || b.page == 4) { labels[4]=UI_TR("Apply","应用"); }
        else if (b.page == 5) {
            labels[0]=UI_TR("Theory","理论");
            if(b.analysis.valid)labels[1]=UI_TR("Max|e|","峰值");
            labels[2]=b.paired(b.row)&&b.isExcluded(b.row)?UI_TR("Restore","恢复"):UI_TR("Exclude","排除");
            labels[3]=UI_TR("Plot e","残差图");
            labels[4]=UI_TR("Send","发送");
        }
        else if (b.page == 14) {
            labels[1]=UI_TR("Max|e|","峰值");
            labels[2]=b.paired(b.row)&&b.isExcluded(b.row)?UI_TR("Restore","恢复"):UI_TR("Exclude","排除");
            labels[3]=UI_TR("Rows","逐行");
            labels[4]=UI_TR("Send","发送");
        }
        else if (b.editingCell) {
            // Stable cell-edit softkeys
            labels[0]="+/-";
            labels[1]="E";
            labels[2]=UI_TR("Miss","缺失");
            labels[3]=UI_TR("Clear","清除");
            labels[4]=UI_TR("OK","确定");
            labels[5]=UI_TR("Cancel","取消");
        }
        else {
            // Stable non-morphing Table nav softkeys
            labels[0]=UI_TR("Cols","列操作");
            labels[1]=UI_TR("Rows","行操作");
            labels[2]=UI_TR("Graph","绘图");
            labels[3]=UI_TR("File","文件");
            labels[4]=b.repeating()?UI_TR("End","结束"):UI_TR("Edit","编辑");
        }
    } else if (ed.inputError) {
        labels[5] = UI_TR("Edit","编辑");
    } else if (ed.confirm) {
        labels[4] = ed.confirm == GRID_PROMPT_OMIT ? UI_TR("Omit","忽略") : ed.editing ? UI_TR("Drop","放弃") : UI_TR("Clear","清空");
        labels[5] = ed.confirm == GRID_PROMPT_OMIT ? UI_TR("Edit","编辑") : UI_TR("Cancel","取消");
    } else if (!ed.pending && (ed.role == GridRole::ImportFromList || ed.role == GridRole::ExportToList)) {
        labels[4] = ed.role == GridRole::ExportToList ? UI_TR("Save","保存") : UI_TR("Import","导入");
        labels[5] = UI_TR("Back","返回");
    } else if (ed.historyStage == 1 && !ed.pending) {
        labels[4] = UI_TR("Review","预览");
        labels[5] = UI_TR("Cancel","取消");
    } else if (!ed.pending) {
        labels[0] = !ed.editing ? (st->shift ? UI_TR("Paste","粘贴") : UI_TR("Edit","编辑")) : mat ? (st->shift ? UI_TR("Row-","删行") : UI_TR("Row+","加行")) : st->shift ? UI_TR("Insert","插入") : UI_TR("Add","添加");
        labels[1] = !ed.editing ? (st->shift ? UI_TR("Last","末项") : UI_TR("Clear","清空")) : mat ? (st->shift ? UI_TR("Col-","删列") : UI_TR("Col+","加列")) : UI_TR("Del","删除");
        labels[2] = mat && ed.editing && !st->shift ? "i" : UI_TR("Tools","工具");
        const bool save_first = ed.editing && (ed.dirty || !ed.data.sizes[ed.data.slot]);
        labels[3] = save_first ? "S+Ins" : UI_TR("Ins","插入");
        labels[4] = ed.editing && !st->shift ? UI_TR("Save","保存") : save_first ? "S+Eval" : UI_TR("Eval","求值");
        labels[5] = UI_TR("Back","返回");
    }
}

void drawDataPopup(UI_Display *disp, CalcState *st, bool moving) {
    const GridEditor &ed = st->grid;
    if (st->popup == POPUP_LIST && ed.role == GridRole::Workbook && st->book) {
        if (ed.dataModal == DataSubModal::Calibration) drawCalibration(disp, st);
        else if (ed.dataModal == DataSubModal::RepFit) drawRepFit(disp, ed);
        else if(st->book->page==25)drawSpectrum(disp,*st->book);
        else lab_book::draw(disp, *st->book);
    } else if (!ed.editing) {
        if (drawCardGridSlots(disp, st, moving)) return;
    } else if (st->popup == POPUP_MATRIX) {
        drawCardMatrix(disp, st, moving);
    } else if (st->popup == POPUP_LIST) {
        drawCardList(disp, st, moving);
    }
    if (ed.confirm || ed.pending || ed.inputError) {
        char name[3];
        ed.data.name(name);
        if (ed.inputError) {
            copyStrSafe(st->scratch, sizeof(st->scratch), ed.inputError);
            st->grid.errorShown = true;
        } else if (ed.confirm == GRID_PROMPT_OMIT) {
            snprintf(st->scratch, sizeof(st->scratch), UI_TR("%s[%d] blank. Omit gaps?","%s[%d] 为空。跳过空白项？"), name, ed.r+1);
        } else {
            snprintf(st->scratch, sizeof(st->scratch), ed.confirm ?
                     (ed.editing ? UI_TR("Discard changes to %s?","不保存对 %s 的更改？") : UI_TR("Clear %s?","清空 %s？")) :
                     (ed.data.cmd == GRID_STATS ? UI_TR("Stats %s...  ON: Stop","正在统计 %s；ON 停止") :
                      ed.data.cmd == GRID_SAVE || ed.data.cmd == GRID_CLEAR ? UI_TR("Saving %s...","正在保存 %s") : UI_TR("Loading %s...","正在读取 %s")), name);
        }
        if (ed.inputError || ed.confirm) {
            const char *heading = ed.inputError ? UI_TR("Check the value","检查数值") :
                ed.confirm == GRID_PROMPT_OMIT ? UI_TR("Blank entries","空白项") :
                ed.editing ? UI_TR("Unsaved changes","未保存的更改") : UI_TR("Clear slot","清空存储项");
            UI_Modal::drawCard(disp, heading, st->scratch, nullptr);
        } else {
            constexpr int x = 14, y = 42, w = 228, h = 38;
            UI_Chrome::sheet(disp, x, y, w, h);
            UI_Chrome::sheetTitle(disp, x, y, w, UI_TR("Working","处理中"));
            disp->draw_text_centered(x+6, y+19, w-12, 12, UI_COL_INK, -1, st->scratch);
        }
        if (ed.confirm == GRID_PROMPT_OMIT) st->grid.omit_shown = true;
    }
}


// Wave 3B/3D handoff hook: Data Stats -> F3 Test opens Probability | Test picker pre-linked to `col`.
void openProbTestForColumn(CalcState *st, unsigned col) {
    if (!st || col >= 4) return;
    if (!stashWork(st)) { setToast(st, UI_TR("Open Prob -> Test","请在概率应用中选检验")); return; }
    closePopup(st);
    openDesk(st);
    if (st->popup != POPUP_DESK) return;
    st->activeWork = 5; // Probability app slot
    st->desk.fromDesktop = true;
    study::openProbabilityTestFromData(st->desk, 0, true);
    st->desk.sheet.inference.pick(col);
    if (st->book) st->desk.sheet.inference.previewAvailability(st->book);
    st->dirty_mask = CALC_DIRTY_FULL;
}

} // namespace calc_internal

/* ============================================================================
 * Python Data & Matrix Bridge
 * ============================================================================ */
using namespace calc_internal;

static lab_book::Book *parkedWorksheet(){
    if(!hotCalc||!hotCalc->engine.isDormant()||!hotCalc->book||
       hotCalc->book->dirty||hotCalc->book->loadBlocked)return nullptr;
    return hotCalc->book;
}
int sheet::dataMask(uint8_t (&mask)[32]){
    const auto *b=parkedWorksheet();
    if(!b||b->selection==lab_book::Selection::Unavailable)return -1;
    static_assert(sizeof(b->excluded)==sizeof(mask),"Data mask width");
    memcpy(mask,b->excluded,sizeof(mask));
    return b->n;
}
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::fitLinearBridge(unsigned n,const double (*rows)[4],const uint8_t *excluded,int toggle,
                            double &slope,double &intercept,uint16_t &count){
    FitSummary s{};
    if(!fitModelBridge(n,rows,0,1,excluded,toggle,uint8_t(lab_model::Model::Linear),s)||!s.valid)return false;
    slope=s.coeff[1];intercept=s.coeff[0];count=s.used;
    return true;
}
static bool sheetFitSummary(lab_model::ObservationView &v,unsigned xc,unsigned yc,
                            int toggle,uint8_t model,sheet::FitSummary &out) {
    out={};
    if(!v.n||v.n>256||xc>=4||yc>=4||xc==yc||model>=lab_model::modelCount)return false;
    uint8_t mask[32];
    if(unsigned(toggle)<v.n){
        memcpy(mask,v.mask,sizeof(mask));mask[unsigned(toggle)>>3]^=uint8_t(1u<<(toggle&7)); v.mask=mask;
    }
    const auto f=lab_model::fit(v,xc,yc,lab_model::Model(model));
    if(!f.valid||!f.originalValid)return false;
    for(unsigned j=0;j<4;++j)out.coeff[j]=f.coeff[j];
    out.r2=f.r2;out.rmse=f.rmse;out.used=f.used;out.model=model;out.valid=true;return true;
}
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::fitModelBridge(unsigned n,const double (*rows)[4],unsigned xc,unsigned yc,
                           const uint8_t *excluded,int toggle,uint8_t model,sheet::FitSummary &out){
    if(!rows||!excluded||n>256){out={};return false;}
    lab_model::ObservationView v;v.n=n;v.mask=excluded;
    for(unsigned i=0;i<n;i+=16)v.block[i/16]=rows+i;
    return sheetFitSummary(v,xc,yc,toggle,model,out);
}
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::fitBookBridge(const sheet::Book &b,unsigned xc,unsigned yc,int toggle,uint8_t model,sheet::FitSummary &out){
    static_assert(sheet::BlockRows==16 && sheet::MaxCols==4 && sheet::BlockCount==16 &&
                  sizeof(sheet::Record)==4*sizeof(double),"raw row layout");
    static_assert(alignof(sheet::Record)>=alignof(double),"double-aligned rows");
    if(b.rows>256){out={};return false;}
    lab_model::ObservationView v;v.n=b.rows;v.mask=b.excluded;
    for(unsigned i=0;i<(b.rows+15u)/16u;++i)v.block[i]=b.dataBlocks[i]?*b.dataBlocks[i]:nullptr;
    return sheetFitSummary(v,xc,yc,toggle,model,out);
}

extern "C" int CalcReadDataColumn(unsigned column,unsigned row,double *out){
    const auto *b=parkedWorksheet();
    if(!b||column>=lab_book::cols)return out?0:-1;
    if(!out)return b->n;
    if(row>=b->n)return 0;
    *out=b->value(row,column);return 1;
}
extern "C" int CalcDataColumnStatus(unsigned column){
    const auto *b=parkedWorksheet();
    if(!b||column>=lab_book::cols)return -1;
    for(unsigned row=0;row<b->n;++row)if(isfinite(b->value(row,column)))return 1;
    return 0;
}
extern "C" int CalcApplyDataColumn(unsigned column,const double *values,unsigned rows){
    const int status=CalcDataColumnStatus(column);
    if(status)return status;
    auto *b=parkedWorksheet();
    return b&&b->importEmptyColumn(column,values,rows)?0:2;
}

extern "C" int CalcPyMatrixSelection(void){return pythonMatrixSelection;}
extern "C" void CalcPySelectMatrix(unsigned n){if(n<=9)pythonMatrixSelection=uint8_t(n);}
static bool matrixDraftConflict(const CalcState *st,unsigned slot){
    const auto conflict=[slot](const GridEditor &ed){
        return ed.data.matrix&&ed.data.slot==slot&&
            (ed.editing||ed.pending||ed.confirm||ed.historyStage||
             (ed.ops.active&&(ed.ops.view==workbook::View::Destination||ed.ops.view==workbook::View::Saving)));
    };
    if(gridPopup(st->popup)&&conflict(st->grid))return true;
    for(const auto *p:st->scene)if(p&&gridPopup(p->popup)&&conflict(*reinterpret_cast<const GridEditor*>(p->payload)))return true;
    return false;
}
static int pythonMatrixRequest(CalcGrid &g){
    auto *st=hotCalc;
    // A previously parked CAS must be fully idle and clean. Starting its
    // worker only here in the Python foreground cannot overlap the script VM.
    if(!st||!st->engine.isDormant()||st->engine.needsStore()||!rootReady(st)||
       (g.cmd!=GRID_INDEX&&matrixDraftConflict(st,g.slot))||!st->engine.start())return PYMAT_UNAVAILABLE;
    auto &cas=st->engine;
    while(cas.isRunning()&&!cas.isReady()){SystemUICheckSuspendPoint();vTaskDelay(1);}
    const bool submitted=cas.beginGrid(g,st->deg_mode);
    if(submitted)while(cas.isBusy()){SystemUICheckSuspendPoint();vTaskDelay(1);}
    const bool received=submitted&&cas.takeGrid(&g);
    if(received&&g.error==GRID_OK&&g.cmd==GRID_PY_WRITE){
        // Existing catalogs are retained across Apps. Update only metadata;
        // never replace an unrelated draft or read result with this mailbox.
        auto refresh=[&g](GridEditor &ed){if(ed.data.matrix)memcpy(ed.data.sizes,g.sizes,sizeof(g.sizes));};
        if(gridPopup(st->popup))refresh(st->grid);
        for(auto *p:st->scene)if(p&&gridPopup(p->popup))refresh(*reinterpret_cast<GridEditor*>(p->payload));
        for(int slot=0;slot<CALC_PLOT_SLOTS;++slot)
            if(cas.plotUsesCas(slot))invalidatePlotSlot(st,slot);
        syncOverflowView(st,true);
    }
    cas.park();
    if(!received||!cas.parked())return PYMAT_UNAVAILABLE;
    switch(g.error){
        case GRID_OK:return PYMAT_OK;
        case GRID_OCCUPIED:return PYMAT_OCCUPIED;
        case GRID_NOT_REAL:case GRID_BAD_CELL:case GRID_BAD_SHAPE:return PYMAT_TYPE;
        case GRID_PRECISION:case GRID_TOO_LONG:case GRID_SLOT_LIMIT:return PYMAT_PRECISION;
        case GRID_NO_MEMORY:return PYMAT_MEMORY;
        case GRID_IO:case GRID_RESTORE_FAILED:return PYMAT_STORAGE;
        default:return PYMAT_UNAVAILABLE;
    }
}
// Called once when opening Python's source picker, never from paint or arrow
// movement. GRID_INDEX inspects shape only; actual finite/type/precision
// and draft checks are repeated at Run on the real selected input.
extern "C" void CalcPyMatrixIndex(uint8_t out[9]){
    if(!out)return;memset(out,254,9);
    auto *st=hotCalc;if(!st||!st->engine.isDormant()||st->engine.needsStore()||!rootReady(st))return;
    auto *g=new(std::nothrow) CalcGrid{};if(!g)return;
    g->cmd=GRID_INDEX;g->matrix=true;
    if(pythonMatrixRequest(*g)==PYMAT_OK){memcpy(out,g->sizes,9);for(unsigned j=0;j<9;++j)if(matrixDraftConflict(st,j))out[j]=253;}
    delete g;
}
extern "C" int CalcPyReadMatrix(CalcPyMatrix *m){
    if(!m||m->slot>=9)return PYMAT_UNAVAILABLE;
    GridBox g;if(!g)return PYMAT_MEMORY;
    g->cmd=GRID_PY_READ;g->matrix=true;g->slot=m->slot;
    const int status=pythonMatrixRequest(*g);
    if(status)return status;
    if(!g->rows)return PYMAT_EMPTY;
    m->rows=g->rows;m->cols=g->cols;
    memcpy(m->values,g->cells,sizeof(double)*g->rows*g->cols);
    return PYMAT_OK;
}
static int pythonMatrixWrite(CalcPyMatrix *m,bool preview){
    if(!m||m->slot>=9||!m->rows||!m->cols||m->rows>5||m->cols>5)return PYMAT_TYPE;
    GridBox g;if(!g)return PYMAT_MEMORY;
    g->cmd=preview?GRID_PY_PREVIEW:GRID_PY_WRITE;g->matrix=true;g->slot=m->slot;g->rows=m->rows;g->cols=m->cols;
    const size_t bytes=sizeof(double)*g->rows*g->cols;
    memcpy(g->cells,m->values,bytes);
    const int status=pythonMatrixRequest(*g);
    if(status||!preview)return status;
    memcpy(m->values,g->cells,bytes);m->rounded=g->sizes[0];
    return PYMAT_EMPTY;
}
extern "C" int CalcPyPrepareMatrix(CalcPyMatrix *m){return pythonMatrixWrite(m,true);}
extern "C" int CalcPyApplyMatrix(CalcPyMatrix *m){return pythonMatrixWrite(m,false);}
__attribute__((noinline,section(".ui_cold_text")))
int sheet::matrixSyncRead(uint8_t slot,double (&v)[25],uint8_t &r,uint8_t &c){
    if(slot<1||slot>9)return PYMAT_UNAVAILABLE;
    CalcPyMatrix m{};m.slot=uint8_t(slot-1);
    const int st=CalcPyReadMatrix(&m);
    if(st!=PYMAT_OK)return st;
    r=m.rows;c=m.cols;memcpy(v,m.values,sizeof(v));
    return PYMAT_OK;
}
__attribute__((noinline,section(".ui_cold_text")))
int sheet::matrixSyncWrite(uint8_t slot,const double (&v)[25],uint8_t r,uint8_t c){
    if(slot<1||slot>9||!r||!c||r>5||c>5)return PYMAT_TYPE;
    CalcPyMatrix m{};m.slot=uint8_t(slot-1);m.rows=r;m.cols=c;memcpy(m.values,v,sizeof(v));
    int st=CalcPyPrepareMatrix(&m);
    if(st!=PYMAT_EMPTY)return st;
    // The Python UI separately reviews quantized values before applying.
    // Sheet has no such review: do not silently publish a different matrix.
    if(m.rounded)return PYMAT_PRECISION;
    return CalcPyApplyMatrix(&m);
}
