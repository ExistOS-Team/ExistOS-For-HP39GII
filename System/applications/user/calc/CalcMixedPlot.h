#pragma once
#include "CalcEngine.h"
#include "GraphForm.h"
#include "CalcPlotRpn.h"
#include "CalcCurveIntersect.h"
#include "CalcDataOverlay.h"
#include "../workbench/PlotTrace.h"
#include "../workbench/Measures.h"
#include "../workbench/ComplexMath.h"
#include <stdint.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include <new>

// Optional extra layers share the main viewport. RPN caches are synchronous;
// the optional slow CAS picture is supplied by the independently scheduled
// worker. The existing four native slots and their contexts stay untouched.
namespace calc_data {struct ModelSnapshot;}
namespace calc_mixed {
enum class Kind:uint8_t { Param, Polar, Field, Explicit, Region, Implicit };
enum class Status:uint8_t { None, Ready, Formula, Range, Domain, Budget, Stopped, Memory, Pending, Unsupported };
constexpr unsigned count=0, maxCount=16;
constexpr unsigned tapeBytes=2048;

struct Draft {
    char raw[2][192]{};
    char bound[2][24]{};
    void preset(Kind k,bool deg) {
        strcpy(raw[0],k==Kind::Param?"cos(t)":k==Kind::Polar?"1-cos(t)":k==Kind::Explicit?"x":(k==Kind::Region||k==Kind::Implicit)?"x^2+y^2-1":"-y");
        strcpy(raw[1],k==Kind::Param?"sin(t)":k==Kind::Field?"x":"");
        strcpy(bound[0],"0");strcpy(bound[1],deg?"360":"6.283185307179586");
    }
};
// Accepted source text is variable-length. A default/unsaved object refers
// to ROM literals, and one shared full Draft is used while editing.
struct Stored {
    const char *raw[2]={"",""};char bound[2][24]{};
    char *owned=nullptr;unsigned bytes=0;
    Stored()=default;
    Stored(const Stored &)=delete;Stored &operator=(const Stored &)=delete;
    ~Stored(){free(owned);}
    void preset(Kind k,bool deg){
      raw[0]=k==Kind::Param?"cos(t)":k==Kind::Polar?"1-cos(t)":k==Kind::Explicit?"x":(k==Kind::Region||k==Kind::Implicit)?"x^2+y^2-1":"-y";
      raw[1]=k==Kind::Param?"sin(t)":k==Kind::Field?"x":"";
      strcpy(bound[0],"0");strcpy(bound[1],deg?"360":"6.283185307179586");
    }
    void load(Draft &d)const{
      strcpy(d.raw[0],raw[0]);strcpy(d.raw[1],raw[1]);memcpy(d.bound,bound,sizeof(bound));
    }
    bool set(const Draft &d,unsigned limit){
      const unsigned a=unsigned(strlen(d.raw[0])+1),b=unsigned(strlen(d.raw[1])+1);
      if(!strcmp(d.raw[0],raw[0])&&!strcmp(d.raw[1],raw[1])){memcpy(bound,d.bound,sizeof(bound));return true;}
      if(a+b>limit)return false;
      char *v=static_cast<char*>(malloc(a+b));if(!v)return false;
      memcpy(v,d.raw[0],a);memcpy(v+a,d.raw[1],b);
      free(owned);owned=v;bytes=a+b;raw[0]=v;raw[1]=v+a;memcpy(bound,d.bound,sizeof(bound));return true;
    }
};
struct Program {
    uint8_t op[48]{},arg[48]{};
    double constant[10]{};
    unsigned n=0;
    static bool letter(char a) {return (a>='a'&&a<='z')||(a>='A'&&a<='Z')||a=='_';}
    bool compile(const char *src,bool field) {
        n=0;
        if (!src || !*src || strlen(src)>=192) return false;
        char text[192];strcpy(text,src);
        if (!field) for(char *p=text;*p;) {
            if(!letter(*p)){++p;continue;}
            char *start=p++;
            while(letter(*p)||(*p>='0'&&*p<='9')) ++p;
            if(p==start+1&&(*start=='t'||*start=='T')) *start='x';
        }
        RpnCompiler r{};
        r.p=text;r.out_op=op;r.out_arg=arg;r.out_consts=constant;
        r.max_ops=48;r.max_consts=10;r.allow_y=field;
        if(!r.parseAll(14)) return false;
        // Continuous paths use the same restrictions as standalone Paths.
        // A field, by contrast, samples independent directions at each point.
        if(!field) for(int i=0;i<r.len;++i)
            if(op[i]==OP_FLOOR||op[i]==OP_CEIL||op[i]==OP_SIGN) return false;
        n=unsigned(r.len);return n!=0;
    }
    bool value(double x,double y,bool deg,double &out) const {
        return n&&evalRpnProgram(op,arg,constant,int(n),x,y,deg,&out)&&isfinite(out);
    }
};
struct View {
    double xmin,xmax,ymin,ymax;
    unsigned w,h;
    bool good() const {
        const double dx=xmax-xmin,dy=ymax-ymin;
        return w>=2&&w<=256&&h>=2&&h<=127&&dx>0&&dy>0&&isfinite(dx)&&isfinite(dy)&&
            isfinite((w-1)/dx)&&isfinite((h-1)/dy)&&isfinite(xmin)&&isfinite(ymin);
    }
    double sx() const {return (w-1)/(xmax-xmin);}
    double sy() const {return (h-1)/(ymax-ymin);}
    double cx() const {return xmin+(xmax-xmin)*.5;}
    double cy() const {return ymin+(ymax-ymin)*.5;}
    bool same(const View &v) const {return xmin==v.xmin&&xmax==v.xmax&&ymin==v.ymin&&ymax==v.ymax&&w==v.w&&h==v.h;}
    track::Point at(double px,double py) const {
        return {cx()+(px-(w-1)*.5)/sx(),cy()+((h-1)*.5-py)/sy()};
    }
    track::Point centered(track::Point p) const {return {(p.x-cx())*sx(),(p.y-cy())*sy()};}
};

// Screen directions represent the transform of (u,v) into displayed x,y
// coordinates. Normalize to fixed arrows (direction, not physical magnitude).
// Scale twice before hypot to avoid overflow on otherwise finite vectors.
enum class ArrowKind:uint8_t { Missing, Zero, Direction };
struct Arrow {ArrowKind kind;track::Segment lines[3];};
inline Arrow arrowScaled(const View &v,double px,double py,double u,double w,double xr,double yr) {
    Arrow out{};
    if(!isfinite(u)||!isfinite(w)) return out;
    const auto dot=[&](double x,double y){return track::Segment{track::pixel(x,v.w-1),track::pixel(y,v.h-1),track::pixel(x,v.w-1),track::pixel(y,v.h-1)};};
    const double mag=fmax(fabs(u),fabs(w));
    if(mag==0.) {out.kind=ArrowKind::Zero;out.lines[0]=dot(px,py);return out;}
    double dx=(u/mag)*xr,dy=(-w/mag)*yr;
    const double q=fmax(fabs(dx),fabs(dy));
    if(!(q>0&&isfinite(q)))return out;
    dx/=q;dy/=q;const double len=sqrt(dx*dx+dy*dy);
    dx/=len;dy/=len;
    const double ax=px-5*dx,ay=py-5*dy,bx=px+5*dx,by=py+5*dy;
    const auto line=[&](double x,double y,double z,double t){return track::Segment{track::pixel(x,v.w-1),track::pixel(y,v.h-1),track::pixel(z,v.w-1),track::pixel(t,v.h-1)};};
    out.kind=ArrowKind::Direction;
    out.lines[0]=line(ax,ay,bx,by);
    out.lines[1]=line(bx,by,bx-3*dx-2*dy,by-3*dy+2*dx);
    out.lines[2]=line(bx,by,bx-3*dx+2*dy,by-3*dy-2*dx);
    return out;
}
inline Arrow arrow(const View &v,double px,double py,double u,double w) {
    if(!v.good())return {};
    const double xs=v.sx(),ys=v.sy(),scale=fmax(xs,ys);
    return arrowScaled(v,px,py,u,w,xs/scale,ys/scale);
}

// Parametric fallback stages one actual coordinate series. The second
// request must match the same scene ticket before the pair is accepted.
struct OverflowStage {
    CalcOverflowTicket ticket{};
    track::Span domain{};
    uint64_t segmentValid=0;
    uint16_t count=0;
    bool partial=false,draft=false;
    float first[64]{};
};
// Cached slow-worker result. A single optional per-object lease holds only
// actual samples or a compact raster; no full CalcPlotData or Giac object.
struct OverflowPicture {
    View view{};
    uint32_t context=0;
    uint64_t segmentValid=0;
    track::Span domain{};
    uint16_t count=0, bytes=0;
    bool deg=false,implicit=false,packed=false,partial=false,param=false,polar=false;
    unsigned size() const {return sizeof(*this)+bytes;}
    uint8_t *payload(){return reinterpret_cast<uint8_t*>(this+1);}
    const uint8_t *payload() const{return reinterpret_cast<const uint8_t*>(this+1);}
    bool matches(const View &v,bool degrees,uint32_t c) const {
        // Explicit endpoint samples don't depend on y-range, but the
        // segmentValid midpoint tolerance does. Reject the entire picture
        // when any view bound or raster geometry changes.
        return context==c&&deg==degrees&&view.same(v);
    }
    static unsigned rasterRuns(const uint8_t *bits) {
        unsigned runs=0;
        for(unsigned y=0;y<CALC_PLOT_IMPL_H;++y){bool on=false;
            for(unsigned x=0;x<CALC_PLOT_IMPL_W;++x){
                bool bit=calcPlotImplTestBit(bits,x,y);
                if(bit&&!on)++runs;
                on=bit;
            }
        }
        return runs;
    }
    static unsigned payloadBytes(const CalcOverflowResult &r) {
        if(r.kind==CalcOverflowKind::Explicit)return unsigned(r.count)*sizeof(float);
        const unsigned b=rasterRuns(r.bits)*3;
        return b<CALC_PLOT_IMPL_BYTES?b:CALC_PLOT_IMPL_BYTES;
    }
    static OverflowPicture *make(const CalcOverflowResult &r,const View &v,unsigned limit) {
        const bool implicit=r.kind==CalcOverflowKind::Implicit;
        if(!implicit&&(r.count<2||r.count>CALC_PLOT_MAX_SAMPLES))return nullptr;
        const unsigned bytes=payloadBytes(r);
        if(!bytes||sizeof(OverflowPicture)+bytes>limit)return nullptr;
        void *mem=malloc(sizeof(OverflowPicture)+bytes);
        if(!mem)return nullptr;
        auto *p=new(mem) OverflowPicture{};
        p->view=v;p->context=r.ticket.context;p->deg=r.ticket.degrees;p->implicit=implicit;
        p->partial=r.partial;p->count=r.count;p->bytes=uint16_t(bytes);p->segmentValid=implicit?0:r.segmentValid;
        p->packed=implicit&&bytes<CALC_PLOT_IMPL_BYTES;
        if(!implicit)memcpy(p->payload(),r.y,bytes);
        else if(!p->packed)memcpy(p->payload(),r.bits,bytes);
        else {
            unsigned pos=0;
            for(unsigned y=0;y<CALC_PLOT_IMPL_H;++y){
                int start=-1;
                for(unsigned x=0;x<=CALC_PLOT_IMPL_W;++x){
                    const bool bit=x<CALC_PLOT_IMPL_W&&calcPlotImplTestBit(r.bits,x,y);
                    if(bit&&start<0)start=int(x);
                    if(!bit&&start>=0){auto *b=p->payload()+pos;b[0]=uint8_t(y);b[1]=uint8_t(start);b[2]=uint8_t(x-1);pos+=3;start=-1;}
                }
            }
        }
        return p;
    }
    static OverflowPicture *makePath(const CalcOverflowResult &r,const View &v,track::Span domain,
                                     const OverflowStage *stage,bool polar,unsigned limit) {
        if(r.kind!=CalcOverflowKind::Explicit||r.count<2||r.count>64||!domain.good()||
           (!polar&&(!stage||stage->count!=r.count)))return nullptr;
        const unsigned bytes=unsigned(r.count)*sizeof(float)*(polar?1:2);
        if(sizeof(OverflowPicture)+bytes>limit)return nullptr;
        auto *mem=malloc(sizeof(OverflowPicture)+bytes);if(!mem)return nullptr;
        auto *p=new(mem) OverflowPicture{};
        p->view=v;p->context=r.ticket.context;p->deg=r.ticket.degrees;p->domain=domain;
        p->count=r.count;p->bytes=uint16_t(bytes);p->polar=polar;p->param=!polar;
        p->segmentValid=polar?0:r.segmentValid&stage->segmentValid;
        p->partial=r.partial||(!polar&&stage->partial);
        if(polar)memcpy(p->payload(),r.y,bytes);
        else for(unsigned i=0;i<r.count;++i){
            memcpy(p->payload()+2*i*sizeof(float),stage->first+i,sizeof(float));
            memcpy(p->payload()+(2*i+1)*sizeof(float),r.y+i,sizeof(float));
        }
        unsigned valid=0;
        for(unsigned i=0;i<p->count;++i){track::Point q;if(p->sample(i,q))++valid;}
        if(!valid){free(p);return nullptr;}
        p->partial|=valid!=p->count;return p;
    }
    double parameter(unsigned i)const {
        return param||polar?domain.at(i,count-1):view.xmin+(view.xmax-view.xmin)*(double(i)/double(count-1));
    }
    bool radius(unsigned i,double &r)const{
        if(!polar||i>=count)return false;
        float q;memcpy(&q,payload()+i*sizeof(float),sizeof(q));r=q;return isfinite(r);
    }
    bool sample(unsigned i,track::Point &p)const{
        if(implicit||i>=count||count<2)return false;
        float y;
        if(param){
            float x;memcpy(&x,payload()+2*i*sizeof(float),sizeof(float));memcpy(&y,payload()+(2*i+1)*sizeof(float),sizeof(float));p={x,y};
        }else if(polar){
            double r;if(!radius(i,r))return false;
            const auto q=plane::polar(r,parameter(i),deg);p={q.x,q.y};
        }else{memcpy(&y,payload()+i*sizeof(float),sizeof(y));p={parameter(i),double(y)};}
        return track::finite(p);
    }
    bool bit(unsigned x,unsigned y)const{
        if(!implicit||x>=view.w||y>=view.h)return false;
        if(!packed)return calcPlotImplTestBit(payload(),x,y);
        for(unsigned i=0;i<bytes;i+=3){
            const uint8_t *b=payload()+i;
            if(b[0]>y)return false;
            if(b[0]==y&&x>=b[1]&&x<=b[2])return true;
        }
        return false;
    }
    template<class Ink> void replayRaster(Ink &ink)const{
        if(!implicit)return;
        if(packed){
            for(unsigned i=0;i<bytes;i+=3){
                const uint8_t *b=payload()+i;ink.line(track::Segment{b[1],b[0],b[2],b[0]});
            }
        }else for(unsigned y=0;y<view.h;++y){
            int start=-1;
            for(unsigned x=0;x<=view.w;++x){
                const bool hit=x<view.w&&bit(x,y);
                if(hit&&start<0)start=int(x);
                if(!hit&&start>=0){ink.line(track::Segment{uint8_t(start),uint8_t(y),uint8_t(x-1),uint8_t(y)});start=-1;}
            }
        }
    }
    // Native contour pixels are approximate. Pick the midpoint of a vertical
    // connected run; never call it a residual-verified root.
    bool contour(unsigned column,unsigned branch,track::Point &p,unsigned *branches=nullptr)const{
        if(!implicit||column>=view.w)return false;
        unsigned n=0,start=0,pos=0;bool found=false,on=false;
        for(unsigned y=0;y<=view.h;++y){
            bool hit=false;
            if(y<view.h){
                if(packed){
                    while(pos<bytes&&payload()[pos]<y)pos+=3;
                    for(unsigned j=pos;j<bytes&&payload()[j]==y;j+=3)
                        if(column>=payload()[j+1]&&column<=payload()[j+2]){hit=true;break;}
                }else hit=bit(column,y);
            }
            if(hit&&!on){start=y;on=true;}
            if(!hit&&on){if(n==branch){p=view.at(column,(start+y-1)*.5);found=true;}++n;on=false;}
        }
        if(branches)*branches=n;
        return found;
    }
};

struct Layer {
    Stored draft{};
    Program code[2]{};
    track::Span span{};
    OverflowPicture *picture=nullptr;
    uint32_t revision=1, attempted=0;
    bool slow=false;
    bool enabled=false,compiled=false,prepared=false,defaultRange=true,partial=false;
    Status status=Status::None;
    ~Layer(){free(picture);}
    unsigned pictureBytes() const{return picture?picture->size():0;}
    void forgetPicture(){free(picture);picture=nullptr;}
    void touch(){if(revision!=UINT32_MAX)++revision;attempted=0;}
    Status commit(Kind kind,const Draft &candidate,bool deg,bool autoRange=false,unsigned textLimit=384) {
        return compileSource(kind,&candidate,deg,autoRange,textLimit);
    }
    // A cold disabled layer already owns its input. Validate it directly,
    // without copying a 432-byte Draft to the calculator stack. Edited
    // drafts still use the transactional publish after all checks succeed.
    Status compileSource(Kind kind,const Draft *incoming,bool deg,bool autoRange,unsigned textLimit) {
        // At most one 184-byte program on the input stack, not a pair.
        // An unused object has no executable to preserve. For an already
        // published two-component curve we validate both immutable texts
        // first, then replay only the first deterministic fixed-array parse.
        // Rejected edits never alter an executable that can be drawn.
        Program last{};
        const bool pair=kind==Kind::Param||kind==Kind::Field;
        const bool field=kind==Kind::Field||kind==Kind::Region||kind==Kind::Implicit;
        const bool replay=pair&&compiled;
        if(pair&&!(replay?last:code[0]).compile(incoming?incoming->raw[0]:draft.raw[0],field))return Status::Formula;
        if(!last.compile(incoming?incoming->raw[pair]:draft.raw[pair],field))return Status::Formula;
        track::Span t{};
        if(kind!=Kind::Field&&kind!=Kind::Explicit&&kind!=Kind::Region&&kind!=Kind::Implicit) {
            if(!study::parseDecimal(incoming ? incoming->bound[0] : draft.bound[0],t.lo)||!study::parseDecimal(incoming ? incoming->bound[1] : draft.bound[1],t.hi)||!t.good())return Status::Range;
            if(kind==Kind::Polar&&fmax(fabs(t.lo),fabs(t.hi))>(deg?360000.:2000.*plane::pi))return Status::Range;
        }
        if(kind==Kind::Implicit)for(unsigned i=0;i<last.n;++i)
            if(last.op[i]==OP_FLOOR||last.op[i]==OP_CEIL||last.op[i]==OP_SIGN)return Status::Formula;
        // Transactional: bad input never disables or replaces a saved layer.
        if(incoming && !draft.set(*incoming,textLimit))return Status::Memory;
        if(replay)code[0].compile(draft.raw[0],field); // same bytes and deterministic parser already verified
        code[pair]=last;if(!pair)code[1].n=0;
        forgetPicture();slow=false;touch();span=t;
        compiled=enabled=true;defaultRange=autoRange;prepared=false;status=Status::None;return Status::Ready;
    }
    bool commitOverflow(const Draft &d,OverflowPicture *fresh,unsigned limit,track::Span t={},bool autoRange=false){
        if(!fresh||!draft.set(d,limit))return false;
        forgetPicture();picture=fresh;slow=true;touch();
        code[0]={};code[1]={};span=t;compiled=enabled=true;prepared=false;defaultRange=autoRange;
        partial=fresh->partial;status=Status::Ready;return true;
    }
    bool position(Kind k,double t,bool deg,track::Point &p) const {
        double a,b=0.;if(!code[0].value(t,0.,deg,a))return false;
        if(k==Kind::Explicit)p={t,a};
        else if(k==Kind::Polar){const auto z=plane::polar(a,t,deg);p={z.x,z.y};}
        else {if(!code[1].value(t,0.,deg,b))return false;p={a,b};}
        return track::finite(p)&&fabs(p.x)<=1.e32&&fabs(p.y)<=1.e32;
    }
    bool implicitEdge(track::Point a,track::Point b,double fa,double fb,bool deg,track::Point &root) const {
        if(fa==0.){root=a;return true;}if(fb==0.){root=b;return true;}
        if((fa<0)==(fb<0))return false;
        const double scale=fmax(fabs(fa),fabs(fb));
        if(!(scale>0.))return false;
        for(unsigned i=0;i<38;++i){
            track::Point m{a.x*.5+b.x*.5,a.y*.5+b.y*.5};double v;
            if(!code[0].value(m.x,m.y,deg,v))return false;
            if(fabs(v)<=1e-8*scale){root=m;return true;}
            if((fa<0)==(v<0)){a=m;fa=v;}else{b=m;fb=v;}
        }
        return false;
    }
    // Vertical slices are branch-indexed. Undefined gaps and false sign
    // crossings at poles do not become coordinates. No completeness claim.
    bool implicitPoint(const View &v,double x,unsigned branch,bool deg,track::Point &root,unsigned *branches=nullptr) const {
        if(!v.good()||!isfinite(x))return false;
        double last=NAN;track::Point a{ x,v.ymax };bool prev=code[0].value(a.x,a.y,deg,last);
        unsigned n=0;double lastRoot=INFINITY;bool picked=false;
        for(unsigned i=1;i<=96;++i){
            track::Point b{x,v.ymax-(v.ymax-v.ymin)*(double(i)/96.)};double f=NAN;
            bool valid=code[0].value(b.x,b.y,deg,f);
            if(prev&&valid&&!(last==0.&&f==0.)){
                track::Point r;
                if(implicitEdge(a,b,last,f,deg,r)&&fabs(r.y-lastRoot)>(v.ymax-v.ymin)*1e-7){
                    lastRoot=r.y;if(n==branch){root=r;picked=true;}++n;
                }
            }
            a=b;last=f;prev=valid;
        }
        if(branches)*branches=n;
        return picked;
    }
    struct PathSource {
        Layer &layer;track::Tape<tapeBytes> &tape;Kind kind;double cx,cy,sx,sy;bool deg;bool (*cancel)();
        bool eval(double t,track::Point &screen) const {
            track::Point p;if(!layer.position(kind,t,deg,p))return false;
            screen={(p.x-cx)*sx,(p.y-cy)*sy};return track::finite(screen);
        }
        bool stop() const {return cancel&&cancel();}
        void line(track::Segment s) {tape.append(s);}
    };
    void sample(Kind kind,const View &view,bool deg,bool (*cancel)(),track::Tape<tapeBytes> &tape) {
        prepared=true;tape.reset();status=Status::None;partial=false;
        if(!view.good()) {status=Status::Range;return;}
        const double xs=view.sx(),ys=view.sy(),cx=view.cx(),cy=view.cy();
        if(kind==Kind::Implicit){
            // Bounded marching squares with direct RPN sign checks and
            // residual-checked edge roots. Ambiguous cells are omitted,
            // never connected into a fictitious branch.
            unsigned validCells=0,segments=0;
            const auto sample=[&](unsigned x,unsigned y,track::Point &p,double &f){p=view.at(x,y);return code[0].value(p.x,p.y,deg,f);};
            for(unsigned y=0;y+1<view.h;y+=6){
                if(cancel&&cancel()){status=Status::Stopped;return;}
                const unsigned y1=y+6<view.h?y+6:view.h-1;
                for(unsigned x=0;x+1<view.w;x+=6){
                    if((x%30)==0&&cancel&&cancel()){status=Status::Stopped;return;}
                    const unsigned x1=x+6<view.w?x+6:view.w-1;
                    track::Point p[4];double f[4];
                    if(!sample(x,y,p[0],f[0])||!sample(x1,y,p[1],f[1])||
                       !sample(x1,y1,p[2],f[2])||!sample(x,y1,p[3],f[3])){partial=true;continue;}
                    ++validCells;if(f[0]==0&&f[1]==0&&f[2]==0&&f[3]==0){partial=true;continue;}
                    track::Point hit[4];unsigned n=0;
                    for(unsigned i=0;i<4;++i){
                        const unsigned j=(i+1)%4;track::Point r;
                        if(f[i]==0.&&f[j]==0.){partial=true;continue;}
                        if(!implicitEdge(p[i],p[j],f[i],f[j],deg,r))continue;
                        bool duplicate=false;for(unsigned k=0;k<n;++k)if(fabs(hit[k].x-r.x)<1.e-9/view.sx()&&fabs(hit[k].y-r.y)<1.e-9/view.sy())duplicate=true;
                        if(!duplicate)hit[n++]=r;
                    }
                    if(n>2){partial=true;continue;}
                    if(n){
                        const auto pix=[&](track::Point q){return track::Point{(q.x-cx)*xs+(view.w-1)*.5,(cy-q.y)*ys+(view.h-1)*.5};};
                        const auto u=pix(hit[0]),v=pix(hit[n-1]);
                        tape.append({track::pixel(u.x,view.w-1),track::pixel(u.y,view.h-1),track::pixel(v.x,view.w-1),track::pixel(v.y,view.h-1)});
                        ++segments;
                    }
                }
            }
            tape.finish(true);status=tape.full?Status::Budget:validCells?Status::Ready:Status::Domain;
            if(!segments)partial=true;
            return;
        }
        if(kind==Kind::Region){
            // Conservative sampled hatch: evaluate every pixel on each fourth
            // row and never extend a run across undefined/positive samples.
            // This is a visual sample, not proof of the inequality over a cell.
            unsigned good=0;
            for(unsigned y=1;y<view.h;y+=4){
                if(cancel&&cancel()){status=Status::Stopped;return;}
                int first=-1;
                for(unsigned x=0;x<view.w;++x){
                    if((x&31)==0&&cancel&&cancel()){status=Status::Stopped;return;}
                    const auto p=view.at(x,y);double f;
                    const bool valid=code[0].value(p.x,p.y,deg,f);
                    if(valid)++good;else partial=true;
                    if(valid&&f<=0.){if(first<0)first=int(x);}
                    else if(first>=0){tape.append({uint8_t(first),uint8_t(y),uint8_t(x-1),uint8_t(y)});first=-1;}
                }
                if(first>=0)tape.append({uint8_t(first),uint8_t(y),uint8_t(view.w-1),uint8_t(y)});
            }
            tape.finish(true);status=tape.full?Status::Budget:good?Status::Ready:Status::Domain;return;
        }
        if(kind!=Kind::Field) {
            const track::Span scanSpan=kind==Kind::Explicit?track::Span{view.xmin,view.xmax}:span;
            if(!scanSpan.good()||(kind==Kind::Polar&&fmax(fabs(span.lo),fabs(span.hi))>(deg?360000.:2000.*plane::pi))) {status=Status::Range;return;}
            PathSource source{*this,tape,kind,cx,cy,xs,ys,deg,cancel};
            const track::View screen{0.,0.,1.,view.w,view.h};
            track::Plot<PathSource> plot{source,scanSpan,{}};
            const bool ok=plot.scan(screen);
            tape.finish(ok);partial=plot.report.omitted||plot.report.bad;
            status=plot.report.cancelled?Status::Stopped:tape.full?Status::Budget:
                   !ok?Status::Range:plot.report.calls==plot.report.bad?Status::Domain:Status::Ready;
            return;
        }
        unsigned accepted=0,visited=0,eligible=0;
        if(view.w<13||view.h<13){status=Status::Range;return;}
        // World coordinates and screen scales are reused across rows/columns.
        // Keep the same divisions and expression order as View::at()/arrow().
        double wx[13],wy[5];
        const double midx=(view.w-1)*.5,midy=(view.h-1)*.5;
        for(int i=-6;i<=6;++i)wx[i+6]=cx+((midx+i*20.)-midx)/xs;
        for(int j=-2;j<=2;++j)wy[j+2]=cy+(midy-(midy+j*20.))/ys;
        const double scale=fmax(xs,ys),xr=xs/scale,yr=ys/scale;
        // Sampling grid contains the exact viewport midpoint, even with an
        // even number of pixels. Margin keeps complete arrowheads in-frame.
        for(int j=-2;j<=2;++j)for(int i=-6;i<=6;++i) {
            if(!(visited++&7U)&&cancel&&cancel()){status=Status::Stopped;return;}
            const double px=midx+i*20.,py=midy+j*20.;
            if(px<6||px>view.w-7||py<6||py>view.h-7)continue;
            ++eligible;const double x=wx[i+6],y=wy[j+2];double u,v;
            if(!code[0].value(x,y,deg,u)||!code[1].value(x,y,deg,v))continue;
            const auto mark=arrowScaled(view,px,py,u,v,xr,yr);
            if(mark.kind==ArrowKind::Missing)continue;
            ++accepted;tape.append(mark.lines[0]);
            if(mark.kind==ArrowKind::Direction){tape.append(mark.lines[1]);tape.append(mark.lines[2]);}
        }
        if(cancel&&cancel()){status=Status::Stopped;return;}
        tape.finish(true);partial=accepted<eligible;status=tape.full?Status::Budget:accepted?Status::Ready:Status::Domain;
    }
};

// One optional allocation per Calc session; list/transaction drafts are here
// so leaving the overlay manager cannot destroy an accepted graph.
struct Layers {
    Layer *extra[maxCount-count]{};
    Kind kinds[maxCount]{};
    uint16_t ids[maxCount]{}, nextId=1, quickId=0;
    // Optional session registry. Stable IDs for all backends; order is
    // independent from the internal sampler slots and dynamic array.
    uint16_t order[maxCount]{}, scalarIds[4]{}, dataId=0;
    // Non-primary data objects cost nothing until the user keeps a snapshot
    // and asks to plot the workbook again. All share the real 16-object budget.
    struct SavedData {SavedData *next=nullptr;calc_data::Overlay *o=nullptr;
        calc_data::ModelSnapshot *frozen=nullptr;uint16_t id=0;
        void release(){if(o){o->~Overlay();free(o);}free(frozen);}
    };
    SavedData *savedData=nullptr;
    SavedData *dataset(uint16_t id)const{for(auto *p=savedData;p;p=p->next)if(p->id==id)return p;return nullptr;}
    uint8_t orderN=0,row=0;
    bool manage=false;
    unsigned rowOf(uint16_t id) const {
        for(unsigned i=0;i<orderN;++i)if(order[i]==id)return i;
        return orderN;
    }
    uint16_t currentId() const{return row<orderN?order[row]:0;}
    // Stable IDs are private identities used by navigation, tickets and
    // session links. Human labels describe the current compact list order.
    unsigned displayNumber(uint16_t id) const {const unsigned r=rowOf(id);return r<orderN?r+1:0;}
    void keep(uint16_t id){if(quickId==id)quickId=0;}
    uint16_t newId(){
        if(!nextId||orderN>=maxCount)return 0;
        const uint16_t id=nextId++;order[orderN++]=id;return id;
    }
    void eraseId(uint16_t id) {
        const unsigned at=rowOf(id);if(at>=orderN)return;
        keep(id);
        for(unsigned j=at+1;j<orderN;++j)order[j-1]=order[j];
        order[--orderN]=0;
        if(row>at)--row;
        if(row>=orderN)row=orderN?orderN-1:0;
    }
    void syncCatalog(unsigned scalarMask,bool dataPresent) {
        for(unsigned i=0;i<4;++i)if(scalarIds[i]&&!(scalarMask&(1u<<i))){eraseId(scalarIds[i]);scalarIds[i]=0;}
        if(dataId&&!dataPresent){eraseId(dataId);dataId=0;}
        for(unsigned i=0;i<4;++i)if(!scalarIds[i]&&(scalarMask&(1u<<i)))scalarIds[i]=newId();
        if(!dataId&&dataPresent)dataId=newId();
    }
    int mixedAtRow(unsigned r)const{
        if(r>=orderN)return -1;
        for(unsigned i=0;i<size;++i)if(ids[i]&&ids[i]==order[r])return int(i);
        return -1;
    }
    int scalarAtRow(unsigned r)const{
        if(r>=orderN)return -1;
        for(unsigned i=0;i<4;++i)if(scalarIds[i]&&scalarIds[i]==order[r])return int(i);
        return -1;
    }
    bool dataAtRow(unsigned r)const{return r<orderN&&((dataId&&order[r]==dataId)||dataset(order[r]));}
    bool moveRow(int delta){
        const int other=int(row)+delta;
        if(!delta||row>=orderN||other<0||other>=orderN)return false;
        const uint16_t id=order[row];order[row]=order[other];order[other]=id;row=uint8_t(other);return true;
    }

    struct Cache{uint16_t id=0;track::Tape<tapeBytes> *tape=nullptr;};
    Cache cache[2]{};unsigned nextCache=0;
    unsigned size=count;uint8_t slowCount=0;
    uint8_t chooser=0,priorSelected=0;
    uint8_t coldOrigin=0,coldNav=0,coldPage=0; // caller of restored graph, no VM state
    int16_t coldHistory=-1;uint16_t coldScroll=0;
    uint8_t importRequest=0; // new Calc import awaiting native validation (1/2) or overflow (3/4)
    bool choosing=false,adding=false,deleting=false,scalarEdit=false,scalarFromPlot=false;
    graph_form::Session form{};
    graph_form::Parameter local[CALC_PLOT_SLOTS]{},paramBackup{},paramCandidate{};
    int8_t paramSlot=-1;
    uint8_t paramConfig=0;
    uint8_t paramStepScale=1;   // 0=0.1x, 1=1x, 2=10x
    uint8_t paramTrackMode=0;   // 0=Off, 1=Root, 2=Min, 3=Max
    bool paramTrackValid=false;
    double paramTrackX=NAN,paramTrackY=NAN;
    char paramRaw[24]{};
    bool paramFresh=true;
    int paramTracePx=0,paramAnchor=0;
    double paramTraceX=NAN;
    bool paramTraceMode=false,paramTraceSlope=false,paramTracePick=false;
    bool plotFromSymb=false,tableFromCalc=false,historyEditorDirect=false;
    View view{};
    bool haveView=false,viewDeg=false;
    uint8_t selected=0,field=0,cursor=0;
    bool editing=false,fresh=true,alpha=false,customRange=false,fieldEditor=false;
    bool window=false, table=false, analysis=false, theoryReturn=false;
    uint8_t analysisChoice=0;
    bool result=false;
    double measured=NAN;
    calc_cross::Result crossings{};
    uint8_t crossingRow=0;
    int8_t targetSlot=-1;
    uint8_t windowChoice=0;
    CalcOverflowResult *overflowResult=nullptr;
    OverflowStage *overflowStage=nullptr;
    CalcOverflowTicket overflowTicket{};
    track::Span overflowDomain{};
    uint8_t overflowPhase=0;
    View overflowRequestView{},overflowView{};
    uint32_t overflowViewSerial=1,overflowContext=1;
    bool overflowViewKnown=false,overflowDegrees=false,overflowDraftWanted=false,overflowDraftActive=false,overflowCancelled=false,overflowEpochExhausted=false;
    calc_data::ModelSnapshot *frozen=nullptr;
    int8_t trace=-1; // -1=scalar, -2=data, nonnegative=mixed object index
    uint16_t point=0, returnScroll=0;
    int16_t returnHistory=-1;
    Status notice=Status::None;
    Draft edit{};
    explicit Layers(bool) {}
    ~Layers(){while(savedData){auto *n=savedData->next;savedData->release();free(savedData);savedData=n;}free(frozen);for(unsigned i=count;i<size;++i){at(i).~Layer();free(extra[i-count]);}for(auto &c:cache)free(c.tape);free(overflowResult);free(overflowStage);}
    Layer &at(unsigned i) {return *extra[i];}
    const Layer &at(unsigned i) const {return *extra[i];}
    bool active() const {for(unsigned i=0;i<size;++i)if(at(i).enabled)return true;return false;}
    Kind kind() const {return kinds[selected];}
    // Includes the actual scene controller, active object payloads, two
    // full tape leases, one optional live-data overlay, and a pending
    // atomically replaced source (<=384 B). Allocator metadata is separate.
    static constexpr unsigned footprint(unsigned n){
      return sizeof(Layers)+n*sizeof(Layer)+2*sizeof(track::Tape<tapeBytes>)+sizeof(calc_data::Overlay)+384;
    }
    unsigned savedBytes(int except=-1)const{unsigned b=0;for(unsigned i=0;i<size;++i)if(int(i)!=except)b+=at(i).draft.bytes;return b;}
    unsigned overflowBytes()const{
      unsigned n=(overflowResult?sizeof(CalcOverflowResult):0)+(frozen?256u:0u);
      for(auto *p=savedData;p;p=p->next)n+=sizeof(SavedData)+sizeof(calc_data::Overlay)+(p->frozen?256u:0u);
      if(overflowStage)n+=sizeof(OverflowStage);
      for(unsigned i=0;i<size;++i)n+=at(i).pictureBytes();
      return n;
    }
    unsigned spare()const{
      const unsigned used=footprint(size)+savedBytes()+overflowBytes();
      return used<16384?16384-used:0;
    }
    bool admit(unsigned n)const{return footprint(n)+savedBytes()+overflowBytes()<=16384;}
    unsigned textLimit(unsigned i,unsigned additional=0)const{
      const unsigned other=savedBytes(int(i)),fixed=footprint(size)+overflowBytes()+additional;
      const unsigned space=fixed+other<16384?16384-fixed-other:0;
      return other<6144?(space<6144-other?space:6144-other):0;
    }
    bool add(Kind k,bool deg) {
        if(size>=maxCount||orderN>=maxCount||!nextId||!admit(size+1))return false;
        void *mem=malloc(sizeof(Layer));if(!mem)return false;
        extra[size-count]=new(mem) Layer{};
        kinds[size]=k;ids[size]=newId();row=uint8_t(orderN-1);at(size).draft.preset(k,deg);selected=size++;
        return true;
    }
    void remove(unsigned i) {
        if(i>=size)return;
        if(trace>=0){if(unsigned(trace)==i)trace=-1;else if(unsigned(trace)>i)--trace;}
        for(auto &c:cache)if(c.id==ids[i])c.id=0;
        eraseId(ids[i]);
        if(at(i).slow&&slowCount)--slowCount;
        at(i).~Layer();free(extra[i-count]);
        for(unsigned j=i+1;j<size;++j){extra[j-count-1]=extra[j-count];kinds[j-1]=kinds[j];ids[j-1]=ids[j];}
        extra[--size-count]=nullptr;
        if(selected>=size)selected=size?size-1:0;
    }
    unsigned formulas() const {return graph_form::formulaCount(graph_form::Shape(kind()));}
    unsigned fields() const {return graph_form::fieldCount(graph_form::Shape(kind()));}
    bool isFormula() const {return field<formulas();}
    char (&expression())[192] {return edit.raw[field];}
    char (&number())[24] {return edit.bound[field-formulas()];}
    void focus(unsigned i) {field=uint8_t(i);fresh=true;alpha=false;cursor=isFormula()?uint8_t(strlen(expression())):0;}
    void beginEdit() {form.clear();at(selected).draft.load(edit);customRange=!at(selected).defaultRange;editing=true;notice=Status::None;focus(0);}
    void leaveEdit() {if(adding){const uint16_t tentative=ids[selected];remove(selected);if(uint16_t(tentative+1)==nextId)nextId=tentative;row=priorSelected<orderN?priorSelected:(orderN?orderN-1:0);}adding=choosing=deleting=false;editing=fieldEditor=false;notice=Status::None;alpha=false;form.clear();}
    bool save(bool deg) {
        const bool wasSlow=at(selected).slow;
        notice=at(selected).commit(kind(),edit,deg,!customRange,textLimit(selected));
        if(notice!=Status::Ready)return false;
        if(wasSlow&&slowCount)--slowCount;
        adding=false;leaveEdit();return true;
    }
    void toggle(bool deg) {
        auto &l=at(selected);notice=Status::None;
        if(l.enabled){l.enabled=false;l.touch();return;}
        if(l.compiled){l.enabled=true;l.prepared=false;l.touch();return;}
        notice=l.compileSource(kind(),nullptr,deg,l.defaultRange,0);if(notice==Status::Ready)notice=Status::None;
    }
    // A preset full turn follows RAD/DEG. Explicitly edited numeric bounds
    // remain exactly as entered, and are never silently converted.
    void syncAngle(bool deg) {
        const char *end=deg?"360":"6.283185307179586";
        for(unsigned i=0;i<size;++i) {
            if(kinds[i]!=Kind::Param&&kinds[i]!=Kind::Polar)continue;
            auto &l=at(i);
            if(!l.defaultRange||!strcmp(l.draft.bound[1],end))continue;
            strcpy(l.draft.bound[0],"0");strcpy(l.draft.bound[1],end);
            if(l.compiled){l.span.lo=0.;study::parseDecimal(end,l.span.hi);}
            l.prepared=false;
        }
    }
    bool allCached() const {
        for(unsigned i=0;i<size;++i)if(at(i).enabled){
            if(at(i).slow)return false;
            bool found=false;for(const auto &c:cache)if(c.id==ids[i]&&at(i).prepared)found=true;
            if(!found)return false;
        }
        return true;
    }
    void prepare(const View &v,bool deg,bool (*)()) {
        syncAngle(deg);
        if(!haveView||!view.same(v)||deg!=viewDeg){
            for(unsigned i=0;i<size;++i)at(i).prepared=false;
            for(auto &c:cache)c.id=0;
            view=v;viewDeg=deg;haveView=true;
        }
    }
    track::Tape<tapeBytes> *getTape(unsigned i,bool (*cancel)()) {
        if(i>=size||!at(i).enabled||at(i).slow||!haveView)return nullptr;
        auto &l=at(i);Cache *hit=nullptr;
        for(auto &c:cache)if(c.id==ids[i]){hit=&c;break;}
        if(hit&&l.prepared)return hit->tape;
        if(!hit){for(auto &c:cache)if(!c.id){hit=&c;break;}}
        if(!hit)hit=&cache[nextCache++%2];
        if(!hit->tape){
            auto *p=malloc(sizeof(track::Tape<tapeBytes>));
            if(!p){l.status=Status::Memory;l.prepared=false;return nullptr;}
            hit->tape=new(p) track::Tape<tapeBytes>{};
        }
        hit->id=ids[i];
        l.sample(kinds[i],view,viewDeg,cancel,*hit->tape);
        return hit->tape;
    }
};
} // namespace calc_mixed
