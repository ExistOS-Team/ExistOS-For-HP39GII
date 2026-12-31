// SPDX-License-Identifier: GPL-3.0-or-later
#include "FilePlaces.h"
#include <cassert>
#include <map>
#include <string>

struct Item {
    std::string bytes;
    bool directory;
    uint32_t cluster, stamp;
};
struct Handle {std::string path;BYTE mode;};
static std::map<std::string,Item> disk;
static std::map<FIL *,Handle> files;
static std::map<DIR *,std::string> dirs;
static uint32_t nextCluster=40;
static unsigned writes=0,truncates=0;
static int limit=-1;
static bool badSync=false,badClose=false,rewriteOnClose=false;
static std::string readError,replaceOnOpen;

static uint32_t idFor(const std::string &path) {
    return path=="/"?0:nextCluster++;
}
static void add(const std::string &p,const std::string &bytes={},bool dir=false,uint32_t stamp=12345) {
    disk[p]={bytes,dir,idFor(p),stamp};
}
static void reset() {
    assert(files.empty() && dirs.empty());
    disk.clear(); add("/",{},true);
    limit=-1;badSync=badClose=rewriteOnClose=false;
    readError.clear();replaceOnOpen.clear();writes=truncates=0;
}
static void move(const std::string &from,const std::string &to) {
    assert(disk.count(from)&&!disk.count(to));
    disk[to]=disk[from];disk.erase(from);
}

extern "C" {
FRESULT f_stat(const TCHAR *p,FILINFO *info) {
    const auto i=disk.find(p);
    if(i==disk.end())return FR_NO_FILE;
    if(info){
        const auto &e=i->second;
        *info={};info->fattrib=e.directory?AM_DIR:0;
        info->fsize=e.bytes.size();info->fdate=WORD(e.stamp>>16);info->ftime=WORD(e.stamp);
        const auto leaf=i->first.substr(i->first.rfind('/')+1);
        assert(leaf.size()<sizeof(info->fname));
        memcpy(info->fname,leaf.c_str(),leaf.size()+1);
    }
    return FR_OK;
}
FRESULT f_opendir(DIR *d,const TCHAR *p) {
    if(!disk.count(p) || !disk.at(p).directory)return FR_NO_PATH;
    d->obj.sclust=disk.at(p).cluster;
    assert(dirs.emplace(d,p).second);return FR_OK;
}
FRESULT f_closedir(DIR *d) {
    assert(dirs.erase(d)==1);return FR_OK;
}
FRESULT f_open(FIL *f,const TCHAR *p,BYTE mode) {
    if(mode==(FA_CREATE_NEW|FA_WRITE)) {
        if(disk.count(p))return FR_EXIST;
        add(p);
    } else if(mode==(FA_READ|FA_WRITE) && replaceOnOpen==p) {
        disk[p].bytes="unrelated replacement";
        replaceOnOpen.clear();
    }
    if(!disk.count(p) || disk.at(p).directory)return FR_NO_FILE;
    assert(mode==FA_READ || mode==(FA_READ|FA_WRITE) || mode==(FA_CREATE_NEW|FA_WRITE));
    assert(files.emplace(f,Handle{p,mode}).second);
    f->fptr=0;f->obj.sclust=disk.at(p).cluster;
    f->obj.objsize=disk.at(p).bytes.size();
    return FR_OK;
}
FRESULT f_read(FIL *f,void *buf,UINT n,UINT *got) {
    auto &h=files.at(f);
    assert(h.mode&FA_READ);
    if(h.path==readError){*got=0;return FR_DISK_ERR;}
    const auto &bytes=disk.at(h.path).bytes;
    *got=bytes.copy(static_cast<char *>(buf),n,f->fptr);
    f->fptr+=*got;return FR_OK;
}
FRESULT f_write(FIL *f,const void *buf,UINT n,UINT *put) {
    auto &h=files.at(f);assert(h.mode&FA_WRITE);
    if(limit>=0 && n>unsigned(limit))n=unsigned(limit);
    if(limit>=0)limit-=int(n);
    auto &s=disk.at(h.path).bytes;
    if(f->fptr+n>s.size())s.resize(f->fptr+n);
    if(n)memcpy(&s[f->fptr],buf,n);
    f->fptr+=n;f->obj.objsize=s.size();*put=n;
    ++writes;return FR_OK;
}
FRESULT f_lseek(FIL *f,FSIZE_t off) {
    assert(files.count(f) && off<=f->obj.objsize);f->fptr=off;return FR_OK;
}
FRESULT f_truncate(FIL *f) {
    assert(files.at(f).mode&FA_WRITE);
    disk.at(files.at(f).path).bytes.resize(f->fptr);f->obj.objsize=f->fptr;++truncates;
    return FR_OK;
}
FRESULT f_sync(FIL *f) {
    assert(files.at(f).mode&FA_WRITE);return badSync?FR_DISK_ERR:FR_OK;
}
FRESULT f_close(FIL *f) {
    const auto h=files.at(f);assert(files.erase(f)==1);
    if(rewriteOnClose && (h.mode&FA_WRITE)) {
        auto &s=disk.at(h.path).bytes;
        assert(s.size()>fileplaces::Head+fileplaces::Record+6);
        s[fileplaces::Head+fileplaces::Record+1]='z';
        auto *seal=reinterpret_cast<uint8_t *>(&s[s.size()-4]);
        fileplaces::wr(seal,~fileplaces::crc(~0u,s.data(),s.size()-4));
    }
    return (h.mode&FA_WRITE) && badClose ? FR_DISK_ERR : FR_OK;
}
}

static void mark(fileplaces::Table &t,const char *p,fileplaces::Kind kind,uint32_t pos=0) {
    using namespace fileplaces;
    Identity id;
    assert(snapshot(p,kind,pos,id)==Result::Ok);
    const unsigned i=t.find(p);
    if(i==t.count){assert(t.count<Capacity);++t.count;}
    else free(t.items[i].path);
    auto *name=copy(p,strlen(p));assert(name);
    t.items[i]={name,id,pos,kind};
}
static void normal() {
    using namespace fileplaces;
    reset();
    add("/课程",{},true);
    add("/课程/材料",{},true);
    add("/课程/材料/实验.txt",std::string(16384,'x'));
    add("/其他",{},true);
    Table t;
    assert(load(t)==Result::Ok && t.count==0 && writes==0);
    mark(t,"/课程",Kind::Folder);
    mark(t,"/课程/材料/实验.txt",Kind::Reading,8900);
    assert(save(t)==Result::Ok && t.count==2 && t.generation==1 && t.slot==0);
    assert(load(t)==Result::Ok && t.count==2 && t.items[1].offset==8900);
    assert(check(t.items[0])==Result::Ok && check(t.items[1])==Result::Ok);
    disk.at("/课程").stamp+=1; // Editing an unrelated child cannot invalidate the folder.
    assert(check(t.items[0])==Result::Ok);
    disk.at("/课程/材料/实验.txt").bytes[8901]='y'; // Same length, same FAT time.
    assert(check(t.items[1])==Result::Changed);
    disk.at("/课程/材料/实验.txt").bytes[8901]='x';
    move("/课程","/学期");
    move("/课程/材料","/学期/材料");
    move("/课程/材料/实验.txt","/学期/材料/实验.txt");
    assert(load(t)==Result::Ok && check(t.items[0])==Result::Missing &&
           check(t.items[1])==Result::Missing);
    assert(follow("/课程","/学期",true)==Result::Ok);
    assert(load(t)==Result::Ok && t.count==2);
    assert(!strcmp(t.items[0].path,"/学期") && !strcmp(t.items[1].path,"/学期/材料/实验.txt"));
    assert(check(t.items[0])==Result::Ok && check(t.items[1])==Result::Ok);
    move("/学期/材料/实验.txt","/其他/实验.txt");
    assert(follow("/学期/材料/实验.txt","/其他/实验.txt",false)==Result::Ok);
    assert(load(t)==Result::Ok && t.items[1].offset==8900 && check(t.items[1])==Result::Ok);
    // An externally moved file with the same leaf is not substituted.
    move("/其他/实验.txt","/学期/实验.txt");
    assert(check(t.items[1])==Result::Missing);
    add("/其他/实验.txt",std::string(16384,'x'));
    assert(check(t.items[1])==Result::Changed);
    disk.erase("/其他/实验.txt");
    assert(follow("/其他/实验.txt",nullptr,false)==Result::Ok && load(t)==Result::Ok && t.count==1);
    assert(truncates>0);
    assert(follow("/学期",nullptr,true)==Result::Ok && load(t)==Result::Ok && !t.count);
    assert(disk.at("/学期/实验.txt").bytes==std::string(16384,'x'));
}

static void faultPaths() {
    using namespace fileplaces;
    reset();add("/alpha","abcdefghijklmnopqrstuvwxyz");
    add(Slots[0],"unrelated bytes");
    add("/box",{},true);
    Table t;
    assert(load(t)==Result::Ok && t.count==0);
    mark(t,"/alpha",Kind::File);
    assert(save(t)==Result::Ok && t.slot==1);
    mark(t,"/box",Kind::Folder);
    assert(save(t)==Result::Ok && t.slot==2);
    assert(disk.at(Slots[0]).bytes=="unrelated bytes");
    const auto active=disk.at(Slots[2]).bytes;
    replaceOnOpen=Slots[1];t.erase(0);
    const auto previousWrites=writes;
    assert(save(t)==Result::Changed && writes==previousWrites);
    assert(disk.at(Slots[1]).bytes=="unrelated replacement" && disk.at(Slots[2]).bytes==active);
    assert(load(t)==Result::ReadOnly && t.count==2 && t.slot==2);
    assert(save(t)==Result::ReadOnly && writes==previousWrites);
    disk.erase(Slots[1]);limit=15;t.erase(0);
    assert(save(t)==Result::Io && disk.at(Slots[2]).bytes==active);
    assert(load(t)==Result::ReadOnly && t.count==2 && t.damaged);
    const auto shortCopy=disk.at(Slots[1]).bytes;
    disk.erase(Slots[0]);limit=-1;t.erase(0);
    assert(save(t)==Result::Ok && t.slot==0 && disk.at(Slots[1]).bytes==shortCopy);
    assert(load(t)==Result::Ok && t.count==1 && !strcmp(t.items[0].path,"/box"));
    disk.at(Slots[1]).bytes="DPBK\x02"; // Later record version must not be overwritten.
    assert(load(t)==Result::ReadOnly && t.count==1 && check(t.items[0])==Result::Ok);
    assert(save(t)==Result::ReadOnly && disk.at(Slots[1]).bytes=="DPBK\x02");
    assert(follow("/box",nullptr,true)==Result::ReadOnly);
    disk.erase(Slots[1]);readError=Slots[2];
    assert(load(t)==Result::Io && t.count==1);
    assert(follow("/nothing",nullptr,false)==Result::Io);
    readError.clear();
    assert(load(t)==Result::Ok);
    badSync=true;
    assert(save(t)==Result::Io);
    badSync=false;badClose=true;
    assert(load(t)==Result::Ok && save(t)==Result::Io);
    badClose=false;
    assert(load(t)==Result::Ok && t.count==1);

    reset();add("/alpha","x");
    assert(load(t)==Result::Ok);mark(t,"/alpha",Kind::File);
    limit=16;
    assert(save(t)==Result::Io);
    assert(load(t)==Result::Ok && t.count==0 && t.damaged);
    const auto broken=disk.at(Slots[0]).bytes;
    limit=-1;mark(t,"/alpha",Kind::File);
    rewriteOnClose=true; // A different valid same-generation image is not this commit.
    assert(save(t)==Result::Io && disk.at(Slots[0]).bytes==broken);
    rewriteOnClose=false;
    assert(load(t)==Result::Ok && t.count==1 && !strcmp(t.items[0].path,"/zlpha"));
}

static void limits() {
    using namespace fileplaces;
    reset();
    Table t;
    assert(load(t)==Result::Ok);
    for(unsigned i=0;i<Capacity;++i){
        std::string path;
        for(unsigned j=0;j<7;++j){path+='/';path+=std::string(255,char('a'+i+j));}
        path+='/';path+=std::string(254,char('p'+i)); // path length maximum 2047
        assert(path.size()==filename::MaxPath-1 && valid(path.c_str(),Kind::File));
        add(path,"record");mark(t,path.c_str(),Kind::File);
    }
    assert(!valid("/box/../path",Kind::File) && !valid("/text/",Kind::File));
    assert(!valid("/DBMARK0.dat",Kind::File) && !valid("/name.",Kind::File));
    assert(save(t)==Result::Ok);assert(load(t)==Result::Ok && t.count==Capacity);
    assert(check(t.items[4])==Result::Ok);
    const auto path=std::string(t.items[4].path);
    assert(follow(path.c_str(),"/final",false)==Result::Ok);
    assert(load(t)==Result::Ok && t.count==Capacity && !strcmp(t.items[4].path,"/final"));
    // Valid entries near wrap remain newer after the 32-bit counter wraps.
    FIL f;
    add(Slots[2]);
    const auto inactive=std::string(Slots[2]);
    disk.erase(inactive);
    uint32_t seal;
    assert(f_open(&f,inactive.c_str(),FA_CREATE_NEW|FA_WRITE)==FR_OK);
    assert(encode(f,t,UINT32_MAX-1,seal) && f_close(&f)==FR_OK);
    disk.erase(Slots[0]);disk.erase(Slots[1]);
    assert(load(t)==Result::Ok && t.generation==UINT32_MAX-1);
    assert(save(t)==Result::Ok && t.generation==UINT32_MAX);
    assert(save(t)==Result::Ok && t.generation==0);
    assert(load(t)==Result::Ok && t.generation==0 && t.count==Capacity);
    assert(files.empty() && dirs.empty());
}

int main() { normal();faultPaths();limits(); }
