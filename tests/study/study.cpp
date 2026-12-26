#include "Programmer.h"
#include <cassert>
#include <cstdio>
#include <cinttypes>
#include <initializer_list>

using namespace study;
static uint64_t seed=UINT64_C(9463911378191);
static uint64_t random64() {
    seed^=seed<<13; seed^=seed>>7; seed^=seed<<17; return seed;
}
using Z=__int128;
using U=unsigned __int128;
static Z signedValue(const Word &w,uint64_t n) {
    const Z range=Z(1)<<w.width;
    return w.signedView && Z(n)>=range/2 ? Z(n)-range : Z(n);
}
static void bits() {
    size_t arithmetic=0,words=0;
    for (uint8_t width : {8,16,32,64}) for (int sg : {0,1}) {
        const U range=U(1)<<width;
        const uint64_t m=uint64_t(range-1);
        const uint64_t h=uint64_t(range>>1);
        const uint64_t edges[]={0,1,2,h-1,h,h+1,m-1,m,8,9,10,11,15,16,17,28};
        for (int r=0;r<(width==8 ? 65536 : 5000);++r) {
            const uint64_t a=width==8 ? r/256 : r<256 ? edges[r/16] : random64() & m;
            const uint64_t b=width==8 ? r%256 : r<256 ? edges[r%16] : random64() & m;
            Word w={};
            w.value=a; w.width=width; w.signedView=sg;
            const Z x=signedValue(w,a), y=signedValue(w,b);
            assert(w.mask()==m && w.negative(a)==(x<0));
            for (int k=1;k<=7;++k) {
                const Op op=Op(k);
                Word z=w;
                assert(z.queue(op)==Error::None && z.finish()==Error::Operand);
                z.value=b;z.rhs=true;
                if (op==Op::Div && b==0) {
                    assert(z.finish()==Error::Undefined && !z.value && z.lhs==a);
                    z.cancel();assert(z.value==a);continue;
                }
                const U expected=op==Op::And ? U(a&b) : op==Op::Or ? U(a|b) :
                    op==Op::Xor ? U(a^b) : op==Op::Add ? U(x+y) : op==Op::Sub ?
                    U(x-y) : op==Op::Mul ? U(a)*b : U(x/y);
                assert(z.finish()==Error::None && z.value==expected%range);
                ++arithmetic;
            }
            Word z=w;
            z.unary('>'); assert(z.value==(U(x<0 ? (x-1)/2 : x/2)%range));
            z=w;z.unary('<'); assert(z.value==U(2*x)%range);
            z=w;z.unary('~'); assert(z.value==m-a);
            z=w;z.unary('-'); assert(z.value==U(-x)%range);
            z=w;z.widthNext();assert(z.value==U(x)%(U(1)<<z.width));
            if (width==8 && (r%256)) continue;
            for (int row=0;row<4;++row) {
                char text[65]; w.text(row,text);
                const char *p=text;
                z=w;z.row=row;z.fresh=true;z.value=0;
                if (*p=='-') { assert(!row && x<0);z.unary('-');++p; }
                if (row) assert(strlen(p)==size_t((width+(row==1?3:row==2?2:0))/(row==1?4:row==2?3:1)));
                assert(*p);
                U rebuilt=0;
                for (;*p;++p) {
                    unsigned v=*p<='9'? *p-'0':*p-'A'+10;
                    assert(v<z.radix());
                    rebuilt=rebuilt*z.radix()+v;
                    assert(z.digit(v)==Error::None);
                }
                assert(rebuilt==(!row&&x<0 ? U(-x) : U(a)));
                assert(z.value==a);
                assert(z.digit(z.radix())==Error::Digit && z.value==a);
                ++words;
            }
        }
        Word w={};
        w.width=width;w.value=sg?h-1:m;w.signedView=sg;
        assert(w.digit(0)==Error::Width && w.value==(sg?h-1:m));
    }
    printf("Pass: %zu binary operations, %zu full register text round trips\n",arithmetic,words);
}

// Independent reference converts by the displayed unit IDs via SI watts
// using long double. A dimensionless ratio is never an absolute dBm level.
static bool logPair(const Family &f,const Measure &a,const Measure &b){
    return !strcmp(f.name,"Power ratio")||!strcmp(f.name,"Voltage ratio")||
           (!strcmp(f.name,"Power")&&(a.id[0]=='d'||b.id[0]=='d'));
}
static Error levelReference(const Family &f,const Measure &a,const Measure &b,double in,long double &out){
    const bool ratio=strcmp(f.name,"Power")!=0;
    const bool fromLog=a.id[0]=='d',toLog=b.id[0]=='d';
    const long double scale=!strcmp(f.name,"Voltage ratio")?20.L:10.L;
    const long double refA=!strcmp(a.id,"dBm")?.001L:1.L,refB=!strcmp(b.id,"dBm")?.001L:1.L;
    if(!strcmp(a.id,b.id))out=in;
    else if(fromLog&&toLog){out=(long double)in+scale*log10l(refA/refB);}
    else if(fromLog){out=refA*powl(10.L,(long double)in/scale)/(ratio?1.L:(long double)b.factor);
        if(out==0)return Error::Range;}
    else if(toLog){if(!(in>0))return Error::Undefined;
        out=scale*log10l((long double)in*(ratio?1.L:(long double)a.factor)/refB);}
    else out=(long double)in*a.factor/b.factor;
    if(!isfinite(out)||fabsl(out)>DBL_MAX||(out!=0&&fabsl(out)<DBL_MIN))return Error::Range;
    return Error::None;
}
static void quantities() {
    size_t count=0,units=0;
    const double v[]={0,1,-1,1e-90,1e90,-20.5,1000,12345678.90123};
    for (unsigned k=0;k<countOf(families);++k) {
        auto &f=families[k];units+=f.n;
        for (unsigned i=0;i<f.n;++i) {
            if (f.units[i].giacUnit) {
                char qbuf[48];
                assert(f.units[i].giacUnit[0]=='_');
                assert(formatQuantity("5",f.units[i],true,qbuf,sizeof(qbuf)) && strstr(qbuf,f.units[i].giacUnit));
                assert(formatQuantity("5",f.units[i],false,qbuf,sizeof(qbuf)) && !strcmp(qbuf,"5"));
            }
        }
        for (unsigned i=0;i<f.n;++i) for (unsigned j=0;j<f.n;++j) {
            assert(f.units[i].factor>0 && strlen(f.units[j].id)<=11);
            for (double x:v) {
                double y=99,z=41;
                if(logPair(f,f.units[i],f.units[j])){
                    long double expected=0;const Error target=levelReference(f,f.units[i],f.units[j],x,expected);
                    assert(convert(k,i,j,x,y)==target);
                    if(target!=Error::None){assert(y==99);continue;}
                    if(i==j)assert(x==y);
                    else if(f.units[j].id[0]=='d')assert(fabsl(y-expected)<=2e-12L*(1+fabsl(expected)));
                    else assert(fabsl(y-expected)<=5e-13L*fabsl(expected));
                    assert(convert(k,j,i,y,z)==Error::None);
                    assert(fabs(z-x)<=1e-12*(1+fabs(x)));
                    ++count;continue;
                }
                if (k==1 && i==2 && x<0) {
                    assert(convert(k,i,j,x,y)==Error::Absolute && y==99);
                    continue;
                }
                assert(convert(k,i,j,x,y)==Error::None);
                if (i==j) assert(y==x);
                assert(convert(k,j,i,y,z)==Error::None);
                assert(fabs(x-z)<=5e-14*(1+fabs(x))+(k==1?2e-13:0));
                if (k!=1) {
                    const long double ref=(long double)x*f.units[i].factor/f.units[j].factor;
                    assert(fabsl(ref-y)<=4e-16L*fabsl(ref));
                }
                ++count;
            }
        }
    }
    double y=99;
    assert(convert(0,6,5,1,y)==Error::None && fabs(y-1.609344)<1e-13);
    assert(convert(1,1,0,32,y)==Error::None && !y);
    assert(convert(1,1,2,-459.67,y)==Error::None && !y);
    assert(convert(1,0,2,-273.15,y)==Error::None && !y);
    assert(convert(1,2,1,273.15,y)==Error::None && y==32.);
    assert(convert(1,0,1,-273.151,y)==Error::Absolute && y==32.);
    assert(convert(0,0,9,DBL_MAX,y)==Error::Range && y==32.);
    assert(convert(0,10,11,DBL_MIN,y)==Error::Range && y==32.);
    assert(convert(countOf(families),0,0,1,y)==Error::Input&&y==32.);
    assert(convert(0,families[0].n,0,1,y)==Error::Input&&y==32.);
    assert(convert(0,0,families[0].n,1,y)==Error::Input&&y==32.);
    assert(convert(9,6,7,0,y)==Error::None&&y==-30); // 0 dBm = -30 dBW
    assert(convert(9,6,3,0,y)==Error::None&&y==1);   // ... = 1 mW
    assert(convert(9,0,6,0,y)==Error::Undefined&&y==1);
    assert(convert(9,0,7,-1,y)==Error::Undefined&&y==1);
    assert(convert(9,7,2,3100,y)==Error::None&&fabs(y/1e304-1)<2e-13);
    double db=0;assert(convert(9,2,7,y,db)==Error::None&&fabs(db-3100)<1e-11);
    assert(convert(9,7,0,-3090,y)==Error::Range); // subnormal is not reusable by the input grammar
    assert(convert(9,7,3,-3090,y)==Error::None&&fabs(y/1e-306-1)<2e-13);
    assert(convert(9,3,7,y,db)==Error::None&&fabs(db+3090)<1e-11);
    for(unsigned g:{18u,19u}){
        const double scale=g==18?10.:20.;
        assert(convert(g,0,1,100,y)==Error::None&&y==scale*2);
        assert(convert(g,1,0,y,db)==Error::None&&db==100.);
        assert(convert(g,0,1,-1,y)==Error::Undefined&&y==scale*2);
        assert(convert(g,0,1,0,y)==Error::Undefined&&y==scale*2);
        assert(convert(g,1,0,-scale*312,y)==Error::Range&&y==scale*2);
        assert(convert(g,1,0,scale*310,y)==Error::Range&&y==scale*2);
    }
    for (auto &c:constants) {
        assert(parseDecimal(c.display,y) && y>0);
        char decPlain[64], decUnit[64], exPlain[64], exUnit[64];
        assert(formatConstant(c,false,false,decPlain,sizeof(decPlain)) && !strcmp(decPlain,c.display));
        assert(formatConstant(c,true,false,exPlain,sizeof(exPlain)) && !strcmp(exPlain,c.expression));
        assert(formatConstant(c,false,true,decUnit,sizeof(decUnit)));
        assert(formatConstant(c,true,true,exUnit,sizeof(exUnit)));
        if (c.giacUnit) {
            assert(c.giacUnit[0]=='_' && strstr(decUnit,c.giacUnit) && strstr(exUnit,c.giacUnit));
        } else {
            assert(!strcmp(decUnit,c.display) && !strcmp(exUnit,c.expression));
        }
    }
    char tight[4];
    assert(!formatConstant(constants[0],false,true,tight,sizeof(tight)));
    for (const char *s:{"-.",".","--2","2.3.4"," 3","0x12","NaN","inf","1e","1e-","1e9999","-3e-900","1 2"})
        assert(!parseDecimal(s,y));
    printf("Pass: %u families, %zu units, %zu conversions, %u constants\n",
            countOf(families),units,count,countOf(constants));
}
int main() {
    quantities(); bits();
}
