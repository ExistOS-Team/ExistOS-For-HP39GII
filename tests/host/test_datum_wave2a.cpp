// Host unit tests for Datum R10 shared primitives:
//  - DatumNavigation::PageCursor::movePaged (2x5 & 1x5 smooth boundary paging,
//    partial final page clamping, single-page wrapping, top-tab UP handoff,
//    and Settings LEFT/RIGHT toggle preservation)
//  - DatumMenu::StandardMenu (TwoCol 1-9,0, OneCol 1-5, FullSixRow 1-6, F1/F2,
//    center vertical divider x=127, Row 6 18px description tray, 1/N page pill)
//  - DatumForm::FormView (unified rounded inputField, 5 vs 6 row
//    utilization without filler; actual field focus)
//  - UI_Chrome::segmentedHeader (Option A unfocused 204+170+y13 underline &
//    focused solid 17/255 inverted capsule + [VIEWS] keycap + identity prefix)
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include "FreeRTOS.h"
#include "SystemUI.h"

static uint8_t fb[128 * 127];
extern "C" uint8_t *SystemGetSharedUiBuffer(void) { return fb; }
bool ui_language_zh = false;

#include "UICore.h"
#include "DatumChrome.h"
#include "DatumMenu.h"
#include "DatumForm.h"
#include "DatumIcons.h"
#include "vgafont.c"

static void dummyFlush(const uint8_t *, uint32_t, uint32_t, uint32_t, uint32_t) {}

static uint8_t px(int x, int y) {
    const uint8_t b = fb[y * 128 + (x >> 1)];
    return uint8_t(((x & 1) ? (b & 0x0FU) : (b >> 4)) * 17U);
}

static void testPageCursorBoundary() {
    using datum::PageCursor;
    using datum::NavResult;

    // 2x5 multi-page (12 items: page 0 = 0..9, page 1 = 10..11)
    NavResult r = PageCursor::movePaged(0, 12, 2, 10, 2); // DOWN inside page 0
    assert(r.moved && !r.pageChanged && r.index == 2);

    r = PageCursor::movePaged(8, 12, 2, 10, 2); // DOWN from row 4 col 0 -> page 1 col 0 (item 10)
    assert(r.moved && r.pageChanged && r.index == 10);

    r = PageCursor::movePaged(9, 12, 2, 10, 2); // DOWN from row 4 col 1 -> page 1 col 1 (item 11)
    assert(r.moved && r.pageChanged && r.index == 11);

    // Partial final page with 11 items (page 1 has only item 10, col 0):
    r = PageCursor::movePaged(9, 11, 2, 10, 2); // DOWN col 1 clamps to item 10
    assert(r.moved && r.pageChanged && r.index == 10);

    r = PageCursor::movePaged(9, 12, 2, 10, 1); // RIGHT at page 0 end -> page 1 start (item 10)
    assert(r.moved && r.pageChanged && r.index == 10);

    r = PageCursor::movePaged(10, 12, 2, 10, -1); // LEFT at page 1 row 0 -> same row, opposite edge (item 1)
    assert(r.moved && r.pageChanged && r.index == 1);

    r = PageCursor::movePaged(0, 12, 2, 10, -2); // UP at page 0 row 0 -> page 1 bottom col 0 (item 10)
    assert(r.moved && r.pageChanged && r.index == 10);

    // Optional top-tab UP handoff on page 0 row 0
    r = PageCursor::movePaged(1, 12, 2, 10, -2, false, true);
    assert(r.focusTopTab && !r.moved);

    // Single-page wrap (7 items in 2x5)
    r = PageCursor::movePaged(6, 7, 2, 10, 1); // RIGHT in a one-cell final row -> remains in this row
    assert(!r.moved && !r.pageChanged && r.index == 6);
    r = PageCursor::movePaged(0, 7, 2, 10, -1); // LEFT wraps to the right edge of this row
    assert(r.moved && !r.pageChanged && r.index == 1);
    r = PageCursor::movePaged(1, 7, 2, 10, 1);
    assert(r.moved && !r.pageChanged && r.index == 0);

    // 1x5 Settings with leftRightTogglesValue=true (8 items: 5 + 3)
    r = PageCursor::movePaged(4, 8, 1, 5, 2, true); // DOWN from item 4 -> page 2 item 5
    assert(r.moved && r.pageChanged && r.index == 5);
    r = PageCursor::movePaged(5, 8, 1, 5, -2, true); // UP from item 5 -> page 1 item 4
    assert(r.moved && r.pageChanged && r.index == 4);
    r = PageCursor::movePaged(2, 8, 1, 5, 1, true); // RIGHT ignored by movePaged (caller adjusts value)
    assert(!r.moved && !r.pageChanged && r.index == 2);

    // 1x5 non-toggle menu: LEFT/RIGHT turns pages
    r = PageCursor::movePaged(2, 8, 1, 5, 1, false); // RIGHT -> page 2 item 7 (clamped from local 2 -> 5+2=7)
    assert(r.moved && r.pageChanged && r.index == 7);
    r = PageCursor::movePaged(4, 8, 1, 5, 1, false); // RIGHT from local 4 -> page 2 clamped to 7
    assert(r.moved && r.pageChanged && r.index == 7);
}

static void testStandardMenu(UI_Display &d) {
    using namespace datum;
    static const MenuItem items[12] = {
        {"One","Desc 1",nullptr},{"Two","Desc 2",nullptr},{"Three","Desc 3",nullptr},
        {"Four","Desc 4",nullptr},{"Five","Desc 5",nullptr},{"Six","Desc 6",nullptr},
        {"Seven","Desc 7",nullptr},{"Eight","Desc 8",nullptr},{"Nine","Desc 9",nullptr},
        {"Ten","Desc 10",nullptr},{"Eleven","Desc 11",nullptr},{"Twelve","Desc 12",nullptr},
    };
    MenuSource src{};
    src.items = items;
    src.count = 12;
    src.layout = MenuLayout::TwoCol;
    src.numbered = true;

    // Render TwoCol page 1 and check geometry:
    //  - Center divider x=127 at y=20..88 must be UI_COL_GROUP (187)
    //  - Separator rule y=94 must be UI_COL_BORDER (170)
    //  - Description tray y=95..111 must be UI_COL_ALT_ROW (238)
    //  - Selected badge at (9, 17) must be inverted UI_COL_INK (17)
    d.clear(UI_COL_WHITE);
    UI_Chrome::topBar(&d);
    const int afterPill = StandardMenu::drawPagePill(&d, src, 0, 193);
    assert(afterPill < 193);
    StandardMenu::draw(&d, src, 0, -1);

    assert(px(127, 20) == UI_COL_GROUP);
    assert(px(127, 88) == UI_COL_GROUP);
    for(int x=0;x<256;++x)assert(px(x,94)==UI_COL_BORDER);
    assert(px(250, 96) == UI_COL_ALT_ROW);
    assert(px(10, 18) == UI_COL_INDEX); // uniform gray chip on focused row (focus uses left rail)
    assert(px(5, 19) == UI_COL_INK);     // left focus rail on focused item 0
    assert(px(136, 18) == UI_COL_INDEX); // idle gray badge on unfocused item 1

    // Direct digit 0 activates slot 9 (10th item on page 0)
    MenuKeyResult k = StandardMenu::handleKey(src, 0, KEY_0);
    assert(k.action == MenuAction::Activated && k.index == 9);
    // Digit 0 on page 1 (only 2 items: 10, 11) must be ignored
    k = StandardMenu::handleKey(src, 10, KEY_0);
    assert(k.action == MenuAction::None);
    // F2 turns page 0 -> page 1
    k = StandardMenu::handleKey(src, 0, KEY_F2);
    assert(k.action == MenuAction::PageChanged && k.index == 10);

    // FullSixRow uses y=94..109 as Row 6 (NO permanent gray description band!)
    MenuSource full6{};
    full6.items = items;
    full6.count = 6;
    full6.layout = MenuLayout::FullSixRow;
    full6.numbered = true;
    d.clear(UI_COL_WHITE);
    StandardMenu::draw(&d, full6, 5, -1); // item 5 is on Row 5 (y=94..109)
    assert(px(5, 97) == UI_COL_INK);      // left focus rail on 6th row!
    assert(px(250, 97) == UI_COL_FOCUS_BG);
}

static void testChromeAndForms(UI_Display &d) {
    // 1. Segmented Header: Unfocused vs Focused
    const char *tabs[3] = {"Table", "Stats", "Fit"};
    d.clear(UI_COL_WHITE);
    UI_Chrome::topBar(&d);
    UI_Chrome::segmentedHeader(&d, "Data", tabs, 3, 0, false, 193);
    // Identity "Data" at x=5, split at x=5+24+3=32, first tab starts x=37, active underline at y=13
    assert(px(32, 6) == UI_COL_GROUP);
    assert(px(40, 1) == UI_COL_PILL_BG);
    assert(px(40, 13) == UI_COL_INK); // crisp y=13 active tab underline

    d.clear(UI_COL_WHITE);
    UI_Chrome::topBar(&d);
    UI_Chrome::segmentedHeader(&d, "Data", tabs, 3, 0, true, 193);
    assert(px(40, 0) == UI_COL_INK && px(40, 1) == UI_COL_WHITE); // non-inverted white-filled framed tab
    assert(px(40, 12) == UI_COL_INK && px(40, 13) == UI_COL_INK); // 2px bottom bar when VIEWS focused

    // 2. Unified InputField states (Idle vs Edit vs Replace)
    d.clear(UI_COL_WHITE);
    datum_chrome::inputField(&d, 40, 16, 120, 14, datum_chrome::InputStyle::Edit);
    assert(px(45, 16) == UI_COL_MUTED); // rounded border
    assert(px(41, 20) == UI_COL_INK);   // 2px inner left accent rail
    assert(px(80, 22) == UI_COL_WHITE); // clean white edit well

    datum_chrome::inputField(&d, 40, 34, 120, 14, datum_chrome::InputStyle::Replace);
    assert(px(80, 40) == UI_COL_FOCUS_BG); // replace wash

    datum_chrome::inputField(&d, 40, 52, 120, 14, datum_chrome::InputStyle::Idle);
    assert(px(45, 52) == UI_COL_GROUP);   // quiet idle border
    assert(px(80, 58) == UI_COL_ALT_ROW); // quiet idle well

    // 3. FormView: 6-row utilization without footer vs 5-row with footer
    datum::FieldSpec fs[6] = {
        {"A","1",nullptr,true,false,1},{"B","2",nullptr,true,false,-1},
        {"C","3",nullptr,true,false,-1},{"D","4",nullptr,true,false,-1},
        {"E","5",nullptr,true,false,-1},{"F","6",nullptr,true,false,-1},
    };
    datum::FormView::drawForm(&d, fs, 6, 5, 0, 40, nullptr);
    assert(px(51, 98) == UI_COL_INK); // 6th row focused rail rendered at y=94+1+2!

    datum::FormView::drawForm(&d, fs, 6, 0, 0, 40, "Range hint", false);
    for(int x=0;x<256;++x)assert(px(x,94)==UI_COL_BORDER); // Row 6 reserved for real hint!

    // 4. Datum Ten icons sanity: all 10 trimmed stamps fit in 24x20 box & artwork, non-empty ink
    for (unsigned i = 0; i < 10; ++i) {
        const auto &s = datum_icons::stamps[i];
        const unsigned bytes = (unsigned(s.w) * unsigned(s.h)) / 4U;
        assert(s.x + s.w <= datum_icons::width && s.y + s.h <= datum_icons::height);
        assert((s.w & 3U) == 0 && s.offset + bytes <= sizeof(datum_icons::artwork));
        int ink = 0;
        for (unsigned b = 0; b < bytes; ++b) {
            const uint8_t v = datum_icons::artwork[s.offset + b];
            for (int k = 0; k < 4; ++k) if (((v >> (6 - 2 * k)) & 3U) == 1U) ++ink;
        }
        assert(ink >= 20 && ink <= 220);
    }
}

int main() {
    UI_Display d(LCD_PIX_W, LCD_PIX_H, dummyFlush);
    testPageCursorBoundary();
    testStandardMenu(d);
    testChromeAndForms(d);
    std::puts("PASS Datum R10: PageCursor boundary paging, StandardMenu 2x5/1x5/6-row, segmentedHeader, inputField, FormView, Option A icons.");
    return 0;
}
