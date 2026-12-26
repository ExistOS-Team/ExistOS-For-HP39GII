bool ui_language_zh=false;
#include "Desk.h"
#include <cassert>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <initializer_list>
using namespace study;

static const unsigned digits[]={KEY_1,KEY_2,KEY_3,KEY_4,KEY_5,KEY_6,KEY_7,KEY_8,KEY_9,KEY_0};
static void key(Desk &d,unsigned k) {handle(d,k,false);}
static void near(double x,double y) {assert(std::abs(x-y)<1e-12*(1+std::abs(y)));}
static double value(const Quantity &q) {
    char result[32];double x;
    assert(q.answer(result)==Error::None&&parseDecimal(result,x)); return x;
}
static void pick(Desk &d,unsigned opener,unsigned n) {
    key(d,opener);
    const unsigned per=pickerPer(d);
    while(d.picker.index/per!=n/per)key(d,KEY_F2);
    key(d,digits[n%per]);
    assert(!d.pickerOpen());
}
int main() {
    Desk d{};
    // Deliberately exercise Desk only, not all unrelated sheet allocations.
    d.page=Units;d.q.dst=1;strcpy(d.q.raw,"1");d.q.fresh=true;
    auto &q=d.q;
    unsigned picks=0;
    for(unsigned g=0;g<countOf(families);++g) {
        q.focus=0;strcpy(q.raw,"1");pick(d,KEY_SYMB,g);assert(q.group==g); ++picks;
        for(unsigned focus=0;focus<2;++focus) {
            q.focus=focus;
            for(unsigned u=0;u<families[g].n;++u) {
                pick(d,KEY_VARS,u);assert(q.focus==focus);
                assert((focus?q.dst:q.src)==u); ++picks;
            }
        }
    }
    d.page=Constants;d.constant=0;
    for(unsigned c=0;c<countOf(constants);++c) {
        pick(d,KEY_VARS,c);assert(d.constant==c); ++picks;
    }
    key(d,KEY_VARS);key(d,KEY_F1);key(d,KEY_UP);key(d,KEY_ON);
    assert(d.constant==countOf(constants)-1 && !d.pickerOpen());
    // Exact constant insertion behavior stays intact; unsupported e -> C
    // cannot overwrite an existing quantity.
    d.constant=4;strcpy(q.raw,"42");q.group=0;
    assert(!transferConstant(d)&&strcmp(q.raw,"42")==0&&q.group==0);
    d.constant=0;assert(transferConstant(d)&&q.fromConstant==1&&q.group==3);
    near(value(q),1079252848.8);
    key(d,KEY_NUM);assert(q.chained&&q.src==1&&q.dst==0&&q.fromConstant==1);
    char raw[32];assert(q.answer(raw)==Error::None&&!strcmp(raw,"299792458"));
    key(d,KEY_NUM);near(value(q),1079252848.8);
    key(d,KEY_VARS);key(d,KEY_F6);assert(q.chained&&q.fromConstant==1);
    // Editing the result source even to the same display invalidates the anchor.
    strcpy(q.raw,"1");q.fresh=true;key(d,KEY_1);assert(!q.chained&&!q.fromConstant);
    // Preserve all originally typed digits across repeated directions, never
    // re-convert the rounded display when a valid anchor is active.
    q.group=0;q.src=0;q.dst=1;strcpy(q.raw,"1.234567890123456789");q.fresh=false;q.reverseEdit=false;q.clearAnchor();
    for(unsigned i=0;i<30;++i)key(d,KEY_NUM);
    assert(q.src==0&&q.dst==1 && q.chained);
    key(d,KEY_NUM);assert(q.answer(raw)==Error::None&&!strcmp(raw,"1.234567890123456789"));
    key(d,KEY_UP);key(d,KEY_RIGHT);assert(!q.chained);
    // Advanced actions 1 and 2 swap labels and advance from the result,
    // allows chained conversion from the same physical observation.
    q.group=0;q.src=0;q.dst=1;strcpy(q.raw,"1");q.clearAnchor();key(d,KEY_MATH);key(d,KEY_1);
    assert(q.src==1&&q.dst==0&&!q.chained&&!strcmp(q.raw,"1"));
    near(value(q),.3048);
    key(d,KEY_MATH);key(d,KEY_2);assert(q.src==0&&q.dst==0&&q.focus==1&&q.chained);
    pick(d,KEY_VARS,2);near(value(q),12.);
    // Absolute temperature retains its original physical value under an
    // affine direction change and rejects below absolute zero.
    q.group=1;q.src=0;q.dst=1;strcpy(q.raw,"-273.15");q.clearAnchor();
    near(value(q),-459.67);
    key(d,KEY_NUM);assert(q.chained);near(value(q),-273.15);
    q.selectUnit(2);near(value(q),0.);
    q.clearAnchor();q.src=0;q.dst=1;strcpy(q.raw,"-273.1500001");
    assert(q.advance(true)==Error::Absolute&&!q.chained&&q.src==0&&q.dst==1);
    double temp;
    assert(quantityInput(1,0,"-273.150000000000001",temp)==Error::Absolute);
    assert(quantityInput(1,0,"-0.273150000000000001e3",temp)==Error::Absolute);
    assert(quantityInput(1,0,"-273.149999999999999",temp)==Error::None);
    assert(quantityInput(1,0,"-273150e-3",temp)==Error::None);
    assert(quantityInput(1,1,"-459.67000000000001",temp)==Error::Absolute);
    assert(quantityInput(1,1,"-0.45967e3",temp)==Error::None);
    assert(quantityInput(1,2,"-0.000",temp)==Error::None);
    assert(quantityInput(1,2,"-1e-120",temp)==Error::Absolute);
    assert(quantityInput(15,0,"-273.150000000000001",temp)==Error::None);
    q.group=15;q.src=0;q.dst=1;strcpy(q.raw,"-273.15");
    near(value(q),-491.67); // delta, never the affine offset
    // Cancelling a picker after moving focus/page leaves draft and prior
    // unit unchanged, and outside picker numeric keys edit decimal tokens.
    q.group=0;q.focus=0;q.src=3;q.dst=6;strcpy(q.raw,"12.");q.fresh=false;
    key(d,KEY_VARS);key(d,KEY_F2);key(d,KEY_UP);key(d,KEY_ON);
    assert(q.src==3&&q.dst==6&&!strcmp(q.raw,"12."));
    key(d,KEY_7);assert(!strcmp(q.raw,"12.7"));
    // Partial exponent: browsing/cancelling must not parse, truncate or
    // mark the pending input as fresh. Finish typing and reuse it normally.
    q.group=0;q.src=0;q.dst=1;q.focus=0;strcpy(q.raw,"1e");q.clearAnchor();q.reverseEdit=false;q.fresh=false;
    key(d,KEY_F3);assert(d.pickerOpen());key(d,KEY_RIGHT);key(d,KEY_F6);
    assert(!d.pickerOpen()&&!strcmp(q.raw,"1e")&&!q.fresh&&q.dst==1);
    q.focus=0;key(d,KEY_2);assert(!strcmp(q.raw,"1e2"));near(value(q),100/.3048);
    // True bidirectional editing: typing on Result edits Result and reverse-converts Input.
    q.group=0;q.src=0;q.dst=1;q.focus=1;q.fresh=true;q.reverseEdit=false;
    key(d,KEY_1);key(d,KEY_0);
    assert(q.reverseEdit&&!strcmp(q.raw,"10"));
    {
        char revIn[32];double x;
        assert(q.sourceText(revIn)==Error::None&&parseDecimal(revIn,x));
        near(x,10.0*0.3048);
    }
    // Switching back to Input and typing switches cleanly back to forward mode.
    q.focus=0;q.fresh=true;key(d,KEY_2);
    assert(!q.reverseEdit&&!strcmp(q.raw,"2"));
    near(value(q),2.0/0.3048);
    // A partial input is not an invalid target unit. It may stay a draft.
    strcpy(q.raw,"1e");q.fresh=false;key(d,KEY_F3);key(d,KEY_3);
    assert(!d.pickerOpen()&&q.dst==2&&!strcmp(q.raw,"1e"));
    unsigned grid=0;
    for(unsigned n=1;n<=96;++n)for(unsigned cols=2;cols<=3;++cols)for(unsigned rows=1;rows<=5;++rows){
        const unsigned per=cols*rows;
        for(unsigned i=0;i<n;++i){
            const unsigned first=i/per*per,here=i-first,remaining=n-first<per?n-first:per;
            const unsigned x=here%cols,y=here/cols;
            for(int step: {-1,1,-int(cols),int(cols)}){
                const int xx=int(x)+(step==-1?-1:step==1?1:0);
                const int yy=int(y)+(step==-int(cols)?-1:step==int(cols)?1:0);
                const int at=yy*int(cols)+xx;
                unsigned expected=(xx>=0&&xx<int(cols)&&yy>=0&&at>=0&&unsigned(at)<remaining)?first+unsigned(at):i;
                assert(deskgrid::move(i,n,cols,step,per)==expected);++grid;
            }
        }
    }
    // Catalog-to-preview must not overwrite a draft before commit.
    q.group=0;q.src=0;q.dst=1;q.focus=0;strcpy(q.raw,"42.0000");q.clearAnchor();d.page=Constants;d.constant=0;
    key(d,KEY_F3);assert(d.picker.menu==RefMenu::Convert);
    double light=0;assert(UnitPreview::constant(constants[0]).value(1,light)==Error::None);near(light,1079252848.8);
    key(d,KEY_RIGHT);key(d,KEY_F6);assert(!strcmp(q.raw,"42.0000")&&d.page==Constants&&d.constant==0);
    unsigned supported=0;for(const auto &c:constants) {
        unsigned g=0,u=0;auto p=UnitPreview::constant(c);
        if(constantFamily(c,g,u)){assert(!strcmp(c.giacUnit,families[g].units[u].giacUnit)&&p.error==Error::None);++supported;}
        else assert(p.error==Error::Operand);
    }
    unsigned qtestGroup=0,qtestUnit=0;assert(supported==9&&!constantFamily(constants[4],qtestGroup,qtestUnit));
    // A nonfinite bit pattern never turns into a displayed zero or inserts a stale number.
    d.page=Bits;d.reg.pad=Pad::Float;d.reg.fp.hex=1;d.reg.fp.valid=1;d.reg.floatBits=0x7fc00000u;
    key(d,KEY_F1);assert(!strcmp(d.result,"NaN")&&d.reg.fp.valid&&!d.reg.fp.hex);
    key(d,KEY_RIGHT);assert(!strcmp(d.result,"NaN")&&d.reg.fp.valid);
    assert(handle(d,KEY_F5,false)==Wait&&d.error==Error::Undefined);key(d,KEY_1);
    assert(d.reg.floatBits==0x3f800000u&&d.reg.fp.valid);
    key(d,KEY_XY);assert(!d.reg.fp.valid);key(d,KEY_F2);assert(!d.reg.fp.hex&&d.error==Error::Input);
    key(d,KEY_2);assert(d.reg.fp.valid&&d.reg.floatBits==0x42c80000u);
    // Changing visual coordinates must not change canonical impedance or
    // inject tiny imaginary components into a known cancelling sum.
    eng::Resume saved{};eng::State e{};e.init(&saved);
    assert(e.ensurePhysical());e.formKind=sources::Count+circuits::Impedance;
    circuits::Result z;assert(e.circuitResult(z)&&z.v[0]==30&&z.v[1]==0);
    for(unsigned i=0;i<20;++i){assert(e.flipImpedance());assert(e.circuitResult(z)&&z.v[0]==30&&z.v[1]==0);}
    e.formFocus=2;assert(e.flipImpedance());
    assert(e.circuitResult(z)&&z.v[0]==30&&z.v[1]==0);
    // A genuine edit replaces the selected canonical source.
    strcpy(e.circuit().raw[2],"5");strcpy(e.circuit().raw[3],"-90");
    e.invalidateImpedance(2);e.invalidateImpedance(3);
    assert(e.circuitResult(z)&&z.v[0]==10&&z.v[1]==0);
    e.releaseSystem();free(saved.physical);
    // Dense picker geometry: odd final page never jumps or selects missing
    // cells; page keys only, and full-width target values stay single col.
    Desk dense{};dense.page=Units;dense.q.dst=1;strcpy(dense.q.raw,"42.5");
    key(dense,KEY_F1);assert(pickerColumns(dense)==2&&pickerPer(dense)==10);
    // Exact 2 pages (10 + 10) for 20 unit families; F2 wraps 0 -> 10 -> 0.
    key(dense,KEY_F2);assert(dense.picker.index==10);
    key(dense,KEY_RIGHT);assert(dense.picker.index==11);
    key(dense,KEY_UP);assert(dense.picker.index==9); // smooth boundary UP -> prev page!
    key(dense,KEY_DOWN);assert(dense.picker.index==11); // smooth boundary DOWN -> next page!
    key(dense,KEY_0);assert(dense.q.group==19&&!dense.pickerOpen()); // digit 0 -> slot 10 (index 19)!
    key(dense,KEY_F3);assert(pickerColumns(dense)==1&&pickerPer(dense)==5);
    key(dense,KEY_UP);assert(dense.picker.index==0);key(dense,KEY_DOWN);assert(dense.picker.index==1);
    key(dense,KEY_F6);assert(!strcmp(dense.q.raw,"42.5"));
    dense.page=Constants;dense.constant=21;key(dense,KEY_F1);assert(dense.picker.index==21);
    key(dense,KEY_8);assert(dense.pickerOpen()&&dense.picker.index==21);
    key(dense,KEY_DOWN);assert(dense.picker.index==1);key(dense,KEY_F6); // smooth boundary DOWN wraps page!
    assert(dense.constant==21);
    // Inspect input never goes through binary64 for integers and does not
    // silently clip a value outside signed/unsigned representable bounds.
    Desk ins{};assert(inspectInteger(ins,"18446744073709551615"));
    assert(ins.reg.width==64&&ins.reg.value==UINT64_MAX&&!ins.reg.signedView);
    assert(!inspectInteger(ins,"18446744073709551616")&&ins.reg.value==UINT64_MAX);
    assert(inspectInteger(ins,"-9223372036854775808"));
    assert(ins.reg.width==64&&ins.reg.signedView&&ins.reg.value==(UINT64_C(1)<<63));
    assert(!inspectInteger(ins,"-9223372036854775809")&&!inspectInteger(ins,"1.5")&&!inspectInteger(ins,"4/2"));
    assert(inspectInteger(ins,"-128")&&ins.reg.width==8&&ins.reg.value==128);
    assert(inspectInteger(ins,"-129")&&ins.reg.width==16&&ins.reg.value==65407);
    assert(inspectInteger(ins,"255")&&ins.reg.width==8&&!ins.reg.signedView);
    assert(inspectInteger(ins,"256")&&ins.reg.width==16);
    assert(inspectFloat(ins,-0.0)&&ins.reg.floatBits==0x80000000u&&!strcmp(ins.result,"-0"));
    assert(inspectFloat(ins,1.5)&&ins.reg.floatBits==0x3fc00000u);
    assert(!inspectFloat(ins,HUGE_VAL)&&!inspectFloat(ins,1e100)&&ins.reg.floatBits==0x3fc00000u);
    assert(handle(ins,KEY_F6,false)==Leave);
    assert(inspectUnits(ins,"42.5")&&ins.pickerOpen());assert(handle(ins,KEY_ON,false)==Leave);
    assert(inspectUnits(ins,"42.5"));assert(handle(ins,KEY_F6,false)==Leave);
    assert(inspectUnits(ins,"42.5"));key(ins,KEY_1);assert(!ins.pickerOpen());
    key(ins,KEY_ON);assert(!*ins.q.raw&&ins.page==Units);assert(handle(ins,KEY_F6,false)==Leave);
    CalcGrid gridState{};gridState.matrix=true;gridState.slot=6;gridState.sizes[6]=2*8+2;
    workbook::Picker oper{};oper.start(6);oper.select(true,18);oper.openOperands(true,gridState.slot);
    for(int n=-99;n<=99;++n){oper.other=uint8_t(99+n);assert(!slotIssue(gridState,oper));}
    assert(shape(gridState,199).empty());
    printf("PASS %u physical grid neighbours; %u convertible constants; ",grid,supported);
    printf("PASS %u group/unit/constant picker selections; anchor, provenance, affine/absolute-zero, high-precision and draft cancellation\n",picks);
}
