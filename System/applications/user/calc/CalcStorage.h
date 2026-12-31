#pragma once

#include <stddef.h>
#include <stdint.h>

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
// Optional identity of the *selected, fully verified* checksummed snapshot.
// Never produced by a failed/legacy read; the CRC includes the generation
// header and full payload, using the existing #Calc1 algorithm.
struct CalcStorageId {
    uint32_t generation=0,crc=0;
    bool checksummed=false;
    bool alternate=false; // paired API: which physical slot owns this identity
};


/* Stream a bounded text snapshot while verifying it. A candidate starts
 * with consume(user, nullptr, 0) to reset any provisional records. Publish
 * records only on Loaded. CRC fallback may restart the stream.
 * A handler that owns a mutable reader may choose its next nonempty span
 * by updating chunk/capacity during consume (including reset). The storage
 * loop obtains both once per read and checks the bytes before calling it. */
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

// Identity-bearing variants are used by optional worksheet metadata.
// Existing readers retain their original signatures and behavior.
CalcLoadStatus calcStorageLoadId(FIL *file,const CalcStoragePaths &paths,char *&data,
                                 size_t capacity,size_t &size,CalcStorageId &id);
CalcLoadStatus calcStorageStreamId(FIL *file,const CalcStoragePaths &paths,size_t limit,
                                   const CalcStorageReader &reader,CalcStorageId &id);
// Inspect one checksummed slot independently. The formula archive must
// validate format ownership before allowing the inactive name to be reused.
// All existing paired readers/writers retain their original behavior.
CalcLoadStatus calcStorageLoadOne(FIL *file,const char *path,char *&data,
                                  size_t capacity,size_t &size,CalcStorageId &id);
// Formula archive's fixed-size write only. A missing target is created
// exclusively; an existing target is verified again on its read/write
// handle before any bytes are changed. No truncating open is used.
bool calcStorageWriteOwned(FIL *file,const char *path,const CalcStorageId &before,
                           uint32_t generation,const char *data,size_t size,
                           bool (*owns)(const char *,size_t));
uint32_t calcStorageCrc32(const char *data,size_t size);

/* Writes the inactive slot, keeping the newest complete snapshot available.
 * Optional scratch must not alias data. It batches old-slot verification,
 * never bypassing CRC or byte-for-byte comparison. */
bool calcStorageSave(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload, char *scratch = nullptr,
                     UINT capacity = 0);

// Require a complete checksummed byte-for-byte readback. For an unchanged
// slot, latest() already performed that comparison on its open handle.
bool calcStorageSaveVerified(FIL *file, const CalcStoragePaths &paths, const char *data,
                             size_t size, size_t max_payload, char *scratch, UINT capacity);

// Explicitly advance an otherwise identical base snapshot to invalidate an
// optional matching metadata record. Same inactive-slot rules/read guards.
bool calcStorageSaveNext(FIL *file,const CalcStoragePaths &paths,const char *data,
                         size_t size,size_t max_payload);

// Prepare an optional companion for the exact inactive slot and checksum
// BEFORE writing the base generation. A failed preparation leaves the
// existing base snapshot(s) alone. A deduplicated save never calls prepare.
using CalcStoragePrepare = bool (*)(void *, FIL *, const CalcStorageId &);
bool calcStorageSavePrepared(FIL *file,const CalcStoragePaths &paths,const char *data,
                             size_t size,size_t max_payload,bool force,
                             CalcStoragePrepare prepare,void *context);

// A streamed rewrite of the newest checksummed generation. Consume stages
// provisional data during CRC verification; prepare runs only after the
// verified snapshot and both handles are safely closed. The caller may
// certify byte identity (not just CRC equality) to avoid an unnecessary write.
enum class CalcRewriteStatus : unsigned char { Failed, Saved, LegacyOrMissing };
CalcRewriteStatus calcStorageRewrite(FIL *file, const CalcStoragePaths &paths,
                                     size_t limit, const CalcStorageReader &reader,
                                     const char *data,
                                     bool (*prepare)(void *, size_t &, bool &));

// One read of the current newest complete strict snapshot: the stream
// validates the domain's on-disk format while storage checks CRC and exact
// byte equality with the proposed payload. Only after both handles close
// may Validate authorize an inactive-slot commit (and force a new identity).
// Missing means both names absent; corruption or ambiguous I/O is Protected.
// Changed writes still require a normal newest-generation CRC/byte readback.
enum class CalcCheckedSave : unsigned char { Protected, Unconfirmed, Confirmed };
using CalcStorageValidate = bool (*)(void *, FIL *, const CalcStorageId &, bool same, bool &force);
CalcCheckedSave calcStorageSaveChecked(FIL *file,const CalcStoragePaths &paths,
                                     const char *data,size_t size,size_t limit,
                                     const CalcStorageReader &reader,bool force,
                                     CalcStorageValidate validate,CalcStoragePrepare prepare,
                                     void *context,CalcStorageId &id);
