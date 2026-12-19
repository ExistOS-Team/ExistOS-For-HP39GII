#pragma once
#include <stdint.h>

class UI_Display;

struct CalcNaturalViewport {
    int16_t x, y;
    int16_t caret_x, caret_y;
    uint8_t caret_h;
    uint8_t paper[12];
    int16_t panel_x, panel_y, panel_w, panel_h;
    int16_t old_l, old_t, old_r, old_b;
    bool valid, simple;
    uint8_t plain_len, rich_flags, rich_split;
    char plain_text[191];
    int16_t rich_boxes[2][3]; // width, ascent, descent for each row
};

// The owner can resize the panel after the already-needed box measurement,
// but before drawing. Return the new top; the bottom is unchanged.
using CalcNaturalFit = int (*)(void *, int contentHeight);

// Draws only the requested panel. split is the byte position of a row
// separator, or -1. anchor is the other selection endpoint, or -1.
void calcNaturalRender(UI_Display *, const char *text, int cursor, int anchor,
                       int split, int vx, int vy, int vw, int vh,
                       uint8_t fg, bool caret, CalcNaturalViewport *, bool delta = false, bool strongSelection = false, CalcNaturalFit = nullptr, void *fitContext = nullptr, bool fitPlain = true);

// Only call if the panel has not been drawn over since calcNaturalRender.
void calcNaturalBlink(UI_Display *, const CalcNaturalViewport &, uint8_t fg, bool caret);

// Locate the nearest visible caret in the requested up (-1)/down (+1)
// direction using the same coordinate map as rendering. Byte offsets in
// [lo,hi] are eligible; -1 denotes the corresponding full-draft limit.
// Returns -1 if there is no distinct visible target. No view state changes.
int calcNaturalVerticalTarget(const char *text,int cursor,int split,int direction,
                              int lo=-1,int hi=-1);
