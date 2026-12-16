#pragma once
#include "ChanceMath.h"
#include "Measures.h"
#include "../calc/CalcStats.h"

namespace study {
// One-sample Student t on the selected, already validated Stats column.
// The interval is always the central 95% CI, independent of the p-value tail.
struct MeanTest {
    enum Side : uint8_t { Two, Left, Right };
    char nullMean[25];
    Side side;
    bool active, fresh, result;
    double t,p,low,high;
    const char *hypothesis() const {return side==Two?"!=":side==Left?"<":">";}
    void next() {side=Side((side+1)%3);}
    static const char *unavailable(const CalcStatsColumn &a,unsigned n) {
        if (n<2) return "Need at least two rows";
        if (a.low==a.high) return "Constant sample: no t test";
        if (!(a.sample>=1e-140 && a.sample<=1e140) ||
            fabs(a.low)>1e140 || fabs(a.high)>1e140) return "Rescale the sample";
        return nullptr;
    }
    const char *run(const CalcStats &s,bool second,bool (*stop)()) {
        result=false;fresh=true;
        if ((second && !s.ySlot) || s.n>24) return "Check list";
        const auto &a=second?s.y:s.x;
        if (const char *reason=unavailable(a,s.n)) return reason;
        double mu;
        if (!parseDecimal(nullMean,mu) || fabs(mu)>1e140) return "Check H0 mean";
        const double se=a.sample/sqrt(double(s.n));
        // The true mean can fall between representable doubles. Form the
        // numerator as a compensated sum, not rounded_mean - null_mean.
        calc_stats::Sum delta;
        for (int i=0;i<s.n;++i) {
            delta.add(s.pair[i][second]);
            delta.add(-mu);
        }
        t=delta.get()/(se*s.n);
        chance::Distribution d;
        double critical;
        const auto q=side==Left ? chance::Query::Left : chance::Query::Right;
        if (!d.init(chance::Law::Student,s.n-1,0,stop) ||
            !d.ask(q,side==Two?fabs(t):t,0,p) ||
            !d.ask(chance::Query::Inverse,.975,0,critical) || d.interrupted())
            return d.status==chance::Status::Interrupted ? "Stopped. Inputs kept" :
                   "Beyond t test precision";
        if (side==Two) p*=2;
        const double radius=critical*se;
        low=a.mean-radius;high=a.mean+radius;
        // Present 13 significant digits. Refuse collapsed or misleading
        // intervals rather than quietly displaying identical endpoints.
        if (!(p>0 && p<=1) || !(radius>1e-11*fabs(a.mean)))
            return "Center data or check H0";
        result=true;
        return nullptr;
    }
};
} // namespace study
