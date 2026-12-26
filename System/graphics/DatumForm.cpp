#include "FreeRTOS.h"
#include "SystemUI.h"
#include "DatumForm.h"
#include <cstring>

namespace datum {

void FormView::workbenchField(UI_Display *d,int y,Columns cols,uint8_t style,
                              const char *caption,const char *value,bool approximate) {
    static constexpr uint8_t cells[][4]={{11,98,114,132},{11,106,122,122},{13,84,104,140},{9,96,113,135}};
    const uint8_t *c=cells[unsigned(cols)];
    UI_Chrome::inputField(d,5,y,246,16,style);
    const int face=UIFontIsLabel(caption)?12:8;
    d->draw_text_clipped(c[0],UI_Chrome::baseline(y,16,face),c[1],face,UI_COL_HELP,-1,caption);
    if(approximate)d->draw_text_clipped(101,UI_Chrome::baseline(y,16,8),10,8,UI_COL_HELP,-1,"~");
    d->draw_text_clipped(c[2],UI_Chrome::baseline(y,16,12),c[3],12,UI_COL_INK,-1,value);
}
static void drawFieldRow(UI_Display *d, int y, const FieldSpec &f, bool focused,
                            int labelW) {

    if (f.label && *f.label) {
        constexpr int face = 12;
        const uint8_t lcol = focused ? UI_COL_INK : UI_COL_SECONDARY;
        d->draw_text_clipped(6, y + (face == 12 ? 2 : 4), labelW, face, lcol, -1, f.label);
    }

    const int fx = 6 + labelW + 4;
    const int fw = 251 - fx;
    if (fw < 16) return;

    const char *val = (f.value && *f.value) ? f.value : nullptr;
    const char *shown = val ? val : (f.placeholder ? f.placeholder : "");
    const uint8_t vcol = val ? UI_COL_INK : UI_COL_MUTED;
    constexpr int vface = 12;
    const int vy = y + (vface == 12 ? 2 : 4);

    if (!f.editable) {
        if (focused) UI_Chrome::rowFocus(d, fx, y + 1, fw, 14, true);
        d->draw_text_clipped(fx + 5, vy, fw - 8, vface, vcol, -1, shown);
        return;
    }

    const uint8_t style = !focused ? 0U : (f.replaceMode ? 2U : 1U);
    UI_Chrome::inputField(d, fx, y + 1, fw, 14, style);

    const int textX = fx + 6;
    const int innerW = fw - 10;
    if (innerW <= 6) return;

    // Horizontal viewport scroll so long numeric/formula edits keep caret visible.
    const int len = int(strlen(shown));
    const int cols = innerW / 6;
    int start = 0;
    const bool showCaret = focused && !f.replaceMode && f.cursor >= 0;
    const int caret = showCaret ? (f.cursor > len ? len : f.cursor) : 0;
    if (showCaret && cols > 2 && caret >= cols - 1) {
        start = caret - (cols - 2);
    }
    const char *vis = shown + start;
    if (start > 0) d->draw_char_ascii(fx + 4, y + 4, '<', 8, UI_COL_MUTED, -1);

    const int drawX = start > 0 ? (textX + 4) : textX;
    const int drawW = start > 0 ? (innerW - 4) : innerW;
    const int visCap = drawW / 6;
    const int rem = len - start;
    if (rem > visCap && visCap > 1) {
        char part[44];
        const int take = (visCap - 1) < int(sizeof(part) - 1) ? (visCap - 1) : int(sizeof(part) - 1);
        memcpy(part, vis, size_t(take));
        part[take] = '\0';
        d->draw_text_raw(drawX, vy, vface, vcol, -1, part);
        d->draw_char_ascii(fx + fw - 7, y + 4, '>', 8, UI_COL_MUTED, -1);
    } else {
        d->draw_text_clipped(drawX, vy, drawW, vface, vcol, -1, vis);
    }

    if (showCaret) {
        const int cx = drawX + (caret - start) * 6;
        if (cx >= drawX && cx <= fx + fw - 4) {
            d->draw_vline(cx, y + 3, y + 12, UI_COL_INK);
        }
    }
}

void FormView::drawForm(UI_Display *d, const FieldSpec *fields, unsigned count,
                        unsigned focusedIndex, unsigned firstRow,
                        int labelW, const char *footerNote,
                        bool footerAlert) {
    if (!d) return;
    d->fillBand(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, UI_COL_WHITE);
    const unsigned maxRows = (footerNote && *footerNote) ? 5U : 6U;
    for (unsigned r = 0; r < maxRows && firstRow + r < count; ++r) {
        const unsigned idx = firstRow + r;
        drawFieldRow(d, rowAt(int(r)), fields[idx], idx == focusedIndex, labelW);
    }
    if (footerNote && *footerNote) {
        UI_Chrome::descriptionBand(d, footerNote, nullptr, footerAlert);
    }
}

} // namespace datum
