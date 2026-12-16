#pragma once

// Only top-level Calc expand(expr). Do not change ordinary arithmetic,
// compound commands, user bindings or any internal Giac expansion.
namespace CalcExpand {
struct Term { unsigned key; int value; };

struct Poly {
    Term terms[16];
    unsigned n, degree;

    // Keep distinct monomials in descending lexicographic order. Each
    // coefficient fits a signed word except INT_MIN; so does its negation.
    bool add(unsigned key, long long value) {
        unsigned j=0;
        while (j<n && terms[j].key>key) ++j;
        const bool found=j<n && terms[j].key==key;
        if (found) value+=terms[j].value;
        if (value>INT32_MAX || value< -INT32_MAX) return false;
        if (!value) {
            if (found) {
                for (--n;j<n;++j) terms[j]=terms[j+1];
            }
            return true;
        }
        if (!found) {
            if (n==16) return false;
            for (unsigned i=n++;i>j;--i) terms[i]=terms[i-1];
        }
        terms[j]={key,int(value)};
        return true;
    }

    bool multiply(const Poly &b, unsigned &work) {
        // One nibble per exponent. Total degree <=12 rules out a
        // cross-variable carry; |a*b+c| <= (2^31-1)*2^31 fits int64.
        if (degree+b.degree>12 || n*b.n>work) return false;
        work-=n*b.n;
        Poly t={};
        t.degree=degree+b.degree;
        for (unsigned i=0;i<n;++i) {
            if (giac::ctrl_c || giac::interrupted) return false;
            for (unsigned j=0;j<b.n;++j)
                if (!t.add(terms[i].key+b.terms[j].key,
                           (long long)terms[i].value*b.terms[j].value)) return false;
        }
        *this=t;
        return true;
    }
};

struct Reader {
    giac::context *ctx;
    const giac::gen *names[3];
    unsigned count, left, work;
    bool distribute;

    bool read(const giac::gen &e, Poly &out, unsigned depth) {
        using namespace giac;
        if (!depth || !left || ctrl_c || interrupted) return false;
        --left;
        if (e.type==_INT_ && !e.subtype) return out.add(0,e.val);
        if (e.type==_IDNT && !e.subtype) {
            const char *id=e._IDNTptr->id_name;
            if (!id || id[0]<'a' || id[0]>'z' || id[1] || *id=='e' || *id=='i') return false;
            unsigned i=0;
            while (i<count && *names[i]->_IDNTptr->id_name!=*id) ++i;
            if (i==count) {
                if (i==3 || ctx->tabptr->find(id)!=ctx->tabptr->end()) return false;
                names[count++]=&e;
            }
            out.degree=1;
            return out.add(1U<<(8-4*i),1);
        }
        if (e.type!=_SYMB) return false;
        const gen &a=e._SYMBptr->feuille;
        if (e.is_symb_of_sommet(at_neg)) {
            if (!read(a,out,depth-1)) return false;
            for (unsigned i=0;i<out.n;++i) out.terms[i].value=-out.terms[i].value;
            return true;
        }
        if (a.type!=_VECT || a.subtype!=_SEQ__VECT || a._VECTptr->size()<2) return false;
        const vecteur &v=*a._VECTptr;
        if (e.is_symb_of_sommet(at_pow)) {
            if (v.size()!=2 || v[1].type!=_INT_ || v[1].subtype || v[1].val<2 ||
                v[1].val>12 || !read(v[0],out,depth-1)) return false;
            const Poly base=out;
            distribute|=base.n>1;
            for (int i=1;i<v[1].val;++i) if (!out.multiply(base,work)) return false;
            return true;
        }
        const bool plus=e.is_symb_of_sommet(at_plus);
        if (!plus && !e.is_symb_of_sommet(at_prod)) return false;
        if (!read(v[0],out,depth-1)) return false;
        for (unsigned i=1;i<v.size();++i) {
            Poly b={};
            if (!read(v[i],b,depth-1)) return false;
            if (plus) {
                if (b.degree>out.degree) out.degree=b.degree;
                for (unsigned j=0;j<b.n;++j)
                    if (!out.add(b.terms[j].key,b.terms[j].value)) return false;
            } else {
                distribute|=out.n>1 || b.n>1;
                if (!out.multiply(b,work)) return false;
            }
        }
        return true;
    }

    // The existing typesetter parses products and sums left to right.
    // A dense second term can push an otherwise printable answer past
    // its 12-level layout budget. Prefer the usual order; move only
    // terms which would prevent a flat sum fitting that same budget.
    unsigned height(const Term &a,bool first) const {
        const bool sign=first && a.value<0;
        unsigned h=!a.key || (a.value!=1 && a.value!=-1) ? 1U+sign : 0;
        for (unsigned j=0;j<count;++j) {
            const unsigned k=(a.key>>(8-4*j))&15;
            if (!k) continue;
            const unsigned v=k==1 ? 1 : 2;
            h=h ? 1+(h>v ? h : v) : v+sign;
        }
        return h;
    }

    void layoutOrder(Poly &p) const {
        // Term height <=5: eight terms always fit, thirteen never do.
        if (p.n<=8 || p.n>12) return;
        Poly q=p;
        for (unsigned i=0;i<q.n;++i) {
            const unsigned limit=12-q.n+(i ? i : 1);
            if (limit>=5) break;
            unsigned j=i;
            while (j<q.n && height(q.terms[j],i==0)>limit) ++j;
            if (j==q.n) return; // keep the original order when impossible
            const Term t=q.terms[j];
            while (j>i) { q.terms[j]=q.terms[j-1]; --j; }
            q.terms[i]=t;
        }
        p=q;
    }

    // Default printer, ASCII integers and single-letter names only.
    // The same bytes must fit both the result and CopyR. Check this
    // before allocating any answer tree, not by running normal twice.
    bool fits(const Poly &p) const {
        unsigned bytes=0;
        for (unsigned i=0;i<p.n;++i) {
            const Term &a=p.terms[i];
            bytes+=i!=0 || a.value<0;
            unsigned c=a.value<0 ? -a.value : a.value;
            bool factor=c!=1 || !a.key;
            if (factor) do { ++bytes; } while ((c/=10)!=0);
            for (unsigned j=0;j<count;++j) {
                const unsigned k=(a.key>>(8-4*j))&15;
                if (!k) continue;
                bytes+=factor ? 2 : 1; // '*' and name, or name alone
                factor=true;
                if (k>1) bytes+=k<10 ? 2 : 3;
            }
        }
        return bytes<CALC_EXPR_MAX && bytes<CALC_OUT_MAX;
    }

    // Names are read in order of first appearance. Only integer powers
    // of letters, never powers of products, remain in the answer.
    __attribute__((noinline)) giac::gen emit(const Poly &p) const {
        using namespace giac;
        if (!p.n) return 0;
        vecteur sum;
        sum.reserve(p.n);
        for (unsigned i=0;i<p.n;++i) {
            if (ctrl_c || interrupted) return undef;
            const Term &a=p.terms[i];
            if (!a.key) { sum.push_back(a.value); continue; }
            const int c=a.value<0 ? -a.value : a.value;
            vecteur factors;
            factors.reserve(count+1);
            if (c!=1) factors.push_back(c);
            for (unsigned j=0;j<count;++j) {
                const int k=(a.key>>(8-4*j))&15;
                if (k==1) factors.push_back(*names[j]);
                else if (k) factors.push_back(symbolic(at_pow,makesequence(*names[j],k)));
            }
            gen term=factors.size()==1 ? factors.front() :
                gen(symbolic(at_prod,gen(factors,_SEQ__VECT)));
            sum.push_back(a.value<0 ? gen(symbolic(at_neg,term)) : term);
        }
        return sum.size()==1 ? sum.front() : gen(symbolic(at_plus,gen(sum,_SEQ__VECT)));
    }
};

static __attribute__((noinline)) bool polynomial(const giac::gen &e,giac::gen &out,giac::context *ctx) {
    using namespace giac;
    if (e.type!=_SYMB || !ctx || ctx->previous || !ctx->tabptr ||
        approx_mode(ctx) || complex_mode(ctx) || complex_variables(ctx) ||
        increasing_power(ctx) || python_compat(ctx) || calc_mode(ctx) || xcas_mode(ctx) ||
        (integer_format(ctx) && integer_format(ctx)!=10) || step_infolevel(ctx) ||
        autosimplify(ctx)!="regroup" || keep_algext(ctx) || !convert_rootof(ctx)) return false;
    Reader reader={ctx,{},0,40,384,false};
    Poly p={};
    const bool parsed=reader.read(e,p,8);
    if (ctrl_c || interrupted) { out=undef; return true; }
    if (!parsed || !reader.count || !reader.distribute) return false;
    reader.layoutOrder(p);
    if (!reader.fits(p)) return false;
    // taille counts at most sign + product + coefficient + 3*(power +
    // letter + exponent) per term, plus one sum: 193 < 256.
    out=reader.emit(p);
    return true;
}
}

