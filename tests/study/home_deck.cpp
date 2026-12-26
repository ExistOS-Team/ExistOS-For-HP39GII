#include "HomeDeck.h"
#include <cassert>
#include <cstdio>
int main() {
 using namespace appsdeck;
 const unsigned independent[]={KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
 static_assert(count==9,"all Datum entries live on the desktop");
 for(unsigned i=0;i<count;++i){
    assert(keys[i]==independent[i]&&indexOf(independent[i])==i);
    const auto &q=spots[i];
    assert(q.x+q.w<=256 && q.y>=14 && q.y+q.h<=112);
    if(i%3) assert(spots[i-1].x+spots[i-1].w<=q.x);
    if(i>=3)assert(spots[i-3].y+spots[i-3].h<=q.y);
    // Match the physical 3x3 drawing, not the implementation's index math.
    // Left/right wrap in the same row; up/down in the same visible column.
    static const unsigned at[4][9]={{6,7,8,0,1,2,3,4,5},{3,4,5,6,7,8,0,1,2},
                                    {2,0,1,5,3,4,8,6,7},{1,2,0,4,5,3,7,8,6}};
    const unsigned dirs[]={KEY_UP,KEY_DOWN,KEY_LEFT,KEY_RIGHT};
    for(unsigned d=0;d<4;++d){
        const unsigned target=focus(i,dirs[d]);
        assert(target==at[d][i] && focus(target,dirs[d^1])==i);
        if(d<2)assert(spots[i].x==spots[target].x);
        else assert(spots[i].y==spots[target].y);
    }
    assert(focus(i,KEY_HOME)==0 && focus(i,KEY_ENTER)==i);
 }
 for(unsigned key=0;key<256;++key){
    unsigned want=count;
    for(unsigned j=0;j<count;++j)if(independent[j]==key)want=j;
    assert(indexOf(key)==want);
 }
 std::puts("PASS Datum: nine matching numeric/visual routes, 36 spatial edges, 256 scancodes.");
}
