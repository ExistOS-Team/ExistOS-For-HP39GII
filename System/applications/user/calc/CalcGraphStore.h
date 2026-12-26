#pragma once
#include "CalcSession.h"
namespace calc_internal {
struct CalcState;
bool writeGraphRegistry(datum_session::Writer &,const CalcState *);
bool restoreGraphRegistry(CalcState *);
}
extern "C" size_t CalcGraphSaveAllowance();
