// Native opaque sheet owner: shared template bank, key-map, recurrence,
// equations, variables, settings and full Pretty result projection.
// Chrome/history, tools and the editor own their respective inputs/caches.
#include "CalcInternal.h"
#include "CalcPopupUi.h"
#include "CalcPickerUi.h"
#include "CalcEquation.h"
#include "CalcResultRows.h"
namespace calc_internal {
static const CalcTemplateItem kCasTemplates[CAS_TEMPLATE_COUNT] = {
    { "diff",    kDiffTemplate,    4 },
    { "int",     kIntTemplate,     5 },
    { "solve",      "solve(,x)",      3 },
    { "factor",       "factor()",       1 },
    { "expand",       "expand()",       1 },
    { "simplify",     "simplify()",     1 },
    { "limit",   kLimitTemplate,   6 },
    { "series", "series(,x,0,5)", 7 },
    { "subst",     "subst(,x=)",     4 },
    { "partfrac",     "partfrac()",     1 }
};

static const CalcTemplateItem kFuncTemplates[FUNC_TEMPLATE_COUNT] = {
    { "approx",    "approx()",    1 },
    { "round", kRoundTemplate, 2 },
    { "floor",     "floor()",     1 },
    { "ceil",      "ceil()",      1 },
    { "lcm",      "lcm(,)",      2 },
    { "median",  "median([])",  2 },
    { "det",       "det()",       1 },
    { "rref",      "rref()",      1 },
    { "rank",      "rank()",      1 },
    { "infinity",   "infinity",    0 }
};

const CalcTemplateItem *templateBank(bool cas){return cas?kCasTemplates:kFuncTemplates;}

// Modal drawing: CAS, catalogs, variables, equation and analysis sheets.
static void drawRecurrence(UI_Display *disp,CalcState *st,bool moving) {
    using namespace calc_rec;
    Form &f=st->rec;
    if (f.dirty & Form::Layout) moving=false;
    if (!moving) {
        // Entry can reuse the opaque CAS sheet. Cover its exact footprint
        // so its top/side rails cannot survive an incremental transition.
        disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
        disp->draw_text_raw(14,20,8,UI_COL_TEXT,-1,
            f.second ? "u(n+2)=A*u(n+1)+B*u(n)+C" : "u(n+1)=A*u(n)+C");
        disp->draw_text_raw(181,ui_language_zh ? 16 : 20,ui_language_zh ? 12 : 8,UI_COL_MUTED,-1,f.second ? UI_TR("2nd order","二阶") : UI_TR("1st order","一阶"));
    }
    const char *const name[]={ "A","B","C",f.start() ? "u(1)" : "u(0)",f.start() ? "u(2)" : "u(1)" };
    const char *const note[]={ f.second ? UI_TR("int -127..127","±127 内整数") : UI_TR("nonzero integer","非零整数"),
        UI_TR("nonzero integer","非零整数"),UI_TR("constant (p/q)","常数 p/q"),UI_TR("first value","初值"),UI_TR("next value","下一项") };
    int y=f.second ? 32 : 37;
    for (int i=0;i<Count;++i) {
        if (!f.visible(i)) continue;
        if (!moving || (f.dirty & (1u<<i))) {
            const bool active=i==st->popup_sel, replace=active && !f.editing;
            if (!moving) {
                disp->draw_text_raw(15,y+2,8,UI_COL_TEXT,-1,name[i]);
                disp->draw_text_clipped(148,y+(ui_language_zh ? 0 : 2),94,ui_language_zh ? 12 : 8,UI_COL_TEXT,-1,note[i]);
            }
            UI_Chrome::inputField(disp,46,y,95,13,active ? (replace ? 2 : 1) : 0);
            const size_t n=strlen(f.cells[i]);
            memcpy(st->scratch,f.cells[i],n+1);
            if (active && f.editing) { st->scratch[n]='_'; st->scratch[n+1]=0; }
            disp->draw_text_raw(52,y+2,8,UI_COL_INK,-1,st->scratch);
        }
        y+=f.second ? 13 : 20;
    }
    if (!moving || (f.dirty & Form::Footer)) {
        if(f.error)UI_Chrome::descriptionBand(disp,f.error,nullptr,true);
        else disp->fillBand(0,UI_Chrome::descriptionRule,256,UI_Chrome::bottom-UI_Chrome::descriptionRule,UI_COL_WHITE);
    }
    f.dirty=0;
}

// Like the NUM row detail, show indexed values rather than a chopped
// expression. One full row fits in two columns without horizontal pan.
static void drawResultRows(UI_Display *disp,CalcState *st,bool moving) {
    constexpr int x=6,y=15,w=244;
    static_assert(y+19+13*3+1+12-1<=97,"all eight columns on paper");
    const auto v=calc_result_rows::View::open(st->live_matrix,st->live_shape);
    const unsigned r=st->popup_sel;
    if (!moving) {
        disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);
    }
    if (moving) disp->draw_rect(x+1,y+1,w-2,12,-1,UI_COL_WHITE);
    if (!v.payload || r>=v.rows) {
        UI_Chrome::sheetTitle(disp,x,y,w,UI_TR("Rows unavailable","没有可查看的行"));
        return;
    }
    snprintf(st->scratch,sizeof(st->scratch),UI_TR("Row %u/%u  |  ~2 sig%s","第 %u/%u 行  |  约 2 位%s"),
             r+1,v.rows,v.sci ? " SCI" : "");
    if (ui_language_zh) UI_Chrome::sheetTitle(disp,x,y,w,st->scratch);
    else disp->draw_text_raw(x+5,y+4,8,UI_COL_TEXT,-1,st->scratch);
    for (unsigned c=0;c<v.cols;++c) {
        char text[16];
        if (!v.cell(r,c,text)) return;
        const int col=x+6+116*(c&1), line=y+19+13*(c>>1);
        disp->draw_rect(col,line,116,12,-1,(c>>1)&1 ? UI_COL_ALT_ROW : UI_COL_WHITE);
        char name[5]={'C','o','l',char('1'+c),0};
        disp->draw_text_raw(col+3,line+2,8,UI_COL_MUTED,-1,name);
        disp->draw_text_clipped(col+34,line+1,80,12,UI_COL_INK,-1,text);
    }
}

// Single-page 2x5 Analysis menu (10 canonical items 1-9,0, clamped divider, Row 6 desc).
void drawAnalysisRows(UI_Display *d,CalcState *st,bool move) {
    uint8_t actions[PLOT_CALC_COUNT]{};
    const unsigned n=plotAnalysisActions(st,actions);
    if(unsigned(st->popup_sel)>=n)st->popup_sel=n?n-1:0;
    const bool painted=st->analysis_paint!=0xff;
    const int prev=painted?int(st->analysis_paint&15):-1;
    if(!move||!painted)drawNativeAnalysisTitle(d,st);
    datum::MenuSource src{};
    src.ctx=actions;
    src.count=n;
    src.layout=datum::MenuLayout::TwoCol;
    src.labelFn=[](void *c,unsigned i,char*,size_t)->const char*{
        return calc_graph_menu::nativeLabel(static_cast<const uint8_t*>(c)[i]);
    };
    src.descFn=[](void *c,unsigned i,char*,size_t)->const char*{
        return calc_graph_menu::nativeDesc(static_cast<const uint8_t*>(c)[i]);
    };
    datum::StandardMenu::draw(d,src,unsigned(st->popup_sel),move?prev:-1);
    st->analysis_paint=uint8_t(st->popup_sel&15);
}

static __attribute__((noinline)) void drawModesPopup(UI_Display *d,const CalcState *st,bool moving) {
    const int group=modeGroup(st->popup_sel);
    if (modeGroup(st->old_focus)!=group) moving=false;
    if(!moving){
        drawCalcTabsTitle(d,st);
        d->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    }

    for (int i=kModeGroupStart[group]; i<kModeGroupStart[group+1]; ++i) {
        bool selected=i==st->popup_sel&&!st->calcTabs.focused;
        if (moving && !selected && i!=st->old_focus) continue;
        const char *label="", *value="";
        char number[16];
        switch (i) {
            case MODE_ANGLE:
                label=UI_TR("Angle","角度");
                value=st->deg_mode ? UI_TR("Degrees","度") : UI_TR("Radians","弧度"); break;
            case MODE_FORMAT:
                label=UI_TR("Result format","结果格式");
                value=st->approx_mode ? UI_TR("Decimal","近似") : UI_TR("Exact","精确"); break;
            case MODE_NOTATION:
                label=UI_TR("Decimal notation","小数记数");
                value=config_get_calc_scientific() ? UI_TR("Scientific","科学记数") : UI_TR("Auto","自动"); break;
            case MODE_DIGITS:
                label=UI_TR("Digits","有效位");
                if (config_get_calc_digits()) {
                    snprintf(number,sizeof number,"%u",(unsigned)config_get_calc_digits()); value=number;
                } else value=UI_TR("CAS default (12)","CAS 默认 (12)");
                break;
            case MODE_PRETTY:
                label=UI_TR("2D results","二维结果");
                value=st->pretty_mode ? UI_TR("On","开") : UI_TR("Off","关"); break;
            case MODE_INPUT:
                label=UI_TR("Layout","输入排版");
                value=st->natural ? UI_TR("Natural","自然") : UI_TR("Linear","线性"); break;
            case MODE_AUTO_SOLVE:
                label=UI_TR("Auto solve","自动求解");
                value=!st->natural ? UI_TR("Natural only","仅自然输入") :
                    config_get_calc_auto_solve() ? UI_TR("On","开") : UI_TR("Off","关"); break;
            case MODE_ALPHA:
                label=UI_TR("Alpha mode","字母输入");
                value=st->quick_alpha ? UI_TR("Once","单次") : UI_TR("Lock","锁定"); break;
            case MODE_LANGUAGE:
                label=UI_TR("Language","界面语言");
                value=UI_TR("English","中文"); break;
            case MODE_CONTRAST:
                label=UI_TR("Contrast","对比度");
                snprintf(number,sizeof number,"%d",config_get_contrast()); value=number; break;
        }
        const int y=UI_Chrome::MenuRows::at(i-kModeGroupStart[group]);
        const int ink=i==MODE_AUTO_SOLVE && !st->natural ? UI_COL_HELP : UI_COL_TEXT;
        UI_Chrome::rowFocus(d,4,y,248,16,selected);
        if(!st->calcTabs.focused)
            UI_Chrome::indexStyled(d,9,y+3,char('1'+i-kModeGroupStart[group]),selected);
        d->draw_text_clipped(24,y+2,114,12,ink,-1,label);
        const int w=std::min(108,d->measure_text_px(value,12));
        d->draw_text_clipped(246-w,y+2,w,12,ink,-1,value);
    }
    static const char *const descEn[MODE_ROWS]={
        "Degrees or radians for trig",
        "Exact or decimal output",
        "Auto or sci decimal notation",
        "Decimal significant digits",
        "2D math history rendering",
        "2D Natural or Linear input",
        "Auto-solve '=' in Natural",
        "One-shot or locked alpha",
        "Switch Chinese / English UI",
        "Adjust LCD gray contrast"
    };
    static const char *const descZh[MODE_ROWS]={
        UI_UTF8_MARK "三角运算使用角度制或弧度制",
        UI_UTF8_MARK "默认输出精确符号或近似小数",
        UI_UTF8_MARK "小数采用自动或科学记数法",
        UI_UTF8_MARK "设置小数显示的默认有效位数",
        UI_UTF8_MARK "历史记录以二维数学排版显示结果",
        UI_UTF8_MARK "自然输入或单行线性输入模式",
        UI_UTF8_MARK "自然模式下输入等号自动求解方程",
        UI_UTF8_MARK "字母键按一次输入或持续锁定",
        UI_UTF8_MARK "切换中文与 English 系统界面",
        UI_UTF8_MARK "调节屏幕灰度显示对比度"
    };
    const int sel=st->popup_sel>=0&&st->popup_sel<MODE_ROWS?st->popup_sel:0;
    UI_Chrome::descriptionBand(d,(ui_language_zh?descZh:descEn)[sel],
                               st->calcTabs.focused?UI_TR("DOWN enter","下键进入"):UI_TR("L/R change","左右切换"));
}

static __attribute__((noinline)) void drawEquationPopup(UI_Display *d,CalcState *st,bool moving) {
    const auto info=calc_eq::analyze(st->editor.buf);
    const unsigned count=calc_eq::choices(info);
    const unsigned n=count+1+calc_eq::canAdd(st->editor.buf,info);
    constexpr unsigned vis=UI_Chrome::MenuRows::count;
    const unsigned first=(unsigned(st->popup_sel)/vis)*vis;
    const unsigned old=(unsigned(st->old_focus)/vis)*vis;
    if (first!=old) moving=false;
    if (!moving) {
        UI_Chrome::topBar(d);
        int maxR=251;
        if(n>vis)maxR=UI_Chrome::pagePill(d,unsigned(st->popup_sel)/vis+1,(n+vis-1)/vis,maxR);
        UI_Chrome::titleStatus(d,UI_TR("Calc","计算"),UI_TR("Equation","方程"),maxR);
        d->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    }
    for (unsigned i=first; i<n && i<first+vis; ++i) {
        const bool sel=int(i)==st->popup_sel;
        if (moving && !sel && int(i)!=st->old_focus) continue;
        const char *label;
        char name[40];
        if (i<count) {
            if (info.rows==2)
                snprintf(name,sizeof name,UI_TR("Solve %s,%s","求解 %s,%s"),info.vars[0],info.vars[1]);
            else snprintf(name,sizeof name,UI_TR("Solve %s","求解 %s"),info.vars[i]);
            label=name;
        } else label=i==count ? UI_TR("Evaluate original","原式求值") : UI_TR("Add second equation","加第二个方程");
        const int y=UI_Chrome::MenuRows::at(i-first);
        UI_Chrome::listRow(d,4,y,244,16,sel,char('1'+i-first),label);
    }
    if (!moving && n>vis) d->draw_scrollbar(250,UI_Chrome::MenuRows::top,UI_Chrome::MenuRows::pitch*vis,n,vis,first);
    const unsigned selIdx=unsigned(st->popup_sel);
    const char *desc=selIdx<count?UI_TR("Solve equation for selected variable","按选定主元符号求解方程"):
        selIdx==count?UI_TR("Evaluate input without solving","不求解方程，直接按原式求值"):
                      UI_TR("Append a line for equation system","增加一行输入联立方程组");
    UI_Chrome::descriptionBand(d,desc);
}

static __attribute__((noinline)) void drawCardTemplates(UI_Display *disp,CalcState *st,bool moving) {
    const bool cas=st->popup==POPUP_CAS;
    const CalcTemplateItem *items=cas ? kCasTemplates : kFuncTemplates;
    if (!moving) {
        UI_Chrome::topBar(disp);
        UI_Chrome::titleStatus(disp,UI_TR("Calc","计算"),cas?UI_TR("CAS templates","CAS 模板"):UI_TR("Common templates","常用模板"),st->shift?227:251);
        if(st->shift)UI_Chrome::modifier(disp,235,true);
    }
    static const char *const cn[2][10] = {
        {UI_UTF8_MARK "近似", UI_UTF8_MARK "取整", UI_UTF8_MARK "下取整", UI_UTF8_MARK "上取整",
         UI_UTF8_MARK "公倍数", UI_UTF8_MARK "中位数", UI_UTF8_MARK "行列式", UI_UTF8_MARK "最简形",
         UI_UTF8_MARK "矩阵秩", UI_UTF8_MARK "正无穷"},
        {UI_UTF8_MARK "求导", UI_UTF8_MARK "积分", UI_UTF8_MARK "解方程", UI_UTF8_MARK "分解",
         UI_UTF8_MARK "展开", UI_UTF8_MARK "化简", UI_UTF8_MARK "求极限", UI_UTF8_MARK "级数",
         UI_UTF8_MARK "代入", UI_UTF8_MARK "拆分"}
    };
    static const char *const en[2][10] = {
        {"Dec","Rnd","Flr","Ceil","LCM","Med","Det","RREF","Rank","Inf"},
        {"d/dx","Int","Slv","Fact","Exp","Simp","Lim","Tay","Sub","PF"}
    };
    static const char *const descZh[2][10]={
        {UI_UTF8_MARK "结果转近似小数",UI_UTF8_MARK "按位四舍五入",UI_UTF8_MARK "向下取最大整数",
         UI_UTF8_MARK "向上取最小整数",UI_UTF8_MARK "求最小公倍数",UI_UTF8_MARK "求列表中位数",
         UI_UTF8_MARK "方阵行列式",UI_UTF8_MARK "行最简阶梯形",UI_UTF8_MARK "求矩阵的秩",UI_UTF8_MARK "插入正无穷符号"},
        {UI_UTF8_MARK "求表达式导数",UI_UTF8_MARK "定或不定积分",UI_UTF8_MARK "解方程或方程组",
         UI_UTF8_MARK "多项式因式分解",UI_UTF8_MARK "展开代数式括号",UI_UTF8_MARK "化简表达式分式",
         UI_UTF8_MARK "给定点求极限",UI_UTF8_MARK "泰勒级数展开",UI_UTF8_MARK "值代入表达式",UI_UTF8_MARK "有理式部分分式"}
    };
    static const char *const descEn[2][10]={
        {"Convert to decimal","Round to digits","Floor <= x",
         "Ceil >= x","Least common mult.","Median of list",
         "Matrix determinant","Row echelon form","Rank of matrix","Positive infinity"},
        {"Derivative","Def./indef. integral","Solve equation",
         "Factor polynomial","Expand products","Simplify expr.",
         "Limit at point","Taylor expansion","Substitute value","Partial fractions"}
    };
    static_assert(CAS_TEMPLATE_COUNT==10 && FUNC_TEMPLATE_COUNT==10);
    struct TCtx{const CalcTemplateItem *items;bool cas;} ctx{items,cas};
    datum::MenuSource src{};
    src.ctx=&ctx;src.count=10;src.layout=datum::MenuLayout::TwoCol;
    src.labelFn=[](void *c,unsigned i,char*,size_t)->const char*{
        return static_cast<const TCtx*>(c)->items[i].label;
    };
    src.rightFn=[](void *c,unsigned i,char*,size_t)->const char*{
        return (ui_language_zh?cn:en)[static_cast<const TCtx*>(c)->cas?1:0][i];
    };
    src.descFn=[](void *c,unsigned i,char*,size_t)->const char*{
        return (ui_language_zh?descZh:descEn)[static_cast<const TCtx*>(c)->cas?1:0][i];
    };
    src.descRightFn=[](void *c,unsigned i,char *buf,size_t cap)->const char*{
        const auto &t=*static_cast<const TCtx*>(c);
        const auto &choice=t.items[i];
        if(t.cas&&i==0){copyStrSafe(buf,cap,"diff(_,x[,n])");return buf;}
        const int n=int(strlen(choice.text)),at=n-choice.cursor_back;
        snprintf(buf,cap,"%.*s_%s",at,choice.text,choice.text+at);
        return buf;
    };
    datum::StandardMenu::draw(disp,src,unsigned(st->popup_sel),moving?st->old_focus:-1);
}

static __attribute__((noinline)) void drawCardMenu(UI_Display *d,CalcState *st,bool moving) {
    if(!moving)CalcDirectoryCard::resultTitle(d,UI_TR("Calc","计算"),UI_TR("Menu","菜单"));
    static const datum::MenuItem kEn[MENU_ITEM_COUNT]={
        {"Apps","Open desktop to switch apps",nullptr},
        {"MATH Catalog","Browse and insert CAS functions",nullptr},
        {"Variables","View, insert or purge user vars",nullptr},
        {"Matrix","Open Matrix and List editor",nullptr},
        {"Plot objects","Manage curves, equations and data",nullptr},
        {"2D Math View","Toggle 2D math result rendering",nullptr},
        {"Settings","Angle, format, language, contrast",nullptr},
        {"Clear History","Delete all calculation history",nullptr},
        {"Restart CAS","Erase variables, M1-M9 and L1-L9",nullptr},
    };
    static const datum::MenuItem kZh[MENU_ITEM_COUNT]={
        {UI_UTF8_MARK "应用",UI_UTF8_MARK "打开应用桌面选择其他工具",nullptr},
        {UI_UTF8_MARK "MATH 目录",UI_UTF8_MARK "浏览并插入函数与命令说明",nullptr},
        {UI_UTF8_MARK "变量",UI_UTF8_MARK "查看、插入或删除自定义变量",nullptr},
        {UI_UTF8_MARK "矩阵",UI_UTF8_MARK "打开矩阵与列表编辑器",nullptr},
        {UI_UTF8_MARK "绘图对象",UI_UTF8_MARK "管理函数方程及数据图层",nullptr},
        {UI_UTF8_MARK "二维公式",UI_UTF8_MARK "切换二维公式自然排版显示",nullptr},
        {UI_UTF8_MARK "设置",UI_UTF8_MARK "调整角度、格式、语言与对比度",nullptr},
        {UI_UTF8_MARK "清空历史",UI_UTF8_MARK "清空当前全部计算历史",nullptr},
        {UI_UTF8_MARK "重启 CAS",UI_UTF8_MARK "清空变量、矩阵与列表",nullptr},
    };
    datum::MenuSource src{};
    src.items=ui_language_zh?kZh:kEn;
    src.count=MENU_ITEM_COUNT;
    src.layout=datum::MenuLayout::TwoCol;
    src.alertFn=[](void*,unsigned i){return i>=7;};
    datum::StandardMenu::draw(d,src,unsigned(st->popup_sel),moving?st->old_focus:-1);
}

static __attribute__((noinline)) void drawCardVariableList(UI_Display *disp,CalcState *st,bool moving) {
    using C=CalcDirectoryCard;
    using Rows=UI_Chrome::MenuRows;
    constexpr int vis=Rows::count, rowH=Rows::pitch-1;
    constexpr int x=C::left,w=C::right-C::left-4,nameX=x+21,end=x+w-3;
    const int font=ui_language_zh?12:8;
    moving=moving&&!st->vars_panel&&st->vars_scroll==st->old_scroll&&
        !st->vars_pending&&!st->purge_pending&&!st->toast_until_ms&&st->vars_list.count>0;
    if(moving&&st->old_focus==st->popup_sel)return;
    if(!moving)disp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    if(st->vars_pending||st->purge_pending){
        disp->draw_text_centered(x,51,w,font,UI_COL_MUTED,-1,UI_TR("Loading variables","正在读取变量"));return;
    }
    if(st->vars_panel==2){
        static const char *const en[]={"All stored variable types","Real and complex numbers","Callable functions","Expressions and symbols","One-dimensional lists","Rectangular arrays"};
        static const char *const zh[]={UI_UTF8_MARK "所有变量",UI_UTF8_MARK "实数与复数",UI_UTF8_MARK "已定义的函数",UI_UTF8_MARK "表达式与符号",UI_UTF8_MARK "一维列表",UI_UTF8_MARK "按行列存储的数值"};
        datum::MenuSource src{};src.count=VAR_KIND_COUNT;src.layout=datum::MenuLayout::TwoCol;
        src.labelFn=[](void*,unsigned id,char*,size_t)->const char*{return varKindName(id);};
        src.descFn=[](void*,unsigned id,char*,size_t)->const char*{return (ui_language_zh?zh:en)[id];};
        datum::StandardMenu::draw(disp,src,st->vars_select);
        return;
    }
    if(!st->vars_list.count){
        disp->draw_text_centered(x,44,w,font,UI_COL_MUTED,-1,
            st->vars_kind==VAR_ALL?UI_TR("No user variables","没有自定义变量"):UI_TR("No variables of this type","此分类没有变量"));
        disp->draw_text_centered(x,60,w,font,UI_COL_MUTED,-1,
            st->vars_kind==VAR_ALL?UI_TR("Use a:=5 or f(x):=x^2","例如 a:=5 或 f(x):=x^2"):UI_TR("F1: choose another type","F1 选择其他分类"));
        UI_Chrome::descriptionBand(disp,UI_TR("F1 type  L/R cycle category","F1 选择其他分类，左右键切换"));
        return;
    }
    if(st->vars_panel==1){
        const auto &item=st->vars_list.items[st->popup_sel];
        disp->draw_text_raw(x+4,Rows::glyph(0,font),font,UI_COL_HELP,-1,UI_TR("Name","名称"));
        disp->draw_text_raw(x+80,Rows::glyph(0,8),8,UI_COL_INK,-1,item.name);
        disp->draw_text_raw(x+4,Rows::glyph(1,font),font,UI_COL_HELP,-1,UI_TR("Type","分类"));
        disp->draw_text_raw(x+80,Rows::glyph(1,font),font,UI_COL_INK,-1,varKindName(item.kind));
        disp->draw_text_raw(x+4,Rows::glyph(2,font),font,UI_COL_HELP,-1,UI_TR("Preview","预览"));
        unsigned row=3;
        C::helpWrap(disp,item.preview,8,UI_COL_INK,row,0);
        UI_Chrome::descriptionBand(disp,
            item.truncated_name?UI_TR("Name too long for actions","名称过长，无法操作"):
            item.session_only?UI_TR("Session only  F4 delete","仅本次会话  F4 删除"):
                              UI_TR("F3 list  F4 delete  F5 insert","F3 列表  F4 删除  F5 插入"));
        return;
    }
    bool painted=false;
    const bool split=moving&&abs(st->old_focus-st->popup_sel)>1;
    for(int i=0;i<vis;++i){
        const int idx=st->vars_scroll+i;
        if(idx>=st->vars_list.count)break;
        const int y=Rows::at(i),baseline=Rows::glyph(i,8);
        const bool sel=idx==st->popup_sel;
        if(moving&&!sel&&idx!=st->old_focus)continue;
        if(split&&painted){disp->endFrame();disp->beginFrame();}
        painted=true;
        if(moving&&disp->togglePickerRow(x,y,w,rowH,sel)){
            UI_Chrome::indexStyled(disp,x+4,y+2,char('1'+i),sel);
            continue;
        }
        UI_Chrome::rowFocus(disp,x,y,w,rowH,sel);
        UI_Chrome::indexStyled(disp,x+4,y+2,char('1'+i),sel);
        const auto &item=st->vars_list.items[idx];
        if(item.session_only)disp->draw_char_ascii(nameX-6,baseline,'*',8,UI_COL_HELP,-1);
        disp->draw_text_raw(nameX,baseline,8,UI_COL_INK,-1,item.name);
        const int nw=disp->measure_text_px(item.name,8);
        char preview[sizeof(item.preview)];calcFormatPlainDisplay(item.preview,preview,sizeof(preview));
        const char *kind=st->vars_kind==VAR_ALL?varKindName(item.kind):"";
        const int kw=disp->measure_text_px(kind,font);
        if(kw)disp->draw_text_raw(end-kw,Rows::glyph(i,font),font,UI_COL_HELP,-1,kind);
        const int finish=end-(kw?kw+5:0),pv=disp->measure_text_px(preview,8);
        if(pv&&pv<=finish-nameX-nw-8)disp->draw_text_raw(finish-pv,baseline,8,UI_COL_TEXT,-1,preview);
        else if(finish-nameX-nw>=20)disp->draw_text_raw(finish-12,baseline,8,UI_COL_HELP,-1,"F3");
    }
    if(!moving&&st->vars_list.count>vis)
        disp->draw_scrollbar(250,Rows::top,Rows::pitch*vis,st->vars_list.count,vis,st->vars_scroll);
    if(st->popup_sel>=0&&st->popup_sel<st->vars_list.count){
        const auto &it=st->vars_list.items[st->popup_sel];
        UI_Chrome::descriptionBand(disp,it.truncated_name?UI_TR("Name too long","名称过长"):varKindName(it.kind),
                                   UI_TR("F3 view  F4 del","F3 查看  F4 删除"));
    }
}

static void drawInspectPicker(UI_Display *d,CalcState *st){
    static const datum::MenuItem kEn[3]={
        {"Unit conversion","Convert between compatible units",nullptr},
        {"Base & bits","Exact integer, up to 64 bits",nullptr},
        {"IEEE-754 float","Inspect sign, exponent, mantissa",nullptr},
    };
    static const datum::MenuItem kZh[3]={
        {UI_UTF8_MARK "单位换算",UI_UTF8_MARK "进行长度、质量、时间、压力等换算",nullptr},
        {UI_UTF8_MARK "进制与位分析",UI_UTF8_MARK "查看整数原值、二进制与位运算",nullptr},
        {UI_UTF8_MARK "IEEE-754 浮点",UI_UTF8_MARK "解析浮点数符号、指数与尾数",nullptr},
    };
    datum::MenuSource src{};
    src.items=ui_language_zh?kZh:kEn;
    src.count=3;
    src.layout=datum::MenuLayout::TwoCol;
    datum::StandardMenu::draw(d,src,unsigned(st->popup_sel>=0&&st->popup_sel<3?st->popup_sel:0));
}

static __attribute__((noinline)) void drawCardPrettyResult(UI_Display *disp,CalcState *st) {
    const int mx = 6;
    const int my = 16;
    const int mw = 244;
    disp->fillBand(0,UI_CONTENT_Y,LCD_PIX_W,UI_CONTENT_H,UI_COL_WHITE);

    if (st->pretty_hist_idx >= 0 && st->pretty_hist_idx < st->hist_count) {
        const CalcHistEntry &e = st->hist[st->pretty_hist_idx];
        static const char *const en[3]={"Both","Result","Input"};
        static const char *const zh[3]={"原式与结果","结果","原式"};
        const char *mode=(ui_language_zh?zh:en)[st->pretty_view_mode%3];
        snprintf(st->scratch, sizeof(st->scratch), UI_TR("2D [%s] #%d/%d","二维 %s  %d/%d"),
                 mode,
                 st->pretty_hist_idx + 1, st->hist_count);
        if (e.matrix==MatrixPreview::Ready && e.canFlip() && st->live_shape && st->pretty_view_mode!=2) {
            if (st->live_shape>CALC_PREVIEW_FLAT)
                snprintf(st->scratch,sizeof(st->scratch),UI_TR("2D %s #%d/%d n=%u","二维 %s  %d/%d  n=%u"),
                         mode,st->pretty_hist_idx+1,st->hist_count,
                         unsigned(st->live_shape-CALC_PREVIEW_FLAT));
            else snprintf(st->scratch,sizeof(st->scratch),UI_TR("2D %s #%d/%d %ux%u","二维 %s  %d/%d  %ux%u"),
                          mode,st->pretty_hist_idx+1,st->hist_count,
                          unsigned(st->live_shape>>4),unsigned(st->live_shape&15));
        }
        if (e.view==CalcHistoryText::View::Other && e.matrix_digits && st->pretty_view_mode!=2) {
            const size_t n=strlen(st->scratch);
            snprintf(st->scratch+n,sizeof(st->scratch)-n,ui_language_zh?" 约%u位":" ~%u sig",unsigned(e.matrix_digits));
        }
        disp->draw_text_clipped(mx+5,my+(ui_language_zh?1:4),mw-(st->shift?72:12),ui_language_zh?12:8,UI_COL_TEXT,-1,st->scratch);
        if(st->shift)disp->draw_text_raw(mx+mw-60,my+(ui_language_zh?1:4),ui_language_zh?12:8,UI_COL_MUTED,-1,UI_TR("Edges","移到边界"));
        st->pretty_last_res_h = PRETTY_H;
        if (st->pretty_view_mode == 0) {
            /* Both mode: input expr in top band (up to 28px), divider, result in bottom band */
            CalcPrettyBounds eb;
            bool small_in = false;
            int in_h = 26;
            if (calcPrettyMeasure(e.expr, false, &eb) && eb.ok && eb.height <= 26) {
                in_h = (eb.height < 16) ? 18 : (eb.height + 4);
            } else {
                small_in = true;
                if (calcPrettyMeasure(e.expr, true, &eb) && eb.ok) {
                    in_h = eb.height + 4;
                    if (in_h < 14) in_h = 14;
                    if (in_h > 28) in_h = 28;
                }
            }
            calcPrettyRenderEx(disp, e.expr, PRETTY_X, PRETTY_Y, PRETTY_W, in_h,
                               0, 0, PRETTY_ALIGN_LEFT, small_in, UI_COL_TEXT, NULL);
            disp->draw_hline(PRETTY_X+2, PRETTY_X+PRETTY_W-3, PRETTY_Y+in_h+1, UI_COL_PILL_BG);
            st->pretty_last_res_h = PRETTY_H-in_h-3;
        }
        drawPrettyBand(disp, st, e, false);
    }
}

// Chars, help, shared form-value painter, and modal dispatcher.
// Data/Grid painters live in CalcDataApp.cpp; Plot form painters live in CalcPlotApp.cpp.
// Unified Datum R9 rounded input field (retiring legacy black rectangular boxes).
void paintFormValue(UI_Display *d,int x,int y,int w,int h,const char *value,bool selected) {
    UI_Chrome::inputField(d,x,y,w,h,selected ? 1 : 0);
    const int ty=y+(h-8)/2;
    const int width=w-11;
    const int length=d->measure_text_px(value,8);
    const bool scroll=length+(selected ? 6 : 0)>width;
    const char *visible=scroll ? value+(length+(selected ? 6 : 0)-width+5)/6 : value;
    d->draw_text_clipped(x+6,ty,width,8,UI_COL_INK,-1,visible);
    if (selected) {
        const int cursorX=x+6+6*int(strlen(visible));
        d->draw_vline(cursorX,y+2,y+h-3,UI_COL_INK);
    }
}

extern "C" __attribute__((noinline)) void DrawCalcKeymapCard(UI_Display *disp,unsigned page) {
    // Shared by Calc and the launcher, but the mappings refer to Calc.
    // Keys do not change with language; action glyphs stay on their own rail.
    struct Entry { const char *key, *en, *zh; };
    static const Entry entries[3][5][2]={
        {
            {{"HOME","Calc",UI_UTF8_MARK "计算"},{"APPS","Apps",UI_UTF8_MARK "应用"}},
            {{"SYMB","Objects",UI_UTF8_MARK "对象"},{"PLOT","Graph",UI_UTF8_MARK "图形"}},
            {{"NUM","Table",UI_UTF8_MARK "数表"},{"SH+HOME","Settings",UI_UTF8_MARK "设置"}},
            {{"VIEWS","Next tab",UI_UTF8_MARK "下一视图"},{"SH+VIEWS","Key help",UI_UTF8_MARK "按键帮助"}},
            {{"MATH","Catalog",UI_UTF8_MARK "目录"},{"SH+F6","Complete",UI_UTF8_MARK "补全"}},
        },{
            {{"SH+VARS","Chars",UI_UTF8_MARK "符号"},{"SH+MATH","Templates",UI_UTF8_MARK "模板"}},
            {{"SH+UP/DN","Step slot",UI_UTF8_MARK "前后参数"},{"SH+F1","Wrap",UI_UTF8_MARK "选区"}},
            {{"SH+(","Copy",UI_UTF8_MARK "复制"},{"SH+)","Paste",UI_UTF8_MARK "粘贴"}},
            {{"ALPHA x2","Uppercase",UI_UTF8_MARK "大写"},{"SH+ALPHA","Lock",UI_UTF8_MARK "锁定"}},
            {{"VIEWS","Draft A/B",UI_UTF8_MARK "草稿A/B"},{"SH+0","Keymap",UI_UTF8_MARK "按键帮助"}},
        },{
            {{"SH+PLOT","Overlay",UI_UTF8_MARK "叠加"},{"SH+NUM","Tbl setup",UI_UTF8_MARK "数表设置"}},
            {{"SYMB F1","New obj",UI_UTF8_MARK "新增"},{"PLOT F2","Objects",UI_UTF8_MARK "对象"}},
            {{"PLOT F1","Trace/Pan",UI_UTF8_MARK "追踪平移"},{"UP/DOWN","Curve",UI_UTF8_MARK "换曲线"}},
            {{"+/-","Zoom",UI_UTF8_MARK "缩放"},{"PLOT F3","Analysis",UI_UTF8_MARK "分析"}},
            {{"PLOT F4","Viewport",UI_UTF8_MARK "视窗"},{"SH++","Sum",UI_UTF8_MARK "求和"}},
        }
    };
    page%=3;
    disp->fillBand(0,UI_CONTENT_Y,256,UI_CONTENT_H,UI_COL_WHITE);
    drawKeymapTitle(disp,page);
    constexpr int x=8, column=124, keyW=54, actionAt=58, actionW=60;
    constexpr int y=UI_Chrome::FullRows::top, row=16;
    static_assert(x+column+actionAt+actionW<=251);
    static_assert(y+4*row+12<UI_SOFTKEY_Y-1);
    disp->draw_vline(128,y,105,UI_COL_RULE);
    for (unsigned r=0;r<5;++r) {
        for (unsigned c=0;c<2;++c) {
            const Entry &e=entries[page][r][c];
            const int left=x+column*int(c), top=y+row*int(r);
            disp->draw_text_clipped(left,top+2,keyW,8,UI_COL_INK,-1,e.key);
            disp->draw_text_clipped(left+actionAt,top,actionW,12,UI_COL_HELP,-1,
                                    ui_language_zh ? e.zh : e.en);
        }
    }
}

void drawCalcPopup(UI_Display *disp, CalcState *st, bool moving) {
    if (st->popup == POPUP_NONE) return;

    if (st->popup == POPUP_EQUATION) {
        drawEquationPopup(disp,st,moving);
    } else if (st->popup == POPUP_RECURRENCE) {
        drawRecurrence(disp,st,moving);
    } else if (st->popup==POPUP_PURGE) {
        UI_Modal::drawCard(disp,UI_TR("Delete variable?","删除变量？"),st->vars_list.items[st->popup_sel].name,
                           nullptr);
    } else if(st->popup==POPUP_INSPECT){
        drawInspectPicker(disp,st);
    } else if (st->popup == POPUP_CONFIRM) {
        if(st->popup_sel<0){
            UI_Modal::drawCard(disp,UI_TR("Delete selected entry?","删除所选历史？"),
                UI_TR("Other entries are kept","保留其他历史"),nullptr);
            return;
        }
        const bool clear=st->popup_sel==7;
        UI_Modal::drawCard(disp,clear ? UI_TR("Clear history?","清空历史？") : UI_TR("Reset CAS?","重启 CAS？"),
            clear ? UI_TR("All history entries will be lost.","全部计算历史将被清空")
                  : UI_TR("Variables and M1-L9 will be erased","变量及 M1-L9 将被清空"),
            nullptr);
    } else if (st->popup == POPUP_CAS || st->popup == POPUP_FUNC) {
        drawCardTemplates(disp,st,moving);
    } else if (st->popup == POPUP_MENU) {
        drawCardMenu(disp,st,moving);
    } else if (st->popup == POPUP_CATALOG) {
        drawCardCatalogList(disp,st,moving);
    } else if (st->popup == POPUP_VARS) {
        drawCardVariableList(disp,st,moving);
    } else if (st->popup == POPUP_RESULT_ROWS) {
        drawResultRows(disp,st,moving);
    } else if (st->popup == POPUP_PRETTY) {
        drawCardPrettyResult(disp,st);
    } else if (st->popup == POPUP_PLOT_CALC) {
        drawCardPlotAnalysis(disp,st);
    } else if (gridPopup(st->popup)) {
        drawDataPopup(disp,st,moving);
        return;
    } else if (st->popup == POPUP_CHARS) {
        if(!moving)drawCalcTabsTitle(disp,st);
        drawCardChars(disp,st,moving);
    } else if (st->popup == POPUP_PLOT_SETUP) {
        drawCardPlotSetup(disp,st,moving);
    } else if (st->popup == POPUP_NUM_SETUP || st->popup == POPUP_INTEGRAL) {
        drawCardNumericForm(disp,st,moving);
    } else if (st->popup == POPUP_JUMP_X) {
        drawCardJumpX(disp,st,moving);
    } else if (st->popup == POPUP_MODES) {
        drawModesPopup(disp,st,moving);
    }
}


} // namespace calc_internal
