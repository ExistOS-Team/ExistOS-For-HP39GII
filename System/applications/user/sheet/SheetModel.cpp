#include "SheetExpr.h"
#include <stdlib.h>
#include <stdio.h>
namespace sheet {
static bool isIdChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}
bool validAssertLabel(const char *label) {
    if (!label || !*label || strlen(label) > MaxAssertLabel)
        return false;
    const auto *p = reinterpret_cast<const uint8_t *>(label);
    bool visible = false;
    while (*p) {
        unsigned a = *p++, code = a, n = 0;
        if (a >= 0x80) {
            if (a < 0xc2 || a > 0xf4) return false;
            if (a < 0xe0) { n=1; code=a&31; }
            else if (a < 0xf0) { n=2; code=a&15; }
            else { n=3; code=a&7; }
            for (unsigned i=0; i<n; ++i) {
                if ((*p & 0xc0) != 0x80) return false;
                code=(code<<6)|(*p++&63);
            }
            if ((n==2 && code<0x800) || (n==3 && code<0x10000) ||
                (code>=0xd800 && code<=0xdfff) || code>0x10ffff)
                return false;
        }
        // Labels are single-line human text; no terminal or bidi controls.
        if (code<32 || (code>=127 && code<=159) || code==0x2028 || code==0x2029 ||
            code==0x061c || code==0x200e || code==0x200f ||
            (code>=0x202a && code<=0x202e) || (code>=0x2066 && code<=0x206f))
            return false;
        visible |= code!=32;
    }
    return visible;
}
unsigned Book::labelBytes(unsigned *labels) const {
    unsigned total=0, n=0;
    if (assertLabels)
        for (unsigned i=0; i<count; ++i)
            if (assertLabels[i]) { total+=strlen(assertLabels[i]); ++n; }
    if (labels) *labels=n;
    return total;
}
bool Book::setAssertLabel(unsigned at, const char *label) {
    if (at>=count || rule[at].kind()!=Assert || !validAssertLabel(label) ||
        assertLabel(at) || labelBytes()+strlen(label)>MaxAssertLabelBytes)
        return false;
    if (!assertLabels) {
        assertLabels=static_cast<char **>(calloc(Slots,sizeof(char *)));
        if (!assertLabels) return false;
    }
    const size_t bytes=strlen(label)+1;
    char *s=static_cast<char *>(malloc(bytes));
    if (!s) return false;
    memcpy(s,label,bytes);
    assertLabels[at]=s;
    return true;
}
void Book::freeOwned() {
    if (assertLabels) {
        for (unsigned i=0; i<Slots; ++i) free(assertLabels[i]);
        free(assertLabels);
        assertLabels=nullptr;
    }
    for (unsigned i = 0; i < BlockCount; i++) {
        free(dataBlocks[i]);
        dataBlocks[i] = nullptr;
    }
    free(caseTable);
    caseTable = nullptr;
    free(matPool);
    matPool = nullptr;
    free(bounds);
    bounds = nullptr;
    free(extra);
    extra = nullptr;
    prefix = inner = total = extraCap = 0;
}
void reset(Book &b) {
    b.freeOwned();
    memset(&b, 0, sizeof b);
    b.magic = Magic;
    b.angle = Rad;
    b.domain = DomAll;
    b.nextId = 1;
    copy(b.id, "local");
    copy(b.title, "Sheet");
}
void initBlank(Book &b, const char *id, const char *title) {
    reset(b);
    copy(b.id, id && *id ? id : "sheet");
    copy(b.title, title && *title ? title : "New Sheet");
    Rule r{};
    r.setKind(Section);
    copy(r.name, "sec1");
    copy(r.expr, "Inputs & Results");
    b.rule[b.count++] = r;
    memset(&r, 0, sizeof(r));
    r.setKind(Param);
    r.value = 1;
    r.step = 1;
    r.stepMode = StepLinear;
    copy(r.name, "x");
    copy(r.unit, "");
    b.rule[b.count++] = r;
    memset(&r, 0, sizeof(r));
    r.setKind(Calc);
    r.value = NAN;
    copy(r.name, "y");
    copy(r.expr, "2*x");
    b.rule[b.count++] = r;
    b.cursor.view = Page;
    b.cursor.focus = 1;
    b.edited = 1;
    b.revision = 1;
}
static double decadeSnap(double v, int dir, const unsigned *series, unsigned len) {
    if (dir == 0)
        return v;
    if (!isfinite(v) || v == 0)
        return dir > 0 ? 1.0 : -1.0;
    bool neg = v < 0;
    double a = fabs(v);
    int stepDir = neg ? -dir : dir;
    double dec = pow(10.0, floor(log10(a)) - 1.0);
    if (!isfinite(dec) || dec <= 0)
        return v;
    double best = stepDir > 0 ? INFINITY : 0.0;
    for (int d = -1; d <= 1; d++) {
        double sc = dec * (d < 0 ? 0.1 : d > 0 ? 10.0 : 1.0);
        for (unsigned i = 0; i < len; i++) {
            double cand = series[i] * sc;
            double tol = 1e-9 * fmax(a, cand);
            if (stepDir > 0) {
                if (cand > a + tol && cand < best)
                    best = cand;
            } else {
                if (cand < a - tol && cand > best)
                    best = cand;
            }
        }
    }
    if (!isfinite(best) || best <= 0)
        return v;
    return neg ? -best : best;
}
double snapStep(double v, int dir, double step, StepMode mode) {
    static constexpr unsigned e24[] = {10, 11, 12, 13, 15, 16, 18, 20, 22, 24, 27, 30,
                                       33, 36, 39, 43, 47, 51, 56, 62, 68, 75, 82, 91};
    static constexpr unsigned e12[] = {10, 12, 15, 18, 22, 27, 33, 39, 47, 56, 68, 82};
    static constexpr unsigned s125[] = {10, 20, 50};
    if (!dir)
        return v;
    if (mode == StepE24)
        return decadeSnap(v, dir, e24, 24);
    if (mode == StepE12)
        return decadeSnap(v, dir, e12, 12);
    if (mode == Step125)
        return decadeSnap(v, dir, s125, 3);
    double s = step > 0 && isfinite(step) ? step : 1.0;
    return v + dir * s;
}
double clampParam(const Book &b, unsigned at, double v) {
    double lo = NAN, hi = NAN;
    if (b.getParamBounds(at, lo, hi)) {
        if (isfinite(lo) && v < lo)
            v = lo;
        if (isfinite(hi) && v > hi)
            v = hi;
    }
    return v;
}
bool Book::ensureBlock(unsigned r) {
    if (r >= Rows)
        return false;
    auto &slot = dataBlocks[r / BlockRows];
    if (slot)
        return true;
    slot = (Record(*)[BlockRows])malloc(sizeof(Record) * BlockRows);
    if (!slot)
        return false;
    for (unsigned i = 0; i < BlockRows; i++)
        for (unsigned c = 0; c < MaxCols; c++)
            (*slot)[i][c] = NAN;
    return true;
}
bool Book::setCellRaw(unsigned r, unsigned c, double x) {
    if (r >= Rows || c >= MaxCols || isinf(x))
        return false;
    if (!ensureBlock(r))
        return false;
    (*dataBlocks[r / BlockRows])[r % BlockRows][c] = x;
    return true;
}
void Book::clearRows() {
    for (unsigned i = 0; i < BlockCount; i++) {
        free(dataBlocks[i]);
        dataBlocks[i] = nullptr;
    }
    rows = 0;
    memset(excluded, 0, sizeof excluded);
    memset(reason, 0, sizeof reason);
    memset(ids, 0, sizeof ids);
    dataRev++;
}
bool Book::ensureCases() {
    if (caseTable)
        return true;
    caseTable = (CaseTable *)calloc(1, sizeof(CaseTable));
    if (!caseTable)
        return false;
    for (unsigned i = 0; i < MaxCaseWatch; i++)
        caseTable->watchSlot[i] = 255;
    return true;
}
bool Book::ensureMats() {
    if (matPool)
        return true;
    matPool = (MatPool *)calloc(1, sizeof(MatPool));
    return matPool != nullptr;
}
bool Book::ensureBounds() {
    if (bounds)
        return true;
    bounds = (ParamBounds *)malloc(sizeof(ParamBounds) * MaxCaseParams);
    if (!bounds)
        return false;
    for (unsigned i = 0; i < MaxCaseParams; i++)
        bounds[i] = {NAN, NAN};
    return true;
}
bool Book::setExtraBytes(const char *p, size_t n) {
    if (n > MaxExtraBytes)
        return false;
    if (!n) {
        free(extra);
        extra = nullptr;
        prefix = inner = total = extraCap = 0;
        return true;
    }
    char *buf = (char *)malloc(n);
    if (!buf)
        return false;
    if (p)
        memcpy(buf, p, n);
    free(extra);
    extra = buf;
    extraCap = uint16_t(n);
    total = uint16_t(n);
    return true;
}
bool Book::appendExtraBytes(const char *p, size_t n) {
    if (!n)
        return true;
    if (size_t(total) + n > MaxExtraBytes)
        return false;
    if (size_t(total) + n > extraCap) {
        size_t nextCap = extraCap ? size_t(extraCap) * 2 : 256;
        while (nextCap < size_t(total) + n)
            nextCap *= 2;
        if (nextCap > MaxExtraBytes)
            nextCap = MaxExtraBytes;
        char *q = (char *)realloc(extra, nextCap);
        if (!q)
            return false;
        extra = q;
        extraCap = uint16_t(nextCap);
    }
    memcpy(extra + total, p, n);
    total = uint16_t(total + n);
    return true;
}
int Book::find(const char *s) const {
    if (!s || !*s)
        return -1;
    for (int i = 0; i < count; i++)
        if (!strcmp(rule[i].name, s))
            return i;
    return -1;
}
int Book::first(Kind k) const {
    for (int i = 0; i < count; i++)
        if (rule[i].kind() == k)
            return i;
    return -1;
}
void Book::change(bool observations) {
    revision++;
    edited = 1;
    if (observations) {
        fit.fresh = 0;
        dataRev++;
    }
    for (int i = 0; i < count; i++)
        if (rule[i].kind() == Strip)
            rule[i].value = NAN;
}
static void mask(Book &b, unsigned r, unsigned why) {
    uint8_t bit = 1u << (r % 8);
    b.reason[r] = uint8_t(why);
    if (why)
        b.excluded[r / 8] |= bit;
    else
        b.excluded[r / 8] &= uint8_t(~bit);
}
void Book::exclude(unsigned r, uint8_t why) {
    if (r < rows) {
        mask(*this, r, why);
        change(true);
    }
}
bool Book::insert(unsigned r) {
    if (r > rows || rows >= Rows || !nextId)
        return false;
    if (!ensureBlock(rows))
        return false;
    for (unsigned i = rows; i > r; i--) {
        for (unsigned c = 0; c < MaxCols; c++)
            (*dataBlocks[i / BlockRows])[i % BlockRows][c] = cellAt(i - 1, c);
        ids[i] = ids[i - 1];
        mask(*this, i, reason[i - 1]);
    }
    mask(*this, r, 0);
    ids[r] = nextId++;
    for (unsigned c = 0; c < MaxCols; c++)
        (*dataBlocks[r / BlockRows])[r % BlockRows][c] = NAN;
    rows++;
    change(true);
    return true;
}
void Book::erase(unsigned r) {
    if (r >= rows)
        return;
    for (unsigned i = r + 1; i < rows; i++) {
        for (unsigned c = 0; c < MaxCols; c++)
            (*dataBlocks[(i - 1) / BlockRows])[(i - 1) % BlockRows][c] = cellAt(i, c);
        ids[i - 1] = ids[i];
        mask(*this, i - 1, reason[i]);
    }
    mask(*this, --rows, 0);
    ids[rows] = 0;
    // Free trailing empty 16-row block immediately to keep heap lean.
    unsigned keepBlocks = (rows + BlockRows - 1) / BlockRows;
    for (unsigned blk = keepBlocks; blk < BlockCount; blk++) {
        if (dataBlocks[blk]) {
            free(dataBlocks[blk]);
            dataBlocks[blk] = nullptr;
        }
    }
    if (cursor.row >= rows)
        cursor.row = rows ? rows - 1 : 0;
    change(true);
}
bool Book::set(unsigned r, unsigned c, double x) {
    if (c >= width || isinf(x) || r > rows || (r == rows && !insert(r)))
        return false;
    if (!setCellRaw(r, c, x))
        return false;
    change(true);
    return true;
}
bool Book::addRule(unsigned at, const Rule &r) {
    if (count >= Slots || at > count)
        return false;
    for (unsigned i = count; i > at; i--) {
        rule[i] = rule[i - 1];
        if (assertLabels) assertLabels[i]=assertLabels[i-1];
    }
    if (assertLabels) assertLabels[at]=nullptr;
    rule[at] = r;
    count++;
    if (cursor.pin && unsigned(cursor.pin - 1) >= at)
        cursor.pin++;
    if (caseTable) {
        for (unsigned w = 0; w < MaxCaseWatch; w++)
            if (caseTable->watchSlot[w] != 255 && caseTable->watchSlot[w] >= at)
                caseTable->watchSlot[w]++;
    }
    cursor.focus = uint8_t(at);
    change();
    return true;
}
bool Book::deleteRule(unsigned at) {
    if (count <= 1 || at >= count)
        return false;
    if (rule[at].kind() == Matrix && matPool)
        matPool->usedMask &= uint8_t(~(1u << (rule[at].aux & 3)));
    if (assertLabels) free(assertLabels[at]);
    for (unsigned i = at + 1; i < count; i++) {
        rule[i - 1] = rule[i];
        if (assertLabels) assertLabels[i-1]=assertLabels[i];
    }
    rule[--count] = {};
    if (assertLabels) assertLabels[count]=nullptr;
    if (assertLabels && !labelBytes()) { free(assertLabels); assertLabels=nullptr; }
    if (cursor.pin) {
        if (unsigned(cursor.pin - 1) == at) {
            cursor.pin = 0;
            cursor.style = 0;
        } else if (unsigned(cursor.pin - 1) > at)
            cursor.pin--;
    }
    if (caseTable) {
        for (unsigned w = 0; w < MaxCaseWatch; w++) {
            if (caseTable->watchSlot[w] == at)
                caseTable->watchSlot[w] = 255;
            else if (caseTable->watchSlot[w] != 255 && caseTable->watchSlot[w] > at)
                caseTable->watchSlot[w]--;
        }
    }
    if (cursor.focus >= count)
        cursor.focus = count - 1;
    change();
    return true;
}
bool Book::moveRule(unsigned from, unsigned to) {
    if (from >= count || to >= count || from == to)
        return from == to && from < count;
    Rule tmp = rule[from];
    char *label = assertLabels ? assertLabels[from] : nullptr;
    if (from < to) {
        for (unsigned i = from; i < to; i++) {
            rule[i] = rule[i + 1];
            if (assertLabels) assertLabels[i]=assertLabels[i+1];
        }
    } else {
        for (unsigned i = from; i > to; i--) {
            rule[i] = rule[i - 1];
            if (assertLabels) assertLabels[i]=assertLabels[i-1];
        }
    }
    rule[to] = tmp;
    if (assertLabels) assertLabels[to]=label;
    auto remap = [&](unsigned p) {
        if (p == from)
            return to;
        if (from < to && p > from && p <= to)
            return p - 1;
        if (from > to && p >= to && p < from)
            return p + 1;
        return p;
    };
    if (cursor.pin)
        cursor.pin = uint8_t(remap(cursor.pin - 1) + 1);
    if (caseTable) {
        for (unsigned w = 0; w < MaxCaseWatch; w++)
            if (caseTable->watchSlot[w] != 255)
                caseTable->watchSlot[w] = uint8_t(remap(caseTable->watchSlot[w]));
    }
    cursor.focus = uint8_t(to);
    change();
    return true;
}
static bool replaceIdent(char (&expr)[96], const char *oldName, const char *newName, bool write) {
    char out[96];
    size_t ol = strlen(oldName), nl = strlen(newName), o = 0;
    const char *s = expr;
    while (*s) {
        if ((*s >= 'a' && *s <= 'z') || (*s >= 'A' && *s <= 'Z')) {
            const char *p = s;
            while (isIdChar(*s))
                s++;
            size_t len = size_t(s - p);
            if (len == ol && !memcmp(p, oldName, ol)) {
                if (o + nl >= sizeof out)
                    return false;
                if (write)
                    memcpy(out + o, newName, nl);
                o += nl;
            } else {
                if (o + len >= sizeof out)
                    return false;
                if (write)
                    memcpy(out + o, p, len);
                o += len;
            }
        } else {
            if (o + 1 >= sizeof out)
                return false;
            if (write)
                out[o] = *s;
            o++;
            s++;
        }
    }
    if (write) {
        out[o] = 0;
        memcpy(expr, out, o + 1);
    }
    return true;
}
static bool containsIdentifier(const char *expr, const char *name) {
    size_t n = strlen(name);
    while (*expr) {
        if ((*expr >= 'a' && *expr <= 'z') || (*expr >= 'A' && *expr <= 'Z')) {
            const char *start = expr++;
            while (isIdChar(*expr))
                ++expr;
            if (size_t(expr - start) == n && !memcmp(start, name, n))
                return true;
        } else
            ++expr;
    }
    return false;
}
bool Book::renameRule(unsigned at, const char *name, const char *unit, double step, uint8_t stepMode) {
    if (at >= count || (unit && strlen(unit) >= sizeof rule[0].unit))
        return false;
    Rule &r = rule[at];
    if (name && *name && strcmp(name, r.name)) {
        if (!identifier(name) || find(name) >= 0)
            return false;
        for (int c = 0; c < width; c++)
            if (!strcmp(column[c], name))
                return false;
        // A rename must not capture a local function/calculus variable or
        // turn an existing SI suffix into an implicit reference. Strip
        // descriptors are not expression bytecode and cannot be rewritten
        // blindly (including script paths).
        for (unsigned i = 0; i < count; ++i) {
            Kind k = rule[i].kind();
            if (k == Strip && containsIdentifier(rule[i].expr, r.name))
                return false;
            if (k == Fn || k == Calc || k == Assert || k == Column) {
                if (containsIdentifier(rule[i].expr, name))
                    return false;
                if (k == Fn && (!strcmp(name, "x") || (rule[i].aux == 2 && !strcmp(name, "y"))))
                    return false;
            }
        }
        char oldName[12];
        copy(oldName, r.name);
        if (r.kind() != Note && r.kind() != Check && r.kind() != Reference && r.kind() != Section) {
            for (int pass = 0; pass < 2; pass++) {
                for (int i = 0; i < count; i++) {
                    auto k = rule[i].kind();
                    if (k == Note || k == Check || k == Reference || k == Section || k == Strip ||
                        k == Matrix)
                        continue;
                    if (k == Fn && (!strcmp(oldName, "x") ||
                                    (rule[i].aux == 2 && !strcmp(oldName, "y"))))
                        continue;
                    if (!replaceIdent(rule[i].expr, oldName, name, pass != 0))
                        return false;
                }
            }
        }
        copy(r.name, name);
    }
    if (unit && !copy(r.unit, unit))
        return false;
    if (isfinite(step) && step > 0)
        r.step = step;
    if (stepMode <= Step125)
        r.stepMode = stepMode;
    change();
    return true;
}
// A cold edit may use one shallow shadow of the Book on the heap. Its owned
// attachments are borrowed, not freed; preflight edits only touch rule/cursor
// state. A compile error restores the original Program (including its rule
// dependency graph) before returning. No partially renamed rule is live.
bool renameRuleChecked(Book &b, Program &p, unsigned at, const char *name, const char *unit,
                       double step, uint8_t stepMode) {
    auto *trial = static_cast<Book *>(malloc(sizeof(Book)));
    if (!trial)
        return false;
    memcpy(trial, &b, sizeof(Book));
    bool ok = trial->renameRule(at, name, unit, step, stepMode);
    if (ok) {
        ok = p.compile(*trial) == nullptr;
        if (ok)
            memcpy(&b, trial, sizeof(Book));
        else
            p.compile(b);
    }
    free(trial);
    return ok;
}
bool deleteRuleChecked(Book &b, Program &p, unsigned at) {
    if (at >= b.count || b.count <= 1)
        return false;
    const uint64_t bit = uint64_t(1) << at;
    for (unsigned i = 0; i < b.count; ++i) {
        if (i != at && (p.deps[i] & bit))
            return false;
        if (i != at && b.rule[i].kind() == Strip &&
            containsIdentifier(b.rule[i].expr, b.rule[at].name))
            return false;
    }
    auto *trial = static_cast<Book *>(malloc(sizeof(Book)));
    if (!trial)
        return false;
    memcpy(trial, &b, sizeof(Book));
    // deleteRule remaps case watches and releases matrix slots. Keep those
    // real attachments untouched until the trial expression graph passes.
    trial->caseTable = nullptr;
    trial->matPool = nullptr;
    trial->assertLabels = nullptr; // borrowed attachment, real deletion only after compile
    bool ok = trial->deleteRule(at) && p.compile(*trial) == nullptr;
    if (ok) {
        b.deleteRule(at);
        b.rules = trial->rules;
    } else
        p.compile(b);
    free(trial);
    return ok;
}
bool Book::setParamBounds(unsigned at, double lo, double hi) {
    if (at >= count || rule[at].kind() != Param)
        return false;
    if (isfinite(lo) && isfinite(hi) && hi < lo)
        return false;
    if (!isfinite(lo) && !isfinite(hi)) {
        rule[at].flags &= uint8_t(~FlagHasBounds);
        rule[at].aux = 0;
        return true;
    }
    unsigned slot = (rule[at].flags & FlagHasBounds) && rule[at].aux >= 1 && rule[at].aux <= MaxCaseParams
                        ? unsigned(rule[at].aux - 1)
                        : MaxCaseParams;
    if (slot == MaxCaseParams) {
        if (!ensureBounds())
            return false;
        bool used[MaxCaseParams] = {};
        for (int i = 0; i < count; i++)
            if ((rule[i].flags & FlagHasBounds) && rule[i].aux >= 1 && rule[i].aux <= MaxCaseParams)
                used[rule[i].aux - 1] = true;
        for (unsigned j = 0; j < MaxCaseParams; j++)
            if (!used[j]) {
                slot = j;
                break;
            }
        if (slot == MaxCaseParams)
            return false;
    } else if (!ensureBounds())
        return false;
    bounds[slot] = {lo, hi};
    rule[at].aux = uint8_t(slot + 1);
    rule[at].flags |= FlagHasBounds;
    return true;
}
bool Book::getParamBounds(unsigned at, double &lo, double &hi) const {
    lo = hi = NAN;
    if (at >= count || !bounds || !(rule[at].flags & FlagHasBounds))
        return false;
    if (rule[at].aux < 1 || rule[at].aux > MaxCaseParams)
        return false;
    lo = bounds[rule[at].aux - 1].lo;
    hi = bounds[rule[at].aux - 1].hi;
    return isfinite(lo) || isfinite(hi);
}
bool Book::isHiddenByFold(unsigned idx) const {
    if (idx >= count || rule[idx].kind() == Section)
        return false;
    for (int i = int(idx) - 1; i >= 0; i--) {
        if (rule[i].kind() == Section)
            return rule[i].folded();
    }
    return false;
}
void Book::toggleFold(unsigned secIdx) {
    if (secIdx >= count || rule[secIdx].kind() != Section)
        return;
    bool f = !rule[secIdx].folded();
    rule[secIdx].setFolded(f);
    if (f)
        foldMask[secIdx / 8] |= uint8_t(1u << (secIdx % 8));
    else
        foldMask[secIdx / 8] &= uint8_t(~(1u << (secIdx % 8)));
}
void Book::sectionRollup(unsigned secIdx, unsigned &children, unsigned &checksDone,
                         unsigned &checksTotal) const {
    children = checksDone = checksTotal = 0;
    if (secIdx >= count || rule[secIdx].kind() != Section)
        return;
    for (unsigned i = secIdx + 1; i < count; i++) {
        if (rule[i].kind() == Section)
            break;
        children++;
        if (rule[i].kind() == Check) {
            checksTotal++;
            if (rule[i].value != 0 && isfinite(rule[i].value))
                checksDone++;
        }
    }
}
bool Book::deleteCase(unsigned idx) {
    if (!caseTable || idx >= caseTable->count)
        return false;
    for (unsigned i = idx + 1; i < caseTable->count; i++)
        caseTable->items[i - 1] = caseTable->items[i];
    caseTable->count--;
    caseTable->items[caseTable->count] = {};
    const uint32_t prev = revision++;
    for (unsigned i = 0; i < caseTable->count; ++i)
        if (caseTable->items[i].revision == prev)
            caseTable->items[i].revision = revision;
    edited = 1;
    return true;
}
bool Book::renameCase(unsigned idx, const char *name) {
    if (!caseTable || idx >= caseTable->count || !name || !*name)
        return false;
    for (unsigned i = 0; i < caseTable->count; i++)
        if (i != idx && !strcmp(caseTable->items[i].name, name))
            return false;
    if (!copy(caseTable->items[idx].name, name))
        return false;
    const uint32_t prev = revision++;
    for (unsigned i = 0; i < caseTable->count; ++i)
        if (caseTable->items[i].revision == prev)
            caseTable->items[i].revision = revision;
    edited = 1;
    return true;
}
int Book::allocMatrix(uint8_t r, uint8_t c, uint8_t linkSlot) {
    if (!r || !c || r > MaxMatDim || c > MaxMatDim || linkSlot > 9)
        return -1;
    if (!ensureMats())
        return -1;
    for (unsigned i = 0; i < MaxMats; i++) {
        if (!(matPool->usedMask & (1u << i))) {
            matPool->usedMask |= uint8_t(1u << i);
            auto &m = matPool->items[i];
            memset(&m, 0, sizeof m);
            m.rows = r;
            m.cols = c;
            m.slot = linkSlot;
            for (unsigned d = 0; d < r && d < c; d++)
                m.values[d * c + d] = 1.0;
            return int(i);
        }
    }
    return -1;
}
InlineMatrix *Book::matrixAt(unsigned ruleIdx) {
    if (ruleIdx >= count || rule[ruleIdx].kind() != Matrix || !matPool)
        return nullptr;
    unsigned idx = rule[ruleIdx].aux;
    return idx < MaxMats && (matPool->usedMask & (1u << idx)) ? &matPool->items[idx] : nullptr;
}
const InlineMatrix *Book::matrixAt(unsigned ruleIdx) const {
    if (ruleIdx >= count || rule[ruleIdx].kind() != Matrix || !matPool)
        return nullptr;
    unsigned idx = rule[ruleIdx].aux;
    return idx < MaxMats && (matPool->usedMask & (1u << idx)) ? &matPool->items[idx] : nullptr;
}
size_t Book::serializedBytes() const {
    // DHS2 tagged binary layout (see SheetCodec.cpp):
    // fixed header + rules + optional bounds + cases + mats + extra + rows.
    size_t sz = 4 + 4 * 4 + 24 + 60 + 64 + 12 + sizeof(Cursor) + sizeof(Fit) + MaxCols * 22 + 8 +
                count * sizeof(Rule) + rows * (2 + 1 + MaxCols * sizeof(double)) + total;
    if (bounds)
        sz += 4 + MaxCaseParams * sizeof(ParamBounds);
    if (caseTable && caseTable->count)
        sz += 4 + MaxCaseWatch + caseTable->count * sizeof(CaseSnapshot);
    if (matPool && matPool->usedMask) {
        unsigned nm = 0;
        for (unsigned i = 0; i < MaxMats; i++)
            if (matPool->usedMask & (1u << i))
                nm++;
        sz += 4 + nm * (4 + MaxMatDim * MaxMatDim * sizeof(double));
    }
    unsigned n=0;
    const size_t bytes=labelBytes(&n);
    if (n) sz+=4+2*n+bytes;
    return sz;
}
uint32_t fingerprint(const Book &b) {
    uint32_t h = 2166136261u;
    auto mix = [&](unsigned v) { h = (h ^ v) * 16777619u; };
    auto str = [&](const char *s) {
        while (*s)
            mix(uint8_t(*s++));
        mix(0);
    };
    mix(b.angle);
    mix(b.source);
    mix(b.width);
    for (int i = 0; i < b.width; i++) {
        str(b.column[i]);
        str(b.unit[i]);
    }
    for (int i = 0; i < b.count; i++) {
        auto &r = b.rule[i];
        mix(r.kindRaw);
        mix(r.stepMode);
        mix(r.aux);
        str(r.name);
        str(r.expr);
        str(r.unit);
        for (unsigned j = 0; j < sizeof(double); j++)
            mix(reinterpret_cast<const uint8_t *>(&r.step)[j]);
    }
    return h;
}
} // namespace sheet
