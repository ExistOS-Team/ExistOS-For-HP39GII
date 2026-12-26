/*
 * Minimal Giac CAS runtime & platform stubs for native ExistOS.
 *
 * Completely replaces precompiled Libs/libkcasgui.libcpp, khicas_lib,
 * and libcas.libcpp(k_cppsdk.o), reclaiming ~23+ KB static RAM and ~795 KB VROM
 * while routing Giac abort checks (back_key_pressed) and console output
 * (xcas::dConsolePut) cleanly into ExistOS's native Calc engine.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string>
#include <cstdlib>
#include <new>

#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"
#include "filesystem/fatfs/ff.h"

// Must precede giac.h -> first.h, just as in Giac's giacPCH.h.
// Otherwise mpz_t is declared as GNU GMP here but LibTomMath in the CAS.
#include "Libs/src/khicas/config.h"
#include "giac.h"
static_assert(sizeof(mpz_t) == sizeof(mp_int), "HP39 Giac integer ABI");
#include "gen.h"
#include "plot.h"
#include "hp39_legacy_raster.h"
#include "plot3d.h"
#include "tex.h"
#include "help.h"
#include "mathml.h"
#include "cocoa.h"
#include "pari.h"
#include "isom.h"
#include "quater.h"
#include "prog.h"
#include "k_csdk.h"

// The platform interface stays callable from an independent native module.
// Do not inline the replaceable nothrow allocator into Giac callers or
// discard buffered console stores just because the present UI has no reader.
#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 9
#define HP39_NATIVE_BOUNDARY __attribute__((used,externally_visible,noipa))
#else
#define HP39_NATIVE_BOUNDARY
#endif

/* Global Giac context pointer (used by CalcEngine.cpp and libcas) */
giac::context *contextptr = nullptr;

/* Console capture buffer for xcas::dConsolePut() warnings / print() output */
static char g_cas_console_buf[512];
static size_t g_cas_console_len = 0U;

extern "C" HP39_NATIVE_BOUNDARY void cas_console_clear(void) {
    g_cas_console_len = 0U;
    g_cas_console_buf[0] = '\0';
}

extern "C" HP39_NATIVE_BOUNDARY const char *cas_console_get(void) {
    return g_cas_console_buf;
}

/*
 * Fast fixed-address small-object slab tables for Giac (28 KB total at
 * 0x02000000..0x02006FFF, reclaiming the 4 KB screen_1bpp gap previously
 * reserved for legacy 1bpp KhiCAS).
 */
extern "C" void giac_ensure_slab_init(void) {
    static bool slab_inited = false;
    if (!slab_inited) {
        giac::tab16 = (giac::four_int *)0x02000000;   /* 256 * 16 B = 4 KB  */
        giac::tab24 = (giac::six_int *)0x02001000;    /* 512 * 24 B = 12 KB */
        giac::tab32 = (giac::eight_int *)0x02004000;  /* 384 * 32 B = 12 KB */
        giac::tab48 = 0;
        slab_inited = true;
    }
}

/* ============================================================================
 * 1. Global display / locale / UI state symbols referenced by libcas.libcpp
 * ============================================================================ */

extern const int LCD_WIDTH_PX = 256;
extern const int LCD_HEIGHT_PX = 127;

const char *gettext(const char *s) {
    return (s != nullptr) ? s : "";
}

int exam_bg() {
    return 0;
}

extern "C" {

int lang = 0;
short int nspirelua = 0;
bool warn_nr = false;

int select_item(const char **ptr, const char *title, bool askfor1) {
    (void)ptr;
    (void)title;
    (void)askfor1;
    return -1;
}

/* ============================================================================
 * 2. Overrides for libcas.libcpp(k_cppsdk.o) & direct platform hooks
 * ============================================================================ */

short exam_mode = 0;
short nspire_exam_mode = 0;
unsigned exam_start = 0;
int exam_duration = 0;
short int shutdown_state = 0;
int (*shutdown)() = nullptr;

bool back_key_pressed() {
    return giac::ctrl_c || giac::interrupted || giac::kbd_interrupted;
}

double millis() {
    return (double)ll_get_time_ms();
}

void os_wait_1ms(int ms) {
    if (ms > 0) {
        vTaskDelay(pdMS_TO_TICKS((uint32_t)ms));
    }
}

const char *read_file(const char *filename) {
    (void)filename;
    return nullptr;
}

bool write_file(const char *filename, const char *s, size_t len) {
    (void)filename;
    (void)s;
    (void)len;
    return false;
}

bool erase_file(const char *filename) {
    (void)filename;
    return false;
}

int os_file_browser(const char **filenames, int maxrecords, const char *extension, int storage) {
    (void)filenames;
    (void)maxrecords;
    (void)extension;
    (void)storage;
    return 0;
}

void enable_back_interrupt() {}
void disable_back_interrupt() {}
void sync_screen() {}
void os_show_graph() {}
void os_hide_graph() {}
void os_fill_rect(int x, int y, int w, int h, int c) {
    hp39_legacy_raster::ActiveSink::rectangle(x,y,w,h,c);
}
void os_set_pixel(int x, int y, int c) {
    hp39_legacy_raster::ActiveSink::pixel(x,y,c);
}
int os_get_pixel(int x, int y) {
    return hp39_legacy_raster::ActiveSink::sample(x,y);
}
void statusline(int mode) { (void)mode; }
void statuslinemsg(const char *msg) { (void)msg; }
bool waitforvblank() { return true; }
int getkey(int allow_suspend) { (void)allow_suspend; return 0; }
bool iskeydown(int key) { (void)key; return false; }
bool isalphaactive() { return false; }
bool alphawasactive(int *key) { (void)key; return false; }
void lock_alpha() {}
void reset_kbd() {}
bool os_set_angle_unit(int mode) { (void)mode; return false; }
int os_get_angle_unit() { return 0; }

int RTC_GetTicks(void) {
    return (int)ll_rtc_get_sec();
}

void RTC_SetDateTime(unsigned char *t) {
    (void)t;
}

int GetKey(int *key) {
    if (key != nullptr) {
        *key = 0U;
    }
    return 0;
}

bool file_exists(const char *filename) {
    if (filename == nullptr || filename[0] == '\0') {
        return false;
    }
    FILINFO fno;
    return (f_stat(filename, &fno) == FR_OK);
}

void vGL_putString(int x, int y, const char *s, int fg, int bg, int sz) {
    (void)x; (void)y; (void)s; (void)fg; (void)bg; (void)sz;
}

} /* extern "C" */

/* ============================================================================
 * 3. giac:: runtime, turtle & interactive UI stubs
 * ============================================================================ */

namespace giac {

unsigned int rtc_get_tick_ms() {
    return (unsigned int)ll_get_time_ms();
}

static logo_turtle g_stub_turtle;
logo_turtle *turtleptr = &g_stub_turtle;

logo_turtle &turtle() {
    return g_stub_turtle;
}

gen turtle_state(const context *ctx) {
    (void)ctx;
    return zero;
}

static gen stub_unavail(const gen &g, GIAC_CONTEXT) {
    (void)g;
    (void)contextptr;
    return gensizeerr("Not available");
}

gen _efface_logo(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }
gen _tourne_droite(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }
gen _tourne_gauche(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }
gen _rond(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }
gen _ecris(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }
gen _position(const gen &g, GIAC_CONTEXT) { return stub_unavail(g, contextptr); }

gen select_var(const context *ctx) {
    (void)ctx;
    return zero;
}

int showCatalog(char *insertText, int preselect, int menupos, const context *ctx) {
    (void)insertText; (void)preselect; (void)menupos; (void)ctx;
    return 0;
}

int confirm(const char *msg1, const char *msg2, bool acexit, int y) {
    (void)msg1; (void)msg2; (void)acexit; (void)y;
    return 0;
}

int inputline(const char *msg1, const char *msg2, std::string &s, bool numeric, int ypos, const context *ctx) {
    (void)msg1; (void)msg2; (void)s; (void)numeric; (void)ypos; (void)ctx;
    return 0;
}

/* 41 ABI-safe lexer unary_function_ptr entries (never NULL) */
#define DEFINE_CAS_STUB_AT(name, str) \
    static const char _##name##_s[] = str; \
    static define_unary_function_eval(__##name, &stub_unavail, _##name##_s); \
    define_unary_function_ptr5(at_##name, alias_at_##name, &__##name, 0, true)

DEFINE_CAS_STUB_AT(forward, "forward");
DEFINE_CAS_STUB_AT(heading, "heading");
DEFINE_CAS_STUB_AT(towards, "towards");
DEFINE_CAS_STUB_AT(backward, "backward");
DEFINE_CAS_STUB_AT(pencolor, "pencolor");
DEFINE_CAS_STUB_AT(position, "position");
DEFINE_CAS_STUB_AT(hideturtle, "hideturtle");
DEFINE_CAS_STUB_AT(showturtle, "showturtle");
DEFINE_CAS_STUB_AT(clearscreen, "clearscreen");
DEFINE_CAS_STUB_AT(leve_crayon, "leve_crayon");
DEFINE_CAS_STUB_AT(pas_de_cote, "pas_de_cote");
DEFINE_CAS_STUB_AT(cache_tortue, "cache_tortue");
DEFINE_CAS_STUB_AT(turtle_stack, "turtle_stack");
DEFINE_CAS_STUB_AT(baisse_crayon, "baisse_crayon");
DEFINE_CAS_STUB_AT(current_sheet, "current_sheet");
DEFINE_CAS_STUB_AT(disque_centre, "disque_centre");
DEFINE_CAS_STUB_AT(montre_tortue, "montre_tortue");
DEFINE_CAS_STUB_AT(tourne_droite, "tourne_droite");
DEFINE_CAS_STUB_AT(tourne_gauche, "tourne_gauche");
DEFINE_CAS_STUB_AT(dessine_tortue, "dessine_tortue");
DEFINE_CAS_STUB_AT(triangle_plein, "triangle_plein");
DEFINE_CAS_STUB_AT(polygone_rempli, "polygone_rempli");
DEFINE_CAS_STUB_AT(rectangle_plein, "rectangle_plein");
DEFINE_CAS_STUB_AT(fin_enregistrement, "fin_enregistrement");
DEFINE_CAS_STUB_AT(debut_enregistrement, "debut_enregistrement");
DEFINE_CAS_STUB_AT(cap, "cap");
DEFINE_CAS_STUB_AT(jump, "jump");
DEFINE_CAS_STUB_AT(rond, "rond");
DEFINE_CAS_STUB_AT(skip, "skip");
DEFINE_CAS_STUB_AT(vers, "vers");
DEFINE_CAS_STUB_AT(ecris, "ecris");
DEFINE_CAS_STUB_AT(penup, "penup");
DEFINE_CAS_STUB_AT(saute, "saute");
DEFINE_CAS_STUB_AT(signe, "signe");
DEFINE_CAS_STUB_AT(speed, "speed");
DEFINE_CAS_STUB_AT(avance, "avance");
DEFINE_CAS_STUB_AT(crayon, "crayon");
DEFINE_CAS_STUB_AT(disque, "disque");
DEFINE_CAS_STUB_AT(efface, "efface");
DEFINE_CAS_STUB_AT(recule, "recule");
DEFINE_CAS_STUB_AT(repete, "repete");

/* Pruned non-HP39GII Giac modules (plot3d, tex, help, mathml, isom, quater, pari):
 * Keep lexer & symbol resolution ABI-safe while dropping ~125 KB of unused code/rodata. */
DEFINE_CAS_STUB_AT(volume, "volume");
DEFINE_CAS_STUB_AT(sphere, "sphere");
DEFINE_CAS_STUB_AT(cylindre, "cylindre");
DEFINE_CAS_STUB_AT(plan, "plan");
DEFINE_CAS_STUB_AT(tetraedre, "tetraedre");
DEFINE_CAS_STUB_AT(octaedre, "octaedre");
DEFINE_CAS_STUB_AT(dodecaedre, "dodecaedre");
DEFINE_CAS_STUB_AT(icosaedre, "icosaedre");
DEFINE_CAS_STUB_AT(cone, "cone");
DEFINE_CAS_STUB_AT(demi_cone, "demi_cone");
DEFINE_CAS_STUB_AT(perpendiculaire_commune, "perpendiculaire_commune");
DEFINE_CAS_STUB_AT(polyedre, "polyedre");
DEFINE_CAS_STUB_AT(prisme, "prisme");
DEFINE_CAS_STUB_AT(parallelepipede, "parallelepipede");
DEFINE_CAS_STUB_AT(pyramide, "pyramide");
DEFINE_CAS_STUB_AT(tetraedre_centre, "tetraedre_centre");
DEFINE_CAS_STUB_AT(cube, "cube");
DEFINE_CAS_STUB_AT(cube_centre, "cube_centre");
DEFINE_CAS_STUB_AT(aretes, "aretes");
DEFINE_CAS_STUB_AT(quadrique, "quadrique");
DEFINE_CAS_STUB_AT(est_cospherique, "est_cospherique");
DEFINE_CAS_STUB_AT(convert3d, "convert3d");
DEFINE_CAS_STUB_AT(graph2tex, "graph2tex");
DEFINE_CAS_STUB_AT(graph3d2tex, "graph3d2tex");
DEFINE_CAS_STUB_AT(latex, "latex");
DEFINE_CAS_STUB_AT(TeX, "TeX");
DEFINE_CAS_STUB_AT(mathml, "mathml");
DEFINE_CAS_STUB_AT(spread2mathml, "spread2mathml");
DEFINE_CAS_STUB_AT(isom, "isom");
DEFINE_CAS_STUB_AT(mkisom, "mkisom");
DEFINE_CAS_STUB_AT(quaternion, "quaternion");
DEFINE_CAS_STUB_AT(pari, "pari");
DEFINE_CAS_STUB_AT(pari_unlock, "pari_unlock");

#undef DEFINE_CAS_STUB_AT

gen do_point3d(const gen &g) { (void)g; return undef; }
bool is3d(const gen &g) { (void)g; return false; }
bool perpendiculaire_commune(const gen &d1, const gen &d2, gen &M, gen &N, vecteur &n, GIAC_CONTEXT) {
    (void)d1; (void)d2; (void)M; (void)N; (void)n; (void)contextptr;
    return false;
}
gen similitude3d(const vecteur &centrev, const gen &angle, const gen &rapport, const gen &b, int symrot, GIAC_CONTEXT) {
    (void)centrev; (void)angle; (void)rapport; (void)b; (void)symrot; (void)contextptr;
    return undef;
}
gen hypersphere_equation(const gen &g, const vecteur &xyz) { (void)g; (void)xyz; return undef; }
vecteur interpolyedre(const vecteur &p, const gen &bb, GIAC_CONTEXT) {
    (void)p; (void)bb; (void)contextptr;
    return vecteur();
}
vecteur interdroitehyperplan(const gen &a, const gen &b, GIAC_CONTEXT) {
    (void)a; (void)b; (void)contextptr;
    return vecteur();
}
vecteur interhyperplan(const gen &p1, const gen &p2, GIAC_CONTEXT) {
    (void)p1; (void)p2; (void)contextptr;
    return vecteur();
}
vecteur interhypersurfacecurve(const gen &a, const gen &b, GIAC_CONTEXT) {
    (void)a; (void)b; (void)contextptr;
    return vecteur();
}
vecteur inter2hypersurface(const gen &a, const gen &b, GIAC_CONTEXT) {
    (void)a; (void)b; (void)contextptr;
    return vecteur();
}
vecteur interplansphere(const gen &a, const gen &b, GIAC_CONTEXT) {
    (void)a; (void)b; (void)contextptr;
    return vecteur();
}
gen hyperplan2hypersurface(const gen &g) { (void)g; return undef; }
gen hypersphere2hypersurface(const gen &g) { (void)g; return undef; }
gen hypersurface_equation(const gen &g, const vecteur &xyz, GIAC_CONTEXT) {
    (void)g; (void)xyz; (void)contextptr;
    return undef;
}
bool hyperplan_normal_point(const gen &g, vecteur &n, vecteur &P) {
    (void)g; (void)n; (void)P;
    return false;
}
vecteur rand_3d() { return vecteur(); }
bool normal3d(const gen &n, vecteur &v1, vecteur &v2) {
    (void)n; (void)v1; (void)v2;
    return false;
}
gen plotparam3d(const gen &f, const vecteur &vars, double x0, double x1, double y0, double y1,
                double z0, double z1, double u0, double u1, double v0, double v1,
                bool densityplot, bool autoscale, const vecteur &attributs, double ustep,
                double vstep, const gen &eq, const vecteur &eqvars, GIAC_CONTEXT) {
    (void)f; (void)vars; (void)x0; (void)x1; (void)y0; (void)y1; (void)z0; (void)z1;
    (void)u0; (void)u1; (void)v0; (void)v1; (void)densityplot; (void)autoscale;
    (void)attributs; (void)ustep; (void)vstep; (void)eq; (void)eqvars; (void)contextptr;
    return undef;
}
gen plotimplicit(const gen &f_orig, const gen &x, const gen &y, const gen &z,
                 double xmin, double xmax, double ymin, double ymax, double zmin, double zmax,
                 int nxstep, int nystep, int nzstep, double eps, const vecteur &attributs,
                 bool unfactored, bool cklinear, const context *ctx) {
    (void)f_orig; (void)x; (void)y; (void)z;
    (void)xmin; (void)xmax; (void)ymin; (void)ymax; (void)zmin; (void)zmax;
    (void)nxstep; (void)nystep; (void)nzstep; (void)eps; (void)attributs;
    (void)unfactored; (void)cklinear; (void)ctx;
    return undef;
}
vecteur hyperplan_normal(const gen &g) { (void)g; return vecteur(); }
gen _plan(const gen &args, GIAC_CONTEXT) { return stub_unavail(args, contextptr); }
gen _sphere(const gen &args, GIAC_CONTEXT) { return stub_unavail(args, contextptr); }

std::string gen2tex(const gen &e, GIAC_CONTEXT) {
    (void)e; (void)contextptr;
    return std::string();
}
std::string remove_path(const std::string &st) {
    size_t pos = st.find_last_of("/\\");
    return (pos == std::string::npos) ? st : st.substr(pos + 1);
}
std::string translate_underscore(const std::string &s) { return s; }

const char default_helpfile[] = "aide_cas";
bool isalphan(char ch) {
    return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= 'a' && ch <= 'z') || ch == '_';
}
std::string printint(int i) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", i);
    return std::string(buf);
}
bool has_static_help(const char *&cmd_name, int lang, const char *&howto,
                     const char *&syntax, const char *&examples, const char *&related) {
    (void)cmd_name; (void)lang;
    howto = nullptr; syntax = nullptr; examples = nullptr; related = nullptr;
    return false;
}
std::vector<aide> readhelp(const char *f_name, int &count, bool warn) {
    (void)f_name; (void)warn;
    count = 0;
    return std::vector<aide>();
}
aide helpon(const std::string &demande, const std::vector<aide> &v, int language, int count, bool with_op) {
    (void)demande; (void)v; (void)language; (void)count; (void)with_op;
    return aide();
}
std::string writehelp(const aide &cur_aide, int language) {
    (void)cur_aide; (void)language;
    return std::string();
}
std::string localize(const std::string &s, int language) {
    (void)language;
    return s;
}
std::string unlocalize(const std::string &s) { return s; }

bool f5(vectpoly &, const gen &order) { (void)order; return false; }
bool cocoa_gbasis(vectpoly &, const gen &order) { (void)order; return false; }
bool cocoa_greduce(const vectpoly &r, const vectpoly &v, const gen &order, vectpoly &res) {
    (void)r; (void)v; (void)order; (void)res;
    return false;
}
longlong memory_usage() { return 0; }

bool pari_galoisconj(const gen &g, vecteur &w, GIAC_CONTEXT) {
    (void)g; (void)w; (void)contextptr;
    return false;
}

} /* namespace giac */

/* ============================================================================
 * 4. xcas:: legacy GUI stubs (dConsolePut captures output cleanly)
 * ============================================================================ */

namespace xcas {

void dConsolePut(const char *s) {
    if (s == nullptr) {
        return;
    }
    while (*s != '\0' && (g_cas_console_len + 1U) < sizeof(g_cas_console_buf)) {
        g_cas_console_buf[g_cas_console_len++] = *s++;
    }
    g_cas_console_buf[g_cas_console_len] = '\0';
}

void displaylogo() {}

int console_main(const giac::context *ctx, const char *s) {
    (void)ctx;
    (void)s;
    return 0;
}

int displaygraph(const giac::gen &ge, const giac::gen &gs, const giac::context *ctx) {
    (void)ge; (void)gs; (void)ctx;
    return 0;
}

giac::gen eqw(const giac::gen &ge, bool editable, const giac::context *ctx) {
    (void)editable; (void)ctx;
    return ge;
}

bool textedit(char *s, int bufsize, bool OKparse, const giac::context *ctx, const char *filename) {
    (void)s; (void)bufsize; (void)OKparse; (void)ctx; (void)filename;
    return false;
}

} /* namespace xcas */

#if defined(HP39) && !defined(__EXCEPTIONS)
// Both ARM nano runtimes otherwise route scalar nothrow new through
// throwing new, which aborts on a failed malloc.  In this firmware
// ordinary scalar delete (including sized delete) releases via free.
// Keep throwing, array and over-aligned entry points untouched.
HP39_NATIVE_BOUNDARY void *operator new(std::size_t n, const std::nothrow_t &) noexcept {
    return std::malloc(n ? n : 1u);
}
#endif
