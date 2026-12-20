#pragma once

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "UI_Config.h"
#include "UIMathGlyph.h"
#include "UIFont.h"

extern const unsigned char VGA_Ascii_5x8[];
extern const unsigned char orp_Ascii_6x12[];
extern const unsigned char VGA_Ascii_8x16[];
extern "C" uint8_t *SystemGetSharedUiBuffer(void);

#ifdef __cplusplus

typedef struct UI_Rect {
    uint32_t x;
    uint32_t y;
    uint32_t w;
    uint32_t h;
} UI_Rect;

class UI_Display {
private:
    uint8_t *disp_buf;
    bool owns_buf;
    int disp_w, disp_h, disp_stride;
    int batch_depth;
    int dirty_x0, dirty_y0, dirty_x1, dirty_y1;
    int clip_x0, clip_y0, clip_x1, clip_y1;
    void (*drawf)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1);

    static inline uint8_t pack_pair(uint8_t c) {
        uint8_t nib = (uint8_t)(c >> 4);
        return (uint8_t)((nib << 4) | nib);
    }

    // Word masks are used only on fully backed, aligned spans.
    typedef uint32_t PixelWord __attribute__((__may_alias__));
    static inline void fillPacked(uint8_t *p, size_t n, uint8_t pair) {
        // System's ARM926 memset already handles alignment, blocks and
        // tails without any access outside [p,p+n). Do not loop twice.
        if (n) memset(p, pair, n);
    }

    inline void buf_set(int x, int y, uint8_t c) {
        if (disp_buf != NULL &&
            x >= clip_x0 && y >= clip_y0 &&
            x <= clip_x1 && y <= clip_y1) {
            uint8_t nib = (uint8_t)(c >> 4);
            uint8_t &b = this->disp_buf[(x >> 1) + y * this->disp_stride];
            if (x & 1) {
                b = (uint8_t)((b & 0xF0U) | nib);
            } else {
                b = (uint8_t)((b & 0x0FU) | (nib << 4));
            }
        }
    }

    inline void hline_raw(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL || y < clip_y0 || y > clip_y1) {
            return;
        }
        if (x0 > x1) {
            int t = x0; x0 = x1; x1 = t;
        }
        if (x1 < clip_x0 || x0 > clip_x1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        if (x0 > x1) return; // Empty horizontal clip: don't peel an edge nibble.
        uint8_t *row = &disp_buf[y * disp_stride];
        uint8_t nib = (uint8_t)(c >> 4);
        if (x0 & 1) {
            row[x0 >> 1] = (uint8_t)((row[x0 >> 1] & 0xF0U) | nib);
            x0++;
            if (x0 > x1) return;
        }
        if ((x1 & 1) == 0) {
            row[x1 >> 1] = (uint8_t)((row[x1 >> 1] & 0x0FU) | (nib << 4));
            x1--;
            if (x0 > x1) return;
        }
        int b0 = x0 >> 1;
        int b1 = x1 >> 1;
        // Very short spans need at most a few stores. Do not call
        // memset with a one-past pointer for an empty center.
        const uint8_t pair = (uint8_t)((nib << 4) | nib);
        if (b1-b0 < 4) {
            while (b0<=b1) row[b0++]=pair;
        } else fillPacked(&row[b0], (size_t)(b1-b0+1), pair);
    }

    // Share the clipping loop; avoid inlining it at every stroke in large
    // math symbols and parentheses on the paged ARM image.
    __attribute__((noinline))
    void vline_raw(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL || x < clip_x0 || x > clip_x1) {
            return;
        }
        if (y0 > y1) {
            int t = y0; y0 = y1; y1 = t;
        }
        if (y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        if (y0>y1) return; // empty clip
        uint8_t nib = (uint8_t)(c >> 4);
        int bx = x >> 1;
        uint8_t *p = &disp_buf[bx + y0 * disp_stride];
        uint8_t mask = (x&1) ? 0xF0 : 0x0F;
        uint8_t ink = (x&1) ? nib : (uint8_t)(nib<<4);
        for (int y=y0;;++y) {
            *p = (uint8_t)((*p & mask) | ink);
            if (y==y1) break; // never form a pointer beyond the bottom row
            p+=disp_stride;
        }
    }

    // Four adjacent 6-pixel glyphs span 24 pixels, exactly three 4bpp
    // words. Expand each six-bit row once. Odd origins have a transparent
    // leading nibble; aligning down by 0..3 bytes leaves at most one carry
    // word. These masks live in ROM, not in the shared framebuffer or heap.
    struct TextMasks {
        PixelWord rows[2][64];
        constexpr TextMasks() : rows{} {
            for (int odd=0;odd<2;++odd)
                for (int k=1;k<64;++k)
                    for (int j=0;j<6;++j) if (k&(32>>j))
                        rows[odd][k]|=15U<<(((j+odd)^1)*4);
        }
    };

    static const PixelWord *textMasks(int odd) {
        static constexpr TextMasks masks;
        return masks.rows[odd];
    }

#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    int drawText6(int x,int y,int h,uint8_t fg,const char *s,int limit) {
        const PixelWord *table=textMasks(x&1);
        const PixelWord ink=pack_pair(fg)*UINT32_C(0x01010101);
        const unsigned shift=(x&6)*4, back=31-shift;
        const uint8_t *font=h==8 ? VGA_Ascii_5x8 : orp_Ascii_6x12;
        const uint8_t *p=reinterpret_cast<const uint8_t *>(s);
        int n=0;
        while (n<=limit-2 && x+6*n<=clip_x1-23) {
            // Check left to right: a NUL can be the final accessible byte.
            if (p[0]<32 || p[1]<32) break;
            const int take=n+2==limit || p[2]<32 ? 2 : (n+3==limit || p[3]<32 ? 3 : 4);
            static constexpr uint8_t blank[12]={};
            auto glyph=[=](unsigned ch) { return font+((ch>126 ? '?' : ch)-32)*h; };
            const uint8_t *a=glyph(p[0]), *b=glyph(p[1]);
            const uint8_t *c=take>2 ? glyph(p[2]) : blank, *d=take>3 ? glyph(p[3]) : blank;
            const int start=((x+6*n)>>3)*4;
            uint8_t *row=disp_buf+y*disp_stride+start;
            for (int i=0;i<h;++i) {
#if defined(HP39_TEXT6) && defined(__arm__)
                // A32 can blend one word in a single scratch register:
                // ink ^ ((old ^ ink) & ~mask). Stream the carry between
                // words, instead of spilling all four masks across the row.
                // LSR by a *register* containing 32 produces zero on ARM9.
                // The fourth word may be past the row; a zero mask must
                // suppress its load as well as its store.
                PixelWord u,v,w,t;
                __asm__ volatile(
                    "ldrb %[u], [%[a]], #1\n\t"
                    "ldrb %[v], [%[b]], #1\n\t"
                    "bic %[u], %[u], #3\n\t"
                    "bic %[v], %[v], #3\n\t"
                    "ldr %[u], [%[tab], %[u]]\n\t"
                    "ldr %[v], [%[tab], %[v]]\n\t"
                    "ldr %[t], [%[q]]\n\t"
                    "orr %[u], %[u], %[v], lsl #24\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "bic %[t], %[t], %[u], lsl %[sh]\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "str %[t], [%[q]]\n\t"
                    "ldrb %[w], [%[c]], #1\n\t"
                    "mov %[u], %[u], lsr %[rev]\n\t"
                    "bic %[w], %[w], #3\n\t"
                    "ldr %[w], [%[tab], %[w]]\n\t"
                    "mov %[v], %[v], lsr #8\n\t"
                    "orr %[v], %[v], %[w], lsl #16\n\t"
                    "ldr %[t], [%[q], #4]\n\t"
                    "orr %[u], %[u], %[v], lsl %[sh]\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "bic %[t], %[t], %[u]\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "str %[t], [%[q], #4]\n\t"
                    "ldrb %[u], [%[d]], #1\n\t"
                    "mov %[v], %[v], lsr %[rev]\n\t"
                    "bic %[u], %[u], #3\n\t"
                    "ldr %[u], [%[tab], %[u]]\n\t"
                    "mov %[w], %[w], lsr #16\n\t"
                    "orr %[w], %[w], %[u], lsl #8\n\t"
                    "ldr %[t], [%[q], #8]\n\t"
                    "orr %[v], %[v], %[w], lsl %[sh]\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "bic %[t], %[t], %[v]\n\t"
                    "eor %[t], %[t], %[ink]\n\t"
                    "str %[t], [%[q], #8]\n\t"
                    "mov %[u], %[u], lsr #24\n\t"
                    "mov %[w], %[w], lsr %[rev]\n\t"
                    "orrs %[w], %[w], %[u], lsl %[sh]\n\t"
                    "ldrne %[t], [%[q], #12]\n\t"
                    "eorne %[t], %[t], %[ink]\n\t"
                    "bicne %[t], %[t], %[w]\n\t"
                    "eorne %[t], %[t], %[ink]\n\t"
                    "strne %[t], [%[q], #12]"
                    : [a] "+&r"(a), [b] "+&r"(b), [c] "+&r"(c), [d] "+&r"(d),
                      [u] "=&r"(u), [v] "=&r"(v), [w] "=&r"(w), [t] "=&r"(t)
                    : [tab] "r"(table), [q] "r"(row), [ink] "r"(ink),
                      [sh] "r"(shift), [rev] "r"(back+1U)
                    : "cc","memory");
#else
                const PixelWord ma=table[a[i]>>2], mb=table[b[i]>>2];
                const PixelWord mc=table[c[i]>>2], md=table[d[i]>>2];
                const PixelWord w0=ma|(mb<<24), w1=(mb>>8)|(mc<<16), w2=(mc>>16)|(md<<8);
                // Split the right shift so the zero-offset case never
                // shifts by 32. Only non-word origins touch a fourth word.
                PixelWord *q=reinterpret_cast<PixelWord *>(row);
                q[0]^=(q[0]^ink)&(w0<<shift);
                q[1]^=(q[1]^ink)&((w1<<shift)|((w0>>1)>>back));
                q[2]^=(q[2]^ink)&((w2<<shift)|((w1>>1)>>back));
                if (x&7) q[3]^=(q[3]^ink)&(((md>>24)<<shift)|((w2>>1)>>back));
#endif
                if (i+1<h) row+=disp_stride;
            }
            n+=take;
            if (take!=4) break;
            p+=4;
        }
        return n;
    }

    void textSpan(int x,int y,int adv,uint8_t fontSize,uint8_t fg,int16_t bg,const char *s,int limit) {
        int i=0;
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        // Full rows, aligned words and all 24 pixels inside the clip only.
        // Panned/clipped, opaque, 8x16 and short runs keep the scalar path.
        if (bg==-1 && (fontSize==8 || fontSize==12) && x>=clip_x0 && x<=clip_x1-23 &&
            y>=clip_y0 && y<=clip_y1-fontSize+1 && !(disp_w&7) && !((uintptr_t)disp_buf&3U) &&
            limit>=2 && s[0] && s[1]) {
            i=drawText6(x,y,fontSize,fg,s,limit);
            if (i) mark_dirty(x,y,x+6*i-1,y+fontSize-1);
            x+=6*i;
        }
#endif
        for (; i<limit && s[i] && x<=clip_x1; ++i,x+=adv) {
            const unsigned char ch=(unsigned char)s[i];
            draw_char_ascii(x,y,ch>0x7EU ? '?' : (char)ch,fontSize,fg,bg);
        }
    }

    inline void flush_rect(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || drawf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < 0 || x0 >= disp_w || y1 < 0 || y0 >= disp_h) {
            return;
        }
        if (x0 < 0) x0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y0 < 0) y0 = 0;
        if (y1 >= disp_h) y1 = disp_h - 1;
        /* Snap x0 down to a multiple of 3 so ST7586 skips read-modify-write */
        x0 = (x0 / 3) * 3;
        this->drawf(this->disp_buf, (uint32_t)x0, (uint32_t)y0,
                    (uint32_t)x1, (uint32_t)y1);
    }

public:
    UI_Display(int display_width, int display_height,
               void (*drawf_cb)(const uint8_t *buf, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1))
        : disp_buf(NULL), owns_buf(false),
          disp_w(display_width), disp_h(display_height),
          disp_stride((display_width + 1) >> 1),
          batch_depth(0),
          dirty_x0(display_width), dirty_y0(display_height),
          dirty_x1(-1), dirty_y1(-1),
          clip_x0(0), clip_y0(0),
          clip_x1(display_width > 0 ? display_width - 1 : 0),
          clip_y1(display_height > 0 ? display_height - 1 : 0),
          drawf(drawf_cb) {
        if (display_width > 0 && display_height > 0) {
            this->disp_buf = SystemGetSharedUiBuffer();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_pair(UI_COL_WHITE),
                       (size_t)this->disp_stride * (size_t)display_height);
            }
        }
    }

    int width() const { return disp_w; }
    int height() const { return disp_h; }
    bool hasBuffer() const { return disp_buf != NULL; }

    // Opaque 2-bit stamp for integer-aligned static launcher icons.
    // Code 3 maps to paper too. No temporary image nor extra framebuffer.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2"),noinline))
#endif
    void stamp2(int x,int y,int w,int h,const uint8_t *bits,uint8_t paper,uint8_t ink,uint8_t detail) {
        if (!disp_buf || !bits || (x&1) || w<=0 || h<=0 || (w&3) ||
            x<clip_x0 || y<clip_y0 || x>clip_x1-w+1 || y>clip_y1-h+1) return;
        paper>>=4; ink>>=4; detail>>=4;
        const uint8_t c[]={paper,ink,detail,paper};
        uint8_t pairs[16];
        for (int i=0;i<4;++i)
            for(int j=0;j<4;++j) pairs[i*4+j]=(c[i]<<4)|c[j];
        for (int r=0;r<h;++r) {
            uint8_t *dst=&disp_buf[(y+r)*disp_stride+(x>>1)];
            for (int i=0;i<w/4;++i) {
                const unsigned v=*bits++;
                *dst++=pairs[v>>4];*dst++=pairs[v&15];
            }
        }
        mark_dirty(x,y,x+w-1,y+h-1);
    }
    void setClip(int x0, int y0, int x1, int y1) {
        if (disp_w <= 0 || disp_h <= 0) return;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= disp_w) x1 = disp_w - 1;
        if (y1 >= disp_h) y1 = disp_h - 1;
        clip_x0 = x0;
        clip_y0 = y0;
        clip_x1 = x1;
        clip_y1 = y1;
    }

    void resetClip() {
        clip_x0 = 0;
        clip_y0 = 0;
        clip_x1 = (disp_w > 0) ? (disp_w - 1) : 0;
        clip_y1 = (disp_h > 0) ? (disp_h - 1) : 0;
    }

    void beginFrame() {
        if (batch_depth == 0) {
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
        }
        batch_depth++;
    }

    void endFrame() {
        if (batch_depth <= 0) {
            batch_depth = 0;
            return;
        }
        batch_depth--;
        if (batch_depth == 0 && dirty_x0 <= dirty_x1 && dirty_y0 <= dirty_y1) {
            int x0 = dirty_x0;
            int y0 = dirty_y0;
            int x1 = dirty_x1;
            int y1 = dirty_y1;
            dirty_x0 = disp_w;
            dirty_y0 = disp_h;
            dirty_x1 = -1;
            dirty_y1 = -1;
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int x0, int y0, int x1, int y1) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) {
            return;
        }
        if (x0 > x1) { int tmp = x0; x0 = x1; x1 = tmp; }
        if (y0 > y1) { int tmp = y0; y0 = y1; y1 = tmp; }
        if (x1 < clip_x0 || x0 > clip_x1 || y1 < clip_y0 || y0 > clip_y1) {
            return;
        }
        if (x0 < clip_x0) x0 = clip_x0;
        if (x1 > clip_x1) x1 = clip_x1;
        if (y0 < clip_y0) y0 = clip_y0;
        if (y1 > clip_y1) y1 = clip_y1;
        if (x0>x1 || y0>y1) return; // empty clip: no phantom transfer
        if (batch_depth > 0) {
            if (x0 < dirty_x0) dirty_x0 = x0;
            if (x1 > dirty_x1) dirty_x1 = x1;
            if (y0 < dirty_y0) dirty_y0 = y0;
            if (y1 > dirty_y1) dirty_y1 = y1;
        } else {
            flush_rect(x0, y0, x1, y1);
        }
    }

    void mark_dirty(int y0, int y1) {
        mark_dirty(clip_x0, y0, clip_x1, y1);
    }

    void emergencyBuffer() {
        /* Never free non-heap emergency buffer; force immediate unclipped flush */
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf != NULL) {
            return;
        }
        disp_buf = SystemGetSharedUiBuffer();
        owns_buf = false;
    }

    void releaseBuffer() {
        if (disp_buf != NULL && owns_buf) {
            vPortFree(disp_buf);
        }
        disp_buf = NULL;
        owns_buf = false;
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
    }

    void restoreBuffer() {
        batch_depth = 0;
        dirty_x0 = disp_w;
        dirty_y0 = disp_h;
        dirty_x1 = -1;
        dirty_y1 = -1;
        resetClip();
        if (disp_buf == NULL && disp_w > 0 && disp_h > 0) {
            this->disp_buf = SystemGetSharedUiBuffer();
            if (this->disp_buf != NULL) {
                this->owns_buf = false;
                memset(this->disp_buf, pack_pair(UI_COL_WHITE),
                       (size_t)this->disp_stride * (size_t)disp_h);
            }
        }
    }

    void clear(uint8_t c = UI_COL_WHITE) {
        if (disp_buf == NULL || disp_w <= 0 || disp_h <= 0) return;
        fillPacked(disp_buf, (size_t)disp_stride * disp_h, pack_pair(c));
        mark_dirty(0, 0, disp_w - 1, disp_h - 1);
    }

    // Shift already rendered full-width scanlines in-place. Refuse a partial
    // clip rather than copying a neighbouring view's pixels into this one.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool moveScanlines(int src, int dst, int rows) {
        if (!disp_buf || rows <= 0 || rows > disp_h || disp_stride <= 0 ||
            clip_x0 != 0 || clip_x1 != disp_w-1 ||
            src < clip_y0 || dst < clip_y0 || src > clip_y1-rows+1 || dst > clip_y1-rows+1)
            return false;
        if (src == dst) return true;
        uint8_t *to = disp_buf + (size_t)dst * disp_stride;
        const uint8_t *from = disp_buf + (size_t)src * disp_stride;
        const size_t bytes = (size_t)rows * disp_stride;
#ifdef __arm__
        // Every full LCD line is four aligned 32-byte transfers. Copy in
        // screen order for upward scrolls and reverse order for downward
        // scrolls. Keep a generic memmove for odd-width/unaligned surfaces.
        if (disp_stride==128 && !((uintptr_t)disp_buf&3U)) {
#define UI_LINE(op) "ldm" op " %[s]!,{r3-r10}\n\t" "stm" op " %[d]!,{r3-r10}\n\t"
#define UI_SCROLL(op) __asm__ volatile( \
            UI_LINE(op) UI_LINE(op) UI_LINE(op) UI_LINE(op) \
            : [s] "+&r"(from), [d] "+&r"(to) : \
            : "r3","r4","r5","r6","r7","r8","r9","r10","memory")
            if (dst<src) {
                for (int n=rows;n;--n) UI_SCROLL("ia");
            } else {
                to+=bytes; from+=bytes;
                for (int n=rows;n;--n) UI_SCROLL("db");
            }
#undef UI_SCROLL
#undef UI_LINE
        } else
#endif
            memmove(to, from, bytes);
        mark_dirty(dst, dst + rows-1);
        return true;
    }

    // Datum's Menu and MATH rows have invariant text and keycaps. Copy
    // *only* their interior, in screen order, leaving the frame, gutters,
    // underlying page and scrollbar alone. Aligned even pixel pairs make
    // each scanline disjoint even when the two rectangles overlap.
    bool movePickerBody(int x,int w,int y,int rows,int offset) {
        if (!disp_buf || rows<=0 || rows>disp_h || w<=0 || w>disp_w ||
            (x&1) || (w&1) || x<clip_x0 || x>clip_x1+1-w ||
            y<clip_y0 || y>clip_y1+1-rows || !offset ||
            offset<=-rows || offset>=rows) return false;
        int delta=offset>0 ? offset : -offset;
        for (int i=0;i<rows-delta;++i) {
            int dst=offset>0 ? y+i : y+rows-1-i;
            memcpy(disp_buf+dst*disp_stride+x/2,
                   disp_buf+(dst+offset)*disp_stride+x/2,size_t(w)/2);
        }
        mark_dirty(x,y,x+w-1,y+rows-1);
        return true;
    }

    // Toggle once on a stable text row. Only D/F paper has bit 3; ink
    // stays intact. Repaint the marker separately because it uses ink.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool togglePickerRow(int x,int y,int w,int h,bool selected) {
        static_assert(UI_COL_WHITE==255 && UI_COL_FOCUS_BG==221 &&
                      UI_COL_FOCUS_FG==17 && UI_COL_TEXT==17 &&
                      UI_COL_INK==17 && UI_COL_MUTED==102,"picker palette");
        if (!disp_buf || (disp_stride&3) || ((uintptr_t)disp_buf&3U) ||
            (x&1) || (w&1) || w<4 || h<5 ||
            w>disp_w || h>disp_h ||
            x<clip_x0 || x>clip_x1+1-w || y<clip_y0 || y>clip_y1+1-h)
            return false;
        const int left=x/2, end=left+w/2, first=(left+3)&~3;
        if (first>end) return false;
        const uint8_t bg=selected?UI_COL_FOCUS_BG:UI_COL_WHITE;
        for (int j=0;j<h;++j) {
            auto row=disp_buf+(y+j)*disp_stride;
            for (int k=left;k<first;++k) row[k]^=(row[k]&0x88U)>>2;
            for (int k=first;k+4<=end;k+=4) {
                PixelWord &v=*reinterpret_cast<PixelWord *>(row+k);
                v^=(v&UINT32_C(0x88888888))>>2;
            }
            for (int k=end&~3;k<end;++k) row[k]^=(row[k]&0x88U)>>2;
            row[left]=(selected && j>=2 && j<h-2) ? UI_COL_FOCUS_FG : bg;
        }
        mark_dirty(x,y,x+w-1,y+h-1);
        return true;
    }

    // Copy one NUM row without changing any text or column-rule pixels.
    // Only the three papers (D/E/F) have bit 2 set; ink (1) and rule (A)
    // do not. Extract all eight flags together, then swap D <-> F or D
    // <-> E. The first pair is reserved for the focus stripe.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool moveNumRow(int src,int dst,bool odd,bool selected) {
        static_assert(UI_COL_FOCUS_BG==221 && UI_COL_ALT_ROW==238 && UI_COL_WHITE==255 &&
                      UI_COL_INK==17 && UI_COL_BORDER==170,"packed NUM palette");
        constexpr int rows=13;
        if (!disp_buf || clip_x0!=0 || clip_x1!=255 || disp_w!=256 ||
            disp_stride!=128 || rows>disp_h || dst<clip_y0 || dst>clip_y1-rows+1 ||
            src<clip_y0 || src>clip_y1-rows+1 || (src<dst+rows && dst<src+rows) ||
            ((uintptr_t)disp_buf&3U)) return false;
        auto from=reinterpret_cast<const PixelWord *>(disp_buf+128*src);
        auto to=reinterpret_cast<PixelWord *>(disp_buf+128*dst);
        const PixelWord flags=UINT32_C(0x44444444);
#ifdef __arm__
        // 64 pixels per burst. Keep odd/even dispatch outside the inner
        // word transforms and do not assume anything about the glyphs.
#define NUM_INK(reg) "and ip," reg ",%[mask]\n\t" "eor " reg "," reg ",ip,lsr #1\n\t"
#define NUM_ALT(reg) NUM_INK(reg) "eor " reg "," reg ",ip,lsr #2\n\t"
#define NUM_BATCH(OP) __asm__ volatile( \
        "ldmia %[src]!,{r3-r10}\n\t" \
        OP("r3") OP("r4") OP("r5") OP("r6") OP("r7") OP("r8") OP("r9") OP("r10") \
        "stmia %[dst]!,{r3-r10}" \
        : [src] "+&r"(from), [dst] "+&r"(to) : [mask] "r"(flags) \
        : "r3","r4","r5","r6","r7","r8","r9","r10","ip","memory")
        if (odd) {
            for (int i=0;i<rows*4;++i) NUM_BATCH(NUM_ALT);
        } else {
            for (int i=0;i<rows*4;++i) NUM_BATCH(NUM_INK);
        }
#undef NUM_BATCH
#undef NUM_ALT
#undef NUM_INK
#else
        for (int i=0;i<rows*32;i+=4) {
            for (int j=0;j<4;++j) {
                const PixelWord v=from[i+j], paper=v&flags;
                to[i+j]=v^(paper>>1)^(odd ? paper>>2 : 0);
            }
        }
#endif
        const uint8_t base=selected ? UI_COL_FOCUS_BG : odd ? UI_COL_ALT_ROW : UI_COL_WHITE;
        for (int i=2;i<rows-2;++i) disp_buf[128*(dst+i)]=selected ? UI_COL_INK : base;
        mark_dirty(dst,dst+rows-1);
        return true;
    }

    // Numeric fields have an even right edge and opaque 6x8 cells.
    // Write three bytes per glyph row without blending or per-glyph damage.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    void numValue(int right,int y,const char *s,uint8_t paper) {
        const int n=int(strlen(s)), x=right-6*n;
        if (!disp_buf || !n) return;
        if ((right&1) || x<clip_x0 || right>clip_x1+1 || y<clip_y0 || y>clip_y1-7) {
            draw_text_raw(x,y,8,UI_COL_INK,paper,s);
            return;
        }
        const PixelWord *m=textMasks(0);
        const PixelWord base=pack_pair(paper)*UINT32_C(0x01010101);
        const PixelWord blend=base^(pack_pair(UI_COL_INK)*UINT32_C(0x01010101));
        for (int j=0;j<n;++j) {
            const unsigned c=uint8_t(s[j]);
            const uint8_t *p=VGA_Ascii_5x8+8*((c>=32 && c<=126 ? c : '?')-32);
            uint8_t *dst=disp_buf+y*disp_stride+x/2+j*3;
            for (int i=0;i<8;++i) {
                const PixelWord v=base^(blend&m[p[i]>>2]);
                dst[0]=uint8_t(v); dst[1]=uint8_t(v>>8); dst[2]=uint8_t(v>>16);
                if (i!=7) dst+=disp_stride;
            }
        }
        mark_dirty(x,y,right-1,y+7);
    }

    // Read back one 4bpp pixel in the same 0..255 scale as draw_point.
    uint8_t pixelAt(int x, int y) const {
        if (!disp_buf || (unsigned)x >= (unsigned)disp_w || (unsigned)y >= (unsigned)disp_h)
            return UI_COL_WHITE;
        const uint8_t pair = disp_buf[y * disp_stride + (x >> 1)];
        return (uint8_t)(((x & 1) ? (pair & 15U) : (pair >> 4)) * 17U);
    }

    void draw_point(uint32_t x, uint32_t y, uint8_t c) {
        if (disp_buf == NULL) return;
        buf_set((int)x, (int)y, c);
        mark_dirty((int)x, (int)y, (int)x, (int)y);
    }

    void draw_hline(int x0, int x1, int y, uint8_t c) {
        if (disp_buf == NULL) return;
        hline_raw(x0, x1, y, c);
        mark_dirty(x0, y, x1, y);
    }

    void draw_vline(int x, int y0, int y1, uint8_t c) {
        if (disp_buf == NULL) return;
        vline_raw(x, y0, y1, c);
        mark_dirty(x, y0, x, y1);
    }

private:
    void line_raw(int x0, int y0, int x1, int y1, uint8_t c) {
        int dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
        int dy = (y1 >= y0) ? (y1 - y0) : (y0 - y1);
        int sx = (x0 < x1) ? 1 : -1;
        int sy = (y0 < y1) ? 1 : -1;
        int err = dx - dy;

        for (;;) {
            buf_set(x0, y0, c);
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 > -dy) {
                err -= dy;
                x0 += sx;
            }
            if (e2 < dx) {
                err += dx;
                y0 += sy;
            }
        }
    }

public:
    void draw_line(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, uint8_t c) {
        if (disp_buf == NULL) return;
        line_raw((int)ux0, (int)uy0, (int)ux1, (int)uy1, c);
        mark_dirty((int)ux0, (int)uy0, (int)ux1, (int)uy1);
    }

    // A dense mesh fills the clip. Mark it once, not once per scanline.
    // This view never exposes RAM; writes still use the same clip and
    // nibble handling as ordinary lines. Keep the clip fixed until exit.
    class RasterBatch {
        UI_Display &d;
    public:
        explicit RasterBatch(UI_Display &display) : d(display) {
            d.beginFrame();
            d.mark_dirty(d.clip_x0,d.clip_y0,d.clip_x1,d.clip_y1);
        }
        RasterBatch(const RasterBatch &) = delete;
        RasterBatch &operator=(const RasterBatch &) = delete;
        ~RasterBatch() { d.endFrame(); }

        // The surrounding batch has already marked the whole clip.
        // Leave clipping and preservation of the other nibble to buf_set.
        void point(int x,int y,uint8_t c) { d.buf_set(x,y,c); }

        // Two same-colour strokes between adjacent columns, x on the
        // right. The second is one row above or below the first. As for
        // edge(), use small screen coordinates. At |dy| <= 1 Bresenham
        // paints exactly two endpoints per stroke; otherwise keep edge().
#ifdef __arm__
        __attribute__((target("arm"),optimize("O2")))
#endif
        void shortPair(int x,int y0,int y1,bool up,uint8_t c) {
            if (!d.disp_buf) return;
            const int lo=(y0<y1 ? y0:y1)-int(up);
            const int hi=(y0>y1 ? y0:y1)+int(!up);
            if (x<=d.clip_x0 || x>d.clip_x1 || lo<d.clip_y0 || hi>d.clip_y1 || hi-lo>2) {
                const int oy=up ? -1:1;
                edge(x-1,y0,x,y1,c);
                edge(x-1,y0+oy,x,y1+oy,c);
                return;
            }
            const int step=up ? -d.disp_stride:d.disp_stride;
            const uint8_t pair=pack_pair(c);
            // Adjacent x coordinates may alias one byte, and either
            // shifted pixel may share a byte with the other endpoint.
            // Read-modify-write each nibble in order, never a stale pair.
            uint8_t *a=d.disp_buf+y0*d.disp_stride+((x-1)>>1);
            uint8_t *b=d.disp_buf+y1*d.disp_stride+(x>>1);
            const unsigned right=x&1 ? 0x0f : 0xf0;
            *a=uint8_t((*a&right)|(pair&~right));
            a[step]=uint8_t((a[step]&right)|(pair&~right));
            *b=uint8_t((*b&~right)|(pair&right));
            b[step]=uint8_t((b[step]&~right)|(pair&right));
        }

        // The 3D rasterizer proves one in-bounds inclusive span
        // (0 <= lo <= hi <= 255) per row, in ascending row order.
        // Reject narrower clips here; use the clipped span() below.
        class FullRows {
            uint8_t *row;
            int pitch;
            uint8_t pair;
        public:
            FullRows(RasterBatch &b,int first,int last,uint8_t c) :
                row(nullptr),pitch(b.d.disp_stride),pair(pack_pair(c)) {
                if (!b.d.disp_buf || b.d.disp_w<256 || pitch<128 ||
                    first<0 || last>=b.d.disp_h || b.d.clip_x0>0 || b.d.clip_x1<255 ||
                    first<b.d.clip_y0 || last>b.d.clip_y1 || first>last) return;
                row=b.d.disp_buf+first*pitch;
            }
            bool ready() const { return row!=nullptr; }
#ifdef __arm__
            __attribute__((always_inline,target("arm"),optimize("O2","no-tree-loop-distribute-patterns")))
#endif
            void span(int lo,int hi) {
                uint8_t *a=row+(lo>>1), *z=row+(hi>>1);
                row+=pitch;
                if (a==z) {
                    const int keep=(lo&1 ? 0xf0 : 0) | (hi&1 ? 0 : 0x0f);
                    *a=uint8_t((*a&keep)|(pair&~keep));
                    return;
                }
                *a=lo&1 ? uint8_t((*a&0xf0)|(pair&0x0f)) : pair;
                while (++a<z) *a=pair;
                *z=hi&1 ? pair : uint8_t((*z&0x0f)|(pair&0xf0));
            }
        };

        // Mesh spans are short (typically a handful of pixels). Blend only
        // the end bytes, and avoid crossing to a byte-at-a-time memset.
#ifdef __arm__
        __attribute__((target("arm"),optimize("O2","no-tree-loop-distribute-patterns")))
#endif
        void span(int x0,int x1,int y,uint8_t c) {
            if (!d.disp_buf || y<d.clip_y0 || y>d.clip_y1) return;
            if (x0>x1) { int t=x0; x0=x1; x1=t; }
            if (x0<d.clip_x0) x0=d.clip_x0;
            if (x1>d.clip_x1) x1=d.clip_x1;
            if (x0>x1) return;
            uint8_t *row=d.disp_buf+y*d.disp_stride;
            const uint8_t pair=pack_pair(c);
            const unsigned keepL=x0&1 ? 0xf0 : 0;
            const unsigned keepR=x1&1 ? 0 : 0x0f;
            uint8_t *p=row+(x0>>1), *end=row+(x1>>1);
            if (p==end) {
                const unsigned keep=keepL|keepR;
                *p=uint8_t((*p&keep)|(pair&~keep));
                return;
            }
            *p=uint8_t((*p&keepL)|(pair&~keepL));
            while (++p<end) *p=pair;
            *end=uint8_t((*end&keepR)|(pair&~keepR));
        }
        // Bresenham is monotone in both coordinates. Only take the row
        // pointer shortcut after verifying BOTH endpoints against the clip.
#ifdef __arm__
        __attribute__((target("arm"),optimize("O2")))
#endif
        void edge(int x0,int y0,int x1,int y1,uint8_t c) {
            if (!d.disp_buf) return;
            if (x0<d.clip_x0 || x0>d.clip_x1 || x1<d.clip_x0 || x1>d.clip_x1 ||
                y0<d.clip_y0 || y0>d.clip_y1 || y1<d.clip_y0 || y1>d.clip_y1) {
                d.line_raw(x0,y0,x1,y1,c);
                return;
            }
            const int dx=x0<x1 ? x1-x0 : x0-x1, dy=y0<y1 ? y1-y0 : y0-y1;
            const int sx=x0<x1 ? 1 : -1;
            const int sy=y0<y1 ? d.disp_stride : -d.disp_stride;
            const uint8_t pair=pack_pair(c);
            uint8_t *row=d.disp_buf+y0*d.disp_stride;
            if (dx>=dy) {
                int err=dx/2;
                for (int left=dx; ; --left) {
                    const unsigned keep=x0&1 ? 0xf0 : 0x0f;
                    uint8_t &b=row[x0>>1];
                    b=uint8_t((b&keep)|(pair&~keep));
                    if (!left) break;
                    x0+=sx;
                    err-=dy;
                    if (err<0) { err+=dx; row+=sy; }
                }
            } else {
                int err=dy/2;
                for (int left=dy; ; --left) {
                    const unsigned keep=x0&1 ? 0xf0 : 0x0f;
                    uint8_t &b=row[x0>>1];
                    b=uint8_t((b&keep)|(pair&~keep));
                    if (!left) break;
                    row+=sy;
                    err-=dx;
                    if (err<0) { err+=dy; x0+=sx; }
                }
            }
        }
    };

    void draw_box(uint32_t ux0, uint32_t uy0, uint32_t ux1, uint32_t uy1, int16_t borderColor, int16_t fillColor) {
        if (disp_buf == NULL) return;
        int x0 = (int)ux0, y0 = (int)uy0;
        int x1 = (int)ux1, y1 = (int)uy1;
        if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
        if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }

        int cx0 = (x0 < clip_x0) ? clip_x0 : x0;
        int cy0 = (y0 < clip_y0) ? clip_y0 : y0;
        int cx1 = (x1 > clip_x1) ? clip_x1 : x1;
        int cy1 = (y1 > clip_y1) ? clip_y1 : y1;
        if (cx0 > cx1 || cy0 > cy1) return;

        if (fillColor != -1)
            paintBand(cx0, cy0, cx1-cx0+1, cy1-cy0+1, (uint8_t)fillColor);
        if (borderColor != -1) {
            hline_raw(x0, x1, y0, (uint8_t)borderColor);
            hline_raw(x0, x1, y1, (uint8_t)borderColor);
            vline_raw(x0, y0, y1, (uint8_t)borderColor);
            vline_raw(x1, y0, y1, (uint8_t)borderColor);
        }
        mark_dirty(cx0, cy0, cx1, cy1);
    }

    void draw_rect(int x, int y, int w, int h, int16_t borderColor, int16_t fillColor) {
        if (!disp_buf || w<=0 || h<=0 || x>clip_x1 || y>clip_y1) return;
        draw_box((uint32_t)x, (uint32_t)y, (uint32_t)spanEnd(x,w), (uint32_t)spanEnd(y,h),
                 borderColor, fillColor);
    }

private:
    // Positive length: saturate a far endpoint without wrapping it back
    // into the viewport. Rounded corners must stay at the original edges.
    static inline int spanEnd(int start, int length) {
        return start > INT32_MAX-(length-1) ? INT32_MAX : start+(length-1);
    }

    // Already clipped, non-empty. Do not flush any pixels here: the owner
    // must finish drawing its corners and borders before one dirty update.
    // Opaque formula/history bands have one fixed pair of horizontal
    // boundaries. Avoid re-clipping, peeling and calling byte memset per
    // row. Only use aligned words fully backed by the 4bpp framebuffer.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2","no-tree-loop-distribute-patterns")))
#endif
    void paintBand(int x,int y,int w,int h,uint8_t c) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        if ((w>=16 || h>=4) && !(disp_w&7) && !((uintptr_t)disp_buf&3U)) {
            uint8_t *row=disp_buf+y*disp_stride;
            const uint8_t pair=pack_pair(c);
            if (x==0 && w==disp_w) {
                fillPacked(row,(size_t)h*disp_stride,pair);
            } else {
                // Prefix masks in framebuffer order: high nibble first.
                static constexpr PixelWord prefix[9]={
                    0,0xf0,0xff,0xf0ff,0xffff,0xf0ffff,0xffffff,0xf0ffffff,0xffffffff};
                const PixelWord ink=pair*UINT32_C(0x01010101);
                const PixelWord a=~prefix[x&7], b=prefix[((x+w-1)&7)+1];
                const int first=x>>3, last=((x+w-1)>>3)-first;
                if (last==0) {
                    // For a slim scrollbar both masks can refer to the
                    // same word. Intersect them before changing any bits.
                    const PixelWord mask=a&b;
                    for (int j=0;j<h;++j) {
                        PixelWord *p=reinterpret_cast<PixelWord *>(row)+first;
                        *p^=(*p^ink)&mask;
                        if (j+1<h) row+=disp_stride;
                    }
                    return;
                }
                for (int j=0;j<h;++j) {
                    PixelWord *p=reinterpret_cast<PixelWord *>(row)+first;
                    p[0]^=(p[0]^ink)&a;
                    int i=1;
                    for (; i+7<last; i+=8) {
                        p[i]=p[i+1]=p[i+2]=p[i+3]=ink;
                        p[i+4]=p[i+5]=p[i+6]=p[i+7]=ink;
                    }
                    for (;i<last;++i) p[i]=ink;
                    p[last]^=(p[last]^ink)&b;
                    if (j+1<h) row+=disp_stride;
                }
            }
            return;
        }
#endif
        for (int i=0;i<h;++i) hline_raw(x,x+w-1,y+i,c);
    }

public:
    void fillBand(int x,int y,int w,int h,uint8_t c) {
        draw_rect(x,y,w,h,-1,c);
    }

    void draw_round_rect(int x, int y, int w, int h, int16_t border, int16_t fill) {
        if (disp_buf == NULL || w <= 0 || h <= 0) return;
        if (w < 3 || h < 3) {
            draw_rect(x, y, w, h, border, fill);
            return;
        }
        if (x>clip_x1 || y>clip_y1) return;
        const int x1=spanEnd(x,w), y1=spanEnd(y,h);
        const int left=x<clip_x0 ? clip_x0 : x;
        const int right=x1>clip_x1 ? clip_x1 : x1;
        const int top=y<clip_y0 ? clip_y0 : y;
        const int bottom=y1>clip_y1 ? clip_y1 : y1;
        if (left>right || top>bottom) return;

        // The outline completely covers the first and last short runs.
        // Merge all equal middle spans; skip rows outside the actual clip.
        const int16_t edge=border==-1 ? fill : border;
        if (edge!=-1) {
            if (top==y) hline_raw(x+1,x1-1,y,(uint8_t)edge);
            if (bottom==y1) hline_raw(x+1,x1-1,y1,(uint8_t)edge);
        }
        const int a=top+(top==y), b=bottom-(bottom==y1);
        if (a<=b) {
            if (fill!=-1) paintBand(left,a,right-left+1,b-a+1,(uint8_t)fill);
            if (border!=-1 && border!=fill) {
                vline_raw(x,a,b,(uint8_t)border);
                vline_raw(x1,a,b,(uint8_t)border);
            }
        }
        mark_dirty(left,top,right,bottom);
    }

    void draw_progress_bar(int x, int y, int w, int h, uint32_t pct) {
        if (disp_buf == NULL || w < 4 || h < 3) return;
        if (pct > 100U) pct = 100U;
        beginFrame();
        draw_round_rect(x, y, w, h, UI_COL_BORDER, UI_COL_SURFACE);
        int pad = (h >= 6) ? 2 : 1;
        int iw = w - pad * 2;
        int ih = h - pad * 2;
        if (iw > 0 && ih > 0 && pct > 0U) {
            int fw = (int)(((uint32_t)iw * pct) / 100U);
            if (fw == 0) fw = 1;
            draw_rect(x + pad, y + pad, fw, ih, -1, UI_COL_DATA_INK);
        }
        endFrame();
    }

    void draw_toggle(int x, int y, bool on, bool focused) {
        if (disp_buf == NULL) return;
        const int w = 22;
        const int h = 11;
        beginFrame();
        uint8_t track_fill, track_border, knob_col;
        if (focused) {
            if (on) {
                track_fill = UI_COL_WHITE;
                track_border = UI_COL_WHITE;
                knob_col = UI_COL_INK;
            } else {
                track_fill = UI_COL_INK;
                track_border = UI_COL_BORDER;
                knob_col = UI_COL_BORDER;
            }
        } else {
            if (on) {
                track_fill = UI_COL_INK;
                track_border = UI_COL_INK;
                knob_col = UI_COL_WHITE;
            } else {
                track_fill = UI_COL_SURFACE;
                track_border = UI_COL_MUTED;
                knob_col = UI_COL_MUTED;
            }
        }
        draw_round_rect(x, y, w, h, track_border, track_fill);
        int kx = on ? (x + w - 9) : (x + 2);
        draw_round_rect(kx, y + 2, 7, 7, -1, knob_col);
        endFrame();
    }

    void draw_scrollbar(int x, int y, int h, uint32_t total, uint32_t visible, uint32_t offset) {
        if (disp_buf == NULL || h < 6 || visible == 0U || total <= visible) {
            return;
        }
        beginFrame();
        vline_raw(x + 1, y, y + h - 1, UI_COL_PILL_BG);
        int thumb_h = (int)(((uint64_t)h * (uint64_t)visible) / (uint64_t)total);
        if (thumb_h < 6) thumb_h = 6;
        if (thumb_h > h) thumb_h = h;
        uint32_t max_off = total - visible;
        if (offset > max_off) offset = max_off;
        int thumb_y = y;
        if (max_off > 0U && h > thumb_h) {
            thumb_y = y + (int)(((uint64_t)(h - thumb_h) * (uint64_t)offset) / (uint64_t)max_off);
        }
        draw_rect(x, thumb_y, 3, thumb_h, -1, UI_COL_MUTED);
        mark_dirty(x, y, x + 2, y + h - 1);
        endFrame();
    }

    void draw_bmp(const char *src, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h) {
        if (disp_buf == NULL || src == NULL || w == 0U || h == 0U) return;
        for (uint32_t y = 0; y < h; y++) {
            for (uint32_t x = 0; x < w; x++) {
                buf_set((int)(x0 + x), (int)(y0 + y), (uint8_t)src[x + y * w]);
            }
        }
        mark_dirty((int)x0, (int)y0, (int)(x0 + w - 1U), (int)(y0 + h - 1U));
    }

    // Replace an existing, untruncated 6x8 ASCII readout on white. Each
    // even-x cell owns exactly three bytes per row. Validate both lengths
    // before touching any pixel; other callers keep the ordinary clip path.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool updateLabel8(int x,int y,const char *before,const char *after) {
        if (!disp_buf || !before || !after || (x&1) || x<clip_x0 || x>clip_x1 ||
            y<clip_y0 || y>clip_y1-7) return false;
        // Skip a stable prefix only once; an insertion near the cursor
        // shouldn't rescan the whole line for both lengths and differences.
        size_t start=0;
        while (before[start] && before[start]==after[start]) ++start;
        const size_t was=start+strlen(before+start), now=start+strlen(after+start);
        const size_t n=was>now ? was : now;
        if (n>size_t((clip_x1-x+1)/6)) return false;
        constexpr unsigned ink=UI_COL_INK>>4, bg=UI_COL_WHITE>>4;
        static const uint8_t pairs[4]={bg*17, bg*16+ink, ink*16+bg, ink*17};
        int first=-1,last=0;
        for (size_t i=start;i<n;++i) {
            if (i<was && i<now && before[i]==after[i]) continue;
            const int left=x+int(i)*6;
            if (first<0) first=left;
            last=left+5;
            unsigned ch=i<now ? (unsigned char)after[i] : 0;
            if (ch>126) ch='?';
            static constexpr uint8_t empty[8]={};
            const uint8_t *glyph=ch<32 ? empty : VGA_Ascii_5x8+(ch-32)*8;
            uint8_t *row=disp_buf+y*disp_stride+(left>>1);
            auto expand=[](uint8_t *p,unsigned b) {
                p[0]=pairs[b>>6]; p[1]=pairs[(b>>4)&3]; p[2]=pairs[(b>>2)&3];
            };
            for (int j=0;j<8;j+=2) {
                expand(row,glyph[j]);
                expand(row+disp_stride,glyph[j+1]);
                if (j<6) row+=2*disp_stride;
            }
        }
        if (first>=0) mark_dirty(first,y,last,y+7);
        return true;
    }

    // Internal display glyph IDs. Never stored in a Calc expression.
    enum : uint8_t { MathPi = 1, MathInfinity = 2, MathCell = 8 };
    static const uint8_t *mathCellGlyph(uint8_t ch) {
        return ch && ch<=ui_math_ink::MATH_SYM_COUNT ? ui_math_ink::cellFace(ch-1) : nullptr;
    }

    // Full seven-column infinity. Keep a separate packed loop so ordinary
    // six-pixel text never pays for an extra branch or store per scanline.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool drawEditorInfinity(int x,int y,bool caret,int mark,bool temporary) {
        if (!disp_buf || x<clip_x0 || x>clip_x1-6 || y<clip_y0 || y>clip_y1-11) return false;
        const bool odd=x&1;
        const PixelWord *table=textMasks(odd);
        const PixelWord last=odd ? 0x0f000000U : 0xf0000000U;
        constexpr PixelWord ink=(UI_COL_INK>>4)*UINT32_C(0x11111111);
        constexpr PixelWord white=(UI_COL_WHITE>>4)*UINT32_C(0x11111111);
        constexpr PixelWord dim=(UI_COL_MUTED>>4)*UINT32_C(0x11111111);
        constexpr PixelWord wash=(UI_COL_EDIT_MARK>>4)*UINT32_C(0x11111111);
        constexpr PixelWord ghost=(UI_COL_EDIT_GHOST>>4)*UINT32_C(0x11111111);
        const PixelWord paper=mark==2 ? ink : mark ? wash : white;
        const PixelWord fg=mark==2 ? white : temporary ? (mark ? ghost : dim) : ink;
        const PixelWord bar=caret ? table[48] : 0;
        const PixelWord base=paper^((paper^(mark==2 ? white : ink))&bar);
        const PixelWord blend=(paper^fg)&~bar;
        const uint8_t *glyph=ui_math_ink::infinity();
        uint8_t *row=disp_buf+y*disp_stride+(x>>1);
        for (int i=0;i<12;++i) {
            const PixelWord mask=table[glyph[i]>>2]|((glyph[i]&2) ? last : 0);
            PixelWord pixels=(mark==1 && i==11) ? ink : base^(blend&mask);
            if (mark>=4 && (i==0 || i==11)) {
                const PixelWord ends=table[((mark&1)?56:0)|((mark&2)?3:0)]|((mark&2)?last:0);
                pixels^=(pixels^ink)&ends;
            }
            const uint8_t end=pixels>>24;
            if (odd) {
                row[0]=(row[0]&0xf0)|(pixels&15);
                row[3]=end;
            } else {
                row[0]=pixels;
                row[3]=(row[3]&15)|(end&0xf0);
            }
            row[1]=pixels>>8;
            row[2]=pixels>>16;
            if (i<11) row+=disp_stride;
        }
        mark_dirty(x,y,x+6,y+11);
        return true;
    }

    // Opaque 6x12 editing cells, including a two-column insertion caret.
    // The odd-x Calc row shares both end bytes with its neighbours, unlike
    // the even-x function row. This entry point never paints a partial cell.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    bool drawEditorCell(int x,int y,char ch,bool caret,int mark=0,bool temporary=false) {
        if (ch==MathInfinity && (mark&MathCell))
            return drawEditorInfinity(x,y,caret,mark&~MathCell,temporary);
        if (!disp_buf || x<clip_x0 || x>clip_x1-5 || y<clip_y0 || y>clip_y1-11)
            return false;
        // Share the 6-bit glyph expansion table with text runs. One row
        // lookup includes the shaded paper, temporary-closer ink and dark
        // caret. Reverse video takes priority over the temporary cue.
        const PixelWord *table=textMasks(x&1);
        constexpr PixelWord ink=(UI_COL_INK>>4)*UINT32_C(0x11111111);
        constexpr PixelWord white=(UI_COL_WHITE>>4)*UINT32_C(0x11111111);
        constexpr PixelWord dim=(UI_COL_MUTED>>4)*UINT32_C(0x11111111);
        constexpr PixelWord wash=(UI_COL_EDIT_MARK>>4)*UINT32_C(0x11111111);
        constexpr PixelWord ghost=(UI_COL_EDIT_GHOST>>4)*UINT32_C(0x11111111);
        const bool math=mark&MathCell;
        mark&=~MathCell;
        const PixelWord paper=mark==2 ? ink : mark ? wash : white;
        const PixelWord fg=mark==2 ? white : temporary ? (mark ? ghost : dim) : ink;
        const PixelWord bar=caret ? table[48] : 0; // two leading pixels
        const PixelWord base=paper^((paper^(mark==2 ? white : ink))&bar);
        const PixelWord mask=(paper^fg)&~bar;
        const unsigned index=(unsigned char)ch;
        const uint8_t *glyph=math ? mathCellGlyph(index) : nullptr;
        if (!glyph) glyph=orp_Ascii_6x12+((index>=32 && index<=126) ? index-32 : 0)*12;
        uint8_t *row=disp_buf+y*disp_stride+(x>>1);
        for (int i=0; i<12; ++i) {
            PixelWord pixels=(mark==1 && i==11) ? ink : base^(mask&table[glyph[i]>>2]);
            if (mark>=4 && (i==0 || i==11)) {
                const PixelWord ends=table[((mark&1)?56:0)|((mark&2)?7:0)];
                pixels^=(pixels^ink)&ends;
            }
            if (x&1) {
                row[0]=(row[0]&0xf0)|(pixels&15);
                row[3]=(row[3]&15)|((pixels>>24)&0xf0);
            } else {
                row[0]=pixels;
            }
            row[1]=pixels>>8;
            row[2]=pixels>>16;
            if (i<11) row+=disp_stride;
        }
        mark_dirty(x,y,x+5,y+11);
        return true;
    }

    // Transparent, MSB-first math masks (6 or 7 columns, up to 10 rows).
    // Clip once per glyph, retain both outside nibbles, and report a
    // single dirty box instead of running the damage path per ink pixel.
    void draw_math_glyph(int x, int y, const uint8_t *rows, int w, int h, uint8_t fg) {
        if (!disp_buf || !rows || w<1 || w>7 || h<1 || h>10 ||
            x>clip_x1 || y>clip_y1 || x<clip_x0-6 || y<clip_y0-9) return;
        const int l=x<clip_x0 ? clip_x0 : x;
        const int t=y<clip_y0 ? clip_y0 : y;
        const int r=x+w-1>clip_x1 ? clip_x1 : x+w-1;
        const int b=y+h-1>clip_y1 ? clip_y1 : y+h-1;
        if (l>r || t>b) return;
        const unsigned odd=l&1, skip=l-x;
        const uint8_t visible=uint8_t(0xffU << (7-(r-l)));
        const uint8_t ink=pack_pair(fg);
        static const uint8_t masks[4]={0,15,240,255};
        for (int j=t;j<=b;++j) {
            uint8_t bits=uint8_t(((rows[j-y]<<skip)&visible)>>odd);
            if (!bits) continue;
            uint8_t *line=disp_buf+j*disp_stride+(l>>1);
            // At most seven pixels plus an odd start fit in one mask.
            for (int i=0;bits;++i,bits=uint8_t(bits<<2))
                line[i]^=(line[i]^ink)&masks[bits>>6];
        }
        mark_dirty(l,t,r,b);
    }

private:
    // A transparent 6px tail (short labels, last glyph, digits close
    // to the right edge) cannot always use the 4-glyph streaming path.
    // Blend at most two aligned words, not four byte pairs per row.
#ifdef __arm__
    __attribute__((target("arm"),optimize("O2")))
#endif
    void glyph6(int x,int y,int h,uint8_t color,const uint8_t *glyph) {
        const PixelWord *m=textMasks(x&1);
        const PixelWord ink=pack_pair(color)*UINT32_C(0x01010101);
        const int shift=(x&6)*4;
        auto row=reinterpret_cast<PixelWord *>(disp_buf+y*disp_stride)+x/8;
        for (int i=0;i<h;++i) {
            const PixelWord pattern=m[glyph[i]>>2];
            if (pattern) {
                row[0]^=(row[0]^ink)&(pattern<<shift);
                if ((x&7)>2) row[1]^=(row[1]^ink)&((pattern>>1)>>(31-shift));
            }
            if (i+1<h) row+=disp_stride/4;
        }
    }

public:
    void draw_char_ascii(int x0, int y0, char ch, uint8_t fontSize, uint8_t fg, int16_t bg) {
        if (disp_buf == NULL) return;
        unsigned char uch = (unsigned char)ch;
        if (uch < 0x20U || uch > 0x7EU) {
            return;
        }

        int font_w = (fontSize == 16U) ? 8 : 6;
        int font_h = 0;
        const unsigned char *pCh = NULL;

        switch (fontSize) {
        case 8:
            font_h = 8;
            pCh = VGA_Ascii_5x8 + (uch - 0x20U) * 8U;
            break;
        case 12:
            font_h = 12;
            pCh = orp_Ascii_6x12 + (uch - 0x20U) * 12U;
            break;
        case 16:
            font_h = 16;
            pCh = VGA_Ascii_8x16 + (uch - 0x20U) * 16U;
            break;
        default:
            return;
        }

        // A long panned formula can put hundreds of letters completely
        // outside the viewport. Reject them before the per-pixel edge path.
        if (x0>clip_x1 || y0>clip_y1 || x0<clip_x0-font_w+1 || y0<clip_y0-font_h+1)
            return;

        // Common path: two pixels per byte. A transparent odd-x glyph
        // has a zero mask at either outside nibble. Opaque odd-x and
        // clipped glyphs retain the scalar reference path.
        const int odd = x0 & 1;
        if ((bg == -1 || !odd) && x0 >= clip_x0 && y0 >= clip_y0 &&
            x0 <= clip_x1 - font_w + 1 && y0 <= clip_y1 - font_h + 1) {
            static const uint8_t masks[4] = {0, 15, 240, 255};
            const int pairs = font_w/2 + odd;
            const uint8_t ink = pack_pair(fg);
            if (font_w == 6 && bg == -1) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
                if (!(disp_w&7) && !((uintptr_t)disp_buf&3U)) {
                    glyph6(x0,y0,font_h,fg,pCh);
                    mark_dirty(x0,y0,x0+5,y0+font_h-1);
                    return;
                }
#endif
                // Matrix and history pages often render many 6px glyphs.
                // Skip blank rows, and expand 3 (odd x: 4) packed pairs.
                // Outside nibbles always have a zero mask.
                for (int i=0; i<font_h; ++i) {
                    unsigned bits = (pCh[i]&0xfcU)>>odd;
                    if (!bits) continue;
                    uint8_t *line = disp_buf+(y0+i)*disp_stride+(x0>>1);
                    line[0] ^= (line[0]^ink) & masks[bits>>6];
                    line[1] ^= (line[1]^ink) & masks[(bits>>4)&3];
                    line[2] ^= (line[2]^ink) & masks[(bits>>2)&3];
                    if (odd) line[3] ^= (line[3]^ink) & masks[bits&3];
                }
                mark_dirty(x0,y0,x0+5,y0+font_h-1);
                return;
            }
            const uint8_t paper = pack_pair((uint8_t)bg);
            const unsigned mask = font_w == 6 ? 0xfc : 0xff;
            for (int y = 0; y < font_h; ++y) {
                uint8_t *line = disp_buf + (y0+y)*disp_stride + (x0>>1);
                unsigned bits = (pCh[y] & mask) << (2-odd);
                for (int i = 0; i < pairs; ++i, bits <<= 2) {
                    uint8_t m = masks[(bits >> 8) & 3U];
                    uint8_t base = bg == -1 ? line[i] : paper;
                    line[i] = (uint8_t)((ink & m) | (base & ~m));
                }
            }
        } else {
            for (int y = 0; y < font_h; y++) {
                unsigned char bits = pCh[y];
                for (int x = 0; x < font_w; x++) {
                    if ((bits << x) & 0x80U) {
                        buf_set(x0 + x, y0 + y, fg);
                    } else if (bg != -1) {
                        buf_set(x0 + x, y0 + y, (uint8_t)bg);
                    }
                }
            }
        }
        mark_dirty(x0, y0, x0 + font_w - 1, y0 + font_h - 1);
    }

#ifdef EXISTOS_UI_ZH
private:
    void draw_ui_glyph(int x, int y, uint8_t fg, int16_t bg, const uint8_t *glyph);
public:
    typedef const uint8_t *(*Utf8Lookup)(uint32_t);
    int measure_utf8_px(const char *s) const { return UIFontMeasure(s); }
    // Plain paper, same 12px baseline. Reject clipped strings before writing
    // so the caller can repaint the original ellipsis policy unchanged.
    bool updateTaggedLabel12(int x,int y,int width,const char *old,const char *text);

    // Optional extension lookups are memory-only. Pointer needed until this glyph is drawn.
    void draw_utf8(int x, int y, int max_w, uint8_t size, uint8_t fg, int16_t bg,
                   const char *s, bool ellipsis=true, Utf8Lookup extension=nullptr, bool centered=false);
#endif

    int measure_text_px(const char *s, uint8_t fontSize) const {
#ifdef EXISTOS_UI_ZH
        if (UIFontIsLabel(s)) return UIFontMeasure(UIFontLabelStart(s), fontSize);
#endif
        const int adv = (fontSize == 16U) ? 8 : 6;
        return (s == NULL) ? 0 : (int)strlen(s) * adv;
    }

    void draw_text_raw(int x, int y, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL) return;
#ifdef EXISTOS_UI_ZH
        if (UIFontIsLabel(s)) {
            draw_utf8(x, y, INT32_MAX, fontSize, fg, bg, UIFontLabelStart(s), false);
            return;
        }
#endif
        const int adv = (fontSize == 16U) ? 8 : 6;
        beginFrame();
        textSpan(x,y,adv,fontSize,fg,bg,s,INT32_MAX);
        endFrame();
    }

    void draw_text_clipped(int x, int y, int max_w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || max_w <= 0) return;
#ifdef EXISTOS_UI_ZH
        if (UIFontIsLabel(s)) {
            draw_utf8(x, y, max_w, fontSize, fg, bg, UIFontLabelStart(s));
            return;
        }
#endif
        const int adv = (fontSize == 16U) ? 8 : 6;
        const int capacity = max_w / adv;
        if ((size_t)capacity >= strlen(s)) {
            draw_text_raw(x, y, fontSize, fg, bg, s);
            return;
        }
        const bool ellipsis = capacity >= 3;
        const int limit = ellipsis ? (capacity - 3) : capacity;
        beginFrame();
        if (x<=clip_x1) {
            textSpan(x,y,adv,fontSize,fg,bg,s,limit);
            if (ellipsis && x<=clip_x1-limit*adv) textSpan(x+limit*adv,y,adv,fontSize,fg,bg,"...",3);
        }
        endFrame();
    }

    void draw_text_centered(int x, int y, int w, uint8_t fontSize, uint8_t fg, int16_t bg, const char *s) {
        if (disp_buf == NULL || s == NULL || w <= 0) return;
#ifdef EXISTOS_UI_ZH
        if (UIFontIsLabel(s)) {
            draw_utf8(x,y,w,fontSize,fg,bg,UIFontLabelStart(s),true,nullptr,true);
            return;
        }
#endif
        const int tw=(int)strlen(s)*(fontSize==16U ? 8 : 6);
        if (tw <= w) {
            draw_text_raw(x + (w - tw) / 2, y, fontSize, fg, bg, s);
        } else {
            draw_text_clipped(x, y, w, fontSize, fg, bg, s);
        }
    }

    int draw_printf(uint32_t x0, uint32_t y0, uint8_t fontSize, uint8_t fg, int16_t bg, const char *format, ...) {
        if (disp_buf == NULL || format == NULL) return 0;

        char buffer[256];
        va_list aptr;
        va_start(aptr, format);
        int ret = vsnprintf(buffer, sizeof(buffer), format, aptr);
        va_end(aptr);
        if (ret <= 0) return ret;

        size_t len = (size_t)ret;
        if (len >= sizeof(buffer)) {
            len = sizeof(buffer) - 1U;
        }
        buffer[len] = '\0';

        draw_text_raw((int)x0, (int)y0, fontSize, fg, bg, buffer);
        return ret;
    }

    ~UI_Display() {
        releaseBuffer();
    }
};

// Shared metrics for a 6-pixel type grid. All helpers participate in the
// caller's damage transaction; no second buffer, heap or implicit full repaint.
struct UI_Chrome {
    static constexpr int row=16, dense=13, margin=5, right=251;
    static void browseFocus(UI_Display *d,int x,int y,int w,int h,bool selected,int base=UI_COL_WHITE) {
        d->draw_rect(x,y,w,h,-1,selected ? UI_COL_FOCUS_BG : base);
        if (selected) d->draw_rect(x,y+2,2,h-4,-1,UI_COL_FOCUS_FG);
    }
    static void rowFocus(UI_Display *d,int x,int y,int w,int h,bool selected,int base=UI_COL_WHITE) {
        browseFocus(d,x,y,w,h,selected,base);
    }
    static void tile(UI_Display *d,int x,int y,int w,int h,bool selected,int base=UI_COL_WHITE) {
        d->draw_rect(x,y,w,h,selected ? UI_COL_FOCUS_FG : -1,selected ? UI_COL_FOCUS_BG : base);
    }
    static void cap(UI_Display *d,int x,int y,char digit,bool) {
        d->draw_char_ascii(x+4,y+2,digit,8,UI_COL_MUTED,-1);
    }
    // Datum uses a border for a set of choices, not for every item.
    static void group(UI_Display *d,int x,int y,int w,int h,int base=UI_COL_WHITE) {
        d->draw_round_rect(x,y,w,h,UI_COL_GROUP,base);
    }
    static void deckTile(UI_Display *d,int x,int y,int w,int h,bool selected,int base) {
        // Any existing group edge is muted and independent of focus.
        if (base==UI_COL_WHITE) {
            d->draw_rect(x,y,w,h,-1,selected ? UI_COL_FOCUS_BG : base);
        } else {
            d->draw_round_rect(x,y,w,h,UI_COL_GROUP,selected ? UI_COL_FOCUS_BG : base);
        }
        if (selected) d->draw_rect(x+1,y+(h-11)/2,2,11,-1,UI_COL_FOCUS_FG);
    }
    static void index(UI_Display *d,int x,int y,char digit) {
        d->draw_round_rect(x,y,11,11,-1,UI_COL_INDEX);
        d->draw_char_ascii(x+3,y+2,digit,8,UI_COL_INK,-1);
    }
    static void identitySplit(UI_Display *d,int x) {
        d->draw_vline(x,3,9,UI_COL_GROUP);
    }
    // Light paper header. y=13 is the only always-on separator; leave
    // titles unboxed so the darker data and the focused element lead.
    static void topBar(UI_Display *d) {
        d->draw_rect(0,UI_TOPBAR_Y,256,UI_TOPBAR_H-1,-1,UI_COL_WHITE);
        d->draw_hline(0,255,UI_TOPBAR_Y+UI_TOPBAR_H-1,UI_COL_TOP_RULE);
    }
    static void topBadge(UI_Display *d,int x,int w,const char *s) {
        d->draw_round_rect(x,2,w,10,-1,UI_COL_INK);
        d->draw_text_raw(x+2,3,8,UI_COL_WHITE,-1,s);
    }
    // Also clear both corner pairs on a partial release of SHIFT.
    static void modifier(UI_Display *d,int x,bool shift) {
        d->draw_rect(x,2,16,10,-1,UI_COL_WHITE);
        if (shift) topBadge(d,x,16,"SH");
    }
    static void ribbon(UI_Display *d,const char *s,bool alert=false) {
        d->draw_rect(0,99,256,13,-1,alert ? UI_COL_HELP : UI_COL_CARD);
        #ifdef EXISTOS_UI_ZH
        const bool wide=UIFontIsLabel(s);
        #else
        const bool wide=false;
        #endif
        d->draw_text_centered(4,wide ? 99 : 102,248,wide ? 12 : 8,alert ? UI_COL_WHITE : UI_COL_HELP,-1,s);
    }
    // Shared 13px title band for paper sheets. "end" is an optional short
    // page/group label, never the value of a calculation. Reserve it before
    // drawing the title; a long translated label cannot displace its peer.
    static void sheetTitle(UI_Display *d,int x,int y,int w,const char *label,const char *end="") {
        const int room=w-12;
        if (room<=0) return;
        int endW=0;
        if (end && *end) {
            endW=d->measure_text_px(end,12);
            if (endW>room/2) endW=room/2;
        }
        if (label && *label)
            d->draw_text_clipped(x+6,y+1,room-(endW ? endW+6 : 0),12,UI_COL_INK,-1,label);
        if (endW) d->draw_text_clipped(x+w-6-endW,y+1,endW,12,UI_COL_HELP,-1,end);
    }
    // White title, 1px inside stroke. Skip the fill only when the caller
    // has already painted the whole region white in this frame.
    static void sheet(UI_Display *d,int x,int y,int w,int h,bool paperReady=false) {
        if (h>UI_SOFTKEY_Y-y) h=UI_SOFTKEY_Y-y;
        d->draw_rect(x,y,w,h,UI_COL_INK,paperReady ? -1 : UI_COL_WHITE);
        if (h>14) d->draw_hline(x+1,x+w-2,y+13,UI_COL_RULE);
    }
};

// Fit an integer number of complete, equally spaced rows. The unused
// scanlines are gutters (within one pixel of each other), not a partial
// item. A viewport at the end of a list can retain these same row anchors.
template<int Top,int Bottom,int Count,int Pitch> struct UI_RowBands {
    static_assert(Top>=0 && Top<Bottom && Count>0 && Pitch>0 &&
                  Count*Pitch<=Bottom-Top,"complete work-card rows");
    static constexpr int top=Top+(Bottom-Top-Count*Pitch)/2;
    static constexpr int end=top+Count*Pitch;
    static constexpr int pitch=Pitch,count=Count;
    static constexpr int at(int i) { return top+i*Pitch; }
    static constexpr int glyph(int i,int face) { return at(i)+(Pitch-face)/2; }
};

// Common work-area paper frame. Body geometry is not an input model;
// a directory, a set of fields and a key reference keep their own routing.
struct UI_WorkCard {
    static constexpr int x=6,y=UI_CONTENT_Y,w=244,h=UI_CONTENT_H;
    static constexpr int left=x+4,right=x+w-4,body=y+14,footer=99;
    static constexpr int fieldPitch=16,densePitch=14;
    using Rows5=UI_RowBands<body,y+h-1,5,fieldPitch>;
    using Rows6=UI_RowBands<body,y+h-1,6,13>;
    using RowsWithDetail=UI_RowBands<body,footer-1,5,densePitch>;

    static_assert(y==14 && y+h==UI_SOFTKEY_Y && footer+12==y+h-1);
    static void frame(UI_Display *d,bool paperReady=false) {
        UI_Chrome::sheet(d,x,y,w,h,paperReady);
    }
    static void title(UI_Display *d,const char *label,const char *end="") {
        UI_Chrome::sheetTitle(d,x,y,w,label,end);
    }
};
 
// Six cells on the physical panel. Keep the very last pixel (255,126)
// inside F6. Titles use the 6x12 face and fit six full characters, including
// the side bearings. A call may be nested in a larger damage transaction.
struct UI_SoftBar {
    static constexpr int width=LCD_PIX_W, count=UI_SOFTKEY_COUNT;
    static constexpr int line=UI_SOFTKEY_Y, bottom=line+UI_SOFTKEY_H-1;
    // Round to the nearest physical column, just as the plots round
    // their y-axis at the center of a symmetric range. For 256 pixels:
    // boundaries 0/43/85/128/171/213/256, widths 43/42/43/43/42/43.
    static constexpr int left(int i) { return (i*width+count/2)/count; }
    static_assert(width==256 && count==6,"panel softkey geometry");
    static_assert(FUNCKEY_ITEM_MAX_CHAR*6 <= width/count-2,"6x12 softkey label");

    static void label(UI_Display *d,int i,const char *s,bool active) {
        if (!s || !*s) return;
        d->draw_text_centered(left(i)+1,line+1,left(i+1)-left(i)-2,12,
                              active ? UI_COL_WHITE : UI_COL_TEXT,-1,s);
    }
    static void rail(UI_Display *d,int cells,bool shift,int current=-1,bool inverted=false) {
        d->draw_hline(0,left(cells)-1,line,shift ? UI_COL_INK : UI_COL_BORDER);
        if (current>=0 && current<cells)
            d->draw_hline((left(current)+left(current+1)-20)/2,
                          (left(current)+left(current+1)-20)/2+19,line,
                          inverted ? UI_COL_WHITE : UI_COL_INK);
    }
    static void paint(UI_Display *d,const char *const labels[count],int current=-1,
                      bool shift=false,bool firstOnly=false,int pressed=-1) {
        const int n=firstOnly ? 1 : count;
        d->beginFrame();
        d->draw_rect(0,line+1,left(n),bottom-line,-1,UI_COL_KEYBAR);
        d->draw_hline(0,left(n)-1,line,shift ? UI_COL_INK : UI_COL_BORDER);
        for (int i=0; i<n; ++i) {
            const bool on=i==pressed && labels[i] && *labels[i];
            const int last=left(i+1)-1;
            if (on) d->draw_box(left(i),line,last,bottom,-1,UI_COL_ACTION);
            else if (i+1<n && i+1!=pressed &&
                     labels[i] && *labels[i] && labels[i+1] && *labels[i+1])
                d->draw_vline(left(i+1),line+3,bottom-2,UI_COL_BORDER);
            label(d,i,labels[i],on);
            if (i==current && labels[i] && *labels[i])
                d->draw_rect((left(i)+last+1-20)/2,line,20,2,-1,on ? UI_COL_WHITE : UI_COL_INK);
        }
        d->endFrame();
    }
};

// Short form, alert and confirmation share a footprint, not a key handler.
struct UI_CompactCard {
    static constexpr int x=16,y=26,w=224,h=72;
    static constexpr int bodyW=w-12,footer=y+h-14;
    static_assert(y>=UI_CONTENT_Y && y+h<=UI_SOFTKEY_Y);
    static void frame(UI_Display *d) { UI_Chrome::sheet(d,x,y,w,h); }
    static void title(UI_Display *d,const char *label,const char *end="") {
        UI_Chrome::sheetTitle(d,x,y,w,label,end);
    }
};

class UI_Modal : public UI_CompactCard {
public:
    static void drawCard(UI_Display *disp, const char *title, const char *line1, const char *hint) {
        if (disp == NULL || !disp->hasBuffer()) return;
        const int mx=x,my=y,mw=w;

        disp->beginFrame();
        frame(disp);
        UI_CompactCard::title(disp,title);
        // Bounded labels fit these non-overlapping bands by construction.
        // Do not set/reset the display clip: a caller can be repainting one
        // damaged strip underneath a nested card.
        if (line1 && *line1)
            disp->draw_text_centered(mx+6,my+(hint && *hint ? 28 : 36),mw-12,12,UI_COL_TEXT,-1,line1);
        if (hint && *hint) {
            disp->draw_hline(mx+6,mx+mw-7,my+51,UI_COL_PILL_BG);
#ifdef EXISTOS_UI_ZH
            const bool wide=UIFontIsLabel(hint);
#else
            const bool wide=false;
#endif
            disp->draw_text_centered(mx+4,my+(wide ? 54 : 56),mw-8,wide ? 12 : 8,UI_COL_SECONDARY,-1,hint);
        }
        disp->endFrame();
    }
};

#define SH_FONTS 8
#define SH_DISPX 2
#define SH_DISPY 15
#define SH_DISPW 252
#define SH_DISPH 96
#define SH_CONSH (SH_DISPH / 8) /* 12 */
#define SH_CONSW (SH_DISPW / 6) /* 42 */

struct SimpShell {
    typedef void (*CmdCallback)(SimpShell *sh, const char *cmd);

    struct ShellDispLine {
        char col[SH_CONSW];
    } lin[SH_CONSH];

    uint32_t cx, cy;
    bool cursorBlink;
    bool cursor_displaying;
    bool needs_full_refresh;
    UI_Display *uidisp;
    CmdCallback cmd_cb;
    char cmd_buf[80];
    size_t cmd_len;
    size_t cmd_overflow;

    SimpShell(UI_Display *a_uidisp, CmdCallback cb = NULL)
        : cx(0), cy(0), cursorBlink(true), cursor_displaying(false),
          needs_full_refresh(false),
          uidisp(a_uidisp), cmd_cb(cb), cmd_len(0), cmd_overflow(0) {
        memset(lin, 0, sizeof(lin));
        memset(cmd_buf, 0, sizeof(cmd_buf));
    }

    void hideCursor() {
        if (!cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            cursor_displaying = false;
            return;
        }
        cursor_displaying = false;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->beginFrame();
        uidisp->draw_vline((int)px, (int)py, (int)(py + 7U), UI_COL_WHITE);
        if (lin[cy].col[cx] != '\0') {
            uidisp->draw_char_ascii((int)px, (int)py, lin[cy].col[cx], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
        }
        uidisp->endFrame();
    }

    void showCursor() {
        if (!cursorBlink || cursor_displaying || uidisp == NULL || cy >= SH_CONSH || cx >= SH_CONSW) {
            return;
        }
        cursor_displaying = true;
        uint32_t px = SH_DISPX + 6U * cx;
        uint32_t py = SH_DISPY + 8U * cy;
        uidisp->draw_vline((int)px, (int)py, (int)(py + 7U), UI_COL_INK);
    }

    void toggleCursor() {
        if (cursor_displaying) {
            hideCursor();
        } else {
            showCursor();
        }
    }

    void refresh() {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uidisp->beginFrame();
        uidisp->draw_box(0, UI_CONTENT_Y, LCD_PIX_W - 1, UI_CONTENT_Y + UI_CONTENT_H - 1, -1, UI_COL_WHITE);
        for (int i = 0; i < SH_CONSH; i++) {
            for (int j = 0; j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii(SH_DISPX + 6 * j, SH_DISPY + 8 * i,
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void refresh(uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1) {
        if (uidisp == NULL || !uidisp->hasBuffer()) return;
        uint32_t ry0 = (y0 < SH_CONSH) ? y0 : (SH_CONSH - 1U);
        uint32_t ry1 = (y1 <= SH_CONSH) ? y1 : SH_CONSH;
        if (ry1 <= ry0) ry1 = ry0 + 1U;
        uint32_t rx0 = (x0 < SH_CONSW) ? x0 : 0U;
        uint32_t rx1 = (x1 <= SH_CONSW) ? x1 : SH_CONSW;
        if (rx1 <= rx0) rx1 = rx0 + 1U;

        uidisp->beginFrame();
        uidisp->draw_box(SH_DISPX + 6U * rx0, SH_DISPY + 8U * ry0,
                         SH_DISPX + 6U * rx1 - 1U, SH_DISPY + 8U * ry1 - 1U,
                         -1, UI_COL_WHITE);
        for (uint32_t i = ry0; i < ry1 && i < SH_CONSH; i++) {
            for (uint32_t j = rx0; j < rx1 && j < SH_CONSW; j++) {
                if (lin[i].col[j] != '\0') {
                    uidisp->draw_char_ascii((int)(SH_DISPX + 6U * j), (int)(SH_DISPY + 8U * i),
                                            lin[i].col[j], SH_FONTS, UI_COL_TEXT, UI_COL_WHITE);
                }
            }
        }
        cursor_displaying = false;
        if (cursorBlink) {
            showCursor();
        }
        uidisp->endFrame();
    }

    void clear() {
        cx = 0;
        cy = 0;
        cursor_displaying = false;
        needs_full_refresh = true;
        memset(lin, 0, sizeof(lin));
    }

    void setCursorBlink(bool target) {
        cursorBlink = target;
        if (!target) {
            hideCursor();
        }
    }

    void scrollNoRedraw(uint32_t y) {
        if (y == 0U) {
            if (cy >= SH_CONSH) {
                y = 1U;
            } else {
                return;
            }
        }
        if (y > SH_CONSH) y = SH_CONSH;
        uint32_t i = 0;
        for (; i + y < SH_CONSH; i++) {
            lin[i] = lin[i + y];
        }
        cy = (i < SH_CONSH) ? i : (SH_CONSH - 1U);
        for (; i < SH_CONSH; i++) {
            memset(&lin[i], 0, sizeof(lin[i]));
        }
    }

    void putRaw(char c, bool &scrolled) {
        if (cy >= SH_CONSH) {
            scrollNoRedraw(0);
            scrolled = true;
        }
        if (cx < SH_CONSW && cy < SH_CONSH) {
            lin[cy].col[cx] = c;
        }
        cx++;
        if (cx >= SH_CONSW) {
            cx = 0;
            cy++;
            if (cy >= SH_CONSH) {
                scrollNoRedraw(0);
                scrolled = true;
            }
        }
    }

    void puts(const char *s) {
        if (s == NULL) return;
        if (uidisp != NULL) uidisp->beginFrame();
        hideCursor();
        uint32_t min_y = cy;
        const uint32_t start_y = cy;
        bool scrolled = false;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\r') {
                continue;
            } else if (ch == '\n') {
                cy++;
                cx = 0;
                if (cy >= SH_CONSH) {
                    scrollNoRedraw(0);
                    scrolled = true;
                }
                min_y = 0;
            } else if (ch == '\b') {
                if (cx > 0U) {
                    cx--;
                } else if (cy > 0U) {
                    cy--;
                    cx = SH_CONSW - 1U;
                    if (cy < min_y) min_y = cy;
                }
                if (cy < SH_CONSH && cx < SH_CONSW) {
                    lin[cy].col[cx] = 0;
                }
            } else {
                unsigned char uc = (unsigned char)ch;
                if (uc < 0x20U || uc > 0x7EU) {
                    ch = '.';
                }
                putRaw(ch, scrolled);
            }
        }
        if (scrolled || needs_full_refresh) {
            needs_full_refresh = false;
            refresh();
        } else {
            refresh(0, min_y, SH_CONSW, (cy > start_y ? cy : start_y) + 1U);
        }
        if (uidisp != NULL) uidisp->endFrame();
    }

    void printf(const char *fmt, ...) {
        if (fmt == NULL) return;
        char buf[160];
        va_list ap;
        va_start(ap, fmt);
        int n = vsnprintf(buf, sizeof(buf), fmt, ap);
        va_end(ap);
        if (n > 0) {
            puts(buf);
        }
    }

    void prompt() {
        cmd_overflow = 0;
        cmd_len = 0;
        cmd_buf[0] = '\0';
        puts("> ");
    }

    void clearInput() {
        cmd_overflow = 0;
        if (!cmd_len) return;
        // Let puts handle wrapping and refresh the affected lines just once.
        memset(cmd_buf, '\b', cmd_len);
        cmd_buf[cmd_len] = '\0';
        puts(cmd_buf);
        cmd_len = 0;
        cmd_buf[0] = '\0';
    }

    void handleInput(const char *s) {
        if (s == NULL) return;
        while (*s != '\0') {
            char ch = *s++;
            if (ch == '\n') {
                puts("\n");
                if (cmd_overflow) {
                    puts("Input too long; command not run.\n");
                    prompt();
                    continue;
                }
                char line[sizeof(cmd_buf)];
                memcpy(line, cmd_buf, cmd_len);
                line[cmd_len] = '\0';
                cmd_len = 0;
                cmd_buf[0] = '\0';
                if (cmd_cb != NULL) {
                    cmd_cb(this, line);
                }
                prompt();
            } else if (ch == '\b') {
                // First undo unshown keystrokes, then resume visible editing.
                if (cmd_overflow) { --cmd_overflow; continue; }
                if (cmd_len > 0U) {
                    cmd_len--;
                    cmd_buf[cmd_len] = '\0';
                    puts("\b");
                }
            } else if ((unsigned char)ch >= 0x20U && (unsigned char)ch <= 0x7EU) {
                if (cmd_len + 1U < sizeof(cmd_buf)) {
                    size_t start = cmd_len;
                    cmd_buf[cmd_len++] = ch;
                    while (cmd_len + 1U < sizeof(cmd_buf) &&
                           (unsigned char)*s >= 0x20U && (unsigned char)*s <= 0x7EU) {
                        cmd_buf[cmd_len++] = *s++;
                    }
                    cmd_buf[cmd_len] = '\0';
                    puts(cmd_buf + start);
                } else {
                    ++cmd_overflow;
                }
            }
        }
    }
};

#undef SH_FONTS
#undef SH_DISPX
#undef SH_DISPY
#undef SH_DISPW
#undef SH_DISPH
#undef SH_CONSH
#undef SH_CONSW

#endif
