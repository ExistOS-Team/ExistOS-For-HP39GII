#pragma once
// Bounded pure real scientific worksheet expression. No CAS or external
// actions; one row at a time. Domain errors reject the entire transaction.
// A row missing any referenced column remains explicitly missing.
#include "CalcRealProgram.h"
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <cstdint>
namespace lab_spectrum{struct View;}
namespace lab_column {
struct Program {
 // 48 postfix ops allow at most 24 distinct literal leaves in a valid
 // binary expression. Four additional slots identify dynamic A/B/C/D.
 uint8_t code[48]{},arg[48]{};double constants[28]{};uint8_t n=0,refs=0;
 bool compile(const char *text){
    if(!text||!*text)return false;
    RpnCompiler c{};c.p=text;c.worksheet=true;c.out_op=code;c.out_arg=arg;c.out_consts=constants;
    c.max_ops=48;c.max_consts=28;n=refs=0;
    if(!c.parseAll(14))return false;
    n=uint8_t(c.len);refs=c.refs;return true;
 }
 bool eval(const double v[4],bool deg,double &out)const{
    if(!n||!v)return false;
    for(unsigned i=0;i<4;++i)if((refs&(1u<<i))&&!std::isfinite(v[i])){out=NAN;return true;}
    return checkedNativeRpn(code,arg,constants,n,0,0,deg,&out,v);
 }
};
struct State{
 char formula[96]{};double *preview=nullptr,*undo=nullptr,oldUB=NAN;
 uint16_t previewN=0,previewRev=0,missing=0,failed=0,undoN=0;
 uint8_t target=0,undoCol=0,method=0,srcX=0,srcY=1,field=0;bool overwrite=false;
 lab_spectrum::View *spectrum=nullptr;
 void discardSpectrum(){free(spectrum);spectrum=nullptr;}
 ~State(){free(preview);free(undo);free(spectrum);}
 void discardPreview(){free(preview);preview=nullptr;}
 void discardUndo(){free(undo);undo=nullptr;}
 bool append(const char *s){size_t a=strlen(formula),b=strlen(s);if(a+b>=sizeof(formula))return false;memcpy(formula+a,s,b+1);return true;}
};
}
