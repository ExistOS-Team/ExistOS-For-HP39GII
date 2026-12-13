#include <cassert>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <string>

enum { UI_COL_INK = 0 };
struct UI_Display {
    bool clipped = false;
    unsigned trace = 0;
    std::string chars;
    void setClip(int, int, int, int) { assert(!clipped); clipped = true; }
    void resetClip() { assert(clipped); clipped = false; }
    void record(int tag, int x, int y, int color) {
        assert(clipped);
        trace = (((trace * 31 + tag) * 31 + x) * 31 + y) * 31 + color;
    }
    void draw_point(unsigned x, unsigned y, int c) { record(1, x, y, c); }
    void draw_hline(int x, int x2, int y, int c) { record(2, x, y, c); record(2, x2, y, c); }
    void draw_vline(int x, int y, int y2, int c) { record(3, x, y, c); record(3, x, y2, c); }
    void draw_line(unsigned x, unsigned y, unsigned a, unsigned b, int c) {
        record(4, x, y, c); record(4, a, b, c);
    }
    void draw_rect(int x, int y, int, int, int, int c) { record(5, x, y, c); }
    void draw_math_glyph(int x, int y, const uint8_t *rows, int w, int h, uint8_t c) {
        assert((w==6 || w==7) && (h==8 || h==10));
        for (int r=0;r<h;++r) {
            assert(!(rows[r] & (255U>>w)));
            for (int i=0;i<w;++i) if (rows[r]&(128U>>i)) draw_point(x+i,y+r,c);
        }
    }
    void draw_char_ascii(int x, int y, char ch, int size, int c, int) {
        record(size, x, y, c);
        chars += ch;
    }
    int measure_text_px(const char *s, int) { return 6 * strlen(s); }
    void draw_text_raw(int x, int y, int, int c, int, const char *s) {
        record(6, x, y, c); chars += s;
    }
    void draw_text_clipped(int, int, int, int, int, int, const char *) { assert(false); }
};
#include <stdlib.h>
static bool deny_arena = false;
static void *arena_alloc(size_t n) { return deny_arena ? nullptr : malloc(n); }
#define malloc arena_alloc
#include "../../System/applications/user/calc/CalcPretty.cpp"
#undef malloc

static UI_Display render(const char *s, bool small, int pan, bool valid = true) {
    UI_Display d;
    CalcPrettyBounds b;
    calcPrettyRenderEx(&d, s, 2, 4, 20, 12, pan, pan, PRETTY_ALIGN_CENTER, small, 3, &b);
    assert(!d.clipped && d.trace && b.ok == valid);
    CalcPrettyBounds m;
    assert(calcPrettyMeasure(s, small, &m) == valid);
    if (valid) assert(b.width == m.width && b.height == m.height && b.baseline == m.baseline);
    return d;
}

static std::string list(int n) {
    std::string s = "[x";
    while (--n) s += ",x";
    return s + "]";
}

static void glyphRows() {
    const char *spellings[] = {"oo","infinity","inf","∞"};
    for (auto expr:spellings) {
        assert(calcPrettyHasRichMath(expr));
        for (bool small:{false,true}) {
            CalcPrettyBounds b;
            assert(calcPrettyMeasure(expr,small,&b) && b.width==7);
        }
    }
    assert(!calcPrettyHasRichMath("info") && !calcPrettyHasRichMath("infinite"));
    // Prove there are no set bits outside the measured horizontal advance,
    // and each eight-row window keeps all ink except beta's compact redraw.
    static_assert(sizeof(kSymGlyphs)/sizeof(*kSymGlyphs)==SYM_COUNT,"glyph table");
    for (int i=0;i<SYM_COUNT;++i) {
        const auto &g=kSymGlyphs[i];
        const int w=symbolWidth(i);
        assert(w==(i==SYM_INF ? 7 : 6) && g[0]==0);
        for (uint8_t v:g) assert(!(v & (255U>>w)));
        if (g[1] && i!=SYM_BETA) assert(!g[9]);
        for (bool small:{false,true}) {
            UI_Display display;
            display.setClip(0,0,w-1,small?7:11);
            s_scratch_ctx->drawSymGlyph(&display,0,small?6:9,i,small,0);
            assert(display.trace);
            display.resetClip();
        }
    }
    assert(kSmallBeta[0] && kSmallBeta[7] && kSymGlyphs[SYM_MU][9]);
    puts("PASS math glyphs: 20 masks at both sizes, all infinity spellings and side bearings");
}

int main() {
    glyphRows();
    CalcPrettyBounds b;
    const char *formula = "sqrt(x^2+1)+sum(a/k,k=1..n)";
    char *copy = new char[strlen(formula) + 1];
    assert(calcPrettyMeasure(strcpy(copy, formula), false, &b));
    delete[] copy;
    PrettyCtx &ctx = *s_scratch_ctx;
    assert(ctx.cached_root >= 0 && !strcmp(ctx.src, formula));
    // Sentinels detect a reparse (depth reset) or repeat measurement (width reset).
    ctx.depth = 1;
    int width = ++ctx.nodes[ctx.cached_root].w;
    assert(calcPrettyMeasure(formula, false, &b) && b.width == width);
    UI_Display first = render(formula, false, 0);
    assert(first.trace != render(formula, false, 7).trace);
    assert(ctx.nodes[ctx.cached_root].w == width && ctx.depth == 1);
    assert(calcPrettyMeasure(formula, true, &b) && b.width != width);
    assert(calcPrettyMeasure(formula, false, &b) && b.width == width - 1 && ctx.depth == 1);

    char buf[] = "x/2";
    assert(render(buf, false, 0).chars == "x2");
    buf[0] = 'y';
    assert(render(buf, false, 0).chars == "y2");
    buf[1] = '+';
    assert(render(buf, false, 0).chars == "y+2");
    buf[2] = 0;
    assert(render(buf, false, 0, false).chars == "y+");
    assert(ctx.cached_root < 0 && ctx.src == nullptr);
    assert(!calcPrettyMeasure(nullptr, false, &b) && !b.ok && b.width == 0);

    // Nested UI work uses an independent arena, even when asked to release.
    bool owned;
    assert(acquirePrettyCtx(&owned) == &ctx && !owned);
    assert(ctx.layout("a+b", false) >= 0);
    calcPrettyReleaseCache();
    assert(calcPrettyMeasure("c/d", true, nullptr) && !strcmp(ctx.src, "a+b"));
    releasePrettyCtx(&ctx, owned);

    for (const char *s : {"matrix[[1,2],[3,4],[5,6]]", "list[[1,2],[3]]",
                          "[[1,2,3,4,5,6,7,8,9],[1,2,3,4,5,6,7,8,9]]", "[[a,b],[c]]",
                          "set[alpha,pi]", "int(\"10\",2)", "int(x^2,x,0,1)",
                          "f'(x)", "logb(x,2)", "diff(x^3,x,2)", "polar_complex(2,pi/4)"}) {
        render(s, false, 0);
        UI_Display cached = render(s, true, 3);
        calcPrettyReleaseCache();
        UI_Display cold = render(s, true, 3);
        assert(cached.trace == cold.trace && cached.chars == cold.chars);
    }

    assert(render(list(191).c_str(), false, 1).chars.size() == 381);
    assert(s_scratch_ctx->cached_root < 0 && s_scratch_ctx->src == nullptr);
    render(list(192).c_str(), false, 1, false);
    render((std::string(64, '-') + "x").c_str(), false, 0, false);
    render(("x" + std::string(16, '!')).c_str(), false, 0, false);
    render(std::string(4097, 'x').c_str(), false, 0, false);
    render("\xe2\x88", false, 0, false);
    assert(calcPrettyHasRichMath("mu"));
    assert(!calcPrettyHasRichMath("my_list[0]"));
    assert(!calcPrettyHasRichMath("floor(3.5)"));
    assert(!calcPrettyHasRichMath("bool(x)"));
    assert(calcPrettyHasRichMath("polar_complex(2,pi/4)"));
    render("diff(f(x),x,n+1)", false, 0);
    render("diff(f(x),x,1/2)", false, 0);
    render(("x" + std::string(13, '!')).c_str(), false, 0, false);
    render("sqrt(x)", false, 0);
    calcPrettyReleaseCache();
    calcPrettyReleaseCache();
    assert(!s_scratch_ctx);

    // Even if the AST cannot be allocated, plain output has real dimensions
    // and can be panned. Do not switch to an unscrollable ellipsis.
    deny_arena = true;
    const std::string digits(210,'7');
    UI_Display plain;
    calcPrettyRenderEx(&plain,digits.c_str(),0,0,236,54,0,0,
                       PRETTY_ALIGN_CENTER,false,4,&b);
    assert(!plain.clipped && !b.ok && b.width==1260 && b.height==12);
    UI_Display end;
    calcPrettyRenderEx(&end,digits.c_str(),0,0,236,54,1032,0,
                       PRETTY_ALIGN_CENTER,false,4,&b);
    assert(!end.clipped && end.trace!=plain.trace && !s_scratch_ctx);
    deny_arena = false;

    // Shared baseline is the union, not just max(height). For each pair,
    // measure both cells independently, then check both matrix rows.
    int pairs=0;
    const char *terms[]={"1","x^2","1/2","(1/2)/3","1/(2/3)",
                        "x^(y^2)","surd(x,3)","logb(a,1/3)","1/(b^2)"};
    for (const char *left:terms) for (const char *right:terms) {
        CalcPrettyBounds l,r;
        assert(calcPrettyMeasure(left,true,&l) && calcPrettyMeasure(right,true,&r));
        int rh=std::max(l.baseline,r.baseline)+
               std::max(l.height-l.baseline,r.height-r.baseline);
        const std::string row=std::string("[")+left+","+right+"]";
        const auto matrix="["+row+","+row+"]";
        for (bool small:{true,false}) {
            assert(calcPrettyMeasure(matrix.c_str(),small,&b));
            assert(b.height==rh*2+3+4);
            auto &arena=*s_scratch_ctx;
            const PrettyNode &m=arena.nodes[arena.cached_root];
            assert(m.kind==NK_MATRIX);
            for (int i=m.a; i>=0; i=arena.nodes[i].next) {
                assert(arena.nodes[i].h==rh);
                assert(arena.nodes[i].base==std::max(l.baseline,r.baseline));
            }
            ++pairs;
        }
    }
    assert(calcPrettyMeasure("surd(x,3)",true,&b) && b.height>=8+6);
    assert(calcPrettyMeasure("logb(x,1/3)",true,&b));
    auto &arena=*s_scratch_ctx;
    const auto &call=arena.nodes[arena.cached_root];
    assert(call.kind==NK_CALL);
    const auto &subscript=arena.nodes[call.a];
    assert(subscript.kind==NK_SUB &&
           subscript.base+2>=arena.nodes[subscript.b].base);
    printf("PASS %d mixed-baseline matrix pairs, root, subscript and low memory\n",pairs);
    calcPrettyReleaseCache();
}
