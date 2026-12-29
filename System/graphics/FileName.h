#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace filename {
// FAT limits the name in UTF-16 code units, not UTF-8 bytes. Retain the
// cap on the API path separately; never silently truncate or reinterpret.
constexpr size_t MaxUnits=255, MaxBytes=3*MaxUnits, MaxPath=2048;
inline unsigned decode(const char *&p) {
    if(!*p)return 0;
    const unsigned a=(unsigned char)*p++;
    if(a<128)return a;
    if(a<0xc2||a>0xf4)return 0;
    unsigned n=a<0xe0?1:a<0xf0?2:3;
    unsigned cp=a&(n==1?31:n==2?15:7);
    const unsigned min=n==1?0x80:n==2?0x800:0x10000;
    while(n--){const unsigned b=(unsigned char)*p;if((b&0xc0)!=0x80)return 0;cp=(cp<<6)|(b&63);++p;}
    return cp>=min && cp<=0x10ffff && !(cp>=0xd800&&cp<=0xdfff)?cp:0;
}
inline bool validLeaf(const char *p, const char *end=nullptr) {
    if(!p||!*p||*p==' ')return false;
    if(!end)end=p+strlen(p);
    if(end<=p || size_t(end-p)>MaxBytes || end[-1]==' ' || end[-1]=='.')return false;
    size_t units=0;
    while(p<end){
        unsigned cp=decode(p);
        if(!cp||p>end||cp<32||cp==127 || (cp<128&&strchr("\\/:*?\"<>|",cp)))return false;
        units+=cp>=0x10000?2:1;
        if(units>MaxUnits)return false;
    }
    return true;
}
inline bool validPath(const char *s) {
    if(!s||!*s||strlen(s)>=MaxPath)return false;
    if(*s=='/')++s;
    while(*s){
        const char *e=strchr(s,'/');
        if(!e)return validLeaf(s);
        if(!validLeaf(s,e))return false;
        s=e+1;
    }
    return false;
}
inline size_t previous(const char *s,size_t at) {
    if(at)while(--at && ((unsigned char)s[at]&0xc0)==0x80){}
    return at;
}
inline size_t following(const char *s,size_t at) {
    if(s[at]){++at;while(((unsigned char)s[at]&0xc0)==0x80)++at;}
    return at;
}
}
