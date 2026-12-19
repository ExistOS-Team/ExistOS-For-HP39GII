#!/usr/bin/env python3
"""Template structural gate for the 326 pre-expansion MATH commands.

Preferred practical overload per row, not a list of every CAS arity.
Bindings come from the executable lexer/dispatcher, not a desktop CAS.
Existing math_release.py covers many of the commands' numeric behaviors;
here the focused oracles supplement it for ambiguous/preset/multi-slot rows.
"""
from argparse import ArgumentParser
from pathlib import Path
import json
from math_release import inventory
from calc import Calc
from numeric import answer

PREFERRED = {
    0: 'rand',
    1: '''simplify factor expand partfrac assume normal cfactor cpartfrac collect ratnormal numer denom propfrac canonical_form f2nd legendre hermite tchebyshev1 lname op factors cyclotomic evalc float2rational proot det rref inv eigenvals tran eigenvects rank trace idn lu qr svd jordan cholesky gramschmidt ker image l2norm diag cond frobenius_norm vandermonde hilbert mat2list rowdim coldim dim l1norm linfnorm colnorm rownorm texpand tsimplify tcollect lin trig2exp exp2trig halftan lncollect trigsin trigcos trigtan sec csc cot sinh cosh tanh asinh acosh atanh sin cos tan asin acos atan exp ln log10 acot asec acsc coth sech csch acoth acos2asin asin2acos atan2asin atan2acos expexpand approx exact ifactor isprime nextprime prevprime euler idivis factorial sqrt abs sign floor ceil frac re im conj arg polar_coordinates Gamma erf erfc Zeta Psi bernoulli usimplify mksa purge harmonic trunc even odd divisors ifactors asc char mean stddev variance median quartiles sort size min max stddevp reverse cumSum flatten deltalist head tail frequencies sortd choice shuffle rectangular_coordinates realroot''',
    2: '''desolve fMin fMax domain grad curl divergence hessian laplacian potential ibpdv tabvar subst degree egcd horner has polyEval poly2symb symb2poly solve linsolve csolve zeros czeros roots rsolve eliminate dot cross charpoly pmin companion hadamard list2mat distance augment col row distance2 logb atan2 gcd lcm comb perm iquo irem iegcd ichinrem surd round Beta convert ufactor bitand bitor bitxor hamdist smod iquorem jacobi_symbol legendre_symbol fmod polygamma covariance correlation linear_regression student student_cdf student_icdf chisquare chisquare_cdf chisquare_icdf poisson poisson_cdf exponential exponential_cdf geometric geometric_cdf randint append concat remove poisson_icdf geometric_icdf exponential_icdf count_eq count_inf count_sup quantile power_regression map exponential_regression logarithmic_regression complex left right find select zip''',
    3: '''diff implicit_diff laplace ilaplace taylor ztrans invztrans residue coeff quo rem resultant lagrange divpc fsolve newton matrix rowSwap colSwap blockmatrix powmod iabcuv polynomial_regression normald normal_cdf normal_icdf binomial binomial_cdf binomial_icdf snedecor_cdf snedecor_icdf mid snedecor uniform_cdf uniform uniform_icdf betad betad_cdf betad_icdf gammad gammad_cdf gammad_icdf cauchy cauchy_cdf cauchy_icdf weibull weibull_cdf weibull_icdf negbinomial negbinomial_cdf negbinomial_icdf piecewise''',
    4: '''int limit series sum product integrate arcLen fourier_an fourier_bn fourier_cn pade abcuv seq nInt mRowAdd''',
    5: 'submatrix',
}
SCAFFOLD = {'int': ['','x','',''], 'integrate': ['','x','',''], 'limit': ['','x','0',''],
            'diff': ['','x',''], 'round': ['',''], 'sum': ['','x','',''], 'product': ['','x','',''],
            'series': ['','x','0','5'], 'taylor': ['','x=0','5'],
            **{n: ['0','1',''] for n in ('normald','normal_cdf','normal_icdf')},
            **{n: ['','x','',''] for n in ('fourier_an','fourier_bn','fourier_cn')}}
# Blank vs. non-blank sample behavior matters. The one-argument orthogonal
# polynomial branch returns a polynomial in x; do not add a second blank.
CASES = {
    'legendre(3)': '5/2*x^3-3/2*x', 'hermite(3)': '8*x^3-12*x',
    'tchebyshev1(3)': '4*x^3-3*x', 'realroot(x^2-1)': '[[-1,1],[1,1]]',
    'rectangular_coordinates([2,0])': '[2,0]', 'rectangular_coordinates(2+i)': '[2,1]',
    'expand((x+1)^2)': 'x^2+2*x+1', 'templateaudit:=1': '1',
    'purge(templateaudit)': '1', 'templateaudit': 'templateaudit',
    'stddevp([1,2,3])': '1', 'stddev([1,2,3])': '1/3*sqrt(6)',
    'variance([1,2,3])': '2/3', 'randint(2,2)': '2', 'normald(0,1,0)': '1/sqrt(2*pi)',
    'fourier_an(cos(x),x,2*pi,1)': '1', 'fourier_bn(sin(x),x,2*pi,1)': '1',
    'fourier_cn(2,x,2*pi,0)': '2', 'fourier_an(cos(x),1)': '1',
    'fourier_bn(sin(x),x,1)': '1', 'fourier_cn(2,0)': '2',
    'desolve(diff(y,x)=1,y)': 'x+c_0', 'rsolve(u(n+1)=2*u(n),u(n))': '[rsolve_x0*2^n]',
    'lagrange([1,2],[3,6],x)': '3*(x-1)+3', 'ibpdv(x*exp(x),exp(x))': '[x*exp(x),-exp(x)]',
    'logb(8,2)': '3', 'iabcuv(14,21,7)': '[-1,1]', 'grad(x^2+y^2,[x,y])': '[2*x,2*y]',
    'linear_regression([1,2,3],[2,4,6])': '2,0',
    'correlation([1,2,3],[2,4,6])': '1', 'covariance([1,2,3],[2,4,6])': '4/3',
    'pade(exp(x),x,4,2)': '(-6*x-24)/(x^3-6*x^2+18*x-24)',
    'charpoly([[1,0],[0,2]],x)': 'x^2-3*x+2', 'pmin([[1,0],[0,2]],x)': 'x^2-3*x+2',
    'companion(x^2+3*x+2,x)': '[[0,-2],[1,-3]]',
    'implicit_diff(x^2+y^2=1,x,y)': '-2*x/(2*y)',
    'laplace(exp(2*x),x,s)': '1/(s-2)', 'ilaplace(1/(s-2),s,x)': 'exp(2*x)',
    'ztrans(2^n,n,z)': 'z/(z-2)', 'invztrans(z/(z-2),z,n)': '2^n',
    'residue(1/x,x,0)': '1', 'curl([-y,x,0],[x,y,z])': '[0,0,2]',
    'divergence([x,y,z],[x,y,z])': '3', 'hessian(x^2+y^2,[x,y])': '[[2,0],[0,2]]',
    'laplacian(x^2+y^2,[x,y])': '4', 'potential([2*x,2*y],[x,y])': 'x^2+y^2',
    'abcuv(x,x+1,1,x)': '[-1,1]', 'resultant(x-1,x-2,x)': '-1',
    'divpc(1,1-x,3)': 'x^3+x^2+x+1', 'horner(x^2+3*x+1,2)': '11',
    'quo(x^2-1,x-1,x)': 'x+1', 'rem(x^2-1,x-1,x)': '0',
    'fsolve(x^2=4,x,1.5)': '2', 'newton(x^2-4,x,2)': '2',
    'distance([0,0],[3,4])': '5', 'hadamard([[1,2]],[[3,4]])': 'matrix[[3,8]]',
    'ichinrem([2,3],[3,5])': '[8,15]', 'harmonic(2,3)': '49/36',
    'polygamma(1,2)': '1/6*pi^2-1', 'geometric(1/2,1)': '1/2', 'geometric_cdf(1/2,1)': '1/2',
    'list2mat([1,2,3,4],2)': 'matrix[[1,2],[3,4]]', 'matrix(2,2,1)': 'matrix[[1,1],[1,1]]',
    'polynomial_regression([1,2,3],[1,4,9],2)': '[1,0,0]',
    'map([1,2,3],x->x^2)': '[1,4,9]', 'select(x->x>1,[1,2,3])': '[2,3]',
    'zip([1,2],[3,4])': 'matrix[[1,3],[2,4]]', 'find([1,2,1],1)': '[0,2]',
    'mRowAdd(2,[[1,2],[3,4]],0,1)': '[[1,2],[5,8]]',

}

def fields(tmpl, name):
    assert tmpl.startswith(name+'(') and tmpl.endswith(')'), (name,tmpl)
    stack, args = [], []
    start = len(name)+1
    for i in range(start,len(tmpl)-1):
        ch=tmpl[i]
        if ch in '([{':
            stack.append(dict(zip('([{',')]}'))[ch])
        elif ch in ')]}':
            assert stack and stack.pop()==ch,(name,tmpl,i)
        elif ch==',' and not stack:
            args.append(tmpl[start:i])
            start=i+1
    assert not stack,(name,tmpl)
    return args+[tmpl[start:-1]]

def verify(elf,out):
    narg={name:arity for arity,spellings in PREFERRED.items() for name in spellings.split()}
    assert len(narg)==326
    c=Calc(elf)
    names,evals,rows,_=inventory(elf,c)
    linked=dict(zip(names,evals))
    lexed={'expand':'input_lexer.cc: at_expand', 'purge':'input_lexer.cc: at_purge'}
    assert {v[0] for v in rows[:326]}==set(narg)
    report=[]
    for name,tmpl,cat,back,*_ in rows[:326]:
        args=fields(tmpl,name)
        arity=0 if name=='rand' else len(args)
        caret=len(tmpl)-back
        if name=='rand':
            assert tmpl=='rand()' and not back,(name,tmpl,back)
            first=len(tmpl)
        elif name in ('normald','normal_cdf','normal_icdf'):
            first=len(name)+5
        else:
            first=len(name)+1+int(args[0].startswith('['))
        assert (arity,caret)==(narg[name],first),(name,tmpl,arity,caret,narg[name],first)
        if name in SCAFFOLD:
            assert args==SCAFFOLD[name],(name,args)
        if name in lexed:
            route=lexed[name]
        else:
            route=linked[name][0]  # address resolved to a real function symbol
        report.append(dict(command=name,category=cat,template=tmpl,caret=caret,arity=arity,
                           fields=args,linked_evaluator=route,
                           optional_tail={'int':2,'integrate':2,'diff':1,'limit':1,'round':1}.get(name,0),
                           later_empty_list_fields=[i+1 for i,a in enumerate(args) if i and a=='[]']))
    for expr,expected in CASES.items():
        actual=answer(c,expr)
        assert actual==expected,(expr,actual,expected)
    std='1+x+1/2*x^2+1/6*x^3+1/24*x^4+1/120*x^5+x^6*order_size(x)'
    for expr in ('series(exp(x),x,0)','series(exp(x),x,0,5)','taylor(exp(x),x=0)','taylor(exp(x),x=0,5)'):
        assert answer(c,expr)==std,expr
    assert 0<=float(answer(c,'rand()'))<1
    if out:
        out.write_text(json.dumps(dict(elf=str(elf),rows=report),indent=2)+'\n')
    print(f'PASS {len(report)} existing templates: balanced brackets, preferred arity, first caret, linked dispatch; {len(CASES)+5} overload checks')

def keyboard(elf):
    from fd import session
    from focus_r3 import letters
    from wrap_feedback import volume
    opening='MATH '+letters('fouriercn')+' . F5'
    want='fourier_cn(2,x,2,0)'
    for lang in (0,1):
        for natural in (False,True):
            disk=volume(lang,natural)
            requests,_,_=session(elf,opening+' 2 VIEWS VIEWS 2 VIEWS 0 ENTER . .',disk)
            assert [req[0].decode() for req in requests]==[want],(lang,natural,requests)
            data=disk.files.get('/calc_history.bak',disk.files.get('/calc_history.txt',b''))
            assert (want+'\t2\n').encode() in data,(lang,natural,data)
            erased,_,_=session(elf,opening+' BS 4 ENTER . .',volume(lang,natural))
            assert [req[0].decode() for req in erased]==['4'],(lang,natural,erased)
    print('PASS real MATH F5 then VIEWS fills both Fourier blanks; immediate backspace removes fresh template, both languages/editor modes')

if __name__=='__main__':
    cli=ArgumentParser(description=__doc__)
    cli.add_argument('elf',type=Path)
    cli.add_argument('--out',type=Path)
    cli.add_argument('--keyboard',action='store_true')
    a=cli.parse_args()
    verify(a.elf,a.out)
    if a.keyboard:
        keyboard(a.elf)
