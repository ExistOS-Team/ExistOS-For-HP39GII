#pragma once
#include "Transfers.h"
#include "AnalysisFreq.h"

namespace study { namespace analysis {
// Clipboard protocol matches Calc lists: descending powers, one to four
// finite decimal or signed integer-fraction elements. Never evaluate text.
inline transfer::Read readCoefficientRow(const char *s,char (&row)[4][16]) {
    using transfer::Read;
    if(!s||!*s)return Read::Empty;
    if(strlen(s)>192)return Read::Invalid;
    while(*s==' ')++s;
    if(!strncmp(s,"list",4))s+=4;
    if(*s++!='[')return Read::Invalid;
    char temp[4][16]={{0}};unsigned n=0;Read status=Read::ExactText;
    for(;;) {
        if(n==4)return Read::Invalid;
        const char *start=s;
        while(*s&&*s!=','&&*s!=']')++s;
        const size_t len=size_t(s-start);
        if(!len||len>=26)return Read::Invalid;
        char scalar[26];memcpy(scalar,start,len);scalar[len]=0;
        Read r=transfer::field(scalar,temp[n]);
        if(r<Read::ExactText)return Read::Invalid;
        if(r==Read::Approx)status=r;
        ++n;
        if(*s==','){++s;continue;}
        if(*s++!=']')return Read::Invalid;
        while(*s==' ')++s;
        if(*s)return Read::Invalid;
        break;
    }
    // Reversal and zero-fill occur only after every element was accepted.
    for(unsigned j=0;j<4;++j)strcpy(row[j],j<n?temp[n-1-j]:"0");
    return status;
}
inline bool writeCoefficientRow(const char (&row)[4][16],transfer::Clip &out) {
    double value[4];
    for(unsigned i=0;i<4;++i)if(!parseDecimal(row[i],value[i]))return false;
    unsigned n=4;
    while(n>1&&value[n-1]==0)--n;
    char tmp[192],*p=tmp;*p++='[';
    for(unsigned j=n;j>0;--j) {
        if(j!=n)*p++=',';
        // Preserve the actual decimal draft, not binary reformatting.
        const char *v=row[j-1];
        size_t len=strlen(v);
        memcpy(p,v,len);p+=len;
    }
    *p++=']';*p=0;
    strcpy(out,tmp);return true;
}
} }
