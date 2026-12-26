// One genuine ARM binary64 display formatter. Standalone host examples
// use the identical header body; no duplicate internal ARM target attributes.
#define HP39_DECIMAL_OWNER 1
#include "CalcDecimal.h"

// Same one implementation and target EABI as older diagnostic ELF readers.
// No wrapper body or second byte of executable code is emitted.
extern "C" void hp39_decimal_legacy(char *,double,int)
    __asm__("_ZN12calc_decimal6formatERA32_cdi") __attribute__((alias("hp39_decimal_format")));
