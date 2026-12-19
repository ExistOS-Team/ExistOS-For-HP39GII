#pragma once
#include "CalcPairs.h"

#include "CalcOptionalTemplates.h"

static inline bool optionalSpace(char c) { return c==' ' || c=='\t'; }
static inline unsigned optionalTmplFields(const char *text) {
    if (!strcmp(text,kIntTemplate) || !strcmp(text,kIntegrateTemplate)) return 2;
    if (!strcmp(text,kDiffTemplate) || !strcmp(text,kLimitTemplate) ||
        !strcmp(text,kRoundTemplate)) return 1;
    return 0;
}

// Only called on submission. Prove both template origin and exact overload
// before omitting any field. Keep all omissions in original byte coordinates
// so an independent missing slot still gets the correct caret destination.
static __attribute__((noinline)) bool calcOptionalMathTail(
        const char *s,int len,const EditorClosers &generated,EditorClosers &omit) {
    omit.clear();
    if (!generated.count || !memchr(s,',',len)) return false;
    // Deliberately do not normalize across Giac comment/backtick grammars.
    if (strstr(s,"//") || strstr(s,"/*") || strchr(s,'#') ||
        strchr(s,'`') || strchr(s,'\'')) return false;
    struct Signature { const char *name; uint8_t required, optional; };
    static constexpr Signature signatures[]={
        {"int",2,2},{"integrate",2,2},{"limit",3,1},{"diff",2,1},{"round",1,1},
    };
    const auto nameByte=[](char c) {
        return (c>='a' && c<='z') || (c>='A' && c<='Z') ||
               (c>='0' && c<='9') || c=='_' || (unsigned char)c>=128;
    };
    for (int i=0;i<len;++i) {
        if (s[i]!=',' || !generated.has(i)) continue;
        int end=i+1;
        while (end<len && optionalSpace(s[end])) ++end;
        unsigned extra=1;
        if (end<len && s[end]==',' && generated.has(end)) {
            ++extra; ++end;
            while (end<len && optionalSpace(s[end])) ++end;
        }
        if (end>=len || s[end]!=')') continue;
        const int open=editorEnclosing(s,i);
        if (open<1 || s[open]!='(' || editorMate(s,len,open)!=end) continue;
        int begin=open;
        while (begin && nameByte(s[begin-1])) --begin;
        if (begin && s[begin-1]=='.') continue;
        unsigned expect=0;
        for (const auto &sig:signatures)
            if (sig.optional==extra && int(strlen(sig.name))==open-begin &&
                !memcmp(s+begin,sig.name,open-begin)) { expect=sig.required; break; }
        if (!expect) continue;
        int field=open+1; unsigned n=1; bool quoted=false;
        bool valid=true;
        for (int j=field;j<i;++j) {
            char c=s[j];
            if (c=='"') { quoted=!quoted; continue; }
            if (quoted) { if (c=='\\') ++j; continue; }
            if (editorClose(c)) {
                const int tail=editorMate(s,len,j);
                if (tail<=j || tail>=i) { valid=false; break; }
                j=tail;
            } else if (c==',') {
                int a=field;while (a<j && optionalSpace(s[a])) ++a;
                if (a==j) { valid=false; break; }
                ++n;field=j+1;
            }
        }
        while (field<i && optionalSpace(s[field])) ++field;
        if (!valid || quoted || n!=expect || field==i) continue;
        for (;i<end;++i) omit.add(i);
    }
    return omit.count!=0;
}
static inline void calcCopyWithoutOptional(const char *s,int n,const EditorClosers &omit,char *out) {
    int p=0;
    for (int i=0;i<n;++i) if (!omit.has(i)) out[p++]=s[i];
    out[p]=0;
}
