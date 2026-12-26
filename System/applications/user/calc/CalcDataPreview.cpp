#include "FreeRTOS.h"
#include "SystemUI.h"
#include "CalcDataPreview.h"
#include "DatumChrome.h"
#include <initializer_list>

// Python show_data() is a read-only dataset preview, not a second workbook.
namespace stats_view {

const char *plotKey(StatsPage p) { return p == STAT_GRAPH ? UI_TR("Resid","残差") : UI_TR("Plot","绘图"); }

StatsPage select(unsigned key, StatsPage p, bool paired) {
    if (key == KEY_F1) return paired && (p == STAT_X || p == STAT_BOX_Y) ? STAT_BOX_X : STAT_X;
    if (key == KEY_F2) return !paired ? STAT_BOX_X : p == STAT_Y || p == STAT_BOX_X ? STAT_BOX_Y : STAT_Y;
    if (key == KEY_NUM)
        return p == STAT_BOX_X ? STAT_X : p == STAT_BOX_Y ? STAT_Y : p == STAT_Y ? STAT_BOX_Y : STAT_BOX_X;
    if (key == KEY_F3 && paired) return STAT_FIT;
    if (key == KEY_F4 && paired) return p == STAT_GRAPH ? STAT_RESIDUAL : STAT_GRAPH;
    return p;
}

const char *axisKey(int i, StatsPage p, bool paired) {
    if (!paired) return i ? UI_TR("Box","箱线") : UI_TR("Stats","统计");
    return select(i ? KEY_F2 : KEY_F1, p, true) == (i ? STAT_BOX_Y : STAT_BOX_X)
        ? (i ? UI_TR("Box Y","Y箱线") : UI_TR("Box X","X箱线")) : (i ? "Y" : "X");
}

static int px(unsigned t) { return 15 + (t*225 + 127) / 255; }
static int py(unsigned t) { return 86 - (t*64 + 127) / 255; }

static void rim(UI_Display *d, Trace &t, bool save) {
    int j = 0;
    auto pixel = [&](int x, int y) {
        if (save) t.rim[j] = d->pixelAt(x, y);
        else d->draw_point(x, y, t.rim[j]);
        ++j;
    };
    for (int i = 0; i < 6; ++i) {
        pixel(t.x+i, t.y);
        pixel(t.x+6, t.y+i);
        pixel(t.x+6-i, t.y+6);
        pixel(t.x, t.y+6-i);
    }
}

bool move(unsigned key, const CalcStats &s, StatsPage page, uint8_t &point, const Trace &t) {
    if (!isPlot(page)) return false;
    if (page == STAT_RESIDUAL) {
        if (s.n < 2 || s.x.low == s.x.high) return false;
        if (key == KEY_UP) {
            if (t.valid && t.peak < s.n) point = t.peak;
            else {
                calc_stats::Residuals r;
                if (!calc_stats::residuals(s, r)) return false;
                point = uint8_t(r.peakForCursor());
            }
            return true;
        }
    }
    if (key == KEY_LEFT) point = point ? point-1 : s.n-1;
    else if (key == KEY_RIGHT) point = point+1u == s.n ? 0 : point+1;
    else if (key == KEY_UP) point = 0;
    else if (key == KEY_DOWN) point = s.n-1;
    else return false;
    return true;
}

static void mark(UI_Display *d, Trace &t, int x, int y, bool moving) {
    if (!moving || t.x != x || t.y != y) {
        if (moving) rim(d, t, false);
        t.x = x; t.y = y; t.valid = true;
        rim(d, t, true);
        d->draw_rect(x, y, 7, 7, UI_COL_INK, -1);
        if (moving) { d->endFrame(); d->beginFrame(); }
    }
    if (moving) d->draw_rect(9, 99, 238, 8, -1, UI_COL_WHITE);
}

static void cursor(UI_Display *d, const CalcStats &s, unsigned k, Trace &t, bool moving) {
    mark(d, t, px(s.point[k][0])-3, py(s.point[k][1])-3, moving);
    char buf[56];
    const double a = s.pair[k][0], b = s.pair[k][1];
    const bool whole = std::fabs(a) <= 9007199254740992.0 && std::fabs(b) <= 9007199254740992.0 &&
                       std::floor(a) == a && std::floor(b) == b;
    if (whole && (std::fabs(a) >= 1e9 || std::fabs(b) >= 1e9)) {
        char xText[32], yText[32];
        calc_decimal::format(xText, a, 17);
        calc_decimal::format(yText, b, 17);
        snprintf(buf, sizeof(buf), "#%u %.18s,%.18s", k+1, xText, yText);
    } else if (whole && (a || !std::signbit(a)) && (b || !std::signbit(b))) {
        snprintf(buf, sizeof(buf), "#%u  X=%d  Y=%d", k+1, int(a), int(b));
    } else {
        char xText[32], yText[32];
        for (int digits : {9, 7}) {
            calc_decimal::format(xText, a, digits);
            calc_decimal::format(yText, b, digits);
            if (snprintf(buf, sizeof(buf), "#%u  X=%.18s  Y=%.18s", k+1, xText, yText) <= 39) break;
        }
    }
    d->draw_text_centered(9, 99, 238, 8, UI_COL_MUTED, -1, buf);
}

static void residualCursor(UI_Display *d, const CalcStats &s, unsigned point, Trace &t,
                           const calc_stats::ResidualMap &r, bool moving) {
    const int k = int(point);
    const double raw = r.at(s, k);
    mark(d, t, px(s.point[k][0])-3, r.height(raw)-3, moving);
    char a[32], b[32], buf[56];
    const double x = s.pair[k][0], e = r.unscale(raw);
    const bool large = std::fabs(x) >= 1e9 && std::fabs(x) <= 9007199254740992.0 && std::floor(x) == x;
    calc_decimal::format(a, x, large ? 17 : 9);
    for (int digits : {11, 8, 6}) {
        if (r.near(raw)) strcpy(b, "~0");
        else if (!std::isfinite(e)) strcpy(b, "out of range");
        else if (!e && raw) strcpy(b, "below range");
        else calc_decimal::format(b, e == 0 ? 0 : e, digits);
        if (snprintf(buf, sizeof(buf), "#%d X=%s e=%s", k+1, a, b) <= 39) break;
    }
    d->draw_text_centered(9, 99, 238, 8, UI_COL_MUTED, -1, buf);
}

static void residual(UI_Display *d, const CalcStats &s, unsigned point, Trace &t, char *cache) {
    calc_stats::Residuals r;
    if (!calc_stats::residuals(s, r)) {
        t.valid = false;
        d->draw_text_centered(9, 55, 238, 12, UI_COL_INK, -1,
            s.n < 2 ? UI_TR("Need at least two rows","至少需要两行") : UI_TR("Constant X: no unique fit","X 为常量，拟合不唯一"));
        return;
    }
    t.peak = uint8_t(r.peakForCursor());
    memcpy(cache, static_cast<const calc_stats::ResidualMap*>(&r), sizeof(calc_stats::ResidualMap));
    d->draw_box(8, 17, 247, 84, UI_COL_BORDER, UI_COL_WHITE);
    d->draw_hline(13, 242, 57, UI_COL_BORDER);
    for (int i = 0; i < s.n; ++i)
        d->draw_rect(px(s.point[i][0])-1, r.height(r.raw[i])-1, 3, 3, -1, UI_COL_INK);
    const char *hint = s.n == 2 ? UI_TR("Two points define the line","两点确定直线") :
        s.y.low == s.y.high ? UI_TR("Constant Y: all residuals zero","Y 为常量，残差全为零") :
        r.uncertain(r.peak) ? UI_TR("Near roundoff: no reliable peak","接近舍入误差，峰值不可靠") :
        !r.raw[r.peak] ? UI_TR("All residuals zero","残差全为零") : nullptr;
    char buf[64];
    if (!hint) {
        snprintf(buf, sizeof(buf), UI_TR("UP: max |e| #%d   < >: row","上键最大 |e| #%d   左右换行"), r.peak+1);
        hint = buf;
    }
    d->draw_text_centered(9, ui_language_zh ? 86 : 88, 238, ui_language_zh ? 12 : 8, UI_COL_MUTED, -1, hint);
    residualCursor(d, s, point, t, r, false);
}

void repaint(UI_Display *d, const CalcStats &s, StatsPage page, unsigned point, Trace &t, const char *cache) {
    if (page == STAT_RESIDUAL) {
        calc_stats::ResidualMap r;
        memcpy(&r, cache, sizeof(r));
        residualCursor(d, s, point, t, r, true);
    } else cursor(d, s, point, t, true);
}

static void number(char (&buf)[32], double v) {
    if (std::isnan(v)) strcpy(buf, "·");
    else if (!std::isfinite(v)) strcpy(buf, "OVF");
    else if (std::fabs(v) >= 1e12 && std::fabs(v) <= 9007199254740992.0 && std::floor(v) == v)
        calc_decimal::format(buf, v, 17);
    else calc_decimal::format(buf, v == 0.0 ? 0.0 : v, 13);
}

static void distribution(UI_Display *d, const CalcStats &s, bool second) {
    calc_stats::Box box;
    if (!calc_stats::box(s, second, box)) return;
    const auto &c = second ? s.y : s.x;
    const int l = px(box.mark[0]), mid = px(box.mark[1]), r = px(box.mark[2]);
    if (c.low != c.high) {
        d->draw_hline(15, 240, 26, UI_COL_INK);
        d->draw_vline(15, 22, 30, UI_COL_INK);
        d->draw_vline(240, 22, 30, UI_COL_INK);
    }
    if (r > l) d->draw_rect(l, 19, r-l+1, 14, UI_COL_INK, UI_COL_PILL_BG);
    d->draw_vline(mid, 18, 33, UI_COL_INK);
    char a[32], b[32];
    number(a, c.low); number(b, c.high);
    if (strlen(a) + strlen(b) > 37) {
        calc_decimal::format(a, c.low, 11);
        calc_decimal::format(b, c.high, 11);
    }
    d->draw_text_raw(13, 37, 8, UI_COL_MUTED, -1, a);
    d->draw_text_raw(242 - 6*int(strlen(b)), 37, 8, UI_COL_MUTED, -1, b);
    for (int i = 0; i < 3; ++i) {
        const int y = UI_Chrome::FullRows::at(i+2);
        if (i == 1) d->draw_rect(4, y, 248, 16, -1, UI_COL_ALT_ROW);
        d->draw_text_raw(8, y+2, 12, UI_COL_TEXT, -1, i == 0 ? "Q1" : i == 1 ? UI_TR("Median","中位数") : "Q3");
        number(a, box.value[i]);
        const char *val = (i == 1 && box.belowRange) ? UI_TR("below range","低于范围") : a;
        d->draw_text_raw(249 - d->measure_text_px(val, 12), y+2, 12, UI_COL_INK, -1, val);
    }
    UI_Chrome::descriptionBand(d,UI_TR("Q1/Q3: ceil(np); median: midpoint","Q1、Q3 向上取整，中位数取中间值"));
}

double value(const CalcStats &s, StatsPage page, unsigned i) {
    const auto &c = page == STAT_Y ? s.y : s.x;
    const bool fit = page == STAT_FIT;
    switch (i) {
    case 0: return fit ? s.slope : c.mean;
    case 1: return fit ? s.intercept : c.population;
    case 2: return fit ? s.r : c.sample;
    case 3: return fit ? s.x.mean : c.low;
    case 4: return fit ? s.y.mean : c.high;
    default: return NAN;
    }
}

void draw(UI_Display *d, const CalcStats &s, StatsPage page, unsigned point, int slot, Trace &t, char *cache) {
    (void)slot;
    const bool pair = page == STAT_FIT || isPlot(page);
    const bool flatX = s.x.low == s.x.high, flatY = s.y.low == s.y.high;
    const bool box = page == STAT_BOX_X || page == STAT_BOX_Y;
    const bool second = page == STAT_Y || page == STAT_BOX_Y;
    t.valid = false;
    t.peak = 255;
    d->fillBand(0, 14, 256, 98, UI_COL_WHITE);
    if (page == STAT_RESIDUAL) { residual(d, s, point, t, cache); return; }
    if (box) { distribution(d, s, second); return; }
    if (page == STAT_GRAPH) {
        d->draw_box(8, 17, 247, 94, UI_COL_BORDER, UI_COL_WHITE);
        if (!flatX) d->draw_line(px(s.line[0]), py(s.line[1]), px(s.line[2]), py(s.line[3]), UI_COL_BORDER);
        for (int i = 0; i < s.n; ++i)
            d->draw_rect(px(s.point[i][0])-1, py(s.point[i][1])-1, 3, 3, -1, UI_COL_INK);
        cursor(d, s, point, t, false);
        return;
    }
    static const char *const one[] = {"Mean","Population SD","Sample SD","Minimum","Maximum"};
    static const char *const fit[] = {"Slope a","Intercept b","Pearson r","Mean X","Mean Y"};
    static const char *const oneZh[] = {"均值","总体标准差","样本标准差","最小值","最大值"};
    static const char *const fitZh[] = {"斜率 a","截距 b","皮尔逊 r","X 均值","Y 均值"};
    for (int i = 0; i < 5; ++i) {
        const int y = UI_Chrome::FullRows::at(i);
        if (i & 1) d->draw_rect(4, y, 248, 16, -1, UI_COL_ALT_ROW);
        const char *label = ui_language_zh ? (pair ? fitZh[i] : oneZh[i]) : (pair ? fit[i] : one[i]);
        if (ui_language_zh && pair && i >= 3) {
            char mixed[20];
            snprintf(mixed, sizeof(mixed), UI_UTF8_MARK "%s", label);
            d->draw_text_raw(8, y+2, 12, UI_COL_TEXT, -1, mixed);
        } else d->draw_text_raw(8, y+2, 12, UI_COL_TEXT, -1, label);
        char buf[32];
        number(buf, value(s, page, i));
        d->draw_text_clipped(123, y+4, 126, 8, UI_COL_INK, -1, buf);
    }
    const char *hint = pair && flatX ? UI_TR("Constant X: no unique fit","X 为常量，拟合不唯一") :
                       pair && flatY ? UI_TR("Constant Y: r is undefined","Y 为常量，r 无定义") :
                       !pair && s.n == 1 ? UI_TR("Sample SD needs at least 2 points","样本标准差至少需两点") :
                       nullptr;
    if (hint) UI_Chrome::descriptionBand(d,hint,nullptr,false);
}

const char *title(StatsPage page) {
    switch (page) {
    case STAT_X: return UI_TR("X stats","X统计");
    case STAT_Y: return UI_TR("Y stats","Y统计");
    case STAT_FIT: return UI_TR("Fit","线性拟合");
    case STAT_GRAPH: return UI_TR("Scatter","散点");
    case STAT_BOX_X: return UI_TR("X box","X箱线");
    case STAT_BOX_Y: return UI_TR("Y box","Y箱线");
    case STAT_RESIDUAL: return UI_TR("Residual","残差");
    default: return UI_TR("Statistics","统计");
    }
}

void caption(char *out, size_t cap, const CalcStats &s, StatsPage p, int slot) {
    (void)slot;
    snprintf(out, cap, "%s n=%d", title(p), s.n);
}

} // namespace stats_view
