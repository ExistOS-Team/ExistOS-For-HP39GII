#pragma once
class UI_Display;
namespace calc_internal {
struct CalcState;
struct CalcTemplateItem {
    const char *label;
    const char *text;
    int cursor_back;
};

inline constexpr int CAS_TEMPLATE_COUNT=10;
inline constexpr int FUNC_TEMPLATE_COUNT=10;
inline constexpr int MENU_ITEM_COUNT=9;
// Stable bank shared by drawing and the real ENTER path.
const CalcTemplateItem *templateBank(bool cas);
void drawCalcPopup(UI_Display *,CalcState *,bool moving=false);
} // namespace calc_internal
