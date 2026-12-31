#pragma once

#include "UIFont.h"
#include <stdint.h>
#include <string.h>

namespace fileread {

// Two fixed windows, no retained FAT handle, no offset table proportional to
// file size. Whole physical lines are preferred at the 1920-byte seams. For
// an exceptionally long line a seam is a soft wrap at a complete UTF-8 atom;
// its reset is reproducible forwards, backwards or after a jump to EOF.
constexpr unsigned WindowBytes=1920, Look=112, Lead=3;
constexpr unsigned Capacity=WindowBytes+Look+Lead+1;
constexpr unsigned Columns=40, TextBytes=Columns*2+1, PageRows=12;
constexpr unsigned AnchorStride=64, AnchorCount=1+Capacity/AnchorStride;

struct Source {
    void *owner;
    bool (*read)(void *,uint32_t,char *,unsigned);
};
struct Span { const char *begin, *end; };
struct Page {
    uint32_t row[PageRows+1]{}; // includes the byte after the last row
    unsigned count=0;
    bool wide=false;
};

using GlyphVisitor=void (*)(void *,uint32_t);
inline const char *line(const char *p,const char *end,char *out=nullptr,
                        bool *wide=nullptr,GlyphVisitor glyph=nullptr,void *ctx=nullptr) {
    unsigned cols=0, n=0;
    while(p<end && *p!='\r' && *p!='\n' && cols<Columns){
        const char *q=p;
        uint32_t cp=uint8_t(*q);
        if(cp<128) ++q;
        else {
            cp=UIFontNext(q,end);
            // Invalid bytes in logs/binary remain a legible one-cell dot.
            // The actual UTF-8 encoding of U+FFFD retains its two cells.
            if(cp==0xfffd && q-p==1)cp='.';
        }
        const unsigned cells=cp<128?1:2;
        if(cols+cells>Columns)break;
        if(cp>=128){
            if(wide)*wide=true;
            if(glyph)glyph(ctx,cp);
        }
        if(out){
            if(cp<128)out[n++]=cp=='\t'?' ':cp<32||cp==127?'.':char(cp);
            else { memcpy(out+n,p,q-p);n+=unsigned(q-p); }
        }
        cols+=cells;p=q;
    }
    if(out)out[n]=0;
    if(p<end && *p=='\r')++p;
    if(p<end && *p=='\n')++p;
    return p;
}

class Reader {
    static constexpr uint32_t NoWindow=UINT32_MAX;
    struct Window {
        uint32_t nominal=NoWindow, origin=0, first=0, last=0;
        uint16_t marks[AnchorCount];
        char bytes[Capacity];
        bool contains(uint32_t at)const{return nominal!=NoWindow&&first<=at&&at<last;}
        const char *ptr(uint32_t at)const{return bytes+(at-origin);}
        uint32_t offset(const char *p)const{return origin+uint32_t(p-bytes);}
        uint32_t boundary(uint32_t at,uint32_t size)const {
            if(!at||at==size)return at;
            const char *p=ptr(at);
            if(p[-1]=='\n'||(p[-1]=='\r'&&*p!='\n'))return at;
            const uint32_t room=size-at;
            const unsigned scan=room<Look?unsigned(room):Look;
            for(unsigned i=0;i<scan;++i){
                if(p[i]=='\n')return at+i+1;
                if(p[i]=='\r')return at+i+1+(i+1<room&&p[i+1]=='\n');
            }
            // No nearby physical break. If the nominal seam is a
            // continuation of a *valid* encoded atom, take the whole atom.
            if((uint8_t(*p)&0xc0)!=0x80)return at;
            const char *const limit=p+(room<4?room:4);
            for(unsigned back=1;back<=Lead && back<=at-origin;++back){
                if((uint8_t(p[-int(back)])&0xc0)==0x80)continue;
                const char *q=p-back;
                UIFontNext(q,limit);
                if(q>p)return offset(q);
                break;
            }
            return at;
        }
        void index(){
            const char *const stop=ptr(last);
            unsigned i=0;
            for(const char *p=ptr(first);p<stop;){
                const char *const q=line(p,stop);
                while((i*AnchorStride)<offset(q)-first){
                    marks[i++]=uint16_t(offset(p)-first);
                }
                p=q;
            }
        }
        uint32_t align(uint32_t at)const {
            const char *const stop=ptr(last);
            const char *const want=ptr(at);
            const char *p=ptr(first+marks[(at-first)/AnchorStride]);
            for(;;){
                const char *const q=line(p,stop);
                if(q>want)return offset(p);
                p=q;
            }
        }
    };

    Window window_[2];
    unsigned recent_=0;
    uint32_t size_, revision_=0;
    static uint32_t nominal(uint32_t at){return at-at%WindowBytes;}

    Window *fetch(uint32_t base,const Source &io){
        for(unsigned i=0;i<2;++i)if(window_[i].nominal==base){recent_=i;return &window_[i];}
        unsigned use=window_[0].nominal==NoWindow?0:window_[1].nominal==NoWindow?1:recent_^1;
        Window &w=window_[use];
        w.nominal=NoWindow;
        const uint32_t origin=base>=Lead?base-Lead:0;
        const uint32_t split=size_-base<WindowBytes?size_:base+WindowBytes;
        const uint32_t end=size_-split<Look+1?size_:split+Look+1;
        if(!io.read(io.owner,origin,w.bytes,unsigned(end-origin)))return nullptr;
        w.origin=origin;
        w.first=w.boundary(base,size_);
        w.last=w.boundary(split,size_);
        w.index();
        w.nominal=base;recent_=use;++revision_;
        return &w;
    }
    Window *locate(uint32_t at,const Source &io) {
        for(unsigned i=0;i<2;++i)if(window_[i].contains(at)){recent_=i;return &window_[i];}
        const uint32_t base=nominal(at);
        auto *w=fetch(base,io);
        if(!w||w->contains(at))return w;
        // All seams round forward. This byte is on the previous window's
        // trailing fragment, not an invalid or character-interior row.
        if(!base||at>=w->first)return nullptr;
        w=fetch(base-WindowBytes,io);
        return w&&w->contains(at)?w:nullptr;
    }
    const Window *cached(uint32_t at)const{
        for(const auto &w:window_)if(w.contains(at))return &w;
        return nullptr;
    }

public:
    explicit Reader(uint32_t size):size_(size){}
    uint32_t size()const{return size_;}
    uint32_t revision()const{return revision_;}

    bool align(uint32_t &at,const Source &io){
        if(at>=size_){at=size_;return true;}
        auto *w=locate(at,io);
        if(!w)return false;
        at=w->align(at);return true;
    }
    bool move(uint32_t &at,int steps,const Source &io){
        // The ordinary caller supplies a known row start; EOF is a
        // legitimate starting point for a reverse seek.
        while(steps<0&&at){
            uint32_t prev=at-1;
            if(!align(prev,io))return false;
            at=prev;++steps;
        }
        while(steps>0&&at<size_){
            auto *w=locate(at,io);
            if(!w)return false;
            at=w->offset(line(w->ptr(at),w->ptr(w->last)));--steps;
        }
        return true;
    }
    bool page(uint32_t at,Page &out,const Source &io){
        out.count=0;out.wide=false;out.row[0]=at;
        // At most two actual windows can contribute to one screen;
        // one 40-column row uses at most 80 content bytes plus CRLF.
        static_assert(PageRows*(TextBytes+1)<WindowBytes-Look,"two-window viewport");
        while(out.count<PageRows && at<size_){
            auto *w=locate(at,io);
            if(!w)return false;
            at=w->offset(line(w->ptr(at),w->ptr(w->last),nullptr,&out.wide));
            out.row[++out.count]=at;
        }
        return true;
    }
    // Drawing and full repaint consume only bytes already in the viewport.
    bool render(uint32_t at,char *out,GlyphVisitor glyph=nullptr,void *ctx=nullptr)const{
        if(auto *w=cached(at)){line(w->ptr(at),w->ptr(w->last),out,nullptr,glyph,ctx);return true;}
        if(out)*out=0;
        return false;
    }
    unsigned spans(uint32_t at,uint32_t end,Span (&out)[2])const{
        unsigned n=0;
        while(at<end&&n<2){
            auto *w=cached(at);
            if(!w)break;
            const uint32_t stop=end<w->last?end:w->last;
            out[n++]={w->ptr(at),w->ptr(stop)};
            at=stop;
        }
        return n;
    }
    unsigned resident(Span (&out)[2])const{
        unsigned n=0;
        for(const auto &w:window_)if(w.nominal!=NoWindow&&w.first<w.last)
            out[n++]={w.ptr(w.first),w.ptr(w.last)};
        return n;
    }
};

static_assert(sizeof(Reader)<=4300,"bounded active viewer state");
} // namespace fileread
