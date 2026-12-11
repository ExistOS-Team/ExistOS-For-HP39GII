#pragma once

#include <stddef.h>

#include "filesystem/fatfs/ff.h"

struct CalcStoragePaths {
    const char *primary;
    const char *alternate;
    const char *legacy_temp;
};

/* Opens the newest complete snapshot at the start of its text payload. */
bool calcStorageOpen(FIL *file, const CalcStoragePaths &paths, size_t max_payload);

/* Writes the inactive slot, keeping the newest complete snapshot available. */
bool calcStorageSave(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload);
