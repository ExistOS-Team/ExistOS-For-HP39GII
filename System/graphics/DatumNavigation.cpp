#include "DatumNavigation.h"

namespace datum {

unsigned PageCursor::move(unsigned i,unsigned n,unsigned cols,int delta,unsigned per) {
    if(!n||!cols||i>=n)return 0;
    const unsigned start=per?i/per*per:0, stop=(per&&per<n-start)?start+per:n;
    const unsigned k=i-start;
    switch(delta) {
    case -1: if(k%cols)return i-1; break;
    case 1: if((k%cols)+1<cols&&i+1<stop)return i+1;break;
    default:
        if(delta==-int(cols)&&k>=cols)return i-cols;
        if(delta== int(cols)&&i+cols<stop)return i+cols;
    }
    return i;
}

// A page is a window of real items, never synthetic padded cells.
// Landing keeps the requested row when it exists, then chooses the nearest
// existing column in that row. A partial last page can always be left again.
static unsigned pageAt(unsigned page,unsigned pages,int direction){
    return direction<0?(page?page-1U:pages-1U):(page+1U<pages?page+1U:0U);
}
static unsigned land(unsigned start,unsigned count,unsigned cols,unsigned row,unsigned col){
    const unsigned last=count-1U;
    if(row>last/cols)row=last/cols;
    const unsigned at=row*cols;
    return start+at+(col<=last-at?col:last-at);
}
unsigned PageCursor::turn(unsigned i,unsigned n,unsigned per,int direction,unsigned cols) {
    if(!n||!per||!cols||i>=n)return 0;
    if(!direction)return i;
    const unsigned target=pageAt(i/per,1U+(n-1U)/per,direction)*per, local=i%per;
    return land(target,n-target<per?n-target:per,cols,local/cols,local%cols);
}

// Directions are physical, independent of grid width: -1/+1 left/right,
// -2/+2 up/down. Page edges never traverse the next row horizontally.
NavResult PageCursor::movePaged(unsigned i,unsigned n,unsigned cols,unsigned per,
                                int dir,bool adjust,bool canFocus) {
    NavResult r{};
    if(!n||!cols)return r;
    if(i>=n)i=0;
    r.index=i;
    if(!per)per=n;
    const unsigned page=i/per, local=i%per, start=i-local;
    const unsigned avail=n-start<per?n-start:per, pages=1+(n-1)/per;
    const unsigned row=local/cols,col=local%cols;
    unsigned to=page, tr=row, tc=col;
    if(dir==-2) {
        if(row) --tr;
        else if(canFocus&&!page){r.focusTopTab=true;return r;}
        else {to=pageAt(page,pages,-1);const unsigned a=n-to*per<per?n-to*per:per;
              // Last actual cell IN THIS COLUMN, not the ragged last row in a different column.
              if(col<a)tr=(a-1-col)/cols;else {tr=0;tc=a-1;}}
    } else if(dir==2) {
        if(cols<avail-local)++tr;
        else {to=pageAt(page,pages,1);tr=0;}
    } else if(dir==-1||dir==1) {
        if(cols==1 && (adjust||pages==1))return r;
        if(dir<0 && col)--tc;
        else if(dir>0 && col+1<cols && local+1<avail)++tc;
        else {to=pageAt(page,pages,dir);tc=dir<0?cols-1U:0U;}
    } else return r;
    const unsigned target=to*per;
    r.index=land(target,n-target<per?n-target:per,cols,tr,tc);
    r.moved=r.index!=i;r.pageChanged=to!=page;
    return r;
}

void DatumTabs::remember(unsigned tab,unsigned pos){if(tab<3)recent[tab]=pos<=255?uint8_t(pos):0;}
unsigned DatumTabs::restore(unsigned tab,unsigned count)const{return tab<3&&recent[tab]<count?recent[tab]:0;}
unsigned DatumTabs::step(unsigned tab,unsigned count,int direction){
    if(!count||tab>=count)return 0;
    return direction<0?(tab?tab-1:count-1):(tab+1==count?0:tab+1);
}

} // namespace datum
