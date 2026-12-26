#pragma once
#include "AnalysisFreq.h"
#include <string.h>
// Bounded real polynomial sources for ordinary electronics and control coursework.
// A zero/pole must be an explicitly enabled factor, not inferred from its value.
namespace study {namespace sources {
enum Kind:uint8_t {Zpk,Cascade,Pid,Count};
struct Draft {
    char field[7][16]; // ZPK K,z1..3,p1..3; Cascade K,tau1..3; PID Kp,Ki,Kd,Tf,Tp
    uint8_t flags; // ZPK: bits 0..1 zero count; 2..3 pole count; 4/5 conjugate pairs
};
inline void init(Draft &v,Kind k) {
    memset(&v,0,sizeof(v));
    for(auto &s:v.field)strcpy(s,"0");
    if(k==Zpk){strcpy(v.field[0],"1");for(unsigned i=1;i<7;++i)strcpy(v.field[i],"-1");v.flags=4;}
    if(k==Cascade){strcpy(v.field[0],"1");strcpy(v.field[1],"1");}
    if(k==Pid){strcpy(v.field[0],"1");strcpy(v.field[3],"0.1");strcpy(v.field[4],"1");strcpy(v.field[5],"1");strcpy(v.field[6],"0.707");}
}
inline bool multiply(const double (&a)[4],const double (&b)[4],double (&out)[4]) {
    int iMax=sys::order(a),jMax=sys::order(b);
    double p[4]={};
    if(iMax+jMax>3)return false;
    for(int i=0;i<=iMax;++i)for(int j=0;j<=jMax;++j) {
        double v=a[i]*b[j];
        if(!isfinite(v)||(a[i]!=0&&b[j]!=0&&v==0))return false;
        p[i+j]+=v;if(!isfinite(p[i+j]))return false;
    }
    memcpy(out,p,sizeof(p));return true;
}
inline unsigned rootCount(uint8_t f,bool poles){return (f>>(poles?2:0))&3;}
inline bool pairEnabled(uint8_t f,bool poles){return rootCount(f,poles)>=2&&(f&(poles?32:16));}
inline bool activeSlot(uint8_t f,unsigned i) {return i==0||(i<=3?i<=rootCount(f,false):i-3<=rootCount(f,true));}
inline void cycleCount(Draft &v,bool poles) {
    const unsigned shift=poles?2:0,n=(rootCount(v.flags,poles)+1)&3;
    v.flags=(v.flags&~(3u<<shift))|(n<<shift);
    if(n<2)v.flags&=~(poles?32u:16u);
}
inline void togglePair(Draft &v,bool poles) {
    const unsigned shift=poles?2:0;
    if(rootCount(v.flags,poles)<2)v.flags=(v.flags&~(3u<<shift))|(2u<<shift);
    v.flags^=poles?32u:16u;
}
inline bool rootPoly(double gain,const double *roots,unsigned n,bool pair,double (&out)[4]) {
    out[0]=gain;out[1]=out[2]=out[3]=0;
    for(unsigned i=0;i<n;) {
        double f[4]={-roots[i],1,0,0};
        if(pair&&i==n-2) {
            const double a=roots[i],b=roots[i+1];
            if(!(b>0))return false;
            f[0]=a*a+b*b;f[1]=-2*a;f[2]=1;i+=2;
        } else ++i;
        if(!multiply(out,f,out))return false;
    }
    return true;
}
inline bool zpk(const double (&v)[7],uint8_t flags,sys::Model &out) {
    if(flags&~63u)return false;
    sys::Model m{};
    if(!rootPoly(v[0],v+1,rootCount(flags,false),pairEnabled(flags,false),m.b)||
       !rootPoly(1,v+4,rootCount(flags,true),pairEnabled(flags,true),m.a)||
       !sys::valid(m))return false;
    out=m;return true;
}
inline bool cascade(const double (&v)[7],sys::Model &out) {
    sys::Model m{};m.a[0]=1;m.b[0]=v[0];
    for(unsigned i=1;i<4;++i) {
        if(v[i]<0)return false;
        double q[4]={1,v[i],0,0};
        if(!multiply(m.a,q,m.a))return false;
    }
    if(!sys::valid(m))return false;
    out=m;return true;
}
inline bool pid(const double (&v)[7],sys::Model &out,bool second=false) {
    // Ideal PI/PD or PID with optional derivative filter, followed by a
    // first-order plant. Do not introduce an artificial pole for Ki=0 or
    // a filter for Kd=0. Tp>0 gives a proper complete model.
    const double kp=v[0],ki=v[1],kd=v[2],tf=kd!=0?v[3]:0,tp=v[4];
    if(v[3]<0||(!second&&!(tp>0)))return false;
    double plant[4]={1,tp,0,0};
    if(second){const double wn=v[5],zeta=v[6];if(!(wn>0)||zeta<0||!isfinite(wn)||!isfinite(zeta))return false;
        plant[1]=2*zeta/wn;plant[2]=1/(wn*wn);
        // Integral plus nonzero derivative filter and second-order plant
        // is order four. Keep the established cubic analysis budget.
        if(ki!=0&&tf!=0)return false;
    }
    sys::Model m{};
    if(ki!=0){m.a[1]=1;m.a[2]=tf;m.b[0]=ki;m.b[1]=kp+ki*tf;m.b[2]=kp*tf+kd;}
    else {m.a[0]=1;m.a[1]=tf;m.b[0]=kp;m.b[1]=kp*tf+kd;}
    if(!multiply(m.a,plant,m.a)||!sys::valid(m))return false;
    out=m;return true;
}
} }
