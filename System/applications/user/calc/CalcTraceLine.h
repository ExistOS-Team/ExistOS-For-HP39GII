#pragma once
#include <stddef.h>
namespace trace_line {
// Frozen at entry; lives in Calc's mutually exclusive modal mailbox.
struct Frame {double x,y,m; char id[12]; const char *error; bool normal,detail,chain,copied;};
struct Point {double x,y;};
bool equation(const Frame &,char *,size_t,bool forCalc);
bool segment(const Frame &,double left,double right,double bottom,double top,Point &,Point &);
}
