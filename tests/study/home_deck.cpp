#include "HomeDeck.h"
#include <stdio.h>
#include <string.h>
#include <assert.h>

int main(){
    static const unsigned keys[]={KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
    static const unsigned study[]={KEY_4,KEY_1,KEY_3,KEY_7,KEY_8,KEY_9};
    using namespace appsdeck;
    static_assert(count==6,"Restrained 6-pill desktop lab strip");
    for (unsigned i=0;i<count;++i) {
        const Spot &s=tool[i];
        assert(s.label[0]==char('4'+i)&&s.label[1]==' '&&strlen(s.label)<=6);
        assert(keys[i]==s.hardware && study[i]==route(keys[i]));
        assert(left(i)>=0 && left(i)+40<=256);
        assert(!i || left(i)>=left(i-1)+42);
        for (unsigned j=i+1;j<count;++j)
            assert(s.hardware!=tool[j].hardware && s.study!=tool[j].study);
    }
    assert(route(KEY_0)==0);
    for (unsigned i=0;i<1024;++i){
        unsigned value=0;
        for (int j=0;j<6;++j)if(keys[j]==i)value=study[j];
        assert(route(i)==value);
    }
    printf("Apps: %u restrained lab launchers, 1024 dispatch codes\n",count);
}
