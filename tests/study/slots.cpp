#include "SlotPicker.h"
#include <cassert>
#include <cstdio>
#include <string>
using namespace workbook;
static std::string expected(bool m,int i,int x,int y) {
    auto a=(m?"M":"L")+std::to_string(x+1),b=(m?"M":"L")+std::to_string(y+1);
    if (m) {
        static const char *const fn[]={"det","inv","rref","tran","rank","trace",
                                      "eigenvals","eigenvects","lu","qr"};
        if (i<=9) return fn[i]+("("+a+")");
        return a+"*+-"[i-10]+b;
    }
    if (i<2) return (i?"cross(":"dot(")+a+","+b+")";
    if (i==3 || i==4) return a+(i==3?"+":"-")+b;
    return (i==2?"l2norm(":i==5?"sum(":"abs(")+a+")";
}
static Shape shape(unsigned i,bool m) {
    if (i==0 || i>25) return {i,0};
    if (m) return {1+(i-1)/5,1+(i-1)%5};
    return {i,1};
}
static bool valid(bool m,unsigned i,unsigned x,unsigned y) {
    if (x==0 || x>(m?25u:24u)) return false;
    const bool two=m ? i>=10 : i==0 || i==1 || i==3 || i==4;
    if (two && (!y || y>(m?25u:24u))) return false;
    if (!m) return !two || (x==y && (i!=1 || x==3));
    const unsigned r=(x-1)/5,c=(x-1)%5;
    if (i==10) return c==(y-1)/5;
    if (i>10) return x==y;
    if (i==8 || i==9) return r>=c;
    if (i>=2 && i<=4) return true;
    return r==c;
}
int main() {
    unsigned expressions=0,rules=0,validCases=0;
    for(int mode=0;mode<2;++mode) {
        const bool m=mode==1;
        const int n=m?13:7;
        assert(int(Picker::count(m))==n);
        for (int i=0;i<n;++i) {
            Picker p{};p.start(0);p.item=i;
            const auto &item=p.choice(m);
            for(unsigned a=0;a<=26;++a) for(unsigned b=0;b<=26;++b) {
                const bool ok=!item.issue(shape(a,m),shape(b,m),m);
                assert(ok==valid(m,i,a,b));++rules;validCases+=ok;
            }
            for(int x=0;x<9;++x) for(int y=0;y<9;++y) {
                Picker q{};q.start(x);
                assert(q.active && q.a(x)==x && q.b(x)==(x+1)%9 && q.item==0);
                q.other=y;q.item=i;
                uint8_t s=x;
                char buf[32];assert(q.emit(m,s,buf));
                assert(expected(m,i,x,y)==buf);++expressions;
                if (item.two()) {
                    s=q.flip(s);
                    assert(s==y && q.second && q.a(s)==x && q.b(s)==y);
                    assert(q.emit(m,s,buf) && expected(m,i,x,y)==buf);++expressions;
                }
                for (int k=0;k<2*n;++k) {
                    const bool back=k>=n;
                    const int old=q.item;
                    s=q.change(m,s,back);
                    assert(q.item==(old+(back?-1:1)+n)%n && q.a(s)==x && q.b(s)==y);
                    assert(q.choice(m).two() || !q.second);
                    assert(q.emit(m,s,buf) && expected(m,q.item,x,y)==buf);
                    ++expressions;
                }
                assert(q.item==i && !q.second);
                q.other=9;assert(!q.emit(m,s,buf));
            }
        }
    }
    std::printf("Slots: %u generated expressions (including picker cycles), %u shape checks, %u accepted\n",
        expressions,rules,validCases);
}
