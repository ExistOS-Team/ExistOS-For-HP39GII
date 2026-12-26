#include "FreeRTOS.h"
#include "SystemUI.h"
#include "DatumMenu.h"
#include "keyboard_gii39.h"

namespace datum {

static const char *resolveLabel(const MenuSource &src, unsigned i, char *buf, size_t cap) {
    if (src.labelFn) return src.labelFn(src.ctx, i, buf, cap);
    return (src.items && i < src.count) ? src.items[i].label : nullptr;
}

static const char *resolveRight(const MenuSource &src, unsigned i, char *buf, size_t cap) {
    if (src.rightFn) return src.rightFn(src.ctx, i, buf, cap);
    return (src.items && i < src.count) ? src.items[i].rightHint : nullptr;
}

static const char *resolveDesc(const MenuSource &src, unsigned i, char *buf, size_t cap) {
    if (src.descFn) return src.descFn(src.ctx, i, buf, cap);
    return (src.items && i < src.count) ? src.items[i].desc : nullptr;
}

void StandardMenu::drawRow(UI_Display *d, int x, int y, int w, bool selected,
                           char digit, const char *label, const char *rightHint,
                           uint8_t basePaper) {
    if (!d || w < 12) return;
    // Clear the full 16px cell first so old rounded highlight/rail never leaves residue.
    d->fillBand(x, y, w, MenuMetrics::rowH, basePaper);
    if (selected) {
        d->draw_round_rect(x, y + 1, w, 15, -1, UI_COL_FOCUS_BG);
        d->draw_rect(x + 1, y + 3, 2, 11, -1, UI_COL_INK);
    }
    const bool hasDigit = (digit >= '0' && digit <= '9');
    if (hasDigit) UI_Chrome::indexStyled(d, x + 5, y + 3, digit, selected);
    const int lx = x + (hasDigit ? 20 : 6);
    int rightRoom = 0;
    if (rightHint && *rightHint) {
#ifdef EXISTOS_UI_ZH
        const bool rWide = UIFontIsLabel(rightHint);
#else
        const bool rWide = false;
#endif
        const int rFace = rWide ? 12 : 8;
        int rw = d->measure_text_px(rightHint, rFace);
        const int maxR = (w - (lx - x)) / 2;
        if (rw > maxR) rw = maxR;
        if (rw > 0) {
            d->draw_text_clipped(x + w - 4 - rw, y + (rWide ? 2 : 4), rw, rFace,
                                 UI_COL_HELP, -1, rightHint);
            rightRoom = rw + 5;
        }
    }
    const int maxLabelW = (x + w - 4 - rightRoom) - lx;
    if (label && *label && maxLabelW > 4) {
        d->draw_text_clipped(lx, y + 2, maxLabelW, 12, UI_COL_INK, -1, label);
    }
}

int StandardMenu::drawPagePill(UI_Display *d, const MenuSource &src, unsigned selected, int maxRight) {
    const unsigned per = MenuMetrics::perPage(src.layout);
    if (!src.count || src.count <= per) return maxRight;
    const unsigned sel = selected < src.count ? selected : 0U;
    const unsigned pages = (src.count + per - 1U) / per;
    return UI_Chrome::pagePill(d, sel / per + 1U, pages, maxRight);
}

void StandardMenu::draw(UI_Display *d, const MenuSource &src, unsigned selected,
                        int previous, bool hideSelection) {
    if (!d) return;
    const unsigned cols = MenuMetrics::colsOf(src.layout);
    const unsigned rows = MenuMetrics::rowsOf(src.layout);
    const unsigned per = cols * rows;
    const unsigned sel = (src.count && selected < src.count) ? selected : 0U;
    const unsigned page = src.count ? (sel / per) : 0U;
    const unsigned start = page * per;
    const unsigned stop = (start + per < src.count) ? (start + per) : src.count;

    bool full = (previous < 0) || (unsigned(previous) >= src.count) ||
                (unsigned(previous) / per != page);
    if (full) {
        d->fillBand(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, UI_COL_WHITE);
        if (cols == 2U && stop > start + 1U) {
            const unsigned usedRows = (stop - start + 1U) / 2U;
            const int divBottom = MenuMetrics::top + int(usedRows) * MenuMetrics::rowH - 3;
            d->draw_vline(MenuMetrics::col2DivX, MenuMetrics::top + 2, divBottom, UI_COL_GROUP);
        }
    }

    char labelBuf[44], rightBuf[28];
    for (unsigned i = start; i < stop; ++i) {
        const bool isSel = !hideSelection && (i == sel);
        if (!full && i != sel && i != unsigned(previous)) continue;
        const unsigned local = i - start;
        const int col = int(local % cols);
        const int row = int(local / cols);
        const int x = (cols == 2U) ? (col ? MenuMetrics::col2RightX : MenuMetrics::col2LeftX)
                                   : MenuMetrics::marginX;
        const int w = (cols == 2U) ? MenuMetrics::col2W : MenuMetrics::col1W;
        const int y = MenuMetrics::rowAt(row);
        const char digit = (!hideSelection && src.numbered) ? MenuMetrics::digitFor(local) : 0;
        const char *lbl = resolveLabel(src, i, labelBuf, sizeof(labelBuf));
        const char *rhs = resolveRight(src, i, rightBuf, sizeof(rightBuf));
        drawRow(d, x, y, w, isSel, digit, lbl, rhs);
    }

    if (MenuMetrics::hasDesc(src.layout)) {
        char descBuf[64], descRightBuf[28];
        const char *desc = src.count ? resolveDesc(src, sel, descBuf, sizeof(descBuf)) : nullptr;
        const char *descR = (src.count && src.descRightFn)
                                ? src.descRightFn(src.ctx, sel, descRightBuf, sizeof(descRightBuf))
                                : nullptr;
        const bool alert = (src.count && src.alertFn) ? src.alertFn(src.ctx, sel) : false;
        UI_Chrome::descriptionBand(d, desc, descR, alert);
    }
}

static int digitKeyToSlot(unsigned key, unsigned maxSlots) {
    static constexpr uint8_t kDigits[10] = {
        KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9, KEY_0
    };
    const unsigned cap = maxSlots > 10U ? 10U : maxSlots;
    for (unsigned s = 0; s < cap; ++s) {
        if (key == kDigits[s]) return int(s);
    }
    return -1;
}

MenuKeyResult StandardMenu::handleKey(const MenuSource &src, unsigned current, unsigned key) {
    MenuKeyResult res{};
    if (!src.count) {
        if (key == KEY_ON || key == KEY_F6) res.action = MenuAction::Cancelled;
        return res;
    }
    if (current >= src.count) current = 0U;
    res.index = current;

    if (key == KEY_ON || key == KEY_F6) {
        res.action = MenuAction::Cancelled;
        return res;
    }
    if (key == KEY_ENTER || key == KEY_F5) {
        res.action = MenuAction::Activated;
        return res;
    }

    const unsigned cols = MenuMetrics::colsOf(src.layout);
    const unsigned per = MenuMetrics::perPage(src.layout);
    const unsigned pages = (src.count + per - 1U) / per;
    const unsigned pageStart = (current / per) * per;
    const unsigned pageCount = (pageStart + per < src.count) ? per : (src.count - pageStart);

    // Direct hardware digit shortcut (1-9,0 on 2x5; 1-5 on 1x5; 1-6 on 1x6).
    if (src.numbered) {
        const int slot = digitKeyToSlot(key, pageCount);
        if (slot >= 0) {
            res.index = pageStart + unsigned(slot);
            res.action = MenuAction::Activated;
            return res;
        }
    }

    // Explicit F1/F2 page navigation when multi-page.
    if (pages > 1U && (key == KEY_F1 || key == KEY_F2)) {
        const unsigned next = PageCursor::turn(current, src.count, per, key == KEY_F1 ? -1 : 1, cols);
        if (next != current) {
            res.index = next;
            res.action = MenuAction::PageChanged;
        }
        return res;
    }

    // Inline toggle Left/Right on OneCol settings lists (e.g. System Settings / Modes).
    if (cols == 1U && src.leftRightTogglesValue && (key == KEY_LEFT || key == KEY_RIGHT)) {
        res.action = (key == KEY_LEFT) ? MenuAction::AdjustPrev : MenuAction::AdjustNext;
        return res;
    }

    int dir = 0;
    if (key == KEY_UP) dir = -2;
    else if (key == KEY_DOWN) dir = 2;
    else if (key == KEY_LEFT) dir = -1;
    else if (key == KEY_RIGHT) dir = 1;
    if (!dir) return res;

    const NavResult nav = PageCursor::movePaged(current, src.count, cols, per, dir,
                                                src.leftRightTogglesValue,
                                                src.allowTopTabFocus);
    if (nav.focusTopTab) {
        res.action = MenuAction::FocusTopTab;
        return res;
    }
    if (nav.moved) {
        res.index = nav.index;
        res.action = nav.pageChanged ? MenuAction::PageChanged : MenuAction::Moved;
    }
    return res;
}

} // namespace datum
