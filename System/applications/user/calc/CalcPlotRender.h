#pragma once
// Internal read-side bridge from graph sampling to the native LCD renderer.
namespace calc_internal {
bool plotMapY(double y,double y_min,double y_max,int *py_out);
uint8_t mixedColor(const calc_mixed::Layers &m,unsigned i);
int nextActivePlotSlot(const CalcState *st, int cur, int dir);
unsigned dataPointCount(const CalcState *st);
bool dataPoint(const CalcState *st,unsigned row,track::Point &p);
inline unsigned dataCount(const calc_data::Overlay &o){return o.liveBook()?o.liveN:o.n;}
bool dataPointOf(const CalcState *st,const calc_data::Overlay &o,unsigned row,track::Point &p);
calc_data::Overlay *datasetAt(const CalcState *st,uint16_t id);
unsigned visibleDataCount(const CalcState *st);
bool overflowPictureCurrent(const CalcState *st,const calc_mixed::Layer &l);
}
