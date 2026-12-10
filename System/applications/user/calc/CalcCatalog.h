#pragma once

#include <stdint.h>

enum CalcCatId : uint8_t {
    CAT_ALL   = 0,
    CAT_CALC  = 1,
    CAT_ALG   = 2,
    CAT_SOLVE = 3,
    CAT_MAT   = 4,
    CAT_TRIG  = 5,
    CAT_NUM   = 6,
    CAT_STAT  = 7,
    CAT_COUNT = 8
};

struct CalcCatalogEntry {
    uint8_t cat;
    const char *name;
    const char *tmpl;
    int8_t cursor_back;
    const char *hint;
};

const char *calcCatalogCatName(uint8_t cat);
int calcCatalogTotalCount(void);
const CalcCatalogEntry *calcCatalogGet(int index);

/* Filters catalog by category (CAT_ALL = any) and case-insensitive query string.
 * Prefix matches are ordered ahead of substring matches. Returns match count. */
int calcCatalogFilter(uint8_t cat, const char *query, uint16_t *out_indices, int max_out);
