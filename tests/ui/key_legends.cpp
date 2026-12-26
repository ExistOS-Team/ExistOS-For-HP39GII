#include <cassert>
#include <cstdint>
#include "KeyChars.h"

// Oracle lists the printed physical function keys, not numerical table indices.
int main() {
    const unsigned alpha[]={KEY_VARS,KEY_MATH,KEY_ABC,KEY_XTPHIN,KEY_SIN,KEY_COS,KEY_TAN,
        KEY_LN,KEY_LOG,KEY_X2,KEY_XY,KEY_LEFTBRACKET,KEY_RIGHTBRACKET,KEY_DIVISION,KEY_COMMA,
        KEY_7,KEY_8,KEY_9,KEY_MULTIPLICATION,KEY_4,KEY_5,KEY_6,KEY_SUBTRACTION,KEY_1,KEY_2,KEY_3};
    for(unsigned k=0;k<128;++k)for(int reg=0;reg<2;++reg){
        char ch=0;
        for(unsigned i=0;i<26;++i)if(k==alpha[i])ch=char((reg?'A':'a')+i);
        if(k==KEY_PLUS)ch=' ';if(k==KEY_0)ch='"';if(k==KEY_DOT)ch=':';if(k==KEY_NEGATIVE)ch=';';
        assert(mapAlphaChar(k,reg)!=0 || ch==0);
        assert(mapAlphaChar(k,reg)==ch);
    }
    assert(!mapAlphaChar(UINT32_MAX,false)&&!mapAlphaChar(UINT32_MAX,true));
}
