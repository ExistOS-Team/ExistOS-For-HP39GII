#pragma once
#include "ChanceMath.h"
#include "Measures.h"
#include "../calc/CalcCenteredMoments.h"
#include "../calc/CalcDecimal.h"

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
    double meanOffset[2]; // imported means are anchors + residuals, never display strings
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
      if(c>3)return;
      focus=c;why=Status::OK;
      if(kind==Anova){pickMask^=1u<<c;return;}
      if(kind==One||kind==Variance){pickFirst=c;pickSecond=255;pickMask=1u<<c;return;}
      if(c==pickFirst){pickFirst=pickSecond;pickSecond=255;}
      else if(c==pickSecond)pickSecond=255;
      else if(pickFirst>3)pickFirst=c;
      else pickSecond=c;
      pickMask=(pickFirst<4?1u<<pickFirst:0)|(pickSecond<4?1u<<pickSecond:0);
    }
    bool selectionReady()const{return kind==Anova?(pickMask&&(pickMask&(pickMask-1))):pickFirst<=3&&((kind==One||kind==Variance)||(pickSecond<=3));}
    struct Sample {
        unsigned n=0;
        double low=0,high=0,anchor=0;
        calc_stats::CenteredMoments moments{};
        bool record(double x){
            if(!validMean(x))return false;
            if(!n)low=high=x;
            else{low=fmin(low,x);high=fmax(high,x);}
            ++n;return true;
        }
        void prepare(){anchor=calc_stats::midpoint(low,high);}
        double sd()const{return moments.sd(n);}
    };
    template<class Book> bool importFrom(const Book &book,bool (*stop)()) {
      if(!selectionReady()||book.dirty){why=Status::Input;return false;}
      Sample group[4]{};unsigned skip=0,total=0;
      const uint8_t mask=kind==Paired?1:pickMask;
      // First determine a representable, order-independent center, then
      // accumulate compensated deviations and squares in centered coordinates.
      // Three streaming passes avoid allocating another sample buffer.
      for(unsigned pass=0;pass<3;++pass){
       for(unsigned r=0;r<book.n;++r){
        if(!(r&31)&&stop&&stop()){why=Status::Interrupted;return false;}
        for(unsigned c=0;c<4;++c)if(mask&(1u<<c)){
         double x;
         if(kind==Paired){
          double a=book.value(r,pickFirst),b=book.value(r,pickSecond);
          x=isfinite(a)&&isfinite(b)?a-b:NAN;
          if(isfinite(a)&&isfinite(b)&&!isfinite(x)){why=Status::Precision;return false;}
         }else x=book.value(r,c);
         if(!isfinite(x)){if(!pass)++skip;continue;}
         auto &g=group[c];
         if(!pass){if(!g.record(x)){why=Status::Precision;return false;}}
         else if(pass==1)g.moments.addDeviation(x-g.anchor);
         else g.moments.addSquare(x-g.anchor);
        }
       }
       for(unsigned c=0;c<4;++c)if(mask&(1u<<c)){
        auto &g=group[c];
        if(!pass){if(g.n<2){why=Status::Df;return false;}g.prepare();}
        else if(pass==1)g.moments.center(g.n);
       }
      }
      if(kind==Anova){
       unsigned k=0,reference=0;
       while(!(mask&(1u<<reference)))++reference;
       const auto &origin=group[reference];
       calc_stats::Sum grand,within,between;
       double relative[4]={};
       for(unsigned c=0;c<4;++c)if(mask&(1u<<c)){
        const auto &g=group[c];
        relative[c]=calc_stats::meanDifference(g.anchor,g.moments.offset,origin.anchor,origin.moments.offset);
        ++k;total+=g.n;grand.add(g.n*relative[c]);within.add(g.moments.m2());
       }
       const double center=grand.get()/total;
       for(unsigned c=0;c<4;++c)if(mask&(1u<<c)){
        const double delta=relative[c]-center;
        between.add(group[c].n*delta*delta);
       }
       if(!(within.get()>0&&isfinite(between.get())&&isfinite(within.get()))){why=Status::Spread;return false;}
       double df1=k-1,df2=total-k,f=(between.get()/df1)/(within.get()/df2);Distribution d;Tails t{};
       if(!isfinite(f)||!d.initAnova(unsigned(df1),unsigned(df2),stop)||!d.tails(f,t)||!(t.upper>0)){why=Status::Precision;return false;}
       values[0]=f;values[1]=t.upper;values[2]=df1;values[3]=df2;values[4]=total;result=true;focus=1;
      }else{
       const auto &a=group[kind==Paired?0:pickFirst];
       const double asd=a.sd();
       if(!validSd(asd,kind==Welch)){why=Status::Spread;return false;}
       double q[6]={a.anchor,asd,double(a.n),0,0,0}, offsets[2]={a.moments.offset,0};
       if(kind==Welch){
        const auto &b=group[pickSecond];const double bsd=b.sd();
        if(!validSd(bsd,true)||!(asd>0||bsd>0)){why=Status::Spread;return false;}
        q[3]=b.anchor;q[4]=bsd;q[5]=b.n;offsets[1]=b.moments.offset;
       }
       if(kind==Variance){q[0]=asd;q[1]=a.n;offsets[0]=0;}
       // Format only after validation; retain the numeric decomposition
       // for inference. The text is never used for locked source fields.
       for(unsigned i=0;i<derived();++i){
        const double shown=i==0?q[i]+offsets[0]:i==3?q[i]+offsets[1]:q[i];
        char text[32];calc_decimal::format(text,shown,8);
        if(strlen(text)>=sizeof(raw[i])){why=Status::Precision;return false;}
        imported[i]=q[i];strcpy(raw[i],text);
       }
       meanOffset[0]=offsets[0];meanOffset[1]=offsets[1];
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
    static bool validSd(double s,bool allowZero=false){return isfinite(s)&&s<=1e12&&(s>=1e-12||(allowZero&&s==0));}
    static bool validMean(double m){return isfinite(m)&&fabs(m)<=1e12;}
    // Device or host callers with typed values bypass the manual-input
    // buffer entirely. The ordinary Workbench editor still parses raw[].
    bool run(bool (*stop)(),const double *nullValue=nullptr,const double *confidenceValue=nullptr) {
        result=false;fresh=true;why=Status::Input;if(kind==Anova)return false;
        double q[8]={};
        const unsigned ci=count()-1, nullIndex=kind==Welch?6:kind==Variance?2:3;
        for(unsigned i=0;i<count();++i){
            if(locked(i))q[i]=imported[i];
            else if(i==nullIndex&&nullValue)q[i]=*nullValue;
            else if(i==ci&&confidenceValue)q[i]=*confidenceValue;
            else if(!study::parseDecimal(raw[i],q[i]))return reject(i,Status::Input);
        }
        const double confidence=q[ci];
        if(!(confidence>0&&confidence<1))return reject(ci,Status::Target);
        Distribution d;double se,stat,df,lo,hi,pv,cut;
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
            if(!validSd(q[1],kind==Welch))return reject(1,Status::Spread);
            if(!validN(q[2]))return reject(2,Status::Df);
            double anchor=q[0],offset=linked?meanOffset[0]:0.;
            double anchorB=0,offsetB=0;
            se=q[1]/sqrt(q[2]);df=q[2]-1;
            unsigned h0=3;
            if(kind==Welch) {
                if(!validMean(q[3]))return reject(3,Status::Domain);
                if(!validSd(q[4],true))return reject(4,Status::Spread);
                if(!validN(q[5]))return reject(5,Status::Df);
                anchorB=q[3];offsetB=linked?meanOffset[1]:0.;h0=6;
                const double a=se*se,b=q[4]*q[4]/q[5],sum=a+b;
                if(!(sum>0))return reject(4,Status::Spread);
                se=sqrt(sum);
                const double wa=a/sum,wb=b/sum;
                df=1/(wa*wa/(q[2]-1)+wb*wb/(q[5]-1));
            }
            if(!validMean(q[h0]))return reject(h0,Status::Domain);
            calc_stats::Sum difference;
            difference.add(anchor);difference.add(-anchorB);
            difference.add(-q[h0]);difference.add(offset);difference.add(-offsetB);
            stat=difference.get()/se;
            if(!isfinite(stat))return reject(h0,Status::Precision);
            if(!d.initStudentReal(df,stop)){why=d.status;return false;}
            // The worksheet bounds signed manual x, not a statistic derived
            // from valid sample summaries. Within their admitted mean/SD/n
            // envelope, squaring this finite statistic is safe. Keep the same
            // probability precision floor and the directly evaluated small tail.
            Tails t{};
            if(!d.tails(side==0?fabs(stat):stat,t)){why=d.status;return false;}
            pv=side==1?t.lower:t.upper;
            if(!(pv>=1e-290))return reject(h0,Status::Precision);
            if(side==0)pv=fmin(1.,2*pv);
            if(!d.ask(Query::Inverse,(1+confidence)*.5,0,cut)){why=d.status;return false;}
            const double half=se*cut;
            calc_stats::Sum center;
            center.add(anchor);center.add(-anchorB);center.add(offset);center.add(-offsetB);
            calc_stats::Sum lower=center,upper=center;lower.add(-half);upper.add(half);
            lo=lower.get();hi=upper.get();
        }
        // Zero p produced by numerical underflow is not an exact probability;
        // don't silently copy it. Degenerate/too narrow CI also refused.
        if(!(pv>0&&pv<=1&&isfinite(stat)&&isfinite(lo)&&isfinite(hi)&&lo<hi&&isfinite(df)))return reject(ci,Status::Precision);
        values[0]=stat;values[1]=pv;values[2]=lo;values[3]=hi;values[4]=df;
        why=Status::OK;result=true;focus=1;return true;
    }
};
}
