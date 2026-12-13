#include "PythonApp.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include "PythonScratch.h"
#include "../calc/CalcStatsView.h"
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
       Cols=40, Rows=10, Lines=64, MenuRows=5, DeadlineMs=30000 };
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

    void prepare() {
        double x[HP39_MPY_ROWS],y[HP39_MPY_ROWS];
        for (int i=0; i<report.n; ++i) {
            x[i]=report.pair[i][0];
            if (report.ySlot) y[i]=report.pair[i][1];
        }
        calc_stats::summarize(x,y,report.n,report.ySlot,report);
        page=report.ySlot ? STAT_GRAPH : STAT_X;
    }
};
static_assert(HP39_MPY_ROWS==sizeof(CalcStats::pair)/sizeof(double[2]),"Data row limit");
static_assert(sizeof(Dataset)<=584,"Keep a single bounded data result");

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
    Dataset *data;

    static int snapshot(void *arg,const double *x,const double *y,size_t rows) {
        auto *job=static_cast<Job *>(arg);
        if (!job->data) {
            void *mem=malloc(sizeof(Dataset));
            if (!mem) return 0;
            job->data=new (mem) Dataset();
        }
        auto &r=job->data->report;
        r.n=rows;
        r.ySlot=y ? 1 : 0; // presence flag; never passed to a Calc slot
        for (size_t i=0; i<rows; ++i) {
            r.pair[i][0]=x[i];
            if (y) r.pair[i][1]=y[i];
        }
        return 1;
    }
    void clearData() {
        if (data) { data->~Dataset(); free(data); data=nullptr; }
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
        const int code=hp39_mpy_run(job->src,job->len,job->arena,Arena,job,print,poll,readLine,
                                    snapshot,&job->errorLine);
        if (!code && !job->stop && job->data) job->data->prepare();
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
        StackType_t *stack=nullptr;
        StaticTask_t *tcb=nullptr;
        uint32_t words=0;
        if (!SystemAcquireCasStack(&stack,&words,&tcb)) return "Calculator busy";
        arena=malloc(Arena);
        if (!arena) { SystemReleaseCasStack(); return "Need 24 KiB for Python"; }
        src=source; len=bytes; done=false; stop=false; timedOut=false; waiting=false;
        out.clear();
        start=ll_get_time_ms();
        task=xTaskCreateStatic(worker,"Python",words,this,configMAX_PRIORITIES-3,stack,tcb);
        if (task) return nullptr;
        free(arena); arena=nullptr;
        SystemReleaseCasStack();
        return "Could not start Python";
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
        free(arena); arena=nullptr;
        SystemReleaseCasStack();
        return true;
    }
};

// Each byte is consumed once; CRLF is one line break. Source preview
// renders all pages of the actual immutable snapshot used for F5.
static int sourceLine(const char *src,int pos,int len,char *line) {
    int n=0;
    while (pos<len && n<Cols && src[pos]!='\r' && src[pos]!='\n') {
        unsigned char ch=src[pos++];
        if (line) line[n]=ch=='\t' ? ' ' : (ch>=32 && ch<127 ? char(ch) : '.');
        ++n;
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
        if (!line || line>unsigned(bytes)) return -1;
        unsigned physical=1;
        for (int pos=0,row=0; pos<bytes; ++row) {
            if (physical==line) return row;
            pos=sourceLine(src,pos,bytes,nullptr);
            if (src[pos-1]=='\n' || src[pos-1]=='\r') ++physical;
        }
        return -1; // e.g. parser points past the last source line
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
        else if (k==KEY_F4) notice="EOF: clear text first (SH+BS)";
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
            if (len>=HP39_MPY_INPUT_MAX) { notice="Line full: edit or send"; return; }
            memmove(text+cursor+1,text+cursor,len-cursor+1);
            text[cursor++]=c;
            ++len;
        }
    }
};

enum Page { Library, Source, Running, Result, Help, Data, Editor };
struct App {
    Job job;
    SourceIndex index;
    char names[Names][NameBytes];
    char title[NameBytes];
    char wanted[NameBytes]; // survives a transient directory error and F3 retry
    int count, selected, first, top, lineCount, sourceTop, oldTop, errorRow;
    char *owned;
    const char *src;
    int bytes;
    Page page, previous;
    int leave;
    bool direct, shift, redraw, scrollOnly;
    bool asking, shown, inputOnly, traceOnly, draftRow;
    Scratch *draft;
    InputLine input;
    const char *notice;
    uint32_t lastTick;

    void scan() {
        // The root catalog is intentionally bounded; Files also handles
        // subfolders and longer names, with no on-disk renaming.
        const int oldRow=selected-first;
        if (selected) strcpy(wanted,names[selected-1]);
        count=selected=first=0;
        notice=nullptr;
        if (!SystemFSIsMounted()) { notice="Disk offline. Demo still works."; return; }
        DIR dir{};
        FILINFO info{};
        FRESULT r=f_opendir(&dir,"/");
        if (r==FR_OK) {
            for (int read=0; ; ++read) {
                if (read==512) { notice="More? Use F2 Files."; break; }
                r=f_readdir(&dir,&info);
                if (r!=FR_OK || !info.fname[0]) break;
                if (info.fattrib & (AM_DIR|AM_HID|AM_SYS)) continue;
                if (!IsPythonFile(info.fname)) continue;
                if (count>=Names) { notice="More? Use F2 Files."; break; }
                if (strlen(info.fname)>=NameBytes || strpbrk(info.fname,"/\\:")) {
                    notice="Long name? Use F2 Files."; continue;
                }
                bool ascii=true;
                for (const unsigned char *p=(const unsigned char *)info.fname; *p; ++p)
                    if (*p<32 || *p>126) ascii=false;
                if (!ascii) { notice="Use ASCII names or F2 Files."; continue; }
                int at=count++;
                while (at>0 && strcmp(names[at-1],info.fname)>0) {
                    strcpy(names[at],names[at-1]);
                    --at;
                }
                strcpy(names[at],info.fname);
            }
            if (f_closedir(&dir)!=FR_OK) r=FR_DISK_ERR;
        }
        if (r!=FR_OK) { count=0; notice="Read failed. F3: retry"; return; }
        if (!wanted[0]) return;
        // Never apply the old row number to a changed directory.
        for (int i=0; i<count; ++i) {
            if (strcmp(names[i],wanted)) continue;
            selected=i+1;
            first=selected-oldRow;
            if (first>count+1-MenuRows) first=count+1-MenuRows;
            if (first<0) first=0;
            break;
        }
        if (!selected) notice="Not listed. Demo selected; F2: Files";
        wanted[0]=0;
    }

    const char *load(const char *path) {
        if (!SystemFSIsMounted()) return "Disk not mounted";
        FIL file{};
        if (!IsPythonFile(path) || f_open(&file,path,FA_READ)!=FR_OK) return "Open failed";
        const unsigned size=f_size(&file);
        const char *error=nullptr;
        if (!size) error="Empty file";
        else if (size>SourceMax) error="Script over 8192 bytes";
        else {
            owned=static_cast<char *>(malloc(size+1));
            if (!owned) error="Out of memory";
            else {
                UINT n=0;
                if (f_read(&file,owned,size,&n)!=FR_OK || n!=size) error="Incomplete read";
                else if (memchr(owned,0,size)) error="Binary file: NUL byte";
                else {
                    owned[n]=0;
                    unsigned skip=n>=3 && !memcmp(owned,"\xef\xbb\xbf",3) ? 3 : 0;
                    src=owned+skip;
                    bytes=n-skip;
                    if (!bytes) error="Empty file";
                }
            }
        }
        if (f_close(&file)!=FR_OK) error="Close failed";
        if (error) { free(owned); owned=nullptr; src=nullptr; bytes=0; }
        return error;
    }

    void preview(const char *path) {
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
        if (draft || (!blank && !src)) return;
        if (!blank && bytes>Scratch::Capacity) { notice="Edit limit: 1024 bytes"; return; }
        void *raw=malloc(sizeof(Scratch));
        if (!raw) { notice="No memory for RAM copy"; return; }
        draft=new (raw) Scratch();
        if (!blank && !draft->load(src,bytes)) {
            draft->~Scratch(); free(raw); draft=nullptr;
            notice="Edit: ASCII + spaces, no tabs";
            return;
        }
        draft->library=blank;
        if (blank) draft->returnNotice=notice;
        draft->returnTop=top; draft->returnError=errorRow; draft->returnLine=job.errorLine;
        if (!blank && errorRow>=0) draft->locate(job.errorLine);
        page=Editor;
        notice=nullptr;
    }
    void closeDraft() {
        if (!draft) return;
        // The input file (including its original line endings) and the
        // preview index were never replaced by the scratch program.
        page=draft->library ? Library : Source;
        top=draft->returnTop;
        errorRow=draft->returnError; job.errorLine=draft->returnLine;
        notice=draft->returnNotice;
        draft->~Scratch();
        free(draft); draft=nullptr;
    }
    void confirm(int k) {
        if (job.task || !draft->armed) return;
        if (k!=KEY_F5 && k!=KEY_F6 && k!=KEY_ON) return;
        const int action=draft->pending;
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
            if (draft->dirty) draft->ask(Scratch::Drop);
            else closeDraft();
        } else if (action==Scratch::Execute) run();
        else if (action==Scratch::Row && single) draftRow=true;
    }

    void run() {
        if (job.task) return;
        const char *program=draft ? draft->text : src;
        const int size=draft ? draft->len : bytes;
        if (!program || size<=0) {
            if (draft) draft->warn="Empty. F4: insert print()";
            return;
        }
        if (page==Source) sourceTop=top;
        errorRow=-1;
        job.errorLine=0;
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
        draftRow=traceOnly=scrollOnly=inputOnly=false;
    }
    void scroll(int k,int diff) {
        int last=(page==Result ? job.out.used() : lineCount)-Rows;
        if (last<0) last=0;
        int next=k==KEY_F2 ? 0 : k==KEY_F3 ? last : top+diff;
        if (next<0) next=0;
        if (next>last) next=last;
        if (next==top) return;
        if (!redraw) { oldTop=top; scrollOnly=true; }
        top=next;
        redraw=true;
    }
    void key(int k) {
        bool sh=shift; shift=false;
        if (draft && draft->pending!=Scratch::None) { confirm(k); return; }
        if (draft && draft->dirty && (k==KEY_HOME || k==KEY_APPS || (k==KEY_ON && sh))) {
            draft->ask(k==KEY_HOME ? PY_HOME : k==KEY_APPS ? PY_CALC : PY_SHUTDOWN);
            // Never offer to free or change source before complete retirement.
            if (job.task) { asking=false; job.respond(); }
            refresh();
            return;
        }
        if (asking && k!=KEY_HOME && k!=KEY_APPS && k!=KEY_ON && k!=KEY_F6) {
            if (!shown) return; // a queued Run/ENTER must not answer a new prompt
            if (k==KEY_ENTER || k==KEY_F5 || (k==KEY_F4 && !input.len)) {
                asking=false;
                job.respond(input.text,k==KEY_F4 ? -1 : input.len);
                refresh();
            } else {
                if (k==KEY_SHIFT) shift=!sh;
                else input.edit(k,sh);
                if (!redraw) inputOnly=redraw=true;
            }
            return;
        }
        if (page==Data && job.data->page==STAT_GRAPH &&
            stats_view::move(k,job.data->report.n,job.data->point)) {
            if (!redraw) { traceOnly=job.data->trace.valid; redraw=true; }
            return;
        }
        const int step=page==Library ? MenuRows : Rows;
        const int diff=k==KEY_UP ? -1 : k==KEY_DOWN ? 1 :
                       k==KEY_LEFT ? -step : k==KEY_RIGHT ? step : 0;
        if ((page==Source || page==Result) && (diff || k==KEY_F2 || k==KEY_F3)) {
            scroll(k,diff);
            return;
        }
        const bool single=!redraw;
        refresh();
        if (k==KEY_SHIFT) { shift=!sh; return; }
        if (k==KEY_HOME) { quit(PY_HOME); return; }
        if (k==KEY_APPS) { quit(PY_CALC); return; }
        if (k==KEY_ON && sh) { quit(PY_SHUTDOWN); return; }
        if (page==Editor) { editKey(k,sh,single); return; }
        if ((page==Library || page==Source) &&
            (k==KEY_SYMB || (k==KEY_F1 && (sh || (page==Source && errorRow<0))))) {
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
                auto &v=*job.data;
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
                draft->warn="Error line. Edit and F5 to retry.";
            }
            return;
        }
        if (page==Result && k==KEY_F4 && job.data) { page=Data; return; }
        if (page==Help) { page=previous; return; }
        if (k==KEY_F4 || k==KEY_VIEWS || k==KEY_MATH) {
            previous=page; page=Help; return;
        }
        if (page==Library) {
            if (k==KEY_ON || k==KEY_F6) quit(PY_HOME);
            else if (k==KEY_F2) quit(PY_FILES);
            else if (k==KEY_F3) scan();
            else if (diff) {
                wanted[0]=0;
                selected+=diff;
                if (selected<0) selected=0;
                if (selected>count) selected=count;
                if (selected<first) first=selected;
                if (selected>=first+MenuRows) first=selected-MenuRows+1;
            } else if (k==KEY_F1 || k==KEY_ENTER || k==KEY_F5) {
                wanted[0]=0;
                char path[NameBytes+1]="/";
                if (selected) strcpy(path+1,names[selected-1]);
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
            else if (direct) quit(PY_BACK);
            else { page=Library; free(owned); owned=nullptr; src=nullptr; notice=nullptr; }
        } else if (k==KEY_F5) run();
        else if (page==Result && (k==KEY_F1 || k==KEY_ENTER)) {
            job.clearData(); page=Source; top=sourceTop; notice=nullptr;
        }
    }

    void tick() {
        if (page!=Running) return;
        if (job.collect()) {
            if (job.status<0) job.out.append("VM startup failed",17);
            page=Result;
            if (!draft && job.status==1) errorRow=index.findError(src,bytes,job.errorLine);
            top=job.out.used()>Rows ? job.out.used()-Rows : 0;
            notice=nullptr;
            refresh();
        } else if (job.waiting) {
            if (!asking) {
                asking=true;
                shift=shown=false;
                input={};
                refresh();
            }
        } else if (uint32_t(ll_get_time_ms()-lastTick)>=250U) {
            refresh();
            lastTick=ll_get_time_ms();
        }
    }

    static void keys(UI_Display *d,const char *a,const char *b,const char *c,
                     const char *e,const char *f,const char *g) {
        const char *labels[]={a,b,c,e,f,g};
        d->draw_rect(0,112,256,15,-1,UI_COL_SURFACE);
        d->draw_hline(0,255,112,UI_COL_BORDER);
        for (int i=0; i<6; ++i) {
            int x=i*256/6;
            if (i) d->draw_vline(x,115,124,UI_COL_BORDER);
            d->draw_text_centered(x,116,42,8,UI_COL_INK,-1,labels[i]);
        }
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
            if (error) d->draw_rect(4,29+8*i,242,8,-1,UI_COL_INK);
            d->draw_text_raw(5,29+8*i,8,error ? UI_COL_WHITE : UI_COL_TEXT,-1,row);
        }
        if (total>Rows) d->draw_scrollbar(250,27,83,total,Rows,top);
    }
    void drawInput(UI_Display *d) {
        const int start=input.cursor>37 ? input.cursor-37 : 0;
        char buf[Cols+1];
        d->draw_rect(0,78,256,34,-1,UI_COL_WHITE);
        d->draw_round_rect(6,78,244,16,UI_COL_INK,UI_COL_WHITE);
        if (start) d->draw_text_raw(0,82,8,UI_COL_INK,-1,"<");
        if (input.len>start+38) d->draw_text_raw(250,82,8,UI_COL_INK,-1,">");
        snprintf(buf,sizeof(buf),"%.38s",input.text+start);
        d->draw_text_raw(12,82,8,UI_COL_INK,-1,buf);
        d->draw_vline(11+(input.cursor-start)*6,81,90,UI_COL_INK);
        snprintf(buf,sizeof(buf),"%s%s  %u/%u  Arrows: edit  SH+BS: clear",
                 shift ? "S " : "",input.alpha==1 ? "ABC" : input.alpha ? "abc" : "123",
                 unsigned(input.len),HP39_MPY_INPUT_MAX);
        d->draw_text_raw(5,99,8,UI_COL_MUTED,-1,input.notice ? input.notice : buf);
    }

    void draftLine(UI_Display *d,int index,int start,int stop,int left,int cursor,bool partial=false) {
        const int y=17+8*index;
        char row[Scratch::Width+1];
        const int n=stop-start-left;
        const int take=n>Scratch::Width ? Scratch::Width : n;
        memcpy(row,draft->text+start+left,take);
        row[take]=0;
        const int arrows=(left>0) | ((take<n)<<1);
        auto &a=*draft;
        bool ready=false;
        if (partial && a.oldArrows==arrows) {
            // The old caret falls in the last column of its preceding
            // glyph, or in the white left margin. Reconstruct that cell
            // even when its character is unchanged.
            if (a.oldCaret) a.oldText[a.oldCaret-1]=1;
            else d->draw_vline(7,y,y+7,UI_COL_WHITE);
            ready=d->updateLabel8(8,y,a.oldText,row);
        }
        if (!ready) {
            if (partial) d->draw_rect(0,y,256,8,-1,UI_COL_WHITE);
            d->draw_text_raw(8,y,8,UI_COL_INK,-1,row);
            if (left) d->draw_text_raw(0,y,8,UI_COL_MUTED,-1,"<");
            if (take<n) d->draw_text_raw(249,y,8,UI_COL_MUTED,-1,">");
        }
        if (cursor>=0) {
            a.oldCaret=cursor-left;
            a.oldArrows=arrows;
            memcpy(a.oldText,row,take+1);
            d->draw_vline(7+6*a.oldCaret,y,y+7,UI_COL_BLACK);
        }
    }

    void drawDraft(UI_Display *d) {
        Scratch &a=*draft;
        const bool confirm=a.pending!=Scratch::None;
        const bool partial=draftRow && !a.palette && !confirm;
        draftRow=false;
        if (!partial) {
            d->clear();
            d->draw_rect(0,0,256,14,-1,UI_COL_INK);
            d->draw_text_raw(5,3,8,UI_COL_WHITE,-1,"Python  /  RAM only");
            d->draw_text_raw(177,3,8,UI_COL_WHITE,-1,"VIEWS: help");
        }
        if (confirm) {
            const bool wipe=a.pending==Scratch::Clear;
            d->draw_text_centered(0,39,256,12,UI_COL_INK,-1,
                                  wipe ? "Clear the editor?" : "Discard your RAM edits?");
            d->draw_text_centered(0,60,256,8,UI_COL_TEXT,-1,"This never writes to disk.");
            keys(d,"","","","",wipe ? "Clear" : "Drop","Keep");
            a.armed=true;
            return;
        }
        if (a.palette==3) {
            const char *help[]={"F1 / ALPHA: abc, ABC, numbers",
                "F2: space   SH+F2: four spaces",
                "F3: symbols   F4: code templates",
                "VARS: =    X: x   x^y: **   SH+x^y: ^",
                "ENTER: new line  (: adds four spaces)",
                "SH+arrows: line / file ends",
                "SH+BS: clear   F5: run   F6: back",
                "No saving. Power-off drops the draft."};
            for (int i=0;i<8;++i) d->draw_text_raw(7,18+11*i,8,UI_COL_TEXT,-1,help[i]);
            keys(d,"","","","","","Back");
            return;
        }
        if (a.palette) {
            const int cols=a.palette==1 ? 6 : 3;
            const int width=252/cols;
            for (int i=0;i<cols*5;++i) {
                const int x=2+i%cols*width, y=16+i/cols*16;
                const bool focus=i==a.choice;
                if (focus) d->draw_round_rect(x,y,width-2,15,UI_COL_INK,UI_COL_INK);
                char c[]={a.palette==1 ? Scratch::symbol(i) : char(0),0};
                const char *label=a.palette==1 ? (c[0]==' ' ? "space" : c) : Scratch::snippet(i).label;
                d->draw_text_centered(x,y+3,width-2,8,focus ? UI_COL_WHITE : UI_COL_INK,-1,label);
            }
            d->draw_text_raw(6,100,8,UI_COL_MUTED,-1,
                a.palette==1 ? "ENTER: insert symbol" : Scratch::snippet(a.choice).code);
            keys(d,"","","Sym","Code","Insert","Back");
            return;
        }
        const int line=a.line();
        const int col=a.scroll(line);
        const int active=line-a.top;
        if (partial) {
            // Row keys never change the line count or vertical viewport.
            // scroll() already determined the row start; reuse it when
            // changing a single line, including horizontally scrolled text.
            draftLine(d,active,a.pos-col,a.end(a.pos),a.left,col,true);
            d->endFrame(); d->beginFrame();
        } else {
            int at=0;
            for (int j=0;j<a.top;++j) at=a.end(at)+1;
            for (int j=0;j<Scratch::Height && at<=a.len;++j) {
                const int end=a.end(at);
                draftLine(d,j,at,end,j==active ? a.left : 0,j==active ? col : -1);
                at=end+1;
            }
        }
        char pos[sizeof(a.oldStatus)];
        if (a.warn) snprintf(pos,sizeof(pos),"%s",a.warn);
        else snprintf(pos,sizeof(pos),"%s%s   L%d C%d   %d/%d B%s",shift ? "S " : "",
                 a.alpha==1 ? "abc" : a.alpha==2 ? "ABC" : "123",
                 line+1,col+1,a.len,Scratch::Capacity,a.dirty ? " *" : "");
        if (!partial || !d->updateLabel8(6,100,a.oldStatus,pos)) {
            if (partial) d->draw_rect(0,99,256,11,-1,UI_COL_WHITE);
            d->draw_text_raw(6,100,8,UI_COL_INK,-1,pos);
        }
        memcpy(a.oldStatus,pos,strlen(pos)+1);
        if (!partial) keys(d,"Alpha","Space","Sym","Code","Run","Back");
    }

    void draw(UI_Display *d) {
        redraw=false;
        d->beginFrame();
        d->resetClip();
        if (draft && (page==Editor || (!job.task && draft->pending!=Scratch::None))) {
            drawDraft(d);
            d->endFrame();
            return;
        }
        if (traceOnly) {
            traceOnly=false;
            auto &v=*job.data;
            stats_view::cursor(d,v.report,v.point,v.trace,true);
            d->endFrame();
            return;
        }
        if (inputOnly && asking) {
            inputOnly=false;
            drawInput(d);
            d->endFrame();
            return;
        }
        if (scrollOnly) {
            scrollOnly=false;
            if (oldTop!=top) drawRows(d,top-oldTop);
            d->endFrame();
            return;
        }
        d->clear();
        d->draw_rect(0,0,256,14,-1,UI_COL_INK);
        d->draw_text_raw(5,3,8,UI_COL_WHITE,-1,"MicroPython");
        char buf[Cols+1];
        if (page==Library) snprintf(buf,sizeof(buf),"v1.28  /  %d file%s",count,count==1?"":"s");
        else if (page==Data) strcpy(buf,"Script data");
        else if (page==Help) strcpy(buf,"Transfer from PC");
        else if (page==Running) strcpy(buf,asking ? "input()  /  ENTER" : job.stop ? "Stopping..." : "Running");
        else if (page==Source && errorRow>=0)
            snprintf(buf,sizeof(buf),"Line %u   SYMB: edit",job.errorLine);
        else if (page==Source) snprintf(buf,sizeof(buf),"Source  %d B",bytes);
        else {
            const char *status=job.timedOut ? "Timeout" : !job.status ? "Done" :
                               job.stop ? "Stopped" : "Error";
            snprintf(buf,sizeof(buf),"%s   %lums",status,(unsigned long)job.elapsed);
        }
        d->draw_text_raw(250-d->measure_text_px(buf,8),3,8,UI_COL_WHITE,-1,buf);
        if (page==Data) {
            auto &v=*job.data;
            const bool paired=v.report.ySlot;
            stats_view::draw(d,v.report,v.page,v.point,0,v.trace);
            keys(d,stats_view::axisKey(0,v.page,paired),stats_view::axisKey(1,v.page,paired),
                 paired ? "Fit" : "",paired ? "Plot" : "","Again","Back");
        } else if (asking) {
            // The worker is parked. No output row can change until respond().
            const int used=job.out.used();
            const int from=used>7 ? used-7 : 0;
            for (int i=from; i<used-1; ++i)
                d->draw_text_raw(5,15+8*(i-from),8,UI_COL_MUTED,-1,job.out.line(i));
            const char *prompt=job.out.line(used-1);
            d->draw_rect(0,64,256,13,-1,UI_COL_ALT_ROW);
            d->draw_text_raw(5,67,8,UI_COL_INK,-1,*prompt ? prompt : "Enter text:");
            drawInput(d);
            keys(d,"Alpha","Space","e","EOF","Send","Stop");
            shown=true;
        } else if (page==Library) {
            for (int i=0; i<MenuRows && first+i<=count; ++i) {
                int id=first+i, y=16+16*i;
                bool on=id==selected;
                if (on) d->draw_round_rect(3,y,244,15,UI_COL_INK,UI_COL_INK);
                d->draw_text_clipped(8,y+3,234,8,on ? UI_COL_WHITE : UI_COL_TEXT,-1,
                                     id ? names[id-1] : "  Math demo  /  built in");
            }
            if (count+1>MenuRows) d->draw_scrollbar(250,16,80,count+1,MenuRows,first);
            const char *hint=notice ? notice : "SYMB: new   ENTER: preview   F5: run";
            if (!notice && selected && strlen(names[selected-1])>39) {
                // The list shows 36 characters and "...". Distinguish
                // same-prefix files before library F5 could execute one.
                snprintf(buf,sizeof(buf),"...%.27s",names[selected-1]+36);
                hint=buf;
            }
            d->draw_text_raw(5,100,8,UI_COL_MUTED,-1,hint);
            keys(d,shift ? "New" : "View","Files","Reload","Help","Run","Back");
        } else if (page==Help) {
            const char *help[]={"1. Save hello.py as UTF-8, up to 8 KiB.",
                "2. Power on holding F2 (USB data disk).",
                "3. Copy to root. Eject on PC; VIEWS.",
                "4. F5 runs. SYMB: new/edit RAM copy.",
                "   F2 Files also opens nested .py files.",
                "input(): 64 chars. No script disk I/O.",
                "ON: stop. Arrows: scroll. Use print().",
                "Only run scripts you trust."};
            for (int i=0; i<8; ++i)
                d->draw_text_raw(5,19+11*i,8,UI_COL_TEXT,-1,help[i]);
            keys(d,"","","","","","Back");
        } else {
            d->draw_text_clipped(5,17,244,8,UI_COL_MUTED,-1,
                                 notice ? notice : (page==Result && job.out.dropped ?
                                 "Earlier output omitted (last 64 rows)" : draft ? "Scratch / RAM only" : title));
            if (page==Running) {
                snprintf(buf,sizeof(buf),"%lus  /  30s budget",
                         (unsigned long)((ll_get_time_ms()-job.start)/1000));
                d->draw_text_centered(0,48,256,12,UI_COL_TEXT,-1,buf);
                d->draw_text_centered(0,74,256,8,UI_COL_MUTED,-1,"ON / F6: stop");
                keys(d,"","","","","","Stop");
            } else {
                const bool data=page==Result && job.data;
                if (data && job.out.used()==1 && !job.out.col)
                    d->draw_text_centered(0,60,256,12,UI_COL_TEXT,-1,"F4: view script data");
                else drawRows(d);
                const bool more=(page==Result ? job.out.used() : lineCount)>Rows;
                const char *f1=errorRow>=0 ? "Locate" : draft && job.status==1 && job.errorLine ? "Fix" :
                               page==Result && !draft ? "Source" : (src || draft) ? "Edit" : "";
                keys(d,f1,more ? "Top" : "",more ? "End" : "",data ? "Data" : "Help",
                     (src || draft) ? (page==Result ? "Again" : "Run") : "", "Back");
            }
        }
        d->endFrame();
    }
};
static_assert(sizeof(App)<=5120,"Keep the Python browser below 5 KiB");
} // namespace pyapp

int RunPythonApp(UI_Display *display,const char *path) {
    if (!display || !display->hasBuffer()) return PY_BACK;
    void *raw=malloc(sizeof(pyapp::App));
    if (!raw) {
        UI_Modal::drawCard(display,"MicroPython","Out of memory","Returning...");
        vTaskDelay(pdMS_TO_TICKS(900));
        return PY_BACK;
    }
    auto *a=new (raw) pyapp::App();
    a->leave=-1;
    a->direct=path!=nullptr;
    if (path) a->preview(path); else a->scan();
    a->refresh();
    uint32_t sec=ll_rtc_get_sec(), held=~0U, next=0;
    while (a->leave<0 || a->job.task) {
        SystemUICheckSuspendPoint();
        if (UIForceRefresh) { UIForceRefresh=false; a->refresh(); held=~0U; }
        a->tick();
        uint32_t ev;
        while (a->leave<0 && (ev=ll_vm_pop_key())!=~0U) {
            uint32_t k=ev&0xffff;
            if (!(ev>>16)) { if (held==k) held=~0U; continue; }
            SystemNotifyUserActivity();
            a->key(k);
            held=(k==KEY_UP || k==KEY_DOWN || k==KEY_LEFT || k==KEY_RIGHT) ? k : ~0U;
            next=ll_get_time_ms()+280;
        }
        if (a->leave>=0 && !a->job.task) break;
        if (held!=~0U) {
            if (!ll_vm_is_key_down(held)) held=~0U;
            else if (int32_t(ll_get_time_ms()-next)>=0) {
                a->key(held); next=ll_get_time_ms()+80;
            }
        }
        if (a->redraw) a->draw(display);
        uint32_t now=ll_rtc_get_sec();
        if (sec!=now) {
            sec=now;
            if (SystemCheckAutoPowerOff()) a->quit(PY_SHUTDOWN);
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    int exit=a->leave;
    a->job.clearData();
    a->closeDraft();
    free(a->owned);
    a->~App();
    free(raw);
    return exit;
}
