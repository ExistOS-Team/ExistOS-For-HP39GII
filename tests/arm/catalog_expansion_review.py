"""R9/GCC10 verified ordinary scientific commands; new rows tested on candidate."""
from argparse import ArgumentParser
from pathlib import Path
import re, ast, math, json
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from keypad import run
from calc import Calc, TEXT, ENGINE
from numeric import answer
from fd import session
from focus_r3 import letters, KEYS
KEYS.update(ALPHA=56)
from wrap_feedback import volume

CASES = {
    'tchebyshev2(3)': '8*x^3-4*x',
    'laguerre(2,x,0)': '1/2*(x^2-4*x+2)',
    'quartile1([1,2,3,4,5,6,7,8])': '2',
    'quartile3([1,2,3,4,5,6,7,8])': '6',
    'fft([1,0,0,0])': '[1,1,1,1]',
    'ifft([1,1,1,1])': '[1,0.0,0.0,0.0]',
    'normalize([3,4])': '[3/5,4/5]',
    'spline([0,1,2],[0,1,2],x,3)': '[x,x]',
    'count([1,1,2])': '[[1,2],[2,1]]',
    'covariance_correlation([1,2,3],[2,4,6])': '[4/3,1]',
    'isfinite(2)': 'true',
    'rowAdd([[1,2],[3,4]],0,1)': '[[1,2],[4,6]]',
    'is_polynomial(x^2+1,x)': 'true',
    'acos2atan(acos(x))': '-atan(x/sqrt(-x^2+1))+1/2*pi',
    'asin2atan(asin(x))': 'atan(x/sqrt(-x^2+1))',
    'cos2sintan(cos(x))': 'sin(x)/tan(x)',
    'sin2costan(sin(x))': 'cos(x)*tan(x)',
    'tan2sincos(tan(x))': 'sin(x)/cos(x)',
    'tan2cossin2(tan(x))': '(-cos(2*x)+1)/sin(2*x)',
    'tan2sincos2(tan(x))': 'sin(2*x)/(cos(2*x)+1)',
    'trigexpand(sin(2*x))': '2*cos(x)*sin(x)',
    'exp2pow(exp(2*ln(x)))': 'x^2',
    'lnexpand(ln(x*y))': 'ln(y)+ln(x)',
    'matpow([[1,1],[0,1]],2)': '[[1,2],[0,1]]',
    'conjugate_gradient([[4,1],[1,3]],[1,2])': '[1/11,7/11]',
    'jacobi_linsolve([[2,0],[0,2]],[2,4])': '[1,2]',
    'randmatrix(2,2,1,1)': 'matrix[[1,1],[1,1]]',
    'randvector(3,1,1)': '[1,1,1]',
    'randgeometric(1)': '0',
    'randrange(1,2)': '1',
    'area([[0,0],[1,0],[0,1]])': '1/2',
    'realproot([1,0,-1])': '[-1,1]',
    'singular(1/x,x)': '[0]',
    'gaussquad(x^2,x,0,1)': '0.333333333333',
    'linear_interpolate([[0,2],[0,4]],0,2,1)': '[[0.0,1,2],[0.0,2,4]]',
    'multinomial(2,[1,1],[1/2,1/2])': '1/2',
    'pow2exp(x^y)': 'exp(y*ln(x))',
    'combine(exp(x)*exp(y),exp)': 'exp(x+y)',
}
EXTRA_CASES = {
    'nDeriv(x^2,x,1/100)': '50*((x+.1e-1)^2-(x-.1e-1)^2)',
    'avgRC(x^2,x,2)': '.5*(-x^2+(x+2)^2)',
    'odesolve(1,t=0..1,y,0)': '[1.]',
    'abscissa([3,4])': '3',
    'angle(0,1,i)': '1/2*pi',
    'colspace([[1,2],[2,4]])': '[[1],[2]]',
    'cross_ratio(0,1,2,3)': '4/3',
}
EXTRA_PINYIN = ['szds', 'pjbhl', 'wffcszj', 'hzb', 'yxjj', 'lkjj', 'jb']
STAT_EXAMPLES = {
    'chisquaret': 'chisquaret([8,12],[0.5,0.5])',
    'logistic_regression': 'logistic_regression([5,7,8,8,7,5],0,10)',
    'normalt': 'normalt([10,25],10,2,0)',
    'randchisquare': 'randchisquare(3)',
    'randexp': 'randexp(2)',
    'randfisher': 'randfisher(3,4)',
    'randmarkov': 'randmarkov([2],0)',
    'randmultinomial': 'randmultinomial([0,1],[10,20])',
    'randperm': 'randperm(3)',
    'randpoisson': 'randpoisson(2)',
    'randstudent': 'randstudent(3)',
}
STAT_PINYIN = ['kfjy', 'ljzzhg', 'ztjzjy', 'kfcy', 'zscy', 'ffbcy', 'mekfjz', 'dlbcy', 'sjpl', 'bscy', 'tfbcy']
FINAL_ALG_CASES = {
    'accumulate_head_tail([1,2,3,4,5],2,2)': '[3,3,9]',
    'atrig2ln(atan(x))': 'i/2*ln((x+i)/(-x+i))',
    'exp2list(x=1 or x=2)': '[1,2]',
    'list2exp([1,2],x)': '((x=1) or (x=2))',
    'expln2trig(exp(i*x))': 'cos(x)+i*sin(x)',
    'expr("2+3*4")': '14',
    'interval2center(2..6)': '4',
    'powexpand(2^(x+1))': '2^x*2^1',
    'rationalroot((x-1)*(2*x-3))': '[1,3/2]',
    'sum_riemann(k/n^2,[n,k])': '1/2',
    'truncate(1+x+x^2+x^3,x,2)': 'x^2+x+1',
}
FINAL_ALG_PINYIN = ['hblbsw', 'fsjzfds', 'xqszlb', 'lbzxqs', 'zszsj', 'sxwbjs', 'qjzd', 'zsmzk', 'dxsylg', 'lmhjx', 'dxsjd']
FORMULAS = {
    'pythagorean': ("subst('sqrt(a^2+b^2)',['a'=,'b'=])", "subst('sqrt(a^2+b^2)',['a'=3,'b'=4])", '5', 'ggdl'),
    'circle_area': ("subst('pi*r^2','r'=)", "subst('pi*r^2','r'=2)", '4*pi', 'ymj'),
    'sphere_volume': ("subst('4*pi*r^3/3','r'=)", "subst('4*pi*r^3/3','r'=3)", '36*pi', 'qtj'),
    'cylinder_volume': ("subst('pi*r^2*h',['r'=,'h'=])", "subst('pi*r^2*h',['r'=2,'h'=3])", '12*pi', 'yztj'),
    'triangle_area': ("subst('b*h/2',['b'=,'h'=])", "subst('b*h/2',['b'=4,'h'=3])", '6', 'sjxmj'),
    'arithmetic_sum': ("subst('n*(2*a+(n-1)*d)/2',['n'=,'a'=,'d'=])", "subst('n*(2*a+(n-1)*d)/2',['n'=4,'a'=1,'d'=2])", '16', 'dcslh'),
    'geometric_sum': ("subst('limit(a*(1-x^n)/(1-x),x,q)',['a'=,'q'=,'n'=])", "subst('limit(a*(1-x^n)/(1-x),x,q)',['a'=2,'q'=3,'n'=4])", '80', 'dbslh'),
    'quadratic_roots': ("subst('[(-b+sqrt(b^2-4*a*c))/(2*a),(-b-sqrt(b^2-4*a*c))/(2*a)]',['a'=,'b'=,'c'=])", "subst('[(-b+sqrt(b^2-4*a*c))/(2*a),(-b-sqrt(b^2-4*a*c))/(2*a)]',['a'=1,'b'=-3,'c'=2])", '[2,1]', 'yyecfcgs'),
    'compound_growth': ("subst('a*(1+r)^n',['a'=,'r'=,'n'=])", "subst('a*(1+r)^n',['a'=100,'r'=1/10,'n'=2])", '121', 'fhzz'),
}
PINYIN = ['delqbx f'.replace(' ',''), 'lgedxs', 'xsfwd', 'ssfwd', 'ksflybh',
          'nflybh', 'xldwh','ytcz','sjjs','xfchxg','yxzpd','jzhxj','dxspd',
'fyxzfzq',
'fzxzfzq',
'yxzzxzq',
'zxzyxzq',
'zqzzxyx',
'zqzbjs',
'zqzbjyxs',
'sjzk',
'zszm',
'dszk',
'jzcf',
'getdf',
'ykbdd',
'sjjz',
'sjxl',
'jhfbcy',
'fwcy',
'dbxmj',
'xslbsg',
'qdcz',
'gsqj',
'xxcz',
'dxfb',
'mzzs',
'hbtlhs']
# Even the final slot must find the exact same recipe from both.
BASELINE_COMMAND_COUNT=339
EXPECTED_NEW_NAMES=[e.split('(',1)[0] for e in CASES]+list(FORMULAS)+[e.split('(',1)[0] for e in EXTRA_CASES]+list(STAT_EXAMPLES)+[e.split('(',1)[0] for e in FINAL_ALG_CASES]
LEGACY_EXPECTED_ROWS=BASELINE_COMMAND_COUNT+len(EXPECTED_NEW_NAMES)
R6_MANIFEST=json.loads(Path(__file__).with_name('catalog_r6_manifest.json').read_text())
R6_NAMES=[row[0] for row in R6_MANIFEST]
assert LEGACY_EXPECTED_ROWS==415 and len(R6_NAMES)==len(set(R6_NAMES))==35
EXPECTED_ROWS=LEGACY_EXPECTED_ROWS+len(R6_NAMES)
EXPECTED_CAPACITY=((EXPECTED_ROWS+31)//32)*32
EXPECTED_COMMANDS=EXPECTED_ROWS-len(FORMULAS)

def check_stats(c):
    assert math.isclose(float(answer(c,STAT_EXAMPLES['chisquaret'])),.8)
    for v,w in ((10,'1'),(12,'0'),(10.75,'1')):
        assert answer(c,f'normalt([{v},25],10,2,0)')==w
    expr=STAT_EXAMPLES['logistic_regression']
    assert answer(c,expr).startswith('[')
    def linreg(x,y):
        mx,my=sum(x)/len(x),sum(y)/len(y)
        slope=sum((a-mx)*(b-my) for a,b in zip(x,y))/sum((a-mx)**2 for a in x)
        return slope,my-slope*mx
    data=[5,7,8,8,7,5];cum=[10+sum(data[:i+1]) for i in range(len(data))]
    a,b=linreg(cum,[w/p for w,p in zip(data,cum)])
    total=-b/a; peak=total*b/4
    slope,intercept=linreg(list(range(len(data))),[math.log(total/p-1) for p in cum])
    for i,w in ((2,total),(3,peak),(4,-intercept/slope)):
        assert math.isclose(float(answer(c,'evalf('+expr+'['+str(i)+'])')),w,rel_tol=1e-8)
    for n in ('randchisquare','randexp','randfisher','randstudent','randpoisson'):
        v=float(answer(c,STAT_EXAMPLES[n]))
        assert math.isfinite(v) and (v>=0 or n=='randstudent')
        if n=='randpoisson': assert v==int(v)
    values=ast.literal_eval(answer(c,STAT_EXAMPLES['randmarkov']))
    assert len(values)==2 and all(len(r)==2 and all(0<=v<=1 for v in r) and math.isclose(sum(r),1,abs_tol=1e-8) for r in values)
    assert answer(c,STAT_EXAMPLES['randmultinomial'])=='20'
    assert sorted(ast.literal_eval(answer(c,STAT_EXAMPLES['randperm'])))==[0,1,2]
    print('PASS 11 statistical ordinary sample/shape checks; not distribution quality')

def verify(elf, candidate=True):
    c=Calc(elf)
    for expr, wanted in (CASES|EXTRA_CASES|FINAL_ALG_CASES).items():
        actual=answer(c,expr)
        if (expr,actual) in {('sin2costan(sin(x))','tan(x)*cos(x)'),
                             ('expln2trig(exp(i*x))','i*sin(x)+cos(x)')}:
            # GCC14's canonical commutative multiplication order differs.
            assert answer(c,'normal(('+actual+')-('+wanted+'))')=='0'
        else:
            assert actual==wanted,(expr,wanted,actual)
    assert answer(c,'subst(nDeriv(x^2,x,1/100),x,3)')=='6'
    assert answer(c,'subst(avgRC(x^2,x,2),x,3)')=='8'
    assert answer(c,'angle(0,1,i)',deg=True)=='90'
    assert answer(c,'angle(0,i,1)')=='-1/2*pi'
    assert answer(c,'isfinite(1/0)')=='false'
    assert answer(c,'is_polynomial(sin(x),x)')=='false'
    assert answer(c,'normalize([0,0])',status=4)=='[undef]'
    check_stats(c)
    # Formula variables deliberately collide with saved session names.
    vars_=('a','b','c','r','h','n','q','d','x','j')
    for i,v in enumerate(vars_,31):
        assert answer(c,v+':='+str(i))==str(i)
    for recipe,expr,wanted,py in FORMULAS.values():
        assert answer(c,expr)==wanted,(expr,wanted)
    for q,n,wanted in ((0,1,'2'),(1,1,'2'),(-1,1,'2'),(0,4,'2'),(1,4,'8'),(-1,4,'0')):
        expr=f"subst('limit(a*(1-x^n)/(1-x),x,q)',['a'=2,'q'={q},'n'={n}])"
        assert answer(c,expr)==wanted,(expr,wanted)
    for i,v in enumerate(vars_,31):
        assert answer(c,v)==str(i)
    print('PASS 9 formulas with saved-variable collisions, 6 geometric edge cases, 10 unchanged symbols')
    if not candidate:
        print('PASS 67 baseline samples + 3 controls')
        return
    c=Calc(elf,volume=volume(0,False),ui=True)
    names=EXPECTED_NEW_NAMES
    get=c.sym['_Z14calcCatalogGeti']
    filt=c.sym['_Z17calcCatalogFilterhPKcP18CalcCatalogMatchesi']
    match=next(v for k,v in c.sym.items() if 'CalcCatalogMatchesixEi' in k)
    prefix=c.sym['_Z27calcCatalogCompletionPrefixPKcj']
    completion=c.sym['_Z23calcCatalogCompletionIdj']
    def cstr(ptr):
        return bytes(c.u.mem_read(ptr,128)).split(b'\0',1)[0].decode()
    names_from_catalog=[cstr(c.read32(c.call(get,i))) for i in range(EXPECTED_ROWS)]
    assert names_from_catalog[339:LEGACY_EXPECTED_ROWS]==names and names_from_catalog[LEGACY_EXPECTED_ROWS:]==R6_NAMES and not c.call(get,EXPECTED_ROWS)
    for i,(name,pinyin) in enumerate(zip(names,PINYIN+[v[3] for v in FORMULAS.values()]+EXTRA_PINYIN+STAT_PINYIN+FINAL_ALG_PINYIN),339):
        for search in (name,pinyin):
            c.u.mem_write(TEXT,search.encode()+b'\0')
            n=c.call(filt,0,TEXT,ENGINE,EXPECTED_CAPACITY)
            assert i in [c.call(match,ENGINE,k) for k in range(n)],(name,search,n)
        c.u.mem_write(TEXT,name.encode()+b'\0')
        packed=c.call(prefix,TEXT,len(name))
        begin,n=packed&65535,packed>>16
        assert i in [c.call(completion,begin+k) for k in range(n)],name
    print('PASS 67 new commands + 9 formula lookups in both MATH (English/Pinyin) and completion; original 415-row prefix, 35 additional verified identities / 480 capacity')
    for lang in (0,1):
        for natural in (False,True):
            for keys in ('MATH '+letters('fft')+' . F5',
                         'ALPHA '+letters('fft')+' SH F6 1'):
                request,_,_=session(elf,keys+' 1 COMMA 0 COMMA 0 COMMA 0 ENTER . .',
                                      volume(lang,natural))
                assert [r[0].decode() for r in request]==['fft([1,0,0,0])'],(lang,natural,keys,request)
    print('PASS 8 actual keyboard entry routes (English/Chinese, linear/natural, MATH/completion)')
    for lang in (0,1):
        for natural in (False,True):
            for keys in ('MATH '+letters('circlearea')+' . F5',
                         'ALPHA '+letters('circle')+' SH F6 1'):
                request,_,_=session(elf,keys+" 2 ENTER . .",volume(lang,natural))
                assert [r[0].decode() for r in request]==["subst('pi*r^2','r'=2)"],(lang,natural,keys,request)
    print('PASS 8 formula keyboard fill/evaluate routes')



def inspect_insert(elf,keys,lang,natural,want,caret):
    """Observe real UI editor RAM after the physical F5 insertion."""
    ptr=[None]; observed=[]
    def watch(c,key,fb):
        if key is None:
            addr=next(a for n,a in c.sym.items() if 'editorInsert' in n)
            def on_insert(u,pc,size,data):
                ptr[0]=u.reg_read(UC_ARM_REG_R0)
            c.u.hook_add(UC_HOOK_CODE,on_insert,begin=addr&~1,end=addr&~1)
        elif key=='F5' and ptr[0]:
            text=bytes(c.u.mem_read(ptr[0],192)).split(b'\0')[0].decode()
            cursor=int.from_bytes(c.u.mem_read(ptr[0]+196,2),'little')
            observed.append((text,cursor))
    run(elf,volume(lang,natural),keys+' . HOME',settings=True,observe=watch)
    assert observed==[(want,caret)],(keys,lang,natural,observed,want,caret)

def keyboard_all(elf,lang,natural,fill_only=False,tail_from=BASELINE_COMMAND_COUNT):
    c=Calc(elf,volume=volume(0,False),ui=True)
    names=EXPECTED_NEW_NAMES
    get=c.sym['_Z14calcCatalogGeti']
    filt=c.sym['_Z17calcCatalogFilterhPKcP18CalcCatalogMatchesi']
    match=next(a for n,a in c.sym.items() if 'CalcCatalogMatchesixEi' in n)
    prefix=c.sym['_Z27calcCatalogCompletionPrefixPKcj']
    completion=c.sym['_Z23calcCatalogCompletionIdj']
    def cstr(ptr):
        return bytes(c.u.mem_read(ptr,128)).split(b'\0',1)[0].decode()
    demos=[cstr(c.read32(c.sym['_ZN5guideL7catalogE']+12*k)) for k in range(43)]
    all_names=[cstr(c.read32(c.call(get,k))) for k in range(EXPECTED_ROWS)]
    fills={'pythagorean':'3 VIEWS 4','circle_area':'2','sphere_volume':'3',
           'cylinder_volume':'2 VIEWS 3','triangle_area':'4 VIEWS 3',
           'arithmetic_sum':'4 VIEWS 1 VIEWS 2','geometric_sum':'2 VIEWS 3 VIEWS 4',
           'quadratic_roots':'1 VIEWS NEG 3 VIEWS 2',
           'compound_growth':'1 0 0 VIEWS 1 SLASH 1 0 VIEWS 2'}
    for i,name in enumerate(names,339):
        if i<tail_from or (fill_only and name not in FORMULAS):
            continue
        def check_route(keys,recipe,caret):
            if fill_only:
                disk=volume(lang,natural)
                requested,_,_=session(elf,keys+' '+fills[name]+' ENTER . .',disk)
                assert [r[0].decode() for r in requested]==[FORMULAS[name][1]],(name,keys,requested)
                history=disk.files['/calc_history.txt'].decode().splitlines()[-1].split('\t')
                assert history[:3]==['E',FORMULAS[name][1],FORMULAS[name][2]],(name,history)
            else:
                inspect_insert(elf,keys,lang,natural,recipe,caret)
        from catalog_abi import row
        _,recipe,_,_,back,_,_=row(c,i)
        caret=len(recipe)-back
        # MATH bridges separators after 3 alphabetic query chars.
        query=''.join(ch for ch in name.lower() if ch.isalpha())
        c.u.mem_write(TEXT,query.encode()+b'\0')
        n=c.call(filt,0,TEXT,ENGINE,EXPECTED_CAPACITY)
        ids=[c.call(match,ENGINE,k) for k in range(n)]
        rank=ids.index(i)
        keys='MATH '+letters(query)+' . '+'DOWN '*rank+'F5'
        check_route(keys,recipe,caret)
        # Completion uses a literal prefix; choose the longest physically
        # typable prefix. The legacy 43 examples precede the ROM range.
        query=re.match('[a-z]+',name.lower()).group()
        c.u.mem_write(TEXT,query.encode()+b'\0')
        packed=c.call(prefix,TEXT,len(query))
        start,n=packed&65535,packed>>16
        demo_hits=[x for x in demos if x.startswith(query)]
        covered={('ln' if x=='log' else x).lower() for x in demo_hits}
        ids=[v for k in range(n) if all_names[v:=c.call(completion,start+k)].lower() not in covered]
        rank=len(demo_hits)+ids.index(i)
        keys='ALPHA '+letters(query)+' SH F6 '+'DOWN '*rank+'F5'
        check_route(keys,recipe,caret)
        print('PASS keypad dual insert',name,lang,natural,flush=True)
    print('PASS all',len(FORMULAS) if fill_only else LEGACY_EXPECTED_ROWS-tail_from,'dual picker fill' if fill_only else 'dual picker text+caret',lang,natural)

def formula_migration(elf,lang,natural):
    """R4 removes the duplicate Lab page, not the Calc catalog commands."""
    from studio_workflow_audit import hook_run
    seq='SH F5 6 F4'.split()
    frames=hook_run(elf,lang,False,seq,volume(lang,natural),False)
    assert frames[-2]['frame']==frames[-1]['frame'],('retired F4 still opens a page',lang)
    c=Calc(elf,volume=volume(lang,natural),ui=True)
    get=c.sym['_Z14calcCatalogGeti']
    filt=c.sym['_Z17calcCatalogFilterhPKcP18CalcCatalogMatchesi']
    match=next(a for n,a in c.sym.items() if 'CalcCatalogMatchesixEi' in n)
    def cstr(ptr):
        return bytes(c.u.mem_read(ptr,128)).split(b'\0',1)[0].decode()
    names=[cstr(c.read32(c.call(get,i))) for i in range(EXPECTED_ROWS)]
    assert len(names)==EXPECTED_ROWS and names[LEGACY_EXPECTED_ROWS:]==R6_NAMES and not c.call(get,EXPECTED_ROWS)
    for name in ('solve','linsolve','fsolve','det','rref','eigenvals','abs','arg','conj','diff','int','factor'):
        i=names.index(name)
        from catalog_abi import row
        _,recipe,_,_,back,_,_=row(c,i)
        c.u.mem_write(TEXT,name.encode()+b'\0')
        n=c.call(filt,0,TEXT,ENGINE,EXPECTED_CAPACITY)
        ids=[c.call(match,ENGINE,k) for k in range(n)]
        rank=ids.index(i)
        keys='MATH '+letters(name)+' . '+'DOWN '*rank+'F5'
        inspect_insert(elf,keys,lang,natural,recipe,len(recipe)-back)
        print('PASS MATH migration',name,recipe,lang,natural,flush=True)
    print('PASS old engineering F4 is inert and twelve alternative MATH entry routes retained',lang,natural)


if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',action='store_true')
    p.add_argument('--keypad',choices=['en','zh'])
    p.add_argument('--tail-from',type=int,default=BASELINE_COMMAND_COUNT)
    p.add_argument('--formulas',choices=['en','zh'])
    p.add_argument('--fill-formulas',choices=['en','zh'])
    a=p.parse_args()
    if a.keypad:
        keyboard_all(a.elf,int(a.keypad=='zh'),a.keypad=='zh',tail_from=a.tail_from)
    elif a.fill_formulas:
        keyboard_all(a.elf,int(a.fill_formulas=='zh'),a.fill_formulas=='zh',True)
    elif a.formulas:
        formula_migration(a.elf,int(a.formulas=='zh'),a.formulas=='zh')
    else:
        verify(a.elf,not a.baseline)
