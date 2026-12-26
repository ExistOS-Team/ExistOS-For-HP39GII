#pragma once
#include "Measures.h"
#include "../calc/CalcGrid.h"
#include "../calc/CalcStats.h"
#include "../calc/CalcDecimal.h"

// Numeric clipboard protocol shared by the table, statistics, grids and Lab.
// This code never evaluates CAS input, opens a file or touches a variable.
namespace transfer {
using Clip = char[192];

// Same numerical convention as Trace: retain the decimal marker even for
// whole values. A negative scalar must still be one operand under X^2.
inline bool literal(double x,char (&out)[32],unsigned digits=17) {
    if (!isfinite(x) || (x!=0 && fabs(x)<DBL_MIN)) return false;
    if (digits<17 && (fabs(x)>=1e307 || fabs(x)<1e-307)) digits=17;
    calc_decimal::format(out,x,digits);
    if (!strchr(out,'.') && !strchr(out,'e')) strcat(out,".0");
    return true;
}
// Giac reserves five low bits in a stored double (CalcEngine.cpp).
// A visible page near 1e14 can otherwise become six identical values
// after saving it to a list. Preserve at least six digits of separation
// or reject the entire transfer. Exact offsets (e.g. multiples of 0.5
// at 1e14) remain usable. This is not a claim of exact CAS arithmetic.
inline double packed(double x) {
    uint64_t bits;
    memcpy(&bits,&x,sizeof(x));
    bits&=~uint64_t(31);
    memcpy(&x,&bits,sizeof(x));
    return x;
}
inline bool resolved(const double *v,unsigned n) {
    for (unsigned i=1;i<n;++i) for (unsigned j=0;j<i;++j) {
        if (v[i]==v[j]) continue;
        const double span=v[i]-v[j];
        if (isfinite(span) && fabs((packed(v[i])-packed(v[j]))-span)>1e-6*fabs(span))
            return false;
    }
    return true;
}
inline bool numbers(Clip &dest,const double *v,unsigned n) {
    if (!n || n>6 || !resolved(v,n)) return false;
    Clip tmp;
    char token[32],*p=tmp;
    // 6 numbers of at most 24 bytes plus delimiters and NUL. Do not
    // publish even the first number until the final row is validated.
    if (n>1) *p++='[';
    for (unsigned i=0;i<n;++i) {
        if (!literal(v[i],token)) return false;
        if (i) *p++=',';
        const bool wrap=n==1 && *token=='-';
        if (wrap) *p++='(';
        const size_t len=strlen(token);
        memcpy(p,token,len);p+=len;
        if (wrap) *p++=')';
    }
    if (n>1) *p++=']';
    *p=0;
    memcpy(dest,tmp,size_t(p-tmp)+1);
    return true;
}
inline bool number(Clip &dest,double x) {return numbers(dest,&x,1);}
inline bool line(Clip &dest,const CalcStats &s) {
    char a[32],b[32];
    if (!s.ySlot || s.x.low==s.x.high || !literal(s.slope,a) ||
        !literal(s.intercept,b)) return false;
    // A line that is well resolved on the centered scatter plot can be
    // meaningless in expanded a*x+b form after packing a large offset.
    if (s.slope!=0 && (fabs(s.x.mean)>1e9*(s.x.high-s.x.low) ||
        fabs(s.intercept)>1e9*(s.y.high-s.y.low))) return false;
    strcpy(dest,"(");strcat(dest,a);strcat(dest,"*x");
    if (*b!='-') strcat(dest,"+");
    strcat(dest,b);strcat(dest,")");
    return true;
}

// Restrict a copied cell to one finite decimal or an exact signed integer
// fraction. No symbol, function, assignment, nested list or missing field.
inline bool integer(const char *p) {
    if (*p=='-') ++p;
    if (!*p || (*p=='0' && p[1])) return false;
    while (*p>='0' && *p<='9') ++p;
    return !*p;
}
inline bool scalar(const char *s,size_t n,char (&text)[26],double &value) {
    while (n && *s==' ') {++s;--n;}
    while (n && s[n-1]==' ') --n;
    if (n>=2 && *s=='(' && s[n-1]==')') {++s;n-=2;
        while(n&&*s==' '){++s;--n;}
        while(n&&s[n-1]==' ')--n;
    }
    if (!n || n>=sizeof(text)) return false;
    memcpy(text,s,n);text[n]=0;
    char *q=strchr(text,'/');
    if (!q) {
        const char *u=text+(*text=='-' || *text=='+');
        if (*u=='0' && u[1]>='0' && u[1]<='9') return false;
        if (char *e=strchr(text,'E')) *e='e';
        return study::parseDecimal(text,value);
    }
    *q=0;
    double a,b;
    if (!integer(text) || !integer(q+1) || q[1]=='-' ||
        !study::parseDecimal(text,a) || !study::parseDecimal(q+1,b) || !b) return false;
    *q='/';
    value=a/b;
    return isfinite(value)&&(!a||value!=0);
}

// Exact rectangular complex text also appears in matrix cells. Keep the
// spelling after a bounded numerical-literal preflight; do not round a
// fraction or evaluate a symbolic expression to decide if it can be copied.
namespace cartesian {
inline bool imaginaryName(const char *s) {
    if(!s)return false;
    const auto word=[](char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_';};
    for(const char *p=s;*p;++p)
        if(*p=='i'&&(p==s||!word(p[-1]))&&!word(p[1]))return true;
    return false;
}
inline bool scalar(const char *p,size_t n,double &x) {
    if(n&&*p=='+'){++p;--n;}
    bool negate=n>1&&p[0]=='-'&&p[1]=='(';
    if(negate){++p;--n;}
    char token[26];
    if(!transfer::scalar(p,n,token,x)||!isfinite(x))return false;
    // If a nonzero rational underflowed, do not conflate it with zero.
    if(!x)if(const char *slash=strchr(token,'/'))
        for(const char *c=token;c<slash;++c)if(*c>='1'&&*c<='9')return false;
    if(negate)x=-x;
    return true;
}
inline bool denominator(const char *p,size_t n,double &d) {
    if(!n||n>=26)return false;
    char token[26];memcpy(token,p,n);token[n]=0;
    return transfer::integer(token)&&*token!='-'&&study::parseDecimal(token,d)&&d>0;
}
inline bool div(double &x,double d) {
    const double v=x/d;if(!isfinite(v)||(x&&!v))return false;x=v;return true;
}
inline bool term(const char *p,const char *end,bool &imag,double &v) {
    const char *i=nullptr;
    for(const char *q=p;q<end;++q)if(*q=='i'){if(i)return false;i=q;}
    imag=i!=nullptr;
    if(!imag)return scalar(p,end-p,v);
    if(i==p||(i==p+1&&(*p=='+'||*p=='-')))v=i==p?1:*p=='-'?-1:1;
    else {
        if(i[-1]!='*'||!scalar(p,i-p-1,v))return false;
    }
    // Canonical pure imaginary fractions: i/3 or 7*i/3.
    if(i+1==end)return true;
    double d;
    return i+1<end&&i[1]=='/'&&denominator(i+2,end-i-2,d)&&div(v,d);
}
inline bool read(const char *s,double &real,double &imaginary) {
    if(!s)return false;
    while(*s==' ')++s;
    size_t len=strlen(s);while(len&&s[len-1]==' ')--len;
    if(!len||len>=64||!imaginaryName(s))return false;
    char source[64]{};
    memcpy(source,s,len);
    // Compact canonical card text only. Interior spaces are refused, not
    // concatenated (e.g. "1 2+i" must never become 12+i).
    for(size_t k=0;k<len;++k)if(source[k]==' '||source[k]=='\t'||source[k]=='\n')return false;
    const char *p=source,*end=p+len;
    double divisor=1;
    if(*p=='(') {
        unsigned level=0;const char *close=p;
        do {if(*close=='(')++level;else if(*close==')')--level;++close;}while(level&&close<end);
        if(level)return false;
        if(close==end){++p;--end;}
        else if(*close=='/'&&denominator(close+1,end-close-1,divisor)){++p;end=close-1;}
    }
    const char *split=nullptr;
    int level=0;
    for(const char *q=p;q<end;++q) {
        if(*q=='(')++level;
        else if(*q==')'){if(--level<0)return false;}
        else if(level==0&&q>p&&(*q=='+'||*q=='-')&&q[-1]!='e'&&q[-1]!='E') {
            if(split){return false;}
            split=q;
        }
    }
    if(level)return false;
    bool ia=false,ib=false;double a,b=0;
    if(!term(p,split?split:end,ia,a))return false;
    if(split&&!term(split,end,ib,b))return false;
    if(split?ia==ib:!ia)return false;
    double x=ia?b:a,y=ia?a:b;
    if(!div(x,divisor)||!div(y,divisor))return false;
    real=x;imaginary=y;return true;
}
} // namespace cartesian
inline bool cell(const char *s,size_t n,char (&text)[26],bool matrix) {
    double real,imag;
    if(scalar(s,n,text,real)&&isfinite(real))return true;
    if(!matrix)return false;
    while(n&&*s==' '){++s;--n;}
    while(n&&s[n-1]==' ')--n;
    if(!n||n>=sizeof(text))return false;
    memcpy(text,s,n);text[n]=0;
    if(!cartesian::read(text,real,imag))return false;
    for(char *p=text;*p;++p)if(*p=='E')*p='e';
    return true;
}

enum class Read:uint8_t { Empty, Invalid, ExactText, Approx };
template<size_t N> inline Read field(const char *s,char (&out)[N]) {
    static_assert(N>=16,"Numeric field too narrow");
    if (!s || !*s) return Read::Empty;
    double value;
    char token[26];
    if (!scalar(s,strlen(s),token,value)) return Read::Invalid;
    if (!strchr(token,'/') && strlen(token)<N) {
        strcpy(out,token);return Read::ExactText;
    }
    // Lab inputs are decimals, not expressions. Never truncate a sign or
    // exponent. Any numeric conversion is announced at the point of use.
    char rounded[32];
    for (int digits=17;digits>=9;--digits) {
        calc_decimal::format(rounded,value,digits);
        double check;
        if (strlen(rounded)<N && study::parseDecimal(rounded,check)) {
            strcpy(out,rounded);return Read::Approx;
        }
    }
    return Read::Invalid;
}
inline const char *feedback(Read r,bool zh=false) {
    return r==Read::Empty ? (zh ? "\x1f" "没有可导入的数值" : "Nothing to import") :
           r==Read::Invalid ? (zh ? "\x1f" "请输入数值或分数" : "Need a number or fraction") :
           r==Read::Approx ? (zh ? "\x1f" "近似：使用显示位数" : "Approx: using displayed digits") : (zh ? "\x1f" "已导入数值" : "Number imported");
}

// Source: bounded clipboard or visible last result. Record small offsets
// instead of allocating another 665-byte grid on the UI stack. Even a bad
// final row leaves the entire destination unchanged.
inline bool grid(const char *clip,CalcGrid &g) {
    if (g.slot>=9 || g.sizes[g.slot] || !clip || strlen(clip)>255) return false;
    const char *p=clip;
    auto spaces=[&](){while (*p==' ') ++p;};
    spaces();
    if (g.matrix && !strncmp(p,"matrix",6)) p+=6;
    if (!g.matrix && !strncmp(p,"list",4)) p+=4;
    if (*p!='[') return false;
    ++p;
    uint8_t start[25],length[25];
    unsigned rows=0,cols=0;
    char token[26];
    do {
        spaces();
        if (g.matrix) {
            if (rows>=5 || *p!='[') return false;
            ++p;
        }
        unsigned width=0;
        for (;;) {
            if (width>=(g.matrix?5U:24U)) return false;
            spaces();
            const char *s=p;
            while (*p && *p!=',' && *p!=']') ++p;
            if (!cell(s,size_t(p-s),token,g.matrix)) return false;
            const unsigned k=5*rows+width++;
            start[k]=uint8_t(s-clip);
            length[k]=uint8_t(p-s);
            if (*p!=',') break;
            ++p;
        }
        if (*p!=']' || (cols && cols!=width)) return false;
        ++p;spaces();++rows;cols=width;
        if (!g.matrix || *p!=',') break;
        ++p;
    } while (true);
    if (g.matrix) {
        if (*p!=']') return false;
        ++p;spaces();
    }
    if (*p) return false;
    memset(g.cells,0,sizeof(g.cells));
    for (unsigned r=0;r<rows;++r) for (unsigned c=0;c<cols;++c) {
        const unsigned k=5*r+c;
        // Re-parse the already validated slice to preserve the normalised
        // token, not a guessed offset into spaces/parentheses in the source.
        cell(clip+start[k],length[k],g.cells[k],g.matrix);
    }
    g.rows=g.matrix?rows:cols;
    g.cols=g.matrix?cols:1;
    return true;
}
} // namespace transfer
