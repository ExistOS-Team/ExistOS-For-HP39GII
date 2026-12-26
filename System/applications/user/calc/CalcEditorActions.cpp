#include "CalcInternal.h"
#include "CalcLinearMath.h"
#include "CalcNaturalTokens.h"
#include "CalcOptional.h"
#include "CalcConstantTokens.h"
#include "CalcEditorActions.h"

namespace calc_internal {
CALC_DRAW_FAST int editorPartner(CalcEditor *ed,int at) {
    if (ed->right_match && (at==ed->right_match || at==ed->left_match))
        return at==ed->right_match ? ed->left_match : ed->right_match;
    int other=editorMate(ed->buf,ed->len,at);
    if (other>=0) {
        ed->left_match=at<other ? at : other;
        ed->right_match=at<other ? other : at;
    }
    return other;
}

// Cursor, editable expression and range operations. No CAS or filesystem ownership.
/* ============================================================================
 * Expression Editor Helpers
 * ============================================================================ */

void editorUpdateScroll(CalcEditor *ed, int vis_chars, bool leading) {
    if (ed == NULL || vis_chars <= 1) return;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    // Even a mutation that joins text into a newly valid constant must
    // not leave the caret in its middle (e.g. deleting '+' from p+i).
    int bytes;
    const int atom=CalcLinearMath::crossing(ed->buf,ed->len,ed->cursor,&bytes);
    if (atom>=0) ed->cursor=leading ? atom : atom+bytes;
    const int start_before=ed->scroll;
    if (ed->scroll < 0) ed->scroll = 0;
    if (ed->cursor < ed->scroll) {
        ed->scroll = ed->cursor;
    } else if (ed->cursor > ed->scroll + vis_chars) {
        ed->scroll = ed->cursor - vis_chars;
    }
    // At the last column leave room for a closing-delimiter preview.
    // Show the selected delimiter itself, even at either viewport edge.
    if (ed->cursor==ed->scroll+vis_chars &&
        (editorRight(ed->buf[ed->cursor]) || editorClose(ed->buf[ed->cursor])))
        ++ed->scroll;
    if (ed->scroll && ed->cursor==ed->scroll && editorClose(ed->buf[ed->cursor-1]))
        --ed->scroll;
    int max_scroll = ed->len - vis_chars;
    if (max_scroll < 0) max_scroll = 0;
    if (ed->scroll > max_scroll) {
        ed->scroll = max_scroll;
    }
    // A caret immediately before an atomic constant should not face a
    // blank at the right edge. The seven-pixel infinity needs more than
    // one six-pixel slot; pan before painting rather than clip it.
    const int room=ed->scroll+vis_chars-ed->cursor;
    if (room<2 && ed->cursor<ed->len) {
        const auto next=CalcLinearMath::at(ed->buf,ed->cursor);
        const int slots=CalcLinearMath::math(next) ? (next.symbol==ui_math_ink::MATH_SYM_INF ? 2 : 1) : 0;
        if (slots && slots>room && (static_cast<unsigned char>(ed->buf[ed->cursor])>=128 ||
            !CalcLinearMath::literalAt(ed->buf,ed->cursor)))
            ed->scroll+=slots-room;
    }
    if (ed->scroll!=start_before || ed->changed_from!=255) {
        const int start=CalcLinearMath::crossing(ed->buf,ed->len,ed->scroll,&bytes);
        if (start>=0)
            ed->scroll=ed->cursor<=start+vis_chars ? start : start+bytes;
    }
}

// Preserve the editable inside edge: (|abc) <-> (abc|). An empty pair
// exits to the right. Never consume a generated closer just by navigating.
bool editorJumpPair(CalcEditor *ed,int width) {
    ed->fresh.added=0;
    int at=editorAdjacent(ed);
    if (at<0) at=editorEnclosing(ed->buf,ed->cursor);
    if (at<0 || editorPartner(ed,at)<0) return false;
    const int l=ed->left_match, r=ed->right_match;
    ed->cursor=at==l ? r : l+1;
    if (r==l+1 && at==l) ++ed->cursor;
    if (r-l<width) {
        if (ed->scroll>l) ed->scroll=l;
        if (ed->scroll+width<=r) ed->scroll=r-width+1;
    } else {
        // Include a few surrounding characters when both ends cannot fit.
        ed->scroll=at==l ? r-width+4 : l-3;
    }
    editorUpdateScroll(ed,width);
    return true;
}

// Leave a missing field in the draft instead of sending a parser error
// to history or replacing a plotted formula. Syntax and arity still belong
// to Giac; this is only a caret hint for visible, empty comma fields.
bool showEmptyMathField(CalcState *st,CalcEditor &ed,int width,int at) {
    if (at<0) return false;
    ed.cursor=at;
    ed.fresh.added=0;
    editorUpdateScroll(&ed,width);
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
    setToast(st,UI_TR("Fill the empty field","请先填此处"));
    return true;
}

// Compile exactly the typed arguments. The in-editor template isn't mutated
// on CAS error or cancel, and the raw source is still what Copy returns.
__attribute__((noinline)) const char *prepareMathDraft(
        const CalcEditor &ed,char *out,int &error,bool natural) {
    EditorClosers omit;
    const bool changed=calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit);
    const auto *skip=changed ? &omit : nullptr;
    error=natural ? CalcNaturalEdit::firstRequired(ed.buf,skip) : -1;
    if (error<0) error=calcEmptyMathField(ed.buf,ed.len,skip);
    if (!changed) return ed.buf;
    calcCopyWithoutOptional(ed.buf,ed.len,omit,out);
    return out;
}

// The linear buffer owns every byte. Both editor renderings share
// operator-boundary navigation; an ordinary character still moves once.
__attribute__((noinline)) int editorStructureArrow(CalcEditor &ed,int dir,bool visual) {
    const int cursor=ed.cursor;
    if (dir>0 ? ed.buf[cursor]!=',' && !(visual && ed.buf[cursor]==')') : !cursor || (ed.buf[cursor-1]!=')' &&
        !(visual && (ed.buf[cursor]==',' || ed.buf[cursor-1]==',' || ed.buf[cursor-1]=='(')))) return -1;
    if (CalcLinearMath::literalAt(ed.buf,dir>0 || ed.buf[cursor]==',' ? cursor : cursor-1)) return -1;
    const int target=CalcNaturalEdit::operatorBoundary(ed.buf,ed.len,cursor,dir,visual,&ed.generated,visual ? &ed.intro : nullptr);
    if (target>=0 || dir<0 || !ed.generated.has(cursor)) return target;
    // A non-structural template such as round may have optional trailing
    // scaffolding; only skip a tail provably created by that template.
    EditorClosers omit;
    if (!calcOptionalMathTail(ed.buf,ed.len,ed.generated,omit) || !omit.has(cursor))
        return -1;
    int tail=cursor;
    while (tail<ed.len && omit.has(tail)) ++tail;
    return tail<ed.len && ed.buf[tail]==')' ? tail+1 : -1;
}

bool editorJumpArgument(CalcEditor *ed,int width,bool forward) {
    ed->fresh.added=0;
    int raw=editorArgument(ed->buf,ed->len,ed->cursor,
                           forward ? ArgMove::Next : ArgMove::Previous);
    if (raw<0 && forward) {
        const int exit=editorListArgumentExit(ed->buf,ed->len,ed->cursor,ed->generated);
        if (exit>=0) raw=editorArgument(ed->buf,ed->len,exit,ArgMove::Next);
    }
    if (raw<0) return false;
    const int pos=editorFieldCaret(ed->buf,raw,ed->generated);
    ed->cursor=pos;
    // Keep the end of a long argument visible even if the target is a
    // comma rather than a delimiter. Never consume a preview by moving.
    if (pos>=ed->scroll+width || pos<=ed->scroll)
        ed->scroll=pos-width+4;
    editorUpdateScroll(ed,width);
    return true;
}

void editorClear(CalcEditor *ed) {
    if (ed == NULL) return;
    ed->wrap=0;
    ed->changed(0);
    ed->generated.clear();
    ed->intro.clear();
    ed->buf[0] = '\0';
    ed->len = 0;
    ed->cursor = 0;
    ed->scroll = 0;
}

void editorSetText(CalcEditor *ed, const char *text, int vis_chars) {
    if (ed == NULL) return;
    ed->wrap=0;
    ed->changed(0);
    ed->generated.clear();
    ed->intro.clear();
    copyStrSafe(ed->buf, sizeof(ed->buf), text);
    ed->len = (int)strlen(ed->buf);
    ed->cursor = ed->len;
    ed->scroll = 0;
    editorUpdateScroll(ed, vis_chars);
}

// Coordinates are relative to the complete template even if the editor
// already contains its name prefix. The ordinary input path never enters it.
void editorTemplateMarks(CalcEditor *ed,const char *text,int at,int n,
                                       int cursor_back,bool from_template) {
    if (CalcNaturalEdit::operatorTemplate(text,n) && !editorInString(ed->buf,at))
        ed->intro.add(at);
    if (from_template) {
        unsigned optional=optionalTmplFields(text);
        for (int off=n-2;optional && off>=0 && text[off]==',';--off,--optional)
            ed->generated.add(at+off);
    }
    if (cursor_back>0 && !editorInString(ed->buf,at))
        for (int i=at+n-cursor_back;i<at+n;++i)
            if (editorRight(ed->buf[i])) ed->generated.add(i);
}

bool editorInsert(CalcEditor *ed, const char *text, int cursor_back, int vis_chars,
                         bool from_template) {
    if (!ed || !text || !*text) return false;
    ed->fresh.added=0;
    const int n=strlen(text), at=ed->cursor;
    if (n>=(int)sizeof(ed->buf)) return false;
    // Inserting a new pair or template must not remove an outer closer.
    // Only ordinary text can reclaim a generated suffix (see below).
    if (cursor_back && ed->len+n>=(int)sizeof(ed->buf)) return false;
    // When nearly full, reclaim only an untouched generated suffix. This
    // keeps all typed digits and lets ENTER report a missing closer instead
    // of submitting a shorter but apparently valid number.
    int keep=ed->len;
    while (keep+n>=(int)sizeof(ed->buf)) {
        if (keep<=at || !ed->generated.has(keep-1)) return false;
        --keep;
    }
    while (ed->len>keep) ed->generated.remove(--ed->len);
    ed->buf[ed->len]=0;
    int cursor=at;
    if (!insertCalcText(ed->buf,sizeof(ed->buf),ed->len,cursor,text,cursor_back)) return false;
    ed->cursor=cursor;
    if (at<ed->changed_from) ed->changed_from=at;
    if (ed->right_match) {
        // Plain digits or letters before the same mate cannot change
        // delimiter nesting or quoted strings. All other edits rescan.
        if (n==1 && at>ed->left_match && at<=ed->right_match && keep>ed->right_match &&
            ed->buf[at-1]!='\\' &&
            !editorClose(*text) && !editorRight(*text) && *text!='"' && *text!='\\')
            ++ed->right_match;
        else ed->right_match=0;
    }
    ed->generated.insert(at,keep,n);
    ed->intro.edit(at,0,n);
    if (from_template || cursor_back>0)
        editorTemplateMarks(ed,text,at,n,cursor_back,from_template);
    // Bare pairs keep their existing paired-deletion semantics. Never
    // infer a template from the spelling of pasted or typed text.
    if (cursor_back>0 && n>2 && ed->generated.has(at+n-1))
        ed->fresh={uint8_t(n),uint8_t(at),uint8_t(ed->scroll),0};
    editorUpdateScroll(ed,vis_chars);
    return true;
}

bool editorType(CalcEditor *ed,const char *text,int back,int width) {
    ed->fresh.added=0;
    const int at=ed->cursor;
    const char ch=text[0];
    // The common keypad path appends one literal at the end, or just
    // before the final synthesized mate. No full insert/strlen/memmove.
    if (!back && !text[1] && !editorClose(ch) && ed->len+1<(int)sizeof(ed->buf) &&
        (at==ed->len || (ed->len==at+1 && ed->generated.has(at) &&
                         !editorRight(ch) && ch!='"' && ch!='\\'))) {
        if (at!=ed->len) {
            ed->buf[at+1]=ed->buf[at];
            ed->generated.remove(at);
            ed->generated.add(at+1);
            if (at>0 && ed->right_match==at && ed->buf[at-1]!='\\') ++ed->right_match;
            else ed->right_match=0;
        }
        if (at<ed->changed_from) ed->changed_from=at;
        ed->intro.edit(at,0,1);
        ed->buf[at]=ch;
        ed->buf[++ed->len]=0;
        ed->cursor=at+1;
        editorUpdateScroll(ed,width);
        return true;
    }
    // A validated mate is necessarily outside quoted text. This also
    // reuses the highlighted pair instead of scanning a long draft twice.
    if (!text[1] && editorRight(ch) && ed->buf[at]==ch && ed->generated.has(at) && editorPartner(ed,at)>=0) {
        ed->generated.remove(at);
        if (at<ed->changed_from) ed->changed_from=at;
        ++ed->cursor;
        editorUpdateScroll(ed,width);
        return true;
    }
    if (!text[1] && editorClose(ch) && !editorInString(ed->buf,at) &&
        !editorCanWrap(ed->buf+at,ed->len-at)) {
        const char pair[]={ch,editorClose(ch),0};
        return editorInsert(ed,pair,1,width);
    }
    return editorInsert(ed,text,back,width);
}

// CopyR inserts the displayed *value*, not its ungrouped arithmetic
// spelling. CopyE, the text clipboard and an empty draft remain literal.
enum class RecallJoin { Literal, Group, NeedOperator };
static RecallJoin recalledValueJoin(const CalcEditor &ed,const char *s) {
    if (!ed.len || editorInString(ed.buf,ed.cursor)) return RecallJoin::Literal;
    int a=ed.cursor,b=a;
    while (a && ed.buf[a-1]==' ') --a;
    while (b<ed.len && ed.buf[b]==' ') ++b;
    // Preserve literal insertion for atomic results (e.g. 7 then 927).
    // A composite result must not silently turn 1/2 then 2 into 1/22.
    const auto atomByte=[](char c) {return c && (calcSymbolByte(c) || c=='.' || c=='"');};
    const bool adjacent=(a && (atomByte(ed.buf[a-1]) || editorRight(ed.buf[a-1]))) ||
                        (b<ed.len && (atomByte(ed.buf[b]) || editorClose(ed.buf[b])));
    const char *ops="+-*/^%=<>!&|";
    if (!adjacent && (!a || !strchr(ops,ed.buf[a-1])) &&
        (b==ed.len || !strchr(ops,ed.buf[b]))) return RecallJoin::Literal;
    unsigned depth=0;
    bool quoted=false;
    for (;*s;++s) {
        const char c=*s;
        if (quoted && c=='\\' && s[1]) { ++s; continue; }
        if (c=='"') { quoted=!quoted; continue; }
        if (quoted) continue;
        if (editorClose(c)) ++depth;
        else if (editorRight(c)) { if (depth) --depth; }
        else if (!depth && (strchr(ops,c) || c==',' || c==' '))
            return adjacent ? RecallJoin::NeedOperator : RecallJoin::Group;
    }
    return RecallJoin::Literal;
}

static __attribute__((noinline)) bool insertGroupedResult(CalcEditor &ed,const char *text) {
    const size_t n=strlen(text);
    char grouped[CALC_EXPR_MAX];
    // Never sacrifice either grouping parenthesis or an existing generated
    // closer to squeeze in a value: leave the entire draft as it was.
    if (ed.len+n+2>=sizeof(grouped)) return false;
    grouped[0]='('; memcpy(grouped+1,text,n); grouped[n+1]=')'; grouped[n+2]=0;
    return editorInsert(&ed,grouped,0,CALC_ED_VIS_CHARS);
}

// Natural's explicit fraction template keeps the recalled value editable
// in two dimensions. Only lift a single outer slash with unambiguous
// operands; do not reinterpret arbitrary flattened operators or strings.
static __attribute__((noinline)) bool insertNaturalRecalledFraction(CalcEditor &ed,const char *text) {
    const char *bar=nullptr, *operand=text, *p=text;
    unsigned depth=0;
    char closers[16];
    for (; *p; ++p) {
        const char c=*p;
        if (c=='"' || c=='\\' || c=='\n' || c=='\r') return false;
        if (const char closer=editorClose(c)) {
            if (depth==sizeof(closers)) return false;
            closers[depth++]=closer;
        } else if (editorRight(c)) {
            if (!depth || closers[--depth]!=c) return false;
        }
        else if (!depth && c=='/') {
            if (bar || p==operand || (p==operand+1 && (*operand=='+' || *operand=='-'))) return false;
            bar=p; operand=p+1;
        } else if (!depth && c!='.' && !(static_cast<unsigned char>(c)<128 && calcSymbolByte(c)) &&
                   !(p==operand && (c=='+' || c=='-'))) return false;
    }
    if (depth || !bar || p==operand || (p==operand+1 && (*operand=='+' || *operand=='-'))) return false;
    const size_t n=p-text, numerator=bar-text, denominator=p-bar-1;
    char out[CALC_EXPR_MAX];
    if (ed.len+n+6>=sizeof(out)) return false;
    out[0]='('; out[1]='('; memcpy(out+2,text,numerator);
    memcpy(out+2+numerator,")/(",3);
    memcpy(out+5+numerator,bar+1,denominator);
    out[n+4]=')'; out[n+5]=')'; out[n+6]=0;
    return editorInsert(&ed,out,0,CALC_ED_VIS_CHARS);
}

bool insertEditorResult(CalcState *st,const char *text,bool literal) {
    const auto join=literal ? RecallJoin::Literal : recalledValueJoin(st->editor,text);
    if (join==RecallJoin::NeedOperator) {
        setToast(st,UI_TR("Add an operator first","请先输入运算符"));
        return false;
    }
    if (!literal && st->natural && strchr(text,'/') && !editorInString(st->editor.buf,st->editor.cursor) &&
        insertNaturalRecalledFraction(st->editor,text)) return true;
    if (join==RecallJoin::Group ? insertGroupedResult(st->editor,text) :
                editorInsert(&st->editor,text,0,CALC_ED_VIS_CHARS)) return true;
    setToast(st,UI_TR("Editor full","编辑区已满"));
    return false;
}

void editorErase(CalcEditor *ed,int at,int count) {
    ed->changed(at);
    ed->generated.erase(at,ed->len,count);
    ed->intro.edit(at,count,0);
    memmove(ed->buf+at,ed->buf+at+count,ed->len-at-count+1);
    ed->len-=count;
}

bool editorBackspace(CalcEditor *ed, int vis_chars) {
    if (ed == NULL || ed->cursor <= 0 || ed->len <= 0) return false;
    const int atom=CalcLinearMath::before(ed->buf,ed->cursor);
    if (atom) {
        const int first=ed->cursor-atom;
        editorErase(ed,first,atom);
        ed->cursor=first;
        editorUpdateScroll(ed,vis_chars);
        return true;
    }
    const int at=ed->cursor-1;
    const bool pair=ed->generated.has(ed->cursor) &&
        editorClose(ed->buf[at])==ed->buf[ed->cursor] && !editorInString(ed->buf,at);
    const int count=pair ? 2 : 1;
    // Removing a nonempty opener must not let an orphaned preview
    // swallow a later close key or participate in another pair deletion.
    if (!pair && ed->generated.count && editorClose(ed->buf[at])) {
        const int mate=editorPartner(ed,at);
        if (mate>=0 && ed->generated.has(mate)) ed->generated.remove(mate);
    }
    editorErase(ed,at,count);
    ed->cursor=at;
    editorUpdateScroll(ed, vis_chars);
    return true;
}

void editorMoveCursor(CalcEditor *ed, int delta, int vis_chars) {
    if (ed == NULL) return;
    ed->fresh.added=0;
    ed->cursor += delta;
    if (ed->cursor < 0) ed->cursor = 0;
    if (ed->cursor > ed->len) ed->cursor = ed->len;
    editorUpdateScroll(ed, vis_chars, delta<0);
}

// Wrap uses an explicit, half-open selection. It may not grow the range,
// split a token or run through half a quoted string.
const char *editorRange(const CalcEditor *ed,int &a,int &b,int extra) {
    const int anchor=int(ed->wrap)-1, pos=ed->cursor;
    a=anchor<pos ? anchor : pos;
    b=anchor<pos ? pos : anchor;
    if (a<0 || a==b || b>ed->len) return UI_TR("Wrap: arrows or F5 All","选区：方向键选择或F5全选");
    if (ed->len+extra>=(int)sizeof(ed->buf)) return UI_TR("Wrap: editor full","选区：编辑区已满");
    if (editorInString(ed->buf,a) || !editorBalanced(ed->buf+a,b-a))
        return UI_TR("Wrap: select complete groups","选区：请选择完整括号组");
    if (editorCutsToken(ed->buf,a) || editorCutsToken(ed->buf,b))
        return UI_TR("Wrap: select a whole name or number","选区：请选完整名称或数字");
    return nullptr;
}

// Copy accepts any non-empty explicit selection [a, b). Unlike Wrap,
// copying never mutates the buffer, so ordinary partial names, strings
// and unbalanced fragments are allowed. Atomic constants are selected at
// whole-token edges. Never copy ownership bits.
const char *editorCopyRange(CalcEditor *ed,char *dst,size_t cap,int width) {
    const int anchor=int(ed->wrap)-1, pos=ed->cursor;
    const int a=anchor<pos ? anchor : pos;
    const int b=anchor<pos ? pos : anchor;
    if (a<0 || a==b || b>ed->len) return UI_TR("Wrap: arrows or F5 All","选区：方向键选择或F5全选");
    if (size_t(b-a)>=cap) return UI_TR("Wrap: too long to copy","选区：超过复制上限");
    memcpy(dst,ed->buf+a,b-a);
    dst[b-a]=0;
    ed->wrap=0;
    ed->cursor=b;
    editorUpdateScroll(ed,width);
    return nullptr;
}

// Both ends are explicitly placed, so the new closing delimiter is
// already confirmed. Move pending markers *inside* and *after* the range
// by different amounts. No clipboard, second draft, or partial insertion.
const char *editorWrap(CalcEditor *ed,const char *prefix,int width) {
    const int n=strlen(prefix);
    int a,b;
    if (const char *error=editorRange(ed,a,b,n+1)) return error;
    ed->changed(a);
    ed->generated.insert(b,ed->len,n+1);
    ed->generated.insert(a,b,n);
    ed->intro.edit(b,0,1);
    ed->intro.edit(a,0,n);
    memmove(ed->buf+b+n+1,ed->buf+b,ed->len-b+1);
    memmove(ed->buf+a+n,ed->buf+a,b-a);
    memcpy(ed->buf+a,prefix,n);
    ed->buf[b+n]=editorClose(prefix[n-1]);
    ed->len+=n+1;
    ed->fresh={uint8_t(n+1),uint8_t(ed->cursor),uint8_t(ed->scroll),ed->wrap};
    ed->cursor=b+n+1;
    ed->wrap=0;
    editorUpdateScroll(ed,width);
    return nullptr;
}


} // namespace calc_internal
