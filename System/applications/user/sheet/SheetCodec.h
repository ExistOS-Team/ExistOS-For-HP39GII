#pragma once
#include "SheetExpr.h"
namespace sheet {
enum Result : uint8_t { Success, Absent, Invalid, IO, Exists, NoMemory, Cancelled };
enum ReportFmt : uint8_t { ReportMd = 0, ReportLatex = 1, ReportCsv = 2, ReportCsvEvaluated = 3 };
inline bool reportColumn(Kind kind) { return kind == Column || kind == Assert; }
unsigned reportMenuCount(const Book &b);
// Return false to stop before publishing. Status reports rows processed across
// the streaming write and independent byte comparison, not wall-clock time.
using ReportProgress = bool (*)(void *, unsigned done, unsigned total);
struct PackEntry {
    char path[64];
    char title[60];
    Domain domain;
    uint8_t origin; // 0=BuiltIn, 1=USB, 2=Py
};
struct Decoder {
    Book *book;
    uint32_t hash;
    uint16_t lineNo, length;
    uint8_t phase, sheetVer;
    // A single bounded decode scratch: 25 binary64 values or 20 named
    // scenario values may need more than the old 253-byte body limit.
    char line[1024];
    void start(Book &b);
    bool feed(const char *p, size_t n);
    bool finish(Program &p);
    bool parse();
};
using Emit = bool (*)(void *, const char *, size_t);
bool encode(const Book &b, Emit write, void *opaque, bool blank = false);
size_t binarySize(const Book &b);
bool encodeBinary(const Book &b, Emit write, void *opaque);
bool decodeBinary(const uint8_t *buf, size_t len, Book &b);
bool valid(const Book &b);
Result load(Book &b, Program &p);
Result save(Book &b);
Result readFile(const char *path, Book &b, Program &p, unsigned &line);
Result publish(const Book &b, const char *path, const char *temp, bool blank = false);
Result exportNew(const Book &b, char (&path)[64], bool blank = false);
// A normal, current Program::update() at the book cursor is required.
Result exportReport(const Book &b, Program &p, ReportFmt fmt, char (&path)[64],
                    ReportProgress progress = nullptr, void *opaque = nullptr);
struct PackScan {
    bool more, partial, stopped;
};
// Empty query retains the ordinary bounded library; a nonempty query scans
// both directories by ASCII filename (not document title), up to one extra match.
unsigned listPacks(PackEntry *out, unsigned maxCount, const char *query = nullptr,
                   PackScan *status = nullptr, bool (*stop)() = nullptr);
bool readPackEntry(PackEntry &out, const char *path);
Result deletePack(const char *path);
bool safePath(const char *);
bool conflict(const Book &local, const Book &incoming);
} // namespace sheet
