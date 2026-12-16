#pragma once
#include "Measures.h"

namespace study {
enum class Op : uint8_t { None, And, Or, Xor, Add, Sub, Mul, Div };
enum class Pad : uint8_t { Main, Hex, Ops };

// Fixed width register. All operations below are unsigned and explicit, even
// when the view is signed. Inputs are checked; operations wrap at bit width.
struct Word {
    uint64_t value, lhs;
    uint8_t width, row;
    Op pending;
    Pad pad;
    bool signedView, fresh, negZero, rhs;
    uint64_t mask() const { return width==64 ? UINT64_MAX : (UINT64_C(1)<<width)-1; }
    uint64_t sign() const { return UINT64_C(1)<<(width-1); }
    bool negative(uint64_t n) const { return signedView && (n&sign()); }
    uint64_t magnitude(uint64_t n) const { return negative(n) ? -n & mask() : n; }
    unsigned radix() const { return row==0 ? 10 : row==1 ? 16 : row==2 ? 8 : 2; }
    void widthNext() {
        if (width==64) width=8;
        else {
            if (negative(value)) value|=~mask();
            width*=2;
        }
        value&=mask(); fresh=true; negZero=false;
    }
    Error digit(unsigned d) {
        const unsigned base=radix();
        if (d>=base) return Error::Digit;
        const bool neg=row==0 && signedView && !fresh && (negative(value)||negZero);
        const uint64_t x=fresh ? 0 : neg ? magnitude(value) : value;
        const uint64_t cap=row==0 && signedView ? sign()-!neg : mask();
        if (x>(cap-d)/base) return Error::Width;
        const uint64_t y=x*base+d;
        value=neg ? -y & mask() : y;
        fresh=false; negZero=neg && y==0; rhs=pending!=Op::None;
        return Error::None;
    }
    void erase() {
        if (fresh) { value=0; negZero=false; rhs=pending!=Op::None; return; }
        const bool neg=row==0 && negative(value);
        const uint64_t x=(neg ? magnitude(value) : value)/radix();
        value=neg ? -x & mask() : x;
        negZero=neg && x==0;
    }
    // A unary operation belongs to the current operand only. Shifts operate
    // one bit at a time; signed >> fills with the original sign bit.
    Error unary(char op) {
        if (op=='-' && row==0 && signedView && (!value || (pending!=Op::None && !rhs))) {
            value=0; negZero=fresh || !negZero;
            fresh=false; rhs=pending!=Op::None;
            return Error::None;
        }
        if (pending!=Op::None && !rhs) return Error::Operand;
        if (op=='-') value=-value;
        if (op=='~') value=~value;
        if (op=='<') value<<=1;
        if (op=='>') value=(value>>1) | (negative(value) ? sign() : 0);
        value&=mask(); fresh=op!='-'; negZero=false;
        return Error::None;
    }
    Error finish() {
        if (pending==Op::None) return Error::None;
        if (!rhs) return Error::Operand;
        uint64_t v;
        switch (pending) {
        case Op::And: v=lhs & value; break;
        case Op::Or:  v=lhs | value; break;
        case Op::Xor: v=lhs ^ value; break;
        case Op::Add: v=lhs + value; break;
        case Op::Sub: v=lhs - value; break;
        case Op::Mul: v=lhs * value; break;
        case Op::Div:
            if (!value) return Error::Undefined;
            // Handle INT_MIN / -1 in magnitudes; result wraps like +,-,*.
            v=magnitude(lhs)/magnitude(value);
            if (negative(lhs)!=negative(value)) v=-v;
            break;
        default: return Error::Input;
        }
        value=v&mask(); fresh=true; negZero=false; pending=Op::None; rhs=false;
        return Error::None;
    }
    Error queue(Op o) {
        if (o==Op::None) return Error::Input;
        if (pending!=Op::None && rhs) {
            const Error e=finish();
            if (e!=Error::None) return e;
        }
        pending=o; lhs=value; fresh=true; negZero=false; rhs=false;
        return Error::None;
    }
    void cancel() {
        if (pending!=Op::None) value=lhs;
        pending=Op::None; rhs=false; fresh=true; negZero=false;
    }
    template<size_t N> void text(unsigned i,char (&buf)[N]) const {
        static_assert(N>=65,"64-bit literal plus NUL");
        const unsigned shift=i==1 ? 4 : i==2 ? 3 : 1;
        uint64_t v=i ? value : magnitude(value);
        unsigned p=0;
        if (i==0 && (negative(value) || negZero)) buf[p++]='-';
        const unsigned start=p;
        do {
            const unsigned d=i ? unsigned(v & ((1u<<shift)-1)) : unsigned(v%10);
            buf[p++]=char(d<10 ? '0'+d : 'A'+d-10);
            if (i) v>>=shift;
            else v/=10;
        } while (v || (i && p*shift<width));
        buf[p]=0;
        for (unsigned a=start,b=p-1;a<b;++a,--b) {
            const char x=buf[a];buf[a]=buf[b];buf[b]=x;
        }
    }
};
} // namespace study
