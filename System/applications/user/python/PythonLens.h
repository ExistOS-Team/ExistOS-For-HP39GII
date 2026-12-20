#pragma once
#include <stdint.h>

// Editing aid only: never used for parsing or evaluating user input.
// CPython/MicroPython string content (including f-string fields) is opaque.
// Refuse uncertain matches rather than guessing across unbalanced syntax.
namespace pyapp { namespace lens {
struct Pair {
    int at=-1, mate=-1;
    bool live() const {return mate>=0;}
};

inline int symbol(char c) {
    switch(c) {
        case '(': return 1; case ')': return 2;
        case '[': return 3; case ']': return 4;
        case '{': return 5; case '}': return 6;
        default: return 0;
    }
}
inline int focus(const char *s,int n,int pos) {
    if (!s || pos<0 || pos>n || n>1024) return -1;
    if (pos<n && symbol(s[pos])) return pos;
    return pos && symbol(s[pos-1]) ? pos-1 : -1;
}
inline Pair locate(const char *s,int n,int pos) {
    Pair out;
    const int target=focus(s,n,pos);
    if (target<0) return out;
    uint16_t stack[40];
    unsigned depth=0;
    char quote=0;
    bool triple=false;
    for (int i=0;i<n;++i) {
        const char c=s[i];
        if (quote) {
            if (c=='\\') ++i;
            else if (c==quote) {
                if (!triple) quote=0;
                else if (i+2<n && s[i+1]==quote && s[i+2]==quote) {
                    i+=2;quote=0;
                }
            } else if (c=='\n' && !triple) return out;
            continue;
        }
        if (c=='#') {
            while (i<n && s[i]!='\n') ++i;
            continue;
        }
        if (c=='\'' || c=='"') {
            quote=c;
            triple=i+2<n && s[i+1]==c && s[i+2]==c;
            if (triple) i+=2;
            continue;
        }
        const int id=symbol(c);
        if (!id) continue;
        if (id&1) {
            if (depth>=sizeof(stack)/sizeof(*stack)) return out;
            stack[depth++]=uint16_t(i);
        } else {
            if (!depth) return out;
            const int open=stack[--depth];
            if (symbol(s[open])+1!=id) return out;
            if (open==target || i==target) {
                out.at=target;
                out.mate=target==i?open:i;
                return out;
            }
        }
    }
    return out;
}

// Save only two screen cells, not rows, syntax state, or a second framebuffer.
// Positive codes distinguish visible marks from clipped/off-screen glyphs.
enum { Columns=34, Origin=38 };
inline uint16_t cell(int row,int col,int id) {
    if (row<0 || row>=10 || col<0 || col>=Columns || id<1 || id>6) return 0;
    return uint16_t(((row*Columns+col)<<3)|id);
}
inline int column(uint16_t code) {return (code>>3)%Columns;}
inline int row(uint16_t code) {return (code>>3)/Columns;}
inline char glyph(uint16_t code) {return " ()[]{} "[code&7];}

struct Sample {const char *title,*aim,*code;};
enum { Examples=5 };
inline const Sample &sample(int index) {
    static const Sample table[Examples]={
        {"Running sum","A loop with a running total",
          "n=20\ns=0\nfor k in range(1,n+1):\n    s+=k\nprint(s)\n"},
        {"Fit a line","F4 Data, then F3 for the fit",
          "x=[1,2,3,4,5,6]\ny=[3,6,7,9,11,14]\nshow_data(x,y)\nprint('F4 Data, F3 Fit')\n"},
        {"Bisection","Approximate sqrt(2) by bisection",
          "a,b=1,2\nfor k in range(24):\n    x=(a+b)/2\n    if x*x<2:\n        a=x\n    else:\n        b=x\nprint(round((a+b)/2,5))\n"},
        {"Primes to 50","Filter multiples with a small list",
          "n=50\np=[1]*(n+1)\nfor i in range(2,n+1):\n    if p[i]:\n        print(i,end=' ')\n        for j in range(i*i,n+1,i):\n            p[j]=0\n"},
        {"Sine samples","F4 Data for a scatter plot",
          "from math import sin,pi\nx=list(range(24))\ny=[sin(k*pi/12) for k in x]\nshow_data(x,y)\nprint('F4 Data: 24 points')\n"}
    };
    return table[unsigned(index)<Examples?index:0];
}
// These are UI labels only. Keeping them out of Sample::code lets both
// languages insert byte-identical Python and leaves printed output alone.
// The 0x1f label tag also works when a key name starts the Chinese hint.
inline const char *sampleTitle(int index,bool zh) {
    static const char *const labels[Examples]={
        "\x1f" "循环累加", "\x1f" "直线拟合", "\x1f" "二分法",
        "\x1f" "50 以内的质数", "\x1f" "正弦采样"
    };
    return zh ? labels[unsigned(index)<Examples?index:0] : sample(index).title;
}
inline const char *sampleAim(int index,bool zh) {
    static const char *const labels[Examples]={
        "\x1f" "用循环计算累加和", "\x1f" "F4 看数据，F3 拟合",
        "\x1f" "用二分法求 sqrt(2) 的近似值", "\x1f" "用列表筛掉倍数",
        "\x1f" "F4 数据：查看散点图"
    };
    return zh ? labels[unsigned(index)<Examples?index:0] : sample(index).aim;
}
} } // namespace pyapp::lens
