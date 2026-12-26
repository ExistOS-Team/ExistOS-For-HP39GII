#pragma once
#include "Measures.h"

namespace study {
enum class Op : uint8_t { None, And, Or, Xor, Add, Sub, Mul, Div };
enum class Pad : uint8_t { Main, Hex, Field, Float, FloatHex, Uart, Timer };
struct Float32 {
    static_assert(sizeof(float)==4&&FLT_RADIX==2&&FLT_MANT_DIG==24&&FLT_MAX_EXP==128,"IEEE binary32");
    uint32_t bits;
    unsigned sign()const{return bits>>31;}
    unsigned exponent()const{return (bits>>23)&255;}
    uint32_t fraction()const{return bits&0x7fffff;}
    bool finite()const{return exponent()!=255;}
    bool zero()const{return exponent()==0&&!fraction();}
    bool subnormal()const{return exponent()==0&&fraction();}
    bool nan()const{return exponent()==255&&fraction();}
    bool inf()const{return exponent()==255&&!fraction();}
    double value()const{float f;memcpy(&f,&bits,4);return double(f);}
    static bool encode(const char *text,Float32 &out){double d;if(!parseDecimal(text,d))return false;float f=static_cast<float>(d);uint32_t b;memcpy(&b,&f,4);Float32 q{b};if(!q.finite())return false;out=q;return true;}
    void reverse(){bits=(bits<<24)|((bits&0xff00u)<<8)|((bits>>8)&0xff00u)|(bits>>24);}
};

// Fixed width register. All operations below are unsigned and explicit, even
// when the view is signed. Inputs are checked; operations wrap at bit width.
struct Word {
    uint64_t value;
    union { uint64_t lhs; uint64_t fieldValue; uint32_t floatBits; };
    struct FieldEdit {uint8_t high,low,focus;};
    struct FloatEdit {bool hex,valid;};
    union {FieldEdit field; FloatEdit fp;};
    uint8_t width, row;
    Op pending;
    Pad pad;
    bool signedView, fresh, negZero, rhs;
    uint64_t mask() const { return width==64 ? UINT64_MAX : (UINT64_C(1)<<width)-1; }
    static uint64_t fieldMask(unsigned hi,unsigned lo) {
        const unsigned n=hi-lo+1;
        return n==64?UINT64_MAX:(UINT64_C(1)<<n)-1;
    }
    bool readField(unsigned hi,unsigned lo,uint64_t &out)const {
        if(lo>hi||hi>=width)return false;
        out=(value>>lo)&fieldMask(hi,lo);return true;
    }
    bool writeField(unsigned hi,unsigned lo,uint64_t n) {
        if(lo>hi||hi>=width)return false;
        const uint64_t m=fieldMask(hi,lo);
        if(n>m)return false;
        value=(value&~(m<<lo))|(n<<lo);
        return true;
    }
    bool reverseBytes() {
        if(pending!=Op::None)return false;
        uint64_t n=value,out=0;
        for(unsigned i=0;i<width/8;++i){out=(out<<8)|(n&255);n>>=8;}
        value=out;fresh=true;negZero=false;return true;
    }
    bool fieldBounds()const{return field.high<width&&field.low<=field.high;}
    uint64_t sign() const { return UINT64_C(1)<<(width-1); }
    bool negative(uint64_t n) const { return signedView && (n&sign()); }
    uint64_t magnitude(uint64_t n) const { return negative(n) ? -n & mask() : n; }
    unsigned radix() const { return row==0 ? 10 : row==1 ? 16 : row==2 ? 8 : 2; }
    // Detect only a destructive narrowing. Signed values that retain their
    // two's-complement value (e.g. -1) do not need a confirmation.
    bool widthLoses(unsigned n) const {
        if(n>=width||n==0)return false;
        const uint64_t lowMask=(UINT64_C(1)<<n)-1;
        uint64_t restored=value&lowMask;
        if(signedView&&(restored&(UINT64_C(1)<<(n-1))))restored|=~lowMask;
        return (restored&mask())!=value;
    }
    bool widthSet(unsigned n) {
        if((n!=8&&n!=16&&n!=32&&n!=64)||pending!=Op::None)return false;
        if(n>width&&negative(value))value|=~mask();
        width=uint8_t(n);value&=mask();fresh=true;negZero=false;return true;
    }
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
