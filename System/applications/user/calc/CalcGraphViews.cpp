#include "CalcInternal.h"
#include "../../../graphics/UIAngleLabel.h"
#include "CalcFrozenGraph.h"
#include "CalcPlotRender.h"
#include "CalcGraphPrivate.h"

namespace calc_internal {
// Region tools, SYMB object browser and point/number table presentation.
struct RegionInk {
    UI_Display *d;
    inline void invert(int x,int y)const {
        d->draw_point(x,y+PLOT_Y0,uint8_t(255U-d->pixelAt(x,y+PLOT_Y0)));
    }
    inline void tone(int x,int y)const {
        const uint8_t was=d->pixelAt(x,y+PLOT_Y0);
        if(was==255 || was==187)d->draw_point(x,y+PLOT_Y0,was==255?187:255);
    }
};

void drawRegion(UI_Display *d,CalcState *st,uint8_t mask) {
    auto &r=st->region;
    const auto &w=r.now;
    const bool full=!r.painted || (mask&CALC_DIRTY_ED);
    const bool box=w.mode==plotregion::Box;
    const bool both=w.move;
    study::Paint p{d};
    if(full || (mask&CALC_DIRTY_TRACE)) {
        d->beginFrame();
        if(full)drawPlotCanvas(d,st);
        d->setClip(PLOT_X0,PLOT_Y0,PLOT_X1,PLOT_Y1);
        RegionInk ink{d};r.refresh(ink,full);
        d->resetClip();
        d->endFrame();
    }
    if(full || (mask&CALC_DIRTY_TOP)) {
        char name[18],a[32],b[32];
        const char *tip=both?"AB":w.second?"B":"A";
        if(box) {
            snprintf(name,sizeof(name),UI_TR("Box %s","取框 %s"),tip);
            calc_decimal::format(a,plotPixelToX(st,w.second?w.r:w.l),5);
            calc_decimal::format(b,regionY(st,w.second?w.b:w.t),5);
        } else {
            char id[12],other[12];plotObjectLabel(st,w.slot,id);plotObjectLabel(st,w.other,other);
            if(w.mode==plotregion::Gap)snprintf(name,sizeof(name),"%s/%s %s",id,other,tip);
            else snprintf(name,sizeof(name),"%s%s %s",w.mode==plotregion::Axis?"":w.mode==plotregion::Over?"y>":"y<",id,tip);
            calc_decimal::format(a,plotPixelToX(st,w.l),5);
            calc_decimal::format(b,plotPixelToX(st,w.r),5);
            if(!strcmp(a,b)) {
                snprintf(a,sizeof(a),"px%d",int(w.l));
                snprintf(b,sizeof(b),"px%d",int(w.r));
            }
        }
        d->beginFrame();
        UI_Chrome::topBar(d);
        if(r.message!=plotregion::NoNotice) {
            const char *msg;
            switch (r.message) {
                case plotregion::NeedSample: msg=UI_TR("Need sampled y=f(x)","需要已绘出的 y=f(x)"); break;
                case plotregion::BoxTooSmall: msg=UI_TR("Box too small: widen","选框太小，请扩大"); break;
                case plotregion::UseCalcIntegral: msg=UI_TR("Use Calc int(expr,x,a,b)","请用 Calc 的 int(expr,x,a,b)"); break;
                default: msg=UI_TR("Widen interval","请扩大区间"); break;
            }
            char status[80];snprintf(status,sizeof(status),"%s %s",box?UI_TR("Zoom","缩放"):UI_TR("Region","选区"),UIFontLabelStart(msg));
            UI_Chrome::titleStatus(d,UI_TR("Plot","绘图"),status,st->shift?231:251);
        } else {
            char status[72];
            // Retain the complete numeric values, including exponents; the
            // compact box name is optional (the selected endpoint is visible).
            const int right=st->shift?231:251;
            const char *identity=UI_TR("Plot","绘图");
            const char *mode=box?UI_TR("Box","缩放"):UI_TR("Region","选区");
            snprintf(status,sizeof(status),"%s %s %c=%s %c=%s",mode,box?tip:UIFontLabelStart(name),box?'x':'a',a,box?'y':'b',b);
            const int available=right-12-d->measure_text_px(identity,12);
            if(d->measure_text_px(status,UIFontIsLabel(status)?12:8)>available)
                snprintf(status,sizeof(status),"%s %s %c=%s %c=%s",mode,tip,box?'x':'a',a,box?'y':'b',b);
            if(d->measure_text_px(status,UIFontIsLabel(status)?12:8)>available)
                snprintf(status,sizeof(status),"%s %c=%s %c=%s",tip,box?'x':'a',a,box?'y':'b',b);
            UI_Chrome::titleStatus(d,identity,status,right);
        }
        if(st->shift)UI_Chrome::modifier(d,235,true);
        d->endFrame();
    }
    if(full || (mask&CALC_DIRTY_SOFT)) {
        d->beginFrame();
        p.softbar(w.second?UI_TR("Tip A","点 A"):UI_TR("Tip B","点 B"),
            both?UI_TR("Point","端点"):UI_TR("Move","移动"),
            box?(w.fine?"4px":"1px"):UI_TR("Style","方式"),
            box?UI_TR("Reset","复位"):w.whole()?UI_TR("Center","中间"):UI_TR("Full","全宽"),
            box?UI_TR("Zoom","缩放"):w.mode==plotregion::Axis?UI_TR("Int","积分"):UI_TR("Axis","到零"),
            UI_TR("Back","返回"));
        d->endFrame();
    }
}

const char *mixedName(unsigned i) {
    return i==0?UI_TR("Parametric","参数"):i==1?UI_TR("Polar","极坐标"):i==2?UI_TR("Vector field","矢量场"):i==4?UI_TR("Region","区域"):i==5?UI_TR("Implicit","隐式"):UI_TR("Function","函数");
}
static const char *mixedNotice(calc_mixed::Status s) {
    using calc_mixed::Status;
    switch(s){
    case Status::Formula:return UI_TR("Check formula (real RPN)","公式有误，请检查");
    case Status::Range:return UI_TR("Check parameter range","检查参数范围");
    case Status::Domain:return UI_TR("No defined samples","此范围无定义");
    case Status::Budget:return UI_TR("Layer too complex; narrow range","图层过于复杂，缩小范围");
    case Status::Memory:return UI_TR("Layer limit or memory full","图层已满或内存不足");
    case Status::Stopped:return UI_TR("Stopped; toggle layer to retry","已停止，重开图层再试");
    case Status::Pending:return UI_TR("CAS sampling; ON cancel","CAS 采样，ON 取消");
    case Status::Unsupported:return UI_TR("CAS formula unsupported","CAS 不支持此公式");
    default:return nullptr;
    }
}
// Force every object table value to fit its column. Keep the numerical
// magnitude and sign even when the full first-choice precision will not
// fit. Even ~-5e-324 fits the narrowest four-column cell.
static void objectTableNumber(char (&out)[32],double v,int pixels,int precision=7,bool approximate=false) {
    if(!isfinite(v)){strcpy(out,"--");return;}
    const unsigned room=unsigned(pixels/6)-(approximate?1u:0u);
    char value[32];
    for(int digits=precision;digits>=1;--digits){
        calc_decimal::format(value,v,digits);
        if(strlen(value)<=room){
            if(approximate){out[0]='~';strcpy(out+1,value);}else strcpy(out,value);
            return;
        }
    }
    strcpy(out,"--"); // defensive; finite binary64 with one significant digit always fits
}
static void drawGraphForm(UI_Display *d,CalcState *st,bool live);
void drawMixedPanel(UI_Display *d,const CalcState *st) {
    const auto &m=*st->mixed;
    d->beginFrame();
    d->fillBand(0,0,256,127,UI_COL_WHITE);
    UI_Chrome::topBar(d);
    const char *title=UI_TR("Plot","绘图");
    const char *mode=m.analysis?UI_TR("Analysis","分析"):m.table?UI_TR("Object table","对象数表"):
        m.window?UI_TR("Viewport","视窗"):m.choosing?UI_TR("New object","新增对象"):
        m.editing?UI_TR("Edit object","编辑对象"):UI_TR("Objects","对象");
    const char *angle=uiAngleLabel(st->deg_mode);
    char context[50];const char *shown=mode;
    if(m.form.tools)shown=UI_TR("Insert","插入");
    else if(m.editing || m.table) {
        const unsigned objectId=m.editing?m.ids[m.selected]:m.trace==-2?m.dataId:
            m.trace>=0&&unsigned(m.trace)<m.size?m.ids[m.trace]:0;
        if(objectId){
            const char *type=m.editing?mixedName(unsigned(m.kind())):mode;
            snprintf(context,sizeof(context),ui_language_zh?UI_UTF8_MARK "G%u %s":"G%u %s",m.displayNumber(objectId),UIFontLabelStart(type));
            shown=context;
        }
    }
    int hdrMaxRight=(st->shift||m.alpha)?189:220;
    if(!m.form.tools&&!m.analysis&&!m.table&&!m.window&&!m.choosing&&!m.editing){
        const unsigned total=objectCount(st);
        const char *view=m.manage?UI_TR("Manage","管理对象"):mode;
        const unsigned rows=objectListRows(st);
        if(total>rows)hdrMaxRight=UI_Chrome::pagePill(d,unsigned(m.row)/rows+1,(total+rows-1)/rows,hdrMaxRight);
        snprintf(context,sizeof(context),"%s",view);
        shown=context;
    }
    UI_Chrome::titleStatus(d,title,shown,hdrMaxRight);
    d->draw_text_raw(ui_language_zh?228:233,ui_language_zh?0:3,ui_language_zh?12:8,UI_COL_SECONDARY,-1,angle);
    if(st->shift)UI_Chrome::modifier(d,199,true);
    else if(m.alpha)UI_Chrome::topBadge(d,193,22,"a-z");
    const char *labels[UI_SOFTKEY_COUNT]={"","","","","",""};
    char dataHint[80]{};
    const char *hint=mixedNotice(m.notice);
    if(m.form.tools){
        static constexpr datum::MenuItem kToolBaseEn[5]={
            {"MATH catalog","Browse all CAS functions and docs",nullptr},
            {"Templates","Insert common math templates",nullptr},
            {"Symbols","Insert operators, Greek and units",nullptr},
            {"Calc draft","Import current Calc editor draft",nullptr},
            {"Preset","Fill default example formula",nullptr},
        };
        static constexpr datum::MenuItem kToolBaseZh[5]={
            {"\x1f" "MATH 目录","\x1f" "浏览并插入函数与命令说明",nullptr},
            {"\x1f" "常用模板","\x1f" "插入常见数学函数模板",nullptr},
            {"\x1f" "数学符号","\x1f" "插入数学符号、运算符与常用单位",nullptr},
            {"\x1f" "计算草稿","\x1f" "导入当前计算页输入草稿",nullptr},
            {"\x1f" "预设","\x1f" "填入示例表达式",nullptr},
        };
        const auto *kToolBase=ui_language_zh?kToolBaseZh:kToolBaseEn;
        const bool rmA=m.form.localA;
        struct ToolCtx{const datum::MenuItem *base;bool rmA;} tctx{kToolBase,rmA};
        datum::MenuSource src{};src.ctx=&tctx;src.count=m.scalarEdit?6u:5u;src.layout=datum::MenuLayout::TwoCol;
        src.labelFn=[](void *c,unsigned i,char*,size_t)->const char*{
            auto &t=*static_cast<ToolCtx*>(c);
            return i<5?t.base[i].label:(t.rmA?UI_TR("Remove local a","取消参数 a"):UI_TR("Local param a","局部参数 a"));
        };
        src.descFn=[](void *c,unsigned i,char*,size_t)->const char*{
            auto &t=*static_cast<ToolCtx*>(c);
            return i<5?t.base[i].desc:(t.rmA?UI_TR("Turn off dynamic parameter a","关闭动态参数 a 调参"):UI_TR("Enable dynamic param a (SH+L/R)","启用动态参数 a，SH+左右调参"));
        };
        datum::StandardMenu::draw(d,src,m.form.tool);
        labels[4]=UI_TR("Open","打开");labels[5]=UI_TR("Back","返回");
        hint=nullptr;
    }else if(m.analysis){
        const bool implicit=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Implicit;
        const bool region=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Region;
        const bool field=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Field;
        const bool sampled=m.trace>=0&&m.at(m.trace).slow;
        const unsigned count=mixedAnalysisCount(m);
        char id[12];snprintf(id,sizeof(id),"G%u",m.displayNumber(m.trace==-2?m.dataId:m.trace>=0?m.ids[m.trace]:0));
        calc_graph_menu::header(d,UI_TR("Analysis","分析"),id,angle,st->shift,nullptr);
        struct ACtx{const CalcState *st;bool implicit,region,field,sampled;} actx{st,implicit,region,field,sampled};
        datum::MenuSource src{};src.ctx=&actx;src.count=count;src.layout=datum::MenuLayout::TwoCol;
        src.labelFn=[](void *c,unsigned i,char*,size_t)->const char*{
            auto &a=*static_cast<ACtx*>(c);const auto &m=*a.st->mixed;
            const int local=mixedLocalAction(m,i);
            if(local>=0){
                if(local==0)return a.implicit?UI_TR("X intercept","横轴交点"):UI_TR("Local zero","局部零点");
                if(local==1)return a.implicit?UI_TR("Branch min","单分支极小"):UI_TR("Local min","局部极小");
                return a.implicit?UI_TR("Branch max","单分支极大"):UI_TR("Local max","局部极大");
            }
            if(a.sampled)return UI_TR("Sample y","近似采样 y");
            if(m.trace==-2)return ((a.st->dataOverlay&&a.st->dataOverlay->liveBook()&&a.st->book&&a.st->book->model==uint8_t(lab_model::Model::Origin))||(m.frozen&&m.frozen->fit.model==lab_model::Model::Origin))?"R^2(0)":"R^2";
            if(a.implicit)return UI_TR("F residual","方程残差");
            if(a.region)return UI_TR("F at center","中心点 F");
            if(a.field)return i?"v(x,y)":"u(x,y)";
            static constexpr const char *const itemsEn[]={"Arc length","Signed area","Local slope","Intersect"};
            static constexpr const char *const itemsZh[]={"\x1f" "弧长","\x1f" "有向面积","\x1f" "局部斜率","\x1f" "交点"};
            const auto *items=ui_language_zh?itemsZh:itemsEn;
            return i<4?items[i]:"";
        };
        datum::StandardMenu::draw(d,src,m.analysisChoice);
        const int local=mixedLocalAction(m,m.analysisChoice);
        if(local>=0&&m.result&&m.crossings.count){
            const auto &p=m.crossings.points[0];
            snprintf(dataHint,sizeof(dataHint),"x~%.7g y~%.7g e=%.2g",p.x,p.y,p.residual);hint=dataHint;
        }else if(local<0&&m.analysisChoice==3) {
            if(m.result&&m.crossings.count) {
                const auto &p=m.crossings.points[m.crossingRow];
                snprintf(dataHint,sizeof(dataHint),"%u/%u x~%.6g y~%.6g e=%.2g%s",m.crossingRow+1,m.crossings.count,p.x,p.y,p.residual,m.crossings.more?"+":"");
            }else {
                char target[12];plotObjectLabel(st,m.targetSlot,target);
                snprintf(dataHint,sizeof(dataHint),m.targetSlot>=0?"F1/F2 %s  RPN":"F1/F2 --",target);
            }
            hint=dataHint;
        }else if(m.result){
            snprintf(dataHint,sizeof(dataHint),region?(m.measured<=0?"F=%.7g   inside":"F=%.7g   outside"):sampled?"~%.7g":"%.14g",m.measured);
            hint=dataHint;
        }else if(region||field){
            snprintf(dataHint,sizeof(dataHint),"x=%.7g y=%.7g",st->plot_x_min*.5+st->plot_x_max*.5,st->plot_y_min*.5+st->plot_y_max*.5);
            hint=dataHint;
        }else if(!hint&&m.trace==-2){
            hint=UI_TR("View data overlay fit R^2","查看数据叠加层的拟合 R^2");
        }else if(!hint&&local>=0)hint=UI_TR("Verified local candidates only","仅当前窗已核验候选");
        if(local<0&&m.analysisChoice==3){labels[0]=UI_TR("<Tgt","上个");labels[1]=UI_TR("Tgt>","下个");}
        labels[3]=UI_TR("Box","框选");labels[4]=m.result?UI_TR("Copy","复制"):UI_TR("Calc","计算");labels[5]=UI_TR("Back","返回");
    }else if(m.table){
        unsigned n=objectTraceLimit(st);
        const bool implicit=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Implicit;
        const bool sampled=m.trace>=0&&m.at(m.trace).slow;
        const bool polar=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Polar;
        const bool param=m.trace>=0&&m.kinds[m.trace]==calc_mixed::Kind::Param;
        const bool detail=implicit||sampled||st->toast_until_ms;
        const unsigned visible=detail?4:5,start=m.point>=visible-1?m.point-visible+1:0;
        char branch[16];snprintf(branch,sizeof(branch),"b%u",st->plot_trace_branch+1);
        d->draw_text_raw(8,16,8,UI_COL_INK,-1,m.trace==-2||(sampled&&!implicit&&!param&&!polar)?"#":implicit?branch:polar?"theta":"t");
        if(polar){
            d->draw_text_raw(68,16,8,UI_COL_INK,-1,"r");
            d->draw_text_raw(125,16,8,UI_COL_INK,-1,"x");d->draw_text_raw(190,16,8,UI_COL_INK,-1,"y");
        }else{
            d->draw_text_raw(88,16,8,UI_COL_INK,-1,"x");d->draw_text_raw(171,16,8,UI_COL_INK,-1,"y");
        }
        if(!n)hint=UI_TR("No numeric data","无有效数据");
        for(unsigned i=start;i<n&&i<start+visible;++i){
            const int y=detail?UI_Chrome::MenuRows::at(i-start+1):UI_Chrome::FullRows::at(i-start+1);
            UI_Chrome::rowFocus(d,5,y,246,15,i==m.point);
            track::Point p;double t;char a[32],b[32],c[32];
            char radius[32]="--";
            if(objectTracePoint(st,i,p,t)){
                if(polar){
                    objectTableNumber(a,t,57);objectTableNumber(b,p.x,62);objectTableNumber(c,p.y,61,7,sampled);
                    double r;auto &l=m.at(m.trace);
                    if(sampled?(l.picture&&l.picture->radius(i,r)):l.code[0].value(t,0,st->deg_mode,r))objectTableNumber(radius,r,54);
                }else {
                    const int digits=sampled?7:9;
                    if(implicit||(sampled&&!param))snprintf(a,sizeof(a),"%u",i+1);
                    else objectTableNumber(a,t,77,digits);
                    objectTableNumber(b,p.x,77,digits);
                    objectTableNumber(c,p.y,80,digits,sampled);
                }
            }else {snprintf(a,sizeof(a),"%u",i+1);strcpy(b,"--");strcpy(c,"--");}
            if(polar){
                d->draw_text_clipped(8,y+2,57,8,UI_COL_INK,-1,a);d->draw_text_clipped(68,y+2,54,8,UI_COL_INK,-1,radius);
                d->draw_text_clipped(125,y+2,62,8,UI_COL_INK,-1,b);d->draw_text_clipped(190,y+2,61,8,UI_COL_INK,-1,c);
            }else{
                d->draw_text_clipped(8,y+2,77,8,UI_COL_INK,-1,a);d->draw_text_clipped(88,y+2,77,8,UI_COL_INK,-1,b);d->draw_text_clipped(171,y+2,80,8,UI_COL_INK,-1,c);
            }
        }
        if(implicit){labels[2]=UI_TR("Branch","分支");if(!hint)hint=sampled?UI_TR("Contour pixels; approximate","轮廓像素近似"):UI_TR("Sampled roots; blank if unresolved","有限采样，未解留空");}
        if(sampled&&!hint)hint=UI_TR("Actual CAS samples; approx","CAS 实际采样，近似值");
        labels[4]=UI_TR("Copy","复制");labels[5]=UI_TR("Back","返回");
    }else if(m.window){
        static constexpr datum::MenuItem kViewportItemsEn[7]={
            {"Standard","Reset to default equal-scale view",nullptr},
            {"Equal scale","Match X/Y scale so circles stay round",nullptr},
            {"Fit samples","Auto-fit view to sampled points",nullptr},
            {"Fit data","Auto-fit view to overlay data points",nullptr},
            {"Manual","Edit X/Y bounds with expressions",nullptr},
            {"Trig range","Preset X range for trig period",nullptr},
            {"Box zoom","Move box corner to zoom region",nullptr},
        };
        static constexpr datum::MenuItem kViewportItemsZh[7]={
            {"\x1f" "标准","\x1f" "恢复默认窗口并等比显示",nullptr},
            {"\x1f" "等比","\x1f" "横纵坐标等比，圆不变形",nullptr},
            {"\x1f" "适配采样","\x1f" "按当前采样范围自动适配",nullptr},
            {"\x1f" "适配数据","\x1f" "按叠加数据点的边界自动适配",nullptr},
            {"\x1f" "手动","\x1f" "手动输入上下限，支持表达式",nullptr},
            {"\x1f" "三角视窗","\x1f" "按三角周期预设横轴范围",nullptr},
            {"\x1f" "框选缩放","\x1f" "移动对角框选局部区域放大查看",nullptr},
        };
        const auto *kViewportItems=ui_language_zh?kViewportItemsZh:kViewportItemsEn;
        datum::MenuSource src{};src.items=kViewportItems;src.count=7;src.layout=datum::MenuLayout::TwoCol;
        datum::StandardMenu::draw(d,src,m.windowChoice);
        labels[4]=UI_TR("Apply","应用");labels[5]=UI_TR("Back","返回");
        hint=nullptr;
    } else if(m.choosing) {
        static constexpr datum::MenuItem kAddItemsEn[7]={
            {"Explicit y=f(x)","y = x^2",nullptr},
            {"Implicit F=0","x^2 + y^2 = 1",nullptr},
            {"Parametric","x(t)=cos(t), y(t)=sin(t)",nullptr},
            {"Polar","r(t) = 1 + cos(t)",nullptr},
            {"Vector field","u(x,y)=-y, v(x,y)=x",nullptr},
            {"Region F<=0","x^2 + y^2 <= 1",nullptr},
            {"Data / fit","Observed X/Y data or fit model",nullptr},
        };
        static constexpr datum::MenuItem kAddItemsZh[7]={
            {"\x1f" "显式 y=f(x)","y = x^2",nullptr},
            {"\x1f" "隐式 F=0","x^2 + y^2 = 1",nullptr},
            {"\x1f" "参数","x(t)=cos(t), y(t)=sin(t)",nullptr},
            {"\x1f" "极坐标","r(t) = 1 + cos(t)",nullptr},
            {"\x1f" "矢量场","u(x,y)=-y, v(x,y)=x",nullptr},
            {"\x1f" "区域 F<=0","x^2 + y^2 <= 1",nullptr},
            {"\x1f" "数据/拟合","\x1f" "实测 X/Y 或拟合模型",nullptr},
        };
        const auto *kAddItems=ui_language_zh?kAddItemsZh:kAddItemsEn;
        datum::MenuSource src{};src.items=kAddItems;src.count=7;src.layout=datum::MenuLayout::TwoCol;
        datum::StandardMenu::draw(d,src,m.chooser);
        labels[3]=UI_TR("Demo","示例");labels[4]=UI_TR("Add","新增");labels[5]=UI_TR("Cancel","取消");
        hint=nullptr;
    } else if(!m.editing) {
        const unsigned total=objectCount(st);
        const calc_graph_menu::Page pageLayout{total,m.row,objectListRows(st)};
        const unsigned start=pageLayout.first();
        for(unsigned i=start;i<pageLayout.end();++i) {
            const bool data=dataObject(st,i);
            const int slot=scalarObject(st,i);
            const bool scalar=slot>=0;const int obj=mixedObject(st,i);
            if(!data&&!scalar&&obj<0)continue;
            const unsigned k=scalar?3:data?0:unsigned(m.kinds[obj]);
            const bool enabled=data?datasetAt(st,m.order[i])->enabled:scalar?st->plot_enabled[slot]:m.at(obj).enabled;
            const int y=UI_Chrome::FullRows::at(i-start);
            UI_Chrome::rowFocus(d,4,y,248,15,m.row==i);
            if(!m.manage)UI_Chrome::indexStyled(d,8,y+2,char('1'+i-start),m.row==i);
            // Option A non-colliding layout: badge 8..18 | checkbox 23..32 | G1 at x=38 | type x=64 | expr x=126
            d->draw_round_rect(23,y+3,10,10,enabled?UI_COL_INK:UI_COL_MUTED,UI_COL_WHITE);
            if(enabled){d->draw_line(25,y+8,27,y+10,UI_COL_INK);d->draw_line(27,y+10,30,y+5,UI_COL_INK);}
            char id[10];snprintf(id,sizeof(id),"G%u",m.displayNumber(m.order[i]));
            d->draw_text_clipped(38,y+2,24,12,data?UI_COL_INK:scalar?kPlotCurveCol[slot]:mixedColor(m,obj),-1,id);
            const char *name=m.order[i]==m.quickId?UI_TR("Quick","快绘"):data?UI_TR("Data","数据"):scalar?(st->plot_data[slot].is_implicit?UI_TR("Implicit","隐式"):UI_TR("Function","函数")):
                m.at(obj).slow?(k==5?UI_TR("CAS contour","CAS 隐式"):k==0?UI_TR("CAS param","CAS 参数"):k==1?UI_TR("CAS polar","CAS 极坐标"):UI_TR("CAS samples","CAS 显式")):mixedName(k);
            d->draw_text_clipped(64,y+2,60,12,UI_COL_TEXT,-1,name);
            char summary[140];
            if(data){
                const auto &o=*datasetAt(st,m.order[i]);
                snprintf(summary,sizeof(summary),o.liveBook()?UI_TR("XY live n=%u","XY 实时 n=%u"):UI_TR("Snapshot n=%u","快照 n=%u"),dataCount(o));
            } else if(scalar)snprintf(summary,sizeof(summary),"%s",st->plot_expr[slot]);
            else if(k==1||k==3||k==4||k==5)snprintf(summary,sizeof(summary),"%s",m.at(obj).draft.raw[0]);
            else snprintf(summary,sizeof(summary),"(%s,%s)",m.at(obj).draft.raw[0],m.at(obj).draft.raw[1]);
            d->draw_text_clipped(126,y+2,118,12,UI_COL_SECONDARY,-1,summary);
            if(!data&&!scalar&&enabled&&(mixedNotice(m.at(obj).status)||m.at(obj).partial))d->draw_text_raw(245,y+4,8,UI_COL_INK,-1,"!");
        }
        if(m.manage) {
            labels[0]=UI_TR("Up","上移");labels[1]=UI_TR("Down","下移");labels[2]=UI_TR("Delete","删除");
            labels[4]=UI_TR("Done","完成");labels[5]=UI_TR("Back","返回");
        } else {
            const bool data=total&&dataObject(st,m.row);
            if(!hint&&total){
                const int slot=scalarObject(st,m.row);
                const int selected=mixedObject(st,m.row);
                if(slot>=0 && localPlot(st,slot)){
                    char av[20];formatSetupValue(m.local[slot].value,av,sizeof(av));
                    snprintf(dataHint,sizeof(dataHint),UI_TR("Param a=%s  [PLOT SH+L/R]","动态参数 a=%s（绘图页 SH+左右调参）"),av);
                    hint=dataHint;
                }else if(selected>=0&&m.at(selected).slow){
                    const auto &l=m.at(selected);
                    hint=overflowPictureCurrent(st,l)?UI_TR("CAS sampled; Trace/NUM approx","CAS 采样；追踪数表近似"):
                        mixedNotice(l.status);
                    if(!hint)hint=UI_TR("Sampling required","需要重新采样");
                }else if(data){
                    hint=UI_TR("Live/snapshot X/Y data; SH+F4 freeze","实测/快照数据层；SH+F4 定格快照");
                }else if(slot>=0&&pageLayout.visible==calc_graph_menu::detailRows){
                    // A live/slow neighbour reserves this row for the entire
                    // registry. Show the plain expression with full width.
                    hint=st->plot_expr[slot];
                }
            }
            if(!total){
                d->draw_text_centered(8,50,240,12,UI_COL_HELP,-1,UI_TR("F1: New graph object","F1 新增绘图对象"));
            }
            labels[0]=UI_TR("Add","新增");
            if(total){labels[1]=st->shift?UI_TR("Solo","独显"):UI_TR("On/Off","显隐");labels[2]=UI_TR("Manage","管理");labels[4]=UI_TR("Edit","编辑");}
            labels[3]=data?UI_TR("Fit","拟合"):total?UI_TR("Delete","删除"):"";
            if(data&&st->shift)labels[3]=UI_TR("Freeze","快照");
            labels[5]=UI_TR("Back","返回");
        }
    } else {
        drawGraphForm(d,const_cast<CalcState*>(st),false);
        labels[0]=UI_TR("Clr","清空");labels[1]=UI_TR("Preset","预设");
        labels[4]=UI_TR("Save","保存");labels[5]=UI_TR("Cancel","取消");
        if(m.overflowDraftWanted){
            for(unsigned j=0;j<5;++j)labels[j]="";
            hint=UI_TR("CAS sampling; ON cancel","CAS 采样，ON 取消");
        }
    }
    if(st->toast_until_ms)hint=st->toast_msg;
    if(hint&&*hint)UI_Chrome::descriptionBand(d,hint,nullptr,mixedNotice(m.notice)!=nullptr||st->toast_until_ms);
    UI_SoftBar::paint(d,labels,-1,st->shift!=0);d->endFrame();
}

// Normal single-line ink uses widths <=40 (and a wrap bit). Values
// 64..87 identify only the last *drawn* visible graph shape/field. No
// second editor/bitmap/cache is allocated and a changed row cannot reuse
// the old row's ink, even when several keys arrive before the next frame.
static uint8_t graphInkTag(graph_form::Shape shape,unsigned focus) {
    return uint8_t(64+unsigned(shape)*4+focus);
}
static void paintGraphEditor(UI_Display *d,CalcState *st,graph_form::Shape shape,unsigned focus){
    const int y=UI_Chrome::FullRows::at(focus);
    drawEditorBox(d,&st->plot_edit,st->ink,56,y+1,190,14,60,y+2,SYMB_VIS,true,st->cursor_visible,UI_COL_FOCUS_BG);
    st->ink.width=graphInkTag(shape,focus);
}
bool paintGraphEditorField(UI_Display *d,CalcState *st){
    if(!st->mixed)return false;
    const auto &m=*st->mixed;
    const auto shape=m.scalarEdit?(strchr(st->plot_edit.buf,'=')?graph_form::Shape::Implicit:graph_form::Shape::Explicit):graph_form::Shape(m.kind());
    const unsigned focus=m.scalarEdit?0:m.field;
    if(focus>=graph_form::formulaCount(shape)||st->ink.width!=graphInkTag(shape,focus))return false;
    paintGraphEditor(d,st,shape,focus);return true;
}

static void drawGraphForm(UI_Display *d,CalcState *st,bool live) {
    const auto &m=*st->mixed;
    const bool scalar=m.scalarEdit;
    const auto shape=scalar?(strchr(st->plot_edit.buf,'=')?graph_form::Shape::Implicit:graph_form::Shape::Explicit):graph_form::Shape(m.kind());
    const unsigned focus=scalar?0:m.field;
    for(unsigned i=0;i<graph_form::fieldCount(shape);++i){
        const int y=UI_Chrome::FullRows::at(i);const bool on=i==focus;
        const auto f=graph_form::field(shape,i);
        UI_Chrome::rowFocus(d,5,y,245,15,on);
        if(!on)d->draw_hline(7,248,y+14,UI_COL_RULE);
        d->draw_text_raw(11,y+2,12,on?UI_COL_INK:UI_COL_SECONDARY,-1,f.label);
        if(on&&f.formula&&live){
            paintGraphEditor(d,st,shape,focus);
        }else{
            const char *value=scalar?st->plot_edit.buf:f.formula?m.edit.raw[i]:m.edit.bound[i-m.formulas()];
            calcTextSymbols(d,60,y+2,186,12,UI_COL_TEXT,value);
        }
    }
}
void drawSymbView(UI_Display *d,CalcState *st) {
    d->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    if(st->plot_editing_fx&&st->mixed)drawGraphForm(d,st,true);
}
__attribute__((noinline)) void drawParameterPlot(UI_Display *d,CalcState *st){
    auto &m=*st->mixed;const int slot=m.paramSlot;
    const auto &p=m.local[slot];
    d->beginFrame();d->fillBand(0,0,256,127,UI_COL_WHITE);UI_Chrome::topBar(d);
    char context[32];snprintf(context,sizeof(context),UI_TR("G%u Parameter a","G%u 参数 a"),m.displayNumber(m.scalarIds[slot]));
    UI_Chrome::titleStatus(d,UI_TR("Plot","绘图"),context,220);
    d->draw_text_raw(ui_language_zh?228:233,ui_language_zh?0:3,ui_language_zh?12:8,UI_COL_SECONDARY,-1,uiAngleLabel(st->deg_mode));
    const char *keys[6]={};
    if(m.paramConfig){
        const char *labels[]={UI_TR("Minimum","最小值"),UI_TR("Maximum","最大值"),UI_TR("Step","步长")};
        const double v[]={m.paramCandidate.min,m.paramCandidate.max,m.paramCandidate.step};
        for(unsigned i=0;i<3;++i){
            int y=UI_Chrome::FullRows::at(i);const bool on=i+1==m.paramConfig;char buf[32];
            UI_Chrome::rowFocus(d,4,y,248,15,false);d->draw_text_raw(10,y+2,12,UI_COL_TEXT,-1,labels[i]);
            UI_Chrome::inputField(d,94,y,154,15,on?1:0);
            formatSetupValue(v[i],buf,sizeof(buf));d->draw_text_clipped(100,y+2,143,12,UI_COL_INK,-1,on?m.paramRaw:buf);
        }
        keys[0]=UI_TR("Clr","清空");keys[4]=UI_TR("Apply","应用");keys[5]=UI_TR("Cancel","取消");
    }else{
        // Exactly the ordinary paper, all layers and discontinuity guards.
        // The parameter view changes one curve, not the geometry or renderer.
        FrameTrace trace;
        drawTopBar(d,st,&trace,false);
        drawPlotCanvas(d,st);
        drawTraceMarker(d,st,trace,false);
        keys[0]=UI_TR("Reset","重置");keys[1]=UI_TR("Range","范围");keys[2]=UI_TR("Table","数表");
        keys[3]=UI_TR("Step","步长");keys[4]=UI_TR("Keep","保留");keys[5]=UI_TR("Cancel","取消");
    }
    if(m.paramConfig&&st->toast_until_ms)UI_Chrome::descriptionBand(d,st->toast_msg,nullptr,true);
    UI_SoftBar::paint(d,keys);d->endFrame();st->dirty_mask=0;
}
// A narrow table still has room for more than three or four digits.
// Never clip an exponent: reduce precision, not the right-hand end.
static void tableNumber(double v, char *buf, size_t cap, int digits = 9) {
    if (!isfinite(v)) { copyStrSafe(buf, cap, "undef"); return; }
    if (v == 0.0 && digits != 17) { copyStrSafe(buf, cap, "0"); return; }
    char value[32];
    calc_decimal::format(value, v, digits);
    if (strlen(value) >= cap) calc_decimal::format(value, v, 5);
    copyStrSafe(buf, cap, value);
}

static void formatTableValue(const CalcState *st, int slot, double x, char *buf, size_t cap,
                             int digits = 9) {
    if (plotSlotPending(st, slot)) {
        copyStrSafe(buf, cap, "...");
        return;
    }
    if (st->plot_data[slot].is_implicit || st->engine.isImplicitPlot(slot)) {
        copyStrSafe(buf, cap, "eq");
        return;
    }
    double y;
    if (plotEvalAtX(st, slot, x, &y)) {
        if (!plotRpnReady(st, slot) && !(slot == st->measured_slot && x == st->measured_x)) {
            *buf++ = '~';
            --cap;
        }
        tableNumber(y, buf, cap, digits);
    } else if (!plotRpnReady(st, slot) &&
               (!st->plot_data[slot].valid || x < st->plot_data[slot].x_min ||
                x > st->plot_data[slot].x_max)) {
        copyStrSafe(buf, cap, "--");
    } else {
        copyStrSafe(buf, cap, "undef");
    }
}

// One row at full binary64 display precision. Keep the interpolation
// marker: extra display digits never improve the underlying plot samples.
static void drawTableDetail(UI_Display *d,CalcState *st,bool moved) {
    const double x=tableX(st);
    if(!moved)d->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    int slots[CALC_PLOT_SLOTS];
    const int count=activePlotSlots(st,slots);
    int row=0;
    for(int i=0;i<count+2;++i){
        const int slot=i<2?-1:slots[i-2];
        const int y=UI_Chrome::FullRows::at(row++);
        const bool selected=slot>=0&&slot==st->table_fn;
        if(moved&&i==1)continue;
        const int paper=selected?UI_COL_FOCUS_BG:(row&1)?UI_COL_WHITE:UI_COL_ALT_ROW;
        const int left=moved?(slot>=0?76:36):0;
        d->draw_rect(left,y,LCD_PIX_W-left,16,-1,paper);
        if(!moved){
            if(selected)d->draw_rect(0,y+2,2,12,-1,UI_COL_INK);
            if(slot>=0){
                char id[12];plotObjectLabel(st,slot,id);
                UI_Chrome::index(d,6,y+2,char('1'+slot));
                d->draw_text_raw(22,y+2,12,UI_COL_TEXT,-1,id);
            }else d->draw_text_raw(6,y+2,12,UI_COL_TEXT,-1,i?"dx":"x");
        }
        char value[32];
        if(slot<0)tableNumber(i?tableStep(st):x,value,sizeof(value),17);
        else formatTableValue(st,slot,x,value,sizeof(value),17);
        d->draw_text_raw(248-int(strlen(value))*6,y+4,8,UI_COL_INK,-1,value);
    }
}

void drawTableView(UI_Display *disp, CalcState *st, int delta) {
    if (st->table_detail) {
        drawTableDetail(disp, st, delta != 0);
        return;
    }
    disp->setClip(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1);
    // Normal six-row canvas uses the common grid. The high-magnitude
    // offset representation needs a separate base/column header; preserve
    // its compact legacy grid so the numerical meaning is never concealed.
    const bool relative=!st->table_digits;
    const int y0=UI_CONTENT_Y+15;
    const int h=13; // column header + six complete numbers, all in the body
    int active_slots[CALC_PLOT_SLOTS];
    const int active_n=activePlotSlots(st,active_slots);
    if (active_n == 0) {
        disp->draw_rect(0, UI_CONTENT_Y, LCD_PIX_W, UI_CONTENT_H, -1, UI_COL_WHITE);
        disp->draw_text_centered(4,46,248,12,UI_COL_INK,-1,UI_TR("No active function","没有启用的函数"));
        disp->draw_text_centered(4,66,248,12,UI_COL_SECONDARY,-1,UI_TR("SYMB: add a function","SYMB 新增函数"));
        disp->resetClip();
        return;
    }
    int max_off = (active_n > 2) ? (active_n - 2) : 0;
    if (st->table_col_offset < 0) st->table_col_offset = 0;
    if (st->table_col_offset > max_off) st->table_col_offset = max_off;

    int selected=0;
    while(selected<active_n&&active_slots[selected]!=st->table_fn)++selected;
    if(selected==active_n){selected=0;st->table_fn=active_slots[0];}
    if(selected<st->table_col_offset||selected>st->table_col_offset+1)
        st->table_col_offset=selected>max_off?max_off:selected;

    int slotA = active_slots[st->table_col_offset];
    bool has_B = (st->table_col_offset + 1 < active_n);
    int slotB = has_B ? active_slots[st->table_col_offset + 1] : -1;

    int col_f1 = has_B ? 84 : 112;
    int col_f2 = 170;

    if (!delta) {
        disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        {
            disp->draw_box(0,UI_CONTENT_Y,LCD_PIX_W-1,UI_CONTENT_Y+12,-1,UI_COL_SURFACE);
            disp->draw_hline(0,LCD_PIX_W-1,UI_CONTENT_Y+13,UI_COL_BORDER);
            disp->draw_text_raw(6,17,8,UI_COL_INK,-1,relative?"x-Base":"x");
            auto caption=[&](int left,int right,int slot){
                char id[12];plotObjectLabel(st,slot,id);
                UI_Chrome::index(disp,left+5,15,char('1'+slot));
                const int w=disp->measure_text_px(id,8);
                disp->draw_text_raw(right-w-5,17,8,UI_COL_INK,-1,id);
                if(slot==st->table_fn)disp->draw_hline(right-w-5,right-5,25,UI_COL_INK);
            };
            caption(col_f1,has_B?col_f2:LCD_PIX_W,slotA);
            if(has_B)caption(col_f2,LCD_PIX_W,slotB);
        }

        /* Vertical dividers */
        disp->draw_vline(col_f1, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        if (has_B) {
            disp->draw_vline(col_f2, UI_CONTENT_Y, UI_CONTENT_Y + UI_CONTENT_H - 1, UI_COL_BORDER);
        }
    }

    if (delta) {
        // Only the first row is selected. The copied row either becomes
        // selected (down) or loses focus (up); no second sample required.
        const int y=y0+(delta<0 ? h : 0);
        const bool odd=(st->table_row+(delta<0))&1;
        // Copy the four unchanged rows on the safe side of the
        // recolour so that neither operation overwrites its source.
        const int src=y0+(delta>0 ? h : 0);
        if ((delta<0 && !disp->moveScanlines(src+h,y+h,4*h)) ||
            !disp->moveNumRow(src,y,odd,delta>0,h) ||
            (delta>0 && !disp->moveScanlines(src+h,y+h,4*h))) delta=0;
    }
    // Row colour follows the anchored index, so moving a painted row
    // is pixel-identical to a full redraw, including negative offsets.
    const double step = tableStep(st);
    const double base = st->table_digits ? 0.0 : tableBase(st);
    int first = delta > 0 ? 5 : 0, end = delta < 0 ? 1 : 6;
    for (int r = first; r < end; ++r) {
        const int ry = y0 + r*h;
        const int index = st->table_row + r;
        const int paper=!r ? UI_COL_FOCUS_BG : (index&1) ? UI_COL_ALT_ROW : UI_COL_WHITE;
        const int rule=UI_COL_BORDER;
        disp->draw_rect(0,ry,LCD_PIX_W,h,-1,paper);
        if (!r) disp->draw_rect(0,ry+2,2,h-4,-1,UI_COL_INK);
        disp->draw_vline(col_f1,ry,ry+h-1,rule);
        if (has_B) disp->draw_vline(col_f2,ry,ry+h-1,rule);

        const double xv = tableCoordinate(st->table_x0, step, index);
        char bx[13], b1[14], b2[14];
        if (st->table_digits) tableNumber(xv, bx, sizeof(bx), st->table_digits);
        else tableNumber(xv - base, bx, sizeof(bx));
        formatTableValue(st, slotA, xv, b1, sizeof(b1));
        // 12 / 13 / 13 digits at a six-pixel advance. The formatters
        // have already reserved space for a negative sign and exponent.
        auto value=[&](int edge,const char *text) {
            disp->numValue(edge-4,ry+(h-8)/2,text,paper);
        };
        value(col_f1,bx);
        value(has_B ? col_f2 : LCD_PIX_W,b1);
        if (has_B) {
            formatTableValue(st, slotB, xv, b2, sizeof(b2));
            value(LCD_PIX_W,b2);
        }
    }

    disp->resetClip();
}


} // namespace calc_internal
