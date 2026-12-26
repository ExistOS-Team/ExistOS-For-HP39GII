#pragma once
#include "Transfers.h"
#include "ComplexInspect.h"

// Read only canonical numeric Cartesian forms. Never run a CAS expression,
// infer a sign from a truncated card, or alter a source variable.
namespace cpx_transfer {
struct Pair {
    plane::XY z;
    char source[64];
};
inline bool imaginaryName(const char *s){return transfer::cartesian::imaginaryName(s);}
inline bool read(const char *s,Pair &out) {
    if(!s)return false;
    while(*s==' ')++s;
    size_t len=strlen(s);while(len&&s[len-1]==' ')--len;
    if(!len||len>=sizeof(out.source))return false;
    Pair next{};
    memcpy(next.source,s,len);next.source[len]=0;
    if(!transfer::cartesian::read(next.source,next.z.x,next.z.y)||
       !plane::valid(next.z.x)||!plane::valid(next.z.y))return false;
    next.z.normalize();out=next;return true;
}
inline bool load(plane::Inspection &f,const Pair &pair) {
    f.z=pair.z;strcpy(f.original,pair.source);f.output=0;f.visible=true;f.why=plane::Why::OK;
    return true;
}
} // cpx_transfer
