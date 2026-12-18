#pragma once

#include <stdint.h>

// Keep the keyboard and MATH summation skeleton in sync. Bounds have no defaults.
static constexpr char kSumTemplate[] = "sum(,x,,)";
static constexpr int kSumCursorBack = sizeof(kSumTemplate) - sizeof("sum(");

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

enum CalcCatFlags : uint8_t {
    CAT_FLAG_NONE  = 0,
    /* Already reachable via F1 CAS, F2 Func, or dedicated hardware keys.
     * Kept fully searchable (and in its category), but placed after core
     * non-duplicated entries when browsing [All] with an empty query. */
    CAT_FLAG_QUICK = 1,
    // Optional curated home rank in the upper bits. Search never uses it.
    CAT_HOME_1 = 2, CAT_HOME_2 = 4, CAT_HOME_3 = 6, CAT_HOME_4 = 8, CAT_HOME_5 = 10
};

// One bit per row in each of two rank-ordered groups. The same 244 bytes
// support 960 entries; browsing All uses a precomputed order directly.
static constexpr int CALC_CATALOG_MAX = 960;
struct CalcCatalogMatches {
    uint8_t bits[2][CALC_CATALOG_MAX / 8];
    uint16_t prefixes;
    bool ranked;
    bool browse;
    int operator[](int index) const;
};
static_assert(sizeof(CalcCatalogMatches) == 244, "keep picker RAM bounded");

/* Packed 16-byte .rodata entry on 32-bit ARM (0 B static RAM). */
struct CalcCatalogEntry {
    const char *name;
    const char *tmpl;
    const char *hint;
    uint8_t cat;
    int8_t cursor_back;
    uint8_t freq;   /* Estimated usage frequency rank (lower = more frequent) */
    uint8_t flags;  /* CalcCatFlags bitmask */
};

const char *calcCatalogCatName(uint8_t cat);
int calcCatalogTotalCount(void);
const CalcCatalogEntry *calcCatalogGet(int index);

/* Filters catalog by category (CAT_ALL = any) and case-insensitive query string.
 * - Empty query in CAT_ALL: five common tools, then by estimated frequency with CAT_FLAG_QUICK
 *   entries deprioritized so [All] complements F1 CAS / F2 Func and [Calc].
 * - Empty query in a specific category: ordered by category sequence.
 * - Non-empty query: prefix matches before substring matches, both ranked by
 *   estimated frequency (including F1 CAS / F2 Func commands). A physical
 *   letter prefix can also cross digits/underscores after three letters. */
int calcCatalogFilter(uint8_t cat, const char *query, CalcCatalogMatches *out, int max_out);
