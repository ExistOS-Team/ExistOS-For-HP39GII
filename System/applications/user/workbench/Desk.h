#pragma once
#include "Programmer.h"
#include "ClockDivider.h"
#include "ReferenceState.h"
#include "../calc/CalcGrid.h"
#include "EquationSheet.h"
#include "../calc/CalcDecimal.h"
#include "../KeyChars.h"

namespace study {
enum Page : uint8_t { Closed, Units, Constants, Bits, Solver, Probability, Algebra, Engineering, EngineeringForm, Analog, Control, Systems };
enum Act : uint8_t { Wait, Leave, Paste, Matrix, List, ToClipboard, Adjust, PlotLaw, AlgebraTap, LineRead, LineWrite, OdeGraph, OdeData, FormulaSave, ClockUse };
// Plain, non-owning state, shared with the inactive VARS and grid mailboxes.
struct Desk {
    Page page;
    Error error;
    uint8_t sel,constant,chanceChoice;
    RefPicker picker;
    datum::DatumTabs tabs;
    bool const_units:1,unitFromConst:1,fromDesktop:1,contextInspect:1,phasor:1,odePhase:1;
    eng::Resume *engineeringResume;
    bool returnsToDesktop()const{return fromDesktop&&!contextInspect;}
    bool pickerOpen()const{return picker.open();}
    Quantity q;
    Word reg;
    char result[192];
    Sheet sheet;
    chance::Fields stats;
    uint8_t back;
    void selectReference(unsigned tab) {
        if(tab>2)tab=0;
        page=Page(unsigned(Units)+tab);sel=5;picker.close();unitFromConst=false;
        if(engineeringResume)engineeringResume->referenceTab=uint8_t(tab);
    }
    void openReference() {tabs.clearFocus();selectReference(engineeringResume?engineeringResume->referenceTab:0);}
    bool referenceMain()const{return page==Units||page==Constants||(page==Bits&&reg.pad==Pad::Main);}
    bool probRootTabs()const {
        return page==Probability && !stats.result &&
               ((!stats.menu && !stats.inference) || stats.menu==3);
    }
    bool hasRootTabs()const {
        if(probRootTabs())return true;
        return !pickerOpen()&&!contextInspect&&!unitFromConst&&
            (page==Engineering||(referenceMain()&&!(page==Bits&&reg.pending!=Op::None)));
    }
    unsigned rootTab()const {
        if(page==Probability)return stats.menu==3?1u:0u;
        return page==Engineering?unsigned(eng::State::electronic(sheet.engineering.menu)):unsigned(page)-unsigned(Units);
    }
    unsigned rootFocus()const {
        if(page==Probability)return stats.menu==3?unsigned(chanceChoice/2):stats.focus;
        if(page==Engineering)return eng::State::menuPos(sheet.engineering.menu)/2;
        if(page==Units)return q.focus;
        if(page==Constants)return constant; // displayed full 1/22 sequence
        return reg.row;
    }
    void switchRootTab(int direction) {
        if(page==Probability){
            if(stats.menu==3){stats.menu=0;stats.inference=false;}
            else {stats.menu=3;stats.inference=false;stats.result=false;if(chanceChoice>=5)chanceChoice=0;}
            return;
        }
        if(page==Engineering){sheet.engineering.switchTab();return;}
        selectReference(datum::DatumTabs::step(rootTab(),3,direction));
    }

    void init(bool deg=false) {
        sheet.init(deg);stats.init();page=Closed;
        const_units=true;
        q.dst=1; q.raw[0]='1'; q.fresh=true;
        reg.width=16; reg.fresh=true;
    }
};

#ifdef HP39_WORKBENCH_SPLIT
#define HP39_WB_FN
#else
#define HP39_WB_FN inline
#endif

using EngineeringField=char[16];

// Reference domain (WorkbenchRef.cpp)
HP39_WB_FN bool inspectInteger(Desk &s,const char *text);
HP39_WB_FN bool inspectFloat(Desk &s,double value);
HP39_WB_FN bool inspectUnits(Desk &s,const char *text);
HP39_WB_FN Act referenceChoice(Desk &s,RefMenu mode,unsigned i);
HP39_WB_FN Act pickerKey(Desk &s,uint32_t key);
HP39_WB_FN Act unitsKey(Desk &s,uint32_t key);
HP39_WB_FN void wordFloat(Desk &s);
HP39_WB_FN void wordField(Word &w);
HP39_WB_FN bool clockResult(const Desk &s,clock_divider::Result &out);
HP39_WB_FN void wordUart(Desk &s);
HP39_WB_FN Act wordKey(Desk &s,uint32_t key);
HP39_WB_FN bool transferConstant(Desk &s);
HP39_WB_FN Act floatKey(Desk &s,uint32_t key);
HP39_WB_FN Act handleRef(Desk &s,uint32_t key,bool repeat);

// Solver, Complex & Slot tools domain (WorkbenchSolver.cpp)
HP39_WB_FN Act solverKey(Desk &s,uint32_t key,bool shifted,const char *draft,bool (*stop)());
HP39_WB_FN void slotDefault(const CalcGrid &g,workbook::Picker &p,uint8_t &slot);
HP39_WB_FN bool slotPreview(const CalcGrid &g,const workbook::Picker &p,char (&expr)[32]);
HP39_WB_FN const char *slotIssue(const CalcGrid &g,const workbook::Picker &p);
HP39_WB_FN Act algebraKey(Desk &s,uint32_t key,bool);

// Probability & Systems/Circuits domain (WorkbenchProbSys.cpp)
HP39_WB_FN Act chanceKey(Desk &s,uint32_t key,bool shifted,bool (*stop)());
// Direct handoff entry for Data Stats -> F3 Test (Wave 3B integration hook).
HP39_WB_FN void openProbabilityTestFromData(Desk &s,unsigned kind,bool startPicker=true);
HP39_WB_FN void releaseEngineering(Desk &s);
HP39_WB_FN void openEngineering(Desk &s);
HP39_WB_FN Act openWorkspace(Desk &s,unsigned oneToSix);
HP39_WB_FN void linkedSourceFields(Desk &s);
HP39_WB_FN EngineeringField *engineeringField(Desk &s);
HP39_WB_FN void engineeringFieldChanged(Desk &s);
HP39_WB_FN Act engineeringKey(Desk &s,uint32_t key);
HP39_WB_FN Act handleDesk(Desk &s,uint32_t key,bool repeat);

inline int soft(uint32_t key) {
    static constexpr uint8_t keys[]={KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_F5,KEY_F6};
    for (int i=0;i<6;++i) if (keys[i]==key) return i+1;
    return 0;
}
inline int digit(uint32_t key) {
    static constexpr uint8_t keys[]={KEY_0,KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9};
    for (int i=0;i<10;++i) if (keys[i]==key) return i;
    return -1;
}
template<size_t N> inline Error decimal(char (&buf)[N],bool &fresh,uint32_t key) {
    if (key==KEY_BACKSPACE) {
        if (*buf) buf[fresh ? 0 : strlen(buf)-1]=0;
        fresh=false; return Error::None;
    }
    const int d=digit(key);
    if (key==KEY_NEGATIVE || key==KEY_SUBTRACTION) {
        if (fresh) { buf[0]='-';buf[1]=0;fresh=false;return Error::None; }
        char *p=strchr(buf,'e');
        if (p) ++p;
        else p=buf;
        if (*p=='-') memmove(p,p+1,strlen(p));
        else {
            if (strlen(buf)+1>=N) return Error::Full;
            memmove(p+1,p,strlen(p)+1); *p='-';
        }
        return Error::None;
    }
    if (d<0 && key!=KEY_DOT && key!=KEY_XY) return Error::None;
    if (fresh && key!=KEY_XY) buf[0]=0;
    fresh=false;
    size_t n=strlen(buf);
    if (n+1>=N) return Error::Full;
    if (key==KEY_DOT) {
        if (strchr(buf,'.') || strchr(buf,'e')) return Error::Input;
        buf[n]='.';
    } else if (key==KEY_XY) {
        if (strchr(buf,'e') || !n) return Error::Input;
        buf[n]='e';
    } else buf[n]=char('0'+d);
    buf[n+1]=0;
    return Error::None;
}
inline Act copy(Desk &s,const char *value,uint8_t back=0) {
    if (strlen(value)>=sizeof(s.result)) { s.error=Error::Full; return Wait; }
    strcpy(s.result,value);s.back=back;
    return Paste;
}
inline int gridDelta(uint32_t key,int cols=2) {
    return key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?-cols:key==KEY_DOWN?cols:0;
}
inline unsigned actionCount(Page page){return page==Bits?10:3;}
inline unsigned pickerCount(const Desk &s) {
    switch(s.picker.menu){
    case RefMenu::Units:return families[s.q.group].n;
    case RefMenu::Groups:return countOf(families);
    case RefMenu::Constants:return categoryCount(s.picker.category);
    case RefMenu::Categories:return 5;
    case RefMenu::Actions:return actionCount(s.page);
    case RefMenu::Widths:return 6;
    case RefMenu::WidthConfirm:return 4;
    case RefMenu::FloatActions:return 2;
    case RefMenu::Convert:{unsigned g,u;return constantFamily(constants[s.constant],g,u)?families[g].n:0;}
    default:return 0;
    }
}
inline void openUnitGroups(Desk &s){s.picker.show(RefMenu::Groups,s.q.group);}

inline unsigned pickerColumns(const Desk &s) {
    const auto m=s.picker.menu;
    return m==RefMenu::Groups||m==RefMenu::Constants||m==RefMenu::Categories||
           m==RefMenu::Actions||m==RefMenu::Widths||m==RefMenu::FloatActions||
           (m==RefMenu::Units&&!s.q.focus)?2:1;
}
inline unsigned pickerPer(const Desk &s){return pickerColumns(s)==2?10:5;}

inline void openUnits(Desk &s){s.picker.show(RefMenu::Units,s.q.focus?s.q.dst:s.q.src);}
inline void openConstants(Desk &s,bool all=false) {
    auto &p=s.picker;
    if(all||(p.category&&p.category!=constantCategory(s.constant)))p.category=0;
    p.show(RefMenu::Constants,p.constantRow(s.constant));
}
inline bool openConstantPreview(Desk &s) {
    const auto p=UnitPreview::constant(constants[s.constant]);
    if(p.error!=Error::None){s.error=p.error;return false;}
    const unsigned i=s.q.group==p.group&&s.q.dst!=p.source?s.q.dst:p.source?0:1;
    s.picker.show(RefMenu::Convert,i);
    return true;
}

template<class Panel>
inline Error typeExpr(Panel &e,uint32_t key,bool shifted,const char *variable="x",bool upper=false) {
    auto &text=e.expression();
    const size_t n=strlen(text);
    if (key==KEY_ALPHA) {
        if(upper&&shifted){e.alphaLock=!e.alphaLock;e.alpha=e.alphaLock;}
        else {e.alpha=!e.alpha;e.alphaLock=false;}
        return Error::None;
    }
    bool alpha=e.alpha;
    if(!e.alphaLock)e.alpha=false;
    if (key==KEY_LEFT || key==KEY_RIGHT || key==KEY_BACKSPACE) {
        e.fresh=false;
        if (key==KEY_RIGHT) { if (e.cursor<n) ++e.cursor; }
        else if (e.cursor) {
            --e.cursor;
            if (key==KEY_BACKSPACE) memmove(text+e.cursor,text+e.cursor+1,n-e.cursor);
        }
        return Error::None;
    }
    char buf[2]={0};
    const char *ins=nullptr;
    const int d=digit(key);
    if (alpha) {
        buf[0]=mapAlphaChar(key,upper&&shifted);
        if ((buf[0]>='a' && buf[0]<='z')||(upper&&buf[0]>='A'&&buf[0]<='Z')) ins=buf;
    } else if (d>=0) {
        buf[0]=char('0'+d);ins=buf;
    } else switch(key) {
    case KEY_DOT:ins=".";break;
    case KEY_PLUS:ins="+";break;
    case KEY_NEGATIVE:case KEY_SUBTRACTION:ins="-";break;
    case KEY_MULTIPLICATION:ins="*";break;
    case KEY_DIVISION:case KEY_ABC:ins="/";break;
    case KEY_X2:ins=shifted?"sqrt(":"^2";break;
    case KEY_XY:ins="^";break;
    case KEY_XTPHIN:ins=shifted?"y":variable;break;
    case KEY_VARS:ins="y";break;
    case KEY_MATH:ins="pi";break;
    case KEY_COMMA:ins="=";break;
    case KEY_SIN:ins=shifted?"asin(":"sin(";break;
    case KEY_COS:ins=shifted?"acos(":"cos(";break;
    case KEY_TAN:ins=shifted?"atan(":"tan(";break;
    case KEY_LN:ins=shifted?"exp(":"ln(";break;
    case KEY_LOG:ins=shifted?"10^(":"log10(";break;
    case KEY_LEFTBRACKET:ins="(";break;
    case KEY_RIGHTBRACKET:ins=")";break;
    default:break;
    }
    if (ins) {
        size_t k=strlen(ins);
        if (e.fresh) {
            strcpy(text,ins);e.cursor=uint8_t(k);
        } else {
            if (n+k>=sizeof(text)) return Error::Full;
            memmove(text+e.cursor+k,text+e.cursor,n-e.cursor+1);
            memcpy(text+e.cursor,ins,k);e.cursor+=uint8_t(k);
        }
        e.fresh=false;
    }
    return Error::None;
}

inline workbook::Shape shape(const CalcGrid &g,unsigned i) {
    if(i>=9)return {0,0};
    const unsigned n=g.sizes[i];
    if (!n || n==255) return {n,0};
    return g.matrix ? workbook::Shape{n/8,n%8}:workbook::Shape{n,1};
}

template<size_t N> inline Error engineeringDecimal(char (&raw)[N],bool &fresh,uint32_t key) {
    Error error=decimal(raw,fresh,key);
    if(error==Error::None&&key==KEY_BACKSPACE&&!*raw){strcpy(raw,"0");fresh=true;}
    return error;
}

inline bool numericEditKey(uint32_t key) {
    return digit(key)>=0||key==KEY_NEGATIVE||key==KEY_SUBTRACTION||key==KEY_DOT||
           key==KEY_XY||key==KEY_BACKSPACE;
}

inline bool rootTabKey(Desk &s,uint32_t key,bool repeat) {
    if(!s.hasRootTabs()){s.tabs.clearFocus();return false;}
    if(key==KEY_F6){s.tabs.clearFocus();return false;}
    if(key==KEY_VIEWS){if(!repeat)s.switchRootTab(1);return true;}
    if(s.tabs.focused){
        if(repeat)return true;
        if(key==KEY_LEFT||key==KEY_RIGHT)s.switchRootTab(key==KEY_LEFT?-1:1);
        else if(key==KEY_DOWN||key==KEY_ENTER||key==KEY_ON)s.tabs.clearFocus();
        return true;
    }
    if(s.page==Probability&&s.stats.menu==3&&key==KEY_UP&&s.chanceChoice<2){
        if(!repeat)s.tabs.focused=true;
        return true;
    }
    if(key==KEY_UP&&s.rootFocus()==0){
        if(!repeat)s.tabs.focused=true;
        return true;
    }
    return false;
}

#if !defined(HP39_WORKBENCH_SPLIT) || defined(HP39_WB_REF)
HP39_WB_FN bool inspectInteger(Desk &s,const char *text) {
    if(!text||!*text)return false;
    const bool neg=*text=='-';
    if(neg||*text=='+')++text;
    if(!*text)return false;
    uint64_t magnitude=0;
    for(;*text;++text){
        if(*text<'0'||*text>'9')return false;
        const unsigned digit=unsigned(*text-'0');
        if(magnitude>(UINT64_MAX-digit)/10)return false;
        magnitude=magnitude*10+digit;
    }
    if(neg&&magnitude>(UINT64_C(1)<<63))return false;
    Word next{};next.width=8;next.signedView=neg;
    while(next.width<64&&magnitude>(neg?next.sign():next.mask()))next.width*=2;
    next.value=(neg?-magnitude:magnitude)&next.mask();next.fresh=true;
    s.reg=next;s.page=Bits;s.contextInspect=true;s.picker.close();return true;
}
HP39_WB_FN bool inspectFloat(Desk &s,double value) {
    if(!isfinite(value))return false;
    const float f=static_cast<float>(value);Float32 bits{};
    memcpy(&bits.bits,&f,sizeof(f));if(!bits.finite())return false;
    char text[32];if(value==0&&signbit(value))strcpy(text,"-0");else calc_decimal::format(text,value,16);
    if(strlen(text)>=25)calc_decimal::format(text,value,14);
    if(strlen(text)>=25)return false;
    Word next{};next.width=32;next.fresh=true;next.pad=Pad::Float;next.fp={false,true};next.floatBits=bits.bits;
    s.reg=next;strcpy(s.result,text);s.page=Bits;s.contextInspect=true;s.picker.close();return true;
}
HP39_WB_FN bool inspectUnits(Desk &s,const char *text) {
    double value;if(!text||strlen(text)>=sizeof(s.q.raw)||!parseDecimal(text,value))return false;
    s.page=Units;s.contextInspect=true;s.q.clearAnchor();s.q.reverseEdit=false;s.q.focus=0;s.q.fresh=true;
    strcpy(s.q.raw,text);openUnitGroups(s);return true;
}
// Only short-name menus fit two columns. Compare keeps full-width numbers
// and never clips a sign/exponent in pursuit of density.
HP39_WB_FN Act pickerKey(Desk &s,uint32_t key) {
    auto &p=s.picker;const auto mode=p.menu;
    const unsigned n=pickerCount(s),per=pickerPer(s),cols=pickerColumns(s);
    if(!n){p.close();return Wait;}
    if(mode==RefMenu::WidthConfirm){
        if(key==KEY_ON||key==KEY_F6){p.close();return Wait;}
        if(key==KEY_ENTER||key==KEY_F5){
            const unsigned width=8u<<p.index;p.close();
            if(!s.reg.widthSet(width))s.error=Error::Operand;
        }
        return Wait;
    }
    if(key==KEY_ON||key==KEY_F6||(key==KEY_VARS&&(mode==RefMenu::Units||mode==RefMenu::Constants))||
        (key==KEY_SYMB&&mode==RefMenu::Groups)){
        if(mode==RefMenu::Categories&&p.fromList){p.fromList=false;openConstants(s);}
        else p.close();
        return Wait;
    }
    if(key==KEY_F3&&mode==RefMenu::Constants) {p.fromList=true;p.show(RefMenu::Categories,p.category);return Wait;}
    if(s.page==Units&&key==KEY_SYMB){openUnitGroups(s);return Wait;}
    if(s.page==Units&&key==KEY_VARS){openUnits(s);return Wait;}
    if(s.page==Constants&&key==KEY_VARS){openConstants(s,true);return Wait;}
    const int d=digit(key);
    unsigned i=p.index;
    bool accept=key==KEY_ENTER||key==KEY_F5;
    const int slot=(d>=1&&unsigned(d)<=per)?(d-1):(d==0&&per==10?9:-1);
    if(slot>=0) {
        i=(i/per)*per+unsigned(slot);
        if(i>=n)return Wait; // no numbered tile at this coordinate
        accept=true;
    }else if((key==KEY_F1||key==KEY_F2)&&n>per){
        i=datum::PageCursor::turn(i,n,per,key==KEY_F1?-1:1,cols);
    }else{
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        if(dir){
            const auto nav=datum::PageCursor::movePaged(i,n,cols,per,dir,false,false);
            if(nav.moved)i=nav.index;
        }
    }
    p.index=uint8_t(i);
    if(!accept)return Wait;
    if(mode==RefMenu::Categories) {
        p.category=uint8_t(i);p.fromList=false;
        p.show(RefMenu::Constants,p.constantRow(s.constant));return Wait;
    }
    if(mode==RefMenu::Convert||(mode==RefMenu::Units&&s.q.focus)){
        const auto src=mode==RefMenu::Convert?UnitPreview::constant(constants[s.constant]):UnitPreview::quantity(s.q);
        double v;if(src.error==Error::None&&(s.error=src.value(i,v))!=Error::None)return Wait;
    }
    p.close();
    return referenceChoice(s,mode,i);
}
HP39_WB_FN Act unitsKey(Desk &s,uint32_t key) {
    Quantity &q=s.q;
    if(key==KEY_VARS){openUnits(s);return Wait;}
    if(key==KEY_SYMB||key==KEY_F1){openUnitGroups(s);return Wait;}
    if(key==KEY_F2||key==KEY_F3){
        q.focus=key==KEY_F3?1:0;openUnits(s);return Wait;
    }
    if (key==KEY_UP || key==KEY_DOWN) {
        q.focus^=1; q.fresh=true;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) {
        const uint8_t v=q.focus?q.dst:q.src;
        s.error=q.selectUnit(cycle(v,key==KEY_LEFT?-1:1,families[q.group].n));
    } else if(key==KEY_NUM||key==KEY_F4) {
        s.error=q.advance(true);
    } else if (key==KEY_F5 || key==KEY_ENTER) {
        char x[32];
        s.error=q.reverseEdit?q.sourceText(x):q.answer(x);
        if (s.error!=Error::None) return Wait;
        return copy(s,x);
    } else {
        const bool editing=digit(key)>=0||key==KEY_BACKSPACE||key==KEY_NEGATIVE||
            key==KEY_SUBTRACTION||key==KEY_DOT||key==KEY_XY;
        if(!editing)return Wait;
        const bool wantRev=q.focus==1;
        // A fresh replace or erase doesn't consume previous digits,
        // so an invalid/out-of-range old conversion cannot block recovery.
        // Exponent append and non-fresh edits still materialize the exact
        // displayed operand before any mutation.
        const bool needMat=(wantRev?!q.reverseEdit:(q.chained||q.reverseEdit))&&(!q.fresh||key==KEY_XY);
        if(needMat) {
            // Materialize only on a successful real edit; cancellation and
            // failed edits retain the untouched original quantity.
            char current[32],trial[sizeof(q.raw)];bool fresh=q.fresh;
            s.error=wantRev?q.answer(current):q.sourceText(current);
            if(s.error!=Error::None)return Wait;
            if(strlen(current)>=sizeof(trial)){s.error=Error::Full;return Wait;}
            strcpy(trial,current);s.error=decimal(trial,fresh,key);
            if(s.error==Error::None){strcpy(q.raw,trial);q.fresh=fresh;q.clearAnchor();q.reverseEdit=wantRev;}
        } else {
            char trial[sizeof(q.raw)];bool fresh=q.fresh;
            if(wantRev&&!q.reverseEdit){trial[0]=0;fresh=true;}else strcpy(trial,q.raw);
            s.error=decimal(trial,fresh,key);
            if(s.error==Error::None){strcpy(q.raw,trial);q.fresh=fresh;q.clearAnchor();q.reverseEdit=wantRev;}
        }
    }
    return Wait;
}
HP39_WB_FN void wordFloat(Desk &s) {
    auto &w=s.reg;
    if(w.pending!=Op::None){s.error=Error::Operand;return;}
    if(w.value>UINT32_MAX){s.error=Error::Width;return;}
    w.pad=Pad::Float;w.fp={true,true};w.floatBits=uint32_t(w.value);w.fresh=true;strcpy(s.result,"0");
}
HP39_WB_FN void wordField(Word &w) {
    w.pad=Pad::Field;w.field={uint8_t(w.width-1),0,0};w.fieldValue=0;w.fresh=true;
}
HP39_WB_FN bool clockResult(const Desk &s,clock_divider::Result &out){
    double clk,hz,psc,duty;
    const bool timer=s.reg.pad==Pad::Timer;
    if(!parseDecimal(s.result,clk)||!parseDecimal(s.result+(timer?32:16),hz))return false;
    if(!timer)return clock_divider::uart(clk,hz,s.reg.field.focus!=0,out);
    return parseDecimal(s.result+48,psc)&&parseDecimal(s.result+64,duty)&&clock_divider::timer(clk,hz,psc,duty,out);
}
HP39_WB_FN void wordUart(Desk &s) {
    auto &w=s.reg;
    if(w.pending!=Op::None){s.error=Error::Operand;return;}
    w.pad=Pad::Uart;w.field={0,4,0};w.fresh=true;
    strcpy(s.result,"72");
    strcpy(s.result+16,"115200");strcpy(s.result+32,"1000");strcpy(s.result+48,"72");strcpy(s.result+64,"25");
}
HP39_WB_FN Act wordKey(Desk &s,uint32_t key) {
    Word &w=s.reg;
    int d=digit(key);
    const int f=soft(key);
    if(w.pad==Pad::Uart||w.pad==Pad::Timer) {
        static constexpr unsigned bauds[]={9600,19200,38400,57600,115200,230400,460800,921600,1000000,2000000};
        const bool timer=w.pad==Pad::Timer;
        const unsigned idx=w.field.high;
        char *dst=s.result+16*(timer&&idx?idx+1:idx);
        if(key==KEY_F6){w.pad=Pad::Main;w.fresh=true;return Wait;}
        if(key==KEY_ON){strcpy(dst,"0");w.fresh=true;return Wait;}
        if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){w.field.high=uint8_t(cycle(idx,key==KEY_UP?-1:1,timer?4:2));w.fresh=true;return Wait;}
        if(key==KEY_F3){w.pad=timer?Pad::Uart:Pad::Timer;w.field.high=0;w.fresh=true;s.error=Error::None;return Wait;}
        if(!timer&&key==KEY_F1){
            w.field.low=uint8_t((w.field.low+1)%countOf(bauds));snprintf(s.result+16,16,"%u",bauds[w.field.low]);
            w.field.high=1;w.fresh=true;return Wait;
        }
        if(!timer&&key==KEY_F2){w.field.focus^=1;return Wait;}
        // The five 16-byte drafts share s.result. Never replace them with a
        // computed divider: Calc can decline insertion (e.g. a full line).
        if(key==KEY_F5)return ClockUse;
        char field[16];memcpy(field,dst,15);field[15]=0;
        bool fresh=w.fresh;s.error=decimal(field,fresh,key);
        if(s.error==Error::None){strcpy(dst,field);w.fresh=fresh;}return Wait;
    }
    // Field edit owns its own bounds and staging word. It opens only when no
    // binary operation is pending. Register value is never changed until
    // explicit Extract or Set; Back discards the staging value.
    if(w.pad==Pad::Field) {
        auto &hi=w.field.high;auto &lo=w.field.low;auto &focus=w.field.focus;
        if(key==KEY_F6){w.pad=Pad::Main;w.fresh=true;return Wait;}
        if(key==KEY_ON){if(focus==0)hi=0;else if(focus==1)lo=0;else w.fieldValue=0;w.fresh=true;return Wait;}
        if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER) {
            focus=cycle(focus,key==KEY_UP?-1:1,3);w.fresh=true;return Wait;
        }
        if(key==KEY_F1||key==KEY_F2) {
            uint64_t n;if(!w.readField(hi,lo,n)){s.error=Error::Input;return Wait;}
            if(key==KEY_F1){w.value=n;w.pad=Pad::Main;w.fresh=true;}
            else {w.fieldValue=n;focus=2;w.fresh=true;}
            return Wait;
        }
        if(key==KEY_F5) {
            if(!w.fieldBounds()){s.error=Error::Input;return Wait;}
            if(!w.writeField(hi,lo,w.fieldValue)){s.error=Error::Width;return Wait;}
            w.pad=Pad::Main;w.fresh=true;return Wait;
        }
        if((key==KEY_LEFT||key==KEY_RIGHT)&&focus<2) {
            int n=(focus?lo:hi)+(key==KEY_LEFT?-1:1);
            if(n>=0&&n<w.width){if(focus)lo=n;else hi=n;}
            w.fresh=true;return Wait;
        }
        if(d>=0||key==KEY_BACKSPACE) {
            uint64_t v=focus==0?hi:focus==1?lo:w.fieldValue;
            if(key==KEY_BACKSPACE)v=w.fresh?0:v/10;
            else {
                if(w.fresh)v=0;
                if(v>(UINT64_MAX-unsigned(d))/10){s.error=Error::Width;return Wait;}
                v=v*10+unsigned(d);
            }
            if(focus==0){if(v>=w.width){s.error=Error::Width;return Wait;}hi=uint8_t(v);}
            else if(focus==1){if(v>=w.width){s.error=Error::Width;return Wait;}lo=uint8_t(v);}
            else {if(v>w.mask()){s.error=Error::Width;return Wait;}w.fieldValue=v;}
            w.fresh=false;
        }
        return Wait;
    }
    if (w.pad==Pad::Hex && f) {
        w.pad=Pad::Main; d=f+9;
    } else if (w.row==1&&key!=KEY_MATH) {
        const char hex=mapAlphaChar(key,true);
        if (hex>='A' && hex<='F') d=10+(hex-'A');
    }
    w.pad=Pad::Main;
    if (d>=0) s.error=w.digit(unsigned(d));
    else if (key==KEY_UP || key==KEY_DOWN) {
        w.row=cycle(w.row,key==KEY_UP ? -1 : 1,4);
        w.fresh=true; w.negZero=false;
    } else if (key==KEY_LEFT || key==KEY_RIGHT) s.error=w.unary(key==KEY_LEFT ? '<' : '>');
    else if (key==KEY_NEGATIVE) s.error=w.unary('-');
    else if (key==KEY_BACKSPACE) w.erase();
    else if (key==KEY_PLUS) s.error=w.queue(Op::Add);
    else if (key==KEY_SUBTRACTION) s.error=w.queue(Op::Sub);
    else if (key==KEY_MULTIPLICATION) s.error=w.queue(Op::Mul);
    else if (key==KEY_DIVISION) s.error=w.queue(Op::Div);
    else if (f==1 || f==2 || f==3 || f==4 || key==KEY_NUM) {
        if(w.pending!=Op::None&&!(f==4&&w.row==1)){s.error=Error::Operand;return Wait;}
        if(f==1)s.picker.show(RefMenu::Widths,w.width==8?0:w.width==16?1:w.width==32?2:3);
        else if(f==2)s.picker.show(RefMenu::Actions,0);
        else if(f==4){if(w.row==1)w.pad=Pad::Hex;else wordFloat(s);}
        else wordUart(s);
    } else if (key==KEY_ALPHA) {
        if (w.row!=1) { w.row=1; w.fresh=true; w.negZero=false; }
        w.pad=Pad::Hex;
    } else if (f==5 || key==KEY_ENTER) {
        if (w.pending!=Op::None) s.error=w.finish();
        else {
            char value[65];
            w.text(0,value);
            return copy(s,value);
        }
    }
    return Wait;
}


HP39_WB_FN bool transferConstant(Desk &s) {
    const auto &c=constants[s.constant];
    unsigned group,unit;
    if (!constantFamily(c,group,unit)||strlen(c.display)>=sizeof(s.q.raw)) return false;
    const unsigned dst=s.q.group==group && s.q.dst<families[group].n && s.q.dst!=unit?
        s.q.dst:(unit==0?1:0);
    s.q.clearAnchor();
    s.q.reverseEdit=false;
    strcpy(s.q.raw,c.display);
    s.q.group=uint8_t(group);s.q.src=uint8_t(unit);s.q.dst=uint8_t(dst);
    s.q.focus=1;s.q.fresh=true;s.q.fromConstant=s.constant+1;
    s.unitFromConst=true;s.page=Units;
    return true;
}
HP39_WB_FN Act referenceChoice(Desk &s,RefMenu mode,unsigned i) {
    if(mode==RefMenu::Units){s.error=s.q.selectUnit(i);return Wait;}
    if(mode==RefMenu::Groups){s.error=s.q.selectGroup(i);return Wait;}
    if(mode==RefMenu::Constants){s.constant=uint8_t(categoryIndex(s.picker.category,i));return Wait;}
    if(mode==RefMenu::Convert){
        if(!transferConstant(s))s.error=Error::Operand;
        else {s.q.dst=uint8_t(i);if(s.engineeringResume)s.engineeringResume->referenceTab=0;}
        return Wait;
    }
    if(mode==RefMenu::Widths){
        auto &w=s.reg;
        if(w.pending!=Op::None){s.error=Error::Operand;return Wait;}
        if(i>=4){w.signedView=i==4;w.fresh=true;w.negZero=false;return Wait;}
        const unsigned width=8u<<i;
        if(w.widthLoses(width)){s.picker.show(RefMenu::WidthConfirm,i);return Wait;}
        if(!w.widthSet(width))s.error=Error::Operand;
        return Wait;
    }
    if(mode==RefMenu::FloatActions){
        auto &w=s.reg;Float32 f{uint32_t(w.floatBits)};
        if(!w.fp.valid){s.error=Error::Input;return Wait;}
        if(i==0){f.reverse();w.floatBits=f.bits;w.fp.hex=1;w.fresh=true;}
        else {
            if(w.width<32)w.widthSet(32);
            w.value=f.bits;w.row=1;w.pad=Pad::Main;w.fresh=true;w.negZero=false;
        }
        return Wait;
    }
    if(mode!=RefMenu::Actions)return Wait;
    if(s.page==Units) {
        if(i==0) {
            s.error=s.q.materialize();
            if(s.error==Error::None){const auto t=s.q.src;s.q.src=s.q.dst;s.q.dst=t;s.q.fresh=true;}
        }else s.error=s.q.advance(i==2);
        return Wait;
    }
    if(s.page==Constants) {
        if(i==2){s.constant=0;return Wait;}
        char buf[64];
        if(!formatConstant(constants[s.constant],i==0,i==1&&s.const_units,buf,sizeof(buf))){s.error=Error::Full;return Wait;}
        return copy(s,buf);
    }
    auto &w=s.reg;
    if(i<3)s.error=w.queue(i==0?Op::And:i==1?Op::Or:Op::Xor);
    else if(i==3)s.error=w.unary('~');
    else if(i==4){if(w.width>8&&!w.reverseBytes())s.error=Error::Operand;}
    else if(i==5||i==6){if(w.pending!=Op::None)s.error=Error::Operand;else if(i==5)wordField(w);else wordFloat(s);}
    else if(i==7||i==8)s.error=w.unary(i==7?'<':'>');
    else if(i==9){char value[65];w.text(w.row,value);strcpy(s.result,value);return ToClipboard;}
    return Wait;
}
HP39_WB_FN Act floatKey(Desk &s,uint32_t key) {
    auto &w=s.reg;Float32 f{uint32_t(w.floatBits)};
    if(w.pad==Pad::FloatHex){int hex=soft(key);if(key==KEY_ON){w.pad=Pad::Float;return Wait;}if(hex){unsigned d=hex+9;uint32_t x=w.fresh?0:f.bits;if(x>0x0fffffffu){s.error=Error::Width;return Wait;}w.floatBits=(x<<4)|d;w.fresh=false;w.fp.valid=1;w.pad=Pad::Float;}return Wait;}
    if(key==KEY_F6){w.pad=Pad::Main;w.fresh=true;return Wait;}
    if(key==KEY_F1){if(!w.fp.hex)return Wait;w.fp.hex=0;w.fresh=true;if(!f.finite())strcpy(s.result,f.nan()?"NaN":f.sign()?"-inf":"+inf");else if(f.zero()&&f.sign())strcpy(s.result,"-0");else {char buf[32];calc_decimal::format(buf,f.value(),9);strcpy(s.result,buf);}w.fp.valid=1;return Wait;}
    if(key==KEY_F2){if(!w.fp.valid){s.error=Error::Input;return Wait;}w.fp.hex=1;w.fresh=true;return Wait;}
    if(key==KEY_F3){s.picker.show(RefMenu::FloatActions,0);return Wait;}
    if(key==KEY_F4&&w.fp.hex){w.pad=Pad::FloatHex;return Wait;}
    // Transfer is explicit; merely viewing or backing out never changes
    // the integer register. NaN/Inf are valid *bits*, not valid Calc numbers.
    if(key==KEY_NUM){
        if(!w.fp.valid){s.error=Error::Input;return Wait;}
        if(w.width<32)w.widthSet(32);
        w.value=f.bits;w.row=1;w.pad=Pad::Main;w.fresh=true;w.negZero=false;return Wait;
    }
    if(key==KEY_F5||key==KEY_ENTER){if(!w.fp.valid){s.error=Error::Input;return Wait;}if(!f.finite()){s.error=Error::Undefined;return Wait;}char buf[32];if(f.zero()&&f.sign())strcpy(buf,"-0");else calc_decimal::format(buf,f.value(),9);return copy(s,buf);}
    if(key==KEY_ON){w.floatBits=0;strcpy(s.result,"0");w.fresh=true;w.fp.valid=1;return Wait;}
    if(w.fp.hex){int d=digit(key);if(d<0){char hex=mapAlphaChar(key,true);if(hex>='A'&&hex<='F')d=10+hex-'A';}
        if(d>=0){uint32_t x=w.fresh?0:f.bits;if(x>0x0fffffffu){s.error=Error::Width;return Wait;}w.floatBits=(x<<4)|unsigned(d);w.fresh=false;w.fp.valid=1;}
        else if(key==KEY_BACKSPACE){w.floatBits=w.fresh?0:f.bits>>4;w.fresh=false;w.fp.valid=1;}
    }else if(numericEditKey(key)){
        char trial[25];if(strlen(s.result)>=sizeof(trial)){s.error=Error::Full;return Wait;}
        strcpy(trial,s.result);bool fresh=w.fresh;s.error=decimal(trial,fresh,key);
        if(s.error==Error::None){
            if(!*trial)strcpy(trial,"0");
            strcpy(s.result,trial);w.fresh=fresh;w.fp.valid=Float32::encode(s.result,f);
            if(w.fp.valid)w.floatBits=f.bits;
        }
    }
    return Wait;
}
// Shared top-level navigation only. The content keeps its native edit
// keys; context inspectors, nested forms, and pending operands never switch.
HP39_WB_FN Act handleRef(Desk &s,uint32_t key,bool repeat) {
    if(key==KEY_VIEWS&&!s.hasRootTabs())return Wait;
    s.error=Error::None;
    if (repeat && key!=KEY_LEFT && key!=KEY_RIGHT && key!=KEY_UP &&
        key!=KEY_DOWN && key!=KEY_BACKSPACE) return Wait;
    if (key==KEY_APPS) {s.tabs.clearFocus();s.picker.close();return Leave;}
    if(rootTabKey(s,key,repeat))return Wait;
    if(s.contextInspect) {
        if((key==KEY_F6&&!(s.page==Bits&&(s.pickerOpen()||s.reg.pad==Pad::Hex||s.reg.pad==Pad::FloatHex)))||
           (key==KEY_ON&&s.pickerOpen()&&s.page!=Bits))return Leave;
    }
    if(s.pickerOpen())return pickerKey(s,key);
    if(s.page==Bits&&(s.reg.pad==Pad::Uart||s.reg.pad==Pad::Timer))return wordKey(s,key);
    if(s.page==Bits&&(s.reg.pad==Pad::Float||s.reg.pad==Pad::FloatHex))return floatKey(s,key);
    if(s.page==Bits&&s.reg.pad==Pad::Field)return wordKey(s,key);
    if(s.referenceMain()) {
        if(key==KEY_MATH){s.picker.show(RefMenu::Actions,0);return Wait;}
        if(s.page==Constants){
            if(key==KEY_F1){openConstants(s);return Wait;}
            if(key==KEY_F2){s.picker.fromList=false;s.picker.show(RefMenu::Categories,s.picker.category);return Wait;}
            if(key==KEY_F3){openConstantPreview(s);return Wait;}
            if(key==KEY_F4){s.const_units=!s.const_units;return Wait;}
        }
        if(key==KEY_ON) {
            if(s.page==Units){
                s.q.raw[0]=0;s.q.clearAnchor();s.q.fresh=true;
                // ON clears the selected source/result draft. A previous
                // reverse edit must not require materializing a blank result
                // before a new source digit can be entered.
                s.q.reverseEdit=s.q.focus!=0;
            }
            else if(s.page==Bits){if(s.reg.pending!=Op::None)s.reg.cancel();else{s.reg.value=0;s.reg.negZero=false;s.reg.fresh=true;}}
            return Wait;
        }
    }
    const bool digitF=s.page==Bits && s.reg.pad!=Pad::Main;
    if(key==KEY_ON&&s.page!=Bits)return Wait;
    if (key==KEY_ON || (key==KEY_F6 && !digitF)) {
        if (s.page==Bits && s.reg.pad!=Pad::Main) s.reg.pad=Pad::Main;
        else if (s.page==Bits && s.reg.pending!=Op::None) s.reg.cancel();
        else if(s.contextInspect) return Leave;
        else if (s.page==Units&&s.unitFromConst) {s.unitFromConst=false;s.page=Constants;if(s.engineeringResume)s.engineeringResume->referenceTab=1;}
        else return Leave;
        return Wait;
    }
    if (s.page==Units) return unitsKey(s,key);
    if (s.page==Bits) return wordKey(s,key);
    if (s.page==Constants) {
        if(key==KEY_VARS){openConstants(s,true);return Wait;}
        uint8_t &i=s.constant;
        int step=0;
        if (key==KEY_UP) step=-1;
        else if (key==KEY_DOWN) step=1;
        else if (key==KEY_LEFT) step=-4;
        else if (key==KEY_RIGHT) step=4;
        else if (key==KEY_ENTER || key==KEY_F5) {
            char buf[64];
            if (!formatConstant(constants[i],true,s.const_units,buf,sizeof(buf))) {
                s.error=Error::Full; return Wait;
            }
            return copy(s,buf);
        }
        if (step) i=cycle(i,step,countOf(constants));
    }
    return Wait;
}
#endif

#if !defined(HP39_WORKBENCH_SPLIT) || defined(HP39_WB_SOLVER)
HP39_WB_FN Act solverKey(Desk &s,uint32_t key,bool shifted,const char *draft,bool (*stop)()) {
    auto &e=s.sheet;
    e.why=Issue::OK;
    const bool up=key==KEY_UP || key==KEY_LEFT;
    const bool down=key==KEY_DOWN || key==KEY_RIGHT;
    if(e.modeMenu) {
        // 6 merged modes on 1 single 2x5 page (4=Formula keeps test/audit slot stable, 5=Nonlinear 2/3).
        const int n=digit(key);
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        if(dir){
            const auto nav=datum::PageCursor::movePaged(e.pick,6,2,10,dir,false,false);
            if(nav.moved)e.pick=uint8_t(nav.index);
            return Wait;
        }
        if((n>=1&&n<=6)||key==KEY_ENTER||key==KEY_F5) {
            static const Mode modes[]={Mode::Poly,Mode::Lines,Mode::Single,Mode::Formula,Mode::Pair,Mode::Ode};
            const unsigned choice=n>=1?unsigned(n-1):e.pick;
            if((choice==3||choice==5)&&!e.formula){e.why=Issue::Number;return Wait;}
            e.mode=modes[choice];e.modeMenu=false;e.edit();
            if(e.mode==Mode::Formula&&e.formula&&!e.formula->n)e.formula->scan();
            e.move(0);
        }
        return Wait;
    }
    if(e.mode==Mode::Formula&&e.formula&&e.formula->focus){
        auto &f=*e.formula;const int n=digit(key);
        if(f.focus==5){
            // Dedicated F3 Bounds / Seed modal (lo / hi / seed + Auto toggle).
            if(key==KEY_F1){f.autoRange=!f.autoRange;return Wait;}
            if(key==KEY_F5){f.focus=0;e.move(e.field<e.count()?e.field:0);return Wait;}
            if(key==KEY_ON){f.limits[e.pick][0]=0;e.fresh=true;return Wait;}
            if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){
                e.pick=uint8_t(cycle(e.pick,(key==KEY_UP)?-1:1,3));e.fresh=true;return Wait;
            }
            char before[16];strcpy(before,f.limits[e.pick]);
            s.error=decimal(f.limits[e.pick],e.fresh,key);
            if(s.error==Error::None&&e.pick<2&&strcmp(before,f.limits[e.pick]))f.autoRange=false;
            return Wait;
        }
        if(f.focus==4){if(key==KEY_F5||key==KEY_ENTER)return FormulaSave;return Wait;}
        if(f.focus==3){
            const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
            if(dir){
                const auto nav=datum::PageCursor::movePaged(e.pick,f.favorites.count,1,5,dir,false,false);
                if(nav.moved)e.pick=uint8_t(nav.index);
            }
            else if(n>=1&&unsigned(n)<=f.favorites.count){e.pick=uint8_t(n-1);if(*f.favorites.slot[e.pick]&&f.loadFavorite(e.pick))e.move(1);}
            else if(key==KEY_F5||key==KEY_ENTER){if(!f.loadFavorite(e.pick))e.why=Issue::NoDraft;else e.move(1);}
            else if(key==KEY_F2){
                if(f.favorites.blocked||!FormulaFavorites::valid(f.raw)||!f.scan())e.why=Issue::Parse;
                else if(*f.favorites.slot[e.pick]&&strcmp(f.favorites.slot[e.pick],f.raw))f.focus=4;
                else return FormulaSave;
            }
            return Wait;
        }
        const unsigned count=f.focus==1?5:6;
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        if(dir){
            const auto nav=datum::PageCursor::movePaged(e.pick,count,2,10,dir,false,false);
            if(nav.moved)e.pick=uint8_t(nav.index);
            return Wait;
        }
        if((n>=1&&unsigned(n)<=count)||key==KEY_ENTER||key==KEY_F5){
            const unsigned i=n>=1?unsigned(n-1):e.pick;
            if(f.focus==1){e.cursor=i;f.focus=i==4?3:2;e.pick=0;}
            else {if(!f.load(e.cursor*6+i)){e.why=Issue::Parse;return Wait;}e.move(1);}
        }
        return Wait;
    }
    if(key==KEY_ON&&!e.display&&!e.importingLines()){
        if(e.editingExpr()){e.expression()[0]=0;if(e.mode==Mode::Formula&&e.formula)e.formula->fieldsCurrent=false;}
        else if(e.mode==Mode::Poly||e.mode==Mode::Lines)strcpy(e.number(),"0");
        else e.number()[0]=0;
        if(e.mode==Mode::Lines)e.lineSource|=128;e.move(e.field);return Wait;
    }
    if(!e.display&&!e.importingLines()&&key==KEY_F1){
        e.modeMenu=true;e.alpha=e.alphaLock=false;e.pick=e.mode==Mode::Formula?3:(e.mode==Mode::Pair||e.mode==Mode::Triple)?4:e.mode==Mode::Ode?5:unsigned(e.mode);return Wait;
    }
    if(!e.display&&e.formula&&key==KEY_F2&&e.mode==Mode::Pair) {
        if(shifted&&e.editingExpr()){e.fromDraft(draft);return Wait;}
        e.mode=Mode::Triple;e.move(0);return Wait;
    }
    if(!e.display&&e.extended()&&e.formula){
        if(key==KEY_F2) {
            if(e.mode==Mode::Triple){
                if(shifted&&e.editingExpr()){e.fromDraft(draft);return Wait;}
                e.mode=Mode::Pair;e.move(0);
            }
            else {e.formula->extra.second=!e.formula->extra.second;e.move(0);}
        } else if(key==KEY_F5)e.solve(stop);
        else if(key==KEY_F3){if(e.editingExpr())e.expression()[0]=0;else e.number()[0]=0;e.move(e.field);}
        else if(key==KEY_ENTER||key==KEY_UP||key==KEY_DOWN||(!e.editingExpr()&&(key==KEY_LEFT||key==KEY_RIGHT)))e.move(int(e.field)+(up?-1:1));
        else if(e.editingExpr())s.error=typeExpr(e,key,shifted);
        else s.error=decimal(e.number(),e.fresh,key);
        return Wait;
    }
    if(e.mode==Mode::Formula&&!e.display&&e.formula) {
        auto &f=*e.formula;
        if(key==KEY_F2) {
            if(shifted){
                if(f.favorites.blocked||!FormulaFavorites::valid(f.raw)||!f.scan())e.why=Issue::Parse;
                else {
                    unsigned slot=0;
                    for(unsigned i=0;i<f.favorites.count;++i)if(!*f.favorites.slot[i]){slot=i;break;}
                    e.pick=uint8_t(slot);
                    if(*f.favorites.slot[slot]&&strcmp(f.favorites.slot[slot],f.raw))f.focus=4;
                    else return FormulaSave;
                }
                return Wait;
            }
            if(!f.scan()){e.why=Issue::Parse;return Wait;}
            e.move(e.field?0:1);
        } else if(key==KEY_F5) {
            if(!e.field){if(!f.scan())e.why=Issue::Parse;else e.move(1);}
            else e.solve(stop); // F4 selects the target; editing known quantities must not change it.
        } else if(key==KEY_F4&&!shifted) {
            if(!e.field){f.focus=1;f.favoriteDirect=false;e.pick=0;}else if(e.field<=f.n)f.unknown=e.field-1;
        } else if(key==KEY_F3) {
            if(shifted){f.focus=3;f.favoriteDirect=true;e.pick=0;}
            else {f.focus=5;e.pick=f.autoRange?2:0;e.fresh=true;}
        } else if(key==KEY_ENTER||key==KEY_UP||key==KEY_DOWN||
                 (e.field&&(key==KEY_LEFT||key==KEY_RIGHT))) {
            if(!e.field&&!f.scan()){e.why=Issue::Parse;return Wait;}
            e.move(int(e.field)+(up?-1:1));
        } else if(!e.field){s.error=typeExpr(e,key,shifted,"x",true);f.scan();}
        else if(e.field<=f.n&&e.field-1==f.unknown) { /* The target is not a known input. */ }
        else s.error=decimal(e.number(),e.fresh,key);
        return Wait;
    }
    if(e.importingLines()) {
        if(e.cursor==2)return Wait; // the worker owns the mailbox
        if(key==KEY_F6||key==KEY_ON){e.cursor=0;return Wait;}
        if(shifted)return Wait;
        if(e.cursor>=3) {
            if(e.cursor==6&&(key==KEY_F5||key==KEY_ENTER))return LineWrite;
            if(e.cursor==4&&(key==KEY_F5||key==KEY_ENTER)) {
                auto &d=e.lineImport;
                memcpy(e.system,d.system,sizeof(e.system));e.dim=d.dim;e.lineSource=d.source;
                e.edit();e.move(0);
            }
        } else {
            int n=digit(key);
            if(n>=1&&n<=9){e.pick=uint8_t(n-1);return LineRead;}
            if(key==KEY_F4){e.cursor=5;return Wait;}
            const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
            if(dir){
                const auto nav=datum::PageCursor::movePaged(e.pick,9,2,10,dir,false,false);
                if(nav.moved)e.pick=uint8_t(nav.index);
            }
            else if(key==KEY_F5||key==KEY_ENTER)return LineRead;
        }
        return Wait;
    }
    if(e.display&&e.mode==Mode::Ode&&e.formula){
        auto &f=e.formula->extra;
        if(f.tableMode){
            if(up||down)f.row=uint8_t(cycle(f.row,up?-1:1,f.rows));
            else if(key==KEY_F2&&f.phaseOK)return OdeData;
            else if(key==KEY_F3){
                const double row[]={f.samples[0][f.row],f.samples[1][f.row],f.samples[2][f.row]};
                if(!transfer::numbers(s.result,row,f.phaseOK?3:2))s.error=Error::Undefined;
                else return ToClipboard;
            }
            else if(key==KEY_F4||(key==KEY_F5&&f.phaseOK)){s.odePhase=key==KEY_F5;return OdeGraph;}
            else if(key==KEY_F1)f.tableMode=false;
            return Wait;
        }
        if(key==KEY_F4&&f.rows){f.tableMode=true;f.row=0;return Wait;}
    }
    if (e.display) {
        if(e.mode==Mode::Lines) {
            if(e.checkingLines()) {
                if(up||down||key==KEY_F2||key==KEY_F3)
                    e.cursor=uint8_t(1+cycle(e.cursor-1,(up||key==KEY_F2)?-1:1,e.out.n));
                else if(key==KEY_F1) {e.cursor=0;e.edit();}
                else if(key==KEY_MATH||key==KEY_F5||key==KEY_ENTER)e.cursor=0;
                return Wait;
            }
            if(key==KEY_F3||key==KEY_MATH) {e.cursor=1;return Wait;}
            // A failed substitution cannot be imported as a verified result.
            // Keep the full original data and permit viewing the diagnostic.
            if(e.out.limited&&(key==KEY_F4||key==KEY_F5||key==KEY_ENTER))return Wait;
            if((shifted&&key==KEY_F4)||key==KEY_F5||key==KEY_ENTER) {
                if(!e.vector(s.result)){s.error=Error::Undefined;return Wait;}
                s.back=0;return key==KEY_F4?ToClipboard:Paste;
            }
        }
        if (up || down || key==KEY_F2 || key==KEY_F3)
            e.pick=cycle(e.pick,(up || key==KEY_F2)?-1:1,e.out.n);
        else if (key==KEY_F1) e.edit();
        else if (key==KEY_F4 || key==KEY_F5 || key==KEY_ENTER) {
            char value[68];
            e.component(value,e.pick);
            copy(s,value);
            return key==KEY_F4 ? ToClipboard : Paste;
        }
        return Wait;
    }
    if(e.mode==Mode::Lines&&!shifted&&(key==KEY_VARS||key==KEY_F3)){e.cursor=1;e.pick=0;return Wait;}
    if (key!=KEY_ALPHA && (!e.editingExpr() || soft(key) || key==KEY_ENTER)) e.alpha=false;
    if (key==KEY_F1) {
        e.mode=Mode(cycle(unsigned(e.mode),shifted?-1:1,4));e.move(0);
    } else if (key==KEY_F2) {
        int k=shifted?-1:1;
        if (e.mode==Mode::Poly) { e.degree=uint8_t(2+cycle(e.degree-2,k,5));e.move(0); }
        else if (e.mode==Mode::Lines) { e.dim=uint8_t(2+cycle(e.dim-2,k,3));e.lineSource|=128;e.move(0); }
        else if (e.editingExpr()) e.fromDraft(draft);
        else e.move(0);
    } else if (key==KEY_F3) {
        if (e.editingExpr()) e.expression()[0]=0;
        else {if(e.mode==Mode::Poly||e.mode==Mode::Lines)strcpy(e.number(),"0");else e.number()[0]=0;if(e.mode==Mode::Lines)e.lineSource|=128;}
        e.move(e.field);
    } else if (key==KEY_F4) {
        e.why=e.symbolic(s.result,sizeof(s.result));
        if (e.why==Issue::OK) { s.back=0;return ToClipboard; }
    } else if (key==KEY_F5 || (key==KEY_ENTER && (shifted || e.field+1u==e.count()))) {
        e.solve(stop);
    } else if (key==KEY_ENTER) e.move(e.field+1);
    else if (key==KEY_UP || key==KEY_DOWN ||
            (!e.editingExpr() && (key==KEY_LEFT || key==KEY_RIGHT))) {
        int step=e.mode==Mode::Lines && (key==KEY_UP || key==KEY_DOWN) ? e.dim+1 : 1;
        e.move(int(e.field)+(up?-step:step));
    } else if (e.editingExpr()) s.error=typeExpr(e,key,shifted);
    else {
        char previous[16];strcpy(previous,e.number());
        s.error=decimal(e.number(),e.fresh,key);
        if(key==KEY_BACKSPACE&&(e.mode==Mode::Poly||e.mode==Mode::Lines)&&!*e.number()){strcpy(e.number(),"0");e.fresh=true;}
        if(e.mode==Mode::Lines&&strcmp(previous,e.number()))e.lineSource|=128;
    }
    return Wait;
}


HP39_WB_FN void slotDefault(const CalcGrid &g,workbook::Picker &p,uint8_t &slot){
    const auto &op=p.choice(g.matrix);
    if(!op.two()||p.b(slot)>=9||g.sizes[p.b(slot)])return;
    const unsigned a=p.a(slot);
    for(unsigned j=1;j<9;++j){
        const unsigned k=(a+j)%9;
        if(!op.issue(shape(g,a),shape(g,k),g.matrix)){
            if(p.second)slot=uint8_t(k);else p.other=uint8_t(k);break;
        }
    }
}
HP39_WB_FN bool slotPreview(const CalcGrid &g,const workbook::Picker &p,char (&expr)[32]){
    if(p.choice(g.matrix).rule==workbook::Rule::Generate)return false;
    auto next=p;auto slot=g.slot;next.openOperands(g.matrix,slot);
    slotDefault(g,next,slot);return next.emit(g.matrix,slot,expr);
}
HP39_WB_FN const char *slotIssue(const CalcGrid &g,const workbook::Picker &p) {
    const auto &op=p.choice(g.matrix);
    // Only binary operations own a B slot. Matrix power owns the exponent
    // in other; don't treat a scalar parameter as an index into slot sizes.
    const auto b=op.two()?shape(g,p.b(g.slot)):workbook::Shape{0,0};
    return op.issue(shape(g,p.a(g.slot)),b,g.matrix,ui_language_zh);
}
HP39_WB_FN Act algebraKey(Desk &s,uint32_t key,bool) {
    auto &v=s.sheet.cpx;
    if(key==KEY_F6)return Leave;
    if(key==KEY_ON)return Wait;
    if(key==KEY_F1){s.phasor=!s.phasor;return Wait;}
    if(key==KEY_F2||key==KEY_LEFT||key==KEY_UP){v.select(true);return Wait;}
    if(key==KEY_F3||key==KEY_RIGHT||key==KEY_DOWN){v.select(false);return Wait;}
    if((key!=KEY_F4&&key!=KEY_F5&&key!=KEY_ENTER)||!v.write(s.result))return Wait;
    if(key==KEY_F4&&(s.result[0]=='-'||(!v.output&&strchr(s.result,'i')))){
        const size_t n=strlen(s.result);if(n+3>sizeof(s.result))return Wait;
        memmove(s.result+1,s.result,n);s.result[0]='(';s.result[n+1]=')';s.result[n+2]=0;
    }
    s.back=0;return key==KEY_F4?ToClipboard:Paste;
}
// The Engineering pages own only Sheet's mutually exclusive scratch union.
// Returning to the hub preserves their parameters until that hub is closed.
#endif

#if !defined(HP39_WORKBENCH_SPLIT) || defined(HP39_WB_PROBSYS)
HP39_WB_FN void openProbabilityTestFromData(Desk &s,unsigned kind,bool startPicker) {
    s.page=Probability;s.stats.menu=0;s.stats.result=s.stats.details=false;s.stats.inference=true;
    s.tabs.clearFocus();
    new(&s.sheet.inference) chance::MeanInference{};
    s.sheet.inference.init(chance::MeanInference::Kind(kind<5?kind:0));
    s.sheet.inference.fresh=true;
    if(startPicker)s.sheet.inference.startPick();
}
HP39_WB_FN Act chanceKey(Desk &s,uint32_t key,bool shifted,bool (*stop)()) {
    auto &f=s.stats;
    if(f.menu) {
        const unsigned count=f.menu==1?9:5;
        const int n=digit(key);
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        if(dir){
            const auto nav=datum::PageCursor::movePaged(s.chanceChoice,count,2,10,dir,false,f.menu==3);
            if(nav.focusTopTab){s.tabs.focused=true;return Wait;}
            if(nav.moved)s.chanceChoice=uint8_t(nav.index);
        }
        else if((n>=1&&n<=int(count))||key==KEY_ENTER||key==KEY_F5) {
            const unsigned chosen=n>=1?unsigned(n-1):s.chanceChoice;
            if(f.menu==1){f.law=chance::Law(chosen);f.reset();}
            else if(f.menu==2){f.query=chance::Query(chosen);f.reset();}
            else {new(&s.sheet.inference) chance::MeanInference{};s.sheet.inference.init(chance::MeanInference::Kind(chosen));s.sheet.inference.fresh=true;f.inference=true;}
            f.menu=0;
        }
        return Wait;
    }
    if(f.inference) {
        auto &m=s.sheet.inference;
        if(m.picking){const int n=digit(key);if(n>=1&&n<=4)m.pick(n-1);else if(gridDelta(key))m.focus=(key==KEY_UP||key==KEY_LEFT)?(m.focus?m.focus-1:0):(m.focus<3?m.focus+1:3);else if(key==KEY_ENTER)m.pick(m.focus);else if(key==KEY_F2&&m.kind!=chance::MeanInference::Anova){m.linked=false;m.picking=false;m.result=false;m.focus=0;m.why=chance::Status::OK;}return Wait;}
        if(key==KEY_F1){f.inference=false;return Wait;}
        if(m.result) {
            if(key==KEY_F2||key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT)
                m.focus=uint8_t(cycle(m.focus,(key==KEY_UP||key==KEY_LEFT)?-1:1,5));
            else if(key==KEY_F3){m.result=false;m.focus=0;m.fresh=true;if(m.kind==chance::MeanInference::Anova)m.startPick();}
            else if(key==KEY_F4||key==KEY_F5||key==KEY_ENTER) {
                char value[32];calc_decimal::format(value,m.values[m.focus],14);copy(s,value);
                return key==KEY_F4?ToClipboard:Paste;
            }
        } else {
            if(key==KEY_F2)m.side=(m.side+1)%3;
            else if(key==KEY_F3){m.startPick();}
            else if(key==KEY_F5)m.run(stop);
            else if(key==KEY_F4){f.inference=false;f.menu=3;s.chanceChoice=unsigned(m.kind);}
            else if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER) {m.focus=uint8_t(cycle(m.focus,key==KEY_UP?-1:1,m.count()));m.fresh=true;}
            else if(!m.locked(m.focus)&&m.count())s.error=decimal(m.raw[m.focus],m.fresh,key);
        }
        return Wait;
    }
    if (f.result) {
        if (key==KEY_F1) f.result=f.details=false;
        else if (key==KEY_F2) {
            if (f.query==chance::Query::Left || f.query==chance::Query::Right) {
                f.query=f.query==chance::Query::Left?chance::Query::Right:chance::Query::Left;
                f.calculate(s.sheet.chart,stop,true);
            } else {
                f.menu=2;s.chanceChoice=unsigned(f.query);
            }
        } else if (key==KEY_F3 || key==KEY_UP || key==KEY_DOWN) f.details=!f.details;
        else if (key==KEY_F4 || key==KEY_F5 || key==KEY_ENTER) {
            char value[32];
            calc_decimal::format(value,s.sheet.chart.value,10);
            copy(s,value);
            return key==KEY_F4?ToClipboard:Paste;
        }
        return Wait;
    }
    if (key==KEY_F1) {
        f.menu=1;s.chanceChoice=unsigned(f.law);
    } else if (key==KEY_F2 || key==KEY_LEFT || key==KEY_RIGHT) {
        f.menu=2;s.chanceChoice=unsigned(f.query);
    } else if (key==KEY_F3) {
        f.field(f.focus)[0]=0;f.fresh=true;
    } else if (key==KEY_F4) {f.menu=3;s.chanceChoice=0;}
    else if (key==KEY_F5 || (key==KEY_ENTER && (shifted || f.focus+1u==f.fields()))) {
        // This union holds transient computation only. Drafted equations
        // survive, but no user can see the inactive solver scratch here.
        new (&s.sheet.chart) chance::Chart{};
        f.calculate(s.sheet.chart,stop);
    } else if (key==KEY_UP || key==KEY_DOWN || key==KEY_ENTER) f.step(key==KEY_UP?-1:1);
    else s.error=decimal(f.field(f.focus),f.fresh,key);
    return Wait;
}

HP39_WB_FN void releaseEngineering(Desk &s) {
    // Only these pages have a live eng::State member of the modal union.
    if(s.page==Engineering||s.page==EngineeringForm||s.page==Analog||s.page==Control||s.page==Systems)
        s.sheet.engineering.releaseSystem();
    
}
HP39_WB_FN void openEngineering(Desk &s) {
    new (&s.sheet.engineering) eng::State{};
    s.sheet.engineering.init(s.engineeringResume);
    s.page=Engineering;
}
// Dispatch real desktop applications without constructing or painting a hub.
HP39_WB_FN Act openWorkspace(Desk &s,unsigned oneToSix) {
    if(oneToSix<1||oneToSix>6)return Leave;
    s.sel=uint8_t(oneToSix-1);
    switch(oneToSix) {
    case 1:return List;
    case 2:s.page=Solver;break;
    case 3:return Matrix;
    case 4:openEngineering(s);break;
    case 5:s.page=Probability;break;
    case 6:s.openReference();break;
    }
    return Wait;
}
HP39_WB_FN void linkedSourceFields(Desk &s) {
    auto &e=s.sheet.engineering;auto &v=*e.system;
    if(v.source==analysis::Source::RC) {
        e.rc.design=false;e.rc.results=false;e.rc.fresh=true;e.menu=1;s.page=Analog;
    } else if(v.source==analysis::Source::Step) {
        e.response.fresh=true;e.menu=2;s.page=Control;
    } else {
        e.formKind=unsigned(v.source)-unsigned(analysis::Source::Zpk);
        e.menu=3+e.formKind;e.formFresh=true;s.page=EngineeringForm;
    }
}
HP39_WB_FN EngineeringField *engineeringField(Desk &s) {
    auto &e=s.sheet.engineering;
    if(s.page==EngineeringForm&&!e.formMenu&&!e.formResult) {
        // E24 Match owns Desk::result, not a cell in either field array.
        // Return only ordinary transfer-capable fields of their real owner.
        if(e.formKind<sources::Count)return &e.formField(e.formFocus);
        if(e.formKind<unsigned(sources::Count)+unsigned(circuits::Count))return &e.circuit().raw[e.formFocus];
        return nullptr;
    }
    if(s.page==Analog&&!e.rc.results)return e.rc.design?&e.rc.designText[e.rc.focus]:&e.rc.text[e.rc.focus];
    if(s.page==Control)return &e.response.text[e.response.fieldIndex(e.response.focus)];
    return nullptr;
}
HP39_WB_FN void engineeringFieldChanged(Desk &s) {
    auto &e=s.sheet.engineering;
    if(s.page==EngineeringForm){e.formFresh=true;if(e.circuitForm()&&e.impedanceForm())e.invalidateImpedance(e.formFocus);}
    else if(s.page==Analog)e.rc.fresh=true;
    else if(s.page==Control)e.response.fresh=true;
}
HP39_WB_FN Act engineeringKey(Desk &s,uint32_t key) {
    auto &e=s.sheet.engineering;
    if(s.page==Engineering) {
        const int n=digit(key);
        const bool electron=eng::State::electronic(e.menu);
        const unsigned count=eng::State::menuCountFor(electron);
        const unsigned pos=eng::State::menuPos(e.menu);
        const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
        if(dir){
            const auto nav=datum::PageCursor::movePaged(pos,count,2,10,dir,false,true);
            if(nav.focusTopTab){s.tabs.focused=true;return Wait;}
            if(nav.moved)e.menu=eng::State::menuAt(electron,nav.index);
        }
        else if((n>=1&&unsigned(n)<=count)||key==KEY_F5||key==KEY_ENTER) {
            if(n>=1&&unsigned(n)<=count)e.menu=eng::State::menuAt(electron,n-1);
            if(e.menu==0){if(!e.ensureSystem()){s.error=Error::Full;return Wait;}s.page=Systems;}
            else {
                if(!e.resume||!e.ensurePhysical()){s.error=Error::Full;return Wait;}
                if(e.menu==1){e.rc.design=e.rc.results=false;e.rc.fresh=true;s.page=Analog;}
                else if(e.menu==2)s.page=Control;
                else if(e.menu==10){e.formKind=uint8_t(unsigned(sources::Count)+unsigned(circuits::Count));e.formFocus=0;e.formFresh=true;e.formResult=e.formMenu=false;strcpy(s.result,"4700");s.page=EngineeringForm;}
                else {e.formKind=e.menu-3;e.formFocus=0;e.formFresh=true;e.formResult=e.formMenu=false;s.page=EngineeringForm;}
            }
        }
        return Wait;
    }
    if(s.page==EngineeringForm&&e.e24MatchForm()) {
        static constexpr const char *const presets[]={"470","1000","4700","10000","47000","100000"};
        if(key==KEY_F1){
            e.formFocus=uint8_t((e.formFocus+1)%countOf(presets));
            strcpy(s.result,presets[e.formFocus]);e.formFresh=true;return Wait;
        }
        if(key==KEY_F5||key==KEY_ENTER){
            double target=0;circuits::E24Match m{};
            if(!parseDecimal(s.result,target)||!circuits::matchE24(target,m)){s.error=Error::Range;return Wait;}
            char buf[32];calc_decimal::format(buf,m.single,6);return copy(s,buf);
        }
        char field[16];memcpy(field,s.result,15);field[15]=0;
        s.error=engineeringDecimal(field,e.formFresh,key);
        if(s.error==Error::None)strcpy(s.result,field);
        return Wait;
    }
    if(s.page==EngineeringForm&&e.circuitForm()) {
        auto &v=e.circuit();const int n=digit(key);
        if(e.specialCircuit()) {
            if(e.circuitKind()==circuits::Rlc) {
                if(key==KEY_F1||key==KEY_F2)e.formFresh=key==KEY_F2;
                else if(key==KEY_F3)e.formFocus=e.resonancePoint();
                else if(key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN){int p=int(e.formFocus)+(key==KEY_LEFT?-1:key==KEY_RIGHT?1:key==KEY_UP?5:-5);e.formFocus=uint8_t(p<0?0:p>40?40:p);}
                else if(key==KEY_F4){e.releaseSweep();e.formResult=e.formMenu=false;e.formFocus=0;e.formFresh=true;}
                else if(key==KEY_F5||key==KEY_ENTER){circuits::Result out;double f;if(!e.sweep(e.formFocus,out,f)){s.error=Error::Input;return Wait;}
                    char buf[32];calc_decimal::format(buf,out.v[e.formFresh?3:2],14);return copy(s,buf);}
            } else if(e.circuitKind()==circuits::Divider&&(key==KEY_F5||key==KEY_ENTER)) {
                const auto &out=e.suggested;
                char x[32],y[32];calc_decimal::format(x,out.r1,8);calc_decimal::format(y,out.r2,8);
                if(strlen(x)>=sizeof(v.raw[1])||strlen(y)>=sizeof(v.raw[2])){s.error=Error::Range;return Wait;}
                strcpy(v.raw[1],x);strcpy(v.raw[2],y);e.formMenu=e.formResult=false;e.formFocus=1;e.formFresh=true;
            }
            return Wait;
        }
        if(e.formMenu) {
            if(key==KEY_UP||key==KEY_DOWN)e.formFocus=cycle(e.formFocus,key==KEY_UP?-1:1,e.circuitModes());
            else if((n>=1&&unsigned(n)<=e.circuitModes())||key==KEY_F5||key==KEY_ENTER) {
                v.mode=n>0?uint8_t(n-1):e.formFocus;e.formMenu=false;e.formFocus=0;e.formFresh=true;
            }
        } else if(e.rlcBandPage()) {
            if(key==KEY_UP||key==KEY_DOWN)
                e.formFocus=e.rlcBandBase+cycle(e.rlcBandFocus(),key==KEY_UP?-1:1,e.rlcBandCount);
            else if(n>=1&&unsigned(n)<=e.rlcBandCount)e.formFocus=e.rlcBandBase+n-1;
            else if(key==KEY_F1) {
                circuits::Result out;if(!e.circuitResult(out)){s.error=Error::Input;return Wait;}
                e.formFocus=0;
            }
            else if(key==KEY_F4){e.formResult=false;e.formFocus=0;e.formFresh=true;}
            else if(key==KEY_F5||key==KEY_ENTER) {
                circuits::Result out;
                if(!e.bandResult(out)||!out.valid(e.rlcBandFocus()))return Wait;
                char buf[32];calc_decimal::format(buf,out.v[e.rlcBandFocus()],14);return copy(s,buf);
            }
        } else if(e.formResult) {
            if(key==KEY_F1&&e.circuitKind()==circuits::Rlc)e.formFocus=e.rlcBandBase;
            else if(key==KEY_UP||key==KEY_DOWN)
                e.formFocus=cycle(e.formFocus,key==KEY_UP?-1:1,e.circuitResults());
            else if(n>=1&&unsigned(n)<=e.circuitResults())e.formFocus=n-1;
            else if(key==KEY_F4){e.formResult=false;e.formFocus=0;e.formFresh=true;}
            else if(key==KEY_F5||key==KEY_ENTER||(key==KEY_F3&&e.complexResult())) {
                circuits::Result out;
                if(!e.circuitResult(out)){s.error=e.impedanceForm()?Error::Undefined:Error::Input;return Wait;}
                char a[32],b[32],z[72];
                if(key==KEY_F3) {
                    if(!out.valid(0)||!out.valid(1)){s.error=Error::Undefined;return Wait;}
                    calc_decimal::format(a,out.v[0],14);calc_decimal::format(b,out.v[1],14);
                    snprintf(z,sizeof(z),"((%s)+(%s)*i)",a,b);return copy(s,z);
                }
                if(!out.valid(e.formFocus)){s.error=Error::Undefined;return Wait;}
                calc_decimal::format(a,out.v[e.formFocus],14);return copy(s,a);
            }
        } else if(key==KEY_F1&&e.impedanceForm()){v.mode^=1;}
        else if(key==KEY_F2&&e.impedanceForm()){
            if(!e.flipImpedance())s.error=Error::Input;
        }
        else if(key==KEY_F1){e.formMenu=true;e.formFocus=v.mode;}
        else if(key==KEY_F2&&e.circuitKind()==circuits::Rlc){if(!e.beginSweep()){s.error=Error::Input;return Wait;}e.formMenu=e.formResult=true;e.formFresh=false;}
        else if(key==KEY_F2&&e.circuitKind()==circuits::Divider){circuits::E24Pair out;if(!e.e24(out)){s.error=Error::Range;return Wait;}e.rememberE24(out);e.formMenu=e.formResult=true;e.formFocus=0;}
        else if(key==KEY_F3&&e.circuitKind()==circuits::Rlc) {
            circuits::Result out;if(!e.bandResult(out)){s.error=Error::Input;return Wait;}
            e.formResult=true;e.formFocus=e.rlcBandBase;
        }
        else if(key==KEY_F5){
            circuits::Result out;
            if(e.impedanceForm()) {
                if(e.impedanceValue(out)==circuits::ZStatus::Input){s.error=Error::Input;return Wait;}
            } else if(!e.circuitResult(out)){s.error=Error::Input;return Wait;}
            e.formResult=true;e.formFocus=0;
        }
        else if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){e.formFocus=cycle(e.formFocus,key==KEY_UP?-1:1,e.circuitFields());e.formFresh=true;}
        else {
            s.error=engineeringDecimal(v.raw[e.formFocus],e.formFresh,key);
            if(s.error==Error::None&&e.impedanceForm()&&(digit(key)>=0||key==KEY_DOT||key==KEY_XY||key==KEY_BACKSPACE||key==KEY_NEGATIVE||key==KEY_SUBTRACTION))
                e.invalidateImpedance(e.formFocus);
        }
        return Wait;
    }
    if(s.page==EngineeringForm) {
        auto &v=e.form();
        const unsigned fields=e.formFields();
        if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){
            do {e.formFocus=cycle(e.formFocus,key==KEY_UP?-1:1,fields);}
            while(e.formKind==sources::Zpk&&!sources::activeSlot(v.flags,e.formFocus));
            e.formFresh=true;
        }
        else if(e.formKind==sources::Pid&&key==KEY_F1){v.flags^=1;e.formFocus=0;e.formFresh=true;}
        else if(e.formKind==sources::Zpk&&(key==KEY_F1||key==KEY_F2)){
            sources::cycleCount(v,key==KEY_F2);
            if(!sources::activeSlot(v.flags,e.formFocus)){e.formFocus=0;e.formFresh=true;}
        }
        else if(e.formKind==sources::Zpk&&(key==KEY_F3||key==KEY_F4))sources::togglePair(v,key==KEY_F4);
        else if(key==KEY_F5) {
            sys::Model m;
            if(!e.formModel(m)){s.error=Error::Input;return Wait;}
            if(!e.linkSystem(m,0.01,100,8,e.formSource(),analysis::Gain)){s.error=e.system?Error::Range:Error::Full;return Wait;}
            e.system->prepare(e.system->mode,e.system->tuned);s.page=Systems;
        } else s.error=engineeringDecimal(e.formField(e.formFocus),e.formFresh,key);
        return Wait;
    }
    if (s.page==Analog) {
        auto &v=e.rc;
        if(v.design) {
            if(key==KEY_F1||key==KEY_F2)v.chooseDesign(key==KEY_F2);
            else if(key==KEY_F3)v.e12=!v.e12;
            else if(key==KEY_UP||key==KEY_DOWN){v.focus^=1;v.fresh=true;}
            else if(key==KEY_F4||key==KEY_F5||key==KEY_ENTER){
                double result,actual,deviation;
                if(!v.designValue(result,actual,deviation)){
                    s.error=Error::Input;return Wait;
                }
                char out[32];calc_decimal::format(out,result,12);
                if(key!=KEY_F4)return copy(s,out);
                char (&field)[16]=v.text[v.designC?1:0];
                // The 16-byte existing RC input width can hold a rounded
                // decimal. Never silently truncate the exponent.
                for(int digits=11;strlen(out)>=sizeof(field)&&digits>=7;--digits)
                    calc_decimal::format(out,result,digits);
                if(strlen(out)>=sizeof(field)){s.error=Error::Full;return Wait;}
                strcpy(field,out);
                strcpy(v.text[v.designC?0:1],v.designText[0]);
                strcpy(v.text[2],v.designText[1]);v.design=false;v.focus=0;v.fresh=true;e.menu=1;
            } else s.error=engineeringDecimal(v.designText[v.focus],v.fresh,key);
            return Wait;
        }
        if(v.results) {
            using eng::RCMetric;
            const int n=digit(key);
            if(key==KEY_UP||key==KEY_DOWN)
                v.metric=cycle(v.metric,key==KEY_UP?-1:1,unsigned(RCMetric::Resistance));
            else if(n>=1&&n<=int(RCMetric::Resistance))v.metric=n-1;
            else if(key==KEY_F4)v.results=false;
            else if(key==KEY_F5||key==KEY_ENTER) {
                double result;
                if(!v.readMetric(RCMetric(v.metric),result)) {s.error=Error::Undefined;return Wait;}
                char out[32];calc_decimal::format(out,result,12);return copy(s,out);
            }
            return Wait;
        }
        if (key==KEY_F4){v.results=true;return Wait;}
        if (key==KEY_F3){v.design=true;v.openDesign();v.focus=0;v.fresh=true;return Wait;}
        if (key==KEY_F5||key==KEY_F2) {
            sys::Model m;double tau;
            if(!v.coefficients(m,tau)){s.error=Error::Input;return Wait;}
            if(!e.linkSystem(m,fmax(1e-6,.01/tau),fmin(1e6,100/tau),fmax(1e-6,fmin(1e6,8*tau)),analysis::Source::RC,analysis::Gain)) {
                s.error=e.system?Error::Range:Error::Full;return Wait;
            }
            if(key==KEY_F2)e.system->startProbe(tau);
            else e.system->prepare(e.system->mode,e.system->tuned);
            s.page=Systems;
        } else if (key==KEY_F1) v.high=!v.high;
        else if (key==KEY_ENTER) {v.focus=cycle(v.focus,1,3);v.fresh=true;}
        else if (key==KEY_UP||key==KEY_DOWN) {
            v.focus=cycle(v.focus,key==KEY_UP?-1:1,3);v.fresh=true;
        } else s.error=engineeringDecimal(v.text[v.focus],v.fresh,key);
        return Wait;
    }
    if (s.page==Control) {
        auto &v=e.response;
        if (key==KEY_F5||key==KEY_F3) {
            eng::ControlParams cfg;
            if(!v.params(cfg)){s.error=Error::Input;return Wait;}
            const auto m=eng::ControlState::modelFor(cfg);
            const double w=cfg.second?cfg.scale:1/cfg.scale;
            if(!e.linkSystem(m,fmax(1e-6,.01*w),fmin(1e6,100*w),cfg.duration,analysis::Source::Step,analysis::Step)){
                s.error=e.system?Error::Range:Error::Full;return Wait;
            }
            if(key==KEY_F3)e.system->startProbe(cfg.second?NAN:cfg.scale);
            else e.system->prepare(e.system->mode,e.system->tuned);
            s.page=Systems;
        } else if (key==KEY_F1||key==KEY_F2) {
            const bool second=key==KEY_F2;
            if (second!=v.second) {v.second=second;v.focus=0;v.fresh=true;}
        } else if(key==KEY_ENTER){v.focus=cycle(v.focus,1,v.fields());v.fresh=true;}
        else if (key==KEY_UP||key==KEY_DOWN) {
            v.focus=cycle(v.focus,key==KEY_UP?-1:1,v.fields());v.fresh=true;
        } else s.error=engineeringDecimal(v.text[v.fieldIndex(v.focus)],v.fresh,key);
        return Wait;
    }
    if (s.page==Systems) {
        using namespace analysis;
        auto &v=*e.system;
        const int n=digit(key);
        if(v.view==CoefficientImport){
            if(key==KEY_UP||key==KEY_DOWN)v.field^=1;
            return Wait;
        }
        if(v.view==Coefficients) {
            if(key==KEY_F1&&!v.linked()){v.view=CoefficientImport;v.field=0;}
            else if(key==KEY_LEFT){v.col=cycle(v.col,1,4);v.fresh=true;}
            else if(key==KEY_RIGHT){v.col=cycle(v.col,-1,4);v.fresh=true;}
            else if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){v.row^=1;v.fresh=true;}
            else if(key==KEY_F3)v.prepare(v.mode,v.tuned);
            else if(key==KEY_F4){v.view=Window;v.windowFromResult=false;v.field=0;v.fresh=true;}
            else if(key==KEY_F5){v.view=Menu;v.menu=v.mode;}
            else if(!v.linked()) {
                char before[16];strcpy(before,v.text[v.row][v.col]);
                s.error=engineeringDecimal(v.text[v.row][v.col],v.fresh,key);
                if(strcmp(before,v.text[v.row][v.col]))v.changedRow(v.row);
            }
        } else if(v.view==Window) {
            if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER) {
                v.field=cycle(v.field,key==KEY_UP?-1:1,4);v.fresh=true;
            } else if(key==KEY_F1) {
                strcpy(v.window[0],"0.01");strcpy(v.window[1],"100");
                strcpy(v.window[2],"8");strcpy(v.window[3],"10");
                v.changedWindow(true);v.fresh=true;
            } else if(key==KEY_F2) {
                strcpy(v.window[0],"0.001");strcpy(v.window[1],"1000");
                strcpy(v.window[2],"12");strcpy(v.window[3],"50");
                v.changedWindow(true);v.fresh=true;
            } else if(key==KEY_F3){if(v.linked())linkedSourceFields(s);else {v.view=Coefficients;v.fresh=true;}}
            else if(key==KEY_F5)v.prepare(v.mode,(v.windowFromResult||v.linked())&&v.tuned);
            else {
                char before[16];strcpy(before,v.window[v.field]);
                s.error=engineeringDecimal(v.window[v.field],v.fresh,key);
                if(strcmp(before,v.window[v.field]))v.changedWindow();
            }
        } else if(v.view==Menu) {
            e.returnSource=false;
            const int dir=key==KEY_UP?-2:key==KEY_DOWN?2:key==KEY_LEFT?-1:key==KEY_RIGHT?1:0;
            if(dir){
                const auto nav=datum::PageCursor::movePaged(v.menu,menuCount,2,10,dir,false,false);
                if(nav.moved)v.menu=uint8_t(nav.index);
            }
            else if(key==KEY_F1){if(v.linked())linkedSourceFields(s);else {v.view=Coefficients;v.fresh=true;}}
            else if(key==KEY_F2){v.view=Window;v.windowFromResult=false;v.field=0;v.fresh=true;}
            else if(key==KEY_F3){v.startProbe(NAN);}
            else if(key==KEY_F4){
                if(v.linked()){v.view=Coefficients;v.fresh=true;}
                else {
                    static const char *const numPresets[4][4]={{"1","0","0","0"},{"1","0","0","0"},{"1","0","0","0"},{"10","0","0","0"}};
                    static const char *const denPresets[4][4]={{"1","1","0","0"},{"1","1","1","0"},{"0","1","1","0"},{"5","6","1","0"}};
                    const unsigned p=(v.field++)&3;
                    for(unsigned j=0;j<4;++j){strcpy(v.text[0][j],numPresets[p][j]);strcpy(v.text[1][j],denPresets[p][j]);}
                    v.changedRow(0);v.changedRow(1);
                }
            }
            else if(n>=1&&n<=Count)v.prepare(analysis::Mode(n-1),v.tuned);
            else if(n==8)v.tune();
            else if(n==9)v.prepare(Bode,v.tuned);
            else if(key==KEY_F5||key==KEY_ENTER){if(v.menu==Count)v.tune();else v.prepare(analysis::Mode(v.menu),v.tuned);}
        } else if(v.view==Probe) {
            if(key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER){v.probeFocus^=1;v.probeFresh=true;}
            else if(key==KEY_F1||key==KEY_F2)v.probePick=key==KEY_F2;
            else if(key==KEY_F4){v.resetProbeTime();}
            else if(key==KEY_F3){if(!v.acceptProbe()){s.error=Error::Undefined;return Wait;}v.tuned=true;v.view=Menu;v.menu=v.mode;}
            else if(key==KEY_F5){
                double value;
                if(!v.probeValue(value)||!v.acceptProbe()){s.error=Error::Undefined;return Wait;}
                char raw[32];calc_decimal::format(raw,value,12);return copy(s,raw);
            } else {
                char (&raw)[16]=v.probeFocus?v.probeTime:v.probeGain;
                char before[16];strcpy(before,raw);s.error=engineeringDecimal(raw,v.probeFresh,key);
                if(strcmp(before,raw)){if(v.probeFocus)v.probeManual=true;v.evaluateProbe(!v.probeFocus);}
            }
        } else if(v.view==Tune) {
            if(key==KEY_F1){if(v.linked())linkedSourceFields(s);else {v.view=Coefficients;v.fresh=true;}}
            else if(key==KEY_F2||key==KEY_F3||key==KEY_F4||key==KEY_F5||key==KEY_ENTER) {
                sys::Model loop,closed;
                if(!v.feedback(loop,closed)){s.error=Error::Undefined;return Wait;}
                v.prepare(key==KEY_F2?Margins:key==KEY_F4?PoleZero:key==KEY_F5?Gain:Step,true);
            } else s.error=engineeringDecimal(v.gainText,v.gainFresh,key);
        } else if(v.view==Query) {
            if(key==KEY_MATH)v.nextQueryRoot();
            else if(key==KEY_F5||key==KEY_ENTER) {
                double a,b;bool pair;
                if(!v.queryValue(a,b,pair)){s.error=Error::Undefined;return Wait;}
                char raw[32];calc_decimal::format(raw,a,12);
                if(!pair)return copy(s,raw);
                char imag[32],out[68];calc_decimal::format(imag,b,12);
                snprintf(out,sizeof(out),"[%s,%s]",raw,imag);return copy(s,out);
            } else {
                char before[16];strcpy(before,v.queryText);
                s.error=engineeringDecimal(v.queryText,v.queryFresh,key);
                if(strcmp(before,v.queryText))v.evaluateQuery();
            }
        } else {
            if(v.mode==Bode&&(key==KEY_F1||key==KEY_F2||key==KEY_PLOT))
                v.switchBode(key==KEY_PLOT?v.bodeBase:key==KEY_F1?Gain:Phase);
            else if((v.mode==Gain||v.mode==Phase)&&key==KEY_PLOT)v.switchBode(Bode);
            else if(v.mode==Bode&&key==KEY_F3)v.openBodeMargins();
            else if(key==KEY_F1||key==KEY_F2)v.prepare(analysis::Mode(cycle(v.mode,key==KEY_F1?-1:1,Count)),v.tuned);
            else if(v.mode==PoleZero&&(key==KEY_PLOT||key==KEY_VIEWS)){v.pzPlane=!v.pzPlane;v.overlay.valid=false;}
            else if(key==KEY_F3){v.view=Menu;v.menu=v.mode;e.returnSource=false;}
            else if(key==KEY_F4){v.view=Window;v.windowFromResult=true;v.field=v.mode==Step?2:v.mode==Locus?3:0;v.fresh=true;}
            else if(key==KEY_MATH){if(v.mode==Locus){sys::Roots roots;if(sys::locus(v.model,v.abscissa(v.point),roots)&&roots.count)v.rootPick=cycle(v.rootPick,1,roots.count);}else {v.view=Menu;v.menu=v.mode;e.returnSource=false;}}
            else if(key==KEY_F5||key==KEY_ENTER) {
                double a,b;bool pair;
                if(!v.value(a,b,pair)){s.error=Error::Undefined;return Wait;}
                char raw[32];calc_decimal::format(raw,a,12);
                if(!pair)return copy(s,raw);
                char imag[32],out[68];calc_decimal::format(imag,b,12);
                snprintf(out,sizeof(out),"[%s,%s]",raw,imag);return copy(s,out);
            } else if(v.cache.valid && (key==KEY_LEFT||key==KEY_RIGHT||key==KEY_UP||key==KEY_DOWN)) {
                if(!v.chartMode()) {
                    unsigned n=v.listCount();if(n)v.point=cycle(v.point,(key==KEY_UP||key==KEY_LEFT)?-1:1,n);
                } else {
                    int jump=(key==KEY_UP?6:key==KEY_DOWN?-6:key==KEY_RIGHT?1:-1);
                    int i=int(v.point)+jump;if(i<0)i=0;if(i>=int(v.count()))i=v.count()-1;
                    v.point=uint8_t(i);
                    if(v.mode==Locus){sys::Roots roots;if(!sys::locus(v.model,v.abscissa(v.point),roots)||v.rootPick>=roots.count)v.rootPick=0;}
                }
            }
        }
        return Wait;
    }
    return Wait;
}
HP39_WB_FN Act handleDesk(Desk &s,uint32_t key,bool repeat) {
    s.error=Error::None;
    if (s.page==Solver) s.sheet.why=Issue::OK;
    if (s.page==Probability) s.stats.why=chance::Status::OK;
    if (repeat && key!=KEY_LEFT && key!=KEY_RIGHT && key!=KEY_UP &&
        key!=KEY_DOWN && key!=KEY_BACKSPACE) return Wait;
    if (key==KEY_APPS) {s.tabs.clearFocus();s.picker.close();return Leave;}
    if(rootTabKey(s,key,repeat))return Wait;
    if(s.page==Solver){
        auto &e=s.sheet;
        if(e.modeMenu&&(key==KEY_ON||key==KEY_F6)){if(key==KEY_F6)e.modeMenu=false;return Wait;}
        if(e.mode==Mode::Formula&&e.formula&&e.formula->focus&&(key==KEY_ON||key==KEY_F6)){
            if(key==KEY_F6){if(e.formula->focus==5){e.formula->focus=0;e.move(e.field<e.count()?e.field:0);}
                else if(e.formula->focus==4)e.formula->focus=3;
                else if(e.formula->focus==3&&e.formula->favoriteDirect){e.formula->focus=0;e.formula->favoriteDirect=false;e.move(0);}
                else if(e.formula->focus==2||e.formula->focus==3){e.pick=e.formula->focus==2?e.cursor:4;e.formula->focus=1;}
                else {e.formula->focus=0;e.move(0);}}return Wait;
        }
        if(e.mode==Mode::Ode&&e.formula&&e.display&&e.formula->extra.tableMode&&(key==KEY_ON||key==KEY_F6)){
            if(key==KEY_F6)e.formula->extra.tableMode=false;return Wait;
        }
        if(key==KEY_ON&&!e.display&&!e.importingLines())return Adjust;
    }
    if(s.page==Solver&&s.sheet.importingLines())return Adjust;
    if (s.page==Algebra) return AlgebraTap;
    // ON/C clears the selected numeric draft; F6 alone navigates away.
    if(key==KEY_ON) {
        if(s.page==Engineering||(s.page==Systems&&s.sheet.engineering.system&&s.sheet.engineering.system->view==analysis::Menu))return Wait;
        if(s.page==Probability&&!s.stats.menu&&!s.stats.result) {
            if(s.stats.inference) {
                auto &m=s.sheet.inference;
                if(m.picking){m.pickFirst=m.pickSecond=255;m.pickMask=0;return Wait;}
                if(!m.result){if(!m.locked(m.focus)&&m.count()){m.raw[m.focus][0]=0;m.fresh=true;}return Wait;}
            } else {s.stats.field(s.stats.focus)[0]=0;s.stats.fresh=true;return Wait;}
        }
        if(s.page==EngineeringForm) {
            auto &e=s.sheet.engineering;
            if(e.e24MatchForm()){strcpy(s.result,"0");e.formFresh=true;return Wait;}
            if(!e.formMenu&&!e.formResult) {
                if(e.circuitForm()){strcpy(e.circuit().raw[e.formFocus],"0");if(e.impedanceForm())e.invalidateImpedance(e.formFocus);}
                else strcpy(e.formField(e.formFocus),"0");
                e.formFresh=true;return Wait;
            }
        }
        if(s.page==Analog) {
            auto &r=s.sheet.engineering.rc;
            if(!r.results){if(r.design)strcpy(r.designText[r.focus],"0");else strcpy(r.text[r.focus],"0");r.fresh=true;return Wait;}
        }
        if(s.page==Control) {
            auto &r=s.sheet.engineering.response;
            strcpy(r.text[r.fieldIndex(r.focus)],"0");r.fresh=true;return Wait;
        }
        if(s.page==Systems) {
            auto &v=*s.sheet.engineering.system;
            if(v.view==analysis::CoefficientImport){v.view=analysis::Coefficients;return Wait;}
            if(v.view==analysis::Coefficients&&!v.linked()){strcpy(v.text[v.row][v.col],"0");v.fresh=true;v.changedRow(v.row);return Wait;}
            if(v.view==analysis::Window){strcpy(v.window[v.field],"0");v.fresh=true;v.changedWindow();return Wait;}
            if(v.view==analysis::Tune){strcpy(v.gainText,"0");v.gainFresh=true;return Wait;}
            if(v.view==analysis::Probe){if(v.probeFocus){strcpy(v.probeTime,"0");v.probeManual=true;}else strcpy(v.probeGain,"0");v.probeFresh=true;v.evaluateProbe(!v.probeFocus);return Wait;}
            if(v.view==analysis::Query){strcpy(v.queryText,"0");v.queryFresh=true;v.evaluateQuery();return Wait;}
        }
        return Wait;
    }
    if (key==KEY_F6) {
        if (s.page==Solver && s.sheet.display) {if(s.sheet.checkingLines())s.sheet.cursor=0;else s.sheet.edit();}
        else if (s.page==Solver && s.sheet.alpha) s.sheet.alpha=s.sheet.alphaLock=false;
        else if (s.page==Probability && s.stats.menu) s.stats.menu=0;
        else if (s.page==Probability && s.stats.inference) {
            if(s.sheet.inference.picking){auto &m=s.sheet.inference;m.picking=false;m.why=chance::Status::OK;if(m.kind==chance::MeanInference::Anova){if(m.linked){m.result=true;m.focus=1;}else s.stats.inference=false;}}
            else if(s.sheet.inference.result){s.sheet.inference.result=false;s.sheet.inference.focus=0;s.sheet.inference.fresh=true;if(s.sheet.inference.kind==chance::MeanInference::Anova)s.sheet.inference.startPick();}
            else s.stats.inference=false;
        }
        else if (s.page==Probability && s.stats.result) s.stats.result=s.stats.details=false;
        else if (s.page==Closed) return Leave;
        else if(s.page==Systems) {
            auto &v=*s.sheet.engineering.system;
            if(v.view==analysis::Query){v.view=analysis::Result;v.overlay.valid=false;}
            else if(v.view==analysis::Probe&&!v.linked()){v.view=analysis::Menu;v.menu=v.mode;}
            else if(v.view==analysis::Window&&v.windowFromResult)v.prepare(v.mode,v.tuned);
            else if(v.view==analysis::Tune){v.tuned=false;v.view=analysis::Menu;v.menu=v.mode;}
            else if(v.view==analysis::Result){
                v.overlay.valid=false;
                if(!v.backBodeMargins()){
                    if(v.linked()&&s.sheet.engineering.returnSource)linkedSourceFields(s);
                    else {v.view=analysis::Menu;v.menu=v.mode;}
                }
            }
            else if(v.linked())linkedSourceFields(s);
            else if(v.view==analysis::CoefficientImport){v.view=analysis::Coefficients;}
            else if(v.view==analysis::Coefficients) s.page=Engineering;
            else {v.view=analysis::Coefficients;v.fresh=true;}
        }
        else if(s.page==Analog&&s.sheet.engineering.rc.design){auto &r=s.sheet.engineering.rc;r.design=false;r.focus=0;r.fresh=true;}
        else if (s.page==Analog&&s.sheet.engineering.rc.results) s.sheet.engineering.rc.results=false;
        else if(s.page==EngineeringForm&&s.sheet.engineering.circuitForm()&&(s.sheet.engineering.formResult||s.sheet.engineering.formMenu)) {
            auto &e=s.sheet.engineering;e.releaseSweep();e.formMenu=e.formResult=false;e.formFocus=0;e.formFresh=true;
        }
        else if (s.page==EngineeringForm||s.page==Analog||s.page==Control) s.page=Engineering;
        else {if(s.page==Engineering)releaseEngineering(s);return Leave;}
        return Wait;
    }
    if (s.page==Solver) return Adjust;
    if (s.page==Probability) return PlotLaw;
    if (s.page==Engineering||s.page==EngineeringForm||s.page==Analog||s.page==Control||s.page==Systems) return engineeringKey(s,key);
    return Wait;
}
#endif

inline Act handle(Desk &s,uint32_t key,bool repeat) {
    if (s.page==Units || s.page==Constants || s.page==Bits) return handleRef(s,key,repeat);
    return handleDesk(s,key,repeat);
}
#undef HP39_WB_FN
} // namespace study
