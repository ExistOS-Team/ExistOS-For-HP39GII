#include "CalcInternal.h"
#include "CalcFrozenGraph.h"
#include "CalcPlotRender.h"
#include "CalcLocalAnalysis.h"
#include "CalcGraphPrivate.h"

namespace calc_internal {
// Plot job queue, viewport, native/overflow samples and trace projections.
/* ============================================================================
 * Plot Math & Resampling Helpers
 * ============================================================================ */

bool mixedActive(const CalcState *st) {return st->mixed && st->mixed->active();}
calc_data::Overlay *datasetAt(const CalcState *st,uint16_t id){
    if(!st->mixed||st->mixed->dataId==id)return st->dataOverlay;
    const auto *p=st->mixed->dataset(id);return p?p->o:nullptr;
}
unsigned visibleDataCount(const CalcState *st){
    unsigned n=unsigned(st->dataOverlay&&st->dataOverlay->enabled);
    if(st->mixed)for(auto *p=st->mixed->savedData;p;p=p->next)n+=unsigned(p->o->enabled);
    return n;
}
bool dataActive(const CalcState *st) {return visibleDataCount(st)!=0;}
bool selectDataset(CalcState *st,uint16_t id){
    auto &m=*st->mixed;if(!id)return false;if(m.dataId==id)return st->dataOverlay!=nullptr;
    auto *p=m.dataset(id);if(!p)return false;
    std::swap(st->dataOverlay,p->o);std::swap(m.frozen,p->frozen);std::swap(m.dataId,p->id);return true;
}
bool overlayActive(const CalcState *st) {return mixedActive(st)||dataActive(st);}
uint8_t mixedColor(const calc_mixed::Layers &m,unsigned i) {
    const unsigned k=unsigned(m.kinds[i]);unsigned ordinal=0;
    for(unsigned j=0;j<i;++j)ordinal+=m.kinds[j]==m.kinds[i];
    static constexpr uint8_t shades[6][4]={{UI_COL_INK,68,102,136},{UI_COL_SECONDARY,68,136,17},{UI_COL_MUTED,136,68,17},{34,85,119,153},{153,170,136,187},{34,68,102,136}};
    return shades[k][ordinal%4];
}

void plotObjectLabel(const CalcState *st,int slot,char (&label)[12]) {
    if(st->mixed&&slot>=0&&slot<CALC_PLOT_SLOTS&&st->mixed->scalarIds[slot])
        snprintf(label,sizeof(label),"G%u",st->mixed->displayNumber(st->mixed->scalarIds[slot]));
    else snprintf(label,sizeof(label),"f%d",slot>=0?slot+1:1);
}
bool plotSlotEnabled(const CalcState *st, int slot) {
    return st != NULL && slot >= 0 && slot < CALC_PLOT_SLOTS &&
           st->plot_enabled[slot] &&
           st->plot_expr[slot][0] != '\0';
}

// One stable live projection from registered object order to physical
// scalar slots. Include a legacy/unregistered active slot at the end once.
int activePlotSlots(const CalcState *st,int (&slots)[CALC_PLOT_SLOTS]) {
    if (!st) return 0;
    int n=0;
    unsigned seen=0;
    auto add=[&](int slot) {
        if (plotSlotEnabled(st,slot)&&!(seen&(1U<<slot))) {
            slots[n++]=slot;seen|=1U<<slot;
        }
    };
    if(st->mixed)for(unsigned row=0;row<st->mixed->orderN;++row)
        add(st->mixed->scalarAtRow(row));
    for(int slot=0;slot<CALC_PLOT_SLOTS;++slot)add(slot);
    return n;
}

int firstActivePlotSlot(const CalcState *st) {
    int slots[CALC_PLOT_SLOTS];
    return activePlotSlots(st,slots)?slots[0]:-1;
}

int nextActivePlotSlot(const CalcState *st,int cur,int dir) {
    int slots[CALC_PLOT_SLOTS];const int n=activePlotSlots(st,slots);
    if (!n)return -1;
    for(int i=0;i<n;++i)
        if(slots[i]==cur)return slots[(i+n+dir)%n];
    return slots[0];
}

int activePlotCount(const CalcState *st) {
    int slots[CALC_PLOT_SLOTS];return activePlotSlots(st,slots);
}

static void applyAutoYRange(CalcState *st, double ymin, double ymax) {
    if (!isfinite(ymin) || !isfinite(ymax) || ymin > ymax) {
        st->plot_y_min = PLOT_DEFAULT_YMIN;
        st->plot_y_max = PLOT_DEFAULT_YMAX;
        return;
    }
    double span = ymax - ymin;
    if (span < 1e-6) {
        double mid = 0.5 * (ymin + ymax);
        double pad = (fabs(mid) > 1.0) ? (fabs(mid) * 0.25) : 1.0;
        st->plot_y_min = mid - pad;
        st->plot_y_max = mid + pad;
    } else {
        st->plot_y_min = ymin;
        st->plot_y_max = ymax;
    }
}

bool plotSamplesMatchView(const CalcState *st, int slot);

static bool applyMergedAutoYRange(CalcState *st) {
    if (st == NULL) return false;
    double ymin = 1e30;
    double ymax = -1e30;
    bool found = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!plotSamplesMatchView(st, s) || st->plot_data[s].is_implicit) {
            continue;
        }
        const CalcPlotData &d = st->plot_data[s];
        double a = d.local_y ? d.y_min : double(d.y_min_auto);
        double b = d.local_y ? d.y_max : double(d.y_max_auto);
        if (!isfinite(a) || !isfinite(b) || a > b) continue;
        if (!found || a < ymin) ymin = a;
        if (!found || b > ymax) ymax = b;
        found = true;
    }
    if (!found) return false;
    applyAutoYRange(st, ymin, ymax);
    return true;
}

bool usableAxis(double lo, double hi, int count) {
    const double span = hi - lo;
    if (!(span > 0) || !isfinite(span) || !isfinite(PLOT_W / span)) return false;
    // Testing just the first/last addition accepts a step barely over
    // half an ULP. Interior columns can still repeat (1e15..1e15+20).
    // Bound the largest *inward* binary64 gap, not the outward gap at
    // a power of two. Exactly one representable value per column is OK.
    static_assert(sizeof(double)==8 && DBL_MANT_DIG==53, "binary64 axes");
    double edge = fabs(lo) > fabs(hi) ? fabs(lo) : fabs(hi), prev;
    uint64_t bits;
    memcpy(&bits, &edge, sizeof(bits));
    --bits;
    memcpy(&prev, &bits, sizeof(prev));
    return span >= (edge - prev) * (count-1);
}

// Pan is a transaction: never publish one overflowing endpoint to the
// sampler or discard a precise Trace position on a rejected move.
bool panAxis(CalcState *st, double &lo, double &hi, int direction, int count) {
    const double delta = direction * 0.15 * (hi - lo);
    const double next_lo = lo + delta, next_hi = hi + delta;
    if (!usableAxis(next_lo, next_hi, count) || next_lo == lo || next_hi == hi) {
        setToast(st, UI_TR("Pan: range/precision limit","平移已达范围或精度上限"));
        return false;
    }
    lo = next_lo;
    hi = next_hi;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
    return true;
}

double tableStep(const CalcState *st) {
    return st->table_custom_step > 0.0 ? st->table_custom_step :
           kTableSteps[st->table_step_idx % TABLE_STEP_COUNT];
}

double tableCoordinate(double anchor, double step, int row) {
    return row == 0 ? anchor : anchor + step * (double)row;
}

double tableX(const CalcState *st) {
    return tableCoordinate(st->table_x0, tableStep(st), st->table_row);
}

bool usableTable(double anchor, double step, int row) {
    if (!(step > 0) || !isfinite(step) || row > INT32_MAX - 6) return false;
    // Validate exactly the expression used to render each visible row
    // plus the next page boundary, including the interior rounding cases.
    double prev = tableCoordinate(anchor, step, row);
    if (!isfinite(prev)) return false;
    for (int i = 1; i <= 6; ++i) {
        const double next = tableCoordinate(anchor, step, row + i);
        if (!(next > prev) || !isfinite(next)) return false;
        prev = next;
    }
    return true;
}

// On a 12-character axis, a valid dx can be much smaller than the
// displayed unit in the last place. Avoid changing scale for ordinary
// tables; 5 significant digits suffice for the narrowest fallback cell.
uint8_t tableDigits(const CalcState *st, int delta) {
    if (st->table_detail) return 17;
    const double mag = fabs(tableX(st)), step = tableStep(st);
    if (mag * 1.25e-4 < step) return 9;
    if (mag * 1e-12 > step) return 0;
    // Only in the transition band: confirm that *all* actual labels fit
    // without aliasing. Changing format forces a full repaint below.
    // During a valid one-row scroll five labels from a 12-digit frame
    // already passed both checks. Recheck the incoming adjacent pair.
    if (st->table_digits != 12) delta = 0;
    char prev[13] = {}, value[32];
    for (int r=delta > 0 ? 4 : 0; r<(delta < 0 ? 2 : 6); ++r) {
        const double x = tableCoordinate(st->table_x0, step, st->table_row+r);
        calc_decimal::format(value, x, 12);
        if (strlen(value) >= sizeof(prev) || !strcmp(value, prev)) return 0;
        strcpy(prev, value);
    }
    return 12;
}

int tableBand(int row) { return (row / 1000) * 1000; }

double tableBase(const CalcState *st) {
    // Keep the same origin while moving inside a band. Use actual rounded
    // grid coordinates, not r*dx (which can be different by one ULP).
    return tableCoordinate(st->table_x0, tableStep(st), tableBand(st->table_row));
}

void tableChoose(CalcState *st, int slot, bool /*gridFocus*/) {
    int slots[CALC_PLOT_SLOTS];const int n=activePlotSlots(st,slots);
    int i=0;
    while(i<n&&slots[i]!=slot)++i;
    if(i==n)i=0;
    const int offset=i>0&&i+1==n?i-1:i;
    st->table_col_offset=offset;
    st->table_fn=n?slots[i]:-1;
    // Both the selected heading underline and copy target are derived
    // from the same slot; they must change together.
    st->dirty_mask=CALC_DIRTY_FULL;
}

void applySquareYRange(CalcState *st, double center_y,bool equalPaper) {
    if (st == NULL) return;
    double x_span = st->plot_x_max - st->plot_x_min;
    if (!(x_span > 0.0) || !isfinite(x_span)) {
        st->plot_x_min = PLOT_DEFAULT_XMIN;
        st->plot_x_max = PLOT_DEFAULT_XMAX;
        x_span = PLOT_DEFAULT_XMAX - PLOT_DEFAULT_XMIN;
    }
    double half_y = 0.5 * x_span * (equalPaper?PLOT_PIXEL_ASPECT:PLOT_SAMPLE_ASPECT);
    if (!usableAxis(center_y - half_y, center_y + half_y, CALC_PLOT_IMPL_H)) center_y = 0;
    st->plot_y_min = center_y - half_y;
    st->plot_y_max = center_y + half_y;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    st->plot_y_fitted = false;
}

static void ensureSquareCurveVisible(CalcState *st) {
    if (st == NULL) return;
    double raw_min = 1e30, raw_max = -1e30;
    bool any_visible = false;
    bool any_finite = false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (!plotSamplesMatchView(st, s)) continue;
        const CalcPlotData &d = st->plot_data[s];
        if (d.is_implicit || d.count <= 0) continue;
        for (int i = 0; i < d.count; i++) {
            double y = d.sampleY(i);
            if (!isfinite(y)) continue;
            any_finite = true;
            if (y >= st->plot_y_min && y <= st->plot_y_max) {
                any_visible = true;
                break;
            }
            if (y < raw_min) raw_min = y;
            if (y > raw_max) raw_max = y;
        }
        if (any_visible) return;
    }
    if (!any_finite || any_visible) return;

    double half_y = 0.5 * (st->plot_y_max - st->plot_y_min);
    if (!(half_y > 0.0)) return;
    double cy = 0.5 * (raw_min + raw_max);
    if ((raw_max - raw_min) > 1.6 * half_y) {
        cy = (raw_min > st->plot_y_max) ? (raw_min + 0.6 * half_y) : (raw_max - 0.6 * half_y);
    }
    applySquareYRange(st, cy);
}

void queuePlotCompile(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (st->plot_pending && st->plot_pending_slot == slot &&
        st->plot_pending_revision == st->plot_revision[slot] &&
        st->plot_pending_deg == st->deg_mode &&
        st->pending_x_min == st->plot_x_min && st->pending_x_max == st->plot_x_max &&
        st->pending_y_min == st->plot_y_min && st->pending_y_max == st->plot_y_max) {
        // SYMB -> PLOT -> NUM may request the very same in-flight result.
        st->plot_compile_queue &= (uint8_t)~(1U << slot);
        return;
    }
    st->plot_compile_queue |= (uint8_t)(1U << slot);
}

bool plotSlotPending(const CalcState *st, int slot) {
    return ((st->plot_compile_queue & (1U << slot)) != 0U) ||
           (st->plot_pending && st->plot_pending_slot == slot);
}

bool localPlot(const CalcState *st,int slot){
    return st->mixed&&slot>=0&&slot<CALC_PLOT_SLOTS&&st->mixed->local[slot].enabled;
}
bool sampleLocalPlot(CalcState *st,int slot,bool compile){
    if(!localPlot(st,slot)||st->engine.isBusy())return false;
    const auto &p=st->mixed->local[slot];
    if(compile&&!st->engine.compileLocalPlot(slot,st->plot_expr[slot],p.value))return false;
    if(!compile&&!st->engine.updateLocalPlot(slot,p.value))return false;
    if(st->measured_slot==slot)st->measured_slot=-1;
    ++st->plot_revision[slot];st->plot_deg_compiled[slot]=st->deg_mode;
    st->plot_data[slot].releaseImplicitBits();st->plot_data[slot].is_implicit=false;
    st->engine.evalPlotFast(st->plot_x_min,st->plot_x_max,PLOT_W,st->deg_mode,&st->plot_data[slot],slot,st->plot_sort_scratch);
    st->plot_compile_queue&=uint8_t(~(1u<<slot));st->dirty_mask=CALC_DIRTY_FULL;
    return true; // accepted RPN, even if current viewport has no finite points
}
void startQueuedPlotCompile(CalcState *st) {
    if (st->plot_compile_queue == 0U || st->plot_pending ||
        !st->engine.isReady() || st->engine.isBusy()) return;

    /* Drain the 4 slots independently. A new viewport replaces a queued
     * request for a slot while leaving other slots' requests intact. */
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        uint8_t bit = (uint8_t)(1U << slot);
        if ((st->plot_compile_queue & bit) == 0U) continue;
        if (!plotSlotEnabled(st, slot)) {
            st->plot_compile_queue &= (uint8_t)~bit;
            continue;
        }
        if(localPlot(st,slot)){
            if(!sampleLocalPlot(st,slot,true)){
                st->plot_compile_queue&=uint8_t(~bit);st->plot_data[slot].valid=false;
                setToast(st,UI_TR("Invalid local parameter formula","局部参数公式无效"));
            }
            continue;
        }
        // The slot is invalidated on every edit and CAS reset. Reuse only
        // the program of a previously accepted result at the same angle mode.
        const bool reuse = st->plot_data[slot].used_fast_rpn &&
                           st->plot_deg_compiled[slot] == st->deg_mode &&
                           st->engine.isImplicitPlot(slot) && st->engine.hasFastPlot(slot);
        if (!st->engine.beginPlotCompile(st->plot_expr[slot], st->deg_mode,
                                         st->plot_x_min, st->plot_x_max,
                                         st->plot_y_min, st->plot_y_max,
                                         PLOT_W, slot, reuse)) return;
        st->plot_compile_queue &= (uint8_t)~bit;
        if (!reuse) st->plot_data[slot].used_fast_rpn = false;
        st->plot_pending = true;
        st->plot_pending_slot = slot;
        st->pending_x_min = st->plot_x_min;
        st->pending_x_max = st->plot_x_max;
        st->pending_y_min = st->plot_y_min;
        st->pending_y_max = st->plot_y_max;
        st->plot_pending_revision = st->plot_revision[slot];
        st->plot_pending_deg = st->deg_mode;
        refreshIndicators(st, false);
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
}

bool plotSamplesMatchView(const CalcState *st, int slot) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSlotEnabled(st, slot) || !data.valid ||
        st->plot_deg_compiled[slot] != st->deg_mode || plotSlotPending(st, slot) ||
        data.x_min != st->plot_x_min || data.x_max != st->plot_x_max) {
        return false;
    }
    if (data.is_implicit &&
        (data.y_min != st->plot_y_min || data.y_max != st->plot_y_max)) {
        return false;
    }
    return true;
}

bool plotRpnReady(const CalcState *st, int slot) {
    return !st->reset_pending && !plotSlotPending(st, slot) &&
           st->plot_deg_compiled[slot] == st->deg_mode && st->plot_data[slot].used_fast_rpn &&
           st->engine.hasFastPlot(slot);
}

void invalidatePlotSlot(CalcState *st, int slot) {
    if (slot < 0 || slot >= CALC_PLOT_SLOTS) return;
    if (slot == st->measured_slot) st->measured_slot = -1;
    ++st->plot_revision[slot];
    st->plot_data[slot].valid = false;
    st->plot_data[slot].used_fast_rpn = false;
    st->plot_data[slot].is_implicit = false;
    st->plot_data[slot].err_msg[0] = '\0';
    st->plot_data[slot].clearLocalY();
    st->plot_data[slot].releaseImplicitBits();
}

bool initialPlotWindow(const CalcState *st) {
    return !st->plot_y_fitted && !st->plot_autofit_pending &&
           st->plot_x_min == PLOT_DEFAULT_XMIN && st->plot_x_max == PLOT_DEFAULT_XMAX &&
           st->plot_y_min == PLOT_DEFAULT_YMIN && st->plot_y_max == PLOT_DEFAULT_YMAX;
}

void clearPlotSlot(CalcState *st, int slot) {
    st->plot_expr[slot][0] = '\0';
    if(st->mixed)st->mixed->local[slot]=graph_form::Parameter{};
    st->plot_enabled[slot] = false;
    st->plot_compile_queue &= (uint8_t)~(1U << slot);
    invalidatePlotSlot(st, slot);
    if (st->plot_trace_fn == slot) st->plot_trace_fn = firstActivePlotSlot(st);
}

bool anyPlotImplicit(const CalcState *st) {
    if (st == NULL) return false;
    for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
        if (plotSlotEnabled(st, s) &&
            (st->plot_data[s].is_implicit || st->engine.isImplicitPlot(s))) {
            return true;
        }
    }
    return false;
}

// Auto Y and automatic centering belong to the viewport. A failed last
// slot must not suppress the usable curves, or cause that slot to be retried.
// Known implicit bitmaps do not contribute a y range; fit before drawing
// them again when the remaining explicit curves are already available.
void settlePlotView(CalcState *st) {
    if (!st->plot_autofit_pending && !st->plot_autocenter_pending) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (plotSlotEnabled(st, slot) && plotSlotPending(st, slot) &&
            !st->plot_data[slot].is_implicit) return;
    }
    const bool fit = st->plot_autofit_pending;
    st->plot_autofit_pending = st->plot_autocenter_pending = false;
    const double lo = st->plot_y_min, hi = st->plot_y_max;
    if (fit) {
        if (!applyMergedAutoYRange(st)) {
            setToast(st, UI_TR("Auto Y needs a real y=f(x)","自动 Y 需要实数曲线 y=f(x)"));
            return;
        }
        st->plot_y_fitted = true;
    } else if (!st->plot_y_fitted) {
        ensureSquareCurveVisible(st);
    }
    if (lo == st->plot_y_min && hi == st->plot_y_max) return;
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        const CalcPlotData &data = st->plot_data[slot];
        if (plotSlotEnabled(st, slot) && data.valid && data.is_implicit &&
            !plotSamplesMatchView(st, slot)) {
            queuePlotCompile(st, slot);
        }
    }
}

__attribute__((noinline)) void refreshLiveBook(CalcState *st) {
    auto *o=st->dataOverlay;
    if(!o||!o->liveBook()){
        if(!st->mixed)return;o=nullptr;
        for(auto *n=st->mixed->savedData;n;n=n->next)if(n->o->liveBook()){o=n->o;break;}
        if(!o)return;
    }
    const auto *b=st->book;
    if(!b||b->dirty||!b->n){o->invalidateBook();return;}
    if(o->liveN&&o->liveRevision==b->revision&&o->liveX==b->xcol&&o->liveY==b->ycol&&o->liveModel==b->model)return;
    double xmin=INFINITY,xmax=-INFINITY,ymin=INFINITY,ymax=-INFINITY;
    unsigned n=0;
    for(unsigned i=0;i<b->n;++i){
        const double x=b->value(i,b->xcol),y=b->value(i,b->ycol);
        if(!isfinite(x)||!isfinite(y))continue;
        o->liveRows[n++]=uint8_t(i);
        xmin=fmin(xmin,x);xmax=fmax(xmax,x);ymin=fmin(ymin,y);ymax=fmax(ymax,y);
    }
    if(!n){o->invalidateBook();return;}
    calc_data::Bounds fit{};
    if(!calc_data::fitAxis(xmin,xmax,PLOT_W,fit.xmin,fit.xmax)||!calc_data::fitAxis(ymin,ymax,PLOT_SAMPLE_H,fit.ymin,fit.ymax)||
       !usableAxis(fit.xmin,fit.xmax,PLOT_W)||!usableAxis(fit.ymin,fit.ymax,PLOT_SAMPLE_H)){o->invalidateBook();return;}
    o->fitted=fit;o->liveN=n;o->n=0;o->liveRevision=b->revision;o->liveX=b->xcol;o->liveY=b->ycol;o->liveModel=b->model;
    const auto *model=b->currentFit();o->hasFit=model&&model->valid;
    o->fitX0=xmin;o->fitX1=xmax;
}
unsigned dataPointCount(const CalcState *st) {
    return st->dataOverlay?dataCount(*st->dataOverlay):0;
}
bool dataPoint(const CalcState *st,unsigned row,track::Point &p) {
    return st->dataOverlay&&dataPointOf(st,*st->dataOverlay,row,p);
}
bool dataPointOf(const CalcState *st,const calc_data::Overlay &o,unsigned row,track::Point &p){
    if(row>=dataCount(o))return false;
    if(o.liveBook()){
        if(!st->book||st->book->dirty||st->book->revision!=o.liveRevision)return false;
        const unsigned source=o.liveRows[row];p={st->book->value(source,o.liveX),st->book->value(source,o.liveY)};
    }else p={o.pair[row][0],o.pair[row][1]};
    return track::finite(p);
}
static calc_mixed::View overflowView(const CalcState *st){
    return {st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max,PLOT_W,PLOT_SAMPLE_H};
}
bool overflowPictureCurrent(const CalcState *st,const calc_mixed::Layer &l){
    return st->mixed&&l.slow&&l.picture&&!st->mixed->overflowEpochExhausted&&
        l.picture->matches(overflowView(st),st->deg_mode,st->mixed->overflowContext);
}
static bool overflowRelevant(const calc_mixed::Layers &m){
    return m.overflowResult||m.overflowStage||m.overflowDraftWanted||m.slowCount;
}
static int overflowIdIndex(const calc_mixed::Layers &m,uint32_t id){
    for(unsigned i=0;i<m.size;++i)if(m.ids[i]==id)return int(i);
    return -1;
}
static bool sameOverflowTicket(const CalcOverflowTicket &a,const CalcOverflowTicket &b){
    return a.id==b.id&&a.revision==b.revision&&a.view==b.view&&a.context==b.context&&a.degrees==b.degrees;
}
void cancelOverflow(CalcState *st,bool userStop,bool abandonDraft){
    if(!st->mixed)return;
    auto &m=*st->mixed;
    if(abandonDraft)m.overflowDraftWanted=false;
    if(m.overflowStage){
        int i=overflowIdIndex(m,m.overflowStage->ticket.id);
        if(!userStop&&i>=0)m.at(i).attempted=0;
        free(m.overflowStage);m.overflowStage=nullptr;
    }
    if(m.overflowResult){
        m.overflowCancelled=true;
        if(st->engine.isBusy())st->engine.abortCurrent();
    }
    if(userStop){
        for(unsigned i=0;i<m.size;++i){
            auto &l=m.at(i);
            if(l.slow&&l.enabled&&!overflowPictureCurrent(st,l)){
                l.attempted=m.overflowViewSerial;l.status=calc_mixed::Status::Stopped;
            }
        }
    }else if(m.overflowResult&&!m.overflowDraftActive){
        int i=overflowIdIndex(m,m.overflowTicket.id);
        if(i>=0)m.at(i).attempted=0;
    }
}
void syncOverflowView(CalcState *st,bool context=false){
    if(!st->mixed||!overflowRelevant(*st->mixed))return;
    auto &m=*st->mixed;const auto v=overflowView(st);
    if(context){
        if(m.overflowContext==UINT32_MAX)m.overflowEpochExhausted=true;
        else ++m.overflowContext;
    }
    const bool changed=!m.overflowViewKnown||!m.overflowView.same(v)||m.overflowDegrees!=st->deg_mode||context;
    if(changed){
        if(m.overflowViewSerial==UINT32_MAX)m.overflowEpochExhausted=true;
        else ++m.overflowViewSerial;
        m.overflowView=v;m.overflowViewKnown=true;m.overflowDegrees=st->deg_mode;
        if(m.overflowResult||m.overflowStage)cancelOverflow(st,false);
    }
    if(m.overflowEpochExhausted){
        const bool draft=m.overflowDraftWanted;
        cancelOverflow(st,true,true);
        if(draft)m.notice=calc_mixed::Status::Budget;
        for(unsigned i=0;i<m.size;++i)if(m.at(i).slow)m.at(i).status=calc_mixed::Status::Budget;
    }
}
static calc_mixed::Status overflowStatus(CalcOverflowStatus s){
    using S=calc_mixed::Status;
    switch(s){
    case CalcOverflowStatus::Ready:return S::Ready;
    case CalcOverflowStatus::Unsupported:return S::Unsupported;
    case CalcOverflowStatus::Invalid:return S::Formula;
    case CalcOverflowStatus::Empty:return S::Domain;
    case CalcOverflowStatus::Cancelled:return S::Stopped;
    case CalcOverflowStatus::Memory:return S::Memory;
    }
    return S::Formula;
}
static bool overflowParameterExpr(const char *raw,char (&out)[CALC_EXPR_MAX]){
    if(!raw||strlen(raw)>=sizeof(out))return false;
    copyStrSafe(out,sizeof(out),raw);
    for(char *q=out;*q;){
        if(!calc_mixed::Program::letter(*q)){++q;continue;}
        char *first=q++;
        while(calc_mixed::Program::letter(*q)||(*q>='0'&&*q<='9'))++q;
        if(q-first==1&&(*first=='t'||*first=='T'))*first='x';
    }
    return true;
}
static bool overflowDomain(const calc_mixed::Layer &l,const calc_mixed::Draft *d,calc_mixed::Kind k,bool deg,track::Span &span){
    if(k!=calc_mixed::Kind::Param&&k!=calc_mixed::Kind::Polar){span={};return true;}
    if(d){if(!study::parseDecimal(d->bound[0],span.lo)||!study::parseDecimal(d->bound[1],span.hi))return false;}
    else span=l.span;
    return span.good()&&(k!=calc_mixed::Kind::Polar||fmax(fabs(span.lo),fabs(span.hi))<=(deg?360000.:2000.*plane::pi));
}
void startOverflow(CalcState *st){
    if(!st->mixed||!overflowRelevant(*st->mixed))return;
    auto &m=*st->mixed;
    syncOverflowView(st);
    m.syncAngle(st->deg_mode);
    if(m.overflowResult||m.overflowEpochExhausted)return;
    bool draft=m.overflowDraftWanted&&m.editing&&st->popup==POPUP_MIXED&&st->mode==MODE_SYMB;
    if(m.overflowDraftWanted&&!draft){cancelOverflow(st,false,true);return;}
    if(!draft&&(st->mode!=MODE_PLOT||st->popup!=POPUP_NONE||st->plot_motion||st->mixed_motion)){
        if(m.overflowStage)cancelOverflow(st,false);
        return;
    }
    if(st->plot_pending||st->plot_compile_queue||st->eval_pending||st->vars_pending||
       st->purge_pending||st->reset_pending||st->follow_root||st->engine.isBusy()||!st->engine.isReady())return;
    int index=-1;
    if(m.overflowStage){
        index=overflowIdIndex(m,m.overflowStage->ticket.id);
        if(index<0||m.at(index).revision!=m.overflowStage->ticket.revision||
           m.overflowStage->ticket.view!=m.overflowViewSerial||m.overflowStage->ticket.context!=m.overflowContext||
           m.overflowStage->ticket.degrees!=st->deg_mode||m.overflowStage->draft!=draft||
           (draft&&unsigned(index)!=m.selected)||(!draft&&!m.at(index).enabled)){
            cancelOverflow(st,false);return;
        }
    }else if(draft)index=m.selected<m.size?int(m.selected):-1;
    else for(unsigned i=0;i<m.size;++i){
        auto &l=m.at(i);
        if(l.slow&&l.enabled&&!overflowPictureCurrent(st,l)&&l.attempted!=m.overflowViewSerial){index=int(i);break;}
    }
    if(index<0){if(draft)m.overflowDraftWanted=false;return;}
    auto &l=m.at(index);
    const auto k=m.kinds[index];
    auto reject=[&](calc_mixed::Status why){
        if(m.overflowStage){free(m.overflowStage);m.overflowStage=nullptr;}
        if(draft){
            m.overflowDraftWanted=false;m.notice=why;
            if(m.importRequest>=3){
                m.importRequest=0;m.leaveEdit();graphBack(st,false);
                setToast(st,UI_TR("Curve not accepted","曲线未保存"));
            }
        }else{l.status=why;l.attempted=m.overflowViewSerial;}
        st->dirty_mask=CALC_DIRTY_FULL;
    };
    if(l.revision==UINT32_MAX||!m.overflowView.good()){reject(calc_mixed::Status::Range);return;}
    if(k!=calc_mixed::Kind::Explicit&&k!=calc_mixed::Kind::Implicit&&k!=calc_mixed::Kind::Param&&k!=calc_mixed::Kind::Polar){reject(calc_mixed::Status::Unsupported);return;}
    if(m.spare()<sizeof(CalcOverflowResult)){reject(calc_mixed::Status::Memory);return;}
    auto *result=static_cast<CalcOverflowResult*>(malloc(sizeof(CalcOverflowResult)));
    if(!result){reject(calc_mixed::Status::Memory);return;}
    const auto &v=m.overflowView;
    const CalcOverflowTicket ticket{m.ids[index],l.revision,m.overflowViewSerial,m.overflowContext,st->deg_mode};
    const unsigned phase=m.overflowStage?1:0;
    const bool path=k==calc_mixed::Kind::Param||k==calc_mixed::Kind::Polar;
    track::Span domain;
    if(!overflowDomain(l,draft?&m.edit:nullptr,k,st->deg_mode,domain)){
        free(result);reject(calc_mixed::Status::Range);return;
    }
    const char *expr=draft?m.edit.raw[phase]:l.draft.raw[phase];
    char normalized[CALC_EXPR_MAX];
    if(path){
        if(!overflowParameterExpr(expr,normalized)){free(result);reject(calc_mixed::Status::Formula);return;}
        expr=normalized;
    }
    double ymin=v.ymin,ymax=v.ymax;
    if(k==calc_mixed::Kind::Param&&!phase){
        const double span=(v.xmax-v.xmin)*(double(PLOT_SAMPLE_H-1)/double(PLOT_W-1));
        ymin=-span*.5;ymax=span*.5;
    }
    const CalcOverflowRequest req{ticket,k==calc_mixed::Kind::Implicit?CalcOverflowKind::Implicit:CalcOverflowKind::Explicit,
        path?domain.lo:v.xmin,path?domain.hi:v.xmax,ymin,ymax,64,expr};
    if(!st->engine.beginPlotOverflow(req,*result)){
        free(result); // canSubmit may still own an old mailbox. Retry from poll.
        return;
    }
    m.overflowResult=result;m.overflowTicket=ticket;m.overflowRequestView=v;
    m.overflowDraftActive=draft;m.overflowCancelled=false;m.overflowPhase=uint8_t(phase);m.overflowDomain=domain;
    if(draft)m.notice=calc_mixed::Status::Pending;
    else {l.status=calc_mixed::Status::Pending;l.attempted=m.overflowViewSerial;}
    refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;
}
bool saveMixedObject(CalcState *st){
    auto &m=*st->mixed;
    if(m.overflowDraftWanted)return false;
    const uint16_t id=m.ids[m.selected];
    if(m.save(st->deg_mode)){m.keep(id);m.historyEditorDirect=false;return true;}
    if(m.notice!=calc_mixed::Status::Formula||m.selected>=m.size)return false;
    auto k=m.kind();
    if(k!=calc_mixed::Kind::Explicit&&k!=calc_mixed::Kind::Implicit&&k!=calc_mixed::Kind::Param&&k!=calc_mixed::Kind::Polar)return false;
    if(!m.edit.raw[0][0]||(k==calc_mixed::Kind::Param&&!m.edit.raw[1][0]))return false;
    m.overflowDraftWanted=true;m.notice=calc_mixed::Status::Pending;
    startOverflow(st);
    st->dirty_mask=CALC_DIRTY_FULL;return false;
}
void finishOverflow(CalcState *st){
    if(!st->mixed||!st->mixed->overflowResult)return;
    auto &m=*st->mixed;
    syncOverflowView(st);
    const bool stillPlot=st->mode==MODE_PLOT||st->mode==MODE_TABLE||
        (m.overflowDraftActive&&m.overflowDraftWanted&&m.editing&&st->mode==MODE_SYMB);
    if(!stillPlot&&!m.overflowCancelled)cancelOverflow(st,false,true);
    if(!st->engine.takePlotOverflow())return;
    auto *r=m.overflowResult;const auto ticket=m.overflowTicket;
    const bool draft=m.overflowDraftActive;
    const int i=overflowIdIndex(m,ticket.id);
    const bool matching=!m.overflowCancelled&&!m.overflowEpochExhausted&&sameOverflowTicket(r->ticket,ticket)&&
        i>=0&&m.at(i).revision==ticket.revision&&ticket.view==m.overflowViewSerial&&
        ticket.context==m.overflowContext&&ticket.degrees==st->deg_mode&&m.overflowRequestView.same(overflowView(st))&&
        (draft?(m.overflowDraftWanted&&m.editing&&m.selected==unsigned(i)&&st->mode==MODE_SYMB):m.at(i).enabled);
    if(r->kind==CalcOverflowKind::ExplicitAnalysis||r->kind==CalcOverflowKind::ImplicitAnalysis){
        if(matching&&m.analysis&&m.trace==i&&st->popup==POPUP_MIXED){
            m.notice=calc_mixed::Status::None;
            if(r->status==CalcOverflowStatus::Ready&&r->count==1){
                calc_local::Point p;memcpy(&p,r->bits,sizeof(p));
                m.crossings.points[0]={p.x,p.x,r->kind==CalcOverflowKind::ImplicitAnalysis&&m.analysisChoice==1?0.:p.y,p.residual};
                m.crossings.count=1;m.result=true;
            }else{m.result=false;setToast(st,r->status==CalcOverflowStatus::Cancelled?UI_TR("Cancelled","已取消"):UI_TR("No verified local candidate","未找到已核验局部候选"));}
        }
        free(r);m.overflowResult=nullptr;m.overflowDraftActive=false;m.overflowCancelled=false;
        refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;return;
    }
    if(matching){
        auto &l=m.at(i);auto why=overflowStatus(r->status);
        const auto k=m.kinds[i];
        bool advance=false;
        if(why==calc_mixed::Status::Ready&&k==calc_mixed::Kind::Param&&m.overflowPhase==0){
            if(m.overflowStage||r->kind!=CalcOverflowKind::Explicit||r->count<2||r->count>64)why=calc_mixed::Status::Formula;
            else if(m.spare()<sizeof(calc_mixed::OverflowStage))why=calc_mixed::Status::Memory;
            else {
                auto *stage=static_cast<calc_mixed::OverflowStage*>(malloc(sizeof(calc_mixed::OverflowStage)));
                if(!stage)why=calc_mixed::Status::Memory;
                else {
                    new(stage) calc_mixed::OverflowStage{};
                    stage->ticket=ticket;stage->domain=m.overflowDomain;stage->segmentValid=r->segmentValid;
                    stage->count=r->count;stage->partial=r->partial;stage->draft=draft;
                    memcpy(stage->first,r->y,size_t(r->count)*sizeof(float));m.overflowStage=stage;advance=true;
                }
            }
        }else if(why==calc_mixed::Status::Ready){
            const bool path=k==calc_mixed::Kind::Param||k==calc_mixed::Kind::Polar;
            auto *pic=path?calc_mixed::OverflowPicture::makePath(*r,m.overflowRequestView,m.overflowDomain,m.overflowStage,k==calc_mixed::Kind::Polar,m.spare()):
                calc_mixed::OverflowPicture::make(*r,m.overflowRequestView,m.spare());
            if(!pic)why=calc_mixed::Status::Memory;
            else if(draft){
                const bool wasSlow=l.slow;
                if(!l.commitOverflow(m.edit,pic,m.textLimit(i,pic->size()),m.overflowDomain,!m.customRange)){free(pic);why=calc_mixed::Status::Memory;}
                else {if(!wasSlow)++m.slowCount;if(!m.importRequest)m.keep(m.ids[i]);m.adding=false;m.historyEditorDirect=false;m.leaveEdit();l.attempted=m.overflowViewSerial;}
            }else{
                l.forgetPicture();l.picture=pic;l.partial=pic->partial;l.status=calc_mixed::Status::Ready;
            }
        }
        if(!advance){
            if(m.overflowStage){free(m.overflowStage);m.overflowStage=nullptr;}
            if(draft){m.overflowDraftWanted=false;m.notice=why==calc_mixed::Status::Ready?calc_mixed::Status::None:why;}
            else l.status=why;
        }else if(draft)m.notice=calc_mixed::Status::Pending;
        else l.status=calc_mixed::Status::Pending;
    }else if(draft&&m.overflowDraftWanted){
        // The same open form can retry a fresh view; no republish of old work.
        if(!m.editing||m.selected>=m.size||m.ids[m.selected]!=ticket.id){m.overflowDraftWanted=false;}
    }else if(!draft&&i>=0&&m.at(i).status==calc_mixed::Status::Pending){
        m.at(i).status=calc_mixed::Status::Stopped;
    }
    if(!matching&&m.overflowStage){free(m.overflowStage);m.overflowStage=nullptr;}
    free(r);m.overflowResult=nullptr;m.overflowDraftActive=false;m.overflowCancelled=false;
    if(draft&&m.importRequest>=3&&!m.overflowDraftWanted){
        const bool ok=i>=0&&!m.editing&&m.at(i).slow;
        bool overlay=m.importRequest==4;m.importRequest=0;
        if(ok){
            // Pop the provisional validation form before publishing the plot.
            const uint16_t target=m.ids[i];graphBack(st,false);displayGraphImport(st,target,overlay,true);
        }else{
            m.leaveEdit();graphBack(st,false);setToast(st,UI_TR("Curve not accepted","曲线未保存"));
        }
    }
    refreshIndicators(st,false);st->dirty_mask=CALC_DIRTY_FULL;
}
unsigned objectTraceLimit(const CalcState *st) {
    if(!st->mixed)return 0;
    int idx=st->mixed->trace;
    if(idx==-2)return st->dataOverlay&&st->dataOverlay->enabled?dataPointCount(st):0;
    if(idx<0||unsigned(idx)>=st->mixed->size)return 0;
    const auto &l=st->mixed->at(idx);
    if(l.slow)return l.enabled&&overflowPictureCurrent(st,l)?(l.picture->implicit?l.picture->view.w:l.picture->count):0;
    return l.enabled&&l.compiled&&st->mixed->kinds[idx]!=calc_mixed::Kind::Field&&st->mixed->kinds[idx]!=calc_mixed::Kind::Region?257:0;
}
bool objectTracePoint(const CalcState *st,unsigned row,track::Point &p,double &t) {
    unsigned n=objectTraceLimit(st);
    if(!n||row>=n)return false;
    int idx=st->mixed->trace;
    if(idx==-2){const auto &o=*st->dataOverlay;t=(o.liveBook()?unsigned(o.liveRows[row]):st->mixed->frozen?unsigned(st->mixed->frozen->sourceRow[row]):row)+1;return dataPoint(st,row,p);}
    auto &l=st->mixed->at(idx);auto k=st->mixed->kinds[idx];
    if(l.slow){
        if(!overflowPictureCurrent(st,l))return false;
        const auto &pic=*l.picture;
        if(pic.implicit){
            t=pic.view.at(row,0).x;
            return pic.contour(row,unsigned(st->plot_trace_branch),p);
        }
        const bool ok=pic.sample(row,p);t=pic.parameter(row);return ok;
    }
    if(k==calc_mixed::Kind::Implicit){
        calc_mixed::View v{st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max,PLOT_W,PLOT_SAMPLE_H};
        t=st->plot_x_min+(st->plot_x_max-st->plot_x_min)*(double(row)/double(n-1));
        return l.implicitPoint(v,t,unsigned(st->plot_trace_branch),st->deg_mode,p);
    }
    auto span=k==calc_mixed::Kind::Explicit?track::Span{st->plot_x_min,st->plot_x_max}:l.span;
    t=span.at(row,n-1);return l.position(k,t,st->deg_mode,p);
}
void copyObjectPoint(CalcState *st) {
    if (!st->mixed) return;
    track::Point point;
    double parameter;
    if (!objectTracePoint(st, st->mixed->point, point, parameter)) {
        setToast(st, UI_TR("Point undefined","该点无定义"));
        return;
    }
    // Grid labels are rounded for the LCD, not a transport format. Match
    // the native NUM pair action and keep the old clipboard when the Calc
    // double representation cannot preserve the selected coordinates.
    const double pair[] = {point.x, point.y};
    if (!transfer::numbers(st->clipboard, pair, 2)) {
        setToast(st, UI_TR("Calc loses detail; not copied","精度不足，未复制"));
        return;
    }
    const auto &m = *st->mixed;
    const bool approximate = m.trace >= 0 && (m.at(m.trace).slow ||
                                              m.kinds[m.trace] == calc_mixed::Kind::Implicit);
    setToast(st, approximate ? UI_TR("Approx point copied","已复制近似坐标") :
                               UI_TR("Point copied","坐标已复制"));
}

void resamplePlot(CalcState *st) {
    if (st == NULL) return;
    if(st->mode==MODE_PLOT)refreshLiveBook(st);
    for (int slot = 0; slot < CALC_PLOT_SLOTS; ++slot) {
        if (!plotSlotEnabled(st, slot) || plotSamplesMatchView(st, slot)) continue;
        if (plotRpnReady(st, slot) && !st->engine.isImplicitPlot(slot)) {
            st->engine.evalPlotFast(st->plot_x_min, st->plot_x_max,
                                    PLOT_W, st->deg_mode, &st->plot_data[slot], slot,
                                    st->plot_sort_scratch);
        } else {
            queuePlotCompile(st, slot);
        }
    }
    settlePlotView(st);
    startQueuedPlotCompile(st);
    st->dirty_mask = CALC_DIRTY_FULL;
}

// A moving viewport is not a new sample cache. Keep all authoritative
// ordinates unchanged while the key is held; this lets the release repaint
// use precisely the same RPN and pixel columns as a sequence of taps.
static bool canPreviewViewport(const CalcState *st) {
    if (st->mode != MODE_PLOT || st->popup != POPUP_NONE ||
        // Live slopes include window-dependent secants: keep the full samples.
        st->plot_trace_slope || st->plot_pending || st->plot_compile_queue || st->reset_pending ||
        st->plot_autofit_pending || st->plot_autocenter_pending ||
        st->engine.isBusy()) return false;
    bool any = false;
    for (int i = 0; i < CALC_PLOT_SLOTS; ++i) {
        if (!plotSlotEnabled(st, i)) continue;
        if (!plotRpnReady(st, i) || st->engine.isImplicitPlot(i) ||
            st->plot_data[i].is_implicit) return false;
        any = true;
    }
    return any||overlayActive(st);
}

void moveViewport(CalcState *st, bool repeat) {
    st->mixed_motion=repeat&&mixedActive(st)&&st->mixed->haveView&&
        st->mixed->viewDeg==st->deg_mode&&st->mixed->view.good()&&st->mixed->allCached();
    st->plot_motion = repeat && canPreviewViewport(st);
    if (st->plot_motion) st->dirty_mask = CALC_DIRTY_FULL;
    else resamplePlot(st);
}

void finishViewport(CalcState *st) {
    if (!st->plot_motion&&!st->mixed_motion) return;
    st->plot_motion = st->mixed_motion = false;
    resamplePlot(st);
}


double plotPixelToX(const CalcState *st, int px) {
    if (px <= 0) return st->plot_x_min;
    if (px >= PLOT_W-1) return st->plot_x_max;
    return st->plot_x_min +
           ((double)px / (double)(PLOT_W - 1)) * (st->plot_x_max - st->plot_x_min);
}

double traceX(const CalcState *st) {
    if (!isfinite(st->trace_exact_x)) return plotPixelToX(st,st->trace_px);
    // A Jump/NUM/solver result need not be a sampled column. Step from
    // that point, never an accumulated sum or a rounded screen x. The
    // anchor is exact on return. Both view limits remain reachable.
    const int delta = st->trace_px - st->anchor_px;
    if (!delta) return st->trace_exact_x;
    if (st->trace_px <= 0) return st->plot_x_min;
    if (st->trace_px >= PLOT_W-1) return st->plot_x_max;
    const double step = (st->plot_x_max-st->plot_x_min)/(PLOT_W-1);
    const double x = st->trace_exact_x + delta*step;
    return x < st->plot_x_min ? st->plot_x_min : (x > st->plot_x_max ? st->plot_x_max : x);
}

bool plotEvalAtX(const CalcState *st, int slot, double x, double *y_out) {
    if (!plotSlotEnabled(st, slot) ||
        st->reset_pending || plotSlotPending(st, slot) ||
        st->plot_deg_compiled[slot] != st->deg_mode) return false;
    if (plotRpnReady(st, slot)) {
        return st->engine.evalPlotPointFast(x, st->deg_mode, y_out, slot);
    }
    const CalcPlotData &data = st->plot_data[slot];
    if (!data.valid || data.count < 2 || !(data.x_max > data.x_min) ||
        !(x >= data.x_min && x <= data.x_max)) return false;
    if (slot == st->measured_slot && x == st->measured_x) {
        *y_out = st->measured_y;
        return true;
    }
    double pos = (x - data.x_min) / (data.x_max - data.x_min) * (data.count - 1);
    int idx = (int)pos;
    double y = data.sampleY(idx);
    if (!isfinite(y)) return false;

    if (idx < data.count - 1 && pos != idx) {
        double next = data.sampleY(idx + 1);
        if (!isfinite(next)) return false;
        y += (pos - idx) * (next - y);
    }
    *y_out = y;
    return true;
}

static bool plotGetImplicitTraceY(const CalcState *st, int slot, int px,
                                    double x, double *y_out) {
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit || (unsigned)px >= CALC_PLOT_IMPL_W) {
        return false;
    }

    const uint8_t *bits = data.implicit_bits;
    double run_mid_py[12];
    int run_cnt = 0;
    int py = 0;
    while (py < CALC_PLOT_IMPL_H && run_cnt < 12) {
        while (py < CALC_PLOT_IMPL_H && !calcPlotImplTestBit(bits, px, py)) {
            py++;
        }
        if (py >= CALC_PLOT_IMPL_H) break;
        int start_py = py;
        while (py < CALC_PLOT_IMPL_H && calcPlotImplTestBit(bits, px, py)) {
            py++;
        }
        run_mid_py[run_cnt++] = 0.5 * (double)(start_py + py - 1);
    }

    if (run_cnt == 0) return false;
    int idx = st->plot_trace_branch % run_cnt;
    if (idx < 0) idx += run_cnt;

    double y_span = st->plot_y_max - st->plot_y_min;
    if (!(y_span > 0.0)) return false;
    double dy_px = y_span / (double)(CALC_PLOT_IMPL_H - 1);
    double y_center = st->plot_y_max - run_mid_py[idx] * dy_px;

    if (plotRpnReady(st, slot) && st->engine.isImplicitPlot(slot)) {
        double y0 = y_center - 2.0 * dy_px;
        double y1 = y_center + 2.0 * dy_px;
        const int steps = 16;
        double step = (y1 - y0) / (double)steps;
        double prev_y = y0, prev_f = 0.0;
        bool prev_ok = false;
        double best_y = y_center, best_abs_f = 1e300;
        for (int s = 0; s <= steps; s++) {
            double cy = y0 + step * (double)s;
            double cf = 0.0;
            if (!st->engine.evalImplicitPointFast(x, cy, st->deg_mode, &cf, slot)) {
                prev_ok = false;
                continue;
            }
            if (fabs(cf) < best_abs_f) {
                best_abs_f = fabs(cf);
                best_y = cy;
            }
            if (prev_ok && (cf == 0.0 || (cf < 0.0) != (prev_f < 0.0))) {
                double a = prev_y, fa = prev_f;
                double b = cy;
                for (int it = 0; it < 16; it++) {
                    double m = 0.5 * (a + b);
                    double fm = 0.0;
                    if (!st->engine.evalImplicitPointFast(x, m, st->deg_mode, &fm, slot)) break;
                    if (fm == 0.0) { a = b = m; break; }
                    if ((fa < 0.0) != (fm < 0.0)) { b = m; }
                    else { a = m; fa = fm; }
                }
                *y_out = 0.5 * (a + b);
                return true;
            }
            prev_y = cy;
            prev_f = cf;
            prev_ok = true;
        }
        *y_out = best_y;
        return true;
    }

    *y_out = y_center;
    return true;
}


static bool saveODEPlotSource(CalcState*);
static void restoreODEPlotSource(CalcState*);


int plotGetImplicitBranchCount(const CalcState *st, int slot, int px) {
    if (st == NULL || slot < 0 || slot >= CALC_PLOT_SLOTS) return 0;
    const CalcPlotData &data = st->plot_data[slot];
    if (!plotSamplesMatchView(st, slot) || !data.is_implicit ||
        data.implicit_bits == NULL || (unsigned)px >= CALC_PLOT_IMPL_W) {
        return 0;
    }
    const uint8_t *bits = data.implicit_bits;
    int run_cnt = 0;
    int py = 0;
    while (py < CALC_PLOT_IMPL_H && run_cnt < 12) {
        while (py < CALC_PLOT_IMPL_H && !calcPlotImplTestBit(bits, px, py)) py++;
        if (py >= CALC_PLOT_IMPL_H) break;
        while (py < CALC_PLOT_IMPL_H && calcPlotImplTestBit(bits, px, py)) py++;
        run_cnt++;
    }
    return run_cnt;
}

bool plotGetTracePoint(const CalcState *st, double *x_out, double *y_out) {
    double x = traceX(st);
    if (x_out != NULL) *x_out = x;

    int fn = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    double y = NAN;
    if (fn >= 0) {
        if (st->plot_data[fn].is_implicit) {
            if (!plotGetImplicitTraceY(st, fn, st->trace_px, x, &y)) {
                y = NAN;
            }
        } else if (!plotEvalAtX(st, fn, x, &y)) {
            y = NAN;
        }
    }
    if (y_out != NULL) *y_out = y;
    return isfinite(y);
}

void plotJumpTraceToX(CalcState *st, double x) {
    double span = st->plot_x_max - st->plot_x_min;
    if (!(span > 0.0)) return;
    if (!isfinite(x) || x < st->plot_x_min || x > st->plot_x_max) return;
    int px = (int)lround(((x - st->plot_x_min) / span) * (double)(PLOT_W - 1));
    if (px < 0) px = 0;
    if (px >= PLOT_W) px = PLOT_W - 1;
    static_assert(PLOT_W<=256,"Trace anchor must fit in one byte");
    st->trace_needs_pick = false;
    st->trace_exact_x = x;
    st->anchor_px = px;
    st->trace_px = px;
    st->plot_trace_mode = true;
}

void showPlotAnalysis(CalcState *st, int slot, const CalcRootResult &r) {
    if (r.action == PLOT_INTEGRAL) {
        // Keep the bounds and result available for correction and reversal.
        // No Trace jump, interpolated point, history entry, or new Ans.
        if (st->popup != POPUP_INTEGRAL) return;
        char *answer = st->form_buf[2];
        if (r.found && !r.aborted) {
            char value[32];
            calc_decimal::format(value, r.integral, 8);
            answer[0] = '~';
            answer[1] = ' ';
            copyStrSafe(answer+2, sizeof(st->form_buf[2])-2, value);
        } else {
            const char *why = r.aborted ? UI_TR("Cancelled","已取消") :
                r.integral_status == INTEGRAL_DOMAIN ? UI_TR("Domain error or pole","定义域错误或极点") :
                r.integral_status == INTEGRAL_UNSUPPORTED ? UI_TR("Try int() in Calc","可在 Calc 用 int()") :
                UI_TR("Unresolved: check bounds","未完成，检查上下限");
            copyStrSafe(answer, sizeof(st->form_buf[2]), why);
        }
        return;
    }
    if (r.aborted) {
        setToast(st, UI_TR("Cancelled","已取消"));
        return;
    }
    if (!r.found) {
        const char *err = r.action == PLOT_ROOT ? UI_TR("No root found in view","视窗内未找到零点") :
                          r.action == PLOT_INTERSECTION ? UI_TR("No intersection found in view","视窗内未找到交点") :
                          r.action == PLOT_SLOPE ? UI_TR("No stable slope here","此处斜率不稳定") : UI_TR("No stable extremum","未找到稳定极值");
        setToast(st, err);
        return;
    }
    if (!st->plot_data[slot].is_implicit && !plotRpnReady(st, slot)) {
        st->measured_slot = slot;
        st->measured_x = r.x;
        st->measured_y = r.y;
    }
    char sx[16], sy[16];
    if (r.action == PLOT_SLOPE) {
        formatCompactNum(r.x, sx, sizeof(sx));
        formatCompactNum(r.slope, sy, sizeof(sy));
        snprintf(st->scratch, sizeof(st->scratch), "f%d'(%s) ~ %s", slot + 1, sx, sy);
    } else {
        st->plot_trace_fn = slot;
        plotJumpTraceToX(st, r.x);
        const char *what = r.action == PLOT_ROOT ? UI_TR("Root~","零点~") :
                           r.action == PLOT_INTERSECTION ? UI_TR("Isect~","交点~") :
                           r.action == PLOT_MINIMUM ? UI_TR("Min~","最小~") : UI_TR("Max~","最大~");
        if (widePlotValue(r.x) || widePlotValue(r.y)) {
            plotReadout(st->scratch,what,r.x,r.y,st->plot_x_max-st->plot_x_min,
                        st->plot_y_max-st->plot_y_min,(236-8)/6,false,false,true);
        } else {
            formatCompactNum(r.x, sx, sizeof(sx));
            formatCompactNum(r.y, sy, sizeof(sy));
            snprintf(st->scratch, sizeof(st->scratch), "%s x=%s y=%s", what, sx, sy);
        }
    }
    setToast(st, st->scratch);
}

int plotAnalysisSlot(const CalcState *st) {
    return plotSlotEnabled(st,st->plot_trace_fn)?st->plot_trace_fn:firstActivePlotSlot(st);
}
static bool selectedImplicit(const CalcState *st,int s) {
    return s>=0&&(st->plot_data[s].is_implicit||st->engine.isImplicitPlot(s));
}
static int plotIntersectionTarget(const CalcState *st,int f) {
    if(f<0||!plotSamplesMatchView(st,f))return -1;
    for(int i=1;i<CALC_PLOT_SLOTS;++i){
        const int j=(f+i)%CALC_PLOT_SLOTS;
        if(plotSamplesMatchView(st,j)&&!(selectedImplicit(st,f)&&selectedImplicit(st,j)))return j;
    }
    return -1;
}
static bool plotShadeAvailable(const CalcState *st) {
    for(int i=0;i<CALC_PLOT_SLOTS;++i)if(plotSamplesMatchView(st,i)&&!selectedImplicit(st,i)&&st->plot_data[i].count==PLOT_W){
        for(int x=0;x<PLOT_W;++x)if(isfinite(st->plot_data[i].sampleY(x)))return true;
    }
    return false;
}
static bool plotAnalysisAllowed(const CalcState *st,int action) {
    if(st->mixed&&st->mixed->paramSlot>=0&&(action==6||action==9||action==10||action==11))return false;
    if(action==6)return true; // window configuration is meaningful without a curve
    const int f=plotAnalysisSlot(st);
    const bool valid=f>=0&&plotSamplesMatchView(st,f);
    const bool explicitFn=valid&&!selectedImplicit(st,f);
    switch(action){
    case 0:return valid;
    case 1:case 2:case 4:return explicitFn;
    case 3:{const int t=plotIntersectionTarget(st,f);
        return valid&&t>=0&&(!(localPlot(st,f)||localPlot(st,t))||(plotRpnReady(st,f)&&plotRpnReady(st,t)));}
    case 5:case 7:return valid;
    case 8:return explicitFn&&plotRpnReady(st,f);
    case 9:return valid||overlayActive(st); // existing viewport-only box operation
    case 10:return plotShadeAvailable(st);
    case 11:return localPlot(st,f)&&plotRpnReady(st,f)&&st->mixed->paramSlot<0;
    default:return false;
    }
}
bool hasStandaloneParamA(const char *expr) {
    if (!expr) return false;
    bool in_quote = false;
    for (const char *p = expr; *p; ++p) {
        if (*p == '"') { in_quote = !in_quote; continue; }
        if (in_quote) continue;
        if (*p == 'a') {
            const bool prev_id = (p > expr) && (isalnum((unsigned char)p[-1]) || p[-1] == '_');
            const bool next_id = p[1] && (isalnum((unsigned char)p[1]) || p[1] == '_');
            if (!prev_id && !next_id) return true;
        }
    }
    return false;
}
unsigned plotAnalysisActions(const CalcState *st,uint8_t (&out)[PLOT_CALC_COUNT]) {
    (void)st;
    // Fixed canonical 10-item 2x5 single-page order (1-9,0):
    // 1 Root, 2 Intersect, 3 Min, 4 Max, 5 Slope, 6 Integral, 7 Jump x,
    // 8 Param a, 9 Shade area, 0 Value Table (Window Setup removed, Box zoom -> Viewport).
    static constexpr uint8_t kCanonical[10] = {0, 3, 1, 2, 4, 8, 5, 11, 10, 7};
    memcpy(out, kCanonical, sizeof(kCanonical));
    return 10;
}
bool plotTraceCopyAvailable(const CalcState *st) {
    const int f=plotAnalysisSlot(st);
    return st->plot_trace_mode&&!st->trace_needs_pick&&f>=0&&plotSamplesMatchView(st,f)&&!selectedImplicit(st,f)&&
        (plotRpnReady(st,f)||(st->measured_slot==f&&traceX(st)==st->measured_x));
}
static void openParameterPlot(CalcState *st,int slot){
    if(!localPlot(st,slot)||!plotRpnReady(st,slot))return;
    auto &m=*st->mixed;m.paramSlot=int8_t(slot);m.paramBackup=m.local[slot];m.paramConfig=0;
    m.paramStepScale=1;m.paramTrackMode=0;m.paramTrackValid=false;m.paramTrackX=NAN;m.paramTrackY=NAN;
    m.paramTracePx=st->trace_px;m.paramAnchor=st->anchor_px;m.paramTraceX=st->trace_exact_x;
    m.paramTraceMode=st->plot_trace_mode;m.paramTraceSlope=st->plot_trace_slope;m.paramTracePick=st->trace_needs_pick;
    st->plot_trace_mode=true;st->trace_needs_pick=false;st->plot_trace_slope=false;st->dirty_mask=CALC_DIRTY_FULL;
}
void runPlotAnalysis(CalcState *st, int action) {
    if (st == NULL) return;
    double a0 = st->plot_x_min;
    double b0 = st->plot_x_max;
    if (!(b0 > a0)) return;
    if(action==11){
        const int f=plotAnalysisSlot(st);
        if(localPlot(st,f)&&plotRpnReady(st,f)&&(!st->mixed||st->mixed->paramSlot<0))
            openParameterPlot(st,f);
        else
            setToast(st,UI_TR("Use a in formula (e.g. a*sin(x))","公式需含参数 a（如 a*sin(x)）"));
        return;
    }

    if(action==9||action==10){
        if(plotAnalysisAllowed(st,action))openRegion(st,action==10);
        else setToast(st,UI_TR("No compatible plot","没有适用图形"));
        return;
    }
    if (action == 5) { /* Jump to x=... */
        openJumpXPopup(st);
        return;
    }
    if (action == 6) { /* Window Setup */
        openPlotSetupPopup(st);
        return;
    }
    if (action == 7) { /* Value Table (NUM) */
        enterTableMode(st);
        return;
    }

    int fk = plotSlotEnabled(st, st->plot_trace_fn) ? st->plot_trace_fn : firstActivePlotSlot(st);
    if (fk < 0) {
        setToast(st, UI_TR("No active curve","没有选中曲线"));
        st->dirty_mask = CALC_DIRTY_FULL;
        return;
    }
    st->plot_trace_fn = fk;

    if (action == 8) {
        if (plotAnalysisAllowed(st, 8)) openIntegral(st, fk);
        else setToast(st, UI_TR("Need explicit fast y=f(x)","需要显式快速曲线 y=f(x)"));
        return;
    }
    const CalcPlotAction op = static_cast<CalcPlotAction>(action);
    const bool intersection = op == PLOT_INTERSECTION;
    CalcRootResult direct{};
    const bool measure = op == PLOT_SLOPE || op == PLOT_MINIMUM || op == PLOT_MAXIMUM;
    if (op != PLOT_SLOPE) st->trace_needs_pick = true;
    int fj = intersection ? plotIntersectionTarget(st, fk) : fk;
    if (st->plot_pending || st->plot_compile_queue != 0U || st->engine.isBusy()) {
        setToast(st, UI_TR("Wait for calculation","请等待计算完成"));
    } else if (!plotSamplesMatchView(st, fk)) {
        setToast(st, UI_TR("Active curve invalid","当前曲线无效"));
    } else if (intersection && (fj < 0 || fj == fk || !plotSamplesMatchView(st, fj))) {
        setToast(st, UI_TR("Enable 2+ curves in SYMB","请在 SYMB 启用两条或更多曲线"));
    } else if (intersection && st->plot_data[fk].is_implicit && st->plot_data[fj].is_implicit) {
        setToast(st, UI_TR("Need 1 explicit y=f(x)","需要一条显式曲线 y=f(x)"));
    } else if (measure && (st->plot_data[fk].is_implicit || st->engine.isImplicitPlot(fk))) {
        setToast(st, UI_TR("Use explicit y=f(x)","请使用显式曲线 y=f(x)"));
    } else if (!measure && plotRpnReady(st, fk) && (!intersection || plotRpnReady(st, fj)) &&
               st->engine.tryDirectRoot(intersection, fk, fj, st->deg_mode, a0, b0, traceX(st), direct)) {
        // A bounded inverse verified with the original RPN needs no CAS
        // round trip. A following NUM in this key batch sees the new x.
        showPlotAnalysis(st, fk, direct);
    } else if (measure && plotRpnReady(st, fk)) {
        showPlotAnalysis(st, fk, st->engine.measureFastPlot(
            op, st->plot_data[fk], st->deg_mode, traceX(st)));
    } else if(localPlot(st,fk)||(intersection&&localPlot(st,fj))){
        // A local a never becomes a Giac variable/fallback expression.
        setToast(st,UI_TR("No verified local candidate","未找到已核验局部候选"));
        st->dirty_mask=CALC_DIRTY_FULL;
    } else {
        const double near_x = traceX(st);
        st->plot_root_slot1 = fk;
        st->plot_root_slot2 = fj;
        // Only the worker may touch Giac. Slow curves used to measure the
        // straight lines drawn between 64 samples instead of the function.
        const bool sent = measure
            ? st->engine.beginPlotMeasure(op, fk, st->deg_mode, a0, b0, near_x)
            : st->engine.beginPlotRootForSlots(intersection, fk, fj, st->deg_mode, a0, b0, near_x);
        if (sent) {
            st->follow_root = true;
            setToast(st, measure ? UI_TR("Measuring...","正在测量…") :
                     intersection ? UI_TR("Finding intersect...","正在求交点…") : UI_TR("Finding root...","正在求零点…"));
        } else setToast(st, UI_TR("CAS unavailable","CAS 不可用"));
    }
    st->dirty_mask = CALC_DIRTY_FULL;
}


} // namespace calc_internal
