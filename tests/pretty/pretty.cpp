#include <cassert>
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
#include "../../System/applications/user/calc/CalcPretty.cpp"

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

int main() {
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
    render("sqrt(x)", false, 0);
    calcPrettyReleaseCache();
    calcPrettyReleaseCache();
    assert(!s_scratch_ctx);
}
