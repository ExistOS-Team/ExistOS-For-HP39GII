#pragma once
#include <new>
#include <stdlib.h>
namespace study {
template<class T> struct SolverScratch {
    T *p;
    SolverScratch():p(static_cast<T*>(malloc(sizeof(T)))){if(p)new(p) T{};}
    ~SolverScratch(){if(p){p->~T();free(p);}}
    SolverScratch(const SolverScratch&)=delete;
    SolverScratch& operator=(const SolverScratch&)=delete;
};
struct ThreeProgram {
    uint8_t op[64],arg[64];
    double constants[16];
    int n=0,zslot=-1;
    bool deg=false;
    bool parse(const char *raw,bool degrees,bool equation,bool third=true) {
        char text[192];unsigned used=0,eq=0,zs=0;deg=degrees;n=0;zslot=-1;
        const char *marker="987654321.125";
        auto add=[&](const char*s,unsigned k){if(used+k>=sizeof text)return false;memcpy(text+used,s,k);used+=k;text[used]=0;return true;};
        add("(",1);
        for(const char *p=raw;*p;){
            if(*p=='='){if(!equation||eq++||!add(")-(",3))return false;++p;continue;}
            const char *s=p++;
            if(isalpha(*s)||*s=='_'){
                while(isalnum(*p)||*p=='_')++p;
                if(p-s==1&&*s=='z'){if(!third||!add(marker,strlen(marker)))return false;++zs;continue;}
            }
            if(!add(s,p-s))return false;
        }
        if(!add(")",1))return false;
        RpnCompiler c{};c.p=text;c.out_op=op;c.out_arg=arg;c.out_consts=constants;c.max_ops=64;c.max_consts=16;c.allow_y=true;
        if(!c.parseAll(10))return false;
        unsigned found=0;
        for(int i=0;i<c.len;++i){
            if(op[i]==OP_FLOOR||op[i]==OP_CEIL||op[i]==OP_SIGN)return false;
            if(op[i]==OP_CONST&&constants[arg[i]]==987654321.125){++found;zslot=arg[i];}
        }
        if(found!=zs)return false;
        n=c.len;return true;
    }
    bool eval(double x,double y,double z,double &v){
        if(zslot>=0)constants[zslot]=z;
        return n&&auditedRpn(op,arg,constants,n,x,y,deg,&v)&&isfinite(v);
    }
};
struct ExtendedDraft {
    char triple[3][64]={"x+y+z=6","x*y=2","z=3"};
    char seed[3][16]={"0.8","2.1","3"};
    char ode[64]="y";
    char param[5][16]={"0","1","0","1","0.05"}; // x0,y0,z0,end,step
    bool second=false;
    // True accepted refined-step samples, bounded to the graph snapshot limit.
    // The endpoints/estimated differences remain binary64; the compact table
    // has the same binary32 precision as the 2D snapshot.
    float samples[3][24]{};
    double endpoint[2]{},difference[2]{};
    uint8_t rows=0,row=0,resultCount=0,resultFocus=0;
    bool tableMode=false,savedDisplay=false,phaseOK=false;
    void restoreEndpoint(Answers &out) const {out.reset();for(unsigned i=0;i<resultCount;++i)out.append(endpoint[i],difference[i]);}

    template<class Stop> Issue integrate(bool degrees,Answers &out,Stop stop){
        rows=row=resultCount=resultFocus=0;tableMode=savedDisplay=false;phaseOK=false;
        SolverScratch<ThreeProgram> scratch;if(!scratch.p)return Issue::Unstable;
        auto &p=*scratch.p;if(!p.parse(ode,degrees,false,second))return Issue::Parse;
        double a[5];for(unsigned i=0;i<5;++i){if(!second&&i==2){a[i]=0;continue;}if(!parseDecimal(param[i],a[i]))return Issue::Number;}
        double x=a[0],y=a[1],z=a[2],end=a[3],step=a[4];
        if(!isfinite(step)||step<=0||fabs(end-x)/step>512||fabs(x)>1e8||fabs(end)>1e8||!isfinite(y)||!isfinite(z))return Issue::Interval;
        const unsigned n=unsigned(ceil(fabs(end-x)/step));if(!n)return Issue::Interval;
        const double h=(end-x)/n;
        if(x+h==x)return Issue::Interval;
        // One full and two half steps; report their discrepancy as an
        // empirical refinement difference, not a certified global error.
        double coarse[2]={y,z};
        unsigned store=0,wanted=0;bool tableOK=true,derivativeOK=true;
        auto run=[&](unsigned steps,double &Y,double &Z,bool capture)->Issue{
            const double d=(end-x)/steps;
            if(capture){wanted=steps+1<24?steps+1:24;store=0;}
            auto record=[&](unsigned j){
                if(!capture||store>=wanted)return;
                const unsigned target=(store*steps+(wanted-1)/2)/(wanted-1);
                if(j!=target)return;
                const double t=j==steps?end:x+j*d;
                // For a first-order ODE the ordinate of the phase plane is
                // F(x,y) evaluated at the accepted refined-step state, not a
                // finite difference or the unused z state. A missing derivative
                // withholds the phase/export but need not discard y(x).
                double derivative=Z;
                const bool evaluated=second||p.eval(t,Y,Z,derivative);
                const float a=float(t),b=float(Y),c=float(derivative);
                // A finite nonzero double can become a false zero in the
                // compact plot table. Keep the endpoint, withhold that table.
                if(!isfinite(a)||!isfinite(b)||(t!=0&&a==0)||(Y!=0&&b==0)||
                   (store&&a==samples[0][store-1]))tableOK=false;
                if(!evaluated||!isfinite(c)||(derivative!=0&&c==0))derivativeOK=false;
                samples[0][store]=a;samples[1][store]=b;samples[2][store]=evaluated&&isfinite(c)?c:NAN;++store;
            };
            record(0);
            for(unsigned j=0;j<steps;++j){
                if(stop())return Issue::Stopped;
                const double t=x+j*d;
                double ky[4],kz[4];
                for(int k=0;k<4;++k){
                    const double f=k==0?0:k==3?1:0.5;
                    const double yy=Y+(k?d*f*ky[k-1]:0),zz=Z+(k?d*f*kz[k-1]:0);
                    double v;if(!p.eval(t+f*d,yy,zz,v))return Issue::Unstable;
                    ky[k]=second?zz:v;kz[k]=second?v:0;
                }
                Y+=d*(ky[0]+2*ky[1]+2*ky[2]+ky[3])/6;
                Z+=d*(kz[0]+2*kz[1]+2*kz[2]+kz[3])/6;
                if(!isfinite(Y)||!isfinite(Z)||fabs(Y)>1e100||fabs(Z)>1e100)return Issue::Unstable;
                record(j+1);
            }return Issue::OK;
        };
        Issue r=run(n,coarse[0],coarse[1],false);if(r!=Issue::OK)return r;
        r=run(2*n,y,z,true);if(r!=Issue::OK)return r;
        endpoint[0]=y;endpoint[1]=z;difference[0]=fabs(y-coarse[0]);difference[1]=fabs(z-coarse[1]);
        out.reset();if(!out.append(y,difference[0])||(second&&!out.append(z,difference[1])))return Issue::Unstable;
        resultCount=second?2:1;rows=tableOK&&store==wanted?uint8_t(store):0;phaseOK=rows&&derivativeOK;
        return Issue::OK;
    }
    template<class Stop> Issue solve3(bool degrees,Answers &out,Stop stop) {
        struct Block {ThreeProgram p[3];};
        SolverScratch<Block> scratch;if(!scratch.p)return Issue::Unstable;
        auto &p=scratch.p->p;double x[3];
        for(int i=0;i<3;++i)if(!p[i].parse(triple[i],degrees,true)||!parseDecimal(seed[i],x[i])||fabs(x[i])>1e8)return Issue::Parse;
        auto evaluate=[&](const double*q,double*v){
            for(int i=0;i<3;++i)if(!p[i].eval(q[0],q[1],q[2],v[i]))return false;return true;
        };
        for(int k=0;k<48;++k){
            if(stop())return Issue::Stopped;
            double v[3],J[3][4],norm=0;if(!evaluate(x,v))return Issue::Unstable;
            for(int i=0;i<3;++i)norm=fmax(norm,fabs(v[i]));
            for(int j=0;j<3;++j){
                double q[3]={x[0],x[1],x[2]},a[3],b[3];const double h=1e-5*(1+fabs(x[j]));
                q[j]+=h;if(!evaluate(q,a))return Issue::Unstable;q[j]=x[j]-h;if(!evaluate(q,b))return Issue::Unstable;
                for(int i=0;i<3;++i)J[i][j]=(a[i]-b[i])/(2*h);
            }
            for(int i=0;i<3;++i){
                const double scale=fmax(fabs(J[i][0]),fmax(fabs(J[i][1]),fabs(J[i][2])));
                if(!isfinite(scale)||scale==0)return Issue::Rank;
                for(int j=0;j<3;++j)J[i][j]/=scale;J[i][3]=-v[i]/scale;
            }
            for(int j=0;j<3;++j){
                int pivot=j;for(int i=j+1;i<3;++i)if(fabs(J[i][j])>fabs(J[pivot][j]))pivot=i;
                if(fabs(J[pivot][j])<1e-9)return Issue::Rank;
                for(int l=j;l<4;++l){const double tmp=J[j][l];J[j][l]=J[pivot][l];J[pivot][l]=tmp;}
                const double d=J[j][j];for(int l=j;l<4;++l)J[j][l]/=d;
                for(int i=0;i<3;++i)if(i!=j){const double f=J[i][j];for(int l=j;l<4;++l)J[i][l]-=f*J[j][l];}
            }
            double rel=0;for(int i=0;i<3;++i)rel=fmax(rel,fabs(J[i][3])/(1+fabs(x[i])));
            if(rel<=1e-10&&norm<=1e-8) {
                out.reset();for(int i=0;i<3;++i)if(!out.append(x[i],norm))return Issue::Unstable;return Issue::OK;
            }
            bool accepted=false;
            for(int j=0;j<12&&!accepted;++j){
                double q[3],w[3],factor=ldexp(1.,-j);bool bounded=true;
                for(int i=0;i<3;++i){q[i]=x[i]+factor*J[i][3];bounded&=isfinite(q[i])&&fabs(q[i])<=1e8;}
                if(!bounded||!evaluate(q,w))continue;
                if(fmax(fabs(w[0]),fmax(fabs(w[1]),fabs(w[2])))<norm){memcpy(x,q,sizeof x);accepted=true;}
            }
            if(!accepted)return Issue::NoRoot;
        }
        return Issue::NoRoot;
    }
};
}
