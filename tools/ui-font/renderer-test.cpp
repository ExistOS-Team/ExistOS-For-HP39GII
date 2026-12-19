#define EXISTOS_UI_ZH 1
#define EXISTOS_UI_FONT_TEST 1
#define LCD_PIX_W 256
#define LCD_PIX_H 127
#include <assert.h>
#include <initializer_list>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
static void vPortFree(void *) {}
#include "../../System/graphics/UIFont.cpp"
#include "../../System/graphics/vgafont.c"

static uint8_t buffer[LCD_PIX_W*LCD_PIX_H/2], expected[sizeof buffer];
extern "C" uint8_t *SystemGetSharedUiBuffer() {return buffer;}
static void update(const uint8_t *, uint32_t l,uint32_t t,uint32_t r,uint32_t b) {
    assert(l<=r && t<=b && r<256 && b<127);
}
static const uint8_t extension[18]={0xAA,0xAA,0xAA,0xFF,0xF0,0x00,0x00,0xFF,0x00,0xF0,0x00,0xF0,0xFE,0x00,0xEF,0xAA,0x00,0xFF};
static const uint8_t *lookup(uint32_t cp) {assert(cp==0x10ffff); return extension;}
int main() {
    // Compare every BMP hit/miss, including empty pages and page sentinels.
    unsigned next=0;
    for (uint32_t cp=0;cp<=0xffff;++cp) {
        const bool present=next<kCoreGlyphs && ui_font_codepoints[next]==cp;
        const uint8_t *expected=present ? ui_font_rows[next++] : nullptr;
        assert(UIFontCoreGlyph(cp)==expected);
    }
    // Also exercise a future non-BMP core and the UC upper boundary.
    for (; next<kCoreGlyphs; ++next)
        assert(UIFontCoreGlyph(ui_font_codepoints[next])==ui_font_rows[next]);
    assert(!UIFontCoreGlyph(UINT32_MAX));
    {const char *s="A\xe4\xb8\xad\xf4\x8f\xbf\xbf";
     assert(UIFontNext(s)=='A' && UIFontNext(s)==0x4e2d && UIFontNext(s)==0x10ffff && !UIFontNext(s));}
    const char invalid[]={char(0xf0),char(0x8f),'x',char(0xed),char(0xa0),char(0x80), '\0'};
    const char *q=invalid;
    assert(UIFontNext(q)==0xfffd && UIFontNext(q)==0xfffd && UIFontNext(q)=='x');
    assert(UIFontNext(q)==0xfffd && UIFontNext(q)==0xfffd && UIFontNext(q)==0xfffd && !UIFontNext(q));
    const char bounded[]={char(0xe5),char(0xa5)};
    q=bounded;
    assert(UIFontNext(q,bounded+2)==0xfffd && UIFontNext(q,bounded+2)==0xfffd && !UIFontNext(q,bounded+2));
    UI_Display d(256,127,update);
    assert(d.hasBuffer());
    assert(d.measure_text_px("Language",8)==48);
    assert(d.measure_text_px(UI_UTF8_MARK "A\xe4\xb8\xad" "B",8)==24);
    const uint32_t c[]={0x10ffff,0x4e2d,0xfffd};
    const char *const labels[]={"\xf4\x8f\xbf\xbf","\xe4\xb8\xad","\xef\xbf\xbd"};
    unsigned cases=0;
    for (unsigned id=0;id<3;++id) for(int sz : {8,12,16})
    for(int x=-2;x<15;++x) for(int y=-1;y<8;++y)
    for(int bg : {-1,0x90}) {
        memset(buffer,0x2c,sizeof buffer); memcpy(expected,buffer,sizeof buffer);
        d.setClip(3,2,21,15);
        d.draw_utf8(x,y,12,(uint8_t)sz,0x50,(int16_t)bg,labels[id],false,id==0 ? lookup : nullptr);
        const int yy=bg==-1 && sz==8 && y>=0 && y<2 ? 0 : y+(sz-12)/2;
        auto bits=id==0 ? extension : UIFontCoreGlyph(c[id]);
        const int from=bg!=-1 && sz==16 ? y : yy;
        const int until=bg!=-1 && sz==16 ? y+16 : yy+12;
        for(int rr=from;rr<until;++rr) for(int i=0;i<12;++i) {
            const int xx=x+i, j=rr-yy;
            if (xx<3 || xx>21 || rr<2 || rr>15) continue;
            if (bg!=-1 && sz==8 && (rr<y || rr>=y+8)) continue;
            const int color=j>=0 && j<12 && (UIFontRow(bits,j)&(0x800U>>i)) ? 0x50 : bg;
            if (color==-1) continue;
            auto &b=expected[(xx>>1)+rr*128];
            b=(xx&1) ? ((b&0xf0)|(color>>4)) : ((b&0x0f)|color);
        }
        assert(memcmp(expected,buffer,sizeof buffer)==0);
        ++cases;
    }
    d.resetClip();
    // A transparent Han glyph at the logical top used to lose its first
    // two pixels. Its 12px top-anchored envelope now keeps those rows.
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_raw(0,0,8,0,-1,"\xe4\xb8\xad");
    memcpy(expected,buffer,sizeof buffer);
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_raw(0,0,12,0,-1,"\xe4\xb8\xad");
    assert(memcmp(expected,buffer,sizeof buffer)==0);
    // 30px has space for one complete Han glyph plus ellipsis, never a partial second Han.
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_clipped(1,4,30,12,0,-1,"\xe4\xb8\xad\xe4\xb8\xad\xe4\xb8\xad");
    memcpy(expected,buffer,sizeof buffer);
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_raw(1,4,12,0,-1,"\xe4\xb8\xad");
    d.draw_text_raw(13,4,12,0,-1,"...");
    assert(memcmp(expected,buffer,sizeof buffer)==0);
    // The centered overflow path must remain left-aligned exactly like the
    // clipped path. The early stop is a width predicate, not a glyph limit.
    assert(UIFontMeasure("0123456789",12,20)==21);
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_centered(1,4,30,12,0,-1,"\xe4\xb8\xad\xe4\xb8\xad\xe4\xb8\xad");
    assert(memcmp(expected,buffer,sizeof buffer)==0);
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_centered(1,4,30,12,0,-1,UI_UTF8_MARK "A\xe4\xb8\xad");
    memcpy(expected,buffer,sizeof buffer);
    memset(buffer,0xff,sizeof buffer);
    d.draw_text_raw(7,4,12,0,-1,UI_UTF8_MARK "A\xe4\xb8\xad");
    assert(memcmp(expected,buffer,sizeof buffer)==0);
    printf("PASS Unicode bounds, compact clipping, dirty bounds and %u 4bpp pixel-oracle cases\n", cases);
}
