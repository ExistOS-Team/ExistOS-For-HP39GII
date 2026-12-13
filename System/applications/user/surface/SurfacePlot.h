#pragma once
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

    // Keep postfix order and reject non-finite intermediates exactly as RPN does.
    // A division also keeps the cached denominator for detecting an off-grid
    // zero between opposite signs. This is not a generic discontinuity check.
    int separate(int &left,int &right) const {
        const int op=ops[len-1];
        if (op<OP_ADD || op>OP_DIV) return 0;
        const int at=CalcAxisGrid::rightOperand(ops,len-1);
        if (!at) return 0;
        left=dependencies(0,at);
        right=dependencies(at,len-1);
        if (right==3 || (op==OP_DIV ? left==3 && right==0 : left==3 || (left|right)!=3))
            return 0;
        return at;
    }
};

struct Mesh {
    Program shown, next;
    int16_t heights[Samples];   // normalized [-1024,1024] or Hole
    float work[Samples];        // staging only, discarded on cancel
    double coord[Side], first[Side], second[Side];
    uint8_t tones[(Side-1)*(Side-1)]; // zero=hole, otherwise baked fill tone
    float low,high,nextLow,nextHigh;
    int span,nextSpan,row,cut,left,right;
    bool ready,busy;

    enum Result { Running, Complete, NoSurface };
    static double axis(int i,int radius) { return double((i-Half)*radius)/double(Half); }

    bool start(const char *text,int radius) {
        if (busy || radius<1 || radius>16 || !next.compile(text)) return false;
        nextSpan=radius;
        for (int i=0;i<Side;++i) coord[i]=axis(i,radius);
        nextLow=FLT_MAX; nextHigh=-FLT_MAX;
        cut=next.separate(left,right);
        if (!cut) left=next.dependencies(0,next.len);
        row=0;
        busy=true;
        return true;
    }

    void cancel() { busy=false; }

    void cache(double *out,int axis,int begin,int n) const {
        const int count=axis ? Side : 1;
        for (int i=0;i<count;++i) {
            const double t=axis ? coord[i] : 0;
            if (!calcEvalRpnXY(next.ops+begin,next.args+begin,next.constants,n,t,t,out+i))
                out[i]=NAN;
        }
    }

    static inline int offset(int axis,int x,int y) {
        return axis==1 ? x : axis==2 ? y : 0;
    }

    bool drawable(int i,uint32_t badX,uint32_t badY) const {
        const int x=i%Side,y=i/Side;
        return x && y && !((badX>>(x-1))&1) && !((badY>>(y-1))&1) &&
               std::isfinite(work[i]) && std::isfinite(work[i-1]) &&
               std::isfinite(work[i-Side]) && std::isfinite(work[i-Side-1]);
    }

    CALC_PLOT_ARM_O2 Result advance() {
        if (!busy) return ready ? Complete : NoSurface;
        if (!row) {
            if (left!=3) cache(first,left,0,cut ? cut : next.len);
            if (cut) cache(second,right,cut,next.len-1-cut);
        }
        const double y=coord[row];
        const int op=next.ops[next.len-1];
        for (int i=0;i<Side;++i) {
            double z;
            if (cut && left!=3) {
                const double a=first[offset(left,i,row)], b=second[offset(right,i,row)];
                z=op==OP_ADD ? a+b : op==OP_SUB ? a-b : op==OP_MUL ? a*b :
                  b==0 ? NAN : a/b;
            } else if (left!=3) z=first[offset(left,i,row)];
            else if (!next.point(coord[i],y,z)) z=NAN;
            float &v=work[row*Side+i];
            if (!std::isfinite(z) || fabs(z)>FLT_MAX) { v=NAN; continue; }
            v=float(z);
            if (v==0 && z!=0) { v=NAN; continue; }
            if (v<nextLow) nextLow=v;
            if (v>nextHigh) nextHigh=v;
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
        for (int j=1;j<Side && !face;++j)
            for (int k=1;k<Side && !face;++k)
                face=drawable(j*Side+k,badX,badY);
        if (!face) return NoSurface;
        low=nextLow; high=nextHigh; span=nextSpan;
        const double scale=high>low ? 2048.0/(double(high)-low) : 0;
        for (int i=0;i<Samples;++i) {
            if (!std::isfinite(work[i])) heights[i]=Hole;
            else heights[i]=scale ? int((double(work[i])-low)*scale+0.5)-1024 : 0;
        }
        for (int j=1;j<Side;++j)
            for (int k=1;k<Side;++k) {
                const int i=j*Side+k;
                tones[(j-1)*(Side-1)+k-1]=drawable(i,badX,badY) ?
                    6+(heights[i]+heights[i-1]+heights[i-Side]+heights[i-Side-1]+4096)/1024 : 0;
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

// Parallel projection of a height field: visit cells far-to-near in
// both axes. No depth buffer. Never close a face across a missing vertex.
template<class Paint>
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
        for (int k=0;k<Side;++k) {
            const int i=p.di==1 ? k : side-k;
            const int z=m.heights[heightBase+i];
            if (z!=Hole) nearRow[k]=p.point(i,j,z);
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

} // namespace surface
