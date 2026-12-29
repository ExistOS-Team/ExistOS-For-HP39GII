#pragma once
#include <stdint.h>
#include "keyboard_gii39.h"
#include "../applications/user/workbench/GridNavigation.h"

// One published order for digit shortcuts, visual positions, directional
// focus and ENTER. Keys 1..9 keep their existing stable app indices.
namespace appsdeck {
struct Spot {uint8_t x,y,w,h;};
constexpr uint8_t keys[]={KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_0};
constexpr unsigned count=sizeof(keys)/sizeof(keys[0]), cols=5, sheet=count-1;
constexpr Spot spots[]={
    {3,16,49,40},{53,16,49,40},{103,16,49,40},{153,16,49,40},{203,16,49,40},
    {3,64,49,40},{53,64,49,40},{103,64,49,40},{153,64,49,40},{203,64,49,40}
};
static_assert(count==10 && sizeof(spots)/sizeof(spots[0])==count,"one paint spot per physical digit");
static_assert(spots[4].x+spots[4].w==252 && spots[9].y+spots[9].h==104,"native desktop common margins");
static_assert(spots[0].y+spots[0].h<spots[5].y,"row gutter");
// The launcher always consumes all of these labels together. Keep bytes
// (not just pointers) in one locale bank; do not pull in the unrelated
// Files, shell and settings string pools to paint the first desktop.
struct Lexicon {
    char tabs[6][8];
    char tiles[10][16];
    char shifts[4][14];
    char apps[8],open[8],back[8],compactRef[8],compactChance[8];
};
static constexpr Lexicon english{
    {"ExistOS","Files","Term","Sys","Set","Info"},
    {"Calc","Python","3D Plot","Data","Solver","Matrix","Systems","Chance","Reference","Sheet"},
    {"1 Python","4 Matrix","7 Lists","0 Files"},
    "Apps","Open","Back","Ref.","Chance"
};
static constexpr Lexicon chinese{
    {"ExistOS","\x1f" "文件","\x1f" "终端","\x1f" "系统","\x1f" "设置","\x1f" "关于"},
    {"\x1f" "计算","Python","\x1f" "三维绘图","\x1f" "数据","\x1f" "求解","\x1f" "矩阵",
     "\x1f" "系统电路","\x1f" "概率分布","\x1f" "工程速查","\x1f" "活页"},
    {"\x1f" "1 Python","\x1f" "4 矩阵槽","\x1f" "7 列表槽","\x1f" "0 文件"},
    "\x1f" "应用","\x1f" "打开","\x1f" "返回","\x1f" "速查","\x1f" "概率"
};
inline const Lexicon &words(bool zh){return zh?chinese:english;}
constexpr char digit(unsigned i){return i==sheet?'0':char('1'+i);}
inline unsigned indexOf(unsigned key){
    for(unsigned i=0;i<count;++i)if(keys[i]==key)return i;
    return count;
}
inline unsigned focus(unsigned i,unsigned key){
    const int d=key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-2:key==KEY_DOWN?2:0;
    return d?datum::PageCursor::movePaged(i,count,cols,count,d).index:key==KEY_HOME?0:i;
}
}
