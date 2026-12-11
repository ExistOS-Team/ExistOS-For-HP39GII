#include "CalcStorage.h"

#include <stdint.h>
#include <string.h>

namespace {

constexpr char MAGIC[] = "#Calc1 ";
constexpr size_t GENERATION_OFFSET = sizeof(MAGIC) - 1;
constexpr size_t CHECKSUM_OFFSET = GENERATION_OFFSET + 9;
constexpr size_t HEADER_SIZE = CHECKSUM_OFFSET + 9;

enum class SlotState { Missing, Invalid, IoError, Legacy, Complete };

struct Slot {
    SlotState state;
    uint32_t generation = 0;
    bool matches = false;
};

uint32_t checksum(uint32_t hash, const char *data, size_t size) {
    for (size_t i = 0; i < size; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        for (int bit = 0; bit < 8; ++bit) {
            hash = (hash >> 1) ^ ((hash & 1U) ? 0xedb88320U : 0U);
        }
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

Slot inspectOpen(FIL *file, size_t max_payload, bool allow_legacy,
                 const char *compare, size_t compare_size) {
    const FSIZE_t size = f_size(file);
    if (size > max_payload + HEADER_SIZE) return {SlotState::Invalid};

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

    uint32_t hash = checksum(UINT32_MAX, header, CHECKSUM_OFFSET);
    char chunk[128];
    const FSIZE_t payload = size - HEADER_SIZE;
    bool matches = compare != nullptr && payload == compare_size;
    for (FSIZE_t remaining = payload; remaining > 0;) {
        const UINT count = remaining < sizeof(chunk) ? static_cast<UINT>(remaining) : sizeof(chunk);
        if (!readAll(file, chunk, count)) return {SlotState::IoError};
        hash = checksum(hash, chunk, count);
        if (matches) matches = memcmp(compare + (payload - remaining), chunk, count) == 0;
        remaining -= count;
    }
    return (hash ^ UINT32_MAX) == expected ? Slot{SlotState::Complete, generation, matches}
                                           : Slot{SlotState::Invalid};
}

Slot inspect(FIL *file, const char *path, size_t max_payload, bool allow_legacy,
             const char *compare = nullptr, size_t compare_size = 0) {
    const FRESULT res = f_open(file, path, FA_READ);
    if (res == FR_NO_FILE) return {SlotState::Missing};
    if (res != FR_OK) return {SlotState::IoError};
    const Slot result = inspectOpen(file, max_payload, allow_legacy, compare, compare_size);
    return f_close(file) == FR_OK ? result : Slot{SlotState::IoError};
}

bool useAlternate(const Slot &primary, const Slot &alternate) {
    if (alternate.state != SlotState::Complete) return false;
    if (primary.state != SlotState::Complete) return true;
    const uint32_t distance = alternate.generation - primary.generation;
    return distance != 0 && distance < 0x80000000U;
}

} // namespace

bool calcStorageOpen(FIL *file, const CalcStoragePaths &paths, size_t max_payload) {
    const Slot primary = inspect(file, paths.primary, max_payload, true);
    const Slot alternate = inspect(file, paths.alternate, max_payload, false);
    const char *path = paths.primary;
    FSIZE_t offset = 0;
    if (useAlternate(primary, alternate)) {
        path = paths.alternate;
        offset = HEADER_SIZE;
    } else if (primary.state == SlotState::Complete) {
        offset = HEADER_SIZE;
    } else if (primary.state != SlotState::Legacy) {
        if (primary.state == SlotState::IoError || alternate.state == SlotState::IoError ||
            inspect(file, paths.legacy_temp, max_payload, true).state != SlotState::Legacy) {
            return false;
        }
        path = paths.legacy_temp;
    }

    if (f_open(file, path, FA_READ) != FR_OK) return false;
    if (offset == 0 || f_lseek(file, offset) == FR_OK) return true;
    (void)f_close(file);
    return false;
}

bool calcStorageSave(FIL *file, const CalcStoragePaths &paths, const char *data,
                     size_t size, size_t max_payload) {
    if (size > max_payload) return false;
    const Slot primary = inspect(file, paths.primary, max_payload, true, data, size);
    const Slot alternate = inspect(file, paths.alternate, max_payload, false, data, size);
    if (primary.state == SlotState::IoError || alternate.state == SlotState::IoError) return false;

    const bool latest_alternate = useAlternate(primary, alternate);
    if ((latest_alternate ? alternate : primary).matches) return true;

    const char *path = paths.primary;
    uint32_t generation = 1;
    if (latest_alternate) {
        generation = alternate.generation + 1;
    } else if (primary.state == SlotState::Complete || primary.state == SlotState::Legacy) {
        path = paths.alternate;
        generation = primary.generation + 1;
    }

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
