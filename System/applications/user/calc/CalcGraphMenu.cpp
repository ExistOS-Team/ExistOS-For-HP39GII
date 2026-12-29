#include "CalcGraphMenu.h"
#include "../../../graphics/UILang.h"
#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"
#include <cstdio>
namespace calc_graph_menu {
const char *nativeLabel(unsigned action) {
    static const char *const en[]={"Root","Window min","Window max","Intersect",
        "Slope","Jump x","Window Setup","Value Table",
        "Integral","Box zoom","Shade area","Param a"};
    static const char *const zh[]={UI_UTF8_MARK "零点",UI_UTF8_MARK "区间最小值",UI_UTF8_MARK "区间最大值",
        UI_UTF8_MARK "交点",UI_UTF8_MARK "斜率",UI_UTF8_MARK "跳转 x",UI_UTF8_MARK "窗口设置",UI_UTF8_MARK "数表 NUM",
        UI_UTF8_MARK "定积分",UI_UTF8_MARK "框选缩放",UI_UTF8_MARK "区域填色",UI_UTF8_MARK "参数 a"};
    return action<sizeof(en)/sizeof(*en)?(ui_language_zh?zh:en)[action]:"";
}
const char *nativeDesc(unsigned action) {
    static const char *const en[]={
        "Search for root in current view",
        "Approx. lowest value in view",
        "Approx. highest value in view",
        "Search for crossing in current view",
        "Compute tangent slope dy/dx at trace",
        "Jump trace cursor to exact x value",
        "Edit plot window bounds",
        "Open exact value table (NUM)",
        "Compute signed definite integral area",
        "Drag box corner to zoom selected area",
        "Select range to shade under curve",
        "Tune local param a with live replot"
    };
    static const char *const zh[]={
        UI_UTF8_MARK "查找当前曲线在视窗内的零点",
        UI_UTF8_MARK "估计视窗内函数最小值",
        UI_UTF8_MARK "估计视窗内函数最大值",
        UI_UTF8_MARK "在当前视窗内查找交点",
        UI_UTF8_MARK "计算当前追踪点切线斜率",
        UI_UTF8_MARK "输入精确 x 值并跳转到该点",
        UI_UTF8_MARK "手动编辑视窗边界",
        UI_UTF8_MARK "打开当前函数的精确数值表",
        UI_UTF8_MARK "计算区间有符号定积分面积",
        UI_UTF8_MARK "移动对角框选局部区域放大查看",
        UI_UTF8_MARK "选取区间并对曲线下区域填色",
        UI_UTF8_MARK "交互调节动态参数 a 实时重绘"
    };
    return action<sizeof(en)/sizeof(*en)?(ui_language_zh?zh:en)[action]:"";
}
void header(UI_Display *d,const char *title,const char *object,const char *angle,bool shift,const Page *page) {
    UI_Chrome::topBar(d);
    int maxRight=shift?195:220;
    if(page&&page->count>page->visible) {
        const unsigned pNum=page->first()/page->visible+1;
        const unsigned pTot=(page->count+page->visible-1)/page->visible;
        maxRight=UI_Chrome::pagePill(d,pNum,pTot,maxRight);
    }
    char context[48];
    snprintf(context,sizeof(context),"%s%s%s",title,object&&*object?" ":"",object?object:"");
    UI_Chrome::titleStatus(d,UI_TR("Plot","绘图"),context,maxRight);
    if(shift)UI_Chrome::modifier(d,199,true);
    d->draw_text_raw(UIFontIsLabel(angle)?228:233,UIFontIsLabel(angle)?0:3,UIFontIsLabel(angle)?12:8,UI_COL_SECONDARY,-1,angle);
}
void row(UI_Display *d,const Page &p,unsigned i,const char *label) {
    const bool detail=p.visible==detailRows;
    const int y=detail?UI_Chrome::MenuRows::at(i-p.first()):UI_Chrome::FullRows::at(i-p.first());
    UI_Chrome::listRow(d,5,y,242,15,p.selected==i,char('1'+i-p.first()),label);
}
void scroll(UI_Display *d,const Page &p) {
    if(p.count<=p.visible)return;
    const bool detail=p.visible==detailRows;
    const int y=detail?UI_Chrome::MenuRows::top:UI_Chrome::FullRows::top;
    const int h=16*p.visible;
    d->drawListScroll(y,h,p.count,p.visible,p.first()>p.count-p.visible?p.count-p.visible:p.first());
}
}
