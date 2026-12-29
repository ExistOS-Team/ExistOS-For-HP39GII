#define HP39_WB_SOLVER 1
#include "DeskPaint.h"
#include "../../../graphics/UIAngleLabel.h"

namespace study {

const char *Paint::solverTitle(const Sheet &e){
    if(e.modeMenu)return UI_TR("Mode","模式");
    if(e.mode==Mode::Formula&&e.formula&&e.formula->focus)
        return e.formula->focus==5?UI_TR("Bounds & seed","范围与初值"):e.formula->focus>=3?UI_TR("Favorites","公式收藏"):UI_TR("Library","公式库");
    if(e.mode==Mode::Ode&&e.display&&e.formula&&e.formula->extra.tableMode)
        return UI_TR("RK4 samples","RK4 样点");
    switch(e.mode){
    case Mode::Poly:return UI_TR("Polynomial","多项式");
    case Mode::Lines:return e.importingLines()?UI_TR("Matrix","增广矩阵"):UI_TR("Linear","线性方程");
    case Mode::Single:return UI_TR("Find root","单变量求根");
    case Mode::Formula:return UI_TR("Formula","公式反解");
    case Mode::Pair:return UI_TR("Nonlinear 2","非线性 2元");
    case Mode::Triple:return UI_TR("Nonlinear 3","非线性 3元");
    case Mode::Ode:return UI_TR("ODE","微分方程");
    }return "";
}
const char *Paint::solverContext(const Sheet &e,char (&context)[64]){
    const char *mode=solverTitle(e);char status[28]={};
    if(e.modeMenu||(e.mode==Mode::Formula&&e.formula&&e.formula->focus)||e.importingLines())return mode;
    if(e.display){
        if(e.mode==Mode::Ode&&e.formula&&e.formula->extra.tableMode){
            const auto &f=e.formula->extra;snprintf(status,sizeof(status),"%u/%u ~",unsigned(f.row)+1,unsigned(f.rows));
        }else snprintf(status,sizeof(status),"%u/%u",e.checkingLines()?unsigned(e.cursor):unsigned(e.pick)+1,unsigned(e.out.n));
    }else if(e.mode==Mode::Poly)snprintf(status,sizeof(status),ui_language_zh?"%u次":"d=%u",unsigned(e.degree));
    else if(e.mode==Mode::Lines){
        const unsigned origin=e.lineSource&31,n=e.dim;
        if(origin>=1&&origin<=9)snprintf(status,sizeof(status),"%ux%u M%u%s%s",n,n+1,origin,e.lineSource&64?"~":"",e.lineSource&128?"*":"");
        else snprintf(status,sizeof(status),"%ux%u%s",n,n+1,origin?" ~":"");
    }else if(e.mode==Mode::Ode&&e.formula)snprintf(status,sizeof(status),"%s %s",e.formula->extra.second?"y''":"y'",UIFontLabelStart(uiAngleLabel(e.degrees)));
    else snprintf(status,sizeof(status),"%s",UIFontLabelStart(uiAngleLabel(e.degrees)));
    snprintf(context,sizeof(context),"%s %s",mode,status);return context;
}
void Paint::eqCell(int x,int y,int w,int h,const char *val,bool selected,
            const char *prefix,bool rhs) const {
    UI_Chrome::rowFocus(d,x,y,w,h,selected,rhs?UI_COL_SURFACE:UI_COL_WHITE);
    const int head=prefix?52:0;
    if(prefix)label(x+6,y+(h-8)/2,head-8,prefix,UI_COL_SECONDARY);
    const int width=w-head-8;
    const int n=d->measure_text_px(val,8);
    if(n<=width)label(x+w-4-n,y+(h-8)/2,n,val);
    else {char shortValue[42];label(x+head+4,y+(h-8)/2,width,numberViewport(val,width,shortValue));}
}
void Paint::eqTrim(const char *name,const char *value,bool) const {
    const int y=UI_Chrome::FullRows::at(5);
    bg(5,y,246,15,UI_COL_SURFACE);
    label(9,y+4,50,name,UI_COL_SECONDARY);
    label(65,y+4,181,*value?value:"0",UI_COL_INK);
}
void Paint::poly(const Sheet &e) const {
    using R=UI_Chrome::FullRows;
    char sel[10]={0};const int cols=e.degree>3?4:int(e.degree)+1;
    for(int i=0;i<=e.degree;++i){
        const int k=e.degree-i,x=5+i%cols*246/cols,y=R::at(1+2*(i/cols)),w=246/cols-2;
        char name[8];if(k>=2)snprintf(name,sizeof(name),"x^%d",k);else strcpy(name,k?"x":UI_TR("const","常数"));
        const bool selected=e.field==i;UI_Chrome::rowFocus(d,x,y,w,31,selected);
        center(x,y+4,w,name,UI_COL_SECONDARY);
        char shortValue[42];center(x+4,y+18,w-8,numberViewport(*e.poly[k]?e.poly[k]:"0",w-8,shortValue),UI_COL_INK);
        if(selected)strcpy(sel,name);
    }
    if(e.why==Issue::OK)eqTrim(sel,e.poly[e.degree-e.field],e.fresh);
}
void Paint::systemGrid(const Sheet &e) const {
    using R=UI_Chrome::FullRows;
    const int n=e.dim,cols=n+1,w=246/cols;
    static const char *const names[]={"x","y","z","t","b"};
    for(int j=0;j<=n;++j){
        const int col=j==n?4:j,x=5+j*w;
        center(x,R::glyph(0,8),w-2,names[col],j==n?UI_COL_INK:UI_COL_SECONDARY);
        for(int i=0;i<n;++i)eqCell(x,R::at(i+1),w-2,15,*e.system[i][col]?e.system[i][col]:"0",e.field==i*cols+j,nullptr,j==n);
    }
    const int i=e.field/cols,j=e.field%cols;
    const int col=j==n?4:j;char sel[12];snprintf(sel,sizeof(sel),"R%d %s",i+1,names[col]);
    if(e.why==Issue::OK)eqTrim(sel,e.system[i][col],e.fresh);
}
void Paint::eqExpr(const Sheet &e,unsigned i,int y) const {
    const bool active=e.field==i;
    const char *raw=e.raw[i+e.two()];const int n=int(strlen(raw)),c=active?int(e.cursor):0;
    const int start=c>32?c-32:0;
    UI_Chrome::rowFocus(d,5,y,246,15,active);
    label(10,y+4,18,i?"II":"I",UI_COL_SECONDARY);
    char line[34]={};memcpy(line,raw+start,size_t(n-start>33?33:n-start));
    label(31,y+4,198,*line?line:"_",UI_COL_INK);
    if(start)label(23,y+4,6,"<",UI_COL_SECONDARY);
    if(n-start>33)label(234,y+4,12,">",UI_COL_SECONDARY);
    if(active&&!e.fresh)d->draw_vline(30+6*(c-start),y+2,y+12,UI_COL_INK);
}
void Paint::numerical(const Sheet &e) const {
    using R=UI_Chrome::FullRows;
    const unsigned first=e.why!=Issue::OK&&e.field>=5?1:0,visible=e.why!=Issue::OK?5:6;
    const char *const names[]={UI_TR("Lower","下界"),UI_TR("Upper","上界"),"x0","y0"};
    for(unsigned row=0;row<visible&&first+row<e.count();++row){
        const unsigned i=first+row;const int y=R::at(row);
        if(i<=unsigned(e.two()))eqExpr(e,i,y);
        else eqCell(5,y,246,15,e.parm[i-1-e.two()],e.field==i,names[i-1-e.two()]);
    }
}
void Paint::linearAnswers(const Sheet &e,bool sh) const {
    static const char *const names[]={"x","y","z","t"};
    char val[32];
    if(e.checkingLines()) {
        const unsigned i=e.cursor-1;
        label(8,17,236,UI_TR("Substitution of displayed values","代入显示值"),UI_COL_INK,12);
        LineCheck c;
        if(e.lineCheck(i,c)) {
            const char *const labels[]={UI_TR("Left side","等式左边"),UI_TR("Right side","等式右边"),
                UI_TR("LHS - RHS","残差"),UI_TR("|r| / scale","相对差")};
            const double values[]={c.lhs,c.rhs,c.residual,c.relative};
            for(unsigned k=0;k<4;++k) {
                const int y=UI_Chrome::FullRows::at(k+1);
                if(k&1)bg(5,y-1,246,14,UI_COL_ALT_ROW);
                label(12,y+1,92,labels[k],UI_COL_SECONDARY,12);
                if(k==3&&c.zeroScale)strcpy(val,"n/a (0/0)");
                else calc_decimal::format(val,values[k],14);
                label(107,y+1,140,val,UI_COL_INK,12);
            }
            if(c.zeroScale)hint(UI_TR("Both sides are zero","等式两边均为零"));
            else if(c.relative>Sheet::lineTolerance)hint(UI_TR("Large residual; edit or use CAS","残差过大，请用 CAS"),true);
        } else hint(UI_TR("Check outside numeric range","超出数值范围"),true);
        softbar(UI_TR("Edit","编辑"),UI_TR("Prev","上项"),UI_TR("Next","下项"),"",
                UI_TR("Result","结果"),UI_TR("Back","返回"));
        return;
    }
    for(unsigned i=0;i<e.out.n;++i) {
        const int y=UI_Chrome::FullRows::at(i);
        UI_Chrome::rowFocus(d,5,y,246,14,e.pick==i);
        label(13,y+1,20,names[i],UI_COL_SECONDARY,12);
        calc_decimal::format(val,e.out.x[i],14);
        label(58,y+1,188,val,UI_COL_INK,12);
    }
    if(e.out.limited)hint(UI_TR("Check failed; edit or use CAS","残差过大，请用 CAS"),true);
    
    softbar(UI_TR("Edit","编辑"),UI_TR("Prev","上项"),UI_TR("Check","代回"),
            e.out.limited?"":sh?UI_TR("Cp all","复制组"):UI_TR("Copy","复制"),e.out.limited?"":UI_TR("All","整组"),UI_TR("Back","返回"),sh);
}

void Paint::answer(const Sheet &e) const {
    const Answers &r=e.out;
    const int i=e.pick;
    char a[32],b[32],line[64];
    static const char tags[]="xyzt";
    if(e.mode==Mode::Ode&&e.formula)
        snprintf(line,sizeof(line),"x = %s",e.formula->extra.param[3]);
    else if(e.mode==Mode::Formula&&e.formula&&e.formula->unknown<e.formula->n)
        snprintf(line,sizeof(line),UI_TR("Found roots: %s","已找到的根：%s"),e.formula->names[e.formula->unknown]);
    else if(e.rowAnswers())strcpy(line,UI_TR("Numerical solution","数值解"));
    else if(e.mode==Mode::Single)strcpy(line,UI_TR("Found real roots","已找到的实根"));
    else strcpy(line,r.limited?UI_TR("Partial roots","部分根"):r.im[i]?UI_TR("Complex root","复根"):UI_TR("Real root","实根"));
    label(8,UI_Chrome::FullRows::glyph(0),240,line,UI_COL_SECONDARY,12);
    const int w=246/r.n;
    for (int j=0;j<r.n;++j) {
        char name[6]={0};
        if(e.mode==Mode::Ode)strcpy(name,j?"y'":"y");
        else if(e.rowAnswers())name[0]=tags[j];
        else { name[0]=e.mode==Mode::Formula?'#':'x';name[1]=char('1'+j); }
        // Each root is a browse choice for Copy/Insert, not a
        // persistent mode tab. Keep the tabs' underline elsewhere.
        const int x=5+w*j;
        const int y=UI_Chrome::FullRows::at(1);
        UI_Chrome::browseFocus(d,x,y,w-3,15,i==j);
        center(x,y+4,w-3,name,UI_COL_INK);
    }
    calc_decimal::format(a,r.x[i],14);
    if (r.im[i]) {
        calc_decimal::format(b,fabs(r.im[i]),14);
        center(6,52,244,a,UI_COL_INK,12);
        snprintf(line,sizeof(line),"%c %s i",r.im[i]<0?'-':'+',b);
        center(6,67,244,line,UI_COL_INK,12);
    } else center(6,56,244,a,UI_COL_INK,16);
    calc_decimal::format(b,r.error[i],6);
    if (ui_language_zh)
        snprintf(line,sizeof(line),UI_UTF8_MARK "%s: %s",e.mode==Mode::Ode?"步长减半差":e.rowAnswers()?"最大残差":"残差",b);
    else snprintf(line,sizeof(line),"%s: %s (internal)",e.mode==Mode::Ode?"Halving diff":e.rowAnswers()?"Max residual":"Residual",b);
    center(5,85,246,line,UI_COL_SECONDARY);
    if(e.mode==Mode::Formula&&e.formula) {
        const auto &f=*e.formula;
        snprintf(line,sizeof(line),UI_TR("[%s,%s] bounded search","[%s,%s] 部分根"),
                 f.autoRange?"-1e8":f.limits[0],f.autoRange?"1e8":f.limits[1]);
        hint(line,r.limited);
    } else if(e.mode==Mode::Single) {
        snprintf(line,sizeof(line),UI_TR("[%s,%s] bounded search","[%s,%s] 部分根"),e.parm[0],e.parm[1]);
        hint(line,r.limited);
    } else if(r.limited)hint(UI_TR("Incomplete; use CAS","部分结果；可用 CAS"),true);
    softbar(UI_TR("Edit","编辑"),UI_TR("Prev","上项"),UI_TR("Next","下项"),e.mode==Mode::Ode&&e.formula&&e.formula->extra.rows?UI_TR("Table","数表"):UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
static const char *solverModeLabel(void *,unsigned i,char *,size_t){
    static constexpr const char *const namesEn[]={"Polynomial","Linear sys","Root search","Formula","Nonlinear 2/3","ODE (RK4)"};
    static constexpr const char *const namesZh[]={"\x1f" "多项式","\x1f" "线性方程组","\x1f" "单变量求根","\x1f" "公式反解","\x1f" "非线性方程组","\x1f" "微分方程"};
    const auto *names=ui_language_zh?namesZh:namesEn;
    return names[i];
}
static const char *solverModeDesc(void *,unsigned i,char *,size_t){
    static constexpr const char *const detailsEn[]={"Real & complex roots, degree 2-6","2-4 unknowns, augmented matrix","Search real roots in a range","Known values, solve one target","2 or 3 eqns near seed (F2 switch)","Numerical trajectory of an ODE"};
    static constexpr const char *const detailsZh[]={"\x1f" "二至六次实根与复根","\x1f" "二至四元，增广矩阵","\x1f" "区间内搜索实根","\x1f" "已知量反解任意未知量","\x1f" "2/3 元方程组，F2 随时切换","\x1f" "常微分方程数值轨迹"};
    const auto *details=ui_language_zh?detailsZh:detailsEn;
    return details[i];
}
struct FormulaMenuCtx { const Sheet *e; };
static const char *formulaCatLabel(void *,unsigned i,char *,size_t){
    static constexpr const char *const catsEn[]={"Mechanics","Circuits","Thermal","Geometry","Favorites"};
    static constexpr const char *const catsZh[]={"\x1f" "力学","\x1f" "电路","\x1f" "热学流体","\x1f" "几何","\x1f" "收藏"};
    const auto *cats=ui_language_zh?catsZh:catsEn;
    return cats[i];
}
static const char *formulaCatDesc(void *,unsigned i,char *,size_t){
    static constexpr const char *const descEn[]={"Speed, force, pressure, energy","Ohm, power, divider, charge, RC","Ideal gas, heat, density, fluid","Circle, cylinder, triangle, box","Saved custom formulas (4 slots)"};
    static constexpr const char *const descZh[]={"\x1f" "速度、牛顿定律、压强、动能","\x1f" "欧姆定律、电功率、分压、RC","\x1f" "理想气体、显热、密度、流体","\x1f" "圆、圆柱、三角形、勾股定理","\x1f" "已收藏的自定义公式（4 槽）"};
    const auto *desc=ui_language_zh?descZh:descEn;
    return desc[i];
}
static const char *formulaPresetLabel(void *vp,unsigned i,char *,size_t){
    const auto &e=*static_cast<const FormulaMenuCtx*>(vp)->e;
    const auto &p=formulaPresets[(e.cursor%4)*6+i];
    return ui_language_zh?p.zh:p.en;
}
static const char *formulaPresetDesc(void *vp,unsigned i,char *,size_t){
    const auto &e=*static_cast<const FormulaMenuCtx*>(vp)->e;
    return formulaPresets[(e.cursor%4)*6+i].expr;
}
static const char *formulaFavLabel(void *vp,unsigned i,char *buf,size_t cap){
    const auto &f=*static_cast<const FormulaMenuCtx*>(vp)->e->formula;
    const char *raw=f.favorites.slot[i];
    if(!*raw)return UI_TR("Empty","未收藏");
    snprintf(buf,cap,"%s",raw);return buf;
}
static const char *formulaFavDesc(void *vp,unsigned i,char *buf,size_t cap){
    const auto &f=*static_cast<const FormulaMenuCtx*>(vp)->e->formula;
    (void)i;
    snprintf(buf,cap,UI_TR("Current: %s","当前：%s"),f.raw);return buf;
}
static const char *lineSlotLabel(void *,unsigned i,char *buf,size_t cap){
    snprintf(buf,cap,"M%u",i+1);return buf;
}
static const char *lineSlotDesc(void *,unsigned,char *,size_t){
    return UI_TR("Augmented [A|b]: 2..4 rows, cols=rows+1","增广矩阵 [A|b]：2 至 4 行，列数=行数+1");
}
void Paint::solver(const Sheet &e,bool sh) const {
    using R=UI_Chrome::FullRows;
    if(e.modeMenu) {
        datum::MenuSource src{};
        src.count=6;
        src.layout=datum::MenuLayout::TwoCol;
        src.numbered=true;
        src.labelFn=solverModeLabel;
        src.descFn=solverModeDesc;
        datum::StandardMenu::draw(d,src,e.pick<6?e.pick:0,-1,false);
        softbar("","","","",UI_TR("Open","打开"),UI_TR("Back","返回"));return;
    }
    if(e.mode==Mode::Formula&&e.formula&&e.formula->focus){
        const auto &f=*e.formula;
        if(f.focus==5){
            const char *const labels[]={UI_TR("Lower bound","下界 Lower"),UI_TR("Upper bound","上界 Upper"),UI_TR("Initial seed","初值 Seed")};
            for(unsigned i=0;i<3;++i){
                const int y=R::at(i+1);
                datum::FormView::workbenchField(d,y,datum::FormView::Columns::Limits,e.pick==i?(e.fresh?2:1):0,labels[i],*f.limits[i]?f.limits[i]:"_");
            }
            aligned(8,R::at(0),240,16,f.autoRange?UI_TR("Mode: Auto-bracket around seed","范围：按初值自动扩界搜索"):UI_TR("Mode: Manual [Lower, Upper]","范围：手动指定区间 [下界, 上界]"),UI_COL_INK,12);
            UI_Chrome::descriptionBand(d,f.autoRange?UI_TR("Auto probes [-10,10]..[-1e8,1e8]","自动搜索多级区间，可按 F1 切手动"):UI_TR("Search strictly inside [Lower, Upper]","仅在指定区间内搜索实根"));
            softbar(f.autoRange?UI_TR("Manual","切手动"):UI_TR("Auto","切自动"),"","","",UI_TR("OK","确定"),UI_TR("Back","返回"));return;
        }
        if(f.focus==4){
            label(8,20,239,UI_TR("Replace selected favorite?","替换所选收藏？"),UI_COL_INK,12);
            char line[40]{};const char *old=f.favorites.slot[e.pick];
            strncpy(line,old,39);label(8,35,239,line);
            if(strlen(old)>39)label(8,51,239,old+39);
            label(8,64,239,UI_TR("New formula:","新公式："),UI_COL_SECONDARY,12);
            memset(line,0,sizeof line);strncpy(line,f.raw,39);label(8,83,239,line);
            if(strlen(f.raw)>39)label(8,99,239,f.raw+39);
            softbar("","","","",UI_TR("Write","替换"),UI_TR("Cancel","取消"));return;
        }
        FormulaMenuCtx fctx{&e};
        if(f.focus==3){
            datum::MenuSource src{};
            src.count=f.favorites.count;
            src.layout=datum::MenuLayout::OneCol;
            src.numbered=true;
            src.ctx=&fctx;
            src.labelFn=formulaFavLabel;
            src.descFn=formulaFavDesc;
            datum::StandardMenu::draw(d,src,e.pick<f.favorites.count?e.pick:0,-1,false);
            if(f.favorites.blocked||e.why!=Issue::OK)
                UI_Chrome::descriptionBand(d,f.favorites.blocked?UI_TR("Archive issue; read only","文件异常，仅可读取"):UI_TR("Check equation or choose a favorite","检查等式或选择收藏"),nullptr,true);
            softbar("",f.favorites.blocked?"":UI_TR("Save","收藏"),"","",UI_TR("Load","载入"),UI_TR("Back","返回"));return;
        }
        datum::MenuSource src{};
        src.count=f.focus==1?5:6;
        src.layout=datum::MenuLayout::TwoCol;
        src.numbered=true;
        src.ctx=&fctx;
        src.labelFn=f.focus==1?formulaCatLabel:formulaPresetLabel;
        src.descFn=f.focus==1?formulaCatDesc:formulaPresetDesc;
        datum::StandardMenu::draw(d,src,e.pick<src.count?e.pick:0,-1,false);
        softbar("","","","",f.focus==1?UI_TR("Open","打开"):UI_TR("Load","载入"),UI_TR("Back","返回"));return;
    }
    if(e.mode==Mode::Ode&&e.display&&e.formula&&e.formula->extra.tableMode){
        const auto &f=e.formula->extra;char v[32];
        const char *const names[]={"x","y","y'"};constexpr int w=82;
        for(int k=0;k<3;++k)center(5+k*w,R::glyph(0,8),w,names[k],UI_COL_SECONDARY);
        const unsigned start=f.rows<=5?0:f.row+3>f.rows?f.rows-5:f.row>2?f.row-2:0;
        for(unsigned i=0;i<5&&start+i<f.rows;++i){
            const unsigned r=start+i;const int y=R::at(i+1);UI_Chrome::rowFocus(d,5,y,246,15,r==f.row);
            for(int k=0;k<3;++k){
                if(k==2&&!f.phaseOK)strcpy(v,"--");else for(int digits=7;digits>=3;--digits){calc_decimal::format(v,double(f.samples[k][r]),digits);if(strlen(v)*6<=w-7)break;}
                center(9+k*w,y+4,w-7,v,UI_COL_INK);
            }
        }
        softbar(UI_TR("Result","结果"),f.phaseOK?UI_TR("Data","数据"):"",UI_TR("Copy","复制"),UI_TR("Graph","轨迹"),f.phaseOK?UI_TR("Phase","相图"):"",UI_TR("Back","返回"));return;
    }
    if(e.extended()&&e.formula&&!e.display){
        const auto &f=e.formula->extra;const bool triple=e.mode==Mode::Triple;
        const unsigned count=!triple&&!f.second?5:6,visible=e.why!=Issue::OK?5:6;
        const unsigned base=count>visible&&e.field>=visible?count-visible:0;
        for(unsigned k=0;k<visible&&base+k<count;++k){
            const unsigned j=base+k,i=count==5&&j>=3?j+1:j;const bool expr=i<(triple?3:1);
            const char *v=expr?(triple?f.triple[i]:f.ode):(triple?f.seed[i-3]:f.param[i-1]);
            const char *const pn[]={"x0","y0","y'0",UI_TR("End","终点"),UI_TR("Step","步长")};const char *const sn[]={"x0","y0","z0"};
            const char *name=expr?(triple?(i==0?"I":i==1?"II":"III"):(f.second?"y''":"y'")):triple?sn[i-3]:pn[i-1];
            const int y=R::at(k);UI_Chrome::rowFocus(d,5,y,246,15,e.field==i);
            label(9,y+4,32,name,UI_COL_SECONDARY);
            const int start=e.field==i&&expr&&e.cursor>32?e.cursor-32:0;char shown[34]={};strncpy(shown,v+start,33);
            label(44,y+4,200,*shown?shown:"_",UI_COL_INK);
            if(expr&&e.field==i&&!e.fresh)d->draw_vline(44+6*(e.cursor-start),y+2,y+12,UI_COL_INK);
        }
        if(e.why!=Issue::OK)hint(UI_TR("Check domain, seed or step","检查定义域、初值或步长"),true);
        else if(!triple&&count==5){
            double x,end,step;if(parseDecimal(f.param[0],x)&&parseDecimal(f.param[3],end)&&parseDecimal(f.param[4],step)&&step>0){
                const double steps=ceil(fabs(end-x)/step);char msg[48];
                if(steps<=512)snprintf(msg,sizeof(msg),UI_TR("Step count: %u/512","步数：%u/512"),unsigned(steps));
                else strcpy(msg,UI_TR("Step count >512","步数超过512"));
                label(9,R::glyph(5),238,msg,UI_COL_SECONDARY,12);
            }
        }
        softbar(UI_TR("Mode","模式"),triple?(sh&&e.editingExpr()?UI_TR("Import","导入"):UI_TR("2 vars","二元")):UI_TR("Order","阶数"),UI_TR("Clear","清空"),"",UI_TR("Solve","求解"),UI_TR("Back","返回"),sh);return;
    }
    if(e.mode==Mode::Formula&&e.formula&&!e.display){
        const auto &f=*e.formula;
        const int start=e.field==0&&e.cursor>36?e.cursor-36:0;
        UI_Chrome::inputField(d,5,R::at(0),246,16,e.field==0?(e.fresh?2:1):0);
        char visible[39]={};strncpy(visible,f.raw+start,38);
        label(11,R::glyph(0,8),232,*visible?visible:UI_UTF8_MARK "·",UI_COL_INK);
        if(e.field==0&&!e.fresh)d->draw_vline(11+6*(e.cursor-start),R::at(0)+2,R::at(0)+12,UI_COL_INK);
        const unsigned limit=4,base=e.field>limit?e.field-limit:0;
        for(unsigned k=0;f.fieldsCurrent&&k<limit&&base+k<unsigned(f.n);++k){
            const unsigned j=base+k;const int y=R::at(k+1);
            const bool target=j==f.unknown;
            UI_Chrome::inputField(d,5,y,246,16,e.field==j+1?(e.fresh?2:1):0);
            label(11,y+4,63,f.names[j],target?UI_COL_INK:UI_COL_SECONDARY);
            if(target){
                d->draw_round_rect(76,y+2,64,12,UI_COL_INK,UI_COL_WHITE);
                center(76,y+2,64,UI_TR("Target","求解目标"),UI_COL_INK,12);
            } else {
                const char *value=f.values[j];
                label(79,y+4,166,*value?value:UI_UTF8_MARK "·",*value?UI_COL_INK:UI_COL_MUTED);
            }
        }
        const char *msg=e.why==Issue::OK?nullptr:
            e.why==Issue::NoRoot?UI_TR("No root; F3 adjust bounds/seed","未找到根，按 F3 设范围或初值"):
            e.why==Issue::Number?UI_TR("Fill known values first","先填写已知量"):
            UI_TR("Check formula & variable names","检查公式及变量名");
        if(msg)UI_Chrome::descriptionBand(d,msg,nullptr,true);
        else if(e.field==0)UI_Chrome::descriptionBand(d,e.alphaLock?UI_TR("Letters locked; ALPHA exits","字母连输；ALPHA退出"):
             e.alpha?UI_TR("One letter; SH uppercase","输入字母；SH大写"):UI_TR("SH+F2 bookmark | F3 bounds","SH+F2 存收藏 | F3 范围"));
        else {
            char rbuf[56];
            if(f.autoRange)snprintf(rbuf,sizeof(rbuf),UI_TR("Range: Auto (F3 bounds) | seed=%s","范围：自动（F3设区间） | 初值=%s"),f.limits[2]);
            else snprintf(rbuf,sizeof(rbuf),UI_TR("Range: [%s, %s] seed=%s","范围：[%s, %s] 初值=%s"),f.limits[0],f.limits[1],f.limits[2]);
            UI_Chrome::descriptionBand(d,rbuf);
        }
        if(!msg&&!f.fieldsCurrent)label(9,R::glyph(2),238,UI_TR("Complete the equation first","先输入完整等式"),UI_COL_SECONDARY,12);
        softbar(UI_TR("Mode","模式"),sh?UI_TR("Star","存收藏"):UI_TR("Fields","变量"),sh?UI_TR("Favs","收藏"):UI_TR("Range","范围"),e.field==0?UI_TR("Lib","公式库"):e.field<=f.n?UI_TR("Target","未知"):"",e.field==0?UI_TR("Next","下一项"):UI_TR("Solve","求解"),UI_TR("Back","返回"),sh);return;
    }
    if(e.importingLines()) {
        if(e.cursor>=5) {
            char name[32];snprintf(name,sizeof(name),UI_TR("Write equations to M%u?","写入方程到 M%u？"),unsigned(e.pick)+1);
            label(8,24,240,name,UI_COL_INK,12);
            label(8,43,240,UI_TR("Existing slot will be replaced","将替换原矩阵槽"),UI_COL_INK,12);
            hint(UI_TR("Only this selected M slot changes","仅修改选定的 M 槽"));
            softbar("","","","",UI_TR("Write","写入"),UI_TR("Cancel","取消"));
        } else if(e.cursor>=3) {
            const auto &q=e.lineImport;char raw[64];const unsigned source=q.source&31;
            if(source<=9)snprintf(raw,sizeof(raw),UI_TR("M%u copy  %ux%u","M%u复制  %ux%u"),source,q.dim,q.dim+1);
            else snprintf(raw,sizeof(raw),source==10?UI_TR("Last result  %ux%u","上次结果  %ux%u"):UI_TR("Clipboard  %ux%u","剪贴板  %ux%u"),q.dim,q.dim+1);
            label(10,18,238,UI_TR("Replace equations?","替换方程？"),UI_COL_INK,12);
            label(10,39,238,raw,UI_COL_INK,12);
            label(10,60,238,UI_TR("Original source stays unchanged","原矩阵保持不变"),UI_COL_HELP,12);
            hint(q.source&64?UI_TR("Rounded to numeric fields","按数值栏位数近似"):UI_TR("Only local equation draft replaced","仅替换当前方程草稿"));
            softbar("","","","",UI_TR("Yes","替换"),UI_TR("Cancel","取消"));
        } else if(e.cursor==2) {
            center(8,52,240,UI_TR("Reading matrix...","正在读矩阵"),UI_COL_INK,12);
            softbar("","","","","",UI_TR("Wait","等待"));
        } else {
            datum::MenuSource src{};
            src.count=9;
            src.layout=datum::MenuLayout::TwoCol;
            src.numbered=true;
            src.labelFn=lineSlotLabel;
            src.descFn=lineSlotDesc;
            datum::StandardMenu::draw(d,src,e.pick<9?e.pick:0,-1,false);
            softbar("","","",UI_TR("Write","写入"),UI_TR("Read","读取"),UI_TR("Back","返回"));
        }
        return;
    }
    if (e.display) {if(e.mode==Mode::Lines)linearAnswers(e,sh);else answer(e);return;}
    const char *const issues[]={"",UI_TR("Complete the highlighted number","请输入完整数值"),
        UI_TR("Leading coefficient cannot be zero","首项系数不能为零"),UI_TR("Check scales or use CAS","检查数值量级，或使用 CAS"),
        UI_TR("Close or multiple roots: use CAS","有近似重合根，请用 CAS"),UI_TR("Singular or too close: try CAS","矩阵奇异或近似奇异，试用 CAS"),
        UI_TR("No real roots. Try CAS for complex.","无实根，请用 CAS 求复根"),UI_TR("No convergence. Try new seeds or CAS","未收敛，请换初值或用 CAS"),
        UI_TR("Check names, parentheses and nesting","检查名称、括号及嵌套"),UI_TR("Check bounds and starting values","检查范围与初值"),
        UI_TR("Stopped. Inputs kept.","已停止，保留输入"),UI_TR("Text too long","文本太长"),UI_TR("No draft. Type directly or open Calc","没有草稿，可直接输入或打开 Calc"),
        UI_TR("Check domain, scale or initial values","检查定义域、量级或初值"),UI_TR("Fill a field","请填写一项")};
    if (e.mode==Mode::Poly) poly(e);
    else if (e.mode==Mode::Lines) systemGrid(e);
    else numerical(e);
    if (e.why!=Issue::OK) hint(issues[unsigned(e.why)],true);

    softbar(sh?"<Mode":UI_TR("Mode","模式"),
            e.mode==Mode::Poly?(sh?"Deg-":UI_TR("Degree","次数")):e.mode==Mode::Lines?(sh?"Size-":UI_TR("Size","规模")):
            e.two()?(sh&&e.editingExpr()?UI_TR("Import","导入"):UI_TR("3 vars","三元")):e.editingExpr()?UI_TR("Import","导入"):UI_TR("Eqn","方程"),sh?UI_TR("Paste","粘贴"):e.mode==Mode::Lines?UI_TR("Matrix","矩阵"):UI_TR("Clear","清空"),
            sh&&!e.editingExpr()?UI_TR("Last","上次"):UI_TR("Exact","精确"),UI_TR("Solve","求解"),UI_TR("Back","返回"),sh);
}


void Paint::complexValue(const ComplexPage &f) const {
    const char *const parts[]={UI_TR("Number","数值"),UI_TR("Real","实部"),UI_TR("Imag","虚部"),UI_TR("Mod","模"),UI_TR("Arg","辐角")};
    UI_Chrome::rowFocus(d,5,16,74,15,f.output==0);
    center(7,20,70,UI_TR("All z","完整 z"),UI_COL_INK);
    center(80,17,171,UI_TR("Complex value","复数值"),UI_COL_INK,12);
    // Keep an isotropic scale. A dot at the origin has no argument.
    const int cx=42,cy=64;
    bg(6,32,72,64,UI_COL_CARD);
    d->draw_hline(9,75,cy,153); d->draw_vline(cx,34,93,153);
    label(63,67,14,"Re",UI_COL_SECONDARY);label(45,34,14,"Im",UI_COL_SECONDARY);
    const double radius=f.z.modulus();
    int x=cx,y=cy;
    if (radius>0) {
        x+=int(round(27*(f.z.x/radius)));
        y-=int(round(27*(f.z.y/radius)));
        d->draw_line(cx,cy,x,y,UI_COL_INK);
    }
    d->draw_rect(x-2,y-2,5,5,UI_COL_INK,UI_COL_WHITE);
    for (unsigned j=1;j<=4;++j) {
        const bool selected=j==f.output;
        const int row=33+(j-1)*16;
        char value[32];
        if (j==4 && f.z.zero()) strcpy(value,UI_TR("undefined","未定义"));else f.single(j,value);
        UI_Chrome::rowFocus(d,82,row,168,15,selected,UI_COL_CARD);
        label(86,row+3,31,parts[j],UI_COL_SECONDARY);
        if(j!=4||!f.z.zero()) {
            // Keep exponent intact; a displayed approximation has the
            // same numeric meaning and Copy/Insert retains full precision.
            int digits=13;
            const double raw=j==1?f.z.x:j==2?f.z.y:j==3?radius:f.z.phase(f.degrees);
            while(strlen(value)>21&&digits>4)calc_decimal::format(value,raw,digits--);
        }
        label(119,row+3,129,value,UI_COL_INK);
    }
    if(f.why==plane::Why::NoArg||(f.output==4&&f.z.zero()))hint(UI_TR("Zero has no argument","零没有辐角"),true);
    softbar(UI_TR("Phasor","相量"),UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
void Paint::complexPhasor(const ComplexPage &f) const {
    // Equal-scale Cartesian axes; normalize only for display and show the
    // scale explicitly. Readouts and transfer stay based on computed z.
    const int cx=61,cy=55,r=35;
    const double maxv=fmax(fabs(f.z.x),fabs(f.z.y));
    const double ux=maxv>0?f.z.x/maxv:0,uy=maxv>0?f.z.y/maxv:0;
    const int x=cx+int(lround(r*ux)),y=cy-int(lround(r*uy));
    d->draw_hline(16,112,cy,UI_COL_RULE);d->draw_vline(cx,14,98,UI_COL_RULE);
    label(102,cy+5,19,"Re",UI_COL_HELP);label(5,16,20,"Im",UI_COL_HELP);
    d->draw_line(cx,cy,x,y,UI_COL_INK);
    const double len=hypot(double(x-cx),double(y-cy));
    if(len>=1) {
        const double vx=(x-cx)/len,vy=(y-cy)/len;
        d->draw_line(x,y,int(lround(x-5*vx+3*vy)),int(lround(y-5*vy-3*vx)),UI_COL_INK);
        d->draw_line(x,y,int(lround(x-5*vx-3*vy)),int(lround(y-5*vy+3*vx)),UI_COL_INK);
    } else d->draw_rect(cx-1,cy-1,3,3,UI_COL_INK,UI_COL_INK);
    const char *const labels[]={UI_TR("All z","复数"),"Re","Im","|z|","arg"};
    double values[]={0,f.z.x,f.z.y,hypot(f.z.x,f.z.y),f.z.phase(f.degrees)};
    for(unsigned i=0;i<5;++i){
        const int yy=17+15*i;
        if(i==f.output)UI_Chrome::rowFocus(d,123,yy-1,129,14,true);
        label(129,yy+2,38,labels[i],UI_COL_HELP);
        if(!i)label(172,yy+2,77,"z");
        else {
            char val[32];
            if(i==4&&f.z.zero())strcpy(val,"--");
            else calc_decimal::format(val,values[i],8);
            label(166,yy+2,83,val,UI_COL_INK);
        }
    }
    char scale[32],msg[64];calc_decimal::format(scale,maxv,7);
    snprintf(msg,sizeof(msg),UI_TR("Scale: %s per 35px; equal axes","每35像素 %s；等比"),scale);
    hint(msg);
    softbar(UI_TR("Values","数值"),UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
void Paint::slotChoices(const CalcGrid &g,const workbook::Picker &p) const {
    using R=UI_Chrome::FullRows;
    for(unsigned i=0;i<9;++i){
        const int x=5+84*(i%3),y=R::at(1+i/3);
        UI_Chrome::rowFocus(d,x,y,78,15,i==g.slot);UI_Chrome::index(d,x+3,y+2,'1'+i);
        const auto q=shape(g,i);char text[20];
        const char role=p.choice(g.matrix).two()&&i==p.other?(p.second?'A':'B'):' ';
        if(q.empty())snprintf(text,sizeof(text),"%c%u -- %c",g.matrix?'M':'L',i+1,role);
        else if(q.usable(g.matrix)&&g.matrix)snprintf(text,sizeof(text),"%c%u %ux%u %c",'M',i+1,q.rows,q.columns,role);
        else if(q.usable(g.matrix))snprintf(text,sizeof(text),"L%u %u %c",i+1,q.rows,role);
        else snprintf(text,sizeof(text),"%c%u ? %c",g.matrix?'M':'L',i+1,role);
        label(x+17,y+4,59,text,UI_COL_INK);
    }
}
void Paint::resultSlots(bool matrix)const{
    const int y=UI_Chrome::FullRows::at(0);
    label(7,y+4,36,matrix?UI_TR("To M","存M"):UI_TR("To L","存L"),UI_COL_SECONDARY);
    for(unsigned i=0;i<9;++i)UI_Chrome::index(d,40+i*23,y+2,'1'+i);
}
const char *Paint::slotName(bool grid,unsigned item,char (&buf)[48])const{
    static const char *const matZh[]={"行列式","逆矩阵","行最简形","转置","秩","迹","特征值","特征向量","LU 分解","QR 分解","相乘","相加","相减","SVD 分解","线性方程","快捷建阵","条件数","伪逆矩阵","矩阵幂","解 AX=B"};
    static const char *const vecZh[]={"点积","叉积","长度","相加","相减","求和","取绝对值","均值","标准差","中位数","排序","方差"};
    static_assert(countOf(matZh)==countOf(workbook::matrices)&&countOf(vecZh)==countOf(workbook::vectors));
    if(!ui_language_zh)return grid?workbook::matrices[item].name:workbook::vectors[item].name;
    snprintf(buf,sizeof(buf),UI_UTF8_MARK "%s",grid?matZh[item]:vecZh[item]);return buf;
}
void Paint::slotHeader(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,bool sh) const {
    using View=workbook::View;
    const char *identity=g.matrix?UI_TR("Matrix","矩阵"):UI_TR("List","列表");
    char titleText[64];const char *context;
    int maxR=headerStatus(hm,dv,sh);
    if(p.view==View::Menu){
        context=UI_TR("Tools","工具");
        maxR=UI_Chrome::pagePill(d,p.page(g.matrix)+1,(p.count(g.matrix)+9)/10,maxR);
    }else if(p.view==View::Result){
        if(p.savable&&g.matrix){
            snprintf(titleText,sizeof(titleText),UI_TR("Result %ux%u%s","结果 %ux%u%s"),unsigned(g.rows),unsigned(g.cols),p.approximate?" ~":"");
            if(p.savedResult()){unsigned len=strlen(titleText);snprintf(titleText+len,sizeof(titleText)-len," M%u",p.savedResult());}
            context=titleText;
        }else context=UI_TR("Result","结果");
    }else if(p.view==View::Destination||p.view==View::Saving)context=UI_TR("Save result","保存结果");
    else if(p.view==View::BuildMenu||p.view==View::BuildForm)context=UI_TR("Build","建矩阵");
    else{
        char name[48];const auto &item=p.choice(g.matrix);
        snprintf(titleText,sizeof(titleText),"%s %s",slotName(g.matrix,p.item,name),item.rule==workbook::Rule::Power?(p.pane?"n":"A"):(p.second?"B":"A"));
        context=titleText;
    }
    UI_Chrome::titleStatus(d,identity,context,maxR);
}
void Paint::slotTools(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,
               bool sh,const char *toast,const char *result,int rr,int cc,int scroll) const {
    using View=workbook::View;
    d->resetClip();d->beginFrame();
    slotHeader(g,p,hm,dv,sh);
    bg(0,14,256,98,UI_COL_WHITE);
    using R=UI_Chrome::FullRows;
    constexpr int menuY=UI_Chrome::MenuRows::top,menuPitch=UI_Chrome::MenuRows::pitch,menuH=16;
    if(p.view==View::Menu){
        const unsigned page=p.page(g.matrix),first=page*10U;
        const unsigned shown=p.count(g.matrix)>first?(p.count(g.matrix)-first<10U?p.count(g.matrix)-first:10U):0U;
        for(unsigned i=0;i<shown;++i){
            const unsigned item=p.option(g.matrix,first+i);
            const int x=(i&1U)?datum::MenuMetrics::col2RightX:datum::MenuMetrics::col2LeftX;
            const int y=datum::MenuMetrics::rowAt(int(i/2U));
            char labelText[48];
            datum::StandardMenu::drawRow(d,x,y,datum::MenuMetrics::col2W,item==p.item,
                                         datum::MenuMetrics::digitFor(i),slotName(g.matrix,item,labelText));
        }
        const unsigned usedRows=shown?(shown+1U)/2U:0U;
        if(usedRows){
            const int y1=datum::MenuMetrics::rowAt(int(usedRows))-3;
            d->draw_vline(datum::MenuMetrics::col2DivX,datum::MenuMetrics::top+2,y1>datum::MenuMetrics::top+2?y1:datum::MenuMetrics::top+2,UI_COL_GROUP);
        }
        const auto &choice=p.choice(g.matrix);char description[78]{},expr[32]{};
        if(choice.rule==workbook::Rule::Generate)strcpy(description,UI_TR("Identity / zero / diagonal","单位、零、对角矩阵"));
        else if(slotPreview(g,p,expr))strcpy(description,expr);
        if(g.matrix&&p.item==16)snprintf(description,sizeof(description),UI_TR("%s  2-norm","%s  二范数"),expr);
        if(g.matrix&&p.item==17)snprintf(description,sizeof(description),UI_TR("%s  numerical","%s  数值近似"),expr);
        UI_Chrome::descriptionBand(d,toast?toast:description,nullptr,toast!=nullptr);
        softbar(UI_TR("Prev","上页"),UI_TR("Next","下页"),"",g.matrix?UI_TR("To PY","送PY"):"",UI_TR("Open","打开"),UI_TR("Back","返回"));
    }else if(p.view==View::BuildMenu){
        static constexpr const char *const namesEn[]={"Identity I","Zero matrix","Diagonal dI"};
        static constexpr const char *const namesZh[]={"\x1f" "单位矩阵","\x1f" "零矩阵","\x1f" "对角矩阵"};
        const auto *names=ui_language_zh?namesZh:namesEn;
        static constexpr const char *const descsEn[]={
            "Square identity matrix (1 on diagonal)",
            "Square matrix filled with zeros",
            "Square matrix with constant diagonal d"};
        static constexpr const char *const descsZh[]={
            "\x1f" "主对角线为 1 的单位方阵",
            "\x1f" "全部元素为 0 的零方阵",
            "\x1f" "主对角线为指定常数 d 的对角方阵"};
        const auto *descs=ui_language_zh?descsZh:descsEn;
        const unsigned sel=p.pane%3U;
        for(unsigned i=0;i<3;++i){
            const int x=(i&1U)?datum::MenuMetrics::col2RightX:datum::MenuMetrics::col2LeftX;
            const int y=datum::MenuMetrics::rowAt(int(i/2U));
            datum::StandardMenu::drawRow(d,x,y,datum::MenuMetrics::col2W,i==sel,char('1'+i),names[i]);
        }
        d->draw_vline(datum::MenuMetrics::col2DivX,datum::MenuMetrics::top+2,datum::MenuMetrics::rowAt(2)-3,UI_COL_GROUP);
        UI_Chrome::descriptionBand(d,descs[sel]);
        softbar("","","","",UI_TR("Open","打开"),UI_TR("Back","返回"));
    }else if(p.view==View::BuildForm){
        char size[24];snprintf(size,sizeof(size),"%u x %u",p.pane,p.pane);
        const char *kind=p.other==0?UI_TR("Identity I","单位矩阵"):p.other==1?UI_TR("Zero matrix","零矩阵"):UI_TR("Diagonal dI","对角矩阵");
        label(8,R::glyph(0),240,kind,UI_COL_INK,12);
        UI_Chrome::rowFocus(d,5,R::at(1),246,15,p.other!=2);
        label(12,R::glyph(1),94,UI_TR("Size","阶数"),UI_COL_INK,12);label(123,R::glyph(1),126,size,UI_COL_INK,12);
        if(p.other==2){UI_Chrome::rowFocus(d,5,R::at(2),246,15,true);label(12,R::glyph(2),92,UI_TR("Diagonal","对角值"),UI_COL_INK,12);label(112,R::glyph(2),138,result,UI_COL_INK,12);}
        else for(unsigned n=1;n<=5;++n){const int x=7+(n-1)*48,y=R::at(2);UI_Chrome::rowFocus(d,x,y,46,15,n==p.pane);UI_Chrome::index(d,x+17,y+2,'0'+n);}
        if(toast)hint(toast,true);
        softbar("<",">",p.other==2?UI_TR("Clear","清空"):"","",UI_TR("Build","生成"),UI_TR("Back","返回"));
    }else if(p.view==View::Result){
        if(p.savable)resultSlots(g.matrix);
        if(p.savable&&g.matrix){
            if(p.resultDetail()==2){
                char coord[24];snprintf(coord,sizeof(coord),"R%d C%d",rr+1,cc+1);label(8,R::glyph(2),237,coord,UI_COL_SECONDARY,12);
                center(7,R::glyph(3),242,g.cells[rr*5+cc],UI_COL_INK,12);
            }else{
                const int cw=246/g.cols;
                const unsigned base=toast&&g.rows==5&&rr==4?1:0,limit=toast?4:5;
                for(unsigned i=base;i<g.rows&&i-base<limit;++i)for(unsigned j=0;j<g.cols;++j){
                    const int x=5+j*cw,y=R::at(i-base+1);
                    UI_Chrome::rowFocus(d,x,y,cw-2,15,int(i)==rr&&int(j)==cc);
                    char shortValue[42];label(x+3,y+4,cw-6,numberViewport(g.cells[i*5+j],cw-6,shortValue),UI_COL_INK);
                }
            }
            if(toast)hint(toast,true);
        }else if(p.resultDetail()==1&&!p.savable){
            label(7,49,242,result,UI_COL_INK,12);
            hint(toast?toast:UI_TR("No result stored","未保存结果"),true);
        }else{
            const unsigned n=strlen(result);
            if(n<=25&&!p.savable)center(7,R::glyph(2),242,result,UI_COL_INK,16);
            else for(unsigned i=0;i<5&&unsigned(scroll)+40*i<n;++i){
                char line[41];const unsigned q=unsigned(scroll)+40*i;
                const unsigned k=n-q<40?n-q:40;memcpy(line,result+q,k);line[k]=0;
                label(7,R::glyph(i+(p.savable?1:0),8),242,line,UI_COL_INK);
            }
            if(toast)hint(toast,true);
        }
        const bool good=p.resultDetail()!=1||p.savable;
        softbar(good?UI_TR("Copy","复制"):"",p.savable&&g.matrix?UI_TR("Cell","单元"):"",good?UI_TR("Insert","插入"):"",
            g.matrix&&p.savedResult()?UI_TR("Chain","续算"):UI_TR("Inputs","操作数"),p.savable?UI_TR("Save","保存"):"",UI_TR("Back","返回"));
    }else if(p.view==View::Saving){
        // Saving cannot accept a digit or navigate to another slot. Do not
        // leave nine actionable-looking badges on an uninterruptible write.
        char target[32];snprintf(target,sizeof(target),UI_TR("Saving %c%u","正在保存 %c%u"),g.matrix?'M':'L',unsigned(g.slot+1));
        center(7,R::glyph(1),242,target,UI_COL_INK,12);
        if(toast)hint(toast,true);
        softbar("","","","","","");
    }else if(p.view==View::Destination){
        for(unsigned i=0;i<9;++i){
            const int x=5+(i%3)*84,y=R::at(i/3);
            UI_Chrome::rowFocus(d,x,y,78,15,i==g.slot);UI_Chrome::index(d,x+3,y+2,char('1'+i));
            char text[20];const auto q=shape(g,i);
            if(q.empty())snprintf(text,sizeof(text),"%c%u --",g.matrix?'M':'L',i+1);
            else if(q.usable(g.matrix))snprintf(text,sizeof(text),"%c%u %ux%u",g.matrix?'M':'L',i+1,q.rows,q.columns);
            else snprintf(text,sizeof(text),"%c%u ?",g.matrix?'M':'L',i+1);
            center(x+17,y+4,59,text,UI_COL_INK);
        }
        hint(toast?toast:(g.sizes[g.slot]?UI_TR("Replace existing value?","替换已有值？"):UI_TR("Store in empty slot","存入空槽")),toast!=nullptr);
        softbar("","","","",UI_TR("Save","保存"),UI_TR("Cancel","取消"));
    }else{
        const auto &item=p.choice(g.matrix);char expr[32]{};
        const bool power=item.rule==workbook::Rule::Power;
        if(p.emit(g.matrix,g.slot,expr))center(5,R::glyph(0),246,expr,UI_COL_INK,12);
        if(power&&p.pane){
            const auto a=shape(g,g.slot);char slot[24],exp[16];
            snprintf(slot,sizeof(slot),"M%u  %ux%u",unsigned(g.slot)+1,a.rows,a.columns);
            snprintf(exp,sizeof(exp),"n = %d",int(p.other)-99);
            center(7,R::glyph(2),242,slot,UI_COL_SECONDARY,12);
            UI_Chrome::rowFocus(d,5,R::at(3),246,15,true);center(7,R::glyph(3),242,exp,UI_COL_INK,12);
        }else if(p.view!=View::Pending)slotChoices(g,p);
        if(item.two()){
            char operands[36];snprintf(operands,sizeof(operands),"A:%c%u  B:%c%u",g.matrix?'M':'L',p.a(g.slot)+1,g.matrix?'M':'L',p.b(g.slot)+1);
            label(8,R::glyph(4),238,operands,UI_COL_SECONDARY,12);
        }
        const char *issue=slotIssue(g,p);
        if(p.view==View::Pending)hint(UI_TR("Calculating; ON cancels","正在计算，ON 取消"));
        else if(toast||issue)hint(toast?toast:issue,true);
        else if(g.matrix&&p.item==7)hint(UI_TR("An eigenvector basis may be absent","可能无完整特征向量基"));
        else if(g.matrix&&p.item==8)hint(UI_TR("Singular: may have a zero pivot","奇异时可能有零主元"));
        else if(g.matrix&&p.item==9)hint(UI_TR("Rank deficient: Q may have zero cols","秩不足：Q 可能有零列"));
        else if(g.matrix&&p.item==13)hint(UI_TR("Thin SVD: U, s, V","经济型SVD：U,s,V"));
        else if(power)hint(UI_TR("Integer exponent -99..99","整数指数 -99..99"));
        else if(item.rule==workbook::Rule::Solve)hint(UI_TR("Check A*X=B; use exact values","核验A*X=B；建议精确值"));
        else if(g.matrix&&p.item==17)hint(UI_TR("Approx. Eval then insert result","数值近似；求值后插入结果"));
        const bool linear=item.rule==workbook::Rule::Augmented;
        if(p.view==View::Pending)softbar("","","","","","");else softbar(power?UI_TR("A/n","A/n"):item.two()?"A / B":"",UI_TR("Ops","运算"),UI_TR("Edit","编辑"),(linear||(g.matrix&&p.item==17))?"":UI_TR("Insert","插入"),linear?UI_TR("Solve","求解"):UI_TR("Eval","求值"),UI_TR("Back","返回"));
    }
    d->resetClip();d->endFrame();
}

void Paint::solverHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const {
    char solverCaption[64];
    if (s.page==Solver) title(UI_TR("Solver","求解"),hm,dv,sh,solverContext(s.sheet,solverCaption));
    else title(UI_TR("Complex","复数"),hm,dv,sh,uiAngleLabel(s.sheet.degrees));
}
void Paint::renderSolver(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
    d->resetClip(); d->beginFrame();
    solverHeader(s,hm,dv,sh);
    bg(0,14,256,98,UI_COL_WHITE);
    if (s.page==Solver) solver(s.sheet,sh);
    else if (s.phasor) complexPhasor(s.sheet.cpx);
    else complexValue(s.sheet.cpx);
    finishFrame(s,s.error,toast);
}

} // namespace study
