#include "applications/user/calc/CalcSession.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

using namespace datum_session;

static void test_envelope_and_primitives() {
    uint8_t buf[512];
    memset(buf, 0xCC, sizeof(buf));
    assert(encodeEnvelopeHeader(buf, sizeof(buf), 0x0007U, AppId::Plot3D, 2U));

    Writer w{buf, sizeof(buf), 12U, false};
    size_t off = 0;
    assert(w.beginTag(Tag::CalcDraft, off));
    assert(w.putU8(0x05U));
    assert(w.putI16(-123));
    assert(w.putU32(0x12345678U));
    assert(w.putU64(0x1122334455667788ULL));
    assert(w.putF64(3.141592653589793));
    assert(w.putStr8("sin(x)+1", 64));
    assert(w.putStr16("print('hello')", 1024));
    assert(w.endTag(off));
    assert(!w.overflow);

    // Append an unknown future tag (0x0F) and another known tag after it.
    const uint8_t future[4] = {0xDE, 0xAD, 0xBE, 0xEF};
    assert(w.writeTag(static_cast<Tag>(0x0F), future, 4));

    Plot3DState p3{};
    p3.flags = 0x09U; // wire + trace
    p3.span = 8;
    p3.savedSpan = 4;
    p3.demo = -1;
    p3.azimuth = 17;
    p3.elevation = 4;
    p3.zoom = 6;
    p3.col = 7;
    p3.row = 19;
    strcpy(p3.expr, "x^2+y^2");
    strcpy(p3.savedUser, "cos(x*y)");
    assert(encodePlot3D(w, p3));
    assert(!w.overflow);

    uint16_t flags = 0;
    AppId app = AppId::Desktop;
    uint8_t sub = 0;
    assert(parseEnvelopeHeader(buf, w.pos, flags, app, sub));
    assert(flags == 0x0007U);
    assert(app == AppId::Plot3D);
    assert(sub == 2U);

    // Find CalcDraft
    const uint8_t *val = nullptr;
    uint16_t vlen = 0;
    assert(findTagInEnvelope(buf, w.pos, Tag::CalcDraft, val, vlen));
    Reader r{val, vlen, 0};
    uint8_t u8 = 0;
    int16_t i16 = 0;
    uint32_t u32 = 0;
    uint64_t u64 = 0;
    double f64 = 0.0;
    char s8[32]{}, s16[64]{};
    assert(r.getU8(u8) && u8 == 0x05U);
    assert(r.getI16(i16) && i16 == -123);
    assert(r.getU32(u32) && u32 == 0x12345678U);
    assert(r.getU64(u64) && u64 == 0x1122334455667788ULL);
    assert(r.getF64(f64) && fabs(f64 - 3.141592653589793) < 1e-15);
    assert(r.getStr8(s8, sizeof(s8)) && strcmp(s8, "sin(x)+1") == 0);
    assert(r.getStr16(s16, sizeof(s16)) && strcmp(s16, "print('hello')") == 0);
    assert(r.pos == r.len);

    // Find Plot3DState across the unknown future tag!
    assert(findTagInEnvelope(buf, w.pos, Tag::Plot3DState, val, vlen));
    Reader r3{val, vlen, 0};
    Plot3DState out3{};
    assert(decodePlot3D(r3, out3));
    assert(out3.flags == p3.flags);
    assert(out3.span == 8 && out3.savedSpan == 4 && out3.demo == -1);
    assert(out3.azimuth == 17 && out3.elevation == 4 && out3.zoom == 6);
    assert(out3.col == 7 && out3.row == 19);
    assert(strcmp(out3.expr, "x^2+y^2") == 0);
    assert(strcmp(out3.savedUser, "cos(x*y)") == 0);

    // Missing tag returns false cleanly
    assert(!findTagInEnvelope(buf, w.pos, Tag::PythonState, val, vlen));
}

static void test_corrupt_and_overflow_guards() {
    uint8_t small[16]{};
    assert(encodeEnvelopeHeader(small, sizeof(small), 0, AppId::Calc, 0));
    Writer w{small, sizeof(small), 12U, false};
    // Too little room for a 10-byte tag
    const uint8_t big[10]{};
    assert(!w.writeTag(Tag::CalcDraft, big, 10));
    assert(w.overflow);

    // Corrupt magic rejected
    small[0] = 'X';
    uint16_t flags = 0; AppId app = AppId::Desktop; uint8_t sub = 0;
    assert(!parseEnvelopeHeader(small, sizeof(small), flags, app, sub));

    // Out-of-range AppId rejected
    small[0] = 'S'; small[6] = 99;
    assert(!parseEnvelopeHeader(small, sizeof(small), flags, app, sub));

    // Truncated TLV length rejected
    uint8_t trunc[20]{};
    assert(encodeEnvelopeHeader(trunc, sizeof(trunc), 0, AppId::Calc, 0));
    trunc[12] = uint8_t(Tag::Plot3DState);
    trunc[13] = 50; trunc[14] = 0; // claims 50 bytes, only 5 remain
    const uint8_t *val = nullptr; uint16_t vlen = 0;
    assert(!findTagInEnvelope(trunc, sizeof(trunc), Tag::Plot3DState, val, vlen));

    // Invalid Plot3D fields sanitized cleanly on decode
    uint8_t p3buf[128]{};
    Writer wp{p3buf, sizeof(p3buf), 0, false};
    Plot3DState bad{};
    bad.span = 99; bad.elevation = 99; bad.zoom = 99; bad.col = 99; bad.row = 99;
    strcpy(bad.expr, "x*y");
    assert(encodePlot3D(wp, bad));
    Reader rp{p3buf + 3, wp.pos - 3, 0};
    Plot3DState clean{};
    assert(decodePlot3D(rp, clean));
    assert(clean.span == 4 && clean.elevation == 2 && clean.zoom == 4);
    assert(clean.col == 12 && clean.row == 12 && strcmp(clean.expr, "x*y") == 0);
}

int main() {
    test_envelope_and_primitives();
    test_corrupt_and_overflow_guards();
    printf("test_datum_session: ALL PASS\n");
    return 0;
}
