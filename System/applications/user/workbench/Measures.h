#pragma once
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// SI definitions and CODATA 2022. See STUDY_DESK.md for conventions.
// A conversion derives from the original typed number and TWO selectors,
// never from the last displayed approximation.
namespace study {
template <class T, size_t N> constexpr unsigned countOf(const T (&)[N]) { return N; }
inline unsigned cycle(unsigned i,int step,unsigned n) {
    const int r=(int(i)+step)%int(n);
    return unsigned(r<0 ? r+int(n) : r);
}
struct Measure { const char *id; double factor; };
struct Family { const char *name; const Measure *units; uint8_t n; };
static constexpr Measure length[] = {
    {"m",1},{"ft",0.3048},{"in",0.0254},{"cm",0.01},{"mm",0.001},
    {"km",1000},{"mi",1609.344},{"yd",0.9144},{"nmi",1852},
    {"um",1e-6},{"nm",1e-9},{"AU",149597870700.}
};
static constexpr Measure temp[]={{"C",1},{"F",5./9.},{"K",1}};
static constexpr Measure mass[]={
    {"kg",1},{"lb",0.45359237},{"oz",0.45359237/16.},{"g",1e-3},
    {"mg",1e-6},{"t",1e3},{"short ton",907.18474},{"stone",0.45359237*14.}
};
static constexpr Measure speed[]={
    {"m/s",1},{"km/h",1./3.6},{"mph",0.44704},{"knot",1852./3600.},
    {"ft/s",0.3048},{"cm/s",0.01}
};
static constexpr Measure area[]={
    {"m^2",1},{"ft^2",0.09290304},{"cm^2",1e-4},{"mm^2",1e-6},
    {"in^2",0.00064516},{"km^2",1e6},{"ha",1e4},{"acre",4046.8564224},
    {"mi^2",1609.344*1609.344}
};
static constexpr Measure volume[]={
    {"L",1},{"US gal",3.785411784},{"UK gal",4.54609},{"mL",1e-3},
    {"m^3",1e3},{"cm^3",1e-3},{"in^3",0.016387064},{"ft^3",28.316846592},
    {"US fl oz",3.785411784/128.},{"UK fl oz",4.54609/160.}
};
static constexpr Measure duration[]={
    {"s",1},{"min",60},{"h",3600},{"day",86400},{"week",604800},
    {"ms",1e-3},{"us",1e-6},{"ns",1e-9}
};
static constexpr Measure pressure[]={
    {"Pa",1},{"kPa",1e3},{"MPa",1e6},{"bar",1e5},{"atm",101325},
    {"Torr",101325./760.},{"psi",0.45359237*9.80665/0.00064516},{"hPa",100}
};
static constexpr Measure energy[]={
    {"J",1},{"kJ",1e3},{"Wh",3600},{"kWh",3.6e6},{"cal(th)",4.184},
    {"kcal(th)",4184},{"eV",1.602176634e-19},{"ft*lbf",0.3048*0.45359237*9.80665}
};
static constexpr Measure power[]={
    {"W",1},{"kW",1e3},{"MW",1e6},{"mW",0.001},
    {"hp(mech)",550.*0.3048*0.45359237*9.80665},{"PS",75.*9.80665}
};
static constexpr Measure force[]={
    {"N",1},{"kN",1000},{"lbf",0.45359237*9.80665},{"kgf",9.80665},{"dyn",1e-5}
};
static constexpr Measure angle[]={
    {"deg",1},{"rad",57.2957795130823208768},{"grad",0.9},{"turn",360},
    {"arcmin",1./60.},{"arcsec",1./3600.}
};
static constexpr Measure memory[]={
    {"B",1},{"bit",0.125},{"kB",1e3},{"MB",1e6},{"GB",1e9},{"TB",1e12},
    {"KiB",1024},{"MiB",1048576},{"GiB",1073741824.},{"TiB",1099511627776.}
};
static constexpr Measure freq[]={
    {"Hz",1},{"kHz",1e3},{"MHz",1e6},{"GHz",1e9},{"rpm",1./60.},
    {"rad/s",0.15915494309189533577}
};
static constexpr Measure accel[]={
    {"m/s^2",1},{"g0",9.80665},{"ft/s^2",0.3048},{"Gal",0.01}
};
#define DESK_FAMILY(title,table) {title,table,uint8_t(countOf(table))}
static constexpr Family families[]={
    DESK_FAMILY("Length",length), DESK_FAMILY("Temperature",temp),
    DESK_FAMILY("Mass",mass), DESK_FAMILY("Speed",speed),
    DESK_FAMILY("Area",area), DESK_FAMILY("Volume",volume),
    DESK_FAMILY("Time",duration), DESK_FAMILY("Pressure",pressure),
    DESK_FAMILY("Energy",energy), DESK_FAMILY("Power",power),
    DESK_FAMILY("Force",force), DESK_FAMILY("Angle",angle),
    DESK_FAMILY("Data",memory), DESK_FAMILY("Frequency",freq),
    DESK_FAMILY("Acceleration",accel), DESK_FAMILY("Temp. delta",temp)
};
#undef DESK_FAMILY

enum class Error : uint8_t { None, Input, Absolute, Range, Full, Cursor, Digit, Width, Operand, Undefined };
inline bool parseDecimal(const char *s,double &out) {
    if (!s || !*s) return false;
    const char *p=s;
    if (*p=='-' || *p=='+') ++p;
    bool digit=false, nonzero=false;
    for (int part=0; part<2; ++part) {
        if (part && *p=='.') ++p;
        else if (part) break;
        while (*p>='0' && *p<='9') {
            if (*p!='0') nonzero=true;
            digit=true; ++p;
        }
    }
    if (!digit) return false;
    if (*p=='e' || *p=='E') {
        ++p;
        if (*p=='-' || *p=='+') ++p;
        if (!*p) return false;
        while (*p>='0' && *p<='9') ++p;
    }
    if (*p) return false;
    char *end=nullptr;
    const double x=strtod(s,&end);
    if (end!=p || !isfinite(x) || (nonzero && fabs(x)<DBL_MIN)) return false;
    out=x;return true;
}
inline Error convert(unsigned group,unsigned from,unsigned to,double x,double &out) {
    if (group>=countOf(families) || !isfinite(x)) return Error::Input;
    const Family &g=families[group];
    if (from>=g.n || to>=g.n) return Error::Input;
    double y=x;
    if (group==1) {
        static constexpr double minima[]={-273.15,-459.67,0.};
        if (x<minima[from]) return Error::Absolute;
        if (x==minima[from]) y=minima[to];
        else if (from!=to) {
            if (from==0) y=to==1 ? x*1.8+32. : x+273.15;
            else if (from==1) y=to==0 ? (x-32.)/1.8 : (x+459.67)/1.8;
            else y=to==0 ? x-273.15 : (x-273.15)*1.8+32.;
        }
    } else if (from!=to) {
        y=x*(g.units[from].factor/g.units[to].factor);
        if (x!=0 && fabs(y)<DBL_MIN) return Error::Range;
    }
    if (!isfinite(y)) return Error::Range;
    out=y==0 ? 0 : y;return Error::None;
}

// In exact mode retain every published digit, not a host rounded double.
// CODATA mantissas are estimates, not exact physical quantities.
enum class Origin : uint8_t { SI, Defined, CODATA };
struct Constant {
    const char *symbol, *name, *display, *units, *expression;
    Origin origin;
};
static constexpr Constant constants[]={
    {"c","Speed of light","299792458","m/s","299792458",Origin::SI},
    {"g0","Standard gravity","9.80665","m/s^2","980665/100000",Origin::Defined},
    {"G","Gravitation","6.67430e-11","m^3/(kg s^2)","667430*10^(-16)",Origin::CODATA},
    {"h","Planck constant","6.62607015e-34","J s","662607015*10^(-42)",Origin::SI},
    {"e","Elementary charge","1.602176634e-19","C","1602176634*10^(-28)",Origin::SI},
    {"k","Boltzmann","1.380649e-23","J/K","1380649*10^(-29)",Origin::SI},
    {"NA","Avogadro","6.02214076e23","1/mol","602214076*10^15",Origin::SI},
    {"R","Molar gas constant","8.31446261815324","J/(mol K)","831446261815324/10^14",Origin::Defined},
    {"F","Faraday","96485.3321233100184","C/mol","964853321233100184/10^13",Origin::Defined},
    {"p0","Standard atmosphere","101325","Pa","101325",Origin::Defined},
    {"me","Electron mass","9.1093837139e-31","kg","91093837139*10^(-41)",Origin::CODATA},
    {"mp","Proton mass","1.67262192595e-27","kg","167262192595*10^(-38)",Origin::CODATA},
    {"u","Atomic mass unit","1.66053906892e-27","kg","166053906892*10^(-38)",Origin::CODATA},
    {"a","Fine structure","7.2973525643e-3","dimensionless","72973525643*10^(-13)",Origin::CODATA},
    {"eps0","Vacuum permittivity","8.8541878188e-12","F/m","88541878188*10^(-22)",Origin::CODATA},
    {"mu0","Vacuum permeability","1.25663706127e-6","N/A^2","125663706127*10^(-17)",Origin::CODATA},
    {"Cs","Caesium frequency","9192631770","Hz","9192631770",Origin::SI},
    {"Kcd","Luminous efficacy","683","lm/W at 540 THz","683",Origin::SI}
};
} // namespace study
