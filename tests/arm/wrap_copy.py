"""Verify Shift+F1 partial-selection copy (Shift+( and Shift+F3) and Shift softkey flip."""
import argparse
from editor import replay
from fd import H, FatFs, session, snapshot


def seed(expr):
    return ('E\t' + expr + '\t0\n').encode()


def paste_result(path, expr, select_keys, copy_key='SH LP', prefix='', suffix=''):
    v = FatFs({H: snapshot(1, seed(expr))})
    # Recall expr, enter Wrap at end, move selection, copy, clear editor, paste and submit.
    keys = 'UP F1 ' + select_keys + ' ' + copy_key + ' ON ' + prefix + 'SH RP' + suffix + ' ENTER . .'
    req, mode, _ = session(path, keys, v)
    assert not mode and len(req) == 1, (expr, select_keys, copy_key, req, mode)
    return req[0][0].decode()


def check_partial_copy(path):
    # 1. Cut identifier before '(' (previously rejected by editorCutsToken)
    assert paste_result(path, 'sin(x)', 'SH LEFT SH F1 RIGHT RIGHT RIGHT', 'SH LP') == 'sin'
    assert paste_result(path, 'sin(x)', 'SH LEFT SH F1 RIGHT RIGHT RIGHT', 'SH F3') == 'sin'
    # 2. Cut interior of identifier
    assert paste_result(path, 'sin(x)', 'SH LEFT RIGHT SH F1 RIGHT RIGHT', 'SH LP') == 'in'
    # 3. Cut number / scientific notation
    assert paste_result(path, '1.2e-3+4', 'SH LEFT RIGHT RIGHT SH F1 RIGHT RIGHT RIGHT RIGHT', 'SH LP') == '2e-3'
    # 4. Unbalanced brackets (left-open and right-close fragments)
    assert paste_result(path, 'sin(x+1)', 'SH LEFT SH F1 RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT', 'SH LP', suffix=' 2 RP') == 'sin(x+2)'
    assert paste_result(path, 'sin(x+1)', 'SH F1 LEFT LEFT LEFT LEFT', 'SH LP') == 'x+1)'
    # 5. Substring inside quoted string
    assert paste_result(path, '"hello world"', 'SH LEFT RIGHT SH F1 RIGHT RIGHT RIGHT RIGHT RIGHT', 'SH LP') == 'hello'

    # 6. Original buffer is untouched after partial copy
    v = FatFs({H: snapshot(1, seed('sin(x)'))})
    req, mode, _ = session(path, 'UP F1 SH LEFT SH F1 RIGHT RIGHT RIGHT SH LP ENTER . .', v)
    assert not mode and req == [(b'sin(x)', 0)], req

    # 7. SYMB inline editor also supports unrestricted partial copy
    v = FatFs()
    keys = 'SYMB DOWN ENTER SIN X RP SH LEFT SH F1 RIGHT RIGHT RIGHT SH LP F6 APPS SH RP ENTER . .'
    req, mode, _ = session(path, keys, v)
    assert not mode and req == [(b'sin', 0)], req

    # 8. Wrap itself still enforces syntax boundaries (partial token/unbalanced rejected, valid x wrapped)
    v = FatFs({H: snapshot(1, seed('sin(x)'))})
    req, mode, _ = session(path, 'UP F1 SH LEFT SH F1 RIGHT RIGHT RIGHT F1 F6 ENTER . .', v)
    assert not mode and req == [(b'sin(x)', 0)], req
    v = FatFs({H: snapshot(1, seed('sin(x)'))})
    req, mode, _ = session(path, 'UP F1 LEFT SH F1 LEFT F1 ENTER . .', v)
    assert not mode and req == [(b'sin((x))', 0)], req

    # 9. Empty selection fails cleanly without overwriting existing clipboard
    v = FatFs({H: snapshot(1, seed('abc'))})
    req, mode, _ = session(path, 'UP F1 SH LP SH F1 SH LP F6 ON SH RP ENTER . .', v)
    assert not mode and req == [(b'abc', 0)], req


def check_shift_softkeys(path):
    # Calc editor: SH flips bottom softbar and restores cleanly
    t, _ = replay(path, '1 PLUS 2 SH RIGHT', True)
    base, sh, after = t[2].frame, t[3].frame, t[4].frame
    assert base[112*128:] != sh[112*128:]
    assert base[112*128:] == after[112*128:]

    # Wrap mode: SH flips bottom softbar and restores cleanly
    t, _ = replay(path, '1 PLUS 2 SH F1 LEFT SH RIGHT F6', True)
    wrap_base, wrap_sh, wrap_after = t[5].frame, t[6].frame, t[7].frame
    assert wrap_base[112*128:] != wrap_sh[112*128:]
    assert wrap_base[112*128:] == wrap_after[112*128:]

    # History browse with non-empty cursor: SH flips F3 to Find and restores cleanly
    t, _ = replay(path, '7 UP SH RIGHT', True, saved=seed('7+1'))
    hb, hsh, hafter = t[1].frame, t[2].frame, t[3].frame
    assert hb[112*128:] != hsh[112*128:]
    assert hb[112*128:] == hafter[112*128:]

    # SYMB inline edit: SH flips F1/F2 to Wrap/Pair and restores cleanly
    t, _ = replay(path, 'SYMB ENTER SH RIGHT', True)
    sb, ssh, safter = t[1].frame, t[2].frame, t[3].frame
    assert sb[112*128:] != ssh[112*128:]
    assert sb[112*128:] == safter[112*128:]

    # PLOT mode: SH flips F4 to Math and restores cleanly on SH+RIGHT without full redraw
    t, _ = replay(path, 'PLOT . . SH RIGHT', True)
    pb, psh, pafter = t[2].frame, t[3].frame, t[4].frame
    assert pb[112*128:] != psh[112*128:]
    assert pb[112*128:] == pafter[112*128:]
    # Plot canvas itself is untouched when toggling SH
    assert pb[14*128:112*128] == psh[14*128:112*128]

    # MATH Catalog popup: SH flips F4 to <Page and restores cleanly
    t, _ = replay(path, 'MATH SH F4', True)
    cb, csh, cafter = t[0].frame, t[1].frame, t[2].frame
    assert cb[112*128:] != csh[112*128:]
    assert cb[112*128:] == cafter[112*128:]


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    args = p.parse_args()
    check_partial_copy(args.elf)
    check_shift_softkeys(args.elf)
    print('PASS wrap partial copy (Shift+( / Shift+F3) and Shift softkey flip/restore')
