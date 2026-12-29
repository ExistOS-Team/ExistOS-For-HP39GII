#pragma once
#include <stdint.h>
#include <string.h>
#include "applications/user/KeyChars.h"

namespace filefind {
// The viewer and the finder are exclusive. The caller supplies the
// inactive 64-byte name buffer. This view never retains a directory
// pointer, exposes display escapes as a path, or mutates any directory.
class Search {
    char *raw;
    unsigned char *p;
    enum { Flag, Numbers, Filter, Length, Cursor, CountLo, CountHi, Saved, Text=9, Matches=32 };
    static unsigned lower(unsigned c){return c>='A' && c<='Z'?c+('a'-'A'):c;}
    static bool py(const char *name) {
        const size_t n=strlen(name);
        return n>=3 && name[n-3]=='.' && lower((unsigned char)name[n-2])=='p'
            && lower((unsigned char)name[n-1])=='y';
    }
    void setCount(unsigned n) {p[CountLo]=uint8_t(n);p[CountHi]=uint8_t(n>>8);}
    void setSaved(unsigned n) {p[Saved]=uint8_t(n);p[Saved+1]=uint8_t(n>>8);}
    char letter(unsigned k) const {
        if(k==KEY_DOT) return '.';
        if(k==KEY_NEGATIVE) return '_';
        if(k==KEY_PLUS) return ' ';
        if(!numeric()){
            const char ch=mapAlphaChar(k,false);
            return ch>='a' && ch<='z'?ch:0;
        }
        if(k==KEY_SUBTRACTION) return '-';
        static constexpr unsigned char code[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
        for (unsigned i=0;i<10;++i) if(k==code[i])return char('0'+i);
        return 0;
    }
public:
    enum { Capacity=256, MaxText=21, Rows=5 };
    enum FilterType { All, Scripts, Folders };
    enum Action { Ignore, Redraw, Rebuild, Accept, Cancel };
    explicit Search(char (&buf)[64]):raw(buf),p(reinterpret_cast<unsigned char*>(buf)){
        static_assert(int(Text)+MaxText+1<=Matches && Matches+Capacity/8==64,"bounded scratch");
    }
    bool active() const {return p[Flag]==1;}
    void open(bool scripts) {
        memset(raw,0,64);
        p[Flag]=1;
        p[Filter]=scripts?Scripts:All;
    }
    void close(){p[Flag]=0;}
    bool numeric()const{return p[Numbers]!=0;}
    unsigned filter()const{return p[Filter];}
    const char *query()const{return raw+Text;}
    unsigned count()const{return p[CountLo]+unsigned(p[CountHi])*256;}
    unsigned saved()const{return p[Saved]+unsigned(p[Saved+1])*256;}
    unsigned rank()const{return p[Cursor];}
    unsigned first()const {
        const unsigned n=count(),i=rank()?rank()-1:0;
        if(n<=Rows)return 0;
        return i<n-Rows?i:n-Rows;
    }
    const char *match(const char *s) const {
        if(!s || !p[Length])return s;
        const char *q=query();
        const unsigned first=unsigned(q[0]);
        while(*s) {
            if(lower((unsigned char)*s)==first) {
                unsigned j=1;
                while(j<p[Length] && lower((unsigned char)s[j])==unsigned(q[j]))++j;
                if(j==p[Length])return s;
            }
            ++s;
        }
        return nullptr;
    }
    bool accepts(const char *name,bool directory) const {
        return name && (filter()!=Folders || directory) &&
               (filter()!=Scripts || (!directory && py(name))) && match(name);
    }
    template<class Entry>
    void index(const Entry *entries,unsigned n,unsigned anchor=0) {
        if(!entries || n>Capacity)n=0;
        memset(raw+Matches,0,Capacity/8);
        unsigned hits=0,selected=0;
        for(unsigned i=0;i<n;++i) {
            const Entry &e=entries[i];
            if(!accepts(e.name,e.is_dir))continue;
            if(i==anchor)selected=hits;
            p[Matches+i/8]|=uint8_t(1U<<(i%8));
            ++hits;
        }
        setSaved(n);setCount(hits);p[Cursor]=uint8_t(selected);
    }
    unsigned nextId(unsigned after) const {
        for (unsigned i=after+1;i<Capacity;i=(i+8U)&~7U) {
            unsigned bits=p[Matches+i/8]>>(i%8);
            if (!bits) continue;
            while (!(bits&1U)) { ++i; bits>>=1; }
            return i;
        }
        return Capacity;
    }
    // Cursor keys and forced repaints read only the 32-byte bitmap.
    unsigned id(unsigned ordinal) const {
        if(ordinal>=count())return Capacity;
        for(unsigned start=0;start<Capacity;start+=8) {
            unsigned bits=p[Matches+start/8];
            if (bits==255) {
                if (ordinal<8) return start+ordinal;
                ordinal-=8;
                continue;
            }
            for(unsigned k=0;bits;++k,bits>>=1) if(bits&1U) {
                if(!ordinal)return start+k;
                --ordinal;
            }
        }
        return Capacity;
    }
    Action press(unsigned k,bool repeated) {
        const int step=k==KEY_UP?-1:k==KEY_DOWN?1:k==KEY_LEFT?-Rows:k==KEY_RIGHT?Rows:0;
        if(step) {
            if(!count())return Ignore;
            const int i=int(rank())+step;
            const unsigned next=i<0?0U:unsigned(i)>=count()?count()-1:unsigned(i);
            if(next==rank())return Ignore;
            p[Cursor]=uint8_t(next);return Redraw;
        }
        if(repeated && k!=KEY_BACKSPACE)return Ignore;
        if(k==KEY_ON || k==KEY_F6)return Cancel;
        if(k==KEY_ENTER || k==KEY_F5)return count()?Accept:Ignore;
        if(k==KEY_F1 || k==KEY_NUM || k==KEY_ALPHA){p[Numbers]^=1;return Redraw;}
        if(k==KEY_F2 || k==KEY_PLOT || k==KEY_F3) {
            const unsigned next=k==KEY_F3?Folders:Scripts;
            p[Filter]=uint8_t(filter()==next?0:next);
            return Rebuild;
        }
        if(k==KEY_F4) {
            p[Filter]=All;p[Length]=0;p[Numbers]=0;
        } else if(k==KEY_BACKSPACE) {
            if(!p[Length])return Ignore;
            --p[Length];
        } else {
            const char ch=letter(k);
            if(!ch || p[Length]>=MaxText)return Ignore;
            raw[Text+p[Length]++]=ch;
        }
        raw[Text+p[Length]]=0;
        return Rebuild;
    }

    // Show a matching suffix even when a long common prefix would hide it.
    // Non-ASCII/control bytes get full \xHH display escapes. Never pass the
    // shortened string to FatFs; ENTER will select the existing entry by index.
    void label(const char *name,char (&out)[34])const {
        static constexpr char hex[]="0123456789ABCDEF";
        const char *at=match(name);
        if(!name || !at){out[0]=0;return;}
        size_t lead=0;
        for(const char *s=name;s<at;++s)lead+=(*s>=32 && *s<=126 && *s!='\\')?1:4;
        const char *s=lead+p[Length]>31?at:name;
        unsigned n=0;
        if(s!=name){out[n++]='.';out[n++]='.';}
        while(*s){
            const unsigned char c=static_cast<unsigned char>(*s);
            const bool simple=c>=32 && c<=126 && c!='\\';
            if(n+(simple?1U:4U)>31)break;
            if(simple)out[n++]=char(c);
            else {out[n++]='\\';out[n++]='x';out[n++]=hex[c>>4];out[n++]=hex[c&15];}
            ++s;
        }
        if(*s){out[n++]='.';out[n++]='.';}
        out[n]=0;
    }
};
}
