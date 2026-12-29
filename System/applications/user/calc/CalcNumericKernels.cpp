#include "CalcPlotRpn.h"
#include "CalcStats.h"
#ifdef HP39_SHARED_NUMERIC_KERNELS
#define HP39_DEFINE_SPECTRUM_KERNEL
#include "CalcLabSpectrum.h"
#endif

#ifdef HP39_SHARED_NUMERIC_KERNELS
CALC_PLOT_ARM_O2 bool
evalRpnProgram(const uint8_t *ops, const uint8_t *args, const double *consts, int len,
               double x, double y, bool deg_mode, double *out_val) {
    return evalRpnBody<false>(ops,args,consts,len,x,y,deg_mode,out_val);
}

// One definition for the list/plot calibration callers.
bool calc_stats::integerSheetMoments(const CalcStats &s,SmallFit &out) {
    return integerMomentsCore<false>(s,out,1,1);
}
#endif
