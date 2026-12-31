#define HP39_WB_PROBSYS 1
#include "DeskPaint.h"
#include "EngineeringPaint.h"
#include "AnalysisPaint.h"
#include "../sheet/SheetHost.h"

namespace study {

void Paint::engineeringFieldTransfers(const Desk &s,bool sh) const {
    if(!sh)return;
    const auto &e=s.sheet.engineering;
    if((s.page==EngineeringForm&&!e.formMenu&&!e.formResult)||(s.page==Analog&&!e.rc.results)||s.page==Control)
        softbar("","",UI_TR("Paste","粘贴"),UI_TR("Last","上次"),UI_TR("Copy","复制"),UI_TR("Back","返回"));
}
// Same settled submenu only. Caller owns dirty-mask/state/clock guards;
// each affected row is its own submission, not a wide bounding box.
bool Paint::moveStudioMenu(const Desk &s,int previous) const {
    if(previous<0)return false;
    if(s.page==Engineering&&previous<11) {
        if(eng::State::electronic(previous)!=eng::State::electronic(s.sheet.engineering.menu))return false;
        if(previous!=s.sheet.engineering.menu)engpaint::hub(*this,s.sheet.engineering,previous);
        return true;
    }
    if(s.page==Systems&&s.sheet.engineering.system&&
        s.sheet.engineering.system->view==analysis::Menu&&unsigned(previous)<analysis::menuCount) {
        if(previous!=s.sheet.engineering.system->menu)
            analysispaint::menu(*this,*s.sheet.engineering.system,previous);
        return true;
    }
    return false;
}
bool Paint::moveSystemCursor(const Desk &s,unsigned prior) const {
    if(s.page==EngineeringForm)return engpaint::moveRlcCursor(*this,s.sheet.engineering,prior);
    return s.page==Systems && s.sheet.engineering.system &&
        analysispaint::moveCursor(*this,*s.sheet.engineering.system,prior,s.sheet.engineering.returnSource);
}

const char *Paint::probName(const chance::Fields &f) {
    static const char *const zh[]={"正态",UI_UTF8_MARK "t 分布","卡方",UI_UTF8_MARK "F 分布","二项","泊松","均匀","指数","几何"};
    return ui_language_zh ? zh[unsigned(f.law)] : f.name();
}
const char *Paint::probField(const chance::Fields &f,unsigned i) {
    if (!ui_language_zh) return f.label(i);
    using chance::Law;
    using chance::Query;
    if (i<f.count()) {
        switch (f.law) {
        case Law::Normal:return i?"标准差":"均值";
        case Law::Student:case Law::Chi2:return "自由度";
        case Law::Fisher:return i?"分母自由度":"分子自由度";
        case Law::Binomial:return i?"成功概率 p":"试验次数 n";
        case Law::Poisson:return "区间平均次数";case Law::Exponential:return "发生率 1/时间";
        case Law::Uniform:return i?"上限 b":"下限 a";
        case Law::Geometric:return "成功概率 p";
        }
    }
    if (f.query==Query::Inverse) return "目标概率 p";
    if (f.query==Query::Range) return i==f.count()?"下限":"上限";
    return f.mass()?"计数 k":"数值 x";
}
const char *Paint::probTask(const chance::Fields &f) {
    if (f.query==chance::Query::Inverse) return UI_TR("Quantile","分位数");
    if (f.query==chance::Query::Density)
        return f.mass()?"P(X=k)":"f(x)";
    if(f.query==chance::Query::Left)return UI_TR("P(X<=x)","P(X≤x)");
    if(f.query==chance::Query::Right)return UI_TR("P(X>=x)","P(X≥x)");
    // The event endpoints are named Lower/Upper in the input form; the
    // full P(a<=X<=b) expression is shown in the result before the graph.
    return UI_TR("P[a,b]","P(a≤X≤b)");
}
void Paint::chanceForm(const chance::Fields &f,bool sh,bool tabFocus,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    // Six-row form: parameter names and editable values share a baseline;
    // every active field gets the full width, no decorative oversized pads.
    for(unsigned i=0;i<f.fields();++i){
        if(!bands.start(FormDamage::band(i)))continue;
        const int y=UI_Chrome::FullRows::at(i);
        const char *field=probField(f,i),*v=f.read(i);
        const int face=UIFontIsLabel(field)?12:8;
        UI_Chrome::rowFocus(d,5,y,246,16,i==f.focus&&!tabFocus);
        d->draw_text_clipped(10,UI_Chrome::baseline(y,16,face),111,face,UI_COL_SECONDARY,-1,field);
        d->draw_text_clipped(127,UI_Chrome::baseline(y,16,12),121,12,UI_COL_INK,-1,*v?v:"_");
        bands.end();
    }
    if(!bands.partial()) {
    const char *const issues[]={"",UI_TR("Check the input range","检查输入范围"),UI_TR("Std dev: 0.0001 to 1000000","标准差：0.0001 至 1000000"),
        UI_TR("Degrees of freedom: integer 1..1000","自由度：1 至 1000 的整数"),UI_TR("Trials: integer 1..2000","试验次数：整数 1 至 2000"),
        UI_TR("Mean count: 0 to 1000","平均次数：0 至 1000"),UI_TR("Success p must be in [0,1]","成功概率 p 须在 [0,1]"),UI_TR("Integer k: -10000 to 10000","k 须为 -10000 至 10000 的整数"),
        UI_TR("Lower cannot exceed upper","下限不得大于上限"),UI_TR("Target p: 1e-9 to 0.999999999","p：1e-9 至 0.999999999"),
        UI_TR("No convergence. Check parameters.","未收敛，请检查参数"),UI_TR("Beyond numeric precision","超过数值精度"),
        UI_TR("Infinite density at zero","零点密度为无穷大"),UI_TR("Stopped. Inputs kept.","已停止，保留输入"),UI_TR("Complete the highlighted field","请填完高亮项")};
    if(f.why!=chance::Status::OK){
        const char *problem=issues[unsigned(f.why)];
        if(f.law==chance::Law::Uniform&&f.why==chance::Status::Order)problem=UI_TR("Require a < b; lo <= hi","要求 a < b；区间下限不大于上限");
        if(f.law==chance::Law::Geometric&&f.why==chance::Status::Success)problem=UI_TR("p: 0.000001 to 1","p：0.000001 至 1");
        if(f.law==chance::Law::Exponential&&f.why==chance::Status::Domain)problem=UI_TR("Rate 1e-6..1e6; |x| <= 1e12","发生率 1e-6 至 1e6；|x|≤1e12");
        hint(problem,true);
    } else {
        char activeBuf[48];
        static const char *const enLaw[]={"Normal","t","Chi2","F","Binom","Poisson","Uniform","Exp","Geom"};
        const char *lawName=ui_language_zh?probName(f):enLaw[unsigned(f.law)];
        const char *task=probTask(f);
        if(lawName[0]=='\x1f')++lawName;
        if(task[0]=='\x1f')++task;
        snprintf(activeBuf,sizeof(activeBuf),"%s%s  %s",ui_language_zh?UI_UTF8_MARK:"",lawName,task);
        // Label the active probability expression directly after its
        // input fields, rather than repeating a tab or action in a tray.
        const int y=UI_Chrome::FullRows::at(f.fields()<6?f.fields():5);
        d->draw_text_clipped(10,UI_Chrome::baseline(y,16,ui_language_zh?12:8),236,ui_language_zh?12:8,UI_COL_TEXT,-1,activeBuf);
    }
    }
    if(bands.start(FormDamage::Soft)){
        // VIEWS/root tab focus consumes all body actions. Don't leave a
        // second row rail or promise a Run key that cannot execute.
        if(tabFocus)softbar("","","","","",UI_TR("Back","返回"));
        else softbar(sh?"<Law":UI_TR("Law","分布"),UI_TR("Query","计算项"),sh?UI_TR("Paste","粘贴"):UI_TR("Clear","清空"),sh?UI_TR("Last","上次"):UI_TR("Infer","检验"),UI_TR("Run","运行"),UI_TR("Back","返回"),sh);
        bands.end();
    }
}
void Paint::chart(const chance::Chart &a,bool alert) const {
    constexpr int left=14,w=chance::Chart::span;const int base=alert?84:97;
    d->draw_hline(left,left+w-1,base,119);
    int prior=-1;
    for (int i=0;i<a.count;++i) {
        const int x=left+i*w/a.count;
        const int width=left+(i+1)*w/a.count-x;
        const int height=(int(a.cols[i]&63)*(base-50)+17)/34;
        const bool shade=a.cols[i]&chance::Chart::fill;
        const int top=base-height;
        if (a.bars) {
            const int gap=width>=5?2:width>=3?1:0;
            if (height>0) {
                bg(x+gap/2,top,width-gap,height,shade?UI_COL_SECONDARY:UI_COL_RULE);
                d->draw_hline(x+gap/2,x+gap/2+width-gap-1,top,shade?UI_COL_INK:136);
            }
        } else {
            if (height) bg(x,top,width,height,shade?119:UI_COL_CARD);
            if (prior>=0 && prior!=top)
                d->draw_vline(x,prior<top?prior:top,prior>top?prior:top,UI_COL_SECONDARY);
            d->draw_hline(x,x+width-1,top,UI_COL_SECONDARY);
            prior=top;
        }
    }
    // Keep tick marks below the density. Never draw a zero between
    // discrete bars; the centre is zero only on a symmetric real axis.
    d->draw_vline(left,base,base+2,UI_COL_MUTED);
    d->draw_vline(left+w-1,base,base+2,UI_COL_MUTED);
    if (!a.bars && a.lo==-a.hi) {
        d->draw_vline(left+w/2,base,base+2,UI_COL_MUTED);
        center(124,base+4,8,"0",UI_COL_MUTED);
    }
    for (int m:a.marks) if (m>=0) {
        d->draw_vline(left+m,48,base,UI_COL_INK);
        d->draw_hline(left+m-2,left+m+2,48,UI_COL_INK);
        d->draw_hline(left+m-1,left+m+1,base+1,UI_COL_INK);
    }
    char a0[32],a1[32];
    calc_decimal::format(a0,a.lo,5);calc_decimal::format(a1,a.hi,5);
    if (!strcmp(a0,a1)) {
        calc_decimal::format(a0,a.lo,12);calc_decimal::format(a1,a.hi,12);
    }
    label(8,base+4,116,a0,UI_COL_SECONDARY);
    label(248-int(strlen(a1))*6,base+4,116,a1,UI_COL_SECONDARY);
    if (a.clipLeft) label(3,63,10,"<",UI_COL_INK);
    if (a.clipRight) label(246,63,10,">",UI_COL_INK);
}
void Paint::chanceAnswer(const chance::Fields &f,const chance::Chart &a) const {
    using chance::Query;
    bool tail=f.query==Query::Left || f.query==Query::Right;
    char v[32],line[64];
    calc_decimal::format(v,a.value,10);
    const char *caption=tail ? (f.query==Query::Left?"P(X <= %s)":"P(X >= %s)") :
         f.query==Query::Range?"P(%s<=X<=%s)" :
         f.query==Query::Inverse?"Q(%s)":f.mass()?"P(X = %s)":"f(%s)";
    snprintf(line,sizeof(line),caption,f.query==Query::Inverse?f.p:f.x,f.y);
    const bool shortCaption=d->measure_text_px(line,8)<=246;
    if(!shortCaption) {
        const char *symbolic=tail?(f.query==Query::Left?"P(X<=x)":"P(X>=x)"):
            f.query==Query::Range?"P(lo<=X<=hi)":f.query==Query::Inverse?"Q(p)":f.mass()?"P(X=k)":"f(x)";
        strcpy(line,symbolic);
    }
    center(5,17,246,line,UI_COL_HELP);
    center(5,29,246,v,UI_COL_INK,16);
    if (f.details) {
        d->draw_hline(7,248,48,UI_COL_BORDER);
        for (unsigned i=0;i<f.fields();++i) {
            const int pos=48+16*int(i);
            const char *field=probField(f,i);const int face=UIFontIsLabel(field)?12:8;
            d->draw_text_clipped(10,UI_Chrome::baseline(pos,16,face),111,face,UI_COL_SECONDARY,-1,field);
            d->draw_text_clipped(127,UI_Chrome::baseline(pos,16,12),121,12,UI_COL_INK,-1,f.read(i));
        }
    } else {
        const bool roundedOne=tail&&!strcmp(v,"1")&&!a.exactOne;
        const bool warn=a.clipLeft||a.clipRight||roundedOne||!shortCaption;
        chart(a,warn);
        if(a.clipLeft||a.clipRight)hint(UI_TR("Outside view; result includes tails","图形出界，结果包含尾部"));
        else if(roundedOne)hint(UI_TR("Rounds to 1 at this precision","此精度下舍入为 1"));
        else if(!shortCaption)hint(UI_TR("See Data for numeric inputs","数据页显示完整数值"));
    }
    softbar(UI_TR("Edit","编辑"),tail?UI_TR("Tail","尾部"):UI_TR("Query","计算项"),f.details?UI_TR("Graph","图形"):UI_TR("Data","数据"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
}
struct ProbMenuCtx { unsigned menu; };
static const char *probMenuLabel(void *vp,unsigned i,char *,size_t){
    const unsigned m=static_cast<const ProbMenuCtx*>(vp)->menu;
    static constexpr const char *const laws[]={
        "Normal\0\x1f" "正态","Student t\0\x1f" "t 分布","Chi-square\0\x1f" "卡方",
        "F ratio\0\x1f" "F 分布","Binomial\0\x1f" "二项","Poisson\0\x1f" "泊松",
        "Uniform\0\x1f" "均匀","Exponential\0\x1f" "指数","Geometric\0\x1f" "几何"};
    static constexpr const char *const tasks[]={
        "Left tail\0\x1f" "左尾","Right tail\0\x1f" "右尾","Interval\0\x1f" "区间",
        "Quantile\0\x1f" "分位数","Density/mass\0\x1f" "密度/概率"};
    static constexpr const char *const tests[]={
        "1-sample t\0\x1f" "单样本 t","Welch t\0\x1f" "Welch 双样本 t","Paired t\0\x1f" "配对 t",
        "Chi2 var\0\x1f" "卡方方差","ANOVA\0\x1f" "单因素方差"};
    return ui_tr_pick(m==1?laws[i]:m==2?tasks[i]:tests[i]);
}
static const char *probMenuDesc(void *vp,unsigned i,char *,size_t){
    const unsigned m=static_cast<const ProbMenuCtx*>(vp)->menu;
    static constexpr const char *const lawHelp[]={
        "Mean and standard deviation\0\x1f" "均值与标准差","Continuous, degrees of freedom\0\x1f" "连续，自由度",
        "Nonnegative, degrees of freedom\0\x1f" "非负，自由度","Ratio of sample variances\0\x1f" "样本方差比",
        "Successes in fixed trials\0\x1f" "固定试验次数的成功数","Count in fixed interval\0\x1f" "固定区间内的事件数",
        "Constant density on [a,b]\0\x1f" "区间内密度恒定","Waiting time, rate > 0\0\x1f" "等待时间，发生率为正",
        "Trials until first success (1+)\0\x1f" "首次成功的试验次数（从1起）"};
    static constexpr const char *const taskHelp[]={
        "P(X <= x)\0P(X <= x)","P(X >= x)\0P(X >= x)","P(lo <= X <= hi)\0P(lo <= X <= hi)",
        "Inverse cumulative probability\0\x1f" "累计概率的反函数","Probability mass or density height\0\x1f" "点概率或密度高度"};
    static constexpr const char *const testHelp[]={
        "Compare mean with null value\0\x1f" "样本均值与假设值","Independent means; unequal SD\0\x1f" "独立样本；不要求等方差",
        "Matched rows; col1 - col2\0\x1f" "配对行，第一列减第二列","Normal sample variance test\0\x1f" "正态样本方差检验",
        "Independent groups; F right-tail\0\x1f" "独立多组，F检验右尾"};
    return ui_tr_pick(m==1?lawHelp[i]:m==2?taskHelp[i]:testHelp[i]);
}
void Paint::probabilityMenu(const Desk &s) const {
    ProbMenuCtx ctx{s.stats.menu};
    datum::MenuSource src{};
    src.count=s.stats.menu==1?9:5;
    src.layout=datum::MenuLayout::TwoCol;
    src.numbered=true;
    src.allowTopTabFocus=(s.stats.menu==3);
    src.ctx=&ctx;
    src.labelFn=probMenuLabel;
    src.descFn=probMenuDesc;
    datum::StandardMenu::draw(d,src,s.chanceChoice,-1,s.stats.menu==3&&s.tabs.focused);
    softbar("","","","",s.tabs.focused?"":UI_TR("Open","打开"),UI_TR("Back","返回"));
}
// Input form and title must use the same visible range. Six real rows
// (five with an error ribbon) do not contain all eight Welch fields.
unsigned Paint::inferenceRows(const chance::MeanInference &m) {
    // A linked Welch form has actual source provenance to show. It uses
    // five rows plus the source/missing ribbon; manual forms keep six.
    return FormDamage::inferenceRows(m);
}
unsigned Paint::inferenceFirst(const chance::MeanInference &m,unsigned rows) {
    return FormDamage::inferenceFirst(m,rows);
}
void Paint::inferenceSource(const chance::MeanInference &m,char (&note)[48]){
    char cols[6]{};unsigned n=0;
    if(m.kind==chance::MeanInference::Anova){
        for(unsigned c=0;c<4;++c)if(m.sourceMask&(1u<<c))cols[n++]='A'+c;
    }else if(m.sourceFirst<4){
        cols[n++]='A'+m.sourceFirst;
        if(m.sourceSecond<4){cols[n++]=m.kind==chance::MeanInference::Paired?'-':',';cols[n++]='A'+m.sourceSecond;}
    }
    snprintf(note,sizeof(note),UI_TR("Data %s; missing %u","数据%s，缺失%u"),cols,unsigned(m.missing));
}
void Paint::inference(const chance::MeanInference &m,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    using M=chance::MeanInference;
    if(m.picking){
        for(unsigned i=0;i<4;++i) {
            const int x=5,y=UI_Chrome::FullRows::at(i);char id[2]={char('A'+i),0};
            UI_Chrome::gridTile(d,x,y,246,16,i==m.focus,'1'+i,id);
            char count[12];
            if(m.availableKnown)snprintf(count,sizeof(count),"n=%u",unsigned(m.available[i]));else strcpy(count,"n=?");
            aligned(x+54,y,64,16,count,UI_COL_MUTED);
            if(m.pickMask&(1u<<i))aligned(x+137,y,100,16,m.kind==M::Anova?UI_TR("Selected","已选"):
                   i==m.pickFirst?UI_TR("1st","第1"):UI_TR("2nd","第2"));
            else if(m.availableKnown&&m.available[i]<2)aligned(x+137,y,100,16,m.available[i]?UI_TR("Need two","至少两个"):UI_TR("Empty","空列"),UI_COL_MUTED);
        }
        const char *err=m.why==chance::Status::Df?UI_TR("Need at least 2 observations per group","每组至少两个有效观测"):
            m.why==chance::Status::Spread?UI_TR("Need nonzero sample variance","需要非零样本方差"):
            m.why==chance::Status::Interrupted?UI_TR("Stopped; original data kept","已停止，原数据保留"):
            m.why==chance::Status::Precision?UI_TR("Data outside numeric precision","数据超出数值精度"):UI_TR("Check selected columns and inputs","检查选列及输入");
        char pair[56];const char *message=m.sourceState==3?UI_TR("Read failed; data locked","读取失败，数据锁定"):
            m.sourceState==2?UI_TR("Finish Data cell edit first","请先完成数据格编辑"):
            m.sourceState==1?UI_TR("Data unavailable; F5 retry","数据不可用；F5重试"):
            m.why!=chance::Status::OK?err:m.kind==M::Paired?UI_TR("Matched rows; first minus second","配对行；第一列减第二列"):
            m.kind==M::Anova?UI_TR("Select two or more independent columns","选择至少两组独立的列"):UI_TR("Select data source columns","选择数据来源列");
        if(!m.sourceState&&m.kind==M::Paired&&m.selectionReady()){
            snprintf(pair,sizeof(pair),UI_TR("Complete pairs n=%u","完整配对 n=%u"),unsigned(m.pairedAvailable));
            aligned(9,UI_Chrome::FullRows::at(4),238,16,pair);if(m.pairedAvailable<2)message=UI_TR("Need at least two complete pairs","至少需要两个完整配对");
        }
        hint(message,m.why!=chance::Status::OK||m.sourceState!=0);
        softbar("",m.kind!=M::Anova?UI_TR("Manual","手输"):"","","",m.sourceState==1?UI_TR("Retry","重试"):m.sampleReady()?UI_TR("Use","导入"):"",UI_TR("Back","返回"));return;
    }
    static constexpr const char *const one[]={"Mean\0\x1f" "均值","Sample SD\0\x1f" "样本标准差","Count n\0\x1f" "样本数 n","Null mean\0\x1f" "假设均值","Confidence\0\x1f" "置信水平"};
    static constexpr const char *const welch[]={"Mean 1\0\x1f" "均值 1","SD 1\0\x1f" "标准差 1","n1\0n1","Mean 2\0\x1f" "均值 2","SD 2\0\x1f" "标准差 2","n2\0n2","Null diff\0\x1f" "假设均值差","Confidence\0\x1f" "置信水平"};
    static constexpr const char *const paired[]={"Mean diff\0\x1f" "差值均值","Diff SD\0\x1f" "差值标准差","Pairs n\0\x1f" "配对数 n","Null diff\0\x1f" "假设差值","Confidence\0\x1f" "置信水平"};
    static constexpr const char *const variance[]={"Sample SD\0\x1f" "样本标准差","n\0n","Null SD\0\x1f" "假设标准差","Confidence\0\x1f" "置信水平"};
    const char *const *input=m.kind==M::Welch?welch:m.kind==M::Paired?paired:m.kind==M::Variance?variance:one;
    const char *const output[]={m.kind==M::Anova?"F":m.kind==M::Variance?"chi^2":"t",UI_TR("p value","p 值"),m.kind==M::Anova?"df1":UI_TR("CI lower","区间下限"),m.kind==M::Anova?"df2":UI_TR("CI upper","区间上限"),m.kind==M::Anova?"N":"df"};
    if(!m.result) {
        const bool alert=m.why!=chance::Status::OK;
        const unsigned count=inferenceRows(m),start=inferenceFirst(m,count);
        for(unsigned row=0;row<count&&row+start<m.count();++row){
            if(!bands.start(FormDamage::band(row)))continue;
            const unsigned i=row+start;
            const int y=count==UI_Chrome::MenuRows::count?UI_Chrome::MenuRows::at(row):UI_Chrome::FullRows::at(row);
            const char *lbl=ui_tr_pick(input[i]);
            const int face=UIFontIsLabel(lbl)?12:8;
            UI_Chrome::rowFocus(d,5,y,246,16,m.focus==i);
            d->draw_text_clipped(10,UI_Chrome::baseline(y,16,face),111,face,UI_COL_SECONDARY,-1,lbl);
            d->draw_text_clipped(127,UI_Chrome::baseline(y,16,12),121,12,m.locked(i)?UI_COL_MUTED:UI_COL_INK,-1,*m.raw[i]?m.raw[i]:"_");
            bands.end();
        }
        if(bands.partial())return;
        if(alert){
            using S=chance::Status;
            const char *reason=m.why==S::Df?UI_TR("n: integer 2 to 1001","样本数：2 到 1001 的整数"):
                m.why==S::Spread?m.kind==M::Welch?UI_TR("Need at least one nonzero SD","至少一组标准差须非零"):
                      UI_TR("SD: 1e-12 to 1e12","标准差：1e-12 至 1e12"):
                m.why==S::Domain?UI_TR("Absolute mean or null <= 1e12","均值或假设值绝对值须≤1e12"):
                m.why==S::Target?UI_TR("Check confidence and its tails","检查置信水平及尾概率"):
                m.why==S::Precision?UI_TR("Result beyond numeric precision","结果超出数值精度"):
                m.why==S::Convergence?UI_TR("No convergence. Check inputs.","未收敛，请检查输入"):
                m.why==S::Interrupted?UI_TR("Stopped. Inputs kept.","已停止，保留输入"):
                UI_TR("Complete the highlighted field","请填完高亮项");
            hint(reason,true);
        }
        else if(m.linked){char note[48];inferenceSource(m,note);hint(note);}
        softbar(UI_TR("Dist","分布"),tailLabel(m.side),UI_TR("Data","数据"),UI_TR("Tests","检验"),UI_TR("Run","计算"),UI_TR("Back","返回"));
    } else {
        for(unsigned i=0;i<5;++i){
            if(!bands.start(FormDamage::band(i)))continue;
            const int y=UI_Chrome::FullRows::at(i);char v[32];calc_decimal::format(v,m.values[i],14);
            const int face=UIFontIsLabel(output[i])?12:8;
            UI_Chrome::rowFocus(d,5,y,246,16,m.focus==i);
            d->draw_text_clipped(10,UI_Chrome::baseline(y,16,face),111,face,UI_COL_SECONDARY,-1,output[i]);
            d->draw_text_clipped(127,UI_Chrome::baseline(y,16,8),121,8,UI_COL_INK,-1,v);
            bands.end();
        }
        if(bands.partial())return;
        // Confidence intervals remain central even for a one-sided p-value.
        if(m.linked){
            char note[48];inferenceSource(m,note);
            if(m.kind!=M::Anova){const unsigned len=strlen(note);snprintf(note+len,sizeof(note)-len,m.kind==M::Variance?(ui_language_zh?"；方差CI":"; variance CI"):(ui_language_zh?"；双侧CI":"; 2-sided CI"));}
            hint(note);
        }else if(m.kind!=M::Anova)hint(m.kind==M::Variance?UI_TR("CI for variance; p chosen tail","方差区间；p按所选尾部"):UI_TR("Central CI; p follows selected tail","双侧区间；p 按所选尾部"));
        softbar(UI_TR("Dist","分布"),UI_TR("Next","下项"),UI_TR("Edit","编辑"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
    }
}
const char *Paint::inferenceName(chance::MeanInference::Kind k){
    const char *const names[]={UI_TR("1-sample t","单样本t"),"Welch t",UI_TR("Paired t","配对t"),UI_TR("Chi-square","卡方检验"),"ANOVA"};
    return names[unsigned(k)];
}
const char *Paint::tailLabel(unsigned side) {
    static const char *const a[]={"H1!=H0","H1<H0","H1>H0"};
    return a[side];
}
void Paint::probabilityTop(const Desk &s,bool sh,uint32_t hm,uint32_t dv) const {
    using M=chance::MeanInference;
    const auto &f=s.stats;
    char status[64]{};const char *name;
    if(f.menu){
        name=f.menu==1?UI_TR("Distributions","分布选择"):f.menu==2?UI_TR("Query type","概率计算"):UI_TR("Tests","统计检验");
        snprintf(status,sizeof(status),"%s",name); // no page pill for a single screen
    }else if(f.inference){
        const auto &m=s.sheet.inference;name=inferenceName(m.kind);
        if(m.picking){
            if(name[0]=='\x1f')++name;
            snprintf(status,sizeof(status),"%s%s %s",ui_language_zh?UI_UTF8_MARK:"",name,ui_language_zh?"选列":"columns");
        }else if(!m.result&&m.kind==M::Welch){
            const unsigned count=inferenceRows(m),start=inferenceFirst(m,count);
            snprintf(status,sizeof(status),"Welch t %u-%u/%u",start+1,start+count,m.count());
        }else if(m.kind==M::Anova)snprintf(status,sizeof(status),"%s",name);
        else snprintf(status,sizeof(status),"%s %s",name,tailLabel(m.side));
    }else{
        // A single optional UTF-8 label prefix, never one in the middle.
        static const char *const enLaw[]={"Normal","t","Chi2","F","Binom","Poisson","Uniform","Exp","Geom"};
        name=ui_language_zh?probName(f):enLaw[unsigned(f.law)];const char *query=probTask(f);
        if(name[0]=='\x1f')++name;
        if(query[0]=='\x1f')++query;
        snprintf(status,sizeof(status),"%s%s %s",ui_language_zh?UI_UTF8_MARK:"",name,query);
    }
    title(UI_TR("Probability","概率"),hm,dv,sh,status);
}
void Paint::probability(const Desk &s,bool sh,uint32_t hm,uint32_t dv) const {
    (void)hm; (void)dv;
    if(s.stats.menu) probabilityMenu(s);
    else if(s.stats.inference) inference(s.sheet.inference);
    else if (s.stats.result) chanceAnswer(s.stats,s.sheet.chart);
    else chanceForm(s.stats,sh,s.hasRootTabs()&&s.tabs.focused);
}

void Paint::probSysHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const {
    const bool engPage=s.page==Engineering||s.page==EngineeringForm||s.page==Analog||s.page==Control||s.page==Systems;
    const char *identity=engPage?UI_TR("Sys","系统"):
        s.page==Probability?UI_TR("Prob","概率"):"";
    const char *context=
        s.page==Engineering?(eng::State::electronic(s.sheet.engineering.menu)?UI_TR("Circuit","电路"):UI_TR("Control","控制")):
        s.page==EngineeringForm?(s.sheet.engineering.e24MatchForm()?UI_TR("E24 Match","E24 速配"):
            s.sheet.engineering.circuitForm()?engpaint::circuitTitle(s.sheet.engineering):
            s.sheet.engineering.formKind==sources::Zpk?UI_TR("Poles / zeros","零极点"):
            s.sheet.engineering.formKind==sources::Cascade?UI_TR("Cascade","串联环节"):
            s.sheet.engineering.pidSecond()?UI_TR("PID + 2nd plant","PID及二阶对象"):UI_TR("PID + 1st plant","PID及一阶对象")):
        s.page==Analog?(s.sheet.engineering.rc.design?
            (s.sheet.engineering.rc.e12?UI_TR("RC design E12","RC设计 E12"):UI_TR("RC design ideal","理想RC设计")):
            s.sheet.engineering.rc.high?UI_TR("RC high-pass","RC高通"):UI_TR("RC low-pass","RC低通")):
        s.page==Control?(s.sheet.engineering.response.second?UI_TR("Second-order step","二阶阶跃"):UI_TR("First-order step","一阶阶跃")):
        s.page==Systems?(s.sheet.engineering.system->view==analysis::Probe?UI_TR("Probe | unity FB","工作点 单位负反馈"):
            s.sheet.engineering.system->view==analysis::CoefficientImport?UI_TR("Import coefficients","导入系数"):
            s.sheet.engineering.system->linked()?UI_TR("Linked model","参数模型"):UI_TR("Analysis","分析")):"";
    const bool root=s.hasRootTabs();
    if(root) {
        if(s.page==Probability){
            const char *const probTabs[]={UI_TR("Dist","分布"),UI_TR("Test","检验")};
            UI_Chrome::segmentedHeader(d,UI_TR("Prob","概率"),probTabs,2,s.rootTab(),s.tabs.focused,headerStatus(hm,dv,sh));
        } else {
            const char *const engineering[]={UI_TR("Control","控制"),UI_TR("Circuit","电路")};
            UI_Chrome::segmentedHeader(d,UI_TR("Sys","系统"),engineering,2,s.rootTab(),s.tabs.focused,headerStatus(hm,dv,sh));
        }
    }else if(s.page!=Probability) title(identity,hm,dv,sh,context);
    else probabilityTop(s,sh,hm,dv);
}
bool Paint::renderProbDamage(const Desk &s,FormDamage::Bits damage,uint32_t hm,uint32_t dv) const {
    if(!damage||damage==FormDamage::All)return false;
    const auto stamp=FormDamage::capture(s);
    if(stamp.kind!=FormDamage::Chance&&stamp.kind!=FormDamage::InferenceInput&&stamp.kind!=FormDamage::InferenceResult)return false;
    d->resetClip();
    const FormBands bands{d,damage};
    if(bands.start(FormDamage::Header)){probSysHeader(s,hm,dv,false);bands.end();}
    if(stamp.kind==FormDamage::Chance)chanceForm(s.stats,false,stamp.tab,damage);
    else inference(s.sheet.inference,damage);
    return true;
}

void Paint::renderProbSys(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
    d->resetClip(); d->beginFrame();
    probSysHeader(s,hm,dv,sh);
    const bool root=s.hasRootTabs();
    const bool engPage=s.page==Engineering||s.page==EngineeringForm||s.page==Analog||s.page==Control||s.page==Systems;
    bg(0,14,256,98,UI_COL_WHITE);
    switch (s.page) {
    case Probability:probability(s,sh,hm,dv);break;
    case Engineering:engpaint::hub(*this,s.sheet.engineering,-1,root&&s.tabs.focused);break;
    case EngineeringForm:
        if(s.sheet.engineering.e24MatchForm())engpaint::e24Match(*this,s.sheet.engineering,s.result);
        else if(s.sheet.engineering.circuitForm())engpaint::circuitForm(*this,s.sheet.engineering);
        else engpaint::sourceForm(*this,s.sheet.engineering);
        break;
    case Analog:engpaint::rc(*this,s.sheet.engineering.rc);break;
    case Control:engpaint::response(*this,s.sheet.engineering.response);break;
    case Systems:analysispaint::render(*this,*s.sheet.engineering.system,sh,s.sheet.engineering.returnSource);break;
    default:break;
    }
    if(engPage&&!(s.page==EngineeringForm&&s.sheet.engineering.e24MatchForm()))engineeringFieldTransfers(s,sh);
    finishFrame(s,s.error,toast);
}

} // namespace study
namespace {
struct SheetProbAdapter {
    unsigned n;
    const double (*rows)[4];
    const uint8_t *excluded;
    bool dirty;
    double value(unsigned r, unsigned c) const {
        return (r < n && c < 4 && !((excluded[r >> 3] >> (r & 7)) & 1)) ? rows[r][c] : NAN;
    }
};
} // namespace
__attribute__((noinline,section(".ui_cold_text")))
bool sheet::probTestBridge(unsigned n,const double (*rows)[4],const uint8_t *excluded,uint8_t kind,
                           unsigned c1,unsigned c2,double mu0,double &stat,double &pval,double &df){
    stat=pval=df=NAN;
    if(!n||n>256||!rows||!excluded||kind>4||c1>=4)return false;
    auto *inf=static_cast<chance::MeanInference*>(calloc(1,sizeof(chance::MeanInference)));
    if(!inf)return false;
    inf->init(chance::MeanInference::Kind(kind));
    inf->pick(c1);
    if(kind==1||kind==2||kind==4){if(c2>=4||c2==c1){free(inf);return false;}inf->pick(c2);}
    SheetProbAdapter pb{n,rows,excluded,false};
    bool ok=inf->importFrom(pb,nullptr);
    if(ok&&kind==4){stat=inf->values[0];pval=inf->values[1];df=inf->values[2];}
    else if(ok){
        ok=inf->run(nullptr,&mu0);
        if(ok){stat=inf->values[0];pval=inf->values[1];df=inf->values[4];}
    }
    free(inf);
    return ok;
}
