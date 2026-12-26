#pragma once
#include <stdint.h>
#include "keyboard_gii39.h"
#include "../applications/user/workbench/GridNavigation.h"

// One published order for hardware digits, screen positions, focus and
// ENTER. The hardware scancodes themselves are deliberately non-contiguous.
namespace appsdeck {
struct Spot {uint8_t x,y,w,h;};
constexpr uint8_t keys[]={KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
constexpr unsigned count=sizeof(keys)/sizeof(keys[0]);
// The production grid mirrors the physical 3-by-3 numeric keypad.
constexpr Spot spots[]={
    {5,16,80,30},{88,16,80,30},{171,16,80,30},
    {5,48,80,30},{88,48,80,30},{171,48,80,30},
    {5,80,80,30},{88,80,80,30},{171,80,80,30}
};
static_assert(spots[0].x==5 && spots[2].x+spots[2].w==251 &&
              spots[6].x==5 && spots[8].x+spots[8].w==251 &&
              spots[0].y==16 && spots[6].y+spots[6].h==110,
              "Datum symmetric screen margins");
static_assert(spots[0].x+spots[0].w+3==spots[1].x &&
              spots[1].x+spots[1].w+3==spots[2].x &&
              spots[3].x+spots[3].w+3==spots[4].x &&
              spots[4].x+spots[4].w+3==spots[5].x &&
              spots[6].x+spots[6].w+3==spots[7].x &&
              spots[7].x+spots[7].w+3==spots[8].x,
              "Datum common three-pixel column gutters");
static_assert(sizeof(spots)/sizeof(spots[0])==count,"one location per key");
inline unsigned indexOf(unsigned key){
    for(unsigned i=0;i<count;++i)if(keys[i]==key)return i;
    return count;
}
inline unsigned focus(unsigned i,unsigned key){
    const int d=key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-2:key==KEY_DOWN?2:0;
    return d?datum::PageCursor::movePaged(i,count,3,count,d).index:key==KEY_HOME?0:i;
}
}
