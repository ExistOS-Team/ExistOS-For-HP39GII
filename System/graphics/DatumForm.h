#pragma once
#include "DatumChrome.h"
#include "DatumMenu.h"

// Small field sheet for numeric or ASCII edits. Call once per full form frame.
namespace datum {

struct FieldSpec {
    const char *label;       // Left field caption (e.g. "Xmin", "R ohm", "H0: mu =")
    const char *value;       // Current string value (nullable -> placeholder)
    const char *placeholder; // Shown in MUTED when value is empty (nullable)
    bool editable;           // True -> draws rounded Datum inputField; false -> read-only value
    bool replaceMode;        // True -> focused field uses Replace fill (FOCUS_BG 221)
    int cursor;              // >= 0 draws 1px INK caret at char column `cursor` when focused+edit
};

struct FormView {
    static constexpr int rowH = 16;
    static constexpr int top = 14;
    static constexpr int rowAt(int r) { return top + r * rowH; }

    // Compact field rows in mixed result/input sheets. The digit, solver
    // and circuit layouts keep their original measured label/value columns.
    enum class Columns : uint8_t { Clock, Limits, E24, Circuit };
    static void workbenchField(UI_Display *,int y,Columns,uint8_t style,
                               const char *caption,const char *value,bool approximate=false);
    // Draw a complete 5- or 6-row form. Automatically utilizes all 6 rows when
    // `footerNote == nullptr`, or 5 rows + 18px Row 6 band when `footerNote != nullptr`.
    static void drawForm(UI_Display *d, const FieldSpec *fields, unsigned count,
                         unsigned focusedIndex, unsigned firstRow = 0,
                         int labelW = 76, const char *footerNote = nullptr,
                         bool footerAlert = false);
};

} // namespace datum
