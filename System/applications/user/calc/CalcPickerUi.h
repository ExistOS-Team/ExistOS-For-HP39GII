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
void drawCatalogQuery(UI_Display *, CalcState *);
void drawCardCatalogList(UI_Display *, CalcState *, bool moving);
// Painted inside one caller-owned LCD frame. True if softkeys also changed.
bool paintCatalogFilter(UI_Display *,CalcState *);
// Stable token remains in ROM after closing the sheet.
const char *paletteToken(bool unit,unsigned index);
void drawCardChars(UI_Display *,CalcState *,bool moving);
}
