#pragma once

#include <stdbool.h>
#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes from RunNativeCalc() */
#define CALC_EXIT_HOME       0  /* Returned cleanly to ExistOS Apps home */
#define CALC_EXIT_KHICAS     1  /* User chose "Open KhiCAS Pro" from Calc menu */
#define CALC_EXIT_SHUTDOWN   2  /* User pressed SHIFT+ON inside Calc */

/*
 * Runs the native modern 256-level grayscale CAS calculator & 2D function plotter
 * on UI_Display. Reuses ExistOS's shared 40 KB static CAS stack via CalcEngine and
 * cleans up all Giac heap allocations before returning.
 */
int RunNativeCalc(UI_Display *disp);

#ifdef __cplusplus
}
#endif
