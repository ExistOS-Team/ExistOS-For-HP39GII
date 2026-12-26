#include "graphics/UILang.h"
#include "PythonApp.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"
#include "graphics/DatumChrome.h"
#include "graphics/DatumMenu.h"
#include "graphics/DatumNavigation.h"
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include "PythonScratch.h"
#include "../calc/CalcDataPreview.h"
#include "../calc/CalcApp.h"
#include "../calc/CalcSession.h"
#include "sys_llapi.h"
#include "hp39_mpy.h"
#include <new>

extern "C" bool SystemAcquireCasStack(StackType_t **, uint32_t *, StaticTask_t **);
extern "C" void SystemReleaseCasStack(void);
extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" volatile bool UIForceRefresh;

bool IsPythonFile(const char *name) {
    size_t n = name ? strlen(name) : 0;
    return n > 3 && name[n-3]=='.' && (name[n-2]=='p' || name[n-2]=='P')
        && (name[n-1]=='y' || name[n-1]=='Y');
}

namespace pyapp {
enum { SourceMax=HP39_MPY_SOURCE_MAX, Arena=24*1024, Names=24, NameBytes=64,
       Cols=40, Rows=10, Lines=64, MenuRows=6, DeadlineMs=30000 };
static const char demo[] =
    "from math import pi, sin, sqrt\n"
    "print('Hello, HP 39gII!')\n"
    "print('sin(pi/6) =', sin(pi/6))\n"
    "print('sqrt(2) =', sqrt(2))\n"
    "print('2**100 =', 2**100)\n"
    "print('Sum of squares:',\n"
    "      sum(x*x for x in range(1, 11)))\n"
    "show_data([1,2,3], [5,7,9])\n"
    "print('F4 Data: points. F3: line fit.')\n";

// Store the newest complete rows and the line being built. Never draw or
// touch the filesystem from the interpreter task, even on an exception.
struct Output {
    char text[Lines][Cols+1];
    int first, count, col;
    bool dropped, newline;
    void clear() {
        first=col=0; count=1; dropped=newline=false;
        text[0][0]=0;
    }
    void next() {
        if (count==Lines) { first=(first+1)%Lines; dropped=true; }
        else ++count;
        col=0;
        text[(first+count-1)%Lines][0]=0;
    }
    // Advance by a row fragment. Do not recompute the ring position,
    // store a terminator and update shared state for each printable byte.
    void append(const char *buf,size_t len) {
        while (len) {
            if (*buf=='\r') { ++buf; --len; continue; }
            // Keep all 64 printed rows when the last one ends in LF.
            if (newline) { next(); newline=false; }
            if (*buf=='\n') { ++buf; --len; newline=true; continue; }
            if (col==Cols) next();
            char *p=text[(first+count-1)%Lines]+col;
            size_t room=Cols-col;
            if (room>len) room=len;
            size_t n=0;
            do {
                unsigned char c=buf[n];
                if (c<32 || c>=127) {
                    if (c=='\r' || c=='\n') break;
                    c=c=='\t' ? ' ' : '.';
                }
                p[n++]=char(c);
            } while (n<room);
            p[n]=0;
            col+=n;
            buf+=n;
            len-=n;
        }
    }
    int used() const { return count; }
    const char *line(int i) const { return text[(first+i)%Lines]; }
};

// One optional, short-lived snapshot. Store typed numbers, not pointers to
// VM objects or strings to be parsed by the CAS. Only the last valid call
// is used, so repeated submissions do not keep allocating or fitting lines.
struct Dataset {
    CalcStats report;
    stats_view::Trace trace;
    StatsPage page;
    uint8_t point;

    __attribute__((noinline)) void prepare() {
        double *xy=static_cast<double*>(malloc(sizeof(double)*HP39_MPY_ROWS*2));
        if (!xy) return;
        double *x=xy, *y=xy+HP39_MPY_ROWS;
        for (int i=0; i<report.n; ++i) {
            x[i]=report.pair[i][0];
            if (report.ySlot) y[i]=report.pair[i][1];
        }
        calc_stats::summarize(x,y,report.n,report.ySlot,report);
        free(xy);
        page=report.ySlot ? STAT_GRAPH : STAT_X;
    }
};
static_assert(HP39_MPY_ROWS==sizeof(CalcStats::pair)/sizeof(double[2]),"Data row limit");
static_assert(sizeof(Dataset)<=584,"Keep a single bounded data result");

struct ColumnDraft {
    double values[HP39_MPY_COLUMN_ROWS];
    uint16_t rows,missing;uint8_t col;
};
struct Job {
    Output out;
    const char *src;
    size_t len;
    void *arena;
    TaskHandle_t task;
    uint32_t start, elapsed;
    int status;
    unsigned errorLine;
    volatile bool done, stop;
    bool timedOut;
    // A single mailbox. The worker and foreground never share a stack
    // pointer. Only the UI reads keys. While waiting, out is immutable.
    volatile bool waiting;
    uint32_t waitSince;
    int replySize;
    char reply[HP39_MPY_INPUT_MAX];
    // Keep the original single optional native-result pointer in Job. Two
    // result types may coexist; the extra descriptor lives only when a
    // script actually publishes data and costs two pointer words.
    struct Extras { Dataset *data; ColumnDraft *column; CalcPyMatrix *matrix; CalcPyMatrix *matrixIn; uint8_t pickerShapes[9]; };
    Extras *extras;
    Dataset *data()const{return extras?extras->data:nullptr;}
    ColumnDraft *column()const{return extras?extras->column:nullptr;}
    CalcPyMatrix *matrix()const{return extras?extras->matrix:nullptr;}
    CalcPyMatrix *matrixInput()const{return extras?extras->matrixIn:nullptr;}
    void retireExtras(){if(extras&&!extras->data&&!extras->column&&!extras->matrix&&!extras->matrixIn){free(extras);extras=nullptr;}}
    void clearMatrixInput(){if(extras){free(extras->matrixIn);extras->matrixIn=nullptr;retireExtras();}}
    void clearMatrix(){if(extras){free(extras->matrix);extras->matrix=nullptr;retireExtras();}}
    static const char *matrixMessage(int status){
        switch(status){
          case PYMAT_EMPTY:return UI_TR("Empty slot","此槽为空");
          case PYMAT_OCCUPIED:return UI_TR("Target occupied","目标已有数值");
          case PYMAT_TYPE:return UI_TR("Need real numeric matrix","需实数矩阵");
          case PYMAT_PRECISION:return UI_TR("Cannot preserve precision","不能保留精度");
          case PYMAT_MEMORY:return UI_TR("Out of memory","内存不足");
          case PYMAT_STORAGE:return UI_TR("Storage failed; no write","保存失败，未写入");
          default:return UI_TR("Open Matrix; finish edits","打开矩阵并完成编辑");
        }
    }
    static int readMatrix(void *arg,unsigned slot,double *v,unsigned *rows,unsigned *cols){
        const auto *m=static_cast<Job*>(arg)->matrixInput();
        if(!m||m->slot!=slot)return 0;
        *rows=m->rows;*cols=m->cols;
        memcpy(v,m->values,sizeof(double)*m->rows*m->cols);return 1;
    }
    static int stageMatrix(void *arg,unsigned slot,const double *v,unsigned rows,unsigned cols){
        auto *j=static_cast<Job*>(arg);
        if(slot>=9||!rows||rows>5||!cols||cols>5||!j->ensureExtras())return 0;
        if(!j->matrix())j->extras->matrix=static_cast<CalcPyMatrix*>(malloc(sizeof(CalcPyMatrix)));
        auto *m=j->matrix();if(!m)return 0;
        m->rows=rows;m->cols=cols;m->slot=slot;m->rounded=0;
        memcpy(m->values,v,sizeof(double)*rows*cols);return 1;
    }
    bool ensureExtras(){if(!extras){void *mem=malloc(sizeof(Extras));if(mem)extras=new(mem) Extras{};}return extras!=nullptr;}


    static int snapshot(void *arg,const double *x,const double *y,size_t rows) {
        auto *job=static_cast<Job *>(arg);
        if (!job->ensureExtras())return 0;
        if (!job->data()) {
            void *mem=malloc(sizeof(Dataset));
            if (!mem) return 0;
            job->extras->data=new (mem) Dataset();
        }
        auto &r=job->data()->report;
        r.n=rows;
        r.ySlot=y ? 1 : 0; // presence flag; never passed to a Calc slot
        for (size_t i=0; i<rows; ++i) {
            r.pair[i][0]=x[i];
            if (y) r.pair[i][1]=y[i];
        }
        return 1;
    }
    static int readColumn(void *,unsigned col,unsigned row,double *v){
        return CalcReadDataColumn(col,row,v);
    }
    static int stageColumn(void *arg,unsigned col,const double *v,size_t rows){
        auto *job=static_cast<Job*>(arg);
        if(col>=4||!rows||rows>HP39_MPY_COLUMN_ROWS)return 0;
        if(!job->ensureExtras())return 0;
        if(!job->column()){
            job->extras->column=static_cast<ColumnDraft*>(malloc(sizeof(ColumnDraft)));
            if(!job->column())return 0;
        }
        auto &c=*job->column();c.rows=uint16_t(rows);c.col=uint8_t(col);c.missing=0;
        for(size_t i=0;i<rows;++i){c.values[i]=v[i];if(std::isnan(v[i]))++c.missing;}
        return 1;
    }
    void clearColumn(){
        if(!extras)return;
        free(extras->column);extras->column=nullptr;
        retireExtras();
    }
    void clearData() {
        if(!extras)return;
        if(extras->data){extras->data->~Dataset();free(extras->data);extras->data=nullptr;}
        clearColumn();clearMatrix();
    }

    static int readLine(void *arg,char *dest,size_t capacity) {
        Job *job=static_cast<Job *>(arg);
        const uint32_t now=ll_get_time_ms();
        taskENTER_CRITICAL();
        if (!job->stop && uint32_t(now-job->start)>=DeadlineMs) {
            job->timedOut=true;
            job->stop=true;
        }
        const bool aborted=job->stop;
        if (!aborted) {
            job->waitSince=now;
            job->waiting=true;
        }
        taskEXIT_CRITICAL();
        if (aborted) return -2;
        // This worker exclusively owns notification slot zero. A reply
        // that arrives before the wait is latched; no periodic wakeup or
        // second keyboard reader while a person is thinking.
        for (;;) {
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);
            taskENTER_CRITICAL();
            const bool pending=job->waiting;
            const int n=job->stop ? -2 : job->replySize;
            taskEXIT_CRITICAL();
            if (pending) continue;
            if (n>0) {
                if (size_t(n)>capacity) return -2;
                memcpy(dest,job->reply,size_t(n));
            }
            return n;
        }
    }
    void respond(const char *data=nullptr,int n=-2) {
        const uint32_t now=ll_get_time_ms();
        taskENTER_CRITICAL();
        if (n < -1 || n>int(sizeof(reply)) || (n>0 && !data)) stop=true;
        const bool wake=waiting;
        if (wake) {
            // Interactive wait is not script execution time. The normal
            // idle power-off and ON / HOME routes remain active.
            start+=now-waitSince;
            if (!stop && n>0) memcpy(reply,data,size_t(n));
            replySize=n;
            waiting=false;
        }
        taskEXIT_CRITICAL();
        if (wake) xTaskNotifyGive(task);
    }

    static void print(void *arg,const char *buf,size_t len) {
        static_cast<Job *>(arg)->out.append(buf,len);
    }
    static int poll(void *arg) {
        // Do not let a broad Python except clause swallow ON or shutdown.
        return static_cast<Job *>(arg)->stop ? 2 : 0;
    }
    static void worker(void *arg) {
        Job *job=static_cast<Job *>(arg);
        const int code=hp39_mpy_run_transfer(job->src,job->len,job->arena,Arena,job,print,poll,readLine,
                                    snapshot,&job->errorLine,readColumn,stageColumn,readMatrix,stageMatrix);
        if (!code && !job->stop && job->data()) job->data()->prepare();
        const uint32_t elapsed=ll_get_time_ms()-job->start;
        taskENTER_CRITICAL();
        job->status=code;
        job->elapsed=elapsed;
        job->done=true;
        taskEXIT_CRITICAL();
        // The foreground owner deletes our static TCB before handing the
        // shared stack back to Calc. No self-delete/deferred idle cleanup.
        for (;;) vTaskSuspend(NULL);
    }
    const char *begin(const char *source, size_t bytes) {
        clearData();
        const unsigned selection=CalcPyMatrixSelection();
        if(selection){
            if(!ensureExtras())return matrixMessage(PYMAT_MEMORY);
            extras->matrixIn=static_cast<CalcPyMatrix*>(malloc(sizeof(CalcPyMatrix)));
            if(!matrixInput()){retireExtras();return matrixMessage(PYMAT_MEMORY);}
            matrixInput()->slot=selection-1;
            const int ready=CalcPyReadMatrix(matrixInput());
            if(ready!=PYMAT_OK){clearMatrixInput();return matrixMessage(ready);}
        }
        StackType_t *stack=nullptr;
        StaticTask_t *tcb=nullptr;
        uint32_t words=0;
        if (!SystemAcquireCasStack(&stack,&words,&tcb)){clearMatrixInput();return UI_TR("Calculator busy","计算正忙");}
        arena=malloc(Arena);
        if (!arena) { SystemReleaseCasStack();clearMatrixInput(); return UI_TR("Need 24 KiB for Python","Python 需要 24 KiB 内存"); }
        src=source; len=bytes; done=false; stop=false; timedOut=false; waiting=false;
        out.clear();
        start=ll_get_time_ms();
        task=xTaskCreateStatic(worker,"Python",words,this,configMAX_PRIORITIES-3,stack,tcb);
        if (task) return nullptr;
        free(arena); arena=nullptr;clearMatrixInput();
        SystemReleaseCasStack();
        return UI_TR("Could not start Python","无法启动 Python");
    }
    bool collect() {
        const uint32_t now=ll_get_time_ms();
        taskENTER_CRITICAL();
        const bool ready=done;
        if (!ready && !stop && !waiting && uint32_t(now-start)>=DeadlineMs) {
            timedOut=true;
            stop=true;
        }
        taskEXIT_CRITICAL();
        if (!ready) return false;
        vTaskDelete(task);
        task=nullptr;
        if (stop && !status) status=2;
        if (status) clearData();
        clearMatrixInput();
        free(arena); arena=nullptr;
        SystemReleaseCasStack();
        return true;
    }
};

// Each byte is consumed once; CRLF is one line break. Source preview
// renders all pages of the actual immutable snapshot used for F5.
static int sourceLine(const char *src,int pos,int len,char *line) {
    // Empty physical lines bypass the scan; a source made entirely of
    // line breaks must not pay setup overhead once per byte.
    if (pos>=len || src[pos]=='\n' || src[pos]=='\r') {
        if (line) line[0]=0;
        if (pos>=len) return pos;
        if (src[pos++]=='\r' && pos<len && src[pos]=='\n') ++pos;
        return pos;
    }
    int n=0;
    const int end = len-pos<Cols ? len : pos+Cols;
    if (line) {
        while (pos<end && src[pos]!='\r' && src[pos]!='\n') {
            unsigned char ch=src[pos++];
            line[n++]=ch=='\t' ? ' ' : (ch>=32 && ch<127 ? char(ch) : '.');
        }
    } else {
        while (pos<end && src[pos]!='\r' && src[pos]!='\n') ++pos;
    }
    if (pos<len && src[pos]=='\r') {
        if (++pos<len && src[pos]=='\n') ++pos;
    } else if (pos<len && src[pos]=='\n') ++pos;
    if (line) line[n]=0;
    return pos;
}

// The byte count, not the row count, bounds memory. Keep the first
// wrapped row in each 64-byte bucket. A row consumes <= Cols+2 bytes,
// so adjacent entries never skip a bucket, even with CRLF and wrapping.
struct SourceIndex {
    enum { Stride=64, MaxMarks=(SourceMax+Stride-1)/Stride };
    static_assert(Cols+2<=Stride && SourceMax<=65535,"Preview index bounds");
    struct Mark { uint16_t pos, row; } marks[MaxMarks];
    unsigned used;

    int build(const char *src,int bytes) {
        used=0;
        int row=0;
        for (int pos=0; pos<bytes; ++row) {
            if (unsigned(pos)>=used*Stride)
                marks[used++]={uint16_t(pos),uint16_t(row)};
            pos=sourceLine(src,pos,bytes,nullptr);
        }
        return row;
    }
    // Convert the VM's 1-based physical line to the first visual row.
    // Only run on an uncaught exception. Do not mistake soft wraps for LF.
    static int findError(const char *src,int bytes,unsigned line) {
        if (!line || bytes<=0 || line>unsigned(bytes)+1U) return -1;
        unsigned physical=1;
        int first=0, last=0;
        for (int pos=0,row=0; pos<bytes; ++row) {
            if (physical==line) return row;
            last=first;
            pos=sourceLine(src,pos,bytes,nullptr);
            if (src[pos-1]=='\n' || src[pos-1]=='\r') { ++physical; first=row+1; }
        }
        // The lexer synthesizes a terminal newline if the file has none.
        // An incomplete suite or expression may be diagnosed on that
        // following line. Preview has no such row: use the start of the
        // last physical line (not its final wrapped segment).
        if (src[bytes-1]!='\n' && src[bytes-1]!='\r') ++physical;
        return physical==line ? last : -1;
    }
    int seek(const char *src,int bytes,int row) const {
        if (!used || row<=0) return 0;
        unsigned lo=0, hi=used;
        while (hi-lo>1) {
            const unsigned mid=(lo+hi)/2;
            if (marks[mid].row<=row) lo=mid; else hi=mid;
        }
        int pos=marks[lo].pos;
        for (int i=marks[lo].row; i<row; ++i) pos=sourceLine(src,pos,bytes,nullptr);
        return pos;
    }
};

struct InputLine {
    char text[HP39_MPY_INPUT_MAX+1];
    unsigned char len, cursor, alpha;
    const char *notice;
    // Small snapshot, never a second copy of the user's reply. A single
    // accepted edit is either motion or one insertion/deletion/clear.
    static_assert(HP39_MPY_INPUT_MAX==64,"Update the prompt status limit");
    unsigned char oldLen, oldCursor, oldAlpha;
    bool oldShift, oldNotice;

    void snapshot(bool shift,bool single) {
        oldLen=single ? len : 255;
        oldCursor=cursor; oldAlpha=alpha; oldShift=shift; oldNotice=notice;
    }

    static char number(int k) {
        switch (k) {
        case KEY_0: return '0'; case KEY_1: return '1';
        case KEY_2: return '2'; case KEY_3: return '3';
        case KEY_4: return '4'; case KEY_5: return '5';
        case KEY_6: return '6'; case KEY_7: return '7';
        case KEY_8: return '8'; case KEY_9: return '9';
        case KEY_DOT: return '.'; case KEY_COMMA: return ',';
        case KEY_NEGATIVE: case KEY_SUBTRACTION: return '-';
        case KEY_PLUS: return '+'; case KEY_MULTIPLICATION: return '*';
        case KEY_DIVISION: return '/'; case KEY_XY: return '^';
        case KEY_LEFTBRACKET: return '('; case KEY_RIGHTBRACKET: return ')';
        default: return 0;
        }
    }

    void edit(int k,bool shift) {
        notice=nullptr;
        if (k==KEY_LEFT) { if (cursor) --cursor; }
        else if (k==KEY_RIGHT) { if (cursor<len) ++cursor; }
        else if (k==KEY_UP) cursor=0;
        else if (k==KEY_DOWN) cursor=len;
        else if (k==KEY_F1 || k==KEY_ALPHA) alpha=(alpha+1)%3;
        else if (k==KEY_F4) notice=UI_TR("EOF: clear text first (SH+BS)","先按 SH+BS 清除输入，再发 EOF");
        else if (k==KEY_BACKSPACE) {
            if (shift) { cursor=len=0; text[0]=0; }
            else if (cursor) {
                memmove(text+cursor-1,text+cursor,len-cursor+1);
                --cursor; --len;
            }
        } else {
            char c=k==KEY_F2 ? ' ' : k==KEY_F3 ? 'e' :
                   alpha ? mapAlphaChar(k,alpha==1) : number(k);
            if (!c) return;
            if (len>=HP39_MPY_INPUT_MAX) { notice=UI_TR("Line full: edit or send","输入已满，可编辑或发送"); return; }
            memmove(text+cursor+1,text+cursor,len-cursor+1);
            text[cursor++]=c;
            ++len;
        }
    }
};

enum Page { Library, Source, Running, Result, Help, Data, Editor, ColumnReview, MatrixPick, MatrixReview };
struct App {
    Job job;
    SourceIndex index;
    char names[Names][NameBytes];
    uint8_t order[Names];
    const char *libraryNotice;
    const char *nameAt(int i) const { return names[order[i]]; }
    char title[NameBytes];
    char wanted[NameBytes]; // survives a transient directory error and F3 retry
    int count, selected, top, lineCount, sourceTop, oldTop, errorRow;
    char *owned;
    const char *src;
    int bytes;
    Page page, previous;
    int leave;
    bool direct:1, shift:1, redraw:1, hasResult:1, parkRequested:1,columnArmed:1, budgetFrame:1, resultDelta:1;
    uint8_t resultTop; // Output retains at most 64 rows.
    uint8_t helpPage; // Transfer help is paged; editor uses its palette choice.
    // Picker/review are mutually exclusive with Help and partial scroll.
    // helpPage holds picker slot/column; previous is return page; oldTop is target status.
    enum { RowsDirty=1, NavDirty=2, FocusDirty=4, WindowDirty=8, PaletteDirty=16 };
    uint8_t navDamage;
    bool asking, shown, inputOnly, traceOnly, timerOnly;
    unsigned char draftPaint;
    uint8_t promptKeys;
    uint8_t replyKeys;
    Scratch *draft;
    // Data is visible only after the VM worker has finished. Use the
    // foreground text bytes (not Job::reply) for a short-lived fit cache;
    // every subsequent prompt first reinitializes the entire input line.
    InputLine input;
    static_assert(sizeof(InputLine::text)>sizeof(calc_stats::ResidualMap),
                  "Room for the fit model without using the final NUL byte");
    const char *notice;
    uint32_t lastTick;
    uint32_t shownSec;

    void scan() {
        scanDisk();
        libraryNotice=notice;
    }

    void scanDisk() {
        // The root catalog is intentionally bounded; Files also handles
        // subfolders and longer names, with no on-disk renaming.
        if (selected) strcpy(wanted,nameAt(selected-1));
        count=selected=0;
        notice=nullptr;
        if (!SystemFSIsMounted()) { notice=UI_TR("Disk offline. Demo still works.","磁盘离线，仍可运行内置示例"); return; }
        DIR dir{};
        FILINFO info{};
        FRESULT r=f_opendir(&dir,"/");
        if (r==FR_OK) {
            for (int read=0; ; ++read) {
                if (read==512) { notice=UI_TR("More? Use F2 Files.","更多脚本请到 F2 文件"); break; }
                r=f_readdir(&dir,&info);
                if (r!=FR_OK || !info.fname[0]) break;
                if (info.fattrib & (AM_DIR|AM_HID|AM_SYS)) continue;
                if (!IsPythonFile(info.fname)) continue;
                if (strlen(info.fname)>=NameBytes || strpbrk(info.fname,"/\\:")) {
                    notice=UI_TR("Long name? Use F2 Files.","长文件名请到 F2 文件"); continue;
                }
                bool ascii=true;
                for (const unsigned char *p=(const unsigned char *)info.fname; *p; ++p)
                    if (*p<32 || *p>126) ascii=false;
                if (!ascii) { notice=UI_TR("Use ASCII names or F2 Files.","请用 ASCII 文件名或到 F2 文件"); continue; }
                if (count>=Names) { notice=UI_TR("More? Use F2 Files.","更多脚本请到 F2 文件"); break; }
                // Keep each string in its original slot. Only ranks move.
                // Sorted directories take the fast append path; binary
                // insertion bounds long shared-prefix comparisons on FAT.
                int at=count;
                if (count && strcmp(nameAt(count-1),info.fname)>0) {
                    int lo=0, hi=count-1;
                    while (lo<hi) {
                        const int mid=lo+(hi-lo)/2;
                        if (strcmp(nameAt(mid),info.fname)>0) hi=mid;
                        else lo=mid+1;
                    }
                    at=lo;
                    memmove(order+at+1,order+at,count-at);
                }
                strcpy(names[count],info.fname);
                order[at]=count++;
            }
            if (f_closedir(&dir)!=FR_OK) r=FR_DISK_ERR;
        }
        if (r!=FR_OK) { count=0; notice=UI_TR("Read failed. F3: retry","读取失败，F3 重试"); return; }
        if (!wanted[0]) return;
        // Never apply the old row number to a changed directory.
        for (int i=0; i<count; ++i) {
            if (strcmp(nameAt(i),wanted)) continue;
            selected=i+1;
            break;
        }
        if (!selected) notice=UI_TR("Not listed. Demo selected; F2: Files","未找到脚本，已选示例；F2 文件");
        wanted[0]=0;
    }

    const char *load(const char *path) {
        if (!SystemFSIsMounted()) return UI_TR("Disk not mounted","磁盘未挂载");
        FIL file{};
        if (!IsPythonFile(path) || f_open(&file,path,FA_READ)!=FR_OK) return UI_TR("Open failed","打开失败");
        const unsigned size=f_size(&file);
        const char *error=nullptr;
        if (!size) error=UI_TR("Empty file","空文件");
        else if (size>SourceMax) error=UI_TR("Script over 8192 bytes","脚本超过 8192 字节");
        else {
            owned=static_cast<char *>(malloc(size+1));
            if (!owned) error=UI_TR("Out of memory","内存不足");
            else {
                UINT n=0;
                if (f_read(&file,owned,size,&n)!=FR_OK || n!=size) error=UI_TR("Incomplete read","文件未读完整");
                else if (memchr(owned,0,size)) error=UI_TR("Binary file: NUL byte","文件包含 NUL 字节");
                else {
                    owned[n]=0;
                    unsigned skip=n>=3 && !memcmp(owned,"\xef\xbb\xbf",3) ? 3 : 0;
                    src=owned+skip;
                    bytes=n-skip;
                    if (!bytes) error=UI_TR("Empty file","空文件");
                }
            }
        }
        if (f_close(&file)!=FR_OK) error=UI_TR("Close failed","关闭失败");
        if (error) { free(owned); owned=nullptr; src=nullptr; bytes=0; }
        return error;
    }

    void preview(const char *path) {
        hasResult=false;
        free(owned); owned=nullptr;
        src=nullptr; bytes=0;
        const char *name=path ? strrchr(path,'/') : nullptr;
        name=path ? (name ? name+1 : path) : "Demo: math.py";
        int n=0;
        for (; n<NameBytes-1 && name[n]; ++n) {
            unsigned char ch=name[n];
            title[n]=(ch>=32 && ch<127) ? char(ch) : '?';
        }
        title[n]=0;
        if (path) notice=load(path);
        else { src=demo; bytes=sizeof(demo)-1; notice=nullptr; }
        page=Source; top=sourceTop=0; errorRow=-1;
        lineCount=index.build(src,bytes);
    }

    void openDraft(bool blank) {
        if (draft) {
            if (draft->library == blank || blank) {
                page=Editor;
                hasResult=false;
                draft->warn=nullptr;
                notice=nullptr;
            }
            return;
        }
        if (!blank && !src) return;
        if (!blank && bytes>Scratch::Capacity) { notice=UI_TR("Edit limit: 1024 bytes","最多编辑 1024 字节"); return; }
        void *raw=malloc(sizeof(Scratch));
        if (!raw) { notice=UI_TR("No memory for RAM copy","内存不足，无法创建草稿"); return; }
        draft=new (raw) Scratch();
        if (!blank && !draft->load(src,bytes)) {
            draft->~Scratch(); free(raw); draft=nullptr;
            notice=UI_TR("Edit: ASCII + spaces, no tabs","草稿仅支持 ASCII，缩进用空格");
            return;
        }
        draft->library=blank;
        if (blank) draft->returnNotice=notice;
        draft->returnTop=top; draft->returnError=errorRow; draft->returnLine=job.errorLine;
        if (!blank && errorRow>=0) draft->locate(job.errorLine);
        page=Editor;
        hasResult=false;
        notice=nullptr;
    }
    void closeDraft() {
        if (!draft) return;
        hasResult=false;
        // The input file (including its original line endings) and the
        // preview index were never replaced by the scratch program.
        page=draft->library ? Library : Source;
        top=draft->returnTop;
        errorRow=draft->returnError; job.errorLine=draft->returnLine;
        notice=draft->returnNotice;
        draft->~Scratch();
        free(draft); draft=nullptr;
    }
    // Keep the decision local to the RAM draft. ENTER is not a choice.
    enum { HeldF5=1, HeldF6=2, HeldOn=4, Returning=8 };
    bool staleChoice(uint32_t k,bool down) {
        if (promptKeys==Returning) return true;
        const uint8_t bit=k==KEY_F5 ? HeldF5 : k==KEY_F6 ? HeldF6 : k==KEY_ON ? HeldOn : 0;
        if (!down) promptKeys&=~bit;
        return (promptKeys&bit)!=0;
    }
    void afterPaint() {
        const bool opening=draft && draft->pending!=Scratch::None && !draft->armed;
        const bool reviewing=(page==ColumnReview||page==MatrixReview)&&!columnArmed;
        if (!opening && !reviewing && promptKeys!=Returning) return;
        // The full question (or page we returned to) has passed endFrame.
        // Discard its in-flight FIFO tail. Only keys held across this
        // boundary require their own release; no timed lockout.
        while (ll_vm_pop_key()!=~0U) {}
        promptKeys=0;
        if (ll_vm_is_key_down(KEY_F5)) promptKeys|=HeldF5;
        if (ll_vm_is_key_down(KEY_F6)) promptKeys|=HeldF6;
        if (ll_vm_is_key_down(KEY_ON)) promptKeys|=HeldOn;
        if (opening) draft->armed=true;
        if (reviewing) columnArmed=true;
    }
    void confirm(int k) {
        if (!draft->armed) return;
        if (k!=KEY_F5 && k!=KEY_F6 && k!=KEY_ON) return;
        const int action=draft->pending;
        promptKeys=Returning; // do not send the rest of this burst to the restored page
        draft->pending=Scratch::None;
        refresh();
        if (k!=KEY_F5) return;
        if (action==Scratch::Clear) draft->clear();
        else if (action==Scratch::Drop) closeDraft();
        else quit(action);
    }
    void editKey(int k,bool sh,bool single) {
        const auto action=draft->edit(k,sh,InputLine::number(k));
        if (action==Scratch::Back) {
            // Datum R9 F6 hot-preserve contract: never discard or prompt on F6.
            // Keep dirty draft alive on App so SYMB / reopen restores it pixel-identically.
            if (draft->dirty) {
                hasResult=false;
                page=draft->library ? Library : Source;
                top=draft->returnTop;
                errorRow=draft->returnError; job.errorLine=draft->returnLine;
                notice=UI_TR("Draft kept (SYMB)","草稿已保留 (SYMB)");
            } else {
                closeDraft();
            }
        } else if (action==Scratch::Execute) run();
        else if (single) draftPaint=action;
    }

    void run() {
        if (job.task) return;
        const char *program=draft ? draft->text : src;
        const int size=draft ? draft->len : bytes;
        if (!program || size<=0) {
            if (draft) draft->warn=UI_TR("Empty. F4: insert print()","草稿为空，可用 F4 插入 print()");
            return;
        }
        if (page==Source) sourceTop=top;
        errorRow=-1;
        job.errorLine=0;
        hasResult=false;
        notice=job.begin(program,size);
        if (!notice) { page=Running; lastTick=job.start; }
        else if (draft) { page=Editor; draft->warn=notice; }
        else { page=Source; top=sourceTop; }
    }
    void quit(int where) {
        if (leave<0) leave=where;
        asking=false;
        if (job.task) job.respond();
    }
    void refresh() {
        redraw=true;
        draftPaint=Scratch::Repaint;budgetFrame=resultDelta=false;
        traceOnly=inputOnly=timerOnly=false;
        navDamage=0;
    }
    void scroll(int k,int diff) {
        int last=(page==Result ? job.out.used() : lineCount)-Rows;
        if (last<0) last=0;
        int next=k==KEY_F2 ? 0 : k==KEY_F3 ? last : top+diff;
        if (next<0) next=0;
        if (next>last) next=last;
        if (next==top) return;
        if ((!redraw || navDamage) && !(navDamage&RowsDirty)) {
            oldTop=top;
            navDamage|=RowsDirty;
        }
        top=next;
        redraw=true;
    }
    bool haveViews() const {
        return hasResult && !job.task && !asking && (!draft || draft->pending==Scratch::None) &&
               (page==Result || page==Source || (page==Editor && draft && !draft->palette));
    }
    void viewTitle(UI_Display *d,const char *detail) const {
        if(!haveViews()){UI_Chrome::titleStatus(d,"Python",detail,228);return;}
        const char *const tabs[]={UI_TR("Code","代码"),UI_TR("Output","输出")};
        const int x=UI_Chrome::segmentedHeader(d,"Python",tabs,2,page==Result,false,228);
        if(x<228){
            const int face=UIFontIsLabel(detail)?12:8;
            d->draw_text_clipped(x,face==12?0:3,228-x,face,UI_COL_SECONDARY,-1,detail);
        }
    }
    void key(int k) {
        bool sh=shift; shift=false;
        if(k==KEY_HOME||k==KEY_APPS){
            columnArmed=false;
            if(draft){draft->pending=Scratch::None;draft->armed=false;}
            parkRequested=true;quit(k==KEY_HOME?PY_CALC:PY_HOME);return;
        }
        if(k==KEY_VIEWS&&!sh){
            if(!haveViews())return; // ignore from a palette, bridge review, library or VM input
            if(page==Result){resultTop=top;page=draft?Editor:Source;top=sourceTop;}
            else {if(page==Source)sourceTop=top;page=Result;top=resultTop;}
            refresh();return;
        }
        if (draft && draft->pending!=Scratch::None) { confirm(k); return; }
        if(page==MatrixPick){
            if(k==KEY_ON||k==KEY_F6){job.retireExtras();page=previous;refresh();return;}
            if(k==KEY_F1){helpPage=0;refresh();return;}
            const char digit=InputLine::number(k);
            if(digit>='1'&&digit<='9')helpPage=uint8_t(digit-'0');
            const int dir=k==KEY_UP?-2:k==KEY_DOWN?2:k==KEY_LEFT?-1:k==KEY_RIGHT?1:0;
            if(dir){
                const unsigned cur=helpPage?unsigned(helpPage-1):0u;
                const auto nav=datum::PageCursor::movePaged(cur,9,2,10,dir,false,false);
                helpPage=uint8_t(nav.index+1);
            }
            if(k==KEY_ENTER||k==KEY_F5){CalcPySelectMatrix(helpPage);job.retireExtras();page=previous;notice=nullptr;}
            refresh();return;
        }
        if(page==MatrixReview||page==ColumnReview){
            if(k==KEY_ON&&sh){parkRequested=true;quit(PY_SHUTDOWN);return;}
            if(!columnArmed)return;
            if(k==KEY_ON||k==KEY_F6){
                if(page==MatrixReview)job.clearMatrix();else job.clearColumn();
                notice=nullptr;page=Result;promptKeys=Returning;refresh();return;
            }
        }
        if(page==MatrixReview){
            auto *m=job.matrix();if(!m){page=Result;refresh();return;}
            if(k==KEY_LEFT&&helpPage) --helpPage;
            if(k==KEY_RIGHT&&helpPage+1<m->cols) ++helpPage;
            if(k==KEY_F5&&oldTop==PYMAT_EMPTY){
                const int status=CalcPyApplyMatrix(m);
                if(status==PYMAT_OK){
                    job.clearMatrix();page=Result;promptKeys=Returning;notice=UI_TR("Matrix saved. APPS 6","矩阵已保存，应用6");
                }else {oldTop=uint8_t(status);notice=Job::matrixMessage(status);}
            }
            refresh();return;
        }
        if(page==ColumnReview){
            if(k==KEY_F5&&job.column()){
                const auto &c=*job.column();
                const int status=CalcApplyDataColumn(c.col,c.values,c.rows);
                if(!status){
                    job.clearColumn();page=Result;promptKeys=Returning;
                    notice=UI_TR("Column written; save in Data","已写入列，请在数据表保存");
                }else notice=status==1?UI_TR("Target column is occupied","目标列已有数值"):status<0?
                    UI_TR("Open Data and finish cell edit","请先打开数据表并完成编辑"):
                    UI_TR("No change (RAM or invalid data)","未改数据（内存或无效数据）");
                refresh();
            }
            return;
        }
        if(page==Result&&k==KEY_F3&&!sh&&job.column()){
            notice=nullptr;columnArmed=false;page=ColumnReview;refresh();return;
        }
        if(page==Result&&!sh&&job.matrix()&&
           (k==KEY_F3&&!job.column()||k==KEY_F2&&job.column())){
            helpPage=0;oldTop=uint8_t(CalcPyPrepareMatrix(job.matrix()));
            columnArmed=false;notice=nullptr;page=MatrixReview;refresh();return;
        }
        if((!sh&&page==Source&&k==KEY_F4)||(page==Library&&sh&&k==KEY_F4)){
            if(job.ensureExtras())CalcPyMatrixIndex(job.extras->pickerShapes);previous=page;helpPage=uint8_t(CalcPyMatrixSelection());page=MatrixPick;refresh();return;
        }
        const bool editorHelp=page==Editor && draft && draft->palette==3;
        if((page==Help||editorHelp)&&k!=KEY_HOME&&k!=KEY_APPS&&!(k==KEY_ON&&sh)) {
            // Help is modal and read-only; page keys never edit or run code.
            if(k==KEY_SHIFT){shift=!sh;refresh();return;}
            const unsigned old=editorHelp?unsigned(draft->choice):helpPage;
            unsigned next=old;
            const unsigned last=editorHelp?1:3;
            if(k==KEY_1||k==KEY_F1)next=0;
            else if(k==KEY_2||k==KEY_F2)next=1;
            else if(!editorHelp&&(k==KEY_3||k==KEY_F3))next=2;
            else if(!editorHelp&&(k==KEY_4||k==KEY_F4))next=3;
            else if(k==KEY_LEFT||k==KEY_UP)next=old?old-1:0;
            else if(k==KEY_RIGHT||k==KEY_DOWN)next=old<last?old+1:last;
            else if(k==KEY_F6||k==KEY_ON||k==KEY_MATH||(k==KEY_VIEWS&&sh)) {
                if(editorHelp)draft->palette=0;else page=previous;
                refresh();return;
            }
            if(editorHelp)draft->choice=next;else helpPage=uint8_t(next);
            if(next!=old||sh)refresh();
            return;
        }
        if(k==KEY_VIEWS){ // Only SHIFT+VIEWS gets here; Help is read-only.
            if(page==Running || asking || (page==Editor && (!draft || draft->palette)))return;
            if(page==Editor){draft->palette=3;draft->choice=0;}
            else {previous=page;page=Help;helpPage=0;}
            refresh();return;
        }
        if (asking && k!=KEY_HOME && k!=KEY_APPS && k!=KEY_ON && k!=KEY_F6) {
            if (k==KEY_ENTER || k==KEY_F5 || (k==KEY_F4 && !input.len)) {
                if (!shown || (replyKeys&replyBit(k))) return;
                asking=false;
                job.respond(input.text,k==KEY_F4 ? -1 : input.len);
                refresh();
            } else {
                input.snapshot(sh,!redraw);
                if (k==KEY_SHIFT) shift=!sh;
                else input.edit(k,sh);
                if (!redraw) inputOnly=redraw=true;
            }
            return;
        }
        if (page==Data && stats_view::move(k,job.data()->report,job.data()->page,
                                           job.data()->point,job.data()->trace)) {
            if (!redraw) { traceOnly=job.data()->trace.valid; redraw=true; }
            return;
        }
        // A Shift edge may arrive together with a page movement. Even at
        // the first/last row, consume Shift and restore the actual F1 label.
        if ((page==Library || page==Source || page==Result) && (sh || k==KEY_SHIFT)) {
            if (!redraw || navDamage) { navDamage|=NavDirty; redraw=true; }
            if (k==KEY_SHIFT) { shift=!sh; return; }
        }
        const int step=page==Library ? MenuRows : Rows;
        const int stride=sh ? step : 1;
        const int diff=k==KEY_UP ? -stride : k==KEY_DOWN ? stride :
                       k==KEY_LEFT ? -step : k==KEY_RIGHT ? step : 0;
        if ((page==Source || page==Result) && (diff || k==KEY_F2 || k==KEY_F3)) {
            scroll(k,diff);
            return;
        }
        int directRow=-1;
        if(page==Library&&!sh) {
            const unsigned keys[]={KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6};
            static_assert(MenuRows==sizeof(keys)/sizeof(keys[0]),"one shortcut per visible row");
            for(int i=0;i<MenuRows;++i)if(k==keys[i])directRow=i;
        }
        if (page==Library && (diff||directRow>=0)) {
            const int visible=libraryRows();
            const int start=selected/visible*visible;
            if(directRow>=visible || (directRow>=0 && start+directRow>count))return;
            wanted[0]=0;
            const int dir=k==KEY_LEFT || (sh&&k==KEY_UP)?-1:k==KEY_RIGHT || (sh&&k==KEY_DOWN)?1:k==KEY_UP?-2:2;
            const int next=directRow>=0?start+directRow:int(datum::PageCursor::movePaged(selected,count+1,1,visible,dir).index);
            if (next==selected) return;
            // Keep the first painted selection over an entire FIFO drain.
            // The library never needs Source/Result's oldTop at the same time.
            if (!redraw || navDamage) {
                if (!(navDamage&FocusDirty)) oldTop=selected;
                navDamage|=FocusDirty;
                if(next/visible!=selected/visible)navDamage|=WindowDirty;
            }
            selected=next;
            redraw=true;
            return;
        }
        if (!sh && page==Editor && draft && (draft->palette==1 || draft->palette==2 || draft->palette==5)
            && (k==KEY_UP || k==KEY_DOWN || k==KEY_LEFT || k==KEY_RIGHT)
            && (!redraw || navDamage==PaletteDirty)) {
            // oldTop is vacant in the editor. Keep the originally painted
            // choice over the whole FIFO drain, not just its last arrow.
            if (!redraw) oldTop=draft->choice;
            draft->edit(k,false,0);
            navDamage=PaletteDirty;
            redraw=true;
            return;
        }
        const bool single=!redraw;
        refresh();
        if (k==KEY_SHIFT) {
            shift=!sh;
            if (single && page==Editor) draftPaint=Scratch::Row;
            return;
        }
        if (k==KEY_ON && sh) {
            if(draft){draft->pending=Scratch::None;draft->armed=false;}
            parkRequested=true;quit(PY_SHUTDOWN);return;
        }
        if (page==Editor) { editKey(k,sh,single); return; }
        if ((page==Library || page==Source) &&
            (k==KEY_SYMB || (page==Source && k==KEY_ENTER) ||
             (k==KEY_F1 && (sh || (page==Source && errorRow<0))))) {
            openDraft(page==Library);
            return;
        }
        if (page==Running) {
            if (k==KEY_ON || k==KEY_F6) { asking=false; job.respond(); }
            return;
        }
        if (page==Data) {
            if (k==KEY_F6 || k==KEY_ON) page=Result;
            else if (k==KEY_F5) run();
            else {
                auto &v=*job.data();
                v.page=stats_view::select(k,v.page,v.report.ySlot);
            }
            return;
        }
        if (page==Result && draft && (k==KEY_F1 || k==KEY_ENTER || k==KEY_F6 || k==KEY_ON)) {
            job.clearData();
            page=Editor;
            draft->warn=nullptr;
            if ((k==KEY_F1 || k==KEY_ENTER) && job.status==1 && job.errorLine) {
                draft->locate(job.errorLine);
                draft->warn=UI_TR("Error line. Edit and F5 to retry.","已定位错误行，修改后按 F5");
            }
            return;
        }
        if (page==Result && k==KEY_F4 && job.data()) { page=Data; return; }
        if (page==Help) { page=previous; return; }
        if (k==KEY_F4 || k==KEY_MATH) {
            previous=page; page=Help;helpPage=0; return;
        }
        if (page==Library) {
            if (k==KEY_F6) { parkRequested=true; quit(PY_HOME); }
            else if(k==KEY_ON) {notice=libraryNotice;return;}
            else if (k==KEY_F2) quit(PY_FILES);
            else if (k==KEY_F3) scan();
            else if (k==KEY_F1 || k==KEY_ENTER || k==KEY_F5) {
                wanted[0]=0;
                char path[NameBytes+1]="/";
                if (selected) strcpy(path+1,nameAt(selected-1));
                preview(selected ? path : nullptr);
                if (k==KEY_F5) run();
            }
            return;
        }
        if (k==KEY_F1 && errorRow>=0) {
            page=Source;
            top=errorRow-2;
            if (top>lineCount-Rows) top=lineCount-Rows;
            if (top<0) top=0;
            notice=nullptr;
        } else if (k==KEY_F6 || k==KEY_ON) {
            if (page==Result) { job.clearData(); page=Source; top=sourceTop; notice=nullptr; }
            else if (direct && k==KEY_F6) quit(PY_BACK);
            else if(direct) {notice=nullptr;return;}
            else { page=Library; free(owned); owned=nullptr; src=nullptr; notice=libraryNotice; }
        } else if (k==KEY_F5) run();
        else if (page==Result && (k==KEY_F1 || k==KEY_ENTER)) {
            job.clearData(); page=Source; top=sourceTop; notice=nullptr;
        }
    }

    enum { Send=1, SoftSend=2, Eof=4 };
    static uint8_t replyBit(int k) {
        return k==KEY_ENTER ? Send : k==KEY_F5 ? SoftSend : k==KEY_F4 ? Eof : 0;
    }
    void readKeys(uint32_t &held,uint32_t &next) {
        uint32_t ev;
        while (leave<0 && (ev=ll_vm_pop_key())!=~0U) {
            uint32_t k=ev&0xffff;
            if (promptKeys && staleChoice(k,ev>>16)) continue;
            if (!(ev>>16)) {
                if (held==k) held=~0U;
                if (asking && replyKeys) replyKeys&=~replyBit(k);
                continue;
            }
            SystemNotifyUserActivity();
            key(k);
            held=(k==KEY_UP || k==KEY_DOWN || k==KEY_LEFT || k==KEY_RIGHT) ? k : ~0U;
            next=ll_get_time_ms()+280;
        }
    }
    void armInput(uint32_t &held,uint32_t &next) {
        // First full input() frame has passed endFrame. Keep edits and
        // STOP, but no in-flight Send/EOF can answer this question.
        readKeys(held,next);
        if (!asking) return;
        replyKeys=0;
        if (ll_vm_is_key_down(KEY_ENTER)) replyKeys|=Send;
        if (ll_vm_is_key_down(KEY_F5)) replyKeys|=SoftSend;
        if (ll_vm_is_key_down(KEY_F4)) replyKeys|=Eof;
        shown=true;
    }

    void tick() {
        if (page!=Running) return;
        if (job.collect()) {
            const bool fromBudget=budgetFrame&&!redraw&&!asking&&!UIForceRefresh;
            if (job.status<0) job.out.append("VM startup failed",17);
            page=Result; hasResult=true;
            if (!draft && job.status==1) errorRow=index.findError(src,bytes,job.errorLine);
            top=resultTop=job.out.used()>Rows ? job.out.used()-Rows : 0;
            notice=job.column()?UI_TR("F3: review staged column","F3 查看待写入列"):
                job.matrix()?UI_TR("F3: review matrix","F3 查看矩阵"):nullptr;
            refresh();resultDelta=fromBudget;
        } else if (job.waiting) {
            if (!asking) {
                asking=true;
                shift=shown=false;
                input={};
                refresh();
            }
        } else if ((!draft || draft->pending==Scratch::None) &&
                   uint32_t(ll_get_time_ms()-lastTick)>=250U) {
            uint32_t secNow=(ll_get_time_ms()-job.start)/1000U;
            lastTick=ll_get_time_ms();
            if (secNow!=shownSec) {
                shownSec=secNow;
                if (!redraw) { timerOnly=true; redraw=true; }
            }
        }
    }

    static void keys(UI_Display *d,const char *a,const char *b,const char *c,
                     const char *e,const char *f,const char *g,int active=-1,bool sh=false) {
        const char *labels[]={a,b,c,e,f,g};
        UI_SoftBar::paint(d,labels,active,sh);
    }
    // Source Enter opens a RAM copy, never executes a file. In Result,
    // even Shift+F1 locates the error first; only Source can edit it.
    void navKeys(UI_Display *d) const {
        if (page==Library) {
            keys(d,shift ? UI_TR("New","新建") : UI_TR("View","预览"),UI_TR("Files","文件"),UI_TR("Reload","重载"),shift?UI_TR("Matrix","矩阵"):UI_TR("Help","帮助"),UI_TR("Run","运行"),UI_TR("Back","返回"),-1,shift);
        } else {
            const bool more=(page==Result ? job.out.used() : lineCount)>Rows;
            const bool data=page==Result && job.data();
            const char *f1=errorRow>=0 ? (page==Source && shift ? UI_TR("Edit","编辑") : UI_TR("Locate","定位")) :
                           draft && job.status==1 && job.errorLine ? UI_TR("Fix","修正") :
                           page==Result && !draft ? UI_TR("Source","源码") : (src || draft) ? UI_TR("Edit","编辑") : "";
            keys(d,f1,
                 page==Result&&job.column()&&job.matrix()&&!shift?UI_TR("To M","存矩阵"):more ? UI_TR("Top","页首") : "",
                 page==Result&&!shift&&job.column()?UI_TR("Write","写列"):page==Result&&!shift&&job.matrix()?UI_TR("To M","存矩阵"):more?UI_TR("End","末尾"):"",
                 data?UI_TR("Data","数据"):page==Source?UI_TR("Matrix","矩阵"):UI_TR("Help","帮助"),
                 (src || draft) ? (page==Result ? UI_TR("Again","重跑") : UI_TR("Run","运行")) : "", UI_TR("Back","返回"),
                 -1,shift && page==Source && errorRow>=0);
        }
    }
    void navShift(UI_Display *d) const {
        UI_Chrome::modifier(d,235,shift);
    }

    int libraryRows() const {return notice?int(UI_Chrome::MenuRows::count):int(MenuRows);}
    int libraryPageStatus(UI_Display *d) const {
        const int visible=libraryRows();
        // count is the number of disk scripts. Item zero is the built-in demo.
        return UI_Chrome::pagePill(d,1U+unsigned(selected/visible),1U+unsigned(count/visible),228);
    }
    void library(UI_Display *d,bool partial) const {
        // The normal library always fits six standard rows. Distinct long
        // names display both prefix and suffix in the actual row; a status
        // strip is reserved for real disk/list diagnostics only.
        using Open=UI_Chrome::FullRows;
        using Noted=UI_Chrome::MenuRows;
        const bool compact=notice!=nullptr;
        const bool window=!partial || (navDamage&WindowDirty);
        if (!window && oldTop==selected) return;
        const int top=compact?Noted::top:Open::top,pitch=compact?Noted::pitch:Open::pitch;
        const int visible=libraryRows();
        const int start=selected/visible*visible;
        if(partial&&window){libraryPageStatus(d);d->fillBand(0,top,256,pitch*visible,UI_COL_WHITE);}
        for(int i=0;i<visible && start+i<=count;++i){
            const int id=start+i;
            if (!window && id!=selected && id!=oldTop) continue;
            const char *label=id?nameAt(id-1):UI_TR("Math demo  /  built in","内置数学示例");
            char shortName[37];
            if(id && strlen(label)>36) {
                const size_t n=strlen(label);
                memcpy(shortName,label,12);
                memcpy(shortName+12,"...",3);
                memcpy(shortName+15,label+n-21,22);
                label=shortName;
            }
            UI_Chrome::listRow(d,4,top+i*pitch,244,pitch,id==selected,char('1'+i),label,12);
            if (!window) {d->endFrame();d->beginFrame();}
        }
        if(window && count+1>visible){
            const int height=pitch*visible;
            if (partial)d->draw_rect(250,top,3,height,-1,UI_COL_WHITE);
            d->draw_scrollbar(250,top,height,count+1,visible,start);
        }
        if(!compact || partial)return;
        UI_Chrome::descriptionBand(d,notice,nullptr,true);
    }

    // Reuse only rows of the same immutable source/output. Help, VM state,
    // force-refresh and file changes invalidate the whole frame. The thumb
    // travels with a scanline copy and must be explicitly cleared afterwards.
    void drawRows(UI_Display *d,int delta=0) {
        const int total=page==Result ? job.out.used() : lineCount;
        const int count=delta<0 ? -delta : delta;
        int lo=0, hi=Rows;
        if (count && count<Rows && total>Rows &&
            d->moveScanlines(29+(delta>0 ? count*8 : 0),29+(delta<0 ? count*8 : 0),
                             (Rows-count)*8)) {
            if (delta>0) lo=Rows-count; else hi=count;
        }
        if (delta) {
            d->draw_rect(0,29+lo*8,256,(hi-lo)*8,-1,UI_COL_WHITE);
            d->draw_rect(250,27,3,83,-1,UI_COL_WHITE);
        }
        char buf[Cols+1];
        int pos=page==Source ? index.seek(src,bytes,top+lo) : 0;
        for (int i=lo; i<hi && top+i<total; ++i) {
            const char *row=buf;
            if (page==Source) pos=sourceLine(src,pos,bytes,buf);
            else row=job.out.line(top+i);
            const bool error=page==Source && top+i==errorRow;
            if (error) UI_Chrome::rowFocus(d,1,29+8*i,245,8,true);
            d->draw_text_raw(5,29+8*i,8,UI_COL_TEXT,-1,row);
        }
        if (total>Rows) d->draw_scrollbar(250,27,83,total,Rows,top);
    }
    // Scratch's ASCII messages are control data, not interpreter output.
    // Translate only these exact built-ins (all other bytes stay untouched).
    static const char *draftNotice(const char *s) {
        if (!ui_language_zh || !s || UIFontIsLabel(s)) return s;
        static const struct {const char *en,*zh;} labels[]={
            {"Full: 1024 B. Nothing inserted.","草稿已满，未插入"},
            {"Full: cannot add indented line","草稿已满，无法新增行"},
            {"4 digits max. BS erases one digit.","行号最多四位，BS 删除一位"},
            {"No such line. BS to correct.","没有该行，按 BS 修改"},
            {"Open an empty draft first","请先清空草稿"},
            {"No clear pair by the cursor","光标附近没有配对括号"},
        };
        for (const auto &label:labels) if (!strcmp(s,label.en)) return label.zh;
        return s;
    }

    void drawInput(UI_Display *d,bool partial=false) {
        const auto &a=input;
        const int start=a.cursor>37 ? a.cursor-37 : 0;
        const int stop=a.len>start+38 ? start+38 : a.len;
        const int oldStart=a.oldCursor>37 ? a.oldCursor-37 : 0;
        // A batch or a viewport/arrow change invalidates the field shape.
        partial=partial && a.oldLen!=255 && start==oldStart &&
                ((a.oldLen>start+38)==(a.len>start+38));
        const bool changed=a.len!=a.oldLen;
        if (!partial || changed || a.oldCursor!=a.cursor) {
            int first=start;
            if (!partial) {
                d->draw_rect(0,78,256,34,-1,UI_COL_WHITE);
                UI_Chrome::inputField(d,6,78,244,16,1);
                if (start) d->draw_text_raw(0,82,8,UI_COL_INK,-1,"<");
                if (a.len>stop) d->draw_text_raw(250,82,8,UI_COL_INK,-1,">");
            } else {
                // The ten-pixel caret overlaps the final column of the
                // previous eight-pixel glyph. Restore it, not the border.
                d->draw_vline(11+(a.oldCursor-start)*6,81,90,UI_COL_WHITE);
                first=changed && a.cursor<a.oldCursor ? a.cursor : a.oldCursor;
                if (first>start) --first;
                const int to=a.oldLen>start+38 ? start+38 : a.oldLen;
                const int end=changed ? (to>stop ? to : stop) : a.oldCursor;
                if (end>first) d->draw_rect(12+6*(first-start),82,6*(end-first),8,-1,UI_COL_WHITE);
            }
            const int end=partial && !changed ? a.oldCursor : stop;
            if (end>first) {
                char buf[39];
                memcpy(buf,a.text+first,end-first);
                buf[end-first]=0;
                d->draw_text_raw(12+6*(first-start),82,8,UI_COL_INK,-1,buf);
            }
            d->draw_vline(11+(a.cursor-start)*6,81,90,UI_COL_INK);
        }
        const bool same=partial && a.oldShift==shift && a.oldAlpha==a.alpha &&
                        !a.oldNotice && !a.notice;
        if (same && !changed) return;
        Caption c;
        if (partial) { d->endFrame(); d->beginFrame(); }
        if (same && ((a.oldLen<10)==(a.len<10))) {
            // The digit count did not change; preserve the usage hint.
            c.count(a.len);
            const int x=5+6*(shift ? 7 : 5);
            d->draw_rect(x,99,6*c.len,8,-1,UI_COL_WHITE);
            d->draw_text_raw(x,99,8,UI_COL_MUTED,-1,c.text);
            return;
        }
        if (a.notice) {UI_Chrome::descriptionBand(d,a.notice,nullptr,true);return;}
        if(partial && a.oldNotice)d->fillBand(0,UI_Chrome::descriptionRule,256,
                                              UI_Chrome::bottom-UI_Chrome::descriptionRule,UI_COL_WHITE);
        else if(partial)d->draw_rect(5,99,246,8,-1,UI_COL_WHITE);
        if (shift) c.add("S ");
        c.add(a.alpha==1 ? "ABC" : a.alpha ? "abc" : "123");
        c.add("  "); c.count(a.len);
        c.add("/64"); // actual input length; static shortcuts belong to help
        d->draw_text_raw(5,99,8,UI_COL_MUTED,-1,c.text);
    }

    static void numberCell(UI_Display *d,int y,int line,bool active) {
        Caption value;value.count(unsigned(line));
        const int fg=active ? UI_COL_TEXT : UI_COL_MUTED;
        d->draw_rect(0,y,28,8,-1,UI_COL_WHITE);
        if (active) d->draw_vline(2,y+1,y+6,UI_COL_FOCUS_FG);
        d->draw_text_raw(26-6*value.len,y,8,fg,-1,value.text);
    }
    static void draftCard(UI_Display *d,const char *title,const char *aside="") {
        d->fillBand(0,14,256,98,UI_COL_WHITE);
        UI_Chrome::topBar(d);
        if(!strncmp(title,"Python ",7))title+=7;
        char ctx[48];snprintf(ctx,sizeof(ctx),"%s%s%s",title,*aside?"  ":"",*aside?aside:"");
        UI_Chrome::titleStatus(d,"Python",ctx);
    }
    using LineBands=UI_RowBands<UI_CONTENT_Y,UI_Chrome::descriptionRule,8,10>;
    static void helpRows(UI_Display *d,const char *const *rows,unsigned count,unsigned page) {
        constexpr unsigned per=UI_Chrome::FullRows::count;
        const unsigned pages=(count+per-1)/per;
        if(page>=pages)page=pages-1;
        const unsigned first=page*per;
        for(unsigned i=first;i<count&&i<first+per;++i) {
            const int y=UI_Chrome::FullRows::at(i-first),face=UIFontIsLabel(rows[i])?12:8;
            d->draw_text_clipped(7,UI_Chrome::baseline(y,16,face),242,face,UI_COL_TEXT,-1,rows[i]);
        }
        if(pages>1)UI_Chrome::pagePill(d,page+1,pages,251);
        keys(d,"1","2",pages>2?"3":"",pages>3?"4":"", "",UI_TR("Back","返回"),int(page));
    }
    void drawLineMap(UI_Display *d) const {
        const Scratch &a=*draft;
        const int n=a.lineCount(),want=a.target();
        Caption mode;
        mode.count(unsigned(want));
        mode.add(" / ");mode.count(unsigned(n));
        draftCard(d,UI_TR("Go to line","跳到行号"),mode.text);
        int top=want-3;
        if (top>n-LineBands::count+1) top=n-LineBands::count+1;
        if (top<1) top=1;
        int p=0;
        for (int i=1;i<top;++i) p=a.end(p)+1;
        for (int k=0;k<LineBands::count && p<=a.len;++k) {
            const int stop=a.end(p),y=LineBands::at(k);
            const bool selected=top+k==want;
            const bool more=stop-p>36;
            const int count=more ? 35 : stop-p;
            char row[37];memcpy(row,a.text+p,count);row[count]=0;
            Caption value;value.count(unsigned(top+k));
            if (selected) UI_Chrome::rowFocus(d,7,y,242,10,true);
            // Unselected source line numbers are paper text, not digit shortcuts.
            // The ordinary gutter rule must not intersect a four-digit line.
            if (value.len<4) d->draw_vline(30,y,y+9,UI_COL_GROUP);
            const int numX=value.len==4 ? 9 : 28-6*value.len;
            d->draw_text_raw(numX,y+1,8,UI_COL_TEXT,-1,value.text);
            d->draw_text_raw(32,y+1,8,UI_COL_INK,-1,row);
            if (more) d->draw_text_raw(242,y+1,8,UI_COL_MUTED,-1,">");
            p=stop+1;
        }
        const char *hint=a.warn ? draftNotice(a.warn) :
            want<1 || want>n ? UI_TR("Outside draft. BS to edit.","超出草稿范围，BS 编辑") :
                             UI_TR("Digits: line   Left/right: 10 rows","输入行号，左右移动 10 行");
        UI_Chrome::descriptionBand(d,hint,nullptr,a.warn || want<1 || want>n);
        keys(d,UI_TR("Top","页首"),UI_TR("End","末尾"),"","",UI_TR("Go","跳转"),UI_TR("Back","返回"));
    }
    static void starterRow(UI_Display *d,int i,bool selected) {
        const char *label=lens::sampleTitle(i,ui_language_zh);
        datum::StandardMenu::drawRow(d,4,UI_Chrome::MenuRows::at(i),248,selected,char('1'+i),label);
    }
    void drawStarters(UI_Display *d,int previous=-1) const {
        const Scratch &a=*draft;
        if (previous<0) {
            draftCard(d,UI_TR("Starters","示例"));
            for (int i=0;i<lens::Examples;++i) starterRow(d,i,i==a.choice);
            keys(d,"","","","",a.len?"":UI_TR("Insert","插入"),UI_TR("Back","返回"));
        } else if (previous!=a.choice) {
            d->beginFrame(); starterRow(d,previous,false); d->endFrame();
            d->beginFrame(); starterRow(d,a.choice,true); d->endFrame();
        }
        // A queued wrap can end on the same row after clearing a warning.
        const char *hint=a.warn?draftNotice(a.warn):a.len ?
            UI_TR("Requires an empty RAM draft","请先清空草稿") : lens::sampleAim(a.choice,ui_language_zh);
        d->beginFrame();
        UI_Chrome::descriptionBand(d,hint,nullptr,a.warn || a.len);
        d->endFrame();
    }
    // Coordinates refer to the last completed paint. Reconstruct both
    // marked glyphs before moving scanlines or patching individual bytes.
    static void tintCell(UI_Display *d,uint16_t code,bool show) {
        if (!code) return;
        const int x=lens::Origin+6*lens::column(code),y=17+8*lens::row(code);
        const char token[]={lens::glyph(code),0};
        d->draw_rect(x,y,6,8,-1,show?UI_COL_FOCUS_BG:UI_COL_WHITE);
        d->draw_text_raw(x,y,8,UI_COL_INK,-1,token);
        if (show) d->draw_hline(x,x+5,y+7,UI_COL_INK);
    }
    static uint16_t mark(const Scratch &a,int index,int begin,int end,int active) {
        int row=active;
        if (index<begin) {
            do {
                if (!row || !begin) return 0;
                --row;begin=a.start(begin-1);
            } while (index<begin);
        } else if (index>=end) {
            do {
                if (row+1>=Scratch::Height || end==a.len) return 0;
                ++row;begin=end+1;end=a.end(begin);
            } while (index>=end);
        }
        return lens::cell(row,index-begin-(row==active?a.left:0),lens::symbol(a.text[index]));
    }
    void draftLine(UI_Display *d,int index,int start,int stop,int left,int cursor,bool partial=false) {
        const int y=17+8*index;
        const bool numbered=draft->numbered;
        const int x=numbered ? int(lens::Origin) : 8;
        const int limit=draft->width();
        if (numbered && !partial) numberCell(d,y,draft->top+index+1,cursor>=0);
        char row[Scratch::Width+1];
        const int n=stop-start-left;
        const int take=n>limit ? limit : n;
        memcpy(row,draft->text+start+left,take);
        row[take]=0;
        const int arrows=(left>0) | ((take<n)<<1);
        auto &a=*draft;
        bool ready=false;
        if (partial && a.oldArrows==arrows) {
            if (cursor-left==a.oldCaret && !strcmp(row,a.oldText)) return;
            // The old caret falls in the last column of its preceding
            // glyph, or in the white left margin. Reconstruct that cell
            // even when its character is unchanged.
            if (a.oldCaret) a.oldText[a.oldCaret-1]=1;
            else d->draw_vline(x-1,y,y+7,UI_COL_WHITE);
            ready=d->updateLabel8(x,y,a.oldText,row);
        }
        if (!ready) {
            if (partial) d->draw_rect(numbered?28:0,y,numbered?228:256,8,-1,UI_COL_WHITE);
            d->draw_text_raw(x,y,8,UI_COL_INK,-1,row);
            if (left) d->draw_text_raw(x-8,y,8,UI_COL_MUTED,-1,"<");
            if (take<n) d->draw_text_raw(249,y,8,UI_COL_MUTED,-1,">");
        }
        if (cursor>=0) {
            a.oldCaret=cursor-left;
            a.oldArrows=arrows;
            memcpy(a.oldText,row,take+1);
            d->draw_vline(x-1+6*a.oldCaret,y,y+7,UI_COL_BLACK);
        }
    }

    static void symbolCell(UI_Display *d,int i,int selected) {
        constexpr int cols=5,w=240/cols;
        const int x=9+(i%cols)*w,y=UI_Chrome::FullRows::glyph(i/cols,12);
        UI_Chrome::browseFocus(d,x,y,w-3,12,i==selected,UI_COL_CARD);
        const char c[]={Scratch::symbol(i),0};
        const char *label=c[0]==' '?UI_TR("space","空格"):c;
        const bool wide=UIFontIsLabel(label);
        d->draw_text_centered(x,y+(wide?0:2),w-3,wide?12:8,UI_COL_INK,-1,label);
    }
    static void drawPalette(UI_Display *d,const Scratch &a,int before=-1) {
        const bool symbols=a.palette==1;
        if (before==a.choice) return;
        const bool full=before<0 || (!symbols && before/10!=a.choice/10);
        datum::MenuSource src{};
        if(!symbols){
            src.count=15;src.layout=datum::MenuLayout::TwoCol;
            src.labelFn=[](void*,unsigned i,char*,size_t){return Scratch::snippet(int(i)).label;};
            src.descFn=[](void*,unsigned i,char*,size_t){return Scratch::snippet(int(i)).code;};
        }
        d->beginFrame();
        if(full) {
            draftCard(d,symbols?UI_TR("Symbols","符号"):UI_TR("Snippets","代码"));
            if(!symbols)datum::StandardMenu::drawPagePill(d,src,unsigned(a.choice),228);
            keys(d,"","",UI_TR("Sym","符号"),UI_TR("Code","代码"),UI_TR("Insert","插入"),UI_TR("Back","返回"),symbols?2:3);
        }
        if(!symbols){
            datum::StandardMenu::draw(d,src,unsigned(a.choice),full?-1:before);
        }else if(full){
            for(int r=0;r<UI_Chrome::FullRows::count;++r){
                const int y=UI_Chrome::FullRows::glyph(r,12);
                d->draw_rect(8,y,240,12,-1,UI_COL_CARD);
                for(int c=1;c<5;++c)d->draw_vline(7+c*48,y+2,y+9,UI_COL_GROUP);
            }
            for(int i=0;i<30;++i)symbolCell(d,i,a.choice);
        }else{
            symbolCell(d,before,a.choice);d->endFrame();d->beginFrame();symbolCell(d,a.choice,a.choice);
        }
        d->endFrame();
    }

    void drawDraft(UI_Display *d) {
        Scratch &a=*draft;
        const bool confirm=a.pending!=Scratch::None;
        const bool partial=draftPaint!=Scratch::Repaint && !a.palette && !confirm;
        const int delta=(draftPaint==Scratch::Later)-(draftPaint==Scratch::Earlier);
        draftPaint=Scratch::Repaint;
        if (!partial) {
            d->clear();d->draw_hline(0,255,UI_TOPBAR_H-1,UI_COL_TOP_RULE);
            const char *mode=a.palette==3?UI_TR("Help","帮助"):UI_TR("RAM draft","内存草稿");
            char context[56];
            const char *shown=mode;
            if(!a.palette&&!a.library&&title[0]&&!haveViews()){
                const size_t n=strlen(title);const char *source=title;
                if(n>20)source=title+n-17;
                snprintf(context,sizeof(context),"%s %s%s",mode,n>20?"...":"",source);
                shown=context;
            }
            viewTitle(d,shown);
            navShift(d);
        }
        if (confirm) {
            const bool wipe=a.pending==Scratch::Clear;
            UI_Modal::drawCard(d,wipe ? UI_TR("Clear draft?","清空草稿？") : UI_TR("Discard draft?","丢弃草稿？"),
                               wipe ? UI_TR("The draft will become empty.","草稿中的代码将被清空。") :
                                      UI_TR("Unsaved edits will be lost.","未保存的草稿修改将丢失。"),
                               UI_TR("Files on disk will not change.","磁盘文件不受影响。"));
            keys(d,"","","","",wipe ? UI_TR("Clear","清空") : UI_TR("Drop","丢弃"),
                 UI_TR("Keep","保留"));
            return;
        }
        if (a.palette==4) {drawLineMap(d);navShift(d);return;}
        if (a.palette==5) {drawStarters(d);navShift(d);return;}
        if (a.palette==3) {
            static const char *const zh[]={
                "\x1f" "F1/ALPHA 切换 abc、ABC、数字",
                "\x1f" "F2 空格，SHIFT+F2 四个空格",
                "\x1f" "F3 符号，F4 代码，SHIFT+F4 示例",
                "\x1f" "VARS =，X x，x^y **，SHIFT+x^y ^",
                "\x1f" "ENTER 换行，冒号后缩进",
                "\x1f" "SHIFT+方向键到行/文首尾",
                "\x1f" "NUM 行号，SHIFT+NUM 跳行",
                "\x1f" "PLOT 跳至配对括号",
                "\x1f" "SHIFT+BS 清空，F5 运行，F6 返回",
                "\x1f" "草稿不存盘，断电丢失"};
            static const char *const en[]={"F1 / ALPHA: abc, ABC, numbers",
                "F2: space   SH+F2: four spaces",
                "F3: symbols  F4: code  SH+F4: starters",
                "VARS: =   X: x   x^y: **   SH+x^y: ^",
                "ENTER: newline, indent after colon",
                "SH+arrows: line / file ends",
                "NUM: line numbers    SH+NUM: go to",
                "PLOT: jump to matching bracket",
                "SH+BS: clear   F5: run   F6: back",
                "No saving. Power-off drops the draft."};
            helpRows(d,ui_language_zh?zh:en,10,unsigned(a.choice));
            return;
        }
        if (a.palette) { drawPalette(d,a); navShift(d);return; }
        // Only a single event after a clean paint takes this path. Merged
        // FIFO edits, prompts, help, newlines and force-refresh repaint.
        const bool erased=partial && (a.firstTint || a.lastTint);
        if (erased) {tintCell(d,a.firstTint,false);tintCell(d,a.lastTint,false);}
        a.firstTint=a.lastTint=0;
        const bool same=partial && !delta;
        const int line=partial ? int(a.oldLine)+delta : a.line();
        const int begin=same ? int(a.oldStart) : a.start(a.pos);
        const int stop=same ? a.len-a.oldTrail : a.end(a.pos);
        const int top=a.top;
        const int col=a.scroll(line,begin,stop);
        const int active=line-a.top;
        const int slide=a.top-top;
        if (same) {
            draftLine(d,active,begin,stop,a.left,col,true);
        } else if (partial && (!slide ||
                   d->moveScanlines(17+(slide>0 ? 8 : 0),17+(slide<0 ? 8 : 0),
                                    (Scratch::Height-1)*8))) {
            // The active line changes by exactly one. The previous caret
            // row remains on screen but must lose its horizontal scroll.
            const int prev=int(a.oldLine)-a.top;
            d->draw_rect(0,17+8*(prev<active ? prev : active),256,16,-1,UI_COL_WHITE);
            draftLine(d,prev,a.oldStart,a.len-a.oldTrail,0,-1);
            draftLine(d,active,begin,stop,a.left,col);
        } else {
            if (partial) d->draw_rect(0,17,256,Scratch::Height*8,-1,UI_COL_WHITE);
            int at=begin;
            for (int j=0;j<active;++j) at=a.start(at-1);
            for (int j=0;j<Scratch::Height && at<=a.len;++j) {
                const int end=j==active ? stop : a.end(at);
                draftLine(d,j,at,end,j==active ? a.left : 0,j==active ? col : -1);
                at=end+1;
            }
        }
        if (a.numbered) {
            const auto pair=lens::locate(a.text,a.len,a.pos);
            if (pair.live()) {
                a.firstTint=mark(a,pair.at,begin,stop,active);
                a.lastTint=mark(a,pair.mate,begin,stop,active);
                tintCell(d,a.firstTint,true);tintCell(d,a.lastTint,true);
            }
            if (erased || pair.live()) {
                const int y=17+8*active;
                d->draw_vline(lens::Origin-1+6*(col-a.left),y,y+7,UI_COL_BLACK);
            }
        }
        a.oldLine=line; a.oldStart=begin; a.oldTrail=a.len-stop;
        if (partial) { d->endFrame(); d->beginFrame(); }
        Caption pos;
        pos.text[0]=0;
        if (ui_language_zh && !a.warn) {
            pos.add("\x1f");
            if (shift) pos.add("S ");
            pos.add(a.alpha==1 ? "abc" : a.alpha==2 ? "ABC" : "123");
            pos.add("  行"); pos.count(line+1); pos.add(" 列"); pos.count(col+1);
            pos.add("  "); pos.count(a.len); pos.add("/1024 B");
            if (a.dirty) pos.add(" *");
        } else if (!ui_language_zh) a.status(pos,shift,line,col);
        static_assert(sizeof(a.oldStatus)==sizeof(pos.text),"Draft status cache");
        if (ui_language_zh) {
            const char *status=a.warn ? draftNotice(a.warn) : pos.text;
            const bool wide=UIFontIsLabel(status);
            if (!partial || a.warn || strcmp(a.oldStatus,pos.text)) {
                bool delta=false;
#ifdef EXISTOS_UI_ZH
                // The fixed text and unchanged digit cells need not be
                // retransmitted on each cursor step. Warning transitions
                // still clear the complete, differently styled band.
                if (partial && !a.warn)
                    delta=d->updateTaggedLabel12(6,99,244,a.oldStatus,pos.text);
#endif
                if (!delta) {
                    if (partial) d->draw_rect(0,99,256,12,-1,UI_COL_WHITE);
                    d->draw_text_clipped(6,wide?99:100,244,wide?12:8,UI_COL_INK,-1,status);
                }
            }
        } else if (!partial || !d->updateLabel8(6,100,a.oldStatus,pos.text)) {
            if (partial) d->draw_rect(0,99,256,11,-1,UI_COL_WHITE);
            d->draw_text_raw(6,100,8,UI_COL_INK,-1,pos.text);
        }
        memcpy(a.oldStatus,pos.text,pos.len+1);
        if (!partial || a.oldShift!=shift) {
            navShift(d);
            if (partial) { d->endFrame(); d->beginFrame(); }
            keys(d,UI_TR("Alpha","字母"),shift ? UI_TR("Tab","缩进") : UI_TR("Space","空格"),UI_TR("Sym","符号"),shift ? UI_TR("Start","示例") : UI_TR("Code","代码"),UI_TR("Run","运行"),UI_TR("Back","返回"),-1,shift);
        }
        a.oldShift=shift;
    }

    void drawBudget(UI_Display *d) {
        char buf[Cols+1];
        shownSec=(ll_get_time_ms()-job.start)/1000U;
        snprintf(buf,sizeof(buf),UI_TR("%lus  /  30s budget","%lu 秒 / 上限 30 秒"),(unsigned long)shownSec);
        d->draw_text_centered(0,48,256,12,UI_COL_TEXT,-1,buf);
    }

    void draw(UI_Display *d) {
        redraw=false;
        d->resetClip();
        if (navDamage==PaletteDirty) {
            navDamage=0;
            if (draft->palette==5) drawStarters(d,oldTop);
            else drawPalette(d,*draft,oldTop);
            return;
        }
        d->beginFrame();
        if (draft && (page==Editor || draft->pending!=Scratch::None)) {
            drawDraft(d);
            d->endFrame();
            return;
        }
        if (traceOnly) {
            traceOnly=false;
            auto &v=*job.data();
            stats_view::repaint(d,v.report,v.page,v.point,v.trace,input.text);
            d->endFrame();
            return;
        }
        if (inputOnly && asking) {
            inputOnly=false;
            drawInput(d,true);
            d->endFrame();
            return;
        }
        if (navDamage) {
            if (navDamage&FocusDirty) library(d,true);
            if ((navDamage&RowsDirty) && oldTop!=top) drawRows(d,top-oldTop);
            d->endFrame();
            if (navDamage&NavDirty) {
                d->beginFrame();
                navShift(d);
                d->endFrame();
                if (page==Library || (page==Source && errorRow>=0)) navKeys(d);
            }
            navDamage=0;
            return;
        }
        if (timerOnly && page==Running && !asking) {
            timerOnly=false;
            d->draw_rect(0,46,256,16,-1,UI_COL_WHITE);
            drawBudget(d);
            d->endFrame();
            return;
        }
        const bool resultStrip=resultDelta&&page==Result;
        resultDelta=false;
        if(resultStrip){
            // A fully presented plain Running frame has only one line of ink
            // in the output rows: the budget at y=48. Title, subtitle and
            // softkeys get their ordinary painters; nothing borrowed stays.
            d->fillBand(0,46,256,16,UI_COL_WHITE);
            d->setClip(41,0,255,13); // unchanged Python identity (x=5..40)
            UI_Chrome::topBar(d);
        }else{
            d->clear();d->draw_hline(0,255,UI_TOPBAR_H-1,UI_COL_TOP_RULE);
        }
        char buf[Cols+1];
        if (page==Library) {
            if (ui_language_zh) snprintf(buf,sizeof(buf),"\x1f" "v1.28 / %d 个文件",count);
            else snprintf(buf,sizeof(buf),"v1.28  /  %d file%s",count,count==1?"":"s");
        }
        else if (page==Data) {
            const auto &v=*job.data();
            stats_view::caption(buf,sizeof(buf),v.report,v.page,0);
        }
        else if (page==Help) strcpy(buf,UI_TR("Help","帮助"));
        else if(page==MatrixPick) strcpy(buf,UI_TR("Matrix","矩阵"));
        else if(page==MatrixReview)snprintf(buf,sizeof(buf),"M%u  %ux%u",unsigned(job.matrix()->slot)+1,unsigned(job.matrix()->rows),unsigned(job.matrix()->cols));
        else if (page==ColumnReview) snprintf(buf,sizeof(buf),UI_TR("Write col %c","写列 %c"),'A'+job.column()->col);
        else if (page==Running) strcpy(buf,asking ? "input()  /  ENTER" : job.stop ? "Stopping..." : "Running");
        else if (page==Source && errorRow>=0)
            snprintf(buf,sizeof(buf),haveViews()?UI_TR("Line %u","第 %u 行"):
                     UI_TR("Line %u   SYMB: edit","第 %u 行  SYMB 编辑"),job.errorLine);
        else if (page==Source) snprintf(buf,sizeof(buf),haveViews()?"%d B":UI_TR("Source  %d B","源码  %d B"),bytes);
        else {
            // The capsule leaves room for the actual outcome, not a generic
            // "Last: ...". Elapsed time belongs to the output header's second line.
            const char *status=job.timedOut?UI_TR("Timeout","超时"):!job.status?UI_TR("Done","完成"):
                               job.stop?UI_TR("Stopped","已停止"):UI_TR("Error","错误");
            strcpy(buf,status);
        }
        // Display-only replacements for fixed states; never pass localized labels into the fixed ASCII status buffer.
        const char *shown=buf;
        if (ui_language_zh) {
            if (page==Running) shown=asking ? "\x1f" "input()  ENTER 发送" :
                                               job.stop ? "正在停止" : "正在运行";
        }
        if(page==Library)UI_Chrome::titleStatus(d,"Python",shown,libraryPageStatus(d));
        else viewTitle(d,shown);
        if(resultStrip)d->resetClip();
        if (page==Library || page==Source || page==Result) navShift(d);
        if(page==MatrixPick){
            // Draw all 9 rounded badges (1-9) + x=127 divider even when hp==0 ("None"),
            // using non-inverted crisp active badge (255 fill + 1px INK border + INK digit).
            const uint8_t hp=helpPage;
            d->draw_vline(datum::MenuMetrics::col2DivX,datum::MenuMetrics::top+2,
                          datum::MenuMetrics::top+5*datum::MenuMetrics::rowH-3,UI_COL_GROUP);
            for(unsigned i=0;i<9;++i){
                const int col=int(i&1),row=int(i>>1);
                const int x=col?datum::MenuMetrics::col2RightX:datum::MenuMetrics::col2LeftX;
                const int y=datum::MenuMetrics::rowAt(row);
                const int w=datum::MenuMetrics::col2W;
                const bool sel=(hp==i+1);
                char name[4]={'M',char('1'+i),0};
                const unsigned dim=job.extras?job.extras->pickerShapes[i]:254;char shape[16];
                const char *hint=dim==0?UI_TR("Empty","空"):dim==253?UI_TR("Draft","编辑中"):dim==254?"?":dim==255?UI_TR("Other","其他"):shape;
                if(hint==shape)snprintf(shape,sizeof(shape),"%ux%u",dim/8,dim%8);
                datum::StandardMenu::drawRow(d,x,y,w,sel,char('1'+i),name,hint);
                if(sel){
                    d->draw_round_rect(x+5,y+3,11,11,UI_COL_INK,UI_COL_WHITE);
                    d->draw_char_ascii(x+8,y+5,char('1'+i),8,UI_COL_INK,-1);
                }
            }
            char desc[48];
            if(!hp) strcpy(desc,UI_TR("No source selected (press 1-9)","未选择矩阵来源（按 1-9 选择）"));
            else snprintf(desc,sizeof(desc),UI_TR("matrix_get() source: M%u","matrix_get() 读取来源：M%u"),unsigned(hp));
            UI_Chrome::descriptionBand(d,desc);
            keys(d,UI_TR("None","无"),"","","",UI_TR("OK","确定"),UI_TR("Cancel","取消"));
        }else if(page==MatrixReview){
            const auto &m=*job.matrix();
            using R=UI_Chrome::FullRows;
            for(unsigned row=0;row<m.rows;++row){
                char pos[14],text[32];
                snprintf(pos,sizeof(pos),"[%u,%u]",row+1,unsigned(helpPage)+1);
                calc_decimal::format(text,m.values[row*m.cols+helpPage],17);
                d->draw_text_raw(8,R::at(row)+4,8,UI_COL_MUTED,-1,pos);
                d->draw_text_clipped(72,R::at(row)+4,172,8,UI_COL_INK,-1,text);
            }
            UI_Chrome::descriptionBand(d,notice?notice:oldTop==PYMAT_EMPTY?(m.rounded?UI_TR("~ Native precision","~ 按计算精度保存"):UI_TR("Empty slot","空槽")):Job::matrixMessage(oldTop),nullptr,notice||oldTop!=PYMAT_EMPTY);
            keys(d,"","","","",oldTop==PYMAT_EMPTY?UI_TR("Save","保存"):"",UI_TR("Cancel","取消"));
        }else if(page==ColumnReview){
            const auto &c=*job.column();const int target=CalcDataColumnStatus(c.col);
            char text[48];snprintf(text,sizeof(text),UI_TR("Rows=%u  Missing=%u","行数=%u  缺失=%u"),unsigned(c.rows),unsigned(c.missing));
            d->draw_text_raw(7,UI_Chrome::FullRows::at(0)+2,12,UI_COL_INK,-1,text);
            char number[32];unsigned end=c.rows,first=0;
            while(first<end&&!std::isfinite(c.values[first]))++first;
            while(end>first&&!std::isfinite(c.values[end-1]))--end;
            if(first<end){
                calc_decimal::format(number,c.values[first],14);snprintf(text,sizeof(text),"[%u] %s",first+1,number);
                d->draw_text_clipped(7,UI_Chrome::FullRows::at(1)+4,242,8,UI_COL_INK,-1,text);
                calc_decimal::format(number,c.values[end-1],14);snprintf(text,sizeof(text),"[%u] %s",end,number);
                d->draw_text_clipped(7,UI_Chrome::FullRows::at(2)+4,242,8,UI_COL_INK,-1,text);
            }
            const char *state=target==0?UI_TR("Empty target; RAM only","目标空列；只写内存"):target>0?
                UI_TR("Target occupied; cannot apply","目标列已有数值，禁止写入"):
                UI_TR("Open Data and finish cell edit","先打开数据表并完成编辑");
            d->draw_text_clipped(7,UI_Chrome::FullRows::at(3)+2,242,12,UI_COL_INK,-1,state);
            const char *foot=notice?notice:UI_TR("F5 applies; save later in Data","F5 应用；在数据表保存");
            if(target==0||notice)UI_Chrome::descriptionBand(d,foot,nullptr,notice!=nullptr);
            keys(d,"","","","",target==0?UI_TR("Apply","应用"):"",UI_TR("Cancel","取消"));
        } else if (page==Data) {
            auto &v=*job.data();
            const bool paired=v.report.ySlot;
            stats_view::draw(d,v.report,v.page,v.point,0,v.trace,input.text);
            keys(d,stats_view::axisKey(0,v.page,paired),stats_view::axisKey(1,v.page,paired),
                 paired ? UI_TR("Fit","拟合") : "",paired ? stats_view::plotKey(v.page) : "",UI_TR("Again","重跑"),UI_TR("Back","返回"));
        } else if (asking) {
            // The worker is parked. No output row can change until respond().
            const int used=job.out.used();
            const int from=used>7 ? used-7 : 0;
            for (int i=from; i<used-1; ++i)
                d->draw_text_raw(5,15+8*(i-from),8,UI_COL_MUTED,-1,job.out.line(i));
            const char *prompt=job.out.line(used-1);
            d->draw_rect(0,64,256,13,-1,UI_COL_ALT_ROW);
            const bool wide=!*prompt && ui_language_zh;
            d->draw_text_clipped(5,wide?65:67,246,wide?12:8,UI_COL_INK,-1,*prompt ? prompt : UI_TR("Enter text:","输入文字："));
            drawInput(d);
            keys(d,UI_TR("Alpha","字母"),UI_TR("Space","空格"),"e","EOF",UI_TR("Send","发送"),UI_TR("Stop","停止"));
        } else if (page==Library) {
            library(d,false);
            navKeys(d);
        } else if (page==Help) {
            const char *help[]={UI_TR("1. Save hello.py as UTF-8, up to 8 KiB.","将 hello.py 保存为 UTF-8，至多 8 KiB"),
                UI_TR("2. Power on holding F2 (USB data disk).","按住 F2 开机进入 USB 数据盘"),
                UI_TR("3. Copy to root; eject. USB: VIEWS.","复制到根目录，弹出后在 USB 屏按 VIEWS"),
                UI_TR("4. F5 runs. SYMB: new/edit RAM copy.","F5 运行，SYMB 新建或编辑草稿"),
                UI_TR("   F2 Files also opens nested .py files.","F2 文件也可打开子目录脚本"),
                UI_TR("input(): 64 chars. No script disk I/O.","input() 至多 64 字节，脚本不写盘"),
                UI_TR("ON: stop. Arrows: scroll. Use print().","ON 停止，上下翻阅，用 print() 输出"),
                UI_TR("Only run scripts you trust.","仅运行可信脚本"),
                UI_TR("Data bridge: APPS 4, finish editing.","数据桥：打开应用4并完成编辑"),
                UI_TR("Read parked worksheet (no disk load).","仅读取保留的表，不从磁盘加载"),
                UI_TR("data_col('A') -> list; None is blank.","data_col('A') 读取，None 为空"),
                UI_TR("write_col('C',[1,None,2]) stages.","write_col('C',[1,None,2]) 待写"),
                UI_TR("1..256 rows. Last staged call wins.","1 至 256 行；保留最后一次待写"),
                UI_TR("F3 review, F5 apply to EMPTY column.","F3 查看，F5 应用至空列"),
                UI_TR("Data F5 saves. No automatic disk write.","在数据表按F5保存，不自动写盘"),
                UI_TR("Matrix: open APPS 6 first.","矩阵：先打开应用6"),
                "matrix_get('M1')",
                UI_TR("Source F4: choose saved M1..M9.","源码 F4 选择矩阵来源"),
                "matrix_set('M2',[[1,2],[3,4]])",
                UI_TR("F3 review; empty slot only. F5 saves.","查看待写矩阵，仅空槽，F5 保存")};
            helpRows(d,help,sizeof(help)/sizeof(*help),helpPage);
        } else {
            d->draw_rect(0,14,256,12,-1,UI_COL_CARD);
            d->draw_hline(0,255,26,UI_COL_RULE);
            const char *subtitle=notice ? notice : (page==Result && job.out.dropped ?
                UI_TR("Earlier output omitted (last 64 rows)","仅显示最后 64 行") :
                draft ? UI_TR("Scratch / RAM only","草稿仅存内存") :
                src==demo ? UI_TR("Demo: math.py","内置示例：math.py") : title);
            int edge=249;
            if(page==Result){
                char elapsed[28];
                snprintf(elapsed,sizeof(elapsed),UI_TR("Last %lums","上次 %lums"),(unsigned long)job.elapsed);
                const int face=UIFontIsLabel(elapsed)?12:8;
                edge-=d->measure_text_px(elapsed,face);
                d->draw_text_raw(edge,face==12?14:16,face,UI_COL_SECONDARY,-1,elapsed);
                edge-=5;
            }
            const bool wide=UIFontIsLabel(subtitle);
            d->draw_text_clipped(5,wide?14:16,edge-5,wide?12:8,UI_COL_SECONDARY,-1,subtitle);
            if (page==Running) {
                budgetFrame=true;drawBudget(d);
                keys(d,"","","","","",UI_TR("Stop","停止"));
            } else {
                const bool data=page==Result && job.data();
                if (data && job.out.used()==1 && !job.out.col)
                    d->draw_text_centered(0,60,256,12,UI_COL_TEXT,-1,UI_TR("F4: view script data","F4 查看脚本数据"));
                else if (page==Result && job.status<0 && ui_language_zh)
                    d->draw_text_clipped(5,29,246,12,UI_COL_TEXT,-1,"虚拟机启动失败");
                else drawRows(d);
                navKeys(d);
            }
        }
        d->endFrame();
    }
};
static_assert(sizeof(App)<=5120,"Keep the Python browser below 5 KiB");
} // namespace pyapp

static pyapp::App *parkedPython=nullptr;
bool PythonHotHasUnsaved(){return false;}

static bool captureParkedPython(datum_session::Writer &w) {
    if (!parkedPython) return false;
    const auto *a = parkedPython;
    const bool hasDraft = a->draft != nullptr && a->draft->len > 0;
    if (!hasDraft && a->selected == 0) return false;
    uint8_t flags = 0;
    if (hasDraft) {
        flags |= 1u;
        if (a->draft->dirty) flags |= 2u;
        if (a->draft->library) flags |= 4u;
        if (a->draft->numbered) flags |= 8u;
    }
    size_t lenOff = 0;
    if (!w.beginTag(datum_session::Tag::PythonState, lenOff)) return false;
    if (!w.putU8(flags) ||
        !w.putU16(hasDraft ? uint16_t(a->draft->pos) : 0u) ||
        !w.putU16(hasDraft ? uint16_t(a->draft->top) : 0u) ||
        !w.putU8(uint8_t(a->selected))) return false;
    if (hasDraft && !w.putStr16(a->draft->text, pyapp::Scratch::Capacity)) return false;
    return w.endTag(lenOff);
}

static bool applyRestoredPython(datum_session::Reader &r, void *ctx) {
    auto *a = static_cast<pyapp::App *>(ctx);
    uint8_t flags = 0, sel = 0;
    uint16_t pos = 0, top = 0;
    if (!r.getU8(flags) || !r.getU16(pos) || !r.getU16(top) || !r.getU8(sel)) return false;
    a->selected = sel;
    if (!(flags & 1u)) return true;
    void *mem = malloc(sizeof(pyapp::Scratch));
    if (!mem) return false;
    auto *d = new (mem) pyapp::Scratch();
    if (!r.getStr16(d->text, pyapp::Scratch::Capacity + 1)) {
        d->~Scratch(); free(mem); return false;
    }
    d->len = int(strlen(d->text));
    d->pos = pos <= d->len ? int(pos) : d->len;
    d->top = int(top);
    d->dirty = (flags & 2u) != 0;
    d->library = (flags & 4u) != 0;
    d->numbered = (flags & 8u) != 0;
    a->draft = d;
    if (d->dirty) {
        a->page = pyapp::Editor;
        a->hasResult = false;
        a->notice = nullptr;
    }
    return true;
}

int RunPythonApp(UI_Display *display,const char *path) {
    if (!display || !display->hasBuffer()) return PY_BACK;
    datum_session::registerCapture(datum_session::kSlotPython, captureParkedPython);
    const bool resume=parkedPython && (!path || (parkedPython->draft&&parkedPython->draft->dirty));
    if(parkedPython&&!resume){
        parkedPython->job.clearData();parkedPython->closeDraft();free(parkedPython->owned);
        parkedPython->~App();free(parkedPython);parkedPython=nullptr;
    }
    void *raw=resume?static_cast<void*>(parkedPython):malloc(sizeof(pyapp::App));
    if (!raw) {
        UI_Modal::drawCard(display,"MicroPython",UI_TR("Out of memory","内存不足"),
                           UI_TR("Returning...","正在返回"));
        vTaskDelay(pdMS_TO_TICKS(900));
        return PY_BACK;
    }
    auto *a=resume?parkedPython:new (raw) pyapp::App();
    parkedPython=nullptr;a->leave=-1;a->parkRequested=false;
    if(!resume){
        a->direct=path!=nullptr;
        if(path)a->preview(path);
        else {
            a->scan();
            if (datum_session::takePendingTag(datum_session::Tag::PythonState, applyRestoredPython, a)) {
                if (a->draft && datum_session::takeRestoredNotice())
                    a->draft->warn = UI_TR("Session restored","已恢复上次工作现场");
            }
        }
    }
    else if(path&&a->draft)a->draft->warn=UI_TR("Finish current draft first","请先完成当前草稿");
    a->refresh();
    uint32_t held=~0U, next=0;
    while (a->leave<0 || a->job.task) {
        SystemUICheckSuspendPoint();
        if (UIForceRefresh) {
            UIForceRefresh=false; a->refresh(); held=~0U;
            if (a->draft) a->draft->armed=false;
            a->shown=false;
        }
        a->tick();
        a->readKeys(held,next);
        if (a->leave>=0 && !a->job.task) break;
        if (held!=~0U) {
            if (!ll_vm_is_key_down(held)) held=~0U;
            else if (int32_t(ll_get_time_ms()-next)>=0) {
                SystemNotifyUserActivity();
                a->key(held); next=ll_get_time_ms()+80;
            }
        }
        if (a->redraw) {
            a->draw(display);
            if (a->asking && !a->shown && display->hasBuffer() &&
                (!a->draft || a->draft->pending==pyapp::Scratch::None))
                a->armInput(held,next);
            if (display->hasBuffer()) a->afterPaint();
        }
        if (SystemCheckAutoPowerOff()) {
            if(a->draft){a->draft->pending=pyapp::Scratch::None;a->draft->armed=false;}
            a->parkRequested=true;a->quit(PY_SHUTDOWN);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    int exit=a->leave;
    if(a->parkRequested){
        // Worker has been cancelled/joined (including input()); no shared
        // task stack is retained. Source, cursor and completed output remain.
        a->tick();parkedPython=a;return exit;
    }
    a->job.clearData();
    a->closeDraft();
    free(a->owned);
    a->~App();
    free(raw);
    return exit;
}
