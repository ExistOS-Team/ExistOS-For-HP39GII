#include "CalcTraceLine.h"
#include "CalcDecimal.h"
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
namespace trace_line {
static bool literal(double v,char (&out)[32],unsigned digits,bool copy){
    if(!isfinite(v)||(copy&&v&&fabs(v)<DBL_MIN))return false;
    calc_decimal::format(out,v,digits);
    if(copy&&!strchr(out,'.')&&!strchr(out,'e'))strcat(out,".0");
    return true;
}
// Use a reciprocal only when representable at Calc precision. An almost
// vertical normal is x=x0-m*(y-y0), not an overflow disguised as x=x0.
bool equation(const Frame &f,char *out,size_t cap,bool copy){
    if(!out||!cap||f.error||!isfinite(f.m))return false;
    const bool sideways=f.normal&&(fabs(f.m)<1.||fabs(f.m)>1./DBL_MIN);
    const char lhs=sideways?'x':'y',ind=sideways?'y':'x';
    const double m=!f.normal?f.m:sideways?-f.m:-1./f.m;
    const double base=sideways?f.y:f.x,height=sideways?f.x:f.y;
    char slope[32],a[32],b[32],term[76];int k;
    if(!literal(height,b,copy?17:7,copy))return false;
    if(m==0)k=snprintf(out,cap,"%c=%s",lhs,b);
    else{
        if(!literal(m,slope,copy?(f.chain?17:10):7,copy)||
           !literal(base,a,copy?17:7,copy))return false;
        if(base==0)snprintf(term,sizeof(term),"%c",ind);
        else snprintf(term,sizeof(term),"(%c%c%s)",ind,base<0?'+':'-',a+(a[0]=='-'));
        char leading[34];if(m==1)leading[0]=0;else if(m==-1)strcpy(leading,"-");
        else snprintf(leading,sizeof(leading),"%s*",slope);
        k=snprintf(out,cap,"%c=%s%s%s%s",lhs,leading,term,
            height==0?"":height<0?"-":"+",height==0?"":b+(b[0]=='-'));
    }
    return k>=0&&size_t(k)<cap;
}
// Intersect the infinite world-space line with the four real viewport
// edges. Choosing extrema among accepted edges avoids division by an
// almost-zero direction, overflow endpoints and duplicate corner hits.
bool segment(const Frame &f,double left,double right,double bottom,double top,Point &a,Point &b){
    if(f.error||!isfinite(f.m)||!isfinite(f.x)||!isfinite(f.y)||!(right>left)||!(top>bottom))return false;
    const double dx=f.normal?-f.m:1.,dy=f.normal?1.:f.m;
    bool got=false;
    auto add=[&](double x,double y){
        if(!(x>=left&&x<=right&&y>=bottom&&y<=top))return;
        if(!got){a=b={x,y};got=true;return;}
        if(x<a.x||(x==a.x&&y<a.y))a={x,y};
        if(x>b.x||(x==b.x&&y>b.y))b={x,y};
    };
    if(dx){const double slope=dy/dx;add(left,f.y+(left-f.x)*slope);add(right,f.y+(right-f.x)*slope);}
    if(dy){const double inverse=dx/dy;add(f.x+(bottom-f.y)*inverse,bottom);add(f.x+(top-f.y)*inverse,top);}
    return got&&(a.x!=b.x||a.y!=b.y);
}
}
