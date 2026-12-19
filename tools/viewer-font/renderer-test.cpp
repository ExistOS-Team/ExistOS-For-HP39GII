// Verify sorted expandable storage, read-only load/close, and the complete
// 40-cell UTF-8 row contract with 4-byte scalars and invalid bytes.
#define EXISTOS_UI_ZH 1
#include "../../System/graphics/ViewerFont.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string>

const uint8_t *UIFontCoreGlyph(uint32_t) { return nullptr; }
using namespace viewerfont;
static std::array<uint8_t,Page*4> pack;
static unsigned off, reads, handles;
extern "C" FRESULT f_open(FIL *fp,const TCHAR *path,BYTE mode) {
    assert(!strcmp(path,"/DATUM12.FNT") && mode==FA_READ && !handles++);
    fp->obj.objsize=pack.size();
    off=0;
    return FR_OK;
}
extern "C" FRESULT f_close(FIL *) {
    assert(handles--==1);
    return FR_OK;
}
extern "C" FRESULT f_lseek(FIL *,FSIZE_t pos) {
    off=pos;
    return FR_OK;
}
extern "C" FRESULT f_read(FIL *,void *out,UINT wanted,UINT *got) {
    assert(handles==1);
    *got=std::min<unsigned>(wanted,pack.size()-off);
    memcpy(out,pack.data()+off,*got);
    off+=*got;
    ++reads;
    return FR_OK;
}
static void write32(unsigned where,unsigned v) {
    for(unsigned i=0;i<4;++i)pack[where+i]=v>>(8*i);
}
static void encode(std::string &s,unsigned cp) {
    s.push_back(char(0xf0 | (cp>>18)));
    s.push_back(char(0x80 | ((cp>>12)&63)));
    s.push_back(char(0x80 | ((cp>>6)&63)));
    s.push_back(char(0x80 | (cp&63)));
}
int main() {
    const unsigned base=0x10000;
    memcpy(pack.data(),"EG12",4);
    write32(4,1);write32(8,3);write32(12,Page);
    for(unsigned page=0;page<3;++page){
        const unsigned start=(page+1)*Page, first=base+page*Per;
        for(unsigned i=0;i<Per;++i){
            write32(start+i*W,first+i);
            memset(pack.data()+start+i*W+4,(first+i)&255,18);
        }
        const unsigned index=16+page*16;
        write32(index,first);write32(index+4,first+Per-1);
        write32(index+8,crc(pack.data()+start,Page));write32(index+12,Per);
    }
    write32(Page-4,crc(pack.data(),Page-4));
    std::string doc;
    for(unsigned i=0;i<131;++i)encode(doc,base+130-i);
    bool incomplete=true;
    Bank *b=open(doc.data(),doc.data()+doc.size(),incomplete);
    assert(b && b->n==131 && b->cap==256 && !incomplete && !handles && reads==3);
    for(unsigned i=0;i<131;++i){
        auto *glyph=b->get(base+i);
        assert(glyph && glyph[0]==i && glyph[17]==i);
    }
    close(b);
    for(unsigned i=131;i<257;++i)encode(doc,base+i);
    b=open(doc.data(),doc.data()+doc.size(),incomplete);
    assert(b && b->n==MaxCache && incomplete && !handles && reads==7);
    assert(b->get(base+255) && !b->get(base+256));
    close(b);
    struct Guard { char out[LineBytes]; unsigned char sentinel=91; } guard;
    assert(line(doc.data(),doc.size(),0,&guard.out)==80);
    assert(strlen(guard.out)==80 && guard.sentinel==91);
    std::string invalid(21,char(0xff));
    assert(line(invalid.data(),invalid.size(),0,&guard.out)==20);
    assert(strlen(guard.out)==60 && guard.sentinel==91);
    std::string ascii(40,'X');ascii+="\r\n";
    assert(line(ascii.data(),ascii.size(),0,&guard.out)==42);
    assert(strlen(guard.out)==40 && guard.sentinel==91);
    puts("PASS viewer extension: 131 loaded; 256 cap reported; no retained handles; 40-cell row unbroken");
}
