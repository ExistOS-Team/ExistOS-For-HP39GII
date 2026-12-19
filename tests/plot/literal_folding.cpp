#include "CalcPlotInverse.h"
#include <cassert>
#include <string>
#include <cstdio>
struct Code {
    unsigned char op[128],arg[128]; double values[24];
    RpnCompiler p{};
    Code(std::string const &s,bool fold,int cap) {
       p.p=s.c_str();p.out_op=op;p.out_arg=arg;p.out_consts=values;p.max_ops=128;p.max_consts=cap;p.allow_y=true;
       assert(p.parseAll());if(fold) foldPlotLiterals(p);
    }
};
int main(){
    unsigned count=0,folded=0;
    for(auto c:{"sqrt(2)","ln(2)","pi/6","1/0","(-1)^0.5","exp(1000)","1e-300*1e-300",
          "1e200+1","-0","sin(45)","atan(1)","1+2*3","tan(90)","(2+3)^3","(1+1e-20)-1"})
    for(auto form:{std::string(c)+"*x+y","x/(("+std::string(c)+")-y)",
         "abs(x-("+std::string(c)+"))","x+("+std::string(c)+")^2"})
    for(int cap:{5,24}){
       Code a(form,false,cap),b(form,true,cap);folded+=b.p.len<a.p.len;
       assert(b.p.len<=a.p.len && b.p.const_cnt<=cap);
       for(double x:{-1e155,-2.,-0.,0.,1e-300,.25,9e90,1e300})
       for(double y:{-3.,-0.,0.,1e-300,2.,1e100})
       for(bool d:{false,true})for(bool audit:{false,true}){
           auto ev=[&](Code &c,double &r){auto&p=c.p;return audit?evalRpnBody<true>(c.op,c.arg,c.values,p.len,x,y,d,&r):evalRpnProgram(c.op,c.arg,c.values,p.len,x,y,d,&r);};
           double r1=0,r2=0;assert(ev(a,r1)==ev(b,r2));assert(!memcmp(&r1,&r2,sizeof(r1)));++count;
       }
    }
    assert(folded>0);printf("PASS %u (value bits, refusal, audited residual), %u shortened programs\n",count,folded);
}
