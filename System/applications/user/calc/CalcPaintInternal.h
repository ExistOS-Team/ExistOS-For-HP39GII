#pragma once
// Display and state contracts shared by the actual renderer and input router.
// Include after CalcInternal.h. Their layout math and cell cursors live only in their owning TU.
namespace calc_internal {
enum ModeRow {
    MODE_ANGLE, MODE_FORMAT, MODE_NOTATION, MODE_DIGITS, MODE_PRETTY,
    MODE_INPUT, MODE_AUTO_SOLVE, MODE_ALPHA, MODE_LANGUAGE, MODE_CONTRAST, MODE_ROWS
};
int modeGroup(int);
const char *modeGroupName(int);
const char *varKindName(unsigned);
int drawEditStatus(UI_Display *disp,const CalcState *st,int x,int end);
void drawKeymapTitle(UI_Display *d,unsigned page,bool shift=false,const CalcState *st=nullptr);
void drawCalcTabsTitle(UI_Display *d,const CalcState *st);
void drawNativeAnalysisTitle(UI_Display *d,const CalcState *st);
bool softbarHasShift(const CalcState *st);
void drawSoftkeyBar(UI_Display *disp, const CalcState *st, bool first_only = false);
bool setNaturalInputMode(CalcState *st,bool enable);
bool naturalEditingWide(const CalcState *st);
void naturalPaint(UI_Display *d, CalcState *st,bool delta,bool history=false);
void drawCalcKeys(UI_Display *d,const CalcState *st);
void drawPrettyBand(UI_Display *disp, CalcState *st, const CalcHistEntry &e, bool pan);
bool picker(const CalcState *st);
extern const uint8_t kModeGroupStart[4];
void drawCalcHistory(UI_Display *,CalcState *,bool pan_only=false,bool flip_only=false);
template<bool wrap=false> bool paintEditorDelta(UI_Display *,CalcEditor *,EditorInk &,int,bool);
static constexpr int PRETTY_X = 10, PRETTY_Y = 32, PRETTY_W = 236, PRETTY_H = 64;
}
