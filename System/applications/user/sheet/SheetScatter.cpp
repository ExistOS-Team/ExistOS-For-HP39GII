#include "SheetScatter.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"

namespace sheet {
namespace {
inline void locate(ScatterTrace::Point p, unsigned b, int &x, int &y) {
    if (b<18) {
        const bool bottom=b>=9;
        x=int(p.x)-4+int(bottom ? b-9 : b);
        y=int(p.y)+(bottom ? 4 : -4);
    } else {
        const bool right=b>=25;
        x=int(p.x)+(right ? 4 : -4);
        y=int(p.y)-3+int(right ? b-25 : b-18);
    }
}
uint32_t span(int a, int b) {
    return a>b ? 0 : ((uint32_t(1)<<(b-a+1))-1)<<a;
}
}
void ScatterTrace::restore(UI_Display *d) const {
    for (unsigned b=0; b<32; ++b) if (changed&(uint32_t(1)<<b)) {
        int x,y;
        locate(mark,b,x,y);
        d->draw_point(x,y,under[b]);
    }
}
void ScatterTrace::draw(UI_Display *d,unsigned n,unsigned selected) {
    row=uint16_t(selected);
    changed=0;
    mark=selected<n ? points[selected] : Point{};
    if (!mark.x) return;
    // Legacy drawing order: later 5x5 samples can cover the trace outline.
    // Intersect their (integer) boxes with each of its four sides.
    uint32_t covered=0;
    for (unsigned i=selected+1; i<n; ++i) {
        const Point p=points[i];
        if (!p.x) continue;
        const int dx=int(p.x)-mark.x, dy=int(p.y)-mark.y;
        if (dx<-6||dx>6||dy<-6||dy>6) continue;
        const int x0=dx+2>0 ? dx+2 : 0, x1=dx+6<8 ? dx+6 : 8;
        const int y0=dy+2>0 ? dy+2 : 0, y1=dy+6<8 ? dy+6 : 8;
        if (y0==0) covered|=span(x0,x1);
        if (y1==8) covered|=span(x0,x1)<<9;
        const uint32_t side=span(y0>0 ? y0-1 : 0, y1<8 ? y1-1 : 6);
        if (x0==0) covered|=side<<18;
        if (x1==8) covered|=side<<25;
    }
    for (unsigned b=0; b<32; ++b) {
        const uint32_t mask=uint32_t(1)<<b;
        if (covered&mask) continue;
        int x,y;
        locate(mark,b,x,y);
        const auto base=d->pixelAt(x,y);
        // The small numeric axis labels are the only muted ink in this
        // region. They are drawn over the plot, so preserve their pixels.
        if (base==UI_COL_INK || base==UI_COL_MUTED) continue;
        under[b]=base;
        changed|=mask;
        d->draw_point(x,y,UI_COL_INK);
    }
}
} // namespace sheet
