#pragma once
#include "../../../graphics/DatumNavigation.h"
namespace deskgrid {
inline unsigned move(unsigned i,unsigned n,unsigned cols,int delta,unsigned per=0) {
    return datum::PageCursor::move(i,n,cols,delta,per);
}
inline unsigned turn(unsigned i,unsigned n,unsigned per,int direction,unsigned cols=2) {
    return datum::PageCursor::turn(i,n,per,direction,cols);
}
}
