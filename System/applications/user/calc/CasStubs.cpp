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

#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"
#include "filesystem/fatfs/ff.h"

#include "giac.h"
#include "gen.h"
#include "plot.h"
#include "prog.h"
#include "k_csdk.h"

/* Global Giac context pointer (used by CalcEngine.cpp and libcas) */
giac::context *contextptr = nullptr;

/* Console capture buffer for xcas::dConsolePut() warnings / print() output */
static char g_cas_console_buf[512];
static size_t g_cas_console_len = 0U;

extern "C" void cas_console_clear(void) {
    g_cas_console_len = 0U;
    g_cas_console_buf[0] = '\0';
}

extern "C" const char *cas_console_get(void) {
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
        giac::tab48 = (giac::twelve_int *)0x02004000; /* 256 * 48 B = 12 KB */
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
    (void)x; (void)y; (void)w; (void)h; (void)c;
}
void os_set_pixel(int x, int y, int c) {
    (void)x; (void)y; (void)c;
}
int os_get_pixel(int x, int y) {
    (void)x; (void)y;
    return 0;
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

#undef DEFINE_CAS_STUB_AT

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

void console_main(const giac::context *ctx, const char *s) {
    (void)ctx;
    (void)s;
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
