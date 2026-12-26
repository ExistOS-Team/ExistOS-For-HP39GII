#pragma once
#include "CalcResidual.h"
#include "CalcDecimal.h"
#include "UICore.h"
#include "UILang.h"
#include "keyboard_gii39.h"

enum StatsPage : uint8_t {
    STAT_OFF, STAT_X, STAT_Y, STAT_FIT, STAT_GRAPH,
    STAT_BOX_X, STAT_BOX_Y, STAT_RESIDUAL
};

// Compact read-only dataset summary/scatter/box/residual viewer used by
// Python's show_data() (implemented in CalcDataPreview.cpp).
namespace stats_view {
struct Trace {
    uint8_t x, y, rim[24];
    bool valid;
    uint8_t peak;
};
inline bool isPlot(StatsPage p) { return p == STAT_GRAPH || p == STAT_RESIDUAL; }
inline bool summary(StatsPage p) { return p == STAT_X || p == STAT_Y || p == STAT_FIT; }
const char *plotKey(StatsPage p);
const char *axisKey(int i, StatsPage p, bool paired);
const char *title(StatsPage page);
void caption(char *out, size_t cap, const CalcStats &s, StatsPage p, int slot);
StatsPage select(unsigned key, StatsPage p, bool paired);
bool move(unsigned key, const CalcStats &s, StatsPage page, uint8_t &point, const Trace &t);
double value(const CalcStats &s, StatsPage page, unsigned i);
void draw(UI_Display *d, const CalcStats &s, StatsPage page, unsigned point, int slot, Trace &t, char *cache);
void repaint(UI_Display *d, const CalcStats &s, StatsPage page, unsigned point, Trace &t, const char *cache);
} // namespace stats_view
