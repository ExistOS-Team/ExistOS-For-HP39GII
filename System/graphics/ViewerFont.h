// Pure data resource: page 0 header, followed by up to 32 checked sectors.
// Read before painting a document or a new reader window. No I/O in paint.
#pragma once
#include "UIFont.h"
#include "filesystem/fatfs/ff.h"
#include <stdlib.h>
#include <string.h>
namespace viewerfont {
constexpr unsigned Page=2048, MaxPages=32, FirstCache=64, MaxCache=256, W=22, Per=92;
constexpr unsigned Columns=40;
// The longest encoding takes four bytes and occupies two columns;
// invalid bytes expand to 3 bytes but also occupy two columns.
constexpr unsigned LineBytes=Columns*2+1;
struct Entry { uint32_t cp; uint8_t bits[18]; bool ready; };
struct Bank {
    unsigned n, cap;
    Entry *slots;
    unsigned lower(uint32_t cp) const {
        unsigned l=0,h=n;
        while(l<h){unsigned m=(l+h)/2;if(slots[m].cp<cp)l=m+1;else h=m;}
        return l;
    }
    bool want(uint32_t cp){
        const unsigned at=lower(cp);
        if(at<n && slots[at].cp==cp)return true;
        if (n==cap) {
            if (cap==MaxCache) return false;
            const unsigned next=cap ? cap*2 : FirstCache;
            auto *buf=static_cast<Entry*>(realloc(slots,next*sizeof(Entry)));
            if (!buf) return false;
            slots=buf;
            cap=next;
        }
        memmove(slots+at+1,slots+at,(n-at)*sizeof(Entry));
        slots[at].cp=cp;slots[at].ready=false;++n;
        return true;
    }
    bool has(uint32_t cp)const{const unsigned i=lower(cp);return i<n && slots[i].cp==cp;}
    const uint8_t *get(uint32_t cp)const{
        const unsigned i=lower(cp);
        return i<n && slots[i].cp==cp && slots[i].ready ? slots[i].bits:nullptr;
    }
};
inline unsigned rd(const uint8_t *p) {
    return unsigned(p[0])|(unsigned(p[1])<<8)|(unsigned(p[2])<<16)|(unsigned(p[3])<<24);
}
inline unsigned crc(const uint8_t *p,unsigned n) {
    static constexpr uint32_t tab[]={0,0x1db71064,0x3b6e20c8,0x26d930ac,0x76dc4190,0x6b6b51f4,0x4db26158,0x5005713c,0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c};
    uint32_t c=~0u;while(n--){c^=*p++;c=(c>>4)^tab[c&15];c=(c>>4)^tab[c&15];}return ~c;
}
struct Meta { unsigned lo,hi,crc,count; };
inline bool load(FIL &fp,Bank &b,uint8_t *page) {
    UINT n=0;
    if(f_read(&fp,page,Page,&n)!=FR_OK || n!=Page || memcmp(page,"EG12",4) ||
       rd(page+4)!=1 || rd(page+12)!=Page || rd(page+Page-4)!=crc(page,Page-4))return false;
    const unsigned pages=rd(page+8);
    if(!pages || pages>MaxPages || f_size(&fp)!=(pages+1)*Page)return false;
    Meta meta[MaxPages];
    for(unsigned i=0;i<pages;++i){
        const uint8_t *rec=page+16+i*16;Meta &m=meta[i];
        m={rd(rec),rd(rec+4),rd(rec+8),rd(rec+12)};
        if(!m.count || m.count>Per || m.lo<128 || m.hi>0x10ffff || m.lo>m.hi || (i && m.lo<=meta[i-1].hi))return false;
    }
    for(unsigned i=0;i<pages;++i){
        const Meta &m=meta[i];
        unsigned k=b.lower(m.lo);
        if(k==b.n || b.slots[k].cp>m.hi)continue;
        if(f_lseek(&fp,(i+1)*Page)!=FR_OK || f_read(&fp,page,Page,&n)!=FR_OK || n!=Page || crc(page,Page)!=m.crc)return false;
        uint32_t prev=0;
        for(unsigned j=0;j<m.count;++j){
            const uint8_t *entry=page+j*W;
            const uint32_t cp=rd(entry);
            if(cp<=prev || cp<m.lo || cp>m.hi || (cp>=0xd800 && cp<=0xdfff) ||
               (!j && cp!=m.lo) || (j+1==m.count && cp!=m.hi))return false;
            prev=cp;
            while(k<b.n && b.slots[k].cp<cp)++k;
            if(k<b.n && b.slots[k].cp==cp){memcpy(b.slots[k].bits,entry+4,18);b.slots[k++].ready=true;}
        }
    }
    return true;
}
inline void close(Bank *b) {
    if (b) { free(b->slots); free(b); }
}
template<class Span>
inline Bank *openRanges(const Span *ranges,unsigned count,bool &incomplete) {
    Bank *b=nullptr;
    incomplete=false;
    unsigned last=0;
    for(unsigned i=0;i<count&&!incomplete;++i){
        const auto end=ranges[i].end;
        for(auto s=ranges[i].begin;s<end;){
            if(!*s){++s;continue;}
            const unsigned cp=UIFontNext(s,end);
            if(cp<128 || cp==0xfffd || cp==last)continue;
            last=cp;
            if (UIFontCoreGlyph(cp)) continue;
            if (!b) {
                b=static_cast<Bank*>(malloc(sizeof(Bank)));
                if (!b) { incomplete=true; return nullptr; }
                *b={0,0,nullptr};
            }
            if (!b->want(cp)) { incomplete=true; break; }
        }
    }
    if(!b)return nullptr;
    if(!b->n){ close(b); return nullptr; }
    uint8_t *page=(uint8_t*)malloc(Page);
    bool ok=false;FIL fp;
    if(page && f_open(&fp,"/DATUM12.FNT",FA_READ)==FR_OK){
        ok=load(fp,*b,page); if(f_close(&fp)!=FR_OK)ok=false;
    }
    free(page);
    if(ok) {
        unsigned have=0;
        for(unsigned i=0;i<b->n;++i)have+=b->slots[i].ready;
        incomplete|=have!=b->n;
        if(have)return b;
    }
    incomplete=true;
    close(b);
    return nullptr;
}
inline Bank *open(const char *s,const char *end,bool &incomplete) {
    const struct {const char *begin,*end;} span{s,end};
    return openRanges(&span,1,incomplete);
}
inline uint32_t line(const char *buf,uint32_t len,uint32_t pos,char (*out)[LineBytes]=nullptr) {
    const char *s=buf+pos,*end=buf+len;
    unsigned cols=0,n=0;
    while(s<end && *s!='\r' && *s!='\n' && cols<Columns){
        const char *prev=s;
        uint32_t cp;
        if(!*s){++s;cp='.';}else cp=UIFontNext(s,end);
        unsigned width=cp<128?1:2;
        if(cols+width>Columns){s=prev;break;}
        cols+=width;
        if(out){
            if(cp==0xfffd){(*out)[n++]=(char)0xef;(*out)[n++]=(char)0xbf;(*out)[n++]=(char)0xbd;}
            else if(cp<32 || cp==127)(*out)[n++]=cp=='\t'?' ':'.';
            else {memcpy(*out+n,prev,s-prev);n+=unsigned(s-prev);}
        }
    }
    if(out)(*out)[n]=0;
    if(s<end && *s=='\r')++s;
    if(s<end && *s=='\n')++s;
    return unsigned(s-buf);
}
} // namespace viewerfont
