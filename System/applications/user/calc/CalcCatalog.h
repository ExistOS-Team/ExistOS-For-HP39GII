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
    CAT_HOME_1 = 2, CAT_HOME_2 = 4, CAT_HOME_3 = 6, CAT_HOME_4 = 8, CAT_HOME_5 = 10, CAT_HOME_MASK = 0x0e,
    CAT_FLAG_FORMULA = 0x80 // lookup label for a real expression recipe, not a CAS command
};

// The first four groups retain their original order; pinyin infix is last.
// The empty All picker still uses its direct ROM order.
static constexpr int CALC_CATALOG_MAX = 480;
struct CalcCatalogMatches {
    enum Group : uint8_t { NamePrefix, InitialsExact, NameSubstring, InitialsPrefix, InitialsInfix, GroupCount };
    uint32_t bits[GroupCount][CALC_CATALOG_MAX / 32];
    uint16_t end[GroupCount];
    enum Mode : uint8_t { Category, Browse, Ranked } mode;
    uint8_t englishAlias; // 0, or one exact alias before the final infix group
    int operator[](int index) const;
};
static_assert(sizeof(CalcCatalogMatches) <= 312, "keep picker RAM bounded");

/* Stable direct command identity. All decoded strings are owned by their caller. */
struct CalcCatalogEntry {
    const char *name;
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


// Detail decoding uses caller-owned storage; the returned pointer is
// valid until that buffer is reused, never a shared mutable cache.
using CalcCatalogDetailBuffer=char[64];
using CalcCatalogRecipeBuffer=char[88];
const char *calcCatalogRecipe(int idx, CalcCatalogRecipeBuffer &out);
const char *calcCatalogShort(int idx,bool zh,CalcCatalogDetailBuffer &out);
const char *calcCatalogDetailZh(int idx, CalcCatalogDetailBuffer &out);
const char *calcCatalogDetailEn(int idx, CalcCatalogDetailBuffer &out);

// Compact read-only projection from completion commands onto the MATH catalog.
int calcCatalogGuideId(unsigned guideIndex);


// Nonempty literal command prefix in ASCII case-insensitive lexical order.
// Range offsets are ordinals, not catalog IDs; both can exceed 255.
struct CalcCatalogPrefixRange { uint16_t begin, count; };
CalcCatalogPrefixRange calcCatalogCompletionPrefix(const char *prefix, unsigned len);
int calcCatalogCompletionId(unsigned ordinal);
