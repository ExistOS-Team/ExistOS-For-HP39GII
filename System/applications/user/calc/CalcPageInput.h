#pragma once
// Private interface between global modal priority and one active page.
namespace calc_internal {
inline CalcEditor *activeEditor(CalcState *st, int *vis_chars_out) {
    if ((st->mode == MODE_SYMB || st->mode == MODE_PLOT) && st->plot_editing_fx) {
        if (vis_chars_out != NULL) *vis_chars_out = SYMB_VIS;
        return &st->plot_edit;
    }
    if (vis_chars_out != NULL) *vis_chars_out = CALC_ED_VIS_CHARS;
    return &st->editor;
}
void submitEquation(CalcState *st, bool raw=false, int target=-1);
void handleResultView(CalcState *st);
void openPrettyPopup(CalcState *st,int hist_idx);
void guideOpen(CalcState *st);
void findHistoryInput(CalcState *st);
void handleHistoryBrowseKey(CalcState *st,uint32_t key);
bool naturalProductBefore(CalcEditor &,int,bool);
bool naturalInsert(CalcState *,CalcNaturalEdit::Kind);
void clearNaturalDelete(CalcState *st);
void pageInput(CalcState*,uint32_t,bool);
}
