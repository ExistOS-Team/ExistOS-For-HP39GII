// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "FileName.h"
#include "filesystem/fatfs/ff.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace fileplaces {
constexpr unsigned Capacity=5;
constexpr const char *Slots[]={"/DBMARK0.DAT","/DBMARK1.DAT","/DBMARK2.DAT"};
enum class Kind : uint8_t { Folder, File, Reading };
enum class Result : uint8_t { Ok, Invalid, Missing, Changed, NoMemory, Io, Full, ReadOnly };
struct Identity { uint32_t cluster, size, modified, sample; };
struct Entry { char *path; Identity id; uint32_t offset; Kind kind; };

// Paths contain native FAT spelling, not display escapes. Only the root
// retains a final slash. There is no secondary name lookup on the disk.
inline unsigned asciiLower(unsigned c) { return c>='A' && c<='Z' ? c+('a'-'A') : c; }
inline bool samePrefix(const char *a,const char *b,size_t n) {
    for(size_t i=0;i<n;++i) {
        if(!a[i] || asciiLower(uint8_t(a[i]))!=asciiLower(uint8_t(b[i])))return false;
    }
    return true;
}
inline bool samePath(const char *a,const char *b) {
    const size_t n=strlen(b);
    return samePrefix(a,b,n) && a[n]==0;
}
inline bool reserved(const char *path) {
    for(const auto *slot:Slots)if(samePath(path,slot))return true;
    return false;
}
inline bool valid(const char *path,Kind kind) {
    if(!path || path[0]!='/' || reserved(path))return false;
    if(!path[1])return kind==Kind::Folder;
    const size_t n=strlen(path);
    return (kind!=Kind::Folder || n+1<filename::MaxPath) && filename::validPath(path);
}

struct Table {
    Entry items[Capacity]{};
    unsigned count=0;
    int slot=-1;
    bool damaged=false;
    uint32_t generation=0, seal=0;
    Table()=default;
    Table(const Table&)=delete;
    Table& operator=(const Table&)=delete;
    ~Table(){clear();}
    void clear(){
        while(count)free(items[--count].path);
        slot=-1;generation=seal=0;damaged=false;
    }
    unsigned find(const char *path) const {
        for(unsigned i=0;i<count;++i)if(samePath(items[i].path,path))return i;
        return count;
    }
    void erase(unsigned index) {
        if(index>=count)return;
        free(items[index].path);
        for(unsigned i=index+1;i<count;++i)items[i-1]=items[i];
        --count;
    }
};

inline char *copy(const char *s,size_t n) {
    auto *p=static_cast<char *>(malloc(n+1));
    if(p){memcpy(p,s,n);p[n]=0;}
    return p;
}
inline uint32_t crc(uint32_t state,const void *data,size_t n) {
    const auto *p=static_cast<const uint8_t *>(data);
    while(n--) {
        state^=*p++;
        for(unsigned i=0;i<8;++i)state=(state>>1)^(0xedb88320u&(0u-(state&1u)));
    }
    return state;
}
inline uint32_t rd(const uint8_t *p) {
    return uint32_t(p[0]) | (uint32_t(p[1])<<8) | (uint32_t(p[2])<<16) | (uint32_t(p[3])<<24);
}
inline void wr(uint8_t *p,uint32_t v) {
    for(unsigned i=0;i<4;++i){*p++=uint8_t(v);v>>=8;}
}
inline Result fsResult(FRESULT status) {
    switch(status) {
    case FR_OK:return Result::Ok;
    case FR_NO_FILE:case FR_NO_PATH:return Result::Missing;
    case FR_NOT_ENOUGH_CORE:return Result::NoMemory;
    default:return Result::Io;
    }
}

// FAT supplies no unchanging UID. Validate the exact saved path and the
// first cluster; for a reading position also use size, FAT mtime and a
// bounded sample across the anchor. A mismatch never searches by leaf name.
inline Result snapshot(const char *path,Kind kind,uint32_t offset,Identity &id) {
    if(!valid(path,kind))return Result::Invalid;
    id={};
    if(kind==Kind::Folder) {
        // FatFs accepts non-root directories with or without a final slash.
        DIR d;
        auto r=f_opendir(&d,path);
        if(r==FR_OK){id.cluster=d.obj.sclust;r=f_closedir(&d);}
        return fsResult(r);
    }
    auto *info=static_cast<FILINFO *>(malloc(sizeof(FILINFO)));
    if(!info)return Result::NoMemory;
    FRESULT r=f_stat(path,info);
    bool exact=r==FR_OK && !(info->fattrib&AM_DIR) && !strcmp(info->fname,strrchr(path,'/')+1);
    if(exact)id.modified=(uint32_t(info->fdate)<<16)|info->ftime;
    free(info);
    if(r!=FR_OK)return fsResult(r);
    if(!exact)return Result::Changed;

    FIL f;
    r=f_open(&f,path,FA_READ);
    if(r!=FR_OK)return fsResult(r);
    id.cluster=f.obj.sclust;id.size=f_size(&f);
    if(kind==Kind::Reading && offset<=id.size) {
        const uint32_t at=offset>16U ? offset-16U : 0U;
        uint8_t bytes[64];
        const UINT n=id.size-at>sizeof(bytes)?sizeof(bytes):UINT(id.size-at);
        UINT got=0;
        if(n && at)r=f_lseek(&f,at);
        if(n && r==FR_OK)r=f_read(&f,bytes,n,&got);
        if(r==FR_OK && got!=n)r=FR_DISK_ERR;
        if(r==FR_OK)id.sample=~crc(~0u,bytes,n);
    }
    const auto done=f_close(&f);
    if(r!=FR_OK || done!=FR_OK)return fsResult(r==FR_OK?done:r);
    return kind==Kind::Reading && offset>id.size ? Result::Changed : Result::Ok;
}
inline Result check(const Entry &e) {
    Identity now;
    const auto r=snapshot(e.path,e.kind,e.offset,now);
    if(r!=Result::Ok)return r;
    if(e.id.cluster!=now.cluster)return Result::Changed;
    if(e.kind==Kind::Reading && (e.id.modified!=now.modified || e.id.size!=now.size ||
                                  e.id.sample!=now.sample))return Result::Changed;
    return Result::Ok;
}

// Small little-endian journal. Each write targets a missing slot or a
// fully validated *inactive* slot. A third slot is available if one is
// occupied by an unrelated/damaged item. Nothing ever deletes these files
// automatically. The checksum covers length, path spelling and generation.
enum class Slot : uint8_t { Missing, Valid, Foreign, Broken, Future, NoMemory, Io };
constexpr uint8_t Magic[4]={'D','P','B','K'};
constexpr unsigned Version=1, Head=12, Record=24;
struct Probe { Slot state; uint32_t generation; uint32_t seal=0; };

inline bool read(FIL &f,void *p,UINT n) {
    UINT got=0;
    return f_read(&f,p,n,&got)==FR_OK && got==n;
}
inline bool write(FIL &f,const void *p,UINT n) {
    UINT put=0;
    return f_write(&f,p,n,&put)==FR_OK && put==n;
}
inline Probe decode(FIL &f,Table *out) {
    const auto size=f_size(&f);
    uint8_t b[Record];
    if(size<4)return {Slot::Foreign,0};
    if(!read(f,b,4))return {Slot::Io,0};
    if(memcmp(b,Magic,4))return {Slot::Foreign,0};
    if(size<5)return {Slot::Broken,0};
    if(!read(f,b+4,1))return {Slot::Io,0};
    if(b[4]!=Version)return {Slot::Future,0};
    if(size<Head+4 || size>Head+Capacity*(Record+filename::MaxPath-1)+4)return {Slot::Broken,0};
    if(!read(f,b+5,Head-5))return {Slot::Io,0};
    const unsigned count=b[5];
    if(count>Capacity || b[6] || b[7])return {Slot::Broken,0};
    const uint32_t gen=rd(b+8);
    uint32_t state=crc(~0u,b,Head);
    unsigned left=unsigned(size)-Head-4;
    for(unsigned i=0;i<count;++i) {
        if(left<Record)return {Slot::Broken,0};
        if(!read(f,b,Record))return {Slot::Io,0};
        left-=Record;
        state=crc(state,b,Record);
        const unsigned len=unsigned(b[2])|(unsigned(b[3])<<8);
        if(b[0]>unsigned(Kind::Reading) || b[1] || !len || len>=filename::MaxPath || len>left)
            return {Slot::Broken,0};
        const auto kind=Kind(b[0]);
        const uint32_t offset=rd(b+4);
        const Identity id={rd(b+8),rd(b+12),rd(b+16),rd(b+20)};
        if((kind==Kind::Reading && offset>id.size) || (kind!=Kind::Reading && (offset || id.sample)) ||
           (kind==Kind::Folder && (id.size || id.modified)))return {Slot::Broken,0};
        auto *path=static_cast<char *>(malloc(len+1));
        if(!path)return {Slot::NoMemory,0};
        if(!read(f,path,len)){free(path);return {Slot::Io,0};}
        left-=len;path[len]=0;
        if(memchr(path,0,len) || !valid(path,kind) || (out && out->find(path)!=out->count)){
            free(path);return {Slot::Broken,0};
        }
        state=crc(state,path,len);
        if(out)out->items[out->count++]={path,id,offset,kind};
        else free(path);
    }
    if(left)return {Slot::Broken,0};
    if(!read(f,b,4))return {Slot::Io,0};
    return rd(b)==~state ? Probe{Slot::Valid,gen,~state} : Probe{Slot::Broken,0};
}

inline Probe probe(unsigned slot,Table *out=nullptr) {
    FIL f;
    const auto r=f_open(&f,Slots[slot],FA_READ);
    if(r==FR_NO_FILE || r==FR_NO_PATH) {
        const auto stat=f_stat(Slots[slot],nullptr);
        return {stat==FR_OK?Slot::Foreign:
                stat==FR_NO_FILE || stat==FR_NO_PATH ? Slot::Missing : Slot::Io,0};
    }
    if(r!=FR_OK)return {r==FR_NOT_ENOUGH_CORE?Slot::NoMemory:Slot::Io,0};
    auto p=decode(f,out);
    if(f_close(&f)!=FR_OK)p={Slot::Io,0};
    return p;
}
inline bool newer(uint32_t a,uint32_t b) { return a!=b && a-b<0x80000000u; }

struct Scan {
    Probe banks[sizeof(Slots)/sizeof(Slots[0])];
    int active=-1;
    Result status=Result::Ok;
    bool damaged=false;
    explicit Scan(){
        bool io=false, oom=false, future=false;
        for(unsigned i=0;i<sizeof(banks)/sizeof(banks[0]);++i) {
            const auto p=banks[i]=probe(i);
            if(p.state==Slot::Valid && (active<0 || newer(p.generation,banks[active].generation)))active=int(i);
            damaged|=p.state==Slot::Broken;
            io|=p.state==Slot::Io;
            oom|=p.state==Slot::NoMemory;
            future|=p.state==Slot::Future;
        }
        // A future format, I/O failure or OOM could hide a newer active
        // record; allow opening the verified backup but no write.
        status=oom?Result::NoMemory:future?Result::ReadOnly:
               io?Result::Io:Result::Ok;
    }
    int target() const {
        for(unsigned i=0;i<sizeof(banks)/sizeof(banks[0]);++i)
            if(int(i)!=active && banks[i].state==Slot::Valid)return int(i);
        for(unsigned i=0;i<sizeof(banks)/sizeof(banks[0]);++i)
            if(banks[i].state==Slot::Missing)return int(i);
        return -1; // All other names are occupied or cannot be validated.
    }
};

inline Result load(Table &t) {
    t.clear();
    Scan scan;
    t.damaged=scan.damaged;
    const auto status=scan.status==Result::Ok && scan.target()<0 ? Result::ReadOnly : scan.status;
    if(scan.active<0)return status;
    const auto p=probe(unsigned(scan.active),&t);
    if(p.state!=Slot::Valid || p.generation!=scan.banks[scan.active].generation ||
       p.seal!=scan.banks[scan.active].seal) {
        t.clear();return p.state==Slot::NoMemory?Result::NoMemory:Result::Io;
    }
    t.slot=scan.active;t.generation=p.generation;t.seal=p.seal;
    return status;
}

inline bool encode(FIL &f,const Table &t,uint32_t gen,uint32_t &seal) {
    uint8_t b[Record]={};
    memcpy(b,Magic,4);b[4]=Version;b[5]=uint8_t(t.count);wr(b+8,gen);
    uint32_t state=crc(~0u,b,Head);
    if(!write(f,b,Head))return false;
    for(unsigned i=0;i<t.count;++i) {
        const auto &e=t.items[i];
        const unsigned len=unsigned(strlen(e.path));
        b[0]=uint8_t(e.kind);b[1]=0;b[2]=uint8_t(len);b[3]=uint8_t(len>>8);
        wr(b+4,e.offset);wr(b+8,e.id.cluster);wr(b+12,e.id.size);
        wr(b+16,e.id.modified);wr(b+20,e.id.sample);
        state=crc(crc(state,b,Record),e.path,len);
        if(!write(f,b,Record) || !write(f,e.path,len))return false;
    }
    seal=~state;wr(b,seal);
    return write(f,b,4);
}
inline Result save(Table &t) {
    Scan scan;
    if(scan.status!=Result::Ok)return scan.status;
    if(scan.active!=t.slot || (t.slot>=0 && (scan.banks[t.slot].generation!=t.generation ||
                                            scan.banks[t.slot].seal!=t.seal)))return Result::Changed;
    const int next=scan.target();
    if(next<0)return Result::ReadOnly;
    FIL f;
    const bool create=scan.banks[next].state==Slot::Missing;
    const auto open=f_open(&f,Slots[next],BYTE(FA_WRITE|(create?FA_CREATE_NEW:FA_READ)));
    if(open!=FR_OK)return fsResult(open);
    // Verify the inactive copy on the same handle that will write it.
    // Never truncate/open-always an unrecognized path.
    if(!create) {
        const auto prior=decode(f,nullptr);
        if(prior.state!=Slot::Valid || prior.generation!=scan.banks[next].generation ||
           prior.seal!=scan.banks[next].seal || f_lseek(&f,0)!=FR_OK) {
            f_close(&f);
            return prior.state==Slot::NoMemory?Result::NoMemory:Result::Changed;
        }
    }
    const uint32_t gen=t.generation+1;
    uint32_t expected=0;
    const bool ok=encode(f,t,gen,expected) &&
        (f_tell(&f)==f_size(&f) || f_truncate(&f)==FR_OK) && f_sync(&f)==FR_OK;
    const auto done=f_close(&f);
    if(!ok || done!=FR_OK)return Result::Io;
    const auto stored=probe(unsigned(next));
    if(stored.state!=Slot::Valid || stored.generation!=gen || stored.seal!=expected)return Result::Io;
    t.slot=next;t.generation=gen;t.seal=expected;
    return Result::Ok;
}

inline size_t matches(const char *path,const char *old,size_t n,bool directory) {
    return samePrefix(path,old,n) && (path[n]==0 || (directory && path[n]=='/')) ? n : 0;
}
// Invoke only after a successful filesystem mutation. The original paths
// are derived from Files' actual selected object, not the preview title.
inline Result follow(const char *old,const char *dest,bool directory) {
    if(!old || reserved(old) || (dest && reserved(dest)))return Result::Ok;
    if(dest && !strcmp(dest,old))return Result::Ok;
    Table t;
    const auto loaded=load(t);
    if(loaded!=Result::Ok)return loaded;
    const size_t n=strlen(old);
    bool changed=false;
    for(unsigned i=0;i<t.count;) {
        auto &e=t.items[i];
        if(!matches(e.path,old,n,directory)){++i;continue;}
        if(!dest){t.erase(i);changed=true;continue;}
        const size_t from=strlen(dest), rest=strlen(e.path+n);
        if(from+rest>=filename::MaxPath)return Result::Invalid;
        auto *rewritten=static_cast<char *>(malloc(from+rest+1));
        if(!rewritten)return Result::NoMemory;
        memcpy(rewritten,dest,from);memcpy(rewritten+from,e.path+n,rest+1);
        if(!valid(rewritten,e.kind)){free(rewritten);return Result::Invalid;}
        // A stale bookmark at the destination must never survive as a
        // second entry with the same path as the just-moved object.
        const unsigned duplicate=t.find(rewritten);
        if(duplicate<t.count && duplicate!=i) {
            t.erase(duplicate);
            if(duplicate<i)--i;
        }
        free(t.items[i].path);t.items[i++].path=rewritten;
        changed=true;
    }
    return changed?save(t):Result::Ok;
}
} // namespace fileplaces
