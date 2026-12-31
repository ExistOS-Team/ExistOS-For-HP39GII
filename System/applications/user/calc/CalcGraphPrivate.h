#pragma once
// Graph-only interfaces. The state owns the scene; the view cannot submit CAS jobs.
namespace calc_internal {
// CalcPlotApp
bool requirePlotSlot(CalcState *st);
void tableToPlot(CalcState *st);
void selectGraphLayer(CalcState *st,uint16_t id,bool solo);
bool selectDataset(CalcState *st,uint16_t id);
void displayGraphImport(CalcState *st,uint16_t id,bool overlay,bool fresh=false);
void formatSetupValue(double v, char *out, size_t size);
// CalcGraphSampling
bool usableAxis(double lo, double hi, int count = PLOT_W);
bool panAxis(CalcState *st, double &lo, double &hi, int direction, int count=PLOT_W);
double tableStep(const CalcState *st);
double tableCoordinate(double anchor, double step, int row);
bool usableTable(double anchor, double step, int row = 0);
int activePlotSlots(const CalcState *st,int (&slots)[CALC_PLOT_SLOTS]);
void tableChoose(CalcState *st, int slot, bool gridFocus = false);
void applySquareYRange(CalcState *st, double center_y,bool equalPaper=false);
void queuePlotCompile(CalcState *st, int slot);
bool localPlot(const CalcState *st,int slot);
bool sampleLocalPlot(CalcState *st,int slot,bool compile=false);
bool initialPlotWindow(const CalcState *st);
void clearPlotSlot(CalcState *st, int slot);
bool anyPlotImplicit(const CalcState *st);
void settlePlotView(CalcState *st);
void refreshLiveBook(CalcState *st);
void startOverflow(CalcState *st);
bool saveMixedObject(CalcState *st);
void finishOverflow(CalcState *st);
unsigned objectTraceLimit(const CalcState *st);
void copyObjectPoint(CalcState *st);
double plotPixelToX(const CalcState *st, int px);
bool plotEvalAtX(const CalcState *st, int slot, double x, double *y_out);
int plotGetImplicitBranchCount(const CalcState *st, int slot, int px);
void plotJumpTraceToX(CalcState *st, double x);
void showPlotAnalysis(CalcState *st, int slot, const CalcRootResult &r);
void runPlotAnalysis(CalcState *st, int action);
// CalcGraphScene
bool pathStop();
void syncObjectRegistry(CalcState *st);
unsigned objectCount(const CalcState *st);
int scalarObject(const CalcState *st,unsigned row);
int mixedObject(const CalcState *st,unsigned row);
bool dataObject(const CalcState *st,unsigned row);
bool restorePlotHistory(CalcState *st);
bool mixedParameter(const CalcState *st);
bool returnMixedScalar(CalcState *st,bool cancel=false);
bool storeMixedField(CalcState *st,uint32_t key);
void cancelGraphForm(CalcState *st);
void graphInsertMenu(CalcState *st);
unsigned mixedAnalysisCount(const calc_mixed::Layers &m);
int mixedLocalAction(const calc_mixed::Layers &m,unsigned choice);
void graphEnter(CalcState*,calc_graph::Page,bool inspect=false);
void openMixed(CalcState*,bool windows,bool inspect);
void enterObjectTable(CalcState *st);
void openBookFromGraph(CalcState *st,DataReturnTarget nav);
unsigned objectListRows(const CalcState *st);
// CalcGraphKeys
void commitScalarDraft(CalcState *st,const char *s,bool plot);
double regionY(const CalcState *st,int y);
void openRegion(CalcState *st,bool shade);
}
