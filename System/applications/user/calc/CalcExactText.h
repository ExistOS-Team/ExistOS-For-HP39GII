#pragma once
// Exact output for small, fully certified numeric arrays. The Giac result
// remains the sole answer; a rejection here goes back to its own printer.
// Uses the checked magnitude convention of CalcEngine::writeGridInt.
namespace CalcExactText {
using namespace giac;
struct Writer {
    char data[CALC_OUT_MAX];
    char *p;
    Writer() : p(data) {}
    bool room(unsigned n) const {return unsigned(p-data)+n<sizeof(data);}
    bool integer(const gen &z) {
        if (!gridInt(z) || !room(11)) return false;
        p=writeGridInt(p,z.val);return true;
    }
    bool rational(const gen &z) {
        if (z.type==_INT_) return integer(z);
        if (z.type!=_FRAC || !z._FRACptr || !gridInt(z._FRACptr->den) ||
            z._FRACptr->den.val<2 || !integer(z._FRACptr->num) || !room(1)) return false;
        *p++='/';return integer(z._FRACptr->den);
    }
    static const vecteur *args(const gen &z) {
        const gen &v=z._SYMBptr->feuille;
        return v.type==_VECT && v.subtype==_SEQ__VECT && v._VECTptr &&
               v._VECTptr->size()==2 ? v._VECTptr : nullptr;
    }
    bool scalar(const gen &z) {
        if (z.type!=_SYMB) return rational(z);
        const gen *root=&z;
        if (z.is_symb_of_sommet(at_neg)) {
            if (!room(1))return false;
            *p++='-';root=&z._SYMBptr->feuille;
        } else if (z.is_symb_of_sommet(at_prod)) {
            const vecteur *a=args(z);
            if (!a) return false;
            const gen &factor=a->front();
            if ((factor.type==_INT_ && factor.val>=-1 && factor.val<=1) ||
                !rational(factor) || !room(1)) return false;
            *p++='*';root=&a->back();
        }
        if (!root->is_symb_of_sommet(at_pow))return false;
        const vecteur *a=args(*root);
        if (!a || !gridInt(a->front()) || a->front().val<=1 || a->back().type!=_FRAC ||
            a->back()!=plus_one_half || !room(17)) return false;
        memcpy(p,"sqrt(",5);p=writeGridInt(p+5,a->front().val);*p++=')';return true;
    }
    bool array(const gen &z,unsigned d) {
        if (!d || !z._VECTptr || !room(7)) return false;
        if (z.subtype==_LIST__VECT) {memcpy(p,"list",4);p+=4;}
        else if (z.subtype==_MATRIX__VECT) {memcpy(p,"matrix",6);p+=6;}
        else if (z.subtype) return false;
        *p++='[';
        bool comma=false;
        for (const auto &v:*z._VECTptr) {
            if (ctrl_c || interrupted || !room(1)) return false;
            if (comma) *p++=',';
            if (!(v.type==_VECT ? array(v,d-1) : scalar(v))) return false;
            comma=true;
        }
        if (!room(1))return false;
        *p++=']';return true;
    }
};
static __attribute__((noinline)) bool print(const gen &z,context *ctx,char *out) {
    if (!os_shell || calc_mode(ctx) || xcas_mode(ctx) || rpn_mode(ctx) || python_compat(ctx) ||
        (integer_format(ctx) && integer_format(ctx)!=10))return false;
    Writer w;
    if (!w.array(z,4)) return false;
    *w.p=0;memcpy(out,w.data,w.p-w.data+1);return true;
}
}
