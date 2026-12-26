#pragma once

#include <stddef.h>
#include "filesystem/fatfs/ff.h"
#include <stdlib.h>
#include <string.h>

namespace fileops {
enum class Result {
    Ok, Exists, InvalidName, Missing, IsFolder, NoMemory, NoSpace, Failed, CleanupFailed, SourceChanged
};

inline const char *message(Result r) {
    switch (r) {
    case Result::Ok: return "Done";
    case Result::Exists: return "Name already exists";
    case Result::InvalidName: return "Invalid name or path";
    case Result::Missing: return "Source or folder not found";
    case Result::SourceChanged: return "Source changed; clipboard cleared";
    case Result::IsFolder: return "Files only for copy/move";
    case Result::NoMemory: return "Not enough memory";
    case Result::NoSpace: return "Disk full or too short";
    case Result::CleanupFailed: return "Operation failed; check target";
    default: return "File operation failed";
    }
}

inline Result status(FRESULT r) {
    switch (r) {
    case FR_OK: return Result::Ok;
    case FR_EXIST: return Result::Exists;
    case FR_NO_FILE: case FR_NO_PATH: return Result::Missing;
    case FR_INVALID_NAME: return Result::InvalidName;
    case FR_NOT_ENOUGH_CORE: return Result::NoMemory;
    default: return Result::Failed;
    }
}

inline bool validName(const char *name) {
    if (!name || !*name || *name==' ' || !strcmp(name,".") || !strcmp(name,"..")) return false;
    const size_t n=strlen(name);
    if (n>255 || name[n-1]==' ' || name[n-1]=='.') return false;
    for (const unsigned char *p=reinterpret_cast<const unsigned char *>(name);*p;++p)
        if (*p<32 || *p>126 || strchr("\\/:*?\"<>|",*p)) return false;
    return true;
}

// Folder is the absolute, trailing-slash path held by Files. The leaf may
// be an existing native FatFs name; user input instead uses validName.
inline bool join(char *dst,size_t cap,const char *folder,const char *name) {
    if (!dst || !cap || !folder || *folder!='/' || !name || !*name ||
        !strcmp(name,".") || !strcmp(name,"..") || strpbrk(name,"/\\:")) return false;
    const size_t f=strlen(folder), n=strlen(name);
    if (folder[f-1]!='/' || f>=cap || n>=cap-f) return false;
    memmove(dst,folder,f);
    memmove(dst+f,name,n+1);
    return true;
}

inline const char *parentEnd(const char *path) {
    if (!path || path[0]!='/' || !path[1] || strchr(path,':')) return nullptr;
    const char *leaf=strrchr(path,'/')+1;
    return !*leaf || !strcmp(leaf,".") || !strcmp(leaf,"..") ? nullptr : leaf;
}

inline Result create(const char *path,bool directory) {
    const char *leaf=parentEnd(path);
    if (!leaf || !validName(leaf)) return Result::InvalidName;
    if (directory) return status(f_mkdir(path));
    FIL *file=static_cast<FIL *>(malloc(sizeof(FIL)));
    if (!file) return Result::NoMemory;
    auto rc=f_open(file,path,FA_CREATE_NEW|FA_WRITE);
    const bool created=rc==FR_OK;
    if (created) rc=f_close(file);
    free(file);
    if (created && rc!=FR_OK && f_unlink(path)!=FR_OK)
        return Result::CleanupFailed;
    return status(rc);
}

inline Result rename(const char *src,const char *dst) {
    const char *a=parentEnd(src),*b=parentEnd(dst);
    if (!a || !b || !validName(b) || a-src!=b-dst || memcmp(src,dst,a-src))
        return Result::InvalidName;
    if (!strcmp(src,dst)) return Result::Ok;
    return status(f_rename(src,dst)); // FatFs refuses an existing different entry.
}

inline Result regular(const char *src) {
    FILINFO *info=static_cast<FILINFO *>(malloc(sizeof(FILINFO)));
    if (!info) return Result::NoMemory;
    Result r=status(f_stat(src,info));
    if (r==Result::Missing || (r==Result::Ok && (info->fattrib&AM_DIR)))
        r=Result::SourceChanged;
    free(info);
    return r;
}

inline Result move(const char *src,const char *dst) {
    if (!parentEnd(src) || !parentEnd(dst)) return Result::InvalidName;
    const Result r=regular(src);
    if (r!=Result::Ok) return r;
    if (!strcmp(src,dst)) return Result::Exists;
    const Result moved=status(f_rename(src,dst));
    // A missing destination does not invalidate a still-present source.
    if (moved==Result::Missing && regular(src)==Result::SourceChanged)
        return Result::SourceChanged;
    return moved;
}

inline Result copy(const char *src,const char *dst) {
    if (!parentEnd(src) || !parentEnd(dst)) return Result::InvalidName;
    const Result check=regular(src);
    if (check!=Result::Ok) return check;
    struct Copy { FIL source,dest; char block[512]; };
    auto *c=static_cast<Copy *>(malloc(sizeof(Copy)));
    if (!c) return Result::NoMemory;
    Result r=status(f_open(&c->source,src,FA_READ));
    if (r!=Result::Ok) {
        free(c);
        return r==Result::Missing ? Result::SourceChanged : r;
    }
    r=status(f_open(&c->dest,dst,FA_CREATE_NEW|FA_WRITE));
    const bool created=r==Result::Ok;
    if (created) {
        FSIZE_t left=f_size(&c->source);
        // This device's FAT uses 2048-byte sectors and a shared tiny
        // window. Alternating partial-sector reads and writes repeatedly
        // displaces that window. Prefer whole sectors, but keep the original
        // small buffer available when the heap cannot spare more.
        char *block=c->block;
        UINT capacity=sizeof(c->block);
        const UINT wanted=left<FF_MAX_SS?static_cast<UINT>(left):FF_MAX_SS;
        if (wanted>capacity) {
            if (char *larger=static_cast<char *>(malloc(wanted))) {
                block=larger;
                capacity=wanted;
            }
        }
        while (left && r==Result::Ok) {
            const UINT n=left<capacity?static_cast<UINT>(left):capacity;
            UINT got=0,put=0;
            r=status(f_read(&c->source,block,n,&got));
            if (r!=Result::Ok) break;
            if (got!=n) { r=Result::Failed; break; }
            r=status(f_write(&c->dest,block,n,&put));
            if (r!=Result::Ok) break;
            if (put!=n) { r=Result::NoSpace; break; }
            left-=n;
        }
        if (block!=c->block) free(block);
        if (r==Result::Ok) r=status(f_sync(&c->dest));
        const FRESULT close=f_close(&c->dest);
        if (r==Result::Ok) r=status(close);
    }
    const FRESULT close=f_close(&c->source);
    if (r==Result::Ok) r=status(close);
    if (created && r!=Result::Ok && f_unlink(dst)!=FR_OK) r=Result::CleanupFailed;
    free(c);
    return r;
}
} // namespace fileops
