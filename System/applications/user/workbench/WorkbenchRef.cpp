#define HP39_WB_REF 1
#include "DeskPaint.h"

namespace study {

void Paint::finishFrame(const Desk &s,Error e,const char *toast) const {
    const char *const errors[]={
        "", UI_TR("Complete the number","请输入完整数值"), UI_TR("Below absolute zero","温度低于绝对零度"),
        UI_TR("Out of numeric range","数值超出范围"),
        UI_TR("Not enough room","空间不足"), UI_TR("Move outside the term first","请先移出当前项"), UI_TR("Digit not in this base","不是该进制的数字"),
        UI_TR("Value too large for this width","数值超出当前位宽"), UI_TR("Finish or cancel pending operation","请完成或取消当前运算"),
        UI_TR("Value undefined / uncertain","数值未定义或不确定")};
    if (e!=Error::None) {
        if (s.page==Constants&&e==Error::Operand)
            hint(UI_TR("No matching unit family","无可换算单位"),true);
        else hint(errors[unsigned(e==Error::RestoreNoRoom?Error::Full:e)],true);
    } else if (toast) hint(toast,true);
    if(s.page==Systems&&(e!=Error::None||toast))s.sheet.engineering.system->overlay.valid=false;
    d->resetClip();d->endFrame();
}

__attribute__((noinline)) int Paint::headerStatus(uint32_t hm,uint32_t dv,bool shift) const {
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
    if (shift) UI_Chrome::modifier(d,bx-21,true);
    label(bx,3,battery_w,battery,UI_COL_SECONDARY);
    label(tx,3,clock_w,time,UI_COL_INK);
    return bx-(shift?24:6);
}

const char *Paint::familyName(unsigned i) {
    static const char *const zh[]={"长度","温度","质量","速度","面积","体积","时间","压强",
        "能量","功率","力","角度","数据","频率","加速度","温差","磁感应强度","数据速率","功率比","电压比"};
    static_assert(countOf(zh)==countOf(families),"unit family names");
    return ui_language_zh?zh[i]:families[i].name;
}
const char *Paint::constantName(unsigned i) {
    static const char *const zh[]={"光速","标准重力加速度","引力常数","普朗克常数","元电荷","玻尔兹曼常数",
        "阿伏伽德罗常数","摩尔气体常数","法拉第常数","标准大气压","电子质量","质子质量","原子质量单位",
        "精细结构常数","真空电容率","真空磁导率","铯跃迁频率","发光效能","约化普朗克常数","电子伏特","每米光行时间","千瓦时"};
    static_assert(countOf(zh)==countOf(constants),"constant names");
    return ui_language_zh?zh[i]:constants[i].name;
}

Error Paint::quantity(const Quantity &q,bool sh,bool tabFocus,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    const auto &fam=families[q.group];char out[32],input[32],context[65];
    const Error answer=q.answer(out),source=q.sourceText(input);
    if(bands.start(FormDamage::band(0),UI_CONTENT_Y,16)){
    const char *dirTag=q.reverseEdit?UI_TR("<- Rev","<- 反向"):UI_TR("-> Fwd","-> 正向");
    const char *dirText=UIFontLabelStart(dirTag);
    const char *mark=ui_language_zh?UI_UTF8_MARK:"";
    if(q.fromConstant&&q.fromConstant<=countOf(constants)){
        snprintf(context,sizeof(context),UI_TR("From %s %s","来自%s %s"),constants[q.fromConstant-1].symbol,dirText);
    }else if(q.chained){
        snprintf(context,sizeof(context),UI_TR("From %s %s","来自%s %s"),fam.units[q.anchorSrc].id,dirText);
    }else if(q.group==18)snprintf(context,sizeof(context),"%s10log10  %s",mark,dirText);
    else if(q.group==19)snprintf(context,sizeof(context),"%s20log10  %s",mark,dirText);
    else if(q.group==9&&(q.src>=6||q.dst>=6))snprintf(context,sizeof(context),"%sdBm 1mW  %s",mark,dirText);
    else snprintf(context,sizeof(context),"%s",dirTag);
    UI_Chrome::header(d,3,14,250,familyName(q.group),context);
    bands.end();
    }
    for(unsigned i=0;i<2;++i){
        if(!bands.start(FormDamage::band(1+2*i)))continue;
        const int h=32,y=UI_Chrome::FullRows::at(1+2*i);
        const bool active=q.focus==i&&!tabFocus;
        UI_Chrome::inputField(d,5,y,246,h,active?(q.fresh?2:1):0);
        const char *n=i?(answer==Error::None?(*out?out:"_"):"--"):(source==Error::None?(*input?input:"_"):"--");
        aligned(12,y,157,16,i?UI_TR("Result (edit=rev)","结果（输入反算）"):UI_TR("Input","输入"),UI_COL_HELP);
        aligned(12,y+16,164,16,n,UI_COL_INK,12);
        d->draw_vline(179,y+4,y+h-5,UI_COL_RULE);
        d->draw_text_centered(183,UI_Chrome::baseline(y,h,12),63,12,UI_COL_INK,-1,fam.units[i?q.dst:q.src].id);
        bands.end();
    }
    if(bands.start(FormDamage::Soft)){
    if(tabFocus)softbar("","","","","",UI_TR("Back","返回"));
    else softbar(sh?UI_TR("Tag","单位"):UI_TR("Group","类别"),sh?UI_TR("Val+U","量值"):UI_TR("From","源单位"),
            sh?UI_TR("Paste","粘贴"):UI_TR("To","目标"),sh?UI_TR("Last","上次"):UI_TR("Swap","互换"),
            sh?UI_TR("Copy","复制"):UI_TR("Insert","插入"),UI_TR("Back","返回"),sh);
    bands.end();
    }
    // Reverse-entry may show a valid-looking raw destination while its
    // conversion rejects the physical domain (e.g. negative kelvin).
    // Match what the Insert path actually validates.
    return answer==Error::None?source:answer;
}
void Paint::constant(const Desk &s,bool sh,bool tabFocus,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    const auto &v=constants[s.constant];char n[14];
    const bool body=bands.start(FormDamage::Body&~FormDamage::band(4),UI_CONTENT_Y,UI_CONTENT_H);
    if(body){
    snprintf(n,sizeof(n),"%u/%u",unsigned(s.constant)+1,countOf(constants));
    UI_Chrome::header(d,3,14,250,constantName(s.constant),n);
    UI_Chrome::group(d,7,35,43,18,UI_COL_CARD);
    d->draw_text_centered(7,UI_Chrome::baseline(35,18,12),43,12,UI_COL_INK,-1,v.symbol);
    aligned(57,31,192,25,v.display,UI_COL_INK,16);
    aligned(57,57,193,16,v.units,UI_COL_SECONDARY,12);
    d->draw_hline(8,247,77,UI_COL_RULE);
    }
    if(body||bands.start(FormDamage::band(4),78,16)){
    aligned(9,79,132,16,v.origin==Origin::SI?UI_TR("SI defining value","SI定义值"):
            v.origin==Origin::Defined?UI_TR("Defined value","定义值"):"CODATA 2022",UI_COL_SECONDARY);
    aligned(143,79,106,16,!s.const_units?UI_TR("Value only","纯数值"):
            v.giacUnit?UI_TR("With unit","带单位"):
            UI_TR("No CAS unit","无CAS单位"),UI_COL_HELP);
    bands.end();
    }
    if(bands.start(FormDamage::Soft)){
    if(tabFocus)softbar("","","","","",UI_TR("Back","返回"));
    else softbar(UI_TR("List","目录"),UI_TR("Group","分类"),sh?UI_TR("First","首项"):UI_TR("Conv","换算"),
            sh?UI_TR("CpNum","数值"):(s.const_units?UI_TR("Number","数值"):UI_TR("Units","带单位")),
            sh?UI_TR("Copy","复制"):UI_TR("Insert","插入"),UI_TR("Back","返回"),sh);
    bands.end();
    }
}
const char *Paint::categoryName(unsigned i){
    const char *const names[]={UI_TR("All","全部"),UI_TR("Mechanics","力学"),UI_TR("EM / optics","电磁与光学"),UI_TR("Atomic","原子物理"),UI_TR("Thermal","热学")};
    return names[i];
}
const char *Paint::compactConstantName(unsigned i) {
    static const char *const en[]={"Light speed","Std gravity","Gravitation","Planck constant","Element charge","Boltzmann",
        "Avogadro","Gas constant","Faraday","Std atmosphere","Electron mass","Proton mass","Atomic mass unit",
        "Fine structure","Vacuum epsilon","Vacuum mu","Cs frequency","Light efficacy","Reduced Planck","Electronvolt","Light time/m","Kilowatt hour"};
    static_assert(countOf(en)==countOf(constants),"constant names");
    return ui_language_zh?constantName(i):en[i];
}
const char *Paint::referenceTitle(const Desk &s,char (&buf)[64])const {
    if(s.pickerOpen()){
        const auto mode=s.picker.menu;
        if(mode==RefMenu::Widths)return UI_TR("Word settings","进制设置");
        if(mode==RefMenu::WidthConfirm)return UI_TR("Narrow width","缩小位宽");
        if(mode==RefMenu::FloatActions)return UI_TR("IEEE operations","IEEE操作");
        if(mode==RefMenu::Actions){
            if(s.page!=Bits)return UI_TR("Actions","操作");
            return UI_TR("Bit tools","位工具");
        }
        if(mode==RefMenu::Categories)return UI_TR("Const groups","常数分类");
        if(mode==RefMenu::Groups)return UI_TR("Unit groups","单位类别");
        if(mode==RefMenu::Constants)return categoryName(s.picker.category);
        if(mode==RefMenu::Convert){
            snprintf(buf,sizeof(buf),UI_TR("Conv %s","%s 换算"),constants[s.constant].symbol);
            return buf;
        }
        if(mode==RefMenu::Units&&s.q.focus){
            snprintf(buf,sizeof(buf),UI_TR("Conv %s","%s 换算"),families[s.q.group].units[s.q.src].id);
            return buf;
        }
        return UI_TR("Input unit","输入单位");
    }
    if(s.page==Units)return UI_TR("Units","单位");
    if(s.page==Constants)return UI_TR("Constants","常数");
    if(s.reg.pad==Pad::Field)return UI_TR("Bit field","位段");
    if(s.reg.pad==Pad::Timer)return UI_TR("16-bit timer","16位定时器");
    if(s.reg.pad==Pad::Uart)return UI_TR("UART baud","UART波特率");
    if(s.reg.pad==Pad::Float||s.reg.pad==Pad::FloatHex)return "IEEE-754";
    if(ui_language_zh)snprintf(buf,sizeof(buf),"进制 %u位 %s",unsigned(s.reg.width),s.reg.signedView?"有符号":"无符号");
    else snprintf(buf,sizeof(buf),"Base %u %s",unsigned(s.reg.width),s.reg.signedView?"signed":"unsigned");
    return buf;
}
struct RefMenuCtx {
    const Desk *s;
    UnitPreview preview;
    bool compare;
};
static const char *refMenuLabel(void *vp,unsigned i,char *buf,size_t cap){
    const auto &c=*static_cast<const RefMenuCtx*>(vp);
    const auto &s=*c.s;const auto mode=s.picker.menu;
    if(mode==RefMenu::Units||mode==RefMenu::Convert){
        return families[c.compare?c.preview.group:s.q.group].units[i].id;
    }
    if(mode==RefMenu::Groups)return Paint::familyName(i);
    if(mode==RefMenu::Constants)return Paint::compactConstantName(categoryIndex(s.picker.category,i));
    if(mode==RefMenu::Categories)return Paint::categoryName(i);
    if(mode==RefMenu::Widths){
        static constexpr const char *const wEn[]={"8 bit","16 bit","32 bit","64 bit","Signed","Unsigned"};
        static constexpr const char *const wZh[]={"8 bit","16 bit","32 bit","64 bit","\x1f" "有符号","\x1f" "无符号"};
        const auto *w=ui_language_zh?wZh:wEn;
        return w[i];
    }
    if(mode==RefMenu::FloatActions){
        static constexpr const char *const fpEn[]={"Swap bytes","Bits -> word"};
        static constexpr const char *const fpZh[]={"\x1f" "字节反序","\x1f" "位型送进制"};
        const auto *fp=ui_language_zh?fpZh:fpEn;
        return fp[i];
    }
    if(s.page==Units){
        static constexpr const char *const uEn[]={"Swap units","Chain","Back-check"};
        static constexpr const char *const uZh[]={"\x1f" "交换单位","\x1f" "沿用结果","\x1f" "回算"};
        const auto *u=ui_language_zh?uZh:uEn;
        return u[i];
    }
    if(s.page==Constants){
        static constexpr const char *const kEn[]={"Exact num","Decimal","First"};
        static constexpr const char *const kZh[]={"\x1f" "精确数值","\x1f" "小数值","\x1f" "首项"};
        const auto *k=ui_language_zh?kZh:kEn;
        return k[i];
    }
    static constexpr const char *const bitsEn[]={"AND","OR","XOR","NOT","Swap bytes","Bit field",
        "IEEE-754","Shift left","Shift right","Copy base"};
    static constexpr const char *const bitsZh[]={"AND","OR","XOR","NOT","\x1f" "字节反序","\x1f" "位段",
        "IEEE-754","\x1f" "左移","\x1f" "右移","\x1f" "复制进制"};
    const auto *bits=ui_language_zh?bitsZh:bitsEn;
    (void)buf;(void)cap;
    return bits[i];
}
static const char *refMenuRight(void *vp,unsigned i,char *buf,size_t cap){
    const auto &c=*static_cast<const RefMenuCtx*>(vp);
    const auto &s=*c.s;const auto mode=s.picker.menu;
    if(c.compare){
        double v=0;int digits=12;char tmp[32];
        if(c.preview.value(i,v)==Error::None){
            do{calc_decimal::format(tmp,v,digits--);}while(strlen(tmp)>16&&digits>2);
            snprintf(buf,cap,"%s",tmp);
            return buf;
        }
        return "--";
    }
    if(mode==RefMenu::Widths){
        const bool mark=(i<4&&(8u<<i)==s.reg.width)||(i==4&&s.reg.signedView)||(i==5&&!s.reg.signedView);
        if(mark){snprintf(buf,cap,"*");return buf;}
    }
    return nullptr;
}
static const char *refMenuDesc(void *vp,unsigned i,char *buf,size_t cap){
    const auto &c=*static_cast<const RefMenuCtx*>(vp);
    const auto &s=*c.s;const auto mode=s.picker.menu;
    if(mode==RefMenu::Constants){
        const unsigned id=categoryIndex(s.picker.category,i);const auto &v=constants[id];
        snprintf(buf,cap,"%s = %s %s",v.symbol,v.display,v.units);return buf;
    }
    if(mode==RefMenu::Groups){
        const auto &f=families[i];
        snprintf(buf,cap,UI_TR("%u units: %s..%s","%u种：%s..%s"),unsigned(f.n),f.units[0].id,f.units[f.n-1].id);
        return buf;
    }
    if(mode==RefMenu::Categories){
        const unsigned n=categoryCount(i);
        snprintf(buf,cap,UI_TR("%u items: %s","%u项：%s"),n,Paint::constantName(categoryIndex(i,0)));
        return buf;
    }
    if(mode==RefMenu::Convert||(mode==RefMenu::Units&&s.q.focus)){
        const auto &f=families[c.preview.group];
        snprintf(buf,cap,"%s -> %s",f.units[c.preview.source].id,f.units[i].id);return buf;
    }
    if(mode==RefMenu::Units){
        const auto &f=families[s.q.group];double v=0;char tmp[32];
        if(convert(s.q.group,i,0,1,v)==Error::None){calc_decimal::format(tmp,v,8);snprintf(buf,cap,"1 %s = %s %s",f.units[i].id,tmp,f.units[0].id);return buf;}
        return f.units[i].id;
    }
    if(mode==RefMenu::Widths){
        static constexpr const char *const descEn[]={
            "u: 0..255  s: -128..127","u: 0..65535  s: -32768..32767",
            "u: 0..4.29e9  s: +-2.15e9","u: 0..1.84e19  s: +-9.22e18",
            "Two's complement signed view",
            "Unsigned range 0..2^n-1"
        };
        static constexpr const char *const descZh[]={
            "u: 0..255  s: -128..127","u: 0..65535  s: -32768..32767",
            "u: 0..4.29e9  s: +-2.15e9","u: 0..1.84e19  s: +-9.22e18",
            "\x1f" "二进制补码有符号显示",
            "\x1f" "无符号范围 0..2^n-1"
        };
        const auto *desc=ui_language_zh?descZh:descEn;
        return desc[i];
    }
    if(mode==RefMenu::FloatActions){
        static constexpr const char *const descEn[]={
            "Swap 4-byte float endianness",
            "Load raw IEEE bits into Base-N"
        };
        static constexpr const char *const descZh[]={
            "\x1f" "反转 4 字节浮点端序",
            "\x1f" "位型送入进制页查看"
        };
        const auto *desc=ui_language_zh?descZh:descEn;
        return desc[i];
    }
    if(s.page==Units){
        static constexpr const char *const descEn[]={
            "Swap unit labels only",
            "Feed converted result back",
            "Chain and swap direction"
        };
        static constexpr const char *const descZh[]={
            "\x1f" "仅交换源与目标单位",
            "\x1f" "沿用当前换算结果",
            "\x1f" "回算并交换方向"
        };
        const auto *desc=ui_language_zh?descZh:descEn;
        return desc[i];
    }
    if(s.page==Constants){
        static constexpr const char *const descEn[]={
            "Insert exact symbolic form",
            "Insert decimal estimate",
            "Jump to first constant"
        };
        static constexpr const char *const descZh[]={
            "\x1f" "插入精确符号表达式",
            "\x1f" "插入十进制数值",
            "\x1f" "跳到首个物理常数"
        };
        const auto *desc=ui_language_zh?descZh:descEn;
        return desc[i];
    }
    static constexpr const char *const bitDescEn[]={
        "Bitwise AND (a & b)",
        "Bitwise OR (a | b)",
        "Bitwise XOR (a ^ b)",
        "Bitwise complement (~a)",
        "Reverse byte endianness",
        "Extract/set bit slice [hi:lo]",
        "Inspect IEEE-754 binary32 bits",
        "Logical shift left 1 bit",
        "Shift right 1 bit (arith/log)",
        "Copy active base text"
    };
    static constexpr const char *const bitDescZh[]={
        "\x1f" "按位与（a & b）",
        "\x1f" "按位或（a | b）",
        "\x1f" "按位异或（a ^ b）",
        "\x1f" "按位取反（~a）",
        "\x1f" "反转字节端序（大小端）",
        "\x1f" "提取或写入位段 [高位:低位]",
        "\x1f" "解析 32 位单精度浮点位型",
        "\x1f" "逻辑左移 1 位",
        "\x1f" "右移 1 位（有符号保持符号位）",
        "\x1f" "复制当前进制数值"
    };
    const auto *bitDesc=ui_language_zh?bitDescZh:bitDescEn;
    return (i==4&&s.reg.width==8)?UI_TR("8-bit has no byte swap","单字节无需反序"):bitDesc[i];
}
static const char *refMenuDescRight(void *vp,unsigned i,char *buf,size_t cap){
    const auto &c=*static_cast<const RefMenuCtx*>(vp);
    const auto &s=*c.s;const auto mode=s.picker.menu;
    if(mode==RefMenu::Constants){
        const auto &v=constants[categoryIndex(s.picker.category,i)];
        return v.origin==Origin::SI?"SI":v.origin==Origin::Defined?UI_TR("Def","定义"):"CODATA";
    }
    if(mode==RefMenu::Groups||mode==RefMenu::Units)return Paint::familyName(c.compare?c.preview.group:s.q.group);
    (void)buf;(void)cap;
    return nullptr;
}
void Paint::quantityPicker(const Desk &s) const {
    const auto mode=s.picker.menu;
    if(mode==RefMenu::WidthConfirm){
        Word trial=s.reg;trial.widthSet(8u<<s.picker.index);
        char width[32],raw[65];
        snprintf(width,sizeof(width),"%u -> %u bit",unsigned(s.reg.width),unsigned(trial.width));
        aligned(9,UI_Chrome::FullRows::at(0),240,16,width,UI_COL_INK,12);
        const char *const labels[]={UI_TR("Original HEX","原始 HEX"),UI_TR("Original DEC","原始 DEC"),
            UI_TR("New HEX","新 HEX"),UI_TR("New DEC","新 DEC")};
        for(unsigned i=0;i<4;++i){
            const int y=UI_Chrome::FullRows::at(i+1);
            aligned(9,y,100,16,labels[i],UI_COL_HELP);
            (i<2?s.reg:trial).text(i%2?0:1,raw);
            aligned(113,y,135,16,raw,UI_COL_INK,12);
        }
        UI_Chrome::descriptionBand(d,UI_TR("Value changes at new width","新位宽将改变数值"));
        softbar("","","","",UI_TR("Apply","应用"),UI_TR("Cancel","取消"));return;
    }
    const bool compare=mode==RefMenu::Convert||(mode==RefMenu::Units&&s.q.focus);
    RefMenuCtx ctx{&s,compare?(mode==RefMenu::Convert?UnitPreview::constant(constants[s.constant]):UnitPreview::quantity(s.q)):UnitPreview{},compare};
    const unsigned count=pickerCount(s),cols=pickerColumns(s),per=pickerPer(s);
    datum::MenuSource src{};
    src.count=count;
    src.layout=cols==2?datum::MenuLayout::TwoCol:datum::MenuLayout::OneCol;
    src.numbered=true;
    src.ctx=&ctx;
    src.labelFn=refMenuLabel;
    src.rightFn=refMenuRight;
    src.descFn=refMenuDesc;
    src.descRightFn=refMenuDescRight;
    datum::StandardMenu::draw(d,src,s.picker.index,-1,false);
    softbar(count>per?UI_TR("Pg -","上页"):"",count>per?UI_TR("Pg +","下页"):"",
            mode==RefMenu::Constants?UI_TR("Group","分类"):"","",
            UI_TR("Select","选择"),UI_TR("Back","返回"));
}
void Paint::bits(const char *v,int n,int y,int fg) const {
    char line[36];
    unsigned j=0;
    for (int i=0;i<n;++i) {
        if (i && !(i&7)) line[j++]=' ';
        line[j++]=v[i];
    }
    line[j]=0;
    label(246-6*int(j),y,210,line,fg);
}
void Paint::bitField(const Desk &s,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    const auto &w=s.reg;
    const char *const fields[]={UI_TR("High bit","高位"),UI_TR("Low bit","低位"),UI_TR("New value","写入值")};
    char v[65];
    for(unsigned i=0;i<3;++i) {
        if(!bands.start(FormDamage::band(i)))continue;
        const int y=UI_Chrome::FullRows::at(i);
        UI_Chrome::rowFocus(d,5,y,246,16,i==w.field.focus);
        aligned(10,y,93,16,fields[i]);
        if(i<2)snprintf(v,sizeof(v),"%u",unsigned(i?w.field.low:w.field.high));
        else {Word tmp=w;tmp.value=w.fieldValue;tmp.signedView=false;tmp.text(0,v);}
        aligned(106,y,140,16,v,UI_COL_INK,12);
        bands.end();
    }
    uint64_t n;Word tmp=w;
    const bool valid=w.readField(w.field.high,w.field.low,n);
    if(bands.start(FormDamage::band(3)|FormDamage::band(4),UI_Chrome::FullRows::at(3),32)){
        if(valid){tmp.value=n;tmp.signedView=false;tmp.text(0,v);}else strcpy(v,"--");
        aligned(10,UI_Chrome::FullRows::at(3),93,16,UI_TR("Current field","当前位段"),UI_COL_HELP);
        aligned(106,UI_Chrome::FullRows::at(3),140,16,v,UI_COL_INK,12);
        char range[40];snprintf(range,sizeof(range),"[%u:%u] / %u bit",unsigned(w.field.high),unsigned(w.field.low),unsigned(w.width));
        aligned(10,UI_Chrome::FullRows::at(4),240,16,range,UI_COL_HELP);
        bands.end();
    }
    if(bands.start(FormDamage::band(5),UI_Chrome::descriptionRule,UI_SOFTKEY_Y-UI_Chrome::descriptionRule)){
    if(!valid)hint(UI_TR("Low must not exceed high","低位不得大于高位"),true);
    else if(w.fieldValue>Word::fieldMask(w.field.high,w.field.low))hint(UI_TR("New value exceeds selected field","写入值超出位段"),true);
    bands.end();
    }
    if(bands.start(FormDamage::Soft)){
        softbar(UI_TR("Get","提取"),UI_TR("Load","取值"),"","",UI_TR("Set","写入"),UI_TR("Back","返回"));
        bands.end();
    }
}
void Paint::floatWord(const Desk &s) const {
    using R=UI_Chrome::FullRows;
    const Word &w=s.reg;const Float32 f{uint32_t(w.floatBits)};
    char num[32],hex[12],sgn[4],exp[20],fraction[12];
    if(!w.fp.hex)snprintf(num,sizeof(num),"%s",s.result);
    else if(f.nan())strcpy(num,"NaN");
    else if(f.inf())strcpy(num,f.sign()?"-inf":"+inf");
    else if(f.zero()&&f.sign())strcpy(num,"-0");
    else calc_decimal::format(num,f.value(),9);
    snprintf(hex,sizeof(hex),"%08lX",(unsigned long)f.bits);
    snprintf(sgn,sizeof(sgn),"%u",f.sign());
    if(f.exponent()==255)strcpy(exp,"255 / --");
    else snprintf(exp,sizeof(exp),"%u / %d",f.exponent(),f.exponent()?int(f.exponent())-127:-126);
    snprintf(fraction,sizeof(fraction),"%06lX",(unsigned long)f.fraction());
    const char *kind=f.nan()?"NaN":f.inf()?UI_TR("Infinity","无穷"):f.zero()?UI_TR("Zero","零"):
        f.subnormal()?UI_TR("Subnormal","次正规数"):UI_TR("Normal","正规数");
    const char *const names[]={"Float","Hex",UI_TR("Sign","符号"),UI_TR("Exp / E","指数/阶"),UI_TR("Fraction","尾数"),UI_TR("Class","类型")};
    const char *const values[]={num,hex,sgn,exp,fraction,kind};
    for(unsigned i=0;i<6;++i){
        if(i<2)UI_Chrome::rowFocus(d,5,R::at(i),246,16,w.fp.hex==bool(i));
        aligned(9,R::at(i),68,16,names[i],UI_COL_HELP);
        aligned(85,R::at(i),164,16,(i&&!w.fp.valid)?"--":values[i],UI_COL_INK,12);
    }
    if(!w.fp.valid)hint(UI_TR("Check float input","检查浮点数输入"),true);
    if(w.pad==Pad::FloatHex)softbar("A","B","C","D","E","F");
    else softbar("Float","Hex",UI_TR("Tools","操作"),w.fp.hex?"A-F":"",w.fp.valid&&f.finite()?UI_TR("Insert","插入"):"",UI_TR("Back","返回"));
}
void Paint::uartBaud(const Desk &s) const {
    using R=UI_Chrome::FullRows;
    const auto &w=s.reg;
    const bool timer=w.pad==Pad::Timer,over8=w.field.focus!=0;
    const char *names[]={"f_clk (MHz)",timer?UI_TR("Target Hz","目标 Hz"):UI_TR("Target baud","目标波特率"),UI_TR("Prescaler","预分频"),UI_TR("Duty %","占空比 %")};
    for(unsigned i=0;i<(timer?4U:2U);++i){
        const int y=R::at(i);
        const bool active=w.field.high==i;
        const char *val=s.result+16*(timer&&i?i+1:i);
        datum::FormView::workbenchField(d,y,datum::FormView::Columns::Clock,active?(w.fresh?2:1):0,names[i],*val?val:"_");
    }
    clock_divider::Result r{};const bool ok=clockResult(s,r);
    if(ok){
        char a[32],e[32],line[80];calc_decimal::format(a,r.actual,8);calc_decimal::format(e,r.error,5);
        if(timer){
            snprintf(line,sizeof(line),"TOP=%lu    HIGH=%lu",(unsigned long)(r.ticks-1),(unsigned long)r.high);
            aligned(10,R::at(4),238,16,line,UI_COL_INK,12);
            snprintf(line,sizeof(line),"%s Hz   %s%s%%",a,r.error>0?"+":"",e);
            aligned(10,R::at(5),238,16,line,UI_COL_INK,12);
        }else{
            snprintf(line,sizeof(line),"%lu  (0x%lX)",(unsigned long)r.ticks,(unsigned long)r.ticks);
            aligned(10,R::at(2),91,16,UI_TR("DIV (int)","整数分频"),UI_COL_HELP);
            aligned(110,R::at(2),139,16,line,UI_COL_INK,12);
            aligned(10,R::at(3),91,16,UI_TR("Actual bps","实际速率"),UI_COL_HELP);
            aligned(110,R::at(3),139,16,a,UI_COL_INK,12);
            snprintf(line,sizeof(line),"%s%s%%",r.error>0?"+":"",e);
            aligned(10,R::at(4),91,16,UI_TR("Error %","误差 %"),UI_COL_HELP);
            aligned(110,R::at(4),139,16,line,UI_COL_INK,12);
            snprintf(line,sizeof(line),"%s  %ux",UI_TR("Oversampling","过采样"),over8?8U:16U);
            aligned(10,R::at(5),238,16,line,UI_COL_HELP);
        }
    }else aligned(10,R::at(5),236,16,UI_TR("Outside counter range","超出分频范围"),UI_COL_INK,12);
    softbar(timer?"":UI_TR("Preset","常用"),timer?"":over8?"8x":"16x",timer?"UART":"PWM","",ok?(timer?UI_TR("Insert","用数对"):UI_TR("Insert","插入")):"",UI_TR("Back","返回"));

}
static const char *asciiLabel(unsigned v,char (&buf)[16]){
    static const char ctrl[32][4]={
        "NUL","SOH","STX","ETX","EOT","ENQ","ACK","BEL",
        "BS","HT","LF","VT","FF","CR","SO","SI",
        "DLE","DC1","DC2","DC3","DC4","NAK","SYN","ETB",
        "CAN","EM","SUB","ESC","FS","GS","RS","US"
    };
    const unsigned b=v&0xFFu;
    if(b>0x7Fu)return nullptr;
    if(b==0x7Fu)return "ASCII: DEL";
    if(b<0x20u){snprintf(buf,sizeof(buf),"ASCII: %s",ctrl[b]);return buf;}
    snprintf(buf,sizeof(buf),"ASCII: '%c'",char(b));
    return buf;
}
void Paint::word(const Word &w,bool tabFocus,FormDamage::Bits damage) const {
    const FormBands bands{d,damage};
    static const char *const labels[]={"DEC","HEX","OCT","BIN"};
    static const char *const ops[]={"","AND","OR","XOR","+","-","*","/"};
    char v[65],top[42];
    for(int i=0;i<4;++i){
        if(!bands.start(FormDamage::band(i)))continue;
        const int y=UI_Chrome::FullRows::at(i);
        const bool on=w.row==i&&!tabFocus,longBits=i==3&&w.width==64;
        UI_Chrome::rowFocus(d,5,y,246,longBits?32:16,on,i%2?UI_COL_CARD:UI_COL_WHITE);
        aligned(10,y,24,16,labels[i],UI_COL_SECONDARY);
        w.text(i,v);
        if(longBits){bits(v,32,y+4,UI_COL_INK);bits(v+32,32,y+20,UI_COL_INK);}
        else if(i==3)bits(v,int(w.width),y+4,UI_COL_INK);
        else label(246-6*int(strlen(v)),UI_Chrome::baseline(y,16,12),197,v,UI_COL_INK,12);
        bands.end();
    }
    if(!bands.partial()){
    const unsigned statusRow=w.width==64?5:4;
    if(w.width!=64||w.pending==Op::None){
        snprintf(top,sizeof(top),UI_TR("%u bit  %s","%u位  %s"),unsigned(w.width),UIFontLabelStart(w.signedView?UI_TR("signed","有符号"):UI_TR("unsigned","无符号")));
        aligned(10,UI_Chrome::FullRows::at(statusRow),132,16,top,UI_COL_HELP);
        if(w.pending==Op::None){
            char abuf[16];const char *asc=asciiLabel(unsigned(w.value),abuf);
            if(asc)aligned(146,UI_Chrome::FullRows::at(statusRow),102,16,asc,UI_COL_INK);
        }
    }
    if(w.width!=64&&w.pending==Op::None){
        char bytes[16];w.text(1,v);unsigned j=0;
        for(unsigned i=0;i<w.width/4;++i){if(i&&!(i&1))bytes[j++]=' ';bytes[j++]=v[i];}
        bytes[j]=0;aligned(10,UI_Chrome::FullRows::at(5),75,16,UI_TR("Bytes (HEX)","字节(HEX)"),UI_COL_HELP);
        aligned(90,UI_Chrome::FullRows::at(5),159,16,bytes,UI_COL_INK,12);
    }
    if(w.pending!=Op::None){
        snprintf(top,sizeof(top),"%s%s  %s",ui_language_zh?UI_UTF8_MARK:"",ops[unsigned(w.pending)],UIFontLabelStart(w.rhs?UI_TR("Ready","可求值"):UI_TR("Right operand","输入右操作数")));
        aligned(10,UI_Chrome::FullRows::at(5),240,16,top,UI_COL_HELP);
    }
    }
    if(!bands.start(FormDamage::Soft))return;
    if(tabFocus)softbar("","","","","",UI_TR("Back","返回"));
    else if(w.pad==Pad::Hex)softbar("A","B","C","D","E","F");
    else softbar(w.pending==Op::None?UI_TR("Setup","设置"):"",w.pending==Op::None?UI_TR("Bits","位工具"):"",
                w.pending==Op::None?"UART":"",
                w.row==1?"A-F":w.pending==Op::None?"IEEE":"",w.pending==Op::None?UI_TR("Insert","插入"):"=",w.pending==Op::None?UI_TR("Back","返回"):UI_TR("Cancel","取消"));
    bands.end();
}

// Numeric/formula cells have an explicit viewport, not invisible text
// truncation. Their full content remains accessible in the active-cell
// readout, formula editor, or result's F2 detail view.

void Paint::refHeader(const Desk &s,uint32_t hm,uint32_t dv,bool sh) const {
    char refCaption[64];
    const bool root=s.hasRootTabs();
    if(root) {
        const char *const reference[]={UI_TR("Units","单位"),UI_TR("Const","常数"),UI_TR("Base","进制")};
        UI_Chrome::segmentedHeader(d,UI_TR("Ref","速查"),reference,3,s.rootTab(),s.tabs.focused,headerStatus(hm,dv,sh));
    } else {
        int maxR=headerStatus(hm,dv,sh);
        if(s.pickerOpen()&&s.picker.menu!=RefMenu::WidthConfirm){
            datum::MenuSource ms{};
            ms.count=pickerCount(s);
            ms.layout=pickerColumns(s)==2?datum::MenuLayout::TwoCol:datum::MenuLayout::OneCol;
            maxR=datum::StandardMenu::drawPagePill(d,ms,s.picker.index,maxR);
        }
        UI_Chrome::titleStatus(d,UI_TR("Ref","速查"),referenceTitle(s,refCaption),maxR);
    }
}
bool Paint::renderRefDamage(const Desk &s,FormDamage::Bits damage,uint32_t hm,uint32_t dv) const {
    if(!damage||damage==FormDamage::All)return false;
    const auto stamp=FormDamage::capture(s);
    if(stamp.kind!=FormDamage::QuantityForm&&stamp.kind!=FormDamage::Constant&&
       stamp.kind!=FormDamage::Register&&stamp.kind!=FormDamage::Field)return false;
    d->resetClip();
    const FormBands bands{d,damage};
    if(bands.start(FormDamage::Header)){refHeader(s,hm,dv,false);bands.end();}
    if(stamp.kind==FormDamage::QuantityForm){
        Error e=quantity(s.q,false,stamp.tab,damage);
        if(bands.start(FormDamage::band(5),UI_Chrome::descriptionRule,UI_SOFTKEY_Y-UI_Chrome::descriptionRule)){
            // Exact same validation renderer used by the full page. It
            // owns endFrame and leaves nothing from a previous tray.
            finishFrame(s,e==Error::Input?Error::None:e,nullptr);
        }
    }else if(stamp.kind==FormDamage::Constant)constant(s,false,stamp.tab,damage);
    else if(stamp.kind==FormDamage::Register)word(s.reg,stamp.tab,damage);
    else bitField(s,damage);
    return true;
}
void Paint::renderRef(const Desk &s,uint32_t hm,uint32_t dv,bool sh,const char *toast) const {
    d->resetClip(); d->beginFrame();
    refHeader(s,hm,dv,sh);
    const bool root=s.hasRootTabs();
    bg(0,14,256,98,UI_COL_WHITE);
    Error e=s.error;
    if(s.pickerOpen())quantityPicker(s);
    else if(s.page==Units) {
        Error state=quantity(s.q,sh,root&&s.tabs.focused);
        if (e==Error::None && state!=Error::Input) e=state;
    } else if(s.page==Constants) {
        constant(s,sh,root&&s.tabs.focused);
    } else if(s.page==Bits) {
        if(s.reg.pad==Pad::Field)bitField(s);
        else if(s.reg.pad==Pad::Uart||s.reg.pad==Pad::Timer)uartBaud(s);
        else if(s.reg.pad==Pad::Float||s.reg.pad==Pad::FloatHex)floatWord(s);
        else word(s.reg,root&&s.tabs.focused);
    }
    finishFrame(s,e,toast);
}

} // namespace study
