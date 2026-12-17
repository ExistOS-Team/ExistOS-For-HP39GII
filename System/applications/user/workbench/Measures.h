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
struct Measure { const char *id; double factor; const char *giacUnit; };
struct Family { const char *name; const Measure *units; uint8_t n; };
static constexpr Measure length[] = {
    {"m",1,"_m"},{"ft",0.3048,"_ft"},{"in",0.0254,"_inch"},{"cm",0.01,"_cm"},{"mm",0.001,"_mm"},
    {"km",1000,"_km"},{"mi",1609.344,"_mi"},{"yd",0.9144,"_yd"},{"nmi",1852,"_nmi"},
    {"um",1e-6,nullptr},{"nm",1e-9,"_nm"},{"AU",149597870700.,"_au"}
};
static constexpr Measure temp[]={{"C",1,nullptr},{"F",5./9.,nullptr},{"K",1,"_K"}};
static constexpr Measure mass[]={
    {"kg",1,"_kg"},{"lb",0.45359237,"_lb"},{"oz",0.45359237/16.,"_oz"},{"g",1e-3,"_g"},
    {"mg",1e-6,"_mg"},{"t",1e3,"_t"},{"short ton",907.18474,nullptr},{"stone",0.45359237*14.,nullptr}
};
static constexpr Measure speed[]={
    {"m/s",1,"_(m/s)"},{"km/h",1./3.6,"_(km/h)"},{"mph",0.44704,"_mph"},{"knot",1852./3600.,"_knot"},
    {"ft/s",0.3048,"_(ft/s)"},{"cm/s",0.01,"_(cm/s)"}
};
static constexpr Measure area[]={
    {"m^2",1,"_(m^2)"},{"ft^2",0.09290304,"_(ft^2)"},{"cm^2",1e-4,"_(cm^2)"},{"mm^2",1e-6,"_(mm^2)"},
    {"in^2",0.00064516,"_(inch^2)"},{"km^2",1e6,"_(km^2)"},{"ha",1e4,"_ha"},{"acre",4046.8564224,"_acre"},
    {"mi^2",1609.344*1609.344,"_(mi^2)"}
};
static constexpr Measure volume[]={
    {"L",1,"_L"},{"US gal",3.785411784,"_galUS"},{"UK gal",4.54609,"_galUK"},{"mL",1e-3,"_mL"},
    {"m^3",1e3,"_(m^3)"},{"cm^3",1e-3,"_(cm^3)"},{"in^3",0.016387064,"_(inch^3)"},{"ft^3",28.316846592,"_(ft^3)"},
    {"US fl oz",3.785411784/128.,"_ozfl"},{"UK fl oz",4.54609/160.,"_ozUK"}
};
static constexpr Measure duration[]={
    {"s",1,"_s"},{"min",60,"_min"},{"h",3600,"_h"},{"day",86400,"_d"},{"week",604800,nullptr},
    {"ms",1e-3,"_ms"},{"us",1e-6,nullptr},{"ns",1e-9,"_ns"}
};
static constexpr Measure pressure[]={
    {"Pa",1,"_Pa"},{"kPa",1e3,"_kPa"},{"MPa",1e6,"_MPa"},{"bar",1e5,"_bar"},{"atm",101325,"_atm"},
    {"Torr",101325./760.,"_Torr"},{"psi",0.45359237*9.80665/0.00064516,"_psi"},{"hPa",100,"_hPa"}
};
static constexpr Measure energy[]={
    {"J",1,"_J"},{"kJ",1e3,"_kJ"},{"Wh",3600,"_Wh"},{"kWh",3.6e6,"_kWh"},{"cal(th)",4.184,"_cal"},
    {"kcal(th)",4184,"_kcal"},{"eV",1.602176634e-19,"_eV"},{"ft*lbf",0.3048*0.45359237*9.80665,"_(ft*lbf)"}
};
static constexpr Measure power[]={
    {"W",1,"_W"},{"kW",1e3,"_kW"},{"MW",1e6,"_MW"},{"mW",0.001,"_mW"},
    {"hp(mech)",550.*0.3048*0.45359237*9.80665,"_hp"},{"PS",75.*9.80665,nullptr}
};
static constexpr Measure force[]={
    {"N",1,"_N"},{"kN",1000,"_kN"},{"lbf",0.45359237*9.80665,"_lbf"},{"kgf",9.80665,"_kgf"},{"dyn",1e-5,"_dyn"}
};
static constexpr Measure angle[]={
    {"deg",1,"_deg"},{"rad",57.2957795130823208768,"_rad"},{"grad",0.9,"_gon"},{"turn",360,"_tr"},
    {"arcmin",1./60.,"_arcmin"},{"arcsec",1./3600.,"_arcs"}
};
static constexpr Measure memory[]={
    {"B",1,nullptr},{"bit",0.125,nullptr},{"kB",1e3,nullptr},{"MB",1e6,nullptr},{"GB",1e9,nullptr},{"TB",1e12,nullptr},
    {"KiB",1024,nullptr},{"MiB",1048576,nullptr},{"GiB",1073741824.,nullptr},{"TiB",1099511627776.,nullptr}
};
static constexpr Measure freq[]={
    {"Hz",1,"_Hz"},{"kHz",1e3,"_kHz"},{"MHz",1e6,"_MHz"},{"GHz",1e9,"_GHz"},{"rpm",1./60.,"_rpm"},
    {"rad/s",0.15915494309189533577,"_(rad/s)"}
};
static constexpr Measure accel[]={
    {"m/s^2",1,"_(m/s^2)"},{"g0",9.80665,"_g_"},{"ft/s^2",0.3048,"_(ft/s^2)"},{"Gal",0.01,"_Gal"}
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
    const char *symbol, *name, *display, *units, *expression, *giacUnit;
    Origin origin;
};
static constexpr Constant constants[]={
    {"c","Speed of light","299792458","m/s","299792458","_(m/s)",Origin::SI},
    {"g0","Standard gravity","9.80665","m/s^2","980665/100000","_(m/s^2)",Origin::Defined},
    {"G","Gravitation","6.67430e-11","m^3/(kg s^2)","667430*10^(-16)","_(m^3/(kg*s^2))",Origin::CODATA},
    {"h","Planck constant","6.62607015e-34","J s","662607015*10^(-42)","_(J*s)",Origin::SI},
    {"e","Elementary charge","1.602176634e-19","C","1602176634*10^(-28)","_C",Origin::SI},
    {"k","Boltzmann","1.380649e-23","J/K","1380649*10^(-29)","_(J/K)",Origin::SI},
    {"NA","Avogadro","6.02214076e23","1/mol","602214076*10^15","_(1/mol)",Origin::SI},
    {"R","Molar gas constant","8.31446261815324","J/(mol K)","831446261815324/10^14","_(J/(mol*K))",Origin::Defined},
    {"F","Faraday","96485.3321233100184","C/mol","964853321233100184/10^13","_(C/mol)",Origin::Defined},
    {"p0","Standard atmosphere","101325","Pa","101325","_Pa",Origin::Defined},
    {"me","Electron mass","9.1093837139e-31","kg","91093837139*10^(-41)","_kg",Origin::CODATA},
    {"mp","Proton mass","1.67262192595e-27","kg","167262192595*10^(-38)","_kg",Origin::CODATA},
    {"u","Atomic mass unit","1.66053906892e-27","kg","166053906892*10^(-38)","_kg",Origin::CODATA},
    {"a","Fine structure","7.2973525643e-3","dimensionless","72973525643*10^(-13)",nullptr,Origin::CODATA},
    {"eps0","Vacuum permittivity","8.8541878188e-12","F/m","88541878188*10^(-22)","_(F/m)",Origin::CODATA},
    {"mu0","Vacuum permeability","1.25663706127e-6","N/A^2","125663706127*10^(-17)","_(N/A^2)",Origin::CODATA},
    {"Cs","Caesium frequency","9192631770","Hz","9192631770","_Hz",Origin::SI},
    {"Kcd","Luminous efficacy","683","lm/W at 540 THz","683",nullptr,Origin::SI}
};
inline bool formatConstant(const Constant &c,bool exact,bool withUnit,char *out,size_t cap) {
    const char *base=exact ? c.expression : c.display;
    const char *u=(withUnit && c.giacUnit) ? c.giacUnit : nullptr;
    const bool wrap=u && (strchr(base,'/') || strchr(base,'*') || strchr(base,'^'));
    const size_t blen=strlen(base), ulen=u ? strlen(u) : 0;
    if (blen+ulen+(wrap ? 2 : 0)>=cap) return false;
    char *p=out;
    if (wrap) *p++='(';
    memcpy(p,base,blen); p+=blen;
    if (wrap) *p++=')';
    if (u) { memcpy(p,u,ulen); p+=ulen; }
    *p=0;
    return true;
}
inline bool formatQuantity(const char *val,const Measure &m,bool withUnit,char *out,size_t cap) {
    if (!val || !*val) return false;
    const char *u=(withUnit && m.giacUnit) ? m.giacUnit : nullptr;
    const size_t blen=strlen(val), ulen=u ? strlen(u) : 0;
    if (blen+ulen>=cap) return false;
    memcpy(out,val,blen);
    if (u) memcpy(out+blen,u,ulen);
    out[blen+ulen]=0;
    return true;
}
} // namespace study
