#pragma once

#include <stdbool.h>
#include "FreeRTOS.h"
#include "SystemUI.h"
#include "UICore.h"
#ifdef __cplusplus
#include "CalcPyMatrix.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* Return codes from RunNativeCalc() */
#define CALC_EXIT_HOME       0  /* Returned cleanly to ExistOS Apps home */
#define CALC_EXIT_SHUTDOWN   2  /* User pressed SHIFT+ON or Auto-Off inside Calc */

/*
 * Runs the native modern 16-level grayscale CAS calculator & 2D function plotter
 * on UI_Display. Reuses ExistOS's shared static CAS stack via CalcEngine and
 * returns the stack before parking the retained Calc session.
 */
int RunNativeCalc(UI_Display *disp);
bool CalcHotHasUnsaved(void);
bool CalcTakePowerConsent(void);
/* Python can read only an already opened, parked worksheet with no pending
 * cell edit. NULL output returns row count, -1 means unavailable.
 * A non-NULL output returns 1 (including a NaN missing cell), 0 refused.
 */
int CalcReadDataColumn(unsigned column,unsigned row,double *out);
/* -1 not ready, 0 empty column, +1 occupied. Never opens old disk data. */
int CalcDataColumnStatus(unsigned column);
/* Foreground-only, explicitly confirmed. 0 imported, -1 unavailable,
 * 1 occupied, 2 validation/allocation failure. No file write.
 */
int CalcApplyDataColumn(unsigned column,const double *values,unsigned rows);

// A matrix selection is a slot identifier, not a long-lived snapshot.
int CalcPyMatrixSelection(void); // 0 none, 1..9 selected
void CalcPySelectMatrix(unsigned selection);
void CalcPyMatrixIndex(uint8_t out[9]); // shape only; 253 draft, 254 unknown, 255 incompatible
int CalcPyReadMatrix(struct CalcPyMatrix *result);
int CalcPyPrepareMatrix(struct CalcPyMatrix *draft);
int CalcPyApplyMatrix(struct CalcPyMatrix *draft);

/* Same worker/session, start in the selected slot catalog. */
int RunCalcSlots(UI_Display *disp, bool matrix);
/* Open an existing graph, object catalog or number table, with Apps as its owner. */
int RunCalcGraph(UI_Display *disp,unsigned graphKey);
/* Open an editable native workspace using its public desktop shortcut. */
int RunStudyTool(UI_Display *disp,unsigned shortcut);
/* Files enters an explicitly confirmed, read-only CSV/TSV preview. */
int RunDataFileImport(UI_Display *disp,const char *path);
/* Pure shared renderer. No Calc state, history, or CAS worker. */
void DrawCalcKeymapCard(UI_Display *disp,unsigned page);

#ifdef __cplusplus
}
#endif
