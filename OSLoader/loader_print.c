/* Loader-only bounded diagnostic formatting. The entire audited Loader
 * uses integer, pointer and string conversions (no floating-point or %n).
 * Keep stdout routed through its existing UART/log ring _write_r and use
 * caller-provided storage for all bounded screen sprintf operations.
 * There is no FILE, heap allocation, permanent format buffer, or stdio
 * lock to initialize before board/RTOS start.
 */
#include <stdint.h>
#include <limits.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdbool.h>
#include <string.h>
#include <stdio.h>

struct _reent;
extern int _write_r(struct _reent *,int,const void *,size_t);
typedef struct {
    char *dst;
    unsigned cap, count, used;
    bool stream, failed;
    char line[64];
} PrintSink;

static bool sink_flush(PrintSink *s) {
    if(s->used && _write_r(NULL,1,s->line,s->used)!=(int)s->used)
        s->failed=true;
    s->used=0;
    return !s->failed;
}
static void emit(PrintSink *s,const char *p,unsigned n) {
    if(s->failed) return;
    if(n>(unsigned)INT_MAX-s->count) {s->failed=true;return;}
    if(s->stream) {
        unsigned remain=n;
        while(remain) {
            unsigned k=sizeof s->line-s->used;
            if(k>remain)k=remain;
            memcpy(s->line+s->used,p,k);
            s->used+=k;p+=k;remain-=k;
            if(s->used==sizeof s->line && !sink_flush(s))return;
        }
    } else if(s->cap && s->count<s->cap-1U) {
        unsigned k=s->cap-1U-s->count;
        if(k>n)k=n;
        memcpy(s->dst+s->count,p,k);
    }
    s->count+=n;
}
static void padding(PrintSink *s,char ch,unsigned count) {
    if(!count || s->failed)return;
    if(count>(unsigned)INT_MAX-s->count){s->failed=true;return;}
    /* Bounded snprintf can skip padding that would be discarded. */
    if(!s->stream) {
        if(s->cap && s->count<s->cap-1U) {
            unsigned n=s->cap-1U-s->count;
            memset(s->dst+s->count,ch,n<count?n:count);
        }
        s->count+=count;return;
    }
    char q[16];memset(q,ch,sizeof q);
    while(count && !s->failed) {
        unsigned k=count>sizeof q?sizeof q:count;
        emit(s,q,k);count-=k;
    }
}
static unsigned decimal(const char **p) {
    unsigned n=0;
    while(**p>='0' && **p<='9') {
        unsigned d=(unsigned)(*(*p)++-'0');
        if(n>((unsigned)INT_MAX-d)/10U)n=INT_MAX;
        else n=n*10U+d;
    }
    return n;
}

static int format(PrintSink *s,const char *fmt,va_list ap)
{
    while(*fmt && !s->failed) {
        const char *plain=fmt;
        while(*fmt && *fmt!='%')++fmt;
        emit(s,plain,(unsigned)(fmt-plain));
        if(!*fmt)break;
        ++fmt;
        unsigned width=0,precision=0,len=0;
        bool left=false,zero=false,plus=false,space=false,alt=false,prec=false;
        for(;;++fmt) {
            if(*fmt=='-')left=true;
            else if(*fmt=='0')zero=true;
            else if(*fmt=='+')plus=true;
            else if(*fmt==' ')space=true;
            else if(*fmt=='#')alt=true;
            else break;
        }
        if(*fmt=='*'){int w=va_arg(ap,int);++fmt;if(w<0){left=true;width=0U-(unsigned)w;}else width=(unsigned)w;}
        else width=decimal(&fmt);
        if(*fmt=='.') {
            ++fmt;prec=true;
            if(*fmt=='*'){int v=va_arg(ap,int);++fmt;if(v<0)prec=false;else precision=(unsigned)v;}
            else precision=decimal(&fmt);
        }
        if(*fmt=='l'){++fmt;len=1;if(*fmt=='l'){++fmt;len=2;}}
        else if(*fmt=='h'){++fmt;len=3;if(*fmt=='h'){++fmt;len=4;}}
        else if(*fmt=='z'){++fmt;len=5;}
        else if(*fmt=='t'){++fmt;len=6;}
        char c=*fmt;
        if(!c)break;
        ++fmt;
        if(c=='s'||c=='c'||c=='%') {
            char tmp=(char)(c=='c'?va_arg(ap,int):'%');
            const char *p=&tmp;
            unsigned n=1;
            if(c=='s'){
                p=va_arg(ap,const char *);if(!p)p="(null)";
                n=0;while((!prec||n<precision)&&p[n])++n;
            }
            unsigned pad=width>n?width-n:0;
            if(!left)padding(s,' ',pad);
            emit(s,p,n);
            if(left)padding(s,' ',pad);
            continue;
        }
        bool sign=c=='d'||c=='i',neg=false,ptr=c=='p';
        unsigned radix=(c=='x'||c=='X'||ptr)?16U:c=='o'?8U:10U;
        if(!sign && !ptr && c!='u' && c!='x' && c!='X' && c!='o') {
            s->failed=true;break;
        }
        uint64_t v;
        if(ptr)v=(uintptr_t)va_arg(ap,void *);
        else if(sign) {
            int64_t x=len==2?va_arg(ap,long long):
                      len==1?va_arg(ap,long):len>=5?va_arg(ap,ptrdiff_t):va_arg(ap,int);
            if(len==3)x=(short)x;
            if(len==4)x=(signed char)x;
            neg=x<0;v=neg?0ULL-(uint64_t)x:(uint64_t)x;
        } else {
            v=len==2?va_arg(ap,unsigned long long):
              len==1?va_arg(ap,unsigned long):len>=5?va_arg(ap,size_t):va_arg(ap,unsigned int);
            if(len==3)v=(unsigned short)v;
            if(len==4)v=(unsigned char)v;
        }
        char digits[24],prefix[3];unsigned n=0,m=0;
        const char *table=c=='X'?"0123456789ABCDEF":"0123456789abcdef";
        if(v||!prec||precision||ptr) {
            do {
                if(v<=UINT32_MAX) {
                    unsigned q=(unsigned)v/radix;
                    digits[n++]=table[(unsigned)v-q*radix];v=q;
                } else {
                    uint64_t q=v/radix;digits[n++]=table[(unsigned)(v-q*radix)];v=q;
                }
            } while(v);
        }
        if(neg)prefix[m++]='-';else if(sign&&plus)prefix[m++]='+';else if(sign&&space)prefix[m++]=' ';
        if(ptr || (alt&&radix==16U&&n&&digits[n-1]!='0')){prefix[m++]='0';prefix[m++]=c=='X'?'X':'x';}
        else if(alt&&radix==8U&&(!n||digits[n-1]!='0')&&precision<=n)precision=n+1;
        unsigned zeros=prec&&precision>n?precision-n:0;
        if(alt&&radix==8U&&precision>n)zeros=precision-n;
        unsigned pad=width>n+m+zeros?width-n-m-zeros:0;
        if(!left&&zero&&!prec){zeros+=pad;pad=0;}
        if(!left)padding(s,' ',pad);
        emit(s,prefix,m);padding(s,'0',zeros);
        while(n){--n;emit(s,digits+n,1);}
        if(left)padding(s,' ',pad);
    }
    if(s->stream){sink_flush(s);}
    else if(s->cap)s->dst[(s->count<s->cap?s->count:s->cap-1U)]=0;
    return s->failed?-1:(int)s->count;
}
int vprintf(const char *fmt,va_list ap) {
    PrintSink s={.stream=true};return format(&s,fmt,ap);
}
int printf(const char *fmt,...) {
    va_list ap;va_start(ap,fmt);int n=vprintf(fmt,ap);va_end(ap);return n;
}
int iprintf(const char *fmt,...) {
    va_list ap;va_start(ap,fmt);int n=vprintf(fmt,ap);va_end(ap);return n;
}
int vsnprintf(char *p,size_t cap,const char *fmt,va_list ap) {
    PrintSink s={.dst=p,.cap=cap>UINT_MAX?UINT_MAX:(unsigned)cap};
    return format(&s,fmt,ap);
}
int snprintf(char *p,size_t cap,const char *fmt,...) {
    va_list ap;va_start(ap,fmt);int n=vsnprintf(p,cap,fmt,ap);va_end(ap);return n;
}
int sprintf(char *p,const char *fmt,...) {
    va_list ap;va_start(ap,fmt);int n=vsnprintf(p,UINT_MAX,fmt,ap);va_end(ap);return n;
}
int puts(const char *p) {
    unsigned n=(unsigned)strlen(p);
    if(_write_r(NULL,1,p,n)!=(int)n || _write_r(NULL,1,"\n",1)!=1)return EOF;
    return 1;
}
int putchar(int v) {
    unsigned char c=(unsigned char)v;return _write_r(NULL,1,&c,1)==1?(int)c:EOF;
}
