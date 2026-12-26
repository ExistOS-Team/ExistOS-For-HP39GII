#pragma once
#include "../calc/CalcFloatOrder.h"
#include "../calc/CalcPlotRpn.h"
#include <float.h>

// Independent, bounded z=f(x,y) sampler. No Giac context or worker needed.
// All angles in expressions are radians. An in-flight edit never modifies
// the currently displayed surface, even when it has no drawable cells.
namespace surface {

enum { Side=25, Half=Side/2, Samples=Side*Side, ExprBytes=96, Hole=-32768 };

struct Program {
    uint8_t ops[72], args[72];
    double constants[16];
    int len;
    char text[ExprBytes];

    bool compile(const char *expr) {
        if (!expr || !*expr || strlen(expr)>=sizeof(text)) return false;
        RpnCompiler c{};
        c.out_op=ops; c.out_arg=args; c.out_consts=constants;
        c.max_ops=sizeof(ops); c.max_consts=sizeof(constants)/sizeof(constants[0]);
        c.p=expr; c.allow_y=true;
        if (!c.parseAll(10)) return false;
        len=c.len;
        strcpy(text,expr);
        return true;
    }

    bool point(double x,double y,double &z) const {
        return calcEvalRpnXY(ops,args,constants,len,x,y,&z);
    }

    int dependencies(int first,int last) const {
        return CalcAxisGrid::dependencies(ops+first,last-first);
    }

    bool literal(int lo,int hi) const {
        return hi>lo && ops[lo]==OP_CONST &&
               (hi==lo+1 || (hi==lo+2 && ops[lo+1]==OP_NEG));
    }

    // Signed scalar literals or a keypad power of ten. Do not turn a
    // general axis-free program into a proof of continuity.
    bool literalOffset(int lo,int hi) const {
        if (literal(lo,hi)) return true;
        if (hi>lo && ops[hi-1]==OP_NEG) --hi;
        if (hi<lo+2 || ops[lo]!=OP_CONST || constants[args[lo]]!=10) return false;
        if (hi==lo+2) return ops[lo+1]==OP_SQUARE || ops[lo+1]==OP_CUBE;
        if (ops[hi-1]!=OP_POW || !literal(lo+1,hi-1)) return false;
        const double k=constants[args[lo+1]];
        return k>=0 && k<=38 && k==int(k);
    }

    bool variable(int i) const { return ops[i]==OP_VAR_X || ops[i]==OP_VAR_Y; }

    // The only extra discontinuity certificate is C +/- N/(v +/- d)
    // or the reversed orders. v is x/y; d a signed literal; N a nonzero
    // literal or a bare variable. A strict denominator sign reversal
    // between adjacent samples proves an off-grid zero for this affine
    // denominator. Never use a slope threshold or infer other branches.
    bool offsetPole(int lo,int split,int hi) const {
        if (!literalOffset(lo ? 0 : hi,lo ? lo : len-1)) return false;
        if (!(split==lo+1 && variable(lo)) &&
            !(literal(lo,split) && constants[args[lo]]!=0)) return false;
        const int op=hi-2;
        if (op<split+2 || (ops[op]!=OP_ADD && ops[op]!=OP_SUB)) return false;
        return (variable(split) && literal(split+1,op)) ||
               (variable(op-1) && literal(split,op-1));
    }

    // Keep postfix order and reject non-finite intermediates exactly as RPN does.
    // A division also keeps the cached denominator for detecting an off-grid
    // zero between opposite signs. This is not a generic discontinuity check.
    int separate(int &left,int &right,int begin,int end) const {
        const int op=ops[end-1];
        if (op<OP_ADD || op>OP_DIV) return 0;
        const int split=CalcAxisGrid::rightOperand(ops+begin,end-1-begin);
        if (!split) return 0;
        const int at=begin+split;
        left=dependencies(begin,at);
        right=dependencies(at,end-1);
        if (right==3 || (op==OP_DIV ? left==3 && right==0 : left==3 || (left|right)!=3))
            return 0;
        return at;
    }
};

struct Mesh {
    Program shown, next;
    int16_t heights[Samples];   // normalized [-1024,1024] or Hole
    float work[Samples];        // absolute or rebased staging only, discarded on cancel
    // Row-zero scratch: a mixed numerator needs the coordinates for
    // every point, so leave them in first and cache the divisor in second.
    // Otherwise second supplies coordinates for first, then each element
    // can be overwritten by its own right-operand value.
    double first[Side], second[Side];
    uint8_t tones[(Side-1)*(Side-1)]; // zero=hole, otherwise baked fill tone
    // Committed values and encoding outlive any failed resample.
    double low,high;
    bool localZ,scaled;
    enum Staging : uint8_t { Probe, Local, Absolute } staging;
    float nextLow,nextHigh;
    double origin,tolerance,localLow,localHigh;
    int span,nextSpan,row,cut,left,right;
    bool ready,busy;
    uint8_t begin,end;
    double bias;

    enum Result { Running, Complete, NoSurface };
    static double axis(int i,int radius) { return double((i-Half)*radius)/double(Half); }

    bool start(const char *text,int radius) {
        if (busy || radius<1 || radius>16 || !next.compile(text)) return false;
        nextSpan=radius;
        nextLow=FLT_MAX; nextHigh=-FLT_MAX;
        staging=Probe;
        begin=0; end=next.len;
        cut=next.separate(left,right,begin,end);
        if (!cut) {
            left=next.dependencies(0,next.len);
            const int op=next.ops[next.len-1];
            // One outer constant +/- wrapper can otherwise turn the
            // 50 cached evaluations in sin(x)*cos(y) into 625. Cache
            // only complete independent subtrees. Never reassociate a
            // sum. Only a directly certified quotient inherits the gap.
            if (left && (op==OP_ADD || op==OP_SUB)) {
                const int pos=CalcAxisGrid::rightOperand(next.ops,next.len-1);
                const int lo=!next.dependencies(0,pos) ? pos : 0;
                const int hi=lo ? next.len-1 : !next.dependencies(pos,next.len-1) ? pos : 0;
                if (hi>lo) {
                    int a,b;
                    const int split=next.separate(a,b,lo,hi);
                    if (split && (next.ops[hi-1]!=OP_DIV || next.offsetPole(lo,split,hi))) {
                        cut=split;
                        left=a; right=b; begin=lo; end=hi;
                    }
                }
            }
        }
        double *coord=left==3 ? first : second;
        for (int i=0;i<Side;++i) coord[i]=axis(i,radius);
        row=0;
        busy=true;
        return true;
    }

    void cancel() { busy=false; }

    void cache(double *out,int axis,int begin,int n) const {
        const int count=axis ? Side : 1;
        const double *coord=left==3 ? first : second;
        for (int i=0;i<count;++i) {
            const double t=axis ? coord[i] : 0;
            if (!calcEvalRpnXY(next.ops+begin,next.args+begin,next.constants,n,t,t,out+i))
                out[i]=NAN;
        }
    }

    static inline int offset(int axis,int x,int y) {
        return axis==1 ? x : axis==2 ? y : 0;
    }

    static inline bool finiteHeight(float h) {
        return (calcFloatBits(h) & 0x7f800000U) != 0x7f800000U;
    }

    // A small ripple on a large offset may round to a *constant* float
    // before auto-ranging. Probe the first two distinct valid doubles.
    // Wide fields stay on the old path. Tight fields keep local offsets,
    // not a second grid, and don't repeat a single RPN evaluation.
    float stageHeight(int at,double z,float raw) {
        // Absolute binary32 also has few steps below its normal range.
        // Allow an origin-zero scaled frame for those fields, even when
        // they span zero and aren't narrow relative to any one sample.
        constexpr double tiny=0x1p-110;
        if (staging==Probe) {
            if (nextLow>nextHigh) { origin=z; return raw; }
            if (z==origin) return raw;
            tolerance=fabs(origin)/256;
            if (fabs(z-origin)>tolerance && (fabs(origin)>tiny || fabs(z)>tiny)) {
                staging=Absolute;
                return raw;
            }
            // Every preceding finite sample was exactly origin.
            for (int k=0;k<at;++k) if (finiteHeight(work[k])) work[k]=0;
            localLow=localHigh=origin;
            // Accepted nonzero magnitudes are >= 2^-150. For a tiny
            // origin, scaling by 2^96 keeps even a one-ulp difference
            // normal in float. The tolerance bounds the scaled maximum.
            scaled=fabs(origin)<0x1p-64;
            staging=Local;
        }
        const double dz=z-origin;
        if (fabs(dz)<=tolerance) return float(scaled ? dz*0x1p96 : dz);
        if (fabs(origin)<=tiny && fabs(z)<=tiny) {
            // All earlier offsets were already scaled by 2^96. Switch
            // once to scaled absolute values so a real zero stays zero.
            const double base=origin*0x1p96;
            for (int k=0;k<at;++k) if (finiteHeight(work[k])) work[k]=float(base+work[k]);
            origin=0; tolerance=tiny;
            return float(z*0x1p96);
        }

        // A later outlier can be anywhere in [-FLT_MAX,FLT_MAX]. Convert
        // the tight prefix back once; never cast a giant difference.
        const double undo=scaled ? 0x1p-96 : 1;
        nextLow=FLT_MAX; nextHigh=-FLT_MAX;
        for (int k=0;k<at;++k) if (finiteHeight(work[k])) {
            const double v=origin+double(work[k])*undo;
            float a=work[k]=v>FLT_MAX ? FLT_MAX : v<-FLT_MAX ? -FLT_MAX : float(v);
            if (a<nextLow) nextLow=a;
            if (a>nextHigh) nextHigh=a;
        }
        staging=Absolute;
        return raw;
    }

    CALC_PLOT_ARM_O2 Result advance() {
        if (!busy) return ready ? Complete : NoSurface;
        if (!row) {
            if (left!=3) cache(first,left,begin,cut ? cut-begin : next.len);
            if (cut) cache(second,right,cut,end-1-cut);
            if (begin) cache(&bias,0,0,begin);
            else if (end!=next.len) cache(&bias,0,end,next.len-1-end);
        }
        const double y=left==3 ? first[row] : 0;
        const int op=next.ops[end-1];
        // The RPN cache already knows if an axis is irrelevant. Reuse the
        // converted heights along that axis as well, including exact holes.
        // Keep the same per-row scheduling and cancellation boundaries.
        const int axes=left | (cut ? right : 0);
        const int cols=(axes&1) ? Side : 1;
        if (!(axes&2) && row)
            memcpy(work+row*Side,work,Side*sizeof(*work));
        else for (int i=0;i<cols;++i) {
            double z;
            if (cut && left!=3) {
                const double a=first[offset(left,i,row)], b=second[offset(right,i,row)];
                z=op==OP_ADD ? a+b : op==OP_SUB ? a-b : op==OP_MUL ? a*b :
                  b==0 ? NAN : a/b;
                if (end!=next.len) {
                    const bool add=next.ops[next.len-1]==OP_ADD;
                    z=begin ? (add ? bias+z : bias-z) : (add ? z+bias : z-bias);
                }
            } else if (left!=3) z=first[offset(left,i,row)];
            else if (!next.point(first[i],y,z)) z=NAN;
            float &v=work[row*Side+i];
            if (!std::isfinite(z) || fabs(z)>FLT_MAX) { v=NAN; continue; }
            v=float(z);
            if (v==0 && z!=0) { v=NAN; continue; }
            if (staging!=Absolute) {
                v=stageHeight(row*Side+i,z,v);
                if (staging==Local) {
                    // Report the exact sampled endpoints, not the rounded
                    // float offsets. In particular zero must stay zero.
                    if (z<localLow) localLow=z;
                    if (z>localHigh) localHigh=z;
                    continue;
                }
            }
            if (v<nextLow) nextLow=v;
            if (v>nextHigh) nextHigh=v;
        }
        if (cols==1 && (!row || (axes&2))) {
            float *dst=work+row*Side;
            for (int i=1;i<Side;++i) dst[i]=dst[0];
        }
        if (++row<Side) return Running;
        busy=false;
        uint32_t badX=0,badY=0;
        if (cut && op==OP_DIV && right) {
            uint32_t &bad=right==1 ? badX : badY;
            for (int i=1;i<Side;++i) {
                const double a=second[i-1],b=second[i];
                if ((a<0 && b>0) || (a>0 && b<0)) bad|=1U<<(i-1);
            }
        }
        // Do not replace the displayed mesh with isolated vertices or edges.
        bool face=false;
        for (int j=1;j<Side && !face;++j) {
            if (badY & (1U<<(j-1))) continue;
            for (int k=1;k<Side && !face;++k) {
                const int i=j*Side+k;
                face=!(badX & (1U<<(k-1))) && finiteHeight(work[i]) &&
                    finiteHeight(work[i-1]) && finiteHeight(work[i-Side]) &&
                    finiteHeight(work[i-Side-1]);
            }
        }
        if (!face) return NoSurface;
        span=nextSpan;
        localZ=staging==Local;
        if (localZ) {
            low=localLow; high=localHigh;
            const double gain=scaled ? 0x1p96 : 1;
            nextLow=float((low-origin)*gain);
            nextHigh=float((high-origin)*gain);
        } else {
            low=nextLow; high=nextHigh;
        }
        const double scale=nextHigh>nextLow ? 2048.0/(double(nextHigh)-nextLow) : 0;
        const int rows=(axes&2) ? Side : 1;
        for (int j=0;j<rows;++j) {
            const int start=j*Side;
            for (int i=start;i<start+cols;++i) {
                if (!finiteHeight(work[i])) heights[i]=Hole;
                else heights[i]=scale ? int((double(work[i])-nextLow)*scale+0.5)-1024 : 0;
            }
            if (cols==1)
                for (int i=1;i<Side;++i) heights[start+i]=heights[start];
        }
        if (rows==1)
            for (int j=1;j<Side;++j) memcpy(heights+j*Side,heights,Side*sizeof(*heights));
        // Quantization preserves the finite/hole classification. Use the
        // committed integer grid to bake tones rather than revisiting floats.
        for (int j=1;j<Side;++j) {
            const bool solidRow=!(badY & (1U<<(j-1)));
            const int hbase=j*Side, tbase=(j-1)*(Side-1);
            for (int k=1;k<Side;++k) {
                const int i=hbase+k;
                const int a=heights[i], b=heights[i-1], c=heights[i-Side], d=heights[i-Side-1];
                tones[tbase+k-1]=solidRow && !(badX & (1U<<(k-1))) &&
                    a!=Hole && b!=Hole && c!=Hole && d!=Hole ?
                    6+(a+b+c+d+4096)/1024 : 0;
            }
        }
        shown=next;
        ready=true;
        return Complete;
    }
};

struct Point { int16_t x,y; };

inline int sine(int angle) {
    // Q8 at 15-degree intervals. Only nonnegative camera indices enter here.
    static const int16_t table[24]={0,66,128,181,222,247,256,247,222,181,128,66,
                                   0,-66,-128,-181,-222,-247,-256,-247,-222,-181,-128,-66};
    return table[angle%24];
}

struct Camera {
    int azimuth, elevation, zoom;
    void reset() { azimuth=2; elevation=2; zoom=4; }
    void move(int dx,int dy,int dz) {
        azimuth=(azimuth+dx+24)%24;
        elevation+=dy;
        if (elevation<1) elevation=1;
        if (elevation>5) elevation=5;
        zoom+=dz;
        if (zoom<2) zoom=2;
        if (zoom>8) zoom=8;
    }
};

struct Projection {
    int sn,cs,up,forward,zoom,di,dj;
    explicit Projection(const Camera &c) : sn(sine(c.azimuth)), cs(sine(c.azimuth+6)),
        up(sine(c.elevation+6)), forward(sine(c.elevation)), zoom(c.zoom),
        di(sn>0 ? -1 : 1), dj(cs>0 ? -1 : 1) {}

    CALC_PLOT_OPT_O2 Point point(int i,int j,int h) const {
        // X/Y use unequal screen scales to fit the wide 256x127 display.
        // Bounded Q8 products and division by powers of two only.
        const int x=i-Half, y=j-Half;
        int a=(x*cs-y*sn)*6*zoom;
        int b=((x*sn+y*cs)*forward*2+h*up*6)*zoom;
        return {int16_t(128+a/1024),int16_t(57-b/262144)};
    }
};

// Walk in unrounded screen numerators so signed division still truncates
// exactly as Projection::point, including when an axis crosses zero.
struct ProjectionScan {
    int x, y;
    const int dx, dy, zh;
    ProjectionScan(const Projection &p,int i,int j,int step)
        : x(((i-Half)*p.cs-(j-Half)*p.sn)*6*p.zoom),
          y(((i-Half)*p.sn+(j-Half)*p.cs)*p.forward*2*p.zoom),
          dx(step*p.cs*6*p.zoom), dy(step*p.sn*p.forward*2*p.zoom),
          zh(p.up*6*p.zoom) {}
    Point point(int h) const {
        const int vx=x, vy=y+h*zh;
        return {int16_t(128+((vx+((vx>>31)&1023))>>10)),
                int16_t(57-((vy+((vy>>31)&262143))>>18))};
    }
    void next() { x+=dx; y+=dy; }
};

// Parallel projection of a height field: visit cells far-to-near in
// both axes. No depth buffer. Never close a face across a missing vertex.
template<class Paint>
#ifdef __arm__
// Keep the complete hot painter under the existing VROM profile's
// renderMesh symbol rather than outlining a clone into the cold tail.
__attribute__((always_inline))
#endif
inline CALC_PLOT_OPT_O2 int paintMesh(const Mesh &m,const Camera &camera,Paint &paint) {
    if (!m.ready) return 0;
    Projection p(camera);
    Point rows[2][Side];
    int faces=0;
    const int side=Side-1, stepY=p.dj*side;
    for (int r=0;r<Side;++r) {
        const int j=p.dj==1 ? r : side-r;
        const int faceY=p.dj==1 ? j-1 : j;
        const int heightBase=j*Side;
        Point *nearRow=rows[r&1], *farRow=rows[1-(r&1)];
        ProjectionScan scan(p,p.di==1 ? 0 : side,j,p.di);
        for (int k=0;k<Side;++k,scan.next()) {
            const int i=p.di==1 ? k : side-k;
            const int z=m.heights[heightBase+i];
            if (z!=Hole) nearRow[k]=scan.point(z);
            if (!k || !r) continue;
            const int faceX=p.di==1 ? i-1 : i;
            const int faceIdx=faceY*side+faceX;
            const int tone=m.tones[faceIdx];
            if (!tone) continue;
            paint.face(farRow[k-1],farRow[k],nearRow[k],nearRow[k-1],tone,
                       k==side || !m.tones[faceIdx+p.di],
                       r==side || !m.tones[faceIdx+stepY]);
            ++faces;
        }
    }
    return faces;
}

// Preview is a transient camera view only. Never sample or rewrite the
// committed 25 x 25 data, which also backs Trace and Sections. Missing
// faces include certified off-grid poles even if every vertex is finite.
inline CALC_PLOT_OPT_O2 bool previewSuitable(const Mesh &m) {
    if (!m.ready || m.busy) return false;
    for (uint8_t tone : m.tones) if (!tone) return false;
    // Refuse visibly aliased plots: omitted samples may disagree with
    // their linear midpoints by at most 1/8 of normalized full scale.
    for (int d=0;d<2;++d) {
        const int axis=d ? Side : 1;
        const int stride=axis==1 ? Side : 1;
        for (int i=0; i<Side; ++i) {
            const int16_t *h=m.heights+i*stride;
            for (int k=1; k<Side; k+=2) {
                const int at=k*axis;
                const int bend=2*h[at]-h[at-axis]-h[at+axis];
                if (unsigned(bend+512)>1024U) return false;
            }
        }
    }
    return true;
}

// Called only after previewSuitable. No cracks from mixed strides: either
// the complete mesh qualifies, or the original painter handles it in full.
template<class Paint>
inline CALC_PLOT_OPT_O2 void paintPreview(const Mesh &m,const Camera &c,Paint &paint) {
    static_assert(Side==25 && Half==12, "orbit preview requires 12 x 12 complete tiles");
    const Projection p(c);
    Point rows[2][Half+1];
    const int n=Side-1;
    for (int r=0; r<=Half; ++r) {
        const int j=p.dj>0 ? r*2 : n-r*2;
        Point *near=rows[r&1], *far=rows[1-(r&1)];
        const int y=p.dj>0 ? j-2 : j;
        ProjectionScan scan(p,p.di>0 ? 0 : n,j,p.di*2);
        for (int k=0; k<=Half; ++k,scan.next()) {
            const int i=p.di>0 ? k*2 : n-k*2;
            near[k]=scan.point(m.heights[j*Side+i]);
            if (!k || !r) continue;
            const int x=p.di>0 ? i-2 : i;
            const uint8_t *t=m.tones+y*n+x;
            const int tone=(t[0]+t[1]+t[n]+t[n+1]+2)/4;
            paint.face(far[k-1],far[k],near[k],near[k-1],tone,k==Half,r==Half);
        }
    }
}

} // namespace surface
