#pragma once
#include "Desk.h"
#include "UICore.h"
#include "UI_Config.h"
#include <stdio.h>

namespace study {
// Layout units are pixels. 14 + 98 + 15 = 127, including separators.
// Reserve the entire final strip for hardware softkeys, never a seventh label.
struct Paint {
    UI_Display *d;
    void label(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        d->draw_text_clipped(x,y,w,font,fg,-1,text);
    }
    void center(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        d->draw_text_centered(x,y,w,font,fg,-1,text);
    }
    void bg(int x,int y,int w,int h,int shade) const {
        d->draw_rect(x,y,w,h,-1,shade);
    }
    void chip(int x,int y,int w,const char *text,bool selected=false) const {
        center(x,y+2,w,text,UI_COL_INK);
        if (selected) bg(x+(w-18)/2,y+11,18,2,UI_COL_INK);
    }
    void softbar(const char *a,const char *b,const char *c,const char *e,
                 const char *f,const char *g,bool shiftCue=false,int active=-1) const {
        const char *keys[6]={a,b,c,e,f,g};
        UI_SoftBar::paint(d,keys,active,shiftCue);
    }
    void title(const char *name,uint32_t hm,uint32_t dv,bool shift) const {
        char status[28];
        if (dv>99) dv=0;
        // Same left-to-right order and time anchor as Calc and Apps.
        char time[6] = "--:--";
        if (hm < 1440U) {
            time[0] = char('0' + hm/600U);
            time[1] = char('0' + hm/60U%10U);
            time[3] = char('0' + hm/10U%6U);
            time[4] = char('0' + hm%10U);
        }
        if (dv) snprintf(status,sizeof(status),"%u.%uV %s",
                         unsigned(dv/10),unsigned(dv%10),time);
        else snprintf(status,sizeof(status),"USB %s",time);
        UI_Chrome::topBar(d);
        label(5,0,144,name,UI_COL_INK,12);
        const int x=UI_Chrome::right-6*int(strlen(status));
        if (shift) UI_Chrome::modifier(d,x-21,true);
        const int n=int(strlen(status))-6;
        status[n]=0;
        label(x,3,n*6,status,UI_COL_SECONDARY);
        label(UI_Chrome::right-30,3,30,status+n+1,UI_COL_INK);
    }
    void hint(const char *text,bool error=false) const {
        UI_Chrome::ribbon(d,text,error);
    }
    void badge(int x,int y,int w,const char *text,int shade=UI_COL_INK) const {
        d->draw_round_rect(x,y,w,12,-1,shade);
        center(x,y+2,w,text,UI_COL_WHITE);
    }
    void progress(int index,int n,const char *name) const {
        char step[16];
        snprintf(step,sizeof(step),"%02d / %02d",index+1,n);
        label(8,17,177,name,UI_COL_INK,12);
        center(190,19,60,step,UI_COL_SECONDARY);
        d->draw_hline(8,247,31,UI_COL_RULE);
        bg(8+index*240/n,30,(index+1)*240/n-index*240/n,2,UI_COL_INK);
    }
    void home(const Desk &s,int previous=-1) const {
        static const char *const names[]={"Units","Constants","Base-N","Matrices","Lists","Formulas","Solver","Chance","Complex"};
        static const char *const glyphs[]={"a < > b","c  h  G","0xFF","[a b]","{1,2}","f(x)","x = ?","P(X)","a + bi"};
        static const char *const desc[]={
            "Convert and insert the numeric value", "SI definitions and CODATA 2022",
            "8, 16, 32 or 64-bit register", "M1-M9 editor & MATH tools",
            "L1-L9 editor & MATH tools", "Insert a template at the cursor",
            "Polynomials, linear systems, roots",
            "Density, tails, ranges and quantiles",
            "Rectangular / polar & complex ops"};
        if (previous<0) {
            UI_Chrome::group(d,3,15,250,82);
            for (int i=0;i<3;++i) {
                if(i) d->draw_vline(2+i*84,18,93,UI_COL_RULE);
                d->draw_hline(8+i*84,79+i*84,42,UI_COL_RULE);
                d->draw_hline(8+i*84,79+i*84,69,UI_COL_RULE);
            }
        }
        for (int i=0;i<9;++i) {
            if (previous>=0 && previous!=i && i!=s.sel) continue;
            if (previous>=0) d->beginFrame();
            const int x=6+i%3*84, y=17+i/3*27;
            const bool active=i==s.sel;
            if (active || previous>=0) UI_Chrome::deckTile(d,x,y,76,24,active,UI_COL_WHITE);
            UI_Chrome::index(d,x+5,y+2,char('1'+i));
            center(x+19,y+4,54,glyphs[i],UI_COL_SECONDARY);
            center(x+2,y+11,72,names[i],UI_COL_INK,12);
            if (previous>=0) d->endFrame();
        }
        if (previous>=0) d->beginFrame();
        hint(desc[s.sel]);
        if (previous>=0) d->endFrame();
        else softbar("Prev","Next","Solve","Keys","Open","Calc");
    }
    void guide(int i) const {
        static const char *const help[][5]={
            {"Units","F1/F2 select the group. Type a value.",
             "Up / Down picks the row. L/R: unit.",
             "F3 swaps units. F4 reuses the result.",
             "x^y enters e; (-) changes the sign."},
            {"Constants","Up/Down moves one. L/R jumps four.",
             "F3 toggles Giac _unit attachment.",
             "Dec: decimal. Digits: exact form.",
             "Shift: F4 plain copy, F5 unit copy."},
            {"Base-N","Up/Dn: base. Left/Right: shift a bit.",
             "Width cycles 16,32,64,8. Results wrap.",
             "Logic then Enter, or +/- and Enter.",
             "In HEX use A-F keys or the F4 pad."},
            {"Matrices","Open the grid for M1 through M9.",
             "Slot list: press MATH for Matrix ops.",
             "Pick a slot; Enter to edit, F5 saves.",
             "In Calc use Shift + 4 to open it."},
            {"Lists","Lists L1 through L9 hold your data.",
             "Slot list: press MATH for Vector ops.",
             "Pick a slot; Enter to edit, F5 saves.",
             "In Calc use Shift + 7 to open it."},
            {"Formulas","Up/Down moves one. L/R jumps four.",
             "F5 puts a template at the cursor.",
             "Fill its fields before pressing Enter.",
             "Shift + Down jumps to the next field."},
            {"Solver","F1: mode. F2: size or Calc import.",
             "Enter moves on. F5 runs. ON stops.",
             "F4 copies solve() or a selected root.",
             "Return to Calc; Shift + ) pastes."},
            {"Probability","F1: law. F2: tails, range, Q or PDF.",
             "Enter the highlighted value.",
             "F5 computes. F3 changes chart/data.",
             "F4 copies. F5 inserts the result."},
            {"Complex","F1/F2 or +/- x / pick operation.",
             "F3 swaps Rect / Polar for this pair.",
             "F4 clears current field. F5 computes.",
             "Copy or insert value back into Calc."}
        };
        progress(i,9,help[i][0]);
        for (int j=1;j<=4;++j) label(9,21+j*15,238,help[i][j],j==1 ? UI_COL_INK : UI_COL_HELP,12);
        hint("From Calc: Shift + F5 or Menu then 0");
        softbar("Prev","Next","","","Done","Back");
    }
    Error quantity(const Quantity &q,bool sh) const {
        const Family &f=families[q.group];
        progress(q.group,countOf(families),f.name);
        char out[32];
        const Error error=q.answer(out);
        for (int i=0;i<2;++i) {
            const int y=35+i*32;
            const bool selected=q.focus==i;
            const char *v=i ? (error==Error::None ? out : "...") : (*q.raw ? q.raw : "_");
            UI_Chrome::rowFocus(d,5,y,246,29,selected);
            const int font=strlen(v)<=19 ? 16 : 12;
            label(12,y+(font==16 ? 6 : 8),157,v,i ? UI_COL_INK : UI_COL_HELP,font);
            chip(172,y+8,73,f.units[i?q.dst:q.src].id);
        }
        const char *gu=f.units[q.focus ? q.dst : q.src].giacUnit;
        char msg[48];
        if (sh) {
            if (gu) snprintf(msg,sizeof(msg),"Tag: %s  Val+U: val%s",gu,gu);
            else strcpy(msg,"No Giac unit  Paste / Last / Copy");
        } else if (gu) {
            snprintf(msg,sizeof(msg),"L/R: unit  Giac: %s  SH: Tag",gu);
        } else {
            strcpy(msg,"Up/Dn: row   L/R: unit   x^y: exponent");
        }
        hint(msg);
        softbar(sh?"Tag":"<Group",sh?"Val+U":"Group>",sh?"Paste":"Swap",sh?"Last":"Chain",sh?"Copy":"Insert","Back",sh);
        return error;
    }
    void constant(const Desk &s,bool sh) const {
        const Constant &item=constants[s.constant];
        const bool withUnit=s.const_units && item.giacUnit;
        progress(s.constant,countOf(constants),item.name);
        UI_Chrome::group(d,7,41,42,12,UI_COL_CARD);
        center(7,43,42,item.symbol,UI_COL_INK);
        label(56,38,194,item.display,UI_COL_INK,16);
        label(56,58,194,item.units,UI_COL_SECONDARY,12);
        d->draw_hline(8,247,75,UI_COL_SURFACE);
        label(9,83,239,item.origin==Origin::SI ? "SI  /  defining value" :
              item.origin==Origin::Defined ? "Defined value" : "CODATA 2022  /  measured estimate",UI_COL_SECONDARY);
        char msg[48];
        if (sh) {
            if (withUnit) snprintf(msg,sizeof(msg),"Copy: %s  CpNum: plain",item.giacUnit);
            else strcpy(msg,s.const_units ? "Copy decimal (no Giac unit)" : "Copy decimal without units");
        } else {
            if (withUnit) snprintf(msg,sizeof(msg),"Giac: %s  F3: plain",item.giacUnit);
            else if (item.giacUnit) snprintf(msg,sizeof(msg),"Plain value  F3: +%s",item.giacUnit);
            else strcpy(msg,"Plain value (no Giac unit)");
        }
        hint(msg);
        softbar("Prev","Next",sh?"First":"Unit",sh?"CpNum":"Dec",sh?"Copy":"Digits","Back",sh,
                (!sh && s.const_units) ? 2 : -1);
    }
    void formula(unsigned i) const {
        const Formula &f=forms[i];
        progress(i,countOf(forms),f.name);
        label(9,37,236,"Example",UI_COL_SECONDARY);
        label(9,48,236,f.example,UI_COL_INK,12);
        bg(7,66,242,26,UI_COL_CARD);
        label(14,73,46,"Insert",UI_COL_SECONDARY,12);
        label(65,73,178,f.body,UI_COL_INK,12);
        hint("Enter the missing argument in Calc");
        softbar("Prev","Next","First","","Insert","Back");
    }
    void bits(const char *v,int n,int y,int fg) const {
        char line[36];
        unsigned j=0;
        for (int i=0;i<n;++i) {
            if (i && !(i&7)) line[j++]=' ';
            line[j++]=v[i];
        }
        line[j]=0;
        label(246-6*int(j),y,210,line,fg);
    }
    void word(const Word &w) const {
        static const char *const labels[]={"DEC","HEX","OCT","BIN"};
        static const char *const ops[]={"","AND","OR","XOR","+","-","*","/"};
        char top[32],v[65];
        snprintf(top,sizeof(top),"%u bit  /  %s",unsigned(w.width),w.signedView?"signed":"unsigned");
        label(8,17,152,top,UI_COL_HELP);
        if (w.pending!=Op::None) {
            badge(166,15,42,ops[unsigned(w.pending)],UI_COL_SECONDARY);
            label(213,17,39,w.rhs ? "RHS" : "...");
        }
        for (int i=0;i<4;++i) {
            const int y=29+16*i;
            const bool on=w.row==i;
            const int fg=UI_COL_INK;
            const bool longBits=i==3 && w.width==64;
            UI_Chrome::rowFocus(d,4,y,248,longBits ? 21 : 15,on,i%2 ? UI_COL_CARD : UI_COL_WHITE);
            label(10,y+3,24,labels[i],UI_COL_SECONDARY);
            w.text(i,v);
            if (longBits) {
                bits(v,32,y+1,fg);
                bits(v+32,32,y+11,fg);
            } else if (i==3) bits(v,int(w.width),y+3,fg);
            else label(246-6*int(strlen(v)),y+1,197,v,fg,12);
        }
        if (w.pad==Pad::Hex) {
            hint("Pick A-F once. ON cancels.");
            softbar("A","B","C","D","E","F");
        } else if (w.pad==Pad::Ops) {
            hint("AND, OR and XOR take a second value");
            softbar("AND","OR","XOR","NOT","NEG","Back");
        } else {
            hint(w.pending!=Op::None ? "Enter: compute   F6: cancel operation" :
                 "Up/Dn: base   L/R: shift   F3: logic");
            softbar("Width",w.signedView?"Unsig":"Signed","Logic","A-F",
                    w.pending==Op::None?"Insert":"=",
                    w.pending==Op::None?"Back":"Cancel");
        }
    }

    void eqCell(int x,int y,int w,int h,const char *val,bool selected,
                const char *prefix=nullptr,bool rhs=false) const {
        if (selected) UI_Chrome::tile(d,x,y,w,h,true);
        else bg(x,y,w,h,rhs ? UI_COL_RULE : UI_COL_CARD);
        const int head=prefix?24:0;
        if (prefix) label(x+4,y+(h-8)/2,22,prefix,UI_COL_SECONDARY);
        if (!*val) val="_";
        char buf[24];int max=(w-4-head)/6;
        if (int(strlen(val))>max) {
            memcpy(buf,val,max);buf[max-1]='>';buf[max]=0;
            val=buf;
        }
        label(x+w-2-6*int(strlen(val)),y+(h-8)/2,6*int(strlen(val)),val);
    }
    void eqTrim(const char *name,const char *value,bool fresh) const {
        UI_Chrome::group(d,5,83,54,12,UI_COL_CARD);
        center(5,85,54,name,UI_COL_INK);
        label(68,83,130,*value ? value : "_",UI_COL_INK,12);
        label(206,85,48,fresh?"replace":"typing",UI_COL_SECONDARY);
    }
    void poly(const Sheet &e) const {
        char sel[10]={0};
        const int cols=e.degree>3?4:int(e.degree)+1;
        for (int i=0;i<=e.degree;++i) {
            const int k=e.degree-i;
            const char *v=e.poly[k];
            const int x=4+i%cols*248/cols, y=32+i/cols*24;
            int w=248/cols-2;
            char p[8];
            if (k>=2) snprintf(p,sizeof(p),"x^%d",k);
            else strcpy(p,k?"x":"const");
            const bool active=e.field==i;
            UI_Chrome::tile(d,x,y,w,22,active);
            center(x,y+2,w,p,UI_COL_SECONDARY);
            char b[20];int limit=(w-4)/6;
            if (int(strlen(v))>limit) {
                memcpy(b,v,limit);b[limit-1]='>';b[limit]=0;v=b;
            }
            center(x,y+12,w,*v?v:"_",UI_COL_INK);
            if (active) strcpy(sel,k ? p : "const");
        }
        if (e.degree<=3) {
            char caption[36];
            snprintf(caption,sizeof(caption),"Degree %u   /   descending powers",unsigned(e.degree));
            center(4,63,248,caption,UI_COL_SECONDARY);
        }
        eqTrim(sel,e.poly[e.degree-e.field],e.fresh);
        hint("Arrows: move   Enter: next   x^y: exp");
    }
    void systemGrid(const Sheet &e) const {
        const int n=e.dim, cols=n+1, w=245/cols;
        static const char *const names[]={"x","y","z","t","= b"};
        for (int j=0;j<=n;++j) {
            const int col=j==n?4:j, x=6+j*w;
            center(x,30,w-2,names[col],j==n?UI_COL_INK:UI_COL_SECONDARY);
            for (int i=0;i<n;++i)
                eqCell(x,39+i*11,w-2,10,e.system[i][col],e.field==i*cols+j,nullptr,j==n);
        }
        const int i=e.field/cols,j=e.field%cols;
        const int col=j==n?4:j;
        char sel[12];snprintf(sel,sizeof(sel),"R%d %s",i+1,names[col]);
        eqTrim(sel,e.system[i][col],e.fresh);
        hint("Arrows: cell   Enter: next   F2: size");
    }
    void eqExpr(const Sheet &e,unsigned i) const {
        const bool active=e.field==i;
        const int y=31+17*i;
        const char *s=e.raw[i+e.two()];
        const int n=int(strlen(s)), c=active?int(e.cursor):0;
        const int start=c>32?c-32:0;
        if (active && !e.fresh)
            d->draw_rect(27,y,224,16,UI_COL_INK,UI_COL_WHITE);
        else UI_Chrome::rowFocus(d,5,y,246,16,active);
        label(10,y+4,18,i?"II":"I",UI_COL_SECONDARY);
        if (start) label(23,y+4,6,"<",UI_COL_SECONDARY);
        char line[36]={};
        memcpy(line,s+start,size_t(n-start>34?34:n-start));
        label(31,y+4,204,*line?line:"_",UI_COL_INK);
        if (n-start>34) label(240,y+4,7,">",UI_COL_SECONDARY);
        if (active && !e.fresh)
            d->draw_vline(30+6*(c-start),y+3,y+12,UI_COL_INK);
    }
    void numerical(const Sheet &e) const {
        eqExpr(e,0);
        if (e.two()) eqExpr(e,1);
        else center(4,53,248,"Enter f(x) or a left=right equation",UI_COL_SECONDARY);
        static const char *const names[]={"lo","hi","x0","y0"};
        for (unsigned i=0;i<3u+e.two();++i)
            eqCell(5+124*(i%2),67+(i/2)*16,122,14,e.parm[i],e.field==i+1+e.two(),names[i]);
        if (!e.two()) center(129,86,122,e.degrees?"DEG  /  6 roots max":"RAD  /  6 roots max",UI_COL_SECONDARY);
        hint(e.alpha?"ALPHA: type one letter":e.editingExpr()?
             "X: x  Vars: y  comma: =  L/R: cursor":"lo,hi bound all variables; x0,y0 seed");
    }
    void answer(const Sheet &e) const {
        const Answers &r=e.out;
        const int i=e.pick;
        char a[32],b[32],line[64];
        static const char tags[]="xyzt";
        snprintf(line,sizeof(line),"%s  /  %s",e.modeName(),e.rowAnswers()?
                 "components":e.mode==Mode::Single?(r.limited?"partial list":"roots found"):
                 r.im[i]?"complex pair":"real roots");
        progress(i,r.n,line);
        const int w=246/r.n;
        for (int j=0;j<r.n;++j) {
            char name[6]={0};
            if (e.rowAnswers()) name[0]=tags[j];
            else { name[0]='x';name[1]=char('1'+j); }
            chip(5+w*j,35,w-3,name,i==j);
        }
        calc_decimal::format(a,r.x[i],14);
        if (r.im[i]) {
            calc_decimal::format(b,fabs(r.im[i]),14);
            center(6,52,244,a,UI_COL_INK,12);
            snprintf(line,sizeof(line),"%c %s i",r.im[i]<0?'-':'+',b);
            center(6,67,244,line,UI_COL_INK,12);
        } else center(6,56,244,a,UI_COL_INK,16);
        calc_decimal::format(b,r.error[i],6);
        snprintf(line,sizeof(line),"%s: %s (internal)",e.rowAnswers()?"Max residual":"Residual",b);
        center(5,85,246,line,UI_COL_SECONDARY);
        hint(e.mode==Mode::Single ? "May miss roots. Edit range or x0." :
             e.two() ? "One pair near seed. Change x0,y0." :
             "Select a value to copy or insert");
        softbar("Edit","Prev","Next","Copy","Insert","Back");
    }
    void solver(const Sheet &e,bool sh) const {
        if (e.display) {answer(e);return;}
        static const char *const labels[]={"Poly","Linear","Find x","Find xy"};
        static const char *const issues[]={"","Complete the highlighted number",
            "Leading coefficient cannot be zero","Check scales or use CAS",
            "Close or multiple roots: use CAS","Singular or too close: try CAS",
            "No real roots. Try CAS for complex.","No convergence. Try new seeds or CAS",
            "Check names, parentheses and nesting","Check bounds and starting values",
            "Stopped. Inputs kept.","Text too long","No draft. Type directly or open Calc",
            "Check domain, scale or initial values","Fill a field"};
        for (int i=0;i<4;++i)
            chip(5+i*62,16,60,labels[i],i==int(e.mode));
        if (e.mode==Mode::Poly) poly(e);
        else if (e.mode==Mode::Lines) systemGrid(e);
        else numerical(e);
        if (e.why!=Issue::OK) hint(issues[unsigned(e.why)],true);
        else if (sh) hint(e.editingExpr()?"Paste: clipboard   Import: Calc draft":
                         "Paste: clipboard   Last: Calc result");
        softbar(sh?"<Mode":"Mode",
                e.mode==Mode::Poly?(sh?"Deg-":"Degree"):e.mode==Mode::Lines?(sh?"Size-":"Size"):
                e.editingExpr()?"Import":"Eqn",sh?"Paste":"Clear",
                sh&&!e.editingExpr()?"Last":"CAS","Solve","Back",sh);
    }

    void distributionTabs(const chance::Fields &f) const {
        static const char *const labels[]={"Norm","t","Chi2","F","Bin","Pois"};
        for (int i=0;i<6;++i) chip(5+41*i,16,40,labels[i],i==int(f.law));
    }
    void chanceForm(const chance::Fields &f,bool sh) const {
        distributionTabs(f);
        label(7,31,106,f.name(),UI_COL_INK,12);
        center(125,33,122,f.task(),UI_COL_HELP);
        for (unsigned i=0;i<f.fields();++i) {
            const bool top=i<f.count(),on=i==f.focus;
            const bool dual=top?f.dual():f.query==chance::Query::Range;
            const int x=5+124*int(top?i:i-f.count()),y=top?45:72,w=dual?122:246;
            UI_Chrome::tile(d,x,y,w,25,on);
            label(x+6,y+2,w-12,f.label(i),UI_COL_SECONDARY);
            if (on && !dual) label(x+185,y+2,58,f.fresh?"Replace":"Typing",UI_COL_MUTED);
            const char *v=f.read(i);
            label(x+6,y+11,w-12,*v?v:"_",UI_COL_INK,12);
        }
        static const char *const issues[]={"","Check the input range","Std dev: 0.0001 to 1000000",
            "Degrees of freedom: integer 1..1000","Trials: integer 1..2000",
            "Rate: 0 to 1000","Success p must be in [0,1]","Integer k: -10000 to 10000",
            "Lower cannot exceed upper","Target p: 1e-9 to 0.999999999",
            "No convergence. Check parameters.","Beyond numeric precision",
            "Infinite density at zero","Stopped. Inputs kept.","Complete the highlighted field"};
        if (f.why!=chance::Status::OK) hint(issues[unsigned(f.why)],true);
        else hint(sh?"Paste: clipboard   Last: Calc result":"Up/Dn: field  L/R: task  Enter: next");
        softbar(sh?"<Law":"Law",sh?"<Task":"Task",sh?"Paste":"Clear",sh?"Last":"Help","Run","Back",sh);
    }
    void chanceHelp(const chance::Fields &f) const {
        distributionTabs(f);
        static const char *const lines[]={"Mean: +/-1e6. Std dev: 1e-4 to 1e6.",
            "Student t: integer df from 1 to 1000.",
            "Chi-square: integer df from 1 to 1000.",
            "F: numerator df then denominator df.",
            "n: 1..2000. Success p: 0 through 1.",
            "Rate: 0..1000. k takes whole values."};
        label(7,34,242,lines[unsigned(f.law)],UI_COL_INK);
        label(7,48,242,f.mass()?"Tails and range include endpoints.":
              "Density is height, not probability.",UI_COL_HELP);
        label(7,62,242,f.mass()?"Q(p): first k with CDF at least p.":"Q(p) is the inverse CDF.",UI_COL_HELP);
        label(7,76,242,"Only a window is drawn. Tails count.",UI_COL_HELP);
        hint("Shift + F1 or F2 steps backwards");
        softbar("","","","Close","Done","Back");
    }
    void chart(const chance::Chart &a) const {
        constexpr int left=14,base=84,w=chance::Chart::span;
        d->draw_hline(left,left+w-1,base,119);
        int prior=-1;
        for (int i=0;i<a.count;++i) {
            const int x=left+i*w/a.count;
            const int width=left+(i+1)*w/a.count-x;
            const int height=a.cols[i]&63;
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
            center(124,88,8,"0",UI_COL_MUTED);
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
        label(8,88,116,a0,UI_COL_SECONDARY);
        label(248-int(strlen(a1))*6,88,116,a1,UI_COL_SECONDARY);
        if (a.clipLeft) label(3,63,10,"<",UI_COL_INK);
        if (a.clipRight) label(246,63,10,">",UI_COL_INK);
    }
    void chanceAnswer(const chance::Fields &f,const chance::Chart &a) const {
        using chance::Query;
        bool tail=f.query==Query::Left || f.query==Query::Right;
        char v[32],line[64];
        calc_decimal::format(v,a.value,10);
        const char *caption=tail ? (f.query==Query::Left?"P(X <= %s)":"P(X >= %s)") :
             f.query==Query::Range?"P(%s<=X<=%s)" :
             f.query==Query::Inverse?"Q(%s)":f.mass()?"P(X = %s)":"f(%s)";
        snprintf(line,sizeof(line),caption,f.query==Query::Inverse?f.p:f.x,f.y);
        center(5,17,246,line,UI_COL_HELP);
        label(8,32,76,f.name(),UI_COL_HELP,12);
        center(86,29,164,v,UI_COL_INK,16);
        if (f.details) {
            d->draw_hline(7,248,48,UI_COL_BORDER);
            for (unsigned i=0;i<f.fields();++i) {
                const int pos=52+i*11;
                label(12,pos,112,f.label(i),UI_COL_SECONDARY);
                label(134,pos,110,f.read(i),UI_COL_INK);
            }
        } else chart(a);
        if (f.details) hint("Inputs used for this result");
        else if (a.clipLeft || a.clipRight) hint("Cut off-screen; result includes tails");
        else if (tail && a.value==1) hint("At or near 1. Check the other tail.");
        else if (f.query==Query::Density && !f.mass()) hint("Density is height, not area");
        else if (f.query==Query::Inverse && f.mass()) hint("First k where CDF reaches target");
        else hint(f.mass()?"Shaded bars include the endpoints":
                        "Shading is a guide, not the integral");
        softbar("Edit",tail?"Tail":"Task",f.details?"Graph":"Data","Copy","Insert","Back");
    }
    void probability(const Desk &s,bool sh) const {
        if (s.stats.result) chanceAnswer(s.stats,s.sheet.chart);
        else if (s.stats.help) chanceHelp(s.stats);
        else chanceForm(s.stats,sh);
    }
    void complexForm(const ComplexPage &f,bool sh) const {
        progress(int(f.op),9,f.operation());
        for (unsigned i=0;i<f.fields();++i) {
            const bool on=i==f.focus;
            const unsigned j=i/2;
            const int y=34+16*i;
            const bool p=f.src[j].polarInput;
            UI_Chrome::rowFocus(d,6,y,244,15,on,j?UI_COL_CARD:UI_COL_WHITE);
            char name[16];
            snprintf(name,sizeof(name),"%c  %s",char('A'+j),p ? (i%2?"Angle":"Radius") :
                                                              (i%2?"Imag":"Real"));
            label(12,y+3,78,name,UI_COL_SECONDARY);
            label(94,y+3,151,*f.raw[i]?f.raw[i]:"_",UI_COL_INK);
        }
        if (f.fields()==2) {
            center(4,72,248,"+  -  x  /   choose a second input",UI_COL_HELP);
            center(4,85,248,"(-) for sign.   F1/F2: operation",UI_COL_SECONDARY);
        }
        if (f.why!=plane::Why::OK) hint(f.message(),true);
        else hint(sh?"Paste: clipboard   Last: Calc result":"Up/Dn: field   F3: Rect/Polar   F4: Clr");
        softbar("Op -","Op +",sh?"Paste":f.src[f.focus/2].polarInput?"Rect":"Polar",
                sh?"Last":"Clr","Run","Back",sh);
    }
    void complexValue(const ComplexPage &f) const {
        const char *const parts[]={"Number","Real","Imag","Mod","Arg"};
        label(8,19,68,f.degrees?"DEG":"RAD",UI_COL_SECONDARY);
        center(80,17,171,f.operation(),UI_COL_INK,12);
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
            if (j==4 && f.z.zero()) strcpy(value,"undefined");else f.single(j,value);
            UI_Chrome::rowFocus(d,82,row,168,15,selected,UI_COL_CARD);
            label(86,row+3,31,parts[j],UI_COL_SECONDARY);
            label(119,row+3,129,value,UI_COL_INK);
        }
        if (f.why!=plane::Why::OK) hint(f.message(),true);
        else if (!f.output) hint("Whole complex value   L/R: component");
        else if (f.output==4 && f.z.zero()) hint("Zero has no argument",true);
        else hint("Copy / insert the selected component");
        softbar("Edit","Prev","Next","Copy","Insert","Back");
    }
    void slotCard(const CalcGrid &g,const workbook::Picker &p,bool second,bool dual) const {
        const unsigned slot=second?p.b(g.slot):p.a(g.slot);
        const auto a=shape(g,slot);
        const bool on=p.second==second;
        const int x=second?130:7,w=dual?118:241;
        UI_Chrome::tile(d,x,36,w,35,on);
        char name[12];snprintf(name,sizeof(name),"%c : %c%u",second?'B':'A',g.matrix?'M':'L',slot+1);
        center(x,39,w,name,UI_COL_INK,12);
        char size[24];
        if (!a.usable(g.matrix)) strcpy(size,a.empty()?"Empty":"Other");
        else if (g.matrix) snprintf(size,sizeof(size),"%u x %u",a.rows,a.columns);
        else snprintf(size,sizeof(size),"%u entries",a.rows);
        center(x,56,w,size,UI_COL_SECONDARY);
    }
    void slotTools(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,
                   bool sh,const char *toast) const {
        d->resetClip();d->beginFrame();
        title(g.matrix?"Matrix tools":"Vector tools",hm,dv,sh);
        bg(0,14,256,98,UI_COL_WHITE);
        const auto &item=p.choice(g.matrix);
        progress(p.item,p.count(g.matrix),item.name);
        slotCard(g,p,false,item.two());
        if (item.two()) slotCard(g,p,true,true);
        char text[32];
        if (p.emit(g.matrix,g.slot,text)) center(6,77,244,text,UI_COL_INK,16);
        const char *issue=slotIssue(g,p);
        if (toast || issue) hint(toast?toast:issue,true);
        else hint("L/R or 1-9: slot   Up/Down: operation");
        softbar(item.two()?"A / B":"",sh?"Op -":"Op +","Edit","Insert","Eval","Slots",sh);
        d->resetClip();d->endFrame();
    }
    void render(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
        static const char *const titles[]={"Study Lab","Units","Constants","Base-N","Formulas","Key map","Solver","Probability","Complex"};
        static const char *const errors[]={
            "", "Complete the number", "Below absolute zero", "Out of numeric range",
            "Not enough room", "Move outside the term first", "Digit not in this base",
            "Value too large for this width", "Finish or cancel pending operation",
            "Division by zero"};
        d->resetClip(); d->beginFrame();
        title(s.page==Algebra ? (s.sheet.degrees?"Complex  /  DEG":"Complex  /  RAD"):
              s.page==Solver && s.sheet.num() ? (s.sheet.degrees?"Solver  /  DEG":"Solver  /  RAD"):
              titles[s.page],hm,dv,sh);
        bg(0,14,256,98,UI_COL_WHITE);
        Error e=s.error;
        switch (s.page) {
        case Home:home(s);break;
        case Solver:solver(s.sheet,sh);break;
        case Probability:probability(s,sh);break;
        case Algebra:
            if (s.sheet.cpx.visible) complexValue(s.sheet.cpx);
            else complexForm(s.sheet.cpx,sh);
            break;
        case Keys:guide(s.sel);break;
        case Units:{
            Error state=quantity(s.q,sh);
            if (e==Error::None && state!=Error::Input) e=state;
            break;
        }
        case Constants:constant(s,sh);break;
        case Bits:word(s.reg);break;
        case Forms:formula(s.formula);break;
        }
        if (e!=Error::None) hint(errors[unsigned(e)],true);
        else if (toast) hint(toast,true);
        d->resetClip();d->endFrame();
    }
};
} // namespace study

