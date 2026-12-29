#include "SheetCodec.h"
#include "SheetHost.h"
#include "../calc/CalcStorage.h"
#include "../calc/CalcDecimal.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#ifdef __arm__
extern "C" void *SystemTryBorrowCasBuffer(size_t bytes);
extern "C" void SystemReleaseCasStack(void);
#endif
namespace sheet {
static constexpr CalcStoragePaths paths = {"/sheet1.dat", "/sheet2.dat", nullptr};
static constexpr size_t kMaxBinPayload = 40960;
struct IOBuffer {
    FIL f;
    char chunk[512];
    uint8_t *bin;
    size_t binPos, binCap;
    bool compare, cancelled;
};
static bool binEmit(void *arg, const char *s, size_t n) {
    IOBuffer &io = *(IOBuffer *)arg;
    if (n > io.binCap - io.binPos)
        return false;
    memcpy(io.bin + io.binPos, s, n);
    io.binPos += n;
    return true;
}
Result save(Book &b) {
    const size_t bytes = binarySize(b);
    if (!bytes || bytes > kMaxBinPayload) return Invalid;
    auto *io = (IOBuffer *)calloc(1, sizeof(IOBuffer));
    if (!io) return NoMemory;
    io->binCap = bytes;
#ifdef __arm__
    // A running worker owns its stack exclusively. On contention or an
    // oversized document, the exact same encoder uses a right-sized heap block.
    io->bin = static_cast<uint8_t *>(SystemTryBorrowCasBuffer(bytes));
    const bool borrowed = io->bin != nullptr;
#endif
    if (!io->bin) io->bin = static_cast<uint8_t *>(malloc(bytes));
    Result res = NoMemory;
    if (io->bin) {
        res = Invalid;
        if (encodeBinary(b, binEmit, io) && io->binPos == bytes)
            res = calcStorageSaveVerified(&io->f, paths, (const char *)io->bin, bytes,
                                          kMaxBinPayload, io->chunk, sizeof io->chunk) ? Success : IO;
#ifdef __arm__
        if (borrowed) SystemReleaseCasStack();
        else
#endif
            free(io->bin);
    }
    free(io);
    return res;
}
Result load(Book &b, Program &p) {
    reset(b);
    auto *io = (IOBuffer *)calloc(1, sizeof(IOBuffer));
    if (!io)
        return NoMemory;
    char *raw = nullptr;
    size_t sz = 0;
    auto st = calcStorageLoad(&io->f, paths, raw, kMaxBinPayload, sz);
    free(io);
    if (st == CalcLoadStatus::Missing) {
        free(raw);
        return Absent;
    }
    if (st != CalcLoadStatus::Loaded || !raw) {
        free(raw);
        return IO;
    }
    bool ok = decodeBinary((const uint8_t *)raw, sz, b);
    free(raw);
    if (!ok || p.compile(b)) {
        reset(b);
        return Invalid;
    }
    return Success;
}
Result readFile(const char *path, Book &b, Program &p, unsigned &line) {
    line = 0;
    if (!safePath(path))
        return Invalid;
    struct InputBuffer {
        FIL f;
        char chunk[512];
        Decoder decoder;
    };
    auto *io = (InputBuffer *)calloc(1, sizeof(InputBuffer));
    if (!io)
        return NoMemory;
    Result res = IO;
    FIL &f = io->f;
    if (f_open(&f, path, FA_READ) == FR_OK) {
        auto &d = io->decoder;
        d.start(b);
        size_t left = f_size(&f);
        res = left > 65536 ? Invalid : Success;
        while (left && res == Success) {
            UINT n = 0, want = left > sizeof io->chunk ? sizeof io->chunk : left;
            if (f_read(&f, io->chunk, want, &n) != FR_OK || n != want)
                res = IO;
            else if (!d.feed(io->chunk, n))
                res = Invalid;
            left -= want;
        }
        if (f_close(&f) != FR_OK)
            res = IO;
        if (res == Success && !d.finish(p))
            res = Invalid;
        line = d.lineNo;
    }
    free(io);
    return res;
}
// Export fragments can be a single comma. Coalesce them into 512-byte blocks for
// both staging and independent byte verification. binPos counts buffered
// bytes on write and consumed bytes on read. Always reject a short transfer.
static bool flushOutput(IOBuffer &io) {
    UINT done = 0;
    const UINT count = io.binPos;
    io.binPos = 0;
    return !count || (f_write(&io.f, io.chunk, count, &done) == FR_OK && done == count);
}
static bool chunks(void *ctx, const char *s, size_t n) {
    IOBuffer &io = *(IOBuffer *)ctx;
    while (n) {
        if (io.compare && io.binPos == io.binCap) {
            UINT done = 0;
            const auto left = f_size(&io.f) - f_tell(&io.f);
            const UINT want = left < sizeof io.chunk ? UINT(left) : sizeof io.chunk;
            if (!want || f_read(&io.f, io.chunk, want, &done) != FR_OK || done != want) return false;
            io.binPos = 0;
            io.binCap = want;
        }
        size_t part = (io.compare ? io.binCap : sizeof io.chunk) - io.binPos;
        if (part > n) part = n;
        if (io.compare) {
            if (memcmp(io.chunk + io.binPos, s, part)) return false;
        } else memcpy(io.chunk + io.binPos, s, part);
        io.binPos += part;
        n -= part;
        s += part;
        if (!io.compare && io.binPos == sizeof io.chunk && !flushOutput(io)) return false;
    }
    return true;
}
static bool checkedEnd(IOBuffer &io) {
    UINT n = 0;
    return io.binPos == io.binCap && f_read(&io.f, io.chunk, 1, &n) == FR_OK && !n;
}
static Result stage(IOBuffer &io, const Book &b, const char *path, const char *temp, bool blank) {
    FRESULT fr = f_stat(path, nullptr);
    if (fr != FR_NO_FILE)
        return fr == FR_OK ? Exists : IO;
    FIL &f = io.f;
    fr = f_open(&f, temp, FA_CREATE_NEW | FA_WRITE);
    if (fr != FR_OK)
        return fr == FR_EXIST ? Exists : IO;
    io.compare = false;
    io.binPos = io.binCap = 0;
    bool ok = encode(b, chunks, &io, blank) && flushOutput(io) && f_sync(&f) == FR_OK;
    if (f_close(&f) != FR_OK)
        return IO;
    if (ok && (ok = f_open(&f, temp, FA_READ) == FR_OK)) {
        io.compare = true;
        ok = encode(b, chunks, &io, blank) && checkedEnd(io);
        if (f_close(&f) != FR_OK)
            return IO;
    }
    if (ok && (fr = f_rename(temp, path)) == FR_OK)
        return Success;
    (void)f_unlink(temp);
    return ok && fr == FR_EXIST ? Exists : IO;
}
Result publish(const Book &b, const char *path, const char *temp, bool blank) {
    if (!safePath(path) || !safePath(temp) || !strcmp(path, temp))
        return Invalid;
    auto *io = (IOBuffer *)calloc(1, sizeof(IOBuffer));
    if (!io)
        return NoMemory;
    auto r = stage(*io, b, path, temp, blank);
    free(io);
    return r;
}
static void sanitizeId(const char *id, char (&slug)[24]) {
    size_t n = 0;
    for (const char *s = id ? id : ""; *s && n + 1 < sizeof slug; s++) {
        char c = *s;
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
                  c == '_';
        slug[n++] = ok ? c : '_';
    }
    if (!n) {
        strcpy(slug, "page");
        return;
    }
    slug[n] = 0;
}
Result exportNew(const Book &b, char (&path)[64], bool blank) {
    const char *dir = blank ? "/packs" : "/sheets";
    FRESULT fr = f_mkdir(dir);
    if (fr != FR_OK && fr != FR_EXIST)
        return IO;
    char slug[24];
    sanitizeId(b.id, slug);
    for (unsigned i = 1; i <= 99; i++) {
        char tmp[64];
        if (blank) {
            if (i == 1)
                snprintf(path, sizeof path, "%s/%s_tool.dnb.md", dir, slug);
            else
                snprintf(path, sizeof path, "%s/%s_tool_%u.dnb.md", dir, slug, i);
        } else {
            if (i == 1)
                snprintf(path, sizeof path, "%s/%s_v%lu.dnb.md", dir, slug, (unsigned long)b.revision);
            else
                snprintf(path, sizeof path, "%s/%s_v%lu_%u.dnb.md", dir, slug, (unsigned long)b.revision, i);
        }
        snprintf(tmp, sizeof tmp, "%s/sh%02u.tmp", dir, i);
        Result r = publish(b, path, tmp, blank);
        if (r != Exists)
            return r;
    }
    return Exists;
}
static bool writeFmtLine(IOBuffer &io, const char *s) {
    return chunks(&io, s, strlen(s));
}
// ID and Excluded in the first two fields are structural. A book may
// legitimately name a unitless data column "id"; tag its unit explicitly
// so case-insensitive spreadsheet import cannot confuse it with metadata.
static bool csvMetaName(const char *name) {
    char low[sizeof(Rule::name)];
    unsigned i = 0;
    for (; name[i] && i < sizeof low - 1; ++i) {
        const char c = name[i];
        low[i] = c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
    }
    low[i] = 0;
    return !strcmp(low, "id") || !strcmp(low, "excluded");
}
static bool csvColumn(IOBuffer &io, const char *name, const char *unit = nullptr) {
    char field[32], quoted[68];
    if (unit && ((*unit && strcmp(unit, "-")) || csvMetaName(name)))
        snprintf(field, sizeof field, "%s (%s)", name, *unit ? unit : "-");
    else
        snprintf(field, sizeof field, "%s", name);
    // Also quote delimiter candidates used by spreadsheet auto-detection.
    if (!strpbrk(field, ",;\t\"\r\n"))
        return writeFmtLine(io, ",") && writeFmtLine(io, field);
    char *dst = quoted;
    *dst++ = ',';
    *dst++ = '"';
    for (const char *src = field; *src; ++src) {
        if (*src == '"')
            *dst++ = '"';
        *dst++ = *src;
    }
    *dst++ = '"';
    *dst = 0;
    return writeFmtLine(io, quoted);
}
static bool csvRawHeader(IOBuffer &io, const Book &b) {
    const char bom[] = {char(0xef), char(0xbb), char(0xbf)};
    if (!chunks(&io, bom, sizeof bom) || !writeFmtLine(io, "ID,Excluded"))
        return false;
    for (unsigned c = 0; c < b.width; ++c)
        if (!csvColumn(io, b.column[c], b.unit[c]))
            return false;
    return true;
}
static bool csvRawRecord(IOBuffer &io, const Book &b, unsigned row, bool complete = false) {
    char line[196], num[32];
    unsigned n = unsigned(snprintf(line, sizeof line, "%u,%u",
                                  unsigned(b.ids[row]), unsigned(b.reason[row])));
    for (unsigned c = 0; c < b.width; ++c) {
        const double value = b.cellAt(row, c);
        line[n++] = ',';
        if (isfinite(value)) {
            calc_decimal::format(num, value, 17);
            size_t len = strlen(num);
            memcpy(line + n, num, len);
            n += len;
        }
    }
    if (complete) {
        line[n++] = '\r';
        line[n++] = '\n';
    }
    return chunks(&io, line, n);
}
static bool writeCsv(IOBuffer &io, const Book &b) {
    if (!csvRawHeader(io,b) || !writeFmtLine(io, "\r\n"))
        return false;
    for (unsigned r = 0; r < b.rows; ++r)
        if (!csvRawRecord(io,b,r,true))
            return false;
    return true;
}
unsigned reportMenuCount(const Book &b) {
    if (!b.width)
        return 3;
    if (b.rows)
        for (unsigned i = 0; i < b.count; ++i)
            if (reportColumn(b.rule[i].kind()))
                return 5;
    return 4;
}
static bool csvProgress(IOBuffer &io, const Book &b, ReportProgress fn, void *arg, unsigned row) {
    if (fn && !fn(arg, (io.compare ? unsigned(b.rows) : 0) + row, 2u * b.rows))
        io.cancelled = true;
    return !io.cancelled;
}
static bool csvEvaluatedCell(IOBuffer &io, Value v, bool check, bool excluded) {
    if (!writeFmtLine(io, ","))
        return false;
    const char *state;
    if (excluded) state = "EXCLUDED";
    else if (v.state == Missing) state = "MISSING";
    else if (v.state == Stale) state = "STALE";
    else if (v.state == Excluded) state = "EXCLUDED";
    else if (check && v.state == Limit) {
        return writeFmtLine(io, "0,FAIL");
    } else if (v.state == OK && isfinite(v.n)) {
        if (check) return writeFmtLine(io, "1,PASS");
        char num[32];
        calc_decimal::format(num, v.n, 17);
        return writeFmtLine(io, num) && writeFmtLine(io, ",OK");
    } else state = "ERROR";
    return writeFmtLine(io, ",") && writeFmtLine(io, state);
}
static bool writeEvaluatedCsv(IOBuffer &io, const Book &b, Program &p,
                              ReportProgress fn, void *arg) {
    if (!csvProgress(io,b,fn,arg,0) || !csvRawHeader(io,b))
        return false;
    uint8_t slots[Slots];
    unsigned n = 0;
    for (unsigned i = 0; i < b.count; ++i) {
        const Rule &r = b.rule[i];
        if (!reportColumn(r.kind())) continue;
        slots[n++] = uint8_t(i);
        char status[24];
        snprintf(status, sizeof status, "%s [status]", r.name);
        if (!csvColumn(io,r.name,r.unit) || !csvColumn(io,status))
            return false;
    }
    if (!n || !writeFmtLine(io, "\r\n"))
        return false;
    for (unsigned row = 0; row < b.rows; ++row) {
        if ((row && !csvProgress(io,b,fn,arg,row)) || !csvRawRecord(io,b,row))
            return false;
        const bool excluded = b.excludedAt(row);
        if (!excluded) p.moveRow(b,row);
        for (unsigned j = 0; j < n; ++j) {
            const unsigned i = slots[j];
            if (!csvEvaluatedCell(io,p.values[i],b.rule[i].kind() == Assert,excluded))
                return false;
        }
        if (!writeFmtLine(io, "\r\n"))
            return false;
    }
    return csvProgress(io,b,fn,arg,b.rows);
}
// Escape individual fields while streaming so long expressions cannot truncate
// an entire report row. TeX output is a booktabs fragment, not executable source.
static const char *reportEscape(char c, bool tex) {
    if (tex) {
        switch (c) {
        case '\\': return "\\textbackslash{}";
        case '{': return "\\{";
        case '}': return "\\}";
        case '$': return "\\$";
        case '%': return "\\%";
        case '&': return "\\&";
        case '#': return "\\#";
        case '_': return "\\_";
        case '^': return "\\textasciicircum{}";
        case '~': return "\\textasciitilde{}";
        case '<': return "\\textless{}";
        case '>': return "\\textgreater{}";
        default: return nullptr;
        }
    }
    switch (c) {
    case '|': return "&#124;";
    case '&': return "&amp;";
    case '<': return "&lt;";
    case '>': return "&gt;";
    case '*': return "&#42;";
    case '_': return "&#95;";
    case '`': return "&#96;";
    case '\\': return "&#92;";
    case '[': return "&#91;";
    case ']': return "&#93;";
    default: return nullptr;
    }
}
static bool reportField(IOBuffer &io, const char *s, bool tex) {
    const char *start = s;
    for (; *s; ++s) {
        const char *e = reportEscape(*s, tex);
        if (!e)
            continue;
        if ((s > start && !chunks(&io, start, size_t(s - start))) || !writeFmtLine(io, e))
            return false;
        start = s + 1;
    }
    return start == s || chunks(&io, start, size_t(s - start));
}
static const char *reportValue(const Rule &r, Value v, char (&num)[32]) {
    if (r.kind() == Assert) {
        if (v.state == Limit && isfinite(v.n)) return "FAIL";
        if (v.state == OK && isfinite(v.n)) return "PASS";
        if (v.state == Excluded) return "EXCLUDED";
        if (v.state == Missing) return "MISSING";
        if (v.state == Stale) return "STALE";
        return "ERROR";
    }
    if (r.kind() == Param)
        v = {r.value, isfinite(r.value) ? OK : Missing};
    if (v.state != OK || !isfinite(v.n))
        return "--";
    calc_decimal::format(num, v.n, 8);
    return num;
}
static bool writeReport(IOBuffer &io, const Book &b, Program &p, ReportFmt fmt,
                        ReportProgress fn, void *arg) {
    if (fmt == ReportCsvEvaluated)
        return writeEvaluatedCsv(io,b,p,fn,arg);
    if (fmt == ReportCsv)
        return writeCsv(io, b);
    const bool tex = fmt == ReportLatex;
    bool ok = true;
    if (b.width) {
        char scope[128];
        // Summary reports are selected-record snapshots, not batch compliance.
        if (b.cursor.row < b.rows)
            snprintf(scope, sizeof scope, "%sSelected observation ID %u (%s); not batch compliance. See evaluated CSV.\n%s",
                     tex ? "% " : "", unsigned(b.ids[b.cursor.row]),
                     b.excludedAt(b.cursor.row) ? "EXCLUDED" : "included", tex ? "" : "\n");
        else
            snprintf(scope, sizeof scope, "%sNo selected observation; not batch compliance. See evaluated CSV.\n%s",
                     tex ? "% " : "", tex ? "" : "\n");
        ok = writeFmtLine(io, scope);
    }
    ok = ok && (tex ? writeFmtLine(io, "% Datum Sheet report; requires booktabs (Unicode engine for CJK)\n"
                                    "\\begin{tabular}{llll}\n\\toprule\n"
                                    "Name & Value & Unit & Formula\\\\\n\\midrule\n")
                  : writeFmtLine(io, "# ") && reportField(io, b.title, tex) &&
                    writeFmtLine(io, "\n\n| Item | Value | Unit | Formula |\n|---|---:|---|---|\n"));
    for (unsigned i = 0; i < b.count && ok; ++i) {
        const auto &r = b.rule[i];
        Kind k = r.kind();
        if (k == Section) {
            ok = writeFmtLine(io, tex ? "\\multicolumn{4}{l}{\\textbf{" : "| **") &&
                 reportField(io, r.expr, tex) &&
                 writeFmtLine(io, tex ? "}}\\\\\n" : "** | | | |\n");
        } else if (k == Param || k == Calc || k == Assert) {
            char num[32];
            const char *sep = tex ? " & " : " | ";
            ok = (tex || writeFmtLine(io, "| ")) &&
                 reportField(io, r.name, tex) && writeFmtLine(io, sep) &&
                 writeFmtLine(io, reportValue(r, p.values[i], num)) && writeFmtLine(io, sep) &&
                 reportField(io, r.unit, tex) && writeFmtLine(io, sep) &&
                 writeFmtLine(io, tex ? "\\texttt{" : "<code>") &&
                 reportField(io, r.expr, tex) && writeFmtLine(io, tex ? "}" : "</code>");
            if (const char *label=b.assertLabel(i))
                ok=ok && writeFmtLine(io, tex ? " (": " &mdash; ") &&
                   reportField(io,label,tex) && (!tex || writeFmtLine(io,")"));
            ok=ok && writeFmtLine(io,tex ? "\\\\\n" : " |\n");
        }
    }
    return ok && (!tex || writeFmtLine(io, "\\bottomrule\n\\end{tabular}\n"));
}
static Result stageReport(IOBuffer &io, const Book &b, Program &p, ReportFmt fmt,
                          const char *path, const char *temp, ReportProgress fn, void *arg) {
    FRESULT fr = f_stat(path, nullptr);
    if (fr != FR_NO_FILE)
        return fr == FR_OK ? Exists : IO;
    fr = f_open(&io.f, temp, FA_CREATE_NEW | FA_WRITE);
    if (fr != FR_OK)
        return fr == FR_EXIST ? Exists : IO;
    io.compare = false;
    io.binPos = io.binCap = 0;
    bool ok = writeReport(io,b,p,fmt,fn,arg) && flushOutput(io) && f_sync(&io.f) == FR_OK;
    if (f_close(&io.f) != FR_OK)
        ok = false;
    if (ok && (ok = f_open(&io.f, temp, FA_READ) == FR_OK)) {
        io.compare = true;
        ok = writeReport(io,b,p,fmt,fn,arg) && checkedEnd(io);
        if (f_close(&io.f) != FR_OK)
            ok = false;
    }
    if (ok && fmt == ReportCsvEvaluated)
        ok = csvProgress(io,b,fn,arg,b.rows);
    if (ok && (fr = f_rename(temp, path)) == FR_OK)
        return Success;
    (void)f_unlink(temp);
    return io.cancelled ? Cancelled : (ok && fr == FR_EXIST ? Exists : IO);
}
Result exportReport(const Book &b, Program &p, ReportFmt fmt, char (&path)[64],
                    ReportProgress fn, void *arg) {
    path[0] = 0;
    if (fmt > ReportCsvEvaluated || !valid(b) || unsigned(fmt) + 1 >= reportMenuCount(b))
        return Invalid;
    FRESULT fr = f_mkdir("/sheets");
    if (fr != FR_OK && fr != FR_EXIST)
        return IO;
    fr = f_mkdir("/sheets/exports");
    if (fr != FR_OK && fr != FR_EXIST)
        return IO;
    char slug[24];
    sanitizeId(b.id, slug);
    const char *ext = fmt == ReportLatex ? "tex" : fmt >= ReportCsv ? "csv" : "md";
    const char *tag = fmt == ReportCsvEvaluated ? "_calc" : "";
    auto *io = (IOBuffer *)calloc(1, sizeof(IOBuffer));
    if (!io)
        return NoMemory;
    Result result = Exists;
    for (unsigned i = 1; i <= 99; ++i) {
        char tmp[64];
        if (i == 1)
            snprintf(path, sizeof path, "/sheets/exports/%s_r%lu%s.%s", slug, (unsigned long)b.revision, tag, ext);
        else
            snprintf(path, sizeof path, "/sheets/exports/%s_r%lu%s_%u.%s", slug, (unsigned long)b.revision, tag, i, ext);
        snprintf(tmp, sizeof tmp, "/sheets/exports/rp%02u.tmp", i);
        result = stageReport(*io,b,p,fmt,path,tmp,fn,arg);
        if (result != Exists)
            break;
    }
    free(io);
    if (fmt == ReportCsvEvaluated)
        p.moveRow(b,b.cursor.row);
    if (result != Success)
        path[0] = 0;
    return result;
}
static __attribute__((noinline)) void readPackMeta(PackEntry &entry) {
    entry.title[0] = 0;
    entry.domain = DomAll;
    entry.origin = 1; // USB / user /packs/*.dnb.md
    struct TitleIO {
        FIL f;
        char buf[512];
    };
    auto *io = (TitleIO *)calloc(1, sizeof(TitleIO));
    if (!io)
        return;
    if (f_open(&io->f, entry.path, FA_READ) == FR_OK) {
        UINT n = 0;
        if (f_read(&io->f, io->buf, 511, &n) == FR_OK && n) {
            io->buf[n] = 0;
            if (strstr(io->buf, " py:") || strstr(io->buf, ".py"))
                entry.origin = 2; // Py plugin pack
            const char *p = io->buf;
            char heading[sizeof entry.title] = {};
            while (*p) {
                const char *eol = strchr(p, '\n');
                if (!eol && f_size(&io->f) > n)
                    break; // Metadata scan ended in a partial line.
                size_t len = eol ? size_t(eol - p) : strlen(p);
                while (len && p[len - 1] == '\r')
                    len--;
                if (!strncmp(p, "@domain ", 8)) {
                    const char *q = p + 8;
                    if (!strncmp(q, "math", 4))
                        entry.domain = DomMath;
                    else if (!strncmp(q, "research", 8))
                        entry.domain = DomResearch;
                    else if (!strncmp(q, "ee", 2))
                        entry.domain = DomEE;
                    else if (!strncmp(q, "mech", 4))
                        entry.domain = DomMech;
                    else if (!strncmp(q, "plugin", 6)) {
                        entry.domain = DomPlugin;
                        entry.origin = 2;
                    }
                } else if (!entry.title[0] && !strncmp(p, "@sheet ", 7)) {
                    const char *q = p + 7;
                    for (int tok = 0; tok < 5 && q < p + len; tok++) {
                        while (q < p + len && *q == ' ')
                            q++;
                        while (q < p + len && *q != ' ')
                            q++;
                    }
                    while (q < p + len && *q == ' ')
                        q++;
                    size_t tl = q < p + len ? size_t((p + len) - q) : 0;
                    if (tl >= sizeof entry.title) {
                        tl = sizeof entry.title - 1;
                        while (tl && (uint8_t(q[tl]) & 192) == 128)
                            tl--;
                    }
                    if (tl) {
                        memcpy(entry.title, q, tl);
                        entry.title[tl] = 0;
                    }
                } else if (!heading[0] && len > 2 && p[0] == '#' && p[1] == ' ') {
                    const char *q = p + 2;
                    size_t tl = len - 2;
                    if (tl >= sizeof heading) {
                        tl = sizeof heading - 1;
                        while (tl && (uint8_t(q[tl]) & 192) == 128)
                            tl--;
                    }
                    memcpy(heading, q, tl);
                    heading[tl] = 0;
                }
                if (!eol)
                    break;
                p = eol + 1;
            }
            if (!entry.title[0] && heading[0])
                copy(entry.title, heading);
        }
        (void)f_close(&io->f);
    }
    free(io);
    if (!entry.title[0]) {
        const char *base = strrchr(entry.path, '/');
        base = base ? base + 1 : entry.path;
        size_t bl = strlen(base);
        if (bl > 7)
            bl -= 7;
        if (bl >= sizeof entry.title) {
            bl = sizeof entry.title - 1;
            while (bl && (uint8_t(base[bl]) & 192) == 128)
                bl--;
        }
        memcpy(entry.title, base, bl);
        entry.title[bl] = 0;
    }
}
unsigned listPacks(PackEntry *out, unsigned maxCount, const char *query,
                   PackScan *status, bool (*stop)()) {
    if (status) *status = {};
    const bool searching = query && *query && status;
    if (!out || !maxCount) {
        if (status) status->partial = true;
        return 0;
    }
    struct Scan {
        DIR dir;
        FILINFO info;
    };
    auto *s = (Scan *)calloc(1, sizeof(Scan));
    if (!s) {
        if (status) status->partial = true;
        return 0;
    }
    unsigned n = 0;
    const size_t qlen = searching ? strlen(query) : 0;
    const char *dirs[] = {"/packs", "/sheets"};
    for (unsigned kind = 0; kind < 2 && (searching || n < maxCount); kind++) {
        FRESULT res = f_opendir(&s->dir, dirs[kind]);
        if (res != FR_OK) {
            if (searching && res != FR_NO_PATH && res != FR_NO_FILE) status->partial = true;
            continue;
        }
        size_t prefix = strlen(dirs[kind]) + 1;
        while (searching || n < maxCount) {
            if (searching && stop && stop()) {
                status->partial = status->stopped = true;
                break;
            }
            res = f_readdir(&s->dir, &s->info);
            if (res != FR_OK || !s->info.fname[0]) {
                if (searching && res != FR_OK) status->partial = true;
                break;
            }
            const char *name = s->info.fname;
            if ((s->info.fattrib & AM_DIR) || !isFile(name) || !safePath(name) ||
                strlen(name) >= sizeof out[0].path - prefix) continue;
            if (searching) {
                const char *hit = name;
                while (*hit && strncasecmp(hit,query,qlen)) ++hit;
                if (!*hit) continue;
                if (n == maxCount) {
                    status->more = true;
                    break;
                }
            }
            snprintf(out[n].path, sizeof out[n].path, "%s/%s", dirs[kind], name);
            out[n].title[0] = 0;
            out[n].domain = DomAll;
            out[n].origin = uint8_t(kind ? 3 : 1);
            n++;
        }
        res = f_closedir(&s->dir);
        if (searching && res != FR_OK) status->partial = true;
        if (searching && (status->more || status->stopped)) break;
    }
    free(s);
    for (unsigned i = 0; i < n; i++) {
        // The result screen names files. Metadata is read only in the
        // normal browsing library, never for nonmatching files or after Stop.
        if (!searching) readPackMeta(out[i]);
        if (!strncmp(out[i].path, "/sheets/", 8))
            out[i].origin = 3;
    }
    for (unsigned i = 1; i < n; i++) {
        PackEntry cur = out[i];
        unsigned j = i;
        while (j > 0 && strcmp(out[j - 1].path, cur.path) > 0) {
            out[j] = out[j - 1];
            j--;
        }
        out[j] = cur;
    }
    return n;
}
bool readPackEntry(PackEntry &out, const char *path) {
    if (!safePath(path) || !isFile(path) || !copy(out.path,path))
        return false;
    const bool saved = !strncmp(path,"/sheets/",8);
    if (!saved && strncmp(path,"/packs/",7)) return false;
    if (strchr(path+(saved?8:7),'/')) return false;
    // A favorite outside the bounded browser may still be a normal file.
    // Don't label it offline without checking its exact path.
    auto *info = (FILINFO *)calloc(1, sizeof(FILINFO));
    if (!info) return false;
    const bool ok = f_stat(path, info) == FR_OK && !(info->fattrib & AM_DIR);
    free(info);
    if (!ok) return false;
    readPackMeta(out);
    if (saved) out.origin = 3;
    return true;
}

Result deletePack(const char *path) {
    if (!safePath(path) || strncmp(path, "/packs/", 7) || !isFile(path) || strchr(path + 7, '/'))
        return Invalid;
    FRESULT fr = f_unlink(path);
    return fr == FR_OK ? Success : fr == FR_NO_FILE ? Absent : IO;
}
} // namespace sheet
