#include "CalcGraphNav.h"
#include "CalcToolPlot.h"
#include <cassert>
#include <cstdio>
using namespace calc_graph;
int main(){
 Stack nav;Frame f;f.page=Page::Book;f.row=5;assert(nav.enter(f,Page::Plot));f.page=Page::Plot;assert(nav.enter(f,Page::Symb));assert(nav.depth==2);assert(nav.pop(f)&&f.page==Page::Plot);assert(nav.pop(f)&&f.page==Page::Book&&f.row==5);assert(!nav.pop(f));
 f.page=Page::Calc;assert(nav.enter(f,Page::Plot));f.page=Page::Plot;assert(nav.enter(f,Page::Symb));f.page=Page::Symb;assert(nav.enter(f,Page::Num));f.page=Page::Num;assert(nav.enter(f,Page::Plot));assert(nav.depth==1);assert(nav.pop(f)&&f.page==Page::Calc);
 calc_toolplot::Snapshot p;assert(p.fitDistribution(false,0,9,2,0,2,4,6,8));double a[]={0,2,2,2,4,6,6,6,8};for(double x:a)assert(p.push(x));assert(p.finishHistogram());assert(p.count==3);assert(p.distribution.bins[0]==4&&p.distribution.bins[1]==1&&p.distribution.bins[2]==4);assert(p.missing==2);
 assert(p.fitDistribution(true,1,9,2,0,2,4,6,8));for(unsigned i=0;i<5;++i){double x,y;assert(p.locate(i,x,y)&&x==i*2);}
 assert(p.fitDistribution(false,0,4,0,0,0,0,0,0));for(int i=0;i<4;++i)assert(p.push(0));assert(p.finishHistogram()&&p.count==1&&p.distribution.bins[0]==4);
 float x[]={0,1,2,3},y[]={1,2,4,8};assert(p.fitPath(x,y,4,false));double xx,yy;assert(p.locate(3,xx,yy)&&xx==3&&yy==8);assert(!p.locate(4,xx,yy));assert(p.fitPath(y,x,4,true));assert(p.locate(2,xx,yy)&&xx==4&&yy==2);
 puts("R4 graph stack / histogram / box / RK4 sample routing: PASS");
}
