// Optional, read-only review of an instrument/experiment export. No active
// Data workspace, mutable source file, file handle or disk cache is kept.
#include "CalcInternal.h"
#include "CalcCsvInspect.h"
#include <new>
namespace calc_internal {
namespace {
using namespace lab_csv;
struct Inspection {
    Preview info{};
    Range limits{};
    Report report{Status::Empty,0,0};
    Header mode=Header::Automatic;
    unsigned column=0;
    bool stale=false;
};
static void draw(UI_Display *d,const Inspection &v,bool full,bool paintKeys) {
    const auto r=v.report;const bool ready=r.status==Status::OK;
    const auto &info=v.info;const unsigned c=v.column;
    d->beginFrame();
    if(full){UI_Chrome::topBar(d);UI_Chrome::titleStatus(d,"CSV",UI_TR("Range","范围"));}
    d->fillBand(0,14,256,98,UI_COL_WHITE);
    char line[96];
    if(ready){
        snprintf(line,sizeof(line),UI_UTF8_MARK "%c (%u/%u)  %s",char('A'+c),c+1,unsigned(info.width),
                 info.header?info.label[c]:"");
        UI_Chrome::rowFocus(d,4,15,248,24,true);
        unsigned lines=0;UI_Chrome::flowText(d,line,12,UI_COL_INK,8,15,238,12,lines,0,2);
        const auto &field=v.limits.field[c];
        snprintf(line,sizeof(line),ui_language_zh?UI_UTF8_MARK "有效 %u   缺测 %u":"Valid %u   Missing %u",
                 unsigned(field.used),unsigned(v.limits.rows-field.used));
        d->draw_text_raw(6,41,12,UI_COL_INK,-1,line);
        for(unsigned j=0;j<2;++j){
            const int y=j?83:56;
            if(field.used){
                snprintf(line,sizeof(line),j?(ui_language_zh?UI_UTF8_MARK "最大 / 源文件第 %u 行":"Max / source line %u"):
                                             (ui_language_zh?UI_UTF8_MARK "最小 / 源文件第 %u 行":"Min / source line %u"),
                         unsigned(j?field.firstHigh:field.firstLow));
                d->draw_text_raw(6,y,12,UI_COL_SECONDARY,-1,line);
                const double x=j?field.high:field.low;char value[32];calc_decimal::format(value,x,17);
                if(strlen(value)>14){
                    // Keep everyday decimals readable, but never collapse two
                    // distinct sensor values into one display token. The
                    // strict fallback also keeps the full exponent.
                    char shortValue[32];calc_decimal::format(shortValue,x,15);
                    if(strlen(shortValue)<strlen(value)&&strtod(shortValue,nullptr)==x)strcpy(value,shortValue);
                }
                d->draw_text_raw(10,y+12,12,UI_COL_INK,-1,value);
            }else if(!j)d->draw_text_raw(6,y,12,UI_COL_SECONDARY,-1,UI_TR("No observations in this column","当前列没有观测值"));
        }
    }else{
        char why[80];unsigned k=0;
        const char *msg=r.status==Status::Full?
              UI_TR("Limit: 4096 rows, 4 columns","上限：4096 行，4 列"):filesImportError(r,why);
        UI_Chrome::flowText(d,msg,12,UI_COL_INK,8,30,240,13,k,0,3,true);
        UI_Chrome::descriptionBand(d,UI_TR("Read only; Data unchanged","只读，现有数据未改变"),nullptr,true);
    }
    if(paintKeys||full){
        const char *keys[]={info.width&&!v.stale?UI_TR("Header","标题"):nullptr,
            ready&&c?UI_TR("Prev","前列"):nullptr, ready&&c+1<info.width?UI_TR("Next","后列"):nullptr,
            nullptr,nullptr,UI_TR("Back","返回")};
        UI_SoftBar::paint(d,keys);
    }
    d->endFrame();
}
static void scan(UI_Display *d,Inspection &v,const char *path,uint32_t epoch){
    v.column=0;
    d->beginFrame();d->fillBand(0,0,256,127,UI_COL_WHITE);
    UI_Chrome::topBar(d);UI_Chrome::titleStatus(d,"CSV",UI_TR("Range","范围"));
    d->draw_text_centered(4,53,248,12,UI_COL_INK,-1,UI_TR("Reading; ON stops","正在读取，ON 停止"));d->endFrame();
    v.report=scanRange(path,v.mode,v.info,v.limits,[](){
        SystemUICheckSuspendPoint();return ll_vm_is_key_down(KEY_ON)!=0U;
    });
    if(epoch!=UIMediaResumeEpoch||!SystemFSIsMounted()){
        v.stale=true;v.info=Preview{};v.limits=Range{};v.report={Status::Io,0,0};
    }
}
}
__attribute__((noinline,section(".ui_cold_text")))
CsvReturn inspectCsv(UI_Display *d,const char *path,const lab_book::Book *stage,
                     const lab_csv::Preview &info,unsigned column,lab_csv::Header mode){
    using namespace lab_csv;
    auto *v=new(std::nothrow) Inspection{};
    if(!v)return CsvReturn::Memory;
    const uint32_t epoch=UIMediaResumeEpoch;v->mode=mode;
    if(stage){v->info=info;v->column=column;stagedRange(*stage,info,v->limits);v->report={Status::OK,0,0};}
    else scan(d,*v,path,epoch);
    draw(d,*v,true,true);
    bool shifted=false;CsvReturn result=CsvReturn::Back;
    for(;;){
        SystemUICheckSuspendPoint();
        if(SystemCheckAutoPowerOff()){result=CsvReturn::Shutdown;break;}
        bool change=false;
        if(!v->stale&&(UIMediaResumeEpoch!=epoch||!SystemFSIsMounted())){
            v->stale=true;v->info=Preview{};v->limits=Range{};v->report={Status::Io,0,0};change=true;
        }
        if(UIForceRefresh||change){UIForceRefresh=false;draw(d,*v,true,true);}
        const uint32_t ev=ll_vm_pop_key();
        if(ev==0xffffffffU){vTaskDelay(pdMS_TO_TICKS(10));continue;}
        if(!(ev>>16))continue;
        const unsigned key=ev&0xffffU;SystemNotifyUserActivity();
        if(key==KEY_SHIFT){shifted=!shifted;continue;}
        if(key==KEY_ON||key==KEY_F6||key==KEY_APPS||key==KEY_HOME){
            if(key==KEY_ON&&shifted)result=CsvReturn::Shutdown;
            else if(key==KEY_APPS||key==KEY_HOME)result=CsvReturn::Files;
            break;
        }
        shifted=false;if(v->stale)continue;
        if(key==KEY_F1&&v->info.width){
            v->mode=v->info.header?Header::None:Header::First;
            scan(d,*v,path,epoch);draw(d,*v,true,true);continue;
        }
        if(v->report.status!=Status::OK)continue;
        const unsigned old=v->column,last=v->info.width-1;
        if((key==KEY_F2||key==KEY_LEFT)&&old)--v->column;
        else if((key==KEY_F3||key==KEY_RIGHT)&&old<last)++v->column;
        else continue; // no accept/overwrite key, even for a queued ENTER or F5
        draw(d,*v,false,(old==0)!=(v->column==0)||(old==last)!=(v->column==last));
    }
    if(result==CsvReturn::Back&&v->stale)result=CsvReturn::Stale;
    delete v;return result;
}
}
