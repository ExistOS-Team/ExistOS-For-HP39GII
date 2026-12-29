#pragma once
#include "ChanceChart.h"
#include "ChanceInference.h"
#include "Measures.h"

namespace chance {
static_assert(sizeof(MeanInference)<=sizeof(Chart),"reuse chart scratch");
struct Fields {
    char parameters[13][16]; // compact remembered slots; one for each single-parameter law
    static unsigned offset(unsigned l){static const uint8_t pos[]={0,2,3,4,6,8,9,11,12};return pos[l];}
    char x[16],y[16],p[16];   // shared event and separate quantile probability
    Law law;
    Query query;
    Status why;
    uint8_t focus,menu;
    bool fresh,result,details;
    bool inference;

    unsigned count() const {return dual()?2:1;}
    bool dual() const {return law==Law::Normal || law==Law::Binomial || law==Law::Fisher || law==Law::Uniform;}
    bool mass() const {return law==Law::Binomial || law==Law::Poisson || law==Law::Geometric;}
    unsigned fields() const {return count()+1+(query==Query::Range);}
    void reset() {
        focus=uint8_t(count());fresh=true;result=details=false;why=Status::OK;
    }
    void init() {
        static const char *const defaults[][2]={
            {"0","1"},{"10",""},{"4",""},{"5","10"},{"10","0.5"},{"3",""},{"0","1"},{"1",""},{"0.5",""}};
        for (unsigned i=0;i<9;++i)
            for (unsigned j=0;j<2;++j) if(*defaults[i][j])strcpy(parameters[offset(i)+j],defaults[i][j]);
        strcpy(x,"1");strcpy(y,"2");strcpy(p,"0.95");inference=false;menu=0;reset();
    }
    auto field(unsigned i) -> char (&)[16] {
        if (i<count()) return parameters[offset(unsigned(law))+i];
        if (query==Query::Inverse) return p;
        return i==count()?x:y;
    }
    const char *read(unsigned i) const {
        if (i<count()) return parameters[offset(unsigned(law))+i];
        if (query==Query::Inverse) return p;
        return i==count()?x:y;
    }
    const char *name() const {
        static const char *const names[]={"Normal","Student t","Chi-square","F ratio","Binomial","Poisson","Uniform","Exponential","Geometric"};
        return names[unsigned(law)];
    }
    const char *label(unsigned i) const {
        if (i<count()) {
            switch(law) {
            case Law::Normal:return i?"Std dev":"Mean";
            case Law::Student:case Law::Chi2:return "df";
            case Law::Fisher:return i?"df denominator":"df numerator";
            case Law::Binomial:return i?"Success p":"Trials n";
            case Law::Poisson:return "Mean per interval";case Law::Exponential:return "Rate (1/time)";
            case Law::Uniform:return i?"Upper b":"Lower a";
            case Law::Geometric:return "Success p";
            }
        }
        if (query==Query::Inverse) return "Target p";
        if (query==Query::Range) return i==count()?"Lower":"Upper";
        return mass()?"Count k":"Value x";
    }
    const char *task() const {
        switch(query) {
        case Query::Left:return "P(X <= x)";
        case Query::Right:return "P(X >= x)";
        case Query::Range:return "P(lo <= X <= hi)";
        case Query::Inverse:return "Quantile";
        case Query::Density:return mass()?"Mass P(X=k)":"Density f(x)";
        }
        return "";
    }
    void step(int k) {focus=uint8_t(study::cycle(focus,k,fields()));fresh=true;}
    void calculate(Chart &chart,bool (*stop)(),bool retainShape=false) {
        fresh=true;result=details=false;
        double v[4]={};
        for (unsigned i=0;i<fields();++i)
            if (!study::parseDecimal(field(i),v[i])) {
                focus=uint8_t(i);why=Status::Input;return;
            }
        Distribution d;
        if (!d.init(law,v[0],dual()?v[1]:0,stop)) {
            why=d.status;
            if (why!=Status::Interrupted)
                focus=dual() && (why==Status::Spread || why==Status::Success || why==Status::Order ||
                      (why==Status::Df && validShape(v[0]))) ? 1:0;
            return;
        }
        if (!chart.draw(d,query,v[count()],v[count()+1],retainShape) || d.interrupted()) {
            why=d.status;
            if (why!=Status::Interrupted) {
                unsigned i=count();
                if (query==Query::Range && (why==Status::Order ||
                    (why==Status::Integer && fabs(v[i])<=10000 && v[i]==floor(v[i]))))
                    ++i;
                focus=uint8_t(i);
            }
            return;
        }
        why=Status::OK;result=true;
    }
};
} // namespace chance
