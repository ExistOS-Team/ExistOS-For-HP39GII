"""Type the HP39gII Fibonacci report through real key FIFO; verify CopyR and answer.

The independently evaluated printed result must satisfy both initial conditions
and the recurrence. Layout changes must not affect either text saved in history.
Run on a linked ARM sys.elf (or both GCC outputs separately).
"""
import argparse
import ast
import operator
import struct
from decimal import Decimal, localcontext
from calc import Calc, TEXT, RESULT
from matrix_fd import calc
from editor import replay
from fd import FatFs, H, KEYS, session, snapshot

REPORT = 'rsolve(u(n+2)=u(n+1)+u(n),u(n),[u(0)=0,u(1)=1])'
SHIFTED = REPORT.replace('[u(0)=0,u(1)=1]','[u(1)=1,u(2)=1]')

def keys(text):
    KEYS.update(AL=56, LN=35, COMMA=48)
    alpha = {'r':'9', 's':'TIMES', 'o':'COMMA', 'l':'LP', 'v':'6',
             'e':'SIN', 'u':'5', 'n':'SLASH'}
    other = {'(':'LP', ')':'RP', '+':'PLUS', '=':'SH DOT',
             ',':'COMMA', '[':'SH 5', ']':'SH 6'}
    out = []
    in_alpha = False
    for ch in text:
        if ch.isalpha() != in_alpha:
            out.append('AL AL' if in_alpha else 'AL')
            in_alpha = not in_alpha
        out.append(alpha[ch] if in_alpha else other.get(ch, ch))
    return ' '.join(out)

ops = {ast.Add:operator.add, ast.Sub:operator.sub, ast.Mult:operator.mul,
       ast.Div:operator.truediv, ast.Pow:operator.pow}

def scalar(node, n):
    if isinstance(node, ast.Constant) and type(node.value) is int:
        return Decimal(node.value)
    if isinstance(node, ast.Name) and node.id == 'n':
        return Decimal(n)
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.USub, ast.UAdd)):
        value = scalar(node.operand, n)
        return -value if isinstance(node.op, ast.USub) else value
    if isinstance(node, ast.BinOp) and type(node.op) in ops:
        return ops[type(node.op)](scalar(node.left, n), scalar(node.right, n))
    if (isinstance(node, ast.Call) and isinstance(node.func, ast.Name) and
        node.func.id == 'sqrt' and len(node.args) == 1 and not node.keywords):
        return scalar(node.args[0], n).sqrt()
    raise AssertionError(ast.dump(node))

def proof(result, wrong=False):
    v = ast.parse(result.decode().replace('^','**'), mode='eval').body
    assert isinstance(v, ast.List) and len(v.elts) == 1, result
    with localcontext() as ctx:
        ctx.prec = 80
        a, b = (Decimal("4.5"), 1) if wrong else (0, 1)
        for n in range(12):
            assert abs(scalar(v.elts[0], n) - a) < Decimal('1e-64'), (n, a, result)
            a, b = b, a+b

def play(path, text, wrong=False):
    # First type precisely the user's formula; F2 on the completed card
    # copies the displayed textual result, without re-running the input.
    enter = keys(text) + ' ENTER . .'
    volume = FatFs()
    requests, modes, _ = session(path, enter + ' UP F2 ENTER . .', volume)
    assert len(requests) == 2 and requests[0] == (text.encode(), 0) and not modes, requests
    result, mode = requests[1]
    assert mode == 0
    proof(result, wrong)
    first = b'E\t'+text.encode()+b'\t'+result+b'\n'
    # The natural and linear card should have different input pixels, yet
    # represent byte-identical history. This also exercises the full card
    # viewer and restore in both modes, with actual LCD update regions.
    runs = [replay(path, enter + ' UP F4 F2 F2 F6', natural) for natural in (False, True)]
    assert all(h == snapshot(1, first) for _,h in runs)
    assert any(l.frame != r.frame for l,r in zip(runs[0][0][-5:], runs[1][0][-5:]))
    print('PASS physical key codes, 12 terms, CopyR, exact journal, natural and linear views:',
          'opt38 wrong shifted answer reproduced' if wrong else text)

def algebraic_zero(path, wrong=False):
    # Principal pivot is zero as an exact algebraic number, not merely
    # close to zero. Keep it inline: storing the normalized value first
    # would simplify the tree before it reaches the solver and hide the bug.
    zero = '(5*(1-sqrt(5))+sqrt(5)*(1-sqrt(5))+5*(1+sqrt(5))-sqrt(5)*(1+sqrt(5)))/20'
    c = Calc(path)
    assert calc(c, f'normal({zero})')[1] == '0'
    left, right = f'({zero})*a+b=1', 'a+2*b=3'
    for command, wrap in (('linsolve', lambda ans:ans), ('solve', lambda ans:'list['+ans+']')):
        for reversed_rows in (False,True):
            first, second = (right,left) if reversed_rows else (left,right)
            query = f'{command}([{first},{second}],[a,b])'
            expect = wrap('[3,1]' if wrong and not reversed_rows else '[1,1]')
            actual = calc(c,query)
            assert actual[:2] == (0,expect), (query,expect,actual)
    print('PASS algebraic zero pivot and both row orders:', 'opt38 bug reproduced' if wrong else 'correct')


def compact_sum(path):
    text = '[(((1+sqrt(5))/2)^n-((1-sqrt(5))/2)^n)/sqrt(5)]'
    for formula in (REPORT, SHIFTED, text):
        c = Calc(path)
        actual = calc(c,formula)
        assert actual[0] == 0, (formula,actual)
        if formula != text:
            assert actual[1] == text, (formula,actual)
        # Re-entering the copied expression may change term order when
        # evaluated as a plain list. Numeric identity and a fast next sum
        # matter here, not the second formatting.
        proof(actual[1].encode())
        a,b=0,1
        total=0
        for _ in range(101):
            total+=a
            a,b=b,a+b
        assert calc(c,'sum(ans[0],n,0,100)')[:2] == (0,str(total))
    # Fit and parse checks against the linked 2D typesetter, not a host
    # character-width estimate. Leave the editor and history test intact.
    sym=next(k for k in c.sym if k.startswith('_Z17calcPrettyMeasurePKc'))
    c.u.mem_write(TEXT,text.encode()+b'\0')
    assert c.call(c.sym[sym],TEXT,0,RESULT)
    w,h,_,ok=struct.unpack('<iii?',c.u.mem_read(RESULT,13))
    assert ok and w<=140 and h<=48,(w,h,ok)
    print('PASS single-denominator 47-byte answer, natural bounds',w,h,'and exact sum after re-entry')
    z='((sqrt(5)+1)*(sqrt(5)-1)-4)'
    for right, expected in ((2,'[x,1]'),(3,'[]')):
        pair=(f'{z}*x+y=1',f'{z}*x+2*y={right}')
        for equations in (pair,pair[::-1]):
            q='linsolve(['+','.join(equations)+'],[x,y])'
            found=calc(c,q)
            assert found[:2] == (0,expected),(q,found,expected)
    print('PASS same-rank and incompatible systems with hidden zero pivots')


if __name__ == '__main__':
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('elf')
    modes=cli.add_mutually_exclusive_group()
    modes.add_argument('--expect-opt38-shift-bug', action='store_true')
    modes.add_argument('--compact', action='store_true')
    args=cli.parse_args()
    play(args.elf,REPORT)
    play(args.elf,SHIFTED,args.expect_opt38_shift_bug)
    algebraic_zero(args.elf,args.expect_opt38_shift_bug)
    if args.compact: compact_sum(args.elf)
