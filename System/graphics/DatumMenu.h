#pragma once
#include "DatumNavigation.h"
#include "UICore.h"

// Universal Datum R9 Menu Engine — table-driven, 0 heap, < 128 B stack.
// Supports the 3 canonical R9 layouts inside the 98px body (y=14..111):
//   - TwoCol      (2x5 = 10/page, 1-9,0 badges, center divider x=127, 18px Row 6 desc)
//   - OneCol      (1x5 =  5/page, 1-5   badges, full width 248px,     18px Row 6 desc)
//   - FullSixRow  (1x6 =  6/page or 2x6 = 12/page, y=14..109, zero Row 6 filler —
//                  strictly for non-menu / self-explanatory lists & tables!)
namespace datum {

enum class MenuLayout : uint8_t {
    TwoCol      = 0, // 2x5 (10/page) + 18px Row 6 description tray
    OneCol      = 1, // 1x5 ( 5/page) + 18px Row 6 description tray
    FullSixRow  = 2, // 1x6 ( 6/page) full 6-row utilization (no Row 6 filler)
    FullSix2Col = 3, // 2x6 (12/page) full 6-row utilization (no Row 6 filler)
};

// Exact Datum R9 Option A menu geometry constants (y=14..111 = 98px).
struct MenuMetrics {
    static constexpr int top = UI_Chrome::MenuRows::top, rowH = UI_Chrome::MenuRows::pitch;
    static constexpr int descRuleY = UI_Chrome::descriptionRule, descY = UI_Chrome::descriptionY, descH = UI_Chrome::bottom-descY;
    static constexpr int marginX = 4, col1W = 248;
    static constexpr int col2LeftX = 4, col2DivX = 127, col2RightX = 130, col2W = 121;
    static constexpr int rowAt(int r) { return top + r * rowH; }
    static constexpr unsigned colsOf(MenuLayout l) {
        return (l == MenuLayout::TwoCol || l == MenuLayout::FullSix2Col) ? 2U : 1U;
    }
    static constexpr unsigned rowsOf(MenuLayout l) {
        return (l == MenuLayout::FullSixRow || l == MenuLayout::FullSix2Col) ? 6U : 5U;
    }
    static constexpr unsigned perPage(MenuLayout l) { return colsOf(l) * rowsOf(l); }
    static constexpr bool hasDesc(MenuLayout l) {
        return l == MenuLayout::TwoCol || l == MenuLayout::OneCol;
    }
    static constexpr char digitFor(unsigned slot) {
        return slot < 9U ? char('1' + slot) : (slot == 9U ? '0' : 0);
    }
};

// Declarative static menu entry (lives in ROM .rodata.ui, 0 RAM).
struct MenuItem {
    const char *label;     // Primary option text (UI_TR / UI_UTF8_MARK)
    const char *desc;      // Row 6 1-line dynamic description (nullable when dynamic callback used)
    const char *rightHint; // Optional right-aligned badge/value/shortcut (nullable)
};

// Optional dynamic callback overrides for lists whose labels/values/descriptions are computed live.
struct MenuSource {
    const MenuItem *items = nullptr;
    unsigned count = 0;
    MenuLayout layout = MenuLayout::TwoCol;
    bool numbered = true;
    bool leftRightTogglesValue = false;
    bool allowTopTabFocus = false;
    // Optional overrides (if non-null, override static items[i]):
    void *ctx = nullptr;
    const char *(*labelFn)(void *ctx, unsigned index, char *buf, size_t cap) = nullptr;
    const char *(*rightFn)(void *ctx, unsigned index, char *buf, size_t cap) = nullptr;
    const char *(*descFn)(void *ctx, unsigned index, char *buf, size_t cap) = nullptr;
    const char *(*descRightFn)(void *ctx, unsigned index, char *buf, size_t cap) = nullptr;
    bool (*alertFn)(void *ctx, unsigned index) = nullptr;
};

enum class MenuAction : uint8_t {
    None = 0,
    Moved = 1,       // Selection moved inside current page (differential repaint OK)
    PageChanged = 2, // Page changed (full body + top-right 1/N pill repaint)
    Activated = 3,   // ENTER / F5 / direct digit 1-9,0 selected item `index`
    Cancelled = 4,   // ON / F6
    FocusTopTab = 5, // UP at row 0 of page 0 when allowTopTabFocus=true
    AdjustPrev = 6,  // LEFT on OneCol with leftRightTogglesValue=true
    AdjustNext = 7,  // RIGHT on OneCol with leftRightTogglesValue=true
};

struct MenuKeyResult {
    MenuAction action = MenuAction::None;
    unsigned index = 0;
};

struct StandardMenu {
    // Draw a single menu row cleanly in the canonical R9 16px band.
    static void drawRow(UI_Display *d, int x, int y, int w, bool selected,
                        char digit, const char *label, const char *rightHint = nullptr,
                        uint8_t basePaper = UI_COL_WHITE);

    // Draw full menu body (previous < 0) or differential move (previous >= 0 on same page).
    // When hideSelection=true (e.g. top-bar VIEWS capsule focused), hides focus rail & badges.
    static void draw(UI_Display *d, const MenuSource &src, unsigned selected,
                     int previous = -1, bool hideSelection = false);

    // Draw top-right "1/N" page pill if count > perPage(layout); returns updated maxRight.
    static int drawPagePill(UI_Display *d, const MenuSource &src, unsigned selected, int maxRight);

    // Unified key handler: arrows (smooth boundary paging), F1/F2 page wrap,
    // direct digits 1-9,0 (TwoCol) or 1-5/1-6 (OneCol/FullSixRow), ENTER/F5, ON/F6.
    static MenuKeyResult handleKey(const MenuSource &src, unsigned current, unsigned key);
};

} // namespace datum
