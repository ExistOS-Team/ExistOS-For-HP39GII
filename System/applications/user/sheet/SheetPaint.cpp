#include "SheetApp.h"
#include "SheetScatter.h"
#include "../calc/CalcApp.h"
#include <stdio.h>
namespace sheet {
static const char *num(double v, char (&s)[32], int digits = 6) {
    if (!isfinite(v))
        return "--";
    calc_decimal::format(s, v, digits);
    return s;
}
static const char *show(Value v, char (&buf)[32], int digits = 6) {
    switch (v.state) {
    case Missing:
        return "--";
    case Error:
        return "?ERR";
    case Stale:
        return "~";
    case Limit:
        return "!";
    case Excluded:
        return "( )";
    default:
        return num(v.n, buf, digits);
    }
}
static const char *stepModeTag(StepMode m) {
    switch (m) {
    case StepE24:
        return "E24";
    case StepE12:
        return "E12";
    case Step125:
        return "1-2-5";
    default:
        return nullptr;
    }
}
static const char *casOpLabel(CasOp op) {
    switch (op) {
    case CasInt:
        return UI_TR("int", "积分");
    case CasSimplify:
        return UI_TR("simplify", "化简");
    case CasFactor:
        return UI_TR("factor", "因式");
    case CasExpand:
        return UI_TR("expand", "展开");
    case CasSolve:
        return UI_TR("solve", "求解");
    case CasLimit:
        return UI_TR("limit", "极限");
    case CasSeries:
        return UI_TR("series", "展开式");
    default:
        return UI_TR("diff", "求导");
    }
}
static const char *fitModelName(uint8_t m) {
    switch (m) {
    case 1:
        return UI_TR("Quad", "二次");
    case 2:
        return UI_TR("Cubic", "三次");
    case 3:
        return UI_TR("Log", "对数");
    case 4:
        return UI_TR("Exp", "指数");
    case 5:
        return UI_TR("Power", "幂函数");
    case 6:
        return UI_TR("Origin", "过原点");
    default:
        return UI_TR("Linear", "线性");
    }
}
static const char *probKindName(uint8_t k) {
    switch (k) {
    case 1:
        return UI_TR("Welch t", "双样本t");
    case 2:
        return UI_TR("Paired t", "配对t");
    case 3:
        return UI_TR("ANOVA", "方差分析");
    default:
        return UI_TR("1-samp t", "单样本t");
    }
}
static const char *domainName(uint8_t d) {
    switch (d) {
    case DomMath:
        return UI_TR("Math", "数学");
    case DomResearch:
        return UI_TR("Lab", "实验");
    case DomEE:
        return UI_TR("EE", "电子");
    case DomMech:
        return UI_TR("Mech", "机械");
    case DomPlugin:
        return UI_TR("Py", "插件");
    case FavDomain:
        return UI_TR("Fav", "常用");
    default:
        return UI_TR("All", "全部");
    }
}
static const char *utf8Advance(const char *s, size_t maxBytes) {
    size_t n = strlen(s);
    if (n <= maxBytes)
        return s + n;
    size_t pos = maxBytes;
    while (pos > 0 && (uint8_t(s[pos]) & 0xC0u) == 0x80u)
        --pos;
    return s + pos;
}
static void utf8CopySlice(char *dst, size_t cap, const char *src, size_t skip, size_t maxCols) {
    dst[0] = 0;
    if (!src || !*src || cap < 2)
        return;
    const char *p = src;
    for (size_t i = 0; i < skip && *p; ++i)
        p = utf8Advance(p, maxCols);
    if (!*p)
        return;
    const char *end = utf8Advance(p, maxCols);
    size_t len = size_t(end - p);
    if (len >= cap)
        len = cap - 1;
    memcpy(dst, p, len);
    dst[len] = 0;
}
static const char *ensureUtf8Tag(const char *src, char (&buf)[96]) {
    if (!src || !*src)
        return "";
    if (src[0] == '\x1f')
        return src;
    bool hasHigh = false;
    for (const unsigned char *p = (const unsigned char *)src; *p; ++p)
        if (*p >= 0x80u) {
            hasHigh = true;
            break;
        }
    if (!hasHigh)
        return src;
    buf[0] = '\x1f';
    size_t len = strlen(src);
    if (len > sizeof(buf) - 2) {
        len = sizeof(buf) - 2;
        while (len && (uint8_t(src[len]) & 0xc0)==0x80) --len;
    }
    memcpy(buf + 1, src, len);
    buf[len + 1] = 0;
    return buf;
}
static const char *localTitle(const char *raw, char (&buf)[64]) {
    if (!raw || !*raw)
        return "";
    const char *sep = strstr(raw, " / ");
    if (!sep)
        return raw;
    if (ui_language_zh) {
        size_t len = size_t(sep - raw);
        if (len >= sizeof(buf))
            len = sizeof(buf) - 1;
        memcpy(buf, raw, len);
        buf[len] = 0;
        return buf;
    }
    return sep + 3;
}
static __attribute__((noinline)) void drawTextSafe(UI_Display *d, int x, int y, int w, int face, int color,
                                                   const char *s) {
    if (!s || !*s || w <= 0)
        return;
    char tagged[96];
    d->draw_text_clipped(x, y, w, face, color, -1, ensureUtf8Tag(s, tagged));
}
static void drawCheckMark(UI_Display *d, int x, int y, uint8_t col) {
    d->draw_line(x, y + 3, x + 2, y + 5, col);
    d->draw_line(x + 2, y + 5, x + 6, y + 1, col);
}
static void drawDiamond(UI_Display *d, int cx, int cy, bool filled) {
    uint8_t col = filled ? UI_COL_INK : UI_COL_MUTED;
    d->draw_line(cx, cy - 2, cx + 2, cy, col);
    d->draw_line(cx + 2, cy, cx, cy + 2, col);
    d->draw_line(cx, cy + 2, cx - 2, cy, col);
    d->draw_line(cx - 2, cy, cx, cy - 2, col);
    if (filled) {
        d->draw_hline(cx - 1, cx + 1, cy, UI_COL_INK);
        d->draw_vline(cx, cy - 1, cy + 1, UI_COL_INK);
    }
}
static void drawTri(UI_Display *d, int x, int cy, int dir, uint8_t col) {
    d->draw_vline(x, cy - 2, cy + 2, col);
    d->draw_vline(x + dir, cy - 1, cy + 1, col);
    d->draw_hline(x + dir * 2, x + dir * 2, cy, col);
}
static void drawFoldTri(UI_Display *d, int x, int cy, bool folded) {
    if (folded) {
        drawTri(d, x + 1, cy, 1, UI_COL_INK);
    } else {
        d->draw_hline(x, x + 4, cy - 1, UI_COL_INK);
        d->draw_hline(x + 1, x + 3, cy, UI_COL_INK);
        d->draw_hline(x + 2, x + 2, cy + 1, UI_COL_INK);
    }
}
static void drawMiniPill(UI_Display *d, int x, int y, int w, int h, const char *tag, uint8_t border,
                         uint8_t fill, uint8_t fg, bool isZh = false) {
    d->draw_round_rect(x, y, w, h, border, fill);
    int face = isZh ? 12 : 8;
    int tw = d->measure_text_px(tag, face);
    int ty = isZh ? y + (h - 12) / 2 : y + (h - 7) / 2;
    drawTextSafe(d, x + (w - tw) / 2, ty, w - 2, face, fg, tag);
}
static int drawLaunchChip(UI_Display *d, int xRight, int y, const char *label) {
    int lw = label && *label ? d->measure_text_px(label, 8) : 0;
    int w = lw + 10;
    int x = xRight - w;
    d->draw_round_rect(x, y + 1, w, 11, UI_COL_BORDER, UI_COL_WHITE);
    if (label && *label)
        d->draw_text_raw(x + 3, y + 3, 8, UI_COL_SECONDARY, -1, label);
    drawTri(d, x + w - 5, y + 6, 1, UI_COL_INK);
    return x;
}
static const char *rootLabel(double a, char (&buf)[64]);
static __attribute__((noinline)) const char *stripLaunchLabel(const Rule &r);
static __attribute__((noinline)) bool formatStripSummary(const Book &b, const Program &p, const Rule &r,
                                                           const char *&lhs, char (&right)[64],
                                                           const char *&rhs, bool &useLaunch) {
    StripSpec sp;
    if (!parseStrip(r.expr, sp))
        return false;
    if (sp.engine == EngLegacyCubic && cubicModel(b)) {
        lhs = UI_TR("Roots [0,2]", "区间实根");
        rhs = rootLabel(b.rule[b.find("a")].value, right);
        return true;
    }
    if (sp.engine == EngPeriodic) {
        lhs = r.name;
        if (sp.argCount >= 1) {
            int zSlot = findParam(b, sp.args[0]);
            if (zSlot >= 0) {
                double zv = b.rule[zSlot].value;
                char badge[24];
                if (isfinite(zv) && zv >= 1 && zv <= 118 && floor(zv) == zv &&
                    periodicBadge(unsigned(zv), badge)) {
                    copy(right, badge);
                    rhs = right;
                    useLaunch = true;
                    return true;
                }
            }
        }
        rhs = "PT";
        useLaunch = true;
        return true;
    }
    if (sp.engine == EngUncertainty && isfinite(r.value)) {
        lhs = r.name;
        char v[32];
        snprintf(right,sizeof right,"u=%s",num(r.value,v,4));
        rhs=right;
        useLaunch=true;
        return true;
    }
    if (sp.engine == EngFit && isfinite(r.value)) {
        lhs = r.name;
        snprintf(right, sizeof right, !strcmp(sp.sub,"origin")?"R2(0)=%.3f":"R2=%.3f", r.value);
        useLaunch = true;
        return true;
    }
    if (sp.engine == EngLegacyRc && b.find("low") >= 0 && b.find("high") >= 0) {
        char v[32], w[32];
        lhs = UI_TR("Worst Hz", "最差角点");
        snprintf(right, sizeof right, "%s..%s", show(p.values[b.find("low")], v, 4),
                 show(p.values[b.find("high")], w, 5));
        return true;
    }
    lhs = r.name;
    if (isfinite(r.value)) {
        char v[32];
        if (sp.engine == EngSolver || sp.engine == EngMat || sp.engine == EngLegacyDet ||
            sp.engine == EngPy || sp.engine == EngCircuit) {
            snprintf(right, sizeof right, "=%s", num(r.value, v, 4));
            rhs = right;
            useLaunch = true;
            return true;
        }
        if (sp.engine == EngProb || sp.engine == EngLegacyNormal) {
            snprintf(right, sizeof right, "p=%s", num(r.value, v, 3));
            rhs = right;
            useLaunch = true;
            return true;
        }
        if (sp.engine == EngFft) {
            snprintf(right, sizeof right, "%sHz", num(r.value, v, 4));
            rhs = right;
            useLaunch = true;
            return true;
        }
    }
    const char *ll = stripLaunchLabel(r);
    if (*ll) {
        rhs = ll;
        useLaunch = true;
    }
    return true;
}
static __attribute__((noinline)) const char *stripKindTag(const Rule &r, bool &isZh) {
    StripSpec sp;
    if (!parseStrip(r.expr, sp)) {
        isZh = ui_language_zh;
        return UI_TR("ST", "块");
    }
    switch (sp.engine) {
    case EngPeriodic:
        isZh = ui_language_zh;
        return UI_TR("PT", "表");
    case EngPlot2D:
    case EngLegacyCubic:
        isZh = false;
        return "2D";
    case EngPlot3D:
        isZh = false;
        return "3D";
    case EngSolver:
        isZh = ui_language_zh;
        return UI_TR("SL", "解");
    case EngUncertainty:
        isZh = false;
        return "u";
    case EngFit:
        isZh = ui_language_zh;
        return UI_TR("FT", "拟");
    case EngCas:
        isZh = false;
        return "CA";
    case EngMat:
    case EngLegacyDet:
        isZh = ui_language_zh;
        return UI_TR("M", "矩");
    case EngProb:
    case EngLegacyNormal:
        isZh = ui_language_zh;
        return UI_TR("PR", "检");
    case EngCircuit:
    case EngLegacyRc:
    case EngLegacyBode:
    case EngLegacyE24:
        isZh = false;
        return "RC";
    case EngFft:
        isZh = false;
        return "FF";
    case EngPy:
        isZh = false;
        return "PY";
    default:
        isZh = ui_language_zh;
        return UI_TR("ST", "块");
    }
}
static __attribute__((noinline)) const char *stripLaunchLabel(const Rule &r) {
    StripSpec sp;
    if (!parseStrip(r.expr, sp))
        return "";
    switch (sp.engine) {
    case EngPeriodic:
        return "PT";
    case EngPlot2D:
    case EngLegacyCubic:
        return "2D";
    case EngPlot3D:
        return "3D";
    case EngSolver:
        return "SLV";
    case EngUncertainty:
        return "u";
    case EngFit:
        return "Fit";
    case EngCas:
        return "CAS";
    case EngMat:
    case EngLegacyDet:
        return "M";
    case EngProb:
    case EngLegacyNormal:
        return "p";
    case EngCircuit:
    case EngLegacyBode:
    case EngLegacyE24:
        return "RC";
    case EngFft:
        return "FFT";
    case EngPy:
        return "Py";
    default:
        return "";
    }
}
static void drawRowBadge(UI_Display *d, int y, const Rule &r, Value val) {
    Kind k = r.kind();
    switch (k) {
    case Param:
        drawMiniPill(d, 6, y + 1, 13, 11, "P", -1, UI_COL_PILL_BG, UI_COL_INK);
        break;
    case Calc:
        drawDiamond(d, 12, y + 6, val.usable());
        break;
    case Fn:
        drawMiniPill(d, 6, y + 1, 15, 11, "fx", UI_COL_BORDER, UI_COL_WHITE, UI_COL_INK);
        break;
    case Column:
        drawMiniPill(d, 6, y + 1, 13, 11, "T", UI_COL_BORDER, UI_COL_WHITE, UI_COL_INK);
        break;
    case Matrix:
        drawMiniPill(d, 6, y, 14, 13, UI_TR("M", "矩"), UI_COL_BORDER, UI_COL_WHITE, UI_COL_INK, ui_language_zh);
        break;
    case Strip: {
        bool isZh = false;
        const char *tag = stripKindTag(r, isZh);
        drawMiniPill(d, 6, y, isZh ? 14 : 18, 13, tag, UI_COL_BORDER, UI_COL_ALT_ROW, UI_COL_INK, isZh);
        break;
    }
    case Check:
        d->draw_round_rect(8, y + 2, 9, 9, r.value ? UI_COL_INK : UI_COL_MUTED, UI_COL_WHITE);
        if (r.value)
            drawCheckMark(d, 9, y + 3, UI_COL_INK);
        break;
    case Assert:
        if (val.state == Limit)
            drawMiniPill(d, 6, y + 1, 13, 11, "!", UI_COL_INK, UI_COL_WHITE, UI_COL_INK);
        else if (val.usable())
            drawCheckMark(d, 9, y + 3, UI_COL_SECONDARY);
        else
            drawMiniPill(d, 6, y + 1, 13, 11, "?", UI_COL_BORDER, UI_COL_ALT_ROW, UI_COL_MUTED);
        break;
    case Reference:
        drawMiniPill(d, 6, y + 1, 16, 11, "RF", UI_COL_GROUP, UI_COL_ALT_ROW, UI_COL_SECONDARY);
        break;
    case Note:
        d->draw_rect(11, y + 2, 2, 9, -1, UI_COL_BORDER);
        break;
    default:
        break;
    }
}
static int drawParamChip(UI_Display *d, int y, const char *valStr, StepMode mode, bool active) {
    if (!active) {
        int vw = d->measure_text_px(valStr, 8);
        int x = 248 - vw;
        if (x < 96)
            x = 96;
        d->draw_text_clipped(x, y + 3, 249 - x, 8, UI_COL_INK, -1, valStr);
        return x;
    }
    int vw = d->measure_text_px(valStr, 8);
    if (vw > 96)
        vw = 96;
    int chipW = vw + 18;
    int chipX = 249 - chipW;
    if (chipX < 84)
        chipX = 84;
    d->draw_round_rect(chipX, y + 1, chipW, 11, UI_COL_INK, UI_COL_WHITE);
    drawTri(d, chipX + 4, y + 6, -1, UI_COL_SECONDARY);
    drawTri(d, chipX + chipW - 5, y + 6, 1, UI_COL_SECONDARY);
    d->draw_text_clipped(chipX + 9, y + 3, chipW - 18, 8, UI_COL_INK, -1, valStr);
    const char *tag = stepModeTag(mode);
    if (!tag)
        tag = "SH<>";
    int tw = d->measure_text_px(tag, 8);
    int tx = chipX - tw - 4;
    if (tx >= 70)
        d->draw_text_raw(tx, y + 3, 8, UI_COL_MUTED, -1, tag);
    return tx >= 70 ? tx : chipX;
}
static void drawRowFrame(UI_Display *d, int y, int h, bool focus, bool alt) {
    if (focus) {
        d->draw_rect(3, y, 246, h, -1, UI_COL_SURFACE);
        d->draw_rect(3, y + 1, 2, h - 2, -1, UI_COL_INK);
    } else if (alt)
        d->fillBand(4, y, 245, h, UI_COL_ALT_ROW);
}
static void drawCardRow(UI_Display *d, int i, const char *left, const char *right = nullptr,
                        bool accent = false, int color = UI_COL_INK) {
    int y = 14 + i * 16;
    if (accent) {
        d->draw_rect(3, y, 250, 16, -1, UI_COL_ALT_ROW);
        d->draw_rect(3, y + 2, 2, 12, -1, UI_COL_INK);
    }
    int x = 248;
    if (right && *right) {
        int w = d->measure_text_px(right, 12);
        if (w > 150)
            w = 150;
        x = 248 - w;
        if (x < 92)
            x = 92;
        drawTextSafe(d, x, y + 2, 249 - x, 12, color, right);
    }
    if (left && *left) {
        int maxW = (right && *right) ? x - 18 : 238;
        if (maxW > 6)
            drawTextSafe(d, 10, y + 2, maxW, 12, accent ? UI_COL_INK : UI_COL_SECONDARY, left);
    }
}
static void drawTitleBand(UI_Display *d, const char *left, const char *right = nullptr) {
    d->fillBand(0, 14, 256, 15, UI_COL_ALT_ROW);
    d->draw_hline(0, 255, 29, UI_COL_BORDER);
    int x = 250;
    if (right && *right) {
        int w = d->measure_text_px(right, 12);
        if (w > 128)
            w = 128;
        x = 248 - w;
        drawTextSafe(d, x, 16, 249 - x, 12, UI_COL_SECONDARY, right);
    }
    if (left && *left) {
        int maxW = (right && *right) ? x - 14 : 242;
        drawTextSafe(d, 8, 16, maxW, 12, UI_COL_INK, left);
    }
}
// Byte offsets are at codepoint boundaries; keep the active insertion point
// visible without rendering a clipped UTF-8 byte or a phantom caret.
static void drawEditBox(UI_Display *d, int y, const char *txt, int at=-1) {
    UI_Chrome::inputField(d, 8, y, 240, 16, 1);
    if(!txt)txt="";
    int len=int(strlen(txt));
    if(at<0 || at>len)at=len;
    const int maxW=224;
    const char *start=txt, *p=txt, *end=txt+at;
    int caret=0;
#ifdef EXISTOS_UI_ZH
    // Advance the same atoms as the renderer. Mixed ASCII/Han prefixes need
    // real glyph widths even when the first byte happens to be ASCII.
    while (p<end) {
        caret += UIFontAdvance(UIFontNext(p,end),12);
        while (caret>maxW-6 && start<p)
            caret -= UIFontAdvance(UIFontNext(start,p),12);
    }
#else
    const int first=at>(maxW-6)/6?at-(maxW-6)/6:0;
    start=txt+first;caret=(at-first)*6;
#endif
    drawTextSafe(d,14,y+2,maxW,12,UI_COL_INK,start);
    d->draw_vline(14+caret,y+2,y+13,UI_COL_INK);
}
static void drawElasticBar(UI_Display *d, int x, int y, int w, double val, double maxAbs = 3.0) {
    d->draw_round_rect(x, y, w, 8, UI_COL_BORDER, UI_COL_WHITE);
    int cx = x + w / 2;
    d->draw_vline(cx, y + 1, y + 6, UI_COL_MUTED);
    if (!isfinite(val))
        return;
    double cl = val < -maxAbs ? -maxAbs : (val > maxAbs ? maxAbs : val);
    int len = int(fabs(cl) * (w / 2 - 2) / maxAbs + 0.5);
    if (len > 0) {
        int x0 = cl >= 0 ? cx : cx - len;
        d->draw_rect(x0, y + 2, len, 4, -1, cl >= 0 ? UI_COL_SECONDARY : UI_COL_INK);
    }
}
static void drawSparkline(UI_Display *d, int x, int y, int w, int h, const double *pts, int n, int curIdx) {
    d->draw_round_rect(x, y, w, h, UI_COL_BORDER, UI_COL_WHITE);
    double lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < n; i++)
        if (isfinite(pts[i])) {
            lo = fmin(lo, pts[i]);
            hi = fmax(hi, pts[i]);
        }
    if (!isfinite(lo)) {
        for (int xx = x + 3; xx < x + w - 3; xx += 3)
            d->draw_hline(xx, xx + 1, y + h / 2, UI_COL_GROUP);
        return;
    }
    if (!(hi > lo)) {
        lo -= 1.0;
        hi += 1.0;
    }
    if (lo <= 0.0 && hi >= 0.0) {
        int zy = y + h - 2 - int(((0.0 - lo) / (hi - lo)) * (h - 4));
        for (int xx = x + 2; xx < x + w - 2; xx += 3)
            d->draw_hline(xx, xx, zy, UI_COL_GROUP);
    }
    int px = -1, py = -1;
    for (int i = 0; i < n; i++) {
        if (!isfinite(pts[i])) {
            px = -1;
            continue;
        }
        int cx = x + 3 + (n > 1 ? (i * (w - 6)) / (n - 1) : (w - 6) / 2);
        int cy = y + h - 3 - int(((pts[i] - lo) / (hi - lo)) * (h - 6));
        if (px >= 0)
            d->draw_line(px, py, cx, cy, UI_COL_INK);
        if (i == curIdx)
            d->draw_rect(cx - 1, cy - 1, 3, 3, -1, UI_COL_INK);
        px = cx;
        py = cy;
    }
}
void App::text(int y, const char *s, int x, int width, int color) {
    drawTextSafe(d, x, y, width, 12, color, s);
}
void App::keys(const char *a, const char *b, const char *c, const char *e, const char *f, const char *g) {
    const char *labels[] = {a, b, c, e, f, g ? g : UI_TR("Back", "返回")};
    UI_SoftBar::paint(d, labels);
}
void App::row(int i, const char *left, const char *right, bool focus, int color) {
    int y = 14 + i * 16;
    drawRowFrame(d, y, 16, focus, (i % 2) != 0);
    int x = 248;
    if (right && *right) {
        int w = d->measure_text_px(right, 12);
        if (w > 150)
            w = 150;
        x = 248 - w;
        if (x < 92)
            x = 92;
        text(y + 2, right, x, 249 - x, color);
    }
    if (left && *left) {
        int maxW = (right && *right) ? x - 18 : 238;
        if (maxW > 6)
            text(y + 2, left, 10, maxW, focus ? UI_COL_INK : UI_COL_SECONDARY);
    }
}
#define ITEM(en, zh, hint, help) {en "\0\x1f" zh, hint "\0\x1f" help, nullptr}
static const datum::MenuItem pageMenu[] = {
    ITEM("Add block", "新增块", "Param, Fn, Calc, Assert, Sec, Mat, Strip", "参数/函数/公式/断言/分节/矩阵/工具"),
    ITEM("Export", "导出报告", "MD, LaTeX booktabs, CSV or .dnb.md", "导出 Markdown/LaTeX/CSV 或交换件"),
    ITEM("Make tool", "做成工具", "Blank copy saved to /packs/", "空表保存到 /packs/"),
    ITEM("Save case", "记方案", "Multi-parameter scenario snapshot", "记录全部参数与 4 项输出快照"),
    ITEM("Fit 7-mod", "拟合 7 模型", "Compare seven fits and R2", "7 种拟合模型对比与残差"),
    ITEM("E24 match", "匹配 E24", "Single, series & parallel resistor", "匹配单值/串联/并联 E24 电阻"),
    ITEM("CAS query", "符号 CAS", "diff/int/solve/limit/series/factor", "按需符号求导/积分/求解/化简"),
    ITEM("Next batch", "下一批", "Back up before clearing table rows", "先备份当前页，再清空测量行"),
    ITEM("New blank", "新建活页", "Start a clean worksheet", "创建空白活页模板"),
    ITEM("Keys", "按键帮助", "Shortcuts, folds and state marks", "快捷键、收放与状态标记")};
static const datum::MenuItem tableMenu[] = {
    ITEM("Find gap / !", "查空或越界", "Next blank, error or failed assert", "下一处空值、错误或越界"),
    ITEM("Next pass", "列举合格项", "Skip excluded rows / last assert", "跳过暂排，查看合格记录"),
    ITEM("Fit 7-mod", "拟合 7 模型", "Compare models on table columns", "对比前两列 7 种拟合模型"),
    ITEM("Exclude", "暂排比较", "Toggle row mask in fit preview", "试算暂排或恢复本行"),
    ITEM("Repeat X", "重复测量", "Ghost-copy X on new observations", "新增行保留第一列并虚影预览"),
    ITEM("Insert row", "插入行", "New ID at cursor", "在光标处插入新行"),
    ITEM("Delete row", "删除行", "Remove selected record now", "直接删除当前记录"),
    ITEM("Next batch", "下一批", "Archive and keep rules", "备份并保留规则"),
    ITEM("To Data", "送到数据", "Copy column to empty Data slot", "仅写到数据空列"),
    ITEM("From Data", "从数据读", "Append with column mapping", "对应列后追加数据"),
    ITEM("Stats / rows", "统计/更多行", "Toggle summary; also SH+F4", "切换统计栏/更多记录行（SH+F4）"),
    ITEM("Keys", "按键帮助", "NUM form; SH+F4 stats", "NUM 表单，SH+F4 统计")};
// Canonical 2x5 Insert Block Menu (row-major 1..9, 0 matching V3-UI-CONTRACT.md).
static const datum::MenuItem addMenu[] = {
    ITEM("Param", "参数", "Numeric input / unit / E24 / bounds", "数值输入，支持单位/范围/E24/1-2-5"),
    ITEM("Function", "函数", "f(x) or g(x,y) reusable function", "单变量或双变量共用函数"),
    ITEM("Formula", "公式", "if / deriv / integ / mean / slope", "实时算式，支持微积分与表统计"),
    ITEM("Assert", "断言校验", "Threshold badge [OK] / [! Limit]", "门限条件判断，实时显示符合或越界"),
    ITEM("Sec/Note", "标题/短注", "Collapsible # section or note", "可收放分节标题或单行短注"),
    ITEM("Check", "清单", "ENTER toggles [ ] / [v]", "回车勾选实验或考前检查项"),
    ITEM("Tbl/Mat", "表/矩阵", "Computed col or <=5x5 matrix M1-M9", "计算列或内联矩阵同步 M1-M9"),
    ITEM("Plot/Slv", "图/求解", "2D plot, 3D surface or Solver link", "2D/3D 绘图或求解器双向回写"),
    ITEM("Fit/CAS", "拟合/CAS", "7-model Fit, t-test or CAS strip", "7模型拟合、假设检验或符号计算"),
    ITEM("Circ/Py", "电路/Py", "RC/E24, FFT, .py or Periodic table", "电路/E24、FFT、Py 或元素周期表")};
#undef ITEM
static const char *pick(const char *p) {
    return ui_language_zh ? p + strlen(p) + 1 : p;
}
datum::MenuSource App::options() const {
    datum::MenuSource m{};
    m.ctx = (void *)(mode == Add ? addMenu : b->cursor.view == Table ? tableMenu : pageMenu);
    m.count = mode != Add && b->cursor.view == Table ? sizeof(tableMenu)/sizeof(tableMenu[0]) : 10;
    m.labelFn = [](void *ctx, unsigned i, char *, size_t) {
        return pick(((datum::MenuItem *)ctx)[i].label);
    };
    m.descFn = [](void *ctx, unsigned i, char *, size_t) {
        return pick(((datum::MenuItem *)ctx)[i].desc);
    };
    return m;
}
static const char *rootLabel(double a, char (&buf)[64]) {
    double l = 0, h = 0;
    int n = cubic(a, l, h);
    char x[32], y[32];
    if (n == 0)
        return UI_TR("No roots [0,2]", "区间内无根");
    if (n < 0)
        return UI_TR("? precision", "精度不足");
    if (n == 2)
        snprintf(buf, sizeof buf, "%s , %s", num(l, x, 5), num(h, y, 5));
    else
        snprintf(buf, sizeof buf, "%s%s", num(l, x, 5), fabs(a - 32. / 27.) < 1e-12 ? " (x2)" : "");
    return buf;
}
static void drawPageRowV3(App &app, int y, int j, bool active, bool forceParamActive) {
    auto *d = app.d;
    auto &b = *app.b;
    auto &r = b.rule[j];
    Value val = app.p.values[j];
    Kind k = r.kind();
    if (k == Section) {
        char tb[64];
        d->fillBand(0, y, 249, 13, active ? UI_COL_SURFACE : UI_COL_ALT_ROW);
        d->draw_hline(0, 248, y + 12, UI_COL_GROUP);
        if (active)
            d->draw_rect(3, y + 1, 2, 11, -1, UI_COL_INK);
        drawFoldTri(d, 7, y + 6, r.folded());
        drawTextSafe(d, 15, y, 180, 12, UI_COL_INK, localTitle(r.expr[0] ? r.expr : r.name, tb));
        unsigned children = 0, chkDone = 0, chkTot = 0;
        b.sectionRollup(unsigned(j), children, chkDone, chkTot);
        char meta[20];
        if (chkTot > 0)
            snprintf(meta, sizeof meta, "%u/%u v", chkDone, chkTot);
        else
            snprintf(meta, sizeof meta, "%u %s", children, r.folded() ? "+" : "ok");
        int mw = d->measure_text_px(meta, 8);
        d->draw_text_raw(248 - mw, y + 3, 8, UI_COL_SECONDARY, -1, meta);
        return;
    }
    drawRowFrame(d, y, 13, active, (j % 2) != 0);
    drawRowBadge(d, y, r, val);

    char left[80], right[64], v[32];
    const char *lhs = left, *rhs = right;
    int rhsColor = UI_COL_INK;
    bool useParamChip = false, useLaunch = false, useVerdict = false, verdictBad = false;
    snprintf(left, sizeof left, "%s = %s", r.name, r.expr);
    if (r.unit[0] && strcmp(r.unit, "-") != 0)
        snprintf(right, sizeof right, "%s %s", show(val, v), r.unit);
    else
        snprintf(right, sizeof right, "%s", show(val, v));

    switch (k) {
    case Param:
        lhs = r.name;
        if (r.unit[0] && strcmp(r.unit, "-") != 0)
            snprintf(right, sizeof right, "%s %s", num(r.value, v, active || forceParamActive ? 5 : 6), r.unit);
        else
            snprintf(right, sizeof right, "%s", num(r.value, v, active || forceParamActive ? 5 : 6));
        useParamChip = true;
        break;
    case Fn:
        snprintf(left, sizeof left, "%s(%s)=%s", r.name, r.aux == 2 ? "x,y" : "x", r.expr);
        rhs = r.aux == 2 ? "3D" : "2D";
        useLaunch = true;
        break;
    case Matrix: {
        const auto *m = b.matrixAt(unsigned(j));
        double detV = NAN;
        if (m && matDet(*m, detV))
            snprintf(right, sizeof right, "%ux%u d=%s", unsigned(m->rows), unsigned(m->cols), num(detV, v, 4));
        else if (m)
            snprintf(right, sizeof right, "%ux%u", unsigned(m->rows), unsigned(m->cols));
        else
            snprintf(right, sizeof right, "0x0");
        snprintf(left, sizeof left, "%s%s", r.name, m && m->slot ? " [M]" : "");
        useLaunch = true;
        break;
    }
    case Note:
        lhs = r.expr;
        rhs = nullptr;
        break;
    case Check:
        lhs = r.expr;
        rhs = nullptr;
        break;
    case Assert:
        // Human annotation aids recognition; F2 still edits the actual
        // condition, and full Markdown/LaTeX export prints both.
        if (const char *label=b.assertLabel(unsigned(j))) {
            // Identify the rule even when labels repeat. Copy only complete
            // UTF-8 characters into the bounded paint scratch.
            const unsigned prefix=unsigned(snprintf(left,sizeof left,"%s: ",r.name));
            size_t n=strlen(label), room=sizeof left-1-prefix;
            if (n>room) { n=room; while (n && (uint8_t(label[n])&0xc0)==0x80) --n; }
            memcpy(left+prefix,label,n);
            left[prefix+n]=0;
        }
        if (val.usable()) {
            verdictBad = (val.state == Limit);
            rhs = verdictBad ? UI_TR("! Limit", "!越界") : UI_TR("OK", "符合");
            useVerdict = true;
        }
        break;
    case Reference:
        lhs = r.expr;
        break;
    case Strip:
        formatStripSummary(b, app.p, r, lhs, right, rhs, useLaunch);
        break;
    default:
        break;
    }

    int leftX = k == Note ? 18 : 25;
    int rightEdge = 248;
    if (useParamChip) {
        rightEdge = drawParamChip(d, y, rhs, StepMode(r.stepMode), active || forceParamActive);
    } else if (useLaunch) {
        rightEdge = drawLaunchChip(d, 249, y, rhs);
    } else if (useVerdict) {
        int vw = ui_language_zh ? 32 : 26;
        if (verdictBad)
            vw = ui_language_zh ? 40 : 44;
        rightEdge = 249 - vw;
        drawMiniPill(d, rightEdge, y, vw, 13, rhs, verdictBad ? UI_COL_INK : UI_COL_BORDER, UI_COL_WHITE,
                     UI_COL_INK, ui_language_zh && !(verdictBad && !ui_language_zh));
    } else if (rhs && *rhs) {
        int rw = d->measure_text_px(rhs, 8);
        if (rw > 118)
            rw = 118;
        rightEdge = 248 - rw;
        if (rightEdge < 104)
            rightEdge = 104;
        d->draw_text_clipped(rightEdge, y + 3, 249 - rightEdge, 8, rhsColor, -1, rhs);
    }
    if (lhs && *lhs) {
        int maxW = rightEdge - leftX - ((rhs && *rhs) ? 6 : 2);
        if (maxW > 6) {
            drawTextSafe(d, leftX, y, maxW, 12, active ? UI_COL_INK : UI_COL_SECONDARY, lhs);
        }
    }
}
static void drawTableStatsTray(App &app) {
    auto *d = app.d;
    auto &b = *app.b;
    if (b.width == 0 || b.rows == 0) {
        UI_Chrome::descriptionBand(d, UI_TR("Empty table", "空表，直接键入数值"),
                                   UI_TR("NUM form", "NUM 表单"));
        return;
    }
    unsigned yCol = b.width >= 2 ? 1 : 0;
    ensureColAgg(app.p.agg, b, yCol);
    unsigned excl = 0;
    for (unsigned r = 0; r < b.rows; r++)
        if (b.excludedAt(r))
            excl++;
    char left[48], right[32], v[32];
    if (excl > 0)
        snprintf(left, sizeof left, UI_TR("n=%u ex%u avg=%s", "n=%u 排%u 均=%s"),
                 unsigned(app.p.agg.count[yCol]), excl, num(app.p.agg.mean[yCol], v, 4));
    else
        snprintf(left, sizeof left, UI_TR("n=%u avg=%s", "n=%u 均值=%s"), unsigned(app.p.agg.count[yCol]),
                 num(app.p.agg.mean[yCol], v, 4));
    if (b.width >= 2) {
        ensurePairAgg(app.p.agg, b, 0, 1);
        if (app.p.agg.fitValid)
            snprintf(right, sizeof right, "R2=%.3f", app.p.agg.r2);
        else
            copy(right, UI_TR("Fit --", "拟合 --"));
    } else
        snprintf(right, sizeof right, "sd=%s", num(app.p.agg.stdev[yCol], v, 3));
    UI_Chrome::descriptionBand(d, left, right);
}
static int keepVisible(int first, int focus, int total, int rows) {
    if (focus < first) first = focus;
    if (focus >= first + rows) first = focus - rows + 1;
    const int last = total > rows ? total - rows : 0;
    if (first > last) first = last;
    return first < 0 ? 0 : first;
}
// Keep separate LCD windows for title, body and softkeys. A single
// bounding box would transfer almost the entire panel for two small edits.
static void nextBand(UI_Display *d) {
    d->endFrame();
    d->beginFrame();
}
void App::page(const Move *move) {
    auto &c = b->cursor;
    unsigned visCount = visiblePageCount();
    int curPos = visiblePagePos(c.focus);
    if (curPos < 0)
        curPos = 0;
    // Body is 98 pixels. Seven 14-pixel content rows when browsing; six
    // 13-pixel rows only when a meaningful pin/sweep/notice needs the tray.
    const bool tray = c.pin || mode == Sweep || blocked || message[0];
    const int maxShow = tray ? 6 : 7, rowH = tray ? 13 : 14;
    const int oldFirst = pageFirst;
    pageFirst = keepVisible(pageFirst, curPos, int(visCount), maxShow);
    const bool partial = move && pageFirst == oldFirst;
    if (move && !partial) d->fillBand(0,14,256,98,UI_COL_WHITE);
    for (int i = 0; i < maxShow && unsigned(pageFirst + i) < visCount; i++) {
        int slot = visiblePageSlot(unsigned(pageFirst + i));
        if (slot < 0) break;
        if (partial) {
            if (move->previous == c.focus || (slot != move->previous && slot != c.focus)) continue;
            d->fillBand(0,14+i*rowH,UI_Display::scrollX,rowH,UI_COL_WHITE);
        }
        drawPageRowV3(*this, 14 + i * rowH, slot, slot == c.focus, mode == Sweep && slot == in);
    }
    if (!partial)
        d->drawListScroll(14,maxShow*rowH,visCount,maxShow,pageFirst);
    if (move) nextBand(d);
    if (mode == Sweep) return;
    if (blocked)
        keys("", "", "", "", UI_TR("Retry", "重试"));
    else {
        const bool sh = shifted(), writable = !b->readonly;
        const int outSlot = output();
        const bool seek = writable && b->first(Param)>=0 && outSlot>=0 && !p.external[outSlot];
        const bool radar = seek && p.values[outSlot].usable();
        const unsigned actions = unsigned(sh) | (unsigned(seek)<<1) |
                                 (unsigned(sh && writable ? radar : outSlot>=0)<<2);
        if (move && actions == pageActions) return;
        pageActions = uint8_t(actions);
        keys(sh ? UI_TR("Fav","常用") : writable ? UI_TR("Tools","操作") : UI_TR("Export","导出"),
             !writable ? "" : sh ? UI_TR("Props","属性") : UI_TR("Edit","编辑"),
             seek ? UI_TR("Seek","反求") : "",
             sh && writable ? (radar ? UI_TR("Radar","弹性") : "") : outSlot>=0 ? UI_TR("Pin","盯住") : "",
             UI_TR("Save","保存"));
    }
}
// Dense table rows have only E/F paper, with D reserved for the cursor;
// every foreground (including rules, exclusion and the scroll thumb) is
// below E. Copy a whole already-rendered row with its alternate paper
// reversed. The overlapped copy is in screen order. No shadow framebuffer
// or row-format cache is needed: Move guarantees an unchanged data/model,
// viewport template and column selection since the preceding paint.
#ifdef __arm__
__attribute__((target("arm"),optimize("O2"),noinline))
#endif
static bool shiftTableRows(UI_Display *d, int direction,int vis,int rowH) {
    static_assert(UI_COL_WHITE==255 && UI_COL_ALT_ROW==238 &&
                  UI_COL_SURFACE==221 && UI_COL_MUTED<238 &&
                  UI_COL_INK<238 && UI_COL_GROUP<238,"packed table palette");
    auto *fb = SystemGetSharedUiBuffer();
    if (!fb || !d->hasBuffer() || d->width()!=256 || d->height()!=127 ||
        (reinterpret_cast<uintptr_t>(fb)&3) || vis<2 || rowH<1 || 28+vis*rowH>127 || (direction!=1 && direction!=-1))
        return false;
    using Word = uint32_t __attribute__((may_alias));
    auto *words=reinterpret_cast<Word *>(fb);
    // Each word contains eight pixels. Flip only the lowest bit of an E/F
    // nibble (all three upper bits are 1). The cursor fill D remains D.
    const Word mask=UINT32_C(0x11111111);
#if defined(__arm__) && defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Moving one displayed row leaves a contiguous retained span. Copy four
    // words per operation in overlap-safe order. Work in nibble bit 1:
    // bits {3,2,1} all set => toggle bit 0. Intermediate words and the
    // last/first source retain all other colors. Each span is a multiple of
    // 32 words; no overread and no storage beyond the actual frame.
    {
        unsigned n=unsigned((vis-1)*rowH*8);
        const Word *from=words+(28+(direction>0?rowH:0))*32;
        Word *to=words+(28+(direction<0?rowH:0))*32;
        const Word mask2=mask<<1;
        if(direction<0){from+=n*4;to+=n*4;}
#define FLIP4(X) \
            "and r8, " X ", " X ", lsr #1\n\t" \
            "and r8, r8, " X ", lsr #2\n\t" \
            "and r8, r8, %[mask]\n\t" \
            "eor " X ", " X ", r8, lsr #1\n\t"
#define COPY4(L,S) \
            "1: " L " %[from]!, {r4-r7}\n\t" \
            FLIP4("r4") FLIP4("r5") FLIP4("r6") FLIP4("r7") \
            S " %[to]!, {r4-r7}\n\t" \
            "subs %[n], %[n], #1\n\t" \
            "bne 1b\n\t"
        if(direction>0)
            asm volatile(COPY4("ldmia","stmia") :[from] "+&r"(from),[to] "+&r"(to),[n] "+&r"(n)
                        :[mask] "r"(mask2):"r4","r5","r6","r7","r8","cc","memory");
        else
            asm volatile(COPY4("ldmdb","stmdb") :[from] "+&r"(from),[to] "+&r"(to),[n] "+&r"(n)
                        :[mask] "r"(mask2):"r4","r5","r6","r7","r8","cc","memory");
#undef COPY4
#undef FLIP4
    }
#else
    for(int n=0;n<vis-1;++n) {
        const int i=direction>0?n:vis-1-n;
        const Word *from=words+(28+(i+direction)*rowH)*32;
        Word *to=words+(28+i*rowH)*32;
        for(int j=0;j<rowH*32;++j) {
            Word v=from[j];
            to[j]=v^((v>>1)&(v>>2)&(v>>3)&mask);
        }
    }
#endif
    for(int n=0;n<vis-1;++n) {
        const int i=direction>0?n:vis-1-n;
        const int dst=28+i*rowH;
        // Scrollbar is screen-relative, not row-relative. Restore only its
        // three-pixel slot, without touching the assertion glyph at x=245.
        d->fillBand(UI_Display::scrollX,dst,3,rowH,
                    i&1 ? UI_COL_ALT_ROW : UI_COL_WHITE);
    }
    d->mark_dirty(0,28,255,28+vis*rowH-1);
    return true;
}
static void drawTableGrid(App &app, const App::Move *move) {
    auto *d = app.d;
    auto &b = *app.b;
    auto &c = b.cursor;
    int columns = b.width + (app.which >= 0);
    int w = 212 / columns;
    int assertSlot = -1;
    for (int j = b.count - 1; j >= 0; j--)
        if (b.rule[j].kind() == Assert) {assertSlot = j;break;}
    const bool rowValues = app.which >= 0 || assertSlot >= 0;
    if (!move) {
        d->fillBand(0, 14, 256, 14, UI_COL_ALT_ROW);
        d->draw_hline(0, 255, 27, UI_COL_BORDER);
        int hw = d->measure_text_px("#", 8);
        d->draw_text_raw(28 - hw, 17, 8, UI_COL_SECONDARY, -1, "#");
        d->draw_vline(31, 15, 27, UI_COL_GROUP);
        char hdr[24];
        for (int j = 0; j < columns; j++) {
            int x = 32 + j * w;
            if (j > 0)
                d->draw_vline(x, 15, 27, UI_COL_GROUP);
            bool isCalc = (j >= b.width);
            if (!isCalc) {
                if (b.unit[j][0] && strcmp(b.unit[j], "-") != 0)
                    snprintf(hdr, sizeof hdr, "%s(%s)", b.column[j], b.unit[j]);
                else
                    snprintf(hdr, sizeof hdr, "%s", b.column[j]);
            } else {
                snprintf(hdr, sizeof hdr, "%s", b.rule[app.which].name);
                drawMiniPill(d, x + 2, 15, 11, 11, "f", UI_COL_BORDER, UI_COL_WHITE, UI_COL_INK);
            }
            char tagged[96];
            const char *label = ensureUtf8Tag(hdr,tagged);
            int tw = d->measure_text_px(label, 8);
            int tx = tw < w - (isCalc ? 18 : 6) ? x + w - 4 - tw : x + (isCalc ? 15 : 3);
            drawTextSafe(d,tx,17,x+w-2-tx,8,UI_COL_INK,label);
        }
        if (assertSlot >= 0)
            d->draw_text_raw(245, 17, 8, UI_COL_MUTED, -1, "!");
    }
    const bool tray = c.pin || app.tableStats || app.blocked || app.message[0];
    const int vis = tray ? 5 : 7, rowH = tray ? 13 : 12;
    const int total = b.rows < Rows ? int(b.rows)+1 : int(Rows);
    const int oldFirst = app.tableFirst;
    app.tableFirst = keepVisible(app.tableFirst,c.row,total,vis);
    // A same-window move changes only the highlights of two raw cells.
    // A single-window scroll reuses the six retained rows, with only the
    // incoming row and old/new caret cells laid out again.
    const bool partial = move && oldFirst == app.tableFirst;
    const int shift = app.tableFirst-oldFirst;
    const bool moved = move && (shift==1 || shift==-1) &&
                       shiftTableRows(d,shift,vis,rowH);
    if (move && !partial && !moved) d->fillBand(0,28,256,vis*rowH,UI_COL_WHITE);
    const int first = app.tableFirst, textY = (rowH-8)/2;
    char a[20], v[32];
    for (int i = 0; i < vis; i++) {
        int r = first + i;
        int y = 28 + i * rowH;
        if (r > b.rows || r >= 256)
            break;
        const bool reused = partial || (moved && (shift>0 ? i<vis-1 : i>0));
        if (reused && r != move->previous && r != c.row) continue;
        bool excluded = b.excludedAt(r);
        int color = excluded ? UI_COL_MUTED : UI_COL_INK;
        if (!reused) {
            if (moved || (i & 1))
                d->fillBand(0, y, 256, rowH, i&1 ? UI_COL_ALT_ROW : UI_COL_WHITE);
            d->draw_vline(31, y, y + rowH - 1, UI_COL_GROUP);
            const unsigned id = r==b.rows ? b.nextId : b.ids[r];
            snprintf(a,sizeof a,excluded && id<1000 ? "(%u)" : r==b.rows && id<10000 ? "+%u" : "%u",id);
            if ((excluded && id>=1000) || (r==b.rows && id>=10000))
                d->draw_vline(0,y+1,y+rowH-2,UI_COL_MUTED);
            int idW = d->measure_text_px(a, 8);
            int idX = idW < 27 ? 28-idW : 1;
            d->draw_text_clipped(idX, y + textY, 31-idX, 8, color, -1, a);
            if (rowValues && (!moved || r!=c.row)) app.p.moveRow(b, r);
        }
        for (int j = 0; j < columns; j++) {
            int x = 32 + j * w;
            if (reused) {
                if (!(r == move->previous && j == move->col) && !(r == c.row && j == c.col)) continue;
                d->fillBand(x+1, y, w-1, rowH, (i & 1) ? UI_COL_ALT_ROW : UI_COL_WHITE);
            } else if (j > 0)
                d->draw_vline(x, y, y + rowH - 1, UI_COL_GROUP);
            bool ghost = (app.repeat && b.width > 1 && r == b.rows && b.rows > 0 && j == 0);
            const double raw = j<b.width ? (ghost ? b.cellAt(b.rows-1,0) : r<b.rows ? b.cellAt(r,j) : NAN) : app.p.values[app.which].n;
            int digits = w>=67?7:5;
            const char *s=j<b.width ? num(raw,v,digits) : show(app.p.values[app.which],v,digits);
            // Fit significant digits while retaining sign and exponent. Never
            // present a clipped numerical prefix as an actual measurement.
            if (isfinite(raw) && (j<b.width || app.p.values[app.which].state==OK)) {
                while (digits>2 && d->measure_text_px(s,8)>w-5)
                    s=num(raw,v,--digits);
                if (d->measure_text_px(s,8)>w-5) s="...";
            }
            if (r == c.row && j == c.col) {
                d->draw_rect(x + 1, y, w - 1, rowH, -1, UI_COL_SURFACE);
                d->draw_rect(x + 1, y + 1, 2, rowH - 2, -1, UI_COL_INK);
            }
            int cellCol = ghost ? UI_COL_MUTED : (strcmp(s, "--") == 0 ? UI_COL_MUTED : color);
            int vw = d->measure_text_px(s, 8);
            int vx = vw < w - 6 ? x + w - 4 - vw : x + 3;
            d->draw_text_clipped(vx, y + textY, x+w-2-vx, 8, cellCol, -1, s);
        }
        if (!reused && r < b.rows && assertSlot >= 0 && app.p.values[assertSlot].state == Limit)
            d->draw_text_raw(245, y + textY, 8, UI_COL_INK, -1, "!");
    }
    if (!partial) {
        d->drawListScroll(28,vis*rowH,total,vis,first);
        if (rowValues && (!moved || (shift>0 ? first+vis-1 : first)!=c.row))
            app.p.moveRow(b, c.row);
    }
}
void App::table(const Move *move) {
    auto &c = b->cursor;
    char a[64], v[32], tb[64];
    if (c.form) {
        snprintf(a, sizeof a, "#%u   %s", c.row < b->rows ? b->ids[c.row] : b->nextId,
                 localTitle(b->title, tb));
        if (b->excludedAt(c.row))
            snprintf(v, sizeof v, "(X) #%u", unsigned(b->reason[c.row]));
        drawTitleBand(d, a, b->excludedAt(c.row) ? v : UI_TR("Form", "表单"));
        const bool tray = c.pin || tableStats || blocked || message[0];
        const int rowH = tray ? 12 : 16;
        for (int i = 0; i < b->width; i++) {
            int y = 30 + i * rowH;
            drawRowFrame(d, y, rowH, i == c.col, (i & 1) != 0);
            if (b->unit[i][0] && strcmp(b->unit[i], "-") != 0)
                snprintf(a, sizeof a, "%s  %s", b->column[i], b->unit[i]);
            else
                snprintf(a, sizeof a, "%s", b->column[i]);
            const char *valS = c.row < b->rows ? num(b->cellAt(c.row, i), v, 10) : "--";
            int vw = d->measure_text_px(valS, 8);
            d->draw_text_raw(248 - vw, y + 3, 8, UI_COL_INK, -1, valS);
            drawTextSafe(d, 10, y, 232 - vw, 12, i == c.col ? UI_COL_INK : UI_COL_SECONDARY, a);
        }
        if (which >= 0) {
            int y = 30 + b->width * rowH;
            if (y + rowH <= (tray ? 94 : 112)) {
                drawRowBadge(d, y, b->rule[which], p.values[which]);
                const char *valS = show(p.values[which], v);
                int vw = d->measure_text_px(valS, 8);
                d->draw_text_raw(248 - vw, y + 3, 8, UI_COL_INK, -1, valS);
                drawTextSafe(d, 25, y, 217 - vw, 12, UI_COL_SECONDARY, b->rule[which].expr);
            }
        }
    } else
        drawTableGrid(*this, move);
    if (move) {
        if (move->shifted == shifted() && (move->previous < b->rows) == (c.row < b->rows)) return;
        nextBand(d);
    }
    if (tableStats && !message[0] && !blocked && !move)
        drawTableStatsTray(*this);
    if (blocked)
        keys("", "", "", "", UI_TR("Retry", "重试"));
    else {
        const bool sh=shifted(), writable=!b->readonly;
        keys(sh ? UI_TR("Fav","常用") : writable ? UI_TR("Tools","操作") : UI_TR("Export","导出"),
             writable ? UI_TR("Edit","编辑") : "",
             writable ? (sh ? (which>=0 ? UI_TR("Col","计算列") : "") : c.row<b->rows ? UI_TR("Mask","暂排") : "") : "",
             sh ? (tableStats ? UI_TR("Rows","记录") : UI_TR("Stats","统计")) : output()>=0 ? UI_TR("Pin","盯住") : "",
             UI_TR("Save","保存"));
    }
}
__attribute__((noinline)) void App::drawCaseInputs(int visCols) {
    const int cols[3] = {70,132,194};
    const int n = caseInputRows(visCols);
    const int last = n ? ((n - 1)/4)*4 : 0;
    if (caseInputScroll > last) caseInputScroll = last;
    unsigned ord = 0;
    int row = 0;
    char value[32], foot[32];
    for (unsigned i = 0; i < b->count && ord < MaxCaseParams; i++) {
        const auto &r = b->rule[i];
        if (r.kind() != Param) continue;
        const unsigned at = ord++;
        if (!showCaseParam(at, visCols)) continue;
        const int visible = row++ - caseInputScroll;
        if (visible < 0) continue;
        if (visible >= 4) break;
        const int y = 27 + visible * 16;
        if (visible & 1) d->fillBand(0,y,256,16,UI_COL_ALT_ROW);
        drawTextSafe(d,6,y + (r.unit[0] ? 0 : 4),58,8,UI_COL_SECONDARY,r.name);
        if (r.unit[0]) drawTextSafe(d,6,y+8,58,8,UI_COL_MUTED,r.unit);
        for (int j = 0; j < visCols; j++) {
            const int ci = caseScroll + j;
            const double number = caseParamValue(unsigned(ci), at);
            const char *text = isfinite(number) ? num(number,value,5) : "n/a";
            const int width = d->measure_text_px(text,8);
            d->draw_vline(cols[j]-4,y,y+15,UI_COL_GROUP);
            drawTextSafe(d,cols[j]+(width<52?52-width:0),y+4,52,8,
                         isfinite(number) && ci == caseSel ? UI_COL_INK : UI_COL_MUTED,text);
        }
    }
    if (!n) drawCardRow(d,2,caseDiffOnly ? UI_TR("No changed inputs", "参数无差异") : UI_TR("No captured inputs", "无已记录参数"));
    const int end = caseInputScroll+4 < n ? caseInputScroll+4 : n;
    snprintf(foot,sizeof foot,UI_TR("%d-%d/%d Up/Dn", "%d-%d/%d 上下"),n ? caseInputScroll+1:0,end,n);
    UI_Chrome::descriptionBand(d,foot,UI_TR("SH+F4 Output", "SH+F4 结果"));
    const bool sh=shifted(), writable=!b->readonly && !blocked;
    keys(blocked ? "" : sh ? UI_TR("Fav","常用") : writable && b->caseCount()<MaxCases ? UI_TR("Save","记案") : "",
         writable ? UI_TR("Name","改名") : "", writable ? UI_TR("Del","删除") : "",
         sh ? (caseInputs ? UI_TR("Output","结果") : UI_TR("Inputs","参数")) : caseDiffOnly ? UI_TR("All","全部") : UI_TR("Diff","对比"),
         blocked ? UI_TR("Retry","重试") : writable && caseApplicable(*b,unsigned(caseSel)) ? UI_TR("Load","载入") : "", UI_TR("Page", "回页"));
}
void App::casesView() {
    auto *ct = b->caseTable;
    int total = ct ? ct->count : 0;
    if (total == 0) {
        drawCardRow(d, 2, UI_TR("No scenarios saved yet", "暂无已保存方案"), nullptr, true);
        drawCardRow(d, 3, UI_TR("Press F1 to snapshot all params", "按 F1 记录当前全部参数与输出"));
        UI_Chrome::descriptionBand(d, UI_TR("Compare up to 8 scenarios", "最多保存对比 8 组方案"),
                                   UI_TR("F1 save", "F1 记案"));
        keys(blocked ? "" : shifted() ? UI_TR("Fav","常用") : !b->readonly ? UI_TR("Save","记案") : "", "", "", "", blocked ? UI_TR("Retry","重试") : "", UI_TR("Page", "回页"));
        return;
    }
    int visCols = total - caseScroll;
    if (visCols > 3)
        visCols = 3;
    if (visCols < 1)
        visCols = 1;
    // Header y=14..26
    d->fillBand(0, 14, 256, 13, UI_COL_ALT_ROW);
    d->draw_hline(0, 255, 26, UI_COL_BORDER);
    drawTextSafe(d, 6, 14, 60, 12, UI_COL_SECONDARY, caseInputs ? UI_TR("Inputs", "参数") : UI_TR("Outputs", "结果"));
    const int colX[3] = {70, 132, 194};
    for (int j = 0; j < visCols; j++) {
        int ci = caseScroll + j;
        d->draw_vline(colX[j] - 4, 15, 92, UI_COL_GROUP);
        drawTextSafe(d, colX[j], 14, 56, 12, ci == caseSel ? UI_COL_INK : UI_COL_SECONDARY,
                     ct->items[ci].name);
    }
    if (caseInputs) {
        drawCaseInputs(visCols);
        return;
    }
    // Collect displayable rows (up to 4 watched outputs + Pass/Fail row)
    int rowIdx = 0;
    char lbl[20], v[32];
    for (int w = 0; w < MaxCaseWatch && rowIdx < 4; w++) {
        uint8_t sl = ct->watchSlot[w];
        if (sl >= b->count)
            continue;
        if (caseDiffOnly && visCols > 1) {
            double ref = ct->items[caseScroll].outputs[w];
            const uint32_t rev = ct->items[caseScroll].revision;
            bool same = ct->items[caseScroll].rules == b->rules && isfinite(ref);
            for (int j = 1; j < visCols; j++) {
                const auto &item = ct->items[caseScroll+j];
                if (item.rules != b->rules || !isfinite(item.outputs[w]) || item.outputs[w] != ref ||
                    (b->width && item.revision != rev))
                    same = false;
            }
            if (same)
                continue;
        }
        int y = 27 + rowIdx * 13;
        if (rowIdx & 1)
            d->fillBand(0, y, 256, 13, UI_COL_ALT_ROW);
        for (int j = 0; j < visCols; j++)
            d->draw_vline(colX[j] - 4, y, y + 12, UI_COL_GROUP);
        snprintf(lbl, sizeof lbl, "%s", b->rule[sl].name);
        drawTextSafe(d, 6, y, 58, 12, UI_COL_SECONDARY, lbl);
        for (int j = 0; j < visCols; j++) {
            int ci = caseScroll + j;
            const auto &item = ct->items[ci];
            if (item.rules != b->rules || !isfinite(item.outputs[w]))
                copy(v,"n/a");
            else {
                num(item.outputs[w], v, 5);
                if (b->width && item.revision != b->revision) {
                    // Historical value, not silently recomputed for today's data.
                    const size_t len = strlen(v);
                    if (len + 1 < sizeof v) {
                        memmove(v + 1, v, len + 1);
                        v[0] = '~';
                    }
                }
            }
            int vw = d->measure_text_px(v, 8);
            d->draw_text_raw(colX[j] + 52 - vw, y + 3, 8, ci == caseSel ? UI_COL_INK : UI_COL_SECONDARY, -1,
                             v);
        }
        rowIdx++;
    }
    // A signed aggregate verdict covers every active assertion, not the
    // legacy first-eight pass bits. Legacy data is explicitly unknown.
    unsigned aCnt = 0;
    for (unsigned i = 0; i < b->count; ++i)
        if (b->rule[i].kind() == Assert) ++aCnt;
    int vy = 27 + rowIdx * 13;
    if (vy + 13 <= 93) {
        d->fillBand(0, vy, 256, 13, UI_COL_ALT_ROW);
        drawTextSafe(d, 6, vy, 58, 12, UI_COL_SECONDARY, UI_TR("Check", "校验"));
        for (int j = 0; j < visCols; ++j) {
            int ci = caseScroll + j;
            d->draw_vline(colX[j] - 4, vy, vy + 12, UI_COL_GROUP);
            const auto &item = ct->items[ci];
            const CaseVerdict status = item.verdict();
            if (item.rules != b->rules)
                drawTextSafe(d, colX[j]+14, vy+1, 38, 12, UI_COL_MUTED, "n/a");
            else if (!aCnt || status == CaseNoChecks)
                drawTextSafe(d, colX[j]+14, vy+1, 38, 12, UI_COL_MUTED, "--");
            else if (b->width && item.revision != b->revision) {
                const char *past = status == CasePass ? "~OK" : status == CaseFail ? "~!" : "~?";
                drawTextSafe(d, colX[j]+14, vy+1, 38, 12, UI_COL_MUTED, past);
            } else if (status == CasePass) {
                drawTextSafe(d, colX[j]+10, vy+1, 42, 12, UI_COL_SECONDARY, UI_TR("OK", "符合"));
            } else if (status == CaseFail) {
                d->draw_round_rect(colX[j]-1, vy, 54, 13, UI_COL_INK, UI_COL_WHITE);
                drawTextSafe(d, colX[j]+4, vy+1, 46, 12, UI_COL_INK, UI_TR("! Fail", "!越界"));
            } else {
                drawTextSafe(d, colX[j]+14, vy+1, 38, 12, UI_COL_MUTED, UI_TR("?", "未知"));
            }
        }
    }
    char foot[64];
    const auto &selected = ct->items[caseSel < total ? caseSel : 0];
    const uint16_t rowId = selected.verdictRowId();
    bool past = false;
    for (int j = 0; j < visCols; ++j)
        past |= b->width && ct->items[caseScroll + j].revision != b->revision;
    if (rowId)
        snprintf(foot, sizeof foot, "%s #%u (%d/%d)", past ? "~" : selected.name, unsigned(rowId), caseSel+1, total);
    else
        snprintf(foot, sizeof foot, "%s (%d/%d) %s", selected.name, caseSel+1, total,
                 caseDiffOnly ? UI_TR("diff", "仅差") : "");
    UI_Chrome::descriptionBand(d, past && !rowId ? UI_TR("~ Other revision", "~ 其他版本") : foot,
                               rowId ? UI_TR("Row check", "单行校验") : UI_TR("SH+F4 Inputs", "SH+F4 参数"));
    const bool sh=shifted(), writable=!b->readonly && !blocked;
    keys(blocked ? "" : sh ? UI_TR("Fav","常用") : writable && b->caseCount()<MaxCases ? UI_TR("Save","记案") : "",
         writable ? UI_TR("Name","改名") : "", writable ? UI_TR("Del","删除") : "",
         sh ? (caseInputs ? UI_TR("Output","结果") : UI_TR("Inputs","参数")) : caseDiffOnly ? UI_TR("All","全部") : UI_TR("Diff","对比"),
         blocked ? UI_TR("Retry","重试") : writable && caseApplicable(*b,unsigned(caseSel)) ? UI_TR("Load","载入") : "",
         UI_TR("Page", "回页"));
}
void App::packs(const Move *move) {
    // Filter and page indicator live in the title bar; all seven rows are documents.
    static const char *const builtEn[BuiltInCount] = {
        "Calculus & Roots", "Periodic & Chem", "Lab Fit & Stats", "RC & E24 Design", "Matrix, Uncert & Py"};
    static const char *const builtZh[BuiltInCount] = {
        "函数微积分与求解", "元素周期表与化学", "实验拟合与统计", "RC滤波与容差", "矩阵、不确定度与插件"};
    static const uint8_t builtDom[BuiltInCount] = {DomMath, DomResearch, DomResearch, DomEE, DomPlugin};
    int n = filteredPackCount();
    const bool searching = *packQuery;
    if (!n)
        drawCardRow(d, 2, searching ?
                    (packScan.partial ? UI_TR("Search incomplete","查找未完成") :
                                        UI_TR("No matching filename","未找到文件名")) :
                    packDomain == FavDomain ?
                    UI_TR("No favorites - F3 for all", "暂无常用，F3返回全部") :
                    UI_TR("No packs in category", "当前分类暂无活页"));
    const bool tray = blocked || message[0] || searching;
    const int rows = tray ? 6 : LibraryPageRows, rowH = tray ? 13 : 14;
    const int base = (pack / LibraryPageRows) * LibraryPageRows;
    int start = base;
    if (pack >= start+rows) start = pack-rows+1;
    const bool partial = move && start == packFirst;
    if (move && !partial) d->fillBand(0,14,256,98,UI_COL_WHITE);
    packFirst = start;
    packShown = n>start ? n-start : 0;
    if (packShown > rows) packShown = rows;
    if (packShown > base+LibraryPageRows-start) packShown = base+LibraryPageRows-start;
    for (int i = 0; i < packShown; i++) {
        if (partial && (move->previous == pack || (start+i != pack && start+i != move->previous))) continue;
        int rawIdx = filteredPackAt(start + i);
        if (rawIdx < 0)
            break;
        int y = 14 + i * rowH;
        bool sel = (start + i == pack);
        if (partial) d->fillBand(0,y,256,rowH,UI_COL_WHITE);
        drawRowFrame(d, y, rowH, sel, (i % 2) != 0);
        UI_Chrome::indexStyled(d, 7, y + 1, char('1' + start+i-base), sel);
        const char *name = "";
        uint8_t dom = DomAll, origin = 0;
        char tb[64];
        if (rawIdx < int(BuiltInCount)) {
            name = ui_language_zh ? builtZh[rawIdx] : builtEn[rawIdx];
            dom = builtDom[rawIdx];
            origin = 0;
        } else {
            const auto &pe = packList[rawIdx - BuiltInCount];
            name = !searching && pe.title[0] ? localTitle(pe.title, tb) : strrchr(pe.path, '/') + 1;
            dom = pe.domain;
            origin = pe.origin;
        }
        const char *srcTxt = origin == MissingPackOrigin ? UI_TR("File", "离线") :
                             origin == 3 ? UI_TR("Saved", "存档") :
                             origin == 2 ? "Py" : origin == 1 ? "USB" : UI_TR("ROM", "内置");
        bool srcZh = ui_language_zh && origin != 1 && origin != 2;
        int sw = origin == 2 ? 18 : origin == 1 ? 24 :
                 srcZh ? 28 : origin == 3 ? 32 : origin == MissingPackOrigin ? 28 : 22;
        int sx = 249 - sw;
        drawMiniPill(d, sx, y, sw, 13, srcTxt, UI_COL_BORDER, UI_COL_WHITE, UI_COL_SECONDARY, srcZh);
        const char *dl = domainName(dom);
        int dtw = 0;
        if (!searching && (packDomain == DomAll || packDomain == FavDomain)) {
            dtw = d->measure_text_px(dl, ui_language_zh ? 12 : 8);
            drawTextSafe(d, sx - dtw - 4, ui_language_zh ? y : y + 3, dtw + 2, ui_language_zh ? 12 : 8,
                         UI_COL_MUTED, dl);
        }
        bool fav = isFavoritePack(rawIdx);
        int tx = 22;
        if (fav) {
            d->draw_text_raw(tx, y + 3, 8, UI_COL_INK, -1, "*");
            tx += 7;
        }
        drawTextSafe(d, tx, y, sx - dtw - 10 - tx, 12, sel ? UI_COL_INK : UI_COL_SECONDARY, name);
    }
    if (searching && !message[0] && (!move || !partial)) {
        // Every shown result is a known matching filename; never claim
        // that a partial scan or a 32-match prefix is the full result set.
        const char *state = packScan.partial ?
            (packScan.stopped ? UI_TR("Stopped","已停止") : UI_TR("Partial","不完整")) :
            packScan.more ? UI_TR("32+ Narrow","32+ 缩小") : nullptr;
        char count[20];
        snprintf(count,sizeof count,UI_TR("%d files","%d 个文件"),n);
        UI_Chrome::descriptionBand(d,packQuery,state ? state : count,packScan.partial);
    }
    const bool selectedFavorite = n > 0 && isFavoritePack(filteredPackAt(pack));
    if (move) {
        if (move->shifted == shifted() && selectedFavorite == isFavoritePack(filteredPackAt(move->previous))) return;
        nextBand(d);
    }
    if (blocked)
        keys("", "", "", "", UI_TR("Retry", "重试"), UI_TR("Page","回页"));
    else if (shifted())
        keys(UI_TR("Fav", "常用"), "USB", searching || packDomain==FavDomain ? UI_TR("All", "全部") : UI_TR("Only F", "仅常用"), UI_TR("Capture", "收入"),
             UI_TR("Find","查找"), UI_TR("Page", "回页"));
    else
        keys(UI_TR("New", "新建"), UI_TR("Sync", "同步"), searching ? UI_TR("All","全部") : UI_TR("Filter", "分类"),
             n && !favorites.blocked ? (selectedFavorite ? UI_TR("Unfav", "取消") : UI_TR("Fav", "常用")) : "",
             n ? UI_TR("Open", "打开") : "", UI_TR("Page", "回页"));
}
static bool coordinate(double a, double lo, double hi, int span, int &x) {
    if (!isfinite(a) || !(hi > lo))
        return false;
    double z = (a - lo) / (hi - lo);
    if (!(z >= 0 && z <= 1))
        return false;
    x = int(z * span + .5);
    return true;
}
static void fmtBound(double v, char (&buf)[16]) {
    if (!isfinite(v)) {
        copy(buf, "--");
        return;
    }
    char t[32];
    calc_decimal::format(t, v, 3);
    strncpy(buf, t, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
}
// Only the selected point needs both decimal conversion buffers. Keep them
// out of the sampling loop's stack frame (the sheet paint owner is budgeted
// at 384 B). There is no global or shared scratch space.
static __attribute__((noinline)) void traceLegend(char (&out)[64],unsigned id,double x,double y) {
    char a[32], b[32];
    snprintf(out,sizeof out,"#%u x=%s y=%s",id,num(x,a,5),num(y,b,5));
}
void App::scatterLegend(const char *value) {
    char total[32];
    snprintf(total,sizeof total,UI_TR("OK/EX n=%u", "有效/排 n=%u"),unsigned(b->rows));
    UI_Chrome::descriptionBand(d,*value ? value : "--",total);
}

// Only drive's trace-only transition can request this patch. Every forced,
// external or model-changing paint instead reconstructs the cached base.
bool App::paintScatterTrace() {
    if (!scatter || !d->hasBuffer()) return false;
    if (scatter->row==trace) return true;
    d->beginFrame();
    scatter->restore(d);
    nextBand(d);
    scatter->draw(d,b->rows,unsigned(trace));
    nextBand(d);
    char value[64]={};
    if (scatter->mark.x) {
        double y;
        if (b->width>=2) y=b->cellAt(trace,1);
        else {
            p.moveRow(*b,trace);
            y=p.values[which].n;
            p.moveRow(*b,b->cursor.row);
        }
        traceLegend(value,b->ids[trace],b->cellAt(trace,0),y);
    }
    scatterLegend(value);
    d->endFrame();
    return true;
}

void App::drawPlot() {
    int fnSlot=plotFn;
    bool fn=fnSlot>=0;
    const bool computedData = !fn && b->width<2 && which>=0;
    // run/drive establish the current values before paint. The book and
    // cursor do not change during this frame, including between samples.
    if (fn) p.updating=true;
    double xl = INFINITY, xh = -INFINITY, yl = INFINITY, yh = -INFINITY;
    if (fn) {
        if (plotHi > plotLo) {
            xl = plotLo;
            xh = plotHi;
        } else {
            computePlotRange(fnSlot, xl, xh);
        }
    }
    unsigned count = fn ? 121 : b->rows;
    ScatterTrace *cache=nullptr;
    if (!fn && count) {
        if (!scatter) scatter=static_cast<ScatterTrace *>(malloc(sizeof(ScatterTrace)));
        cache=scatter;
        if (cache) memset(cache->points,0,count*sizeof(cache->points[0]));
    }
    // Only cache expensive ordinates. No persistent/stack buffer and no new
    // failure mode: under memory pressure the second pass recomputes them.
    double *ys=(fn || computedData) ? static_cast<double *>(malloc(count*sizeof(double))) : nullptr;
    char s[64];
    s[0] = 0;
    const int x0 = 40, xSpan = 207, yBot = 81, ySpan = 63;
    for (int pass = 0; pass < 2; pass++) {
        int px = 0, py = 0;
        bool prev = false;
        for (unsigned i = 0; i < count; i++) {
            double x = fn ? xl + (xh - xl) * (i / 120.0) : b->cellAt(i, 0), y = NAN;
            if (ys && pass) y = ys[i];
            else {
                if (fn) y=p.evaluate(*b,fnSlot,b->cursor.row,x).n;
                else if (computedData) {p.moveRow(*b,i); y=p.values[which].n;}
                else if (b->width>=2) y=b->cellAt(i,1);
                if (ys) ys[i]=y;
            }
            if (!isfinite(x) || !isfinite(y)) {
                prev = false;
                continue;
            }
            if (!pass) {
                if (!fn) {
                    xl = fmin(xl, x);
                    xh = fmax(xh, x);
                }
                yl = fmin(yl, y);
                yh = fmax(yh, y);
                continue;
            }
            int u, t;
            if (!coordinate(x, xl, xh, xSpan, u) || !coordinate(y, yl, yh, ySpan, t))
                continue;
            u += x0;
            t = yBot - t;
            if (prev && fn && abs(t - py) < 48)
                d->draw_line(px, py, u, t, UI_COL_INK);
            if (!fn) {
                d->draw_rect(u - 2, t - 2, 5, 5, UI_COL_INK,
                             b->excludedAt(i) ? UI_COL_WHITE : UI_COL_SECONDARY);
                if (cache) cache->points[i]={uint8_t(u),uint8_t(t)};
                if (int(i) == trace) {
                    if (!cache) d->draw_rect(u - 4, t - 4, 9, 9, UI_COL_INK, -1);
                    traceLegend(s,unsigned(b->ids[i]),x,y);
                }
            }
            px = u;
            py = t;
            prev = true;
        }
        if (!pass) {
            if (!(xh > xl)) {
                double center=isfinite(xl)&&isfinite(xh)?xl:0;
                double pad=fmax(1.,fabs(center)*.1);xl=center-pad;xh=center+pad;
            }
            if (!(yh > yl) || !isfinite(yl) || !isfinite(yh)) {
                double center=isfinite(yl)&&isfinite(yh)?yl:0;
                double pad=fmax(1.,fabs(center)*.1);yl=center-pad;yh=center+pad;
            } else {
                double span = yh - yl;
                yl -= span * 0.10;
                yh += span * (fn ? 0.22 : 0.12);
            }
            d->draw_rect(x0, yBot - ySpan, xSpan + 1, ySpan + 1, UI_COL_GROUP, -1);
            int t;
            if (coordinate(0, yl, yh, ySpan, t))
                d->draw_hline(x0, x0 + xSpan, yBot - t, UI_COL_BORDER);
            if (coordinate(0, xl, xh, xSpan, t))
                d->draw_vline(x0 + t, yBot - ySpan, yBot, UI_COL_BORDER);
        }
    }
    free(ys);
    if (computedData) p.moveRow(*b,b->cursor.row);
    if (fn) p.updating=false;
    char b0[16], b1[16];
    fmtBound(yh, b0);
    int yhw = d->measure_text_px(b0, 8);
    d->draw_text_clipped(x0 - 3 - yhw < 1 ? 1 : x0 - 3 - yhw, yBot - ySpan, x0 - 3, 8, UI_COL_MUTED, -1, b0);
    fmtBound(yl, b1);
    int ylw = d->measure_text_px(b1, 8);
    d->draw_text_clipped(x0 - 3 - ylw < 1 ? 1 : x0 - 3 - ylw, yBot - 6, x0 - 3, 8, UI_COL_MUTED, -1, b1);
    fmtBound(xl, b0);
    d->draw_text_raw(x0, 85, 8, UI_COL_MUTED, -1, b0);
    fmtBound(xh, b1);
    int xhw = d->measure_text_px(b1, 8);
    d->draw_text_raw(x0 + xSpan - xhw, 85, 8, UI_COL_MUTED, -1, b1);
    if (fn) {
        char v[32];
        int aIdx=plotParam;
        if (aIdx >= 0 && aIdx < b->count && b->rule[aIdx].kind() == Param)
            snprintf(s,sizeof s,"%s(x) %s=%s",b->rule[fnSlot].name,b->rule[aIdx].name,num(b->rule[aIdx].value,v,4));
        else
            snprintf(s, sizeof s, "%s(x)", b->rule[fnSlot].name);
        int pw = d->measure_text_px(s, 8) + 6;
        d->draw_round_rect(x0 + xSpan - pw - 2, yBot - ySpan + 2, pw, 10, UI_COL_BORDER, UI_COL_WHITE);
        d->draw_text_raw(x0 + xSpan - pw + 1, yBot - ySpan + 4, 8, UI_COL_INK, -1, s);
        snprintf(s, sizeof s, "[%s,%s]", b0, b1);
        UI_Chrome::descriptionBand(d, s, b->rule[fnSlot].name);
    } else {
        if (cache) cache->draw(d,count,unsigned(trace));
        scatterLegend(s);
    }
    keys("", "", "", fn ? "2D" : "", fn ? "" : UI_TR("Row", "回行"));
}
static __attribute__((noinline)) void drawUncertainty(App &app) {
    auto *d=app.d;
    const auto &r=app.uncertaintyResult;
    const auto &output=app.b->rule[r.outputSlot];
    char v[32], s[64], share[20];
    const char *base=UI_TR("Independent inputs / linear RSS","独立输入 · 一阶合成");
    drawTitleBand(d, app.uncertaintyDetail ? UI_TR("Uncertainty contributions","不确定度贡献") :
                  UI_TR("Uncertainty estimate","不确定度估算"),output.name);
    if (app.uncertaintyDetail) {
        for (unsigned i=0;i<r.count;++i) {
            const auto &t=r.terms[i];
            snprintf(s,sizeof s,"%s  %s",app.b->rule[t.inputSlot].name,num(t.contribution,v,4));
            if (r.combined>0)
                snprintf(share,sizeof share,"%u.%u%%",unsigned(t.sharePermille/10),unsigned(t.sharePermille%10));
            else
                snprintf(share,sizeof share,"--");
            drawCardRow(d,i+1,s,share,false);
        }
        UI_Chrome::descriptionBand(d,r.combined>0?UI_TR("Variance share = 100.0%","方差占比合计 100.0%"):
                                   UI_TR("All contributions zero","贡献全为零"), UI_TR("F2 summary","F2 总览"));
    } else {
        snprintf(s,sizeof s,"%s %s",num(r.nominal,v,6),output.unit);
        drawCardRow(d,1,UI_TR("Estimated y","估计值 y"),s,true);
        snprintf(s,sizeof s,"%s %s",num(r.combined,v,4),output.unit);
        drawCardRow(d,2,UI_TR("Combined u","合成 u"),s);
        snprintf(s,sizeof s,"%s %s",num(r.expanded,v,4),output.unit);
        drawCardRow(d,3,UI_TR("Expanded U","扩展 U"),s);
        snprintf(s,sizeof s,"k = %s",num(r.factor,v,4));
        drawCardRow(d,4,s,r.nonlinear?UI_TR("Nonlinear!","非线性!"):UI_TR("First order","一阶"));
        UI_Chrome::descriptionBand(d,r.nonlinear?UI_TR("Nonlinear: approximation only","非线性 · 仅为估算"):base,
                                   UI_TR("F5 store u only","F5 仅存 u"));
    }
    app.keys("",app.uncertaintyDetail?UI_TR("Total","总览"):UI_TR("Share","占比"),"","",
             UI_TR("Use u","存 u"),UI_TR("Cancel","放弃"));
}

static __attribute__((noinline)) void drawDialogV3(App &app) {
    auto *d = app.d;
    auto &b = *app.b;
    char s[72], v[32], w[32];
    const char *accept = UI_TR("Apply", "采用"), *back = UI_TR("Cancel", "放弃");
    const char *prevHint = UI_TR("Preview / unsaved", "预览 · 尚未写入");
    switch (app.mode) {
    case PackFind:
        drawTitleBand(d,UI_TR("Find filename","按文件名查找"),app.alphaLock?"abc":"123");
        drawCardRow(d,1,UI_TR("Both /packs and /sheets","查找外置卡和存档"));
        drawEditBox(d,48,app.draft);
        drawCardRow(d,4,UI_TR("Case insensitive; narrow if 32+","不分大小写，过多请缩小"));
        UI_Chrome::descriptionBand(d,UI_TR("Search by filename, not title","不搜索活页正文"));
        app.keys("_","-",app.alphaLock?"123":"abc",UI_TR("Clear","清空"),
                 *app.draft?UI_TR("Find","查找"):"",back);
        return;
    case PackDelete: {
        drawTitleBand(d,UI_TR("Delete original file?","删除外置原件？"),"");
        char first[39], second[64];
        snprintf(first,sizeof first,"%.37s",app.file);
        copy(second,app.file+(strlen(app.file)>37?37:strlen(app.file)));
        drawCardRow(d,1,first,nullptr,true);
        if (*second) drawCardRow(d,2,second);
        drawCardRow(d,4,UI_TR("Cannot undo file deletion","删除文件不可撤回"));
        UI_Chrome::descriptionBand(d,UI_TR("F5 delete this file","F5 删除此文件"),UI_TR("F6 back","F6 返回"),true);
        app.keys("","","","",UI_TR("Delete","删除"),back);
        return;
    }
    case AddSub: {
        drawTitleBand(d, UI_TR("Choose block type", "选择子类型"), UI_TR("Number key", "数字选择"));
        const char *lbl[4] = {"", "", "", ""};
        const char *desc[4] = {"", "", "", ""};
        if (app.subMenuKind == 4) {
            lbl[0] = UI_TR("Section (#)", "分节标题 (#)");
            lbl[1] = UI_TR("Note", "单行短注");
            desc[0] = UI_TR("Collapsible section header", "可收放分节标题");
            desc[1] = UI_TR("Short inline note", "单行说明短注");
        } else if (app.subMenuKind == 6) {
            lbl[0] = UI_TR("Computed column", "表计算列");
            lbl[1] = UI_TR("Inline matrix (M1-M9)", "内联矩阵 (M1-M9)");
            desc[0] = UI_TR("Formula evaluated per table row", "按数据表逐行计算");
            desc[1] = UI_TR("<=5x5 matrix synced with M1-M9", "同步 M1-M9 的内联矩阵");
        } else if (app.subMenuKind == 7) {
            lbl[0] = UI_TR("2D Plot strip", "2D 绘图块");
            lbl[1] = UI_TR("3D Surface strip", "3D 曲面块");
            lbl[2] = UI_TR("Solver strip", "求解器回写块");
            desc[0] = UI_TR("Inline curve + jump to 2D Plot", "页内预览并跳原生 2D 绘图");
            desc[1] = UI_TR("Jump to native 3D surface", "跳原生 3D 曲面视图");
            desc[2] = UI_TR("Find roots and adopt result", "区间求根并回写结果");
        } else if (app.subMenuKind == 8) {
            lbl[0] = UI_TR("7-Model Fit", "7模型拟合");
            lbl[1] = UI_TR("Stat test (t/ANOVA)", "假设检验 (t/ANOVA)");
            lbl[2] = UI_TR("CAS symbolic", "CAS 符号块");
            lbl[3] = UI_TR("Uncertainty", "不确定度");
            desc[0] = UI_TR("Compare 7 regression models", "对比 7 种拟合模型与 R2");
            desc[1] = UI_TR("1-samp, Welch, paired t / ANOVA", "单/双样本 t 与方差分析");
            desc[2] = UI_TR("Symbolic diff, int, solve, limit", "符号求导、积分、求解与极限");
            desc[3] = UI_TR("Match input P with uP", "按参数 P 与 uP 配对");
        } else {
            lbl[0] = UI_TR("Circuit / E24 / Bode", "电路 / E24 / Bode");
            lbl[1] = UI_TR("FFT peak", "FFT 频谱峰值");
            lbl[2] = UI_TR("MicroPython (.py)", "Python 多输出插件");
            lbl[3] = UI_TR("Periodic table", "元素周期表");
            desc[0] = UI_TR("E24 match, Bode gain, UART", "E24 电阻匹配与 Bode 频响");
            desc[1] = UI_TR("Hann / Rect windowed peak", "Hann/矩形窗主峰频率");
            desc[2] = UI_TR("Run trusted /packs/*.py script", "手动运行 /packs/ 下脚本");
            desc[3] = UI_TR("118-element chart; bind Z,Ar", "118 元素周期表，可绑定 Z,Ar");
        }
        for (int i = 0; i < 4; i++) {
            if (!*lbl[i]) continue;
            bool sel = (app.addSubChoice == i);
            int y = 30 + i * 16;
            drawRowFrame(d, y, 15, sel, (i % 2) != 0);
            UI_Chrome::indexStyled(d, 7, y + 1, char('1' + i), sel);
            drawTextSafe(d, 24, y + 1, 224, 12, sel ? UI_COL_INK : UI_COL_SECONDARY, lbl[i]);
        }
        UI_Chrome::descriptionBand(d, desc[app.addSubChoice < 4 ? app.addSubChoice : 0]);
        app.keys("", "", "", "", UI_TR("Insert", "插入"), back);
        return;
    }
    case CaseRename:
        drawTitleBand(d, UI_TR("Rename scenario", "重命名方案"), "A-Z");
        drawEditBox(d, 46, app.draft);
        UI_Chrome::descriptionBand(d, prevHint);
        app.keys(UI_TR("Space", "空格"), app.alphaLock ? UI_TR("Unlock", "解锁") : UI_TR("Lock", "锁定"), "",
                 UI_TR("Clear", "清空"), accept, back);
        return;
    case ReportMenu: {
        using M = datum::MenuMetrics;
        const char *labels[] = {UI_TR("Complete sheet", "完整活页"), UI_TR("Markdown report", "Markdown 报告"),
                                UI_TR("LaTeX report", "LaTeX 报告"), UI_TR("CSV raw observations", "CSV 原始观测"),
                                UI_TR("CSV calculated results", "CSV 计算结果")};
        const char *types[] = {".dnb.md", ".md", ".tex", ".csv", "_calc.csv"};
        for (unsigned i=0, count=reportMenuCount(b); i<count; ++i)
            datum::StandardMenu::drawRow(d, M::marginX, M::rowAt(i), M::col1W,
                                         i==app.reportFmtSel, char('1'+i), labels[i], types[i]);
        const char *hint = app.reportFmtSel == 0 ? UI_TR("Rules, data, cases", "公式、数据、方案") :
                           app.reportFmtSel == 3 ? UI_TR("ID, exclusions, units", "编号、暂排、单位") :
                           app.reportFmtSel == 4 ? UI_TR("Per-row values & checks", "逐行计算与核验") :
                                                  UI_TR("Summary only", "仅计算结果");
        UI_Chrome::descriptionBand(d, hint, UI_TR("No overwrite", "不覆盖文件"));
        app.keys("", "USB", "", "", UI_TR("Export", "导出"), back);
        return;
    }
    case MatView: {
        auto *m = app.matBuf ? app.matBuf : b.matrixAt(unsigned(b.cursor.focus));
        if (!m) {
            drawCardRow(d, 2, UI_TR("No matrix data", "无矩阵数据"));
            app.keys();
            return;
        }
        const bool linked = m->slot >= 1 && m->slot <= 9;
        snprintf(s, sizeof s, linked ? "%ux%u M%u" : "%ux%u", unsigned(m->rows), unsigned(m->cols), unsigned(m->slot));
        drawTitleBand(d, b.rule[b.cursor.focus].name, s);
        const int rowH = m->rows > 4 ? 12 : 14;
        for (unsigned r = 0; r < m->rows; ++r) {
            int y = 28 + int(r)*rowH;
            int cw = 226 / m->cols;
            for (unsigned cc = 0; cc < m->cols; ++cc) {
                int x = 14 + int(cc)*cw;
                unsigned idx = r*m->cols + cc;
                if (int(idx) == app.matCursor)
                    d->draw_rect(x, y, cw-2, rowH-1, -1, UI_COL_SURFACE);
                int digits = 5;
                const char *shown = num(m->values[idx], v, digits);
                while (digits > 2 && d->measure_text_px(shown,8) > cw-6)
                    shown = num(m->values[idx], v, --digits);
                if (d->measure_text_px(shown,8) > cw-6) shown = "...";
                const int vw = d->measure_text_px(shown,8);
                d->draw_text_raw(x+cw-5-vw,y+(rowH-8)/2,8,UI_COL_INK,-1,shown);
            }
        }
        double detV = NAN;
        if (matDet(*m, detV))
            snprintf(s, sizeof s, "det = %s", num(detV, v, 6));
        else copy(s, "det --");
        char to[8] = "", from[8] = "";
        if (linked) {
            snprintf(to, sizeof to, "->M%u", unsigned(m->slot));
            snprintf(from, sizeof from, "<-M%u", unsigned(m->slot));
        }
        const bool canApply = !app.blocked && !b.readonly && b.matrixAt(unsigned(b.cursor.focus));
        if (app.message[0])
            UI_Chrome::descriptionBand(d, app.message, "");
        else
            UI_Chrome::descriptionBand(d, s, linked ? UI_TR("No overwrite", "不覆盖") : UI_TR("Inline only", "页内矩阵"));
        app.keys("", to, from, m->rows == m->cols ? UI_TR("Inv", "求逆") : "",
                 canApply ? accept : UI_TR("Close", "关闭"), back);
        return;
    }
    case PyMultiView: {
        drawTitleBand(d, "MicroPython", b.rule[b.cursor.focus].name);
        if (!app.pyRes || app.pyRes->count == 0) {
            drawCardRow(d, 2, app.pyRes && app.pyRes->raw[0] ? app.pyRes->raw : UI_TR("No @out", "无 @out 结果"),
                        nullptr, true);
        } else {
            for (int i = 0; i < app.pyRes->count && i < 4; i++) {
                snprintf(s, sizeof s, "%s", app.pyRes->keys[i]);
                drawCardRow(d, i + 1, s, num(app.pyRes->values[i], v, 6), i == 0);
            }
        }
        UI_Chrome::descriptionBand(d, UI_TR("Multi-output preview", "多输出预览"),
                                   UI_TR("F5 write params", "F5 回写同名参数"));
        app.keys("", "", "", "", accept, back);
        return;
    }
    case FitModelView: {
        drawTitleBand(d, UI_TR("Fit model", "拟合模型"), fitModelName(app.fitModelSel));
        snprintf(s,sizeof s,"%s -> %s   n=%u",app.studyName(app.studyX),app.studyName(app.studyY),unsigned(app.fitSum.used));
        drawCardRow(d,1,s,nullptr,true);
        if (!app.fitSum.valid) {
            drawCardRow(d,2,UI_TR("Not enough valid data","有效数据不足"));
            app.keys("",UI_TR("Next","换模型"),"","","",back);
            return;
        }
        const unsigned model=app.fitModelSel;
        // The origin-constrained model uses uncentered R². Do not imply it
        // is the same score as centered R² on the six ordinary models.
        snprintf(s,sizeof s,model==6?"R2(0)=%s":"R2=%s",num(app.fitSum.r2,v,6));
        char cf[32];snprintf(cf,sizeof cf,"RMSE=%s",num(app.fitSum.rmse,v,5));
        drawCardRow(d,2,s,cf);
        static const char *const equation[]={"y=c0+c1*x","y=c0+c1*x+c2*x^2",
            "y=c0+c1*x+c2*x^2+c3*x^3","y=c0+c1*ln(x)","y=c0*exp(c1*x)","y=c0*x^c1","y=c1*x"};
        if(model==6) {snprintf(s,sizeof s,"c1 %s",num(app.fitSum.coeff[1],v,6)); drawCardRow(d,3,s);}
        else {
            snprintf(s,sizeof s,"c0 %s",num(app.fitSum.coeff[0],v,6));
            snprintf(cf,sizeof cf,"c1 %s",num(app.fitSum.coeff[1],v,6));drawCardRow(d,3,s,cf);
            if(model==1||model==2) {
                snprintf(s,sizeof s,"c2 %s",num(app.fitSum.coeff[2],v,6));
                cf[0]=0;if(model==2)snprintf(cf,sizeof cf,"c3 %s",num(app.fitSum.coeff[3],v,6));
                drawCardRow(d,4,s,cf);
            }
        }
        UI_Chrome::descriptionBand(d,equation[model],UI_TR("F5 adopt","F5 采用拟合"));
        app.keys("", UI_TR("Next", "换模型"), "", "", accept, back);
        return;
    }
    case ProbView: {
        drawTitleBand(d, UI_TR("Hypothesis Test", "假设检验"), probKindName(app.probKindSel));
        if (!isfinite(app.probP)) {drawCardRow(d,2,UI_TR("No valid test result","无有效检验结果"));app.keys("",app.studyY>=0?UI_TR("Test","换检验"):"","","","",back);return;}
        drawCardRow(d, 1, UI_TR("Statistic", "统计量"), num(app.probStat, v, 6), true);
        drawCardRow(d, 2, "p-value", num(app.probP, v, 6));
        drawCardRow(d, 3, app.probKindSel==3?"df1":"df", num(app.probDf, v, 4));
        bool sig = isfinite(app.probP) && app.probP < 0.05;
        drawCardRow(d, 4, "alpha = 0.05", sig ? UI_TR("Reject H0", "不采原假设") : UI_TR("Do not reject H0", "未排除 H0"));
        snprintf(s,sizeof s,"%s%s%s",app.studyName(app.studyX),app.studyY<0?"":" / ",app.studyY<0?"":app.studyName(app.studyY));
        UI_Chrome::descriptionBand(d,s,app.probKindSel==3?"ANOVA":"H0");
        app.keys("", app.studyY>=0?UI_TR("Test", "换检验"):"", "", "", accept, back);
        return;
    }
    case UncertaintyView:
        drawUncertainty(app);
        return;
    case FftView: {
        drawTitleBand(d, UI_TR("FFT Peak", "FFT 频谱峰值"), app.fftWinSel ? "Hann" : "Rect");
        drawCardRow(d, 2, UI_TR("Peak freq", "主峰频率"), num(app.test, v, 6), true);
        drawCardRow(d, 3, UI_TR("Peak amp", "主峰幅度"), num(app.fftAmp, v, 6));
        UI_Chrome::descriptionBand(d, UI_TR("F2 toggle Hann/Rect", "F2 切换 Hann/矩形窗"),
                                   UI_TR("F5 apply", "F5 回写"));
        app.keys("", app.fftWinSel ? "Rect" : "Hann", "", "", accept, back);
        return;
    }
    case SyncGuide:
        drawTitleBand(d, UI_TR("PC exchange guide", "电脑交换指引"), "USB");
        drawCardRow(d, 1, UI_TR("1 Save; boot holding F2", "1 保存并重启：按住 F2"), nullptr, true);
        drawCardRow(d, 2, UI_TR("2 PC: DatumSheet-Studio.html", "2 电脑：DatumSheet-Studio.html"));
        drawCardRow(d, 3, UI_TR("3 Read /sheets/; save /packs/", "3 /sheets/ 读取，/packs/ 保存"));
        drawCardRow(d, 4, UI_TR("4 Eject; VIEWS; open Library", "4 退盘，按 VIEWS，回活页库"));
        UI_Chrome::descriptionBand(d, UI_TR(".dnb.md keeps formulas", ".dnb.md 保留公式"),
                                   UI_TR("F5 export", "F5 导出"));
        app.keys("", "", "", "", UI_TR("Export", "导出"), back);
        return;
    case SensRadar: {
        drawTitleBand(d, UI_TR("Sensitivity Radar (+/-1%)", "多参数弹性对比 (+/-1%)"),
                      app.out >= 0 ? b.rule[app.out].name : "");
        if (app.sensCount == 0) {
            drawCardRow(d, 2, UI_TR("No sensitive params", "无可分析参数"));
        } else {
            for (int i = 0; i < app.sensCount && i < 4; i++) {
                int y = 31 + i * 15;
                auto &si = app.sensTop[i];
                drawTextSafe(d, 8, y + 1, 70, 12, i == 0 ? UI_COL_INK : UI_COL_SECONDARY,
                             b.rule[si.paramSlot].name);
                drawElasticBar(d, 84, y + 3, 96, si.elasticity, 3.0);
                snprintf(s, sizeof s, "%+.2f%%", si.elasticity);
                int sw = d->measure_text_px(s, 8);
                d->draw_text_raw(248 - sw, y + 4, 8, UI_COL_INK, -1, s);
            }
        }
        UI_Chrome::descriptionBand(d, UI_TR("Top 4 central-diff drivers", "前 4 主导参数 ±1% 差分"), "F6");
        app.keys();
        return;
    }
    case CaptureMode: {
        drawTitleBand(d, UI_TR("Capture Workspace", "新建活页来源"), "");
        drawCardRow(d, 1, UI_TR("1 Calc history guide", "1 Calc 算式收入指引"), nullptr, app.menu == 0);
        drawCardRow(d, 2, UI_TR("2 Copy Data table", "2 收入 Data 数据表"), nullptr, app.menu == 1);
        drawCardRow(d, 3, UI_TR("3 New blank sheet", "3 新建空白活页"), nullptr, app.menu == 2);
        const char *hint = app.menu == 0 ? UI_TR("History UP > F1 > 4/5", "历史 上键 F1 4 / 5")
                           : app.menu == 1 ? UI_TR("Copy all four columns & mask", "复制四列与暂排状态")
                                           : UI_TR("Back up active sheet first", "先备份当前活页");
        UI_Chrome::descriptionBand(d, hint, UI_TR("F5 next", "F5 下一步"));
        app.keys("", "", "", "", UI_TR("Next", "下一步"), back);
        return;
    }
    default:
        break;
    }
    (void)w;
}
void App::drawDialog() { drawDialogV3(*this); }
static __attribute__((noinline)) void drawE24Overlay(App &app, const char *prevHint) {
    auto *d = app.d;
    char s[72], v[32], w[32], u[32];
    snprintf(s, sizeof s, "fc %.0f Hz", app.targetFc);
    drawTitleBand(d, UI_TR("E24 resistor match", "E24 电阻匹配"), s);
    snprintf(s, sizeof s, "%s kOhm  (%+.2f%%)", num(app.e24Sug.single / 1000.0, v, 4), app.e24Sug.singleErr);
    drawCardRow(d, 1, UI_TR("Single", "单值"), s, fabs(app.test - app.e24Sug.single / 1000.0) < 1e-6);
    if (app.e24Sug.hasSeries) {
        snprintf(s, sizeof s, "%s+%s=%sk", num(app.e24Sug.sA / 1000.0, v, 3),
                 num(app.e24Sug.sB / 1000.0, w, 3), num(app.e24Sug.sVal / 1000.0, u, 4));
        drawCardRow(d, 2, UI_TR("Series", "串联"), s, fabs(app.test - app.e24Sug.sVal / 1000.0) < 1e-6);
    }
    if (app.e24Sug.hasParallel) {
        snprintf(s, sizeof s, "%s||%sk", num(app.e24Sug.pA / 1000.0, v, 3), num(app.e24Sug.pB / 1000.0, w, 3));
        drawCardRow(d, 3, UI_TR("Parallel", "并联"), s, fabs(app.test - app.e24Sug.pVal / 1000.0) < 1e-6);
    }
    snprintf(s, sizeof s, "%s -> %s kOhm", num(app.was, v, 4), num(app.test, w, 4));
    drawCardRow(d, 4, UI_TR("Selected", "待写入"), s);
    UI_Chrome::descriptionBand(d, prevHint, UI_TR("< > snap E24", "左右微调 E24"));
    app.keys("", app.e24Sug.hasSeries ? UI_TR("Series", "串联") : "",
             app.e24Sug.hasParallel ? UI_TR("Paral", "并联") : "", "", UI_TR("Apply", "采用"),
             UI_TR("Cancel", "放弃"));
}
static __attribute__((noinline)) void drawReplaceOverlay(App &app, bool isImport) {
    auto *d = app.d;
    char s[48], tb[64];
    if (app.next->width)
        snprintf(s, sizeof s, "n=%u x%u", unsigned(app.next->rows), unsigned(app.next->width));
    else
        s[0] = 0;
    drawTitleBand(d, isImport ? UI_TR("Conflict / keep both", "版本冲突 / 保留两份")
                              : UI_TR("Open a copy", "打开副本"), s);
    drawCardRow(d, 1, localTitle(app.b->title, tb), UI_TR("Local", "本机"));
    const char *title = localTitle(app.next->title, tb);
    char tagged[96];
    if (d->measure_text_px(ensureUtf8Tag(title,tagged),12)>196) {
        // Library intentionally clips long cards to one line; adoption preview
        // reveals the full valid 59-byte title without breaking UTF-8 characters.
        char line[64]{};
        size_t used=0;
        while (title[used] && used<sizeof(line)-4) {
            size_t next=used+1;
            while (title[next] && (uint8_t(title[next])&0xc0)==0x80) next++;
            memcpy(line+used,title+used,next-used);line[next]=0;
            if (d->measure_text_px(ensureUtf8Tag(line,tagged),12)>196) {line[used]=0;break;}
            used=next;
        }
        drawCardRow(d,2,line,UI_TR("New", "新页"),true);
        drawCardRow(d,3,title+used,nullptr,true);
        if (app.next->readonly)
            drawCardRow(d,4,UI_TR("Unknown field / read only", "未知字段 / 只读"));
        else if (app.b->edited || isImport || !app.b->origin || app.dirty)
            drawCardRow(d,4,UI_TR("Archive current page in /sheets/", "当前页另存到 /sheets/"));
        return;
    }
    drawCardRow(d, 2, title, UI_TR("New", "新页"), true);
    if (app.b->edited || isImport || !app.b->origin || app.dirty)
        drawCardRow(d, 3, UI_TR("Archive current page in /sheets/", "当前页另存到 /sheets/"));
    if (app.next->readonly)
        drawCardRow(d, 4, UI_TR("Unknown field / read only", "未知字段 / 只读"));
    else if (app.next->width) {
        if (app.next->width > 1)
            snprintf(s, sizeof s, "%s..%s", app.next->column[0], app.next->column[app.next->width - 1]);
        else
            snprintf(s, sizeof s, "%s", app.next->column[0]);
        drawCardRow(d, 4, UI_TR("Raw columns", "原始列"), s);
    } else {
        int inp = app.next->first(Param), res = app.next->first(Calc);
        if (res < 0)
            res = app.next->first(Column);
        if (res < 0)
            res = app.next->first(Fn);
        if (res < 0)
            res = app.next->first(Strip);
        const char *given = inp >= 0 ? app.next->rule[inp].name : app.next->width ? app.next->column[0] : "-";
        const char *answer = res >= 0 ? app.next->rule[res].name : "-";
        snprintf(s, sizeof s, "%s -> %s", given, answer);
        drawCardRow(d, 4, UI_TR("Fill / result", "输入 / 结果"), s);
    }
}
void App::overlay() {
    if (mode >= AddSub) {
        drawDialogV3(*this);
        return;
    }
    char s[72], v[32], w[32];
    auto &c = b->cursor;
    const char *accept = UI_TR("Apply", "采用"), *back = UI_TR("Cancel", "放弃");
    const char *prevHint = UI_TR("Preview / unsaved", "预览 · 尚未写入");
    const char *actHint = UI_TR("F5 apply  F6 cancel", "F5 采用 · F6 放弃");
    keys("", "", "", "", accept, back);
    switch (mode) {
    case Edit:
    case Seek: {
        Kind rk = c.view == Page ? b->rule[c.focus].kind() : Param;
        bool isText = (mode == Edit && ((kind == Note || kind == Check || kind == Section) ||
                                        (kind < 0 && c.view == Page &&
                                         (rk == Note || rk == Check || rk == Section))));
        drawTitleBand(d, mode == Seek ? UI_TR("Goal Seek", "目标反求") : UI_TR("Edit", "编辑"),
                      mode == Seek      ? b->rule[out].name
                      : kind >= 0       ? UI_TR("NEW", "新增")
                      : c.view == Table ? b->column[c.col]
                                        : b->rule[c.focus].name);
        if (mode == Seek)
            drawCardRow(d, 1,
                        field == 0   ? UI_TR("Target", "目标值")
                        : field == 1 ? UI_TR("Lower [ENTER -10]", "下限 [回车 -10]")
                                     : UI_TR("Upper [ENTER 10]", "上限 [回车 10]"),
                        b->rule[in].name);
        else if (kind >= 0) {
            snprintf(s, sizeof s, "%c%u =",
                     kind == Fn      ? 'f'
                     : kind == Param ? 'p'
                     : kind == Section ? '#'
                                     : 'v',
                     unsigned(b->count + 1));
            drawCardRow(d, 1, s, alphaLock ? "A-Z" : alpha ? "a-z" : "");
        } else
            drawCardRow(d, 1, isText ? UI_TR("Text", "文字") : UI_TR("Value / expr", "数值 / 表达式"),
                        alphaLock ? "A-Z" : alpha ? "a-z" : "");
        bool stripEdit=mode==Edit&&kind<0&&c.view==Page&&rk==Strip;
        bool numericEdit=mode==Seek||(kind==Param||(kind<0&&(c.view==Table||rk==Param)));
        drawEditBox(d, 46, draft,mode==Edit?editAt:-1);
        if (mode == Seek)
            drawCardRow(d, 4, UI_TR("< > input   Up/Dn output", "左右选输入 · 上下选输出"));
        else if (isText)
            drawCardRow(d, 4, UI_TR("ALPHA char   SH+ALPHA lock", "ALPHA 字母 · SH+ALPHA 锁定"));
        else
            drawCardRow(d,4,stripEdit?UI_TR("VARS names   SH+() for []", "VARS 变量 · SH+() 方括号"):UI_TR("VARS names / functions", "VARS 变量与函数"));
        UI_Chrome::descriptionBand(d,mode==Edit?UI_TR("< > move; SH ends", "左右移 · SH首尾"):prevHint,actHint);
        if (isText)
            keys(UI_TR("Space", "空格"), alphaLock ? UI_TR("Unlock", "解锁") : UI_TR("Lock", "锁定"), "",
                 UI_TR("Clear", "清空"), accept, back);
        else if(numericEdit)
            keys("e", "-", "", UI_TR("Clear", "清空"),accept,back);
        else
            keys(",", "=",stripEdit?":":shifted()?"<=":">=", UI_TR("Clear", "清空"), accept, back);
        return;
    }
    case Vars: {
        drawTitleBand(d, UI_TR("Insert variable / fn", "插入变量/函数"), UI_TR("ENTER insert", "回车插入"));
        int total = 0, visStart = (varSel / 5) * 5;
        for (int i = 0; i < b->count; i++) {
            auto kd = b->rule[i].kind();
            if (varRule(kd)) {
                if (total >= visStart && total < visStart + 5) {
                    int y = 30 + (total - visStart) * 12;
                    drawRowFrame(d, y, 12, total == varSel, false);
                    const char *tag = kd == Param ? "P" : kd == Fn ? "fx" : kd == Matrix ? "M" : kd == Strip ? "->" : kd==Column ? "T=" : "C";
                    drawMiniPill(d, 6, y, 15, 11, tag, UI_COL_BORDER, UI_COL_ALT_ROW, UI_COL_INK);
                    drawTextSafe(d, 25, y, 132, 12, UI_COL_INK, b->rule[i].name);
                    drawTextSafe(d, 160, y, 86, 12, UI_COL_SECONDARY, b->rule[i].unit);
                }
                total++;
            }
        }
        for (int j = 0; j < b->width; j++) {
            if (total >= visStart && total < visStart + 5) {
                int y = 30 + (total - visStart) * 12;
                drawRowFrame(d, y, 12, total == varSel, false);
                drawMiniPill(d, 6, y, 15, 11, "T", UI_COL_BORDER, UI_COL_WHITE, UI_COL_INK);
                drawTextSafe(d, 25, y, 132, 12, UI_COL_INK, b->column[j]);
                drawTextSafe(d, 160, y, 86, 12, UI_COL_SECONDARY, b->unit[j]);
            }
            total++;
        }
        for (unsigned h = 0; h < VarHelperCount; h++) {
            if (total >= visStart && total < visStart + 5) {
                int y = 30 + (total - visStart) * 12;
                drawRowFrame(d, y, 12, total == varSel, false);
                drawMiniPill(d, 6, y, 15, 11, "fn", UI_COL_BORDER, UI_COL_ALT_ROW, UI_COL_SECONDARY);
                d->draw_text_raw(25, y + 2, 8, UI_COL_INK, -1, VarHelpers[h]);
            }
            total++;
        }
        UI_Chrome::descriptionBand(d, UI_TR("Up/Dn choose", "上下选择"), UI_TR("ENTER insert", "回车插入"));
        keys("", "", "", "", UI_TR("Insert", "插入"), back);
        return;
    }
    case ParamMeta: {
        auto &r = b->rule[c.focus];
        drawTitleBand(d, UI_TR("Row properties", "行设置"), r.name);
        static const char *const fEn[] = {"Name", "Unit", "Step", "Step mode"};
        static const char *const fZh[] = {"名称", "单位", "步长", "步长模式"};
        const char *modeLbl = r.stepMode == StepE24   ? "E24"
                              : r.stepMode == StepE12 ? "E12"
                              : r.stepMode == Step125 ? "1-2-5"
                                                      : UI_TR("Linear", "线性");
        drawCardRow(d, 1, ui_language_zh ? fZh[metaField] : fEn[metaField],
                    alphaLock ? "A-Z" : alpha ? "a-z" : "");
        if (metaField == 3) {
            UI_Chrome::inputField(d, 8, 46, 240, 16, 1);
            drawTri(d, 18, 54, -1, UI_COL_SECONDARY);
            drawTri(d, 238, 54, 1, UI_COL_SECONDARY);
            d->draw_text_centered(24, 48, 208, 12, UI_COL_INK, -1, modeLbl);
            drawCardRow(d, 4, UI_TR("< > / F2 cycle mode", "左右 / F2 切换步长序列"));
        } else {
            drawEditBox(d, 46, draft);
            drawCardRow(d, 4, UI_TR("ENTER next field", "回车切到下一项"));
        }
        UI_Chrome::descriptionBand(d, prevHint, actHint);
        if (metaField==3)
            keys("", UI_TR("Next","切换"), "", "", accept, back);
        else if (metaField==2)
            keys("e", "-", "", UI_TR("Clear","清空"), UI_TR("Next","下一项"), back);
        else
            keys(UI_TR("Space","空格"), alphaLock ? UI_TR("Unlock","解锁") : UI_TR("Lock","锁定"), "", UI_TR("Clear","清空"), UI_TR("Next","下一项"), back);
        return;
    }
    case DeleteRule:
        drawTitleBand(d, UI_TR("Delete row?", "确认删除该行？"), b->rule[c.focus].name);
        drawCardRow(d, 2, b->rule[c.focus].expr, nullptr, true);
        drawCardRow(d, 3, UI_TR("Dependent rows will recompile", "依赖本行的公式将重新计算"));
        break;
    case CaseDelete:
        drawTitleBand(d, UI_TR("Delete scenario?", "确认删除方案？"), "");
        if (caseSel >= 0 && caseSel < b->caseCount())
            drawCardRow(d, 2, b->caseTable->items[caseSel].name, nullptr, true);
        drawCardRow(d, 3, UI_TR("This removes the stored scenario", "删除该组已存参数与结果"));
        keys("", "", "", "", UI_TR("Delete", "删除"), back);
        break;
    case CaseLoad: {
        if (caseSel < 0 || caseSel >= b->caseCount())
            break;
        const auto &cs = b->caseTable->items[caseSel];
        drawTitleBand(d, UI_TR("Load scenario?", "载入方案？"), cs.name);
        int ord = 0, shown = 0, changes = 0;
        for (unsigned i = 0; i < b->count && ord < int(MaxCaseParams); i++) {
            if (b->rule[i].kind() != Param)
                continue;
            if ((cs.paramMask & (1u << ord)) && isfinite(cs.params[ord])) {
                if (changes >= offset && shown < 4) {
                    snprintf(s, sizeof s, "%s:%s>%s", b->rule[i].name,
                             num(b->rule[i].value, v, 4), num(cs.params[ord], w, 4));
                    drawCardRow(d, shown + 1, s, nullptr, b->rule[i].value != cs.params[ord]);
                    shown++;
                }
                changes++;
            }
            ord++;
        }
        if (changes != ord)
            snprintf(s,sizeof s,UI_TR("%d/%d saved  %s", "%d/%d 已记录  %s"),changes,ord,changes>4?"<>":"");
        else
            snprintf(s,sizeof s,"%d/%d %s",offset+shown,changes,changes>4?"<>":"");
        UI_Chrome::descriptionBand(d, s, actHint);
        return;
    }
    case NewSheet:
        drawTitleBand(d, UI_TR("New blank sheet", "新建空白活页"), "");
        drawCardRow(d, 2, UI_TR("Current sheet archived to /sheets/", "当前页将先备份到 /sheets/"), nullptr,
                    true);
        break;
    case E24View:
        drawE24Overlay(*this, prevHint);
        return;
    case Bind:
        drawTitleBand(d,
                      history->pair ? UI_TR("Repeat / preview", "同题连算 / 预览")
                                    : UI_TR("Pick a number", "选择一个数"),
                      sel.trig ? (angle == Deg   ? "DEG"
                                  : angle == Rad ? "RAD"
                                                 : "DEG / RAD ?")
                               : "");
        if (history->pair) {
            snprintf(s, sizeof s, "1: %s", history->previous.expression);
            drawCardRow(d, 1, s);
        }
        snprintf(s, sizeof s, "2: %s", history->latest.expression);
        drawCardRow(d, 2, s);
        snprintf(s, sizeof s, UI_TR("Only #%u   < >", "只选第 %u 项  < >"), unsigned(sel.selected + 1));
        drawCardRow(d, 3,
                    sel.mode == Together   ? UI_TR("Change together", "一起变")
                    : sel.mode == Separate ? UI_TR("Separate inputs", "分开填")
                                           : s,
                    nullptr, true);
        drawCardRow(d, 4, error ? error : next->rule[0].expr,
                    error             ? UI_TR("REF only", "只读参考")
                    : next->rows == 2 ? "2 OK"
                                      : "1 OK");
        keys(UI_TR("Join", "一起"), UI_TR("Split", "分开"), sel.trig ? "DEG" : "", sel.trig ? "RAD" : "",
             error ? "REF" : UI_TR("Build", "建表"), back);
        break;
    case Replace:
    case Import:
        drawReplaceOverlay(*this, mode == Import);
        break;
    case Review: {
        char tb[64];
        auto &r = b->rule[c.focus];
        int i = c.view == Table ? which : c.focus;
        drawTitleBand(d, localTitle(b->title, tb), b->angle == Deg ? "DEG" : "RAD");
        if (i >= 0) {
            auto &q = b->rule[i];
            drawCardRow(d, 1, q.name, q.unit);
            utf8CopySlice(s, sizeof s, q.expr, offset ? 1 : 0, 34);
            drawCardRow(d, 2, s, nullptr, true);
            utf8CopySlice(s, sizeof s, q.expr, offset ? 2 : 1, 34);
            if (s[0])
                drawCardRow(d, 3, s);
            drawCardRow(d, 4, UI_TR("Result", "结果"), show(p.values[i], v, 14));
        } else
            drawCardRow(d, 2, r.name, nullptr, true);
        keys();
        return;
    }
    case Branches:
        snprintf(s, sizeof s, "[%s, %s]", num(lo, v), num(hi, w));
        drawTitleBand(d, UI_TR("Goal branches", "反求分支"), s);
        snprintf(s, sizeof s, "< %d / %u >", branch + 1, unsigned(answers.n));
        drawCardRow(d, 1, UI_TR("Branch", "分支"), s);
        drawCardRow(d, 2, in>=0 ? b->rule[in].name : solverVar, num(answers.x[branch], v, 11), true);
        if (in<0) drawCardRow(d,4,UI_TR("Store in result row","写入结果行"),b->rule[out].name);
        drawCardRow(d, 3, UI_TR("Residual", "代回残差"), num(answers.error[branch], w));
        break;
    case FitTrial:
        if (serial >= 0)
            snprintf(s, sizeof s, "%s #%u",
                     b->excludedAt(serial) ? UI_TR("Restore", "恢复") : UI_TR("Exclude", "暂排"),
                     unsigned(b->ids[serial]));
        else
            copy(s, "y = m*x + b");
        drawTitleBand(d, UI_TR("Linear fit", "线性拟合"), s);
        if (hasFit) {
            snprintf(s, sizeof s, "n = %u", unsigned(fit.count));
            drawCardRow(d, 1, s, "X, Y");
            drawCardRow(d, 2, "m", num(fit.slope, v));
            drawCardRow(d, 3, "b", num(fit.intercept, v));
            snprintf(s, sizeof s, "%s -> %s", num(was, v), num(test, w));
            drawCardRow(d, 4, UI_TR("Watch", "盯住"), s, true);
        } else
            drawCardRow(d, 2, UI_TR("Fit unavailable / mask only", "无法拟合，只改暂排状态"), nullptr, true);
        break;
    case RcTrial: {
        drawTitleBand(d, UI_TR("Ideal RC / corners", "理想 RC / 最差角点"), "950..1050 Hz");
        int tR = findParam(*b, "tolR");
        double rTol = tR >= 0 ? b->rule[tR].value : 1.0;
        snprintf(s, sizeof s, "R +/- %s%%", num(rTol, v, 4));
        drawCardRow(d, 1, s, nullptr, false);
        snprintf(s, sizeof s, "C +/- %s%%", num(test, w, 4));
        int tw = d->measure_text_px(s, 12) + 20;
        d->draw_round_rect(249 - tw, 31, tw, 14, UI_COL_INK, UI_COL_WHITE);
        drawTri(d, 249 - tw + 5, 38, -1, UI_COL_SECONDARY);
        drawTri(d, 243, 38, 1, UI_COL_SECONDARY);
        d->draw_text_clipped(249 - tw + 10, 32, tw - 20, 12, UI_COL_INK, -1, s);
        drawCardRow(d, 2, "R+, C+   Hz", num(low, v));
        drawCardRow(d, 3, "R-, C-   Hz", num(high, w));
        bool lim = (low < 950 || high > 1050);
        drawCardRow(d, 4, UI_TR("Range", "范围"), lim ? UI_TR("! Limit", "! 越界") : UI_TR("OK", "符合"), lim);
        UI_Chrome::descriptionBand(d, prevHint, UI_TR("F2 / < > C tol", "F2 / 左右切换容差"));
        keys("", UI_TR("C tol", "换容差"), "", "", accept, back);
        return;
    }
    case Run:
        drawTitleBand(d, out < 0 ? "Giac CAS" : "MicroPython",
                      out < 0 ? casOpLabel(casOp) : UI_TR("Manual", "手动"));
        if (out < 0) {
            utf8CopySlice(s, sizeof s, draft, 0, 34);
            drawCardRow(d, 1, s, nullptr, true);
            utf8CopySlice(s, sizeof s, draft, 1, 34);
            if (s[0])
                drawCardRow(d, 2, s);
            drawCardRow(d, 3, UI_TR("< > / F2 switch CAS op", "左右 / F2 切换运算"));
        } else {
            drawCardRow(d, 1, b->rule[out].expr, nullptr, true);
            drawCardRow(d, 2, "input()", num(input(), v));
            drawCardRow(d, 3, UI_TR("Only run trusted code", "仅运行可信代码"));
        }
        drawCardRow(d, 4, UI_TR("ON to stop", "按 ON 停止"));
        UI_Chrome::descriptionBand(d, prevHint, UI_TR("F5 run  F6 cancel", "F5 运行 · F6 放弃"));
        keys("", out < 0 ? UI_TR("Op", "运算") : "", "", "", UI_TR("Run", "运行"), back);
        return;
    case ResultView:
        drawTitleBand(d, out < 0 ? "CAS" : b->rule[out].name, out < 0 ? casOpLabel(casOp) : "");
        if (out < 0) {
            utf8CopySlice(s, sizeof s, reply, 0, 34);
            drawCardRow(d, 2, s, nullptr, true);
            utf8CopySlice(s, sizeof s, reply, 1, 34);
            if (s[0])
                drawCardRow(d, 3, s);
            snprintf(s, sizeof s, "F5  +  f%u(x)", unsigned(b->count + 1));
            drawCardRow(d, 4, s);
        } else if (resultDetail==1) {
            drawCardRow(d,1,"Baud (bps)",num(test,v,10),true);
            drawCardRow(d,2,UI_TR("Divider","分频值"),num(low,v));
            drawCardRow(d,3,UI_TR("Error %","误差 %"),num(high,v,6));
        } else if (resultDetail==2) {
            drawCardRow(d,1,"Hz",num(targetFc,v,9));
            drawCardRow(d,2,"dB",num(test,v,9),true);
        } else
            drawCardRow(d, 2, num(test, v, 14), nullptr, true);
        break;
    case Remove:
        drawTitleBand(d, UI_TR("Delete record", "确认删除记录"));
        drawCardRow(d, 2, UI_TR("Record ID", "记录编号"), num(b->ids[c.row], v), true);
        break;
    case Batch:
        drawTitleBand(d, UI_TR("Next batch", "开始下一批"));
        drawCardRow(d, 2, UI_TR("Back up, then clear measurements", "先备份当前页，再清空测量值"), nullptr,
                    true);
        drawCardRow(d, 3, UI_TR("Keep parameters and rules", "保留参数和规则"));
        break;
    case Send:
        if (split) {
            snprintf(s, sizeof s, "Data -> Sheet   n=%u", unsigned(dataPreviewRows));
            snprintf(v, sizeof v, "%u+%u=%u", unsigned(b->rows), unsigned(dataPreviewRows),
                     unsigned(b->rows) + dataPreviewRows);
            drawTitleBand(d, s, v);
            for (unsigned i = 0; i < b->width; i++) {
                snprintf(s, sizeof s, "%c  ->  %s", 'A' + dataMap[i], b->column[i]);
                double sample = NAN;
                (void)CalcReadDataColumn(dataMap[i], 0, &sample);
                // The unit is the target label, not metadata supplied by Data.
                snprintf(w, sizeof w, "%s %s", num(sample, v, 5), b->unit[i]);
                drawCardRow(d, int(i + 1), s, w, i == dataMapFocus);
            }
            UI_Chrome::descriptionBand(d, UI_TR("Data no units; no conversion", "源无单位，不换算"),
                                       UI_TR("Up/Dn <> map", "上下列 左右源"));
            keys("", "", "", "", UI_TR("Append", "追加"), back);
            return;
        } else {
            drawTitleBand(d, UI_TR("Send to Data", "发送到数据"));
            snprintf(s, sizeof s, "%s  ->  Data %c", b->column[c.col], 'A' + c.col);
            drawCardRow(d, 2, s, nullptr, true);
            drawCardRow(d, 3, UI_TR("Raw values / empty target only", "原始数值，仅写空列"));
        }
        break;
    case Export: {
        char tb[64];
        drawTitleBand(d, UI_TR("Export new file", "导出新文件"), "/sheets/");
        drawCardRow(d, 1, localTitle(b->title, tb), nullptr, true);
        snprintf(s, sizeof s, "%u x %u   v%lu", unsigned(b->rows), unsigned(b->width),
                 (unsigned long)b->revision);
        drawCardRow(d, 2, UI_TR("Raw data + rules", "原始数据和规则"), s);
        drawCardRow(d, 3, UI_TR("USB transfer: hold F2 at boot", "USB 传电脑：开机按住 F2"));
        UI_Chrome::descriptionBand(d, prevHint, UI_TR("F5 ok / F6 cancel", "F5 导出 · F6 放弃"));
        keys("", "", "", "", UI_TR("Export", "导出"), back);
        return;
    }
    case Sensitivity:
        drawTitleBand(d, UI_TR("Local elasticity +/- 1%", "局部弹性 +/- 1%"), b->rule[in].name);
        drawCardRow(d, 1, "-1%", num(low, v));
        drawCardRow(d, 2, b->rule[out].name, num(was, v));
        drawCardRow(d, 3, "+1%", num(high, v));
        drawCardRow(d, 4, "dY% / dX%", num(test, v), true);
        drawElasticBar(d, 112, 82, 64, test, 3.0);
        UI_Chrome::descriptionBand(d, UI_TR("Central diff (no CAS)", "±1% 中心差分近似"),
                                   UI_TR("Smooth local only", "假设局部连续"));
        keys();
        return;
    case Tool: {
        char tb[64];
        drawTitleBand(d, UI_TR("Save blank tool", "保存为空白工具"), "/packs/");
        drawCardRow(d, 2, localTitle(b->title, tb), nullptr, true);
        drawCardRow(d, 3, UI_TR("No data, cases or personal notes", "不含数据、方案和短注"));
        break;
    }
    case Remember:
        drawTitleBand(d, UI_TR("Save scenario", "记录多参数方案"));
        drawCardRow(d, 2, UI_TR("Input", "输入值"), num(input(), v), true);
        if (output() >= 0)
            drawCardRow(d, 3, b->rule[output()].name, show(p.values[output()], w));
        break;
    case Help:
        drawTitleBand(d, UI_TR("Quick keys", "快捷按键"));
        if (c.view == Table) {
            drawCardRow(d,1,UI_TR("NUM: full-width row form", "NUM 切换整行表单"));
            drawCardRow(d,2,UI_TR("SH+F4 stats / F4 pin", "SH+F4 统计 / F4 盯住"));
            drawCardRow(d,3,UI_TR("SH+Up/Dn page; SH+F3 column", "SH+上下翻页 · SH+F3 计算列"));
            drawCardRow(d,4,UI_TR("SH+BS delete row; BS clear cell", "SH+退格删除行 · 退格清格"));
        } else if (c.view == Packs) {
            drawCardRow(d,1,UI_TR("1-7 open shown item; F3 filter", "数字1-7 打开可见项 · F3 分类"));
            drawCardRow(d,2,UI_TR("F4 fav/unfav; SH+F3 Fav/All", "F4 常用/取消 · SH+F3 常用/全部"));
            drawCardRow(d,3,UI_TR("SH+F2 USB; SH+F4 capture", "SH+F2 USB · SH+F4 收入"));
            drawCardRow(d,4,UI_TR("SH+F5 filename search","SH+F5 查找文件名"));
        } else {
            drawCardRow(d,1,UI_TR("SH+F1 favourites / library", "SH+F1 常用活页 / 库"));
            drawCardRow(d,2,UI_TR("SH <> sweep / SH F4 radar", "SH 左右试值 / SH F4 弹性对比"));
            drawCardRow(d,3,UI_TR("NUM tbl/form  SH+F2 props", "NUM 表/表单 · SH+F2 行设置"));
            drawCardRow(d,4,UI_TR("ENTER fold / check / launch", "回车收放/勾选/打开"));
        }
        UI_Chrome::descriptionBand(d,UI_TR("SH+VIEWS quick keys", "SH+VIEWS 快捷按键"),UI_TR("F6 back", "F6 返回"));
        keys();
        return;
    case Problem:
        drawTitleBand(d, UI_TR("Notice", "提示"));
        drawCardRow(d, 2, message, nullptr, true);
        drawCardRow(d, 3, UI_TR("Original kept / F6 back", "保留原件 / F6 返回"));
        UI_Chrome::descriptionBand(d, UI_TR("No changes saved", "未修改原页"), UI_TR("F6 back", "F6 返回"),
                                   true);
        keys();
        return;
    default:
        return;
    }
    UI_Chrome::descriptionBand(d, prevHint, actHint);
}
void App::header(bool reuse) {
    if (mode == PackFind) {
        UI_Chrome::topBar(d);
        drawTextSafe(d,5,ui_language_zh?0:3,180,ui_language_zh?12:8,
                     UI_COL_INK,UI_TR("Sheet library","活页库"));
        return;
    }
    if (mode == ReportMenu) {
        UI_Chrome::topBar(d);
        drawTextSafe(d,5,ui_language_zh ? 0 : 3,154,ui_language_zh ? 12 : 8,
                     UI_COL_INK,UI_TR("Sheet exports","活页导出"));
        if (shifted()) UI_Chrome::modifier(d,232,true);
        else d->draw_text_raw(201,3,8,UI_COL_SECONDARY,-1,"/sheets/");
        return;
    }
    auto &c = b->cursor;
    // A fixed-width cursor label cannot change the available tab width.
    // Repaint its opaque box only. A changed width, view or modifier
    // requires rebuilding the complete header (including VIEWS geometry).
    const bool grid = c.view == Table && b->width;
    const bool position = c.view == Page && !b->readonly && !blocked;
    char badge[20];
    unsigned width = 0;
    if (!shifted() && !alphaLock && !alpha && mode != Add && (grid || position)) {
        if (grid)
            snprintf(badge, sizeof badge, "%s%s %u", repeat ? "=" : "", b->column[c.col],
                     unsigned(c.row < b->rows ? b->ids[c.row] : b->nextId));
        else
            snprintf(badge, sizeof badge, "%d/%u %s", visiblePagePos(c.focus)+1, visiblePageCount(),
                     b->angle == Deg ? "DEG" : "RAD");
        width = d->measure_text_px(badge,8) + 6;
    }
    const bool labelOnly = reuse && width && width == badgeWidth;
    badgeWidth = uint8_t(width);
    if (!labelOnly) UI_Chrome::topBar(d);
    const char *tabs[] = {UI_TR("Pg", "页"), UI_TR("Tbl", "表"), UI_TR("Cas", "案"), UI_TR("Pk", "库")};
    int rightLimit = 249;
    if (shifted()) {
        rightLimit = 228;
        UI_Chrome::modifier(d, 232, true);
    } else if (alphaLock || alpha) {
        rightLimit = 222;
        UI_Chrome::topBadge(d, 226, 22, alphaLock ? "A-Z" : "a-z");
    } else if (mode == Add) {
        rightLimit = 216;
        UI_Chrome::topBadge(d, 220, 29, "+BLK");
    } else if (width) {
        d->draw_round_rect(251-width,2,width,10,UI_COL_BORDER,UI_COL_ALT_ROW);
        d->draw_text_raw(254-width,3,8,grid ? UI_COL_INK : UI_COL_SECONDARY,-1,badge);
        if (labelOnly) return;
        rightLimit=247-width;
    } else if (c.view == Cases && b->caseCount() > 0) {
        char badge[12];
        snprintf(badge, sizeof badge, "%d/%u", caseSel + 1, unsigned(b->caseCount()));
        int bw = d->measure_text_px(badge, 8) + 6;
        d->draw_round_rect(251 - bw, 2, bw, 10, UI_COL_BORDER, UI_COL_ALT_ROW);
        d->draw_text_raw(254 - bw, 3, 8, UI_COL_INK, -1, badge);
        rightLimit = 247 - bw;
    } else if (c.view == Packs) {
        int n = filteredPackCount();
        const unsigned pages = unsigned((n + LibraryPageRows-1) / LibraryPageRows);
        int rr = pages>1 ? UI_Chrome::pagePill(d,unsigned(pack / LibraryPageRows+1),pages,250) : 250;
        const char *category = *packQuery ? UI_TR("Find","查找") : domainName(packDomain);
        const int face = ui_language_zh ? 12 : 8;
        const int cw = d->measure_text_px(category,face)+6;
        const int x = rr-cw-2;
        d->draw_round_rect(x,0,cw,13,UI_COL_BORDER,UI_COL_WHITE);
        drawTextSafe(d,x+3,ui_language_zh?0:3,cw-6,face,UI_COL_INK,category);
        rightLimit=x-3;
    } else if (b->readonly || blocked) {
        int bw = d->measure_text_px("REF", 8) + 6;
        d->draw_round_rect(251 - bw, 2, bw, 10, UI_COL_BORDER, UI_COL_ALT_ROW);
        d->draw_text_raw(254 - bw, 3, 8, UI_COL_SECONDARY, -1, "REF");
        rightLimit = 247 - bw;
    }
    UI_Chrome::segmentedHeader(d, UI_TR("Sheet", "活页"), tabs, 4, c.view, headerFocus, rightLimit);
}
void App::paint(const Move *move) {
    if (scatter && (mode!=Plot || plotFn>=0 || !b->rows)) {
        free(scatter);
        scatter=nullptr;
    }
    if (mode == PeriodicTable) {
        drawPeriodic();
        return;
    }
    auto &c = b->cursor;
    d->beginFrame();
    if (!move) {
        d->clear(UI_COL_WHITE);
        header(false);
    } else if (c.view != Packs || pack / LibraryPageRows != move->previous / LibraryPageRows ||
               shifted() != move->shifted) {
        header(true);
        nextBand(d);
    }
    if (mode == Browse) {
        if (c.view == Page)
            page(move);
        else if (c.view == Table)
            table(move);
        else if (c.view == Cases)
            casesView();
        else
            packs(move);
        if (c.pin && c.view != Packs && c.view != Cases && !(c.view==Table && tableStats)) {
            if (move) nextBand(d);
            int j = c.pin - 1;
            auto v = p.values[j];
            if (c.style == 2) {
                char s[48], a[16], z[16];
                int n = b->rows < 12 ? b->rows : 12;
                // Sample only when the model can have changed. The Move
                // paint contract excludes edits, fits, compilation and
                // overlay transitions; the cursor row alone is not a
                // reason to resample these fixed twelve observations.
                if (!move) {
                    for (int i = 0; i < n; i++) {
                        p.moveRow(*b, i);
                        pinPreview[i] = p.values[j].usable() ? p.values[j].n : NAN;
                    }
                    p.moveRow(*b, c.row);
                }
                char b0[32], b1[32];
                snprintf(s, sizeof s, "%s->%s", num(c.baseline, b0, 4), show(v, b1, 4));
                UI_Chrome::descriptionBand(d, "", s);
                drawSparkline(d, 6, 97, 68, 13, pinPreview, n, n - 1);
                snprintf(a, sizeof a, "n=%d", n);
                d->draw_text_raw(79, 100, 8, UI_COL_SECONDARY, -1, a);
                (void)z;
            } else {
                char s[64], a[32], z[32];
                if (c.style == 1 && v.usable())
                    snprintf(s, sizeof s, "delta %s %s", num(v.n - c.baseline, a, 5), b->rule[j].unit);
                else
                    snprintf(s, sizeof s, "%s -> %s %s", num(c.baseline, a, 5), show(v, z, 5), b->rule[j].unit);
                UI_Chrome::descriptionBand(d, b->rule[j].name, s);
            }
        }
    } else if (mode == Sweep) {
        auto &a = b->rule[in];
        double saved = a.value;
        a.value = test;
        p.update(*b, c.row);
        page();
        char rightBuf[48], leftBuf[48], v[32], w[32];
        const char *right = rightBuf;
        int j = output();
        if (j >= 0) {
            double delta = p.values[j].usable() && isfinite(was) ? p.values[j].n : NAN;
            snprintf(rightBuf, sizeof rightBuf, "%s=%s", b->rule[j].name,
                     p.external[j] ? "~" : (isfinite(delta) ? show(p.values[j], v, 4) : "--"));
        } else {
            const char *tag = stepModeTag(StepMode(a.stepMode));
            snprintf(rightBuf, sizeof rightBuf, "%s", tag ? tag : num(a.step, v, 3));
        }
        snprintf(leftBuf, sizeof leftBuf, "%s %s->%s", a.name, num(was, v, 4), num(test, w, 4));
        UI_Chrome::descriptionBand(d, "", right);
        drawSparkline(d, 6, 97, 68, 13, sweepCurve, 17, sweepIdx);
        d->draw_text_raw(79, 100, 8, UI_COL_INK, -1, leftBuf);
        a.value = saved;
        p.update(*b, c.row);
        keys("", "", "", "", UI_TR("Apply", "采用"),
             UI_TR("Cancel", "放弃"));
    } else if (mode == Menu || mode == Add) {
        auto m = options();
        datum::StandardMenu::draw(d, m, menu);
        keys("", "", "", "", UI_TR("Open", "打开"));
    } else if (mode == Plot)
        drawPlot();
    else
        overlay();
    if (headerFocus && mode == Browse)
        keys("", "", "", "", "");
    if (blocked && mode == Browse)
        UI_Chrome::descriptionBand(d, UI_TR("Read error / F5 retry", "读取错误 / F5 重试"), nullptr, true);
    if (message[0] && mode != Problem)
        UI_Chrome::descriptionBand(d, message);
    d->endFrame();
}
} // namespace sheet
