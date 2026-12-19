#pragma once
#include <stdint.h>
#include <stddef.h>

// Explicit UI-only prefix for UTF-8 labels beginning with ASCII.
// Raw application text viewers opt in through draw_utf8 instead.
#define UI_UTF8_MARK "\x1f"

inline bool UIFontIsLabel(const char *s) {
    return s && ((unsigned char)*s >= 0x80U || *s == '\x1f');
}
inline const char *UIFontLabelStart(const char *s) {
    return *s == '\x1f' ? s+1 : s;
}

#ifdef EXISTOS_UI_ZH
// p must point to a NUL-terminated string, or [p,end) if end is supplied.
// Failed/incomplete encodings consume one byte, never swallow ASCII.
inline uint32_t UIFontNext(const char *&p, const char *end=nullptr) {
    if (p==end || !*p) return 0;
    const unsigned first=(unsigned char)*p++;
    if (first < 128) return first;
    int n;
    uint32_t value, minimum;
    if (first>=0xc2 && first<=0xdf) { n=1; value=first&31; minimum=0x80; }
    else if (first>=0xe0 && first<=0xef) {
        // Most UI labels are composed of these three-byte atoms. Decode
        // two consecutive bytes directly; a failed atom still advances
        // only past the lead, and never reads past a NUL or a supplied end.
        if (p==end) return 0xfffd;
        const unsigned a=(unsigned char)p[0];
        if ((a&0xc0)!=0x80) return 0xfffd;
        if (p+1==end) return 0xfffd;
        const unsigned b=(unsigned char)p[1];
        if ((b&0xc0)!=0x80 ||
            (first==0xe0 && a<0xa0) || (first==0xed && a>=0xa0))
            return 0xfffd;
        p+=2;
        return (first<<12)+(a<<6)+b-0xe2080U;
    }
    else if (first>=0xf0 && first<=0xf4) { n=3; value=first&7; minimum=0x10000; }
    else return 0xfffd;
    const char *q=p;
    for (int i=0;i<n;++i) {
        if (q==end || ((unsigned char)*q&0xc0)!=0x80) return 0xfffd;
        value=(value<<6)|((unsigned char)*q++&63);
    }
    if (value<minimum || value>0x10ffff || (value>=0xd800 && value<=0xdfff)) return 0xfffd;
    p=q;
    return value;
}
inline int UIFontAdvance(uint32_t cp, uint8_t size=12) {
    return cp>=128 ? 12 : size==16 ? 8 : 6;
}
inline unsigned UIFontRow(const uint8_t *glyph, unsigned row) {
    if (!glyph) return row==0 || row==11 ? 0xfff : 0x801;
    const uint8_t *b=glyph+(row>>1)*3;
    return row & 1 ? ((unsigned)(b[1]&15)<<8)|b[2] : ((unsigned)b[0]<<4)|(b[1]>>4);
}
// Read-only data; not a filesystem or cache access.
const uint8_t *UIFontCoreGlyph(uint32_t cp);
// Stop at the first atom beyond limit; a result greater than limit means overflow.
int UIFontMeasure(const char *s, uint8_t size=12, unsigned limit=0x7ffffff0U);
#endif
