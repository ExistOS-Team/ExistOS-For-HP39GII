#pragma once
#include "../KeyChars.h"
#include <cstring>

namespace pyapp {

// One optional RAM copy, owned by the Python foreground loop. Once Run is
// submitted it is immutable through Job::collect(). No file name or writer.
struct Scratch {
    enum { Capacity=1024, Width=39, Height=10, None=-1, Drop=-2, Clear=-3 };
    enum Action { Repaint, Row, Execute, Back };
    char text[Capacity+1];
    int len, pos, preferred=-1, top, left;
    int alpha, palette, choice, pending=None;
    int returnTop, returnError;
    unsigned returnLine;
    bool library, dirty, armed;
    const char *warn, *returnNotice;
    // Valid only between paints of the same viewport/active row.
    char oldStatus[42], oldText[Width+1];
    unsigned char oldCaret, oldArrows;

    bool load(const char *s,int bytes) {
        if (bytes<0 || bytes>Capacity || (!s && bytes)) return false;
        int n=0;
        for (int i=0;i<bytes;++i) {
            const unsigned char c=s[i];
            if (c=='\r') {
                if (i+1<bytes && s[i+1]=='\n') ++i;
                text[n++]='\n';
            } else if (c=='\n' || (c>=32 && c<=126)) text[n++]=char(c);
            else return false; // refuse non-ASCII / tabs rather than rewriting Python
        }
        text[n]=0;
        len=n;
        return true;
    }

    int start(int i) const {
        while (i>0 && text[i-1]!='\n') --i;
        return i;
    }
    int end(int i) const {
        while (i<len && text[i]!='\n') ++i;
        return i;
    }
    void locate(unsigned line) {
        int i=0;
        while (line>1 && i<len) {
            i=end(i);
            if (i<len) ++i;
            --line;
        }
        pos=i; preferred=-1;
    }
    int line() const {
        int n=0;
        for (int i=0;i<pos;++i) n+=text[i]=='\n';
        return n;
    }
    // Only one line can have a horizontal offset. Other rows always
    // show their beginning, even when editing a very long expression.
    int scroll(int row) {
        if (row<top) top=row;
        if (row>=top+Height) top=row-Height+1;
        const int col=pos-start(pos);
        if (left) {
            const int span=col+end(pos)-pos;
            if (span<=Width) left=0;
            else if (left>span-Width) left=span-Width;
        }
        if (col<left) left=col;
        if (col>left+Width) left=col-Width;
        return col;
    }

    void ask(int action) { pending=action; armed=false; }
    void clear() {
        len=pos=top=left=alpha=0;
        preferred=-1; dirty=true; text[0]=0; warn=nullptr;
    }
    bool insert(const char *s,int n,int back=0) {
        if (!s || n<0 || back<0 || back>n) return false;
        if (n>Capacity-len) { warn="Full: 1024 B. Nothing inserted."; return false; }
        memmove(text+pos+n,text+pos,len-pos+1);
        memcpy(text+pos,s,n);
        len+=n;
        pos+=n-back;
        dirty=true;
        return true;
    }
    void newline() {
        const int begin=start(pos);
        int n=0;
        while (begin+n<pos && text[begin+n]==' ') ++n;
        if (pos>begin && text[pos-1]==':') n+=4;
        if (n+1>Capacity-len) { warn="Full: cannot add indented line"; return; }
        memmove(text+pos+1+n,text+pos,len-pos+1);
        text[pos++]='\n';
        memset(text+pos,' ',n);
        len+=n+1; pos+=n; left=0; dirty=true;
    }

    struct Snippet { const char *label,*code; int back; };
    static const Snippet &snippet(int i) {
        static const Snippet items[]={
            {"print()","print()",1},{"range()","range()",1},{"for i ...","for i in range():",2},
            {"if ...","if :",1},{"else:","else:",0},{"while ...","while :",1},
            {"def f()","def f():",2},{"return","return ",0},{"input()","input()",1},
            {"len()","len()",1},{"sum()","sum()",1},{"show_data","show_data([])",2},
            {"math import","from math import *",0},{"sqrt()","sqrt()",1},{"sin()","sin()",1}
        };
        return items[i];
    }
    static char symbol(int i) {
        return "=:_'\"%[]<>#!{}\\;@~&|^/+-*(),. "[i];
    }
    Action edit(int k,bool shift,char numeric) {
        warn=nullptr;
        if (palette==3) { palette=0; return Repaint; }
        if (palette) {
            const int cols=palette==1 ? 6 : 3;
            const int delta=k==KEY_DOWN ? cols : k==KEY_UP ? -cols :
                            k==KEY_LEFT ? -1 : k==KEY_RIGHT ? 1 : 0;
            if (k==KEY_ON || k==KEY_F6) palette=0;
            else if (k==KEY_F3 || k==KEY_F4) { palette=k==KEY_F3 ? 1 : 2; choice=0; }
            else if (k==KEY_ENTER || k==KEY_F5) {
                if (palette==1) { char c=symbol(choice); insert(&c,1); }
                else {
                    const Snippet &q=snippet(choice);
                    insert(q.code,strlen(q.code),q.back);
                }
                palette=alpha=0;
            } else choice=(choice+delta+5*cols)%(5*cols);
            return Repaint;
        }
        if (k==KEY_UP || k==KEY_DOWN) {
            const int a=start(pos);
            if (shift) { pos=k==KEY_UP ? 0 : len; preferred=-1; }
            else {
                if (preferred<0) preferred=pos-a;
                int at;
                if (k==KEY_UP) {
                    if (!a) return Row;
                    at=start(a-1);
                } else {
                    at=end(pos);
                    if (at==len) return Row;
                    ++at;
                }
                const int last=end(at);
                pos=at+preferred<last ? at+preferred : last;
            }
            left=0;
            return Repaint;
        }
        preferred=-1;
        if (k==KEY_LEFT || k==KEY_RIGHT) {
            if (shift) pos=k==KEY_LEFT ? start(pos) : end(pos);
            else if (k==KEY_LEFT && pos) {
                if (text[--pos]=='\n') { left=0; return Repaint; }
            } else if (k==KEY_RIGHT && pos<len) {
                if (text[pos++]=='\n') { left=0; return Repaint; }
            }
            return Row;
        }
        if (k==KEY_ON || k==KEY_F6) return Back;
        if (k==KEY_F5) return Execute;
        if (k==KEY_F3 || k==KEY_F4 || k==KEY_VIEWS || (k==KEY_MATH && !alpha)) {
            palette=k==KEY_F3 ? 1 : k==KEY_F4 ? 2 : 3;
            choice=0;
            return Repaint;
        }
        if (k==KEY_ENTER) { newline(); return Repaint; }
        if (k==KEY_F1 || k==KEY_ALPHA) alpha=(alpha+1)%3;
        else if (k==KEY_BACKSPACE) {
            if (shift && len) { ask(Clear); return Repaint; }
            if (pos) {
                const bool joined=text[pos-1]=='\n';
                memmove(text+pos-1,text+pos,len-pos+1);
                --pos; --len; dirty=true;
                if (joined) { left=0; return Repaint; }
            }
        } else if (k==KEY_F2) insert("    ",shift ? 4 : 1);
        else if (!alpha && k==KEY_XY) insert(shift ? "^" : "**",shift ? 1 : 2);
        else if (!alpha && k==KEY_X2) insert("**2",3);
        else {
            char c=alpha ? mapAlphaChar(k,alpha==2) : k==KEY_VARS ? '=' :
                   k==KEY_ABC ? ':' : k==KEY_XTPHIN ? 'x' : numeric;
            if (c) insert(&c,1);
        }
        return Row;
    }
};
static_assert(sizeof(Scratch)<=1200,"Bound the optional RAM editor");
} // namespace pyapp
