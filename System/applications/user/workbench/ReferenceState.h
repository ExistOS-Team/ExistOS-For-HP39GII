#pragma once
#include "Measures.h"
#include "GridNavigation.h"
#include "../calc/CalcDecimal.h"

namespace study {
struct Quantity {
    // During a chain raw remains the original typed decimal token. The
    // current source's display is derived separately. In reverseEdit mode,
    // raw holds the Result (dst) token and Input (src) is live reverse-converted.
    char raw[25];
    uint8_t group, src, dst, focus, fromConstant, anchorSrc;
    bool fresh:1,chained:1,reverseEdit:1;
    void clearAnchor() {chained=false;fromConstant=0;}
    Error toFrom(unsigned source,unsigned target,char (&out)[32]) const {
        double x,y;
        const Error input=quantityInput(group,source,raw,x);
        if(input!=Error::None)return input;
        const Error e=convert(group,source,target,x,y);
        if(e==Error::None) {
            if(target==source) strcpy(out,raw);
            else calc_decimal::format(out,y,14);
        }
        return e;
    }
    Error to(unsigned target,char (&out)[32]) const {
        if(reverseEdit)return toFrom(dst,target,out);
        const unsigned source=chained?anchorSrc:src;
        double x,y;
        const Error input=quantityInput(group,source,raw,x);
        if(input!=Error::None)return input;
        const Error e=convert(group,source,target,x,y);
        if(e==Error::None) {
            if(chained&&target==anchorSrc) strcpy(out,raw);
            else calc_decimal::format(out,y,14);
        }
        return e;
    }
    Error answer(char (&out)[32])const {
        if(reverseEdit){strcpy(out,raw);return Error::None;}
        return to(dst,out);
    }
    Error sourceText(char (&out)[32])const {
        if(reverseEdit)return toFrom(dst,src,out);
        if(!chained){strcpy(out,raw);return Error::None;}
        return to(src,out);
    }
    Error materialize(bool keepResult=false) {
        if(keepResult?(!reverseEdit):(chained||reverseEdit)) {
            char text[32];const Error e=keepResult?answer(text):sourceText(text);
            if(e!=Error::None)return e;
            if(strlen(text)>=sizeof(raw))return Error::Full;
            strcpy(raw,text);
        }
        reverseEdit=keepResult;
        clearAnchor();return Error::None;
    }
    Error selectGroup(unsigned g) {
        if(group==g)return Error::None;
        const Error e=materialize(false);if(e!=Error::None)return e;
        group=uint8_t(g);src=0;dst=1;focus=0;fresh=true;
        return Error::None;
    }
    Error selectUnit(unsigned unit) {
        uint8_t &v=focus?dst:src;
        if(v==unit)return Error::None;
        if(!focus||reverseEdit) {
            const Error e=materialize(false);if(e!=Error::None)return e;
        }
        v=uint8_t(unit);fresh=true;return Error::None;
    }
    Error advance(bool reverse) {
        if(reverseEdit) {
            const Error e=materialize(false);
            if(e!=Error::None)return e;
        }
        char result[32];const Error e=answer(result);
        if(e!=Error::None)return e;
        if(strlen(result)>=sizeof(raw))return Error::Full;
        if(!chained){anchorSrc=src;chained=true;}
        const unsigned old=src;src=dst;
        if(reverse)dst=uint8_t(old);
        focus=1;fresh=true;return Error::None;
    }
};

enum class RefMenu : uint8_t { None, Units, Groups, Constants, Categories, Convert, Actions, Widths, WidthConfirm, FloatActions };
struct RefPicker {
    RefMenu menu;
    uint8_t index,category;
    bool fromList;
    bool open()const{return menu!=RefMenu::None;}
    void show(RefMenu k,unsigned i) {menu=k;index=uint8_t(i);}
    void close(){menu=RefMenu::None;fromList=false;}
    unsigned constantRow(unsigned id)const {
        const unsigned n=categoryCount(category);
        for(unsigned i=0;i<n;++i)if(categoryIndex(category,i)==id)return i;
        return 0;
    }
};
// Compute once per frame, from the exact same input anchor / affine or log
// conversion used by the primary editor. This only reads the original draft.
struct UnitPreview {
    unsigned group,source;double x;
    Error error;
    static UnitPreview quantity(const Quantity &q) {
        const unsigned src=q.reverseEdit?q.dst:(q.chained?q.anchorSrc:q.src);
        UnitPreview p{q.group,src,0,Error::None};
        p.error=quantityInput(p.group,p.source,q.raw,p.x);return p;
    }
    static UnitPreview constant(const Constant &c) {
        UnitPreview p{0,0,0,Error::Operand};
        if(constantFamily(c,p.group,p.source))p.error=quantityInput(p.group,p.source,c.display,p.x);
        return p;
    }
    Error value(unsigned target,double &v)const {return error==Error::None?convert(group,source,target,x,v):error;}
};
}
