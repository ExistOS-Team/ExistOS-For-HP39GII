#pragma once

#include <cmath>

// Reduce an already finite binary64 input in its native unit. Reflecting
// inside the quadrant preserves the distance to a pole before conversion.
namespace hp39_degree {
struct Quadrant {
    double acute;
    bool negativeSin, negativeCos, complementary;
};

inline __attribute__((always_inline)) Quadrant reduce(double x) {
    double a=std::fabs(x);
    if (a>=360.) a=std::fmod(a,360.);
    bool negSin=std::signbit(x), negCos=false;
    if (a>180.) { a=360.-a; negSin=!negSin; }
    if (a>90.) { a=180.-a; negCos=true; }
    const bool swap=a>45.;
    if (swap) a=90.-a;
    return {a,negSin,negCos,swap};
}

inline constexpr double radians(double acute) {
    return acute * 0.01745329251994329576923690768; // pi / 180
}

inline __attribute__((always_inline)) bool tangent(Quadrant q,double &out) {
    if (q.complementary && q.acute==0.) return false;
    const double t=q.acute==45. ? 1. : std::tan(radians(q.acute));
    out=q.complementary ? 1./t : t;
    if (q.negativeSin!=q.negativeCos) out=-out;
    return true;
}
} // namespace hp39_degree
