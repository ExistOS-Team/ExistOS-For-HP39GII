#pragma once
#include "../KeyChars.h"
#include <cstring>
#include "PythonLens.h"
#include "graphics/DatumNavigation.h"

namespace pyapp {

// Fixed-width 6x8 status line. No printf parser or temporary heap use on
// a per-keystroke path. Always terminate even when a notice is truncated.
struct Caption {
    char text[42];
    unsigned len=0;

    void add(const char *s) {
        while (*s && len+1<sizeof(text)) text[len++]=*s++;
        text[len]=0;
    }
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    void count(unsigned n) {
        char buf[11];
        char *p=buf+sizeof(buf);
        *--p=0;
        do { *--p=char('0'+n%10u); n/=10u; } while (n);
        add(p);
    }
};

// One optional RAM copy, owned by the Python foreground loop. Once Run is
// submitted it is immutable through Job::collect(). No file name or writer.
struct Scratch {
    enum { Capacity=1024, Width=39, Height=10, None=-1, Drop=-2, Clear=-3 };
    enum Action { Repaint, Row, Execute, Back, Earlier, Later };
    char text[Capacity+1];
    uint16_t firstTint;
    int len, pos, preferred=-1, top, left;
    int alpha, palette, choice, pending=None;
    int returnTop, returnError;
    unsigned returnLine;
    bool library, dirty, armed, numbered;
    const char *warn, *returnNotice;
    // Valid after the last complete editor paint. A one-row edit leaves
    // both the prefix before the line and the suffix after it unchanged.
    // Motion to a neighbouring row leaves the whole draft unchanged.
    unsigned short oldLine, oldStart, oldTrail;
    char oldStatus[42], oldText[Width+1];
    unsigned char oldCaret, oldArrows;
    bool oldShift = false;
    uint16_t lastTint;

    void status(Caption &c,bool shift,int line,int col) const {
        if (warn) { c.add(warn); return; }
        if (shift) c.add("S ");
        c.add(alpha==1 ? "abc" : alpha==2 ? "ABC" : "123");
        c.add("   L"); c.count(line+1);
        c.add(" C"); c.count(col+1);
        c.add("   "); c.count(len);
        c.add("/1024 B");
        static_assert(Capacity==1024,"Update the draft status limit");
        if (dirty) c.add(" *");
    }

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
    int scroll(int row) { return scroll(row,start(pos),end(pos)); }
    int scroll(int row,int begin,int stop) {
        if (row<top) top=row;
        if (row>=top+Height) top=row-Height+1;
        const int col=pos-begin;
        const int visible=width();
        if (left) {
            const int span=stop-begin;
            if (span<=visible) left=0;
            else if (left>span-visible) left=span-visible;
        }
        if (col<left) left=col;
        if (col>left+visible) left=col-visible;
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
    int width() const {return numbered ? int(lens::Columns) : int(Width);}
    int lineCount() const {
        int n=1;
        for (int i=0;i<len;++i) n+=text[i]=='\n';
        return n;
    }
    int target() const {return choice<0?-choice:choice;}
    // The preview is read-only. A negative selection is not a typed number:
    // pressing a digit replaces it, including after a page move.
    Action chooseLine(int key,char number) {
        if (key==KEY_ON || key==KEY_F6 || key==KEY_NUM) {palette=0;return Repaint;}
        if (key==KEY_BACKSPACE) {
            choice=choice<0?0:choice/10;
            return Repaint;
        }
        if (number>='0' && number<='9') {
            const int next=(choice>0?choice:0)*10+number-'0';
            if (next<=9999) choice=next;
            else warn="4 digits max. BS erases one digit.";
            return Repaint;
        }
        const int n=lineCount();
        if (key==KEY_ENTER || key==KEY_F5) {
            if (target()<=0 || target()>n) {warn="No such line. BS to correct.";return Repaint;}
            locate(unsigned(target()));left=0;
            numbered=true;palette=0;return Repaint;
        }
        const int d=key==KEY_UP?-1:key==KEY_DOWN?1:key==KEY_LEFT?-Height:key==KEY_RIGHT?Height:0;
        if (d || key==KEY_F1 || key==KEY_F2) {
            const int at=key==KEY_F1?1:key==KEY_F2?n:target()+d;
            choice=-(at<1?1:at>n?n:at);
        }
        return Repaint;
    }
    Action starter(int key,char number) {
        const int d=key==KEY_UP || key==KEY_LEFT ? -1 :
                    key==KEY_RIGHT || key==KEY_DOWN ? 1 : 0;
        if (key==KEY_ON || key==KEY_F6) palette=0;
        else if (key==KEY_ENTER || key==KEY_F5) {
            if (len) {warn="Open an empty draft first";return Repaint;}
            const char *code=lens::sample(choice).code;
            if (insert(code,int(strlen(code)))) {
                palette=alpha=left=top=pos=0;numbered=true;preferred=-1;
            }
        } else if (number>='1' && number<'1'+lens::Examples) {
            choice=number-'1'; // select only: insertion still requires ENTER/F5
        } else choice=(choice+lens::Examples+d)%lens::Examples;
        return Repaint;
    }
    Action edit(int k,bool shift,char numeric) {
        warn=nullptr;
        if (palette==4) return chooseLine(k,numeric);
        if (palette==5) return starter(k,numeric);
        if (palette==3) { palette=0; return Repaint; }
        if (palette) {
            const bool sym=palette==1;
            const int cols=sym?5:2, count=sym?30:15, per=sym?30:10;
            if(!sym && numeric>='0' && numeric<='9') {
                const int at=(choice/per)*per+(numeric=='0'?9:numeric-'1');
                if(at>=count)return Repaint;
                choice=at;k=KEY_ENTER;
            }
            const int dir=k==KEY_DOWN?2:k==KEY_UP?-2:k==KEY_LEFT?-1:k==KEY_RIGHT?1:0;
            if (k==KEY_ON || k==KEY_F6) palette=0;
            else if (k==KEY_F3 || k==KEY_F4) { palette=k==KEY_F3 ? 1 : 2; choice=0; }
            else if (k==KEY_ENTER || k==KEY_F5) {
                if (palette==1) { char c=symbol(choice); insert(&c,1); }
                else {
                    const Snippet &q=snippet(choice);
                    insert(q.code,strlen(q.code),q.back);
                }
                palette=alpha=0;
            } else if(dir)choice=int(datum::PageCursor::movePaged(choice,count,cols,per,dir).index);
            return Repaint;
        }
        if (k==KEY_NUM) {
            if (shift) {palette=4;choice=-(line()+1);}
            else numbered=!numbered;
            return Repaint;
        }
        if (k==KEY_PLOT) {
            const auto pair=lens::locate(text,len,pos);
            if (!pair.live()) {warn="No clear pair by the cursor";return Row;}
            pos=pair.mate; preferred=-1; numbered=true;
            return Repaint;
        }
        if (k==KEY_F4 && shift) {
            palette=5;choice=0;return Repaint;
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
            return shift ? Repaint : k==KEY_UP ? Earlier : Later;
        }
        preferred=-1;
        if (k==KEY_LEFT || k==KEY_RIGHT) {
            if (shift) pos=k==KEY_LEFT ? start(pos) : end(pos);
            else if (k==KEY_LEFT && pos) {
                if (text[--pos]=='\n') { left=0; return Earlier; }
            } else if (k==KEY_RIGHT && pos<len) {
                if (text[pos++]=='\n') { left=0; return Later; }
            }
            return Row;
        }
        if (k==KEY_ON || k==KEY_F6) return Back;
        if (k==KEY_F5) return Execute;
        if (k==KEY_F3 || k==KEY_F4 || (k==KEY_MATH && !alpha)) {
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
