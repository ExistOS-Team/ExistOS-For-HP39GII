#include "SheetExpr.h"
#include "../calc/CalcCenteredMoments.h"
#include <stdlib.h>
namespace sheet {
static void checkAggStamp(AggCache &cache, const Book &b) {
    if (cache.rev != b.dataRev || cache.rows != b.rows) {
        cache.rev = b.dataRev;
        cache.rows = b.rows;
        cache.validCols = 0;
        cache.medianCols = 0;
        cache.fitPairKey = 0;
        cache.fitValid = false;
    }
}
// Missing observations and explicitly excluded rows may be skipped.
 // A computed formula failure or stale engine result is NOT missing data:
 // refuse the statistic rather than silently change its sample population.
static bool sampleValue(Program *p, const Book &b, uint8_t colRef, unsigned row, double &out) {
    if (colRef < MaxCols) {
        out = b.cellAt(row, colRef);
        return true;
    }
    unsigned slot = colRef & 0x7fu;
    if (!p || slot >= b.count || b.rule[slot].kind() != Column)
        return false;
    Value v = p->evalRange(b, p->begin[slot], p->begin[slot + 1], row, 0.0, 0.0);
    out = v.n;
    return v.usable() || v.state == Missing;
}
// Select the central order statistic without sorting the entire sample.
// Three-way partition handles repeated values in one pass. A fixed partition
// budget caps adversarial work; the fallback heapsort is O(n log n).
static void siftDown(double *a, unsigned root, unsigned n) {
    while (root < n / 2) {
        unsigned child = 2 * root + 1;
        if (child + 1 < n && a[child] < a[child + 1])
            ++child;
        if (!(a[root] < a[child]))
            break;
        double z = a[root]; a[root] = a[child]; a[child] = z;
        root = child;
    }
}
static double rankedZero(double value, unsigned rank, unsigned negative, const uint8_t *zeroSigns) {
    // V5 sorted equal values stably. Preserve signed-zero order, which may
    // be observable in atan2(), without requiring a stable full sort.
    if (value != 0.) return value;
    unsigned z = rank - negative;
    return (zeroSigns[z / 8] >> (z % 8)) & 1u ? -0.0 : 0.0;
}
static double sampleMedian(double *a, unsigned n, unsigned negative, const uint8_t *zeroSigns) {
    if (!n) return NAN;
    unsigned lo = 0, hi = n, target = n / 2;
    for (unsigned budget = 12; hi - lo > 1; --budget) {
        if (!budget) {
            // All entries outside [lo,hi) are already partitioned around
            // target; only this surviving interval needs sorting.
            double *b = a + lo;
            unsigned count = hi - lo;
            for (unsigned i = count / 2; i;) siftDown(b, --i, count);
            for (unsigned i = count - 1; i; --i) {
                double z = b[i]; b[i] = b[0]; b[0] = z;
                siftDown(b, 0, i);
            }
            break;
        }
        double pivot = a[lo + (hi - lo) / 2];
        unsigned left = lo, cursor = lo, right = hi;
        while (cursor < right) {
            double v = a[cursor];
            if (v < pivot) {
                a[cursor++] = a[left];
                a[left++] = v;
            } else if (v > pivot) {
                a[cursor] = a[--right];
                a[right] = v;
            } else
                ++cursor;
        }
        if (target < left) hi = left;
        else if (target >= right) lo = right;
        else break;
    }
    double upper = rankedZero(a[target], target, negative, zeroSigns);
    if (n & 1u) return upper;
    // Partition guarantees that the maximum of the lower partition is
    // exactly the second central order statistic.
    double lower = a[0];
    for (unsigned i = 1; i < target; ++i)
        if (a[i] > lower) lower = a[i];
    lower = rankedZero(lower, target - 1, negative, zeroSigns);
    // Preserve the original rounding for finite sums, including subnormals
    // and signed zero. Two finite same-sign extreme values can overflow
    // their intermediate sum even though their median must be finite.
    double sum = lower + upper;
    return isfinite(sum) ? 0.5 * sum : 0.5 * lower + 0.5 * upper;
}
static bool columnMedian(Program *p, const Book &b, unsigned col, double &median) {
    median = NAN;
    if (!b.rows || (col < MaxCols && col >= b.width)) return true;
    auto *vals = static_cast<double *>(malloc(sizeof(double) * b.rows));
    if (!vals) return false; // do not mark cache ready after temporary OOM
    unsigned n = 0, negative = 0, zeros = 0;
    uint8_t zeroSigns[Rows / 8] = {};
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN;
        if (!sampleValue(p, b, uint8_t(col), r, x)) {
            free(vals);
            return false;
        }
        if (!isfinite(x)) continue;
        vals[n++] = x;
        uint64_t bits;
        static_assert(sizeof bits == sizeof x, "binary64 worksheet values");
        memcpy(&bits, &x, sizeof bits);
        if ((bits << 1) == 0) {
            if (bits >> 63) zeroSigns[zeros / 8] |= uint8_t(1u << (zeros % 8));
            ++zeros;
        } else if (bits >> 63) ++negative;
    }
    median = sampleMedian(vals, n, negative, zeroSigns);
    free(vals);
    return true;
}
static bool computeColStats(Program *p, const Book &b, uint8_t colRef, double &cnt,
                            double &sum, double &mean, double &stdev, double &mn, double &mx, double &ua) {
    unsigned n = 0;
    calc_stats::Sum raw;
    bool overflow = false;
    mn = mx = NAN;
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN;
        if (!sampleValue(p,b,colRef,r,x)) return false;
        if (!isfinite(x)) continue;
        if (!overflow && !raw.addChecked(x)) overflow = true;
        if (!n || x < mn) mn = x;
        if (!n || x > mx) mx = x;
        ++n;
    }
    cnt = double(n);
    sum = 0;
    mean = stdev = ua = NAN;
    if (!n) return true;
    // Share Data/Chance's centered moments. Exact power-of-two normalization
    // prevents overflow/underflow while preserving close measured spacings.
    int e = 0;
    frexp(fmax(fabs(mn),fabs(mx)),&e);
    const double center = calc_stats::midpoint(ldexp(mn,-e),ldexp(mx,-e));
    calc_stats::CenteredMoments moments;
    calc_stats::Sum normalized;
    overflow |= !isfinite(raw.get());
    if (!overflow) {
        sum = raw.get();
        mean = sum/n;
    }
    if (n == 1) return true;
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN;
        if (!sampleValue(p,b,colRef,r,x)) return false;
        if (!isfinite(x)) continue;
        const double scaled = ldexp(x,-e);
        moments.addDeviation(scaled-center);
        if (overflow) normalized.add(scaled);
    }
    if (overflow) {
        sum = ldexp(normalized.get(),e);
        mean = ldexp(normalized.get()/n,e);
    }
    moments.center(n);
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN;
        if (!sampleValue(p,b,colRef,r,x)) return false;
        if (isfinite(x)) moments.addSquare(ldexp(x,-e)-center);
    }
    const double sd = moments.sd(n);
    stdev = ldexp(sd,e);
    ua = ldexp(sd/sqrt(double(n)),e);
    return true;
}
void ensureColAgg(AggCache &cache, const Book &b, unsigned col) {
    if (col >= MaxCols)
        return;
    checkAggStamp(cache, b);
    uint8_t bit = uint8_t(1u << col);
    if (cache.validCols & bit)
        return;
    if (col >= b.width) {
        cache.count[col] = 0;
        cache.sum[col] = 0;
        cache.mean[col] = cache.stdev[col] = cache.minv[col] = cache.maxv[col] = cache.med[col] =
            cache.ua[col] = NAN;
        cache.validCols |= bit;
        return;
    }
    computeColStats(nullptr, b, uint8_t(col), cache.count[col], cache.sum[col], cache.mean[col],
                    cache.stdev[col], cache.minv[col], cache.maxv[col], cache.ua[col]);
    cache.validCols |= bit;
}
static bool computePairStats(Program *p, const Book &b, uint8_t c1, uint8_t c2, double &slope,
                             double &intercept, double &r2, double &rmse, double &corr) {
    slope = intercept = r2 = rmse = corr = NAN;
    // Scale each coordinate by an exact power of two before centering;
    // unlike raw Welford, subtraction preserves the spacing of nearby
    // large measurements and cannot overflow across opposite signs.
    unsigned n = 0;
    double x0 = 0, y0 = 0, xmax = 0, ymax = 0;
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN, y = NAN;
        if (!sampleValue(p, b, c1, r, x) || !sampleValue(p, b, c2, r, y)) return false;
        if (!isfinite(x) || !isfinite(y)) continue;
        if (!n++) { x0 = x; y0 = y; }
        xmax = fmax(xmax, fabs(x));
        ymax = fmax(ymax, fabs(y));
    }
    if (n < 2 || xmax == 0) return false;
    int ex = 0, ey = 0;
    frexp(xmax, &ex);
    frexp(ymax, &ey);
    x0 = ldexp(x0, -ex);
    y0 = ldexp(y0, -ey);
    unsigned used = 0;
    double mx = 0, my = 0, sxx = 0, syy = 0, sxy = 0;
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN, y = NAN;
        if (!sampleValue(p, b, c1, r, x) || !sampleValue(p, b, c2, r, y)) return false;
        if (!isfinite(x) || !isfinite(y)) continue;
        x = ldexp(x, -ex) - x0;
        y = ldexp(y, -ey) - y0;
        ++used;
        double dx = x - mx, dy = y - my;
        mx += dx / used;
        my += dy / used;
        sxx += dx * (x - mx);
        syy += dy * (y - my);
        sxy += dx * (y - my);
    }
    if (used != n || !(sxx > 0) || !isfinite(sxx) || !isfinite(syy) || !isfinite(sxy)) return false;
    const double scaledSlope = sxy / sxx;
    slope = ldexp(scaledSlope, ey - ex);
    intercept = ldexp((y0 + my) - scaledSlope * (x0 + mx), ey);
    if (!isfinite(slope) || !isfinite(intercept)) return false;
    // Evaluate actual residuals; syy - slope*sxy catastrophically cancels
    // for fits with small but scientifically meaningful residuals.
    double sse = 0;
    for (unsigned r = 0; r < b.rows; ++r) {
        if (b.excludedAt(r)) continue;
        double x = NAN, y = NAN;
        if (!sampleValue(p, b, c1, r, x) || !sampleValue(p, b, c2, r, y)) return false;
        if (!isfinite(x) || !isfinite(y)) continue;
        const double e = (ldexp(y, -ey) - y0 - my) - scaledSlope * (ldexp(x, -ex) - x0 - mx);
        sse += e * e;
    }
    if (syy > 0) {
        // Taking roots separately avoids under/overflow of sxx*syy.
        corr = fmax(-1.0, fmin(1.0, (sxy / sqrt(sxx)) / sqrt(syy)));
        r2 = fmax(0.0, fmin(1.0, 1.0 - sse / syy));
    } else {
        corr = NAN;
        r2 = 1.0;
    }
    rmse = ldexp(sqrt(sse / double(n)), ey);
    return isfinite(rmse);
}
void ensurePairAgg(AggCache &cache, const Book &b, unsigned xc, unsigned yc) {
    if (xc >= MaxCols || yc >= MaxCols)
        return;
    checkAggStamp(cache, b);
    uint8_t key = uint8_t(((xc << 4) | yc) | 0x80u);
    if (cache.fitPairKey == key)
        return;
    cache.fitPairKey = key;
    if (xc >= b.width || yc >= b.width) {
        cache.fitValid = false;
        cache.slope = cache.intercept = cache.r2 = cache.rmse = cache.corr = NAN;
        return;
    }
    cache.fitValid = computePairStats(nullptr, b, uint8_t(xc), uint8_t(yc), cache.slope, cache.intercept,
                                      cache.r2, cache.rmse, cache.corr);
}
// Compute the same complete, correctly centered reduction once, then keep
// only the results already requested by compiled specs. Nothing is resident
// beyond the existing evaluator batch; no table copy and no rounding change.
// A successful shallow scan cannot certify that a different nested traversal
// would fit the old rangeDepth budget. Prefetched slots therefore remain
// separate from the actually used aggregate results.
static void rememberGroup(Program &p, bool pair, uint8_t c1, uint8_t c2,
                          const double *values, unsigned count) {
    if (p.rangeDepth) return;
    for (unsigned i = 0; i < p.aggCount; ++i) {
        const auto &spec = p.aggs[i];
        const uint16_t bit = uint16_t(1u << i);
        if ((p.aggReady | p.aggPrefetched) & bit) continue;
        if (bool(spec.pair) != pair || spec.c1 != c1 || spec.c2 != c2 ||
            spec.op >= count || (!pair && spec.op == AggMed)) continue;
        const double result = values[spec.op];
        p.aggValue[i] = result;
        p.aggPrefetched |= bit;
        if (isfinite(result)) p.aggGood |= bit;
        else p.aggGood &= ~bit;
    }
}
bool evalAggCol(Program &p, const Book &b, uint8_t op, uint8_t colRef, unsigned row, double &out) {
    (void)row;
    out = NAN;
    if (colRef < MaxCols) {
        if (op == AggMed) {
            checkAggStamp(p.agg, b);
            const uint8_t bit = uint8_t(1u << colRef);
            if (!(p.agg.medianCols & bit)) {
                if (!columnMedian(nullptr, b, colRef, p.agg.med[colRef])) return false;
                p.agg.medianCols |= bit;
            }
            out = p.agg.med[colRef];
            return isfinite(out);
        }
        ensureColAgg(p.agg, b, colRef);
        switch (op) {
        case AggCount:
            out = p.agg.count[colRef];
            return true;
        case AggSum:
            out = p.agg.sum[colRef];
            return true;
        case AggMean:
            out = p.agg.mean[colRef];
            break;
        case AggStdev:
            out = p.agg.stdev[colRef];
            break;
        case AggMinc:
            out = p.agg.minv[colRef];
            break;
        case AggMaxc:
            out = p.agg.maxv[colRef];
            break;
        case AggUA:
            out = p.agg.ua[colRef];
            break;
        default:
            return false;
        }
        return isfinite(out);
    }
    if (op == AggMed) return columnMedian(&p, b, colRef, out) && isfinite(out);
    double stats[8]{};
    if (op >= 8 || !computeColStats(&p, b, colRef, stats[AggCount], stats[AggSum], stats[AggMean],
                                    stats[AggStdev], stats[AggMinc], stats[AggMaxc], stats[AggUA]))
        return false;
    rememberGroup(p, false, colRef, 0, stats, 8);
    out = stats[op];
    return isfinite(out);
}
bool evalAggPair(Program &p, const Book &b, uint8_t op, uint8_t c1, uint8_t c2, unsigned row, double &out) {
    (void)row;
    out = NAN;
    if (c1 < MaxCols && c2 < MaxCols) {
        ensurePairAgg(p.agg, b, c1, c2);
        if (!p.agg.fitValid)
            return false;
        switch (op) {
        case AggSlope:
            out = p.agg.slope;
            break;
        case AggIntercept:
            out = p.agg.intercept;
            break;
        case AggR2:
            out = p.agg.r2;
            break;
        case AggRmse:
            out = p.agg.rmse;
            break;
        case AggCorr:
            out = p.agg.corr;
            break;
        default:
            return false;
        }
        return isfinite(out);
    }
    double stats[5]{};
    if (op >= 5 || !computePairStats(&p, b, c1, c2, stats[AggSlope], stats[AggIntercept],
                                    stats[AggR2], stats[AggRmse], stats[AggCorr]))
        return false;
    rememberGroup(p, true, c1, c2, stats, 5);
    out = stats[op];
    return isfinite(out);
}
unsigned sensitivityTop4(Book &b, Program &p, int outSlot, unsigned row, SensItem (&top)[4]) {
    memset(top, 0, sizeof(top));
    if (outSlot < 0 || outSlot >= b.count || p.external[outSlot])
        return 0;
    p.update(b, row);
    Value base = p.values[outSlot];
    if (!base.usable() || !isfinite(base.n))
        return 0;
    unsigned found = 0;
    for (int i = 0; i < b.count; i++) {
        auto &r = b.rule[i];
        if (r.kind() != Param || !isfinite(r.value))
            continue;
        if (!(p.deps[outSlot] & (uint64_t(1) << i))) {
            // Check transitive dependency via simple test: evaluate only if changed or always probe small count.
        }
        double old = r.value;
        double delta = fabs(old) > 0 ? 0.01 * fabs(old) : (r.step > 0 ? r.step : 1e-3);
        r.value = old + delta;
        p.update(b, row);
        Value vp = p.values[outSlot];
        r.value = old - delta;
        p.update(b, row);
        Value vm = p.values[outSlot];
        r.value = old;
        if (!vp.usable() || !vm.usable())
            continue;
        double dAbs = 0.5 * (vp.n - vm.n);
        if (fabs(dAbs) <= 0.0)
            continue;
        double elast = (old != 0.0 && base.n != 0.0) ? (dAbs / delta) * (old / base.n) : dAbs;
        if (!isfinite(elast))
            continue;
        SensItem cand{uint8_t(i), elast, dAbs};
        double score = fabs(elast);
        unsigned pos = found < 4 ? found++ : 4;
        while (pos > 0 && fabs(top[pos - 1].elasticity) < score) {
            if (pos < 4)
                top[pos] = top[pos - 1];
            pos--;
        }
        if (pos < 4)
            top[pos] = cand;
    }
    p.update(b, row);
    return found;
}
bool captureCase(Book &b, Program &p, const char *name, const uint8_t (&watchSlots)[MaxCaseWatch],
                 unsigned watchCount, unsigned row) {
    if (!name || !identifier(name) || !b.ensureCases())
        return false;
    auto &ct = *b.caseTable;
    if (ct.count >= MaxCases)
        return false;
    for (unsigned i = 0; i < ct.count; ++i)
        if (!strcmp(ct.items[i].name, name))
            return false; // never overwrite an existing snapshot implicitly
    unsigned paramCount = 0;
    for (unsigned i = 0; i < b.count; ++i)
        if (b.rule[i].kind() == Param)
            ++paramCount;
    if (paramCount > MaxCaseParams)
        return false;
    // A case table owns one shared output mapping. Changing the mapping for a
    // new capture used to relabel older output numbers under the wrong names.
    uint8_t mapping[MaxCaseWatch];
    memcpy(mapping, ct.watchSlot, sizeof mapping);
    for (unsigned w = 0; w < watchCount && w < MaxCaseWatch; ++w) {
        if (watchSlots[w] >= b.count)
            continue;
        unsigned j = 0;
        for (; j < MaxCaseWatch && mapping[j] != watchSlots[w]; ++j) {}
        if (j == MaxCaseWatch) {
            for (j = 0; j < MaxCaseWatch && mapping[j] != 255; ++j) {}
            if (j == MaxCaseWatch)
                return false;
            mapping[j] = watchSlots[w];
        }
    }
    p.update(b, row);
    // New slots in a shared mapping must not reinterpret zero-initialized
    // historical outputs. Existing matching outputs remain intact.
    for (unsigned w = 0; w < MaxCaseWatch; ++w) {
        if (ct.watchSlot[w] != mapping[w])
            for (unsigned k = 0; k < ct.count; ++k)
                ct.items[k].outputs[w] = NAN;
        ct.watchSlot[w] = mapping[w];
    }
    CaseSnapshot &cs = ct.items[ct.count++];
    memset(&cs, 0, sizeof(cs));
    copy(cs.name, name);
    cs.rules = fingerprint(b);
    cs.revision = b.revision;
    unsigned pOrd = 0;
    for (unsigned i = 0; i < b.count && pOrd < MaxCaseParams; i++) {
        if (b.rule[i].kind() != Param)
            continue;
        cs.params[pOrd] = b.rule[i].value;
        cs.paramMask |= uint16_t(1u << pOrd);
        pOrd++;
    }
    for (unsigned w = 0; w < MaxCaseWatch; w++) {
        if (mapping[w] < b.count) {
            cs.watchCount = uint8_t(w + 1);
            Value v = p.values[mapping[w]];
            cs.outputs[w] = v.usable() ? v.n : NAN;
        } else
            cs.outputs[w] = NAN;
    }
    unsigned aOrd = 0;
    bool failed = false, unknown = false, rowScoped = false;
    for (unsigned i = 0; i < b.count; ++i) {
        if (b.rule[i].kind() != Assert) continue;
        ++aOrd;
        rowScoped |= p.rowDependent[i];
        const Value v = p.values[i];
        if (v.state == Limit && isfinite(v.n)) failed = true;
        else if (v.state != OK || !isfinite(v.n)) unknown = true;
    }
    const CaseVerdict verdict = !aOrd ? CaseNoChecks : failed ? CaseFail : unknown ? CaseUnknown : CasePass;
    cs.setVerdict(verdict, rowScoped && row < b.rows ? b.ids[row] : 0);
    // Old R5 readers may only inspect the first eight bits. Never allow
    // rollback to interpret an actually failed/incomplete capture as PASS.
    if (verdict == CasePass)
        cs.passMask = uint8_t((1u << (aOrd < 8 ? aOrd : 8)) - 1u);
    return true;
}
bool caseApplicable(const Book &b, unsigned caseIdx) {
    if (!b.caseTable || caseIdx >= b.caseTable->count)
        return false;
    const CaseSnapshot &cs = b.caseTable->items[caseIdx];
    // Snapshot masks refer to parameter ordinals. After a structural edit a
    // mismatched fingerprint is not evidence of the same parameter identity.
    if (!cs.rules || cs.rules != fingerprint(b) || !cs.paramMask)
        return false;
    unsigned ord = 0;
    uint16_t seen = 0;
    for (unsigned i = 0; i < b.count && ord < MaxCaseParams; ++i) {
        if (b.rule[i].kind() != Param)
            continue;
        uint16_t bit = uint16_t(1u << ord);
        if (cs.paramMask & bit) {
            const double v = cs.params[ord];
            if (!isfinite(v) || clampParam(b, i, v) != v)
                return false;
            seen |= bit;
        }
        ++ord;
    }
    return seen == cs.paramMask;
}
bool applyCase(Book &b, unsigned caseIdx) {
    if (!caseApplicable(b, caseIdx))
        return false;
    const CaseSnapshot &cs = b.caseTable->items[caseIdx];
    unsigned pOrd = 0;
    for (unsigned i = 0; i < b.count && pOrd < MaxCaseParams; i++) {
        if (b.rule[i].kind() != Param)
            continue;
        if (cs.paramMask & (1u << pOrd))
            b.rule[i].value = cs.params[pOrd];
        pOrd++;
    }
    b.change(false);
    return true;
}
} // namespace sheet
