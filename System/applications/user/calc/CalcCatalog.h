#pragma once

#include <stdint.h>
#include "CalcOptionalTemplates.h"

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

// The first four groups retain their original order; pinyin infix is last.
// The empty All picker still uses its direct ROM order.
static constexpr int CALC_CATALOG_MAX = 352;
struct CalcCatalogMatches {
    enum Group : uint8_t { NamePrefix, InitialsExact, NameSubstring, InitialsPrefix, InitialsInfix, GroupCount };
    uint32_t bits[GroupCount][CALC_CATALOG_MAX / 32];
    uint16_t end[GroupCount];
    enum Mode : uint8_t { Category, Browse, Ranked } mode;
    uint8_t englishAlias; // 0, or one exact alias before the final infix group
    int operator[](int index) const;
};
static_assert(sizeof(CalcCatalogMatches) <= 244, "keep picker RAM bounded");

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
 *   letter prefix can also cross digits/underscores after three letters.
 * - Pinyin initials (two or more ASCII letters): new rows only, after
 *   command prefixes. Exact initials precede name substrings so weak
 *   substring results don't bury a complete Chinese abbreviation. An exact
 *   English synonym can add its canonical command after the original four
 *   groups. Contiguous
 *   non-leading initials are searched last, without changing prior ranks. */
int calcCatalogFilter(uint8_t cat, const char *query, CalcCatalogMatches *out, int max_out);

const char *calcCatalogZh(int idx);
const char *calcCatalogDetailZh(int idx);
const char *calcCatalogDetailEn(int idx);

// Precomputed in flash, using the fixed 6/12 px catalogue font metrics.
struct CalcCatalogRowWidths { uint8_t tmpl, hintEn, hintZh; };
CalcCatalogRowWidths calcCatalogRowWidths(int idx);

// Compact read-only projection from completion commands onto the MATH catalog.
int calcCatalogGuideId(unsigned guideIndex);


// Nonempty literal command prefix in ASCII case-insensitive lexical order.
// Range offsets are ordinals, not catalog IDs; both can exceed 255.
struct CalcCatalogPrefixRange { uint16_t begin, count; };
CalcCatalogPrefixRange calcCatalogCompletionPrefix(const char *prefix, unsigned len);
int calcCatalogCompletionId(unsigned ordinal);
