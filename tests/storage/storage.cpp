#include "CalcStorage.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>

using std::string;
static const CalcStoragePaths paths{"p", "a", "t"};
static std::map<char, string> disk;
static int handles;
static size_t reads, bytes, opens, creates;
static int failAt, calls;
static size_t writeBudget = SIZE_MAX;
static bool shortRead, syncFailed;

static void reset(int failure = 0) {
    assert(!handles);
    reads = bytes = opens = creates = calls = 0;
    failAt = failure;
    writeBudget = SIZE_MAX;
    shortRead = syncFailed = false;
}

static bool fail() { return ++calls == failAt; }

FRESULT f_open(FIL *file, const TCHAR *name, BYTE mode) {
    ++opens;
    if (fail()) return FR_DISK_ERR;
    if (mode == FA_READ) {
        if (!disk.count(*name)) return FR_NO_FILE;
    } else {
        assert(mode == (FA_CREATE_ALWAYS | FA_WRITE));
        assert(!handles);
        ++creates;
        disk[*name].clear();
    }
    ++handles;
    *file = {};
    file->flag = mode;
    file->clust = *name;
    file->obj.objsize = disk[*name].size();
    return FR_OK;
}

FRESULT f_read(FIL *file, void *buf, UINT count, UINT *read) {
    assert(file->flag == FA_READ);
    const string &data = disk.at(file->clust);
    *read = std::min<size_t>(count, data.size() - file->fptr);
    if (fail()) {
        if (!shortRead) return FR_DISK_ERR;
        --*read;
    }
    memcpy(buf, data.data() + file->fptr, *read);
    file->fptr += *read;
    ++reads;
    bytes += *read;
    return FR_OK;
}

FRESULT f_lseek(FIL *file, FSIZE_t offset) {
    if (fail()) return FR_DISK_ERR;
    assert(offset <= f_size(file));
    file->fptr = offset;
    return FR_OK;
}

FRESULT f_write(FIL *file, const void *buf, UINT count, UINT *written) {
    assert(file->flag & FA_WRITE);
    if (fail()) return FR_DISK_ERR;
    *written = std::min<size_t>(count, writeBudget);
    writeBudget -= *written;
    disk.at(file->clust).append(static_cast<const char *>(buf), *written);
    return FR_OK;
}

FRESULT f_sync(FIL *) {
    if (!fail()) return FR_OK;
    // The generic one-call fault matrix below tests errors which stay
    // unresolved. A sync fault also fails the implicit close retry.
    syncFailed = true;
    return FR_DISK_ERR;
}

FRESULT f_close(FIL *file) {
    assert(file->flag && handles);
    file->flag = 0;
    --handles;
    const bool error = fail() || syncFailed;
    syncFailed = false;
    return error ? FR_DISK_ERR : FR_OK;
}

// Independent bitwise CRC reference for the existing on-disk format.
static string snapshot(unsigned generation, const string &data) {
    char header[26];
    snprintf(header, sizeof header, "#Calc1 %08x ", generation);
    uint32_t crc = UINT32_MAX;
    for (unsigned char c : string(header) + data) {
        crc ^= c;
        for (int n = 0; n < 8; ++n) crc = (crc >> 1) ^ (crc & 1 ? 0xedb88320U : 0);
    }
    snprintf(header + 16, 10, "%08x\n", ~crc);
    return header + data;
}

static bool save(const string &data) {
    FIL f{};
    return calcStorageSave(&f, paths, data.data(), data.size(), 4096);
}

static CalcLoadStatus stream(string &data) {
    FIL f{};
    char buffer[1024];
    auto consume = [](void *user, const char *p, size_t size) {
        auto &text = *static_cast<string *>(user);
        if (p) text.append(p, size);
        else text.clear();
    };
    CalcStorageReader reader{buffer, sizeof(buffer), &data, consume};
    auto status = calcStorageStream(&f, paths, 4096, reader);
    assert(!handles);
    return status;
}

static void expect(const string &data) {
    string text;
    assert(stream(text) == CalcLoadStatus::Loaded && text == data);
}

static void expectBuffered(const string &data) {
    FIL f{};
    char *buffer = nullptr;
    size_t size = 999;
    assert(calcStorageLoad(&f, paths, buffer, 4096, size) == CalcLoadStatus::Loaded);
    assert(size == data.size() && !memcmp(data.data(), buffer, size) && !buffer[size] && !handles);
    free(buffer);
}

static void expectUnavailable(CalcLoadStatus expected = CalcLoadStatus::Failed) {
    FIL f{};
    char *buffer = nullptr;
    size_t size = 999;
    assert(calcStorageLoad(&f, paths, buffer, 4096, size) == expected);
    assert(!buffer && !size && !handles);
}

static bool batchSave(const string &payload) {
    FIL file{};
    unsigned char scratch[1026]{};
    scratch[0]=scratch[1025]=0x5a;
    bool ok=calcStorageSave(&file,paths,payload.data(),payload.size(),4096,
                            (char *)scratch+1,1024);
    assert(!handles && scratch[0]==0x5a && scratch[1025]==0x5a);
    return ok;
}

static void batches() {
    // Exercise every CRC byte, tails on either side of a block boundary,
    // and the exact 1024-byte comparison path used at Calc teardown.
    string data(4096,0);
    for (size_t i=0;i<data.size();++i) data[i]=(char)(i*73U+47U);
    for (int n:{0,1,2,3,4,127,128,129,1023,1024,1025,2047,2048,2049,4095,4096}) {
        const string part=data.substr(0,n);
        reset();
        disk.clear();
        assert(batchSave(part) && disk.at('p')==snapshot(1,part));
        reset();
        assert(batchSave(part) && !creates && reads==1+(n+1023U)/1024U);
    }
    string changed=data;
    changed.back()^=1;
    for (bool reverse:{false,true}) {
        const char active=reverse?'a':'p', dest=reverse?'p':'a';
        const std::map<char,string> before{{active,snapshot(UINT32_MAX,data)},
                                          {dest,snapshot(UINT32_MAX-1,changed)}};
        disk=before;
        reset();
        assert(batchSave(changed) && reads==6 && creates==1 && disk.at(dest)==snapshot(0,changed));
        const int n=calls;
        expect(changed);
        for (int i=1;i<=n;++i) {
            disk=before;
            reset(i);
            assert(!batchSave(changed) && disk.at(active)==before.at(active));
            if (!creates) assert(disk==before);
        }
        for (int i:{2,4,5,6,7,8}) {
            disk=before;
            reset(i);
            shortRead=true;
            assert(!batchSave(changed) && !creates && disk==before);
        }
        for (size_t cut:{0,1,24,25,26,1048,1049,2073,4120}) {
            disk=before;
            reset();
            writeBudget=cut;
            assert(!batchSave(changed) && disk.at(active)==before.at(active));
            expect(data);
        }
    }
    reset();
    disk.clear();
    puts("PASS batched storage: byte CRC, slot wrap, short reads, tears and I/O failures");
}

// Independent bitwise oracle at every alignment and at boundary lengths.
// No over-read may be necessary to hash an incomplete final word.
static void crc_alignments() {
    for(unsigned off=0;off<8;++off) {
        for(size_t n=0;n<=16384;++n) {
            if(n>64 && n!=127 && n!=128 && n!=129 &&
               n!=1023 && n!=1024 && n!=1025 &&
               n!=2047 && n!=2048 && n!=2049 &&
               n!=9088 && n!=16383 && n!=16384)continue;
            char *raw=static_cast<char *>(malloc(off+(n?n:1)));
            assert(raw);
            char *p=raw+off;
            uint32_t state=0x15937ad3U+n+off,crc=UINT32_MAX;
            for(size_t i=0;i<n;++i) {
                state=state*1664525U+1013904223U;
                p[i]=char(state>>24);
                crc^=static_cast<unsigned char>(p[i]);
                for(unsigned b=0;b<8;++b)crc=(crc>>1)^((crc&1)?0xedb88320U:0U);
            }
            assert(calcStorageCrc32(p,n)==~crc);
            free(raw);
        }
    }
}

int main() {
    crc_alignments();
    batches();
    string provisional;
    assert(stream(provisional) == CalcLoadStatus::Missing);
    expectUnavailable(CalcLoadStatus::Missing);
    for (int i=1; i<=3; ++i) {
        reset(i);
        expectUnavailable(); // one inaccessible path is not a new installation
    }
    reset();
    disk['t'] = "legacy temporary";
    expect(disk.at('t'));
    expectBuffered(disk.at('t'));
    disk['p'] = "legacy primary";
    expect(disk.at('p'));
    assert(save("") && disk.at('a') == snapshot(1, "") && disk.at('p') == "legacy primary");
    expect("");
    expectBuffered("");
    assert(!save(string(4097, 'x')));

    const string old(4096, 'x'), current(4096, '\xff');
    for (bool alt : {false, true}) {
        const char active = alt ? 'a' : 'p', inactive = alt ? 'p' : 'a';
        disk = {{active, snapshot(0, current)}, {inactive, snapshot(UINT32_MAX, old)}};
        reset();
        expect(current);
        printf("stream %c: %zu opens, %zu reads, %zu bytes\n", active, opens, reads, bytes);
        assert(opens == 2 && bytes == 4146 && reads == 6);
        reset();
        expectBuffered(current);
        assert(opens == 2 && reads == 3 && bytes == 4146);
        reset(5);
        shortRead = true;
        expectUnavailable();  // metadata is inconclusive: no writable fallback
        reset();
        expectBuffered(current);
        const int loadCalls = calls;
        for (int i=1; i<=loadCalls; ++i) {
            reset(i);
            expectUnavailable();
        }
        reset();
        assert(save(current) && !creates && bytes == 4146);
        reset();
        assert(save(old) && creates == 1 && bytes == 4146);
        assert(disk.at(inactive) == snapshot(1, old));
        printf("save %c: %zu opens, %zu reads, %zu bytes\n", inactive, opens, reads, bytes);
        disk.at(inactive).back() ^= 1;
        reset();
        expect(current);
        assert(bytes == 8242);
        reset();
        expectBuffered(current);
        assert(reads == 4 && bytes == 8242);
        assert(save(old) && disk.at(inactive) == snapshot(1, old));
    }

    for (unsigned generation : {7U, 0x80000007U}) {
        disk = {{'p', snapshot(7, old)}, {'a', snapshot(generation, current)}};
        expect(old);
    }

    disk = {{'p', snapshot(1, old)}, {'a', snapshot(2, current)}};
    reset();
    expect(current);
    const int streamCalls = calls;
    for (int i = 1; i <= streamCalls; ++i) {
        reset(i);
        assert(stream(provisional) == CalcLoadStatus::Failed);
    }
    reset(6);
    shortRead = true;
    assert(stream(provisional) == CalcLoadStatus::Failed);
    reset();
    disk.at('a')[14] = '3'; // Syntactically valid generation, stale CRC.
    expect(old);
    disk.at('a')[14] = 'g';
    expect(old);
    disk.at('p') = "#Calc1 ";
    assert(stream(provisional) == CalcLoadStatus::Failed);
    disk.at('p') = snapshot(3, old + "x");
    assert(stream(provisional) == CalcLoadStatus::Failed);

    expectUnavailable();
    disk = {{'p', "#Calc1 "}};
    expectUnavailable();
    disk = {{'a', snapshot(2, "bad")}};
    disk['a'].back() ^= 1;
    expectUnavailable();

    const string next(300, 'z');
    for (bool corrupt : {false, true}) {
        disk = {{'p', snapshot(1, old)}, {'a', snapshot(2, current)}};
        if (corrupt) disk.at('a').back() ^= 1;
        const auto before = disk;
        const char active = corrupt ? 'p' : 'a';
        reset();
        assert(save(next));
        const int count = calls;
        for (int i = 1; i <= count; ++i) {
            reset(i);
            disk = before;
            assert(!save(next));
            assert(disk.at(active) == before.at(active));
            if (!creates) assert(disk == before);
        }
        for (int i : {2, 4, 5, 36}) {
            reset(i);
            shortRead = true;
            disk = before;
            assert(!save(next) && disk == before);
        }
        for (size_t cut = 0; cut < 25 + next.size(); ++cut) {
            reset();
            disk = before;
            writeBudget = cut;
            assert(!save(next));
            assert(disk.at(active) == before.at(active));
            expect(corrupt ? old : current);
        }
    }
    reset();
    puts("storage OK");
}
