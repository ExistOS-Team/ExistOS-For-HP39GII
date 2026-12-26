#pragma once
#include "CalcStorage.h"
#include "SystemFs.h"
#include "../workbench/EquationSheet.h"
// One mounted UI writer. No variables or measured data here.
namespace formula_archive {
constexpr CalcStoragePaths paths{"/formula1.dat","/formula2.dat",nullptr};
constexpr size_t bytes=4+4*64;
constexpr const char *names[]={paths.primary,paths.alternate};
struct Scan {
    CalcStorageId id[2]{};
    unsigned selected=2;
    bool writable=false;
};
static bool owns(const char *p,size_t n){
    if(!p||n!=bytes||memcmp(p,"FRM1",4))return false;
    for(unsigned i=0;i<study::FormulaFavorites::count;++i){
        const char *s=p+4+64*i;
        if(!memchr(s,0,64)||(*s&&!study::FormulaFavorites::valid(s)))return false;
    }
    return true;
}
// Existing names are reusable only for complete, recognized FRM1
// generations. A foreign/torn other slot must not hide a good favorite or
// authorize truncating an unknown file. Uncertain slots disable saving.
static __attribute__((noinline)) CalcLoadStatus read(study::FormulaFavorites &out,Scan &scan){
    scan={};
    if(!SystemFSIsMounted())return CalcLoadStatus::Failed;
    bool missing=true;scan.writable=true;FIL f{};
    for(unsigned i=0;i<2;++i){
        char *p=nullptr;size_t n=0;
        auto status=calcStorageLoadOne(&f,names[i],p,bytes,n,scan.id[i]);
        if(status==CalcLoadStatus::Loaded){
            if(scan.id[i].checksummed&&owns(p,n)){
                const uint32_t distance=scan.selected==2?1:scan.id[i].generation-scan.id[scan.selected].generation;
                if(scan.selected==2||(distance&&distance<0x80000000U)){
                    memcpy(out.slot,p+4,sizeof(out.slot));scan.selected=i;
                }
            }else status=CalcLoadStatus::Failed;
        }
        free(p);
        if(status!=CalcLoadStatus::Missing)missing=false;
        if(status==CalcLoadStatus::Failed)scan.writable=false;
    }
    return scan.selected!=2?CalcLoadStatus::Loaded:missing?CalcLoadStatus::Missing:CalcLoadStatus::Failed;
}
static inline void load(study::FormulaFavorites &out){
    Scan scan;out.blocked=read(out,scan)==CalcLoadStatus::Failed||!scan.writable;
}
static __attribute__((noinline)) bool save(study::FormulaFavorites &out,unsigned index,const char *expr){
    if(out.blocked||index>=out.count||!study::FormulaFavorites::valid(expr)||!SystemFSIsMounted())return false;
    struct Work {
        study::FormulaFavorites buf{};
        char payload[bytes]{};
        FIL f{};
    };
    auto *w=static_cast<Work*>(malloc(sizeof(Work)));
    if(!w)return false;
    new(w) Work{};
    Scan scan;
    bool ok=false;
    if(read(w->buf,scan)==CalcLoadStatus::Failed||!scan.writable||memcmp(w->buf.slot,out.slot,sizeof(out.slot))){
        out.blocked=true;free(w);return false;
    }
    memcpy(w->payload,"FRM1",4);memcpy(w->payload+4,out.slot,sizeof(out.slot));
    memset(w->payload+4+index*64,0,64);strcpy(w->payload+4+index*64,expr);
    if(scan.selected!=2&&!memcmp(w->payload+4,out.slot,sizeof(out.slot))){free(w);return true;}
    const unsigned target=scan.selected==0?1:0;
    const uint32_t next=scan.selected==2?1:scan.id[scan.selected].generation+1;
    if(calcStorageWriteOwned(&w->f,names[target],scan.id[target],next,w->payload,bytes,owns)){
        w->buf={};
        if(read(w->buf,scan)!=CalcLoadStatus::Loaded||!scan.writable||memcmp(w->buf.slot,w->payload+4,sizeof(out.slot))){
            out.blocked=true;
        }else{
            out=w->buf;ok=true;
        }
    }
    free(w);return ok;
}
}
