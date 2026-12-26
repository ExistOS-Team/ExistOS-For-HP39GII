"""Diff the linked MATH menu against Calc guide and both quick template panels."""
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

from argument_edit import submit
from fd import H, FatFs, session
from guide import DEMOS
from numeric import Calc, answer


def verify(path):
    c = Calc(path)
    with path.open('rb') as fp:
        symbols = ELFFile(fp).get_section_by_name('.symtab')
        def table(key, width, offset=0):
            sym = symbols.get_symbol_by_name(key)
            if not sym and key.startswith('_ZN12_GLOBAL__N_1L'):
                sym=symbols.get_symbol_by_name(key.replace('_ZN12_GLOBAL__N_1L','_ZN13calc_internalL',1))
            assert sym and all(s['st_size'] == sym[0]['st_size'] for s in sym)
            assert not sym[0]['st_size'] % width
            def strings(s):
                names = []
                for start in range(0, s['st_size'], width):
                    ptr = c.read32(s['st_value'] + start + offset)
                    name = bytes(c.u.mem_read(ptr, 80)).split(b'\0', 1)[0].decode()
                    names.append(name)
                return names
            result = strings(sym[0])
            assert all(strings(s) == result for s in sym)
            return result

        from catalog_abi import has_r11,rows as catalog_rows
        rr=catalog_rows(c) if has_r11(c) else None
        quick = [r[0] for r in rr] if rr else table('_ZL8kCatalog',16)
        catalog = set(quick)
        guide = table('_ZN5guideL7catalogE', 12)
        cas = table('_ZN12_GLOBAL__N_1L13kCasTemplatesE', 12, 4)
        func = table('_ZN12_GLOBAL__N_1L14kFuncTemplatesE', 12, 4)
    from catalog_expansion_review import EXPECTED_ROWS
    assert len(catalog) == EXPECTED_ROWS and {'zip', 'complex', 'find', 'nInt', 'mRowAdd', 'realroot', 'choice', 'shuffle', 'rectangular_coordinates', 'sortd', 'piecewise', 'left', 'select', 'right'} <= catalog
    assert set(['linspace', 'range', 'prepend', 'rotate', 'shift', 'mRow', 'rowspace', 'pivot', 'classes', 'randNorm', 'randbinomial', 'evalb', 'romberg']) <= catalog
    assert len(cas) == len(func) == 10
    assert len(guide) == len(DEMOS) == 43
    assert guide == [e.split('(', 1)[0] for e, _ in DEMOS]
    calls = {x.split('(', 1)[0] for x in cas + func if '(' in x}
    constants = {x for x in cas + func if '(' not in x}
    assert len(calls) == 19 and calls <= catalog
    assert func == ["approx()", "round(,)", "floor()", "ceil()", "lcm(,)",
                    "median([])", "det()", "rref()", "rank()", "infinity"]
    hardware = {"sqrt", "abs", "sum", "pi", "i", "e", "sin", "cos", "tan",
                "asin", "acos", "atan", "ln", "exp", "log10"}
    assert not hardware.intersection(x.split("(", 1)[0] for x in func)
    flags = [r[-1] for r in rr] if rr else [c.u.mem_read(c.sym['_ZL8kCatalog']+16*i+15,1)[0] for i in range(len(quick))]
    assert calls <= {n for n,f in zip(quick,flags) if f & 1}
    homes = [((f & 14) >> 1,n) for n,f in zip(quick,flags) if f & 14]
    assert sorted(homes)==list(enumerate(('fsolve','linsolve','inv','gcd','mean'),1))
    assert not calls.intersection(n for _,n in homes)
    assert constants == {'infinity'}
    assert set(guide) - catalog == {'log'}
    assert {'ln', 'log10'} <= catalog
    assert answer(c, 'log(100)') == answer(c, 'ln(100)') == 'ln(100)'
    assert answer(c, 'log(2.0)') == answer(c, 'ln(2.0)') == '0.69314718056'
    assert answer(c, 'log10(100)') == '2'
    # The similar-looking series positional form is already correct.
    expected = '1+x+1/2*x^2+1/6*x^3+1/24*x^4+1/120*x^5+x^6*order_size(x)'
    assert 'solve(,x)' in cas
    assert 'series(,x,0,5)' in cas
    assert answer(c, 'series(exp(x),x,0,5)') == expected
    assert answer(c, 'taylor(exp(x),x=0,5)') == expected
    for keys, expr, expected in (
        ("F1 3 X X2 MINUS 4", "solve(x^2-4,x)", "list[-2,2]"),
        ("F1 3 X X2 SH DOT 4", "solve(x^2=4,x)", "list[-2,2]"),
        ("MATH F5 X MINUS 2 SH DOWN SH DOWN 0", "fsolve(x-2,x,0)", "2"),
        ("F2 1 3 SLASH 2", "approx(3/2)", "1.5"),
        ("F2 2 1 DOT 8", "round(1.8)", "2"),
        ("F2 3 NEG 1 DOT 8", "floor(-1.8)", "-2"),
        ("F2 4 NEG 1 DOT 8", "ceil(-1.8)", "-1"),
        ("F2 5 6 SH DOWN 8", "lcm(6,8)", "24"),
        ("F2 6 1 COMMA 4 COMMA 2", "median([1,4,2])", "2"),
        ("F2 0", "infinity", None),
        ("SH PLUS X SH DOWN SH DOWN 2 SH DOWN 4", "sum(x,x,2,4)", "9"),
    ):
        submit(path, keys, expr, expected)
    untouched_solve = FatFs()
    session(path, "F1 3 ENTER . .", untouched_solve)
    assert b'E\tsolve(' not in untouched_solve.files.get(H,b'')
    rejected = FatFs()
    requests, _, _ = session(path, "SH PLUS X SH DOWN SH DOWN SH DOWN 4 ENTER . .", rejected)
    assert not requests and H not in rejected.files
    # The failed ENTER puts the caret in the missing lower-bound field.
    submit(path, "SH PLUS X SH DOWN SH DOWN SH DOWN 4 ENTER 2", "sum(x,x,2,4)", "9")
    # The scalar object registry replaced the old pre-populated F2 row.
    # Use the real new-object, save, reopen and two-level return keys on R11.
    # Both routes copy the saved expression out of SYMB and re-evaluate in Calc.
    if rr is not None:
        submit(path,"SYMB F1 1 SH PLUS X SH DOWN SH DOWN SH DOWN 4 F5 2 "
                    "F5 . . F5 SH LP F6 F6 SH RP","sum(x,x,2,4)","9")
    else:
        submit(path,"SYMB DOWN ENTER SH PLUS X SH DOWN SH DOWN SH DOWN 4 F5 2 "
                    "ENTER . . ENTER SH LP F6 APPS SH RP","sum(x,x,2,4)","9")
    print('PASS guide 42 exact + log/ln, F1+F2 19/19 distinct calls + infinity, no F2 hardware duplicates')
    print('PASS log vs log10, series and Taylor at center zero, order five')


if __name__ == '__main__':
    verify(Path(sys.argv[1]))
