#include "CalcStorage.h"

#include <stdint.h>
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

uint32_t checksum(uint32_t hash, const char *data, size_t size) {
    // Reflected CRC-32 (0xedb88320), four bits per lookup.
    static constexpr uint32_t table[16] = {
        0x00000000U, 0x1db71064U, 0x3b6e20c8U, 0x26d930acU,
        0x76dc4190U, 0x6b6b51f4U, 0x4db26158U, 0x5005713cU,
        0xedb88320U, 0xf00f9344U, 0xd6d6a3e8U, 0xcb61b38cU,
        0x9b64c2b0U, 0x86d3d2d4U, 0xa00ae278U, 0xbdbdf21cU,
    };
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash = (hash >> 4) ^ table[hash & 15U];
        hash = (hash >> 4) ^ table[hash & 15U];
    }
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

void verify(Slot &slot, const char *compare, size_t compare_size) {
    if (slot.state != SlotState::Candidate) return;
    char chunk[128];
    const FSIZE_t payload = f_size(slot.file) - HEADER_SIZE;
    bool matches = compare != nullptr && payload == compare_size;
    for (FSIZE_t remaining = payload; remaining > 0;) {
        const UINT count = remaining < sizeof(chunk) ? static_cast<UINT>(remaining) : sizeof(chunk);
        if (!readAll(slot.file, chunk, count)) {
            slot.state = SlotState::IoError;
            return;
        }
        slot.hash = checksum(slot.hash, chunk, count);
        if (matches) matches = memcmp(compare + (payload - remaining), chunk, count) == 0;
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

    Slot &latest(const char *compare = nullptr, size_t size = 0) {
        // Header generations only determine validation order. A failed CRC
        // must never disqualify the other slot, even across generation wrap.
        const bool alt = preferAlternate(primary, alternate);
        Slot &first = alt ? alternate : primary;
        Slot &second = alt ? primary : alternate;
        verify(first, compare, size);
        if (first.state == SlotState::Complete) return first;
        verify(second, compare, size);
        return second.state == SlotState::Complete ? second : primary;
    }

    bool ioError() const {
        return primary.state == SlotState::IoError || alternate.state == SlotState::IoError;
    }
};

} // namespace

bool calcStorageOpen(FIL *file, const CalcStoragePaths &paths, size_t max_payload) {
    FIL other{};
    Snapshots slots{inspect(file, paths.primary, max_payload, true),
                    inspect(&other, paths.alternate, max_payload, false)};
    Slot &selected = slots.latest();
    Slot &unused = &selected == &slots.primary ? slots.alternate : slots.primary;
    const bool closed = unused.close();
    if (selected.state != SlotState::Complete && selected.state != SlotState::Legacy) {
        if (!selected.close() || !closed || slots.ioError()) return false;
        selected = inspect(file, paths.legacy_temp, max_payload, true);
        if (selected.state != SlotState::Legacy) {
            selected.close();
            return false;
        }
    }

    const FSIZE_t offset = selected.state == SlotState::Complete ? HEADER_SIZE : 0;
    if (f_lseek(selected.file, offset) != FR_OK) {
        selected.close();
        return false;
    }
    // Transfer the open FatFs handle to the caller (FF_FS_TINY, no private buffer).
    if (selected.file != file) *file = *selected.file;
    return true;
}

bool calcStorageSave(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload) {
    if (size > max_payload || (size && !data)) return false;
    FIL other{};
    Snapshots slots{inspect(file, paths.primary, max_payload, true),
                    inspect(&other, paths.alternate, max_payload, false)};
    const Slot &selected = slots.latest(data, size);
    const bool primary_closed = slots.primary.close();
    if (!slots.alternate.close() || !primary_closed || slots.ioError()) return false;
    if (selected.matches) return true;

    const bool keep_primary = &selected == &slots.primary &&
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

    if (f_open(file, path, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) return false;
    const bool synced = writeAll(file, header, sizeof(header)) &&
                        (size == 0 || writeAll(file, data, static_cast<UINT>(size))) &&
                        f_sync(file) == FR_OK;
    const FRESULT closed = f_close(file);
    return synced && closed == FR_OK;
}
