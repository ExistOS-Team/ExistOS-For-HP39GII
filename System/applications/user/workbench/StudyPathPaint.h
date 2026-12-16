#pragma once
#include "StudyPath.h"

namespace study {
struct PathPaint:Paint {
    using T=track::Page;
    explicit PathPaint(UI_Display *screen):Paint{screen} {}
    static constexpr int X=PathPanel::xbase,Y=PathPanel::ybase;
    static constexpr int W=PathPanel::width,H=PathPanel::height;

    int topPill(int x,int max_x,const char *text,uint8_t bg_col,uint8_t fg_col) const {
        const int w=d->measure_text_px(text,8)+4;
        if (x+w>max_x) return x;
        d->draw_round_rect(x,2,w,10,-1,bg_col);
        d->draw_text_raw(x+2,3,8,fg_col,-1,text);
        return x+w+3;
    }
    void plotTopBar(const PathPanel &s,bool sh) const {
        const auto &w=s.nav.plot;
        const bool is_slope=s.show && w.page==T::Trace && w.drawTangent;
        const char *head=!s.show ? "Symb" : is_slope ? "d/dx" : "Plot";
        bg(0,0,256,UI_TOPBAR_H,UI_COL_INK);
        d->draw_text_raw(5,0,12,UI_COL_WHITE,-1,head);

        int rx=LCD_PIX_W-4;
        const char *ang=s.degrees?"DEG":"RAD";
        const int ang_w=d->measure_text_px(ang,8)+4;
        rx-=ang_w;
        d->draw_round_rect(rx,2,ang_w,10,-1,UI_COL_PILL_BG);
        d->draw_text_raw(rx+2,3,8,UI_COL_INK,-1,ang);

        if (sh) {
            const int sw=d->measure_text_px("SH",8)+4;
            rx-=(sw+2);
            d->draw_round_rect(rx,2,sw,10,-1,UI_COL_WHITE);
            d->draw_text_raw(rx+2,3,8,UI_COL_BLACK,-1,"SH");
        }
        if (!s.show && s.alpha && !sh) {
            const int aw=d->measure_text_px("a-z",8)+4;
            rx-=(aw+2);
            d->draw_round_rect(rx,2,aw,10,-1,UI_COL_WHITE);
            d->draw_text_raw(rx+2,3,8,UI_COL_BLACK,-1,"a-z");
        }

        const int info_x=5+d->measure_text_px(head,12)+4;
        const int max_x=rx-3;
        if (max_x-info_x<16) return;

        if (!s.show) {
            const int nx=topPill(info_x,max_x,s.polar?"Polar":"Param",UI_COL_PILL_BG,UI_COL_INK);
            const char *name=s.help ? "Help" : s.dirty[s.polar] ? "Custom" : s.model().name;
            if (max_x-nx>12) d->draw_text_clipped(nx,3,max_x-nx,8,UI_COL_PILL_BG,-1,name);
            return;
        }
        if (w.page==T::Info) {
            const int nx=topPill(info_x,max_x,s.polar?"Polar":"Param",UI_COL_PILL_BG,UI_COL_INK);
            if (max_x-nx>12) d->draw_text_clipped(nx,3,max_x-nx,8,UI_COL_PILL_BG,-1,"Stats");
            return;
        }
        if (w.picking()) {
            const int nx=topPill(info_x,max_x,"BOX",UI_COL_WHITE,UI_COL_INK);
            const char *msg=w.page==T::First?"1/2 Enter:pt":"2/2 Enter:zoom";
            if (max_x-nx>12) d->draw_text_clipped(nx,3,max_x-nx,8,UI_COL_PILL_BG,-1,msg);
            return;
        }
        if (w.page==T::Trace) {
            char line[108],t[32],a[32],b[32];
            calc_decimal::format(t,w.parameter(),4);
            if (!w.hasPoint) {
                snprintf(line,sizeof(line),"t=%s undef",t);
            } else if (w.drawTangent) {
                if (w.tangent.vertical()) snprintf(line,sizeof(line),"t=%s vertical",t);
                else {
                    calc_decimal::format(a,w.tangent.rate.y/w.tangent.rate.x,6);
                    snprintf(line,sizeof(line),"t=%s m=%s",t,a);
                }
            } else {
                calc_decimal::format(a,w.point.x==0.?0.:w.point.x,4);
                calc_decimal::format(b,w.point.y==0.?0.:w.point.y,4);
                snprintf(line,sizeof(line),"t=%s x=%s y=%s",t,a,b);
            }
            d->draw_text_clipped(info_x,3,max_x-info_x,8,UI_COL_WHITE,-1,line);
            return;
        }
        const int nx=topPill(info_x,max_x,"PAN",UI_COL_WHITE,UI_COL_INK);
        if (max_x-nx>12) {
            char unit[32],line[64];
            calc_decimal::format(unit,w.view.marks(false,16).step,3);
            const char *dens=w.quality==track::Detail::Fine?" Fine":
                             w.quality==track::Detail::Fast?" Fast":"";
            snprintf(line,sizeof(line),"%s g=%s%s",s.polar?"Polar":"Param",unit,dens);
            d->draw_text_clipped(nx,3,max_x-nx,8,UI_COL_PILL_BG,-1,line);
        }
    }
    void field(const PathPanel &s,unsigned index,const char *tag,const char *value,
               bool is_expr,const char *badge_txt=nullptr) const {
        const bool on=s.field==index;
        const int ry=UI_CONTENT_Y+3+int(index)*19;
        if (on) {
            d->draw_round_rect(3,ry,LCD_PIX_W-6,17,UI_COL_INK,UI_COL_SURFACE);
            d->draw_rect(4,ry+2,2,13,-1,UI_COL_INK);
        } else {
            d->draw_hline(6,LCD_PIX_W-7,ry+18,UI_COL_PILL_BG);
        }
        if (is_expr) {
            d->draw_rect(10,ry+6,6,6,UI_COL_INK,UI_COL_BLACK);
            d->draw_text_raw(20,ry+3,12,UI_COL_INK,-1,tag);
        } else {
            d->draw_text_raw(10,ry+3,12,on?UI_COL_INK:UI_COL_MUTED,-1,tag);
        }
        const int bw=badge_txt ? (d->measure_text_px(badge_txt,8)+6) : 0;
        if (bw) d->draw_text_raw(LCD_PIX_W-6-bw,ry+5,8,UI_COL_MUTED,-1,badge_txt);

        const int vx=56;
        const int max_chars=(LCD_PIX_W-vx-8-bw)/6;
        const int n=int(strlen(value));
        const int c=on && is_expr ? int(s.cursor) : 0;
        const int start=c>max_chars-2 ? c-(max_chars-2) : 0;
        char line[36]={};
        const int take=n-start>max_chars ? max_chars : n-start;
        if (take>0) memcpy(line,value+start,size_t(take));
        if (start) d->draw_text_raw(vx-6,ry+5,8,UI_COL_MUTED,-1,"<");
        if (*line) d->draw_text_clipped(vx,ry+3,max_chars*6,12,UI_COL_INK,-1,line);
        else d->draw_text_clipped(vx,ry+5,max_chars*6,8,UI_COL_BORDER,-1,"(empty)");
        if (n-start>max_chars) d->draw_text_raw(vx+max_chars*6,ry+5,8,UI_COL_MUTED,-1,">");
        if (on && !s.fresh && is_expr) {
            const int cx=vx+6*(c-start);
            d->draw_vline(cx,ry+3,ry+14,UI_COL_INK);
        }
    }
    void formNotice(const char *text,bool dark=true) const {
        bg(0,UI_CONTENT_Y+81,256,17,dark?UI_COL_INK:UI_COL_WHITE);
        if (!dark) d->draw_hline(4,LCD_PIX_W-5,UI_CONTENT_Y+80,UI_COL_BORDER);
        center(4,UI_CONTENT_Y+85,248,text,dark?UI_COL_WHITE:UI_COL_MUTED);
    }
    void form(const PathPanel &s,bool sh) const {
        if (s.help) {
            static const char *const lines[]={
                "F1/SYMB: Param->Polar->Func  PLOT: Mode",
                "X: t       MATH: pi      ALPHA: letter",
                "Shift+F3: import Calc draft. r may < 0",
                "Pan: arrows. Zoom: +/-. Shift+F5: mesh",
                "Trace: L/R, Shift: faster, U/D: jump",
                "Box: pick 2 corners. Shift: 1 pixel"};
            for (int i=0;i<6;++i) label(8,18+12*i,240,lines[i],i?UI_COL_TEXT:UI_COL_INK);
            formNotice("Area is signed. Retraced loops count.",false);
            softbar("","","","Help","Done","Back");return;
        }
        if (s.polar) field(s,0,"R(t):",s.raw[2],true);
        else {field(s,0,"X(t):",s.raw[0],true);field(s,1,"Y(t):",s.raw[1],true);}
        field(s,s.formulaCount(),"t min",s.range[0],false);
        field(s,s.formulaCount()+1,"t max",s.range[1],false,s.polar?(s.degrees?"deg":"rad"):nullptr);
        if (s.replace) {
            formNotice("Replace formulas? Bounds unchanged",true);
            softbar("","","","","Load","Keep",6);return;
        }
        if (s.notice) formNotice(s.notice,true);
        else formNotice(s.formula()?"X:t  MATH:pi  SH+F3:Draft  SYMB:Mode":
                        (s.custom?"Shared bounds across Param & Polar":"Enter decimal bounds  F5/PLOT:Draw"),false);
        softbar(s.polar?"Func":"Polar",sh?"Prev":"Preset",sh&&s.formula()?"Draft":"Clear","Help","Plot","Back",5,sh);
    }
    void axes(UI_Display::RasterBatch &ink,const track::View &v) const {
        const auto origin=v.project({0,0});
        const bool xx=origin.x>=0 && origin.x<=W-1,yy=origin.y>=0 && origin.y<=H-1;
        const auto a=track::pixel(origin.x,W-1),b=track::pixel(origin.y,H-1);
        const auto h=v.marks(false,16),k=v.marks(true,16);
        // Subtle dotted grid + muted axes matching native drawPlotCanvas palette.
        for (unsigned i=0;i<17;++i) {
            const double x=v.project({h.next(i),0}).x;
            if (x>W-.5) break;
            const int u=X+track::pixel(x,W-1);
            for (unsigned j=0;j<8;++j) {
                const double y=v.project({0,k.next(j)}).y;
                if (y<-.5) break;
                const int q=Y+track::pixel(y,H-1);
                if ((!xx || X+a!=u) && (!yy || Y+b!=q)) ink.point(u,q,UI_COL_SURFACE);
            }
        }
        if (xx) {
            ink.edge(X+a,Y,X+a,Y+H-1,UI_COL_PILL_BG);
            if (a>=1 && a<W-1) {
                for (unsigned j=0;j<8;++j) {
                    const double y=v.project({0,k.next(j)}).y;
                    if (y<-.5) break;
                    const int q=Y+track::pixel(y,H-1);
                    ink.span(X+a-1,X+a+1,q,UI_COL_BORDER);
                }
            }
        }
        if (yy) {
            ink.edge(X,Y+b,X+W-1,Y+b,UI_COL_PILL_BG);
            if (b>=1 && b<H-1) {
                for (unsigned i=0;i<17;++i) {
                    const double x=v.project({h.next(i),0}).x;
                    if (x>W-.5) break;
                    const int u=X+track::pixel(x,W-1);
                    ink.edge(u,Y+b-1,u,Y+b+1,UI_COL_BORDER);
                }
            }
        }
    }
    void chartToast(const char *text) const {
        const int tw=d->measure_text_px(text,8)+10;
        const int w=tw>244?244:tw,x=(256-w)/2;
        d->draw_round_rect(x,UI_CONTENT_Y+82,w,13,UI_COL_INK,UI_COL_INK);
        center(x+2,UI_CONTENT_Y+85,w-4,text,UI_COL_WHITE);
    }
    void boxOverlay(const track::Session &w) const {
        const int u=X+w.cx,v=Y+w.cy;
        if (w.page==T::Last) {
            const int a=X+w.x0,b=Y+w.y0;
            const int left=u<a?u:a,top=v<b?v:b;
            d->draw_rect(left,top,1+abs(a-u),1+abs(b-v),UI_COL_MUTED,-1);
            bg(a-1,b-1,3,3,UI_COL_INK);
        }
        d->draw_hline(u-3,u+3,v,UI_COL_BLACK);
        d->draw_vline(u,v-3,v+3,UI_COL_BLACK);
        bg(u,v,1,1,UI_COL_WHITE);
        softbar("Edit","","Pick","",w.page==T::Last?"Zoom":"Pick","Back");
    }
    void traceOverlay(const track::Session &w) const {
        if (w.hasPoint) {
            const auto p=w.view.project(w.point);
            if (!w.view.side(p)) {
                const int u=X+track::pixel(p.x,W-1),v=Y+track::pixel(p.y,H-1);
                bg(u-2,v-2,5,5,UI_COL_BLACK);
                bg(u-1,v-1,3,3,UI_COL_WHITE);
                bg(u,v,1,1,UI_COL_BLACK);
            }
        }
        softbar("Edit","Chart","Box",w.drawTangent?"Point":"Slope","Copy","Back");
    }
    void info(const track::Navigator &n) const {
        const auto &z=n.plot.totals;
        char amount[32];
        for (int i=0;i<2;++i) {
            const int ry=UI_CONTENT_Y+6+i*34;
            const bool selected=n.area==i;
            d->draw_round_rect(4,ry,248,30,selected?UI_COL_INK:UI_COL_BORDER,
                               selected?UI_COL_SURFACE:UI_COL_WHITE);
            if (selected) d->draw_rect(5,ry+2,2,26,-1,UI_COL_INK);
            label(12,ry+3,140,i?"Signed area":"Path length",selected?UI_COL_INK:UI_COL_MUTED);
            const bool ok=!i || z.closed;
            if (ok) calc_decimal::format(amount,i?z.area:z.length,9);
            label(12,ry+14,232,ok?amount:"Open curve",UI_COL_INK,12);
        }
        formNotice(z.closed?"Oriented loop area (two-grid estimate)":"Area requires a closed curve",false);
        softbar("Edit","Chart","",z.closed?"Swap":"","Copy","Back");
    }
    void chart(PathPanel &s,bool sh,bool (*cancel)()) const {
        auto &n=s.nav;
        const auto &w=n.plot;
        if (w.page==T::Info) {info(n);return;}
        d->setClip(X,Y,X+W-1,Y+H-1);
        track::Status status=track::Status::OK;
        {
            UI_Display::RasterBatch ink(*d);
            axes(ink,w.view);
            track::Segment q{};
            if (w.page==T::Trace && w.drawTangent && w.tangent.line(w.view,q))
                ink.edge(X+q.x,Y+q.y,X+q.u,Y+q.v,UI_COL_MUTED);
            PathPanel::Source src{s,&ink,cancel};
            status=w.paint(src);
        }
        d->resetClip();
        if (status!=track::Status::OK) {
            s.show=false;s.focus(s.field);s.notice=s.message(status);
            plotTopBar(s,sh);
            bg(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
            form(s,sh);return;
        }
        if (w.picking()) boxOverlay(w);
        else if (w.page==T::Trace) traceOverlay(w);
        else {
            const auto &m=w.stats;
            if (!s.notice) {
                if (!m.segments) chartToast("Off view  (F5: Fit)");
                else if (m.omitted || m.bad) chartToast("Gaps possible");
            }
            softbar("Edit","Trace","Box","Stats",sh?"Mesh":"Fit","Back",2,sh);
        }
        if (s.notice) chartToast(s.notice);
    }
    void render(PathPanel &s,bool sh,bool (*cancel)()) const {
        d->resetClip();d->beginFrame();
        plotTopBar(s,sh);
        bg(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
        if (s.show) chart(s,sh,cancel);
        else form(s,sh);
        d->resetClip();d->endFrame();
    }
};
} // namespace study
