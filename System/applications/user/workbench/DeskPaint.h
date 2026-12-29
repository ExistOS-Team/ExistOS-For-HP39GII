#pragma once
#include "../../../graphics/UILang.h"
#include "Desk.h"
#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"
#include "DatumChrome.h"
#include "DatumMenu.h"
#include "DatumForm.h"
#include "UI_Config.h"
#include "UIClock.h"
#include "FormDamage.h"
#include <stdio.h>

namespace study {
// Layout units are pixels. 14 + 98 + 15 = 127, including separators.
// Reserve the entire final strip for hardware softkeys, never a seventh label.
struct Paint {
    UI_Display *d;
    __attribute__((noinline)) void label(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        if (font==8 && UIFontIsLabel(text)) { font=12; y-=2; }
        d->draw_text_clipped(x,y,w,font,fg,-1,text);
    }
    __attribute__((noinline)) void center(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        if (font==8 && UIFontIsLabel(text)) { font=12; y-=2; }
        d->draw_text_centered(x,y,w,font,fg,-1,text);
    }
    __attribute__((noinline)) void bg(int x,int y,int w,int h,int shade) const {
        d->draw_rect(x,y,w,h,-1,shade);
    }
    __attribute__((noinline)) void softbar(const char *a,const char *b,const char *c,const char *e,
                 const char *f,const char *g,bool shiftCue=false,int active=-1) const {
        const char *keys[6]={a,b,c,e,f,g};
        UI_SoftBar::paint(d,keys,active,shiftCue);
    }
    __attribute__((noinline)) void aligned(int x,int y,int w,int h,const char *s,int fg=UI_COL_INK,int face=8) const {
        if(face==8&&UIFontIsLabel(s))face=12;
        d->draw_text_clipped(x,UI_Chrome::baseline(y,h,face),w,face,fg,-1,s);
    }
    __attribute__((noinline)) void title(const char *name,uint32_t hm,uint32_t dv,bool shift,const char *context="") const {
        UI_Chrome::titleStatus(d,name,context,headerStatus(hm,dv,shift));
    }
    __attribute__((noinline)) void hint(const char *text,bool error=false) const {
        UI_Chrome::descriptionBand(d,text,nullptr,error);
    }
    static const char *numberViewport(const char *value,int width,char (&buf)[42]) {
        const unsigned max=unsigned(width>6?width/6:1);
        if(strlen(value)<=max)return value;
        const unsigned n=max<sizeof(buf)?max:sizeof(buf)-1;
        memcpy(buf,value,n);buf[n-1]='>';buf[n]=0;return buf;
    }

    // Shared header/footer primitives (compiled in WorkbenchRef.cpp)
    __attribute__((noinline)) int headerStatus(uint32_t hm,uint32_t dv,bool shift) const;
    void finishFrame(const Desk &s,Error e,const char *toast) const;

    // Reference domain (WorkbenchRef.cpp)
    static const char *familyName(unsigned i);
    static const char *constantName(unsigned i);
    static const char *categoryName(unsigned i);
    static const char *compactConstantName(unsigned i);
    const char *referenceTitle(const Desk &s,char (&buf)[64]) const;
    Error quantity(const Quantity &q,bool sh,bool tabFocus=false,FormDamage::Bits damage=FormDamage::All) const;
    void constant(const Desk &s,bool sh,bool tabFocus=false,FormDamage::Bits damage=FormDamage::All) const;
    void quantityPicker(const Desk &s) const;
    void bits(const char *v,int n,int y,int fg) const;
    void bitField(const Desk &s,FormDamage::Bits damage=FormDamage::All) const;
    void floatWord(const Desk &s) const;
    void uartBaud(const Desk &s) const;
    void word(const Word &w,bool tabFocus=false,FormDamage::Bits damage=FormDamage::All) const;
    void refHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const;
    void renderRef(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const;

    // Solver, Complex & Matrix/List slot tools domain (WorkbenchSolver.cpp)
    static const char *solverTitle(const Sheet &e);
    static const char *solverContext(const Sheet &e,char (&context)[64]);
    void eqCell(int x,int y,int w,int h,const char *val,bool selected,
                const char *prefix=nullptr,bool rhs=false) const;
    void eqTrim(const char *name,const char *value,bool) const;
    void poly(const Sheet &e) const;
    void systemGrid(const Sheet &e) const;
    void eqExpr(const Sheet &e,unsigned i,int y) const;
    void numerical(const Sheet &e) const;
    void linearAnswers(const Sheet &e,bool sh) const;
    void answer(const Sheet &e) const;
    void solver(const Sheet &e,bool sh) const;
    void complexValue(const ComplexPage &f) const;
    void complexPhasor(const ComplexPage &f) const;
    void slotChoices(const CalcGrid &g,const workbook::Picker &p) const;
    void resultSlots(bool matrix) const;
    const char *slotName(bool grid,unsigned item,char (&buf)[48]) const;
    void slotHeader(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,bool sh) const;
    void slotTools(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,
                   bool sh,const char *toast,const char *result,int rr,int cc,int scroll) const;
    void solverHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const;
    void renderSolver(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const;

    // Probability & Systems/Circuits domain (WorkbenchProbSys.cpp)
    void engineeringFieldTransfers(const Desk &s,bool sh) const;
    bool moveStudioMenu(const Desk &s,int previous) const;
    bool moveSystemCursor(const Desk &s,unsigned prior) const;
    static const char *probName(const chance::Fields &f);
    static const char *probField(const chance::Fields &f,unsigned i);
    static const char *probTask(const chance::Fields &f);
    void chanceForm(const chance::Fields &f,bool sh,bool tabFocus=false,FormDamage::Bits damage=FormDamage::All) const;
    void chart(const chance::Chart &a,bool alert) const;
    void chanceAnswer(const chance::Fields &f,const chance::Chart &a) const;
    void probabilityMenu(const Desk &s) const;
    static unsigned inferenceRows(const chance::MeanInference &m);
    static unsigned inferenceFirst(const chance::MeanInference &m,unsigned rows);
    static void inferenceSource(const chance::MeanInference &m,char (&note)[48]);
    void inference(const chance::MeanInference &m,FormDamage::Bits damage=FormDamage::All) const;
    static const char *inferenceName(chance::MeanInference::Kind k);
    static const char *tailLabel(unsigned side);
    void probabilityTop(const Desk &s,bool sh,uint32_t hm,uint32_t dv) const;
    void probability(const Desk &s,bool sh,uint32_t hm,uint32_t dv) const;
    void probSysHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const;
    void renderProbSys(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const;

    bool renderRefDamage(const Desk &s,FormDamage::Bits damage,uint32_t hm,uint32_t dv) const;
    bool renderProbDamage(const Desk &s,FormDamage::Bits damage,uint32_t hm,uint32_t dv) const;
    bool renderFormDamage(const Desk &s,FormDamage::Bits damage,uint32_t hm,uint32_t dv) const {
        if(s.page==Probability)return renderProbDamage(s,damage,hm,dv);
        if(s.page==Units||s.page==Constants||s.page==Bits)return renderRefDamage(s,damage,hm,dv);
        return false;
    }

    // Same header owners as a full render, with no body layout, calculation,
    // notification/decision arming or graph-overlay invalidation.
    void clockHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const {
        if (s.page==Units || s.page==Constants || s.page==Bits) refHeader(s,hm,dv,sh);
        else if (s.page==Solver || s.page==Algebra) solverHeader(s,hm,dv,sh);
        else probSysHeader(s,hm,dv,sh);
    }
    // Zero-overhead domain router: Reference never faults Solver or ProbSys pages.
    void render(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
        if (s.page==Units || s.page==Constants || s.page==Bits) renderRef(s,hm,dv,sh,toast);
        else if (s.page==Solver || s.page==Algebra) renderSolver(s,hm,dv,sh,toast);
        else renderProbSys(s,hm,dv,sh,toast);
    }
};
} // namespace study
