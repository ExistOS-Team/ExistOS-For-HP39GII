#pragma once
#include <stdint.h>
#include <string.h>

// Context hints for a compact one-line maths editor. Read-only scanner:
// no evaluation and no editor mutation. A proposal is only committed on an
// explicit key press. Function suggestions may fold ASCII case in the picker;
// saved variable names and the inline hint policy remain byte-preserving.
namespace guide {
struct Entry {const char *name,*fields,*example;};
static constexpr Entry catalog[]={
    {"abs","value","abs(-3)"},
    {"acos","value","acos(1)"},
    {"arg","z","arg(i)"},
    {"asin","value","asin(0)"},
    {"atan","value","atan(1)"},
    {"conj","z","conj(2+3*i)"},
    {"cos","angle","cos(0)"},
    {"cross","u,v","cross([1,0,0],[0,1,0])"},
    {"csolve","eq,var","csolve(x^2+1,x)"},
    {"det","A","det([[1,2],[3,4]])"},
    {"diff","expr,var,n?","diff(x^3,x)"},
    {"dot","u,v","dot([1,2],[3,4])"},
    {"eigenvals","A","eigenvals([[1,0],[0,2]])"},
    {"eigenvects","A","eigenvects([[1,0],[0,2]])"},
    {"exp","x","exp(0)"},
    {"expand","expr","expand((x+1)^2)"},
    {"factor","expr","factor(x^2-1)"},
    {"fsolve","eq,var,guess","fsolve(x^2-4,x=3)"},
    {"gcd","a,b","gcd(54,24)"},
    {"im","z","im(4+2*i)"},
    {"int","expr,var,lo?,hi?","int(x,x,0,2)"},
    {"inv","A","inv([[1,0],[0,2]])"},
    {"l2norm","v","l2norm([3,4])"},
    {"lcm","a,b","lcm(6,9)"},
    {"limit","expr,var,at,dir?","limit(sin(x)/x,x,0)"},
    {"ln","x","ln(1)"},
    {"log","x","log(1)"},
    {"lu","A","lu([[1,2],[2,5]])"},
    {"product","expr,var,lo,hi","product(x,x,1,5)"},
    {"qr","A","qr([[1,0],[0,2]])"},
    {"rank","A","rank([[1,0],[0,2]])"},
    {"re","z","re(4+2*i)"},
    {"rref","A","rref([[1,2],[3,4]])"},
    {"seq","expr,var,lo,hi","seq(x^2,x,1,4)"},
    {"simplify","expr","simplify((x^2-1)/(x-1))"},
    {"sin","angle","sin(0)"},
    {"solve","eq,var","solve(x^2-4,x)"},
    {"sqrt","value","sqrt(9)"},
    {"subst","expr,old,new","subst(x^2,x,3)"},
    {"sum","expr,var,lo,hi","sum(x^2,x,1,4)"},
    {"tan","angle","tan(0)"},
    {"trace","A","trace([[1,2],[3,4]])"},
    {"tran","A","tran([[1,2],[3,4]])"}
};
constexpr unsigned count=sizeof(catalog)/sizeof(*catalog);
constexpr uint8_t none=255;
static_assert(count<none,"catalog index");
inline bool word(unsigned char c) {
    return (c>='a' && c<='z') || (c>='A' && c<='Z') ||
           (c>='0' && c<='9') || c=='_' || c>=128;
}
inline bool space(char c) {return c==' ' || c=='\t';}
inline bool open(char c) {return c=='(' || c=='[' || c=='{';}
inline bool close(char c) {return c==')' || c==']' || c=='}';}
inline bool pair(char a,char b) {
    return a=='('?b==')':a=='['?b==']':a=='{' && b=='}';
}
inline int compareExamplePrefix(const char *name,const char *prefix,unsigned n,bool fold) {
    if (!fold) return strncmp(name,prefix,n);
    for (unsigned i=0;i<n;++i) {
        const unsigned char p=prefix[i];
        const int lower=p>='A' && p<='Z' ? p+('a'-'A') : p;
        const int diff=static_cast<unsigned char>(name[i])-lower;
        if (diff || !name[i]) return diff;
    }
    return 0;
}
inline unsigned lower(const char *s,unsigned n,bool fold=false) {
    unsigned a=0,b=count;
    while(a<b) {
        const unsigned m=(a+b)/2;
        if (compareExamplePrefix(catalog[m].name,s,n,fold)<0) a=m+1;
        else b=m;
    }
    return a;
}
inline uint8_t command(const char *s,unsigned end) {
    while(end && space(s[end-1])) --end;
    unsigned p=end;
    while(p && word(s[p-1])) --p;
    if (end==p || (p && s[p-1]=='.')) return none;
    const unsigned n=end-p,i=lower(s+p,n);
    if (i>=count || strncmp(catalog[i].name,s+p,n) || catalog[i].name[n]) return none;
    return uint8_t(i);
}
struct Edit {
    char tail[16];
    uint16_t forward;
    uint8_t back;
};
struct Context {
    int16_t mark,mate; // byte indices; -1 means absent/unmatched
    uint16_t forward;
    uint8_t first,options,common,call,arg;
    bool obscured;
    bool suggest(unsigned index,Edit &e) const {
        if (obscured || index>=options) return false;
        const char *name=catalog[first+index].name;
        const unsigned len=unsigned(strlen(name));
        if (len<common || len-common+3>sizeof(e.tail)) return false;
        strcpy(e.tail,name+common);
        e.forward=forward;e.back=forward?0:1;
        if (!forward) strcat(e.tail,"()");
        return true;
    }
    bool field(char (&out)[16]) const {
        if (call==none || obscured) return false;
        const char *a=catalog[call].fields;
        for (unsigned i=0;i<arg;++i) {
            const char *b=strchr(a,',');if (!b)return false;
            a=b+1;
        }
        const char *z=strchr(a,',');
        const unsigned len=z?unsigned(z-a):unsigned(strlen(a));
        if (!len || len>=sizeof(out)) return false;
        memcpy(out,a,len);out[len]=0;return true;
    }
    void complete(const char *s,unsigned n,unsigned at,bool explicitPicker) {
        if (!at || (at<n && word(s[at]))) return;
        unsigned p=at;
        while (p && word(s[p-1])) --p;
        if (at==p || (p && s[p-1]=='.')) return;
        const bool lowerStart=s[p]>='a' && s[p]<='z';
        if (!lowerStart && !(explicitPicker && s[p]>='A' && s[p]<='Z')) return;
        if (!explicitPicker && at-p>=13) return;
        unsigned q=at;while (q<n && space(s[q])) ++q;
        if (q<n && (word(s[q]) || s[q]==':' || s[q]=='.' || s[q]=='[')) return;
        if (q<n && s[q]=='(') forward=uint16_t(q-at+1);
        common=uint8_t(at-p);
        first=uint8_t(lower(s+p,common,explicitPicker));
        while (first+options<count && !compareExamplePrefix(catalog[first+options].name,s+p,common,explicitPicker))
            ++options;
    }
};
struct Frame {uint16_t index;uint8_t name,argument;};
inline Context inspect(const char *s,unsigned len,unsigned cursor,bool explicitPicker=false,
                       bool findPair=true) {
    Context v={-1,-1,0,0,0,0,none,0,true};
    if (len>4095 || cursor>len) return v;
    const unsigned focus=cursor<len && (open(s[cursor]) || close(s[cursor]))?
                         cursor:cursor?cursor-1:len;
    Frame levels[24];
    unsigned depth=0;
    bool quoted=false,escape=false,comment=false,unclear=false;
    for (unsigned i=0;i<=len;++i) {
        if (i==cursor && !quoted && !comment && !unclear) {
            v.obscured=false;
            v.complete(s,len,cursor,explicitPicker);
            for (unsigned j=depth;j;--j) {
                if (levels[j-1].name==none) continue;
                v.call=levels[j-1].name;v.arg=levels[j-1].argument;
                break;
            }
        }
        // Token/hint consumers only need the context at the caret. complete()
        // already reads rightward just enough to guard an existing token/opener.
        if (i==len || (i==cursor && !findPair)) break;
        const char c=s[i];
        if (comment) {if (c=='\n') comment=false;continue;}
        if (quoted) {
            if (escape) escape=false;
            else if (c=='\\') escape=true;
            else if (c=='"') quoted=false;
            continue;
        }
        if (c=='"') {quoted=true;continue;}
        if (c=='#' || (c=='/' && i+1<len && s[i+1]=='/')) {comment=true;continue;}
        if (open(c)) {
            if (i==focus) v.mark=int16_t(i);
            if (depth>=sizeof(levels)/sizeof(*levels)) {
                if (i<cursor) v.obscured=true;
                break;
            }
            levels[depth++]={uint16_t(i),c=='('?command(s,i):none,0};
        } else if (close(c)) {
            if (i==focus) v.mark=int16_t(i);
            if (!depth || !pair(s[levels[depth-1].index],c)) {
                unclear=true;depth=0;continue;
            }
            const auto j=levels[--depth].index;
            if (j==focus || i==focus) {
                v.mark=int16_t(focus);v.mate=int16_t(i==focus?j:i);
            }
        } else if (depth && c==',' && levels[depth-1].argument<255)
            ++levels[depth-1].argument;
    }
    return v;
}

// One-byte image code makes a stationary edit redraw cheap. The caller
// recomputes only on text/cursor updates while hints are active.
static_assert(1+5*count<=255,"compact prompt encoding");
inline uint8_t prompt(const Context &a) {
    if (a.obscured) return 0;
    if (a.common>=2 && a.options) return uint8_t(a.first+1);
    if (a.call==none || a.arg>=4) return 0;
    char token[16];
    return a.field(token)?uint8_t(1+count+4*a.call+a.arg):0;
}
inline bool caption(unsigned code,char (&dest)[16],unsigned cells) {
    if (cells>15) cells=15;
    if (!code || code>5*count || cells<6) return false;
    --code;
    if (code<count) {
        const char *name=catalog[code].name;
        if (strlen(name)+6<=cells) {strcpy(dest,"SH F6:");strcat(dest,name);}
        else if (strlen(name)+1<=cells) {strcpy(dest,name);strcat(dest,"?");}
        else strcpy(dest,"SH F6");
    } else {
        Context a{};a.call=uint8_t((code-count)/4);a.arg=uint8_t((code-count)%4);
        char label[16];
        if (!a.field(label)) return false;
        const char *name=catalog[a.call].name;
        if (strlen(name)+2+strlen(label)<=cells) {
            strcpy(dest,name);strcat(dest,": ");strcat(dest,label);
        } else if (strlen(label)+3<=cells) {
            dest[0]='#';dest[1]=char('1'+a.arg);dest[2]=' ';strcpy(dest+3,label);
        } else return false;
    }
    return true;
}

// Blank entries are allowed only at a clear term boundary. No implicit
// operator, member name, exponent, string content or assignment target
// should be rewritten by selecting a suggestion.
struct Token {
    Context scan;
    uint8_t start,n;
    bool ok;
    static bool ascii(char c){
        return (c>='a'&&c<='z') || (c>='A'&&c<='Z') || c=='_';
    }
    static Token get(const char *s,unsigned len,unsigned at,bool explicitPicker=false) {
        Token x{};
        if (at>len || len>=255) {x.scan.obscured=true;return x;}
        x.scan=inspect(s,len,at,explicitPicker,false);
        if (x.scan.obscured) return x;
        unsigned p=at;
        while(p && word(s[p-1])) --p;
        unsigned l=p,q=at;
        while(l && space(s[l-1])) --l;
        while(q<len && space(s[q])) ++q;
        if (l && !strchr("+-*/^,=([{:<>;",s[l-1])) return x;
        if (q<len && !strchr("+-*/^,=)]}<>;!(",s[q])) return x;
        if (q<len && s[q]=='(' && !x.scan.forward) return x;
        if (at!=p && !ascii(s[p])) return x;
        for (unsigned i=p;i<at;++i) if (!ascii(s[i]) && (s[i]<'0'||s[i]>'9')) return x;
        if (at==p) {
            x.scan.common=x.scan.first=0;x.scan.options=uint8_t(count);
        }
        x.start=uint8_t(p);x.n=uint8_t(at-p);x.ok=true;
        return x;
    }
    bool matches(const char *s,const char *name) const {
        if (!ok || scan.forward || !ascii(*name) || strncmp(s+start,name,n)) return false;
        for (const char *p=name;*p;++p) if (!ascii(*p) && (*p<'0'||*p>'9')) return false;
        return strlen(name)>n;
    }
};
} // namespace guide

