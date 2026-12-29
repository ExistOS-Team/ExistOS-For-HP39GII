#pragma once
#include "DatumForm.h"

// Keep this renderer separate from the existing Lab pages and use the same
// Paint / Datum components. No new layout framework, fonts or dynamic buffers.
namespace study { namespace engpaint {
inline const char *formatValue(char (&line)[44],int w,double v,const char *suffix) {
    char raw[32];
    if (isfinite(v)) {
        int digits=7;
        do {calc_decimal::format(raw,v,digits);}
        while (digits>1 && (strlen(raw)+strlen(suffix))*6>unsigned(w) && --digits);
    }
    else strcpy(raw,v<0?"-inf":"--");
    snprintf(line,sizeof(line),"%s%s",raw,suffix);
    // A clipped exponent would turn an extreme value into a plausible
    // different number. Narrow axis labels yield to the full readout.
    return strlen(line)*6>unsigned(w)?"...":line;
}
template<class P> inline void value(const P &p,int x,int y,int w,double v,const char *suffix="",int font=8) {
    char line[44];p.label(x,y,w,formatValue(line,w,v,suffix),UI_COL_INK,font);
}
// The edge is the actual plot endpoint, not the start of a reserved
// text box. Account for the first/last native 5x8 glyph ink bearing so
// even a short "1" or a long scientific exponent anchors to that pixel.
// The original precision / whole-token fallback and width limit remain.
template<class P> inline void axisValue(const P &p,int edge,int y,int width,double v,bool right) {
    char line[44];const char *text=formatValue(line,width,v,"");
    const unsigned n=strlen(text);if(!n)return;
    const unsigned char ch=text[right?n-1:0];
    if(ch<32||ch>126)return;
    const unsigned char *glyph=VGA_Ascii_5x8+(ch-32U)*8U;
    unsigned mask=0;for(unsigned i=0;i<8;++i)mask|=glyph[i];
    int bearing=right?4:0;
    if(right){while(bearing>0&&!(mask&(0x80U>>bearing)))--bearing;}
    else{while(bearing<4&&!(mask&(0x80U>>bearing)))++bearing;}
    const int x=edge-bearing-(right?int(n-1)*6:0);
    p.label(x,y,int(n)*6,text,UI_COL_INK,8);
}
inline const char *engHubLabel(void *vp,unsigned i,char *,size_t){
    const bool elec=*static_cast<const bool*>(vp);
    const unsigned id=eng::State::menuAt(elec,i);
    static constexpr const char *const nameEn[]={"Transfer ratio","RC circuit","Step preset",
        "Poles/zeros","Cascade","PID + plant",
        "RLC impedance","dB / voltage","Gain / divider",
        "Combine Z","E24 Match"};
    static constexpr const char *const nameZh[]={"\x1f" "传递函数","\x1f" "RC电路","\x1f" "阶跃预设",
        "\x1f" "零极点","\x1f" "串联环节","\x1f" "PID及对象",
        "\x1f" "RLC阻抗","\x1f" "分贝与电压","\x1f" "增益与分压",
        "\x1f" "复阻抗串并联","\x1f" "E24 速配"};
    const auto *name=ui_language_zh?nameZh:nameEn;
    return name[id];
}
inline const char *engHubDesc(void *vp,unsigned i,char *,size_t){
    const bool elec=*static_cast<const bool*>(vp);
    const unsigned id=eng::State::menuAt(elec,i);
    static constexpr const char *const descEn[]={
        "Direct N(s)/D(s) Bode, Nyquist, step",
        "RC low/high-pass & E12 design",
        "1st/2nd-order step & overshoot",
        "Build plant from zeros, poles, K",
        "Cascade up to 3 lag stages",
        "PID controller + plant loop",
        "Series/parallel RLC & sweep",
        "Vrms, Vpp, power, dBm, dBV",
        "Divider & op-amp + E24 pair",
        "Combine Z1, Z2 rect or polar",
        "Single, 2-R series & parallel E24"
    };
    static constexpr const char *const descZh[]={
        "\x1f" "直接输入 N/D，绘波特/奈奎斯特/阶跃",
        "\x1f" "RC 低/高通响应及 E12 反算",
        "\x1f" "一阶/二阶阶跃响应与过冲",
        "\x1f" "由零极点与增益构造对象",
        "\x1f" "最多 3 级一阶环节串联",
        "\x1f" "PID 控制器与对象闭环分析",
        "\x1f" "串/并联 RLC 阻抗与频率",
        "\x1f" "有效值/峰峰值/功率/dBm 互算",
        "\x1f" "分压/运放增益与 E24 配对",
        "\x1f" "直角/极坐标复阻抗串并联",
        "\x1f" "目标阻值匹配单值/串/并 E24"
    };
    const auto *desc=ui_language_zh?descZh:descEn;
    return desc[id];
}
template<class P> inline void hub(const P &p,const eng::State &e,int previous=-1,bool tabFocus=false) {
    bool electron=eng::State::electronic(e.menu);
    const unsigned count=eng::State::menuCountFor(electron);
    const unsigned pos=eng::State::menuPos(e.menu);
    const int prevPos=(previous>=0&&eng::State::electronic(unsigned(previous))==electron)?int(eng::State::menuPos(unsigned(previous))):-1;
    datum::MenuSource src{};
    src.count=count;
    src.layout=datum::MenuLayout::TwoCol;
    src.numbered=true;
    src.allowTopTabFocus=true;
    src.ctx=&electron;
    src.labelFn=engHubLabel;
    src.descFn=engHubDesc;
    datum::StandardMenu::draw(p.d,src,pos,prevPos,tabFocus);
    if(previous<0){
        p.softbar("","","","",tabFocus?"":UI_TR("Open","打开"),UI_TR("Back","返回"));
    }
}
inline const char *circuitTitle(const eng::State &e) {
    using namespace circuits;
    if(e.e24MatchForm())return UI_TR("E24 Match","E24 速配");
    const auto &v=e.circuit();
    if(e.impedanceForm())return v.mode&1?UI_TR("Z parallel","并联复阻抗"):UI_TR("Z series","串联复阻抗");
    if(e.rlcBandPage())return v.mode?UI_TR("Parallel BW","并联带宽"):UI_TR("Series BW","串联带宽");
    if(e.circuitKind()==Rlc)return v.mode?UI_TR("Parallel RLC","并联RLC"):UI_TR("Series RLC","串联RLC");
    if(e.circuitKind()==Levels)return UI_TR("dB / voltage","分贝与电平");
    if(e.specialCircuit())return UI_TR("E24 nominal pair","E24标称阻值");
    return v.mode==0?UI_TR("Ideal divider","理想分压"):v.mode==1?UI_TR("Ideal inv op-amp","理想反相运放"):UI_TR("Ideal noninv amp","理想同相运放");
}
inline void formatOhm(double ohm,char *buf,size_t cap){
    char num[32];
    if(ohm>=1e6){calc_decimal::format(num,ohm/1e6,4);snprintf(buf,cap,"%sM",num);}
    else if(ohm>=1e3){calc_decimal::format(num,ohm/1e3,4);snprintf(buf,cap,"%sk",num);}
    else {calc_decimal::format(num,ohm,4);snprintf(buf,cap,"%sR",num);}
}
template<class P> inline void e24Match(const P &p,const eng::State &e,const char *targetStr) {
    using R=UI_Chrome::FullRows;
    datum::FormView::workbenchField(p.d,R::at(0),datum::FormView::Columns::E24,e.formFresh?2:1,UI_TR("Target (ohm)","目标(ohm)"),*targetStr?targetStr:"_");
    double target=0;circuits::E24Match m{};
    if(parseDecimal(targetStr,target)&&circuits::matchE24(target,m)){
        char a[16],b[16],v[16],line[48];
        if(m.hasSingle){
            formatOhm(m.single,v,sizeof(v));
            snprintf(line,sizeof(line),"%s   (%+.2f%%)",v,m.singleErr);
            p.aligned(10,R::at(1),64,16,UI_TR("Single","单值"),UI_COL_HELP);
            p.aligned(76,R::at(1),174,16,line,UI_COL_INK,12);
        }
        if(m.hasSeries){
            formatOhm(m.sA,a,sizeof(a));formatOhm(m.sB,b,sizeof(b));
            snprintf(line,sizeof(line),"%s+%s (%+.2f%%)",a,b,m.sErr);
            p.aligned(10,R::at(2),64,16,UI_TR("Series","串联"),UI_COL_HELP);
            p.aligned(76,R::at(2),174,16,line,UI_COL_INK,12);
        }
        if(m.hasParallel){
            formatOhm(m.pA,a,sizeof(a));formatOhm(m.pB,b,sizeof(b));
            snprintf(line,sizeof(line),"%s||%s (%+.2f%%)",a,b,m.pErr);
            p.aligned(10,R::at(3),64,16,UI_TR("Parallel","并联"),UI_COL_HELP);
            p.aligned(76,R::at(3),174,16,line,UI_COL_INK,12);
        }
        UI_Chrome::descriptionBand(p.d,UI_TR("F1 preset | F5 insert nearest","F1 常用阻值 | F5 插入单值"));
    } else {
        UI_Chrome::descriptionBand(p.d,UI_TR("Range: 1 ohm .. 10 Mohm","范围：1 ohm .. 10 Mohm"),nullptr,true);
    }
    p.softbar(UI_TR("Preset","常用"),"","","",UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
// Restore the actual previous marker backing pixels before drawing the
// next cross. The 5x5 patch includes the plot border/zero line when a
// cursor lies on an edge; the readout is a separate LCD transaction.
template<class P> inline void rlcMarker(const P &p,const circuits::SweepChart &chart,unsigned point) {
    auto &o=chart.marker;o.x=uint8_t(58+chart.x[point]);o.y=uint8_t(90-chart.y[point]);
    o.point=uint8_t(point);o.zh=ui_language_zh;
    for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx)
        o.pixels[(dy+2)*5+dx+2]=p.d->pixelAt(int(o.x)+dx,int(o.y)+dy);
    p.d->draw_line(o.x-2,o.y,o.x+2,o.y,UI_COL_INK);
    p.d->draw_line(o.x,o.y-2,o.x,o.y+2,UI_COL_INK);
    o.valid=true;
}
template<class P> inline void rlcReadout(const P &p,const circuits::SweepChart &chart,unsigned point) {
    circuits::Result cur;double f;
    if(!chart.plan.at(point,cur,f))return;
    p.label(7,102,27,"f Hz",UI_COL_HELP);value(p,35,102,95,f);
    p.label(131,102,44,chart.phase?"deg":"Z ohm",UI_COL_HELP);value(p,177,102,71,cur.v[chart.phase?3:2]);
}
template<class P> inline bool moveRlcCursor(const P &p,const eng::State &e,unsigned previous) {
    if(!e.sweepOverlayMatches(previous,ui_language_zh))return false;
    if(previous==e.formFocus)return true;
    const auto &c=*e.rlcChart;const auto &o=c.marker;
    p.d->resetClip();
    p.d->beginFrame();
    for(int dy=-2;dy<=2;++dy)for(int dx=-2;dx<=2;++dx)
        p.d->draw_point(int(o.x)+dx,int(o.y)+dy,o.pixels[(dy+2)*5+dx+2]);
    p.d->endFrame();
    p.d->beginFrame();rlcMarker(p,c,e.formFocus);p.d->endFrame();
    p.d->beginFrame();p.bg(0,102,256,8,UI_COL_WHITE);rlcReadout(p,c,e.formFocus);p.d->endFrame();
    return true;
}
template<class P> __attribute__((noinline)) inline void circuitRlcSweep(const P &p,const eng::State &e,const char *modeName) {
    circuits::SweepChart fallback{};
    UI_Chrome::header(p.d,3,14,250,e.formFresh?UI_TR("Phase (deg)","相位(deg)"):UI_TR("|Z| (ohm), log","阻抗幅值(欧姆，对数)"),modeName);
    const auto *c=e.chart(fallback);
    if(c){const int x=58,y=30,w=190,h=60;
        p.d->draw_box(x,y,x+w,y+h,UI_COL_RULE,-1);
        value(p,6,30,50,e.formFresh?c->hi:pow(10.,c->hi));value(p,6,82,50,e.formFresh?c->lo:pow(10.,c->lo));
        if(e.formFresh&&c->lo<=0&&c->hi>=0)p.d->draw_hline(x,x+w,y+h-c->yAt(0),UI_COL_RULE);
        for(unsigned i=1;i<=circuits::SweepPlan::last;++i)
            p.d->draw_line(x+c->x[i-1],y+h-c->y[i-1],x+c->x[i],y+h-c->y[i],UI_COL_INK);
        rlcMarker(p,*c,e.formFocus);
        axisValue(p,x,93,88,c->flo,false);axisValue(p,x+w,93,79,c->fhi,true);p.label(7,93,50,"Hz log",UI_COL_HELP);
        rlcReadout(p,*c,e.formFocus);
    }else p.label(7,44,240,UI_TR("RLC or frequency out of range","RLC或频率超出范围"),UI_COL_INK,12);
    p.softbar(UI_TR("Mag","幅值"),UI_TR("Phase","相位"),"f0",UI_TR("Fields","参数"),UI_TR("Insert","插入"),UI_TR("Back","返回"),false,e.formFresh?1:0);
}
template<class P> inline void circuitForm(const P &p,const eng::State &e) {
    using namespace circuits;
    const auto &v=e.circuit();
    const char *const rModes[]={UI_TR("Series RLC","串联RLC"),UI_TR("Parallel RLC","并联RLC")};
    const char *const lModes[]={"Vrms","Vpp sine","dBm","dBV"};
    const char *const dModes[]={UI_TR("Divider","分压"),UI_TR("Inverting op-amp","反相运放"),UI_TR("Non-inverting op-amp","同相运放")};
    const char *const *modes=e.circuitKind()==Rlc?rModes:e.circuitKind()==Levels?lModes:dModes;
    if(e.specialCircuit()) {
        if(e.circuitKind()==Rlc) {
            circuitRlcSweep(p,e,modes[v.mode]);
        } else {
            const auto &q=e.suggested;const bool ok=q.r1>0&&q.r2>0;
                const char *const names[]={"R1 kOhm","R2 kOhm",UI_TR("Target gain","目标增益"),UI_TR("Nominal gain","标称增益"),UI_TR("Error %","误差%")};
            const double values[]={q.r1,q.r2,q.target,q.actual,q.error};
            for(unsigned i=0;i<5;++i){int y=UI_Chrome::MenuRows::at(i);p.aligned(7,y,111,15,names[i],UI_COL_HELP);if(ok)value(p,125,UI_Chrome::baseline(y,15,12),123,values[i],"",12);else p.label(125,y,123,"--");}
            if(!ok)p.hint(UI_TR("R1/R2: 1 ohm to 10 Mohm","R1/R2须为1欧至10兆欧"),true);
            p.softbar("","","","",UI_TR("Apply","应用"),UI_TR("Back","返回"));
        }
        return;
    }
    if(e.formMenu) {
        for(unsigned i=0;i<e.circuitModes();++i){
            int y=UI_Chrome::FullRows::at(i);UI_Chrome::listRow(p.d,5,y,246,16,e.formFocus==i,char('1'+i),modes[i]);
        }
        p.softbar("","","","",UI_TR("Open","打开"),UI_TR("Back","返回"));return;
    }
    if(e.rlcBandPage()) {
        circuits::Result out{};const bool ok=e.bandResult(out),resolved=ok&&out.valid(1)&&out.valid(2);
        const char *const names[]={"f0 Hz","fL Hz","fH Hz",UI_TR("BW Hz","带宽 Hz"),"Q"};
        for(unsigned i=0;i<e.rlcBandCount;++i){
            const int y=UI_Chrome::MenuRows::at(i);
            UI_Chrome::rowFocus(p.d,5,y,246,16,e.rlcBandFocus()==i);
            UI_Chrome::index(p.d,9,y+2,char('1'+i));
            p.aligned(30,y,66,15,names[i],UI_COL_HELP);
            char text[32];
            const char *reading="--";
            if(ok&&out.valid(i)){calc_decimal::format(text,out.v[i],14);reading=text;}
            else if(ok&&(i==1||i==2))reading="~f0";
            p.aligned(100,y,148,15,reading,UI_COL_INK);
        }
        p.hint(!ok?UI_TR("Check positive RLC","检查正 RLC"):
            v.mode?(resolved?UI_TR("Ideal Isrc: V -3dB","理想恒流：电压 -3dB"):
                              UI_TR("Isrc: V -3dB; fL/H ~f0","恒流V -3dB；端点近f0")):
                   (resolved?UI_TR("Ideal Vsrc: I -3dB","理想恒压：电流 -3dB"):
                              UI_TR("Vsrc: I -3dB; fL/H ~f0","恒压I -3dB；端点近f0")),!resolved);
        p.softbar(UI_TR("Z","阻抗"),"","",UI_TR("Fields","参数"),
            ok&&out.valid(e.rlcBandFocus())?UI_TR("Insert","插入"):"",UI_TR("Back","返回"));
        return;
    }
    if(e.formResult) {
        const char *const r[]={"Re Z (ohm)","Im Z (ohm)","|Z| (ohm)","arg Z (deg)","f0 Hz","Q"};
        const char *const l[]={"Vrms V","Vpp sine V","P W","dBm","dBV"};
        const char *const d[]={UI_TR("Gain","增益"),"Vout V"};
        const char *const *names=e.complexResult()?r:e.circuitKind()==Levels?l:d;
        circuits::Result result{};bool ok=e.circuitResult(result);
        for(unsigned i=0;i<e.circuitResults();++i){
            int y=UI_Chrome::FullRows::at(i);
            UI_Chrome::rowFocus(p.d,5,y,246,16,e.formFocus==i);
            UI_Chrome::index(p.d,9,y+2,char('1'+i));p.aligned(30,y,105,15,names[i],UI_COL_HELP);
            if(ok&&result.valid(i))value(p,138,UI_Chrome::baseline(y,15,12),113,result.v[i],"",12);
            else p.label(138,y+1,113,"--",UI_COL_HELP,12);
        }
        if(e.impedanceForm()&&!ok){
            const auto status=e.impedanceValue(result);
            p.hint(status==ZStatus::Open?UI_TR("Open circuit: Z1 + Z2 = 0","开路：Z1 + Z2 = 0"):
                status==ZStatus::Uncertain?UI_TR("Near singular; value uncertain","近奇异，结果不确定"):
                UI_TR("Invalid impedance","阻抗输入无效"),true);
        }
        else if(e.circuitKind()==Levels)p.hint(UI_TR("Sine, resistive load R","正弦，纯电阻负载"));
        p.softbar(e.circuitKind()==Rlc?UI_TR("BW","带宽"):"","",e.complexResult()?"Z":"",UI_TR("Fields","参数"),UI_TR("Insert","插入"),UI_TR("Back","返回"));return;
    }
    const char *const r[]={"R ohm","L mH","C uF","f Hz"};
    const char *const l[]={lModes[v.mode&3],"R ohm"};
    const char *const d[]={"Vin V","R1 kOhm","R2 kOhm"};
    const char *const zrect[]={"Z1 R ohm","Z1 X ohm","Z2 R ohm","Z2 X ohm"};
    const char *const zpolar[]={"Z1 mag ohm","Z1 arg deg","Z2 mag ohm","Z2 arg deg"};
    const char *const *names=e.circuitKind()==Rlc?r:e.circuitKind()==Levels?l:d;
    for(unsigned i=0;i<e.circuitFields();++i){
        const int y=UI_Chrome::FullRows::at(i);
        const char *label=e.impedanceForm()?(v.mode&(i<2?2:4)?zpolar[i]:zrect[i]):names[i];
        datum::FormView::workbenchField(p.d,y,datum::FormView::Columns::Circuit,e.formFocus==i?(e.formFresh?2:1):0,label,*v.raw[i]?v.raw[i]:"0",e.impedanceForm()&&(v.mode&(1u<<(3+i))));
    }
    circuits::Result result{};
    const bool ok=e.circuitResult(result);
    if(e.impedanceForm()){
        if(ok) {
            for(unsigned i=0;i<4;++i){
                static const char *const names[]={"R","X","|Z|","deg"};
                const int x=8+124*(i%2),y=UI_Chrome::FullRows::at(4+i/2)+4;
                p.label(x,y,27,names[i],UI_COL_HELP);
                if(result.valid(i))value(p,x+29,y,86,result.v[i]);else p.label(x+29,y,86,"--");
            }
        }else{
            const auto status=e.impedanceValue(result);
            p.hint(status==ZStatus::Open?UI_TR("Open circuit: Z1 + Z2 = 0","开路：Z1 + Z2 = 0"):
                status==ZStatus::Uncertain?UI_TR("Near singular; value uncertain","近奇异，结果不确定"):
                UI_TR("Finite input, |Z|>=0","输入须有限，模非负"),true);
        }
        const bool polar=(v.mode&(e.formFocus<2?2:4));
        p.softbar(v.mode&1?UI_TR("Series","串联"):UI_TR("Parall","并联"),
            polar?UI_TR("Rect","直角式"):UI_TR("Polar","极坐标"),"","",UI_TR("Result","结果"),UI_TR("Back","返回"));return;
    }
    if(ok&&e.circuitKind()==Rlc){
        const char *const label[]={"|Z|","deg","f0 Hz","Q"};
        const unsigned item[]={2,3,4,5};
        for(unsigned i=0;i<4;++i){
            const int x=8+124*(i%2),y=UI_Chrome::FullRows::at(4+i/2)+4;
            p.label(x,y,30,label[i],UI_COL_HELP);
            if(result.valid(item[i]))value(p,x+37,y,79,result.v[item[i]]);else p.label(x+37,y,79,"--");
        }
    }else if(ok&&e.circuitKind()==Divider){
        p.aligned(9,UI_Chrome::FullRows::at(3),95,16,UI_TR("Gain","增益"),UI_COL_HELP);
        value(p,113,UI_Chrome::FullRows::glyph(3,12),135,result.v[0],"",12);
        p.aligned(9,UI_Chrome::FullRows::at(4),95,16,"Vout V",UI_COL_HELP);
        value(p,113,UI_Chrome::FullRows::glyph(4,12),135,result.v[1],"",12);
    }else if(ok&&e.circuitKind()==Levels){
        const char *const label[]={"Vrms V","Vpp V","P W","dBm"};
        for(unsigned i=0;i<4;++i){
            const int y=UI_Chrome::FullRows::at(2+i);
            p.aligned(9,y,95,16,label[i],UI_COL_HELP);
            if(result.valid(i))value(p,113,UI_Chrome::baseline(y,16,12),135,result.v[i],"",12);
            else if(i==3&&result.valid(2)&&result.v[2]==0)p.aligned(113,y,135,16,UI_TR("No finite dBm","无有限dBm"));
            else p.aligned(113,y,135,16,"--");
        }
    }else if(!ok)p.hint(e.circuitKind()==Levels?
            (v.mode<2?UI_TR("Nonnegative voltage, R>0","电压非负，R>0"):UI_TR("dB range +/-600, R>0","dB范围±600，R>0")):
        e.circuitKind()==Divider?UI_TR("Finite Vin, R1/R2 >0","Vin有限，R1/R2>0"):
            UI_TR("Check finite values and positive RLC/f","检查有限数值及正RLC、f"),true);
    p.softbar(UI_TR("Mode","模式"),e.circuitKind()==Rlc?UI_TR("Plot","绘图"):e.circuitKind()==Divider?"E24":"",e.circuitKind()==Rlc?UI_TR("BW","带宽"):"","",UI_TR("Result","结果"),UI_TR("Back","返回"));
}
template<class P> inline void sourceForm(const P &p,const eng::State &e) {
    const auto &f=e.form();
    const char *const zpk[]={"K","z1","z2","z3","p1","p2","p3"};
    const char *const cascade[]={"K0","tau1 s","tau2 s","tau3 s"};
    const char *const pid[]={"Kp","Ki","Kd","Tf s","Tp s","wn rad/s","zeta"};
    const char *const *labels=e.formKind==sources::Zpk?zpk:e.formKind==sources::Cascade?cascade:pid;
    sys::Model m;const bool ok=e.formModel(m);
    const unsigned visible=ok?6:5,start=e.formFocus>=visible?e.formFocus-visible+1:0;
    for(unsigned row=0;row<visible&&row+start<e.formFields();++row) {
        unsigned i=row+start;int y=ok?UI_Chrome::FullRows::at(row):UI_Chrome::MenuRows::at(row);
        UI_Chrome::rowFocus(p.d,5,y,246,16,i==e.formFocus);
        bool active=e.formKind!=sources::Zpk||sources::activeSlot(f.flags,i);
        const char *label=labels[e.formIndex(i)];char rootLabel[12];
        if(e.formKind==sources::Zpk&&i>0) {
            bool p=i>3;unsigned j=p?i-3:i,n=sources::rootCount(f.flags,p);
            if(sources::pairEnabled(f.flags,p)&&j==n-1){snprintf(rootLabel,sizeof(rootLabel),"%c pair Re",p?'p':'z');label=rootLabel;}
            else if(sources::pairEnabled(f.flags,p)&&j==n){snprintf(rootLabel,sizeof(rootLabel),"%c pair Im",p?'p':'z');label=rootLabel;}
        }
        p.aligned(9,y,83,16,label,UI_COL_HELP);
        p.aligned(96,y,154,16,active?(*e.formField(i)?e.formField(i):"0"):UI_TR("Off","关闭"),active?UI_COL_INK:UI_COL_HELP,12);
    }
    if(e.formFields()>visible)p.d->drawListScroll(15,visible*16,e.formFields(),visible,start);
    if(!ok)p.hint(e.pidSecond()&&atof(f.field[1])!=0&&atof(f.field[2])!=0&&atof(f.field[3])>0?UI_TR("Ki,Kd,Tf jointly nonzero: order 4","Ki,Kd,Tf同非零为四阶"):UI_TR("Invalid model; proper, order <=3","模型无效，最高三阶"),true);
    else if(e.formKind==sources::Cascade)p.hint(UI_TR("tau=0 skips stage","tau=0跳过环节"));
    else if(e.formKind==sources::Pid&&!e.pidSecond())p.hint(UI_TR("Tf=0: ideal derivative","Tf=0表示理想微分"));
    const bool z=e.formKind==sources::Zpk;
    char nz[5],np[5];snprintf(nz,sizeof(nz),"z:%u",sources::rootCount(f.flags,false));snprintf(np,sizeof(np),"p:%u",sources::rootCount(f.flags,true));
    p.softbar(z?nz:e.formKind==sources::Pid?(e.pidSecond()?UI_TR("1st","一阶"):UI_TR("2nd","二阶")):"",z?np:"",z?"Zpair":"",z?"Ppair":"",UI_TR("View","分析"),UI_TR("Back","返回"));
}
template<class P> inline void parameter(const P &p,int row,bool active,const char *name,const char *text) {
    const int y=UI_Chrome::FullRows::at(row);
    UI_Chrome::rowFocus(p.d,5,y,246,16,active);
    p.aligned(9,y,72,16,name,UI_COL_HELP);
    p.aligned(85,y,160,16,*text?text:"0",UI_COL_INK,12);
}
template<class P> inline void rcResults(const P &p,const eng::RCState &v) {
    using eng::RCMetric;
    eng::RCResult r;const bool ok=v.result(r);
    const char *const names[]={UI_TR("Gain","增益"),"fc (Hz)","dB",UI_TR("Phase (deg)","相位(deg)"),
        "tau (s)"};
    for(unsigned i=0;i<unsigned(RCMetric::Resistance);++i) {
        const int y=16+int(i)*16;
        UI_Chrome::rowFocus(p.d,5,y,246,15,v.metric==i);
        UI_Chrome::index(p.d,9,y+2,char('1'+i));
        p.label(28,y+2,112,names[i],UI_COL_HELP);
        double result;
        if(ok&&v.metricValue(r,RCMetric(i),result)) value(p,145,y+2,106,result);
        else if(i==unsigned(RCMetric::Decibels)&&v.high) {
            if(ok&&r.gain==0)p.label(145,y+2,106,"-inf",UI_COL_INK);
            else p.label(145,y+2,106,"--");
        } else p.label(145,y+2,106,"--");
    }
    p.softbar("","","",UI_TR("Fields","参数"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
template<class P> inline void rc(const P &p,const eng::RCState &v) {
    if(v.design) {
        parameter(p,0,v.focus==0,v.designC?"R kOhm":"C uF",v.designText[0]);
        parameter(p,1,v.focus==1,"fc Hz",v.designText[1]);
        p.label(8,UI_Chrome::FullRows::glyph(2),92,v.designC?"C uF":"R kOhm",UI_COL_HELP,12);
        double result,actual,deviation;
        const bool ok=v.designValue(result,actual,deviation);
        if(ok)value(p,108,UI_Chrome::FullRows::glyph(2),140,result,"",12);else p.label(108,UI_Chrome::FullRows::glyph(2),140,"--",UI_COL_INK,12);
        if(v.e12) {
            p.label(8,84,50,"fc Hz",UI_COL_HELP);
            p.label(136,84,42,UI_TR("Err %","误差%"),UI_COL_HELP);
            if(ok){value(p,54,84,78,actual);value(p,182,84,68,deviation);}
            else{p.label(54,84,78,"--");p.label(182,84,68,"--");}
        } else p.label(8,84,240,"fc = 1000/(2*pi*R*C)",UI_COL_HELP);
        if(!ok)p.hint(UI_TR("Positive values; component in range","参数为正，元件须在范围内"),true);
        // F4 is a user-visible transfer, not an implicit parameter change.
        p.softbar("R","C",v.e12?UI_TR("Ideal","理想"):"E12",UI_TR("Apply","应用"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
        return;
    }
    if(v.results){rcResults(p,v);return;}
    eng::RCResult r;double f=0;
    const bool ok=v.result(r,&f);
    {

        parameter(p,0,v.focus==0,"R kOhm",v.text[0]);
        parameter(p,1,v.focus==1,"C uF",v.text[1]);
        parameter(p,2,v.focus==2,"f Hz",v.text[2]);
        p.label(8,67,44,"fc Hz",UI_COL_HELP);
        sys::Model base;double tau;
        const bool validModel=ok||v.coefficients(base,tau);
        if (ok) value(p,55,67,76,r.cutoff);
        else if(validModel)value(p,55,67,76,1/(2*eng::pi*tau));
        else p.label(55,67,76,"--");
        p.label(136,67,43,UI_TR("Gain","增益"),UI_COL_HELP);
        if (ok) value(p,182,67,68,r.gain);
        else p.label(182,67,68,"--");
        p.label(8,83,25,"dB",UI_COL_HELP);
        if (ok) value(p,38,83,93,r.db);
        else p.label(38,83,93,"--");
        p.label(136,83,46,UI_TR("Phase","相位"),UI_COL_HELP);
        if (ok&&r.phaseDefined) value(p,184,83,66,r.phase," deg");
        else p.label(184,83,66,"--");
        if(!ok)p.hint(validModel?UI_TR("Invalid f; R,C usable","f无效，R、C仍可用"):UI_TR("R,C > 0; f >= 0","R、C 为正，f 非负"),true);
        else {p.label(8,99,77,"tau s",UI_COL_HELP);value(p,85,99,163,r.tau);}
    }
    p.softbar(v.high?UI_TR("Low","低通"):UI_TR("High","高通"),UI_TR("Probe","工作点"),
              UI_TR("Design","设计"),UI_TR("Result","结果"),
              UI_TR("View","分析"),UI_TR("Back","返回"));
}
template<class P> inline void response(const P &p,const eng::ControlState &v) {
    eng::ControlParams cfg;double t=0,y=0;
    const bool ok=v.current(cfg,t,y);
    p.label(143,83,46,UI_TR("OS","过冲"),UI_COL_HELP);
    if (ok&&cfg.gain!=0) value(p,191,83,58,100*eng::overshootFraction(cfg),"%");
    else p.label(191,83,58,"--");
    {

        parameter(p,0,v.focus==0,"K0 DC",v.text[0]);
        parameter(p,1,v.focus==1,v.second?"wn rad/s":"tau s",v.text[v.second?2:1]);
        if (v.second) parameter(p,2,v.focus==2,"zeta",v.text[3]);
        unsigned last=v.fields()-1;
        parameter(p,last,v.focus==last,"T s",v.text[4]);
    }
    p.label(8,83,25,"t s",UI_COL_HELP);
    if (ok) value(p,37,83,84,t);else p.label(37,83,84,"--");
    p.label(8,99,25,"y(t)",UI_COL_HELP);
    if (ok) value(p,37,99,160,y);else p.label(37,99,160,"--");
    if(!ok)p.hint(UI_TR("Positive time/scale; zeta >= 0","尺度及时间为正，阻尼比非负"),true);
    p.softbar(UI_TR("First","一阶"),UI_TR("Second","二阶"),UI_TR("Probe","工作点"), "",UI_TR("View","分析"),UI_TR("Back","返回"));
}
} }
