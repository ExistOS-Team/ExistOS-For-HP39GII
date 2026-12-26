#pragma once
#include <cstdint>
class UI_Display;
namespace lab_book {struct Book;}
namespace calc_internal {
struct CalcState;
void openSpectrum(CalcState*);
void spectrumKey(CalcState*,uint32_t);
void drawSpectrum(UI_Display*,const lab_book::Book&);
void spectrumSoftkeys(const lab_book::Book&,const char **);
}
