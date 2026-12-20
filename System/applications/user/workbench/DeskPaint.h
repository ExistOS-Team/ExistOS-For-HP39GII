#pragma once
#include "../../../graphics/UILang.h"
#include "Desk.h"
#include "UICore.h"
#include "UI_Config.h"
#include "UIClock.h"
#include <stdio.h>

namespace study {
// Layout units are pixels. 14 + 98 + 15 = 127, including separators.
// Reserve the entire final strip for hardware softkeys, never a seventh label.
struct Paint {
    UI_Display *d;
    void label(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        if (font==8 && UIFontIsLabel(text)) { font=12; y-=2; }
        d->draw_text_clipped(x,y,w,font,fg,-1,text);
    }
    void center(int x,int y,int w,const char *text,int fg=UI_COL_INK,int font=8) const {
        if (font==8 && UIFontIsLabel(text)) { font=12; y-=2; }
        d->draw_text_centered(x,y,w,font,fg,-1,text);
    }
    void bg(int x,int y,int w,int h,int shade) const {
        d->draw_rect(x,y,w,h,-1,shade);
    }
    void chip(int x,int y,int w,const char *text,bool selected=false) const {
        center(x,y+2,w,text,UI_COL_INK);
        if (selected) bg(x+(w-18)/2,y+(UIFontIsLabel(text)?12:11),18,2,UI_COL_INK);
    }
    void softbar(const char *a,const char *b,const char *c,const char *e,
                 const char *f,const char *g,bool shiftCue=false,int active=-1) const {
        const char *keys[6]={a,b,c,e,f,g};
        UI_SoftBar::paint(d,keys,active,shiftCue);
    }
    void title(const char *name,uint32_t hm,uint32_t dv,bool shift) const {
        char battery[12], time[7];
        if (dv>99) dv=0;
        // Same left-to-right order and time anchor as Calc and Apps.
        const int clock_w = 6 * UIClockMinuteText(time,hm);
        if (dv) snprintf(battery,sizeof(battery),"%u.%uV",unsigned(dv/10),unsigned(dv%10));
        else strcpy(battery,"USB");
        const int battery_w = 6 * int(strlen(battery));
        const int tx = UI_Chrome::right - clock_w;
        const int bx = tx - 6 - battery_w;
        UI_Chrome::topBar(d);
        label(5,0,144,name,UI_COL_INK,12);
        if (shift) UI_Chrome::modifier(d,bx-21,true);
        label(bx,3,battery_w,battery,UI_COL_SECONDARY);
        label(tx,3,clock_w,time,UI_COL_INK);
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
        static const char *const namesZh[]={"\x1f" "单位","\x1f" "常数","\x1f" "进制","\x1f" "矩阵","\x1f" "列表","\x1f" "公式","\x1f" "解题","\x1f" "概率","\x1f" "复数"};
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
            center(x+2,y+11,72,(ui_language_zh ? namesZh : names)[i],UI_COL_INK,12);
            if (previous>=0) d->endFrame();
        }
        if (previous>=0) d->beginFrame();
        static const char *const descZh[]={"\x1f" "换算并插入数值","\x1f" "国际单位与 CODATA 2022","\x1f" "8 至 64 位寄存器",
            "\x1f" "M1-M9 编辑与运算","\x1f" "L1-L9 编辑与运算","\x1f" "将模板插入光标位置",
            "\x1f" "多项式、方程组、数值求根","\x1f" "密度、尾部、区间与分位数","\x1f" "直角坐标、极坐标和复数运算"};
        hint((ui_language_zh ? descZh : desc)[s.sel]);
        if (previous>=0) d->endFrame();
        else softbar(UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("Solve","求解"),UI_TR("Keys","按键"),UI_TR("Open","打开"),UI_TR("Calc","计算"));
    }
    void guide(int i) const {
        const char *const help[][5]={
            {UI_TR("Units","单位换算"),UI_TR("F1/F2 select the group. Type a value.","F1/F2 选类别，再输入数值"),
             UI_TR("Up / Down picks the row. L/R: unit.","上下选行，左右换单位"),
             UI_TR("F3 swaps units. F4 reuses the result.","F3 对调单位，F4 沿用结果"),
             UI_TR("x^y enters e; (-) changes the sign.","x^y 输入 e，(-) 改正负")},
            {UI_TR("Constants","常数"),UI_TR("Up/Down moves one. L/R jumps four.","上下逐项，左右跳四项"),
             UI_TR("F3 toggles Giac _unit attachment.","F3 切换 Giac 单位后缀"),
             UI_TR("Dec: decimal. Digits: exact form.","小数：近似值，位数：精确形式"),
             UI_TR("Shift: F4 plain copy, F5 unit copy.","SHIFT 层：F4 裸值，F5 带单位")},
            {UI_TR("Base-N","进制运算"),UI_TR("Up/Dn: base. Left/Right: shift a bit.","上下换进制，左右移一位"),
             UI_TR("Width cycles 16,32,64,8. Results wrap.","位宽 16/32/64/8，溢出回绕"),
             UI_TR("Logic then Enter, or +/- and Enter.","选逻辑或加减，再按 ENTER"),
             UI_TR("In HEX use A-F keys or the F4 pad.","十六进制用 A-F 或 F4 面板")},
            {UI_TR("Matrices","矩阵"),UI_TR("Open the grid for M1 through M9.","矩阵槽 M1 至 M9"),
             UI_TR("Slot list: press MATH for Matrix ops.","在槽位目录按 MATH 选矩阵运算"),
             UI_TR("Pick a slot; Enter to edit, F5 saves.","选槽，ENTER 编辑，F5 保存"),
             UI_TR("In Calc use Shift + 4 to open it.","Calc 中按 SHIFT+4 打开")},
            {UI_TR("Lists","列表"),UI_TR("Lists L1 through L9 hold your data.","数据列表 L1 至 L9"),
             UI_TR("Slot list: press MATH for Vector ops.","在槽位目录按 MATH 选向量运算"),
             UI_TR("Pick a slot; Enter to edit, F5 saves.","选槽，ENTER 编辑，F5 保存"),
             UI_TR("In Calc use Shift + 7 to open it.","Calc 中按 SHIFT+7 打开")},
            {UI_TR("Formulas","公式模板"),UI_TR("Up/Down moves one. L/R jumps four.","上下逐项，左右跳四项"),
             UI_TR("F5 puts a template at the cursor.","F5 在光标处插入模板"),
             UI_TR("Fill its fields before pressing Enter.","填齐参数再按 ENTER"),
             UI_TR("Shift + Down jumps to the next field.","SHIFT+下键跳到下一项参数")},
            {UI_TR("Solver","解题器"),UI_TR("F1: mode. F2: size or Calc import.","F1 模式，F2 规模或导入"),
             UI_TR("Enter moves on. F5 runs. ON stops.","ENTER 下一项，F5 求解，ON 停止"),
             UI_TR("F4 copies solve() or a selected root.","F4 复制 solve() 或选中的根"),
             UI_TR("Return to Calc; Shift + ) pastes.","返回 Calc，SHIFT+) 粘贴")},
            {UI_TR("Probability","概率"),UI_TR("F1: law. F2: tails, range, Q or PDF.","F1 分布，F2 选尾部、区间或 Q 等"),
             UI_TR("Enter the highlighted value.","填入高亮参数"),
             UI_TR("F5 computes. F3 changes chart/data.","F5 计算，F3 切图与数据"),
             UI_TR("F4 copies. F5 inserts the result.","结果页：F4 复制，F5 插入")},
            {UI_TR("Complex","复数"),UI_TR("F1/F2 or +/- x / pick operation.","F1/F2 或四则键选择运算"),
             UI_TR("F3 swaps Rect / Polar for this pair.","F3 切换直角坐标或极坐标"),
             UI_TR("F4 clears current field. F5 computes.","F4 清空当前项，F5 求值"),
             UI_TR("Copy or insert value back into Calc.","复制或插入数值到 Calc")}
        };
        progress(i,9,help[i][0]);
        for (int j=1;j<=4;++j) label(9,21+j*15,238,help[i][j],j==1 ? UI_COL_INK : UI_COL_HELP,12);
        hint(UI_TR("From Calc: Shift + F5 or Menu then 0","Calc：SHIFT+F5 或菜单后按 0"));
        softbar(UI_TR("Prev","上项"),UI_TR("Next","下项"),"","",UI_TR("Done","完成"),UI_TR("Back","返回"));
    }
    Error quantity(const Quantity &q,bool sh) const {
        const Family &f=families[q.group];
        static const char *const zh[]={"长度","温度","质量","速度","面积","体积","时间","压强",
            "能量","功率","力","角度","数据","频率","加速度","温差"};
        static_assert(countOf(zh)==countOf(families),"unit family names");
        progress(q.group,countOf(families),ui_language_zh ? zh[q.group] : f.name);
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
        char msg[84];
        if (sh) {
            if (gu) snprintf(msg,sizeof(msg),UI_TR("Tag: %s  Val+U: val%s","单位 %s，量值 val%s"),gu,gu);
            else strcpy(msg,UI_TR("No Giac unit  Paste / Last / Copy","无 Giac 单位，可粘贴、取值、复制"));
        } else if (gu) {
            snprintf(msg,sizeof(msg),UI_TR("L/R: unit  Giac: %s  SH: Tag","左右换单位，Giac：%s"),gu);
        } else {
            strcpy(msg,UI_TR("Up/Dn: row   L/R: unit   x^y: exponent","上下选行，左右换单位，x^y 输入 e"));
        }
        hint(msg);
        softbar(sh?UI_TR("Tag","单位"):UI_TR("<Group","上组"),sh?UI_TR("Val+U","量值"):UI_TR("Group>","下组"),sh?UI_TR("Paste","粘贴"):UI_TR("Swap","交换"),sh?UI_TR("Last","上次"):UI_TR("Chain","沿用"),sh?UI_TR("Copy","复制"):UI_TR("Insert","插入"),UI_TR("Back","返回"),sh);
        return error;
    }
    void constant(const Desk &s,bool sh) const {
        const Constant &item=constants[s.constant];
        const bool withUnit=s.const_units && item.giacUnit;
        static const char *const zh[]={"光速","标准重力加速度","引力常数","普朗克常数","元电荷","玻尔兹曼常数",
            "阿伏伽德罗常数","摩尔气体常数","法拉第常数","标准大气压","电子质量","质子质量","原子质量单位",
            "精细结构常数","真空电容率","真空磁导率","铯跃迁频率","发光效能"};
        static_assert(countOf(zh)==countOf(constants),"constant names");
        progress(s.constant,countOf(constants),ui_language_zh ? zh[s.constant] : item.name);
        UI_Chrome::group(d,7,41,42,12,UI_COL_CARD);
        center(7,43,42,item.symbol,UI_COL_INK);
        label(56,38,194,item.display,UI_COL_INK,16);
        label(56,58,194,item.units,UI_COL_SECONDARY,12);
        d->draw_hline(8,247,75,UI_COL_SURFACE);
        label(9,83,239,item.origin==Origin::SI ? UI_TR("SI  /  defining value","国际单位制定义值") :
              item.origin==Origin::Defined ? UI_TR("Defined value","定义值") :
                                     UI_TR("CODATA 2022  /  measured estimate","CODATA 2022 测量估计"),UI_COL_SECONDARY);
        char msg[84];
        if (sh) {
            if (withUnit) snprintf(msg,sizeof(msg),UI_TR("Copy: %s  CpNum: plain","复制 %s，F4 裸值"),item.giacUnit);
            else strcpy(msg,s.const_units ? UI_TR("Copy decimal (no Giac unit)","无 Giac 单位，复制小数") : UI_TR("Copy decimal without units","复制不带单位的小数"));
        } else {
            if (withUnit) snprintf(msg,sizeof(msg),UI_TR("Giac: %s  F3: plain","Giac：%s，F3 裸值"),item.giacUnit);
            else if (item.giacUnit) snprintf(msg,sizeof(msg),UI_TR("Plain value  F3: +%s","裸值，F3 加 %s"),item.giacUnit);
            else strcpy(msg,UI_TR("Plain value (no Giac unit)","裸值（无 Giac 单位）"));
        }
        hint(msg);
        softbar(UI_TR("Prev","上项"),UI_TR("Next","下项"),sh?UI_TR("First","首项"):UI_TR("Unit","单位"),sh?UI_TR("CpNum","裸值"):UI_TR("Dec","小数"),sh?UI_TR("Copy","复制"):UI_TR("Digits","位数"),UI_TR("Back","返回"),sh,
                (!sh && s.const_units) ? 2 : -1);
    }
    void formula(unsigned i) const {
        const Formula &f=forms[i];
        static const char *const zh[]={"方程","方程组","数值求根","行列式","行化简","特征值",
            "复数的模","辐角","共轭复数","导数","积分","多项式分解"};
        static_assert(countOf(zh)==countOf(forms),"formula names");
        progress(i,countOf(forms),ui_language_zh ? zh[i] : f.name);
        label(9,37,236,UI_TR("Example","示例"),UI_COL_SECONDARY);
        label(9,48,236,f.example,UI_COL_INK,12);
        bg(7,66,242,26,UI_COL_CARD);
        label(14,73,46,UI_TR("Insert","插入"),UI_COL_SECONDARY,12);
        label(65,73,178,f.body,UI_COL_INK,12);
        hint(UI_TR("Enter the missing argument in Calc","请在 Calc 补齐参数"));
        softbar(UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("First","首项"),"",UI_TR("Insert","插入"),UI_TR("Back","返回"));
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
        snprintf(top,sizeof(top),w.signedView ? UI_TR("%u bit  /  signed","%u 位  /  有符号") :
                    UI_TR("%u bit  /  unsigned","%u 位  /  无符号"),unsigned(w.width));
        label(8,17,152,top,UI_COL_HELP);
        if (w.pending!=Op::None) {
            badge(166,15,42,ops[unsigned(w.pending)],UI_COL_SECONDARY);
            label(213,17,39,w.rhs ? UI_TR("RHS","右项") : "...");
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
            hint(UI_TR("Pick A-F once. ON cancels.","选一个 A-F，ON 取消"));
            softbar("A","B","C","D","E","F");
        } else if (w.pad==Pad::Ops) {
            hint(UI_TR("AND, OR and XOR take a second value","AND、OR、XOR 需要第二个数"));
            softbar("AND","OR","XOR","NOT","NEG",UI_TR("Back","返回"));
        } else {
            hint(w.pending!=Op::None ? UI_TR("Enter: compute   F6: cancel operation","ENTER 计算，F6 取消") :
                 UI_TR("Up/Dn: base   L/R: shift   F3: logic","上下换进制，左右移位，F3 逻辑"));
            softbar(UI_TR("Width","位宽"),w.signedView?UI_TR("Unsig","无符号"):UI_TR("Signed","有符号"),UI_TR("Logic","逻辑"),"A-F",
                    w.pending==Op::None?UI_TR("Insert","插入"):"=",
                    w.pending==Op::None?UI_TR("Back","返回"):UI_TR("Cancel","取消"));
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
        label(206,85,48,fresh?UI_TR("replace","重填"):UI_TR("typing","输入"),UI_COL_SECONDARY);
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
            snprintf(caption,sizeof(caption),UI_TR("Degree %u   /   descending powers","%u 次 / 高次在前"),unsigned(e.degree));
            center(4,63,248,caption,UI_COL_SECONDARY);
        }
        eqTrim(sel,e.poly[e.degree-e.field],e.fresh);
        hint(UI_TR("Arrows: move   Enter: next   x^y: exp","方向键移项 ENTER 下项 x^y 指数"));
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
        hint(UI_TR("Arrows: cell   Enter: next   F2: size","方向键移格 ENTER 下项 F2 规模"));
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
        else center(4,53,248,UI_TR("Enter f(x) or a left=right equation","输入 f(x) 或等式"),UI_COL_SECONDARY);
        static const char *const names[]={"lo","hi","x0","y0"};
        for (unsigned i=0;i<3u+e.two();++i)
            eqCell(5+124*(i%2),67+(i/2)*16,122,14,e.parm[i],e.field==i+1+e.two(),names[i]);
        if (!e.two()) center(129,86,122,e.degrees?UI_TR("DEG  /  6 roots max","DEG 限 6 根"):
                            UI_TR("RAD  /  6 roots max","RAD 限 6 根"),UI_COL_SECONDARY);
        hint(e.alpha?UI_TR("ALPHA: type one letter","ALPHA 输入一个字母"):e.editingExpr()?
             UI_TR("X: x  Vars: y  comma: =  L/R: cursor","X: x  VARS: y  ,: =  左右移位"):
             UI_TR("lo,hi bound all variables; x0,y0 seed","lo,hi 为范围 x0,y0 为初值"));
    }
    void answer(const Sheet &e) const {
        const Answers &r=e.out;
        const int i=e.pick;
        char a[32],b[32],line[64];
        static const char tags[]="xyzt";
        if (ui_language_zh) {
            const char *mode=e.mode==Mode::Poly ? "多项式" : e.mode==Mode::Lines ? "线性方程" :
                e.two() ? "求 x,y" : "求 x";
            const char *kind=e.rowAnswers() ? "分量" : e.mode==Mode::Single ?
                (r.limited ? "部分根" : "已找到根") : r.im[i] ? "共轭复根" : "实根";
            snprintf(line,sizeof(line),UI_UTF8_MARK "%s  /  %s",mode,kind);
        } else snprintf(line,sizeof(line),"%s  /  %s",e.modeName(),e.rowAnswers()?
                        "components":e.mode==Mode::Single?(r.limited?"partial list":"roots found"):
                        r.im[i]?"complex pair":"real roots");
        progress(i,r.n,line);
        const int w=246/r.n;
        for (int j=0;j<r.n;++j) {
            char name[6]={0};
            if (e.rowAnswers()) name[0]=tags[j];
            else { name[0]='x';name[1]=char('1'+j); }
            // Each root is a browse choice for Copy/Insert, not a
            // persistent mode tab. Keep the tabs' underline elsewhere.
            const int x=5+w*j;
            UI_Chrome::browseFocus(d,x,35,w-3,14,i==j);
            center(x,37,w-3,name,UI_COL_INK);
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
            snprintf(line,sizeof(line),UI_UTF8_MARK "%s: %s",e.rowAnswers()?"最大代入差":"代入差",b);
        else snprintf(line,sizeof(line),"%s: %s (internal)",e.rowAnswers()?"Max residual":"Residual",b);
        center(5,85,246,line,UI_COL_SECONDARY);
        hint(e.mode==Mode::Single ? UI_TR("May miss roots. Edit range or x0.","可能漏根，可调整范围或 x0") :
             e.two() ? UI_TR("One pair near seed. Change x0,y0.","仅找初值附近的解，可改 x0、y0") :
             UI_TR("Select a value to copy or insert","选择要复制或插入的值"));
        softbar(UI_TR("Edit","编辑"),UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
    }
    void solver(const Sheet &e,bool sh) const {
        if (e.display) {answer(e);return;}
        const char *const labels[]={UI_TR("Poly","多项式"),UI_TR("Linear","线性"),UI_TR("Find x","求 x"),UI_TR("Find xy","求 x y")};
        const char *const issues[]={"",UI_TR("Complete the highlighted number","请输入完整数值"),
            UI_TR("Leading coefficient cannot be zero","首项系数不能为零"),UI_TR("Check scales or use CAS","检查数值量级，或使用 CAS"),
            UI_TR("Close or multiple roots: use CAS","有近似重合根，请用 CAS"),UI_TR("Singular or too close: try CAS","矩阵奇异或近似奇异，试用 CAS"),
            UI_TR("No real roots. Try CAS for complex.","无实根，请用 CAS 求复根"),UI_TR("No convergence. Try new seeds or CAS","未收敛，请换初值或用 CAS"),
            UI_TR("Check names, parentheses and nesting","检查名称、括号及嵌套"),UI_TR("Check bounds and starting values","检查范围与初值"),
            UI_TR("Stopped. Inputs kept.","已停止，保留输入"),UI_TR("Text too long","文本太长"),UI_TR("No draft. Type directly or open Calc","没有草稿，可直接输入或打开 Calc"),
            UI_TR("Check domain, scale or initial values","检查定义域、量级或初值"),UI_TR("Fill a field","请填写一项")};
        for (int i=0;i<4;++i)
            chip(5+i*62,16,60,labels[i],i==int(e.mode));
        if (e.mode==Mode::Poly) poly(e);
        else if (e.mode==Mode::Lines) systemGrid(e);
        else numerical(e);
        if (e.why!=Issue::OK) hint(issues[unsigned(e.why)],true);
        else if (sh) hint(e.editingExpr()?UI_TR("Paste: clipboard   Import: Calc draft","粘贴剪贴板，或导入 Calc 草稿"):
                         UI_TR("Paste: clipboard   Last: Calc result","粘贴剪贴板，或取 Calc 结果"));
        softbar(sh?"<Mode":UI_TR("Mode","模式"),
                e.mode==Mode::Poly?(sh?"Deg-":UI_TR("Degree","次数")):e.mode==Mode::Lines?(sh?"Size-":UI_TR("Size","规模")):
                e.editingExpr()?UI_TR("Import","导入"):UI_TR("Eqn","方程"),sh?UI_TR("Paste","粘贴"):UI_TR("Clear","清空"),
                sh&&!e.editingExpr()?UI_TR("Last","上次"):"CAS",UI_TR("Solve","求解"),UI_TR("Back","返回"),sh);
    }

    void distributionTabs(const chance::Fields &f) const {
        static const char *const labels[]={"Norm","t","Chi2","F","Bin","Pois"};
        for (int i=0;i<6;++i) chip(5+41*i,16,40,labels[i],i==int(f.law));
    }
    static const char *probName(const chance::Fields &f) {
        static const char *const zh[]={"正态",UI_UTF8_MARK "t 分布","卡方",UI_UTF8_MARK "F 分布","二项","泊松"};
        return ui_language_zh ? zh[unsigned(f.law)] : f.name();
    }
    static const char *probField(const chance::Fields &f,unsigned i) {
        if (!ui_language_zh) return f.label(i);
        using chance::Law;
        using chance::Query;
        if (i<f.count()) {
            switch (f.law) {
            case Law::Normal:return i?"标准差":"均值";
            case Law::Student:case Law::Chi2:return "自由度";
            case Law::Fisher:return i?"分母自由度":"分子自由度";
            case Law::Binomial:return i?"成功概率 p":"试验次数 n";
            case Law::Poisson:return "发生率";
            }
        }
        if (f.query==Query::Inverse) return "目标概率 p";
        if (f.query==Query::Range) return i==f.count()?"下限":"上限";
        return f.mass()?"计数 k":"数值 x";
    }
    static const char *probTask(const chance::Fields &f) {
        if (f.query==chance::Query::Inverse) return UI_TR("Quantile","分位数");
        if (f.query==chance::Query::Density)
            return f.mass()?UI_TR("Mass P(X=k)","概率 P(X=k)"):UI_TR("Density f(x)","密度 f(x)");
        return f.task();
    }
    void chanceForm(const chance::Fields &f,bool sh) const {
        distributionTabs(f);
        label(7,31,106,probName(f),UI_COL_INK,12);
        center(125,33,122,probTask(f),UI_COL_HELP);
        for (unsigned i=0;i<f.fields();++i) {
            const bool top=i<f.count(),on=i==f.focus;
            const bool dual=top?f.dual():f.query==chance::Query::Range;
            const int x=5+124*int(top?i:i-f.count()),y=top?45:72,w=dual?122:246;
            const bool zh=ui_language_zh;
            UI_Chrome::tile(d,x,y,w,zh?26:25,on);
            label(x+6,y+(zh?1:2),w-12,probField(f,i),UI_COL_SECONDARY,zh?12:8);
            if (on && !dual) label(x+185,y+(zh?1:2),58,
                f.fresh?UI_TR("Replace","覆盖"):UI_TR("Typing","输入"),UI_COL_MUTED,zh?12:8);
            const char *v=f.read(i);
            label(x+6,y+(zh?13:11),w-12,*v?v:"_",UI_COL_INK,12);
        }
        const char *const issues[]={"",UI_TR("Check the input range","检查输入范围"),UI_TR("Std dev: 0.0001 to 1000000","标准差：0.0001 至 1000000"),
            UI_TR("Degrees of freedom: integer 1..1000","自由度：1 至 1000 的整数"),UI_TR("Trials: integer 1..2000","试验次数：整数 1 至 2000"),
            UI_TR("Rate: 0 to 1000","发生率：0 至 1000"),UI_TR("Success p must be in [0,1]","成功概率 p 须在 [0,1]"),UI_TR("Integer k: -10000 to 10000","k 须为 -10000 至 10000 的整数"),
            UI_TR("Lower cannot exceed upper","下限不得大于上限"),UI_TR("Target p: 1e-9 to 0.999999999","p：1e-9 至 0.999999999"),
            UI_TR("No convergence. Check parameters.","未收敛，请检查参数"),UI_TR("Beyond numeric precision","超过数值精度"),
            UI_TR("Infinite density at zero","零点密度为无穷大"),UI_TR("Stopped. Inputs kept.","已停止，保留输入"),UI_TR("Complete the highlighted field","请填完高亮项")};
        if (f.why!=chance::Status::OK) hint(issues[unsigned(f.why)],true);
        else hint(sh?UI_TR("Paste: clipboard   Last: Calc result","粘贴剪贴板，或取 Calc 结果"):UI_TR("Up/Dn: field  L/R: task  Enter: next","上下选项，左右换任务，ENTER 下一项"));
        softbar(sh?"<Law":UI_TR("Law","分布"),sh?"<Task":UI_TR("Task","任务"),sh?UI_TR("Paste","粘贴"):UI_TR("Clear","清空"),sh?UI_TR("Last","上次"):UI_TR("Help","帮助"),UI_TR("Run","运行"),UI_TR("Back","返回"),sh);
    }
    void chanceHelp(const chance::Fields &f) const {
        distributionTabs(f);
        const char *const lines[]={UI_TR("Mean: +/-1e6. Std dev: 1e-4 to 1e6.","均值 ±1e6，标准差 1e-4 至 1e6"),
            UI_TR("Student t: integer df from 1 to 1000.","t 分布自由度：整数 1 至 1000"),
            UI_TR("Chi-square: integer df from 1 to 1000.","卡方自由度：整数 1 至 1000"),
            UI_TR("F: numerator df then denominator df.","F：先分子自由度，后分母自由度"),
            UI_TR("n: 1..2000. Success p: 0 through 1.","n：1 至 2000，p：0 至 1"),
            UI_TR("Rate: 0..1000. k takes whole values.","发生率 0 至 1000，k 取整数")};
        label(7,34,242,lines[unsigned(f.law)],UI_COL_INK);
        label(7,48,242,f.mass()?UI_TR("Tails and range include endpoints.","尾部和区间包含端点"):
              UI_TR("Density is height, not probability.","密度是曲线高度，不是概率"),UI_COL_HELP);
        label(7,62,242,f.mass()?UI_TR("Q(p): first k with CDF at least p.","Q(p)：使 CDF ≥ p 的最小 k"):UI_TR("Q(p) is the inverse CDF.","Q(p) 是累积分布的反函数"),UI_COL_HELP);
        label(7,76,242,UI_TR("Only a window is drawn. Tails count.","图只画窗口，计算包含尾部"),UI_COL_HELP);
        hint(UI_TR("Shift + F1 or F2 steps backwards","SHIFT+F1/F2 反向切换"));
        softbar("","","",UI_TR("Close","关闭"),"Done",UI_TR("Back","返回"));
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
        label(8,32,76,probName(f),UI_COL_HELP,12);
        center(86,29,164,v,UI_COL_INK,16);
        if (f.details) {
            d->draw_hline(7,248,48,UI_COL_BORDER);
            for (unsigned i=0;i<f.fields();++i) {
                const bool zh=ui_language_zh;
                const int pos=zh ? 50+12*i : 52+11*i;
                label(12,pos,112,probField(f,i),UI_COL_SECONDARY,zh?12:8);
                label(134,pos+(zh?2:0),110,f.read(i),UI_COL_INK);
            }
        } else chart(a);
        if (f.details) hint(UI_TR("Inputs used for this result","本次计算使用的参数"));
        else if (a.clipLeft || a.clipRight) hint(UI_TR("Cut off-screen; result includes tails","图形出界，结果包含尾部"));
        else if (tail && a.value==1) hint(UI_TR("At or near 1. Check the other tail.","结果接近或等于 1，可看另一侧尾部"));
        else if (f.query==Query::Density && !f.mass()) hint(UI_TR("Density is height, not area","密度是高度，不是面积"));
        else if (f.query==Query::Inverse && f.mass()) hint(UI_TR("First k where CDF reaches target","CDF 首次达到目标的 k"));
        else hint(f.mass()?UI_TR("Shaded bars include the endpoints","着色柱包含端点"):
                        UI_TR("Shading is a guide, not the integral","阴影仅作示意，不是积分值"));
        softbar(UI_TR("Edit","编辑"),tail?UI_TR("Tail","尾部"):UI_TR("Task","任务"),f.details?UI_TR("Graph","图形"):"Data",UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
    }
    void probability(const Desk &s,bool sh) const {
        if (s.stats.result) chanceAnswer(s.stats,s.sheet.chart);
        else if (s.stats.help) chanceHelp(s.stats);
        else chanceForm(s.stats,sh);
    }
    static const char *complexOperation(const ComplexPage &f) {
        if (!ui_language_zh) return f.operation();
        switch (f.op) {
        case plane::Action::Convert: return "坐标转换 A";
        case plane::Action::Conjugate: return "共轭 A";
        default: return f.operation(); // mathematical expressions, not prose
        }
    }
    static const char *complexMessage(const ComplexPage &f) {
        static const char *const zh[]={"","请补全此项","检查量级（0 或 1e-45 至 1e45）",
            "半径不能为负","角度不得超过 1000 圈","不能除以零","零没有辐角"};
        return ui_language_zh ? zh[unsigned(f.why)] : f.message();
    }
    void complexForm(const ComplexPage &f,bool sh) const {
        progress(int(f.op),9,complexOperation(f));
        for (unsigned i=0;i<f.fields();++i) {
            const bool on=i==f.focus;
            const unsigned j=i/2;
            const int y=34+16*i;
            const bool p=f.src[j].polarInput;
            UI_Chrome::rowFocus(d,6,y,244,15,on,j?UI_COL_CARD:UI_COL_WHITE);
            char name[16];
            if (ui_language_zh)
                snprintf(name,sizeof(name),UI_UTF8_MARK "%c  %s",char('A'+j),p ? (i%2?"角度":"半径") : (i%2?"虚部":"实部"));
            else
                snprintf(name,sizeof(name),"%c  %s",char('A'+j),p ? (i%2?"Angle":"Radius") : (i%2?"Imag":"Real"));
            label(12,y+3,78,name,UI_COL_SECONDARY);
            label(94,y+3,151,*f.raw[i]?f.raw[i]:"_",UI_COL_INK);
        }
        if (f.fields()==2) {
            center(4,72,248,UI_TR("+  -  x  /   choose a second input","按四则键，输入第二个复数"),UI_COL_HELP);
            center(4,85,248,UI_TR("(-) for sign.   F1/F2: operation","(-) 改符号，F1/F2 换运算"),UI_COL_SECONDARY);
        }
        if (f.why!=plane::Why::OK) hint(complexMessage(f),true);
        else hint(sh?UI_TR("Paste: clipboard   Last: Calc result","粘贴剪贴板，或取 Calc 结果"):UI_TR("Up/Dn: field   F3: Rect/Polar   F4: Clr","上下选项，F3 换坐标，F4 清空"));
        softbar(UI_TR("Op -","上运算"),UI_TR("Op +","下运算"),sh?UI_TR("Paste","粘贴"):f.src[f.focus/2].polarInput?UI_TR("Rect","直角"):UI_TR("Polar","极坐标"),
                sh?UI_TR("Last","上次"):UI_TR("Clr","清空"),UI_TR("Run","运行"),UI_TR("Back","返回"),sh);
    }
    void complexValue(const ComplexPage &f) const {
        const char *const parts[]={UI_TR("Number","数值"),UI_TR("Real","实部"),UI_TR("Imag","虚部"),UI_TR("Mod","模"),UI_TR("Arg","辐角")};
        label(8,19,68,f.degrees?"DEG":"RAD",UI_COL_SECONDARY);
        center(80,17,171,complexOperation(f),UI_COL_INK,12);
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
            label(119,row+3,129,value,UI_COL_INK);
        }
        if (f.why!=plane::Why::OK) hint(complexMessage(f),true);
        else if (!f.output) hint(UI_TR("Whole complex value   L/R: component","当前为完整复数，左右选分量"));
        else if (f.output==4 && f.z.zero()) hint(UI_TR("Zero has no argument","零没有辐角"),true);
        else hint(UI_TR("Copy / insert the selected component","复制或插入所选分量"));
        softbar(UI_TR("Edit","编辑"),UI_TR("Prev","上项"),UI_TR("Next","下项"),UI_TR("Copy","复制"),UI_TR("Insert","插入"),UI_TR("Back","返回"));
    }
    void slotCard(const CalcGrid &g,const workbook::Picker &p,bool second,bool dual) const {
        const unsigned slot=second?p.b(g.slot):p.a(g.slot);
        const auto a=shape(g,slot);
        const bool on=p.second==second;
        const int x=second?130:7,w=dual?118:241;
        UI_Chrome::browseFocus(d,x,36,w,35,on);
        char name[12];snprintf(name,sizeof(name),"%c : %c%u",second?'B':'A',g.matrix?'M':'L',slot+1);
        center(x,39,w,name,UI_COL_INK,12);
        char size[24];
        if (!a.usable(g.matrix)) strcpy(size,a.empty()?UI_TR("Empty","空"):UI_TR("Other","其他"));
        else if (g.matrix) snprintf(size,sizeof(size),"%u x %u",a.rows,a.columns);
        else snprintf(size,sizeof(size),UI_TR("%u entries","%u 项"),a.rows);
        center(x,56,w,size,UI_COL_SECONDARY);
    }
    void slotTools(const CalcGrid &g,const workbook::Picker &p,uint32_t hm,uint32_t dv,
                   bool sh,const char *toast) const {
        d->resetClip();d->beginFrame();
        title(g.matrix?UI_TR("Matrix tools","矩阵工具"):UI_TR("Vector tools","向量工具"),hm,dv,sh);
        bg(0,14,256,98,UI_COL_WHITE);
        const auto &item=p.choice(g.matrix);
        static const char *const matZh[]={"行列式","逆矩阵","行化简","转置","秩","迹","特征值","特征向量",
                                         "LU 分解","QR 分解","相乘","相加","相减"};
        static const char *const vecZh[]={"点积","叉积","长度","相加","相减","求和","取绝对值"};
        static_assert(countOf(matZh)==countOf(workbook::matrices) && countOf(vecZh)==countOf(workbook::vectors));
        const char *label=ui_language_zh ? (g.matrix ? matZh[p.item] : vecZh[p.item]) : item.name;
        // The mark enables mixed rendering for LU and QR as well as Han.
        char name[32];
        if (ui_language_zh) snprintf(name,sizeof(name),UI_UTF8_MARK "%s",label);
        progress(p.item,p.count(g.matrix),ui_language_zh ? name : label);
        slotCard(g,p,false,item.two());
        if (item.two()) slotCard(g,p,true,true);
        char text[32];
        if (p.emit(g.matrix,g.slot,text)) center(6,77,244,text,UI_COL_INK,16);
        const char *issue=slotIssue(g,p);
        if (toast || issue) hint(toast?toast:issue,true);
        else hint(UI_TR("L/R or 1-9: slot   Up/Down: operation","左右或 1–9 选槽，上下选运算"));
        softbar(item.two()?"A / B":"",sh?UI_TR("Op -","上运算"):UI_TR("Op +","下运算"),UI_TR("Edit","编辑"),UI_TR("Insert","插入"),UI_TR("Eval","求值"),UI_TR("Slots","槽位"),sh);
        d->resetClip();d->endFrame();
    }
    void render(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
        static const char *const titles[]={"Study Lab","Units","Constants","Base-N","Formulas","Key map","Solver","Probability","Complex"};
        static const char *const titlesZh[]={"\x1f" "学习工具","\x1f" "单位","\x1f" "常数","\x1f" "进制","\x1f" "公式","\x1f" "按键说明","\x1f" "解题","\x1f" "概率","\x1f" "复数"};
        const char *const errors[]={
            "", UI_TR("Complete the number","请输入完整数值"), UI_TR("Below absolute zero","温度低于绝对零度"),
            UI_TR("Out of numeric range","数值超出范围"),
            UI_TR("Not enough room","空间不足"), UI_TR("Move outside the term first","请先移出当前项"), UI_TR("Digit not in this base","不是该进制的数字"),
            UI_TR("Value too large for this width","数值超出当前位宽"), UI_TR("Finish or cancel pending operation","请完成或取消当前运算"),
            UI_TR("Division by zero","不能除以零")};
        d->resetClip(); d->beginFrame();
        title(s.page==Algebra ? (s.sheet.degrees?UI_TR("Complex  /  DEG","复数 DEG"):UI_TR("Complex  /  RAD","复数 RAD")):
              s.page==Solver && s.sheet.num() ? (s.sheet.degrees?UI_TR("Solver  /  DEG","解题 DEG"):UI_TR("Solver  /  RAD","解题 RAD")):
              (ui_language_zh ? titlesZh : titles)[s.page],hm,dv,sh);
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

