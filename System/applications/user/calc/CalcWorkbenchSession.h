#pragma once
#include "CalcSession.h"
namespace calc_internal {
struct CalcState;
bool captureWorkbench(datum_session::Writer &w,CalcState *state);
void restoreDataMetaOnFirstOpen(CalcState *state);
void restoreWorkbench(unsigned route,CalcState *state);
}
