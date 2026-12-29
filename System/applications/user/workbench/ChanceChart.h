#pragma once
#include "ChanceMath.h"
#include <new>

// Display samples are independent of integration and inversion. A small
// viewport cannot imply zero mass outside it. Keep explicit cutoff markers
// and clipped-left / clipped-right flags even for a barely visible tail.
namespace chance {
struct Chart {
    static constexpr int span=228, high=34;
    static constexpr unsigned fill=64;
    uint8_t cols[span];
    uint8_t count;
    bool bars:1,clipLeft:1,clipRight:1,exactOne:1;
    double lo,hi,x,y,value;
    int16_t marks[2];
    void mark(int index,double cut) {
        if (cut<lo) clipLeft=true;
        else if (cut>hi) clipRight=true;
        else if (bars) {
            const int i=int(cut-lo);
            marks[index]=int16_t((i*span/count+((i+1)*span/count)-1)/2);
        } else marks[index]=int16_t((cut-lo)/(hi-lo)*(span-1)+.5);
    }
    // Exact support bounds differ for inclusive discrete tails. A rounded
    // one within an unbounded distribution is not the same as a certain event.
    static bool unitTail(const Distribution &d,Query q,double x) {
        if(q!=Query::Left&&q!=Query::Right)return false;
        const double atom=d.sole();
        if(atom>=0)return q==Query::Left?x>=atom:x<=atom;
        if(q==Query::Left)return (d.law==Law::Uniform&&x>=d.b)||
                                (d.law==Law::Binomial&&x>=d.a);
        if(d.law==Law::Geometric)return x<=1;
        if(d.law==Law::Uniform)return x<=d.a;
        return (d.discrete()||d.positive()||d.law==Law::Exponential)&&x<=0;
    }
    bool draw(Distribution &d,Query q,double first,double second,bool retainShape=false) {
        if (!d.ask(q,first,second,value)) return false;
        x=q==Query::Inverse?value:first;
        y=q==Query::Range?second:x;
        bars=d.discrete();
        clipLeft=clipRight=false;marks[0]=marks[1]=-1;
        exactOne=value==1&&unitTail(d,q,x);
        const double a=d.a,b=d.b;
        auto shaded=[&](double v){
            return q==Query::Range ? x<=v && v<=y : q==Query::Right ? v>=x :
                   q==Query::Density ? v==x : v<=x;
        };
        auto put=[&](int i,double at,double ratio) {
            const int h=ratio>=1 ? high:ratio>0?int(high*ratio+.5):0;
            cols[i]=uint8_t(h | (shaded(at)?fill:0));
        };
        if (retainShape) {
            // Only a tail flip on the already-published chart enters here.
            // Its parameters and fixed viewport cannot have changed.
            const double inc=bars?1:(hi-lo)/count;
            for(unsigned i=0;i<count;++i){
                if(!(i&15)&&d.interrupted())return false;
                const double at=lo+inc*(bars?double(i):i+.5);
                cols[i]=uint8_t((cols[i]&~fill)|(shaded(at)?fill:0));
            }
        } else if (bars && d.law==Law::Geometric){
            lo=1;hi=fmin(double(span),ceil(a==1?1:log(.01)/d.base));count=uint8_t(hi);
            for(unsigned i=0;i<count;++i){const double w=a==1?double(i==0):exp(i*d.base);put(i,i+1,w);}
        } else if (bars) {
            const bool bin=d.law==Law::Binomial;
            const double mu=bin?a*b:a;
            const double sd=sqrt(bin?mu*(1-b):mu);
            lo=fmax(0.,floor(mu-3.45*sd-2));
            hi=ceil(mu+3.45*sd+2);
            if (bin) hi=fmin(a,hi);
            const int n=int(hi-lo)+1;
            if (n<=0 || n>span) return d.failure();
            count=uint8_t(n);
            const double atom=d.sole();
            if (atom>=0) {
                for (int i=0;i<count;++i) put(i,lo+i,lo+i==atom?1:0);
            } else {
                const int mode=bin ? int(floor((a+1)*b)) : int(floor(a));
                const int mid=mode-int(lo);
                if (mid<0 || mid>=count) return d.failure();
                put(mid,mode,1);
                double w=1;
                for (int i=mid-1;i>=0;--i) {
                    const double j=lo+i;
                    w*=bin?((1-b)*(j+1)/(b*(a-j))):(j+1)/a;
                    put(i,j,w);
                }
                w=1;
                for (int i=mid+1;i<count;++i) {
                    const double j=lo+i;
                    w*=bin?(b*(a-j+1)/((1-b)*j)):a/j;
                    put(i,j,w);
                }
            }
        } else {
            count=span/2;
            double mode=0;
            if (d.law==Law::Uniform){lo=a;hi=b;mode=a;}
            else if(d.law==Law::Exponential){lo=0;hi=5/a;mode=0;}
            else if (d.law==Law::Normal) {lo=a-4*b;hi=a+4*b;mode=a;}
            else if (d.law==Law::Student) {hi=a<=3?6:4;lo=-hi;}
            else if (d.law==Law::Chi2) {
                const double pad=4*sqrt(2*a);
                hi=a+pad;lo=fmax(0.,a-pad);mode=fmax(0.,a-2);
            } else {
                const double pad=4*sqrt(2/a+2/b);
                hi=1+pad;lo=fmax(0.,1-pad);
                mode=a>2?((a-2)/a)*(b/(b+2)):0;
            }
            if (!(hi>lo)) return d.failure();
            const double inc=(hi-lo)/count;
            mode=fmin(fmax(mode,lo+inc*.5),hi-inc*.5);
            double peak=1;
            const bool flat=d.law==Law::Uniform;
            // Equal relative heights are known even when the absolute
            // density exceeds binary64. That does not invalidate a CDF.
            if (!flat&&(!d.density(mode,peak)||!(peak>0))) return d.failure();
            for (int i=0;i<count;++i) {
                if (!(i&7) && d.interrupted()) return false;
                const double at=lo+inc*(i+.5);
                double p=1;
                if (!flat&&!d.density(at,p)) return false;
                put(i,at,p/peak);
            }
        }
        mark(0,x);
        if (q==Query::Range) mark(1,y);
        return !d.interrupted();
    }
};
} // namespace chance
