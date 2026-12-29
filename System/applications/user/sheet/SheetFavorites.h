#pragma once
#include "SheetCodec.h"
#include "../calc/CalcStorage.h"
#include "SystemFs.h"
#include <stdlib.h>
#include <strings.h>

namespace sheet {
constexpr uint8_t FavDomain = 6, MissingPackOrigin = 255;
constexpr unsigned FavoriteBuiltIns = 5, FavoriteFiles = 8;

// Device-local preferences, independent of the worksheet and export documents.
// DHF1: 4-byte magic, 1-byte built-in mask, eight NUL-terminated paths.
struct Favorites {
    uint8_t builtin;
    char paths[FavoriteFiles][64];
    bool blocked;

    int find(const char *path) const {
        if (path && *path)
            for (unsigned i = 0; i < FavoriteFiles; i++)
                if (*paths[i] && !strcasecmp(paths[i], path))
                    return int(i);
        return -1;
    }
    bool contains(int builtinIndex, const char *path) const {
        return path ? find(path) >= 0 : builtinIndex >= 0 &&
               builtinIndex < int(FavoriteBuiltIns) && (builtin & (1U << builtinIndex));
    }
};
namespace favorite_store {
constexpr size_t bytes = 5 + FavoriteFiles * 64;
constexpr const char *names[] = {"/sheetfav1.dat", "/sheetfav2.dat"};
struct Scan {
    CalcStorageId id[2]{};
    unsigned selected = 2;
    bool writable = false;
};
static bool pathOK(const char *path) {
    if (!path || !safePath(path) || strlen(path) >= 64)
        return false;
    unsigned prefix = !strncmp(path, "/packs/", 7) ? 7 : !strncmp(path, "/sheets/", 8) ? 8 : 0;
    return prefix && !strchr(path + prefix, '/') &&
           strlen(path + prefix) > 7 && !strcasecmp(path + strlen(path) - 7, ".dnb.md");
}
static bool owns(const char *p, size_t n) {
    if (!p || n != bytes || memcmp(p, "DHF1", 4) || (uint8_t(p[4]) & 0x80))
        return false;
    for (unsigned i = 0; i < FavoriteFiles; i++) {
        const char *s = p + 5 + i * 64;
        if (!memchr(s, 0, 64) || (*s && !pathOK(s)))
            return false;
        if (*s)
            for (unsigned j = 0; j < i; j++)
                if (!strcasecmp(s, p + 5 + j * 64))
                    return false;
    }
    return true;
}
static __attribute__((noinline)) CalcLoadStatus read(Favorites &out, Scan &scan, FIL &f) {
    scan = {};
    if (!SystemFSIsMounted())
        return CalcLoadStatus::Failed;
    scan.writable = true;
    bool missing = true;
    for (unsigned i = 0; i < 2; i++) {
        char *payload = nullptr;
        size_t n = 0;
        auto st = calcStorageLoadOne(&f, names[i], payload, bytes, n, scan.id[i]);
        if (st == CalcLoadStatus::Loaded) {
            if (scan.id[i].checksummed && owns(payload, n)) {
                uint32_t distance = scan.selected == 2 ? 1 :
                                    scan.id[i].generation - scan.id[scan.selected].generation;
                if (scan.selected == 2 || (distance && distance < 0x80000000U)) {
                    out.builtin = uint8_t(payload[4]);
                    memcpy(out.paths, payload + 5, sizeof out.paths);
                    scan.selected = i;
                }
            } else
                st = CalcLoadStatus::Failed;
        }
        free(payload);
        if (st != CalcLoadStatus::Missing)
            missing = false;
        if (st == CalcLoadStatus::Failed)
            scan.writable = false;
    }
    return scan.selected != 2 ? CalcLoadStatus::Loaded :
           missing ? CalcLoadStatus::Missing : CalcLoadStatus::Failed;
}
static __attribute__((noinline)) void load(Favorites &out, const Book &legacy) {
    FIL *f = static_cast<FIL *>(calloc(1, sizeof(FIL)));
    if (!f) {
        out.blocked = true;
        return;
    }
    Scan scan;
    auto st = read(out, scan, *f);
    free(f);
    out.blocked = st == CalcLoadStatus::Failed || !scan.writable;
    // Legacy preference is inherited only if no archive has ever been saved.
    // A persisted empty archive represents deliberate removal, not a default.
    if (st == CalcLoadStatus::Missing) {
        if (legacy.favorite && legacy.favorite <= FavoriteBuiltIns)
            out.builtin = uint8_t(1U << (legacy.favorite - 1));
        else if (legacy.favorite == 255 && pathOK(legacy.favoritePath))
            copy(out.paths[0], legacy.favoritePath);
    }
}
static __attribute__((noinline)) Result toggle(Favorites &out, int builtinIndex, const char *path) {
    if (out.blocked || (path ? !pathOK(path) :
                       (builtinIndex < 0 || builtinIndex >= int(FavoriteBuiltIns))))
        return Invalid;
    struct Work {
        Favorites prior;
        char payload[bytes];
        FIL file;
    };
    auto *w = static_cast<Work *>(calloc(1, sizeof(Work)));
    if (!w)
        return NoMemory;
    Scan scan;
    auto st = read(w->prior, scan, w->file);
    if (st == CalcLoadStatus::Failed || !scan.writable ||
        (st == CalcLoadStatus::Loaded &&
         (w->prior.builtin != out.builtin || memcmp(w->prior.paths, out.paths, sizeof out.paths)))) {
        out.blocked = true;
        free(w);
        return IO;
    }
    memcpy(w->payload, "DHF1", 4);
    w->payload[4] = char(out.builtin);
    memcpy(w->payload + 5, out.paths, sizeof out.paths);
    if (path) {
        int slot = out.find(path);
        if (slot < 0) {
            for (unsigned i = 0; i < FavoriteFiles; i++)
                if (!*out.paths[i]) {
                    slot = int(i);
                    break;
                }
            if (slot < 0) {
                free(w);
                return Exists; // full; never evict another preference.
            }
            memcpy(w->payload + 5 + slot * 64, path, strlen(path) + 1);
        } else
            memset(w->payload + 5 + slot * 64, 0, 64);
    } else
        w->payload[4] ^= char(1U << builtinIndex);
    const unsigned target = scan.selected == 0 ? 1 : 0;
    const uint32_t gen = scan.selected == 2 ? 1 : scan.id[scan.selected].generation + 1;
    bool ok = calcStorageWriteOwned(&w->file, names[target], scan.id[target], gen,
                                    w->payload, bytes, owns);
    if (ok && read(w->prior, scan, w->file) == CalcLoadStatus::Loaded &&
        scan.writable && w->prior.builtin == uint8_t(w->payload[4]) &&
        !memcmp(w->prior.paths, w->payload + 5, sizeof out.paths)) {
        out = w->prior;
        free(w);
        return Success;
    }
    out.blocked = true;
    free(w);
    return IO;
}
} // namespace favorite_store
} // namespace sheet
