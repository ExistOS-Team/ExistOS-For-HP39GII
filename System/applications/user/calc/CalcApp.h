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
#define CALC_EXIT_SHUTDOWN   2  /* User pressed SHIFT+ON or Auto-Off inside Calc */

/*
 * Runs the native modern 16-level grayscale CAS calculator & 2D function plotter
 * on UI_Display. Reuses ExistOS's shared static CAS stack via CalcEngine and
 * cleans up all Giac heap allocations before returning.
 */
int RunNativeCalc(UI_Display *disp);
/* Same worker/session, start in the selected slot catalog. */
int RunCalcSlots(UI_Display *disp, bool matrix);
/* Same worker/session, open the modal study desk first. */
int RunStudyDesk(UI_Display *disp);
/* Open one read-only study panel, checked by the same input dispatcher. */
int RunStudyTool(UI_Display *disp,unsigned shortcut);
/* Pure shared renderer. No Calc state, history, or CAS worker. */
void DrawCalcKeymapCard(UI_Display *disp,unsigned page);

#ifdef __cplusplus
}
#endif
