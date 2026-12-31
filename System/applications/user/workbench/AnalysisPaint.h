#pragma once
#include "AnalysisUI.h"

// Rendering the cached small samples does not solve the model again. Only
// the selected readout evaluates the exact frequency or sampled-gain roots.
namespace study { namespace analysispaint {
using namespace analysis;
inline const char *name(analysis::Mode m) {
    switch(m) {
    case Gain:return UI_TR("Bode gain","波特幅值");
    case Phase:return UI_TR("Bode phase","波特相位");
    case Nyquist:return UI_TR("Nyquist","奈奎斯特");
    case Locus:return UI_TR("Root locus","根轨迹");
    case Step:return UI_TR("Step response","阶跃响应");
    case PoleZero:return UI_TR("Poles / zeros","极点与零点");
    case Margins:return UI_TR("GM / PM","增益与相位裕度");
    case Bode:return UI_TR("Bode pair","波特双图");
    default:return "";
    }
}
inline const char *modeName(analysis::Mode mode,bool tuned) {
    if(!tuned) {
        if(mode==Step)return UI_TR("H(s) step","H(s)阶跃");
        if(mode==PoleZero)return UI_TR("H(s) poles/zeros","H(s)极零点");
        return name(mode);
    }
    switch(mode) {
    case Step:return UI_TR("Closed step T","闭环阶跃");
    case PoleZero:return UI_TR("Closed P/Z","闭环极零点");
    case Margins:return UI_TR("Loop GM / PM","开环裕度");
    case Bode:return UI_TR("Loop Bode","开环波特图");
    case Gain:return UI_TR("Loop gain","开环幅值");
    case Phase:return UI_TR("Loop phase","开环相位");
    case Nyquist:return UI_TR("Loop Nyquist","开环奈奎斯特");
    default:return name(mode);
    }
}
inline const char *resultName(const State &v){
    if(v.linked()&&!v.tuned&&v.mode==Margins)return UI_TR("L=H margins","假设开环裕度");
    return modeName(v.mode,v.tuned);
}
template<class P> inline void coefficients(const P &p,const State &v,bool sh) {
    using R=UI_Chrome::FullRows;
    p.aligned(8,R::at(0),240,16,v.linked()?UI_TR("Derived H = N/D (read-only)","计算模型 H=N/D（只读）"):UI_TR("H(s)=N(s)/D(s), descending powers","H(s)=N(s)/D(s)，降幂"),UI_COL_INK);
    for(unsigned j=0;j<4;++j) {
        const int x=27+j*55;
        char power[6];snprintf(power,sizeof(power),j==3?"1":"s^%u",3-j);
        p.center(x,R::glyph(1,8),53,power,UI_COL_SECONDARY);
        for(unsigned r=0;r<2;++r) {
            const int y=R::at(2+r);
            const bool focus=r==v.row&&3-j==v.col;
            const char *field=v.text[r][3-j];
            UI_Chrome::rowFocus(p.d,x,y,53,16,focus);
            p.center(x+1,R::glyph(2+r,8),51,strlen(field)>8?"...":*field?field:"0",UI_COL_INK);
        }
    }
    p.aligned(8,R::at(2),17,16,"N",UI_COL_HELP);p.aligned(8,R::at(3),17,16,"D",UI_COL_HELP);
    p.d->draw_hline(7,248,R::at(4)-1,UI_COL_RULE);
    char title[18];snprintf(title,sizeof(title),"%c[s^%u]",v.row?'D':'N',v.col);
    p.aligned(8,R::at(4),62,16,title,UI_COL_HELP);
    p.aligned(72,R::at(4),177,16,*v.text[v.row][v.col]?v.text[v.row][v.col]:"0",UI_COL_INK,12);
    sys::Model m;const bool valid=v.read(m);
    if(!valid)p.hint(UI_TR("Real proper ratio; denominator nonzero","实系数，分母非零且阶数不低于分子"),true);
    else if(v.linked())p.hint(UI_TR("Rounded display, exact row copy","显示舍入，复制完整系数"));
    p.softbar(v.linked()?"":UI_TR("Import","导入"),UI_TR("Copy","复制"),UI_TR("Plot","绘图"),
              v.linked()?(sh?"":UI_TR("Range","范围")):sh?UI_TR("Last","上次"):UI_TR("Range","范围"),
              UI_TR("Modes","模式"),v.linked()?UI_TR("Params","参数"):UI_TR("Back","返回"),sh);
}
template<class P> inline void coefficientImport(const P &p,const State &v){
    using R=UI_Chrome::FullRows;
    const char *const names[]={UI_TR("Clipboard","剪贴板"),UI_TR("Last Calc result","Calc最近结果")};
    for(unsigned i=0;i<2;++i)UI_Chrome::listRow(p.d,5,R::at(i),246,16,v.field==i,char('1'+i),names[i]);
    p.aligned(9,R::at(3),240,16,v.row?UI_TR("Destination: denominator D","目标：分母D"):UI_TR("Destination: numerator N","目标：分子N"),UI_COL_HELP,12);
    p.aligned(9,R::at(4),240,16,UI_TR("Descending list; omitted terms = 0","降幂列表，缺项填0"),UI_COL_HELP);
    p.softbar("","","","",UI_TR("Import","导入"),UI_TR("Cancel","取消"));
}
template<class P> inline void windows(const P &p,const State &v) {
    using R=UI_Chrome::FullRows;
    p.aligned(8,R::at(0),240,16,UI_TR("Shared analysis ranges","分析范围"),UI_COL_INK,12);
    const char *const labels[]={"w min rad/s","w max rad/s","T s",v.linked()?"Kf max":"K max"};
    for(unsigned i=0;i<4;++i) {
        const int y=R::at(i+1);
        UI_Chrome::rowFocus(p.d,5,y,246,16,i==v.field);
        p.aligned(9,y,100,16,labels[i],UI_COL_HELP);
        p.aligned(113,y,135,16,*v.window[i]?v.window[i]:"0",UI_COL_INK,12);
    }
    p.hint(UI_TR("1e-6..1e6; w min < w max","范围1e-6至1e6，频率下限<上限"));
    p.softbar(UI_TR("Default","默认"),UI_TR("Wide","宽范围"),v.linked()?UI_TR("Params","参数"):UI_TR("Fields","系数"),"",UI_TR("Apply","应用"),UI_TR("Back","返回"));
}
struct AnalysisMenuCtx { const State *v; };
inline const char *analysisMenuLabel(void *vp,unsigned i,char *,size_t){
    const auto &v=*static_cast<const AnalysisMenuCtx*>(vp)->v;
    return i==Count?UI_TR("Loop tuning","反馈整定"):
        v.tuned?modeName(analysis::Mode(i),true):v.linked()&&i==Margins?UI_TR("L=H margins","假设开环裕度"):name(analysis::Mode(i));
}
inline const char *analysisMenuDesc(void *,unsigned i,char *,size_t){
    static constexpr const char *const descEn[]={
        "Magnitude response 20 log10|H(jw)|",
        "Phase response arg H(jw) (deg)",
        "Complex contour Re/Im & (-1,0)",
        "Closed-loop roots as K varies",
        "Unit step time response y(t)",
        "Denominator poles & numerator zeros",
        "Gain and phase crossover margins",
        "Unity negative feedback gain K",
        "Two axes, same frequency and cursor"
    };
    static constexpr const char *const descZh[]={
        "\x1f" "幅频响应 20log10|H(jw)| (dB)",
        "\x1f" "相频响应 arg H(jw) (deg)",
        "\x1f" "复平面轨迹与 (-1,0) 点",
        "\x1f" "增益 K 变化时的闭环根轨迹",
        "\x1f" "单位阶跃时域响应 y(t)",
        "\x1f" "分母极点与分子零点分布",
        "\x1f" "幅值裕度 GM 与相位裕度 PM",
        "\x1f" "单位负反馈环路增益 K 整定",
        "\x1f" "同频光标，独立dB和相位轴"
    };
    const auto *desc=ui_language_zh?descZh:descEn;
    return desc[i];
}
template<class P> inline void menu(const P &p,const State &v,int previous=-1) {
    AnalysisMenuCtx ctx{&v};
    datum::MenuSource src{};
    src.count=menuCount;
    src.layout=datum::MenuLayout::TwoCol;
    src.numbered=true;
    src.ctx=&ctx;
    src.labelFn=analysisMenuLabel;
    src.descFn=analysisMenuDesc;
    datum::StandardMenu::draw(p.d,src,v.menu,previous,false);
    if(previous>=0)return;
    p.softbar(v.linked()?UI_TR("Params","参数"):UI_TR("Fields","系数"),UI_TR("Range","范围"),
              UI_TR("Probe","工作点"),v.linked()?UI_TR("Model","模型"):UI_TR("Preset","预设"),
              UI_TR("Open","打开"),v.linked()?UI_TR("Params","参数"):UI_TR("Back","返回"));
}
template<class P> inline void tuning(const P &p,const State &v) {
    using R=UI_Chrome::FullRows;
    p.aligned(8,R::at(0),240,16,v.linked()?UI_TR("Assumed unit negative feedback","假设单位负反馈"):UI_TR("Unit negative feedback","单位负反馈"),UI_COL_INK,12);
    p.aligned(8,R::at(1),240,16,v.linked()?"L=Kf N/D; T=Kf N/(D+Kf N)":"L = K N/D;  T = K N/(D+KN)",UI_COL_HELP);
    UI_Chrome::rowFocus(p.d,5,R::at(2),246,16,true);
    p.aligned(9,R::at(2),100,16,v.linked()?"Kf 0..1e12":"K 0..1e12",UI_COL_HELP);
    p.aligned(113,R::at(2),135,16,*v.gainText?v.gainText:"0",UI_COL_INK,12);
    sys::Model loop,closed;
    if(v.feedback(loop,closed)) {
        auto status=State::verdict(closed);
        p.aligned(9,R::at(3),100,16,v.linked()?"D+KfN":"D+KN",UI_COL_HELP);
        p.aligned(113,R::at(3),135,16,status==State::Hurwitz?UI_TR("Hurwitz","严格稳定多项式"):
            status==State::NotHurwitz?UI_TR("Not Hurwitz","非严格稳定"):
            UI_TR("Boundary / uncertain","边界或不确定"),UI_COL_INK,12);
        if(status==State::Hurwitz&&closed.a[0]!=0) {
            p.aligned(9,R::at(4),100,16,"T(0)",UI_COL_HELP);
            engpaint::value(p,113,R::glyph(4,12),135,closed.b[0]/closed.a[0],"",12);
        }
        p.aligned(9,R::at(5),240,16,v.linked()?UI_TR("Kf scales L; margins of L","Kf环路增益，裕度取开环"):UI_TR("Uncancelled D+KN; margins of L","D+KN不约消；裕度取开环"),UI_COL_HELP);
    } else p.hint(UI_TR("Invalid K/model (incl. singular loop)","K或模型无效（含奇异反馈）"),true);
    p.softbar(v.linked()?UI_TR("Params","参数"):UI_TR("Fields","系数"),UI_TR("GM/PM","裕度"),UI_TR("Step","阶跃"),UI_TR("Poles","极点"),UI_TR("Bode","波特"),UI_TR("Back","返回"));
}
template<class P> inline void probe(const P &p,const State &v){
    using R=UI_Chrome::FullRows;
    UI_Chrome::rowFocus(p.d,5,R::at(0),246,16,v.probeFocus==0);
    p.aligned(9,R::at(0),100,16,v.linked()?"Kf":"K",UI_COL_HELP);
    p.aligned(113,R::at(0),135,16,*v.probeGain?v.probeGain:"_",UI_COL_INK,12);
    UI_Chrome::rowFocus(p.d,5,R::at(1),246,16,v.probeFocus==1);
    p.aligned(9,R::at(1),100,16,v.probeManual?UI_TR("t s (edit)","t s 手动"):UI_TR("t s (auto)","t s 默认"),UI_COL_HELP);
    p.aligned(113,R::at(1),135,16,*v.probeTime?v.probeTime:"_",UI_COL_INK,12);
    p.aligned(9,R::at(2),12,16,v.probePick?">":"",UI_COL_INK);
    p.aligned(24,R::at(2),86,16,UI_TR("PM deg","相位裕度"),UI_COL_HELP);
    p.aligned(24,R::at(3),86,16,UI_TR("w rad/s","交越频率"),UI_COL_HELP);
    if(v.probeLoopOK&&v.probePMState==1) {
        engpaint::value(p,113,R::glyph(2,12),135,v.probePM,"",12);
        engpaint::value(p,113,R::glyph(3,12),135,v.probeW,"",12);
    }else{
        p.aligned(113,R::at(2),135,16,v.probeLoopOK&&v.probePMState==0?UI_TR("No crossing","无有限交越"):
            v.probeLoopOK&&v.probePMState==2?UI_TR("Multiple","多交越"):UI_TR("Uncertain","不确定"),UI_COL_HELP);
        p.aligned(113,R::at(3),135,16,"--",UI_COL_HELP);
    }
    p.aligned(9,R::at(4),12,16,v.probePick?"":">",UI_COL_INK);
    p.aligned(24,R::at(4),86,16,UI_TR("Closed y(t)","闭环 y(t)"),UI_COL_HELP);
    if(v.probeStepOK)engpaint::value(p,113,R::glyph(4,12),135,v.probeStep,"",12);
    else p.aligned(113,R::at(4),135,16,"--",UI_COL_HELP);
    if(!v.probeLoopOK||!v.probeTimeOK||!v.probeStepOK)
        p.hint(!v.probeLoopOK?UI_TR("Invalid model or K","模型或增益无效"):
            !v.probeTimeOK?UI_TR("Time 0..1e6 s","时间范围0至1e6秒"):
            UI_TR("Step point unresolved","阶跃读数不确定"),true);
    double selected;const bool available=v.probeValue(selected);
    p.softbar(UI_TR("Step","阶跃"),"PM",UI_TR("Views","视图"),UI_TR("Auto t","默认t"),
              available?UI_TR("Insert","插入"):"",UI_TR("Cancel","取消"));
}
// Preserve the full typed value in the editable tuning field. In narrow
// result tags, mark rounding explicitly rather than clipping an exponent.
template<class P> inline void gainTag(const P &p,int x,int y,int w,const State &v) {
    const int prefix=v.linked()?24:18;
    const bool fits=strlen(v.gainText)*6<=unsigned(w-prefix);
    p.label(x,y,prefix-2,v.linked()?(fits?"Kf=":"Kf~"):(fits?"K=":"K~"),UI_COL_HELP);
    if(fits)p.label(x+prefix,y,w-prefix,v.gainText,UI_COL_HELP);
    else {
        double k;
        if(parseDecimal(v.gainText,k))engpaint::value(p,x+prefix,y,w-prefix,k);
    }
}
constexpr int x0=PlotLayout::left,y0=PlotLayout::top;
template<class P> inline void saveMarker(const P &p,const State &v,Point a) {
    auto &o=v.overlay;
    if(a.x==255||o.count>=3)return;
    const unsigned j=o.count++;o.at[j]=a;
    for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)
        o.pixels[j][(dy+1)*3+dx+1]=p.d->pixelAt(x0+a.x+dx,y0+a.y+dy);
}
template<class P> inline void paintMarker(const P &p,const State &v) {
    auto &o=v.overlay;o.count=0;
    o.point=v.point;o.rootPick=v.rootPick;o.mode=v.mode;o.zh=ui_language_zh;o.height=uint8_t(v.layout().h);
    const Cache &c=v.cache; const Bounds &b=c.box;
    unsigned rootIndex[3]={};
    if(v.mode==Locus) {
        for(unsigned j=0;j<3;++j) {
            const Point a=c.roots[v.point][j];
            if(a.x!=255){rootIndex[o.count]=j;saveMarker(p,v,a);}
        }
    } else if(v.mode==Step)saveMarker(p,v,{b.x(v.abscissa(v.point)),b.y(c.step[v.point],o.height)});
    else if(v.mode==Bode){
        const auto &bode=c.bode;const uint8_t x=State::bodeX(v.point),g=bode.gainY[v.point],q=bode.phaseY[v.point];
        if(g!=255)saveMarker(p,v,{x,g});
        if(q!=255)saveMarker(p,v,{x,uint8_t(bodePhaseDy+q)});
    } else saveMarker(p,v,c.points[v.point]);
    // Capture all backing pixels before drawing any overlapping root markers.
    for(unsigned j=0;j<o.count;++j) {
        const auto a=o.at[j];
        p.d->draw_box(x0+a.x-1,y0+a.y-1,x0+a.x+1,y0+a.y+1,-1,
            v.mode==Locus&&rootIndex[j]!=v.rootPick?UI_COL_HELP:UI_COL_INK);
    }
    // Keep the Nyquist critical cross above the selected marker as before.
    if(v.mode==Nyquist) {
        const int xx=x0+b.x(-1),yy=y0+b.y(0,o.height);
        if(o.count&&abs(int(o.at[0].x)+x0-xx)<=3&&abs(int(o.at[0].y)+y0-yy)<=3) {
            p.d->draw_hline(xx-2,xx+2,yy,UI_COL_INK);
            p.d->draw_vline(xx,yy-2,yy+2,UI_COL_INK);
        }
    }
    o.valid=true;
}
template<class P> inline void eraseMarker(const P &p,const State &v) {
    const auto &o=v.overlay;
    for(unsigned j=0;j<o.count;++j) {
        const auto a=o.at[j];
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)
            p.d->draw_point(x0+a.x+dx,y0+a.y+dy,o.pixels[j][(dy+1)*3+dx+1]);
    }
}
template<class P> inline void readout(const P &p,const State &v) {
    const int y=v.readY();
    if(v.mode==Bode){
        const double w=v.abscissa(v.point);double db,deg;
        const bool ok=v.bodeAt(w,db,deg);
        p.label(7,y,12,"w",UI_COL_HELP);
        engpaint::value(p,20,y,70,w);
        p.label(94,y,14,"dB",UI_COL_HELP);
        p.label(168,y,19,"deg",UI_COL_HELP);
        if(ok){engpaint::value(p,110,y,52,db);engpaint::value(p,190,y,59,deg);}
        else {p.label(110,y,52,"--");p.label(190,y,59,"--");}
        return;
    }
    const bool plane=v.mode==Locus||v.mode==Nyquist;
    double a,z;bool pair;
    bool ok=v.value(a,z,pair);
    if(plane) {
        p.label(7,y,20,v.mode==Locus?(v.linked()?"Kf":"K"):"w",UI_COL_HELP);
        engpaint::value(p,27,y,62,v.abscissa(v.point));
        if(v.mode==Locus) {
            char n[6];snprintf(n,sizeof(n),"#%u",v.rootPick+1);p.label(90,y,17,n);
        }
        if(ok) {
            engpaint::value(p,110,y,63,a);engpaint::value(p,184,y,64,z);
        } else p.label(110,y,138,"--");
    } else {
        p.label(7,y,23,v.mode==Step?"t":"w",UI_COL_HELP);
        engpaint::value(p,31,y,80,v.abscissa(v.point));
        p.label(126,y,30,v.mode==Step?"y":v.mode==Gain?"dB":"deg",UI_COL_HELP);
        if(ok)engpaint::value(p,160,y,89,a);
        else p.label(160,y,89,"--");
    }
}
template<class P> inline void plot(const P &p,const State &v) {
    const auto layout=v.layout();const int h=layout.h,axisY=layout.axisY();
    const Cache &c=v.cache; const Bounds &b=c.box;
    p.label(8,14,145,resultName(v),UI_COL_INK,12);
    if(v.tuned&&v.mode!=Locus) gainTag(p,151,17,97,v);
    else p.label(157,17,91,v.mode==Gain?"dB / log w":v.mode==Phase?"deg wrap / logw":v.mode==Step?"y(t), t(s)":v.mode==Locus?(v.linked()?"D(s)+KfN(s)":"D(s)+KN(s)"):"H(jw), Re/Im",UI_COL_HELP);
    if(!v.ready||!c.valid) {
        p.center(5,45,246,!v.ready?UI_TR("Invalid transfer function","无效传递函数"):UI_TR("Unresolved numeric range","当前范围数值不可靠"),UI_COL_INK,12);
        p.center(5,65,246,UI_TR("Edit fields or adjust range","修改系数或缩小范围"),UI_COL_SECONDARY,12);
        return;
    }
    p.d->draw_box(x0,y0,x0+plotW,y0+h,UI_COL_RULE,-1);
    engpaint::value(p,5,y0+3,50,b.y1);
    engpaint::value(p,5,y0+h-8,50,b.y0);
    // Frequency bounds already use log10(w). Mark a bounded number
    // of true decade lines, not linearly spaced raw frequencies. No
    // extra transfer evaluations, sample buffers, pow() or log().
    if(v.mode==Gain||v.mode==Phase) {
        int first=int(ceil(b.x0)),last=int(floor(b.x1));
        const int step=last-first>5?(last-first+3)/4:1;
        for(int e=first;e<=last;e+=step) {
            const int xx=x0+b.x(double(e));
            if(xx>x0+3&&xx<x0+plotW-3)p.d->draw_vline(xx,y0+1,y0+h-1,UI_COL_RULE);
        }
    }
    if(b.y0<=0&&b.y1>=0)p.d->draw_hline(x0,x0+plotW,y0+b.y(0,h),UI_COL_RULE);
    const bool plane=v.mode==Locus||v.mode==Nyquist;
    if(plane&&b.x0<=0&&b.x1>=0)p.d->draw_vline(x0+b.x(0),y0,y0+h,UI_COL_RULE);
    const auto line=[&](Point a,Point z,int color) {
        if(a.x!=255&&z.x!=255)p.d->draw_line(x0+a.x,y0+a.y,x0+z.x,y0+z.y,color);
    };
    if(v.mode==Locus) {
        for(unsigned i=0;i<locusSamples;++i)for(unsigned j=0;j<3;++j) {
            Point a=c.roots[i][j];if(a.x==255)continue;
            p.d->draw_hline(x0+a.x,x0+a.x,y0+a.y,UI_COL_INK);
        }
    } else if(v.mode==Step) {
        for(unsigned i=1;i<samples;++i)
            line({b.x(v.abscissa(i-1)),b.y(c.step[i-1],h)},{b.x(v.abscissa(i)),b.y(c.step[i],h)},UI_COL_INK);
    } else if(v.mode==Nyquist) {
        // Sample points, not a claimed continuous contour or winding.
        // Include isolated samples rather than joining across singularities.
        for(unsigned j=0;j<samples;++j){Point q=c.points[j];if(q.x!=255){
            p.d->draw_hline(x0+q.x,x0+q.x,y0+q.y,UI_COL_INK);
            p.d->draw_hline(x0+q.x,x0+q.x,y0+h-q.y,UI_COL_HELP);
        }}
        const int xx=x0+b.x(-1),yy=y0+b.y(0,h);
        p.d->draw_hline(xx-2,xx+2,yy,UI_COL_INK);
        p.d->draw_vline(xx,yy-2,yy+2,UI_COL_INK);
    } else {
        for(unsigned i=1;i<samples;++i) {
            Point a=c.points[i-1],z=c.points[i];
            if(a.x==255||z.x==255||v.breakBefore(i))continue;
            if(v.mode!=Phase||abs(int(a.y)-int(z.y))<h/2)line(a,z,UI_COL_INK);
        }
    }
    // Use the unused left scale gutter for real legends, not a permanent
    // footer. Nyquist's negative-frequency mirror uses the exact gray ink
    // shown here. The root-switch hint applies only to a multi-root model.
    if(v.mode==Nyquist){
        const int mid=y0+h/2;
        p.d->draw_hline(6,16,mid-5,UI_COL_INK);p.label(20,mid-9,31,"+w",UI_COL_INK);
        p.d->draw_hline(6,16,mid+6,UI_COL_HELP);p.label(20,mid+2,31,"-w",UI_COL_HELP);
    }else if(v.mode==Locus&&sys::order(v.model.a)>1){
        const int mid=y0+h/2;
        p.label(5,mid-10,47,"MATH",UI_COL_HELP);
        p.label(5,mid+3,47,UI_TR("Root","选根"),UI_COL_HELP);
    }
    paintMarker(p,v);
    engpaint::axisValue(p,x0,axisY,86,plane?b.x0:c.lo,false);
    engpaint::axisValue(p,x0+plotW,axisY,80,plane?b.x1:c.hi,true);
    if(plane)p.label(7,axisY,48,"Re auto",UI_COL_SECONDARY);
    else p.label(7,axisY,45,v.mode==Step?"t s":"w rad/s",UI_COL_SECONDARY);
    readout(p,v);
}
// Same x geometry for two genuinely separate y axes. Margins are from the
// analytical model, not inferred by visually interpolating the 61 samples.
template<class P> inline void bodeMargin(const P &p,int x,const sys::CrossSet &cross,bool complete) {
    if(cross.continuum)p.label(x,bodeMarginY,75,UI_TR("Continuum","连续"),UI_COL_HELP);
    else if(cross.uncertain||(cross.count==1&&!complete))
        p.label(x,bodeMarginY,75,"?",UI_COL_HELP);
    else if(cross.count==0)p.label(x,bodeMarginY,75,UI_TR("None","无"),UI_COL_HELP);
    else if(cross.count==1)engpaint::value(p,x,bodeMarginY,75,cross.cross[0].margin);
    else {
        char text[16];snprintf(text,sizeof(text),UI_TR("%d crossings","%d处交越"),cross.count);
        p.label(x,bodeMarginY,75,text,UI_COL_HELP);
    }
}
template<class P> __attribute__((noinline)) void bodePlot(const P &p,const State &v) {
    constexpr int h=bodeBandH,py=y0+bodePhaseDy;
    p.label(8,14,139,resultName(v),UI_COL_INK,12);
    if(v.tuned)gainTag(p,163,17,85,v);
    else p.label(137,17,112,"deg wrap +/-180",UI_COL_HELP);
    const Cache &c=v.cache;const auto &b=c.box;
    if(!v.ready||!c.valid){
        p.center(5,45,246,!v.ready?UI_TR("Invalid transfer function","无效传递函数"):
            UI_TR("Unresolved numeric range","当前范围数值不可靠"),UI_COL_INK,12);
        p.center(5,65,246,UI_TR("Edit fields or adjust range","修改系数或缩小范围"),UI_COL_SECONDARY,12);
        return;
    }
    p.d->draw_box(x0,y0,x0+plotW,y0+h,UI_COL_RULE,-1);
    p.d->draw_box(x0,py,x0+plotW,py+h,UI_COL_RULE,-1);
    engpaint::value(p,5,y0,50,b.y1);
    engpaint::value(p,5,y0+16,50,b.y0);
    p.label(27,y0+8,25,"dB",UI_COL_HELP);
    p.label(5,py,27,"+180",UI_COL_HELP);
    p.label(5,py+16,27,"-180",UI_COL_HELP);
    p.label(27,py+8,27,v.tuned?"wrap":"deg",UI_COL_HELP);
    const int first=int(ceil(b.x0)),last=int(floor(b.x1));
    const int step=last-first>5?(last-first+3)/4:1;
    for(int e=first;e<=last;e+=step){
        const int x=x0+b.x(double(e));
        if(x>x0+3&&x<x0+plotW-3){
            p.d->draw_vline(x,y0+1,y0+h-1,UI_COL_RULE);
            p.d->draw_vline(x,py+1,py+h-1,UI_COL_RULE);
        }
    }
    p.d->draw_hline(x0,x0+plotW,y0+b.y(0.,h),UI_COL_RULE);
    p.d->draw_hline(x0,x0+plotW,py+h-Bounds::pixel(0.,-180.,180.,h),UI_COL_RULE);
    const auto &coords=c.bode;
    for(unsigned i=1;i<samples;++i){
        const int x=x0+State::bodeX(i-1),z=x0+State::bodeX(i);
        if(v.breakBefore(i)||coords.gainY[i-1]==255||coords.gainY[i]==255)continue;
        p.d->draw_line(x,y0+coords.gainY[i-1],z,y0+coords.gainY[i],UI_COL_INK);
        if(!((coords.phaseWrap[i/8]>>(i%8))&1u))
            p.d->draw_line(x,py+coords.phaseY[i-1],z,py+coords.phaseY[i],UI_COL_INK);
    }
    paintMarker(p,v);
    p.label(5,bodeAxisY,46,"rad/s",UI_COL_SECONDARY);
    engpaint::axisValue(p,x0,bodeAxisY,72,c.lo,false);
    engpaint::axisValue(p,x0+plotW,bodeAxisY,72,c.hi,true);
    if(c.gaps)p.center(115,bodeAxisY-1,74,UI_TR("Gaps","断点"),UI_COL_INK); // Han ink stays above the cursor band.
    readout(p,v);
    const auto &m=v.marginData();
    p.label(7,bodeMarginY,40,"PM deg",UI_COL_HELP);
    bodeMargin(p,49,m.gainCross,m.complete);
    p.label(130,bodeMarginY,37,"GM dB",UI_COL_HELP);
    bodeMargin(p,170,m.phaseCross,m.complete);
}
template<class P> inline void bodeSoftbar(const P &p,const State &v,bool sh,bool sourceReturn) {
    const bool exportable=sh&&v.sweepAvailable();
    const bool canInsert=v.ready&&v.cache.valid&&v.cache.bode.gainY[v.point]!=255;
    p.softbar(exportable?UI_TR("Data","数据"):UI_TR("Gain","幅值"),
        exportable?"CSV":UI_TR("Phase","相位"),UI_TR("GM/PM","裕度"),
        sh?UI_TR("At","定值"):UI_TR("Range","范围"),canInsert?UI_TR("Insert","插入"):"",
        sourceReturn?UI_TR("Params","参数"):UI_TR("Back","返回"),sh);
}
// Repaint only the old/new tiny marker patches and readout band. If a
// move crosses an undefined frequency, also update the Insert affordance.
// requires the matching last-painted overlay, as certified by Calc dirty mask.
template<class P> inline bool moveCursor(const P &p,const State &v,unsigned previous,bool sourceReturn) {
    if(!v.overlayMatches(previous,ui_language_zh))return false;
    if(previous==v.cursorCode())return true;
    p.d->resetClip();
    p.d->beginFrame();eraseMarker(p,v);paintMarker(p,v);p.d->endFrame();
    p.d->beginFrame();p.bg(0,v.readY(),256,8,UI_COL_WHITE);readout(p,v);p.d->endFrame();
    if(v.mode==Bode){
        const auto &g=v.cache.bode.gainY;
        if((g[previous%256]==255)!=(g[v.point]==255))bodeSoftbar(p,v,false,sourceReturn);
    }
    return true;
}
template<class P> inline void list(const P &p,const State &v) {
    p.label(8,17,153,resultName(v),UI_COL_INK,12);
    if(!v.ready||!v.cache.valid) {p.center(5,52,246,UI_TR("Invalid transfer function","无效传递函数"),UI_COL_INK,12);return;}
    const unsigned n=v.listCount();
    if(v.tuned)gainTag(p,167,19,81,v);
    if(v.mode==Margins)p.label(8,33,240,"w rad/s          PM(deg) / GM(dB)",UI_COL_HELP);
    else p.label(8,33,240,"               Re                 Im",UI_COL_HELP);
    if(!n) {
        p.center(8,53,240,v.mode==Margins?UI_TR("No finite crossing reported","未找到有限交越频率"):UI_TR("No roots reported","未找到零极点"),UI_COL_INK,12);
    }
    const unsigned top=v.point>=4?v.point-3:0;
    for(unsigned i=top;i<n&&i<top+4;++i) {
        const int y=45+(i-top)*13;
        UI_Chrome::rowFocus(p.d,5,y,246,13,i==v.point);
        if(v.mode==Margins) {
            const auto &m=v.marginData();
            bool pm=i<unsigned(m.gainCross.count);
            const auto &c=pm?m.gainCross.cross[i]:m.phaseCross.cross[i-m.gainCross.count];
            p.label(9,y+2,26,pm?"PM":"GM",UI_COL_HELP);
            engpaint::value(p,39,y+2,100,c.w);engpaint::value(p,153,y+2,95,c.margin);
        } else {
            unsigned np=v.cache.pz.pok?v.cache.pz.poles.count:0;
            bool pole=i<np;
            auto c=pole?v.cache.pz.poles.value[i]:v.cache.pz.zeros.value[i-np];
            p.label(9,y+2,26,pole?"P":"Z",UI_COL_HELP);
            engpaint::value(p,39,y+2,100,c.r);engpaint::value(p,153,y+2,95,c.i);
        }
    }
    if(!v.tuned&&v.mode==PoleZero&&v.cache.pz.pok&&v.cache.pz.zok) {
        char line[24];snprintf(line,sizeof(line),"P:%u  Z:%u",v.cache.pz.poles.count,v.cache.pz.zeros.count);
        p.label(165,20,83,line,UI_COL_HELP);
    }

}
template<class P>
#ifdef __GNUC__
__attribute__((noinline))
#endif
inline void poleZeroPlane(const P &p,const State &v) {
    constexpr int h=diagnosticH,axisY=y0+h+2,readY=axisY+9;
    p.label(8,14,142,resultName(v),UI_COL_INK,12);
    if(!v.ready||!v.cache.valid) {p.center(5,52,246,UI_TR("Invalid transfer function","无效传递函数"),UI_COL_INK,12);return;}
    const auto st=State::verdict(v.model);
    const char *badge=st==State::Hurwitz?UI_TR("Stable","稳定"):
                      st==State::NotHurwitz?UI_TR("Unstable","不稳定"):UI_TR("Boundary","边界");
    p.label(154,17,94,badge,st==State::NotHurwitz?UI_COL_INK:UI_COL_HELP);
    const unsigned np=v.cache.pz.pok?v.cache.pz.poles.count:0;
    const unsigned nz=v.cache.pz.zok?v.cache.pz.zeros.count:0;
    Bounds b;b.init();b.include(0,0);
    for(unsigned i=0;i<np;++i)b.include(v.cache.pz.poles.value[i].r,v.cache.pz.poles.value[i].i);
    for(unsigned i=0;i<nz;++i)b.include(v.cache.pz.zeros.value[i].r,v.cache.pz.zeros.value[i].i);
    const double dx=fmax((b.x1-b.x0)*0.15,0.5),dy=fmax((b.y1-b.y0)*0.15,0.5);
    b.x0-=dx;b.x1+=dx;b.y0-=dy;b.y1+=dy;
    p.d->draw_box(x0,y0,x0+plotW,y0+h,UI_COL_RULE,-1);
    engpaint::value(p,5,y0+3,50,b.y1);
    engpaint::value(p,5,y0+h-8,50,b.y0);
    p.label(5,y0+h/2-4,48,UI_TR("s-plane","s平面"),UI_COL_HELP);
    if(b.y0<=0&&b.y1>=0)p.d->draw_hline(x0,x0+plotW,y0+b.y(0,h),UI_COL_RULE);
    if(b.x0<=0&&b.x1>=0) {
        const int zx=x0+b.x(0);
        for(int yy=y0+1;yy<y0+h;yy+=2)p.d->draw_point(zx,yy,UI_COL_HELP);
    }
    const unsigned total=np+nz;
    for(unsigned i=0;i<total;++i) {
        const bool pole=i<np;
        const sys::Cx c=pole?v.cache.pz.poles.value[i]:v.cache.pz.zeros.value[i-np];
        if(!isfinite(c.r)||!isfinite(c.i))continue;
        const int px=x0+b.x(c.r),py=y0+b.y(c.i,h);
        if(pole) {
            p.d->draw_line(px-2,py-2,px+2,py+2,UI_COL_INK);
            p.d->draw_line(px-2,py+2,px+2,py-2,UI_COL_INK);
        } else {
            p.d->draw_hline(px-1,px+1,py-2,UI_COL_INK);
            p.d->draw_hline(px-1,px+1,py+2,UI_COL_INK);
            p.d->draw_vline(px-2,py-1,py+1,UI_COL_INK);
            p.d->draw_vline(px+2,py-1,py+1,UI_COL_INK);
        }
        if(i==v.point)p.d->draw_box(px-4,py-4,px+4,py+4,UI_COL_INK,-1);
    }
    engpaint::axisValue(p,x0,axisY,86,b.x0,false);
    engpaint::axisValue(p,x0+plotW,axisY,80,b.x1,true);
    p.label(7,axisY,48,"Re(s)",UI_COL_SECONDARY);
    if(total&&v.point<total) {
        const bool pole=v.point<np;
        const sys::Cx c=pole?v.cache.pz.poles.value[v.point]:v.cache.pz.zeros.value[v.point-np];
        char tag[8];snprintf(tag,sizeof(tag),"%c%u",pole?'P':'Z',pole?v.point+1:v.point-np+1);
        p.label(7,readY,24,tag,UI_COL_INK);
        p.label(32,readY,18,"Re",UI_COL_HELP);
        engpaint::value(p,52,readY,78,c.r);
        p.label(136,readY,18,"Im",UI_COL_HELP);
        engpaint::value(p,156,readY,92,c.i);
    }
}
template<class P> inline void queryNumber(const P &p,int x,int y,double v) {
    char raw[32];int digits=12;
    do {calc_decimal::format(raw,v,digits--);}while(strlen(raw)>27&&digits>1);
    p.label(x,y,166,strlen(raw)>27?"...":raw,UI_COL_INK,12);
}
template<class P> inline void query(const P &p,const State &v,bool sh) {
    p.label(8,17,132,resultName(v),UI_COL_INK,12);
    if(v.tuned&&v.mode!=Locus)gainTag(p,140,19,108,v);
    else p.label(140,19,65,UI_TR("At value","指定值"),UI_COL_HELP);
    p.d->draw_hline(8,247,31,UI_COL_RULE);
    UI_Chrome::rowFocus(p.d,5,36,246,20,true);
    const char *unit=v.mode==Step?"t (s)":v.mode==Locus?(v.linked()?"Kf":"K"):"w (rad/s)";
    p.label(11,42,78,unit,UI_COL_HELP);
    p.label(91,40,156,*v.queryText?v.queryText:"_",UI_COL_INK,12);
    double a,b;bool pair;
    const bool ok=v.queryValue(a,b,pair);
    const bool two=v.mode==Locus||v.mode==Nyquist||v.mode==Bode;
    p.label(8,61,70,v.mode==Bode?"dB":two?"Re":v.mode==Step?"y(t)":v.mode==Gain?"dB":"deg",UI_COL_HELP);
    if(ok) queryNumber(p,80,59,a);
    else p.label(80,59,166,"--",UI_COL_INK,12);
    if(two) {
        p.label(8,80,70,v.mode==Bode?"deg wrap":"Im",UI_COL_HELP);
        if(ok&&pair)queryNumber(p,80,78,b);
        else p.label(80,78,166,"--",UI_COL_INK,12);
        if(v.mode==Locus&&v.queryRoots) {
            char tag[10];snprintf(tag,sizeof(tag),"#%u/%u",v.queryRoot+1,v.queryRoots);
            p.label(207,19,41,tag,UI_COL_HELP);
        }
    } else p.label(8,80,240,UI_TR("Not rounded to the plot sample","不取图上的近邻采样点"),UI_COL_HELP);
    if(!v.queryInside())p.hint(UI_TR("Enter a value inside the plot range","输入图形范围内的数值"),true);
    else if(!ok)p.hint(UI_TR("Undefined / unresolved numerical value","数值无定义或不可靠"),true);
    else if(v.mode==Locus)p.hint(UI_TR("MATH: root; SH+): paste","MATH换根，SH+)粘贴"));
    else p.hint(UI_TR("Type value; SH+): paste numeric","输入数值，SH+)粘贴数值"));
    p.softbar("","","",sh?UI_TR("Last","上次"):"",v.mode==Bode&&!ok?"":UI_TR("Insert","插入"),UI_TR("Back","返回"),sh);
}
template<class P> inline void render(const P &p,const State &v,bool sh=false,bool sourceReturn=false) {
    if(v.view==Tune){tuning(p,v);return;}
    if(v.view==Probe){probe(p,v);return;}
    if(v.view==Coefficients){coefficients(p,v,sh);return;}
    if(v.view==CoefficientImport){coefficientImport(p,v);return;}
    if(v.view==Query){query(p,v,sh);return;}
    if(v.view==Window){windows(p,v);return;}
    if(v.view==Menu){menu(p,v);return;}
    if(v.mode==Bode){
        bodePlot(p,v);
        bodeSoftbar(p,v,sh,sourceReturn);
        return;
    }
    if(v.mode==PoleZero&&v.pzPlane)poleZeroPlane(p,v);else if(v.mode>=PoleZero)list(p,v);else plot(p,v);
    if(!v.ready||!v.cache.valid)p.hint(UI_TR("Model or range invalid","模型或范围无效"),true);
    else if(v.mode==Margins) {
        const auto &m=v.marginData();
        if(m.gainCross.continuum||m.phaseCross.continuum)
            p.hint(UI_TR("Continuous crossing; not unique","连续交越，裕度非唯一"),true);
        else if(!m.complete||m.gainCross.uncertain||m.phaseCross.uncertain)
            p.hint(UI_TR("Some crossings indeterminate","部分交越不确定"),true);
        else p.hint(v.linked()&&!v.tuned?UI_TR("L=H; w 1e-6..1e6; no verdict","假设L=H；频率1e-6至1e6"):UI_TR("w: 1e-6..1e6; no stability verdict","频率1e-6至1e6，不判稳定性"));
    }
    else if(v.mode==PoleZero) {
        if(!v.cache.pz.pok||!v.cache.pz.zok)
            p.hint(UI_TR("Some roots undefined / uncertain","部分极零点未定义或不确定"),true);
        else if(v.closedView())p.hint(v.linked()?UI_TR("P:D+KfN; Z:KfN; uncancelled","P为D+KfN根，Z为KfN根，未约去公因式"):UI_TR("P:D+KN; Z:KN; no cancellation","P为D+KN根，Z为KN根，未约去公因式"));
        else p.hint(UI_TR("P/D roots; Z/N roots, no cancellation","P为分母根，Z为分子根，未约去公因式"));
    }
    else if(v.cache.gaps)p.hint(v.mode==Locus?UI_TR("Missing root samples","部分根采样点缺失"):
        v.mode==Nyquist?UI_TR("Frequency band has gaps","频段采样有断点"):UI_TR("Some samples unavailable","部分采样点不可用"),true);
    // F1/F2 still cycle in the same order. Show the destination
    // rather than two generic navigation verbs. Shift export stays put.
    const char *const modes[]={UI_TR("Gain","幅值"),UI_TR("Phase","相位"),UI_TR("Nyq","奈奎"),
        UI_TR("Locus","根轨"),UI_TR("Step","阶跃"),UI_TR("P/Z","极零"),UI_TR("GM/PM","裕度")};
    const unsigned m=unsigned(v.mode);
    p.softbar(sh&&v.sweepAvailable()?UI_TR("Data","数据"):modes[(m+Count-1)%Count],sh&&v.sweepAvailable()?"CSV":modes[(m+1)%Count],UI_TR("Views","视图"),sh&&v.mode<PoleZero?UI_TR("At","定值"):UI_TR("Range","范围"),UI_TR("Insert","插入"),v.bodeDetails()?UI_TR("Bode","波特"):sourceReturn?UI_TR("Params","参数"):UI_TR("Back","返回"),sh);
}
} }
