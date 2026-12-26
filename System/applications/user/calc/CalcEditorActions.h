#pragma once
// Editable range and key mutations. No history, graph store, filesystem or CAS ownership.
namespace calc_internal {
void editorUpdateScroll(CalcEditor *ed, int vis_chars, bool leading=false);
bool editorJumpPair(CalcEditor *ed,int width);
int editorStructureArrow(CalcEditor &ed,int dir,bool visual=false);
bool editorJumpArgument(CalcEditor *ed,int width,bool forward);
bool editorType(CalcEditor *ed,const char *text,int back,int width);
bool insertEditorResult(CalcState *st,const char *text,bool literal=false);
void editorTemplateMarks(CalcEditor *,const char *,int,int,int,bool);
void editorErase(CalcEditor *ed,int at,int count);
bool editorBackspace(CalcEditor *ed, int vis_chars);
void editorMoveCursor(CalcEditor *ed, int delta, int vis_chars);
const char *editorRange(const CalcEditor *ed,int &a,int &b,int extra);
const char *editorCopyRange(CalcEditor *ed,char *dst,size_t cap,int width);
const char *editorWrap(CalcEditor *ed,const char *prefix,int width);
static inline int editorAdjacent(const CalcEditor *ed) {
    const int p=ed->cursor;
    const char left=p ? ed->buf[p-1] : 0, right=ed->buf[p];
    return editorClose(left) ? p-1 : editorRight(right) || editorClose(right) ? p :
           editorRight(left) ? p-1 : -1;
}
int editorPartner(CalcEditor *ed,int at);
}
