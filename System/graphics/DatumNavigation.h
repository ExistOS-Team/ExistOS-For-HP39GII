#pragma once
#include <stdint.h>

namespace datum {

// Result of smooth boundary-aware navigation across paged lists/grids.
struct NavResult {
    unsigned index = 0;
    bool moved = false;
    bool pageChanged = false;
    bool focusTopTab = false;
};

// Navigation across visible grids/pages.
// - move(): backward-compatible clamped in-page move (used by HomeDeck & legacy callers).
// - movePaged(): cross a horizontal edge at the same row (nearest real row on a
//   short page), cross a vertical edge in the same column. A capsule handoff
//   is only allowed from the first page. Single-page grids wrap on their axis.
// - turn(): explicit F1/F2 page wrap keeping local column/row clamped to destination page.
struct PageCursor {
    static unsigned move(unsigned i,unsigned n,unsigned cols,int delta,unsigned per=0);
    static unsigned turn(unsigned i,unsigned n,unsigned per,int direction,unsigned cols=2);
    static NavResult movePaged(unsigned i,unsigned n,unsigned cols,unsigned per,
                               int keyDir,bool leftRightTogglesValue=false,
                               bool allowTopTabFocus=false);
};

// Root Tab state is session-only, never written into persistence records.
struct DatumTabs {
    uint8_t recent[3]{};
    bool focused=false;
    void remember(unsigned tab,unsigned pos);
    unsigned restore(unsigned tab,unsigned count) const;
    static unsigned step(unsigned tab,unsigned count,int direction);
    void clearFocus(){focused=false;}
};

} // namespace datum
