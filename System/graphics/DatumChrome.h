#pragma once
#include "UICore.h"

// Shared Datum R9 chrome helpers & Option A palette roles.
// Core UI_Chrome declarations remain in UICore.h so every existing translation
// unit compiles unchanged; this header adds explicit R9 helper enums and
// convenience wrappers for new DatumMenu / DatumForm / Wave 3 callers.
namespace datum_chrome {

enum class InputStyle : uint8_t {
    Idle = 0,     // Unfocused well: ALT_ROW (238) fill, GROUP (187) rounded border
    Edit = 1,     // Focused edit:   WHITE (255) fill, MUTED (102) rounded border + 2px INK left rail
    Replace = 2   // Focused replace: FOCUS_BG (221) fill, MUTED (102) rounded border + 2px INK left rail
};

// Unified Datum R9 18px bottom description tray (y=94 rule + y=95..111 fill).
inline void descriptionBand(UI_Display *d,const char *left,const char *right=nullptr,bool alert=false) {
    UI_Chrome::descriptionBand(d,left,right,alert);
}

// Unified Datum R9 rounded input field (retiring legacy harsh black frames).
inline void inputField(UI_Display *d,int x,int y,int w,int h,InputStyle style) {
    UI_Chrome::inputField(d,x,y,w,h,uint8_t(style));
}

// Unified Datum R9 top-right page indicator pill ("1/2") placed before status cluster.
inline int pagePill(UI_Display *d,unsigned page1,unsigned totalPages,int maxRight) {
    return UI_Chrome::pagePill(d,page1,totalPages,maxRight);
}

// Unified Datum R9 top-bar segmented VIEWS capsule with explicit app identity prefix.
inline void segmentedHeader(UI_Display *d,const char *identity,const char *const *names,
                            unsigned count,unsigned active,bool focus,int maxRight) {
    UI_Chrome::segmentedHeader(d,identity,names,count,active,focus,maxRight);
}

} // namespace datum_chrome
