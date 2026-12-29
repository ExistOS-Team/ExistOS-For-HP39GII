#pragma once
#include <stdint.h>
// Source frames are explicit, bounded and independent of the modal union.
// A direct revisit to an earlier graph page collapses the loop instead of
// extending it. Book/History/Solver remain owned by their original tools.
namespace calc_graph {
enum class Page:uint8_t { Calc,History,Book,SolverODE,Apps,Symb,Plot,Num };
inline bool graphPage(Page p){return p==Page::Symb||p==Page::Plot||p==Page::Num;}
struct Frame {
 Page page=Page::Calc;
 uint8_t sub=0,nav=0,flags=0;
 uint16_t row=0,scroll=0,id=0,traceId=0,point=0;
 int16_t history=-1;
 int32_t tableRow=0;
 int8_t tableFn=0,tableCol=0;
 uint8_t tracePx=0,branch=0;
};
struct Stack {
 static constexpr unsigned max=6;
 Frame frames[max]{};uint8_t depth=0;bool restoring=false;
 void clear(){depth=0;restoring=false;}
 bool enter(const Frame &from,Page to,bool inspect=false){
  if(restoring||from.page==to)return true;
  // Any prior page of the same graph session is already a valid source.
  // In particular Plot→Symb→Num→Plot cannot create infinite Back cycles.
  if(graphPage(to))for(int i=int(depth)-1;i>=0;--i)if(frames[i].page==to){
   // An explicit Objects inspection (F2) promises Back to its
   // caller. Replace the earlier list frame instead of growing a
   // Plot→Objects→Plot loop or discarding the source chart.
   if(inspect)frames[i]=from;
   depth=uint8_t(i+unsigned(inspect));return true;
  }
  if(depth==max)return false;
  frames[depth++]=from;return true;
 }
 bool push(const Frame &f){if(depth==max)return false;frames[depth++]=f;return true;}
 bool pop(Frame &f){if(!depth)return false;f=frames[--depth];return true;}
};
static_assert(sizeof(Stack)<=224,"small navigation source stack");
}
