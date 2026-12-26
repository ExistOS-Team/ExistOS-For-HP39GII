#include "CalcHistoryCodec.h"
#include <string.h>
namespace history_card {
Record decode(char *line,Fields &out) {
    if(!line)return Record::Invalid;
    size_t n=strlen(line);
    while(n&&(line[n-1]=='\r'||line[n-1]=='\n'))line[--n]=0;
    if(!n)return Record::Blank;
    char *t=strchr(line,'\t');
    if(!t)return Record::Invalid;
    *t++=0;
    Fields f{line,t,"",false,false};
    if(!line[1]&&(*line=='E'||*line=='A'||*line=='!')){
        if(char *r=strchr(t,'\t')){
            *r++=0;f.expr=t;f.result=r;f.error=*line=='!';f.approximate=*line=='A';
            if(char *a=strchr(r,'\t')){*a++=0;f.alternate=a;}
        }
    }
    if(!*f.expr||!*f.result||strchr(f.result,'\t')||strchr(f.alternate,'\t'))return Record::Invalid;
    out=f;return Record::Valid;
}
static bool letter(char c){return (c>='a'&&c<='z')||(c>='A'&&c<='Z');}
static bool digit(char c){return c>='0'&&c<='9';}
Graph graphView(const char *s){
    if(!s||!*s)return Graph::None;
    bool x=false,y=false,scalarGrammar=true;
    for(const char *q=s;*q;){
        if(letter(*q)){
            const char *b=q++;while(letter(*q)||digit(*q)||*q=='_')++q;
            const size_t n=q-b;
            if(n==1&&*b=='x')x=true;
            else if(n==1&&*b=='y')y=true;
            else {
                static const char *const functions[]={"sqrt","sin","cos","tan","asin","acos","atan","exp","ln","log","abs","pi"};
                bool known=false;for(const char *f:functions)if(n==strlen(f)&&!strncmp(b,f,n)){known=true;break;}
                scalarGrammar&=known;
            }
        }else{
            if(!strchr("0123456789 +-*/^().",*q++))return Graph::None;
        }
    }
    // Bivariate candidates must still pass the surface sampler's complete,
    // bounded parser; no arbitrary identifier can become a CAS call here.
    return x&&y?Graph::Surface:x&&scalarGrammar?Graph::Curve:Graph::None;
}
}
