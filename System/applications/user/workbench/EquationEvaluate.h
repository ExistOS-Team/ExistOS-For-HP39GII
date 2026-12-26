#pragma once
// The transaction is native/out-of-line in firmware and header-only in
// isolated equation fixtures. This keeps distinct polynomial, linear and
// counted search workspaces out of cross-module LTO heuristic inlining.
namespace study {
#if !defined(HP39_EQUATION_EVALUATION_OWNER)
inline
#endif
Issue Sheet::evaluate(bool (*stop)()) {
        if (stop()) return Issue::Stopped;
        if(extended())return formula?(mode==Mode::Triple?formula->extra.solve3(degrees,out,stop):formula->extra.integrate(degrees,out,stop)):Issue::Number;
        if(mode==Mode::Formula){if(!formula)return Issue::Number;const Issue r=formula->solve(degrees,out,stop);if(r==Issue::Number){int i=formula->missing();if(i>=0)move(i);}return r;}
        if (num()) {
            Issue issue=prepare();
            if (issue!=Issue::OK) return issue;
            double q[4];
            for (unsigned i=0;i<3u+two();++i) {
                if (!parseDecimal(parm[i],q[i])) {move(i+1+two());return Issue::Number;}
            }
            return two()?searchPair(prog,q[0],q[1],q[2],q[3],out,stop):
                         searchX(prog,q[0],q[1],q[2],out,stop);
        }
        new (&math) EquationWork;
        if (mode==Mode::Poly) {
            double c[7];
            for (unsigned j=0;j<=degree;++j)
                if (!parseDecimal(poly[degree-j],c[j])) {move(j);return Issue::Number;}
            if (!c[0]) {move(0);return Issue::Lead;}
            const Issue real=polynomial(c,degree,math,out,stop);
            if(degree==2||real==Issue::Stopped||(real==Issue::OK&&out.n==degree))return real;
            Answers verified{};const Issue all=complexRoots(c,degree,verified,stop);
            if(all==Issue::OK){out=verified;return Issue::OK;}
            if(all==Issue::Stopped)return all;
            if(real==Issue::OK&&out.n){out.limited=true;return Issue::OK;}
            return all;
        }
        double matrix[4][5];
        for (unsigned i=0;i<dim;++i)
            for (unsigned j=0;j<=dim;++j) {
                if (!parseDecimal(at(i,j),matrix[i][j])) {move(i*(dim+1)+j);return Issue::Number;}
            }
        return linear(matrix,dim,math,out);
    }
} // namespace study
