#pragma once
#include "CalcStats.h"

namespace calc_stats {
// A two-pass centered moment shared by Data and probability inference.
// Keep the residual mean in coordinates relative to a representable anchor;
// rounding it to an absolute double before measuring spread or group differences
// loses information for tightly spaced large-offset observations.
struct CenteredMoments {
    Sum deviations{}, squares{};
    double offset=0;
    void addDeviation(double x) { deviations.add(x); }
    void center(unsigned n) { offset=deviations.get()/n; }
    void addSquare(double x) { const double d=x-offset; squares.add(d*d); }
    double m2() const { return squares.get(); }
    double sd(unsigned n) const { return n>1?std::sqrt(m2()/(n-1)):NAN; }
};

// Sum the four represented components without first rounding either absolute
// mean. Subtraction of nearby anchors is then exact (Sterbenz); compensation
// also avoids losing a small offset in widely separated groups.
inline double meanDifference(double a,double da,double b,double db=0) {
    Sum d; d.add(a); d.add(-b); d.add(da); d.add(-db); return d.get();
}
}
