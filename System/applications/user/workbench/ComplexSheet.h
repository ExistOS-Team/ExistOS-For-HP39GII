#pragma once
#include "ComplexMath.h"
#include <stdio.h>
#include <string.h>

namespace plane {
// Decimal supplies parse(text,double&) and format(char[32],value).
// The platform controls symbols, exponent syntax and decimal formatting.
template<class Decimal> struct Sheet {
    Operand src[2];
    char raw[4][24];
    XY z;
    Action op;
    Why why;
    uint8_t focus,output;
    bool visible,fresh,degrees;
    void init(bool deg) {
        strcpy(raw[0],"3");strcpy(raw[1],"4");
        strcpy(raw[2],"1");strcpy(raw[3],"-2");
        op=Action::Convert;fresh=true;degrees=deg;
    }
    unsigned fields() const {return binary(op)?4:2;}
    void action(Action k) {
        op=k;fresh=true;why=Why::OK;
        if (focus>=fields()) focus=0;
    }
    void move(bool back) {
        const unsigned n=fields();
        focus=uint8_t((focus+(back?n-1:1))%n);fresh=true;why=Why::OK;
    }
    void changed() {
        src[focus/2].change(focus%2);why=Why::OK;
    }
    void clear() {
        raw[focus][0]=0;fresh=true;changed();
    }
    bool load(unsigned i) {
        Operand &a=src[i];
        if (a.ready) return true;
        double p[2]={0,0};
        for (unsigned j=0;j<2;++j) {
            const unsigned index=2*i+j;
            if (!a.exact[j] && !Decimal::parse(raw[index],p[j])) {
                focus=uint8_t(index);why=Why::Number;return false;
            }
        }
        unsigned bad=0;
        why=a.read(p,degrees,bad);
        if (why==Why::OK) return true;
        focus=uint8_t(i*2+bad);return false;
    }
    void toggle() {
        fresh=true;why=Why::OK;
        const unsigned i=focus/2;
        if (!load(i)) return;
        auto &a=src[i];
        Operand next=a;
        next.flip(degrees);
        char v[2][32];
        for (unsigned j=0;j<2;++j) {
            Decimal::format(v[j],next.preview[j]);
            if (!*v[j] || strlen(v[j])>=sizeof(raw[0])) {
                why=Why::Scale;return;
            }
        }
        a=next;
        for (unsigned j=0;j<2;++j) strcpy(raw[2*i+j],v[j]);
    }
    void run() {
        fresh=true;visible=false;why=Why::OK;
        if (!load(0) || (binary(op) && !load(1))) return;
        why=eval(op,src[0].z,binary(op)?src[1].z:XY{},z);
        if (why==Why::Zero) focus=binary(op)?2:0;
        visible=why==Why::OK;output=0;
    }
    void select(bool back) {
        output=uint8_t((output+(back?4:1))%5);why=Why::OK;
    }
    void single(unsigned j,char (&v)[32]) const {
        Decimal::format(v,j==1?z.x:j==2?z.y:j==3?z.modulus():z.phase(degrees));
    }
    bool write(char (&dest)[192]) {
        if (!visible) return false;
        if (output==4 && z.zero()) {why=Why::NoArg;return false;}
        char a[32],b[32];
        if (output) {single(output,a);strcpy(dest,a);return true;}
        single(1,a);
        if (z.y==0) strcpy(dest,a);
        else {
            Decimal::format(b,fabs(z.y));
            if (z.x==0) snprintf(dest,sizeof(dest),"%s%s*i",z.y<0?"-":"",b);
            else snprintf(dest,sizeof(dest),"%s%c%s*i",a,z.y<0?'-':'+',b);
        }
        return true;
    }
    const char *operation() const {
        static const char *const names[]={"Convert A","A + B","A - B","A x B","A / B",
                                         "Conjugate A","1 / A","A^2","sqrt(A)"};
        return names[unsigned(op)];
    }
    const char *message() const {
        static const char *const msg[]={
            "", "Complete this field", "Check scale (0 or 1e-45 to 1e45)",
            "Radius cannot be negative", "Use at most 1000 revolutions",
            "Cannot divide by zero", "Zero has no argument"};
        return msg[unsigned(why)];
    }
};
} // namespace plane
