#pragma once
#include "StudyPath.h"

namespace study {
struct PathPaint:Paint {
    using T=track::Page;
    using Notice=PathPanel::Notice;
    explicit PathPaint(UI_Display *screen):Paint{screen} {}
    static constexpr int X=PathPanel::xbase,Y=PathPanel::ybase;
    static constexpr int W=PathPanel::width,H=PathPanel::height;

    static const char *noticeText(Notice notice) {
        switch (notice) {
        case Notice::Stopped: return UI_TR("Stopped. Adjust values or try again","已停止，请调整后重试");
        case Notice::Domain: return UI_TR("Not defined over this interval","此区间内无定义");
        case Notice::Unresolved: return UI_TR("Unresolved. Change range or view","无法绘图，请调整范围");
        case Notice::Formula: return UI_TR("Use t or x, e.g. 2*cos(t)","用 t 或 x，如 2*cos(t)");
        case Notice::DecimalBound: return UI_TR("Enter a decimal bound","请输入十进制端点");
        case Notice::TurnLimit: return UI_TR("Use at most 1000 turns from zero","角度限于正负 1000 圈");
        case Notice::Range: return UI_TR("Check start < end and scale","起点须小于终点，检查范围");
        case Notice::Point: return UI_TR("No point here","此处无点");
        case Notice::Copied: return UI_TR("Copied. Calc: Shift + ) to paste","已复制，Calc 中按 SH+) 粘贴");
        case Notice::DraftSize: return UI_TR("Need a draft of 1 to 63 characters","草稿须为 1 至 63 个字符");
        case Notice::DraftAscii: return UI_TR("Use plain ASCII in the formula","公式只接受 ASCII 字符");
        case Notice::FormulaFull: return UI_TR("Formula full (63 characters)","公式已满（63 字符）");
        case Notice::Decimal: return UI_TR("Check decimal or exponent","检查小数或指数格式");
        default: return "";
        }
    }
    static const char *mode(bool polar) {
        return polar?UI_TR("Polar","极坐标"):UI_TR("Param","参数");
    }
    static const char *preset(const PathPanel &s) {
        static const char *const zh[2][4]={
            {"\x1f" "圆", "\x1f" "椭圆", "\x1f" "利萨如曲线", "\x1f" "星形线"},
            {"\x1f" "心形线", "\x1f" "玫瑰线", "\x1f" "螺线", "\x1f" "帕斯卡蜗线"}
        };
        return ui_language_zh?zh[s.polar][s.id[s.polar]]:s.model().name;
    }
    int topPill(int x,int max_x,const char *text) const {
        const int w=d->measure_text_px(text,8)+4;
        if (x+w>max_x) return x;
        label(x+2,3,w-4,text,UI_COL_SECONDARY);
        return x+w+3;
    }
    void plotTopBar(const PathPanel &s,bool sh,double step=0.) const {
        const auto &w=s.nav.plot;
        const bool is_slope=s.show && w.page==T::Trace && w.drawTangent;
        const char *head=!s.show ? UI_TR("Symb","表达式") : is_slope ? "d/dx" : UI_TR("Plot","绘图");
        UI_Chrome::topBar(d);
        d->draw_text_raw(5,0,12,UI_COL_INK,-1,head);

        int rx=LCD_PIX_W-4;
        const char *ang=s.degrees?UI_TR("DEG","度数"):UI_TR("RAD","弧度");
        const int ang_w=d->measure_text_px(ang,8)+4;
        rx-=ang_w;
        label(rx+2,3,ang_w-4,ang,UI_COL_SECONDARY);

        if (sh) {
            const int sw=d->measure_text_px("SH",8)+4;
            rx-=(sw+2);
            UI_Chrome::topBadge(d,rx,sw,"SH");
        }
        if (!s.show && s.alpha && !sh) {
            const int aw=d->measure_text_px("a-z",8)+4;
            rx-=(aw+2);
            UI_Chrome::topBadge(d,rx,aw,"a-z");
        }

        const int info_x=5+d->measure_text_px(head,12)+4;
        const int max_x=rx-3;
        if (max_x-info_x<16) return;

        if (!s.show) {
            const int nx=topPill(info_x,max_x,mode(s.polar));
            const char *name=s.help ? UI_TR("Help","帮助") : s.dirty[s.polar] ? UI_TR("Custom","自定义") : preset(s);
            if (max_x-nx>12) label(nx,3,max_x-nx,name,UI_COL_SECONDARY);
            return;
        }
        if (w.page==T::Info) {
            const int nx=topPill(info_x,max_x,mode(s.polar));
            if (max_x-nx>12) label(nx,3,max_x-nx,UI_TR("Stats","统计"),UI_COL_SECONDARY);
            return;
        }
        if (w.picking()) {
            const int nx=topPill(info_x,max_x,UI_TR("BOX","框选"));
            const char *msg=w.page==T::First?UI_TR("1/2 Enter:pt","1/2 ENTER 定点"):UI_TR("2/2 Enter:zoom","2/2 ENTER 放大");
            if (max_x-nx>12) label(nx,3,max_x-nx,msg,UI_COL_SECONDARY);
            return;
        }
        if (w.page==T::Trace) {
            char line[108],t[32],a[32],b[32];
            calc_decimal::format(t,w.parameter(),4);
            if (!w.hasPoint) {
                snprintf(line,sizeof(line),UI_TR("t=%s undef","t=%s 无定义"),t);
            } else if (w.drawTangent) {
                if (w.tangent.vertical()) snprintf(line,sizeof(line),UI_TR("t=%s vertical","t=%s 垂直"),t);
                else {
                    calc_decimal::format(a,w.tangent.rate.y/w.tangent.rate.x,6);
                    snprintf(line,sizeof(line),"t=%s m=%s",t,a);
                }
            } else {
                calc_decimal::format(a,w.point.x==0.?0.:w.point.x,4);
                calc_decimal::format(b,w.point.y==0.?0.:w.point.y,4);
                snprintf(line,sizeof(line),"t=%s x=%s y=%s",t,a,b);
            }
            label(info_x,3,max_x-info_x,line,UI_COL_INK);
            return;
        }
        const int nx=topPill(info_x,max_x,UI_TR("PAN","平移"));
        if (max_x-nx>12) {
            char unit[32],line[64];
            calc_decimal::format(unit,step,3);
            const char *dens=w.quality==track::Detail::Fine?UI_TR(" Fine"," 精细"):
                             w.quality==track::Detail::Fast?UI_TR(" Fast"," 快速"):"";
            const char *m=mode(s.polar);
            // A marked mixed-language buffer has one marker, at its head only.
            snprintf(line,sizeof(line),"%s g=%s%s",m,unit,dens+UIFontIsLabel(dens));
            label(nx,3,max_x-nx,line,UI_COL_SECONDARY);
        }
    }
    void field(const PathPanel &s,unsigned index,const char *tag,const char *value,
               bool is_expr,const char *badge_txt=nullptr) const {
        const bool on=s.field==index;
        const int ry=UI_CONTENT_Y+3+int(index)*19;
        const bool editing=on && is_expr && !s.fresh;
        if (editing) d->draw_rect(54,ry,198,17,UI_COL_INK,UI_COL_WHITE);
        else if (on) UI_Chrome::rowFocus(d,4,ry,248,17,true);
        d->draw_hline(6,LCD_PIX_W-7,ry+18,UI_COL_RULE);
        if (is_expr) {
            d->draw_rect(10,ry+6,6,6,UI_COL_INK,UI_COL_BLACK);
            d->draw_text_raw(20,ry+3,12,UI_COL_INK,-1,tag);
        } else {
            d->draw_text_raw(10,ry+3,12,UI_COL_INK,-1,tag);
        }
        const int bw=badge_txt ? (d->measure_text_px(badge_txt,8)+6) : 0;
        if (bw) label(LCD_PIX_W-6-bw,ry+5,bw,badge_txt,UI_COL_MUTED);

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
        else label(vx,ry+5,max_chars*6,UI_TR("(empty)","空白"),UI_COL_MUTED);
        if (n-start>max_chars) d->draw_text_raw(vx+max_chars*6,ry+5,8,UI_COL_MUTED,-1,">");
        if (on && !s.fresh && is_expr) {
            const int cx=vx+6*(c-start);
            d->draw_vline(cx,ry+3,ry+14,UI_COL_INK);
        }
    }
    void formNotice(const char *text,bool dark=true) const {
        hint(text,dark);
    }
    void form(const PathPanel &s,bool sh) const {
        if (s.help) {
            const char *const lines[]={
                UI_TR("F1/SYMB: Param -> Polar -> Func","F1/SYMB：参数→极坐标→函数"),
                UI_TR("In chart: PLOT cycles modes","图上按 PLOT 切换模式"),
                UI_TR("X: t       MATH: pi      ALPHA: letter","X: t   MATH: pi   ALPHA: 字母"),
                UI_TR("Shift+F3: import Calc draft. r may < 0","SH+F3 取 Calc 草稿，r 可为负"),
                UI_TR("Pan: arrows. Zoom: +/-. Shift+F5: mesh","方向键平移  +/- 缩放  SH+F5 精度"),
                UI_TR("Trace: L/R, Shift: faster, U/D: jump","追踪：左右移动，SH 加速，上下跳点"),
                UI_TR("Box: pick 2 corners. Shift: 1 pixel","框选两角；按 SH 逐像素移动")};
            for (unsigned i=0;i<sizeof(lines)/sizeof(*lines);++i)
                label(8,16+12*i,240,lines[i],i?UI_COL_TEXT:UI_COL_INK);
            formNotice(UI_TR("Area is signed. Retraced loops count.","面积带正负号，重复路径重复计入"),false);
            softbar("","","",UI_TR("Help","帮助"),UI_TR("Done","完成"),UI_TR("Back","返回"));return;
        }
        if (s.polar) field(s,0,"R(t):",s.raw[2],true);
        else {field(s,0,"X(t):",s.raw[0],true);field(s,1,"Y(t):",s.raw[1],true);}
        field(s,s.formulaCount(),UI_TR("t min","t 起点"),s.range[0],false);
        field(s,s.formulaCount()+1,UI_TR("t max","t 终点"),s.range[1],false,s.polar?(s.degrees?UI_TR("deg","度"):UI_TR("rad","弧度")):nullptr);
        if (s.replace) {
            formNotice(UI_TR("Replace formulas? Bounds unchanged","替换公式？保留参数范围"),true);
            softbar("","","","",UI_TR("Load","载入"),UI_TR("Keep","保留"));return;
        }
        if (s.notice!=Notice::None) formNotice(noticeText(s.notice),true);
        else formNotice(s.formula()?UI_TR("X:t  MATH:pi  SH+F3:Draft  SYMB:Mode","X: t   MATH: pi   SH+F3 取草稿"):
                        (s.custom?UI_TR("Shared bounds across Param & Polar","参数与极坐标共用范围"):UI_TR("Enter decimal bounds  F5/PLOT:Draw","输入十进制端点，F5/PLOT 绘图")),false);
        const char *next_mode=sh ? (s.polar?UI_TR("Param","参数"):UI_TR("Func","函数")) :
                                   (s.polar?UI_TR("Func","函数"):UI_TR("Polar","极坐标"));
        softbar(next_mode,sh?UI_TR("Prev","上例"):UI_TR("Preset","预设"),
                sh&&s.formula()?UI_TR("Draft","草稿"):UI_TR("Clear","清空"),
                UI_TR("Help","帮助"),UI_TR("Plot","绘图"),UI_TR("Back","返回"),sh);
    }
    void axes(UI_Display::RasterBatch &ink,const track::View &v,const track::GridTicks &grid) const {
        const auto origin=v.project({0,0});
        const bool xx=origin.x>=0 && origin.x<=W-1,yy=origin.y>=0 && origin.y<=H-1;
        const auto a=track::pixel(origin.x,W-1),b=track::pixel(origin.y,H-1);
        const auto &h=grid.x,&k=grid.y;
        // Each tick is projected once per frame. The map is separable:
        // the same projected y values serve every grid column and the axis.
        int16_t xs[17], ys[8];
        unsigned xn=0, yn=0;
        for (;xn<17;++xn) {
            const double x=v.project({h.next(xn),0}).x;
            if (x>W-.5) break;
            xs[xn]=X+track::pixel(x,W-1);
        }
        for (;yn<8;++yn) {
            const double y=v.project({0,k.next(yn)}).y;
            if (y<-.5) break;
            ys[yn]=Y+track::pixel(y,H-1);
        }
        for (unsigned i=0;i<xn;++i) {
            const int u=xs[i];
            if (xx && X+a==u) continue;
            for (unsigned j=0;j<yn;++j)
                if (!yy || Y+b!=ys[j]) ink.point(u,ys[j],UI_COL_RULE);
        }
        if (xx) {
            ink.edge(X+a,Y,X+a,Y+H-1,UI_COL_BORDER);
            if (a>=1 && a<W-1)
                for (unsigned j=0;j<yn;++j)
                    ink.span(X+a-1,X+a+1,ys[j],UI_COL_BORDER);
        }
        if (yy) {
            ink.edge(X,Y+b,X+W-1,Y+b,UI_COL_BORDER);
            if (b>=1 && b<H-1)
                for (unsigned i=0;i<xn;++i)
                    ink.edge(xs[i],Y+b-1,xs[i],Y+b+1,UI_COL_BORDER);
        }
    }
    void chartToast(const char *text) const {
        const int tw=d->measure_text_px(text,8)+10;
        const int w=tw>244?244:tw,x=(256-w)/2;
        d->draw_round_rect(x,UI_CONTENT_Y+82,w,13,UI_COL_INK,UI_COL_INK);
        center(x+2,UI_CONTENT_Y+85,w-4,text,UI_COL_WHITE);
    }
    static bool interiorCross(const int x,const int y) {
        return x>=X+3 && x<X+W-3 && y>=Y+3 && y<Y+H-3;
    }
    template<typename F> static void crossPixels(int x,int y,F f) {
        for (int i=0;i<7;++i) f(i,x+i-3,y);
        for (int i=0;i<3;++i) f(7+i,x,y+i-3);
        for (int i=0;i<3;++i) f(10+i,x,y+i+1);
    }
    void saveCross(PathPanel &s,int x,int y) const {
        s.boxX=x;s.boxY=y;
        crossPixels(x,y,[&](int i,int u,int v){s.boxUnder[i]=d->pixelAt(u,v);});
        s.boxValid=true;
    }
    void drawCross(int x,int y) const {
        d->draw_hline(x-3,x+3,y,UI_COL_BLACK);
        d->draw_vline(x,y-3,y+3,UI_COL_BLACK);
        bg(x,y,1,1,UI_COL_WHITE);
    }
    bool moveFirstBoxPoint(PathPanel &s,bool (*cancel)()) const {
        const auto &w=s.nav.plot;
        const int x=X+w.cx,y=Y+w.cy,px=s.boxX,py=s.boxY;
        // A full repaint (error, reentry, forced redraw, other charts) must
        // continue through chart() and refresh or discard this saved cross.
        if (!s.boxValid || !s.show || w.page!=T::First || s.notice!=Notice::None ||
            !interiorCross(x,y) || (cancel && cancel())) return false;
        if (x==px && y==py) return true;
        d->resetClip();d->beginFrame();
        d->setClip(px-3,py-3,px+3,py+3);
        {
            UI_Display::RasterBatch ink(*d);
            crossPixels(px,py,[&](int i,int u,int v){ink.point(u,v,s.boxUnder[i]);});
        }
        d->resetClip();
        saveCross(s,x,y);
        drawCross(x,y);
        d->endFrame();
        return true;
    }
    void boxOverlay(const track::Session &w) const {
        const int u=X+w.cx,v=Y+w.cy;
        if (w.page==T::Last) {
            const int a=X+w.x0,b=Y+w.y0;
            const int left=u<a?u:a,top=v<b?v:b;
            d->draw_rect(left,top,1+abs(a-u),1+abs(b-v),UI_COL_MUTED,-1);
            bg(a-1,b-1,3,3,UI_COL_INK);
        }
        drawCross(u,v);
        const char *confirm=w.page==T::Last?UI_TR("Zoom","放大"):UI_TR("Pick","定点");
        softbar(UI_TR("Edit","编辑"),"",confirm,"",confirm,UI_TR("Back","返回"));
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
        softbar(UI_TR("Edit","编辑"),UI_TR("Chart","曲线"),UI_TR("Box","框选"),w.drawTangent?UI_TR("Point","描点"):UI_TR("Slope","斜率"),UI_TR("Copy","复制"),UI_TR("Back","返回"));
    }
    void info(const PathPanel &s) const {
        const auto &n=s.nav;
        const auto &z=n.plot.totals;
        char amount[32];
        for (int i=0;i<2;++i) {
            const int ry=UI_CONTENT_Y+6+i*34;
            const bool selected=n.area==i;
            if (selected) UI_Chrome::rowFocus(d,4,ry,248,30,true);
            label(12,ry+3,140,i?UI_TR("Signed area","有向面积"):UI_TR("Path length","曲线长度"),UI_COL_SECONDARY);
            const bool ok=!i || z.closed;
            if (ok) calc_decimal::format(amount,i?z.area:z.length,9);
            label(12,ry+14,232,ok?amount:UI_TR("Open curve","未闭合"),UI_COL_INK,12);
        }
        if (s.notice!=Notice::None)
            formNotice(noticeText(s.notice),s.notice!=Notice::Copied);
        else
            formNotice(z.closed?UI_TR("Oriented loop area (two-grid estimate)","有向面积（两种步长估算）"):
                                UI_TR("Area requires a closed curve","仅闭合曲线可算面积"),false);
        softbar(UI_TR("Edit","编辑"),UI_TR("Chart","曲线"),"",z.closed?UI_TR("Swap","切换"):"",UI_TR("Copy","复制"),UI_TR("Back","返回"));
    }
    void chart(PathPanel &s,bool sh,bool (*cancel)(),const track::GridTicks &grid) const {
        auto &n=s.nav;
        const auto &w=n.plot;
        if (w.page==T::Info) {info(s);return;}
        d->setClip(X,Y,X+W-1,Y+H-1);
        track::Status status=track::Status::OK;
        {
            UI_Display::RasterBatch ink(*d);
            axes(ink,w.view,grid);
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
        if (w.picking()) {
            const int x=X+w.cx,y=Y+w.cy;
            if (!sh && w.page==T::First && s.notice==Notice::None && interiorCross(x,y))
                saveCross(s,x,y);
            boxOverlay(w);
        }
        else if (w.page==T::Trace) traceOverlay(w);
        else {
            const auto &m=w.stats;
            if (s.notice==Notice::None) {
                if (!m.segments) chartToast(UI_TR("Off view  (F5: Fit)","图形不在窗口内，F5 重置"));
                else if (m.omitted || m.bad) chartToast(UI_TR("Gaps possible","曲线可能有断点"));
            }
            const char *keys[]={UI_TR("Edit","编辑"),UI_TR("Trace","追踪"),UI_TR("Box","框选"),UI_TR("Stats","统计"),sh?UI_TR("Mesh","精度"):UI_TR("Fit","重置"),UI_TR("Back","返回")};
            UI_SoftBar::paint(d,keys,-1,sh);
        }
        if (s.notice!=Notice::None) chartToast(noticeText(s.notice));
    }
    void render(PathPanel &s,bool sh,bool (*cancel)()) const {
        s.boxValid=false;
        d->resetClip();d->beginFrame();
        const auto &w=s.nav.plot;
        // One decimal grid calculation for the header and both raster axes.
        const auto grid=s.show && w.page!=T::Info ? w.view.gridTicks(16) : track::GridTicks{};
        plotTopBar(s,sh,grid.x.step);
        bg(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
        if (s.show) chart(s,sh,cancel,grid);
        else form(s,sh);
        d->resetClip();d->endFrame();
    }
};
} // namespace study
