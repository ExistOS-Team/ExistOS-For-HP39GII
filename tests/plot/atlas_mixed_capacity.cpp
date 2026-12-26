#include "CalcMixedPlot.h"
#include <cassert>
#include <initializer_list>
#include <cstdio>
using namespace calc_mixed;
static bool no(){return false;}
struct Check {
 unsigned n=0; bool cross=false;
 void line(track::Segment s){++n;if((s.x<127&&s.u>128)||(s.u<127&&s.x>128))cross=true;}
};
int main(){
 Layers m(false);
 for(auto k:{Kind::Param,Kind::Polar,Kind::Field}){assert(m.add(k,false));m.toggle(false);assert(m.at(m.selected).enabled);}
 for(unsigned j=0;j<5;++j){
   Kind k=j<2?Kind::Param:j==2?Kind::Polar:j==3?Kind::Field:Kind::Explicit;
   assert(m.add(k,false));assert(m.selected==j+3);
   m.adding=true;m.beginEdit();
   if(j==4)strcpy(m.edit.raw[0],"1/x");
   else if(j==0)strcpy(m.edit.raw[0],"2*cos(t)");
   else if(j==1)strcpy(m.edit.raw[0],"3*cos(t)");
   else if(j==2)strcpy(m.edit.raw[0],"2+cos(t)");
   else strcpy(m.edit.raw[0],"1");
   assert(m.save(false));assert(m.at(j+3).enabled);
 }
 assert(m.size==8);
 const View v{-4,4,-4,4,256,98};m.prepare(v,false,no);
 for(unsigned i=0;i<m.size;++i){auto *t=m.getTape(i,no);assert(t&&m.at(i).status==Status::Ready);Check c;assert(t->replay(c));assert(c.n);if(i==7)assert(!c.cross);printf("layer=%u type=%u segments=%u partial=%u\n",i,unsigned(m.kinds[i]),c.n,m.at(i).partial);}
 m.selected=7;m.beginEdit();strcpy(m.edit.raw[0],"(");assert(!m.save(false));m.leaveEdit();assert(!strcmp(m.at(7).draft.raw[0],"1/x"));
 m.remove(4); assert(m.size==7&&m.kinds[4]==Kind::Polar&&m.kinds[6]==Kind::Explicit);
 assert(m.add(Kind::Field,false));m.adding=true;m.beginEdit();m.leaveEdit();assert(m.size==7);
 assert(m.add(Kind::Field,false));m.adding=true;m.beginEdit();assert(m.save(false));
 m.prepare(v,true,no);assert(m.at(0).span.hi==360);assert(m.at(3).span.hi==360);
 // Admission is bound by both the 16-row scene and 16KiB including sources,
 // cached tapes and optional overlays. The exact host ABI is deliberately not
 // substituted for the separate hard ARM regressions.
 while(m.size<maxCount){const unsigned before=m.size;if(!m.add(Kind::Explicit,false)){assert(m.size==before&&!m.admit(before+1));break;}assert(m.size==before+1);}
 assert(m.size<=16&&m.size>=8);const unsigned stopped=m.size;assert(!m.add(Kind::Polar,false)&&m.size==stopped);
 m.remove(0);assert(m.add(Kind::Explicit,false)&&m.size==stopped);
 printf("PASS eight optional layers repeated types, reciprocal no crossing, invalid edit, delete/cancel/re-add, angle sync sizeof Layers=%zu Layer=%zu\n",sizeof(Layers),sizeof(Layer));
}
