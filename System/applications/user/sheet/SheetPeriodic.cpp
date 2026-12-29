#include "SheetApp.h"
#include "../KeyChars.h"
#include <stdio.h>
#include <strings.h>

namespace sheet {
namespace {
struct Element {
    const char *symbol, *name, *zh, *weight, *config;
    uint16_t en100;
    uint8_t row, column, state;
};
#include "SheetPeriodicData.inc"

static const Element &element(unsigned z) {
    return elements[z >= 1 && z <= 118 ? z - 1 : 0];
}
static bool hasWeight(const Element &e) { return e.weight[0] != '['; }
static unsigned period(const Element &e) { return e.row < 7 ? e.row + 1 : e.row - 1; }
static const char *family(const Element &e) {
    if (e.row == 7) return UI_TR("Lanthanoid", "镧系");
    if (e.row == 8) return UI_TR("Actinoid", "锕系");
    if (e.row == 0 && e.column == 0) return UI_TR("Hydrogen", "氢");
    if (e.column == 0) return UI_TR("Alkali", "碱金属");
    if (e.column == 1) return UI_TR("Alkaline earth", "碱土金属");
    if (e.column <= 11) return UI_TR("d-block", "过渡区");
    if (e.column == 16) return UI_TR("Halogen", "卤素族");
    if (e.column == 17) return UI_TR("Noble gas", "稀有气体");
    return UI_TR("p-block", "主族");
}
static const char *stateLabel(const Element &e) {
    switch (e.state) {
    case 1: return UI_TR("Liquid", "液态");
    case 2: return UI_TR("Gas", "气态");
    case 3: return UI_TR("Unknown", "未知");
    default: return UI_TR("Solid", "固态");
    }
}
static uint8_t shade(const Element &e) {
    // The ordinary D/C/B fills are exactly one gray step between
    // R3 E/D/C and R4 C/B/A. These three reused block accents are a visual
    // aid, not an 18-group color legend. Even the darkest fill is ten
    // levels above ink (1), safely above the
    // 7/8 binary threshold. Only the active cell uses reverse ink; the
    // exact periodic group/family remains available in Info.
    if (e.row == 7 || e.row == 8) return UI_COL_PILL_BG;
    if (e.row == 0 && e.column == 0) return UI_COL_SURFACE;
    if (e.column <= 1) return UI_COL_GROUP;
    if (e.column <= 11) return UI_COL_SURFACE;
    if (e.column <= 15) return UI_COL_PILL_BG;
    if (e.column == 16) return UI_COL_GROUP;
    return UI_COL_PILL_BG;
}
static unsigned findElementBySymbol(const char *sym) {
    if (!sym || !*sym) return 0;
    size_t len = strlen(sym);
    for (unsigned i = 0; i < 118; i++)
        if (!strcasecmp(elements[i].symbol, sym))
            return i + 1;
    for (unsigned i = 0; i < 118; i++)
        if (!strncasecmp(elements[i].symbol, sym, len))
            return i + 1;
    return 0;
}
static void label(UI_Display *d, int x, int y, int width, int font, int color, const char *s) {
    if (!s || !*s) return;
    d->draw_text_clipped(x, y, width, font, color, -1, s);
}
static void centered(UI_Display *d, int x, int y, int w, int font, int color, const char *s) {
    int tw = d->measure_text_px(s, font);
    label(d, x + (tw < w ? (w - tw) / 2 : 0), y, w, font, color, s);
}
// A native 3x5 header face keeps 10–18 visibly separated in 13px cells.
static void groupDigit(UI_Display *d, int x, int y, unsigned digit, uint8_t color) {
    static constexpr uint16_t bits[10] = {0x7b6f, 0x2c97, 0x73e7, 0x73cf, 0x5bc9, 0x79cf, 0x79ef, 0x7292, 0x7bef, 0x7bcf};
    uint16_t glyph = bits[digit];
    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 3; c++)
            if (glyph & (1U << (14 - r * 3 - c)))
                d->fillBand(x + c, y + r, 1, 1, color);
}
static void localizedElement(const Element &e, char (&name)[32]) {
    if (ui_language_zh && *e.zh) {
        name[0] = '\x1f';
        snprintf(name + 1, sizeof name - 1, "%s %s", e.zh, e.symbol);
    } else
        snprintf(name, sizeof name, "%s %s", e.symbol, e.name);
}
static int moved(unsigned z, int dx, int dy, bool sh, bool held) {
    const auto &e = element(z);
    if (sh && dx) {
        if (held && ((z == 118 && dx > 0) || (z == 1 && dx < 0)))
            return int(z);
        return int(z) + dx < 1 ? 118 : int(z) + dx > 118 ? 1 : int(z) + dx;
    }
    if (dx) {
        for (int c = int(e.column) + dx; c >= 0 && c < 18; c += dx)
            if (chart[e.row][c])
                return chart[e.row][c];
        if (held && ((e.row == 8 && dx > 0) || (e.row == 0 && dx < 0)))
            return int(z);
        int nr = (int(e.row) + dx + 9) % 9;
        for (int c = dx > 0 ? 0 : 17; c >= 0 && c < 18; c += dx)
            if (chart[nr][c])
                return chart[nr][c];
        return int(z);
    }
    if (dy) {
        for (int r = int(e.row) + dy; r >= 0 && r < 9; r += dy) {
            if (chart[r][e.column])
                return chart[r][e.column];
            // Skip blank regions without losing relative column any more
            // than the nearest real element requires.
            for (int delta = 1; delta < 18; delta++) {
                int left = int(e.column) - delta, right = int(e.column) + delta;
                if (left >= 0 && chart[r][left]) return chart[r][left];
                if (right < 18 && chart[r][right]) return chart[r][right];
            }
        }
    }
    return int(z);
}
} // namespace

const char *periodicBadge(unsigned z, char (&buf)[24]) {
    if (z < 1 || z > 118)
        return nullptr;
    snprintf(buf, sizeof buf, "%s %u", elements[z - 1].symbol, z);
    return buf;
}

void App::openPeriodic(const StripSpec &spec) {
    ptZSlot = ptArSlot = -1;
    ptDetail = false;
    ptDigits = 0;
    ptAlpha = 0;
    ptSym[0] = 0;
    ptJump = 0;
    ptZ = 1;
    if (spec.argCount) {
        int z = findParam(*b, spec.args[0]), ar = findParam(*b, spec.args[1]);
        if (z < 0 || ar < 0 || z == ar) {
            problem(UI_TR("Need two distinct params: Z,Ar", "需要两个独立参数 Z,Ar"));
            return;
        }
        ptZSlot = int8_t(z);
        ptArSlot = int8_t(ar);
        double start = b->rule[z].value;
        if (isfinite(start) && start >= 1 && start <= 118 && floor(start) == start)
            ptZ = uint8_t(start);
    }
    mode = PeriodicTable;
}
void App::periodicKey(unsigned k, int digit, int dx, int dy, bool sh) {
    if (k == KEY_F6 || k == KEY_ON) {
        if (ptAlpha) {
            ptAlpha = 0;
            ptSym[0] = 0;
        } else if (ptDigits) {
            ptDigits = 0;
            ptJump = 0;
        } else if (ptDetail)
            ptDetail = false;
        else
            cancel();
        return;
    }
    if (k == KEY_ALPHA) {
        if (ptAlpha) {
            ptAlpha = 0;
            ptSym[0] = 0;
        } else {
            ptAlpha = 1;
            ptDigits = 0;
            ptJump = 0;
            ptSym[0] = 0;
        }
        return;
    }
    if (k == KEY_F2) {
        if (ptDigits) {
            ptDigits = 0;
            ptJump = 0;
            ptAlpha = 1;
            ptSym[0] = 0;
        } else if (ptAlpha) {
            ptAlpha = 0;
            ptSym[0] = 0;
            ptDigits = 255;
            ptJump = 0;
        } else {
            ptDigits = 255;  // empty Z input
            ptJump = 0;
            ptAlpha = 0;
            ptSym[0] = 0;
        }
        return;
    }
    if (ptAlpha) {
        if (k == KEY_BACKSPACE) {
            size_t len = strlen(ptSym);
            if (len > 0)
                ptSym[len - 1] = 0;
            else
                ptAlpha = 0;
            return;
        }
        if (k == KEY_ENTER || k == KEY_F5) {
            unsigned found = findElementBySymbol(ptSym);
            if (found >= 1 && found <= 118) {
                ptZ = uint8_t(found);
                ptAlpha = 0;
                ptSym[0] = 0;
            } else
                say(UI_TR("Element not found", "未找到该元素"));
            return;
        }
        char ch = mapAlphaChar(k, false);
        if (ch >= 'a' && ch <= 'z') {
            size_t len = strlen(ptSym);
            if (len < 2) {
                ptSym[len] = len == 0 ? char(ch - 'a' + 'A') : ch;
                ptSym[len + 1] = 0;
            }
        }
        return;
    }
    if (digit >= 0) {
        if (!ptDigits || ptDigits == 255) {
            ptDigits = 1;
            ptJump = uint16_t(digit);
        } else if (ptDigits < 3) {
            ptJump = uint16_t(ptJump * 10 + digit);
            ptDigits++;
        }
        return;
    }
    if (ptDigits) {
        if (k == KEY_BACKSPACE && ptDigits != 255) {
            ptJump /= 10;
            if (!--ptDigits) ptDigits = 255;
        } else if (k == KEY_ENTER || k == KEY_F5) {
            if (ptJump >= 1 && ptJump <= 118) {
                ptZ = uint8_t(ptJump);
                ptDigits = 0;
                ptJump = 0;
            } else
                say(UI_TR("Z must be 1..118", "请输入1到118"));
        }
        return;
    }
    if (k == KEY_F1 || k == KEY_ENTER) {
        ptDetail = !ptDetail;
        return;
    }
    if (k == KEY_F3 || k == KEY_F4) {
        ptZ = uint8_t(moved(ptZ, k == KEY_F3 ? -1 : 1, 0, true, false));
        return;
    }
    if (dx || dy) {
        ptZ = uint8_t(moved(ptZ, dx, dy, sh, heldNav));
        return;
    }
    if (k != KEY_F5) return;
    if (ptArSlot < 0 || ptZSlot < 0) {
        cancel();
        return;
    }
    const auto &e = element(ptZ);
    double ar = 0;
    if (!hasWeight(e) || !number(e.weight, ar)) {
        say(UI_TR("No standard Ar; not adopted", "无标准原子量，未采用"));
        return;
    }
    if (blocked || b->readonly || clampParam(*b, unsigned(ptArSlot), ar) != ar ||
        clampParam(*b, unsigned(ptZSlot), ptZ) != ptZ) {
        say(UI_TR("Read only or bounds; unchanged", "只读或超出范围，未采用"));
        return;
    }
    // All predicates passed. Both parameters are updated atomically.
    b->rule[ptZSlot].value = ptZ;
    b->rule[ptArSlot].value = ar;
    b->change();
    dirty = true;
    cancel();
    say(UI_TR("Z and Ar adopted", "已采用 Z 和 Ar"));
}
void App::drawPeriodic() {
    d->beginFrame();
    d->clear(UI_COL_WHITE);
    d->fillBand(0, 0, 256, 13, UI_COL_SURFACE);
    d->draw_hline(0, 255, 12, UI_COL_BORDER);
    label(d, 5, 0, 140, 12, UI_COL_INK, UI_TR("Periodic table", "元素周期表"));
    char tag[24];
    snprintf(tag, sizeof tag, "Z %u / 118", unsigned(ptZ));
    label(d, 178, 3, 75, 8, UI_COL_SECONDARY, tag);
    if (ptAlpha)
        label(d, 150, 3, 24, 8, UI_COL_INK, "A-Z");
    else if (shifted())
        UI_Chrome::modifier(d, 152, true);
    const auto &e = element(ptZ);
    char name[32], line[64];
    localizedElement(e, name);
    const bool searching = ptDigits != 0 || ptAlpha != 0;
    if (ptDetail && !searching) {
        const char *st = stateLabel(e);
        const char *fm = family(e);
        if (ui_language_zh) {
            line[0] = '\x1f';
            snprintf(line + 1, sizeof line - 1, "%s · %s", st + 1, fm + 1);
        } else {
            snprintf(line, sizeof line, "%s / %s", st, fm);
        }
        // Long English family names (e.g. Alkaline earth) need more
        // than the old fixed 114px suffix slot. Right-align the measured
        // status; give the name exactly the remaining left space.
        int rx = 248 - d->measure_text_px(line, 12);
        if (rx < 16) rx = 16;
        label(d, 8, 16, rx - 12, 12, UI_COL_INK, name);
        label(d, rx, 16, 248 - rx, 12, UI_COL_SECONDARY, line);

        // Relative atomic mass Ar is dimensionless. The familiar numeric
        // correspondence to molar mass M in g/mol is explicitly approximate.
        if (hasWeight(e))
            snprintf(line, sizeof line, "Z=%u Ar=%s  M~%s g/mol", unsigned(ptZ), e.weight, e.weight);
        else
            snprintf(line, sizeof line, "Z=%u   A=%s", unsigned(ptZ), e.weight);
        label(d, 8, 32, 240, 12, UI_COL_INK, line);

        if (e.row < 7) {
            if (ui_language_zh) {
                line[0] = '\x1f';
                snprintf(line + 1, sizeof line - 1, "第 %u 周期 / %u 族", period(e), unsigned(e.column + 1));
            } else {
                snprintf(line, sizeof line, "Period %u / Group %u", period(e), unsigned(e.column + 1));
            }
        } else {
            if (ui_language_zh) {
                line[0] = '\x1f';
                snprintf(line + 1, sizeof line - 1, "第 %u 周期 / %s", period(e), e.row == 7 ? "镧系" : "锕系");
            } else {
                snprintf(line, sizeof line, "Period %u / f-block", period(e));
            }
        }
        label(d, 8, 48, 152, 12, UI_COL_INK, line);

        if (e.en100) {
            if (ui_language_zh) {
                line[0] = '\x1f';
                snprintf(line + 1, sizeof line - 1, "电负性 %u.%02u", unsigned(e.en100 / 100), unsigned(e.en100 % 100));
            } else {
                snprintf(line, sizeof line, "EN %u.%02u", unsigned(e.en100 / 100), unsigned(e.en100 % 100));
            }
        } else {
            if (ui_language_zh) {
                line[0] = '\x1f';
                snprintf(line + 1, sizeof line - 1, "电负性 --");
            } else {
                snprintf(line, sizeof line, "EN --");
            }
        }
        int ew = d->measure_text_px(line, 12);
        label(d, ew < 96 ? 248 - ew : 154, 48, 96, 12, UI_COL_SECONDARY, line);

        label(d, 8, 64, 44, 12, UI_COL_SECONDARY, UI_TR("e-:", "电子层"));
        label(d, ui_language_zh ? 50 : 30, 67, 200, 8, UI_COL_INK, e.config);

        label(d, 8, 81, 240, 12, UI_COL_SECONDARY,
              hasWeight(e) ? UI_TR("Abridged standard atomic weight", "简表标准原子量") :
                             UI_TR("Isotope mass number; not Ar", "核素质量数，不是原子量"));
        label(d, 8, 96, 240, 8, UI_COL_MUTED, hasWeight(e) ? "CIAAW 2024" : "CIAAW / NUBASE 2026");
    } else {
        constexpr int bx = 18, cw = 13, top = 21;
        for (int c = 0; c < 18; c++) {
            unsigned n = unsigned(c + 1);
            uint8_t ink = e.row < 7 && e.column == c ? UI_COL_INK : UI_COL_MUTED;
            int gx = bx + c * cw + (n >= 10 ? 2 : 4);
            if (n >= 10) {
                groupDigit(d, gx, 15, n / 10, ink);
                gx += 4;
            }
            groupDigit(d, gx, 15, n % 10, ink);
        }
        for (int r = 0; r < 9; r++) {
            int y = top + r * 10 + (r >= 7 ? 1 : 0);
            char index[4];
            if (r < 7) {
                index[0] = char('1' + r); index[1] = 0;
            } else
                copy(index, r == 7 ? "Ln" : "An");
            label(d, 1, y + 1, 16, 8, UI_COL_MUTED, index);
            for (int c = 0; c < 18; c++) {
                unsigned z = chart[r][c];
                int x = bx + c * cw;
                if (!z) {
                    if (c == 2 && (r == 5 || r == 6)) {
                        d->fillBand(x, y, 12, 9, UI_COL_PILL_BG);
                        centered(d, x, y + 1, 12, 8, UI_COL_SECONDARY, "*");
                    }
                    continue;
                }
                const auto &v = element(z);
                d->fillBand(x, y, 12, 9, z == ptZ ? UI_COL_INK : shade(v));
                centered(d, x, y + 1, 12, 8, z == ptZ ? UI_COL_WHITE : UI_COL_INK, v.symbol);
            }
        }
        // The otherwise empty middle of periods 1–3 is a non-overlapping
        // 127 x 29 px inspection area, allowing two lines without shrinking
        // any of the 118 symbols or obscuring the table.
        const int x = 45, w = 127;
        d->draw_round_rect(x, 21, w, 29, UI_COL_BORDER, UI_COL_WHITE);
        if (ptAlpha) {
            snprintf(line, sizeof line, "Sym: %s", ptSym[0] ? ptSym : "_");
            centered(d, x + 2, 22, w - 4, 12, UI_COL_INK, line);
            unsigned match = findElementBySymbol(ptSym);
            if (match >= 1 && match <= 118) {
                const auto &m = element(match);
                snprintf(line, sizeof line, "%s Z%u %s", m.symbol, match, m.weight);
                centered(d, x + 2, 39, w - 4, 8, UI_COL_INK, line);
            } else {
                centered(d, x + 2, 39, w - 4, 8, UI_COL_MUTED,
                         ptSym[0] ? "No match" : "A-Z / ENTER");
            }
        } else if (ptDigits) {
            if (ptDigits == 255)
                copy(line, "Z: _");
            else
                snprintf(line, sizeof line, "Z: %u", unsigned(ptJump));
            centered(d, x + 2, 22, w - 4, 12, UI_COL_INK, line);
            if (ptDigits != 255 && ptJump >= 1 && ptJump <= 118) {
                const auto &m = element(ptJump);
                snprintf(line, sizeof line, "%s  %s%s", m.symbol, hasWeight(m) ? "Ar=" : "A=", m.weight);
                centered(d, x + 2, 39, w - 4, 8, UI_COL_INK, line);
            } else {
                centered(d, x + 2, 39, w - 4, 8, UI_COL_MUTED, "1..118 / F2:Sym");
            }
        } else {
            centered(d, x + 2, 23, w - 4, 12, UI_COL_INK, name);
            snprintf(line, sizeof line, "Z%u  %s%s", unsigned(ptZ), hasWeight(e) ? "Ar=" : "A=", e.weight);
            centered(d, x + 2, 38, w - 4, 8, UI_COL_INK, line);
        }
    }
    if (*message) {
        d->fillBand(0, 0, 256, 12, UI_COL_SURFACE);
        label(d, 4, 0, 248, 12, UI_COL_INK, message);
    }
    bool bind = ptZSlot >= 0 && ptArSlot >= 0;
    if (ptAlpha)
        keys("", UI_TR("Z", "序数"), "", "", "OK", UI_TR("Cancel", "取消"));
    else if (ptDigits)
        keys("", UI_TR("Sym", "符号"), "", "", "OK", UI_TR("Cancel", "取消"));
    else
        keys(ptDetail ? UI_TR("Table", "表") : UI_TR("Info", "详情"), UI_TR("Find", "查找"),
             UI_TR("Prev", "上个"), UI_TR("Next", "下个"),
             bind ? (hasWeight(e) ? UI_TR("Use", "采用") : "") : UI_TR("Done", "完成"),
             UI_TR("Back", "返回"));
    d->endFrame();
}
} // namespace sheet
