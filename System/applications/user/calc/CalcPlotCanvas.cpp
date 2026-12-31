#include "CalcInternal.h"
#include "CalcFrozenGraph.h"
#include "CalcPlotProjection.h"
#include "CalcPlotRender.h"
namespace calc_internal {
static double niceGridStep(double span, int target_lines) {
    if (!(span > 0.0) || !isfinite(span) || target_lines <= 0) return 1.0;
    double raw = span / (double)target_lines;
    if (!(raw > 0.0) || !isfinite(raw)) return 1.0;
    double p10 = pow(10.0, floor(log10(raw)));
    if (!(p10 > 0.0) || !isfinite(p10)) return 1.0;
    double norm = raw / p10;
    double nice;
    if (norm <= 1.5) nice = 1.0;
    else if (norm <= 3.5) nice = 2.0;
    else if (norm <= 7.5) nice = 5.0;
    else nice = 10.0;
    return nice * p10;
}

bool plotMapY(double y, double y_min, double y_max, int *py_out) {
    if (!isfinite(y)) return false;
    double span = y_max - y_min;
    if (!(span > 0.0) || !isfinite(span)) return false;
    double t = (y_max - y) / span;
    if (t < -4.0) t = -4.0;
    if (t > 5.0) t = 5.0;
    *py_out = PLOT_Y0 + (int)lround(t * (double)(PLOT_H - 1));
    return true;
}

static __attribute__((noinline)) CALC_DRAW_FAST void
drawPoleBranch(UI_Display *disp, const CalcEngine &engine, int slot, bool deg_mode,
               double x_in, double y_in, double x_other, double y_other,
               double x_min, double x_max, double y_min, double y_max,
               double x_scale, double y_scale, uint8_t col, bool thick) {
    if (y_in < y_min || y_in > y_max) return;

    double xg = x_in;
    double yg = y_in;
    double xb = x_other;
    for (int k = 0; k < 10; k++) {
        double xm = 0.5 * (xg + xb);
        double ym = 0.0;
        if (engine.evalPlotPointFast(xm, deg_mode, &ym, slot) &&
            fabs(ym) < 1e30 &&
            ((ym - yg) * (y_other - yg) <= 0.0)) {
            xg = xm;
            yg = ym;
            if (yg < y_min || yg > y_max) break;
        } else {
            xb = xm;
        }
    }
    if (xg != x_in || yg != y_in) {
        plot_paper::stroke(disp, x_in, y_in, xg, yg,
                               x_min, x_max, y_min, y_max,
                               x_scale, y_scale, col, thick);
    }
}

// Native and layered 2D drawing, trace captions and batch rasterization.
void plotBounds(char (&out)[44],char axis,double lo,double hi,bool local) {
    char a[16],b[16];
    formatCompactNum(lo,a,sizeof(a));
    formatCompactNum(hi,b,sizeof(b));
    if (!strcmp(a,b) && hi>lo && local) {
        const double half=(hi-lo)*.5;
        const int n=snprintf(out,sizeof(out),"y~%.15g +/-%.3g",lo+half,half);
        if (n>0 && n<=41) return;
    }
    if (strcmp(a,b) && (axis=='y' || strlen(a)+strlen(b)<=15))
        snprintf(out,sizeof(out),"%c:[%s,%s]",axis,a,b);
    else {
        char span[32];
        calc_decimal::format(span,hi-lo,5);
        snprintf(out,sizeof(out),"%c span:%s",axis,span);
    }
}

// Captions are overlays on full-height graph paper. Only their own
// tight bounds receive white backing; a modal redraws unlabelled paper.
static void drawTraceLegend(UI_Display *disp, const CalcState *st, bool changed_only) {
    static_assert(PLOT_X1 - 120 - 4 - 3 >= 2 + CALC_PLOT_SLOTS*30, "curve legend");
    int lx = 2,s=firstActivePlotSlot(st);
    for(int n=activePlotCount(st);n>0&&s>=0;--n,s=nextActivePlotSlot(st,s,1)){
        char tag[12];plotObjectLabel(st,s,tag);
        if (!changed_only){
            disp->draw_rect(lx,PLOT_CAPTION_Y+1,10+std::min(21,disp->measure_text_px(tag,8)),10,-1,UI_COL_WHITE);
            drawCurveSwatch(disp, lx + 1, PLOT_CAPTION_Y + 3, s, true);
        }
        if (!changed_only || s == st->marker_slot || s == st->plot_trace_fn) {
            // Repaint exactly the same glyph mask in the new shade.
            disp->draw_text_clipped(lx + 9, PLOT_CAPTION_Y + 2,21,8,
                                s == st->plot_trace_fn ? UI_COL_INK : UI_COL_MUTED, -1, tag);
        }
        lx += 30;
    }
}

// Keep the plotted overlay's stable object ID, not a count by backend
// kind ("P1" used to mean one parametric layer, not object number one).
// The chart has a finite legend band. Keep the active traced object and
// mark omitted visible objects explicitly; the SYMB list has every ID.
static void drawOverlayLegend(UI_Display *d,const CalcState *st,const char *ylbl,int yw) {
    struct Chip {uint16_t id;uint8_t color,w;char status;};
    Chip chips[calc_mixed::maxCount+1]{};
    unsigned n=0,total=0;int active=-1;
    const auto *m=st->mixed;
    auto caption=[m](char (&tag)[12],unsigned id,char status){
        if(id)snprintf(tag,sizeof(tag),"G%u%c",m?m->displayNumber(id):id,status?status:char(0));
        else snprintf(tag,sizeof(tag),"D%c",status?status:char(0));
    };
    auto add=[&](unsigned id,uint8_t color,char status,bool traced){
        char tag[12];caption(tag,id,status);
        const unsigned w=10+d->measure_text_px(tag,8);
        if(traced)active=int(n);
        chips[n++]={uint16_t(id),color,uint8_t(w),status};total+=w;
    };
    if(m)for(unsigned r=0;r<m->orderN;++r){
        if(const int i=m->mixedAtRow(r);i>=0&&m->at(i).enabled){
            const auto &l=m->at(i);
            const char status=l.slow?(!overflowPictureCurrent(st,l)?'!':'~'):
                l.status!=calc_mixed::Status::Ready||l.partial?'!':0;
            add(m->ids[i],mixedColor(*m,unsigned(i)),status,st->plot_trace_mode&&i==m->trace);
        }else if(m->dataAtRow(r)){
            const auto *o=datasetAt(st,m->order[r]);if(o->enabled)
                add(m->order[r],UI_COL_INK,dataCount(*o)?0:'!',st->plot_trace_mode&&m->trace==-2&&m->order[r]==m->dataId);
        }
    }
    // Legacy imported data may predate an object registry. Do not invent G0.
    if(dataActive(st)&&(!m||!m->dataId))add(0,UI_COL_INK,dataPointCount(st)?0:'!',false);
    const unsigned capacity=254-std::min(yw+7,160);
    uint32_t shownMask=0;unsigned used=0,shownN=0;
    const unsigned space=total<=capacity?capacity:capacity-32; // enough for +16! and spacing
    auto include=[&](unsigned i){
        if(!(shownMask&(1u<<i))&&used+chips[i].w<=space){shownMask|=1u<<i;used+=chips[i].w;++shownN;}
    };
    if(active>=0)include(unsigned(active));
    for(unsigned i=0;i<n;++i)include(i);
    char omitted[12]{};unsigned ow=0;
    if(shownN<n){
        char status=0;for(unsigned i=0;i<n;++i)if(!(shownMask&(1u<<i))){
            if(chips[i].status=='!')status='!';else if(!status&&chips[i].status=='~')status='~';
        }
        snprintf(omitted,sizeof(omitted),"+%u%c",n-shownN,status?status:char(0));
        ow=4+d->measure_text_px(omitted,8);
    }
    const int gx=254-int(used+ow), axisW=std::min(yw,gx-7);
    d->draw_rect(1,PLOT_Y0+1,axisW+3,10,-1,UI_COL_WHITE);
    d->draw_text_clipped(3,PLOT_Y0+2,axisW,8,UI_COL_MUTED,-1,ylbl);
    if(!used&&!ow)return;
    int bx=gx;
    for(unsigned i=0;i<n;++i)if(shownMask&(1u<<i)){
        char tag[12];caption(tag,chips[i].id,chips[i].status);
        d->draw_rect(bx,PLOT_Y0+1,chips[i].w-1,10,-1,UI_COL_WHITE);
        d->draw_hline(bx+1,bx+6,PLOT_Y0+4,chips[i].color);
        d->draw_hline(bx+1,bx+6,PLOT_Y0+5,chips[i].color);
        d->draw_text_clipped(bx+8,PLOT_Y0+2,chips[i].w-8,8,
            int(i)==active?UI_COL_INK:UI_COL_TEXT,-1,tag);
        bx+=chips[i].w;
    }
    if(ow){
        d->draw_rect(bx,PLOT_Y0+1,ow,10,-1,UI_COL_WHITE);
        d->draw_text_clipped(bx+2,PLOT_Y0+2,ow-2,8,UI_COL_SECONDARY,-1,omitted);
    }
}

// Exactly the 37 opaque pixels of the hollow 7px marker. No heap or
// second canvas, and the off-scale 3x2 indicator is a subset of this mask.
void markerPixels(UI_Display *disp, CalcState *st, bool save) {
    int n = 0;
    for (int j=-3; j<=3; ++j) {
        const int half = abs(j)<=1 ? 3 : 4-abs(j);
        for (int i=-half; i<=half; ++i) {
            const int x = st->marker_x+i, y = st->marker_y+j;
            if (save) st->marker_bg[n] = disp->pixelAt(x, y);
            else disp->draw_point(x, y, st->marker_bg[n]);
            ++n;
        }
    }
}

void drawTraceMarker(UI_Display *disp, CalcState *st, const FrameTrace &trace, bool restore) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    const bool object=st->plot_trace_mode&&st->mixed&&st->mixed->trace!=-1;
    const int oldX=st->marker_x,oldY=st->marker_y;
    if (restore && oldX >= 0) markerPixels(disp, st, false);
    if (restore && !object && st->marker_slot != st->plot_trace_fn && activePlotCount(st) > 1) {
        // The old marker can cover the old tag and the new marker can
        // overlap the new one. Restore first, then update tags, then cache.
        // Separate small LCD regions instead of spanning the whole graph.
        disp->endFrame();
        disp->beginFrame();
        disp->resetClip();
        drawTraceLegend(disp, st, true);
        disp->endFrame();
        disp->beginFrame();
        disp->setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
    }
    st->marker_slot = st->plot_trace_fn;
    st->marker_x = -1;
    int py;
    if(object){
        track::Point p=trace.point;
        // If the header did not have room for the readout, no sample was
        // taken yet. An attempted but undefined point must not be retried.
        double t;
        const bool defined=trace.object_sampled?isfinite(p.x)&&isfinite(p.y):
                           objectTracePoint(st,st->mixed->point,p,t);
        if(defined&&p.x>=st->plot_x_min&&p.x<=st->plot_x_max&&p.y>=st->plot_y_min&&p.y<=st->plot_y_max){
            calc_data::Bounds v{st->plot_x_min,st->plot_x_max,st->plot_y_min,st->plot_y_max};
            int x=calc_data::pixelX(v,p.x,PLOT_W),y=PLOT_Y0+calc_data::pixelY(v,p.y,PLOT_H);
            // The native marker's existing 37-byte mask contains the
            // entire 5x5 object marker. Restore before capturing new ink,
            // including overlapping markers and underlying curves/captions.
            if(restore&&oldX>=0&&(abs(oldX-x)>12||abs(oldY-y)>12)){
                disp->endFrame();disp->beginFrame();
                disp->setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
            }
            st->marker_x=x;st->marker_y=y;
            markerPixels(disp,st,true);
            disp->draw_rect(x-2,y-2,5,5,UI_COL_INK,UI_COL_WHITE);disp->draw_point(x,y,UI_COL_INK);
        }
        disp->resetClip();return;
    }
    if (st->plot_trace_mode && plotSlotEnabled(st, st->plot_trace_fn) &&
        (st->plot_motion || plotSamplesMatchView(st, st->plot_trace_fn)) &&
        plotMapY(trace.point.y, st->plot_y_min, st->plot_y_max, &py)) {
        const int cx = st->trace_px;
        const bool visible = py >= PLOT_Y0 && py <= PLOT_Y1;
        if (!visible) py = py < PLOT_Y0 ? PLOT_Y0 + 1 : PLOT_Y1 - 2;
        st->marker_x = cx;
        st->marker_y = py;
        markerPixels(disp, st, true);
        if (visible) {
            disp->draw_rect(cx-2,py-2,5,5,UI_COL_INK,UI_COL_WHITE);
            for (int sign=-1;sign<=1;sign+=2) {
                disp->draw_hline(cx-1,cx+1,py+sign*2,UI_COL_WHITE);
                disp->draw_hline(cx-1,cx+1,py+sign*3,UI_COL_INK);
                disp->draw_vline(cx+sign*2,py-1,py+1,UI_COL_WHITE);
                disp->draw_vline(cx+sign*3,py-1,py+1,UI_COL_INK);
            }
            disp->draw_point(cx, py, UI_COL_BLACK);
        } else {
            disp->draw_rect(cx - 1, py, 3, 2, -1, UI_COL_INK);
        }
    }
    disp->resetClip();
}

// Fast projection is only legal for a real one-sample-per-column view.
// Avoid assuming that property on windows near the double precision limit.
static inline bool plotHasUnitColumns(int n, double lo, double hi) {
    const double span = hi - lo;
    return n == PLOT_W && span > 0.0 && isfinite(span) &&
           span > 1e-10 * fmax(fabs(lo), fabs(hi));
}

static inline void drawColumnPair(UI_Display::RasterBatch &ink, int px,
                                  int prev, int cur, uint8_t col) {
    if (abs(cur - prev) <= 1) {
        ink.shortPair(px, prev, cur, prev == PLOT_Y1 || cur == PLOT_Y1, col);
    } else {
        ink.edge(px - 1, prev, px, cur, col);
        const int ox = px == PLOT_X1 ? -1 : 1;
        ink.edge(px - 1 + ox, prev, px + ox, cur, col);
    }
}

// A dotted, not interpolated, temporary layer. An unseen hole cannot
// acquire a new line segment. Explicit RPN is read-only: no heap, CAS
// evaluation, approximate analysis, or writes to the authoritative samples.
// px multiples of 3 stay on the same grid, including columns 0 and 255.
template <typename Eval, typename Ink>
static CALC_DRAW_FAST void previewCurve(Ink &ink, const Eval &eval,
                                       double lo, double hi, double bottom, double top,
                                       uint8_t color) {
    static_assert(PLOT_W == 256 && PLOT_X0 == 0, "preview grid");
    const double dx = (hi-lo)/(PLOT_W-1);
    const double scale = (PLOT_H-1)/(top-bottom);
    if (!(scale > 0 && dx > 0 && isfinite(scale) && isfinite(dx))) return;
    for (int x=0; x<PLOT_W; x+=3) {
        double y;
        if (!eval(lo+dx*(double)x, &y) || !isfinite(y) ||
            !(fabs(y)<1e30 && bottom<=y && y<=top)) continue;
        const double row = (top-y)*scale + 0.5;
        if (!(row>=0 && row<PLOT_H)) continue;
        const int py = PLOT_Y0+(int)row;
        const int nx = x==PLOT_X1 ? x-1 : x+1;
        const int ny = py==PLOT_Y1 ? py-1 : py+1;
        ink.point(x,py,color);
        ink.point(nx,py,color);
        ink.point(x,ny,color);
        ink.point(nx,ny,color);
    }
}


static __attribute__((noinline)) void
drawPlotMixedLayers(CalcState *st, UI_Display::RasterBatch &ink,
                    double x_min, double x_max, double y_min, double y_max) {
    auto &m=*st->mixed;
    const calc_mixed::View now{x_min,x_max,y_min,y_max,PLOT_W,PLOT_SAMPLE_H};
    const bool old=st->mixed_motion&&m.haveView&&m.viewDeg==st->deg_mode&&m.view.good()&&now.good()&&m.allCached();
    if(!old)m.prepare(now,st->deg_mode,pathStop);
    struct MixedInk {
        UI_Display::RasterBatch &ink;uint8_t col;bool transform;
        double sx,sy,ox,oy;
        track::Point point(double x,double y) const {
            return {(x-(PLOT_W-1)*.5)*sx+ox,(y-(PLOT_SAMPLE_H-1)*.5)*sy+oy};
        }
        void line(track::Segment l) {
            if(transform) {
                const track::View screen{0.,0.,1.,PLOT_W,PLOT_SAMPLE_H};
                track::Segment clipped;
                if(!track::clip(screen,point(l.x,l.y),point(l.u,l.v),clipped))return;
                l=clipped;
            }
            ink.edge(PLOT_X0+l.x,PLOT_Y0+plotSampleRow(l.y),PLOT_X0+l.u,PLOT_Y0+plotSampleRow(l.v),col);
        }
    };
    const double msx=old?now.sx()/m.view.sx():1.,msy=old?now.sy()/m.view.sy():1.;
    const double mx=old?(m.view.cx()-now.cx())*now.sx()+(PLOT_W-1)*.5:0.;
    const double my=old?(now.cy()-m.view.cy())*now.sy()+(PLOT_SAMPLE_H-1)*.5:0.;
    for(int pass=0;pass<2;++pass)for(int i=int(m.size)-1;i>=0;--i) {
        auto &l=m.at(i);const unsigned k=unsigned(m.kinds[i]);
        if(((k==2||k==4)!=(pass==0))||!l.enabled)continue;
        if(l.slow){
            if(!overflowPictureCurrent(st,l))continue;
            const auto &pic=*l.picture;
            MixedInk out{ink,mixedColor(m,unsigned(i)),false,1.,1.,0.,0.};
            if(pic.implicit)pic.replayRaster(out);
            else {
                const track::View screen{0.,0.,1.,PLOT_W,PLOT_SAMPLE_H};
                const auto px=[&](track::Point p){return track::Point{(p.x-now.xmin)*now.sx(),(now.ymax-p.y)*now.sy()};};
                bool previous=false;track::Point last{};
                for(unsigned j=0;j<pic.count;++j){
                    track::Point p;const bool ok=pic.sample(j,p);
                    if(ok){
                        track::Segment seg;
                        if(track::clip(screen,px(p),px(p),seg))out.line(seg);
                        if(previous&&j<=64&&(pic.segmentValid&(UINT64_C(1)<<(j-1)))&&
                           fabs(p.y-last.y)<=2.*(now.ymax-now.ymin)&&track::clip(screen,px(last),px(p),seg))out.line(seg);
                        last=p;
                    }
                    previous=ok;
                }
            }
            continue;
        }
        auto *tape=m.getTape(unsigned(i),pathStop);
        if(!tape||l.status!=calc_mixed::Status::Ready)continue;
        MixedInk out{ink,mixedColor(m,unsigned(i)),old,msx,msy,mx,my};tape->replay(out);
    }
}

static __attribute__((noinline)) void
drawPlotDataOverlay(UI_Display *disp, CalcState *st, UI_Display::RasterBatch &ink, const calc_data::Overlay &o,const calc_data::ModelSnapshot *frozen,
                    double x_min, double x_max, double y_min, double y_max,
                    double x_scale, double y_scale) {
    struct DataInk {
        UI_Display::RasterBatch &ink;
        void line(int x,int y,int u,int v,bool fit) {ink.edge(PLOT_X0+x,PLOT_Y0+y,PLOT_X0+u,PLOT_Y0+v,fit?UI_COL_SECONDARY:UI_COL_INK);}
    } di{ink};
    const calc_data::Bounds bounds{x_min,x_max,y_min,y_max};
    if(!o.liveBook()&&!frozen)calc_data::draw(o,bounds,PLOT_W,PLOT_H,di);
    else if((frozen||(o.liveN&&st->book))&&bounds.good(PLOT_W,PLOT_H)){
        const auto *fit=frozen?&frozen->fit:st->book->currentFit();
        if(o.fitEnabled&&fit&&fit->valid){
            const double lo=fmax(x_min,o.fitX0),hi=fmin(x_max,o.fitX1);
            if(lo<hi){double px=lo,py=fit->predict(lo);
                for(unsigned i=1;i<=64;++i){
                    double x=calc_data::lerp(lo,hi,i/64.0),y=fit->predict(x);
                    if(isfinite(py)&&isfinite(y)&&(i%2))
                        plot_paper::stroke(disp,px,py,x,y,x_min,x_max,y_min,y_max,x_scale,y_scale,UI_COL_SECONDARY,false);
                    px=x;py=y;
                }
            }
        }
        for(unsigned i=0,n=frozen?o.n:o.liveN;i<n;++i){
            track::Point p;
            if(!dataPointOf(st,o,i,p)||p.x<x_min||p.x>x_max||p.y<y_min||p.y>y_max)continue;
            const int x=calc_data::pixelX(bounds,p.x,PLOT_W),y=calc_data::pixelY(bounds,p.y,PLOT_H);
            if(frozen?bool(frozen->excluded&(1u<<i)):st->book->isExcluded(o.liveRows[i])){
                // Hollow circle/diamond for temporarily excluded outliers (Gem #3).
                if(x>1&&y>0)di.line(x-2,y,x,y-2,false);
                if(x<PLOT_W-2&&y>0)di.line(x,y-2,x+2,y,false);
                if(x<PLOT_W-2&&y<PLOT_H-1)di.line(x+2,y,x,y+2,false);
                if(x>1&&y<PLOT_H-1)di.line(x,y+2,x-2,y,false);
            }else{
                di.line(x>0?x-1:x,y,x<PLOT_W-1?x+1:x,y,false);di.line(x,y>0?y-1:y,x,y<PLOT_H-1?y+1:y,false);
            }
        }
    }
}

static __attribute__((noinline)) void
drawPlotCaptions(UI_Display *disp, CalcState *st,
                 double x_min, double x_max, double y_min, double y_max, bool local_axis) {
    char ylbl[44],xlbl[44];
    plotBounds(ylbl,'y',y_min,y_max,local_axis);
    const int yw=disp->measure_text_px(ylbl,8);
    if(overlayActive(st)) {
        drawOverlayLegend(disp,st,ylbl,yw);
    } else {
        disp->draw_rect(1, PLOT_Y0 + 1, yw + 3, 10, -1, UI_COL_WHITE);
        disp->draw_text_raw(3, PLOT_Y0 + 2, 8, UI_COL_MUTED, -1, ylbl);
    }

    plotBounds(xlbl,'x',x_min,x_max);
    const int xw=disp->measure_text_px(xlbl,8);
    int bx = PLOT_X1 - xw - 4;
    disp->draw_rect(bx, PLOT_CAPTION_Y + 1, xw + 3, 10, -1, UI_COL_WHITE);
    disp->draw_text_raw(bx + 2, PLOT_CAPTION_Y + 2, 8, UI_COL_MUTED, -1, xlbl);

    /* Bottom-left grayscale swatch legend for active curves */
    int max_lx = bx - 3;
    int active_n = activePlotCount(st);
    if(st->mixed&&st->mixed->paramSlot>=0&&st->popup==POPUP_NONE){
        const auto &m=*st->mixed;
        const auto &p=m.local[m.paramSlot];
        char a[32],step[32],lo[32],hi[32];
        formatCompactNum(p.value,a,sizeof(a));formatCompactNum(p.step,step,sizeof(step));
        formatCompactNum(p.min,lo,sizeof(lo));formatCompactNum(p.max,hi,sizeof(hi));
        if(m.paramStepScale==1&&m.paramTrackMode==0){
            snprintf(st->scratch,sizeof(st->scratch),"a=%s step=%s [%s,%s]",a,step,lo,hi);
        }else{
            static const char *const kScales[3]={"0.1","1","10"};
            const char *tag="";
            if(m.paramTrackMode==1)tag=UI_TR("Rt","零点");
            else if(m.paramTrackMode==2)tag=UI_TR("Min","极小");
            else if(m.paramTrackMode==3)tag=UI_TR("Max","极大");
            if(m.paramTrackMode){
                char tx[24];
                if(m.paramTrackValid)formatCompactNum(m.paramTrackX,tx,sizeof(tx));
                else strcpy(tx,"--");
                snprintf(st->scratch,sizeof(st->scratch),"%sa=%s %sx %s:%s",
                         ui_language_zh?UI_UTF8_MARK:"",a,kScales[m.paramStepScale%3],UIFontLabelStart(tag),tx);
            }else{
                snprintf(st->scratch,sizeof(st->scratch),"a=%s %sx step=%s",a,kScales[m.paramStepScale%3],step);
            }
        }
        int w=disp->measure_text_px(st->scratch,8);
        if(w>max_lx-6)max_lx=255;
        if(w>249){
            snprintf(st->scratch,sizeof(st->scratch),"~a=%.2g step=%.2g [%.2g,%.2g]",p.value,p.step,p.min,p.max);
            w=disp->measure_text_px(st->scratch,8);
        }
        disp->draw_rect(1,PLOT_CAPTION_Y+1,max_lx-1,10,-1,UI_COL_WHITE);
        disp->draw_text_clipped(3,PLOT_CAPTION_Y+2,max_lx-5,8,UI_COL_INK,-1,st->scratch);
    }else if (active_n > 0 && max_lx > 20) {
        if (active_n == 1) {
            int s = firstActivePlotSlot(st);
            char id[12];plotObjectLabel(st,s,id);snprintf(st->scratch,sizeof(st->scratch),"%s=%s",id,st->plot_expr[s]);
            int fw = disp->measure_text_px(st->scratch, 8);
            if (fw > max_lx - 12) fw = max_lx - 12;
            if (fw > 8) {
                disp->draw_rect(1, PLOT_CAPTION_Y + 1, fw + 12, 10, -1, UI_COL_WHITE);
                drawCurveSwatch(disp, 3, PLOT_CAPTION_Y + 3, s, true);
                disp->draw_text_clipped(11, PLOT_CAPTION_Y + 2, fw, 8, UI_COL_MUTED, -1, st->scratch);
            }
        } else {
            drawTraceLegend(disp, st, false);
        }
    }
}


static __attribute__((noinline)) CALC_DRAW_FAST void paintPaperGrid(UI_Display *disp,CalcState *st,UI_Display::RasterBatch &ink,double x_min,double x_max,double y_min,double y_max,double x_span,double y_span,double x_scale,double y_scale){
        double x_step = niceGridStep(x_span, 6);
        double y_step = st->plot_y_fitted ? niceGridStep(y_span, 5) : x_step;
        double tick_step_x = (!st->plot_y_fitted) ? (0.5 * x_step) : x_step;
        double tick_step_y = (!st->plot_y_fitted) ? (0.5 * y_step) : y_step;

        /* Subtle dotted gridlines (square cells in 1:1 mode) */
        double gx0 = ceil(x_min / x_step) * x_step;
        for (int n = 0; n < 24; n++) {
            double gx = gx0 + (double)n * x_step;
            if (gx > x_max + 1e-9 * x_step) break;
            int px = plot_paper::nearest((gx - x_min) * x_scale);
            if (px >= PLOT_X0 && px <= PLOT_X1) {
                ink.dots3(px, PLOT_Y0 + 1, PLOT_Y1 - 1, true, UI_COL_RULE);
            }
        }

        double gy0 = ceil(y_min / y_step) * y_step;
        for (int n = 0; n < 24; n++) {
            double gy = gy0 + (double)n * y_step;
            if (gy > y_max + 1e-9 * y_step) break;
            int py = PLOT_Y0 + plot_paper::nearest((y_max - gy) * y_scale);
            if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                ink.dots3(py, PLOT_X0 + 1, PLOT_X1 - 1, false, UI_COL_RULE);
            }
        }

        /* Solid muted axes at x=0 and y=0 with crisp unit ticks */
        int ax_x = -1;
        if (x_min <= 0.0 && x_max >= 0.0) {
            ax_x = plot_paper::nearest((0.0 - x_min) * x_scale);
            if (ax_x >= PLOT_X0 && ax_x <= PLOT_X1) {
                disp->draw_vline(ax_x, PLOT_Y0, PLOT_Y1, UI_COL_BORDER);
                double ty0 = ceil(y_min / tick_step_y) * tick_step_y;
                for (int n = 0; n < 32; n++) {
                    double gy = ty0 + (double)n * tick_step_y;
                    if (gy > y_max + 1e-9 * tick_step_y) break;
                    int py = PLOT_Y0 + plot_paper::nearest((y_max - gy) * y_scale);
                    if (py >= PLOT_Y0 && py <= PLOT_Y1) {
                        disp->draw_hline(ax_x - 1, ax_x + 1, py, UI_COL_BORDER);
                    }
                }
            }
        }

        int ax_y = -1;
        if (y_min <= 0.0 && y_max >= 0.0) {
            ax_y = PLOT_Y0 + plot_paper::nearest((y_max - 0.0) * y_scale);
            if (ax_y >= PLOT_Y0 && ax_y <= PLOT_Y1) {
                disp->draw_hline(PLOT_X0, PLOT_X1, ax_y, UI_COL_BORDER);
                double tx0 = ceil(x_min / tick_step_x) * tick_step_x;
                for (int n = 0; n < 32; n++) {
                    double gx = tx0 + (double)n * tick_step_x;
                    if (gx > x_max + 1e-9 * tick_step_x) break;
                    int px = plot_paper::nearest((gx - x_min) * x_scale);
                    if (px >= PLOT_X0 && px <= PLOT_X1) {
                        disp->draw_vline(px, ax_y - 1, ax_y + 1, UI_COL_BORDER);
                    }
                }
            }
        }

}

static __attribute__((noinline)) CALC_DRAW_FAST bool paintNativeCurves(UI_Display *disp,CalcState *st,UI_Display::RasterBatch &ink,double x_min,double x_max,double y_min,double y_max,double y_span,double x_scale,double y_scale,bool accelerate){
        bool local_axis=false;
        using Projection = calc_projection::Projector<PLOT_H>;
        const Projection project(y_max,y_scale);
        /* Function curves: solid 2px grayscale shades f4 (lightest) down to f1 (black) */
        for (int pass = CALC_PLOT_SLOTS - 1; pass >= 0; pass--) {
            if (st->plot_motion) {
                if (plotSlotEnabled(st,pass)) {
                    auto eval = [&](double x,double *y) {
                        return st->engine.evalPlotPointFast(x,st->deg_mode,y,pass);
                    };
                    previewCurve(ink,eval,x_min,x_max,y_min,y_max,kPlotCurveCol[pass]);
                }
                continue;
            }
            if (!plotSamplesMatchView(st, pass)) {
                continue;
            }
            const CalcPlotData &pdata = st->plot_data[pass];
            uint8_t col = kPlotCurveCol[pass];
            bool thick = true;

            if (pdata.is_implicit) {
                if (pdata.implicit_bits == NULL) continue;
                const int stride = CALC_PLOT_IMPL_W / 8;
                for (int py = 0; py < CALC_PLOT_IMPL_H; py++) {
                    const int scr_y=PLOT_Y0+plotSampleRow(py);
                    const uint8_t *row = pdata.implicit_bits + py * stride;
                    for (int w = 0; w < (CALC_PLOT_IMPL_W / 32); w++) {
                        uint32_t mask;
                        memcpy(&mask, row + w * sizeof(mask), sizeof(mask));
                        if (mask == 0U) continue;
                        int base_x = w * 32;
                        while (mask != 0U) {
                            int b = __builtin_ctz(mask);
                            mask &= (mask - 1U);
                            int px = base_x + b;
                            int scr_x = PLOT_X0 + px;
                            ink.point(scr_x, scr_y, col);
                            if (thick) {
                                if (calcPlotImplTestBit(pdata.implicit_bits, px + 1, py) ||
                                    calcPlotImplTestBit(pdata.implicit_bits, px - 1, py)) {
                                    int ny = scr_y<PLOT_Y1?scr_y+1:scr_y-1;
                                    ink.point(scr_x, ny, col);
                                } else {
                                    int nx = (px + 1 < PLOT_W) ? (scr_x + 1) : (scr_x - 1);
                                    ink.point(nx, scr_y, col);
                                }
                            }
                        }
                    }
                }
                continue;
            }

            if (pdata.count <= 0) {
                continue;
            }
            int cnt = pdata.count;
            if (cnt > PLOT_W) cnt = PLOT_W;
            bool rpn_ok = plotRpnReady(st, pass);
            double dx_col = (cnt > 1) ? ((pdata.x_max - pdata.x_min) / (double)(cnt - 1)) : 0.0;

            const bool unit = isfinite(y_scale) && plotHasUnitColumns(cnt, x_min, x_max);
            local_axis |= pdata.local_y;
            Projection current = project;
            if (pdata.local_y) current.localize(pdata.samples.local.origin, y_max, y_scale);
            const bool fast = accelerate && unit && current.factor;
            bool has_prev = false;
            int prev_side = 2, prev_py = 0;
            for (int px = 0; px < cnt; px++) {
                // Both samples must be unambiguously on the same side or
                // in view. Never cross a hole, clip or final column here.
                if (fast && prev_side!=2 && px<PLOT_W-1) {
                    const uint32_t a = calc_projection::bits(pdata.samples.y[px-1]);
                    const uint32_t b = calc_projection::bits(pdata.samples.y[px]);
                    if (a==b) {
                        if (!prev_side) drawColumnPair(ink,px,prev_py,prev_py,col);
                        continue;
                    }
                    const int row = current.row(b);
                    if (!prev_side && (unsigned)row < PLOT_H) {
                        const int cur_py = PLOT_Y0+row;
                        // Endpoints add at most one pixel of uncertainty.
                        // Strict inequality keeps the 30%-jump policy.
                        if ((abs(cur_py-prev_py)+1)*10 < 3*(PLOT_H-1) &&
                            calc_projection::reversible(a,b)) {
                            drawColumnPair(ink,px,prev_py,cur_py,col);
                            prev_py=cur_py;
                            continue;
                        }
                    } else if ((prev_side==1 && row==Projection::above) ||
                               (prev_side==-1 && row==Projection::below)) continue;
                }
                const double prev_y = has_prev ? pdata.sampleY(px-1) : 0.;
                double cur_y = pdata.sampleY(px);
                bool cur_ok = isfinite(cur_y);
                int side = 2, py = 0;
                bool done = false;
                // On a dense graph most adjacent columns are both in view.
                // Only project the new ordinate; keep Liang-Barsky for the
                // final rounded x, clipped spans, jumps and domain boundaries.
                if (unit && cur_ok && px < PLOT_W - 1) {
                    side = cur_y < y_min ? -1 : cur_y > y_max ? 1 : 0;
                    if (!side) {
                        py = PLOT_Y0 + int((y_max - cur_y) * y_scale + 0.5);
                        if (!prev_side) {
                            const double dy = cur_y - prev_y;
                            // Match the original t=1 reconstruction even for
                            // cancellation between widely separated exponents.
                            if (fabs(dy) <= 0.30 * y_span && prev_y + dy == cur_y) {
                                drawColumnPair(ink, px, prev_py, py, col);
                                done = true;
                            }
                        }
                    } else if (side == prev_side) done = true;
                }
                if (cur_ok && !done) {
                    const double cur_x = pdata.x_min + dx_col * (double)px;
                    if (has_prev) {
                        const double prev_x = pdata.x_min + dx_col * (double)(px - 1);
                        if (!((prev_y < y_min && cur_y < y_min) ||
                              (prev_y > y_max && cur_y > y_max))) {
                            double ady = fabs(cur_y - prev_y);
                            if (ady <= 0.30 * y_span) {
                                plot_paper::stroke(disp, prev_x, prev_y, cur_x, cur_y,
                                                       x_min, x_max, y_min, y_max,
                                                       x_scale, y_scale, col, thick);
                            } else if (rpn_ok) {
                                double x_mid = 0.5 * (prev_x + cur_x);
                                double y_mid = 0.0;
                                double lo = (prev_y < cur_y) ? prev_y : cur_y;
                                double hi = (prev_y > cur_y) ? prev_y : cur_y;
                                bool mid_ok = st->engine.evalPlotPointFast(x_mid, st->deg_mode, &y_mid, pass) &&
                                              fabs(y_mid) < 1e30;
                                if (mid_ok && y_mid > lo && y_mid < hi) {
                                    /* Smooth monotonic steep curve (e.g. ln(x), exp(x), 1/x^2): connect via midpoint */
                                    plot_paper::stroke(disp, prev_x, prev_y, x_mid, y_mid,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                    plot_paper::stroke(disp, x_mid, y_mid, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                } else {
                                    /* Pole or jump discontinuity: never bridge across pole; extend visible branches */
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   prev_x, prev_y, cur_x, cur_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                    drawPoleBranch(disp, st->engine, pass, st->deg_mode,
                                                   cur_x, cur_y, prev_x, prev_y,
                                                   x_min, x_max, y_min, y_max,
                                                   x_scale, y_scale, col, thick);
                                }
                            } else {
                                bool opp_sides = ((prev_y > y_max && cur_y < y_min) ||
                                                  (prev_y < y_min && cur_y > y_max));
                                if (!opp_sides && ady < 3.0 * y_span) {
                                    plot_paper::stroke(disp, prev_x, prev_y, cur_x, cur_y,
                                                           x_min, x_max, y_min, y_max,
                                                           x_scale, y_scale, col, thick);
                                }
                            }
                        }
                    } else {
                        plot_paper::stroke(disp, cur_x, cur_y, cur_x, cur_y,
                                               x_min, x_max, y_min, y_max,
                                               x_scale, y_scale, col, thick);
                    }
                }

                has_prev = cur_ok;
                prev_side = side;
                prev_py = py;
            }

            /* Domain boundary / domain-asymptote refined endpoints */
            int ecnt = pdata.edge_count;
            if (ecnt > CALC_PLOT_MAX_EDGES) ecnt = CALC_PLOT_MAX_EDGES;
            for (int e = 0; e < ecnt; e++) {
                plot_paper::stroke(disp,
                                       pdata.samples.edges[e].x0, pdata.samples.edges[e].y0,
                                       pdata.samples.edges[e].x1, pdata.samples.edges[e].y1,
                                       x_min, x_max, y_min, y_max,
                                       x_scale, y_scale, col, thick);
            }
        }
return local_axis;
}
CALC_DRAW_FAST void
drawPlotCanvas(UI_Display *disp, CalcState *st, bool accelerate) {
    disp->setClip(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1);
    disp->draw_box(PLOT_X0, PLOT_Y0, PLOT_X1, PLOT_Y1, -1, UI_COL_WHITE);

    double x_min = st->plot_x_min;
    double x_max = st->plot_x_max;
    double y_min = st->plot_y_min;
    double y_max = st->plot_y_max;
    double x_span = x_max - x_min;
    double y_span = y_max - y_min;
    bool local_axis = false;

    if (x_span > 0.0 && y_span > 0.0 && isfinite(x_span) && isfinite(y_span)) {
        double x_scale = (double)(PLOT_W - 1) / x_span;
        double y_scale = (double)(PLOT_H - 1) / y_span;
        // One lease owns the grid and all curve passes.
        UI_Display::RasterBatch ink(*disp);
        paintPaperGrid(disp,st,ink,x_min,x_max,y_min,y_max,x_span,y_span,x_scale,y_scale);
        if(mixedActive(st)) {
            drawPlotMixedLayers(st,ink,x_min,x_max,y_min,y_max);
        }
        local_axis=paintNativeCurves(disp,st,ink,x_min,x_max,y_min,y_max,y_span,x_scale,y_scale,accelerate);
        if(dataActive(st)) {
            auto paint=[&](const calc_data::Overlay *o,const calc_data::ModelSnapshot *f){if(o&&o->enabled)drawPlotDataOverlay(disp,st,ink,*o,f,x_min,x_max,y_min,y_max,x_scale,y_scale);};
            paint(st->dataOverlay,st->mixed?st->mixed->frozen:nullptr);
            if(st->mixed)for(auto *p=st->mixed->savedData;p;p=p->next)paint(p->o,p->frozen);
        }
    }

    disp->resetClip();
    /* The region workspace has its own live axis readout and needs all columns. */
    if (st->popup==POPUP_NONE) {
        drawPlotCaptions(disp,st,x_min,x_max,y_min,y_max,local_axis);
    }

    // A draft can move outside the previously sampled domain; never show
    // a stale error or infer validity from that sparse layer.
    if (st->plot_motion||st->mixed_motion) {
        UI_Chrome::descriptionBand(disp,UI_TR("PREVIEW - release to sample","预览，松键重新采样"));
    } else {
        bool any_valid = dataActive(st);
        if(mixedActive(st)) for(unsigned i=0;i<st->mixed->size;++i)
            if(st->mixed->at(i).enabled&&st->mixed->at(i).status==calc_mixed::Status::Ready)any_valid=true;
        bool any_pending = false;
        const char *first_err = NULL;
        for (int s = 0; s < CALC_PLOT_SLOTS; s++) {
            if (!plotSlotEnabled(st, s)) continue;
            if (plotSlotPending(st, s)) any_pending = true;
            else if (st->plot_data[s].valid) any_valid = true;
            else if (first_err == NULL && st->plot_data[s].err_msg[0] != '\0') {
                first_err = st->plot_data[s].err_msg;
            }
        }
        if(firstActivePlotSlot(st)<0&&!overlayActive(st)&&st->popup==POPUP_NONE){
            disp->draw_round_rect(29,37,198,36,UI_COL_GROUP,UI_COL_WHITE);
            disp->draw_text_centered(31,40,194,12,UI_COL_INK,-1,UI_TR("No visible object","没有可见对象"));
            disp->draw_text_centered(31,56,194,12,UI_COL_SECONDARY,-1,UI_TR("SYMB: add or show","SYMB：添加或显示"));
        } else if (!any_valid && !any_pending && first_err != NULL && st->popup == POPUP_NONE) {
            disp->draw_round_rect(22, 34, 212, 42, UI_COL_INK, UI_COL_WHITE);
            disp->draw_text_centered(26, 41, 204, 12, UI_COL_INK, -1, first_err);
            disp->draw_text_centered(26, 57, 204, 12, UI_COL_MUTED, -1, UI_TR("Press [SYMB] / [F5] to edit","SYMB / F5 编辑"));
        }
    }

    /* Transient toast on Plot (e.g. Root / Min / Max / Intersect / Slope result) */
    if (!st->plot_pending && st->popup == POPUP_NONE &&
        st->toast_until_ms != 0U && (int32_t)(ll_get_time_ms() - st->toast_until_ms) < 0) {
        UI_Chrome::descriptionBand(disp,st->toast_msg,nullptr,true);
    }

    /* Busy badge during Giac fallback sampling */
    if (st->popup==POPUP_NONE && (st->plot_pending || st->engine.isBusy())) {
        static const char *const kPlotBusy[3] = {
            "Plotting.   [ON] Cancel",
            "Plotting..  [ON] Cancel",
            "Plotting... [ON] Cancel"
        };
        // Top caption may span most of the graph width. The busy badge
        // owns a separate strip below it, leaving the y scale readable.
        UI_Chrome::descriptionBand(disp,ui_language_zh ? UI_TR("","绘图中… ON 取消") : kPlotBusy[st->busy_anim % 3U]);
    }

    disp->resetClip();
}

// A temporary, reversible pixel layer. Re-use the same samples the
// graph shows, never a separate evaluator. Bounds sent to analysis remain
// full precision and always go through the existing editable form.

}
