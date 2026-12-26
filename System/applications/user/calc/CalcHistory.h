#pragma once

#include "CalcEngine.h"
#include <string.h>

// Store two NUL-terminated strings back-to-back. Scalar alternates keep
// their original 63-byte-per-field policy. opt34 used the remaining card
// for a live matrix; opt35 reads that view from the Eval mailbox instead.
// The old packing limit is still exercised in the host ABI regression.
struct CalcHistoryText {
    static_assert(2 * CALC_CONVERSION_MAX <= CALC_OUT_MAX, "overlapping representations");
    char result[CALC_OUT_MAX];

    bool setResult(const char *text, const char *other, bool live_matrix=false) {
        size_t n = strlen(text);
        if (n >= sizeof(result)) return false;
        memcpy(result, text, n + 1);
        if (n + 1 < sizeof(result)) {
            char *alt = result + n + 1;
            size_t len = other ? strlen(other) : 0;
            if (len && len < sizeof(result)-n-1 &&
                (live_matrix || (n < CALC_CONVERSION_MAX && len < CALC_CONVERSION_MAX)))
                memcpy(alt, other, len + 1);
            else alt[0] = '\0';
        }
        return true;
    }

    const char *alternate() const {
        const size_t next = strlen(result) + 1;
        return next < sizeof(result) ? result + next : "";
    }

    // An ephemeral view, never a swap of the serialized fields. Restored
    // history and retired results cannot become the current answer again.
    enum class View : uint8_t { Archived, Original, Other };
    const char *shown(View v) const { return v==View::Other ? alternate() : result; }
    bool toggle(View &v) const {
        if (v==View::Archived || !*alternate()) return false;
        v=v==View::Original ? View::Other : View::Original;
        return true;
    }
};

// Moving slot numbers instead of the entries keeps full-history appends and
// deletions within one short index array. Logical order is oldest to newest.
template<class Entry, unsigned Capacity>
class CalcHistory {
    static_assert(Capacity > 0 && Capacity <= 256, "invalid history capacity");
    Entry items[Capacity];
    uint8_t order[Capacity];

public:
    CalcHistory() {
        for (unsigned i = 0; i < Capacity; ++i) order[i] = (uint8_t)i;
    }

    Entry &operator[](unsigned i) { return items[order[i]]; }
    const Entry &operator[](unsigned i) const { return items[order[i]]; }

    // Search stored inputs as literal bytes, newest first or immediately
    // before the focused card. Wrap once. Only the caller's scratch changes.
    // A linear prefix table bounds a miss even for 20 long repeated strings.
    int findInput(unsigned count, int focus, const char *text, unsigned length,
                  char *scratch, unsigned room) const {
        if (!count || count > Capacity || focus < -1 || focus >= int(count) ||
            !text || !scratch || !length || length > room || length > 255 ||
            length >= CALC_EXPR_MAX) return -1;
        unsigned char *skip = reinterpret_cast<unsigned char *>(scratch);
        skip[0] = 0;
        unsigned n = 0;
        for (unsigned i = 1; i < length; ++i) {
            while (n && text[n] != text[i]) n = skip[n - 1];
            if (text[n] == text[i]) ++n;
            skip[i] = static_cast<unsigned char>(n);
        }
        unsigned index = focus < 0 ? count : unsigned(focus);
        for (unsigned left = count; left; --left) {
            if (!index) index = count;
            const char *input = (*this)[--index].expr;
            n = 0;
            for (unsigned i = 0; i < CALC_EXPR_MAX && input[i]; ++i) {
                while (n && text[n] != input[i]) n = skip[n - 1];
                if (text[n] == input[i] && ++n == length) return int(index);
            }
        }
        return -1;
    }

    void erase(unsigned i, unsigned count) {
        if (i >= count || count > Capacity) return;
        uint8_t slot = order[i];
        if (i + 1 < count) memmove(order + i, order + i + 1, count - i - 1);
        order[count - 1] = slot;
    }
};

// A logical ring of Bytes text bytes. Its small buffer also makes the one
// live crossing record contiguous after the larger arena has been allocated.
// Within a live interval of <=Bytes there are no aliased positions. Middle
// deletion shifts only later live text (in order) and repairs the pointers.
struct CalcPackedText {
    const char *expr, *result, *alt;
    uint16_t start, bytes;
    using View=CalcHistoryText::View;
    const char *alternate() const { return alt; }
    const char *shown(View v) const { return v==View::Other ? alt : result; }
    bool toggle(View &v) const {
        if (v==View::Archived || !*alt) return false;
        v=v==View::Original ? View::Other : View::Original;
        return true;
    }
};
template<class Entry, unsigned Capacity, unsigned Bytes>
class CalcPackedHistory {
    static constexpr unsigned Max=CALC_EXPR_MAX+CALC_OUT_MAX;
    static_assert(Bytes>=Max && Bytes<65536, "bounded text ring");
    CalcHistory<Entry,Capacity> cards;
    // A short history lives here without allocating the full ring. Once promoted,
    // the same bytes hold the single live record straddling Bytes -> 0. There
    // cannot be two such records in an interval containing <= Bytes live bytes.
    // Large mode thus needs Bytes (not Bytes+Max) additional heap bytes.
    char small[Max];
    char *arena=nullptr;
    char *at(unsigned pos,unsigned n) {
        return !arena ? small+pos : pos+n>Bytes ? small : arena+pos;
    }
    static void relocate(Entry &e,char *p,unsigned dest) {
        const unsigned r=unsigned(e.result-e.expr);
        const unsigned a=*e.alt ? unsigned(e.alt-e.expr) : 0;
        memmove(p,e.expr,e.bytes);
        e.start=uint16_t(dest);e.expr=p;e.result=p+r;
        if(a)e.alt=p+a;
    }
    uint16_t next=0, used=0;

    static uint16_t advance(unsigned pos,unsigned size) {
        const unsigned end=pos+size;
        return uint16_t(end>=Bytes ? end-Bytes : end);
    }

public:
    CalcPackedHistory() = default;
    CalcPackedHistory(const CalcPackedHistory &) = delete;
    CalcPackedHistory &operator=(const CalcPackedHistory &) = delete;
    ~CalcPackedHistory(){free(arena);}
    Entry &operator[](unsigned i) { return cards[i]; }
    const Entry &operator[](unsigned i) const { return cards[i]; }
    void clear() { if(arena){free(arena);arena=nullptr;}next=used=0; }
    unsigned occupied() const { return used; }

    int findInput(unsigned count,int focus,const char *q,unsigned n,char *scratch,unsigned room) const {
        return cards.findInput(count,focus,q,n,scratch,room);
    }

    // Keep the original limits on an expression and both scalar results.
    // The caller still owns the status for an oversized main result.
    struct Fields {
        size_t expr, result, alt; // includes NUL; alt=0 if omitted
        size_t size() const { return expr+result+alt; }
    };
    static Fields fields(const char *expr,const char *result,const char *alt) {
        size_t n=strlen(expr)+1, m=strlen(result)+1;
        if (n>CALC_EXPR_MAX) n=CALC_EXPR_MAX;
        const size_t a=alt && m<=CALC_CONVERSION_MAX ? strlen(alt)+1 : 0;
        return {n,m,a>1 && a<=CALC_CONVERSION_MAX ? a : 0};
    }
    // Preflight before evicting or retiring any previous card. Source views
    // owned by this ring must not be submitted as append arguments.
    bool prepare(unsigned count,Fields f) {
        if (arena || next+f.size()<=Max) return true;
        char *dst=small;
        if (used+f.size()>Max) {
            dst=static_cast<char*>(malloc(Bytes));
            if (!dst) return false; // all old offsets and bytes remain valid
            arena=dst;
        }
        unsigned pos=0;
        for(unsigned i=0;i<count;++i) {
            auto &e=cards[i];relocate(e,dst+pos,pos);pos+=e.bytes;
        }
        next=uint16_t(pos);
        return true;
    }
    bool fits(unsigned count,Fields f) const { return count<Capacity && f.size()<=Bytes-used; }

    // Call prepare() before policy eviction, then append only after fits().
    Entry &append(unsigned count,const char *expr,const char *result,const char *alt,Fields f) {
        auto &e=cards[count];
        char *p=at(next,f.size());
        e.start=next; e.bytes=uint16_t(f.size());
        e.expr=p;
        memcpy(p,expr,f.expr-1); p[f.expr-1]=0; p+=f.expr;
        e.result=p;
        memcpy(p,result,f.result); p+=f.result;
        e.alt=f.alt ? p : "";
        if (f.alt) memcpy(p,alt,f.alt);
        next=advance(next,e.bytes);
        used+=e.bytes;
        return e;
    }

    void erase(unsigned i,unsigned count) {
        if(i>=count || count>Capacity)return;
        const auto &removed=cards[i];
        unsigned dest=removed.start;
        used-=removed.bytes;
        if (i) {
            for(unsigned j=i+1;j<count;++j){
                auto &e=cards[j];
                // When closing a gap a new crossing record cannot precede
                // the old crossing record in this forward, logical-order copy.
                relocate(e,at(dest,e.bytes),dest);
                dest=advance(dest,e.bytes);
            }
            next=dest;
        }
        if(count==1)clear();
        cards.erase(i,count);
    }
};

// Reject the whole insertion on overflow. A prefix of a decimal number or
// expression can be valid on its own and yield a silently different answer.
static inline bool insertCalcText(char *buf, size_t cap, int &len, int &cursor,
                                  const char *text, int cursor_back) {
    size_t n = strlen(text);
    if (!n || len < 0 || (size_t)len >= cap || n >= cap - (size_t)len) return false;
    if (cursor < 0) cursor = 0;
    if (cursor > len) cursor = len;
    memmove(buf + cursor + n, buf + cursor, (size_t)(len - cursor + 1));
    memcpy(buf + cursor, text, n);
    len += (int)n;
    cursor += (int)n - cursor_back;
    if (cursor < 0) cursor = 0;
    if (cursor > len) cursor = len;
    return true;
}
