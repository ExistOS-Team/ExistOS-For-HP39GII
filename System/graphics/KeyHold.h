#pragma once
#include <stdint.h>
#include "keyboard_gii39.h"
#include "sys_llapi.h"

// Loader supplies only physical edges and a current down bitmap. One local
// gesture owns all repeats; no synthetic FIFO backlog or catch-up bursts.
namespace key_hold {
constexpr uint32_t None=~0u, Delay=260u, Fine=75u, Fast=45u, AccelAt=700u;
inline bool arrow(unsigned k) { return k==KEY_LEFT||k==KEY_RIGHT||k==KEY_UP||k==KEY_DOWN; }
inline bool vertical(unsigned k) {return k==KEY_UP||k==KEY_DOWN;}
// A single short navigation key may keep an existing wrapping contract.
// Once held, stop at the absolute list/page edge instead of scrolling a circle.
inline bool listEdge(unsigned i,unsigned n,unsigned per,unsigned k) {
    if(!n||!per)return true;
    return (k==KEY_UP&&i==0)||(k==KEY_DOWN&&i+1>=n)||
        ((k==KEY_LEFT||k==KEY_SUBTRACTION)&&i/per==0)||
        ((k==KEY_RIGHT||k==KEY_PLUS)&&i/per==(n-1)/per);
}
struct Hold {
    uint32_t key=None, next=0, start=0;
    bool shifted=false;
    void clear() {key=None;}
    void release(unsigned k) {if(k==key||(shifted&&k==KEY_SHIFT))clear();}
    void arm(unsigned k,bool sh=false) {
        key=k; shifted=sh; start=ll_get_time_ms(); next=start+Delay;
        // A latched modifier is one action, not an invitation to execute a
        // different unshifted action at the first repeat.
        if(sh&&!ll_vm_is_key_down(KEY_SHIFT))clear();
    }
    unsigned poll(bool browse=false) {
        if(key==None)return None;
        if(!ll_vm_is_key_down(key)||(shifted&&!ll_vm_is_key_down(KEY_SHIFT))) {clear();return None;}
        uint32_t now=ll_get_time_ms();
        if(int32_t(now-next)<0)return None;
        next=now+(browse&&uint32_t(now-start)>=AccelAt ? Fast : Fine);
        return key;
    }
};
} // namespace key_hold
