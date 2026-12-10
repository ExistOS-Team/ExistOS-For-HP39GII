#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 24-byte 12x12 monochrome glyph (2 bytes/row, MSB first) or NULL */
const uint8_t *ui_find_hanzi12(uint16_t gbk);

#ifdef __cplusplus
}
#endif
