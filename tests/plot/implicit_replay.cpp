// Optional byte oracle: build this file twice with the old/new calculator
// header directories. Redirect stdout to sha256sum (see docs/DEVICE_VALIDATION.md).
#include <CalcPlotRpn.h>
#include <cassert>
#include <cstdio>
#include <initializer_list>

int main() {
   CalcPlotData out;
   int count=0;
   for (const char *expr : {"x^2+y^2=1","sin(x)+cos(y)=0.5","x=2","y^2=1",
       "y^2-x^2=1","x^2/y=1","sqrt(x)+y=1","y=x+sin(y)",
       "sin(x*y)=0.2","tan(x)+y=0","exp(y)*cos(x)=1","1/x+y=2",
       "sqrt(x*y)-x=1","sqrt(y-x)+y=0","x^2+y^2=0","x=0","x*y=0",
       "x*y=0.001","x=-y","x^2-2*x*y+y^2=1","sin(x)=cos(y)",
       "cos(x+y)=0.3","(x+y)^3=x-y","ln(x)-ln(y)=1",
       "(x^2+y^2-1)^3=x^2*y^3","x^2+y^2=1e-300","(x-y)*1e-320=0",
       "1/(x+y)=0","1/x=y","x=1/y","1/(x*y)=1","x^2+y^2=1e290",
       "sin(5*x)=cos(7*y)","x=x","x=-0","0*x+y=0","x=4","x^2+y^2=4"}) {
       char work[CALC_EXPR_MAX + 5];
       bool implicit;
       assert(preparePlotEquation(expr,work,sizeof(work),&implicit) && implicit);
       uint8_t ops[128], args[128];
       double constants[24];
       RpnCompiler p{};
       p.p=work; p.allow_y=true;
       p.out_op=ops; p.out_arg=args; p.out_consts=constants;
       p.max_ops=128; p.max_consts=24;
       assert(p.parseAll());
       for(bool deg : {false,true}) {
           CalcRpnImplEvalFn fn{ops,args,constants,p.len,deg};
           for(int i=0;i<80;i++) {
               double a=i==0?-6.5:i==1?-6.0:i==2?-1.0:-5.5+i*.0542;
               double b=i<=2?-a:5.25+i*.0878;
               double c=i==1?-2.5:i==0?-3.125:-4.85+i*.075;
               double d=i<2?-c:2.5+i*.136;
               if(i>=76){ a*=1e144;b*=1e144;c*=1e144;d*=1e144; }
               if(i>=72&&i<76){ a*=1e-155;b*=1e-155;c*=1e-155;d*=1e-155; }
               bool ok=rasterizeRpnField(fn,CalcNeverAbortFn{},a,b,c,d,&out);
               assert(ok && out.implicit_bits);
               fwrite(&out.valid,1,1,stdout);
               fwrite(&out.y_min_auto,4,1,stdout);fwrite(&out.y_max_auto,4,1,stdout);
               fwrite(out.implicit_bits,1,CALC_PLOT_IMPL_BYTES,stdout);
               count++;
           }
       }
   }
   fprintf(stderr,"%d scenes\n",count);
   return ferror(stdout) || count != 6080;
}
