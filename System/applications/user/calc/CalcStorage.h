#pragma once

#include <stddef.h>

#include "filesystem/fatfs/ff.h"

struct CalcStoragePaths {
    const char *primary;
    const char *alternate;
    const char *legacy_temp;
    // Null legacy_temp selects checksummed snapshots only. A zero-byte or
    // torn first-generation file must not masquerade as a legacy empty file.
    constexpr bool allowLegacy() const { return legacy_temp!=nullptr; }
};

enum class CalcLoadStatus : unsigned char { Failed, Loaded, Missing };

/* Stream a bounded text snapshot while verifying it. A candidate starts
 * with consume(user, nullptr, 0) to reset any provisional records. Publish
 * records only on Loaded. CRC fallback may restart the stream. */
struct CalcStorageReader {
    char *chunk;
    UINT capacity;
    void *user;
    void (*consume)(void *, const char *, size_t);
};

CalcLoadStatus calcStorageStream(FIL *file, const CalcStoragePaths &paths,
                                size_t limit, const CalcStorageReader &reader);

/* Missing means all three paths were absent. On Loaded the caller owns a
 * malloc'ed, NUL-terminated payload; otherwise data is null and size is 0.
 * A failed read never authorizes overwriting a potentially newer snapshot. */
CalcLoadStatus calcStorageLoad(FIL *file, const CalcStoragePaths &paths, char *&data,
                               size_t capacity, size_t &size);

/* Writes the inactive slot, keeping the newest complete snapshot available.
 * Optional scratch must not alias data. It batches old-slot verification,
 * never bypassing CRC or byte-for-byte comparison. */
bool calcStorageSave(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload, char *scratch = nullptr,
                     UINT capacity = 0);

// A streamed rewrite of the newest checksummed generation. Consume stages
// provisional data during CRC verification; prepare runs only after the
// verified snapshot and both handles are safely closed. The caller may
// certify byte identity (not just CRC equality) to avoid an unnecessary write.
enum class CalcRewriteStatus : unsigned char { Failed, Saved, LegacyOrMissing };
CalcRewriteStatus calcStorageRewrite(FIL *file, const CalcStoragePaths &paths,
                                     size_t limit, const CalcStorageReader &reader,
                                     const char *data,
                                     bool (*prepare)(void *, size_t &, bool &));
