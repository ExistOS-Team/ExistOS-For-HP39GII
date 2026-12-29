#include "../workbench/GridNavigation.h"
#include "../../../graphics/UILang.h"
#include "SurfaceApp.h"
#include "SurfacePlot.h"
#include "../calc/CalcDecimal.h"
#include "../calc/CalcPairs.h"
#include "../calc/CalcSession.h"
#include "FreeRTOS.h"
#include "task.h"
#include "SystemUI.h"
#include "UICore.h"
#include "../../../graphics/DatumChrome.h"
#include "../../../graphics/DatumMenu.h"
#include "sys_llapi.h"
#include "graphics/KeyHold.h"
#include <new>

extern "C" void SystemNotifyUserActivity(void);
extern "C" bool SystemCheckAutoPowerOff(void);
extern "C" volatile bool UIForceRefresh;

namespace surface {

static const char *const examples[]={
    "sin(x)*cos(y)", "x^2-y^2", "cos(2*sqrt(x^2+y^2))",
    "sqrt(9-x^2-y^2)", "x*y", "exp(-(x^2+y^2)/4)"
};

enum { GraphTop=15, GraphBottom=97, DisplayRight=255 };

struct Reciprocals {
    int32_t q23[128]{};
    constexpr Reciprocals() {
        for (int d=1; d<128; ++d) q23[d]=((1<<23)+d-1)/d;
    }
};

struct Painter {
    UI_Display::RasterBatch &pixels;
    UI_Display::RasterBatch::FullRows rows;
    uint16_t spans[GraphBottom-GraphTop+1];
    bool lines, mustClip;
    Painter(UI_Display::RasterBatch &p,bool wire,bool clip) :
        pixels(p),rows(p,GraphTop,GraphBottom),lines(wire),mustClip(clip) {}

    // Exact trunc(dx*256/d) for |dx|<=255 and 1<=d<128, no division.
    // Rounding the reciprocal UP gives an error of less than 255/32768,
    // smaller than the least nonzero gap 1/d to the next integer. The
    // largest product, 255 * 2^23, still fits a signed 32-bit word.
#ifdef __arm__
    __attribute__((always_inline))
#endif
    static inline CALC_PLOT_OPT_O2 int pixelSlope(int dx,int d) {
        static constexpr Reciprocals r;
        return (dx*r.q23[d])/32768;
    }

    static inline CALC_PLOT_OPT_O2 int slope(int dx,int d) {
        if (unsigned(dx+255)>=511 || unsigned(d)>=128) return dx*256/d;
        return pixelSlope(dx,d);
    }

    static inline int lower(int a,int b) { return a<b ? a : b; }
    static inline int upper(int a,int b) { return a>b ? a : b; }

    // Rasterize the same two triangles along the same diagonal. Their
    // per-row spans usually touch: a folded quad can leave two intervals.
    // Merge only actual neighbours, never bridge a gap.
    struct Triangle {
        int first, last, middle;
        int edge, side, step, delta, start, tail;
        CALC_PLOT_ARM_O2 void init(const Point &pa,const Point &pb,const Point &pc) {
            int ax=pa.x,ay=pa.y,bx=pb.x,by=pb.y,cx=pc.x,cy=pc.y;
            auto exchange=[](int &x,int &y) { int t=x; x=y; y=t; };
            if (ay>by) { exchange(ax,bx); exchange(ay,by); }
            if (by>cy) { exchange(bx,cx); exchange(by,cy); }
            if (ay>by) { exchange(ax,bx); exchange(ay,by); }
            first=upper(ay,GraphTop); last=lower(cy,GraphBottom);
            if (first>last) return;
            if (ay==cy) {
                middle=GraphBottom+1;
                // Legacy horizontal faces pass signed integer pixels
                // directly; a negative coordinate must not round into x=0.
                edge=lower(ax,lower(bx,cx))*256-128;
                side=upper(ax,upper(bx,cx))*256-128;
                step=delta=0;
                return;
            }
            step=slope(cx-ax,cy-ay);
            edge=ax*256+(first-ay)*step;
            middle=by;
            start=bx*256;
            tail=by<cy ? slope(cx-bx,cy-by) : 0;
            if (first<by) {
                delta=slope(bx-ax,by-ay);
                side=ax*256+(first-ay)*delta;
            } else {
                delta=tail;
                side=start+(first-by)*delta;
            }
        }
        inline CALC_PLOT_OPT_O2 void row(int y,int &lo,int &hi) {
            if (y==middle) { side=start; delta=tail; }
            const int a=(edge+128)/256, b=(side+128)/256;
            edge+=step; side+=delta;
            lo=lower(a,b); hi=upper(a,b);
        }
    };

    // a..c is the shared diagonal, sorted top to bottom; b and e are
    // the other two corners in ascending y. If BOTH outer vertices
    // overhang the same end, the two intervals can be disjoint.
#ifdef __arm__
    __attribute__((noinline,target("arm"),optimize("O2","no-tree-loop-distribute-patterns")))
#endif
    bool sharedRows(const Point &a,const Point &b,const Point &c,
                                  const Point &e,int shade) {
        static_assert(DisplayRight==255 && GraphBottom-GraphTop<128,
                      "Q8 endpoint and reciprocal bounds");
        const int first=lower(a.y,b.y),last=upper(c.y,e.y);
        if (e.y<a.y || b.y>c.y || first<GraphTop || last>GraphBottom ||
            unsigned(a.x|b.x|c.x|e.x)>DisplayRight || !rows.ready()) return false;
        uint16_t *out=spans;
        auto emit=[&](int lo,int hi){*out++=uint16_t(lo|hi<<8);};

        // Q8 + half a pixel. Each monotone edge stays inside its x
        // endpoints; the accumulated slope error is <128 Q8 units, so
        // even a shared vertex reached by a different edge rounds exactly.
        int diag=a.x*256+128;
        int u=diag,v=diag,du=0,dv=0;
        if (b.y<a.y) {
            // Only triangle abc exists above the diagonal. Carry b->c
            // into the common rows instead of restarting the slope.
            int side=b.x*256+128;
            u=side;
            du=pixelSlope(c.x-b.x,c.y-b.y);
            const int sideStep=pixelSlope(a.x-b.x,a.y-b.y);
            for (int y=b.y; y<a.y; ++y) {
                emit(lower(side,u)>>8,upper(side,u)>>8);
                side+=sideStep; u+=du;
            }
        } else if (a.y<b.y) du=pixelSlope(b.x-a.x,b.y-a.y);
        if (a.y<e.y) dv=pixelSlope(e.x-a.x,e.y-a.y);

        if (a.y==c.y) {
            // Both ends of the horizontal diagonal belong to this row.
            int lo=lower(a.x,c.x),hi=upper(a.x,c.x);
            if (b.y==a.y) { lo=lower(lo,b.x); hi=upper(hi,b.x); }
            if (e.y==c.y) { lo=lower(lo,e.x); hi=upper(hi,e.x); }
            emit(lo,hi);
            v+=dv;
        } else {
            // Both intervals contain diag. Join those three edge samples
            // only; never take the hull of an arbitrary four-corner face.
            const int step=pixelSlope(c.x-a.x,c.y-a.y);
            for (int y=a.y; y<=c.y; ++y) {
                if (y==b.y) {
                    u=b.x*256+128;
                    du=b.y<c.y ? pixelSlope(c.x-b.x,c.y-b.y) : 0;
                }
                if (y==e.y) {
                    v=e.x*256+128;
                    dv=e.y<c.y ? pixelSlope(c.x-e.x,c.y-e.y) : 0;
                }
                const int lo=lower(diag,lower(u,v)),hi=upper(diag,upper(u,v));
                emit(lo>>8,hi>>8);
                diag+=step; u+=du; v+=dv;
            }
        }

        if (e.y>c.y) {
            // Only triangle ace remains below the diagonal.
            int side=c.x*256+128;
            const int sideStep=pixelSlope(e.x-c.x,e.y-c.y);
            for (int y=c.y+1; y<=e.y; ++y) {
                side+=sideStep;
                emit(lower(side,v)>>8,upper(side,v)>>8);
                v+=dv;
            }
        }
        // Stage just the exact per-row endpoints of this small face.
        // Keeping byte stamping out of the edge iterator frees its working
        // registers and avoids repeatedly spilling both sets of state.
        rows.paint(first,int(out-spans),shade,spans);
        return true;
    }

    CALC_PLOT_ARM_O2 void fillClipped(const Point &a,const Point &b,const Point &c,
                              const Point &e,int shade) {
        Triangle u,v;
        u.init(a,b,c); v.init(a,c,e);
        const int first=lower(u.first,v.first),last=upper(u.last,v.last);
        for (int y=first; y<=last; ++y) {
            int lo,hi;
            if (y>=u.first && y<=u.last) {
                u.row(y,lo,hi);
                if (y>=v.first && y<=v.last) {
                    int l,h;
                    v.row(y,l,h);
                    if (l<=hi+1 && lo<=h+1) { lo=lower(lo,l); hi=upper(hi,h); }
                    else pixels.span(l,h,y,shade);
                }
            } else if (y>=v.first && y<=v.last) v.row(y,lo,hi);
            else continue;
            pixels.span(lo,hi,y,shade);
        }
    }

#ifdef __arm__
    __attribute__((always_inline))
#endif
    inline CALC_PLOT_OPT_O2 void face(const Point &a,const Point &b,const Point &c,const Point &e,int tone,bool lastX,bool lastY) {
        const Point &top=a.y>c.y ? c:a, &bottom=a.y>c.y ? a:c;
        const Point &early=b.y>e.y ? e:b, &late=b.y>e.y ? b:e;
        const int shade=17*tone;
        const bool inside=sharedRows(top,early,bottom,late,shade);
        if(!inside){
            if (mustClip && (upper(upper(a.x,b.x),upper(c.x,e.x))<-1 ||
                lower(lower(a.x,b.x),lower(c.x,e.x))>DisplayRight ||
                upper(upper(a.y,b.y),upper(c.y,e.y))<GraphTop ||
                lower(lower(a.y,b.y),lower(c.y,e.y))>GraphBottom)) return;
            fillClipped(a,b,c,e,shade);
        }
        if (lines) {
            // The same proof covers every endpoint; otherwise route the
            // original clipped strokes, including exposed hole edges.
            if(inside){
                rows.wireEdge(a.x,a.y,b.x,b.y);
                rows.wireEdge(a.x,a.y,e.x,e.y);
                if(lastX)rows.wireEdge(b.x,b.y,c.x,c.y);
                if(lastY)rows.wireEdge(e.x,e.y,c.x,c.y);
            }else{
                pixels.edge(a.x,a.y,b.x,b.y,UI_COL_INK);
                pixels.edge(a.x,a.y,e.x,e.y,UI_COL_INK);
                if(lastX)pixels.edge(b.x,b.y,c.x,c.y,UI_COL_INK);
                if(lastY)pixels.edge(e.x,e.y,c.x,c.y,UI_COL_INK);
            }
        }
    }
};

static CALC_PLOT_ARM_O2 void renderMesh(UI_Display *d,const Mesh &mesh,const Camera &view,bool wire) {
    d->setClip(0,GraphTop,DisplayRight,GraphBottom);
    {
        UI_Display::RasterBatch pixels(*d);
        Painter paint={pixels,wire,view.zoom>3};
        paintMesh(mesh,view,paint);
    }
    d->resetClip();
}

static CALC_PLOT_ARM_O2 void renderPreview(UI_Display *d,const Mesh &mesh,const Camera &view,bool wire) {
    d->setClip(0,GraphTop,DisplayRight,GraphBottom);
    {
        UI_Display::RasterBatch pixels(*d);
        Painter paint={pixels,wire,view.zoom>3};
        paintPreview(mesh,view,paint);
    }
    d->resetClip();
}

static void keys(UI_Display *d,const char *a,const char *b,const char *c,
                 const char *e,const char *f,const char *g,int active=-1,bool sh=false) {
    const char *names[]={a,b,c,e,f,g};
    UI_SoftBar::paint(d,names,active,sh);
}

// Cross-sections use the committed mesh, never the staging floats or
// axis caches (a cancelled edit is allowed to have changed both). The
// vertical scale is the same in every cut, including empty and flat rows.
struct Section {
    const Mesh &mesh;
    int fixed;
    bool alongY;

    int height(int i) const {
        return mesh.heights[alongY ? i*Side+fixed : fixed*Side+i];
    }
    bool joins(int i) const {
        // An edge must belong to a drawable face. This also honors a
        // denominator sign change strictly between two valid samples.
        const int stride=alongY ? 1 : Side-1;
        const int at=alongY ? i*(Side-1)+fixed : fixed*(Side-1)+i;
        return (fixed<Side-1 && mesh.tones[at]) || (fixed>0 && mesh.tones[at-stride]);
    }
    static Point point(int i,int h) {
        return {int16_t(8+10*i),int16_t(h==Hole ? 28 : 32+((1024-h+16)>>5))};
    }
    void paint(UI_Display *d) const {
        d->draw_vline(128,32,96,UI_COL_BORDER);
        if (mesh.low<=0 && mesh.high>=0) {
            const int zero=mesh.high==mesh.low ? 64 :
                32+int(64.0*mesh.high/(double(mesh.high)-mesh.low)+.5);
            d->draw_hline(8,248,zero,UI_COL_BORDER);
        }
        bool any=false;
        Point prev{};
        for (int i=0;i<Side;++i) {
            const int h=height(i);
            if (h==Hole) continue;
            const Point p=point(i,h);
            if (i && height(i-1)!=Hole && joins(i-1)) d->draw_line(prev.x,prev.y,p.x,p.y,UI_COL_INK);
            d->draw_rect(p.x-1,p.y-1,3,3,-1,UI_COL_BLACK);
            any=true;
            prev=p;
        }
        if (!any) d->draw_text_centered(4,57,248,12,UI_COL_INK,UI_COL_WHITE,
                                         UI_TR("No points. Up/down: move cut","无有效点，上下移动截面"));
    }
};

struct App {
    bool parkRequested=false,historyPreview=false,restoring=false;
    Mesh mesh;
    Camera view;
    bool editing, trace, wire, shift, replace, help, redraw, traceOnly, progressOnly, cameraOnly, marker, traceSwitch;
    bool section, alongY, resumeTrace, demoMenu;
    uint8_t demoChoice;
    int8_t editColumn;  // -1: the committed row was still selected for replacement
    uint8_t editArrows, fresh;
    EditorMarks marks;
    EditorClosers generated;
    static_assert(ExprBytes<=CALC_EXPR_MAX, "3D generated closer capacity");
    int col, row, demo, nextDemo, caret, firstChar;
    Point anchor;
    uint8_t underlay[49];
    // Trace and Edit are mutually exclusive. Entering either initializes
    // the last visible line before any incremental update can read it.
    char readout[42];
    enum { EditDirty=1, ShiftDirty=2 };
    uint8_t dirty, savedSpan, restoreSpan;
    int8_t restoreDemo;
    // One session-local return slot, independent of both the input draft
    // and sampling scratch. A zero span means no custom surface yet.
    char savedUser[ExprBytes], draft[ExprBytes], limits[40];
    // One byte in the padding before message. Decisions last for a single
    // held-arrow gesture. Tap, Trace, editing, slice, zoom, resample and
    // preset keys never use the approximation.
    enum Orbit : uint8_t { Idle, Full, Preview } orbit;

    void endOrbit() {
        if (orbit==Preview) cameraOnly=true;
        orbit=Idle;
    }

    void repeatOrbit(unsigned held) {
        if (!cameraOnly || redraw || trace || traceSwitch || editing || help ||
            section || demoMenu || dirty || message || mesh.busy || !mesh.ready) return;
        if (held!=KEY_LEFT && held!=KEY_RIGHT && held!=KEY_UP && held!=KEY_DOWN) return;
        // At the end stop the next repeat has no work to do. Already
        // display the final mesh, so a release causes no redundant flush.
        if ((held==KEY_UP && view.elevation==5) || (held==KEY_DOWN && view.elevation==1))
            orbit=Full;
        if (orbit==Idle) orbit=previewSuitable(mesh) ? Preview : Full;
    }
    const char *message;

    void init() {
        view.reset();
        col=row=Half;
        savedSpan=0;
        orbit=Idle;
        wire=redraw=true;
        mesh.start(examples[0],4);
    }

    // Build canonical Datum R9 2x5 StandardMenu for 3D Surface Examples.
    static const char *demoDesc(void *ctx,unsigned i,char *buf,size_t cap) {
        const App &a=*static_cast<const App *>(ctx);
        const char *expr=(i==DemoCount) ? a.savedUser : (i<DemoCount ? examples[i] : "");
        if(!expr || !*expr) return "";
        snprintf(buf,cap,"z = %s",expr);
        return buf;
    }

    // A callback returns stable ROM labels. Descriptions still use the
    // selected model; no resident mutable 7xMenuItem table or per-key rebuild.
    static const char *demoLabel(void *,unsigned i,char *,size_t) {
        static const char *const en[]={"Wave","Saddle","Ripple","Hemisphere","Product","Gaussian","Recall saved"};
        static const char *const zh[]={UI_UTF8_MARK "波面",UI_UTF8_MARK "鞍面",UI_UTF8_MARK "涟漪",UI_UTF8_MARK "半球",UI_UTF8_MARK "乘积",UI_UTF8_MARK "高斯",UI_UTF8_MARK "召回曲面"};
        static_assert(sizeof(en)/sizeof(*en)==DemoCount+1 && sizeof(zh)==sizeof(en),"each example has two labels");
        return i<=DemoCount ? (ui_language_zh?zh:en)[i] : "";
    }
    datum::MenuSource makeDemoMenu() {
        datum::MenuSource src{};
        src.labelFn=demoLabel;
        src.count=DemoCount+unsigned(hasRecall());
        src.layout=datum::MenuLayout::TwoCol;
        src.numbered=true;
        src.ctx=this;
        src.descFn=demoDesc;
        return src;
    }

    bool restoreFromSession(const datum_session::Plot3DState &s) {
        view.reset();
        col=row=Half;
        savedSpan=0;
        orbit=Idle;
        wire=redraw=true;
        wire=(s.flags&1U)!=0;
        section=(s.flags&2U)!=0;
        alongY=(s.flags&4U)!=0;
        trace=(s.flags&8U)!=0;
        view.azimuth=(s.azimuth%24+24)%24;
        view.elevation=s.elevation;
        view.zoom=s.zoom;
        col=s.col;
        row=s.row;
        savedSpan=s.savedSpan;
        if (s.savedUser[0]) {
            strncpy(savedUser,s.savedUser,sizeof(savedUser)-1U);
            savedUser[sizeof(savedUser)-1U]='\0';
        }
        demo=s.demo>=-1 && s.demo<DemoCount ? s.demo : -1;
        nextDemo=demo;
        if (s.editFlags&1U) {
            editing=true; replace=(s.editFlags&2U)!=0;
            strcpy(draft,s.draft); caret=s.caret; firstChar=0;
            generated.clear();
            for (unsigned i=0;i<strlen(draft);++i)
                if (s.generated[i/8]&(1U<<(i%8))) generated.add(i);
            resumeTrace=trace; trace=section=false;
        } else if (s.pendingSpan) {
            restoreSpan=s.pendingSpan; restoreDemo=s.pendingDemo;
            strcpy(draft,s.draft);
        }
        if (!mesh.start(s.expr,s.span)) {
            restoreSpan=0;
            // Legacy snapshots could have stored a syntactically invalid
            // unsubmitted draft as the plotted expression. Recover its
            // text instead of silently dropping it on a default boot.
            if (!mesh.start(examples[0],4)) return false;
            demo=nextDemo=0;
            if (!editing) {
                editing=true; replace=false; strcpy(draft,s.expr);
                caret=strlen(draft); firstChar=0; generated.clear();
                resumeTrace=trace; trace=section=false;
            }
        }
        restoring=true;
        return true;
    }

    bool captureToSession(datum_session::Plot3DState &out) const {
        memset(&out,0,sizeof(out));
        // A warm park can occur while a submitted job is still running.
        // Preserve the last committed mesh for a possible failed retry
        // (and for legacy rollback). Only if no mesh has ever completed
        // may the first in-flight expression occupy the compatible prefix.
        const bool next=mesh.busy && !mesh.ready;
        const bool newJob=next && !restoring;
        const char *srcExpr=next ? mesh.next.text :
                            mesh.ready ? mesh.shown.text : examples[0];
        out.flags=uint8_t((wire?1U:0U)|(!newJob&&section?2U:0U)|
                          (alongY?4U:0U)|(!newJob&&(editing?resumeTrace:trace)?8U:0U));
        out.span=uint8_t(next ? mesh.nextSpan : mesh.ready ? mesh.span : 4);
        out.savedSpan=savedSpan;
        out.demo=int8_t(next ? nextDemo : mesh.ready ? demo : 0);
        out.azimuth=int8_t(view.azimuth);
        out.elevation=int8_t(view.elevation);
        out.zoom=int8_t(view.zoom);
        out.col=uint8_t(newJob ? Half : col);
        out.row=uint8_t(newJob ? Half : row);
        strncpy(out.expr,srcExpr,sizeof(out.expr)-1U);
        if (savedSpan && savedUser[0]) strncpy(out.savedUser,savedUser,sizeof(out.savedUser)-1U);
        if (editing) {
            out.editFlags=uint8_t(1U|(replace?2U:0U));
            out.caret=uint8_t(caret);
            strncpy(out.draft,draft,sizeof(out.draft)-1U);
            for (unsigned i=0;i<strlen(draft);++i)
                if(generated.has(i)) out.generated[i/8]|=uint8_t(1U<<(i%8));
        } else if (mesh.ready && mesh.busy) {
            out.pendingSpan=uint8_t(mesh.nextSpan); out.pendingDemo=int8_t(nextDemo);
            strncpy(out.draft,mesh.next.text,sizeof(out.draft)-1U);
        } else if (restoring && restoreSpan) {
            out.pendingSpan=restoreSpan; out.pendingDemo=restoreDemo;
            strncpy(out.draft,draft,sizeof(out.draft)-1U);
        }
        return true;
    }

    void beginEdit() {
        strcpy(draft,mesh.ready ? mesh.shown.text : examples[0]);
        caret=strlen(draft); firstChar=0;
        editing=replace=true;
        fresh=0;
        generated.clear();
        resumeTrace=trace;
        trace=false;
    }

    void closeEdit() {
        editing=false;
        trace=resumeTrace;
    }

    enum { DemoCount=sizeof(examples)/sizeof(examples[0]) };

    bool hasRecall() const { return demo>=0 && savedSpan; }

    bool recall(bool sh) const {
        return hasRecall() && sh;
    }

    const char *demoLabel() const { return recall(shift) ? UI_TR("Recall","召回") : UI_TR("Demo","示例"); }

    void plot(const char *text,int radius,int example) {
        if (!mesh.start(text,radius)) {
            message=UI_TR("Check syntax, nesting or size","检查语法、嵌套或表达式长度");
            return;
        }
        nextDemo=example;
    }

    void advance() {
        Mesh::Result r=mesh.advance();
        if (r==Mesh::Running) {
            if (mesh.row%5==0) progressOnly=true;
            return;
        }
        redraw=true;
        const bool firstRestore=restoring;
        restoring=false;
        if (r==Mesh::NoSurface) {
            restoreSpan=0;
            message=UI_TR("No drawable cells in this range","当前范围没有可绘制的曲面");
            if (!mesh.ready && !editing && !historyPreview) beginEdit();
            return;
        }
        if (!firstRestore) {
            editing=trace=section=false;
            col=row=Half;
        }
        demo=nextDemo;
        limits[0]=0;
        // Restore the old committed mesh first. Only then retry an
        // explicitly submitted but unfinished range/demo transaction.
        if (firstRestore && restoreSpan) {
            plot(draft,restoreSpan,restoreDemo);
            restoreSpan=0;
        }
    }

    const char *rangeLabel() {
        if(*limits && (*limits==0x1f)==ui_language_zh) return limits;
        // Orbit has 26 glyphs after the camera readout. A cut-off
        // exponent or two identically rounded endpoints hides the range.
        const int n=mesh.localZ ? 0 :
            snprintf(limits,sizeof(limits),UI_TR("XY +/-%d  Z %.3g..%.3g","XY±%d Z%.3g..%.3g"),mesh.span,mesh.low,mesh.high);
        if (mesh.localZ || n>26) {
            if (mesh.high>mesh.low)
                snprintf(limits,sizeof(limits),UI_TR("XY +/-%d  Zspan %.4g","XY±%d Z差%.4g"),mesh.span,mesh.high-mesh.low);
            else
                snprintf(limits,sizeof(limits),UI_TR("XY +/-%d  Z %.6g","XY±%d Z=%.6g"),mesh.span,mesh.origin);
        }
        return limits;
    }

    // Same pairing provenance as Calc. Only editor-generated closers
    // can be stepped over. A literal ')' in a stored formula stays literal.
    int adjacent() const {
        const char l=caret ? draft[caret-1] : 0, r=draft[caret];
        return l=='(' ? caret-1 : r=='(' || r==')' ? caret : l==')' ? caret-1 : -1;
    }

    void insert(const char *s) {
        const int n=replace ? 0 : strlen(draft), at=replace ? 0 : caret, k=strlen(s);
        if (*s==')' && !replace && generated.has(at) && editorMate(draft,n,at)>=0) {
            generated.remove(at);
            ++caret;
            return;
        }
        const bool pair=s[k-1]=='(' && (replace || !editorCanWrap(draft+at,n-at));
        const int count=k+int(pair);
        if (n+count>=ExprBytes) { message=UI_TR("Expression full","表达式已满"); return; }
        if (replace) { draft[0]=0; generated.clear(); replace=false; }
        generated.insert(at,n,count);
        memmove(draft+at+count,draft+at,n-at+1);
        memcpy(draft+at,s,k);
        caret=at+k;
        if (pair) {
            draft[caret]=')';
            generated.add(caret);
            fresh=count;
        }
    }

    void erase(int undo) {
        const int n=strlen(draft);
        const bool opener=draft[caret-1]=='(';
        const bool pair=opener && generated.has(caret);
        if (opener && !pair && generated.count) {
            const int m=editorMate(draft,n,caret-1);
            if (m>=0 && generated.has(m)) generated.remove(m);
        }
        const int count=pair ? (undo ? undo : 2) : 1;
        caret+=int(pair)-count;
        generated.erase(caret,n,count);
        memmove(draft+caret,draft+caret+count,n-caret-count+1);
    }

    void editKey(int k,bool sh) {
        const int undo=fresh;
        fresh=0;
        if (k==KEY_F6) {
            if (mesh.ready) closeEdit();
            else message=UI_TR("APPS: return to apps","APPS 返回应用");
            return;
        }
        if (k==KEY_ENTER || k==KEY_F5 || k==KEY_PLOT) {
            replace=false;
            // The sampler is pure: while editing, neither the domain nor
            // the radian convention changes. Preserve even a demo's identity
            // and the exact Trace point when just inspecting its formula.
            if (mesh.ready && !strcmp(draft,mesh.shown.text)) closeEdit();
            else {
                const bool starter=!mesh.ready && !strcmp(draft,examples[0]);
                plot(draft,mesh.ready ? mesh.span : 4,starter ? 0 : -1);
            }
            return;
        }
        if (k==KEY_ON || k==KEY_F4 || (k==KEY_BACKSPACE && (replace || sh))) {
            replace=false;
            draft[0]=0; caret=0;
            generated.clear();
            return;
        }
        if (k==KEY_F2 && sh) {
            int at=adjacent();
            if (at<0) at=editorEnclosing(draft,caret);
            const int other=at<0 ? -1 : editorMate(draft,strlen(draft),at);
            if (other<0) { message=UI_TR("No matching pair","找不到配对括号"); return; }
            replace=false;
            caret=at<other ? other+int(other==at+1) : other+1;
            return;
        }
        if (k==KEY_LEFT || k==KEY_RIGHT || k==KEY_UP || k==KEY_DOWN || k==KEY_BACKSPACE) {
            replace=false;
            if (k==KEY_LEFT && caret) --caret;
            if (k==KEY_RIGHT && draft[caret]) ++caret;
            if (k==KEY_UP) caret=0;
            if (k==KEY_DOWN) caret=strlen(draft);
            if (k==KEY_BACKSPACE && caret) erase(undo);
            return;
        }
        static const uint8_t digits[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
        for (int i=0;i<10;++i) if (k==digits[i]) {
            char n[]={char('0'+i),0};
            insert(n);
            return;
        }
        switch (k) {
        case KEY_F1: case KEY_XTPHIN: insert(sh ? "y" : "x"); break;
        case KEY_F2: case KEY_VARS: insert("y"); break;
        case KEY_F3: insert(sh ? "abs(" : "sqrt("); break;
        case KEY_SIN: insert(sh ? "asin(" : "sin("); break;
        case KEY_COS: insert(sh ? "acos(" : "cos("); break;
        case KEY_TAN: insert(sh ? "atan(" : "tan("); break;
        case KEY_LN: insert(sh ? "exp(" : "ln("); break;
        case KEY_LOG: insert("log10("); break;
        case KEY_X2: insert(sh ? "sqrt(" : "^2"); break;
        case KEY_XY: insert("^"); break;
        case KEY_LEFTBRACKET: insert("("); break;
        case KEY_RIGHTBRACKET: insert(")"); break;
        case KEY_ABC: insert("pi"); break;
        case KEY_PLUS: insert("+"); break;
        case KEY_NEGATIVE: case KEY_SUBTRACTION: insert("-"); break;
        case KEY_MULTIPLICATION: insert("*"); break;
        case KEY_DIVISION: insert("/"); break;
        case KEY_DOT: insert("."); break;
        default: break;
        }
    }

    void sectionKey(int k) {
        if (k==KEY_F5 || k==KEY_ENTER || k==KEY_NUM) { trace=true; k=KEY_F6; }
        if (k==KEY_F6 || k==KEY_ON || k==KEY_PLOT) {
            section=false; redraw=true; return;
        }
        if (k==KEY_F1 || k==KEY_F2) {
            redraw|=alongY!=(k==KEY_F2);
            alongY=k==KEY_F2;
            return;
        }
        int &i=alongY ? row : col, &fixed=alongY ? col : row;
        int next=i+(k==KEY_RIGHT)-(k==KEY_LEFT);
        int cut=fixed+(k==KEY_UP)-(k==KEY_DOWN);
        if (k==KEY_F3) next=0;
        if (k==KEY_F4) next=Side-1;
        if (k==KEY_BACKSPACE) next=cut=Half;
        if (unsigned(cut)<Side && cut!=fixed) { fixed=cut; redraw=true; }
        if (unsigned(next)<Side && next!=i) { i=next; traceOnly=true; }
    }

    bool haveViews() const {return mesh.ready && !mesh.busy && !editing && !demoMenu && !help;}
    void viewTitle(UI_Display *d,const char *identity,const char *context) const {
        const char *const tabs[]={UI_TR("Surf","曲面"),UI_TR("Slice","截面")};
        const int x=UI_Chrome::segmentedHeader(d,identity,tabs,2,section,false,203);
        if(x<203)d->draw_text_clipped(x,3,203-x,8,UI_COL_SECONDARY,-1,context);
    }
    int key(int k) {
        bool sh=shift;
        if (k==KEY_HOME||k==KEY_APPS){parkRequested=!historyPreview;return k==KEY_HOME?SURFACE_CALC:SURFACE_HOME;}
        if (k==KEY_ON && sh) {
            // Stop scheduling without clearing a pending transaction: the
            // session capture needs the staged expression/range, not its
            // sampling scratch. Explicit ON/F6 cancellation remains below.
            parkRequested=!historyPreview; return SURFACE_SHUTDOWN;
        }
        if (k==KEY_SHIFT) { shift=!sh; dirty|=ShiftDirty; return -1; }
        if(k==KEY_VIEWS&&!sh){
            if(haveViews()){section=!section;redraw=true;message=nullptr;}
            return -1;
        }
        if(k==KEY_VIEWS && mesh.busy){shift=false;dirty|=ShiftDirty;return -1;}
        if (mesh.busy) {
            if(historyPreview&&!mesh.ready&&(k==KEY_F6||k==KEY_ON))return SURFACE_HISTORY;
            if (k==KEY_ON || k==KEY_F6) {
                shift=false; redraw=true;
                mesh.cancel();
                restoring=false;
                restoreSpan=0;
                if (!mesh.ready && !editing) beginEdit();
                message=UI_TR("Cancelled","已取消");
            }
            return -1;
        }
        if (sh) dirty|=ShiftDirty;
        redraw|=message!=NULL;
        shift=false; message=NULL;
        if (demoMenu) {
            if (k==KEY_F2) { demoMenu=false; redraw=true; return -1; }
            const datum::MenuSource src=makeDemoMenu();
            const datum::MenuKeyResult res=datum::StandardMenu::handleKey(src,demoChoice,unsigned(k));
            if (res.action==datum::MenuAction::Cancelled) {
                demoMenu=false; redraw=true;
            } else if (res.action==datum::MenuAction::Moved || res.action==datum::MenuAction::PageChanged) {
                demoChoice=uint8_t(res.index); redraw=true;
            } else if (res.action==datum::MenuAction::Activated) {
                const unsigned pick=res.index;
                demoChoice=uint8_t(pick);
                demoMenu=false;
                if(pick==DemoCount) plot(savedUser,savedSpan,-1);
                else {
                    if(demo<0&&mesh.ready){strcpy(savedUser,mesh.shown.text);savedSpan=mesh.span;}
                    plot(examples[pick],4,int(pick));
                }
                redraw=true;
            }
            return -1;
        }
        if (help) {
            // Read-only: graph keys must not close Help and leak into
            // the underlying page during the same input burst.
            if (k==KEY_ON || k==KEY_F6 || k==KEY_ENTER || k==KEY_MATH ||
                (k==KEY_VIEWS && sh)) {
                help=false;
                redraw=true;
            }
            return -1;
        }
        if (k==KEY_MATH || (k==KEY_VIEWS && sh)) { help=true;redraw=true;return -1; }
        if (editing) {
            if (!mesh.ready && k==KEY_F6) { parkRequested=!historyPreview; return SURFACE_HOME; }
            editKey(k,sh);
            if (editing) dirty|=EditDirty;
            else redraw=true;
            return -1;
        }
        if (section) { sectionKey(k); return -1; }
        if (mesh.ready && (k==KEY_PLOT || (sh && k==KEY_F5))) {
            section=redraw=true; alongY=false;
            return -1;
        }
        int dx=(k==KEY_RIGHT)-(k==KEY_LEFT), dy=(k==KEY_UP)-(k==KEY_DOWN);
        // One key replaces six orbit redraws. These keys are digits in
        // the editor; Trace arrows keep their existing data-point meaning.
        if (!trace) {
            if (k==KEY_4 || k==KEY_6) dx=k==KEY_4 ? -6 : 6;
            if (k==KEY_2 || k==KEY_8) dy=k==KEY_2 ? -5 : 5;
        }
        if (dx || dy) {
            if (trace) {
                if (unsigned(col+dx)<Side && unsigned(row+dy)<Side) {
                    col+=dx; row+=dy;
                    traceOnly=true;
                }
                return -1;
            }
        } else if (k==KEY_PLUS || k==KEY_SUBTRACTION) {
            // Zoom is view-only; changing the XY domain is an explicit F4 operation.
        } else if (k==KEY_BACKSPACE) {
            const Camera before=view;
            view.reset();
            cameraOnly|=before.azimuth!=view.azimuth || before.elevation!=view.elevation ||
                        before.zoom!=view.zoom;
            traceOnly|=trace && (col!=Half || row!=Half);
            col=row=Half;
            return -1;
        } else if (k==KEY_F1 || k==KEY_SYMB) {
            if(historyPreview){section=redraw=true;alongY=false;return -1;}
            beginEdit(); redraw=true; return -1;
        } else if (k==KEY_F2) {
            if(historyPreview){section=redraw=true;alongY=true;return -1;}
            if (recall(sh))plot(savedUser,savedSpan,-1);
            else {demoMenu=true;demoChoice=uint8_t(demo>=0?demo:0);}
            redraw=true; return -1;
        } else if (k==KEY_F3) {
            wire=!wire; redraw=true; return -1;
        } else if (k==KEY_F4) {
            plot(mesh.shown.text,mesh.span<16 ? mesh.span*2 : 1,demo);
            redraw=true; return -1;
        } else if (k==KEY_ENTER || k==KEY_F5 || k==KEY_NUM) {
            trace=!trace; traceSwitch=true; return -1;
        } else if ((k==KEY_F6 || k==KEY_ON) && trace) {
            trace=false; traceSwitch=true; return -1;
        } else if (k==KEY_F6) { parkRequested=!historyPreview; return historyPreview?SURFACE_HISTORY:SURFACE_HOME; }
        else return -1;
        const Camera before=view;
        const int dz=(k==KEY_PLUS)-(k==KEY_SUBTRACTION);
        view.move(dx,dy,dz);
        cameraOnly|=before.azimuth!=view.azimuth || before.elevation!=view.elevation ||
                before.zoom!=view.zoom;
        return -1;
    }

    void drawField(UI_Display *d,bool partial) {
        enum { Chars=33 };
        static_assert(Chars+1<=sizeof(readout), "3D edit row");
        if (caret<firstChar) firstChar=caret;
        if (caret>firstChar+Chars) firstChar=caret-Chars;
        if (caret==firstChar+Chars && (draft[caret]=='(' || draft[caret]==')')) ++firstChar;
        const int n=strlen(draft+firstChar);
        const int shown=n<Chars ? n : Chars;
        const int column=replace ? -1 : caret-firstChar;
        const int arrows=(firstChar!=0) | ((n>shown)<<1);
        const bool patch=partial && arrows==editArrows && !replace && editColumn>=0;
        const int at=replace ? -1 : adjacent();
        EditorMarks now{-1,-1};
        if (at>=0) {
            auto visible=[&](int i)->int8_t {
                return i<firstChar || i>=firstChar+shown ? -1 : i-firstChar;
            };
            const int mate=editorMate(draft,firstChar+n,at);
            now.first=visible(at);
            now.second=mate<0 ? -2 : visible(mate);
        }
        // Bit 7 lives only in the row cache. Draft, program and recall
        // contain plain ASCII even for an implicitly confirmed closer.
        char screen[Chars+1];
        for (int i=0;i<shown;++i) {
            const int pos=firstChar+i;
            screen[i]=draft[pos] | (generated.has(pos) ? 128 : 0);
        }
        screen[shown]=0;
        if (partial && arrows==editArrows && column==editColumn &&
            !(now!=marks) && !strcmp(screen,readout)) return;
        if (patch) {
            // The one-pixel caret straddles the 12px text row.
            d->draw_vline(39+6*editColumn,21,35,UI_COL_WHITE);
        } else {
            // Unified Datum R9 rounded input field (retiring legacy black-framed box).
            UI_Chrome::inputField(d,28,18,224,21,uint8_t(replace ? datum_chrome::InputStyle::Replace
                                                                 : datum_chrome::InputStyle::Edit));
            const int color=UI_COL_MUTED;
            if (firstChar) d->draw_text_raw(32,22,12,color,-1,"<");
            if (n>shown) d->draw_text_raw(243,22,12,color,-1,">");
        }
        if (replace) d->draw_text_raw(39,22,12,UI_COL_INK,-1,screen);
        else {
            const int was=patch ? strlen(readout) : 0;
            for (int i=0;i<shown || i<was;++i) {
                if (i!=editColumn && i<shown && i<was && screen[i]==readout[i] &&
                    now.style(i)==marks.style(i)) continue;
                const unsigned cell=i<shown ? uint8_t(screen[i]) : ' ';
                d->drawEditorCell(39+6*i,22,cell&127,false,now.style(i),cell&128);
            }
            d->draw_vline(39+6*column,21,35,UI_COL_INK);
        }
        marks=now;
        if (!partial || (editColumn<0)!=replace) {
            if (partial) d->draw_rect(7,ui_language_zh?44:46,ui_language_zh?242:210,ui_language_zh?12:8,-1,UI_COL_WHITE);
            d->draw_text_clipped(7,ui_language_zh?44:46,242,ui_language_zh?12:8,UI_COL_TEXT,-1,replace ? UI_TR("Type to replace; left/right to edit","输入覆盖，左右键进入编辑")
                                                         : UI_TR("Up/down: edges   SH+F2: jump pair","上下到首尾，SHIFT+F2 跳括号"));
        }
        memcpy(readout,screen,shown+1);
        editColumn=column; editArrows=arrows;
    }

    const char *editLabel() const { return shift ? "abs" : "sqrt"; }
    const char *graphLabel() const { return shift ? UI_TR("Slice","截面") : trace ? UI_TR("Orbit","旋转") : UI_TR("Trace","追踪"); }

    void drawEdit(UI_Display *d) {
        d->draw_text_raw(6,22,12,UI_COL_INK,-1,"z =");
        drawField(d,false);
        d->draw_hline(6,249,41,UI_COL_GROUP);
        d->draw_text_clipped(7,ui_language_zh?57:59,242,ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("Use x*y, x^2, sin(x), sqrt(x+y)","例如 x*y、x^2、sin(x)、sqrt(x+y)"));
        d->draw_text_clipped(7,ui_language_zh?70:72,242,ui_language_zh?12:8,UI_COL_MUTED,-1,
                             UI_TR("SH+LN: exp   SH+F3: abs   a b/c: pi","SH+LN 指数，SH+F3 绝对值，a b/c 圆周率"));
        d->draw_text_clipped(7,ui_language_zh?83:85,242,ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("RAD. ENTER: plot; ON: clear","弧度制  ENTER 绘图  ON 清空"));
        keys(d,"x",shift ? UI_TR("Pair","配对") : "y",editLabel(),UI_TR("Clear","清空"),UI_TR("Draw","绘图"),UI_TR("Back","返回"),-1,shift);
    }

    void restoreMarker(UI_Display *d) {
        if (marker) {
            d->setClip(0,GraphTop,DisplayRight,GraphBottom);
            // Same clipped pixels, one invalidation instead of 49.
            d->draw_bmp(reinterpret_cast<const char *>(underlay),anchor.x-3,anchor.y-3,7,7);
            d->resetClip();
        }
        marker=false;
    }

    void drawTrace(UI_Display *d,bool partial) {
        const bool previous=marker;
        const Point old=anchor;
        if (partial) {
            d->beginFrame();
            restoreMarker(d);
        } else marker=false;
        const int height=mesh.heights[row*Side+col];
        const double x=Mesh::axis(col,mesh.span), y=Mesh::axis(row,mesh.span);
        double z=0;
        const bool valid=height!=Hole && mesh.shown.point(x,y,z);
        if (section) anchor=Section::point(alongY ? row : col,valid ? height : Hole);
        else if (valid) anchor=Projection(view).point(col,row,height);
        marker=(section || valid) && anchor.x>=-3 && anchor.x<=DisplayRight+3 &&
               anchor.y>=GraphTop-3 && anchor.y<=GraphBottom+3;
        if (marker) {
            // Split far-apart markers on First/Last, reset, or a steep step.
            if (partial && previous && (abs(old.x-anchor.x)+7)*(abs(old.y-anchor.y)+7)>1024) {
                d->endFrame(); d->beginFrame();
            }
            for (int y=0;y<7;++y)
                for (int x=0;x<7;++x)
                    underlay[y*7+x]=d->pixelAt(anchor.x+x-3,anchor.y+y-3);
            d->setClip(0,GraphTop,DisplayRight,GraphBottom);
            if (valid) {
                d->draw_round_rect(anchor.x-3,anchor.y-3,7,7,UI_COL_BLACK,UI_COL_WHITE);
                d->draw_point(anchor.x,anchor.y,UI_COL_BLACK);
            } else {
                // A missing sample is a caret above the graph, not a fake z.
                d->draw_hline(anchor.x-2,anchor.x+2,anchor.y-1,UI_COL_BLACK);
                d->draw_hline(anchor.x-1,anchor.x+1,anchor.y,UI_COL_BLACK);
                d->draw_point(anchor.x,anchor.y+1,UI_COL_BLACK);
            }
            d->resetClip();
        }
        char xs[32],ys[32],zs[32],buf[48];
        calc_decimal::format(xs,x,4);
        calc_decimal::format(ys,y,4);
        if (valid && mesh.localZ) {
            // Read the absolute double from the original program; a local
            // coordinate is a storage detail. Keep both axes and "off".
            const int room=41-8-int(strlen(xs)+strlen(ys))-(marker ? 0 : 4);
            int digits=(mesh.high-mesh.low)<fabs(mesh.low)*1e-9 ? 17 : 12;
            do {
                calc_decimal::format(zs,z,digits);
                int extra=int(strlen(zs))-room;
                if (extra<=0) break;
                digits-=extra;
            } while (digits>=6);
        } else if (valid) calc_decimal::format(zs,z,6);
        int n=0;
        const char *parts[]={"x=",xs," y=",ys," z=",valid ? zs : (ui_language_zh ? "--" : "undefined"),
                             valid && !marker ? (ui_language_zh ? " >" : " off") : ""};
        for (const char *s : parts) {
            while (*s && n<int(sizeof(buf))-1) buf[n++]=*s++;
        }
        buf[n]=0;
        if (partial) {
            // Flush the cursor and its readout separately, not the large
            // bounding rectangle between them. The base graph is untouched.
            d->endFrame();
            d->beginFrame();
        }
        if (!partial || !*readout || n>=int(sizeof(readout)) || !d->updateLabel8(4,101,readout,buf)) {
            if (partial) d->draw_rect(0,99,256,13,-1,UI_COL_WHITE);
            d->draw_text_clipped(4,101,248,8,UI_COL_INK,-1,buf);
        }
        if (n<int(sizeof(readout))) memcpy(readout,buf,n+1);
        else readout[0]=0;
        if (partial) d->endFrame();
    }

    void drawInfo(UI_Display *d) {
        if (trace) drawTrace(d,false);
        else {
            char angle[24];
            snprintf(angle,sizeof(angle),UI_TR("A%d E%d %d%%","方%d 仰%d %d%%"),view.azimuth*15,view.elevation*15,view.zoom*25);
            const int face=ui_language_zh?12:8,y=ui_language_zh?99:101;
            d->draw_text_raw(4,y,face,UI_COL_INK,-1,angle);
            const int edge=ui_language_zh?8+d->measure_text_px(angle,face):92;
            if (orbit==Preview) {
                const char *status=UI_TR("Preview   Release for full mesh","预览，松开显示完整网格");
                d->draw_text_clipped(edge,ui_language_zh?99:101,252-edge,
                                     ui_language_zh?12:8,UI_COL_MUTED,-1,status);
            } else d->draw_text_clipped(edge,y,252-edge,face,UI_COL_MUTED,-1,rangeLabel());
        }
    }

    void graphKeys(UI_Display *d) {
        keys(d,historyPreview?"X-Z":UI_TR("Edit","编辑"),historyPreview?"Y-Z":demoLabel(),wire ? UI_TR("Shade","阴影") : UI_TR("Mesh","网格"),UI_TR("Range","范围"),graphLabel(),
             trace ? UI_TR("Back","返回") : historyPreview?UI_TR("History","历史"):UI_TR("Back","返回"),-1,shift);
    }

    void drawIndicator(UI_Display *d) {
        UI_Chrome::modifier(d,207,shift);
    }

    static void updateKey(UI_Display *d,int slot,const char *label,int cells) {
        // Same bearings as the shared bar. Clear both ASCII and Han
        // baselines, including the final glyph row (no mesh redraw on Shift).
        const int w=ui_language_zh ? UI_SoftBar::left(slot+1)-UI_SoftBar::left(slot)-2 : cells*6;
        const int x=(UI_SoftBar::left(slot)+UI_SoftBar::left(slot+1)-w)/2;
        d->beginFrame();
        d->draw_rect(x,UI_SOFTKEY_Y+1,w,13,-1,UI_COL_KEYBAR);
        UI_SoftBar::label(d,slot,label,false);
        d->endFrame();
    }

    void drawShift(UI_Display *d) {
        d->beginFrame();
        drawIndicator(d);
        d->endFrame();
        if (help || demoMenu) return; // This sheet's softkey labels do not change.
        if (editing) updateKey(d,1,shift ? UI_TR("Pair","配对") : "y",4);
        else if (hasRecall() && !recall(false)) updateKey(d,1,demoLabel(),6);
        if (editing) updateKey(d,2,editLabel(),4);
        else updateKey(d,4,graphLabel(),5);
    }

    void draw(UI_Display *d) {
        const bool camera=cameraOnly, switched=traceSwitch;
        // One FIFO drain can cross pages or combine a Shift edge with
        // another kind of damage. Let the full compositor win on conflicts.
        const int parts=dirty;
        dirty=0;
        const bool full=redraw || (switched && camera) ||
            (parts && (mesh.busy || (section && !help) || message || switched || camera || traceOnly));
        redraw=traceOnly=progressOnly=cameraOnly=traceSwitch=false;
        if (!full && parts) {
            if (parts&ShiftDirty) drawShift(d);
            if (parts&EditDirty) { d->beginFrame(); drawField(d,true); d->endFrame(); }
            return;
        }
        if (!full && !camera && !mesh.busy && (section || trace || switched)) {
            // Entering and leaving Trace do not change the base image.
            // Do not join a tiny marker and the footer into one large dirty box.
            if (switched) readout[0]=0;
            if (section || trace) drawTrace(d,true);
            else {
                d->beginFrame();
                restoreMarker(d);
                d->endFrame();
                d->beginFrame();
                d->draw_rect(0,99,256,13,-1,UI_COL_WHITE);
                drawInfo(d);
                d->endFrame();
            }
            if (switched) { d->beginFrame(); graphKeys(d); d->endFrame(); }
            return;
        }
        d->beginFrame();
        if (!full) {
            if (mesh.busy) d->draw_progress_bar(34,53,188,9,100*mesh.row/Side);
            else if (camera) {
                d->draw_rect(0,GraphTop,256,112-GraphTop,-1,UI_COL_WHITE);
                if (orbit==Preview) renderPreview(d,mesh,view,wire);
                else renderMesh(d,mesh,view,wire);
                drawInfo(d);
            }
            d->endFrame();
            return;
        }
        marker=false;
        d->clear(UI_COL_WHITE);
        UI_Chrome::topBar(d);
        const char *identity=UI_TR("3D","三维");
        d->draw_text_raw(ui_language_zh?228:233,ui_language_zh?0:3,ui_language_zh?12:8,UI_COL_SECONDARY,-1,UI_TR("RAD","弧度"));
        drawIndicator(d);
        if (mesh.busy) {
            UI_Chrome::titleStatus(d,identity,mesh.next.text,203);
            d->draw_text_centered(0,34,256,12,UI_COL_INK,-1,UI_TR("Building 25 x 25 surface","正在计算 25 x 25 曲面"));
            d->draw_progress_bar(34,53,188,9,100*mesh.row/Side);
            d->draw_text_centered(0,ui_language_zh?71:73,256,ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("ON / F6: cancel","ON / F6 取消"));
            keys(d,"","","","","",UI_TR("Cancel","取消"));
        } else if (demoMenu) {
            UI_Chrome::titleStatus(d,identity,UI_TR("Examples","曲面示例"),203);
            const datum::MenuSource src=makeDemoMenu();
            datum::StandardMenu::draw(d,src,demoChoice,-1);
            keys(d,"","","","",UI_TR("Open","打开"),UI_TR("Back","返回"));
        } else if (help) {
            const char *rows[]={UI_TR("Orbit: arrows   Zoom: +/-   BS: reset","方向键旋转，+/- 缩放，BS 重置"),
                UI_TR("4/6: turn 90 deg   2/8: low/high tilt","4/6 转 90 度，2/8 改俯仰"),
                UI_TR("F5: trace (LEFT/RIGHT x, UP/DOWN y)","F5 追踪：左右改 x，上下改 y"), UI_TR("F4: XY +/-1, 2, 4, 8, 16; Z auto","F4：XY ±1/2/4/8/16，Z 自动"),
                UI_TR("F1: edit   F2: demo   F3: mesh/shade","F1 编辑 F2 示例 F3 网格/阴影"),
                !editing && hasRecall() ? UI_TR("SHIFT+F2: recall your surface (RAD)","SHIFT+F2 召回曲面（弧度）") :
                                          UI_TR("Use * for x*y. Auto-pairs. RAD.","x*y 用星号，括号自动配对，弧度制"),
                UI_TR("F6: back   HOME Calc / APPS Hub","F6 返回 HOME 计算 APPS 应用"), UI_TR("PLOT: slice through the traced point","PLOT 查看经过追踪点的截面")};
            const char *cuts[]={UI_TR("F1 X-Z: fix y     F2 Y-Z: fix x","F1 X-Z 固定 y；F2 Y-Z 固定 x"),
                UI_TR("Left/right: trace    Up/down: move cut","左右追踪，上下移动截面"),
                UI_TR("F3/F4: first/last   BS: go to (0,0)","F3/F4 首末点，BS 回 (0,0)"),
                UI_TR("25 samples; Z scale matches surface","25 个样点；Z 刻度同曲面"),
                UI_TR("Down arrow at top = missing sample","向下箭头或 -- 表示缺采样"),
                UI_TR("F5 / ENTER: show this point in 3D","F5/ENTER 在三维图中定位"),
                UI_TR("F6: back   HOME Calc / APPS Hub","F6 返回 HOME 计算 APPS 应用"),
                UI_TR("VIEWS: view   SH+VIEWS: help","VIEWS 切视图，SH+VIEWS 帮助")};
            UI_Chrome::titleStatus(d,identity,section?UI_TR("Slice controls","截面操作"):UI_TR("Surface controls","曲面操作"),203);
            using HelpBands=UI_RowBands<UI_CONTENT_Y,UI_SOFTKEY_Y,8,12>;
            for (int i=0;i<8;++i) {
                const int y=HelpBands::at(i);
                if (i&1) d->draw_rect(6,y,244,12,-1,UI_COL_CARD);
                d->draw_text_clipped(7,HelpBands::glyph(i,ui_language_zh?12:8),242,
                                     ui_language_zh?12:8,UI_COL_TEXT,-1,section ? cuts[i] : rows[i]);
            }
            keys(d,"","","","","",UI_TR("Back","返回"),-1,shift);
        } else if (section) {
            const int fixed=alongY ? col : row;
            char value[32];
            calc_decimal::format(value,Mesh::axis(fixed,mesh.span),4);
            char context[40];snprintf(context,sizeof(context),alongY?"Y-Z x=%s":"X-Z y=%s",value);
            viewTitle(d,identity,context);
            d->draw_text_centered(4,ui_language_zh?14:16,248,ui_language_zh?12:8,UI_COL_MUTED,-1,rangeLabel());
            Section{mesh,fixed,alongY}.paint(d);
            drawTrace(d,false);
            keys(d,"X-Z","Y-Z",UI_TR("First","首点"),UI_TR("Last","末点"),UI_TR("Trace","追踪"),UI_TR("Back","返回"),alongY?1:0);
        } else if (editing) {
            UI_Chrome::titleStatus(d,identity,UI_TR("Edit surface","编辑曲面"),203);
            drawEdit(d);
        } else if (mesh.ready) {
            char context[48];snprintf(context,sizeof(context),"z=%s",mesh.shown.text);
            viewTitle(d,identity,context);
            renderMesh(d,mesh,view,wire);
            drawInfo(d);
            graphKeys(d);
        }
        if (message) UI_Chrome::descriptionBand(d,message);
        d->endFrame();
    }
};

static_assert(sizeof(App)<=6*1024, "3D heap budget");

} // namespace surface

// Both entry points drive the same keypad and physical LCD raster. App
// ownership is deliberately outside the loop; the viewer has no way to
// swap a transient history mesh into the retained desktop session.
static int driveSurface(UI_Display *display,surface::App *a) {
    key_hold::Hold hold;
    int result=-1;
    auto owner=[&](){return unsigned(a->editing)|unsigned(a->trace)*2u|unsigned(a->section)*4u|
        unsigned(a->demoMenu)*8u|unsigned(a->help)*16u|unsigned(a->mesh.busy)*32u;};
    while (result<0) {
        SystemUICheckSuspendPoint();
        if (UIForceRefresh) { UIForceRefresh=false; a->endOrbit(); a->redraw=true; hold.clear(); }
        uint32_t ev;
        while (result<0 && (ev=ll_vm_pop_key())!=~0U) {
            uint32_t k=ev&0xffffU;
            if (!(ev>>16)) {const unsigned before=hold.key;hold.release(k);if(before!=hold.key)a->endOrbit();continue;}
            SystemNotifyUserActivity();
            a->endOrbit();
            const unsigned before=owner();
            const bool arm=!a->shift&&(key_hold::arrow(k)||(a->editing&&k==KEY_BACKSPACE))&&!a->mesh.busy&&!a->help;
            result=a->key(k);
            hold.clear();
            if(arm&&before==owner())hold.arm(k);
        }
        if (result>=0) break;
        const bool active=hold.key!=key_hold::None;
        const unsigned repeat=hold.poll(false);
        if(active&&hold.key==key_hold::None)a->endOrbit();
        if(repeat!=key_hold::None){
            SystemNotifyUserActivity();
            const unsigned before=owner();
            result=a->key(repeat);
            if(before!=owner()){hold.clear();a->endOrbit();}
            else a->repeatOrbit(repeat);
        }
        if (a->mesh.busy) {
            uint32_t t0 = ll_get_time_ms();
            int batch = 0;
            do {
                a->advance();
                if(a->historyPreview&&!a->mesh.busy&&!a->mesh.ready)return SURFACE_NO_POINTS;
                batch++;
            } while (a->mesh.busy && batch < 5 &&
                     (uint32_t)(ll_get_time_ms() - t0) < 10U &&
                     !ll_vm_is_key_down(KEY_ON));
        }
        if (a->redraw || a->traceOnly || a->progressOnly || a->cameraOnly || a->traceSwitch || a->dirty) a->draw(display);
        if (SystemCheckAutoPowerOff()) {
            // Like Shift+ON, park immediately; preserve the staged job in
            // the snapshot for recovery, with no more sampling here.
            a->parkRequested=!a->historyPreview; result=SURFACE_SHUTDOWN; break;
        }
        vTaskDelay(a->mesh.busy ? 1 : pdMS_TO_TICKS(10));
    }
    return result;
}
static surface::App *parkedSurface=nullptr;

static bool captureParkedSurface(datum_session::Writer &w) {
    if (!parkedSurface) return false;
    datum_session::Plot3DState st{};
    if (!parkedSurface->captureToSession(st)) return false;
    return datum_session::encodePlot3D(w, st);
}

static bool applyRestoredSurface(datum_session::Reader &r, void *ctx) {
    auto *a = static_cast<surface::App *>(ctx);
    datum_session::Plot3DState st{};
    if (!datum_session::decodePlot3D(r, st)) return false;
    return a->restoreFromSession(st);
}

int RunSurfaceApp(UI_Display *display) {
    if (!display || !display->hasBuffer()) return SURFACE_HOME;
    datum_session::registerCapture(datum_session::kSlotPlot3D, captureParkedSurface);
    void *raw=parkedSurface?static_cast<void*>(parkedSurface):malloc(sizeof(surface::App));
    if (!raw) {
        UI_Modal::drawCard(display,UI_TR("3D Plot","三维绘图"),UI_TR("Out of memory","内存不足"),
                           UI_TR("Returning...","正在返回"));
        vTaskDelay(pdMS_TO_TICKS(900));
        return SURFACE_HOME;
    }
    const bool resume=parkedSurface!=nullptr;
    surface::App *a=resume?parkedSurface:new (raw) surface::App();
    parkedSurface=nullptr;a->parkRequested=false;
    if(!resume) {
        if (!datum_session::takePendingTag(datum_session::Tag::Plot3DState, applyRestoredSurface, a)) {
            a->init();
        } else if (datum_session::takeRestoredNotice()) {
            a->message=UI_TR("Session restored","已恢复上次工作现场");
        }
    } else { a->endOrbit(); a->redraw=true; }
    const int result=driveSurface(display,a);
    if(a->parkRequested){parkedSurface=a;return result;}
    a->~App();
    free(raw);
    return result;
}

int RunHistorySurface(UI_Display *display,const char *expr,bool calcDegrees) {
    if(!display||!display->hasBuffer()||!expr||strlen(expr)>=surface::ExprBytes)return SURFACE_INVALID;
    void *memory=malloc(sizeof(surface::App));if(!memory)return SURFACE_NO_MEMORY;
    auto *a=new(memory) surface::App();
    a->historyPreview=true;a->view.reset();a->wire=a->redraw=true;
    a->col=a->row=surface::Half;a->nextDemo=-1;
    int result=SURFACE_INVALID;
    if(a->mesh.start(expr,4)){
        const auto &compiled=a->mesh.next;
        // The regular 3D evaluator is radian-only. Non-trig polynomials
        // are angle-neutral, but never reinterpret a degree trig function.
        bool angular=false;
        for(int i=0;i<compiled.len;++i)
            angular|=compiled.ops[i]>=OP_SIN&&compiled.ops[i]<=OP_ATAN;
        if(compiled.dependencies(0,compiled.len)==3)
            result=calcDegrees&&angular?SURFACE_ANGLE:driveSurface(display,a);
    }
    a->~App();free(memory);
    return result;
}
