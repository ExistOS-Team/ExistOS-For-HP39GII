// Real picker transitions; actual F4/F5/F6 dispatch and result handling
// are covered by APPS -> 6 in qa/r5-reference/reference_arm.py.
#include "SlotPicker.h"
#include <cassert>
#include <cstring>
#include <cstdio>
using namespace workbook;
int main() {
    Picker p{};uint8_t slot=0;p.start(slot);
    const Shape empty{0,0},square{2,2},mismatch{3,1};
    char expr[32];
    assert(p.menuExpr(true,slot,expr)&&!strcmp(expr,"det(M1)"));
    assert(p.choice(true).issue(empty,empty,true));
    p.moveMenu(true,2);p.moveMenu(true,1);assert(p.item==10);
    p.openOperands(true,slot);assert(p.view==View::Operands);
    assert(p.choice(true).issue(square,empty,true)&&p.choice(true).issue(square,mismatch,true));
    slot=p.flip(slot);assert(slot==1&&p.second);
    slot=8;assert(p.a(slot)==0&&p.b(slot)==8);assert(!p.choice(true).issue(square,square,true));
    assert(p.emit(true,slot,expr)&&!strcmp(expr,"M1*M9"));
    p.view=View::Menu;p.moveMenu(true,-1);
    assert(p.menuExpr(true,slot,expr)&&!strcmp(expr,"rref(M1)")&&p.second&&slot==8);
    p.openOperands(true,slot);assert(!p.second&&slot==0);
    p.view=View::Menu;p.moveMenu(true,1);assert(p.menuExpr(true,slot,expr)&&!strcmp(expr,"M1*M9"));
    p.select(true,18);p.openOperands(true,slot);assert(p.other==101&&p.emit(true,slot,expr)&&!strcmp(expr,"M1^(2)"));
    puts("PASS live picker: empty/mismatched input, non-first B, cancel/single operand normalization, actual previews and power");
}
