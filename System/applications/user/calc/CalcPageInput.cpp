#include "CalcInternal.h"
#include "CalcPaintInternal.h"
#include "CalcEditorActions.h"
#include "CalcNaturalTokens.h"
#include "CalcPageInput.h"
namespace calc_internal {
// Calc editor commands and their natural-field gestures are page-local.
// Higher priority modal, APPS/HOME, shutdown and modifier keys are already
// retired by the global dispatcher before entering this owner.
static bool autoCloseParens(CalcState *st) {
    CalcEditor &ed = st->editor;
    static_assert(sizeof(st->scratch)>=sizeof(ed.buf), "bracket depth");
    int depth = 0;
    bool quoted = false;
    for (int i=0; i<ed.len; ++i) {
        const char c = ed.buf[i];
        if (c=='"') quoted = !quoted;
        else if (quoted) {
            if (c=='\\' && i+1<ed.len) ++i;
        } else if (c=='(' || c=='[' || c=='{') {
            st->scratch[depth++] = c=='(' ? ')' : c=='[' ? ']' : '}';
        } else if (c==')' || c==']' || c=='}') {
            if (!depth || st->scratch[--depth]!=c) return true;
        }
    }
    if (quoted || !depth) return true;
    if (ed.len+depth >= (int)sizeof(ed.buf)) {
        setToast(st, UI_TR("No room to close brackets","空间不足，无法补齐括号"));
        return false;
    }
    ed.changed(ed.len);
    while (depth) {
        ed.generated.add(ed.len);
        ed.buf[ed.len++] = st->scratch[--depth];
    }
    ed.buf[ed.len] = 0;
    ed.cursor = ed.len;
    editorUpdateScroll(&ed, CALC_ED_VIS_CHARS);
    return true;
}

static void naturalSync(CalcState *st,int pos) {
    auto &e=st->editor;
    e.len=strlen(e.buf); e.cursor=pos; e.wrap=0; e.changed(0); e.generated.clear(); e.intro.clear();
    editorUpdateScroll(&e,CALC_ED_VIS_CHARS);
    resetCursorBlink(st);
    st->dirty_mask|=CALC_DIRTY_ED;
}
bool naturalInsert(CalcState *st,CalcNaturalEdit::Kind kind) {
    auto &e=st->editor;
    auto &n=*st->natural;
    if (e.wrap) {
        int a,b;
        const char *error=editorRange(&e,a,b,0);
        if (error) { setToast(st,error); return true; }
    }
    n.undo=e; n.armed=false;
    const bool ans=!e.len && st->engine.hasAnswer() &&
        (kind==CalcNaturalEdit::Kind::Square || kind==CalcNaturalEdit::Kind::Power);
    if (ans) editorSetText(&e,"ans",CALC_ED_VIS_CHARS);
    int pos=e.cursor;
    CalcNaturalEdit::Insertion patch{};
    if (!CalcNaturalEdit::insert(e.buf,sizeof e.buf,pos,kind,int(e.wrap)-1,&patch)) {
        e=n.undo;
        setToast(st,e.wrap ? UI_TR("Wrap: need space or a whole term","选区：请选完整项并保留空间") :
                              UI_TR("Check space or select an operand","请留出空间或选中一项"));
        return true;
    }
    naturalSync(st,pos);
    if (!ans) {
        e.intro=n.undo.intro;
        e.intro.edit(patch.b,0,patch.tail);
        e.intro.edit(patch.a,0,patch.front);
    }
    // Map each old closer by the two exact insertion spans, never by
    // matching the spelling of consecutive identical closing parentheses.
    if (!ans) for (int k=0;k<n.undo.len;k++) if (n.undo.generated.has(k))
        e.generated.add(k+(k>=patch.a ? patch.front : 0)+(k>=patch.b ? patch.tail : 0));
    for (int j=patch.b+patch.front;j<patch.b+patch.front+patch.tail;j++)
        if (editorRight(e.buf[j])) e.generated.add(j);
    if (n.undo.wrap) st->dirty_mask|=CALC_DIRTY_SOFT|CALC_DIRTY_HINT;
    n.armed=true;
    return true;
}
// Keypad-only multiplication. Do not infer it in pasted/history text or
// after a function, subscript, identifier, or quoted run.
bool naturalProductBefore(CalcEditor &e,int pos,bool allowGroup) {
    if (!pos || calcSymbolByte(e.buf[pos]) || editorInString(e.buf,pos)) return false;
    if (e.buf[pos-1]==')' && allowGroup) {
        const int open=editorPartner(&e,pos-1);
        if (open<0) return false;
        int prev=open;
        while (prev && (e.buf[prev-1]==' ' || e.buf[prev-1]=='\t')) --prev;
        return !prev || (!calcSymbolByte(e.buf[prev-1]) && e.buf[prev-1]!=')' &&
            e.buf[prev-1]!=']' && e.buf[prev-1]!='\'' && e.buf[prev-1]!='^' &&
            !(prev>1 && e.buf[prev-1]=='*' && e.buf[prev-2]=='*'));
    }
    if (e.buf[pos-1]<'0' || e.buf[pos-1]>'9') return false;
    int at=pos-1;
    while (at && ((e.buf[at-1]>='0' && e.buf[at-1]<='9') || e.buf[at-1]=='.')) --at;
    return !at || (!calcSymbolByte(e.buf[at-1]) && e.buf[at-1]!='`' &&
             e.buf[at-1]!='^' && !(at>1 && e.buf[at-1]=='*' && e.buf[at-2]=='*'));
}

void clearNaturalDelete(CalcState *st) {
    if (!st->natural || st->natural->deleteStart<0) return;
    auto &n=*st->natural;
    n.deleteStart=n.deleteEnd=-1;
    n.deleteShown=n.deleteReleased=false;
    st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_TOP;
}

static bool naturalKey(CalcState *st,uint32_t key,bool repeat) {
    auto &e=st->editor; auto &n=*st->natural;
    const bool shifted=st->shift!=0;
    int pos=e.cursor=CalcNaturalTokens::snap(e.buf,e.len,e.cursor,false);
    if (shifted && key==KEY_F4) {
        n.expanded=!n.expanded; st->dirty_mask=CALC_DIRTY_FULL; return true;
    }
    if (!shifted && (key==KEY_UP || key==KEY_DOWN)) {
        const int dir=key==KEY_UP ? -1 : 1;
        int lo,hi,initial;
        using Scope=CalcNaturalEdit::VerticalScope;
        auto scope=CalcNaturalEdit::navigationScope(e.buf,e.len,pos,dir,e.intro,lo,hi,initial);
        const char *nl=strchr(e.buf,'\n');
        if (scope!=Scope::None) {
            const int split=nl ? nl-e.buf : -1;
            const int from=pos;
            const auto visibleTarget=[&]() {
                return initial>=lo && initial<=hi ? initial : calcNaturalVerticalTarget(e.buf,from,split,dir,lo,hi);
            };
            pos=visibleTarget();
            if (pos<0 && scope==Scope::InnerEdge) {
                // An inner call can parse at a depth where the view
                // intentionally shows raw text, so it cannot own focus.
                scope=CalcNaturalEdit::navigationScope(e.buf,e.len,from,dir,e.intro,lo,hi,initial,false);
                if (scope!=Scope::None) pos=visibleTarget();
            }
            if (pos<0 && scope==Scope::Field) return true; // keep focus inside this structure
        } else pos=CalcNaturalEdit::move(e.buf,pos,dir);
        if (pos<0) {
            if (!nl) return false;
            const int at=nl-e.buf;
            if (key==KEY_UP && e.cursor>at) pos=e.cursor-at-1 < at ? e.cursor-at-1 : at;
            else if (key==KEY_DOWN && e.cursor<=at) pos=at+1+e.cursor<e.len ? at+1+e.cursor:e.len;
            else return false;
        }
    } else if (!shifted && (key==KEY_LEFT || key==KEY_RIGHT)) {
        const int dir=key==KEY_LEFT ? -1 : 1;
        const bool boundary=dir>0 ? e.buf[pos]==',' || e.buf[pos]==')' :
            pos && (e.buf[pos]==',' || e.buf[pos-1]==',' || e.buf[pos-1]==')' || e.buf[pos-1]=='(');
        const int target=boundary ? editorStructureArrow(e,dir,true) : -1;
        pos=target>=0 ? target : CalcNaturalEdit::horizontal(e.buf,pos,dir,e.len);
        if (pos<0) return false;
    } else if (!shifted && key==KEY_BACKSPACE) {
        if (n.deleteStart>=0) {
            if (repeat || !n.deleteShown || !n.deleteReleased) return true;
            const int start=n.deleteStart, end=n.deleteEnd;
            clearNaturalDelete(st);
            if (pos!=end || CalcNaturalEdit::completeAtomStart(e.buf,pos,e.len)!=start) return true;
            editorErase(&e,start,end-start);
            pos=e.cursor=start;
            // A held confirmation press or an unpaired duplicate event
            // from this same FIFO drain must not eat a neighbor.
            n.deleteBlocked=true;
            e.fresh.added=FreshEdit::Held;
        } else {
            if (!pos) return true;
            const int start=CalcNaturalEdit::completeAtomStart(e.buf,pos,e.len);
            if (start>=0) {
                if (!repeat) {
                    n.deleteStart=start;n.deleteEnd=pos;
                    n.deleteShown=n.deleteReleased=false;
                    resetCursorBlink(st);
                    st->dirty_mask|=CALC_DIRTY_ED|CALC_DIRTY_TOP;
                }
                return true;
            }
            const char left=e.buf[pos-1];
            if (left=='\n' && pos<e.len) {
                setToast(st,UI_TR("Clear second row before joining","请先清空第二行"));
                return true;
            }
            // Protect only invisible 2D template scaffolding; visible
            // commas, containers, ordinary calls and unmatched brackets stay editable.
            if (CalcNaturalEdit::protectedBackspace(e.buf,pos,e.len)) return true;
            if (const int bytes=CalcNaturalTokens::before(e.buf,pos)) {
                editorErase(&e,pos-bytes,bytes);
                pos=e.cursor=pos-bytes;
            } else {
                editorBackspace(&e,CALC_ED_VIS_CHARS);
                pos=e.cursor;
            }
        }
    } else if (const char *times=[&]() -> const char* {
        if (!shifted && !st->alpha && key==KEY_LEFTBRACKET) return "*()";
        if (!shifted && !st->alpha && key==KEY_XTPHIN) return "*x";
        if (!st->alpha || shifted) {
            switch (key) {
            case KEY_SIN: return shifted ? "*asin()" : "*sin()";
            case KEY_COS: return shifted ? "*acos()" : "*cos()";
            case KEY_TAN: return shifted ? "*atan()" : "*tan()";
            case KEY_LN: return shifted ? "*exp()" : "*ln()";
            case KEY_LOG: return shifted ? "*10^()" : "*log10()";
            case KEY_X2: return shifted ? "*sqrt()" : nullptr;
            case KEY_3: return shifted ? "*pi" : nullptr;
            case KEY_2: return shifted ? "*i" : nullptr;
            }
        }
        return nullptr;
    }(); times && naturalProductBefore(e,pos,key==KEY_LEFTBRACKET && !shifted)) {
        const int len=strlen(times), back=times[len-1]==')' ? 1 : 0;
        if (!editorType(&e,times,back,CALC_ED_VIS_CHARS))
            setToast(st,UI_TR("Editor full","编辑区已满"));
        resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;return true;
    } else if ((key==KEY_ABC || key==KEY_X2 || key==KEY_XY || key==KEY_NEGATIVE ||
                (shifted && key==KEY_MULTIPLICATION && !st->alpha)) &&
               (!st->alpha || shifted) && !editorInString(e.buf,e.cursor)) {
        using K=CalcNaturalEdit::Kind;
        if (!shifted && key==KEY_ABC) return naturalInsert(st,K::Fraction);
        if (!shifted && key==KEY_X2) return naturalInsert(st,K::Square);
        if (!shifted && key==KEY_XY) return naturalInsert(st,K::Power);
        if (shifted && key==KEY_X2) return naturalInsert(st,K::Root);
        if (shifted && key==KEY_NEGATIVE) return naturalInsert(st,K::Abs);
        if (shifted && key==KEY_MULTIPLICATION) return naturalInsert(st,K::Factorial);
        return false;
    } else return false;
    e.cursor=CalcNaturalTokens::snap(e.buf,e.len,pos,key==KEY_LEFT || key==KEY_UP);
    editorUpdateScroll(&e,CALC_ED_VIS_CHARS);
    resetCursorBlink(st);st->dirty_mask|=CALC_DIRTY_ED;return true;
}
static void handleCalcKey(CalcState *st, uint32_t key,bool repeat) {
    if (st->popup != POPUP_NONE) {
        handlePopupKey(st, key);
        return;
    }

    if (st->hist_focus >= 0 && st->hist_focus < st->hist_count) {
        handleHistoryBrowseKey(st, key);
        return;
    }

    if (st->natural && naturalKey(st,key,repeat)) return;
    /* Softkeys in Calc editor mode */
    if (key == KEY_F1) {
        st->shift = 0;
        st->popup = POPUP_CAS;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F2) {
        st->shift = 0;
        st->popup = POPUP_FUNC;
        st->popup_sel = 0;
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    if (key == KEY_F3) {
        const bool search=st->shift && st->editor.cursor>0;
        st->shift = 0;
        if (search) findHistoryInput(st);
        else handleResultView(st);
        return;
    }
    if (key == KEY_F4) {
        if (st->shift != 0) {
            st->shift = 0;
            openPrettyPopup(st, st->hist_count - 1);
            return;
        }
        st->popup=POPUP_MENU;st->popup_sel=0;st->dirty_mask=CALC_DIRTY_FULL;
        return;
    }
    if(key==KEY_F5) {
        if(st->shift){st->shift=0;st->rootRequest=2;return;}
        // Up still browses cards inline. F5 owns an independent query,
        // including stored result text, and never changes the draft on open.
        openHistorySearch(st);
        return;
    }
    if (key == KEY_F6) {
        if (st->shift) {guideOpen(st);return;}
        st->shift = 0;
        enterPlotMode(st);
        return;
    }

    /* HP 39gII View Trinity (SYMB/PLOT/NUM) works even if ALPHA is active */
    if (key == KEY_SYMB) {
        if (st->shift != 0) {
            openModesPopup(st);
        } else {
            openMixed(st);
        }
        return;
    }
    if (key == KEY_PLOT) {
        enterPlotMode(st,st->shift!=0);
        return;
    }
    if (key == KEY_NUM) {
        if (st->shift != 0) {
            openNumSetupPopup(st);
        } else {
            enterTableMode(st);
        }
        return;
    }

    /* Hardware shortcut keys (when not in ALPHA letter entry) */
    if (st->alpha == 0 && st->shift == 0) {
        if (key == KEY_MATH) {
            openCatalogPopup(st);
            return;
        }
        if (key == KEY_VARS) {
            openVarsPopup(st);
            return;
        }
    }

    if (key == KEY_UP) {
        if (st->hist_count > 0) {
            st->hist_focus = st->hist_count - 1;
            st->hist_hscroll = 0;
            histEnsureVisible(st);
            st->dirty_mask = CALC_DIRTY_FULL;
        }
        return;
    }
    if (key == KEY_DOWN) {
        st->editor.cursor = st->editor.len;
        editorUpdateScroll(&st->editor, CALC_ED_VIS_CHARS);
        resetCursorBlink(st);
        st->dirty_mask |= CALC_DIRTY_ED;
        return;
    }

    if (key == KEY_ENTER && st->shift == 0) {
        const int before=st->editor.len;
        if (!before) return;
        char prepared[CALC_EXPR_MAX];
        int error;
        const char *expr=prepareMathDraft(st->editor,prepared,error,st->natural!=nullptr);
        if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error) || !autoCloseParens(st)) return;
        if (st->editor.len!=before) {
            expr=prepareMathDraft(st->editor,prepared,error,st->natural!=nullptr);
            if (showEmptyMathField(st,st->editor,CALC_ED_VIS_CHARS,error)) return;
        }
        if (st->natural) submitEquation(st);
        else startEval(st,expr,st->approx_mode,0,nullptr,nullptr,true);
        return;
    }

    int prev_shift = st->shift;
    if (handleEditorKey(st, &st->editor, CALC_ED_VIS_CHARS, key, true)) {
        resetCursorBlink(st);
        /* Partial 16-row editor redraw only! */
        st->dirty_mask |= CALC_DIRTY_ED;
        if (st->shift != prev_shift) {
            st->dirty_mask |= CALC_DIRTY_TOP;
        }
    } else if (st->shift != 0) {
        st->shift = 0;
        st->dirty_mask |= CALC_DIRTY_TOP;
    }
}


void pageInput(CalcState *st,uint32_t key,bool is_repeat){
    const bool consume_shift = st->shift != 0;
    const bool had_shift_soft = consume_shift && softbarHasShift(st);
    const bool argument=(key==KEY_UP || key==KEY_DOWN) &&
                        (st->mode==MODE_SYMB || st->editor.len);
    if (consume_shift && (key==KEY_F2 || argument) && st->popup==POPUP_NONE &&
        ((st->mode==MODE_CALC && st->hist_focus<0) || (st->mode==MODE_SYMB && st->plot_editing_fx))) {
        int width;
        CalcEditor *ed=activeEditor(st,&width);
        const int slot=(argument && key==KEY_DOWN && st->natural && ed==&st->editor)
                       ? CalcNaturalEdit::nextSlot(ed->buf,ed->cursor) : -1;
        if (slot>=0) { ed->cursor=slot; editorUpdateScroll(ed,width); }
        const bool moved=slot>=0 || (argument ? editorJumpArgument(ed,width,key==KEY_DOWN) : editorJumpPair(ed,width));
        const char *const pairMissing=UI_TR("Pair: no matching bracket","没有配对括号");
        const char *const nextMissing=UI_TR("Arg: no next argument","没有下一个参数");
        const char *const prevMissing=UI_TR("Arg: no previous argument","没有上一个参数");
        if (!moved) {
            setToast(st,!argument ? pairMissing : key==KEY_DOWN ? nextMissing : prevMissing);
        } else {
            if (st->toast_until_ms &&
                (!strcmp(st->toast_msg,pairMissing) || !strcmp(st->toast_msg,nextMissing) ||
                 !strcmp(st->toast_msg,prevMissing))) {
                st->toast_until_ms=0;
                st->dirty_mask|=CALC_DIRTY_HIST;
            }
            resetCursorBlink(st);
            st->dirty_mask|=CALC_DIRTY_ED;
        }
    } else if (st->mode == MODE_SYMB) {
        handleSymbKey(st, key);
    } else if (st->mode == MODE_TABLE) {
        handleTableKey(st, key);
    } else if (st->mode == MODE_PLOT) {
        handlePlotKey(st, key, is_repeat);
    } else {
        handleCalcKey(st,key,is_repeat);
    }
    // SHIFT is one-shot even if the popup ignores this key. Otherwise
    // pressing ON to dismiss the popup can unexpectedly power off.
    if (consume_shift) {
        st->shift = 0;
        const bool hint_only = st->mode == MODE_CALC && !st->popup && st->hist_focus < 0;
        st->dirty_mask |= hint_only ? CALC_DIRTY_HINT : CALC_DIRTY_TOP;
        if (had_shift_soft || softbarHasShift(st)) st->dirty_mask |= CALC_DIRTY_SOFT;
    }

    refreshIndicators(st, false);
}
}
