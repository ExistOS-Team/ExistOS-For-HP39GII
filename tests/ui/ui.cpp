// Exercise the firmware's key dispatcher and actual 4bpp renderer without a scheduler.
#include <cassert>
#include <cstring>
#include <cstdint>
#include <cstdio>
#include <vector>
#include <initializer_list>
#include <algorithm>
#include <string>

#define LCD_PIX_W 256
#define LCD_PIX_H 127
enum { INDICATE_LEFT=1, INDICATE_A__Z=2, INDICATE_a__z=4, INDICATE_BUSY=8 };
extern "C" { bool ui_language_zh=false; }
static uint8_t framebuffer[LCD_PIX_W * LCD_PIX_H / 2];
extern "C" uint8_t *SystemGetSharedUiBuffer() { return framebuffer; }
extern "C" void SystemNotifyUserActivity() {}
extern "C" uint32_t getHeapAllocateSize() { return 0; }
extern "C" size_t getTotalHeapCapacity() { return 0; }
static void ll_disp_set_indicator(int,int) {}
static void ll_disp_set_contrast(uint32_t) {}
static uint32_t ll_get_bat_voltage() { return 4000; }
static uint32_t ll_rtc_get_sec() { return 0; }
static uint32_t ll_get_time_ms() { return 1; }
static bool ll_vm_is_key_down(int) { return false; }
static uint32_t ll_vm_pop_key() { return ~0u; }
static bool SystemFSIsMounted() { return false; }
static void SystemUICheckSuspendPoint() {}
static void SystemDrawCalcHome(int,bool) {}
static void vTaskDelay(int) {}
#define pdMS_TO_TICKS(x) (x)

#include "CalcApp.cpp"
#include "vgafont.c"
#include "CalcPlotRpn.h"
#include "../surface/SurfaceApp.cpp"
#include "../python/PythonScratch.h"
bool calcEvalRpnXY(const uint8_t *ops, const uint8_t *args, const double *constants, int len,
                   double x, double y, double *out) {
    return evalRpnProgram(ops,args,constants,len,x,y,false,out);
}


void config_set_calc_deg(bool) {}
void config_set_language_zh(bool zh) {ui_language_zh=zh;}
void config_set_calc_pretty(bool) {}
bool config_get_calc_alpha_once() { return false; }
void config_set_calc_alpha_once(bool) {}
static bool calc_natural=false, calc_auto_solve=true;
bool config_get_calc_natural() { return calc_natural; }
bool config_get_calc_auto_solve() { return calc_auto_solve; }
void config_set_calc_natural(bool enable) { calc_natural=enable; }
void config_set_calc_auto_solve(bool enable) { calc_auto_solve=enable; }
static unsigned format_writes;
void config_set_calc_approx(bool) { ++format_writes; }
static uint8_t display_digits;
static bool display_sci;
uint8_t config_get_calc_digits() { return display_digits; }
bool config_get_calc_scientific() { return display_sci; }
void config_set_calc_display(uint8_t n,bool sci) { display_digits=n; display_sci=sci; }
int config_get_contrast() { return 62; }
void config_set_contrast(int) {}
bool calcEvalSimpleNumeric(const char *s, bool deg, double *v) { return evalSimpleNumericExpr(s, deg, v); }

static int requests;
static bool accept = true;
static bool integral_fixture, integral_fixture_pending, integral_fixture_abort;
CalcEngine::CalcEngine() : m_ready(true), m_has_answer(false), m_busy(false),
    m_rpn_valid{}, m_rpn_is_implicit{} { m_rpn_valid[0]=integral_fixture; }
CalcEngine::~CalcEngine() {}
bool CalcEngine::beginPlotCompile(const char *,bool,double,double,double,double,int,int,bool) {
    ++requests;
    return accept;
}
bool CalcEngine::beginEval(const char *,bool,bool) { return accept; }
bool CalcEngine::beginEquationEval(const char *,bool,bool,const char *,const char *) { return accept; }
bool CalcEngine::evalPlotFast(double,double,int,bool,CalcPlotData *,int,uint32_t *) const { return false; }
bool CalcEngine::evalPlotPointFast(double,bool,double *,int) const { return false; }
bool CalcEngine::evalImplicitPointFast(double,double,bool,double *,int) const { return false; }
bool CalcEngine::beginPlotRootForSlots(bool,int,int,bool,double,double,double) { return false; }
bool CalcEngine::tryDirectRoot(bool,int,int,bool,double,double,double,CalcRootResult &) const { return false; }
bool CalcEngine::beginPlotMeasure(CalcPlotAction action,int,bool,double,double,double) {
    if (action!=PLOT_INTEGRAL || !integral_fixture) return false;
    integral_fixture_pending=true;
    m_busy=true;
    return true;
}
CalcRootResult CalcEngine::measureFastPlot(CalcPlotAction,const CalcPlotData &,bool,double,bool *) const { return {}; }
static CalcGrid grid_reply;
static bool grid_ready;
// Real serialization and rollback run in tests/arm/calc.py. This mailbox
// keeps catalog cells across UI instances and can reject individual jobs.
static CalcGrid saved_grids[2][9];
static CalcGridError grid_error = GRID_OK;
static int grid_writes;
bool CalcEngine::beginGrid(const CalcGrid &g, bool) {
    if (!accept) return false;
    grid_reply = g;
    grid_reply.error = grid_error;
    grid_error = GRID_OK;
    if (!grid_reply.error) {
        auto &slot = saved_grids[g.matrix][g.slot];
        if (g.cmd == GRID_READ) {
            assert(slot.rows);
            grid_reply.rows = slot.rows;
            grid_reply.cols = slot.cols;
            memcpy(grid_reply.cells, slot.cells, sizeof(slot.cells));
        } else if (g.cmd == GRID_SAVE || g.cmd == GRID_CLEAR) {
            slot = g.cmd == GRID_SAVE ? g : CalcGrid{};
            ++grid_writes;
        }
        for (int i=0; i<9; ++i) {
            const auto &item = saved_grids[g.matrix][i];
            grid_reply.sizes[i] = g.matrix ? item.rows*8 + item.cols : item.rows;
        }
    }
    grid_ready = true;
    return true;
}
bool CalcEngine::takeGrid(CalcGrid *out) {
    if (!grid_ready || !out) return false;
    if (grid_reply.error) out->error = grid_reply.error;
    else *out = grid_reply;
    grid_ready = false;
    return true;
}
bool CalcEngine::beginListVars() { return false; }
bool CalcEngine::beginPurgeVar(const char *) { return false; }
bool CalcEngine::beginReset() { return false; }
void CalcEngine::abortCurrent() {}

static void keys(CalcState &s, std::initializer_list<Keys_t> seq) {
    for (auto k : seq) dispatchKey(&s,k,false);
}
static int area, frames;
static uint32_t last_dirty;
static void flush(const uint8_t *, uint32_t x, uint32_t y, uint32_t right, uint32_t bottom) {
    last_dirty=x|(y<<8)|(right<<16)|(bottom<<24);
    area += (right-x+1)*(bottom-y+1);
    ++frames;
}
// Complete mocked jobs only at explicit polling boundaries.
static CalcPlotData *ready_plot;
static bool purged;
CalcPlotData *CalcEngine::takePlotResult() {
    auto p = ready_plot;
    ready_plot = nullptr;
    return p;
}
bool CalcEngine::takeEvalResult(CalcEvalResult *) { return false; }
bool CalcEngine::takePurgeDone() { bool done = purged; purged = false; return done; }
bool CalcEngine::takeVarsList(CalcVarList *) { return false; }
bool CalcEngine::takePlotRoot(CalcRootResult *out) {
    if (!integral_fixture_pending) return false;
    *out={};
    out->action=PLOT_INTEGRAL;
    out->found=!integral_fixture_abort;
    out->aborted=integral_fixture_abort;
    out->integral=1.0/3;
    m_busy=integral_fixture_pending=false;
    return true;
}
bool CalcEngine::takeResetDone() { return false; }

static void templatesAndModes(UI_Display &d) {
    for (int i=0; i<calcCatalogTotalCount(); ++i) {
        CalcState s;
        keys(s, {KEY_MATH});
        assert(s.popup == POPUP_CATALOG && i < s.cat_match_count);
        const CalcCatalogEntry &item = *calcCatalogGet(s.cat_matches[i]);
        s.popup_sel = i;
        keys(s, {KEY_ENTER});
        assert(!strcmp(s.editor.buf, item.tmpl));
        const char *start = s.editor.buf;
        const char *slot = strchr(start,'(') + 1;
        if (slot[0]=='[' && slot[1]==']') ++slot;
        if (!strcmp(item.name,"rand")) slot = start + strlen(start);
        if (!strncmp(item.name,"normald",7) || !strcmp(item.name,"normal_cdf") ||
            !strcmp(item.name,"normal_icdf"))
            slot = strchr(start,')');
        assert(s.editor.cursor == slot-start);
        if (!strcmp(item.name,"sum")) {
            keys(s,{KEY_XTPHIN});
            assert(!strcmp(s.editor.buf,"sum(x,x,,)"));
            keys(s,{KEY_SHIFT,KEY_DOWN,KEY_SHIFT,KEY_DOWN,KEY_2,
                    KEY_SHIFT,KEY_DOWN,KEY_4});
            assert(!strcmp(s.editor.buf,"sum(x,x,2,4)"));
        } else if (!strcmp(item.name,"product") || !strcmp(item.name,"seq")) {
            keys(s,{KEY_XTPHIN});
            const bool product=!strcmp(item.name,"product");
            assert(!strcmp(s.editor.buf,product ? "product(x,x,,)" : "seq(x,x,,)"));
            keys(s,{KEY_SHIFT,KEY_DOWN,KEY_SHIFT,KEY_DOWN,KEY_1,
                    KEY_SHIFT,KEY_DOWN,KEY_4});
            assert(!strcmp(s.editor.buf,product ? "product(x,x,1,4)" : "seq(x,x,1,4)"));
        }
    }
    const struct { Keys_t key; const char *text; int back; } shortcuts[] = {
        {KEY_1,"approx()",1}, {KEY_2,"round(,)",2}, {KEY_3,"floor()",1},
        {KEY_4,"ceil()",1}, {KEY_5,"lcm(,)",2}, {KEY_6,"median([])",2},
        {KEY_7,"det()",1}, {KEY_8,"rref()",1}, {KEY_9,"rank()",1},
        {KEY_0,"infinity",0}
    };
    for (const auto &item : shortcuts) {
        CalcState s;
        keys(s,{KEY_F2,item.key});
        assert(!s.popup && !strcmp(s.editor.buf,item.text));
        assert(s.editor.cursor==s.editor.len-item.back);
    }
    CalcState s;
    keys(s,{KEY_SHIFT,KEY_PLUS});
    assert(!s.toast_until_ms);
    keys(s,{KEY_XTPHIN});
    assert(!strcmp(s.editor.buf,"sum(x,x,,)"));
    keys(s,{KEY_SHIFT,KEY_DOWN,KEY_SHIFT,KEY_DOWN,KEY_2,
            KEY_SHIFT,KEY_DOWN,KEY_4});
    keys(s,{KEY_SHIFT,KEY_HOME,KEY_UP,KEY_UP});
    assert(s.popup==POPUP_MODES && s.popup_sel==MODE_DIGITS);
    for (int n : {6,9,12,13,0}) {
        keys(s,{KEY_RIGHT});
        renderScreen(&d,&s);
        assert(display_digits==n && !display_sci);
    }
    keys(s,{KEY_LEFT,KEY_UP,KEY_ENTER,KEY_F6});
    assert(display_digits==13 && display_sci && !s.popup);
    assert(!strcmp(s.editor.buf,"sum(x,x,2,4)"));
    for (bool sym:{false,true}) {
        for (auto key : {KEY_ENTER,KEY_F5}) {
            if (!sym && key==KEY_F5) continue;
            for (const auto &entry : {
                std::pair{"sum(,x,2,4)",4}, std::pair{"sum(x,,2,4)",6},
                std::pair{"sum(x,x,,4)",8}, std::pair{"sum(x,x,2,)",10},
                std::pair{"1+int (x,x, \t ,4)*2",14},
                std::pair{"sin(gcd(6,))",10},
                std::pair{"myfunc(1,,4",9},
                std::pair{"int(x,x,2,",10},
                std::pair{"[1,,2]",3}, std::pair{"[,]",1},
                std::pair{"1,,2",2}
            }) {
                CalcState draft;
                if (sym) keys(draft,{KEY_SYMB,KEY_DOWN,KEY_ENTER});
                auto &ed=sym ? draft.plot_edit : draft.editor;
                editorSetText(&ed,entry.first,sym ? SYMB_VIS : CALC_ED_VIS_CHARS);
                const int before=requests;
                keys(draft,{key});
                assert(ed.cursor==entry.second && !strcmp(ed.buf,entry.first));
                assert(requests==before && !draft.eval_pending && !draft.plot_compile_queue);
                assert(!strcmp(draft.toast_msg,"Fill the empty field"));
                if (sym) assert(draft.plot_editing_fx && !draft.plot_expr[1][0]);
            }
        }
    }
    for (auto expr : {"sum([1,2,3])","sum(x,x,2,4)","sum(x,x)",
                      "sum(f(x,2),x,-2,4)", "\"sum(x,x,,4)\"",
                      "long_sum(x,4)","foo()", "[]", "matrix[]",
                      "[1,]", "[[1,2],[3,4],]", "v[..1]", "v[1..,]",
                      "`a,,b`","f(g(),[],\",\")","1+/* [,] */2",
                      "1+#++ ,,, ++#2", "1// ,,,\n+2"}) {
        assert(calcEmptyMathField(expr,strlen(expr))<0);
    }
    config_set_calc_display(0,false);
    printf("UI: %d catalog cursors, sum shortcuts and Modes OK\n",calcCatalogTotalCount());
}

static void atomicConstants() {
    // Offsets are the original CAS bytes. The field mask is independent
    // of the drawing projection and the real movement is checked both ways.
    for (auto expr : {"pi+infinity-oo+inf", "pilot+root+oo2+infVar",
                       "\"pi+infinity\"+`a,oo`+pi", "p+i",
                       "(pi+infinity)/inf"}) {
        auto sample=std::string(expr);
        std::vector<int> edges{0};
        int quote=0;
        if (sample.front()=='"') quote=1; // only the first span includes quotes
        for (int i=0;i<(int)sample.size();) {
            int n=1;
            // Explicit expected character positions, not the implementation's lexer.
            if (sample=="pi+infinity-oo+inf") {
                if (i==0 || i==12) n=2; else if (i==3) n=8; else if (i==15) n=3;
            } else if (quote && i==21) n=2;
            else if (sample=="(pi+infinity)/inf") {
                if (i==1) n=2; else if (i==4) n=8; else if (i==14) n=3;
            }
            edges.push_back(i+=n);
        }
        for (int width : {CALC_ED_VIS_CHARS,SYMB_VIS,8}) {
            CalcEditor ed{};
            editorSetText(&ed,expr,width);
            for (int i=int(edges.size())-1;i>=0;--i) {
                assert(ed.cursor==edges[i] && !strcmp(ed.buf,expr));
                int n;
                assert(calcConstantAcross(ed.buf,ed.len,ed.scroll,&n)<0);
                editorMoveCursor(&ed,-1,width);
            }
            for (auto edge:edges) {
                assert(ed.cursor==edge);
                editorMoveCursor(&ed,1,width);
            }
        }
    }
    CalcEditor ed{};
    editorSetText(&ed, "p+i", CALC_ED_VIS_CHARS);
    editorMoveCursor(&ed,-1,CALC_ED_VIS_CHARS);
    assert(editorBackspace(&ed,CALC_ED_VIS_CHARS));
    assert(!strcmp(ed.buf,"pi") && ed.cursor==2);
    assert(editorBackspace(&ed,CALC_ED_VIS_CHARS) && !ed.len);
    for (auto expr:{"-infinity","-oo","-inf","-pi"}) {
        editorSetText(&ed,expr,SYMB_VIS);
        assert(editorBackspace(&ed,SYMB_VIS) && !strcmp(ed.buf,"-") && ed.cursor==1);
    }
    puts("PASS atomic constant cursor and scroll endpoints, quoted names, join and whole delete");
}

static void navigation(UI_Display &d) {
    CalcState s;
    keys(s, {KEY_SYMB, KEY_PLOT, KEY_NUM});
    renderScreen(&d, &s);
    assert(requests == 1 && !s.plot_compile_queue);
    keys(s, {KEY_SYMB, KEY_F2, KEY_NUM});
    assert(s.mode == MODE_SYMB && !s.plot_enabled[0]);
    keys(s, {KEY_PLOT});
    assert(s.mode == MODE_SYMB);
    for (int i = 1; i < 4; ++i) keys(s, {KEY_DOWN, KEY_XTPHIN, KEY_2, KEY_ENTER});
    keys(s, {KEY_APPS, KEY_8, KEY_PLOT});
    assert(!strcmp(s.plot_expr[0], "sin(x)") && !s.plot_enabled[0] && s.mode == MODE_SYMB);
    assert(!strcmp(s.editor.buf, "8"));
    keys(s, {KEY_F3, KEY_APPS, KEY_PLOT});
    assert(!strcmp(s.plot_expr[3], "8") && s.plot_trace_fn == 3);

    CalcState t;
    keys(t, {KEY_SHIFT, KEY_NUM, KEY_DOWN, KEY_F1, KEY_0, KEY_F5});
    assert(t.popup == POPUP_NUM_SETUP);
    keys(t, {KEY_F1, KEY_SHIFT, KEY_3, KEY_F5});
    assert(t.mode == MODE_TABLE && fabs(t.table_custom_step - M_PI) < 1e-14);
    keys(t, {KEY_SHIFT, KEY_PLOT, KEY_F4, KEY_F5});
    assert(t.popup == POPUP_PLOT_SETUP && t.form_buf[0][0] == 0);
    strcpy(t.form_buf[0], "-1e308");
    strcpy(t.form_buf[1], "1e308");
    keys(t, {KEY_F5});
    assert(t.popup == POPUP_PLOT_SETUP);
    keys(t, {KEY_F2, KEY_F5, KEY_SHIFT, KEY_PLOT, KEY_F5});
    assert(t.mode == MODE_PLOT && t.plot_x_max == 2*M_PI);
    keys(t, {KEY_MATH, KEY_6, KEY_0, KEY_ENTER});
    assert(traceX(&t) == 0);
    keys(t, {KEY_RIGHT});
    assert(traceX(&t) > 0);
    keys(t, {KEY_SHIFT, KEY_HOME, KEY_ENTER, KEY_F6});
    assert(t.deg_mode && t.plot_compile_queue);
}

// A valid setup can become invalid after a pan or a NUM step change.
static void limits() {
    CalcState s;
    s.mode = MODE_PLOT;
    s.plot_trace_mode = false;
    s.plot_x_min = 0;
    s.plot_x_max = 1.7e308;
    s.plot_y_min = -1.7e308;
    s.plot_y_max = 0;
    assert(usableAxis(s.plot_x_min, s.plot_x_max) && usableAxis(s.plot_y_min, s.plot_y_max));
    keys(s, {KEY_RIGHT});
    assert(s.plot_x_min == 0 && s.plot_x_max == 1.7e308 && !s.plot_pending);
    keys(s, {KEY_DOWN});
    assert(s.plot_y_min == -1.7e308 && s.plot_y_max == 0);
    s.plot_x_min = -1.7e308;
    s.plot_x_max = s.plot_y_min = 0;
    s.plot_y_max = 1.7e308;
    keys(s, {KEY_LEFT, KEY_UP});
    assert(s.plot_x_min == -1.7e308 && s.plot_x_max == 0);
    assert(s.plot_y_min == 0 && s.plot_y_max == 1.7e308);
    s.mode = MODE_TABLE;
    assert(!usableTable(1e16, 1.25)); // rows 2 and 3 collapse
    s.table_x0 = 1e30;
    s.table_custom_step = 1e20;
    assert(usableTable(s.table_x0, s.table_custom_step));
    const int prev = s.table_step_idx;
    for (auto key : {KEY_LEFT, KEY_RIGHT, KEY_F4}) {
        keys(s, {key});
        assert(s.table_custom_step == 1e20 && s.table_step_idx == prev);
    }
    keys(s, {KEY_F3, KEY_RIGHT});
    assert(s.table_custom_step == 0 && s.table_step_idx != prev);
}

static void drafts(UI_Display &d) {
    CalcState s;
    char text[200];
    memset(text, '7', sizeof(text)-1);
    text[sizeof(text)-1] = 0;
    strcpy(s.clipboard, "previous");
    histAppend(&s, "120!", text, "", false, false);
    keys(s, {KEY_SHIFT, KEY_LEFTBRACKET});
    assert(!strcmp(s.clipboard, "previous"));
    keys(s, {KEY_SHIFT, KEY_7});
    pollEngineResults(&s);
    keys(s, {KEY_1, KEY_2, KEY_ENTER, KEY_4, KEY_F3, KEY_F4});
    pollEngineResults(&s);
    assert(!strcmp(s.editor.buf, "mean(L1)"));
    keys(s, {KEY_SHIFT, KEY_F4, KEY_SHIFT, KEY_RIGHT, KEY_ON});
    assert(s.running && s.popup == POPUP_NONE && !s.shift);
    keys(s, {KEY_SHIFT, KEY_4});
    pollEngineResults(&s);
    keys(s, {KEY_1, KEY_1, KEY_ENTER, KEY_2, KEY_SHIFT, KEY_HOME});
    assert(s.popup == POPUP_MATRIX);
    renderScreen(&d, &s);
    accept = false;
    keys(s, {KEY_F5});
    assert(s.grid.editing && s.grid.data.cell(0, 1)[0] == '2');
    accept = true;
    text[191] = 0;
    editorSetText(&s.editor, text, 40);
    keys(s, {KEY_F4});
    assert(s.grid.editing && !strcmp(s.editor.buf, text));
    editorClear(&s.editor);
    keys(s, {KEY_F4});
    pollEngineResults(&s);
    assert(!strcmp(s.editor.buf, "M1"));
    keys(s, {KEY_SHIFT, KEY_4});
    pollEngineResults(&s);
    keys(s, {KEY_1});
    pollEngineResults(&s);
    keys(s, {KEY_F1, KEY_F1, KEY_F1, KEY_F2, KEY_F2, KEY_F2});
    for (int r = 0; r < 5; ++r)
        for (int c = 0; c < 5; ++c) strcpy(s.grid.data.cell(r, c), "1234567890");
    grid_error = GRID_TOO_LONG;
    keys(s, {KEY_F5});
    pollEngineResults(&s);
    assert(s.grid.editing && (s.grid.inputError || s.toast_until_ms));
    if (s.grid.inputError) {
        renderScreen(&d, &s);
        keys(s, {KEY_ON});
    }
    keys(s, {KEY_ON});
    renderScreen(&d, &s);
    keys(s, {KEY_F5});
    renderScreen(&d, &s);
    keys(s, {KEY_ON, KEY_F5, KEY_8});
    assert(s.popup == POPUP_CONFIRM && s.hist_count == 1 && !s.var_gate);
    renderScreen(&d, &s);
    assert(s.var_gate == GRID_ARMED);
    keys(s, {KEY_ON});
    renderScreen(&d, &s);
    assert(s.hist_count == 1);
    histAppend(&s, "2", "2", "", false, false);
    keys(s, {KEY_UP, KEY_BACKSPACE});
    dispatchKey(&s, KEY_BACKSPACE, true);
    assert(s.hist_count == 1);
    keys(s, {KEY_F6, KEY_F5, KEY_8});
    assert(s.popup == POPUP_CONFIRM && !s.var_gate);
    renderScreen(&d, &s);
    assert(s.var_gate == GRID_ARMED);
    keys(s, {KEY_ENTER});
    renderScreen(&d, &s);
    assert(!s.hist_count);
    editorClear(&s.editor);
    keys(s, {KEY_SHIFT, KEY_VARS, KEY_ENTER});
    assert(!strcmp(s.editor.buf, "_"));
}

static void draftsAndSlots(UI_Display &d) {
    CalcState s;
    int full = 0, partial = 0, moves = 0;
    auto move = [&](Keys_t key) {
        keys(s, {key});
        assert(s.dirty_mask == CALC_DIRTY_POPUP);
        area = 0;
        renderScreen(&d, &s);
        partial += area;
        uint8_t expected[sizeof(framebuffer)];
        memcpy(expected, framebuffer, sizeof(expected));
        area = 0;
        s.dirty_mask = CALC_DIRTY_FULL;
        renderScreen(&d, &s);
        full += area;
        assert(!memcmp(expected, framebuffer, sizeof(expected)));
        ++moves;
    };
    auto poll = [&]() {
        pollEngineResults(&s);
        renderScreen(&d, &s);
    };
    keys(s, {KEY_8, KEY_APPS, KEY_APPS, KEY_VIEWS});
    assert(s.running && !s.popup && !s.parked && !strcmp(s.editor.buf,"8"));
    keys(s, {KEY_SHIFT, KEY_VIEWS});
    assert(s.running && !s.popup && s.parked && s.parked->activeB &&
           !s.editor.len && !strcmp(s.parked->editor.buf,"8"));
    keys(s, {KEY_6, KEY_LEFT, KEY_SHIFT, KEY_VIEWS});
    assert(!s.parked->activeB && !strcmp(s.editor.buf,"8") && s.editor.cursor==1);
    keys(s, {KEY_SHIFT, KEY_VIEWS});
    assert(s.parked->activeB && !strcmp(s.editor.buf,"6") && s.editor.cursor==0);
    keys(s, {KEY_HOME, KEY_F5, KEY_VIEWS, KEY_ENTER});
    assert(s.running && s.popup==POPUP_DRAFT_EXIT && !s.var_gate);
    renderScreen(&d,&s);
    assert(s.var_gate&GRID_ARMED);
    keys(s, {KEY_F6});
    renderScreen(&d,&s);
    assert(s.running && !s.popup && !strcmp(s.editor.buf,"6") && s.editor.cursor==0);
    keys(s, {KEY_ON, KEY_SHIFT, KEY_VIEWS});
    assert(!s.parked->activeB && !s.parked->editor.len && !strcmp(s.editor.buf,"8"));
    // Keep the ordinary partial popup paint check even though the old
    // redundant VIEWS grid no longer exists.
    keys(s, {KEY_F5});
    renderScreen(&d,&s);
    move(KEY_DOWN);
    assert(s.popup==POPUP_MENU && s.popup_sel==1);
    keys(s, {KEY_F6, KEY_SYMB});
    assert(s.mode == MODE_SYMB && !s.popup && !strcmp(s.editor.buf, "8"));
    keys(s, {KEY_ENTER, KEY_F1, KEY_2, KEY_VIEWS});
    assert(s.plot_editing_fx && !strcmp(s.plot_edit.buf,"2") && !s.popup);
    keys(s, {KEY_F6, KEY_PLOT});
    assert(s.mode == MODE_PLOT && !strcmp(s.plot_expr[0], "sin(x)") && !s.plot_expr[1][0]);
    keys(s, {KEY_VIEWS, KEY_SHIFT, KEY_VIEWS});
    assert(s.mode==MODE_PLOT && s.popup==POPUP_HELP);
    keys(s, {KEY_F6, KEY_NUM, KEY_VIEWS, KEY_VIEWS});
    assert(!s.popup && s.mode==MODE_TABLE);
    keys(s, {KEY_F6});
    assert(!s.popup && s.mode==MODE_PLOT);
    keys(s, {KEY_NUM});
    assert(!s.popup && s.mode==MODE_TABLE);
    keys(s, {KEY_APPS, KEY_SHIFT, KEY_0});
    assert(s.popup == POPUP_HELP && s.mode == MODE_CALC && !strcmp(s.editor.buf,"8"));
    keys(s, {KEY_APPS});
    assert(s.running && !s.popup);
    grid_error = GRID_RESTORE_FAILED;
    keys(s, {KEY_SHIFT, KEY_4});
    assert(s.popup == POPUP_MATRIX && s.grid.pending);
    renderScreen(&d, &s);
    poll();
    assert(!s.popup && strstr(s.toast_msg, "read failed"));
    keys(s, {KEY_SHIFT, KEY_4});
    poll();
    assert(s.popup == POPUP_MATRIX && !s.grid.editing);
    for (int i=0; i<18; ++i) move(i%2 ? KEY_DOWN : KEY_RIGHT);
    int writes = grid_writes;
    keys(s, {KEY_9, KEY_1, KEY_ENTER, KEY_2, KEY_ENTER, KEY_3, KEY_ENTER, KEY_4});
    assert(s.grid.editing && s.grid.dirty && s.grid.data.slot == 8);
    renderScreen(&d, &s);
    for (int i=0; i<20; ++i) move(i%2 ? KEY_DOWN : KEY_LEFT);
    // Editing, moving and another edit before the next frame must
    // repaint every changed cell. ENTER alone just advances focus.
    for (int i=0; i<8; ++i) {
        move(KEY_9);
        move(KEY_BACKSPACE);
        move(KEY_ENTER);
    }
    keys(s, {KEY_2, KEY_RIGHT, KEY_3, KEY_BACKSPACE, KEY_LEFT, KEY_BACKSPACE});
    assert(s.dirty_mask & CALC_DIRTY_HIST);
    renderScreen(&d, &s);
    keys(s, {KEY_F6, KEY_APPS});
    assert(!s.grid.confirm && s.grid.dirty && s.running && !strcmp(s.toast_msg,"F5: Save    F6: Back"));
    renderScreen(&d, &s);
    grid_error = GRID_IO;
    keys(s, {KEY_F4, KEY_APPS, KEY_HOME});
    assert(s.grid.pending && s.running);
    poll();
    assert(s.grid.editing && s.grid.dirty && !strcmp(s.grid.data.cell(1,1),"4"));
    assert(grid_writes == writes && !strcmp(s.editor.buf, "8"));
    keys(s, {KEY_F5});
    poll();
    assert(!s.grid.editing && s.grid.data.sizes[8] == 18 && !strcmp(s.toast_msg,"M9 saved"));
    assert(grid_writes == ++writes && s.popup == POPUP_MATRIX);
    keys(s, {KEY_ENTER});
    poll();
    assert(!strcmp(s.grid.data.cell(0,0), "1") && !strcmp(s.grid.data.cell(1,1), "4"));
    keys(s, {KEY_BACKSPACE, KEY_9, KEY_VIEWS});
    assert(s.grid.editing && s.grid.dirty && !s.grid.confirm);
    keys(s, {KEY_F6, KEY_VIEWS});
    assert(s.grid.editing && s.grid.dirty && s.grid.confirm && grid_writes==writes);
    keys(s, {KEY_F6});
    assert(s.grid.editing && s.grid.dirty && !s.grid.confirm && grid_writes==writes);
    renderScreen(&d, &s);
    keys(s, {KEY_HOME, KEY_SHIFT, KEY_ON});
    assert(s.running && s.grid.dirty && grid_writes == writes);
    renderScreen(&d, &s);
    keys(s, {KEY_F6});
    renderScreen(&d, &s);
    keys(s, {KEY_F5});
    renderScreen(&d, &s);
    keys(s, {KEY_ENTER});
    poll();
    assert(!strcmp(s.grid.data.cell(0,0), "1") && grid_writes == writes);
    keys(s, {KEY_F6, KEY_F2, KEY_ON});
    assert(!s.grid.confirm && grid_writes == writes);
    renderScreen(&d, &s);
    grid_error = GRID_IO;
    keys(s, {KEY_BACKSPACE});
    renderScreen(&d, &s);
    keys(s, {KEY_F5});
    renderScreen(&d, &s);
    poll();
    assert(s.grid.data.sizes[8] == 18 && grid_writes == writes);
    keys(s, {KEY_F2});
    renderScreen(&d, &s);
    keys(s, {KEY_F5});
    renderScreen(&d, &s);
    poll();
    assert(!s.grid.data.sizes[8] && grid_writes == ++writes);
    keys(s, {KEY_APPS, KEY_SHIFT, KEY_7});
    poll();
    assert(s.mode==MODE_CALC && s.popup==POPUP_LIST);
    keys(s, {KEY_F6, KEY_SYMB, KEY_PLOT});
    // The public shortcut is now on Calc. Also retain the existing unit
    // coverage of grid mailbox/paint while the backing view is Plot.
    openGrid(&s,false);
    poll();
    assert(s.mode==MODE_PLOT && s.popup==POPUP_LIST);
    keys(s, {KEY_8, KEY_5, KEY_ENTER, KEY_7});
    renderScreen(&d, &s);
    for (int i=0; i<10; ++i) move(KEY_DOWN);
    for (int i=0; i<10; ++i) {
        move(KEY_9);
        move(KEY_BACKSPACE);
    }
    // Scroll, wrap and coalesce multiple FIFO moves into one frame.
    for (int i=0; i<20; ++i) keys(s, {KEY_F1});
    renderScreen(&d, &s);
    for (int i=0; i<44; ++i) {
        if (!(i%3)) keys(s, {KEY_UP, KEY_UP});
        move(i < 22 ? KEY_UP : KEY_DOWN);
    }
    // Empty list rows are elided on save. Revert the temporary extension
    // here because this test's mailbox intentionally does not evaluate.
    s.grid.data.rows = 2;
    s.grid.r = s.grid.scroll = 0;
    keys(s, {KEY_F3, KEY_F4});
    poll();
    assert(s.mode == MODE_CALC && !strcmp(s.editor.buf, "8mean(L8)") && grid_writes == ++writes);
    keys(s, {KEY_HOME});
    assert(!s.running && s.exit_code == CALC_EXIT_HOME);
    CalcState again;
    keys(again, {KEY_SHIFT, KEY_7});
    pollEngineResults(&again);
    assert(again.grid.data.sizes[7] == 2);
    keys(again, {KEY_8});
    pollEngineResults(&again);
    assert(!strcmp(again.grid.data.cell(1,0),"7"));
    keys(again, {KEY_F2, KEY_F5});
    pollEngineResults(&again);
    assert(again.grid.data.sizes[7] == 1 && !strcmp(saved_grids[0][7].cells[0], "7"));
    assert(partial < full/3);
    free(s.parked->undo);
    free(s.parked);
    s.parked=nullptr;
    printf("Draft A/B + M/L: %d moves, identical frames, submitted pixels %d -> %d\n", moves, full, partial);
}

// The fit belongs to the viewport, not to whichever slot completes last.
static void autoFit(UI_Display &d) {
    auto complete = [](CalcState &st, bool ok, bool implicit = false) {
        assert(st.plot_pending);
        CalcPlotData p;
        p.slot = st.plot_pending_slot;
        p.x_min = st.pending_x_min;
        p.x_max = st.pending_x_max;
        p.y_min = st.pending_y_min;
        p.y_max = st.pending_y_max;
        p.valid = ok;
        p.is_implicit = implicit;
        if (implicit && ok) {
            assert(p.ensureImplicitBits());
            memset(p.implicit_bits, 0, CALC_PLOT_IMPL_BYTES);
        } else if (ok) {
            p.count = 256;
            for (int i = 0; i < 256; ++i) p.samples.y[i] = 200 + i * .01f;
            p.y_min_auto = 199;
            p.y_max_auto = 204;
        } else {
            strcpy(p.err_msg, "No real points in range");
        }
        ready_plot = &p;
        pollEngineResults(&st);
    };
    for (int bad = 0; bad < 2; ++bad) {
        CalcState s;
        s.plot_enabled[1] = true;
        strcpy(s.plot_expr[1-bad], "200+x/5");
        strcpy(s.plot_expr[bad], "sqrt(-1)");
        keys(s, {KEY_PLOT, KEY_F4});
        int before = requests;
        complete(s, bad != 0);
        assert(s.plot_pending && s.plot_pending_slot == 1);
        complete(s, bad != 1);
        assert(!s.plot_pending && !s.plot_compile_queue && requests == before + 1);
        assert(s.plot_y_fitted && s.plot_y_min == 199 && s.plot_y_max == 204);
        assert(!s.plot_autofit_pending);
        renderScreen(&d, &s);
        keys(s, {KEY_F4});
        assert(!s.plot_y_fitted);
    }
    CalcState t;
    strcpy(t.plot_expr[0], "x^2+y^2=1");
    keys(t, {KEY_PLOT});
    complete(t, true, true);
    double lo = t.plot_y_min, hi = t.plot_y_max;
    int before = requests;
    keys(t, {KEY_F4});
    assert(!t.plot_y_fitted && !t.plot_autofit_pending && t.toast_until_ms);
    assert(t.plot_y_min == lo && t.plot_y_max == hi && requests == before);
    renderScreen(&d, &t);

    for (int mode = 0; mode < 2; ++mode) {
        CalcState a;
        keys(a, {KEY_PLOT, KEY_F4});
        assert(a.plot_pending && a.plot_autofit_pending);
        const double start_lo = a.plot_y_min, start_hi = a.plot_y_max;
        keys(a, {mode ? KEY_BACKSPACE : KEY_F4});
        assert(!a.plot_autofit_pending);
        complete(a, true);
        if (a.plot_pending) complete(a, true);
        assert(!a.plot_y_fitted && !a.plot_autofit_pending && !a.plot_pending);
        if (!mode) {
            assert(a.plot_y_min == start_lo && a.plot_y_max == start_hi);
        } else {
            assert(a.plot_y_min <= 200 && a.plot_y_max >= 200);
            assert(a.plot_y_min != 199 || a.plot_y_max != 204);
        }
    }

    // A manual window selected before the worker returns must take priority.
    CalcState w;
    keys(w, {KEY_PLOT, KEY_F4, KEY_SHIFT, KEY_PLOT, KEY_F1, KEY_ENTER});
    assert(w.mode == MODE_PLOT && w.plot_y_min == -10 && w.plot_y_max == 10);
    complete(w, true);
    if (w.plot_pending) complete(w, true);
    assert(w.plot_y_min == -10 && w.plot_y_max == 10 && !w.plot_autofit_pending);
}

static void adoption() {
    CalcState s;
    keys(s, {KEY_PLOT});
    CalcPlotData result;
    result.is_implicit = result.valid = true;
    result.x_min = s.plot_x_min;
    result.x_max = s.plot_x_max;
    result.y_min = s.plot_y_min;
    result.y_max = s.plot_y_max;
    assert(result.ensureImplicitBits());
    auto bits = result.implicit_bits;
    memset(bits, 0xa5, CALC_PLOT_IMPL_BYTES);
    ready_plot = &result;
    pollEngineResults(&s);
    assert(!result.implicit_bits && s.plot_data[0].implicit_bits == bits);
    memset(bits, 0, CALC_PLOT_IMPL_BYTES);
    s.plot_trace_mode = true;
    calcPlotImplSetBit(bits, s.trace_px, 10);
    calcPlotImplSetBit(bits, s.trace_px, 22);
    assert(plotGetImplicitBranchCount(&s, 0, s.trace_px) == 2);
    keys(s, {KEY_UP});
    assert(s.plot_trace_branch == 1);
    keys(s, {KEY_DOWN});
    assert(s.plot_trace_branch == 0);
    keys(s, {KEY_SYMB, KEY_F3});
    assert(!s.plot_data[0].implicit_bits);
    // An edit supersedes a pending compile even if the window is unchanged.
    keys(s, {KEY_2, KEY_ENTER, KEY_3, KEY_ENTER});
    assert(s.plot_compile_queue == 1);
    result.valid = true;
    result.is_implicit = false;
    ready_plot = &result;
    pollEngineResults(&s);
    assert(!s.plot_data[0].valid && s.plot_pending && !s.plot_compile_queue);
    assert(s.plot_pending_revision == s.plot_revision[0]);
    keys(s, {KEY_ENTER, KEY_F1, KEY_F2, KEY_F5});
    assert(s.plot_editing_fx && !s.popup && s.plot_edit.len > 0 && !s.editor.len);
}

// A full paint of the same state is the oracle, including clipped edges,
// missing points, corner labels and offscreen trace indicators.
static void trace(UI_Display &d) {
    CalcState s;
    s.mode = MODE_PLOT;
    s.trace_px = 0;
    for (int i=0; i<4; ++i) {
        auto &p = s.plot_data[i];
        s.plot_enabled[i] = true;
        strcpy(s.plot_expr[i], "x");
        p.x_min = s.plot_x_min;
        p.x_max = s.plot_x_max;
        p.valid = true;
        p.count = 256;
        for (int x=0; x<256; ++x)
            p.samples.y[x] = x % 47 ? 3*sin(x*0.04+i) : NAN;
    }
    renderScreen(&d, &s);
    // Multi-curve bottom-left legend must stay tight and not erase the Y-axis at x=128.
    assert((framebuffer[(PLOT_Y1 - 5) * (LCD_PIX_W / 2) + (128 / 2)] >> 4) != 0x0F);
    int partial = 0, full = 0;
    for (int n=0; n<510; ++n) {
        keys(s, {n<255 ? KEY_RIGHT : KEY_LEFT});
        area = 0;
        renderScreen(&d, &s);
        partial += area;
        uint8_t saved[sizeof(framebuffer)];
        memcpy(saved, framebuffer, sizeof(saved));
        s.dirty_mask = CALC_DIRTY_FULL;
        area = 0;
        renderScreen(&d, &s);
        full += area;
        assert(!memcmp(saved, framebuffer, sizeof(saved)));
    }
    assert(partial < full/5);
    printf("Trace 510 moves, identical frames, submitted pixels %d -> %d\n", full, partial);
}
// Compare adjacent column rasterisation with the original double projection
// and clipping. Every slope, direction and boundary row is included.
static void columnPairs(UI_Display &d) {
    assert(plotHasUnitColumns(256,-6.5,6.5));
    assert(!plotHasUnitColumns(255,-6.5,6.5));
    assert(!plotHasUnitColumns(256,1e15,1e15+256));
    uint8_t ref[sizeof(framebuffer)];
    d.setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
    const double dx = 13./255;
    for (int a=0; a<PLOT_H; ++a) for (int b=0; b<PLOT_H; ++b) {
        const uint8_t colour=kPlotCurveCol[(a+b)&3];
        d.beginFrame();
        d.draw_box(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1,-1,UI_COL_WHITE);
        for (int px:{1,2,115,166,254,255})
            drawClippedMathSegment(&d,-6.5+dx*(px-1),97-a,-6.5+dx*px,97-b,
                                   -6.5,6.5,0,97,255./13,1,colour,true);
        d.endFrame();
        memcpy(ref,framebuffer,sizeof(ref));
        d.beginFrame();
        d.draw_box(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1,-1,UI_COL_WHITE);
        {
            UI_Display::RasterBatch ink(d);
            for (int px:{1,2,115,166,254,255})
                drawColumnPair(ink,px,PLOT_Y0+a,PLOT_Y0+b,colour);
        }
        d.endFrame();
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    }
    d.resetClip();
    printf("Plot projection: %d directed pairs vs clipped segments\n",PLOT_H*PLOT_H*6);
}

// A different curve or implicit branch should change just the readout,
// label ink and marker. Check overlap with every tag and the corner labels.
static void historyBrowse(UI_Display &d) {
    CalcState s;
    char expr[CALC_EXPR_MAX], digits[CALC_OUT_MAX];
    for (unsigned i=0;i+1<sizeof(expr);++i) expr[i]=i%2 ? '+' : '1'+(i%7);
    for (unsigned i=0;i+1<sizeof(digits);++i) digits[i]='0'+(i%10);
    expr[sizeof(expr)-1]=digits[sizeof(digits)-1]=0;
    uint8_t ref[sizeof(framebuffer)];
    int count=0;
    auto check=[&](std::initializer_list<Keys_t> seq) {
        keys(s,seq);
        area=0; renderScreen(&d,&s);
        assert(s.hist_hscroll<=s.hist_end);
        const int end=s.hist_end, x=s.hist_hscroll, pixels=area;
        memcpy(ref,framebuffer,sizeof(ref));
        s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
        assert(s.hist_end==end && s.hist_hscroll==x);
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++count;
        return pixels;
    };
    for (bool natural:{false,true}) {
        s.pretty_mode=natural;
        s.hist_count=0;
        s.hist_focus=-1;
        histAppend(&s,expr,"123","",false,false);
        s.dirty_mask=CALC_DIRTY_FULL;
        check({KEY_UP,KEY_RIGHT});
        assert(s.hist_focus==0 && s.hist_hscroll==3 && s.hist_end==sizeof(expr)+1-39);
        while (s.hist_hscroll<s.hist_end) check({KEY_SHIFT,KEY_RIGHT});
        assert(check({KEY_RIGHT})==0);
        check({KEY_F6});
        histAppend(&s,"Q",digits,"",false,false);
        histAppend(&s,"sqrt(2)",digits,"",false,false);
        histAppend(&s,expr,digits,"",false,false);
        histAppend(&s,expr,digits,"",true,false);
        histAppend(&s,expr,"matrix[[1/2,2,3,4,5],[6,7,8,9,10],[11,12,13,14,15]]","",false,false);
        histAppend(&s,"Q","12345678901234567890123456789012345678901234567890123456789012345678901/97","",false,false);
        histAppend(&s,"Q","list[1,23456,7,8901,234,56,789,012,34567890,123,45678]","",false,false);
        histAppend(&s,"Q","1/2","0.5",false,false);
        s.dirty_mask=CALC_DIRTY_FULL;
        check({KEY_UP});
        assert(!s.hist_end && check({KEY_RIGHT})==0);
        for (int i=s.hist_count-2; i>=0; --i) {
            check({KEY_UP,KEY_RIGHT});
            assert(s.hist_focus==i && s.hist_hscroll==3);
            if (i>=1 && i<=4) assert(s.hist_end==sizeof(digits)+(i==4?3:1)-39);
            if (i==6 && natural) assert(s.hist[i].layout.primary.height>0);
            check({KEY_RIGHT,KEY_RIGHT,KEY_LEFT});
            while (s.hist_hscroll<s.hist_end) check({KEY_SHIFT,KEY_RIGHT});
            assert(check({KEY_RIGHT})==0 && s.hist_hscroll>0);
            while (s.hist_hscroll) check({KEY_LEFT,KEY_SHIFT,KEY_LEFT});
            assert(check({KEY_LEFT})==0);
        }
        check({KEY_SHIFT,KEY_DOWN,KEY_RIGHT});
        assert(s.hist_focus==8 && !s.hist_end);
        check({KEY_SHIFT,KEY_UP,KEY_RIGHT,KEY_RIGHT});
        assert(!s.hist_focus && s.hist_hscroll==6);
        check({KEY_F6});
        assert(s.hist_focus<0 && s.hist_scroll>=s.hist_count-3 && (natural || s.hist_scroll==s.hist_count-3));
    }
    printf("History: %d exact input/result pans, endpoints, bursts and jumps\n",count);
}

static void listEditing(UI_Display &d) {
    CalcState s;
    keys(s,{KEY_SHIFT,KEY_7});
    pollEngineResults(&s);
    keys(s,{KEY_5});
    renderScreen(&d,&s);
    GridEditor &ed=s.grid;
    CalcGrid &g=ed.data;
    assert(ed.editing && !g.matrix && g.slot==4 && g.rows==1);
    const int writes=grid_writes;
    uint8_t ref[sizeof(framebuffer)];
    int count=0, appends=0, full=0;
    auto check=[&](std::initializer_list<Keys_t> seq, bool append=false) {
        keys(s,seq);
        assert(ed.r>=0 && ed.r<g.rows && ed.scroll>=0 && ed.scroll<=ed.r && ed.r<ed.scroll+5);
        assert(g.rows>=1 && g.rows<=24 && ed.c==0 && !ed.pending);
        area=0; renderScreen(&d,&s);
        if (append) appends+=area;
        memcpy(ref,framebuffer,sizeof(ref));
        area=0; s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
        if (append) full+=area;
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++count;
    };
    check({KEY_F5});
    assert(!ed.confirm && !ed.dirty && s.toast_until_ms);
    for (int i=0;i<24;++i) {
        if (i) check({KEY_ENTER},true);
        check({i%2 ? KEY_2 : KEY_1});
        assert(ed.r==i && g.rows==i+1 && !strcmp(g.cells[i],i%2 ? "2":"1"));
    }
    assert(appends < full);
    check({KEY_SHIFT,KEY_F1});
    assert(g.rows==24 && ed.r==23 && s.toast_until_ms && !strcmp(g.cells[23],"2"));
    check({KEY_SHIFT,KEY_UP});
    assert(ed.r==0 && ed.scroll==0);
    check({KEY_F2});
    assert(g.rows==23 && !strcmp(g.cells[0],"2"));
    check({KEY_RIGHT,KEY_RIGHT});
    assert(ed.r==10 && ed.scroll==10);
    check({KEY_SHIFT,KEY_F1});
    assert(g.rows==24 && !*g.cells[10] && !strcmp(g.cells[11],"2") && !strcmp(g.cells[23],"2"));
    for (auto k:{KEY_F6,KEY_ENTER,KEY_ON,KEY_APPS,KEY_HOME}) {
        check({KEY_SHIFT,KEY_DOWN});
        assert(ed.r==23 && ed.scroll==19);
        check({KEY_F4});
        assert(ed.confirm==GRID_PROMPT_OMIT && ed.after_save==KEY_F4 && ed.r==10);
        check({k});
        assert(!ed.confirm && ed.editing && ed.dirty && !ed.after_save && s.running);
    }
    check({KEY_SHIFT,KEY_F5,KEY_F5});
    assert(ed.after_save==KEY_F5 && ed.confirm==GRID_PROMPT_OMIT);
    grid_error=GRID_IO;
    keys(s,{KEY_F5,KEY_ENTER,KEY_HOME});
    assert(ed.pending && !ed.confirm);
    pollEngineResults(&s);
    assert(!ed.after_save && !ed.pending && ed.dirty && ed.editing && !*g.cells[10]);
    renderScreen(&d,&s);
    check({KEY_7});
    check({KEY_LEFT});
    assert(ed.r==5 && !strcmp(g.cells[10],"7"));
    check({KEY_LEFT,KEY_LEFT});
    assert(!ed.r && !ed.scroll);
    check({KEY_SHIFT,KEY_DOWN,KEY_F2});
    for (int i=0;i<24;++i) {
        check({KEY_F1,KEY_UP});
        assert(ed.r==22 && g.rows==24 && !*g.cells[23]);
        check({KEY_DOWN,KEY_F2});
    }
    check({KEY_ENTER,KEY_UP,KEY_DOWN});
    assert(ed.r==23 && !*g.cells[23] && grid_writes==writes);
    keys(s,{KEY_F5});
    assert(ed.pending && !ed.confirm);
    pollEngineResults(&s);
    assert(!ed.editing && grid_writes==writes+1);
    printf("List: %d exact frames, 23 append pixels %d -> %d\n",count,full,appends);
}

// Prove each accepted fixed-point classification independently, then compare
// the entire rendered frame against the binary64 fall-through path.
static void plotProjection(UI_Display &d) {
    using P=calc_projection::Projector<PLOT_H>;
    P half(97.,1.);
    for (int i=0;i<97;++i)
        assert(half.row(calc_projection::bits(float(i+.5)))==P::uncertain);
    for (float f:{0.f,97.f,-0.f,INFINITY,-INFINITY,NAN})
        assert(half.row(calc_projection::bits(f))==P::uncertain);
    assert(!P(0,ldexp(1.,101)).factor && !P(0,ldexp(1.,-127)).factor);
    assert(!P(513,1).factor && !P(-513,1).factor && !P(NAN,1).factor);
    uint32_t seed=0x19ace021u;
    auto random=[&]() {
        seed ^= seed<<13; seed ^= seed>>17; seed ^= seed<<5; return seed;
    };
    auto fbits=[&]() { uint32_t b=random(); float f; memcpy(&f,&b,sizeof(f)); return f; };
    auto bounded=[](double v) -> float {
        return v>FLT_MAX ? INFINITY : v<-FLT_MAX ? -INFINITY : float(v);
    };
    int ok=0,guarded=0;
    for (int k=-126;k<=100;++k) for (int j=0;j<16;++j) {
        const double scale0=ldexp(1.+random()/4294967296.,k);
        const double hi=(j==0 ? 0. : j==1 ? 512. : j==2 ? -512. :
                         1023.*(random()/4294967296.-.5))/scale0;
        const double lo=hi-97./scale0, scale=97./(hi-lo);
        P p(hi,scale);
        if (!p.factor) continue;
        auto compare=[&](float f) {
            int row=p.row(calc_projection::bits(f));
            if (row==P::uncertain) { ++guarded; return; }
            assert(isfinite(f));
            int exact=f>hi ? P::above : f<lo ? P::below : int((hi-double(f))*scale+.5);
            assert(row==exact); ++ok;
        };
        for (int i=0;i<98;++i) {
            const float f=bounded(hi-(i+.5)/scale);
            compare(f); compare(nextafterf(f,-INFINITY)); compare(nextafterf(f,INFINITY));
            compare(fbits()); compare(bounded(hi-i/scale));
            float a=fbits(),b=fbits();
            if (isfinite(a) && isfinite(b) &&
                calc_projection::reversible(calc_projection::bits(a),calc_projection::bits(b)))
                assert(double(a)+(double(b)-double(a))==double(b));
        }
    }
    assert(ok>500000 && guarded>50000);
    CalcState s;
    s.mode=MODE_PLOT; s.plot_trace_mode=true; s.plot_y_fitted=true;
    for (int j=0;j<4;++j) {
        s.plot_enabled[j]=true; strcpy(s.plot_expr[j],"x");
        auto &p=s.plot_data[j]; p.valid=true;
        p.x_min=s.plot_x_min; p.x_max=s.plot_x_max;
    }
    uint8_t ref[sizeof(framebuffer)];
    int n=0;
    const double windows[][2]={{-3.,3.},{-97.,0.},{0.,97.},{-48.5,48.5},{-1.,2.},
        {-470.,-373.},{410.,507.},{1e20,1e20+1e12},{0.,1e-30},{-1e27,1e27}};
    for (const auto &win:windows) for (int rep=0;rep<48;++rep) {
        const double lo=win[0],hi=win[1],span=hi-lo;
        s.plot_y_min=lo; s.plot_y_max=hi; s.plot_trace_fn=rep%4;
        for (int j=0;j<4;++j) {
            auto &p=s.plot_data[j]; p.count=rep==0 ? 253 : 256;
            float *a=p.samples.y;
            for (int i=0;i<p.count;++i) {
                switch (rep%6) {
                case 0: a[i]=float(lo+span*(i-32)/192.); break;
                case 1: a[i]=float(hi-span*((i*23+j*11)%98+.5)/97.); break;
                case 2: a[i]=float(lo+span*(.5+.78*sin(.04*(i+rep)*j))); break;
                case 3: a[i]=i%29==0 ? NAN : i%7==0 ? -INFINITY : float(lo+span*i/255.); break;
                case 4: a[i]=float(hi-span*(.5+(i%2 ? .30001 : 0.))); break;
                default: a[i]=i%8==0 ? fbits() : float(lo+span*(3.*random()/4294967296.-1.));
                }
            }
        }
        auto draw=[&](bool fast) {
            d.beginFrame(); d.resetClip();
            memset(framebuffer,0x99,sizeof(framebuffer));
            drawPlotCanvas(&d,&s,fast);
            d.endFrame();
        };
        draw(false); memcpy(ref,framebuffer,sizeof(ref));
        draw(true); assert(!memcmp(ref,framebuffer,sizeof(ref))); ++n;
    }
    printf("Plot Q20: %d classified, %d guarded, %d full frame pairs\n",ok,guarded,n);
}

static void traceAnchors() {
    // A visible half-ULP at the endpoints does not imply 256 columns.
    constexpr double edge = 1125899906842624.; // 2^50: gap .125 below, .25 above
    int walks=0;
    for (double sign : {-1.,1.}) {
        auto valid = [sign](double a,double b) {
            return sign>0 ? usableAxis(a,b) : usableAxis(-b,-a);
        };
        assert(!valid(1e15,1e15+20) && !valid(1e15,1e15+31.75));
        assert(valid(1e15,1e15+31.875) && valid(edge-31.875,edge));
        assert(!valid(edge,edge+63.5) && valid(edge,edge+63.75));
        assert(!valid(edge-10,edge+40) && valid(edge-10,edge+53.75));
        for (double base : {1e15,edge-31.875,edge-10,edge}) {
            const double width=base<=edge-31.875 ? 31.875 : 63.75;
            CalcState t;
            t.mode=MODE_PLOT;
            t.plot_x_min=sign>0 ? base : -(base+width);
            t.plot_x_max=sign>0 ? base+width : -base;
            for (int i=0;i<256;++i) {
                const double x=plotPixelToX(&t,i);
                plotJumpTraceToX(&t,x);
                assert(t.trace_px==i && traceX(&t)==x);
                double last=-INFINITY;
                for (int j=0;j<256;++j) {
                    t.trace_px=j;
                    double current=traceX(&t);
                    assert(current>last && current>=t.plot_x_min && current<=t.plot_x_max);
                    last=current;
                }
                t.trace_px=i;
                assert(traceX(&t)==x);
                ++walks;
            }
        }
    }
    CalcState s;
    s.mode=MODE_PLOT;
    s.plot_enabled[1]=true; strcpy(s.plot_expr[1],"x");
    for (double x : {-0.,0.,.123,-M_PI,1./3.,-6.5,6.5,-6.499,6.499}) {
        plotJumpTraceToX(&s,x);
        const int px=s.trace_px;
        const double col=((x-s.plot_x_min)/(s.plot_x_max-s.plot_x_min))*255.;
        assert(px==lround(col));
        for (int i=0;i<64;++i) {
            if (px<=245) keys(s,{KEY_SHIFT,KEY_RIGHT,KEY_2,KEY_SHIFT,KEY_LEFT,KEY_1});
            else keys(s,{KEY_SHIFT,KEY_LEFT,KEY_2,KEY_SHIFT,KEY_RIGHT,KEY_1});
            double after=traceX(&s);
            assert(px==s.trace_px && !memcmp(&x,&after,sizeof(x)));
        }
    }
    plotJumpTraceToX(&s,.123);
    keys(s,{KEY_SHIFT,KEY_0,KEY_SHIFT,KEY_6});
    assert(traceX(&s)==.123 && s.popup==POPUP_NONE);
    for (int i=0;i<12;++i) {
        keys(s,{KEY_PLUS,KEY_RIGHT,KEY_LEFT,KEY_SUBTRACTION});
        assert(traceX(&s)==.123 && (s.trace_px==127 || s.trace_px==128) && s.trace_px==s.anchor_px);
    }
    auto lo=s.plot_x_min,hi=s.plot_x_max;
    keys(s,{KEY_SHIFT,KEY_PLOT});
    strcpy(s.form_buf[0],"1000000000000000");
    strcpy(s.form_buf[1],"1000000000000020");
    keys(s,{KEY_ENTER});
    assert(s.popup==POPUP_PLOT_SETUP && strstr(s.toast_msg,"X too narrow"));
    assert(s.plot_x_min==lo && s.plot_x_max==hi && traceX(&s)==.123);
    keys(s,{KEY_F6});
    s.plot_x_min=1e15; s.plot_x_max=1e15+31.875;
    plotJumpTraceToX(&s,1e15+8);
    keys(s,{KEY_PLUS});
    assert(strstr(s.toast_msg,"precision") && s.plot_x_min==1e15 &&
           s.plot_x_max==1e15+31.875 && traceX(&s)==1e15+8);
    keys(s,{KEY_F1,KEY_PLUS,KEY_F1});
    assert(traceX(&s)==1e15+8); // even rejected Pan zoom cannot lose the anchor
    printf("Trace anchors: %d monotonic one-ULP sweeps, exact reversals and zoom limits\n",walks);
}

static void traceSelection(UI_Display &d) {
    CalcState s;
    s.mode=MODE_PLOT; s.plot_trace_mode=true; s.trace_px=0;
    for (int i=0;i<4;++i) {
        s.plot_enabled[i]=true; strcpy(s.plot_expr[i],"x");
        auto &p=s.plot_data[i];
        p.valid=true; p.count=256;
        p.x_min=s.plot_x_min; p.x_max=s.plot_x_max;
        p.y_min=s.plot_y_min; p.y_max=s.plot_y_max;
        for (int x=0;x<256;++x)
            p.samples.y[x]=x%29==0 ? NAN : i==0 ? p.y_min+.1 : i==1 ? p.y_min-.3 :
                           i==2 ? p.y_max-.05 : 1.5*sin(.03*x);
    }
    s.dirty_mask=CALC_DIRTY_FULL;
    renderScreen(&d,&s);
    int n=0,submitted=0,all=0;
    auto check=[&](std::initializer_list<Keys_t> move) {
        keys(s,move);
        area=0; renderScreen(&d,&s); submitted+=area;
        uint8_t ref[sizeof(framebuffer)];
        memcpy(ref,framebuffer,sizeof(ref));
        area=0; s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s); all+=area;
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++n;
    };
    for (int x=0;x<256;++x) {
        for (auto k : {KEY_2, KEY_4, KEY_UP, KEY_1}) check({k});
        check({KEY_DOWN,KEY_DOWN,KEY_UP,KEY_4,KEY_RIGHT,KEY_1});
    }
    assert(submitted<all/5);
    // Open the menu over visible, clipped and undefined cursor positions.
    // Old marker pixels just outside the panel must not leak through.
    for (int px:{0,1,25,29,128,226,254,255}) {
        for (int slot=0;slot<4;++slot) {
            s.trace_px=px; s.plot_trace_fn=slot;
            s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
            check({KEY_MATH}); check({KEY_DOWN}); check({KEY_ON});
            check({KEY_SHIFT,KEY_F4}); check({KEY_ON});
            check({KEY_6}); check({KEY_ON});
            check({KEY_RIGHT,KEY_6}); check({KEY_0}); check({KEY_ENTER});
            assert(traceX(&s)==0);
            check({KEY_RIGHT,KEY_0});
            check({KEY_F1,KEY_0});
            assert(s.plot_trace_mode && traceX(&s)==0);
            // This loop sets arbitrary cursor pixels as a fresh fixture.
            s.trace_exact_x=NAN;
        }
    }
    // Header-only slope toggle on unsupported slots; y still drives
    // the marker. A combined key batch must preserve the pending repaint.
    check({KEY_5}); assert(s.plot_trace_slope);
    check({KEY_4, KEY_LEFT, KEY_5}); assert(!s.plot_trace_slope);
    check({KEY_MATH, KEY_ON, KEY_5}); assert(s.plot_trace_slope);
    check({KEY_F1}); assert(!s.plot_trace_slope && !s.plot_trace_mode);
    check({KEY_5}); assert(s.plot_trace_mode && s.plot_trace_slope);
    check({KEY_5, KEY_5}); assert(s.plot_trace_slope);
    check({KEY_5}); assert(!s.plot_trace_slope);
    check({KEY_LEFT,KEY_MATH}); check({KEY_ON});
    check({KEY_MATH,KEY_DOWN,KEY_DOWN}); check({KEY_ON});
    setToast(&s,"previous");
    renderScreen(&d,&s); check({KEY_MATH}); check({KEY_ON}); s.toast_until_ms=0;
    s.trace_px=0; s.plot_trace_fn=0;
    s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
    check({KEY_F1,KEY_3}); // Pan → Trace also repaints the softkey
    check({KEY_F1}); check({KEY_2}); check({KEY_SHIFT,KEY_RIGHT,KEY_1});
    s.plot_enabled[1]=false;
    s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
    check({KEY_DOWN}); assert(s.plot_trace_fn==2); // non-contiguous legend
    check({KEY_UP}); assert(s.plot_trace_fn==0);
    check({KEY_2}); check({KEY_3}); // validation toast
    s.toast_until_ms=0;
    s.trace_px=28;
    for (int i=1;i<4;++i) {
        auto &p=s.plot_data[i];
        s.plot_enabled[i]=true;
        p.is_implicit=true;
        assert(p.ensureImplicitBits());
        memset(p.implicit_bits,0,CALC_PLOT_IMPL_BYTES);
        for (int b=0; b<(i==1 ? 3 : i==2 ? 2 : 0); ++b)
            calcPlotImplSetBit(p.implicit_bits,s.trace_px,5+b*44);
    }
    s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
    check({KEY_1});
    check({KEY_5}); assert(s.plot_trace_slope);
    check({KEY_2}); check({KEY_DOWN, KEY_5, KEY_UP}); assert(!s.plot_trace_slope);
    check({KEY_1});
    const int ring[]={0,10,11,12,20,21,30};
    int pos=0;
    for (int i=0;i<70;++i) {
        const bool down=i%11<7;
        check({down ? KEY_DOWN : KEY_UP});
        pos=(pos+(down ? 1 : 6))%7;
        assert(s.plot_trace_fn*10+s.plot_trace_branch==ring[pos]);
    }
    printf("Trace selection: %d equivalent frames, pixels %d -> %d\n",n,all,submitted);
}

static void integralForm(UI_Display &d) {
    integral_fixture=true;
    CalcState s;
    s.mode=MODE_PLOT;
    s.trace_px=128;
    s.trace_exact_x=.25;
    auto &p=s.plot_data[0];
    p.valid=p.used_fast_rpn=true;
    p.count=256; p.x_min=s.plot_x_min; p.x_max=s.plot_x_max;
    for (int i=0; i<256; ++i) p.samples.y[i]=i*.002;
    s.dirty_mask=CALC_DIRTY_FULL;
    renderScreen(&d,&s);
    int count=0;
    auto check=[&](std::initializer_list<Keys_t> seq) {
        keys(s,seq);
        renderScreen(&d,&s);
        uint8_t before[sizeof(framebuffer)];
        memcpy(before,framebuffer,sizeof(before));
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        assert(!memcmp(before,framebuffer,sizeof(before)));
        ++count;
    };
    auto finish=[&](bool cancel) {
        assert(s.follow_root && integral_fixture_pending);
        integral_fixture_abort=cancel;
        pollEngineResults(&s);
        assert(!s.follow_root && !integral_fixture_pending);
        check({});
        assert(!strcmp(s.form_buf[2],cancel ? "Cancelled" : "~ 0.33333333"));
    };
    for (int i=0;i<8;++i) {
        if (i%2) check({KEY_MATH,KEY_9}); else check({KEY_9});
        assert(s.popup==POPUP_INTEGRAL);
        check({KEY_F2}); assert(!strcmp(s.form_buf[0],"0.25"));
        check({KEY_F1,KEY_ENTER}); assert(!strcmp(s.form_buf[2],"Invalid bounds"));
        check({KEY_F3,KEY_ENTER}); check({KEY_DOWN,KEY_1});
        assert(!strcmp(s.form_buf[0],"0") && !strcmp(s.form_buf[1],"1"));
        finish(false);
        check({KEY_F4}); assert(!s.form_buf[2][0]);
        check({KEY_F5}); check({KEY_ON}); finish(true);
        check({KEY_F6});
        assert(s.popup==POPUP_NONE && traceX(&s)==.25 && s.hist_count==0);
    }
    check({KEY_RIGHT,KEY_9,KEY_F3}); check({KEY_ON});
    check({KEY_MATH,KEY_UP,KEY_ENTER}); check({KEY_F6});
    integral_fixture=false;
    printf("Signed integral: %d identical full/incremental form frames and stable cursor\n",count);
}

static void measuredTrace() {
    CalcState s;
    s.mode=MODE_PLOT;
    auto &p=s.plot_data[0];
    p.valid=true; p.count=2; p.x_min=s.plot_x_min; p.x_max=s.plot_x_max;
    p.samples.y[0]=p.samples.y[1]=3;
    CalcRootResult r{PLOT_MINIMUM,true,false,INTEGRAL_OK,.123,0,{0}};
    showPlotAnalysis(&s,0,r);
    double x,y;
    assert(plotGetTracePoint(&s,&x,&y) && x==r.x && y==r.y);
    keys(s,{KEY_NUM});
    char cell[18];
    assert(s.mode==MODE_TABLE && tableX(&s)==r.x);
    formatTableValue(&s,0,r.x,cell,sizeof(cell));
    assert(!strcmp(cell,"0"));
    formatTableValue(&s,0,r.x+.5,cell,sizeof(cell));
    assert(!strcmp(cell,"~3"));
    keys(s,{KEY_F6});
    assert(s.mode==MODE_PLOT && traceX(&s)==r.x);
    invalidatePlotSlot(&s,0);
    p.valid=true;
    formatTableValue(&s,0,r.x,cell,sizeof(cell));
    assert(!strcmp(cell,"~3"));
    // Late or cancelled replies must not reposition a moved cursor.
    s.follow_root=true;
    keys(s,{KEY_RIGHT});
    assert(!s.follow_root && traceX(&s)!=r.x);
    const double now=traceX(&s);
    r.aborted=true;
    showPlotAnalysis(&s,0,r);
    assert(traceX(&s)==now);
}

static void terminal(UI_Display &d) {
    SimpShell term(&d);
    term.prompt();
    uint8_t original[sizeof(framebuffer)];
    term.refresh();
    memcpy(original, framebuffer, sizeof(original));
    char cmd[80];
    memset(cmd, '7', 79);
    cmd[79] = 0;
    frames = 0;
    term.handleInput(cmd);
    assert(term.cmd_len == 79 && frames == 1);
    term.clearInput();
    assert(!term.cmd_len && frames == 2);
    assert(!memcmp(original, framebuffer, sizeof(original)));
}
// Reference the original two independent triangles, using signed division
// directly and re-evaluating each edge from its start on every scanline.
static void surfaceRaster(UI_Display &d) {
    using namespace surface;
    auto triangle=[&](Point a,Point b,Point c,int fill) {
        auto swap=[](Point &a,Point &b) { Point t=a; a=b; b=t; };
        if (a.y>b.y) swap(a,b);
        if (b.y>c.y) swap(b,c);
        if (a.y>b.y) swap(a,b);
        if (a.y==c.y) {
            int lo=a.x,hi=a.x;
            for (int x:{b.x,c.x}) { if (x<lo) lo=x; if (x>hi) hi=x; }
            d.draw_hline(lo,hi,a.y,fill);
            return;
        }
        for (int y=a.y; y<=c.y; ++y) {
            auto x=[&](Point p,Point q) {
                const int slope=q.y==p.y ? 0 : (q.x-p.x)*256/(q.y-p.y);
                return (p.x*256+128+(y-p.y)*slope)/256;
            };
            d.draw_hline(x(a,c), y<b.y ? x(a,b) : x(b,c), y,fill);
        }
    };
    uint32_t seed=0xa7c31fd2u;
    auto randN=[&](unsigned n)->int {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return int(seed%n);
    };
    // Exhaust the reciprocal domain and both signed-division fallbacks.
    for (int dy=1;dy<=196;++dy)
        for (int dx=-416;dx<=416;++dx)
            assert(Painter::slope(dx,dy)==dx*256/dy);
    uint8_t ref[sizeof(framebuffer)];
    d.setClip(0,GraphTop,DisplayRight,GraphBottom);
    auto check=[&](Point a,Point b,Point c,Point e,int i) {
        const int tone=1+randN(15),bg=randN(256);
        const bool wire=i&2, lastX=i&4, lastY=i&8;
        // Production clip skip is optional. Force the slow path here, even
        // for faces wholly outside the screen and completely folded faces.
        d.beginFrame();
        d.clear(bg);
        triangle(a,b,c,17*tone); triangle(a,c,e,17*tone);
        if (wire) {
            d.draw_line(a.x,a.y,b.x,b.y,UI_COL_INK);
            d.draw_line(a.x,a.y,e.x,e.y,UI_COL_INK);
            if (lastX) d.draw_line(b.x,b.y,c.x,c.y,UI_COL_INK);
            if (lastY) d.draw_line(e.x,e.y,c.x,c.y,UI_COL_INK);
        }
        d.endFrame();
        memcpy(ref,framebuffer,sizeof(ref));
        d.clear(bg);
        {
            UI_Display::RasterBatch pixels(d);
            Painter painter={pixels,wire,false};
            painter.face(a,b,c,e,tone,lastX,lastY);
        }
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    };
    for (int i=0; i<16384; ++i) {
        const int x=randN(296)-20,y=randN(117)-2;
        auto point=[&]()->Point {
            if (i&1) return {int16_t(randN(417)-80),int16_t(randN(195)-40)};
            return {int16_t(x+randN(25)-12),int16_t(y+randN(27)-13)};
        };
        Point a=point(),b=point(),c=point(),e=point();
        if (i%11==0) e.y=c.y=b.y=a.y;
        if (i%13==0) c=b;
        if (i%17==0) a.x=b.x=-1;
        if (i%19==0) a.y=c.y=GraphBottom;
        check(a,b,c,e,i);
    }
    // The shared diagonal can run either way. Test every order of the
    // four y coordinates, including horizontal edges and tied endpoints
    // at both clip limits, with odd/even bytes, folds and vertical edges.
    constexpr int16_t ys[]={GraphTop,GraphTop+1,GraphTop+2,
                            GraphBottom-2,GraphBottom-1,GraphBottom};
    constexpr int16_t xs[][4]={
        {0,1,254,255},{255,254,1,0},{0,255,0,255},{255,0,255,0},
        {0,1,1,0},{255,254,254,255},{0,0,255,255},{255,255,0,0},
        {0,0,0,0},{255,255,255,255},{129,128,127,126},{14,233,0,1}
    };
    int n=0;
    for (int16_t ay:ys) for (int16_t by:ys)
        for (int16_t cy:ys) for (int16_t ey:ys)
            for (const auto &x:xs)
                check({x[0],ay},{x[1],by},{x[2],cy},{x[3],ey},n++);
    for (int i=0;i<16384;++i) {
        auto inside=[&]()->Point {
            return {int16_t(randN(256)),int16_t(GraphTop+randN(GraphBottom-GraphTop+1))};
        };
        Point a=inside(),b=inside(),c=inside(),e=inside();
        if (i%4==0) d.setClip(0,GraphTop,DisplayRight,GraphBottom);
        if (i%4==1) d.setClip(17,GraphTop,232,GraphBottom);
        if (i%4==2) d.setClip(0,GraphTop+29,DisplayRight,GraphBottom-13);
        if (i%4==3) d.setClip(127,42,127,43);
        check(a,b,c,e,i);
    }
    d.resetClip();
    printf("PASS %d folded, clipped, tied and flat 3D quads against separate triangles\n",
           2*16384+n);
}
static void compactReadouts(UI_Display &d) {
    uint8_t expected[sizeof(framebuffer)];
    for (int i=0;i<128;++i) {
        const int x=(i%5)*2+2, y=i%2 ? 0 : 119;
        char a[42], b[42];
        const int was=i%42, now=41-was;
        for (int j=0;j<was;++j) a[j]=char(32+(j+i)%95);
        for (int j=0;j<now;++j) b[j]=char(1+(j+i*43)%255);
        a[was]=b[now]=0;
        d.clear(); d.draw_text_raw(x,y,8,UI_COL_INK,-1,b);
        memcpy(expected,framebuffer,sizeof(expected));
        d.clear(); d.draw_text_raw(x,y,8,UI_COL_INK,-1,a);
        assert(d.updateLabel8(x,y,a,b) && !memcmp(expected,framebuffer,sizeof(expected)));
        area=0;
        assert(d.updateLabel8(x,y,b,b) && !area);
        assert(!d.updateLabel8(x+1,y,b,a) && !d.updateLabel8(254,y,b,a));
        d.setClip(x,y,255,y+6);
        assert(!d.updateLabel8(x,y,b,a));
        d.resetClip();
        assert(!area && !memcmp(expected,framebuffer,sizeof(expected)));
    }
}

static void pythonScratch() {
    using pyapp::Scratch;
    Scratch s{};
    assert(s.load(nullptr,0) && !s.load(nullptr,1));
    for (auto q : {"\t","\x80","\x1f","\x7f","\0"}) assert(!s.load(q,1));
    assert(!s.load("a",-1) && !s.load("a",1025));
    assert(s.load("a\r\nb\rc\n",7) && !strcmp(s.text,"a\nb\nc\n"));
    s.locate(3);
    assert(s.pos==4 && s.line()==2);
    s.locate(777);
    assert(s.pos==s.len && s.line()==3);
    const std::string edge(1024,'3');
    s={};
    assert(s.load(edge.data(),1024));
    s.edit(KEY_DOWN,true,0);
    assert(s.scroll(0)==1024 && s.left==1024-39);
    assert(!s.insert("z",1) && !s.insert("z",1,2) && !s.insert("z",-1));
    s.newline();
    assert(s.pos==1024 && s.len==1024 && edge==s.text);
    for (int n=1023;n>=0;--n) {
        s.edit(KEY_BACKSPACE,false,0);
        assert(s.scroll(0)==n && s.left==(n>39?n-39:0));
    }
    assert(!s.len && !s.pos && !s.text[0]);
    const std::string block="  "+edge.substr(0,1020)+":";
    assert(s.load(block.c_str(),1023));
    s.pos=s.len; s.newline();
    assert(s.pos==1023 && s.len==1023 && block==s.text);
    assert(s.edit(KEY_BACKSPACE,true,0)==Scratch::Repaint && s.pending==Scratch::Clear);
    s.clear();
    assert(!s.pos && !s.len && s.dirty && !s.text[0]);
    for (int i=0;i<45;++i) {
        s={};
        s.edit(i<30?KEY_F3:KEY_F4,false,0);
        for (int j=0;j<(i<30?i:i-30);++j) s.edit(KEY_RIGHT,false,0);
        s.edit(KEY_ENTER,false,0);
        assert(!s.palette && s.dirty && s.pos>=0 && s.pos<=s.len);
        if (i<30) assert(s.len==1 && s.text[0]>=32 && s.text[0]<=126 && s.text[0]==Scratch::symbol(i));
        else { const auto &q=Scratch::snippet(i-30);
            assert(!strcmp(s.text,q.code) && s.len==int(strlen(q.code)) && s.pos==s.len-q.back); }
    }
    s={};
    assert(s.load("12345\nab\n123456",15));
    s.pos=4;
    s.edit(KEY_DOWN,false,0); assert(s.pos==8);
    s.edit(KEY_DOWN,false,0); assert(s.pos==13);
    s.edit(KEY_UP,false,0); s.edit(KEY_UP,false,0); assert(s.pos==4);
    // Independent byte-string oracle. Include null last lines, multiline
    // indentation, full-capacity refusal, vertical goals and row redraws.
    s={};
    std::string ref;
    int caret=0, goal=-1;
    uint32_t seed=0x9182a6u;
    for (int i=0;i<20000;++i) {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        const int pick=seed%22;
        const int prevRow=s.line(),prevTop=s.top;
        const int k=pick<2 ? KEY_UP : pick<4 ? KEY_DOWN : pick<7 ? KEY_LEFT :
                    pick<10 ? KEY_RIGHT : pick<14 ? KEY_BACKSPACE : pick<16 ? KEY_ENTER :
                    pick<18 ? KEY_F2 : KEY_1;
        const bool sh=(seed&0x300)==0 && k!=KEY_BACKSPACE;
        const char ch=(seed&0x800) ? 'x' : ':';
        const int n=int(ref.size());
        auto begin=[&](int at) { return at ? int(ref.rfind('\n',at-1)+1) : 0; };
        auto end=[&](int at) { const auto j=ref.find('\n',at); return j==std::string::npos ? n : int(j); };
        int b=begin(caret),e=end(caret);
        if (k==KEY_UP || k==KEY_DOWN) {
            if (sh) { caret=k==KEY_UP?0:n; goal=-1; }
            else {
                if (goal<0) goal=caret-b;
                if ((k==KEY_UP && b) || (k==KEY_DOWN && e<n)) {
                    const int at=k==KEY_UP ? begin(b-1) : e+1;
                    caret=std::min(at+goal,end(at));
                }
            }
        } else {
            goal=-1;
            if (k==KEY_LEFT) caret=sh ? b : std::max(0,caret-1);
            else if (k==KEY_RIGHT) caret=sh ? e : std::min(n,caret+1);
            else if (k==KEY_BACKSPACE) { if (caret) ref.erase(--caret,1); }
            else {
                std::string t;
                if (k==KEY_ENTER) {
                    t="\n";
                    for (int a=b;a<caret && ref[a]==' ';++a) t+=' ';
                    if (caret>b && ref[caret-1]==':') t+="    ";
                } else if (k==KEY_F2) t=sh?"    ":" ";
                else t=ch;
                if (ref.size()+t.size()<=1024) { ref.insert(caret,t); caret+=int(t.size()); }
            }
        }
        const auto redraw=s.edit(k,sh,ch);
        assert(s.len==int(ref.size()) && s.pos==caret && ref==s.text && !s.text[s.len]);
        const int row=s.line(),col=s.scroll(row);
        pyapp::Caption label;
        s.status(label,sh,row,col);
        char status[42];
        if (s.warn) std::snprintf(status,sizeof(status),"%s",s.warn);
        else std::snprintf(status,sizeof(status),"%s%s   L%d C%d   %d/%d B%s",
            sh ? "S " : "",s.alpha==1 ? "abc" : s.alpha==2 ? "ABC" : "123",
            row+1,col+1,s.len,Scratch::Capacity,s.dirty ? " *" : "");
        assert(!strcmp(label.text,status) && label.len==strlen(status));
        assert(row==int(std::count(ref.begin(),ref.begin()+caret,'\n')));
        assert(col==caret-begin(caret) && s.top>=0 && s.top<=row && row<s.top+10);
        assert(s.left>=0 && s.left<=col && col<=s.left+39);
        if (redraw==Scratch::Row) {
            assert(row==prevRow && s.top==prevTop);
            assert(s.start(caret)==b && s.len-s.end(caret)==n-e);
        }
        if (redraw==Scratch::Earlier || redraw==Scratch::Later) {
            assert(row==prevRow+(redraw==Scratch::Earlier ? -1 : 1));
            assert(s.len==n && prevRow>=s.top && prevRow<s.top+Scratch::Height);
        }
    }
}

// A frame can drain several FIFO events, not just the last one. Compare
// incremental caret/pair updates against a full draw under ASan/UBSan.
static void surfaceInput(UI_Display &d) {
    using namespace surface;
    App a{};
    a.init();
    while (a.mesh.busy) a.advance();
    assert(a.key(KEY_F1)<0);
    uint8_t expected[sizeof(framebuffer)];
    unsigned rng=39002;
    auto next=[&](unsigned n) { rng=rng*1664525U+1013904223U; return (rng>>8)%n; };
    const int keys[]={KEY_LEFTBRACKET,KEY_RIGHTBRACKET,KEY_BACKSPACE,KEY_BACKSPACE,
        KEY_SIN,KEY_XTPHIN,KEY_F2,KEY_F3,KEY_1,KEY_2,KEY_DOT,KEY_PLUS,KEY_LN,KEY_SHIFT,
        KEY_LEFT,KEY_RIGHT,KEY_UP,KEY_DOWN,KEY_SUBTRACTION,KEY_MULTIPLICATION};
    for (int tick=0;tick<4500;++tick) {
        if (tick%111==0) assert(a.key(KEY_F4)<0);
        for (int n=1+next(5);n;--n) {
            assert(a.key(keys[next(sizeof(keys)/sizeof(keys[0]))])<0);
            assert(a.editing && !a.mesh.busy);
            assert(memchr(a.draft,0,ExprBytes));
            const int len=strlen(a.draft);
            assert(a.caret>=0 && a.caret<=len);
            int count=0;
            for (int i=0;i<ExprBytes;++i) if (a.generated.has(i)) {
                assert(i<len && a.draft[i]==')');
                ++count;
            }
            assert(count==a.generated.count);
        }
        if (a.redraw || a.dirty) a.draw(&d);
        memcpy(expected,framebuffer,sizeof(expected));
        a.redraw=true;
        a.draw(&d);
        assert(!memcmp(expected,framebuffer,sizeof(expected)));
    }
    puts("Surface editor: 4500 batched input/paint/provenance checks");
}

static void surfaceSections(UI_Display &d) {
    using namespace surface;
    App app{};
    app.init();
    while (app.mesh.busy) app.advance();
    assert(app.mesh.ready);
    app.draw(&d);
    uint8_t expected[sizeof(framebuffer)];
    auto compare=[&]() {
        memcpy(expected,framebuffer,sizeof(expected));
        app.redraw=true;
        app.draw(&d);
        assert(!memcmp(expected,framebuffer,sizeof(expected)));
    };
    auto press=[&](std::initializer_list<int> keys) {
        for (int k:keys) assert(app.key(k)<0);
        area=0;
        if (app.redraw || app.traceOnly || app.traceSwitch || app.cameraOnly || app.progressOnly)
            app.draw(&d);
        int n=area;
        compare();
        return n;
    };
    press({KEY_RIGHT,KEY_UP,KEY_PLUS,KEY_F5,KEY_LEFT,KEY_DOWN});
    const Camera camera=app.view;
    assert(app.trace && !app.section && app.col==11 && app.row==11);
    press({KEY_SHIFT,KEY_F5});
    assert(app.trace && app.section && !app.alongY);
    press({KEY_F2,KEY_RIGHT,KEY_DOWN});
    assert(app.alongY && app.row==12 && app.col==10);
    press({KEY_MATH}); assert(app.help);
    press({KEY_ON,KEY_F1,KEY_RIGHT,KEY_UP});
    assert(!app.help && app.col==11 && app.row==13);
    press({KEY_ENTER});
    assert(!app.section && app.trace && app.col==11 && app.row==13);
    press({KEY_PLOT,KEY_BACKSPACE,KEY_ON});
    assert(app.trace && !app.section && app.col==Half && app.row==Half);
    assert(app.view.azimuth==camera.azimuth && app.view.elevation==camera.elevation &&
           app.view.zoom==camera.zoom);
    press({KEY_F6,KEY_PLOT,KEY_F6});
    assert(!app.section && !app.trace);
    press({KEY_PLOT,KEY_F5,KEY_F6});
    assert(!app.section && !app.trace);
    for (const char *expr:{"sin(x)*cos(y)","1/x","1/(x-0.05)","1/(y-0.05)",
                           "sqrt(1-x^2-y^2)","0","7","x*y"}) {
        Mesh &mesh=app.mesh;
        app.plot(expr,1,-1);
        assert(mesh.busy);
        while (mesh.busy) app.advance();
        assert(!strcmp(mesh.shown.text,expr) && mesh.ready);
        app.draw(&d);
        press({KEY_PLOT});
        for (bool y:{false,true}) {
            for (int j=0;j<Side;++j) {
                Section cut{mesh,j,y};
                for (int i=0;i<Side;++i) {
                    int h=cut.height(i);
                    Point p=Section::point(i,h);
                    assert(h==mesh.heights[y ? i*Side+j : j*Side+i] && p.x==8+10*i);
                    if (h==Hole) assert(p.y==28);
                    else assert(p.y>=32 && p.y<=96);
                    if (expr[0]=='7' || expr[0]=='0') assert(p.y==64);
                    if (i+1<Side && cut.joins(i)) assert(h!=Hole && cut.height(i+1)!=Hole);
                }
                if (!strcmp(expr,"1/x") && !y)
                    assert(cut.height(Half)==Hole && !cut.joins(Half-1) && !cut.joins(Half));
                if (!strcmp(expr,y ? "1/(y-0.05)" : "1/(x-0.05)"))
                    assert(!cut.joins(Half) && cut.joins(Half-1) && cut.joins(Half+1));
            }
            press({y ? KEY_F2 : KEY_F1,KEY_BACKSPACE});
            assert(app.section && app.alongY==y);
            assert(press({KEY_F3})<4600 && press({KEY_LEFT})==0);
            for (int i=1;i<Side;++i) assert(press({KEY_RIGHT})<4600);
            assert(press({KEY_RIGHT})==0);
            for (int j=0;j<Half;++j) press({KEY_UP});
            assert(!press({KEY_UP}));
            press({KEY_F3,KEY_DOWN,KEY_F4,KEY_BACKSPACE});
            assert(app.col==Half && app.row==Half);
        }
        press({KEY_PLOT});
        assert(!app.section && !app.trace);
    }
    // Staging data and scale change, then cancel. The old cut still matches.
    press({KEY_PLOT,KEY_UP,KEY_RIGHT});
    uint8_t before[sizeof(framebuffer)];
    memcpy(before,framebuffer,sizeof(before));
    press({KEY_F6,KEY_F4});
    for (int i=0;i<16;++i) app.advance();
    assert(app.mesh.busy && app.mesh.nextSpan==2);
    press({KEY_ON,KEY_PLOT});
    assert(!app.mesh.busy && app.mesh.span==1 && !memcmp(before,framebuffer,sizeof(before)));
    assert(app.key(KEY_HOME)==SURFACE_HOME && app.key(KEY_APPS)==SURFACE_CALC);
    puts("Surface sections: both axes, 10,000 projections, holes, camera, FIFO, cancelled sampling, partial pixels");
}

static void orbitPreviews(UI_Display &d) {
    using namespace surface;
    struct Check {
        const Mesh &m;
        Projection p;
        int faces;
        void face(Point a,Point b,Point c,Point e,int shade,bool lastX,bool lastY) {
            int u=faces%12, v=faces/12;
            const int i0=p.di>0?2*u:24-2*u, j0=p.dj>0?2*v:24-2*v;
            const int i1=i0+2*p.di, j1=j0+2*p.dj;
            auto corner=[&](Point q,int x,int y) {
                assert(unsigned(x)<25 && unsigned(y)<25);
                Point exact=p.point(x,y,m.heights[25*y+x]);
                assert(q.x==exact.x && q.y==exact.y);
            };
            corner(a,i0,j0); corner(b,i1,j0); corner(c,i1,j1); corner(e,i0,j1);
            int sum=0;
            for(int j=std::min(j0,j1);j<std::max(j0,j1);++j)
                for(int i=std::min(i0,i1);i<std::max(i0,i1);++i)
                    sum+=m.tones[24*j+i];
            assert(shade==(sum+2)/4 && lastX==(u==11) && lastY==(v==11));
            ++faces;
        }
    };
    App a{};
    a.init();
    assert(!previewSuitable(a.mesh));
    while (a.mesh.busy) a.advance();
    assert(previewSuitable(a.mesh));
    a.draw(&d);
    uint8_t prior[sizeof(Mesh)],expected[sizeof(framebuffer)];
    memcpy(prior,&a.mesh,sizeof(prior));
    for (int angle=0;angle<24;++angle)
        for (int e=1;e<=5;++e)
            for (int z=2;z<=8;++z) {
                a.view=Camera{angle,e,z};
                Check verify{a.mesh,Projection(a.view),0};
                paintPreview(a.mesh,a.view,verify);
                assert(verify.faces==144);
            }
    for (int angle=0;angle<24;++angle)
        for (int z=2;z<=8;z+=2)
            for(int wire=0;wire<2;++wire) {
                a.view=Camera{angle,1+angle%5,z};
                a.wire=wire;
                a.redraw=true;
                a.draw(&d);
                assert(a.key(KEY_RIGHT)<0 && a.cameraOnly);
                a.repeatOrbit(KEY_RIGHT);
                assert(a.orbit==App::Preview);
                a.draw(&d);
                a.endOrbit();
                assert(a.cameraOnly && a.orbit==App::Idle);
                a.draw(&d);
                memcpy(expected,framebuffer,sizeof(expected));
                a.redraw=true;
                a.draw(&d);
                assert(!memcmp(expected,framebuffer,sizeof(expected)));
                assert(!memcmp(prior,&a.mesh,sizeof(prior)));
                a.endOrbit();
                assert(!a.cameraOnly);
            }
    auto ready=[](Mesh &m,const char *s,int radius) {
        assert(m.start(s,radius));
        while (m.busy) assert(m.advance()!=Mesh::NoSurface);
    };
    Mesh m{};
    for(const char *s:{"1/x","x/y","1/(x-0.05)","x/(y-0.05)","sqrt(1-x^2-y^2)"}) {
        ready(m,s,1);
        assert(!previewSuitable(m));
    }
    ready(m,"x*y",4);
    assert(previewSuitable(m));
    for(int i=0;i<576;++i) {
        auto tone=m.tones[i];
        m.tones[i]=0;
        assert(!previewSuitable(m));
        m.tones[i]=tone;
    }
    for(int axis:{1,25}) {
        memset(m.heights,0,sizeof(m.heights));
        m.heights[axis]=256;
        assert(previewSuitable(m));
        for(int z:{257,-257}) {
            m.heights[axis]=z;
            assert(!previewSuitable(m));
        }
    }
    // Cancellation and failed plots may overwrite the staging area; the
    // suitability test and all preview points must still use committed data.
    assert(a.mesh.start("x^2-y",4));
    assert(a.mesh.advance()==Mesh::Running && !previewSuitable(a.mesh));
    a.mesh.cancel();
    assert(previewSuitable(a.mesh));
    assert(a.mesh.start("1/0",4));
    while (a.mesh.busy) assert(a.mesh.advance()!=Mesh::Complete);
    assert(previewSuitable(a.mesh));
    puts("Orbit preview: 840 exact projection orders, 192 release frames, gaps, poles, aliasing and cancellation");
}

static void surfaces(UI_Display &d) {
    using namespace surface;
    struct Counter {
        int count = 0;
        void face(Point a, Point b, Point c, Point e, int tone, bool, bool) {
            for (Point q : {a,b,c,e})
                assert(q.x >= -80 && q.x <= 336 && q.y >= -40 && q.y <= 154);
            assert(tone >= 6 && tone <= 14);
            ++count;
        }
    };
    Mesh m{};
    assert(!m.start("x+",4) && !m.start("x",0) && !m.start("y",17));
    int frames = 0;
    for (const char *expr : {"sin(x)*cos(y)","y^2-x^2","x+y","x/y","1/x",
                             "sqrt(1-x^2-y^2)","1/(x-0.05)","x/(y-0.05)","sin(x*y)/(x-0.05)","7"}) {
        assert(m.start(expr,1) && !m.start("7",4));
        for (int k=0; k<Side; ++k)
            assert(m.advance()==(k==Side-1 ? Mesh::Complete : Mesh::Running));
        assert(m.ready && !m.busy && m.row==Side && !strcmp(expr,m.shown.text));
        int expected=0;
        for (int j=0; j<Side; ++j) for (int i=0; i<Side; ++i) {
            double z;
            bool valid=m.shown.point(Mesh::axis(i,1),Mesh::axis(j,1),z);
            int n=j*Side+i;
            assert(valid==std::isfinite(m.work[n]) && valid==(m.heights[n]!=Hole));
            if (valid) {
                assert(m.work[n]==float(z) && abs(m.heights[n])<=1024);
                if (expr[0]=='7') assert(m.heights[n]==0);
            }
            if (i && j && valid && std::isfinite(m.work[n-1]) &&
                std::isfinite(m.work[n-Side]) && std::isfinite(m.work[n-Side-1])) ++expected;
        }
        if (!strcmp(expr,"1/x") || !strcmp(expr,"x/y")) assert(expected==528);
        if (strstr(expr,"0.05")) {
            // A pole falls between samples. Every vertex is finite, but
            // the 24 cells crossing the sign-changing denominator are gaps.
            assert(expected==576);
            expected=552;
        }
        if (expr[0]=='7') assert(expected==576);
        for (int a=0; a<24; ++a) for (int e=1; e<=5; ++e) for (int z : {2,4,8}) {
            Counter count;
            assert(paintMesh(m,Camera{a,e,z},count)==expected && count.count==expected);
            ++frames;
        }
    }
    assert(m.start("1/0",4));
    while (m.busy) assert(m.advance()!=Mesh::Complete);
    assert(m.ready && m.span==1 && !strcmp(m.shown.text,"7"));
    assert(m.start("x*y",4) && m.advance()==Mesh::Running);
    m.cancel();
    assert(m.ready && !m.busy && m.span==1 && !strcmp(m.shown.text,"7"));
    Camera cam{0,2,4};
    Projection p(cam);
    assert(p.point(13,12,0).x>128 && p.point(12,13,0).y<57);
    cam.move(6,10,20);
    assert(cam.azimuth==6 && cam.elevation==5 && cam.zoom==8);
    Projection q(cam);
    assert(q.point(13,12,0).y<57 && q.point(12,13,0).x<128);
    cam.move(-7,-10,-20);
    assert(cam.azimuth==23 && cam.elevation==1 && cam.zoom==2);
    // Odd/even nibble boundaries, short spans, inverted endpoints and clipping.
    uint8_t ref[sizeof(framebuffer)];
    for (int pass=0; pass<2; ++pass) {
        d.resetClip(); d.clear(); d.setClip(13,14,222,99);
        auto draw=[&](UI_Display::RasterBatch *batch) {
            for (int i=-20; i<280; ++i) {
                int y=(i*37)%137, end=i+(i%27)-13;
                if (batch) {
                    batch->span(i,end,y,7);
                    batch->edge(i,120,255-i,-8,i&15);
                } else {
                    d.draw_hline(i,end,y,7);
                    d.draw_line(i,120,255-i,-8,i&15);
                }
            }
        };
        if (pass) {
            UI_Display::RasterBatch batch(d);
            draw(&batch);
        } else {
            d.beginFrame(); draw(nullptr); d.endFrame();
            memcpy(ref,framebuffer,sizeof(ref));
        }
    }
    d.resetClip();
    assert(!memcmp(ref,framebuffer,sizeof(ref)));
    printf("3D %d projections, matching RPN samples, holes, cancel and clipped pixels\n",frames);
}
// Compare the packed, clipped glyph path against one-pixel writes. Ink is
// not allowed to affect the adjacent nibble, even with an odd framebuffer.
static void mathBands(UI_Display &normal) {
    UI_Display narrow(251,127,flush);
    uint8_t seed[sizeof(framebuffer)],ref[sizeof(framebuffer)];
    for (size_t i=0;i<sizeof(seed);++i) seed[i]=uint8_t(i*157+43);
    int tested=0;
    for (UI_Display *disp:{&normal,&narrow}) {
        auto &d=*disp;
        for (int clip=0;clip<3;++clip) {
            if (clip==1) d.setClip(3,2,d.width()-2,123);
            if (clip==2) d.setClip(10,10,9,9);
            for (int x=-1; x<=17; ++x)
            for (int w:{1,15,16,17,18,19,20,21,22,23,24,31,32,63,64,65,72,80,
                        127,128,191,199,215,234,236,242,247,d.width()-x,d.width()-x+3})
            for (int h:{1,8,23,51,63,79,127}) {
                const int y=h==127 ? 0 : h==1 ? 126 : h==8 ? -2 : (tested%20);
                const int c=tested*41&255;
                memcpy(framebuffer,seed,sizeof(seed));
                frames=area=0;
                d.draw_rect(x,y,w,h,-1,c);
                const int count=frames,expected=area;
                const auto rect=last_dirty;
                memcpy(ref,framebuffer,sizeof(ref));
                memcpy(framebuffer,seed,sizeof(seed));
                frames=area=0;
                d.fillBand(x,y,w,h,c);
                assert(!memcmp(ref,framebuffer,sizeof(ref)));
                assert(frames==count && area==expected && (!frames || rect==last_dirty));
                ++tested;
            }
            d.resetClip();
        }
    }
    printf("PASS %d bands: clip, edge nibbles, stride, whole rows and exact LCD rectangles\n",tested);
}

static void mathMasks(UI_Display &normal) {
    UI_Display narrow(251,127,flush);
    uint8_t seed[sizeof(framebuffer)],ref[sizeof(framebuffer)];
    for (size_t i=0;i<sizeof(seed);++i) seed[i]=uint8_t(i*139+17);
    uint8_t rows[10]={255,0,0x6c,0x92,0xf7,0x42,0xa9,0x41,255,1};
    int cases=0;
    for (UI_Display *disp:{&normal,&narrow}) {
        auto &d=*disp;
        for (int clip=0;clip<3;++clip) {
            const int max=d.width()-1;
            if (clip==1) d.setClip(4,3,max-4,122);
            if (clip==2) d.setClip(7,8,5,6);
            for (int w:{6,7}) for (int h:{8,10})
            for (int x:{-7,-5,-2,-1,0,1,3,4,5,10,11,max-6,max-5,max-4,max-2,max,max+1})
            for (int y:{-10,-7,-1,0,1,2,4,60,117,118,120,123,126,127}) {
                const int ink=(cases*37)&255;
                memcpy(framebuffer,seed,sizeof(seed));
                d.beginFrame();
                for (int i=0;i<h;++i) for (int j=0;j<w;++j)
                    if (rows[i]&(128>>j)) d.draw_point(x+j,y+i,ink);
                d.endFrame();
                memcpy(ref,framebuffer,sizeof(ref));
                memcpy(framebuffer,seed,sizeof(seed));
                frames=0;
                d.draw_math_glyph(x,y,rows,w,h,ink);
                assert(frames<=1 && !memcmp(ref,framebuffer,sizeof(ref)));
                if (frames) {
                    const int l=last_dirty&255,t=(last_dirty>>8)&255;
                    const int r=(last_dirty>>16)&255,b=(last_dirty>>24)&255;
                    // flush_rect aligns the transferred left edge to a
                    // multiple of three; pixels outside the clip stay intact.
                    assert(clip!=2 && l==std::max(x,clip ? 4 : 0)/3*3);
                    assert(t==std::max(y,clip ? 3 : 0));
                    assert(r==std::min(x+w-1,clip ? max-4 : max));
                    assert(b==std::min(y+h-1,clip ? 122 : 126));
                }
                ++cases;
            }
            d.resetClip();
        }
    }
    printf("4bpp: %d clipped math masks against scalar pixels, odd stride, edge nibbles and empty clip\n",cases);
}

// Draw within a guard band. A tight clip would hide top/bottom overshoots.
// Check both sizes and alternate reused and cold layouts on every expression.
static void mathBounds(UI_Display &d) {
    int n=0;
    auto check=[&](const std::string &expr) {
        for (bool small:{false,true}) {
            CalcPrettyBounds b;
            assert(calcPrettyMeasure(expr.c_str(),small,&b));
            assert(b.width<=242 && b.height<=115);
            memset(framebuffer,255,sizeof(framebuffer));
            d.beginFrame();
            calcPrettyRenderEx(&d,expr.c_str(),0,0,b.width+12,b.height+12,0,0,
                               PRETTY_ALIGN_CENTER,small,UI_COL_INK,nullptr);
            d.endFrame();
            int ink=0;
            for (int y=0;y<b.height+12;++y) for(int x=0;x<b.width+12;++x) {
                if (d.pixelAt(x,y)==255) continue;
                ++ink;
                assert(x>=6 && x<b.width+6 && y>=6 && y<b.height+6);
            }
            assert(ink);
            ++n;
        }
    };
    for (auto expr:{"oo","inf","infinity","pi","theta","alpha","beta","gamma","delta",
                    "Delta","lambda","mu","sigma","omega","pi/oo","oo/1","1/oo","oo^oo",
                    "int(x,x,-oo,oo)","sum(x,x,1,oo)","limit(sqrt(x),x,oo)","power(theta,2)",
                    "sqrt(oo)","logb(x,theta)","1/(2+pi)","[pi,oo,beta,mu]","polar_complex(2,pi/4)"})
        check(expr);
    const char *terms[]={"oo","x","theta","x_1","x^4","x^(1/2)","sqrt(oo)","1/2","1/(1/2)",
                         "(1/2)/3","(sqrt(oo)/pi)^2"};
    for (auto left:terms) for (auto right:terms) {
        if (!strcmp(left,"oo")) continue;
        const std::string pair=std::string(left)+","+right;
        for (auto expr:{"sum(x,"+pair+",oo)","limit(x,"+pair+")","product(x,"+pair+",-oo)",
                        "int(sqrt(x),x,"+pair+")","["+pair+"]","[["+pair+"]]",
                        "("+std::string(left)+")/("+right+")"}) check(expr);
    }
    assert(n==1594);
    printf("Math bounds: %d guarded layouts, both sizes, mixed lower limits, Greek and symbols\n",n);
    // Independent seven-column oracle for the shared glyph. Compare every
    // LCD pixel, including background outside the clipped viewport.
    const uint8_t expected[5]={0x6c,0x92,0x92,0x92,0x6c};
    for (bool small:{false,true}) for (auto expr:{"oo","inf","infinity","∞"})
    for (int width=1;width<=7;++width) for(int pan=0;pan<=7-width;++pan)
    for (int x0:{0,1,255-width,256-width}) {
        const int y0=small ? 119 : 0, top=y0+(small ? 1 : 4);
        memset(framebuffer,255,sizeof(framebuffer));
        d.beginFrame();
        calcPrettyRenderEx(&d,expr,x0,y0,width,small?8:12,pan,0,
                           PRETTY_ALIGN_LEFT,small,0,nullptr);
        d.endFrame();
        for (int y=0;y<127;++y) for (int x=0;x<256;++x) {
            const bool bit=(x>=x0 && x<x0+width && y>=top && y<top+5 &&
                            (expected[y-top] & (128U>>(x-x0+pan))));
            assert(d.pixelAt(x,y)==(bit ? 0 : 255));
        }
    }
}

// Pixel oracle deliberately independent of the new two-nibble raster.
// Cross-check the packed-run renderer against the already pixel-tested
// per-character entry. The LCD dirty rectangle and bytes outside the clip
// are part of the contract. Each source ends at an ASan redzone.
static void textRuns(UI_Display &normal) {
    UI_Display narrow(251,127,flush);
    uint8_t seed[sizeof(framebuffer)],ref[sizeof(framebuffer)];
    for (size_t i=0;i<sizeof(seed);++i) seed[i]=uint8_t(i*139+17);
    int cases=0;
    auto probe=[&](UI_Display &d,int x,int y,int h,int ink,int bg,
                   int kind,int width,const std::string &s) {
        const int step=h==16 ? 8 : 6;
        const int count=int(s.size());
        const int cap=width/step;
        std::string visible=s;
        int left=x;
        if (kind!=0) {
            if (count>cap) {
                if (cap<3) visible=s.substr(0,cap);
                else visible=s.substr(0,cap-3)+"...";
            } else if (kind==2) left+=(width-step*count)/2;
        }
        memcpy(framebuffer,seed,sizeof(seed));
        frames=0;
        d.beginFrame();
        for (unsigned char c:visible) {
            d.draw_char_ascii(left,y,char(c>126 ? '?' : c),h,ink,bg);
            left+=step;
        }
        d.endFrame();
        int expected=frames;
        auto dirty=last_dirty;
        memcpy(ref,framebuffer,sizeof(ref));
        memcpy(framebuffer,seed,sizeof(seed));
        frames=0;
        char *text=new char[count+1];
        memcpy(text,s.c_str(),count+1);
        if (kind==0) d.draw_text_raw(x,y,h,ink,bg,text);
        if (kind==1) d.draw_text_clipped(x,y,width,h,ink,bg,text);
        if (kind==2) d.draw_text_centered(x,y,width,h,ink,bg,text);
        delete[] text;
        assert(frames==expected && (!frames || last_dirty==dirty));
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++cases;
    };
    normal.resetClip();
    for (int x=0;x<8;++x) for (int h:{8,12}) for (int n=0;n<=44;++n) {
        std::string s;
        for (int j=0;j<n;++j) s+=char(32+(j*17+n*65+x)%95);
        for (int kind=0;kind<3;++kind)
            probe(normal,x,127-h,h,x*29+n*11,-1,kind,199+kind*2,s);
    }
    unsigned rng=28;
    auto next=[&](unsigned n) { rng=rng*1664525U+1013904223U; return (rng>>8)%n; };
    for (int i=0;i<10000;++i) {
        auto &d=i%23==0 ? narrow : normal;
        if (i%3) d.setClip(next(13),next(8),255-next(12),126-next(13));
        else d.resetClip();
        int n=next(70);
        std::string s;
        for (int j=0;j<n;j++) s+=char(i%5==0 ? 1+next(255) : 32+next(95));
        int heights[4]={8,12,16,10};
        int h=heights[i%17==0 ? 3 : i%7==0 ? 2 : i%2];
        int x=int(next(290))-32,y=int(next(134))-8;
        int ink=next(256),bg=i%4==0 ? int(next(256)) : -1;
        probe(d,x,y,h,ink,bg,i%3,next(295),s);
    }
    memcpy(framebuffer,seed,sizeof(seed));
    frames=0;
    normal.setClip(0,130,255,140);
    normal.draw_vline(253,0,180,0);
    normal.draw_text_raw(0,126,8,0,-1,"empty clip");
    normal.resetClip();
    assert(!frames && !memcmp(seed,framebuffer,sizeof(seed)));
    for (int x=0;x<256;++x) normal.draw_vline(x,127,126,0);
    assert(!memcmp(seed,framebuffer,126*128));
    for (int i=126*128;i<127*128;++i) assert(!framebuffer[i]);
    normal.draw_text_clipped(INT32_MAX,4,18,8,0,-1,"overflow");
    printf("Packed text: %d matching glyph runs and LCD rectangles, empty clip/bottom row OK\n",cases);
}

static void packedPixels(UI_Display &d) {
    uint8_t ref[sizeof(framebuffer)];
    int glyphs = 0;
    auto put = [&](int x, int y, int c) {
        auto &byte = ref[y*128+(x>>1)];
        byte = x&1 ? ((byte&240) | (c>>4)) : ((byte&15) | (c&240));
    };
    for (size_t i=0;i<sizeof(ref);++i) ref[i] = uint8_t(i*67+131);
    memcpy(framebuffer,ref,sizeof(ref));
    for (int height : {8,12,16}) for (int ch=32;ch<127;++ch)
      for (int bg : {-1,0,83,255}) for (int x : {-2,2,3,7,8,247,249,251}) {
        const auto *font = height==8 ? VGA_Ascii_5x8 : height==12 ? orp_Ascii_6x12 : VGA_Ascii_8x16;
        int ink=(x*13 + ch*73 + bg)&255;
        const int y=(ch*7+height+17*x+256)%128-3;
        d.setClip(1,1,253,125);
        d.draw_char_ascii(x,y,(char)ch,height,ink,bg);
        for (int i=0;i<height;++i) for (int j=0;j<(height==16?8:6);++j) {
            if (x+j<1 || x+j>253 || y+i<1 || y+i>125) continue;
            if (font[(ch-32)*height+i] & (128>>j)) put(x+j,y+i,ink);
            else if (bg!=-1) put(x+j,y+i,bg);
        }
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++glyphs;
    }
    d.resetClip();
    for (int x:{0,1,7,18,241,249,250}) for (int y:{0,52,115})
      for (bool caret:{false,true}) for (int code=0; code<258; ++code) {
        const bool math=code>=256;
        const int ch=code==256 ? UI_Display::MathPi :
                     code==257 ? UI_Display::MathInfinity : code;
        const bool wide=math && ch==UI_Display::MathInfinity;
        const int width=wide ? 7 : 6;
        const bool ok=d.drawEditorCell(x,y,char(ch),caret,math ? UI_Display::MathCell : 0);
        assert(ok==(x+width<=256));
        if (ok) for (int i=0;i<12;++i) for (int j=0;j<width;++j) {
            // Scalar golden rows for the two internal math glyph IDs.
            const bool pi = math && ch==UI_Display::MathPi &&
                (i==3 || (i>=4 && i<=8 && (j==1 || j==4)) ||
                 (i==9 && (j==0 || j==5)));
            const bool inf=wide &&
                (((i==4 || i==8) && (j==1 || j==2 || j==4 || j==5)) ||
                 ((i>=5 && i<=7) && (j==0 || j==3 || j==6)));
            const bool on=pi || inf || (caret && j<2) || (ch>=32 && ch<=126 &&
                (orp_Ascii_6x12[(ch-32)*12+i] & (128>>j)));
            put(x+j,y+i,on ? UI_COL_INK : UI_COL_WHITE);
        }
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    }
    // Independent scalar reference for the preview-ink palette. The
    // insertion bar and matched underline must not fade with the glyph.
    for (int x:{0,7,18,249,250}) for (bool preview:{false,true})
      for (bool caret:{false,true}) for (int mark:{0,1,2,4,5,6,7})
       for (int ch:{int(')'),int(']'),int('}'),int(UI_Display::MathInfinity)}) {
        const bool wide=ch==UI_Display::MathInfinity;
        const int width=wide ? 7 : 6;
        const bool ok=d.drawEditorCell(x,52,char(ch),caret,mark|(wide ? UI_Display::MathCell : 0),preview);
        assert(ok==(x+width<=256));
        static constexpr uint8_t infRows[12]={0,0,0,0,0x6c,0x92,0x92,0x92,0x6c,0,0,0};
        if (ok) for (int i=0;i<12;++i) for (int j=0;j<width;++j) {
            const bool tip=mark>=4 && (i==0 || i==11) && ((mark&1 && j<3) || (mark&2 && j>=width-3));
            const bool strong=(caret && j<2) || (mark==1 && i==11) || tip;
            const bool glyph=(wide ? infRows[i] : orp_Ascii_6x12[(ch-32)*12+i]) & (128>>j);
            const int faint=mark ? 68 : UI_COL_MUTED;
            int value=strong ? UI_COL_INK : glyph ? (preview ? faint : UI_COL_INK) :
                      mark ? 187 : UI_COL_WHITE;
            if (mark==2) value=strong || glyph ? UI_COL_WHITE : UI_COL_INK;
            put(x+j,52+i,value);
        }
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    }
    d.setClip(1,0,251,124);
    assert(!d.drawEditorCell(0,12,'x',false) && !d.drawEditorCell(247,12,'b',true));
    assert(!d.drawEditorCell(2,-1,'c',false) && !d.drawEditorCell(2,114,'y',true));
    d.resetClip();
    assert(!memcmp(ref,framebuffer,sizeof(ref)));
    for (int i=0;i<512;++i) {
        const int y=i%127, x0=(i*53)%270-7, x1=(i*37)%279-12, col=i&255;
        d.draw_hline(x0,x1,y,col);
        for (int x=0;x<256;++x) if ((x>=x0 && x<=x1) || (x>=x1 && x<=x0)) put(x,y,col);
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    }
    for (int shift : {-17,-4,-1,1,2,13,21}) {
        int src=shift<0 ? -shift : 0, dst=src+shift;
        assert(d.moveScanlines(src,dst,100));
        memmove(ref+128*dst,ref+128*src,100*128);
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
    }
    assert(!d.moveScanlines(0,10,118) && !d.moveScanlines(20,0,108));
    d.setClip(10,0,100,126);
    assert(!d.moveScanlines(0,1,3));
    assert(!d.moveNumRow(29,42,true,true));
    d.resetClip();
    assert(!d.moveNumRow(29,41,true,true) && !d.moveNumRow(115,42,false,true));
    assert(!memcmp(ref,framebuffer,sizeof(ref)));
    // The NUM contract: all nine possible paper/ink/rule pairs, both
    // directions, odd and even base. No stores outside the destination.
    for (bool odd:{false,true}) for (bool select:{false,true}) {
        int old=select ? odd ? 14 : 15 : 13;
        int now=select ? 13 : odd ? 14 : 15;
        int source[]={1,10,old}, dest[]={1,10,now};
        for (int i=0;i<13*128;++i) {
            int x=i%128,y=i/128;
            int a=x ? i%3 : 2,b=x ? (i/3)%3 : 2;
            bool stripe=x==0 && y>=2 && y<11;
            ref[29*128+i]=framebuffer[29*128+i]=stripe && !select ? 17 : 16*source[a]+source[b];
            ref[42*128+i]=stripe && select ? 17 : 16*dest[a]+dest[b];
        }
        assert(d.moveNumRow(29,42,odd,select));
        assert(!memcmp(ref,framebuffer,sizeof ref));
    }
    printf("4bpp: %d font/blend/clip cases, 512 spans, overlapping moves, 4 NUM transfers OK\n", glyphs);
}

// Compare each differential frame with an independent full repaint. Keep
// the production stamp across keys so a stale blank cannot be hidden by
// rebuilding it in the oracle below.
static void editFrames(UI_Display &d) {
    uint8_t ref[sizeof(framebuffer)];
    int edits=0, partial=0, full=0;
    uint32_t seed=0xc53922a1;
    auto randN=[&](unsigned n)->int {
        seed^=seed<<13; seed^=seed>>17; seed^=seed<<5;
        return int(seed%n);
    };
    for (bool sym : {false,true}) {
        CalcState s;
        if (sym) keys(s,{KEY_SYMB,KEY_ENTER,KEY_F1});
        renderScreen(&d,&s);
        auto check=[&]() {
            assert(s.popup==POPUP_NONE && s.plot_editing_fx==sym);
            area=0;
            renderScreen(&d,&s);
            partial+=area;
            EditorInk actual=s.ink;
            int width;
            auto ed=activeEditor(&s,&width);
            for (int i=0;i<ed->len;++i) if (ed->generated.has(i)) assert(editorRight(ed->buf[i]));
            ed->right_match=0; // no matching cache in the full-frame oracle
            memcpy(ref,framebuffer,sizeof(ref));
            area=0;
            s.dirty_mask=CALC_DIRTY_FULL;
            renderScreen(&d,&s);
            full+=area;
            assert(!memcmp(ref,framebuffer,sizeof(ref)));
            assert(actual.count==s.ink.count && actual.caret==s.ink.caret);
            assert(actual.hints==s.ink.hints && actual.width==s.ink.width);
            assert(actual.offset==s.ink.offset && !(actual.marks!=s.ink.marks));
            assert(!memcmp(actual.cells,s.ink.cells,actual.count));
            s.ink=actual;
            ++edits;
        };
        const Keys_t k[]={KEY_7,KEY_2,KEY_XTPHIN,KEY_DOT,KEY_PLUS,KEY_RIGHT,
            KEY_X2,KEY_SIN,KEY_NEGATIVE,KEY_LEFT,KEY_RIGHT,KEY_LEFT,
            KEY_BACKSPACE,KEY_BACKSPACE,KEY_LEFTBRACKET,KEY_RIGHTBRACKET};
        for (int i=0; i<4096; ++i) {
            if (i%81==0) {
                int width;
                auto ed=activeEditor(&s,&width);
                char line[CALC_EXPR_MAX];
                for (auto &c:line) c=char(randN(95)+32);
                line[i%162 ? randN(181) : width]=0;
                editorSetText(ed,line,width);
                s.dirty_mask |= CALC_DIRTY_ED;
                check();
            }
            if (i%53==0) {
                // Clear, replace with spaces, then type the old glyph.
                int width;
                auto ed=activeEditor(&s,&width);
                for (auto line:{"91","9","9 ","91","  ","91"}) {
                    editorSetText(ed,line,width);
                    s.dirty_mask |= CALC_DIRTY_ED;
                    check();
                }
            }
            if (i%41==0) keys(s,{KEY_SHIFT,KEY_LEFT});
            if (i%67==0) keys(s,{KEY_SHIFT,KEY_RIGHT});
            if (i%127==0) keys(s,{KEY_SHIFT,KEY_BACKSPACE});
            if (i%59==0) {
                // Includes failed jumps, a Shift-only frame and receiving
                // the next key before a repaint in the live FIFO.
                keys(s,{KEY_SHIFT});
                check();
                keys(s,{KEY_F2});
                check();
                if (s.toast_until_ms) {
                    s.toast_until_ms=0;
                    s.dirty_mask|=CALC_DIRTY_HIST;
                    check();
                }
            }
            if (i%7==0) {
                s.cursor_visible=!s.cursor_visible;
                s.dirty_mask |= CALC_DIRTY_ED;
                if (i%14==0) s.dirty_mask |= CALC_DIRTY_TOP;
            } else {
                if (sym && i%13==0) keys(s,{KEY_F3,KEY_F4});
                for (int n=1+randN(4); n; --n) keys(s,{k[randN(sizeof(k)/sizeof(*k))]});
            }
            check();
        }
    }
    assert(partial<full/4);
    printf("Editor: %d mixed keys/blinks, exact frames, pixels %d -> %d\n",edits,full,partial);
}

static void naturalEditFrames(UI_Display &d) {
    CalcState s;
    s.pretty_mode=true;
    histAppend(&s,"1+2","3","",false,false);
    histAppend(&s,"-3-4","-7","",false,false);
    histAppend(&s,"1256/4713","1256/4713","",false,false);
    histAppend(&s,"[[1,2],[3,4]]","[[1,2],[3,4]]","",false,false);
    assert(setNaturalInputMode(&s,true) && s.natural);
    renderScreen(&d,&s);
    constexpr int stride=128, top=14, bottom=75;
    unsigned char history[(bottom-top)*stride], actual[sizeof framebuffer];
    std::memcpy(history,framebuffer+top*stride,sizeof history);
    int count=0, partial=0, full=0;
    auto check=[&]() {
        area=0;
        renderScreen(&d,&s);
        partial+=area;
        std::memcpy(actual,framebuffer,sizeof actual);
        assert(!std::memcmp(history,framebuffer+top*stride,sizeof history));
        area=0;
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        full+=area;
        if (std::memcmp(actual,framebuffer,sizeof actual)) {
            for (unsigned p=0;p<sizeof actual;++p) if (actual[p]!=framebuffer[p]) {
                std::fprintf(stderr,"Natural frame %d: %u,%u, %x/%x, source %s\n",
                    count,p%stride*2,p/stride,actual[p],framebuffer[p], s.editor.buf);
                break;
            }
            assert(false);
        }
        ++count;
    };
    for (auto k : {KEY_1,KEY_ABC,KEY_2,KEY_PLUS,KEY_3,KEY_ABC,KEY_4,KEY_UP,
                   KEY_DOWN,KEY_BACKSPACE,KEY_5,KEY_RIGHT,KEY_PLUS,KEY_SHIFT,KEY_X2,KEY_9,
                   KEY_RIGHT,KEY_LEFT,KEY_BACKSPACE,KEY_8}) {
        keys(s,{k});
        check();
    }
    editorSetText(&s.editor,"x+y",CALC_ED_VIS_CHARS);
    s.dirty_mask|=CALC_DIRTY_ED;
    check();
    keys(s,{KEY_SHIFT,KEY_DOT,KEY_5});
    assert(!std::strcmp(s.editor.buf,"x+y=5"));
    check();
    keys(s,{KEY_F6});
    assert(s.mode==MODE_PLOT && !s.popup && !std::strcmp(s.editor.buf,"x+y=5"));
    keys(s,{KEY_APPS,KEY_F5,KEY_F4});
    assert(s.mode==MODE_CALC);
    assert(s.popup==POPUP_EQUATION && s.popup_sel==0 && !std::strchr(s.editor.buf,'\n'));
    keys(s,{KEY_4}); // solve x, solve y, raw CAS, add second equation
    assert(!s.popup && !std::strcmp(s.editor.buf,"x+y=5\n"));
    check();
    for (auto k : {KEY_2,KEY_BACKSPACE,KEY_UP,KEY_DOWN}) {
        keys(s,{k});
        check();
    }
    keys(s,{KEY_SHIFT,KEY_F4});
    assert(s.natural->expanded);
    renderScreen(&d,&s); // Explicit overlay is allowed to replace history.
    keys(s,{KEY_SHIFT,KEY_F4});
    assert(!s.natural->expanded);
    check();
    editorSetText(&s.editor,"3/7",CALC_ED_VIS_CHARS);
    assert(setNaturalInputMode(&s,false));
    assert(!s.natural && !std::strcmp(s.editor.buf,"3/7"));
    std::printf("Natural Calc: %d incremental/full frames, %d/%d pixels, history y14..74 unchanged\n",
                count,partial,full);
}

static void pairEditing() {
    CalcEditor e{};
    auto reset=[&](const char *s,int cursor) {
        editorSetText(&e,s,40);
        e.cursor=cursor;
        editorUpdateScroll(&e,40);
    };
    auto type=[&](const char *s,int back=0) { assert(editorType(&e,s,back,40)); };
    auto expect=[&](const char *s,int cursor,unsigned count) {
        assert(!strcmp(e.buf,s) && e.len==int(strlen(s)) && e.cursor==cursor);
        unsigned actual=0;
        for (unsigned i=0;i<CALC_EXPR_MAX;++i) if (e.generated.has(i)) {
            assert(i<unsigned(e.len) && editorRight(e.buf[i]));
            ++actual;
        }
        assert(e.generated.count==count && actual==count);
    };
    reset("",0);
    type("("); type("["); type("{");
    expect("([{}])",3,3);
    auto a=editorMarks(&e,40);
    assert(a.style(2)==1 && a.style(3)==1 && !a.style(4));
    assert(editorBackspace(&e,40)); expect("([])",2,2);
    type("1"); type("]"); type(")"); expect("([1])",5,0);
    // A previously accepted, manually typed, copied or recalled bracket
    // is never treated as an auto-close key or removed by a paired BS.
    editorMoveCursor(&e,-1,40);
    type(")"); expect("([1]))",5,0);
    reset("[]",1); assert(editorBackspace(&e,40)); expect("]",0,0);
    reset("[]",1); type("]"); expect("[]]",2,0);
    reset("1+23",2); type("("); expect("1+(23",3,0);
    reset("",0); type("sin()",1); type("cos()",1); type("0"); type(")"); type(")");
    expect("sin(cos(0))",11,0);
    reset("",0); type("("); assert(editorInsert(&e,"[]",0,40));
    expect("([])",3,1);
    editorMoveCursor(&e,-1,40); type("]"); expect("([]])",3,1);
    reset("\"[\\\"x]\"",4); type("("); expect("\"[\\\"(x]\"",5,0);
    a=editorMarks(&e,40); assert(a.first==-1 && a.second==-1);
    reset("f(\"[\\\"x]\",2)",1);
    assert(editorMate(e.buf,e.len,1)==e.len-1 && editorMate(e.buf,e.len,3)==-2);
    reset("([)]",2);
    a=editorMarks(&e,40); assert(a.style(1)==2);
    assert(editorMate(e.buf,e.len,2)==-1 && editorMate(e.buf,e.len,3)==-1);
    reset("",0);
    for (int i=0;i<95;++i) type("(");
    type("9");
    assert(e.len==191 && e.cursor==96 && e.generated.count==95);
    for (int i=0;i<95;++i) type(")");
    assert(e.len==191 && e.cursor==191 && !e.generated.count);
    const auto before=e;
    assert(!editorType(&e,"7",0,40) && !memcmp(before.buf,e.buf,sizeof(e.buf)));
    reset("",0); type("("); type("[");
    for (int i=0;i<189;++i) type("4");
    assert(e.len==191 && e.cursor==191 && e.generated.count==0 && e.buf[190]=='4');
    reset("",0); type("(");
    for (int i=0;i<39;++i) type("3");
    assert(e.scroll==1 && e.cursor==40 && e.generated.has(40));
    assert(editorMarks(&e,40).style(39)==1);
    editorClear(&e); expect("",0,0);
    reset("f(1+g([123],4)+3)",9);
    assert(editorJumpPair(&e,40)); expect("f(1+g([123],4)+3)",10,0);
    assert(editorJumpPair(&e,40)); expect("f(1+g([123],4)+3)",7,0);
    assert(editorJumpPair(&e,40)); expect("f(1+g([123],4)+3)",10,0);
    reset("([)]",2); assert(!editorJumpPair(&e,40)); expect("([)]",2,0);
    reset("foo(\"[\\\"(123)]\",1)",10);
    assert(!editorJumpPair(&e,40));
    reset("foo(\"[\\\"(123)]\",1)",4);
    assert(editorJumpPair(&e,40) && e.cursor==e.len-1);
    reset("",0); type("sin()",1); type("("); type("7");
    assert(editorJumpPair(&e,40)); expect("sin((7))",5,2);
    assert(editorJumpPair(&e,40)); expect("sin((7))",6,2);
    type(")"); type(")"); expect("sin((7))",8,0);
    reset("",0); type("("); assert(editorJumpPair(&e,40)); expect("()",2,1);
    for (int width:{30,36,40}) for (int n=1;n<=189;++n) {
        const std::string input="["+std::string(n,'7')+"]";
        reset(input.c_str(),0);
        assert(editorJumpPair(&e,width));
        expect(input.c_str(),n+1,0);
        auto m=editorMarks(&e,width);
        assert(m.style(e.cursor-e.scroll)==1);
        assert((m.second==-3)==(n+2>width));
        if (n+2<=width) assert(m.style(0)==1);
        assert(editorJumpPair(&e,width)); expect(input.c_str(),1,0);
        m=editorMarks(&e,width);
        assert(m.style(0)==1 && (m.second==-4)==(n+2>width));
    }
    for (int depth=1;depth<=95;++depth) {
        const std::string line=std::string(depth,'(')+"1"+std::string(depth,')');
        for (int j=0;j<depth;++j) {
            reset(line.c_str(),j+1);
            assert(editorJumpPair(&e,40));
            expect(line.c_str(),depth*2-j,0);
            assert(editorJumpPair(&e,40));
            expect(line.c_str(),j+1,0);
        }
    }
    puts("PASS templates, quotes, 378 viewport boundaries and 4560 nested pair round-trips");
}

static void localPairsAndArguments(UI_Display &d) {
    CalcEditor e{};
    int pairs=0, rejected=0, jumps=0;
    for (int width:{30,36,40}) for (char outer:{'(','[','{'}) for (char inner:{'(','[','{'})
      for (bool accepted:{false,true}) for (int n=1;n<=189;++n) {
        const char a[]={outer,0}, b[]={inner,0};
        const char ca[]={editorClose(outer),0}, cb[]={editorClose(inner),0};
        const std::string body(n,'2'), raw=a+body+ca;
        editorClear(&e);
        assert(editorType(&e,a,0,width) && editorInsert(&e,body.c_str(),0,width));
        if (accepted) assert(editorType(&e,ca,0,width));
        editorMoveCursor(&e,1-e.cursor,width);
        assert(e.buf==raw && e.generated.count==!accepted);
        unsigned char before[sizeof e];
        memcpy(before,&e,sizeof e);
        if (n>=188) {
            // No stealing the outer preview and no partial insertion,
            // including the one-byte-left boundary and focused editor.
            assert(!editorType(&e,b,0,width) && !memcmp(before,&e,sizeof e));
            assert(!editorType(&e,"sin()",1,width) && !memcmp(before,&e,sizeof e));
            ++rejected;
            continue;
        }
        assert(editorType(&e,b,0,width));
        assert(e.cursor==2 && e.len==n+4 && editorPartner(&e,1)==2);
        assert(editorPartner(&e,0)==e.len-1 && e.generated.has(2));
        assert(e.generated.has(e.len-1)==!accepted && e.generated.count==2-accepted);
        assert(editorBackspace(&e,width) && e.buf==raw && e.cursor==1);
        assert(e.generated.has(e.len-1)==!accepted && e.generated.count==!accepted);
        assert(editorType(&e,b,0,width) && editorType(&e,cb,0,width));
        assert(e.cursor==3 && e.len==n+4 && !e.generated.has(2));
        assert(editorMate(e.buf,e.len,0)==n+3 && e.generated.has(e.len-1)==!accepted);
        ++pairs;
    }
    for (auto s:{"1+23","sin(1)+2","x^2","v[2]","2+f(\"a\\\")\",[1,2])"}) {
        editorSetText(&e,s,40);
        editorMoveCursor(&e,-e.len,40);
        assert(editorType(&e,"(",0,40) && e.buf==std::string("(")+s && !e.generated.count);
    }
    for (auto s:{"1+2)","1+f([3],\"(\")]", "2+([)]","+2","-2","*3","^2","(23)"}) {
        editorSetText(&e,s,40);
        editorMoveCursor(&e,-e.len,40);
        assert(editorType(&e,"(",0,40) && e.buf==std::string("()")+s && e.generated.has(1));
    }
    editorClear(&e);
    assert(editorType(&e,"(",0,40) && editorType(&e,"2",0,40));
    editorMoveCursor(&e,-1,40);
    assert(editorBackspace(&e,40) && !e.generated.count && !strcmp(e.buf,"2)"));

    // Anchor expected positions in independently constructed arguments,
    // not in the implementation's own matcher. Exercise every offset at
    // both ends of the view and the 191-byte capacity boundary.
    for (int width:{30,36,40}) for (int n=1;n<=172;++n) {
        const std::string a="g(7)", b="["+std::string(n,'5')+",9]", c="\"\\\",)\"";
        const std::string line="f("+a+","+b+","+c+")";
        const int p=2+a.size(), q=p+1+b.size(), r=q+1+c.size();
        assert(r<191);
        editorSetText(&e,line.c_str(),width);
        editorMoveCursor(&e,5-e.cursor,width); // inside unary g, before ')'
        for (int pos:{q,r,q,p}) {
            assert(editorJumpArgument(&e,width,pos>e.cursor) && e.cursor==pos);
            assert(e.scroll<=pos && e.scroll+width>pos && e.buf==line);
            ++jumps;
        }
        assert(!editorJumpArgument(&e,width,false) && e.cursor==p);
        e.cursor=p+2; // inside [..,9] stay in the inner list
        assert(!editorJumpArgument(&e,width,false));
        assert(editorJumpArgument(&e,width,true) && e.cursor==q-1);
        assert(!editorJumpArgument(&e,width,true));
        e.cursor=q+3; // escaped quote
        assert(!editorJumpArgument(&e,width,true) && !editorJumpArgument(&e,width,false));
    }
    for (auto s:{"([1,2)]","f(1,2","g(1,\"x)","f(12)","f(15,2]"}) {
        editorSetText(&e,s,40);
        e.cursor=3;
        assert(!editorJumpArgument(&e,40,true) && !editorJumpArgument(&e,40,false));
    }
    for (bool sym:{false,true}) {
        CalcState s;
        if (sym) keys(s,{KEY_SYMB,KEY_ENTER,KEY_F1});
        auto &ed=sym ? s.plot_edit : s.editor;
        keys(s,{KEY_SHIFT,KEY_PLUS,KEY_XTPHIN,KEY_X2});
        renderScreen(&d,&s);
        keys(s,{KEY_SHIFT,KEY_DOWN,KEY_SHIFT,KEY_DOWN,KEY_1,
                KEY_SHIFT,KEY_DOWN,KEY_1,KEY_0,KEY_0});
        assert(!strcmp(ed.buf,"sum(x^2,x,1,100)") && ed.cursor==ed.len-1);
        assert(!s.shift && s.hist_focus<0 && ed.generated.has(ed.cursor));
        renderScreen(&d,&s);
        const int pos=ed.cursor;
        assert(s.ink.cells[pos]==(')'|128));
        // The FIFO may return to the same cursor within one frame. Only
        // the ink changes, not a byte of the text or the match endpoints.
        keys(s,{KEY_RIGHTBRACKET,KEY_LEFT});
        renderScreen(&d,&s);
        assert(ed.cursor==pos && !ed.generated.count && s.ink.cells[pos]==')');
        assert(!strcmp(ed.buf,"sum(x^2,x,1,100)"));
        keys(s,{KEY_SHIFT,KEY_DOWN});
        assert(s.toast_until_ms && ed.cursor==pos);
        keys(s,{KEY_SHIFT,KEY_UP});
        assert(!s.toast_until_ms && ed.cursor==pos-4 && !s.shift);
    }
    printf("PASS %d local pairs, %d atomic refusals, %d argument jumps, Calc/SYMB FIFO ink\n",
           pairs,rejected,jumps);
}

static void bracketCompletion() {
    CalcState s;
    auto complete=[&](const char *before,const char *after) {
        editorSetText(&s.editor,before,CALC_ED_VIS_CHARS);
        assert(autoCloseParens(&s));
        assert(!strcmp(s.editor.buf,after));
        assert(s.editor.len==int(strlen(after)) && s.editor.cursor==s.editor.len);
    };
    complete("([({[({[(1", "([({[({[(1)]})]})])");
    complete("sin(cos(0))","sin(cos(0))");
    complete("([1)","([1)");
    complete("f(\"[\",2","f(\"[\",2)");
    complete("f(\"\\\"(\",3","f(\"\\\"(\",3)");
    complete("f(\"unfinished[","f(\"unfinished[");
    for (int extra=0; extra<=2; ++extra) {
        char text[CALC_EXPR_MAX];
        memset(text,'1',sizeof(text));
        text[0]='('; text[1]='[';
        text[sizeof(text)-3+extra]=0;
        editorSetText(&s.editor,text,CALC_ED_VIS_CHARS);
        editorMoveCursor(&s.editor,-5,CALC_ED_VIS_CHARS);
        const auto before=s.editor;
        if (!extra) {
            assert(autoCloseParens(&s));
            assert(s.editor.len==int(sizeof(text))-1);
            assert(!strcmp(s.editor.buf+sizeof(text)-3,"])"));
        } else {
            keys(s,{KEY_ENTER});
            assert(!s.eval_pending && !strcmp(s.toast_msg,"No room to close brackets"));
            assert(s.editor.cursor==before.cursor && s.editor.scroll==before.scroll &&
                   s.editor.len==before.len && !strcmp(s.editor.buf,before.buf));
        }
    }
}

// Consecutive FIFO moves can arrive without painting the intermediate
// selections. Compare every incremental frame (including the corners of
// alternating rows and scrollbar) with an independent full repaint.
static void menuMoves(UI_Display &d) {
    CalcState s;
    histAppend(&s,"1/3","1/3","0.333333333333",false,false);
    histAppend(&s,"x^2","(x+1)^2",nullptr,false,false);
    int checked=0,partial=0;
    auto check=[&](std::initializer_list<Keys_t> seq) {
        keys(s,seq);
        const bool moving=(s.dirty_mask & ~CALC_DIRTY_TOP)==CALC_DIRTY_POPUP;
        area=0;
        renderScreen(&d,&s);
        if (moving) {
            assert(area>0 && area<127*256);
            ++partial;
        }
        uint8_t expected[sizeof(framebuffer)];
        memcpy(expected,framebuffer,sizeof(framebuffer));
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        for (unsigned i=0;i<sizeof(expected);++i) if (expected[i]!=framebuffer[i]) {
            fprintf(stderr,"Picker frame %d popup %d old %d new %d at %d,%d (%02x vs %02x)\n",
                checked,s.popup,s.old_focus,s.popup_sel,int(i%128*2),int(i/128),
                expected[i],framebuffer[i]);
            assert(false);
        }
        ++checked;
    };
    check({});
    for (auto menu:{KEY_F1,KEY_F2,KEY_F5,KEY_MATH}) {
        check({menu,KEY_DOWN,KEY_DOWN});
        for (int i=0;i<16;i++) {
            check({KEY_DOWN});
            check({KEY_UP,KEY_UP,KEY_DOWN});
            check({KEY_DOWN,KEY_DOWN});
            check({KEY_RIGHT});
            check({KEY_LEFT,KEY_RIGHT,KEY_UP});
        }
        check({KEY_F6});
    }
    check({KEY_SHIFT,KEY_HOME});
    for (int i=0;i<16;i++) {
        check({KEY_UP});
        check({KEY_DOWN,KEY_UP,KEY_UP});
        check({KEY_DOWN,KEY_DOWN,KEY_DOWN});
    }
    check({KEY_F6,KEY_MATH});
    assert(s.cat_match_count==calcCatalogTotalCount() && s.popup_sel==0);
    for (int i=0;i<s.cat_match_count;++i) {
        assert(s.popup_sel==i);
        check({KEY_DOWN});
    }
    assert(s.popup_sel==s.cat_match_count-1);
    check({KEY_SHIFT,KEY_UP});
    assert(!s.popup_sel && !s.cat_scroll && !s.shift);
    check({KEY_DOWN,KEY_F4});
    assert(s.popup_sel==1+CATALOG_ROWS && s.cat_scroll==CATALOG_ROWS);
    check({KEY_SHIFT,KEY_F4});
    assert(s.popup_sel==1 && s.cat_scroll==0 && !s.shift);
    for (int cat=0;cat<CAT_COUNT;cat++) {
        check({KEY_SHIFT,KEY_DOWN});
        assert(s.popup_sel==s.cat_match_count-1 && s.cat_scroll==std::max(s.cat_match_count-CATALOG_ROWS,0));
        check({KEY_F4}); check({KEY_SHIFT,KEY_UP});
        check({KEY_F4,KEY_F4,KEY_UP});
        for (int i=0;i<8;++i) check({KEY_SHIFT,KEY_F4});
        assert(!s.popup_sel && !s.cat_scroll);
        check({KEY_RIGHT,KEY_F4});
    }
    check({KEY_XTPHIN,KEY_XTPHIN,KEY_XTPHIN,KEY_XTPHIN});
    assert(!s.cat_match_count);
    check({KEY_F4});
    check({KEY_SHIFT,KEY_DOWN});
    assert(!s.popup_sel && !s.cat_scroll);
    check({KEY_F3,KEY_DOWN,KEY_DOWN});
    setToast(&s,"Busy");
    check({KEY_F4});
    s.toast_until_ms=0;
    s.dirty_mask=CALC_DIRTY_HIST;
    check({KEY_UP});
    check({KEY_F6,KEY_F5,KEY_DOWN,KEY_DOWN});
    check({KEY_UP,KEY_F6});
    assert(partial>320);
    printf("Picker moves: %d partial draws over %d exact FIFO frames\n",partial,checked);
}

static void stableCard(UI_Display &d) {
    const char *rref="rref([sqrt(3),sqrt(2),1],[1,2,3])";
    const char *exact="[[1,0,1/5*(sqrt(2)+2*sqrt(3)-3*sqrt(6)-3)],[0,1,-1/10*(sqrt(2)+2*sqrt(3)-3*sqrt(6)-18)]]";
    const char *dec="[[1,0,-1.09403081017],[0,1,2.04701540508]]";
    const char *huge="[[1/3,1/2],[1/3,1/2],[1/3,1/2],[1/3,1/2],[1/3,1/2]]";
    const char *shorter="[[.333,.5],[.333,.5],[.333,.5],[.333,.5],[.333,.5]]";
    const char *wide="[[1/2,2/3,3/4,4/5,5/6,6/7]]";
    const char *across="[[0.5,0.666666666667,0.75,0.8,0.833333333333,0.857142857143]]";
    const char *longer="sqrt(3)+sqrt(2)+sqrt(6)+sqrt(5)+sqrt(7)+sqrt(13)+sqrt(11)+sqrt(15)+sqrt(17)+sqrt(19)+sqrt(23)";
    int count=0,flips=0;
    uint8_t actual[sizeof(framebuffer)],before[sizeof(framebuffer)];
    const unsigned writes=format_writes;
    for (bool natural:{false,true}) for (bool reverse:{false,true}) {
        CalcState s;
        s.pretty_mode=natural;
        auto check=[&](std::initializer_list<Keys_t> seq) {
            keys(s,seq);
            area=0;
            renderScreen(&d,&s);
            memcpy(actual,framebuffer,sizeof(actual));
            int pixels=area, end=s.hist_end, pan=s.hist_hscroll;
            const int scroll=s.hist_scroll;
            // Defeat BOTH layers of caching. A full repaint from stale
            // geometry would miss bad width/owner/face invalidation.
            for (int i=0;i<s.hist_count;++i) s.hist[i].layout_inner_w=0;
            s.live_layout={};
            calcPrettyReleaseCache();
            s.dirty_mask=CALC_DIRTY_FULL;
            renderScreen(&d,&s);
            assert(end==s.hist_end && pan==s.hist_hscroll && scroll==s.hist_scroll);
            if (memcmp(actual,framebuffer,sizeof(actual))) {
                for (size_t j=0;j<sizeof(actual);++j) if (actual[j]!=framebuffer[j]) {
                    fprintf(stderr,"answer #%d: mode=%d rev=%d focus=%d at %zu,%zu: %x vs %x\n",
                            count,natural,reverse,s.hist_focus,(j%128)*2,j/128,actual[j],framebuffer[j]);
                    assert(false);
                }
            }
            assert(format_writes==writes && s.pretty_mode==natural);
            ++count;
            return pixels;
        };
        auto add=[&](const char *input,const char *a,const char *b,bool matrix) {
            s.hist_focus=-1;
            s.hist_hscroll=0;
            s.toast_until_ms=0;
            histAppend(&s,input,reverse ? b : a,reverse ? a : b,false,reverse,false,
                       matrix ? MatrixPreview::Ready : MatrixPreview::None);
            s.dirty_mask=CALC_DIRTY_FULL;
            check({});
        };
        auto flip=[&]() {
            auto &e=s.hist[s.hist_count-1];
            assert(e.canFlip() && !s.hist_hscroll && s.popup==POPUP_NONE);
            int top=77;
            if (natural) {
                const auto &lay=e.layout;
                assert(e.layout_inner_w>0 && lay.card_h==lay.top_h+lay.res_h+4 && lay.card_h<=77);
                top=92-lay.card_h+3+lay.top_h;
            }
            memcpy(before,framebuffer,sizeof(before));
            const int pixels=check({KEY_F3});
            assert(pixels>0 && pixels<79*256);
            assert(!memcmp(before,actual,top*128));
            assert(!memcmp(before+92*128,actual+92*128,sizeof(before)-92*128));
            assert(memcmp(before,actual,sizeof(before)));
            ++flips;
        };
        for (int i=0;i<4;++i) {
            add(rref,exact,dec,true);
            auto &e=s.hist[s.hist_count-1];
            if (natural) assert(e.layout.top_base==9 && e.layout.top_h==13 &&
                                e.layout.res_h==51 && e.layout.card_h==68);
            flip(); flip();
            check({KEY_UP}); flip();
            if (i) {
                check({KEY_UP}); check({KEY_F3}); check({KEY_DOWN}); check({KEY_F3});
                check({KEY_UP,KEY_DOWN,KEY_F3}); flip();
            }
            check({KEY_F4}); check({KEY_F3}); check({KEY_F2}); check({KEY_F3});
            check({KEY_F2}); check({KEY_F3}); check({KEY_F6}); flip();
            check({KEY_F6}); check({KEY_F3,KEY_F3,KEY_F3});
            setToast(&s,"Cover the bottom row");
            check({}); check({KEY_F3}); flip();
            add("sqrt(3)/2",huge,shorter,true);
            if (natural) assert(s.hist[s.hist_count-1].layout.top_base<0 &&
                                s.hist[s.hist_count-1].layout.card_h==77);
            flip(); check({KEY_UP}); flip();
            add(longer,wide,across,true);
            if (natural) assert(s.hist[s.hist_count-1].layout.top_base<0);
            check({KEY_UP}); flip();
            check({KEY_RIGHT,KEY_RIGHT}); assert(s.hist_hscroll);
            check({KEY_F3}); assert(!s.hist_hscroll);
            check({KEY_F3,KEY_RIGHT}); check({KEY_LEFT,KEY_F3});
            check({KEY_RIGHT,KEY_F3,KEY_F3}); check({KEY_SHIFT,KEY_RIGHT});
            check({KEY_F3}); flip();
            add("sqrt(2)",wide,across,true);
            check({KEY_UP}); flip();
            check({KEY_RIGHT}); check({KEY_RIGHT}); check({KEY_SHIFT,KEY_LEFT});
            check({KEY_F3}); check({KEY_RIGHT}); check({KEY_SHIFT,KEY_LEFT}); flip();
            add("1/3","1/3","0.333333333333",false);
            flip(); check({KEY_UP}); flip();
            check({KEY_F3,KEY_UP}); check({KEY_DOWN}); flip();
            check({KEY_F6,KEY_1,KEY_F3}); check({KEY_ON}); flip();
            add("[1/3,1/2]","[1/3,1/2]","[0.333333333333,0.5]",true);
            flip(); check({KEY_UP}); flip();
            check({KEY_UP,KEY_F5}); flip(); // erase an older card
        }
        while (s.hist_count<CALC_HIST_MAX-1)
            histAppend(&s,"2","2","",false,false,true);
        add("sqrt(2)",wide,across,true);
        add(rref,exact,dec,true);
        assert(s.hist_count==CALC_HIST_MAX);
        check({KEY_UP}); flip();
        check({KEY_F3,KEY_F5}); // latest deleted before the frame
        assert(!s.hist[s.hist_count-1].canFlip());
        check({KEY_F3});
    }
    printf("PASS %d cold/full layout references incl. %d stable F<>D bands; layout %zu, card %zu, CalcState %zu (host)\n",
           count,flips,sizeof(CalcHistCardLayout),sizeof(CalcHistEntry),sizeof(CalcState));
}

static void resultView(UI_Display &d) {
    CalcState s;
    unsigned writes=format_writes;
    auto check=[&](std::initializer_list<Keys_t> seq) {
        keys(s,seq);
        renderScreen(&d,&s);
        uint8_t expected[sizeof(framebuffer)];
        memcpy(expected,framebuffer,sizeof(expected));
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        assert(!memcmp(expected,framebuffer,sizeof(expected)));
        assert(format_writes==writes && !s.approx_mode);
    };
    check({KEY_F3});
    assert(!s.hist_count && !s.history_dirty && strstr(s.toast_msg,"first"));
    histAppend(&s,"1/2","1/2","0.5",false,false,true);
    histAppend(&s,"1/3","1/3","0.333333333333",false,false);
    s.dirty_mask=CALC_DIRTY_FULL;
    check({KEY_F3});
    assert(!s.history_dirty && s.hist_count==2 && !strcmp(s.hist[1].result,"1/3"));
    assert(s.hist[1].visibleApprox() && !strcmp(s.hist[1].visibleResult(s.live_matrix),"0.333333333333"));
    check({KEY_UP}); check({KEY_UP}); check({KEY_F3});
    assert(!s.hist[0].visibleApprox() && s.hist[1].visibleApprox() && strstr(s.toast_msg,"latest"));
    check({KEY_DOWN}); check({KEY_F3});
    assert(!s.hist[1].visibleApprox() && !s.history_dirty);
    check({KEY_F6}); check({KEY_SHIFT}); check({KEY_F3});
    check({KEY_4,KEY_ABC,KEY_5,KEY_F3});
    assert(!s.hist[1].visibleApprox() && !strcmp(s.editor.buf,"4/5") && !s.history_dirty);
    check({KEY_ON,KEY_ABC});
    assert(s.hist[1].visibleApprox());
    accept=false;
    assert(!startEval(&s,"1/7",false) && s.hist[1].visibleApprox());
    accept=true;
    assert(startEval(&s,"1/7",false));
    check({KEY_F3});
    assert(!s.hist[1].canFlip() && !s.hist[1].visibleApprox() && strstr(s.toast_msg,"wait"));
    s.eval_pending=false;
    check({KEY_F3});
    assert(strstr(s.toast_msg,"new result") && !s.history_dirty);
    histAppend(&s,"1/0","infinity","",false,false);
    s.dirty_mask=CALC_DIRTY_FULL;
    check({KEY_F3});
    assert(strstr(s.toast_msg,"no alternate"));
    histAppend(&s,"0.75","0.75","",false,true);
    s.dirty_mask=CALC_DIRTY_FULL;
    check({KEY_F3});
    assert(strstr(s.toast_msg,"no exact") && s.hist[3].visibleApprox());
    histAppend(&s,"1/","Syntax error","",true,false);
    s.dirty_mask=CALC_DIRTY_FULL;
    check({KEY_F3});
    assert(strstr(s.toast_msg,"new result"));
    check({KEY_UP,KEY_F5,KEY_F3});
    assert(!s.hist[3].canFlip() && s.history_dirty && strstr(s.toast_msg,"new result"));
    check({KEY_F6});
    for (int i=0;i<CALC_HIST_MAX+2;++i) {
        const bool matrix=(i&1);
        const char *exact=matrix ? "[[1/2,3],[4,1/3]]" : "1/2";
        const char *decimal=matrix ? "[[0.5,3],[4,0.333333333333]]" : "0.5";
        histAppend(&s,exact,exact,decimal,false,false,false,
                   matrix?MatrixPreview::Ready:MatrixPreview::None);
        s.dirty_mask=CALC_DIRTY_FULL;
        check({KEY_F3});
        auto &live=s.hist[s.hist_count-1];
        assert(!strcmp(live.visibleResult(s.live_matrix),decimal) && !strcmp(live.result,exact));
        assert(!strcmp(live.savedAlternate(),matrix?"":decimal));
        assert(!s.hist[s.hist_count-2].canFlip());
    }
    assert(s.hist_count==CALC_HIST_MAX);
    check({KEY_UP,KEY_F5,KEY_F3});
    assert(!s.hist[s.hist_count-1].canFlip() && strstr(s.toast_msg,"new result"));
    for (auto reason : {MatrixPreview::TooLong,MatrixPreview::Range,MatrixPreview::Shape,
                       MatrixPreview::Unsupported,MatrixPreview::NoExact,MatrixPreview::NoChange}) {
        histAppend(&s,"M1","[[1]]","",false,false,false,reason);
        s.hist_focus=-1;
        s.dirty_mask=CALC_DIRTY_FULL;
        check({KEY_F3});
        assert(!s.hist[s.hist_count-1].visibleApprox() && strstr(s.toast_msg,"F<>D:"));
    }
    puts("F<>D: scalar/matrix card reuse, immutable history/mode and exact redraws");
}

static void formulaView(UI_Display &d) {
    CalcState s;
    const char *wide="12345678901234567890123456789012345678901234567890123456789";
    const char *stack="[[x^2,1/(2/3)],[(1/2)/3,4],[surd(x,3),logb(x,1/3)],[1,2]]";
    histAppend(&s,"1/3","1/3","0.333333333333",false,false);
    histAppend(&s,wide,stack,nullptr,false,false);
    histAppend(&s,"sqrt(x^2+2)/2",wide,nullptr,false,false);
    histAppend(&s,"1+","Syntax error",nullptr,true,false);
    int n=0, partial=0, full=0;
    auto check=[&](std::initializer_list<Keys_t> seq) {
        keys(s,seq);
        area=0; renderScreen(&d,&s);
        partial+=area;
        uint8_t expected[sizeof(framebuffer)];
        memcpy(expected,framebuffer,sizeof(framebuffer));
        area=0;
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        full+=area;
        if (memcmp(expected,framebuffer,sizeof(expected))) {
            for (unsigned i=0; i<sizeof(expected); ++i) if (expected[i]!=framebuffer[i]) {
                fprintf(stderr,"Mismatch #%d mode=%d idx=%d pan=(%d,%d) at %u,%u: %02x vs %02x\n",
                        n,s.pretty_view_mode,s.pretty_hist_idx,s.pretty_pan_x,s.pretty_pan_y,
                        i%128*2,i/128,expected[i],framebuffer[i]);
                assert(false);
            }
        }
        ++n;
    };
    check({KEY_UP,KEY_F4});
    assert(s.pretty_hist_idx==3 && s.hist_focus==3);
    check({KEY_F4});
    assert(s.pretty_hist_idx==2 && s.hist_focus==2);
    for (int r=0;r<2;++r) {
        for (int i=0;i<13;++i) check({KEY_RIGHT});
        assert(s.pretty_pan_x==s.pretty_bounds.width-PRETTY_W+8);
        check({KEY_SHIFT,KEY_LEFT});
        assert(!s.pretty_pan_x);
        check({KEY_RIGHT,KEY_RIGHT,KEY_LEFT});
        assert(s.pretty_pan_x==16);
        check({KEY_SHIFT,KEY_RIGHT});
        assert(s.pretty_pan_x==s.pretty_bounds.width-PRETTY_W+8);
        check({KEY_F2});
    }
    check({KEY_F4});
    assert(s.pretty_view_mode==2 && s.pretty_hist_idx==1);
    check({KEY_RIGHT});
    assert(s.pretty_pan_x==16);
    check({KEY_F2,KEY_LEFT}); // coalesced view switch: no stale bounds
    assert(!s.pretty_pan_x && !s.pretty_pan_y && s.pretty_bounds.height>PRETTY_H);
    for (int r=0; r<2; ++r) {
        for (int i=0; i<13; ++i) check({KEY_DOWN});
        assert(s.pretty_pan_y==s.pretty_bounds.height-s.pretty_last_res_h+8);
        check({KEY_SHIFT,KEY_UP});
        assert(!s.pretty_pan_y);
        check({KEY_SHIFT,KEY_DOWN});
        assert(s.pretty_pan_y==s.pretty_bounds.height-s.pretty_last_res_h+8);
        check({KEY_F2});
    }
    check({KEY_F6});
    assert(s.hist_focus==1 && !s.popup);
    check({KEY_UP,KEY_F4,KEY_F3});
    // Selecting an older line must not flip it or the most recent answer.
    assert(!s.hist[0].visibleApprox() && !strcmp(s.hist[0].visibleResult(s.live_matrix),"1/3"));
    check({KEY_F2,KEY_F2,KEY_F3,KEY_F1});
    assert(!strcmp(s.editor.buf,"1/3") && !s.hist[0].visibleApprox() && s.hist_focus<0);
    check({KEY_ON,KEY_SHIFT,KEY_F4,KEY_F4,KEY_F4,KEY_F4,KEY_F3,KEY_F6});
    assert(!s.hist[0].is_approx && !s.popup && s.hist_focus<0);
    check({KEY_1,KEY_PLUS,KEY_UP,KEY_F4,KEY_ENTER});
    assert(!strcmp(s.editor.buf,"1+") && s.hist_focus<0);
    // A result alternation changes width. Do not leave the short text
    // scrolled to a stale position. Copy errors must not alter the draft.
    char longText[CALC_EXPR_MAX];
    memset(longText,'8',sizeof(longText)-1);
    longText[sizeof(longText)-1]=0;
    editorSetText(&s.editor,longText,CALC_ED_VIS_CHARS);
    histAppend(&s,"1/7",wide,"0.142857",false,false);
    check({KEY_UP,KEY_F4});
    check({KEY_RIGHT});
    assert(s.pretty_pan_x==16);
    check({KEY_F3});
    assert(!s.pretty_pan_x && !s.pretty_pan_y && s.hist_focus==4);
    assert(s.hist[4].visibleApprox() && !s.hist[4].is_approx && !strcmp(s.hist[4].result,wide));
    check({KEY_F1});
    assert(s.toast_until_ms && s.popup==POPUP_PRETTY && !strcmp(s.editor.buf,longText));
    s.toast_until_ms=0;
    s.dirty_mask=CALC_DIRTY_HIST;
    check({KEY_F3,KEY_RIGHT});
    assert(!s.pretty_pan_x);
    check({KEY_F6});
    assert(partial<full/2);
    printf("2D viewer: %d pans/keys, exact frames, pixels %d -> %d\n",n,full,partial);
}

static void residualMoves(UI_Display &d) {
    CalcState s;
    s.popup=POPUP_LIST;
    unsigned frames=0,pixels=0,full=0;
    for (int trial=0; trial<40; ++trial) {
        s.grid={};
        s.toast_until_ms=0;
        auto &e=s.grid;
        const int n=trial<2 ? trial+1 : 24;
        e.data.sizes[0]=e.data.sizes[1]=n;
        double x[24],y[24];
        for (int i=0; i<n; ++i) {
            x[i]=(i*17+trial)%23;
            y[i]=(i*trial+3)%31;
            switch (trial%8) {
            case 0: x[i]=1; break;
            case 1: y[i]=5; break;
            case 2: x[i]/=7; y[i]/=11; break;
            case 3: x[i]*=1e290; y[i]*=1e-290; break;
            case 4: x[i]=9007199254740992.0-x[i]; break;
            case 5: x[i]/=10.0; y[i]=.3*x[i]+1.0; break;
            case 6: x[i]=i%2; y[i]=i%4; break;
            default:y[i]=2*x[i]+7; break;
            }
        }
        assert(calc_stats::summarize(x,y,n,2,e.report));
        CalcStats original;
        memcpy(&original,&e.report,sizeof(original));
        calc_stats::Residuals reference;
        const bool fit=calc_stats::residuals(e.report,reference);
        e.stats=STAT_GRAPH;
        s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
        keys(s,{KEY_F4,KEY_UP}); // before the first residual frame is painted
        renderScreen(&d,&s);
        assert(e.stats==STAT_RESIDUAL && e.trace.valid==fit);
        if (fit) assert(e.point==reference.peakForCursor());
        for (int j=0; j<36; ++j) {
            if (j==3) keys(s,{KEY_RIGHT,KEY_RIGHT,KEY_DOWN});
            else if (j==4) keys(s,{KEY_F1,KEY_F4,KEY_F4,KEY_UP});
            else if (j==7) { setToast(&s,"Notice"); renderScreen(&d,&s); keys(s,{KEY_LEFT}); }
            else if (j==13) keys(s,{KEY_F4,KEY_RIGHT,KEY_F4});
            else if (j==17) keys(s,{KEY_F3,KEY_F4,KEY_F4,KEY_LEFT});
            else if (j==20) keys(s,{KEY_UP,KEY_RIGHT});
            else keys(s,{j%3 ? KEY_RIGHT : KEY_LEFT});
            area=0;renderScreen(&d,&s);
            if (fit && j>20) pixels+=area;
            uint8_t copy[sizeof(framebuffer)];
            memcpy(copy,framebuffer,sizeof(copy));
            s.dirty_mask=CALC_DIRTY_FULL;area=0;renderScreen(&d,&s);
            if (fit && j>20) full+=area;
            assert(e.stats==STAT_RESIDUAL && int(e.point)<n && e.trace.valid==fit);
            assert(!memcmp(copy,framebuffer,sizeof(copy)));
            assert(!memcmp(&original,&e.report,sizeof(original)));
            ++frames;
        }
        const int at=e.point;
        keys(s,{KEY_F4}); renderScreen(&d,&s);
        assert(e.stats==STAT_GRAPH && e.point==at && e.trace.valid);
        if (fit) {
            char guard[66];
            memset(guard,0x5a,sizeof(guard));
            stats_view::draw(&d,e.report,STAT_RESIDUAL,at,1,e.trace,guard+1);
            assert(guard[0]==0x5a && guard[65]==0x5a);
        }
    }
    assert(pixels*4<full);
    printf("Residual cursor: %u matching frames, %u/%u pixels on moves, protected unaligned cache\n",
           frames,pixels,full);
}

static void statsMoves(UI_Display &d) {
    CalcState s;
    s.popup=POPUP_LIST;
    unsigned moves=0, partial=0, full=0;
    for (int trial=0; trial<64; ++trial) {
        s.grid={};
        auto &e=s.grid;
        e.data.sizes[0]=e.data.sizes[1]=24;
        double x[24], y[24];
        for (int i=0; i<24; ++i) {
            x[i]=trial%4 ? ((i*17+trial)%23)/7.0 : 1;
            y[i]=trial%3 ? ((i*trial+3)%31)/11.0 : 0;
        }
        if (trial%2) { x[23]=1e15+1; y[23]=1e15; }
        assert(calc_stats::summarize(x,y,24,2,e.report));
        e.stats=STAT_GRAPH;
        s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
        assert(e.trace.valid);
        for (int j=0; j<32; ++j) {
            if (j==2) keys(s,{KEY_RIGHT,KEY_RIGHT,KEY_DOWN});
            else if (j==4) keys(s,{KEY_F1,KEY_F4,KEY_UP});
            else if (j==7) { setToast(&s,"Notice"); renderScreen(&d,&s); keys(s,{KEY_LEFT}); }
            else if (j==20) keys(s,{KEY_UP,KEY_RIGHT});
            else keys(s,{j%3 ? KEY_RIGHT : KEY_LEFT});
            area=0; renderScreen(&d,&s); partial+=area;
            uint8_t ref[sizeof(framebuffer)];
            memcpy(ref,framebuffer,sizeof(ref));
            s.dirty_mask=CALC_DIRTY_FULL; area=0; renderScreen(&d,&s); full+=area;
            assert(!memcmp(ref,framebuffer,sizeof(ref)) && e.point<24 && e.trace.valid);
            ++moves;
        }
    }
    assert(partial*4<full);
    printf("Stats cursor %u matching frames, %u/%u pixels\n",moves,partial,full);
}

static void tablePrecision(UI_Display &d) {
    // The grid must not label adjacent, representably different coordinates
    // alike. Check the strings that fit even in a two-curve table.
    CalcState s;
    s.mode=MODE_TABLE;
    s.plot_enabled[0]=true;
    strcpy(s.plot_expr[0],"x");
    auto &p=s.plot_data[0];
    p.valid=true; p.count=2; p.x_min=-6.5; p.x_max=6.5;
    p.samples.y[0]=p.samples.y[1]=3;
    uint32_t seed=0x579bc7;
    auto rnd=[&](){seed=1664525u*seed+1013904223u;return seed;};
    int checked=0, relative=0, framesChecked=0;
    auto check=[&](double anchor,double step,int row) {
        if (!usableTable(anchor,step,row)) return;
        ++checked;
        s.table_x0=anchor; s.table_custom_step=step; s.table_row=row;
        const int digits=tableDigits(&s);
        relative+=digits==0;
        const double base=digits ? 0. : tableBase(&s);
        char prev[13]={};
        for (int i=0;i<6;++i) {
            double x=tableCoordinate(anchor,step,row+i);
            char b[13],detail[32];
            tableNumber(x-base,b,sizeof(b),digits ? digits : 9);
            assert(strcmp(prev,b)!=0);
            strcpy(prev,b);
            char *q;
            const double displayed=strtod(b,&q);
            assert(!*q && isfinite(displayed));
            tableNumber(x,detail,sizeof(detail),17);
            const double reread=strtod(detail,&q);
            assert(!*q && !memcmp(&x,&reread,sizeof(x)));
            if (i==0) {
                char setup[26],reference[32];
                formatSetupValue(x,setup,sizeof(setup));
                snprintf(reference,sizeof(reference),"%.12g",x);
                if (strtod(reference,nullptr)!=x) snprintf(reference,sizeof(reference),"%.17g",x);
                assert(!strcmp(reference,setup));
            }
            if (!digits) assert((x-base)+base==x);
        }
    };
    for (int i=0;i<6000;++i) {
        const int exp=int(rnd()%2094)-1072;
        double scale=ldexp(1.+double(rnd()%1024)/1024.,exp);
        const double step=ldexp(scale,-int(rnd()%52));
        check(rnd()&1 ? -scale : scale,step,int(rnd()%4001)-2000);
    }
    check(-0.,ldexp(1.,-1074),0);
    check(0.,.25,INT32_MAX-6);
    check(0.,.25,INT32_MIN);
    for (double origin : {1e9,-1e9,1e15,-1e15,4e3,-4e3}) {
        // Include scale changes, signed relative band changes and repeated
        // NUM, F5/F6, dialog, coalesced and single-row events.
        for (int row : {-1001,-1000,-1,0,997,999,1000}) {
            check(origin,.5,row);
            s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
            auto compare=[&](Keys_t key){
                keys(s,{key}); renderScreen(&d,&s);
                uint8_t ref[sizeof(framebuffer)];
                memcpy(ref,framebuffer,sizeof(ref));
                s.dirty_mask=CALC_DIRTY_FULL; renderScreen(&d,&s);
                assert(!memcmp(ref,framebuffer,sizeof(ref)));
                ++framesChecked;
            };
            for (int i=0;i<5;++i) compare(KEY_DOWN);
            for (int i=0;i<5;++i) compare(KEY_UP);
            compare(KEY_NUM);
            assert(s.table_detail && s.table_digits==17);
            compare(KEY_DOWN); compare(KEY_UP); compare(KEY_F2); compare(KEY_F1);
            keys(s,{KEY_SHIFT}); compare(KEY_NUM); compare(KEY_F6);
            assert(s.table_detail && s.table_row==row);
            compare(KEY_F6);
            assert(!s.table_detail && s.table_row==row &&
                   s.table_x0==origin && s.table_custom_step==.5);
            keys(s,{KEY_UP}); compare(KEY_DOWN);
        }
    }
    char b[32];
    formatTableValue(&s,0,0.,b,sizeof(b),17); assert(!strcmp(b,"~3"));
    formatTableValue(&s,0,7.,b,sizeof(b),17); assert(!strcmp(b,"--"));
    p.is_implicit=true;
    formatTableValue(&s,0,0.,b,sizeof(b),17); assert(!strcmp(b,"eq"));
    assert(checked>5500 && relative>1000);
    printf("NUM precision: %d grids (%d relative), %d exact incremental frames\n",
           checked,relative,framesChecked);
}

static void traceTable(UI_Display &d) {
    CalcState s;
    s.mode = MODE_PLOT;
    for (int i=0;i<4;++i) {
        s.plot_enabled[i]=true;
        strcpy(s.plot_expr[i],"x");
        auto &p=s.plot_data[i];
        p.x_min=s.plot_x_min; p.x_max=s.plot_x_max;
        p.valid=true; p.count=256;
        for (int j=0;j<256;++j) p.samples.y[j]=j%29 ? (j-70)*sin(i+0.01*j) : NAN;
    }
    int moves=0,partial=0,full=0;
    auto compare=[&](Keys_t key) {
        keys(s,{key});
        area=0; renderScreen(&d,&s);
        partial+=area;
        uint8_t ref[sizeof(framebuffer)];
        memcpy(ref,framebuffer,sizeof(ref));
        area=0;
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        full+=area;
        assert(!memcmp(ref,framebuffer,sizeof(ref)));
        ++moves;
    };
    const double exact=-M_PI;
    for (int i=0;i<4;++i) {
        s.plot_trace_fn=i;
        s.plot_trace_branch=1;
        plotJumpTraceToX(&s, exact);
        s.table_custom_step=0.1;
        keys(s,{KEY_NUM});
        assert(s.mode==MODE_TABLE && tableX(&s)==exact && s.table_fn==i);
        assert(s.table_col_offset<=i && s.table_col_offset+1>=i);
        renderScreen(&d,&s);
        for (int j=0;j<128;++j) compare(j<64 ? KEY_DOWN : KEY_UP);
        for (int j=0;j<128;++j) compare(j<64 ? KEY_UP : KEY_DOWN);
        assert(tableX(&s)==exact && tableStep(&s)==0.1);
        // Two coalesced events may not move a stale framebuffer just once.
        keys(s,{KEY_UP}); compare(KEY_UP);
        assert(tableX(&s)==exact-0.2);
        compare(KEY_F2); compare(KEY_F1);
        keys(s,{KEY_PLOT});
        assert(traceX(&s)==exact-0.2 && s.plot_trace_fn==i && s.plot_trace_branch==1);
        keys(s,{KEY_NUM,KEY_4,KEY_UP,KEY_F6});
        assert(traceX(&s)==exact-0.2 && s.plot_trace_fn==i && s.plot_trace_branch==1);
    }
    assert(partial < full*2/3);
    // Popup input must not accumulate shadows or leak a stale graph through
    // a validation toast. Full redraw remains the oracle on every key.
    keys(s,{KEY_MATH}); renderScreen(&d,&s);
    for (int i=0;i<8;++i) compare(KEY_DOWN);
    keys(s,{KEY_6});renderScreen(&d,&s);
    for (auto k:{KEY_NEGATIVE,KEY_0,KEY_DOT,KEY_1,KEY_BACKSPACE,KEY_5}) compare(k);
    keys(s,{KEY_ENTER,KEY_SHIFT,KEY_NUM});renderScreen(&d,&s);
    assert(!strcmp(s.form_buf[0],"-0.5"));
    for (auto k:{KEY_DOWN,KEY_F1,KEY_1,KEY_UP,KEY_F1,KEY_3}) compare(k);
    keys(s,{KEY_F5});
    assert(s.mode==MODE_TABLE && tableX(&s)==3 && tableStep(&s)==1);
    keys(s,{KEY_4,KEY_F2,KEY_F1,KEY_ENTER});
    assert(traceX(&s)==3 && s.plot_trace_fn==3);
    keys(s,{KEY_SHIFT,KEY_PLOT});renderScreen(&d,&s);
    for (auto k:{KEY_DOWN,KEY_F4,KEY_0,KEY_F1,KEY_F2,KEY_F3,KEY_UP}) compare(k);
    keys(s,{KEY_F6,KEY_NUM,KEY_F2,KEY_ENTER});
    assert(s.mode==MODE_PLOT && traceX(&s)==9 && s.plot_x_min<9 && s.plot_x_max>9);
    // A table may be valid when its precision is too coarse to fit the
    // requested graph width. Do not replace the last good window.
    s.mode=MODE_TABLE;
    s.table_x0=1e30; s.table_custom_step=1e20; s.table_row=0;
    const double lo=s.plot_x_min;
    keys(s,{KEY_ENTER});
    assert(s.mode==MODE_TABLE && s.plot_x_min==lo && s.toast_until_ms);
    s.table_x0=0; s.table_custom_step=0.25; s.table_row=INT32_MAX-6;
    keys(s,{KEY_DOWN,KEY_F2}); assert(s.table_row==INT32_MAX-6);
    s.table_row=INT32_MIN;
    keys(s,{KEY_UP,KEY_F1}); assert(s.table_row==INT32_MIN);
    s.mode=MODE_PLOT;
    s.trace_exact_x=1e30; s.plot_x_min=0; s.plot_x_max=1e31;
    keys(s,{KEY_NUM}); assert(s.mode==MODE_PLOT && s.table_row==INT32_MIN);
    char buffer[13];
    tableNumber(-1.234567891e-300,buffer,sizeof(buffer));
    assert(strstr(buffer,"e-300"));
    printf("Trace/NUM: %d moves/edits, exact frames, pixels %d -> %d\n",moves,full,partial);
}

// The temporary dotted layer must never project an invalid ordinate,
// interpolate across holes or write a single pixel outside the plot.
static void viewportPreviews() {
    struct Paper {
        int count=0;
        void point(int x,int y,uint8_t col) {
            assert((unsigned)x<PLOT_W && y>=PLOT_Y0 && y<=PLOT_Y1 && col==83);
            ++count;
        }
    };
    int probes=0;
    for (int i=0;i<320;++i) {
        Paper p;
        const double a=-3.0-i*0.03125, b=4.0+i*0.03125;
        int calls=0, inside=0;
        auto f=[&](double x,double *out) {
            assert(x==a+(b-a)/(PLOT_W-1)*(double)(3*calls));
            switch ((calls++ + i)%11) {
            case 0:return false;
            case 1:*out=NAN;return true;
            case 2:*out=INFINITY;return true;
            case 3:*out=1e280;return true;
            case 4:*out=-1.;break;
            case 5:*out=1.;break;
            default:*out=sin(x);break;
            }
            ++inside; return true;
        };
        previewCurve(p,f,a,b,-1.,1.,83);
        assert(calls==86 && p.count==4*inside);
        probes+=calls;
    }
    integral_fixture=true;
    CalcState s;
    integral_fixture=false;
    s.mode=MODE_PLOT;
    s.plot_deg_compiled[0]=s.deg_mode;
    s.plot_data[0].used_fast_rpn=true;
    s.plot_data[0].valid=true;
    s.plot_autofit_pending=s.plot_autocenter_pending=false;
    assert(canPreviewViewport(&s));
    s.plot_trace_slope=true;
    assert(!canPreviewViewport(&s));
    s.plot_trace_slope=false;
    s.plot_data[0].is_implicit=true;
    assert(!canPreviewViewport(&s));
    s.plot_data[0].is_implicit=false;
    s.plot_pending=true; assert(!canPreviewViewport(&s));
    s.plot_pending=false; s.popup=POPUP_MENU;
    assert(!canPreviewViewport(&s));
    s.popup=POPUP_NONE; s.reset_pending=true;
    assert(!canPreviewViewport(&s));
    s.reset_pending=false; s.plot_compile_queue=2;
    assert(!canPreviewViewport(&s));
    s.plot_compile_queue=0;
    const auto oldX=s.plot_data[0].x_min;
    const auto oldY=s.plot_data[0].y_min;
    moveViewport(&s,true);
    assert(s.plot_motion && oldX==s.plot_data[0].x_min && oldY==s.plot_data[0].y_min);
    finishViewport(&s);
    assert(!s.plot_motion);
    printf("2D draft: %d same-grid samples, holes, clip, domain, queue and release\n",probes);
}


static void studyEntry(UI_Display &d) {
    CalcState c;
    keys(c,{KEY_2,KEY_PLUS,KEY_SHIFT,KEY_F5});
    assert(c.popup==POPUP_DESK && c.desk.page==study::Home && !c.shift);
    keys(c,{KEY_1,KEY_F2,KEY_0,KEY_ENTER});
    assert(!strcmp(c.editor.buf,"2+32") && !c.popup);
    keys(c,{KEY_F5,KEY_0,KEY_2,KEY_DOWN,KEY_F5});
    assert(!strcmp(c.editor.buf,"2+32*((980665/100000)_(m/s^2))") && !c.popup);
    // Verify F3 toggles Giac unit mode off/on, Shift+F4 copies plain, Shift+F5 copies with unit, Shift+F3 resets to First.
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_2,KEY_DOWN});
    assert(c.popup==POPUP_DESK && c.desk.page==study::Constants && c.desk.constant==1 && c.desk.const_units);
    keys(c,{KEY_SHIFT,KEY_F5});
    assert(!strcmp(c.clipboard,"(9.80665_(m/s^2))"));
    keys(c,{KEY_SHIFT,KEY_F4});
    assert(!strcmp(c.clipboard,"9.80665"));
    keys(c,{KEY_F3,KEY_F4});
    assert(!c.popup && !strcmp(c.editor.buf,"9.80665"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_2,KEY_DOWN,KEY_SHIFT,KEY_F3});
    assert(c.popup==POPUP_DESK && c.desk.constant==0);
    keys(c,{KEY_F6,KEY_F6});
    // Verify Study Lab Units SH+F1 (Tag) and SH+F2 (Val+U) + SHIFT+VARS Page 2 (Giac Units).
    keys(c,{KEY_ON,KEY_5,KEY_SHIFT,KEY_F5,KEY_1,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_SHIFT,KEY_F1});
    assert(!c.popup && !strcmp(c.editor.buf,"5_km"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_1,KEY_5,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_RIGHT,KEY_SHIFT,KEY_F2});
    assert(!c.popup && !strcmp(c.editor.buf,"(5_km)"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_1,KEY_F2,KEY_F2,KEY_F2,KEY_1,KEY_0,KEY_DOWN,KEY_SHIFT,KEY_F2});
    assert(!c.popup && !strcmp(c.editor.buf,"(36_(km/h))"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_1,KEY_F2,KEY_SHIFT,KEY_F1});
    assert(c.popup==POPUP_DESK && c.desk.page==study::Units && !c.editor.len);
    keys(c,{KEY_F6,KEY_F6,KEY_ON,KEY_1,KEY_2,KEY_SHIFT,KEY_VARS,KEY_F2,KEY_DOWN,KEY_DOWN,KEY_DOWN,KEY_ENTER});
    assert(!c.popup && !strcmp(c.editor.buf,"12_V"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_VARS,KEY_F2,KEY_F3,KEY_1});
    assert(!c.popup && !strcmp(c.editor.buf,"mksa(1)"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_VARS,KEY_F2,KEY_F4,KEY_1});
    assert(!c.popup && !strcmp(c.editor.buf,"convert(1,_)"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_3,KEY_F4,KEY_F6,KEY_F4,KEY_F6,KEY_F3,KEY_F3,
            KEY_1,KEY_ENTER});
    assert(c.popup==POPUP_DESK && c.desk.reg.value==254 && c.desk.reg.pending==study::Op::None);
    keys(c,{KEY_F5});
    assert(!strcmp(c.editor.buf,"254") && !c.popup);
    keys(c,{KEY_LEFT,KEY_SHIFT,KEY_F5,KEY_2,KEY_ENTER});
    assert(c.popup==POPUP_DESK && c.desk.error==study::Error::Cursor);
    assert(!strcmp(c.editor.buf,"254"));
    keys(c,{KEY_F6,KEY_F6,KEY_ON,KEY_SHIFT,KEY_F5,KEY_1,KEY_F2,KEY_NEGATIVE,KEY_2,KEY_7,KEY_4,KEY_ENTER});
    assert(c.popup==POPUP_DESK && c.desk.error==study::Error::Absolute && !c.editor.len);
    keys(c,{KEY_APPS});
    assert(!c.popup && !c.editor.len && c.alpha==0 && !c.shift);
    c.vars_pending=true;
    keys(c,{KEY_SHIFT,KEY_F5});
    assert(!c.popup);
    c.vars_pending=false;
    char full[CALC_EXPR_MAX]; memset(full,'1',sizeof(full)-1);full[sizeof(full)-1]=0;
    assert(editorInsert(&c.editor,full,0,CALC_ED_VIS_CHARS));
    keys(c,{KEY_SHIFT,KEY_F5,KEY_1,KEY_ENTER});
    assert(c.popup==POPUP_DESK && c.desk.error==study::Error::Full && !strcmp(c.editor.buf,full));
    keys(c,{KEY_APPS,KEY_ON,KEY_SHIFT,KEY_F5});
    assert(c.popup==POPUP_DESK);
    static constexpr Keys_t actions[]={KEY_UP,KEY_DOWN,KEY_RIGHT,KEY_LEFT,KEY_F1,KEY_F2,KEY_F3,
        KEY_F4,KEY_NEGATIVE,KEY_ALPHA,KEY_PLUS,KEY_DIVISION,KEY_SUBTRACTION,KEY_1,KEY_0,
        KEY_BACKSPACE,KEY_DOT,KEY_9,KEY_XY,KEY_SIN,KEY_5,KEY_COS};
    uint32_t r=3329;
    unsigned n=0;
    for (unsigned app=1;app<=3;++app) {
        c.desk.page=study::Page(app);
        for (int i=0;i<1024;++i) {
            r=1664525u*r+1013904223u;
            const auto k=actions[r%study::countOf(actions)];
            const unsigned item=c.desk.constant;
            const bool wantUnit=c.desk.const_units;
            dispatchKey(&c,k,false);
            if (app==2 && k==KEY_F4) {
                char raw[64], expected[68];
                assert(study::formatConstant(study::constants[item],false,wantUnit,raw,sizeof(raw)));
                if (strchr(raw,'_')) snprintf(expected,sizeof(expected),"(%s)",raw);
                else strcpy(expected,raw);
                assert(!c.popup && !strcmp(c.editor.buf,expected));
                keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_2});
                c.desk.constant=item;
                c.desk.const_units=wantUnit;
            }
            assert(c.popup==POPUP_DESK && !c.editor.len && !c.shift && c.alpha==0);
            assert(c.desk.q.group<study::countOf(study::families));
            assert(c.desk.reg.value<=c.desk.reg.mask() && c.desk.reg.row<4);
            c.dirty_mask=CALC_DIRTY_FULL;
            renderScreen(&d,&c);
            uint8_t prior[sizeof(framebuffer)];
            memcpy(prior,framebuffer,sizeof(prior));
            memset(framebuffer,0xa5,sizeof(framebuffer));
            c.dirty_mask=CALC_DIRTY_FULL;
            renderScreen(&d,&c);
            assert(!memcmp(prior,framebuffer,sizeof(prior)));
            ++n;
        }
    }
    keys(c,{KEY_SHIFT,KEY_ON});
    assert(!c.running && c.exit_code==CALC_EXIT_SHUTDOWN);
    printf("Study desk: %u full-frame replays, decimal, constants, logic, guard, insert and shutdown\n",n);
}
static void studyEquationEntry(UI_Display &d) {
    using namespace study;
    static_assert(sizeof(Desk)<=sizeof(CalcVarList),"modal RAM");
    CalcState c;
    keys(c,{KEY_SHIFT,KEY_F5,KEY_F3});
    assert(c.popup==POPUP_DESK && c.desk.page==Solver);
    Sheet &e=c.desk.sheet;
    keys(c,{KEY_F5});
    assert(e.display && e.out.n==2 && e.out.x[0]==-3 && e.out.x[1]==3);
    keys(c,{KEY_F4});
    assert(!strcmp(c.clipboard,"-3") && !c.editor.len && e.display);
    keys(c,{KEY_ON,KEY_F4});
    assert(!strcmp(c.clipboard,"solve((1)*x^2+(-9),x)") && !e.display);
    keys(c,{KEY_F1,KEY_F2,KEY_F2,KEY_RIGHT,KEY_DOWN});
    assert(e.mode==Mode::Lines && e.dim==4 && e.field==6);
    keys(c,{KEY_F5});
    assert(e.display && e.out.n==4 && e.out.x[0]==2 && e.out.x[1]==1);
    keys(c,{KEY_F6,KEY_F1,KEY_XTPHIN,KEY_X2,KEY_COMMA,KEY_9,KEY_LEFT,KEY_LEFT,KEY_RIGHT});
    assert(e.mode==Mode::Single && !strcmp(e.raw[0],"x^2=9") && e.cursor==4);
    keys(c,{KEY_F2});
    assert(e.why==Issue::NoDraft && !strcmp(e.raw[0],"x^2=9"));
    keys(c,{KEY_F5});
    assert(e.out.n==2 && e.out.x[0]==-3 && e.out.x[1]==3);
    keys(c,{KEY_F1,KEY_F1,KEY_F5});
    assert(e.mode==Mode::Pair && e.out.n==2 && e.out.x[0]==2 && e.out.x[1]==1);
    keys(c,{KEY_F6,KEY_F1,KEY_F5});
    assert(e.display && e.out.x[0]==-3 && e.out.x[1]==3);
    keys(c,{KEY_F1,KEY_SHIFT,KEY_F1,KEY_ALPHA,KEY_1,KEY_PLUS,KEY_ALPHA,KEY_2,KEY_COMMA,KEY_3});
    assert(e.mode==Mode::Pair && !strcmp(e.raw[1],"x+y=3"));
    auto never=[](){ return false; };
    auto cancel=[](){ return true; };
    e.solve(never);
    assert(!e.display && !e.out.n && e.why==Issue::Rank);
    strcpy(e.raw[1],"x^2+y^2=5");
    e.solve(cancel);assert(!e.display && !e.out.n && e.why==Issue::Stopped);
    e.solve(never);assert(e.display && e.out.n==2 && e.out.x[0]==2 && e.out.x[1]==1);
    e.edit();
    e.mode=Mode::Single;e.move(0);
    for (const auto *lhs:{"1","1/2","y+3","x:=4","fn(x)","x+","x=","=x","x==2","x=0=3",
                          "sqrt()","sign(x)","ceil(x)","floor(x)","1.2.3*x","2e-1000*x",
                          "((((((((((((((((((x))))))))))))))))))"}) {
        char keep[64];strcpy(keep,e.raw[0]);
        e.fromDraft(lhs);assert(e.why==Issue::Parse && !strcmp(e.raw[0],keep));
        strcpy(e.raw[0],lhs);
        e.solve(never);assert(!e.display && !e.out.n && e.why==Issue::Parse);
    }
    for (const auto *lhs:{"x*x+1","1/x","x-x","1/(x-1.23)","exp(x)-exp(x)","x^2+1e-20",
                          "exp(-1000)*x","x^2= -1","1e-180*x*1e-180-1"}) {
        strcpy(e.raw[0],lhs);e.solve(never);
        assert(!e.display && !e.out.n);
    }
    e.degrees=true;
    strcpy(e.parm[0],"-100");strcpy(e.parm[1],"100");
    strcpy(e.raw[0],"sin(x)=0.5");e.solve(never);
    assert(e.display && e.out.n==1 && fabs(e.out.x[0]-30)<1e-8);
    strcpy(e.raw[0],"tan(x)");e.solve(never);
    assert(e.display && e.out.n==1 && e.out.x[0]==0);
    e.edit();e.mode=Mode::Lines;e.dim=4;e.move(0);
    for (int i=0;i<4;++i)
        for (int j=0;j<5;++j) strcpy(e.system[i][j],"-1234567.123456");
    strcpy(c.clipboard,"hold");keys(c,{KEY_F4});
    assert(e.why==Issue::TooLong && !strcmp(c.clipboard,"hold") && !c.editor.len);
    e.mode=Mode::Single;e.move(0);e.fromDraft("2x+9");
    for (int i=0;i<70;++i) dispatchKey(&c,KEY_XTPHIN,false);
    assert(strlen(e.raw[0])==63 && e.cursor==63 && c.desk.error==Error::Full);
    for (int i=0;i<70;++i) dispatchKey(&c,KEY_LEFT,false);
    assert(!e.cursor);
    keys(c,{KEY_BACKSPACE,KEY_F3,KEY_SIN,KEY_XTPHIN,KEY_RIGHTBRACKET,KEY_RIGHT,KEY_LEFT});
    assert(e.cursor==5 && !strcmp(e.raw[0],"sin(x)"));
    static constexpr Keys_t actions[]={KEY_UP,KEY_DOWN,KEY_LEFT,KEY_RIGHT,KEY_F1,KEY_F2,KEY_F3,
        KEY_NEGATIVE,KEY_ALPHA,KEY_PLUS,KEY_DIVISION,KEY_SUBTRACTION,KEY_1,KEY_0,KEY_ENTER,
        KEY_BACKSPACE,KEY_DOT,KEY_9,KEY_XY,KEY_SIN,KEY_XTPHIN,KEY_COS,KEY_VARS,KEY_COMMA};
    uint32_t r=8727;int total=0;
    for (int rep=0;rep<2048;++rep) {
        if (e.display) e.edit();
        r=1664525u*r+1013904223u;
        dispatchKey(&c,actions[(r>>8)%countOf(actions)],false);
        assert(e.dim>=2 && e.dim<=4 && e.degree>=2 && e.degree<=6 && e.field<e.count());
        if (e.editingExpr()) assert(e.cursor<=strlen(e.expression()));
        if (e.display) assert(e.out.n && e.pick<e.out.n && e.out.n<=6);
        assert(c.popup==POPUP_DESK && !c.editor.len);
        c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);
        uint8_t prior[sizeof(framebuffer)];
        memcpy(prior,framebuffer,sizeof(prior));
        memset(framebuffer,0x5a,sizeof(framebuffer));
        c.dirty_mask=CALC_DIRTY_FULL;renderScreen(&d,&c);
        assert(!memcmp(prior,framebuffer,sizeof(prior))); ++total;
    }
    printf("Solver: %d render pairs; identity, gap, underflow, DEG, drafts, copy, bounds, ON; desk %zu/%zu, Calc %zu\n",
           total,sizeof(Desk),sizeof(CalcVarList),sizeof(CalcState));
}
static void studyChanceEntry(UI_Display &d) {
    using namespace study;
    using namespace chance;
    CalcState c;
    keys(c,{KEY_SHIFT,KEY_F5,KEY_8,KEY_0,KEY_ENTER});
    auto &f=c.desk.stats;
    assert(c.popup==POPUP_DESK && c.desk.page==Probability && f.result);
    assert(c.desk.sheet.chart.value==.5);
    keys(c,{KEY_F2,KEY_F3,KEY_F4});
    assert(f.query==Query::Right && f.result && f.details && !strcmp(c.clipboard,"0.5"));
    keys(c,{KEY_F1,KEY_UP,KEY_0,KEY_F5});
    assert(!f.result && f.why==Status::Spread && !c.editor.len);
    keys(c,{KEY_1,KEY_ENTER,KEY_LEFT,KEY_F1,KEY_F1,KEY_F1,KEY_F1,KEY_5,KEY_F5});
    assert(f.result && f.law==Law::Binomial && f.query==Query::Left);
    assert(fabs(c.desk.sheet.chart.value-638./1024.)<1e-12);
    keys(c,{KEY_F2});
    assert(f.result && f.query==Query::Right && fabs(c.desk.sheet.chart.value-638./1024.)<1e-12);
    keys(c,{KEY_F6,KEY_F4,KEY_ON});
    assert(!f.result && !f.help);
    keys(c,{KEY_F2,KEY_F5});
    assert(!f.result && f.why==Status::Order && f.focus==3);
    keys(c,{KEY_6,KEY_F5});
    assert(f.result && fabs(c.desk.sheet.chart.value-462./1024.)<1e-12);
    keys(c,{KEY_F1,KEY_F2,KEY_F5});
    assert(f.result && f.query==Query::Inverse && c.desk.sheet.chart.value==8);
    keys(c,{KEY_F5});
    assert(!c.popup && !strcmp(c.editor.buf,"8"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_7,KEY_DOWN,KEY_2,KEY_F6,KEY_8,KEY_F1,KEY_F5,
             KEY_F6,KEY_F6,KEY_7});
    assert(c.desk.page==Solver && !strcmp(c.desk.sheet.poly[1],"2"));
    keys(c,{KEY_DOWN,KEY_5,KEY_F5});
    assert(c.desk.sheet.display && c.desk.sheet.out.x[0]==-1 && c.desk.sheet.out.im[0]==2);
    keys(c,{KEY_F1,KEY_F6,KEY_8,KEY_F5});
    assert(c.desk.stats.result && c.desk.stats.law==Law::Student);
    keys(c,{KEY_F1});
    c.desk.stats.calculate(c.desk.sheet.chart,[](){return true;});
    assert(c.desk.stats.why==Status::Interrupted && !c.desk.stats.result);
    static constexpr Keys_t actions[]={KEY_UP,KEY_DOWN,KEY_RIGHT,KEY_LEFT,KEY_F1,KEY_F2,
        KEY_F3,KEY_NEGATIVE,KEY_PLUS,KEY_7,KEY_1,KEY_0,KEY_ENTER,KEY_BACKSPACE,KEY_DOT,
        KEY_9,KEY_XY,KEY_5,KEY_F5,KEY_F4,KEY_2,KEY_4,KEY_3,KEY_8,KEY_6,KEY_F5};
    uint32_t r=91443;int runs=0;
    for (int i=0;i<2400;++i) {
        r=1664525u*r+1013904223u;
        auto k=actions[(r>>6)%countOf(actions)];
        if (c.desk.stats.result && (k==KEY_ENTER || k==KEY_F5)) k=KEY_F1;
        dispatchKey(&c,k,false);
        const Fields &now=c.desk.stats;
        assert(c.popup==POPUP_DESK && !c.editor.len && now.focus<now.fields());
        if (now.result) {
            ++runs;
            assert(now.why==Status::OK && std::isfinite(c.desk.sheet.chart.value));
        }
        c.dirty_mask=CALC_DIRTY_FULL;renderScreen(&d,&c);
        uint8_t prev[sizeof(framebuffer)];
        memcpy(prev,framebuffer,sizeof(prev));
        memset(framebuffer,0x5a,sizeof(framebuffer));c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);assert(!memcmp(prev,framebuffer,sizeof(prev)));
    }
    assert(runs>5);
    printf("Probability: 2400 render pairs (%d chart views), modal %zu of %zu B\n",
           runs,sizeof(Desk),sizeof(CalcVarList));
}

static void studyAlgebraEntry(UI_Display &d) {
    const int saves=grid_writes;
    CalcGrid before[2][9];memcpy(before,saved_grids,sizeof(before));
    memset(saved_grids,0,sizeof(saved_grids));
    CalcState c;c.deg_mode=true;
    keys(c,{KEY_2,KEY_PLUS,KEY_SHIFT,KEY_F5,KEY_LEFT,KEY_ENTER});
    assert(c.popup==POPUP_DESK && c.desk.page==study::Algebra);
    keys(c,{KEY_F3,KEY_F3,KEY_MULTIPLICATION,KEY_F5});
    assert(c.desk.sheet.cpx.visible && c.desk.sheet.cpx.z.x==11 && c.desk.sheet.cpx.z.y==-2);
    keys(c,{KEY_F4});
    assert(!strcmp(c.clipboard,"11-2*i"));
    keys(c,{KEY_F5});
    assert(!c.popup && !strcmp(c.editor.buf,"2+(11-2*i)"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_9,KEY_F3,KEY_2,KEY_DOWN,KEY_9,KEY_0,KEY_F5});
    assert(c.desk.sheet.cpx.visible && c.desk.sheet.cpx.z.x==0 && c.desk.sheet.cpx.z.y==2);
    keys(c,{KEY_F2,KEY_F5});
    assert(!c.popup && !strcmp(c.editor.buf,"90"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_9,KEY_0,KEY_DOWN,KEY_0,KEY_ENTER,KEY_F2,KEY_F5});
    assert(c.popup==POPUP_DESK && !c.editor.len && c.desk.sheet.cpx.why==plane::Why::NoArg);
    keys(c,{KEY_F1,KEY_DIVISION,KEY_DOWN,KEY_0,KEY_DOWN,KEY_0,KEY_F5});
    assert(!c.desk.sheet.cpx.visible && c.desk.sheet.cpx.why==plane::Why::Zero &&
           c.desk.sheet.cpx.focus==2);
    keys(c,{KEY_1,KEY_F5,KEY_F1});
    assert(c.popup==POPUP_DESK && c.desk.page==study::Algebra && !c.desk.sheet.cpx.visible);
    keys(c,{KEY_ON,KEY_ON,KEY_SHIFT,KEY_4});pollEngineResults(&c);
    keys(c,{KEY_MATH});
    assert(c.popup==POPUP_MATRIX && c.grid.ops.active);
    keys(c,{KEY_F5,KEY_F4});
    assert(c.grid.ops.active && !c.grid.editing && !c.eval_pending && !c.editor.len);
    // Dirty draft, visible discard, then a stale queued key, then a fresh
    // input after the operations panel has replaced the question.
    keys(c,{KEY_F3,KEY_9,KEY_F6});
    assert(c.grid.confirm==GRID_PROMPT_DELETE && c.grid.dirty);
    renderScreen(&d,&c);assert(c.grid.decisionGate & GRID_ARMED);
    keys(c,{KEY_F5,KEY_8});
    assert(c.grid.decisionGate==GRID_RETURNING && c.grid.data.slot==0);
    renderScreen(&d,&c);
    assert(!c.grid.decisionGate && c.grid.ops.active && grid_writes==saves);
    keys(c,{KEY_8});assert(c.grid.data.slot==7);
    keys(c,{KEY_1});
    keys(c,{KEY_F3,KEY_1,KEY_ENTER,KEY_2,KEY_ENTER,KEY_3,KEY_ENTER,KEY_4,KEY_F5});
    assert(c.grid.pending);pollEngineResults(&c);
    assert(c.grid.ops.active && !c.grid.editing && grid_writes==saves+1);
    keys(c,{KEY_UP,KEY_UP,KEY_UP,KEY_F1,KEY_F4});
    assert(c.popup==POPUP_MATRIX && c.grid.ops.second && !c.editor.len);
    keys(c,{KEY_1,KEY_F4});
    assert(!c.popup && !strcmp(c.editor.buf,"(M1*M1)"));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_4});pollEngineResults(&c);
    keys(c,{KEY_MATH,KEY_F3});pollEngineResults(&c);
    assert(c.grid.editing && !strcmp(c.grid.data.cells[0],"1"));
    keys(c,{KEY_F6,KEY_F6});
    assert(c.popup==POPUP_MATRIX && !c.grid.ops.active);
    keys(c,{KEY_ON,KEY_SHIFT,KEY_7});pollEngineResults(&c);
    keys(c,{KEY_MATH});
    assert(c.popup==POPUP_LIST && c.grid.ops.active);
    keys(c,{KEY_F1,KEY_7,KEY_F3,KEY_8,KEY_F5});pollEngineResults(&c);
    assert(c.grid.ops.active && c.grid.ops.second && c.grid.data.slot==6);
    keys(c,{KEY_F1,KEY_7,KEY_F4});
    assert(!c.popup && !strcmp(c.editor.buf,"dot(L7,L7)") && grid_writes==saves+2);
    grid_writes=saves;memcpy(saved_grids,before,sizeof(before));
    keys(c,{KEY_ON,KEY_SHIFT,KEY_F5,KEY_9});
    static constexpr Keys_t actions[]={KEY_UP,KEY_DOWN,KEY_RIGHT,KEY_LEFT,KEY_F1,KEY_F2,KEY_F3,KEY_F4,
        KEY_0,KEY_NEGATIVE,KEY_PLUS,KEY_7,KEY_1,KEY_0,KEY_ENTER,KEY_BACKSPACE,KEY_DOT,
        KEY_9,KEY_XY,KEY_5,KEY_F5,KEY_DIVISION,KEY_2,KEY_4,KEY_MULTIPLICATION,KEY_SUBTRACTION};
    uint32_t random=34565;int results=0;
    for (int i=0;i<1800;++i) {
        random=1664525u*random+1013904223u;
        auto k=actions[(random>>6)%study::countOf(actions)];
        auto &f=c.desk.sheet.cpx;
        if (f.visible && (k==KEY_ENTER || k==KEY_F5 || k==KEY_F4)) k=KEY_F1;
        dispatchKey(&c,k,false);
        assert(c.popup==POPUP_DESK && c.desk.page==study::Algebra && !c.editor.len);
        assert(f.focus<f.fields() && f.output<5);
        if (f.visible) {++results;assert(isfinite(f.z.x) && isfinite(f.z.y));}
        c.dirty_mask=CALC_DIRTY_FULL;renderScreen(&d,&c);
        uint8_t prev[sizeof(framebuffer)];memcpy(prev,framebuffer,sizeof(prev));
        memset(framebuffer,0x5a,sizeof(framebuffer));c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);assert(!memcmp(prev,framebuffer,sizeof(prev)));
    }
    assert(results>10);
    printf("Algebra: 1800 render pairs (%d results), modal %zu, grid %zu, CalcState %zu\n",
         results,sizeof(study::Desk),sizeof(GridEditor),sizeof(CalcState));
}

static void studyPathEntry(UI_Display &d) {
    using track::Page;
    const double pi=plane::pi;
    CalcState c;
    keys(c,{KEY_2,KEY_PLUS,KEY_SYMB,KEY_SYMB});
    assert(c.popup==POPUP_PATHS && !c.paths.from_plot);
    auto &s=c.paths;
    auto &w=s.nav.plot;
    auto draw=[&]() {
        c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);
        uint8_t prev[sizeof(framebuffer)];memcpy(prev,framebuffer,sizeof(prev));
        memset(framebuffer,0x5a,sizeof(framebuffer));c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);assert(!memcmp(prev,framebuffer,sizeof(prev)));
    };
    assert(!s.polar && !s.degrees && !s.show);
    keys(c,{KEY_F5,KEY_F2});
    assert(s.show && w.page==Page::Trace && w.hasPoint && w.path.complete);
    assert(fabs(w.point.x+1)<1.e-12 && fabs(w.point.y)<1.e-12);
    auto calls=w.stats.calls;
    for (int i=0;i<128;++i) {
        keys(c,{KEY_LEFT});draw();
        assert(w.index==127-i && w.hasPoint && w.stats.calls==calls);
    }
    keys(c,{KEY_F4,KEY_F5});
    assert(w.drawTangent && w.tangent.vertical() && !strcmp(c.clipboard,"[1,0]"));
    keys(c,{KEY_F6,KEY_F4});
    assert(w.page==Page::Info && w.totals.closed && fabs(w.totals.length-2*pi)<2.e-6);
    assert(fabs(w.totals.area-pi)<2.e-6);
    keys(c,{KEY_F4,KEY_ENTER});assert(fabs(strtod(c.clipboard,nullptr)-pi)<2.e-6);
    keys(c,{KEY_F6,KEY_F3,KEY_RIGHT,KEY_ENTER,KEY_SHIFT,KEY_DOWN});draw();
    assert(w.page==Page::Last && w.x0==70 && w.cy==74);
    const double unit=w.view.unit;
    keys(c,{KEY_ENTER});assert(w.page==Page::Chart && w.view.unit<unit);
    keys(c,{KEY_F5});assert(w.view.unit==unit);
    keys(c,{KEY_F1,KEY_F1,KEY_2,KEY_F2});
    assert(s.polar && s.replace && !strcmp(s.raw[2],"2"));
    keys(c,{KEY_F6,KEY_F5,KEY_F4});draw();
    assert(w.totals.closed && fabs(w.totals.area-4*pi)<2.e-5);
    keys(c,{KEY_F1,KEY_F2,KEY_F5,KEY_F5});
    assert(!s.replace && s.id[1]==1 && s.show);
    keys(c,{KEY_F1,KEY_F3,KEY_F5});
    assert(!s.show && s.notice==study::PathPanel::Notice::Formula && !s.field);
    keys(c,{KEY_XTPHIN,KEY_F5});
    assert(s.show && !strcmp(s.raw[2],"t"));
    keys(c,{KEY_F1,KEY_SHIFT,KEY_F1,KEY_SHIFT,KEY_F3});
    assert(!s.show && !s.polar && !strcmp(s.raw[0],"2+"));
    keys(c,{KEY_F5});assert(s.notice==study::PathPanel::Notice::Formula && s.field==0);
    keys(c,{KEY_RIGHT,KEY_XTPHIN,KEY_F5});
    assert(!strcmp(s.raw[0],"2+t") && s.show);
    keys(c,{KEY_APPS});assert(!c.popup && !strcmp(c.editor.buf,"2+"));
    // Verify 2D PLOT direct 3-mode ring: Func -> Param Chart -> Polar Chart -> Func Plot
    c.deg_mode=true;
    keys(c,{KEY_SYMB,KEY_SYMB});
    assert(c.popup==POPUP_PATHS);
    auto &u=c.paths;
    assert(!u.polar && u.degrees && !u.from_plot);
    keys(c,{KEY_F1,KEY_1,KEY_F5,KEY_F2,KEY_UP,KEY_UP,KEY_F5});
    assert(!strcmp(c.clipboard,"[0,1]") && u.nav.plot.parameter()==90.);
    keys(c,{KEY_F1,KEY_UP,KEY_9,KEY_9,KEY_9,KEY_9,KEY_9,KEY_9,KEY_F5});
    assert(!u.show && u.field==2 && u.notice==study::PathPanel::Notice::TurnLimit);
    keys(c,{KEY_3,KEY_6,KEY_0});
    study::PathPanel::Source cancelled{u,nullptr,[](){return true;}};
    u.plot(cancelled);
    assert(!u.show && u.nav.status==track::Status::Stopped);
    unsigned tangent=0,boxes=0;
    uint32_t random=27183;
    for (int mode=0;mode<2;++mode) for (int preset=0;preset<4;++preset) {
        u.polar=mode;u.id[mode]=uint8_t(preset);u.load();
        keys(c,{KEY_F5});
        assert(u.show && u.nav.plot.stats.segments);
        if (!mode && preset==3) {
            keys(c,{KEY_F4});
            assert(u.nav.plot.page==Page::Info && fabs(u.nav.plot.totals.length-6)<1.e-6);
            keys(c,{KEY_F6});
        }
        static constexpr Keys_t actions[]={KEY_UP,KEY_DOWN,KEY_LEFT,KEY_RIGHT,KEY_F2,KEY_F3,
            KEY_F4,KEY_F5,KEY_PLUS,KEY_SUBTRACTION,KEY_ENTER,KEY_F6,KEY_SHIFT};
        for (int i=0;i<72;++i) {
            random=1664525u*random+1013904223u;
            auto k=actions[(random>>6)%study::countOf(actions)];
            dispatchKey(&c,k,false);
            if (!u.show) keys(c,{KEY_F5});
            draw();
            assert(c.popup==POPUP_PATHS && u.show && u.nav.plot.ready && !strcmp(c.editor.buf,"2+"));
            tangent+=u.nav.plot.drawTangent;boxes+=u.nav.plot.picking();
        }
        keys(c,{KEY_F1});assert(!u.show);
    }
    assert(tangent && boxes);
    keys(c,{KEY_F6});assert(!c.popup && c.mode==MODE_SYMB);
    // Also verify F1 ring from Polar -> Func SYMB and PLOT direct ring Func -> Param -> Polar -> Func
    keys(c,{KEY_SYMB});assert(c.popup==POPUP_PATHS && !c.paths.polar);
    keys(c,{KEY_F1});assert(c.popup==POPUP_PATHS && c.paths.polar);
    keys(c,{KEY_F1});assert(!c.popup && c.mode==MODE_SYMB);
    c.mode=MODE_PLOT;c.popup=POPUP_NONE;
    keys(c,{KEY_PLOT});assert(c.popup==POPUP_PATHS && !c.paths.polar && c.paths.show && c.paths.from_plot);
    keys(c,{KEY_PLOT});assert(c.popup==POPUP_PATHS && c.paths.polar && c.paths.show);
    keys(c,{KEY_PLOT});assert(!c.popup && c.mode==MODE_PLOT);
    printf("Curves: 704 render pairs, %u tangent, %u box, %zu modal bytes of %zu\n",
           tangent,boxes,sizeof(study::PathPanel),sizeof(CalcVarList));
}


static void guideEntry(UI_Display &d) {
    CalcState c;
    auto raw=[&](const char *text,int cursor=-1) {
        if (c.popup) closePopup(&c);
        editorSetText(&c.editor,text,CALC_ED_VIS_CHARS);
        if (cursor>=0) editorMoveCursor(&c.editor,cursor-c.editor.len,CALC_ED_VIS_CHARS);
        c.shift=c.alpha=0;c.hist_focus=-1;c.dirty_mask=CALC_DIRTY_FULL;
    };
    auto popup=[&]() {
        keys(c,{KEY_SHIFT,KEY_F6});
        assert(c.popup==POPUP_GUIDE && !c.shift);
    };
    auto pair=[&]() {
        renderScreen(&d,&c);
        uint8_t prior[sizeof(framebuffer)];memcpy(prior,framebuffer,sizeof(prior));
        memset(framebuffer,0x5a,sizeof(framebuffer));c.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&c);
        assert(!memcmp(prior,framebuffer,sizeof(prior)));
    };
    raw("2+sol");
    assert(!c.guide_mode);
    popup();pair();
    keys(c,{KEY_F4,KEY_1});
    assert(!c.popup && !strcmp(c.editor.buf,"2+solve(,x)") && c.editor.cursor==8);
    assert(c.editor.generated.has(10));pair();
    assert(c.guide_mode==1 && c.guide_hint);
    keys(c,{KEY_BACKSPACE});pair();
    assert(!strcmp(c.editor.buf,"2+sol"));
    raw("si (x)",2);popup();keys(c,{KEY_2});pair();
    assert(!strcmp(c.editor.buf,"sin (x)") && c.editor.cursor==5 && !c.editor.generated.count);
    raw("factor(x)",6);popup();keys(c,{KEY_SHIFT,KEY_F5});pair();
    assert(c.popup==POPUP_GUIDE && c.editor.cursor==6 && !strcmp(c.editor.buf,"factor(x)"));
    keys(c,{KEY_F5});pair();
    assert(c.editor.cursor==7 && !strcmp(c.editor.buf,"factor(x)"));
    raw("int(sin(x),x,0,1)",13);popup();keys(c,{KEY_F2});pair();
    assert(!c.popup && c.editor.cursor==16 && c.guide_hint);
    char tag[16];assert(guide::caption(c.guide_hint,tag,15) && !strcmp(tag,"int: hi?"));
    popup();keys(c,{KEY_F1});pair();
    assert(!c.popup && c.editor.cursor==14);
    popup();keys(c,{KEY_F4,KEY_F6});pair();assert(!c.guide_mode);
    raw("2+\"sol\"+x",6);popup();keys(c,{KEY_F4,KEY_1,KEY_F5});pair();
    assert(c.popup==POPUP_GUIDE && !strcmp(c.editor.buf,"2+\"sol\"+x"));
    raw("sol:=9",3);popup();keys(c,{KEY_ENTER});pair();
    assert(c.popup==POPUP_GUIDE && !strcmp(c.editor.buf,"sol:=9"));
    raw("a_b");popup();
    c.guide_names=true;new (&c.vars_list) CalcVarList{};
    auto &v=c.vars_list;v.count=4;
    strcpy(v.items[0].name,"a_beta");v.items[0].truncated_name=1;
    strcpy(v.items[1].name,"a_b");strcpy(v.items[2].name,"a_x");
    strcpy(v.items[3].name,"a_best");v.items[3].session_only=1;
    pair();assert(GuideList(&c).n==1);
    keys(c,{KEY_F5});assert(!c.popup && !strcmp(c.editor.buf,"a_best"));pair();
    char full[CALC_EXPR_MAX];
    memset(full,'1',sizeof(full)-1);strcpy(full+sizeof(full)-5,"+sol");
    raw(full);popup();keys(c,{KEY_ENTER});pair();
    assert(c.popup==POPUP_GUIDE && !strcmp(c.editor.buf,full) && !c.editor.generated.count);
    unsigned options=0;
    for (unsigned i=0;i<guide::count;++i) {
        const auto &e=guide::catalog[i];
        for (int n=1;n<=int(strlen(e.name));++n) {
            char base[32],expect[64];
            snprintf(base,sizeof(base),"3+%.*s",n,e.name);
            raw(base);popup();pair();
            GuideList g(&c);
            const unsigned k=i-g.span.scan.first;
            assert(unsigned(g.n)>k);
            const auto *cat=strcmp(e.name,"log") ? calcCatalogGet(g.id(k)) : nullptr;
            const char *tmpl=cat ? cat->tmpl : "log()";
            const int back=cat ? cat->cursor_back : 1;
            snprintf(expect,sizeof(expect),"3+%s",tmpl);
            c.popup_sel=k;keys(c,{KEY_ENTER});
            assert(!c.popup && !strcmp(c.editor.buf,expect) &&
                   c.editor.cursor==c.editor.len-back &&
                   c.editor.generated.has(c.editor.len-1));
            pair();++options;
            raw(base);popup();c.popup_sel=k;
            keys(c,{KEY_SHIFT,KEY_F5});
            assert(!c.popup && !strncmp(c.editor.buf,"3+",2) && !strcmp(c.editor.buf+2,e.example));
            assert(!c.editor.generated.count && c.editor.cursor==c.editor.len);pair();
        }
    }
    raw("solve((x+3)^2-4,x)",6);pair();
    for (int i=0;i<20;++i) {keys(c,{KEY_RIGHT});pair();}
    for (int i=0;i<20;++i) {keys(c,{KEY_LEFT});pair();}
    printf("Input guide: %u literal prefixes, retained suffixes, 40 cursor repaints, %zu B CalcState\n",
        options,sizeof(CalcState));
}


static void regionEntry(UI_Display &d) {
    integral_fixture=true;
    CalcState s;
    s.mode=MODE_PLOT;s.trace_px=128;s.trace_exact_x=.25;
    for(int i=0;i<4;++i) {
        auto &p=s.plot_data[i];
        s.plot_enabled[i]=true;
        strcpy(s.plot_expr[i],"x");
        p.x_min=s.plot_x_min;p.x_max=s.plot_x_max;
        p.valid=p.used_fast_rpn=true;p.count=PLOT_W;
        for(int x=0;x<256;++x)p.samples.y[x]=(x%31)?float(sin(x*.04+i)*4.):NAN;
    }
    s.dirty_mask=CALC_DIRTY_FULL;
    renderScreen(&d,&s);
    uint8_t base[sizeof(framebuffer)],part[sizeof(framebuffer)];
    memcpy(base,framebuffer,sizeof(base));
    unsigned moves=0;
    int full=0,changed=0;
    auto verify=[&](){
        area=0;renderScreen(&d,&s);
        changed+=area;
        memcpy(part,framebuffer,sizeof(part));
        s.dirty_mask=CALC_DIRTY_FULL;area=0;
        renderScreen(&d,&s);
        full+=area;
        assert(!memcmp(part,framebuffer,sizeof(part)));
        ++moves;
    };
    auto k=[&](Keys_t key){keys(s,{key});verify();};
    for(auto enter:{KEY_7,KEY_8}) {
        k(enter);assert(s.popup==POPUP_REGION);
        const auto &r=s.region;
        if(enter==KEY_8) {
            assert(r.available==15 && r.level[0][0]==plotregion::Missing);
            assert(r.level[3][255]!=plotregion::Missing);
        }
        assert(r.now.l==64 && r.now.r==191);
        k(KEY_SHIFT);k(KEY_RIGHT);
        assert(r.now.l==65 && !s.shift);
        for(int i=0;i<38;++i)k(KEY_RIGHT);
        assert(r.now.l<=187);k(KEY_F1);k(KEY_F3);
        for(int i=0;i<22;++i)k(KEY_UP);
        for(int i=0;i<23;++i)k(KEY_DOWN);
        k(KEY_F2);
        for(int i=0;i<68;++i){
            dispatchKey(&s,i<34?KEY_LEFT:KEY_RIGHT,true);
            if(i%3==0)dispatchKey(&s,KEY_UP,true);
            verify();
        }
        for(int j=0;j<4;++j) {
            k(KEY_F4);k(KEY_F3);k(KEY_RIGHT);
            k(j==0?KEY_1:j==1?KEY_2:j==2?KEY_3:KEY_4);
        }
        k(KEY_ON);assert(!s.popup && s.mode==MODE_PLOT && s.trace_exact_x==.25);
        assert(!memcmp(base,framebuffer,sizeof(base)));
    }
    assert(changed<full);
    k(KEY_8);k(KEY_F1);k(KEY_LEFT);
    double a=plotPixelToX(&s,64),b=plotPixelToX(&s,187);
    k(KEY_ENTER);
    assert(s.popup==POPUP_INTEGRAL && !s.follow_root && !integral_fixture_pending);
    assert(strtod(s.form_buf[0],nullptr)==a && strtod(s.form_buf[1],nullptr)==b);
    k(KEY_ON);
    assert(!s.popup && !memcmp(base,framebuffer,sizeof(base)));
    k(KEY_7);
    const double x=plotPixelToX(&s,191),y=regionY(&s,24),bottom=regionY(&s,73);
    k(KEY_ENTER);
    assert(!s.popup && s.plot_x_min==a && s.plot_x_max==x && s.plot_y_min==bottom && s.plot_y_max==y);
    assert(s.plot_y_fitted && !s.plot_autofit_pending && !isfinite(s.trace_exact_x));
    CalcState tiny;
    tiny.mode=MODE_PLOT;tiny.plot_x_min=1e15;tiny.plot_x_max=1e15+40;
    tiny.plot_y_min=-1;tiny.plot_y_max=1;
    keys(tiny,{KEY_7,KEY_ENTER});
    assert(tiny.popup==POPUP_REGION && tiny.region.message && tiny.plot_x_min==1e15 && tiny.plot_x_max==1e15+40);
    keys(tiny,{KEY_ON,KEY_8});
    assert(!tiny.popup && tiny.toast_until_ms);
    tiny.plot_pending=true;keys(tiny,{KEY_7});assert(!tiny.popup);
    integral_fixture=false;
    printf("Box and Shade: %u paired frames, LCD %d -> %d pixels, same samples and bounds\n",moves,full,changed);
}

// Phase 3: independent scalar model of every physical key cell, including
// the rule, separator adjacent to a selected cell, outer nibbles and last row.
static void chrome(UI_Display &d) {
    const char *const keys6[]={"A","Beta","Open","<Group","Insert","Cancel"};
    const char *const empty[]={"","","","","",""};
    const char *const gaps[]={"A",nullptr,"Open","","Insert","Cancel"};
    int n=0;
    for (int active=-1;active<6;++active) for (bool shift:{false,true})
        for (bool first:{false,true}) for (auto labels:{keys6,empty,gaps}) for (int press=-1;press<6;++press) {
            memset(framebuffer,0x77,sizeof(framebuffer));
            area=frames=0;
            UI_SoftBar::paint(&d,labels,active,shift,first,press);
            const int width=first ? UI_SoftBar::left(1) : 256;
            assert(frames==1 && area==15*width);
            for (int y=0;y<127;++y) for (int x=0;x<256;++x) {
                int expected=7;
                if (y>=112 && x<width) {
                    int i=0;
                    while (x>=UI_SoftBar::left(i+1)) ++i;
                    const bool has=labels[i] && *labels[i];
                    const bool on=i==press && has;
                    const int l=UI_SoftBar::left(i),r=UI_SoftBar::left(i+1)-1;
                    expected=on ? 1 : y==112 ? (shift ? 1 : 10) : 14;
                    if (!on && i>0 && i-1!=press && has && labels[i-1] && *labels[i-1] &&
                        x==l && y>=115 && y<=124) expected=10;
                    const int start=(l+r+1-20)/2;
                    if (i==active && has && y<=113 && x>=start && x<start+20) expected=on ? 15 : 1;
                    int w=has ? int(strlen(labels[i]))*6 : 0;
                    int dx=x-(l+r+1-w)/2;
                    if (dx>=0 && dx<w && y>=113 && y<125 &&
                         (orp_Ascii_6x12[12*(labels[i][dx/6]-32)+y-113]&(128>>(dx%6))))
                        expected=on ? 15 : 1;
                }
                assert(d.pixelAt(x,y)==expected*17);
                ++n;
            }
        }
    // A 20-character bottom caption cannot show two huge exponents.
    // It must never drop the sign, the exponent or half of one endpoint.
    char line[44];
    plotBounds(line,'x',-6.5,6.5);
    assert(!strcmp(line,"x:[-6.5,6.5]"));
    plotBounds(line,'x',-1.234e-200,1.234e-200);
    assert(!strcmp(line,"x span:2.468e-200"));
    plotBounds(line,'x',1e12,1e12+2);
    assert(!strcmp(line,"x span:2"));
    for (int e=-305;e<=305;e+=5) {
        const double a=1.2345678*pow(10.,e);
        for (double b:{-a,a*(1-1e-10),0.}) {
            plotBounds(line,'x',b,a);
            assert(strlen(line)<=20 && !strstr(line,"..."));
            plotBounds(line,'y',b,a,true);
            assert(strlen(line)<=41 && !strstr(line,"..."));
        }
    }
    // The sheet has no paint outside the inside stroke or below its title.
    for (int y : {15,16,17,26,39}) for (int bottom : {95,109,110,111}) {
        constexpr int x=10, w=236;
        const int h=bottom-y;
        memset(framebuffer,0x77,sizeof framebuffer);
        UI_Chrome::sheet(&d,x,y,w,h);
        uint8_t actual[sizeof framebuffer];
        memcpy(actual,framebuffer,sizeof actual);
        memset(framebuffer,0x77,sizeof framebuffer);
        d.draw_rect(x,y,w,h,17,255);
        d.draw_hline(x+1,x+w-2,y+13,204);
        assert(!memcmp(actual,framebuffer,sizeof actual));
    }
    printf("Chrome: %d scalar pixels, 369 paired X/Y labels\n",n);
}

static void phase3Navigation(UI_Display &d) {
    CalcState s;
    keys(s,{KEY_SHIFT,KEY_HOME,KEY_SHIFT,KEY_DOWN});
    assert(s.popup==POPUP_MODES && s.popup_sel==MODE_PRETTY && !s.shift);
    for (const auto &group : {std::pair{KEY_F1,0},std::pair{KEY_F2,1},std::pair{KEY_F3,2}}) {
        keys(s,{group.first,KEY_SHIFT,KEY_UP});
        assert(s.popup_sel==kModeGroupStart[group.second] && !s.shift);
        keys(s,{KEY_SHIFT,KEY_DOWN});
        assert(s.popup_sel==kModeGroupStart[group.second+1]-1 && !s.shift);
    }
    keys(s,{KEY_F1});
    assert(s.popup_sel==MODE_ANGLE && !s.shift);
    keys(s,{KEY_F6,KEY_F1,KEY_RIGHT,KEY_SHIFT,KEY_DOWN});
    assert(s.popup==POPUP_CAS && s.popup_sel==CAS_TEMPLATE_COUNT-1 && !s.shift);
    keys(s,{KEY_SHIFT,KEY_UP});
    assert(s.popup_sel==1 && !s.shift);
    keys(s,{KEY_F6,KEY_F5,KEY_SHIFT,KEY_DOWN});
    assert(s.popup==POPUP_MENU && s.popup_sel==MENU_ITEM_COUNT-1);
    keys(s,{KEY_F5});
    assert(s.popup==POPUP_CONFIRM && !s.reset_pending && !s.var_gate);
    renderScreen(&d,&s);
    assert(s.var_gate==GRID_ARMED);
    keys(s,{KEY_F6});
    renderScreen(&d,&s);
    keys(s,{KEY_F1,KEY_SHIFT,KEY_F5});
    assert(s.popup==POPUP_MENU);
    keys(s,{KEY_F5});
    assert(s.popup==POPUP_CATALOG);
    keys(s,{KEY_F6});
    s.popup=POPUP_VARS;s.vars_list.count=7;s.popup_sel=s.vars_scroll=0;
    strcpy(s.vars_list.items[5].name,"alpha");
    keys(s,{KEY_RIGHT});
    assert(s.popup_sel==5 && s.vars_scroll==1);
    keys(s,{KEY_LEFT});
    assert(!s.popup_sel && !s.vars_scroll);
    keys(s,{KEY_SHIFT,KEY_DOWN});
    assert(s.popup_sel==5 && s.vars_scroll==1 && !s.shift);
    keys(s,{KEY_F4,KEY_ENTER,KEY_F5});
    assert(s.popup==POPUP_PURGE && !s.purge_pending && !s.var_gate);
    renderScreen(&d,&s);
    assert(s.var_gate==GRID_ARMED);
    keys(s,{KEY_ON,KEY_ENTER});
    assert(s.popup==POPUP_VARS && s.popup_sel==5 && !s.purge_pending);
    renderScreen(&d,&s);
    keys(s,{KEY_F5});
    assert(!s.popup && !strcmp(s.editor.buf,"alpha"));
    s.popup=POPUP_VARS;s.popup_sel=5;s.vars_list.items[5].truncated_name=1;
    keys(s,{KEY_F5});
    assert(!s.popup && !strcmp(s.editor.buf,"alpha") && s.toast_until_ms);
    keys(s,{KEY_SHIFT,KEY_F5});
    renderScreen(&d,&s);
    int visits=0;
    for (int j=0;j<9;++j) for (auto k:{KEY_RIGHT,KEY_LEFT,KEY_UP,KEY_DOWN,KEY_F2}) {
        const int from=s.desk.sel;
        keys(s,{KEY_DOWN,KEY_UP,k});
        area=frames=0;
        renderScreen(&d,&s);
        // Datum cells start on a controller column boundary, with no horizontal padding.
        assert(s.desk.sel!=from && frames==3 && area==2*76*24+256*13);
        uint8_t expected[sizeof(framebuffer)];
        memcpy(expected,framebuffer,sizeof(expected));
        s.dirty_mask=CALC_DIRTY_FULL;
        renderScreen(&d,&s);
        assert(!memcmp(framebuffer,expected,sizeof(expected)));
        ++visits;
    }
    printf("Phase 3: %d Lab FIFO batches; 6976 pixels each, exactly match full repaint\n",visits);
}

int main() {
    setvbuf(stdout,nullptr,_IOLBF,0);
    UI_Display d(256,127,flush);
    chrome(d);
    // An independent scalar readback of the opaque two-bit art format,
    // all four codes, rightmost 4 pixels and bottom 2 scanlines.
    memset(framebuffer,0x77,sizeof framebuffer);
    const uint8_t stamp[]={0x1b,0xe4};
    frames=area=0;
    d.stamp2(252,125,4,2,stamp,238,17,85);
    const uint8_t shades[]={238,17,85,238};
    for(int r=0;r<2;++r) for(int c=0;c<4;++c)
        assert(d.pixelAt(252+c,125+r)==shades[(stamp[r]>>(6-2*c))&3]);
    assert(d.pixelAt(251,126)==119 && d.pixelAt(255,124)==119);
    assert(frames==1 && area==8);
    d.setClip(253,125,255,126);
    d.stamp2(252,125,4,2,stamp,255,0,0);
    assert(frames==1 && d.pixelAt(253,125)==17);
    d.resetClip();
    phase3Navigation(d);
    (void)refineRpnPlotEdges;
    templatesAndModes(d);
    atomicConstants();
    navigation(d);
    limits();
    drafts(d);
    draftsAndSlots(d);
    autoFit(d);
    adoption();
    trace(d);
    plotProjection(d);
    traceAnchors();
    traceSelection(d);
    integralForm(d);
    listEditing(d);
    historyBrowse(d);
    columnPairs(d);
    measuredTrace();
    packedPixels(d);
    textRuns(d);
    mathBands(d);
    mathMasks(d);
    mathBounds(d);
    bracketCompletion();
    pairEditing();
    localPairsAndArguments(d);
    editFrames(d);
    naturalEditFrames(d);
    menuMoves(d);
    stableCard(d);
    resultView(d);
    formulaView(d);
    traceTable(d);
    tablePrecision(d);
    statsMoves(d);
    residualMoves(d);
    terminal(d);
    surfaceRaster(d);
    surfaces(d);
    studyEntry(d);
    studyEquationEntry(d);
    studyChanceEntry(d);
    studyAlgebraEntry(d);
    studyPathEntry(d);
    guideEntry(d);
    regionEntry(d);
    viewportPreviews();
    orbitPreviews(d);
    compactReadouts(d);
    pythonScratch();
    surfaceInput(d);
    surfaceSections(d);
    calcPrettyReleaseCache();
    puts("UI OK");
}
