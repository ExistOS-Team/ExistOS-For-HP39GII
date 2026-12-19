#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "UICore.h"
#include "CalcNaturalView.h"
#include "CalcNaturalEdit.h"
#include "CalcConstantTokens.h"
#include "CalcNaturalTokens.h"
#include "vgafont.c"

namespace {
alignas(8) uint8_t fb[128*127];
unsigned transfers, ymin, ymax, wireW;
void flush(const uint8_t *, uint32_t x, uint32_t y, uint32_t r, uint32_t b) {
    assert(y <= b && b < 127 && x <= r && r < 256);
    ymin=y; ymax=b; wireW=r-x+1; ++transfers;
}
constexpr int Top=75, Bottom=111;
void replay(UI_Display &d, const char *s, int pos, int anchor, int split, CalcNaturalViewport &v) {
    uint8_t before[sizeof fb];
    std::memcpy(before,fb,sizeof fb);
    transfers=0;
    const bool previous=v.valid;
    calcNaturalRender(&d,s,pos,anchor,split,3,Top,248,Bottom-Top+1,UI_COL_INK,false,&v,true);
    assert(transfers<=1);
    if (transfers) {
        assert(ymin>=Top && ymax<=Bottom);
        if (!previous) assert(ymin==Top && ymax==Bottom);
    }
    for (int y=0;y<127;++y) for(int x=0;x<256;++x)
        if (y<Top || y>Bottom || x<3 || x>=251) {
            const auto old=before[y*128+x/2];
            assert(d.pixelAt(x,y)==17*((x&1) ? old&15 : old>>4));
        }
    std::memcpy(before,fb,sizeof fb);
    transfers=0;
    calcNaturalBlink(&d,v,UI_COL_INK,true);
    assert(transfers==(v.caret_h ? 1U : 0U));
    if (v.caret_h) assert(ymin==unsigned(v.caret_y) && ymax==ymin+v.caret_h-1);
    transfers=0;
    calcNaturalBlink(&d,v,UI_COL_INK,false);
    assert(transfers==(v.caret_h ? 1U : 0U));
    assert(!std::memcmp(before,fb,sizeof fb));
    // Given the same viewport scroll state, full rerender is byte-identical.
    calcNaturalRender(&d,s,pos,anchor,split,3,Top,248,Bottom-Top+1,UI_COL_INK,false,&v);
    assert(!std::memcmp(before,fb,sizeof fb));
}
}
extern "C" uint8_t *SystemGetSharedUiBuffer() { return fb; }

int main() {
    UI_Display d(256,127,flush);
    for (unsigned i=0;i<sizeof fb;++i) fb[i]=i*97U;
    CalcNaturalViewport v{};
    const char *steps[] = {"", "1", "1+", "1+2", "1+((2)/())", "1+((2)/(sqrt()))",
        "1+((2)/(sqrt(((3)/(4)))))","1+((2)/(sqrt()))","x+y=5","x+y=5\nx-y=1","x+y=5",
        "1/2+1/3","8/4/2","(x)/(y)^2","f(x)/(y)","pi+infinity","\"sqrt(a)\"","x^(2)","x^2"};
    for (auto s : steps) {
        const char *nl=std::strchr(s,'\n');
        for (int i=0;i<=int(std::strlen(s));++i)
            replay(d,s,i,i+3 <= int(std::strlen(s)) ? i+3 : -1,nl ? nl-s : -1,v);
    }
    calcNaturalRender(&d,"((a)/(b))",3,-1,-1,3,Top,248,37,UI_COL_INK,false,&v);
    const int numY=v.caret_y;
    calcNaturalRender(&d,"((a)/(b))",7,-1,-1,3,Top,248,37,UI_COL_INK,false,&v);
    assert(v.caret_y>numY+8);
    calcNaturalRender(&d,"f(a)/(b)",3,-1,-1,3,Top,248,37,UI_COL_INK,false,&v);
    const int argY=v.caret_y;
    calcNaturalRender(&d,"f(a)/(b)",7,-1,-1,3,Top,248,37,UI_COL_INK,false,&v);
    assert(v.caret_y==argY);
    auto caret=[&](const std::string &s,int cursor) {
        CalcNaturalViewport vp{};
        calcNaturalRender(&d,s.c_str(),cursor,-1,-1,3,Top,248,37,UI_COL_INK,false,&vp);
        return std::pair<int,int>{vp.caret_x+vp.x,vp.caret_y+vp.y};
    };
    for (const std::string &s: std::vector<std::string>{"3^2!","3^2 !","2^(3)!","2^(3)  !","2^(3)[0]","2^(3) ^4","2^2(3+4)","2^(3)(4)","2^(3)**4","2^2 ** 3","2^2 x","2^2pi"}) {
        int exp=s.find('^')+1;
        if (s[exp]=='(') ++exp;
        assert(caret(s,0).second==caret(s,exp).second);
    }
    assert(caret("(3^2)!",1).second>caret("(3^2)!",3).second);
    assert(caret("2^(3!)",0).second>caret("2^(3!)",3).second);
    for (const std::string &s:std::vector<std::string>{
            "x^3","x^n","e^x","x^alpha","x^12","x^1.25","x^1e-2","x**3","x**(theta)"}) {
        const auto at=s.find_first_of("^*")+1;
        const int exponent=int(at + (s[at]=='*') + (s.back()==')'));
        assert(caret(s,0).second>caret(s,exponent).second);
    }
    auto atomic=[&](const char *s,int start,int end) {
        const int n=std::strlen(s);
        assert(CalcNaturalEdit::horizontal(s,start,1,n)==end);
        assert(CalcNaturalEdit::horizontal(s,end,-1,n)==start);
        assert(CalcNaturalEdit::backspaceBytes(s,end)==end-start);
        for (int i=start+1;i<end;++i) assert(caret(s,i)==caret(s,end));
    };
    atomic("theta+2",0,5); atomic("1!=2",1,3); atomic("1>=2",1,3);
    atomic("x<=alpha",1,3); atomic("x<=alpha",3,8);
    atomic("a->b",1,3); atomic("a:=b",1,3); atomic("Delta-infinity",0,5);
    assert(CalcNaturalEdit::backspaceBytes("x^2",3)==2);
    assert(CalcNaturalEdit::backspaceBytes("x**3",4)==3);
    assert(!CalcNaturalEdit::backspaceBytes("x^23",3));
    assert(!CalcNaturalEdit::backspaceBytes("`theta`",6));
    assert(!CalcNaturalEdit::backspaceBytes("\"x<=y\"",4));
    assert(!CalcNaturalEdit::backspaceBytes("alphabeta",5));
    assert(CalcNaturalEdit::firstRequired("int(x,x,,4)")==8);
    assert(CalcNaturalEdit::nextSlot("sum(,x,,9)",4)==7);
    assert(CalcNaturalEdit::move("root(27,3)",9,1)>=5);
    assert(CalcNaturalEdit::move("surd(27,3)",9,1)>=5);
    assert(CalcNaturalEdit::move("comb(5,2)",5,1)==7);
    const char *tall[]={"abs(((3)/(4)))","root(((3)/(4)),5)","surd(-27,3)",
        "((1)/(2))^2","((3)/(2))!","sqrt(((3)/(4)))","[1,((2)/(3))]",
        "[[1,2],[3,sqrt(2)]]","{1,((2)/(3))}","comb(5,2)","logb(((1)/(4)),2)",
        "int(((1)/(2))*x,x,-1,1)","sum(x^2,x,1,10)","product(x,x,1,5)",
        "limit(sin(x)/x,x,0)","diff(x^3,x,2)","sum(,x,,8)"};
    for (auto s:tall) for (int i=0;i<=int(std::strlen(s));++i) {
        replay(d,s,i,-1,-1,v);
        replay(d,s,i,i+1<=int(std::strlen(s)) ? i+1 : -1,-1,v);
    }
    // Local caret movement in a rich expression commits strictly fewer
    // pixels than rerasterizing the live expression bounds.
    CalcNaturalViewport rich{};
    calcNaturalRender(&d,"abs(((1234)/(999)))+theta",7,-1,-1,3,Top,248,37,UI_COL_INK,true,&rich);
    calcNaturalRender(&d,"abs(((1234)/(999)))+theta",8,-1,-1,3,Top,248,37,UI_COL_INK,true,&rich,true);
    assert(wireW<=12 && ymax-ymin+1<=12);
    std::printf("Rich stationary caret transfer: %ux%u\n",wireW,ymax-ymin+1);
    // Slot colors never create threshold-black ghost strokes to the left.
    calcNaturalRender(&d,"((72)/())",7,-1,-1,3,Top,248,37,UI_COL_INK,true,&v);
    assert(v.caret_h==8);
    assert(d.pixelAt(v.caret_x,v.caret_y+2)==UI_COL_INK);
    for (int y=v.caret_y;y<v.caret_y+v.caret_h;++y)
        assert(d.pixelAt(v.caret_x-2,y)==UI_COL_WHITE);
    assert(d.pixelAt(v.caret_x+1,v.caret_y+2)==UI_COL_MATH_SLOT_ACTIVE);
    puts("PASS symbols, atomic editing, expanded algebra, clean denominator and dependency highlighting");
    // '+' has the axis at row 6/3 of the native 12px/8px faces.
    // Both ASCII/fast and rich paths must align the translated minus and
    // multiplication dot with it in actual framebuffer ink, not bounds.
    auto checkAxis=[&](const char *s,int slot,int anchor,int left,int h) {
        CalcNaturalViewport q{};
        calcNaturalRender(&d,s,slot,anchor,-1,3,Top,248,37,UI_COL_INK,false,&q);
        assert(q.caret_h==h);
        const int axis=q.caret_y+(h==12 ? 6 : 3);
        for (int offset:{6,18,30,42}) {
            unsigned n=0;
            for (int x=left+offset;x<left+offset+6;++x) n+=d.pixelAt(x,axis)==UI_COL_INK;
            assert(n>0);
            if (offset==18 || offset==30) {
                unsigned above=0,below=0;
                for (int x=left+offset;x<left+offset+6;++x) {
                    above+=d.pixelAt(x,axis-1)==UI_COL_INK;
                    below+=d.pixelAt(x,axis+1)==UI_COL_INK;
                }
                assert(above==(offset==30 ? 2U : 0U) && !below);
            }
        }
    };
    checkAxis("1+2-3*4/5",0,-1,6,12);
    checkAxis("1+2-3*4/5",0,9,6,12);
    checkAxis("sqrt(1+2-3*4/5)",5,-1,14,12);
    checkAxis("((1+2-3*4/5)/(1))",2,-1,9,8);
    auto posed=[&](const char *text,int pos) {
        CalcNaturalViewport q{};
        calcNaturalRender(&d,text,pos,-1,-1,3,Top,248,37,UI_COL_INK,false,&q);
        return q;
    };
    auto exitGap=[&](const char *text,int inner,int exit,int gap,bool sameBaseline) {
        const auto a=posed(text,inner), b=posed(text,exit);
        if (!(a.caret_h>0 && b.caret_h>0 && b.caret_x-a.caret_x==gap))
            std::fprintf(stderr,"%s %d→%d: pixel gap %d, expected %d\n",
                         text,inner,exit,b.caret_x-a.caret_x,gap);
        assert(a.caret_h>0 && b.caret_h>0 && b.caret_x-a.caret_x==gap);
        if (sameBaseline) assert(a.caret_y==b.caret_y && a.caret_h==b.caret_h);
    };
    exitGap("int(2,x)",7,8,3,true);
    exitGap("int(2,x,0,1)",7,12,3,true);
    exitGap("sum(2,x,1,3)",5,12,3,true);
    exitGap("product(2,x,1,3)",9,16,3,true);
    exitGap("diff(2,x,2)",6,11,3,true);
    exitGap("limit(2,x,0)",7,12,3,true);
    exitGap("sqrt(2)",6,7,4,true);
    exitGap("sqrt(sqrt(2))",11,12,4,true);
    exitGap("sqrt(sqrt(2))",12,13,4,true);
    exitGap("((sqrt(2))/(1))",8,9,3,true);
    exitGap("(2)",2,3,6,true);
    const auto powerInner=posed("2^(3)",4), powerOuter=posed("2^(3)",5), bare=posed("2^3",3);
    assert(powerOuter.caret_x-powerInner.caret_x==4 && powerOuter.caret_y>powerInner.caret_y);
    assert(bare.caret_x==powerOuter.caret_x && bare.caret_y==powerOuter.caret_y);
    const auto fractionInner=posed("((1)/(2))",7), fractionOuter=posed("((1)/(2))",9);
    assert(fractionOuter.caret_x-fractionInner.caret_x==6 && fractionOuter.caret_y<fractionInner.caret_y);
    puts("PASS structural exit/body and adjacent nesting, compact exits, and honest single-position bare powers");
    auto landing=[](const char *text,int from,int dir,int lo,int hi,int first,int last) {
        const int to=calcNaturalVerticalTarget(text,from,-1,dir,lo,hi);
        if (to<first || to>last) std::fprintf(stderr,"GEOMETRY %s %d,%d scope %d-%d: %d not in %d-%d\n",
             text,from,dir,lo,hi,to,first,last);
        assert(to>=first && to<=last);
    };
    landing("int(123,x,123,567)",6,-1,1,17,14,17);
    landing("int(123,x,123,567)",6,+1,1,17,10,13);
    landing("int(123,x,123,567)",15,+1,1,17,10,13); // column beats the far right
    landing("int(123,x,123,567)",15,+1,4,7,4,7); // caller can require a sibling
    landing("int(123,x,123,567)",11,-1,1,17,4,7);
    landing("int(x,x,,)",5,-1,1,9,9,9); // empty upper is a real caret
    landing("int(x,x,,)",5,+1,1,9,8,8); // as is empty lower
    landing("sum(123,x,12,456)",7,-1,1,16,13,16);
    landing("product(123,x,12,456)",11,+1,1,20,14,16);
    landing("root(123,3)",7,-1,1,10,9,10);
    landing("((12345)/(67))",4,+1,1,13,10,12);
    landing("((12345)/(67))",11,-1,1,13,2,7);
    landing("x^(42)",6,-1,0,6,5,5);
    landing("x^(42)",5,+1,0,6,6,6);
    landing("x^42",4,-1,0,4,3,3); // no phantom bare exponent end
    landing("int(x,x,0,1)+2^(3)",5,-1,1,11,10,11);
    assert(calcNaturalVerticalTarget("12\n3456",6,2,-1)==2);
    assert(calcNaturalVerticalTarget("12\n3456",2,2,+1)==5);
    assert(calcNaturalVerticalTarget("12\n3456",2,2,+1,3,7)==5);
    assert(calcNaturalVerticalTarget("12\n3456",6,2,-1,0,2)==2);
    assert(calcNaturalVerticalTarget("12+3456",2,-1,+1)==-1);
    puts("PASS shared scoped vertical projection, visible blank slots, scripts, and equation-line geometry");
    auto testTarget=[](const char *text,int target) {
        const int end=std::strlen(text);
        assert(CalcNaturalEdit::backspaceTarget(text,end,end)==target);
    };
    testTarget("sqrt(49)",7);
    testTarget("sqrt(sqrt(16))",12);
    testTarget("((1)/(23))",8);
    testTarget("abs()",4);
    testTarget("sum(1,x,\n,2)",11);
    {
        char malformed[]="((1\n)/())";
        int at=7;
        assert(!CalcNaturalEdit::unwrap(malformed,at));
    }
    testTarget("\"sqrt(49)\"",10);
    assert(CalcNaturalEdit::backspaceTarget("sum(23,x,1,4)",7,13)==6);
    assert(CalcNaturalEdit::backspaceBytes("x^alpha+2",7)==6);
    assert(CalcNaturalEdit::backspaceBytes("x**pi",5)==4);
    assert(CalcNaturalEdit::backspaceBytes("x^3!=4",3)==2);
    puts("PASS Natural DEL targets, symbol axis in plain/rich and compact slot");
    const char *slots[]={"1","12345","12345678901234","x-12","abc","pi","infinity","pi+x","1+infinity","infinity-pi","oo+inf"};
    unsigned checks=0;
    for (auto a:slots) for (auto b:slots) {
        const std::string s=std::string("((")+a+")/("+b+"))";
        int lower=int(2+strlen(a)+3);
        for (int dir:{-1,1}) {
            int source=dir>0?2:lower,sourceEnd=source+strlen(dir>0?a:b);
            int target=dir<0?2:lower,targetEnd=target+strlen(dir<0?a:b);
            for (int pos=source;pos<=sourceEnd;++pos) {
                int span;
                if (calcConstantAcross(s.c_str(),s.size(),pos,&span)>=0) continue;
                int x=caret(s,pos).first;
                int best=-1,dist=10000;
                for (int k=target;k<=targetEnd;++k) {
                    if (calcConstantAcross(s.c_str(),s.size(),k,&span)>=0) continue;
                    int v=std::abs(caret(s,k).first-x);
                    if (v<dist) {dist=v; best=k;}
                }
                assert(CalcNaturalEdit::move(s.c_str(),pos,dir)==best);
                ++checks;
            }
        }
    }
    printf("PASS %u cross-field moves against actual rendered caret pixels; factorial binding\n",checks);
    std::string deep="x";
    for (int i=0;i<21;++i) deep="("+deep+")/(x)";
    assert(deep.size() <= 191);
    for (int i=0;i<=int(deep.size());++i) replay(d,deep.c_str(),i,-1,-1,v);
    std::string wide(191,'3');
    replay(d,wide.c_str(),191,170,-1,v); assert(v.x>800);
    replay(d,wide.c_str(),0,-1,-1,v); assert(!v.x);
    calcNaturalRender(&d,"12",2,-1,-1,3,Top,248,37,UI_COL_INK,true,&v);
    calcNaturalRender(&d,"123",3,-1,-1,3,Top,248,37,UI_COL_INK,true,&v,true);
    assert(wireW<=12 && ymax-ymin+1==12);
    std::printf("Plain tail append transfer: %ux%u (previous full panel: 248x37)\n",wireW,ymax-ymin+1);
    uint8_t before[sizeof fb]; std::memcpy(before,fb,sizeof fb);
    calcNaturalRender(&d,"123",3,-1,-1,3,Top,248,37,UI_COL_INK,true,&v);
    assert(!memcmp(before,fb,sizeof fb));
    puts("Natural view: real packed pixels, viewport, caret restore and history isolation PASS");
}
