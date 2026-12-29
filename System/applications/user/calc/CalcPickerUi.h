#pragma once
#include "CalcDirectoryCard.h"
namespace calc_internal {
struct CalcState;
static constexpr int CHARS_COLS=6, CHARS_ROWS=6, CHARS_COUNT=CHARS_COLS*CHARS_ROWS, UNIT_COUNT=30;
static constexpr char kPolarAngle[] = "\xe2\x88\xa1"; // Giac measured angle, U+2221
static constexpr int CATALOG_ROWS=CalcDirectoryCard::resultRows;
void movePicker(CalcState *,int next,int scroll=0);
// Return a stable ID on ENTER/F5; all other picker keys are handled locally.
int catalogKey(CalcState *,uint32_t key);
// This opaque panel alone owns title, five rows, explanation and action bar.
// The caller may append a modal overlay, which invalidates reusable ink.
void paintCatalogScreen(UI_Display *, CalcState *, uint8_t damage);
// Stable token remains in ROM after closing the sheet.
const char *paletteToken(bool unit,unsigned index);
void drawCardChars(UI_Display *,CalcState *,bool moving);
}
