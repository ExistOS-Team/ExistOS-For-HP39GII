#pragma once
#include "FileSpot.h"
#include <stdlib.h>
#include "filesystem/fatfs/ff.h"

namespace filefind {
// One live directory cursor and one screen of exact native names. Neither
// a full-directory index nor a second cache. The owner closes this cursor
// on cancellation, page exit and storage lease changes.
struct Stream {
    struct Hit { char *name; uint32_t size; bool directory; };
    enum State { Idle, Scanning, Ready, Failed };
    State state=Idle;
    FRESULT error=FR_OK;
    bool opened=false, seeking=false;
    DIR dir{};
    FILINFO info{};
    Hit rows[Search::Rows]{};
    char anchor[sizeof(FILINFO::fname)];
    uint32_t first=0, rank=0, count=0, expected=0;
    unsigned used=0;
    FRESULT close() {
        if(!opened)return FR_OK;
        opened=false;
        return f_closedir(&dir);
    }
    void clearRows(){for(auto &h:rows){free(h.name);h.name=nullptr;}used=0;}
    ~Stream(){close();clearRows();}
    void fail(FRESULT why) {
        close();clearRows();error=why;state=Failed;count=expected=0;
    }
    void begin(const char *path,uint32_t at,const char *want=nullptr,bool retainTotal=false) {
        const uint32_t prior=retainTotal&&state==Ready?count:0;
        close();clearRows();
        state=Scanning;error=FR_OK;
        first=rank=at;count=0;expected=prior;
        seeking=want&&*want;
        if(seeking&&want!=anchor)strcpy(anchor,want);
        error=f_opendir(&dir,path);
        if(error==FR_OK)opened=true;
        else fail(error);
    }
    // Bounded amount of FS work per ordinary UI tick; no task or new
    // stack, and no read calls when a complete cache suffices.
    bool pump(const Search &search,const char *path) {
        if(state!=Scanning)return false;
        for(unsigned i=0;i<64;++i){
            const FRESULT r=f_readdir(&dir,&info);
            if(r!=FR_OK){fail(r);return true;}
            if(!info.fname[0]){
                const FRESULT c=close();
                if(c!=FR_OK){fail(c);return true;}
                // A smaller directory cannot leave an old inaccessible
                // ordinal selected. Rebuild once at the first page.
                if(first && !used){begin(path,0);return state!=Scanning;}
                state=Ready;
                if(!count)rank=0;
                else if(rank>=count)rank=count-1;
                return true;
            }
            const bool folder=(info.fattrib&AM_DIR)!=0;
            if(!search.accepts(info.fname,folder))continue;
            if(seeking && !strcmp(info.fname,anchor)){
                // On reentry use the actual saved name, even if its rank
                // changed. Keep the first page as fallback until found.
                first=rank=count;clearRows();seeking=false;
            }
            if(count>=first && used<Search::Rows) {
                auto &h=rows[used];
                h.name=static_cast<char*>(malloc(strlen(info.fname)+1));
                if(!h.name){fail(FR_NOT_ENOUGH_CORE);return true;}
                strcpy(h.name,info.fname);++used;
                h.size=uint32_t(info.fsize);h.directory=folder;
            }
            ++count;
            // An unchanged query on the same mounted directory already
            // has an exact total from its initial complete scan. Page
            // movement needs only its prefix, not another full suffix scan.
            // Every actual selection still re-stats the native path. Media
            // events/query changes discard this total in begin().
            if(expected&&used==Search::Rows&&count<=expected){
                const FRESULT c=close();if(c!=FR_OK){fail(c);return true;}
                count=expected;state=Ready;return true;
            }
        }
        return false;
    }
    const Hit *selected()const{
        return state==Ready && rank>=first && rank-first<used ? &rows[rank-first] : nullptr;
    }
};
static_assert(sizeof(Stream)<2000,"one bounded page, never a whole directory");
}
