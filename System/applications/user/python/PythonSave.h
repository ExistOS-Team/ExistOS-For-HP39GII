// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "SystemFs.h"
#include "filesystem/fatfs/ff.h"
#include <cstring>

extern volatile uint32_t UIMediaResumeEpoch;

namespace pyapp::save_copy {
// The suffix and root are fixed. These simple names are portable to a PC
// and fit whole on the calculator's name field (no truncated target).
constexpr unsigned MaxStem=24;
constexpr unsigned MaxDraft=1024;
enum class Result { Saved, InvalidName, Offline, Exists, TempExists,
                    NoMemory, ShortWrite, Failed, TempKept, Unconfirmed };

inline bool legalChar(char c) {
    return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='-'||c=='_';
}
inline bool legalStem(const char *s) {
    unsigned n=0;
    for (;s[n];++n) if(n==MaxStem||!legalChar(s[n])) return false;
    if (!n) return false;
    // The calculator permits names that a Windows USB host cannot open.
    // Reject its reserved device basenames, independent of FAT case.
    if(n==3||n==4){
        char folded[5]{};
        for (unsigned i=0;i<n;++i) folded[i]=s[i]>='a'&&s[i]<='z'?char(s[i]-'a'+'A'):s[i];
        if(!strcmp(folded,"CON")||!strcmp(folded,"PRN")||
           !strcmp(folded,"AUX")||!strcmp(folded,"NUL")||
           (n==4&&folded[3]>='0'&&folded[3]<='9'&&
            (!memcmp(folded,"COM",3)||!memcmp(folded,"LPT",3))))return false;
    }
    return true;
}
inline bool current(uint32_t lease) { return SystemFSIsMounted()&&UIMediaResumeEpoch==lease; }

// Foreground only, not part of MicroPython. A name is never opened for
// writing. Publish a verified complete copy with FatFs' no-replace
// rename, using an exclusively created non-script staging name.
__attribute__((noinline)) inline Result publish(const char *stem,const char *src,unsigned n,uint32_t lease) {
    if (!legalStem(stem)) return Result::InvalidName;
    if (!src||!n||n>MaxDraft) return Result::Failed;
    if (!current(lease)) return Result::Offline;
    char path[MaxStem+1+sizeof(".py")]="/";
    const size_t len=strlen(stem);
    memcpy(path+1,stem,len);
    memcpy(path+1+len,".py",sizeof(".py"));
    const FRESULT found=f_stat(path,nullptr);
    if(found!=FR_NO_FILE) return found==FR_OK?Result::Exists:
        found==FR_NOT_ENOUGH_CORE?Result::NoMemory:Result::Failed;
    char temp[sizeof path+sizeof(".tmp")-1];
    memcpy(temp,path,len+4);
    memcpy(temp+len+4,".tmp",sizeof(".tmp"));
    if(!current(lease))return Result::Offline;
    FIL file{};
    FRESULT r=f_open(&file,temp,FA_CREATE_NEW|FA_WRITE);
    if(r!=FR_OK)return r==FR_EXIST?Result::TempExists:
        r==FR_NOT_ENOUGH_CORE?Result::NoMemory:Result::Failed;

    if(!current(lease))return Result::TempKept;
    UINT written=0;
    r=f_write(&file,src,n,&written);
    Result state=r!=FR_OK?Result::Failed:written!=n?Result::ShortWrite:Result::Saved;
    if(!current(lease))return Result::TempKept;
    if(state==Result::Saved&&f_sync(&file)!=FR_OK)state=Result::Failed;
    // FatFs may leave a file object valid after a close error. Do not
    // unlink a possibly live handle (or a new mount with the same path).
    if(!current(lease)||f_close(&file)!=FR_OK)return Result::TempKept;
    if(state==Result::Saved&&current(lease)) {
        r=f_open(&file,temp,FA_READ);
        if(r!=FR_OK)state=r==FR_NOT_ENOUGH_CORE?Result::NoMemory:Result::Failed;
        else {
            if(f_size(&file)!=n)state=Result::Failed;
            char actual[80];
            for(unsigned from=0;state==Result::Saved&&from<n;){
                const unsigned portion=n-from<sizeof(actual)?n-from:sizeof(actual);
                UINT read=0;
                if(f_read(&file,actual,portion,&read)!=FR_OK||read!=portion||
                   memcmp(actual,src+from,portion))state=Result::Failed;
                from+=portion;
            }
            if(!current(lease)||f_close(&file)!=FR_OK)return Result::TempKept;
        }
    }
    if(!current(lease))return Result::TempKept;
    if(state==Result::Saved){
        r=f_rename(temp,path);
        if(r==FR_OK)return current(lease)?Result::Saved:Result::Unconfirmed;
        // On an I/O error while renaming, both directory names may refer
        // to the same FAT chain. Never unlink either in that state.
        if(r!=FR_EXIST)return Result::Unconfirmed;
        state=Result::Exists;
    }
    return current(lease)&&f_unlink(temp)==FR_OK?state:Result::TempKept;
}
} // namespace pyapp::save_copy
