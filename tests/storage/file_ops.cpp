#include "FileOps.h"
#include <cassert>
#include <map>
#include <string>
struct Item { std::string text; bool folder; };
static std::map<std::string,Item> files;
static std::map<FIL *,std::string> open;
static bool shortWrite=false, badSync=false, badCleanup=false, badClose=false;
static bool badStat=false, vanishedAfterStat=false;
extern "C" {
FRESULT f_stat(const TCHAR *p,FILINFO *i) {
    if (badStat) return FR_DISK_ERR;
    if (!files.count(p)) return FR_NO_FILE;
    i->fattrib=files[p].folder?AM_DIR:0; return FR_OK;
}
FRESULT f_open(FIL *f,const TCHAR *p,BYTE mode) {
    if (mode==(FA_CREATE_NEW|FA_WRITE)) {
        if (files.count(p)) return FR_EXIST;
        files.emplace(p,Item{"",false});
    } else if (vanishedAfterStat || !files.count(p)) return FR_NO_FILE;
    f->fptr=0; f->obj.objsize=files[p].text.size(); open[f]=p; return FR_OK;
}
FRESULT f_read(FIL *f,void *p,UINT n,UINT *got) {
    const auto &s=files[open.at(f)].text;
    *got=s.copy(static_cast<char *>(p),n,f->fptr); f->fptr+=*got; return FR_OK;
}
FRESULT f_write(FIL *f,const void *p,UINT n,UINT *put) {
    *put=shortWrite?n-1:n;
    files[open.at(f)].text.append(static_cast<const char *>(p),*put); return FR_OK;
}
FRESULT f_close(FIL *f) { assert(open.erase(f)==1); return badClose?FR_DISK_ERR:FR_OK; }
FRESULT f_sync(FIL *) { return badSync?FR_DISK_ERR:FR_OK; }
FRESULT f_unlink(const TCHAR *p) {
    if (badCleanup) return FR_DISK_ERR;
    return files.erase(p)?FR_OK:FR_NO_FILE;
}
FRESULT f_mkdir(const TCHAR *p) {
    return files.emplace(p,Item{"",true}).second?FR_OK:FR_EXIST;
}
FRESULT f_rename(const TCHAR *a,const TCHAR *b) {
    if (files.count(b)) return FR_EXIST;
    if (!files.count(a)) return FR_NO_FILE;
    files.emplace(b,files[a]); files.erase(a); return FR_OK;
}
}
int main() {
    using namespace fileops;
    assert(create("/notes",true)==Result::Ok);
    assert(create("/notes/blank.txt",false)==Result::Ok);
    assert(create("/notes/blank.txt",false)==Result::Exists);
    badClose=true;
    assert(create("/notes/write-failed.txt",false)==Result::Failed && !files.count("/notes/write-failed.txt"));
    badCleanup=true;
    assert(create("/notes/check.txt",false)==Result::CleanupFailed && files.count("/notes/check.txt"));
    badClose=badCleanup=false;
    assert(create("/notes/...",false)==Result::InvalidName);
    char p[16]; assert(join(p,sizeof p,"/notes/","a") && !strcmp(p,"/notes/a"));
    assert(!join(p,sizeof p,"/notes/","0123456789"));
    files["/source.txt"]={std::string(2049,'x'),false};
    assert(copy("/source.txt","/notes/source.txt")==Result::Ok);
    assert(files["/source.txt"].text==files["/notes/source.txt"].text);
    files["/notes/blank.txt"]={"existing",false};
    assert(copy("/source.txt","/notes/blank.txt")==Result::Exists);
    assert(copy("/notes","/new")==Result::SourceChanged);
    assert(move("/notes","/new")==Result::SourceChanged);
    assert(copy("/missing.txt","/new")==Result::SourceChanged);
    assert(move("/missing.txt","/new")==Result::SourceChanged);
    badStat=true;
    assert(copy("/source.txt","/new")==Result::Failed);
    assert(move("/source.txt","/new")==Result::Failed);
    badStat=false;
    vanishedAfterStat=true;
    assert(copy("/source.txt","/new")==Result::SourceChanged);
    vanishedAfterStat=false;
    assert(!files.count("/new") && files.count("/source.txt"));
    assert(fileops::rename("/notes","/other/notes")==Result::InvalidName);
    assert(fileops::rename("/notes","/renamed")==Result::Ok);
    assert(move("/source.txt","/notes/blank.txt")==Result::Exists);
    assert(files["/source.txt"].text.size()==2049 && files["/notes/blank.txt"].text=="existing");
    shortWrite=true;
    assert(copy("/source.txt","/dst1")==Result::NoSpace && !files.count("/dst1"));
    shortWrite=false; badSync=true;
    assert(copy("/source.txt","/dst2")==Result::Failed && !files.count("/dst2"));
    badCleanup=true;
    assert(copy("/source.txt","/dst3")==Result::CleanupFailed && files.count("/dst3"));
    assert(move("/source.txt","/renamed/source.txt")==Result::Ok && !files.count("/source.txt"));
    assert(files["/renamed/source.txt"].text.size()==2049 && open.empty());
}
