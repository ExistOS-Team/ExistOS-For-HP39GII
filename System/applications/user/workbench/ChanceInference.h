#pragma once
#include "ChanceMath.h"
#include "Measures.h"

namespace chance {
// Summary-only tests. Paired input is the sample of within-pair differences
// (not independent sample summaries). Welch uses fractional df, never rounds.
struct MeanInference {
    enum Kind:uint8_t { One, Welch, Paired, Variance, Anova };
    char raw[8][16]; // kind-specific summaries; no unbounded sample arrays
    double values[5]; // t or chi-square, p, central CI lower/upper, df
    uint8_t focus,side; // 0=two-sided, 1=left, 2=right
    Kind kind;
    bool active,fresh,result;
    Status why;
    double imported[6]; // exact numeric summaries; raw[] only display/manual fields
    uint8_t pickFirst,pickSecond,pickMask,sourceFirst,sourceSecond,sourceMask;
    uint16_t missing;
    bool picking,linked,availableKnown;
    uint16_t availabilityRevision,available[4],pairedAvailable;
    uint8_t pairMask,sourceState; // 0 ready, 1 not loaded, 2 pending edit, 3 load failed
    template<class Book> void previewAvailability(const Book *b){
      sourceState=!b?1:b->loadBlocked?3:b->dirty?2:0;
      if(sourceState){availableKnown=false;return;}
      if(!availableKnown||availabilityRevision!=b->revision){
       for(auto &n:available)n=0;
       for(unsigned r=0;r<b->n;++r)for(unsigned c=0;c<4;++c)if(isfinite(b->value(r,c)))++available[c];
       pairMask=0;availabilityRevision=b->revision;availableKnown=true;
      }
      if(kind==Paired&&pairMask!=pickMask){
       pairedAvailable=0;pairMask=pickMask;
       if(pickFirst<4&&pickSecond<4)for(unsigned r=0;r<b->n;++r)if(isfinite(b->value(r,pickFirst))&&isfinite(b->value(r,pickSecond)))++pairedAvailable;
      }
    }
    bool sampleReady()const{
      if(!availableKnown||!selectionReady())return false;
      if(kind==Paired)return pairMask==pickMask&&pairedAvailable>=2;
      for(unsigned c=0;c<4;++c)if((pickMask&(1u<<c))&&available[c]<2)return false;
      return true;
    }
    unsigned count()const{return kind==Welch?8:kind==Variance?4:kind==Anova?0:5;}
    unsigned derived()const{return kind==Welch?6:kind==Variance?2:kind==Anova?0:3;}
    bool locked(unsigned i)const{return linked&&i<derived();}
    void startPick(){availableKnown=false;sourceState=1;pairMask=0;pairedAvailable=0;picking=true;focus=0;pickFirst=pickSecond=255;pickMask=0;why=Status::OK;}
    void pick(unsigned c){
      if(c>3)return;focus=c;why=Status::OK;
      if(kind==Anova){pickMask^=1u<<c;return;}
      if(kind==One||kind==Variance){pickFirst=c;pickSecond=255;pickMask=1u<<c;return;}
      if(c==pickFirst){pickFirst=pickSecond;pickSecond=255;}
      else if(c==pickSecond)pickSecond=255;
      else if(pickFirst>3)pickFirst=c;
      else pickSecond=c;
      pickMask=(pickFirst<4?1u<<pickFirst:0)|(pickSecond<4?1u<<pickSecond:0);
    }
    bool selectionReady()const{return kind==Anova?(pickMask&&(pickMask&(pickMask-1))):pickFirst<=3&&((kind==One||kind==Variance)||(pickSecond<=3));}
    struct Sample {unsigned n=0;double mean=0,m2=0;bool add(double x){if(!validMean(x))return false;double delta=x-mean;++n;mean+=delta/n;m2+=delta*(x-mean);return isfinite(m2);}
      double sd()const{return n>1?sqrt(fmax(0.,m2/(n-1))):NAN;}};
    template<class Book> bool importFrom(const Book &book,bool (*stop)()) {
      if(!selectionReady()||book.dirty){why=Status::Input;return false;}
      Sample group[4]{};unsigned skip=0,total=0;
      for(unsigned r=0;r<book.n;++r){if(!(r&31)&&stop&&stop()){why=Status::Interrupted;return false;}
       if(kind==Paired){double x=book.value(r,pickFirst),y=book.value(r,pickSecond);if(!isfinite(x)||!isfinite(y)){++skip;continue;}if(!group[0].add(x-y)){why=Status::Precision;return false;}}
       else for(unsigned c=0;c<4;++c)if(pickMask&(1u<<c)){double x=book.value(r,c);if(!isfinite(x)){++skip;continue;}if(!group[c].add(x)){why=Status::Precision;return false;}}}
      if(kind==Anova){unsigned k=0;double grand=0,between=0,within=0;
       for(unsigned c=0;c<4;++c)if(pickMask&(1u<<c)){const auto &g=group[c];if(g.n<2){why=Status::Df;return false;}++k;total+=g.n;grand+=g.n*g.mean;within+=g.m2;}
       grand/=total;for(unsigned c=0;c<4;++c)if(pickMask&(1u<<c)){double delta=group[c].mean-grand;between+=group[c].n*delta*delta;}
       if(!(within>0&&isfinite(between)&&isfinite(within))){why=Status::Spread;return false;}
       double df1=k-1,df2=total-k,f=(between/df1)/(within/df2);Distribution d;Tails t{};
       if(!isfinite(f)||!d.initAnova(unsigned(df1),unsigned(df2),stop)||!d.tails(f,t)||!(t.upper>0)){why=Status::Precision;return false;}
       values[0]=f;values[1]=t.upper;values[2]=df1;values[3]=df2;values[4]=total;result=true;focus=1;
      }else{const auto &a=group[kind==Paired?0:pickFirst];if(a.n<2){why=Status::Df;return false;}
       if(!validSd(a.sd())){why=Status::Spread;return false;}
       double q[6]={a.mean,a.sd(),double(a.n),0,0,0};
       if(kind==Welch){const auto &b=group[pickSecond];if(b.n<2){why=Status::Df;return false;}if(!validSd(b.sd())){why=Status::Spread;return false;}q[3]=b.mean;q[4]=b.sd();q[5]=b.n;}
       if(kind==Variance){q[0]=a.sd();q[1]=a.n;}
       for(unsigned i=0;i<derived();++i){imported[i]=q[i];char text[32];calc_decimal::format(text,q[i],8);if(strlen(text)>=sizeof(raw[i])){why=Status::Precision;return false;}strcpy(raw[i],text);}
       result=false;focus=derived();fresh=true;
      }
      sourceFirst=pickFirst;sourceSecond=pickSecond;sourceMask=pickMask;missing=skip;linked=true;picking=false;why=Status::OK;return true;
    }
    void init(Kind k=One) {
        static const char *const one[]={"10","2","16","9","0.95"};
        static const char *const welch[]={"10","2","16","9","3","12","0","0.95"};
        static const char *const paired[]={"1","2","16","0","0.95"};
        static const char *const variance[]={"2","16","1","0.95"};
        kind=k;const char *const *d=k==Welch?welch:k==Paired?paired:k==Variance?variance:one;
        for(unsigned i=0;i<8;++i){raw[i][0]=0;if(i<count())strcpy(raw[i],d[i]);}
        active=fresh=result=picking=linked=availableKnown=false;focus=side=0;why=Status::OK;sourceMask=0;missing=0;pickFirst=pickSecond=sourceFirst=sourceSecond=255;pickMask=0;if(kind==Anova)startPick();
    }
    bool reject(unsigned i,Status s){focus=i;why=s;return false;}
    static bool validN(double n){return n>=2&&n<=1001&&floor(n)==n;}
    static bool validSd(double s){return isfinite(s)&&s>0&&s<=1e12&&s>=1e-12;}
    static bool validMean(double m){return isfinite(m)&&fabs(m)<=1e12;}
    bool run(bool (*stop)()) {
        result=false;fresh=true;why=Status::Input;if(kind==Anova)return false;
        double q[8]={};
        for(unsigned i=0;i<count();++i){if(locked(i))q[i]=imported[i];else if(!study::parseDecimal(raw[i],q[i]))return reject(i,Status::Input);}
        const unsigned ci=count()-1;const double confidence=q[ci];
        if(!(confidence>0&&confidence<1))return reject(ci,Status::Target);
        Distribution d;double estimate,se,stat,df,lo,hi,pv,cut;
        if(kind==Variance) {
            if(!validSd(q[0]))return reject(0,Status::Spread);
            if(!validN(q[1]))return reject(1,Status::Df);
            if(!validSd(q[2]))return reject(2,Status::Spread);
            df=q[1]-1;stat=df*(q[0]/q[2])*(q[0]/q[2]);
            if(!d.init(Law::Chi2,df,0,stop)){why=d.status;return false;}
            Tails t{};
            if(!d.tails(stat,t)){why=d.status;return false;}
            pv=side==0?fmin(1.,2*fmin(t.lower,t.upper)):side==1?t.lower:t.upper;
            double qLow,qHigh;
            if(!d.ask(Query::Inverse,(1-confidence)*.5,0,qLow)||
               !d.ask(Query::Inverse,(1+confidence)*.5,0,qHigh)){why=d.status;return false;}
            if(!(qLow>0&&qHigh>qLow))return reject(ci,Status::Precision);
            const double num=df*q[0]*q[0];lo=num/qHigh;hi=num/qLow;
        } else {
            if(!validMean(q[0]))return reject(0,Status::Domain);
            if(!validSd(q[1]))return reject(1,Status::Spread);
            if(!validN(q[2]))return reject(2,Status::Df);
            estimate=q[0];se=q[1]/sqrt(q[2]);df=q[2]-1;
            unsigned h0=3;
            if(kind==Welch) {
                if(!validMean(q[3]))return reject(3,Status::Domain);
                if(!validSd(q[4]))return reject(4,Status::Spread);
                if(!validN(q[5]))return reject(5,Status::Df);
                estimate=q[0]-q[3];h0=6;
                const double a=se*se,b=q[4]*q[4]/q[5],sum=a+b;
                se=sqrt(sum);
                const double wa=a/sum,wb=b/sum;
                df=1/(wa*wa/(q[2]-1)+wb*wb/(q[5]-1));
            }
            if(!validMean(q[h0]))return reject(h0,Status::Domain);
            stat=(estimate-q[h0])/se;
            if(!isfinite(stat))return reject(h0,Status::Precision);
            if(!d.initStudentReal(df,stop)){why=d.status;return false;}
            if(side==0) {
                if(!d.ask(Query::Right,fabs(stat),0,pv)){why=d.status;return false;}
                pv=fmin(1.,2*pv);
            } else if(!d.ask(side==1?Query::Left:Query::Right,stat,0,pv)){why=d.status;return false;}
            if(!d.ask(Query::Inverse,(1+confidence)*.5,0,cut)){why=d.status;return false;}
            const double half=se*cut;
            lo=estimate-half;hi=estimate+half;
            if(half<1e-11*fabs(estimate))return reject(ci,Status::Precision);
        }
        // Zero p produced by numerical underflow is not an exact probability;
        // don't silently copy it. Degenerate/too narrow CI also refused.
        if(!(pv>0&&pv<=1&&isfinite(stat)&&isfinite(lo)&&isfinite(hi)&&lo<hi&&isfinite(df)))return reject(ci,Status::Precision);
        values[0]=stat;values[1]=pv;values[2]=lo;values[3]=hi;values[4]=df;
        why=Status::OK;result=true;focus=1;return true;
    }
};
}
