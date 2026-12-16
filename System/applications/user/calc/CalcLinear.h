#pragma once

// Optional top-level Calc shortcut only. No modification to Giac's
// solver, its internal calls, user bindings or the DEC expression.
namespace CalcLinear {
struct System {
    static constexpr int LIMIT=512;
    unsigned n, left;
    char names[3];
    int a[3][4]; // first n columns are the variables in requested order

    static bool small(int i) { return i>=-LIMIT && i<=LIMIT; }

    static char letter(const giac::gen &v) {
        if (v.type!=giac::_IDNT || v.subtype) return 0;
        const char *id=v._IDNTptr->id_name;
        return id && id[0]>='a' && id[0]<='z' && !id[1] && *id!='e' && *id!='i' ? *id : 0;
    }

    // Accumulate only literal integer multiples, sums and unary minuses.
    // Even a zero factor cannot hide an unproved subexpression.
    bool read(const giac::gen &e,int *row,int scale,unsigned depth) {
        using namespace giac;
        if (!left || !depth || !small(scale) || ctrl_c || interrupted) return false;
        --left;
        if (e.type==_INT_ && !e.subtype) {
            if (!small(e.val)) return false;
            row[n]+=scale*e.val;
            return small(row[n]);
        }
        if (e.type==_IDNT) {
            const char id=letter(e);
            for (unsigned j=0;j<n;++j) if (id==names[j]) {
                row[j]+=scale;
                return small(row[j]);
            }
            return false;
        }
        if (e.type!=_SYMB) return false;
        const gen &arg=e._SYMBptr->feuille;
        if (e.is_symb_of_sommet(at_neg)) return read(arg,row,-scale,depth-1);
        if (arg.type!=_VECT || arg.subtype!=_SEQ__VECT) return false;
        const auto &v=*arg._VECTptr;
        if (e.is_symb_of_sommet(at_plus)) {
            if (v.size()<2 || v.size()>8) return false;
            for (const auto &term:v)
                if (!read(term,row,scale,depth-1)) return false;
            return true;
        }
        if (!e.is_symb_of_sommet(at_prod) || v.size()!=2) return false;
        const unsigned i=v[0].type==_INT_ ? 0 : 1;
        const gen &k=v[i];
        return k.type==_INT_ && !k.subtype && small(k.val) &&
               read(v[1-i],row,scale*k.val,depth-1);
    }

    // 6*512^3 < 2^30, including every partial determinant and all
    // replacements by the RHS. No division or pivot choice is needed.
    int det(unsigned i,unsigned j,unsigned k) const {
        if (n==2) return a[0][i]*a[1][j]-a[0][j]*a[1][i];
        return a[0][i]*(a[1][j]*a[2][k]-a[1][k]*a[2][j])
              -a[0][j]*(a[1][i]*a[2][k]-a[1][k]*a[2][i])
              +a[0][k]*(a[1][i]*a[2][j]-a[1][j]*a[2][i]);
    }

    // Construct only after the original augmented rows have all passed
    // exact substitution. Verify each reduced Giac value by cross product.
    __attribute__((noinline)) bool emit(int den,const int *num,bool list,
                                        giac::gen &out,giac::context *ctx) const {
        using namespace giac;
        vecteur row;
        row.reserve(n);
        for (unsigned j=0;j<n;++j) {
            if (ctrl_c || interrupted) return false;
            const gen x=rdiv(gen(num[j]),gen(den),ctx);
            if (x.type==_INT_ && !x.subtype) {
                if ((long long)x.val*den!=num[j]) return false;
            } else if (x.type==_FRAC) {
                const auto &p=x._FRACptr->num, &q=x._FRACptr->den;
                if (p.type!=_INT_ || p.subtype || q.type!=_INT_ || q.subtype || q.val<=1 ||
                    (long long)p.val*den!=(long long)num[j]*q.val) return false;
            } else return false;
            row.push_back(x);
        }
        // solve returns a tagged list of solution rows; linsolve returns
        // one plain row. Never infer the command from its printed text.
        out=list ? gen(vecteur(1,gen(row)),_LIST__VECT) : gen(row);
        return true;
    }

    bool solve(const giac::gen &args,bool list,giac::gen &out,giac::context *ctx) {
        using namespace giac;
        if (args.type!=_VECT || args.subtype!=_SEQ__VECT || args._VECTptr->size()!=2)
            return false;
        const gen &eq=args._VECTptr->front(), &vars=args._VECTptr->back();
        if (eq.type!=_VECT || eq.subtype || vars.type!=_VECT || vars.subtype) return false;
        n=vars._VECTptr->size();
        if ((n!=2 && n!=3) || eq._VECTptr->size()!=n) return false;
        if (!ctx || ctx->previous || ctx->globalcontextptr!=ctx || !ctx->tabptr ||
            (ctx->quoted_global_vars && !ctx->quoted_global_vars->empty()) ||
            approx_mode(ctx) || complex_mode(ctx) || complex_variables(ctx) ||
            python_compat(ctx) || calc_mode(ctx) || xcas_mode(ctx) || step_infolevel(ctx) ||
            (integer_format(ctx) && integer_format(ctx)!=10) ||
            autosimplify(ctx)!="regroup" || keep_algext(ctx) || !convert_rootof(ctx)) return false;
        for (unsigned j=0;j<n;++j) {
            const auto &v=(*vars._VECTptr)[j];
            names[j]=letter(v);
            if (!names[j] || ctx->tabptr->find(v._IDNTptr->id_name)!=ctx->tabptr->end())
                return false;
            for (unsigned i=0;i<j;++i) if (names[i]==names[j]) return false;
        }
        left=64;
        for (unsigned i=0;i<n;++i) {
            const auto &e=(*eq._VECTptr)[i];
            if (!e.is_symb_of_sommet(at_equal)) return false;
            const auto &v=e._SYMBptr->feuille;
            if (v.type!=_VECT || v.subtype!=_SEQ__VECT || v._VECTptr->size()!=2 ||
                !read(v._VECTptr->front(),a[i],1,8) || !read(v._VECTptr->back(),a[i],-1,8))
                return false;
            a[i][n]=-a[i][n];
        }
        const int den=det(0,1,2);
        if (!den) return false; // singular: Giac owns free variables and inconsistency
        const int num[3]={det(n,1,2),det(0,n,2),n==3 ? det(0,1,n) : 0};
        for (unsigned i=0;i<n;++i) {
            long long residual=-(long long)a[i][n]*den;
            for (unsigned j=0;j<n;++j) residual+=(long long)a[i][j]*num[j];
            if (residual) return false;
        }
        return emit(den,num,list,out,ctx);
    }
};

static __attribute__((noinline)) bool exact(const giac::gen &command,
                                            giac::gen &out,giac::context *ctx) {
    System sys={};
    const bool ok=sys.solve(command._SYMBptr->feuille,
                            command.is_symb_of_sommet(giac::at_solve),out,ctx);
    if (giac::ctrl_c || giac::interrupted) { out=giac::undef; return true; }
    return ok;
}
} // namespace CalcLinear
