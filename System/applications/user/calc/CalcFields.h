#pragma once

#include <string.h>
#include "CalcPairs.h"

// One bounded lexical check for Calc/SYMB drafts. This is not a parser:
// it does not infer arity, execute text, or count parentheses inside quoted
// values. Giac recognizes contiguous ",]" as a trailing delimiter.
static inline int calcEmptyMathField(const char *s,int len,const EditorClosers *omit=nullptr) {
    if (!memchr(s,',',len)) return -1;
    char prev=0;
    int prevAt=-1;
    char closers[CALC_EXPR_MAX];
    int depth=0;
    for (int i=0;i<len;++i) {
        if (omit && omit->has(i)) continue;
        const char c=s[i], next=i+1<len ? s[i+1] : 0;
        if (c==' ' || c=='\t' || c=='\n' || c=='\r' || c=='\f' || c=='\v') continue;
        if (c=='/' && next=='/') {
            i+=2;
            while (i<len && s[i]!='\r' && s[i]!='\n') ++i;
            continue;
        }
        if (c=='/' && next=='*') {
            i+=2;
            while (i+1<len && !(s[i]=='*' && s[i+1]=='/')) ++i;
            ++i;
            continue;
        }
        if (c=='#' && (next=='+' || next=='-') && i+2<len && s[i+2]==next) {
            // Giac also supports comment blocks #++ ... ++# / #-- ... --#.
            int j=i+3;
            for (;j+2<len && s[j]!='*';++j) {
                if (s[j]==next && s[j+1]==next && s[j+2]=='#') break;
            }
            if (j+2<len && s[j]==next && s[j+1]==next && s[j+2]=='#') { i=j+2; continue; }
        }
        if (c=='"' || c=='`') {
            prev=c;
            prevAt=i;
            for (++i;i<len && s[i]!=c;++i) {
                if (c=='"' && s[i]=='\\' && i+1<len) ++i;
            }
            continue;
        }
        if (c==',' && (!prev || prev=='(' || prev=='[' || prev=='{' || prev==','))
            return i;
        if (prev==',' && (c==')' || c=='}' || (c==']' && i!=prevAt+1)))
            return i;
        if (const char close=editorClose(c)) closers[depth++]=close;
        else if (editorRight(c)) {
            if (depth && closers[depth-1]==c) --depth;
            else depth=0;
        }
        prev=c;
        prevAt=i;
    }
    // An unfinished function call can still be in SYMB before Giac's
    // implicit closing step. Preserve the user's draft in that case too.
    return prev==',' && depth && closers[depth-1]!=']' ? len : -1;
}
