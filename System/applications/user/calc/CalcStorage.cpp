#include "CalcStorage.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace {

constexpr char MAGIC[] = "#Calc1 ";
constexpr size_t GENERATION_OFFSET = sizeof(MAGIC) - 1;
constexpr size_t CHECKSUM_OFFSET = GENERATION_OFFSET + 9;
constexpr size_t HEADER_SIZE = CHECKSUM_OFFSET + 9;

enum class SlotState { Missing, Invalid, IoError, Legacy, Candidate, Complete };

struct Slot {
    SlotState state;
    uint32_t generation = 0;
    uint32_t hash = 0;
    uint32_t expected = 0;
    bool matches = false;
    FIL *file = nullptr;

    bool close() {
        if (!file) return true;
        const FRESULT res = f_close(file);
        file = nullptr;
        return res == FR_OK;
    }
};

// Same reflected CRC-32 as #Calc1. The table is evaluated at build time
// in VROM, not charged to the task stack, heap or static writable RAM.
struct CrcBytes {
    uint32_t lut[256]{};
    constexpr CrcBytes() {
        for (uint32_t i=0; i<256; ++i) {
            uint32_t v=i;
            for (int k=0; k<8; ++k) v=(v>>1) ^ ((v&1) ? 0xedb88320U : 0);
            lut[i]=v;
        }
    }
    inline __attribute__((always_inline)) uint32_t step(uint32_t h, char c) const {
        return (h>>8) ^ lut[(h ^ static_cast<unsigned char>(c)) & 255U];
    }
};

#if defined(__arm__)
// ARM926 can combine table indexing and the reflected shift with its
// ordinary ARM addressing/ALU operations. Only this checksum kernel uses
// ARM state; all callers and the table remain unchanged.
__attribute__((target("arm"),optimize("O2"),noinline))
#endif
uint32_t checksum(uint32_t hash, const char *data, size_t size) {
    static constexpr CrcBytes bytes{};
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Reflect each byte of an aligned LE word through the same single
    // 1 KiB table. This uses a restartable word load, not LDM.
    while (size && (reinterpret_cast<uintptr_t>(data) & 3U)) {
        hash = bytes.step(hash, *data++);
        --size;
    }
    while (size >= 4) {
        uint32_t word;
        __builtin_memcpy(&word, __builtin_assume_aligned(data, 4), sizeof word);
        hash ^= word;
        hash = bytes.step(hash, 0);
        hash = bytes.step(hash, 0);
        hash = bytes.step(hash, 0);
        hash = bytes.step(hash, 0);
        data += 4;
        size -= 4;
    }
#endif
    while (size--) hash = bytes.step(hash, *data++);
    return hash;
}

bool readHex(const char *text, uint32_t &value) {
    value = 0;
    for (int i = 0; i < 8; ++i) {
        unsigned digit = static_cast<unsigned>(text[i] - '0');
        if (digit > 9) {
            digit = static_cast<unsigned>(text[i] - 'a') + 10U;
            if (text[i] < 'a' || digit > 15) return false;
        }
        value = (value << 4) | digit;
    }
    return true;
}

void writeHex(char *text, uint32_t value) {
    for (int i = 7; i >= 0; --i) {
        text[i] = "0123456789abcdef"[value & 15U];
        value >>= 4;
    }
}

bool readAll(FIL *file, char *data, UINT size) {
    UINT read = 0;
    return f_read(file, data, size, &read) == FR_OK && read == size;
}

bool writeAll(FIL *file, const char *data, UINT size) {
    UINT written = 0;
    return f_write(file, data, size, &written) == FR_OK && written == size;
}

Slot readHeader(FIL *file, size_t max_payload, bool allow_legacy) {
    const FSIZE_t size = f_size(file);
    if (size >= HEADER_SIZE && size - HEADER_SIZE > max_payload) return {SlotState::Invalid};

    char header[HEADER_SIZE];
    const UINT header_read = size < HEADER_SIZE ? static_cast<UINT>(size) : HEADER_SIZE;
    if (header_read > 0 && !readAll(file, header, header_read)) return {SlotState::IoError};

    const size_t prefix_size = header_read < GENERATION_OFFSET ? header_read : GENERATION_OFFSET;
    if (prefix_size == 0 || memcmp(header, MAGIC, prefix_size) != 0) {
        return {allow_legacy && size <= max_payload ? SlotState::Legacy : SlotState::Invalid};
    }
    uint32_t generation, expected;
    if (header_read != HEADER_SIZE || header[CHECKSUM_OFFSET - 1] != ' ' ||
        header[HEADER_SIZE - 1] != '\n' ||
        !readHex(header + GENERATION_OFFSET, generation) ||
        !readHex(header + CHECKSUM_OFFSET, expected)) {
        return {SlotState::Invalid};
    }

    return {SlotState::Candidate, generation, checksum(UINT32_MAX, header, CHECKSUM_OFFSET), expected};
}

Slot inspect(FIL *file, const char *path, size_t max_payload, bool allow_legacy) {
    const FRESULT res = f_open(file, path, FA_READ);
    if (res == FR_NO_FILE) return {SlotState::Missing};
    if (res != FR_OK) return {SlotState::IoError};
    Slot slot = readHeader(file, max_payload, allow_legacy);
    slot.file = file;
    return slot;
}

// Allocate only the selected candidate, never capacity bytes for an empty
// device. A fallback discards the previous (invalid) candidate first.
bool allocatePayload(char **data, size_t n) {
    free(*data);
    *data = n < SIZE_MAX ? (char *)malloc(n + 1) : nullptr;
    if (!*data) return false;
    (*data)[n] = 0;
    return true;
}

void verify(Slot &slot, const char *compare, size_t compare_size, char **data,
            const CalcStorageReader *reader) {
    if (slot.state != SlotState::Candidate) return;
    char chunk[128];
    const FSIZE_t payload = f_size(slot.file) - HEADER_SIZE;
    if (data && !allocatePayload(data, payload)) {
        slot.state = SlotState::IoError;
        return;
    }
    if (reader && reader->consume) reader->consume(reader->user, nullptr, 0);
    bool matches = compare != nullptr && payload == compare_size;
    for (FSIZE_t remaining = payload; remaining > 0;) {
        UINT limit = reader ? reader->capacity : sizeof(chunk);
        const UINT count = data || remaining < limit ? static_cast<UINT>(remaining) : limit;
        char *dst = data ? *data : reader ? reader->chunk : chunk;
        if (!count || !dst || !readAll(slot.file, dst, count)) {
            slot.state = SlotState::IoError;
            return;
        }
        slot.hash = checksum(slot.hash, dst, count);
        if (reader && reader->consume) reader->consume(reader->user, dst, count);
        if (matches) matches = memcmp(compare + (payload - remaining), dst, count) == 0;
        remaining -= count;
    }
    slot.state = (slot.hash ^ UINT32_MAX) == slot.expected ? SlotState::Complete : SlotState::Invalid;
    slot.matches = slot.state == SlotState::Complete && matches;
}

bool preferAlternate(const Slot &primary, const Slot &alternate) {
    if (alternate.state != SlotState::Candidate) return false;
    if (primary.state != SlotState::Candidate) return true;
    const uint32_t distance = alternate.generation - primary.generation;
    return distance != 0 && distance < 0x80000000U;
}

struct Snapshots {
    Slot primary;
    Slot alternate;

    Slot &latest(const char *compare = nullptr, size_t size = 0, char **data = nullptr,
                 const CalcStorageReader *reader = nullptr) {
        // Header generations only determine validation order. A failed CRC
        // must never disqualify the other slot, even across generation wrap.
        const bool alt = preferAlternate(primary, alternate);
        Slot &first = alt ? alternate : primary;
        Slot &second = alt ? primary : alternate;
        verify(first, compare, size, data, reader);
        if (first.state == SlotState::Complete) return first;
        verify(second, compare, size, data, reader);
        return second.state == SlotState::Complete ? second : primary;
    }

    bool ioError() const {
        return primary.state == SlotState::IoError || alternate.state == SlotState::IoError;
    }
};

CalcLoadStatus loadSnapshot(FIL *file, const CalcStoragePaths &paths, size_t max_payload,
                            char **data, size_t *size, const CalcStorageReader *reader = nullptr,
                            CalcStorageId *id = nullptr) {
    using Result = CalcLoadStatus;
    FIL other{};
    Snapshots slots{inspect(file, paths.primary, max_payload, paths.allowLegacy()),
                    inspect(&other, paths.alternate, max_payload, false)};
    const bool missing = slots.primary.state == SlotState::Missing &&
                         slots.alternate.state == SlotState::Missing;
    Slot &selected = slots.latest(nullptr, 0, data, reader);
    Slot &unused = &selected == &slots.primary ? slots.alternate : slots.primary;
    // CRC failure permits the last verified generation. An I/O failure is
    // ambiguous: the inaccessible file could be newer than the fallback.
    if (!unused.close() || slots.ioError()) {
        selected.close();
        return Result::Failed;
    }
    if (selected.state != SlotState::Complete && selected.state != SlotState::Legacy) {
        if (!selected.close() || slots.ioError()) return Result::Failed;
        if (!paths.allowLegacy()) return missing ? Result::Missing : Result::Failed;
        selected = inspect(file, paths.legacy_temp, max_payload, true);
        if (selected.state != SlotState::Legacy) {
            if (!selected.close()) return Result::Failed;
            return missing && selected.state == SlotState::Missing ? Result::Missing : Result::Failed;
        }
    }

    const bool legacy = selected.state == SlotState::Legacy;
    const FSIZE_t payload = f_size(selected.file) - (legacy ? 0 : HEADER_SIZE);
    bool ok = true;
    if (legacy) {
        ok = f_lseek(selected.file, 0) == FR_OK;
        if (data) {
            ok = ok && allocatePayload(data, payload) &&
                 (!payload || readAll(selected.file, *data, payload));
        } else {
            reader->consume(reader->user, nullptr, 0);
            for (FSIZE_t left = payload; ok && left;) {
                UINT n = left < reader->capacity ? static_cast<UINT>(left) : reader->capacity;
                ok = readAll(selected.file, reader->chunk, n);
                if (ok) reader->consume(reader->user, reader->chunk, n);
                left -= n;
            }
        }
    }
    if (!selected.close() || !ok) return Result::Failed;
    if (size) *size = payload;
    if (id&&!legacy) *id={selected.generation,selected.expected,true,&selected==&slots.alternate};
    return Result::Loaded;
}

} // namespace

CalcLoadStatus calcStorageStream(FIL *file, const CalcStoragePaths &paths,
                                size_t limit, const CalcStorageReader &reader) {
    if (!reader.chunk || !reader.capacity || !reader.consume) return CalcLoadStatus::Failed;
    return loadSnapshot(file, paths, limit, nullptr, nullptr, &reader);
}

CalcLoadStatus calcStorageStreamId(FIL *file,const CalcStoragePaths &paths,size_t limit,
                                   const CalcStorageReader &reader,CalcStorageId &id) {
    id={};
    if(!reader.chunk||!reader.capacity||!reader.consume)return CalcLoadStatus::Failed;
    return loadSnapshot(file,paths,limit,nullptr,nullptr,&reader,&id);
}
static CalcLoadStatus loadPayload(FIL *file,const CalcStoragePaths &paths,char *&data,
                                  size_t capacity,size_t &size,CalcStorageId *id) {
    size=0;data=nullptr;
    if(id)*id={};
    const auto status=loadSnapshot(file,paths,capacity,&data,&size,nullptr,id);
    if(status!=CalcLoadStatus::Loaded){free(data);data=nullptr;}
    return status;
}
CalcLoadStatus calcStorageLoad(FIL *file,const CalcStoragePaths &paths,char *&data,
                               size_t capacity,size_t &size) {
    return loadPayload(file,paths,data,capacity,size,nullptr);
}
CalcLoadStatus calcStorageLoadId(FIL *file,const CalcStoragePaths &paths,char *&data,
                                 size_t capacity,size_t &size,CalcStorageId &id) {
    return loadPayload(file,paths,data,capacity,size,&id);
}
CalcLoadStatus calcStorageLoadOne(FIL *file,const char *path,char *&data,
                                   size_t capacity,size_t &size,CalcStorageId &id) {
    data=nullptr;size=0;id={};
    auto slot=inspect(file,path,capacity,false);
    verify(slot,nullptr,0,&data,nullptr);
    const auto state=slot.state;
    const auto n=state==SlotState::Complete?f_size(file)-HEADER_SIZE:0;
    const bool closed=slot.close();
    if(closed&&state==SlotState::Complete){
        size=n;id={slot.generation,slot.expected,true};return CalcLoadStatus::Loaded;
    }
    free(data);data=nullptr;
    return closed&&state==SlotState::Missing?CalcLoadStatus::Missing:CalcLoadStatus::Failed;
}
bool calcStorageWriteOwned(FIL *file,const char *path,const CalcStorageId &before,
                           uint32_t generation,const char *data,size_t size,
                           bool (*owns)(const char *,size_t)) {
    if(!owns||!data||!size||!owns(data,size))return false;
    if(before.checksummed){
        if(f_open(file,path,FA_READ|FA_WRITE)!=FR_OK)return false;
        auto slot=readHeader(file,size,false);slot.file=file;
        char *old=nullptr;
        verify(slot,nullptr,0,&old,nullptr);
        const bool safe=slot.state==SlotState::Complete&&f_size(file)==HEADER_SIZE+size&&
            slot.generation==before.generation&&slot.expected==before.crc&&owns(old,size);
        free(old);
        if(!safe||f_lseek(file,0)!=FR_OK){slot.close();return false;}
    }else if(f_open(file,path,FA_CREATE_NEW|FA_WRITE)!=FR_OK)return false;
    // This writer never changes the length of an existing complete slot.
    // The other already verified generation is not opened for writing.
    char header[HEADER_SIZE];
    memcpy(header,MAGIC,GENERATION_OFFSET);
    writeHex(header+GENERATION_OFFSET,generation);header[CHECKSUM_OFFSET-1]=' ';
    writeHex(header+CHECKSUM_OFFSET,checksum(checksum(UINT32_MAX,header,CHECKSUM_OFFSET),data,size)^UINT32_MAX);
    header[HEADER_SIZE-1]='\n';
    const bool written=writeAll(file,header,sizeof(header))&&writeAll(file,data,static_cast<UINT>(size));
    if(written)(void)f_sync(file);
    return f_close(file)==FR_OK&&written;
}
uint32_t calcStorageCrc32(const char *data,size_t size){
    return checksum(UINT32_MAX,data,size)^UINT32_MAX;
}

namespace {
bool writeSnapshot(FIL *file, const CalcStoragePaths &paths, const Slot &selected,
                   bool primary, const char *data, size_t size,
                   CalcStoragePrepare prepare=nullptr,void *context=nullptr) {
    const bool keep_primary = primary &&
        (selected.state == SlotState::Complete || selected.state == SlotState::Legacy);
    const char *path = keep_primary ? paths.alternate : paths.primary;
    const uint32_t generation = selected.state == SlotState::Complete ? selected.generation + 1 : 1;

    char header[HEADER_SIZE];
    memcpy(header, MAGIC, GENERATION_OFFSET);
    writeHex(header + GENERATION_OFFSET, generation);
    header[CHECKSUM_OFFSET - 1] = ' ';
    uint32_t hash = checksum(UINT32_MAX, header, CHECKSUM_OFFSET);
    hash = checksum(hash, data, size) ^ UINT32_MAX;
    writeHex(header + CHECKSUM_OFFSET, hash);
    header[HEADER_SIZE - 1] = '\n';

    if (prepare && !prepare(context,file,{generation,hash,true,keep_primary})) return false;
    if (f_open(file, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
    const bool written = writeAll(file, header, sizeof(header)) &&
                         (size == 0 || writeAll(file, data, static_cast<UINT>(size)));
    // FatFs f_close synchronizes the file before reporting success.
    // Keep the explicit attempt, but if it fails and close succeeds on
    // retry, the completed snapshot must also commit in the UI/engine.
    if (written) (void)f_sync(file);
    return f_close(file) == FR_OK && written;
}
} // namespace

static bool saveSnapshot(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload, char *scratch, UINT capacity,bool force,bool readback = false,
                     CalcStoragePrepare prepare=nullptr,void *context=nullptr) {
    if (size > max_payload || (size && !data)) return false;
    FIL other{};
    Snapshots slots{inspect(file, paths.primary, max_payload, paths.allowLegacy()),
                    inspect(&other, paths.alternate, max_payload, false)};
    const CalcStorageReader verifier{scratch, capacity, nullptr, nullptr};
    const Slot &selected = slots.latest(data, size, nullptr, scratch && capacity ? &verifier : nullptr);
    const bool primary_closed = slots.primary.close();
    if (!slots.alternate.close() || !primary_closed || slots.ioError()) return false;
    if (selected.matches&&!force) return true;

    const bool primary = &selected == &slots.primary;
    if (!writeSnapshot(file, paths, selected, primary, data, size,prepare,context)) return false;
    if (!readback) return true;
    const bool complete = selected.state == SlotState::Complete;
    const bool keep = primary && (complete || selected.state == SlotState::Legacy);
    Slot check = inspect(file, keep ? paths.alternate : paths.primary, max_payload, false);
    verify(check, data, size, nullptr, &verifier);
    return check.close() && check.matches &&
           check.generation == (complete ? selected.generation + 1U : 1U);
}

bool calcStorageSaveVerified(FIL *file, const CalcStoragePaths &paths, const char *data,
                             size_t size, size_t limit, char *scratch, UINT capacity) {
    return data && scratch && capacity &&
           saveSnapshot(file, paths, data, size, limit, scratch, capacity, false, true);
}

bool calcStorageSave(FIL *file,const CalcStoragePaths &paths,const char *data,
                     size_t size,size_t max_payload,char *scratch,UINT capacity){
    return saveSnapshot(file,paths,data,size,max_payload,scratch,capacity,false);
}
bool calcStorageSaveNext(FIL *file,const CalcStoragePaths &paths,const char *data,
                         size_t size,size_t max_payload){
    return saveSnapshot(file,paths,data,size,max_payload,nullptr,0,true);
}

bool calcStorageSavePrepared(FIL *file,const CalcStoragePaths &paths,const char *data,
                             size_t size,size_t max_payload,bool force,
                             CalcStoragePrepare prepare,void *context) {
    return prepare && saveSnapshot(file,paths,data,size,max_payload,nullptr,0,force,false,prepare,context);
}

CalcRewriteStatus calcStorageRewrite(FIL *file, const CalcStoragePaths &paths,
                                     size_t limit, const CalcStorageReader &reader,
                                     const char *data,
                                     bool (*prepare)(void *, size_t &, bool &)) {
    using Status = CalcRewriteStatus;
    if (!data || !prepare || !reader.chunk || !reader.capacity || !reader.consume) return Status::Failed;
    FIL other{};
    Snapshots slots{inspect(file, paths.primary, limit, paths.allowLegacy()),
                    inspect(&other, paths.alternate, limit, false)};
    const Slot &selected = slots.latest(nullptr, 0, nullptr, &reader);
    const bool primary_closed = slots.primary.close();
    if (!slots.alternate.close() || !primary_closed || slots.ioError()) return Status::Failed;
    if (selected.state != SlotState::Complete) return Status::LegacyOrMissing;
    size_t size = 0;
    bool same = false;
    if (!prepare(reader.user, size, same) || size > limit) return Status::Failed;
    return same || writeSnapshot(file, paths, selected, &selected == &slots.primary, data, size)
        ? Status::Saved : Status::Failed;
}


CalcCheckedSave calcStorageSaveChecked(FIL *file,const CalcStoragePaths &paths,
                                     const char *data,size_t size,size_t limit,
                                     const CalcStorageReader &reader,bool force,
                                     CalcStorageValidate validate,CalcStoragePrepare prepare,
                                     void *context,CalcStorageId &id) {
    using Result=CalcCheckedSave;
    id={};
    if(paths.allowLegacy()||!validate||size>limit||(size&&!data)||
       !reader.chunk||!reader.capacity||!reader.consume)return Result::Protected;
    // Save the original bounce span: domain consumers may change the
    // reader's destination while gathering the verified stream.
    const CalcStorageReader compare{reader.chunk,reader.capacity,nullptr,nullptr};
    FIL other{};
    Snapshots slots{inspect(file,paths.primary,limit,false),
                    inspect(&other,paths.alternate,limit,false)};
    const bool missing=slots.primary.state==SlotState::Missing&&slots.alternate.state==SlotState::Missing;
    const Slot &selected=slots.latest(data,size,nullptr,&reader);
    const bool primary=&selected==&slots.primary;
    const bool complete=selected.state==SlotState::Complete;
    const bool same=selected.matches,closed=slots.primary.close();
    if(!slots.alternate.close()||!closed||slots.ioError()||(!complete&&!missing))
        return Result::Protected;
    const CalcStorageId before=complete?
        CalcStorageId{selected.generation,selected.expected,true,!primary}:CalcStorageId{};
    if(!validate(context,file,before,same,force))return Result::Protected;
    if(same&&!force){id=before;return Result::Confirmed;}

    if(!writeSnapshot(file,paths,selected,primary,data,size,prepare,context))
        return Result::Unconfirmed;
    // Preserve post-write selection of the newest complete generation
    // including errors in the other slot, rather than treating a successful
    // f_write or a matching inactive file as proof of commit.
    Snapshots verifySlots{inspect(file,paths.primary,limit,false),
                          inspect(&other,paths.alternate,limit,false)};
    const Slot &verified=verifySlots.latest(data,size,nullptr,&compare);
    const bool alternate=&verified==&verifySlots.alternate;
    const bool checked=verifySlots.primary.close();
    if(!verifySlots.alternate.close()||!checked||verifySlots.ioError()||
       !verified.matches||verified.state!=SlotState::Complete||
       verified.generation!=(complete?before.generation+1U:1U)||
       alternate!=(primary&&complete))return Result::Unconfirmed;
    id={verified.generation,verified.expected,true,alternate};
    return Result::Confirmed;
}
