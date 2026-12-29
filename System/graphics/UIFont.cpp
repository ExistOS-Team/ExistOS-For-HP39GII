// SPDX-License-Identifier: GPL-3.0-or-later
#include "UIFont.h"

#ifdef EXISTOS_UI_ZH
#include "UIFontData.inc"
#ifndef EXISTOS_UI_FONT_TEST
#include "FreeRTOS.h"
#include "task.h"
#include "sys_llapi.h"
#endif
#include "SystemUI.h"
#include "UICore.h"

namespace {
#include "UIFontHot.inc"
constexpr unsigned kCoreGlyphs=sizeof(ui_font_codepoints)/sizeof(ui_font_codepoints[0]);
constexpr bool kBmpCore=sizeof(ui_font_codepoints[0])==2;
static_assert(kCoreGlyphs==sizeof(ui_font_rows)/sizeof(ui_font_rows[0]), "Glyph table mismatch");

template<unsigned N>
struct GlyphPageIndex {
    // Offset of the first entry on each high-byte page (and one sentinel).
    // The sorted low bytes replace the old 16-bit array, not a second copy.
    uint16_t start[257]={};
    uint8_t low[N]={};
    uint16_t slot[N]={};
    constexpr GlyphPageIndex() {
        static_assert(N<UINT16_MAX, "BMP glyph offsets do not fit");
        unsigned i=0;
        for (unsigned page=0; page<256; ++page) {
            start[page]=i;
            while (i<N && ui_font_codepoints[i]>>8==page) {
                low[i]=uint8_t(ui_font_codepoints[i]);
                ++i;
            }
        }
        start[256]=i;
        for (i=0;i<N;++i)slot[i]=UINT16_MAX;
        unsigned slotCount=0;
        for (const auto cp:kFrontOrder) {
            unsigned l=0,r=N;
            while(l<r) {
                const unsigned m=l+(r-l)/2;
                if(ui_font_codepoints[m]<cp)l=m+1;else r=m;
            }
            if(l<N&&ui_font_codepoints[l]==cp&&slot[l]==UINT16_MAX)slot[l]=slotCount++;
        }
        for(i=0;i<N;++i)if(slot[i]==UINT16_MAX)slot[i]=slotCount++;
    }
};
constexpr GlyphPageIndex<kBmpCore ? kCoreGlyphs : 1> kPages;

// One immutable copy of the native rows plus the sorted lookup index.
// Moving commonly co-used bitmaps to the front reduces sparse ROM reads,
// with no RAM glyph cache and no change to codepoint lookup or outlines.
struct NativeRows {
    uint8_t bytes[kCoreGlyphs][18]={};
    constexpr NativeRows() {
        if constexpr (kBmpCore)
            for(unsigned i=0;i<kCoreGlyphs;++i)
                for(unsigned j=0;j<18;++j)bytes[kPages.slot[i]][j]=ui_font_rows[i][j];
    }
};
alignas(4) constexpr NativeRows kNativeRows;

}

const uint8_t *UIFontCoreGlyph(uint32_t cp) {
    // Indexing is read-only: no cache state, no heap and no disk touches.
    // A future font with supplementary-plane glyphs keeps the wide path.
    unsigned lo, hi;
    if (kBmpCore) {
        if (cp>0xffffU) return nullptr;
        const unsigned page=cp>>8;
        lo=kPages.start[page];
        hi=kPages.start[page+1];
        const unsigned end=hi, key=cp&255U;
        while (lo<hi) {
            const unsigned mid=lo+((hi-lo)>>1);
            if (kPages.low[mid]<key) lo=mid+1;
            else hi=mid;
        }
        return lo<end && kPages.low[lo]==key ? kNativeRows.bytes[kPages.slot[lo]] : nullptr;
    }
    lo=0;
    hi=kCoreGlyphs;
    while (lo<hi) {
        const unsigned mid=lo+((hi-lo)>>1);
        if (ui_font_codepoints[mid]<cp) lo=mid+1;
        else hi=mid;
    }
    return lo<kCoreGlyphs && ui_font_codepoints[lo]==cp ? ui_font_rows[lo] : nullptr;
}

int UIFontMeasure(const char *s, uint8_t size, unsigned limit) {
    unsigned width=0;
    if (!s) return 0;
    const unsigned advance=size==16 ? 8 : 6;
    // Width is a property of the input atom, not its numeric code point.
    // ASCII and the common 3-byte BMP range can be measured without
    // decoding twice. E0/ED, malformed and truncated sequences follow
    // exactly the same replacement-and-advance rule as drawing.
    while (unsigned c=static_cast<unsigned char>(*s)) {
        if (c<128) { ++s; width+=advance; }
        else {
            if (c>=0xe1 && c<=0xec && (static_cast<unsigned char>(s[1])&0xc0)==0x80 &&
                (static_cast<unsigned char>(s[2])&0xc0)==0x80) s+=3;
            else (void)UIFontNext(s);
            width+=12;
        }
        if (width>limit) return int(limit+1);
    }
    return (int)width;
}
#ifdef __arm__
__attribute__((target("arm"),optimize("O2")))
#endif
void UI_Display::draw_ui_glyph(int x, int y, uint8_t fg, int16_t bg, const uint8_t *g) {
    if (x>clip_x1 || y>clip_y1 || x<clip_x0-11 || y<clip_y0-11) return;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    // Fully visible transparent glyph: brush only the covered nibbles
    // in up to three aligned words. Reuse the ASCII 6px-to-4bpp masks;
    // the core and external pack still use the same 18-byte bitmap.
    if (bg==-1 && g && x>=clip_x0 && x<=clip_x1-11 &&
        y>=clip_y0 && y<=clip_y1-11 && !(disp_stride&3) &&
        !(reinterpret_cast<uintptr_t>(disp_buf)&3)) {
        const PixelWord *tab=textMasks(x&1);
        const unsigned sh=unsigned(x&6)*4, back=32-sh;
        const auto fullInk=pack_pair(fg)*UINT32_C(0x01010101);
        auto *q=disp_buf+y*disp_stride+(x>>3)*4;
        // A complete 12 px glyph beginning at word positions 0..4 covers
        // exactly two backed words. Blend those directly, even when one mask
        // is empty. No third word, per-row empty-mask branches or single-pixel
        // clipping in this common case. Other alignments keep the guarded path.
        if ((x&7)<=4) {
            auto pair=[=](uint8_t *dst,unsigned bits) {
                if (!bits) return;
                const PixelWord a=tab[bits>>6], b=tab[bits&63];
                const PixelWord lo=a|(b<<24), hi=b>>8;
                PixelWord *row=reinterpret_cast<PixelWord *>(dst);
                row[0]^=(row[0]^fullInk)&(lo<<sh);
                row[1]^=(row[1]^fullInk)&((hi<<sh)|((lo>>1)>>(back-1)));
            };
            for (unsigned i=0;i<6;++i,g+=3) {
                pair(q,(unsigned(g[0])<<4)|(g[1]>>4)); q+=disp_stride;
                pair(q,(unsigned(g[1]&15)<<8)|g[2]);
                if (i!=5) q+=disp_stride;
            }
            clippedDamage(x,y,x+11,y+11);return;
        }
        auto blend=[=](uint8_t *dst,unsigned bits) {
            if (!bits) return;
            const PixelWord a=tab[bits>>6], b=tab[bits&63];
            const PixelWord lo=a|(b<<24), hi=b>>8;
            auto op=[=](unsigned off,PixelWord m) {
                if (m) {
                    auto &v=*reinterpret_cast<PixelWord *>(dst+off);
                    v^=(v^fullInk)&m;
                }
            };
            // ARM/C++ do not share the language semantics of a shift by
            // 32. Masked carry never accesses a fourth or off-row word.
            const auto carry=[=](PixelWord v) { return (v>>1)>>(back-1); };
            op(0,lo<<sh); op(4,(hi<<sh)|carry(lo)); op(8,carry(hi));
        };
        for (unsigned i=0;i<6;++i,g+=3) {
            const unsigned a=(unsigned(g[0])<<4)|(g[1]>>4);
            const unsigned b=(unsigned(g[1]&15)<<8)|g[2];
            blend(q,a); q+=disp_stride;
            blend(q,b);
            if (i!=5) q+=disp_stride;
        }
        clippedDamage(x,y,x+11,y+11);
        return;
    }
#endif
    const int l=x<clip_x0 ? clip_x0 : x;
    const int r=x+11>clip_x1 ? clip_x1 : x+11;
    const int top=y<clip_y0 ? clip_y0 : y;
    const int bottom=y+11>clip_y1 ? clip_y1 : y+11;
    if (l>r || top>bottom) return;
    // Peel odd left / even right pixels once. Interior byte stores cannot
    // affect neighbours, including a transparent glyph at odd coordinates.
    static const uint8_t masks[4] = {0, 15, 240, 255};
    const uint8_t ink=pack_pair(fg), paper=pack_pair((uint8_t)bg);
    const int pair0=(l+1)&~1;
    for (int j=top;j<=bottom;++j) {
        const unsigned bits=UIFontRow(g,(unsigned)(j-y));
        if (!bits && bg==-1) continue;
        if (l&1) {
            if (bits & (0x800U>>(l-x))) buf_set(l,j,fg);
            else if (bg!=-1) buf_set(l,j,(uint8_t)bg);
        }
        if (!(r&1)) {
            if (bits & (0x800U>>(r-x))) buf_set(r,j,fg);
            else if (bg!=-1) buf_set(r,j,(uint8_t)bg);
        }
        uint8_t *row=disp_buf+j*disp_stride;
        unsigned packed=bits<<(pair0-x);
        for (int i=pair0;i<r;i+=2,packed<<=2) {
            uint8_t m=masks[(packed>>10)&3U];
            if (bg==-1 && !m) continue;
            uint8_t &dst=row[i>>1];
            dst=(uint8_t)((ink&m)|((bg==-1 ? dst : paper)&~m));
        }
    }
    clippedDamage(l,top,r,bottom);
}

#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
// Two native Han glyphs make one 24px run. Only called after proving the
// entire run is visible and both glyph pointers belong to the core table.
// Merge the touching word once, not once for each half glyph.
#ifdef __arm__
__attribute__((target("arm"),optimize("O2"),noinline))
#endif
void UI_Display::drawHanPair(int x,int y,uint8_t fg,const uint8_t *a,const uint8_t *b) {
    const PixelWord *table=textMasks(x&1);
    const PixelWord ink=pack_pair(fg)*UINT32_C(0x01010101);
    const unsigned sh=unsigned(x&6)*4,back=31-sh;
    auto *dst=disp_buf+y*disp_stride+(x>>3)*4;
    const auto paint=[=](uint8_t *q,unsigned left,unsigned right) {
        if(!(left|right))return;
        const PixelWord m0=table[left>>6], m1=table[left&63];
        const PixelWord m2=table[right>>6],m3=table[right&63];
        const PixelWord p0=m0|(m1<<24),p1=(m1>>8)|(m2<<16),p2=(m2>>16)|(m3<<8);
        PixelWord *w=reinterpret_cast<PixelWord *>(q);
        w[0]^=(w[0]^ink)&(p0<<sh);
        w[1]^=(w[1]^ink)&((p1<<sh)|((p0>>1)>>back));
        w[2]^=(w[2]^ink)&((p2<<sh)|((p1>>1)>>back));
        const PixelWord carry=((m3>>24)<<sh)|((p2>>1)>>back);
        if(carry)w[3]^=(w[3]^ink)&carry;
    };
    for(unsigned i=0;i<6;++i,a+=3,b+=3) {
        paint(dst,(unsigned(a[0])<<4)|(a[1]>>4),(unsigned(b[0])<<4)|(b[1]>>4));
        dst+=disp_stride;
        paint(dst,(unsigned(a[1]&15)<<8)|a[2],(unsigned(b[1]&15)<<8)|b[2]);
        if(i!=5)dst+=disp_stride;
    }
    clippedDamage(x,y,x+23,y+11);
}
#endif

bool UI_Display::updateTaggedLabel12(int x,int y,int width,const char *old,const char *text) {
    if (!disp_buf || width<=0 || !old || !text || *old!='\x1f' || *text!='\x1f')
        return false;
    ++old; ++text;
    const char *from=nullptr;
    int left=0,right=0,a=0,b=0;
    bool sameColumns=true;
    // A matching prefix/suffix can remain in the framebuffer. Once a
    // glyph changes width, repaint the tail from the first difference:
    // later matching bytes need not line up to the same pixels.
    while (*old || *text) {
        const char *at=text;
        const uint32_t u=UIFontNext(old),v=UIFontNext(text);
        const int aw=u ? UIFontAdvance(u) : 0,bw=v ? UIFontAdvance(v) : 0;
        if (!from && u!=v) { from=at; left=b; }
        a+=aw; b+=bw;
        if (a>width || b>width) return false;
        sameColumns= sameColumns && aw==bw;
        if (from && (u!=v || !sameColumns)) right=a>b ? a : b;
    }
    if (!from) return true;
    beginFrame();
    fillBand(x+left,y,right-left,12,UI_COL_WHITE);
    draw_utf8(x+left,y,right-left,12,UI_COL_INK,-1,from,false);
    endFrame();
    return true;
}

void UI_Display::draw_utf8(int x, int y, int width, uint8_t size, uint8_t fg, int16_t bg,
                           const char *s, bool ellipsis, Utf8Lookup extension, bool centered) {
    if (!s || !disp_buf || width<=0 || x>clip_x1) return;
    const int adv=UIFontAdvance('A',size);
    const int dotWidth=3*adv;
    // Centering needs the full width up front. A left-aligned label does
    // not: while at least one complete glyph plus the ellipsis still fits,
    // its prefix is identical whether or not the eventual tail overflows.
    const int measured=centered ? UIFontMeasure(s,size,unsigned(width>0x7ffffff0 ? 0x7ffffff0 : width)) : 0;
    bool pending=!centered && ellipsis && width>=dotWidth;
    bool addDots=centered && ellipsis && width>=dotWidth && measured>width;
    if (centered && measured<=width) x+=(width-measured)/2;
    int left=width-(addDots ? dotWidth : 0);
    // A transparent mixed label anchored to the first physical scanline
    // must keep the whole 12px Han glyph. Negative positions are still
    // intentional scrolling/clipping; opaque 8px cells stay strictly 8px.
    const int gy=bg==-1 && size==8 && y>=0 && y<2 ? 0 : y+(int(size)-12)/2;
    // Transparent legacy 8px mixed labels use a 12px Han envelope. For an
    // opaque label the caller owns exactly one requested-height line.
    const int clipTop=clip_y0, clipBottom=clip_y1;
    if (bg!=-1 && size==8) {
        if (clip_y0<y) clip_y0=y;
        if (clip_y1>y+7) clip_y1=y+7;
        if (clip_y0>clip_y1) { clip_y0=clipTop; clip_y1=clipBottom; return; }
    }
    beginFrame();
    while (left>0 && x<=clip_x1 && *s) {
        if (pending && left<dotWidth+12) {
            // Test just the final few glyphs, before drawing into dot space.
            // Width is bounded and uses the original malformed-UTF8 rules.
            addDots=UIFontMeasure(s,size,unsigned(left))>left;
            pending=false;
            if (addDots && (left-=dotWidth)<=0) break;
        }
        const uint32_t cp=UIFontNext(s);
        const int dx=UIFontAdvance(cp,size);
        if (left<dx) break;
        if (cp>=32 && cp<=126) {
            int count=1;
            const int cap=(pending ? left-dotWidth : left)/adv;
            while (count<cap && (unsigned char)s[count-1]>=32 &&
                   (unsigned char)s[count-1]<=126) ++count;
            textSpan(x,y,adv,size,fg,bg,s-1,count);
            s+=count-1;
            x+=adv*count;
            left-=adv*count;
            continue;
        }
        if (cp<128) textSpan(x,y,adv,size,fg,bg,s-1,1);
        else if (x>=clip_x0-11) {
            const uint8_t *glyph=UIFontCoreGlyph(cp);
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
            if (glyph && bg==-1 && left-(pending?dotWidth:0)>=24 && x>=clip_x0 && x<=clip_x1-23 &&
                gy>=clip_y0 && gy<=clip_y1-11 && !(disp_stride&3) &&
                !(reinterpret_cast<uintptr_t>(disp_buf)&3) &&
                static_cast<unsigned char>(*s)>=128) {
                const char *next=s;
                const auto cp2=UIFontNext(next);
                const auto *second=cp2>=128?UIFontCoreGlyph(cp2):nullptr;
                if (second) {
                    drawHanPair(x,gy,fg,glyph,second);
                    s=next;left-=24;x+=24;
                    continue;
                }
            }
#endif
            if (!glyph && extension) glyph=extension(cp);
            if (bg!=-1 && size==16) {
                draw_rect(x,y,12,2,-1,bg);
                draw_rect(x,y+14,12,2,-1,bg);
            }
            draw_ui_glyph(x,gy,fg,bg,glyph);
        }
        left-=dx;
        x+=dx;
    }
    if (addDots && x<=clip_x1) textSpan(x,y,adv,size,fg,bg,"...",3);
    clip_y0=clipTop; clip_y1=clipBottom;
    endFrame();
}
#endif
