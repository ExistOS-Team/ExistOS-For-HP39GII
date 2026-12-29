#pragma once
#include "Desk.h"

// Semantic workbench control damage, not a framebuffer cache. Six logical
// body bands plus the real header/softbar fit the existing one-byte paint
// mask. Quantity uses control bands 1 and 3 (each two rows high).
// All keys that may change the visible layout, an error tray, a result or a
// linked source transition fall back to the complete view.
namespace study {
struct FormDamage {
    using Bits=uint8_t;
    static constexpr Bits Header=64,Soft=128,Body=63,All=255;
    static constexpr Bits band(unsigned i){return Bits(1u<<i);}
    enum Kind:uint8_t { None,Chance,InferenceInput,InferenceResult,QuantityForm,Register,Field,Constant };
    struct Stamp {
        Kind kind=None;
        uint8_t shape=0,focus=0,first=0,flags=0;
        bool tab=false;
    };
    static unsigned inferenceRows(const chance::MeanInference &m){
        return m.why==chance::Status::OK&&!(m.kind==chance::MeanInference::Welch&&m.linked)?6:5;
    }
    static unsigned inferenceFirst(const chance::MeanInference &m,unsigned rows){
        return m.focus>=rows?m.focus-rows+1:0;
    }
    static Stamp capture(const Desk &s){
        if(s.error!=Error::None||s.pickerOpen())return {};
        const bool tab=s.hasRootTabs()&&s.tabs.focused;
        if(s.page==Probability&&!s.stats.menu&&!s.stats.result&&s.stats.why==chance::Status::OK){
            const auto &f=s.stats;
            if(!f.inference)return {Chance,uint8_t(unsigned(f.law)*5+unsigned(f.query)),f.focus,0,0,tab};
            const auto &m=s.sheet.inference;
            if(m.picking||m.why!=chance::Status::OK)return {};
            if(m.result)return {InferenceResult,uint8_t(m.kind),m.focus,0,m.side,false};
            return {InferenceInput,uint8_t(m.kind),m.focus,uint8_t(inferenceFirst(m,inferenceRows(m))),
                uint8_t(m.side|(m.linked?4:0)),false};
        }
        if(s.page==Units)return {QuantityForm,s.q.group,s.q.focus,0,0,tab};
        if(s.page==Constants)return {Constant,0,s.constant,0,uint8_t(s.const_units),tab};
        if(s.page==study::Bits&&s.reg.pad==Pad::Main)
            return {Register,s.reg.width,s.reg.row,0,uint8_t((unsigned(s.reg.pending)<<2)|(s.reg.signedView?2:0)|(s.reg.negZero?1:0)),tab};
        if(s.page==study::Bits&&s.reg.pad==Pad::Field)return {Field,s.reg.width,s.reg.field.focus,0,0,false};
        return {};
    }
    static bool compare(Stamp a,Stamp b,uint32_t key,Bits &damage){
        damage=0;
        if(a.kind==None||a.kind!=b.kind||a.shape!=b.shape||a.first!=b.first)return false;
        const bool focusMove=key==KEY_UP||key==KEY_DOWN||key==KEY_ENTER;
        const bool numeric=numericEditKey(key)||key==KEY_ON;
        const auto focusBits=[&](unsigned i,unsigned j){
            return a.focus!=b.focus||a.tab!=b.tab?Bits(band(i)|band(j)):Bits(0);
        };
        const Bits tabBits=a.tab!=b.tab?Bits(Header|Soft):Bits(0);
        // Top-tab focus owns keys; body focus is removed/restored, not
        // propagated to data. A root-tab switch changes Kind/shape.
        switch(a.kind){
        case Chance:
            if(a.tab!=b.tab||focusMove)damage=Bits(focusBits(a.focus,b.focus)|tabBits);
            else if(numeric||key==KEY_F3)damage=band(b.focus);
            else return false;
            return true;
        case InferenceInput:
        case InferenceResult:
            if(a.flags!=b.flags)return false;
            if(focusMove||(a.kind==InferenceResult&&(key==KEY_F2||key==KEY_LEFT||key==KEY_RIGHT))){
                damage=focusBits(a.focus-a.first,b.focus-b.first);return true;
            }
            if(a.kind==InferenceInput&&numeric){damage=band(b.focus-b.first);return true;}
            return false;
        case QuantityForm:
            if(a.tab!=b.tab||focusMove){
                damage=Bits(focusBits(1+2*a.focus,1+2*b.focus)|tabBits);return true;
            }
            if(!a.tab&&(numeric||key==KEY_LEFT||key==KEY_RIGHT||key==KEY_F4||key==KEY_NUM)){
                // Input may move from source to result; both displayed
                // numbers, direction/provenance context and validation
                // tray depend on the same exact quantity.
                damage=band(0)|band(1)|band(3)|band(5);return true;
            }
            return false;
        case Register:
            if((a.flags&~1)!=(b.flags&~1))return false;
            if(a.tab!=b.tab||key==KEY_UP||key==KEY_DOWN){
                damage=Bits(focusBits(a.focus,b.focus)|tabBits);
                if(a.focus!=b.focus&&(a.focus==1||b.focus==1))damage|=Soft;
                if((a.flags^b.flags)&1)damage|=band(0);
                return true;
            }
            return false;
        case Field:
            if(focusMove){damage=focusBits(a.focus,b.focus);return true;}
            if(numeric||key==KEY_LEFT||key==KEY_RIGHT){
                damage=band(b.focus)|band(5);
                if(b.focus<2)damage|=band(3)|band(4);
                return true;
            }
            return false;
        case Constant:
            if(a.tab!=b.tab){damage=tabBits;return true;}
            if(key==KEY_UP||key==KEY_DOWN||key==KEY_LEFT||key==KEY_RIGHT){
                if(a.focus!=b.focus)damage=Body;return true;
            }
            if(key==KEY_F4&&a.flags!=b.flags){damage=band(4)|Soft;return true;}
            return false;
        default:return false;
        }
    }
};

// Every affected semantic band uses the original full-paint leaf. Begin
// and end frames at the band boundary, not at each glyph; clear only
// where a leaf has transparent/unpainted areas (e.g. changed help text).
struct FormBands {
    UI_Display *d;
    FormDamage::Bits bits;
    bool partial()const{return bits!=FormDamage::All;}
    bool wants(FormDamage::Bits m)const{return (bits&m)!=0;}
    bool start(FormDamage::Bits m,int y=0,int height=0)const{
        if(!wants(m))return false;
        if(partial()){
            d->beginFrame();
            if(height)d->fillBand(0,y,LCD_PIX_W,height,UI_COL_WHITE);
        }
        return true;
    }
    void end()const{if(partial())d->endFrame();}
};
} // namespace study
