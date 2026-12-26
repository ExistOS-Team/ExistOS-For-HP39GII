// Validate the generated token stream and unchanged catalogue text directly.
#include "CalcCatalog.h"
#include <cassert>
#include <cstring>
#include <cstdio>
static const char *const names[]={
#include "CalcCatalogZhNames.h"
};
static const char *const details[]={
#include "CalcCatalogZhDetail.h"
};
struct Guarded {
    unsigned char pre[8];
    CalcCatalogDetailBuffer data;
    unsigned char post[8];
};
int main() {
    static_assert(sizeof(names)==sizeof(details),"catalog pairs");
    assert(calcCatalogTotalCount()==sizeof(details)/sizeof(*details));
    Guarded a,b;
    for (int i=0;i<calcCatalogTotalCount();++i) {
        memset(&a,0xa5,sizeof a);memset(&b,0x55,sizeof b);
        CalcCatalogDetailBuffer label;assert(strcmp(calcCatalogShort(i,true,label),names[i])==0);
        assert(calcCatalogDetailZh(i,a.data)==a.data);
        assert(strcmp(a.data,details[i])==0);
        const unsigned n=(i+1)%calcCatalogTotalCount();
        assert(calcCatalogDetailZh(n,b.data)==b.data);
        assert(strcmp(b.data,details[n])==0);
        assert(strcmp(a.data,details[i])==0);
        for (unsigned char c:a.pre) assert(c==0xa5);
        for (unsigned char c:a.post) assert(c==0xa5);
        for (unsigned char c:b.pre) assert(c==0x55);
        for (unsigned char c:b.post) assert(c==0x55);
        for (unsigned j=strlen(a.data)+1;j<sizeof a.data;j++)
            assert((unsigned char)a.data[j]==0xa5);
    }
    assert(strcmp(calcCatalogDetailZh(-1,a.data),"")==0);
    assert(strcmp(calcCatalogDetailZh(calcCatalogTotalCount(),a.data),"")==0);
    printf("PASS %d name/detail UTF-8 pairs, caller canaries and independent buffers\n",calcCatalogTotalCount());
}
