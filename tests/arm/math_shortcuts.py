"""Diff the linked MATH menu against Calc guide and both quick template panels."""
import sys
from pathlib import Path

from elftools.elf.elffile import ELFFile

from guide import DEMOS
from numeric import Calc, answer


def verify(path):
    c = Calc(path)
    with path.open('rb') as fp:
        symbols = ELFFile(fp).get_section_by_name('.symtab')
        def table(key, width, offset=0):
            sym = symbols.get_symbol_by_name(key)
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

        quick = table('_ZL8kCatalog', 16)
        catalog = set(quick)
        guide = table('_ZN5guideL7catalogE', 12)
        cas = table('_ZN12_GLOBAL__N_1L13kCasTemplatesE', 12, 4)
        func = table('_ZN12_GLOBAL__N_1L14kFuncTemplatesE', 12, 4)
    assert len(catalog) == 312
    assert len(cas) == len(func) == 10
    assert len(guide) == len(DEMOS) == 43
    assert guide == [e.split('(', 1)[0] for e, _ in DEMOS]
    calls = {x.split('(', 1)[0] for x in cas + func if '(' in x}
    constants = {x for x in cas + func if '(' not in x}
    assert len(calls) == 16 and calls <= catalog
    flags = [c.u.mem_read(c.sym['_ZL8kCatalog']+16*i+15,1)[0] for i in range(len(quick))]
    assert calls <= {n for n,f in zip(quick,flags) if f & 1}
    homes = [(f >> 1,n) for n,f in zip(quick,flags) if f >> 1]
    assert sorted(homes)==list(enumerate(('fsolve','linsolve','inv','gcd','mean'),1))
    assert not calls.intersection(n for _,n in homes)
    assert constants == {'pi', 'e', 'i', 'infinity'}
    assert set(guide) - catalog == {'log'}
    assert {'ln', 'log10'} <= catalog
    assert answer(c, 'log(100)') == answer(c, 'ln(100)') == 'ln(100)'
    assert answer(c, 'log(2.0)') == answer(c, 'ln(2.0)') == '0.69314718056'
    assert answer(c, 'log10(100)') == '2'
    # The similar-looking series positional form is already correct.
    expected = '1+x+1/2*x^2+1/6*x^3+1/24*x^4+1/120*x^5+x^6*order_size(x)'
    assert 'series(,x,0,5)' in cas
    assert answer(c, 'series(exp(x),x,0,5)') == expected
    assert answer(c, 'taylor(exp(x),x=0,5)') == expected
    print('PASS guide 42 exact + log/ln, F1+F2 16/16 call templates + 4 constants')
    print('PASS log vs log10, series and Taylor at center zero, order five')


if __name__ == '__main__':
    verify(Path(sys.argv[1]))
