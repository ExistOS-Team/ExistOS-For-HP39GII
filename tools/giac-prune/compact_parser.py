#!/usr/bin/env python3
"""Deterministic helper-factoring for hp39_reduce_cold in input_parser.cc.

Replaces repetitive inline symbolic(at_*, gen(makevecteur(...), _SEQ__VECT)) and
symbolic(at_*, makesequence(...)) expressions with noinline AST helpers, cutting
duplicate Thumb-1 gen/vecteur destructor epilogues while keeping 100% identical ASTs.
"""
from __future__ import annotations
import pathlib, re

ROOT = pathlib.Path(__file__).resolve().parents[3]
PAR = ROOT / "work/Libs/src/khicas/input_parser.cc"
MARKER = "/* HP39_COMPACT_REDUCE_HELPERS */"

HELPERS = """
/* HP39_COMPACT_REDUCE_HELPERS */
static __attribute__((noinline)) gen hp39_sy_seq2(const unary_function_ptr *at, const gen &a, const gen &b) {
  return symbolic(at, gen(makevecteur(a, b), _SEQ__VECT));
}
static __attribute__((noinline)) gen hp39_sy_seq3(const unary_function_ptr *at, const gen &a, const gen &b, const gen &c) {
  return symbolic(at, gen(makevecteur(a, b, c), _SEQ__VECT));
}
static __attribute__((noinline)) gen hp39_sy_seq4(const unary_function_ptr *at, const gen &a, const gen &b, const gen &c, const gen &d) {
  return symbolic(at, gen(makevecteur(a, b, c, d), _SEQ__VECT));
}
static __attribute__((noinline)) gen hp39_sy_vec2(const unary_function_ptr *at, const gen &a, const gen &b) {
  return symbolic(at, makevecteur(a, b));
}
static __attribute__((noinline)) gen hp39_sy_vec3(const unary_function_ptr *at, const gen &a, const gen &b, const gen &c) {
  return symbolic(at, makevecteur(a, b, c));
}
static __attribute__((noinline)) gen hp39_sy_vec4(const unary_function_ptr *at, const gen &a, const gen &b, const gen &c, const gen &d) {
  return symbolic(at, makevecteur(a, b, c, d));
}
static __attribute__((noinline)) gen hp39_mk_seq2(const gen &a, const gen &b) {
  return gen(makevecteur(a, b), _SEQ__VECT);
}
static __attribute__((noinline)) gen hp39_mk_seq3(const gen &a, const gen &b, const gen &c) {
  return gen(makevecteur(a, b, c), _SEQ__VECT);
}
"""

def split_args(s: str) -> list[str]:
    args, cur, depth = [], [], 0
    in_str = None
    i = 0
    while i < len(s):
        ch = s[i]
        if in_str:
            cur.append(ch)
            if ch == '\\' and i + 1 < len(s):
                i += 1
                cur.append(s[i])
            elif ch == in_str:
                in_str = None
        else:
            if ch in ('"', "'"):
                in_str = ch
                cur.append(ch)
            elif ch in '([{':
                depth += 1
                cur.append(ch)
            elif ch in ')]}':
                depth -= 1
                cur.append(ch)
            elif ch == ',' and depth == 0:
                args.append(''.join(cur).strip())
                cur = []
            else:
                cur.append(ch)
        i += 1
    if cur or args:
        args.append(''.join(cur).strip())
    return args

def find_call_end(s: str, open_idx: int) -> int:
    depth = 0
    in_str = None
    i = open_idx
    while i < len(s):
        ch = s[i]
        if in_str:
            if ch == '\\' and i + 1 < len(s):
                i += 2
                continue
            if ch == in_str:
                in_str = None
        else:
            if ch in ('"', "'"):
                in_str = ch
            elif ch == '(':
                depth += 1
            elif ch == ')':
                depth -= 1
                if depth == 0:
                    return i
        i += 1
    return -1

def transform_calls(body: str) -> tuple[str, int]:
    count = 0
    # Repeatedly transform innermost-outward or top-down
    changed = True
    while changed:
        changed = False
        # 1. symbolic(at_X, gen(makevecteur(a,b[,c[,d]]), _SEQ__VECT)) or symbolic(at_X, makesequence(a,b[,c[,d]]))
        for m in re.finditer(r'\bsymbolic\(', body):
            start = m.start()
            end = find_call_end(body, m.end() - 1)
            if end < 0:
                continue
            inner = body[m.end():end]
            args = split_args(inner)
            if len(args) != 2:
                continue
            at_arg, second = args[0], args[1]
            if not re.match(r'^at_\w+$', at_arg):
                continue
            repl = None
            # Check gen(makevecteur(...), _SEQ__VECT)
            mg = re.match(r'^gen\(\s*makevecteur\((.*)\)\s*,\s*_SEQ__VECT\s*\)$', second, re.S)
            if mg:
                vargs = split_args(mg.group(1))
                if len(vargs) in (2, 3, 4):
                    repl = f"hp39_sy_seq{len(vargs)}({at_arg}, {', '.join(vargs)})"
            if repl is None:
                ms = re.match(r'^makesequence\((.*)\)$', second, re.S)
                if ms:
                    vargs = split_args(ms.group(1))
                    if len(vargs) in (2, 3, 4):
                        repl = f"hp39_sy_seq{len(vargs)}({at_arg}, {', '.join(vargs)})"
            if repl is None:
                mv = re.match(r'^makevecteur\((.*)\)$', second, re.S)
                if mv:
                    vargs = split_args(mv.group(1))
                    if len(vargs) in (2, 3, 4):
                        repl = f"hp39_sy_vec{len(vargs)}({at_arg}, {', '.join(vargs)})"
            if repl is not None:
                body = body[:start] + repl + body[end + 1:]
                count += 1
                changed = True
                break
        if changed:
            continue
        # 2. Remaining standalone gen(makevecteur(a,b[,c]), _SEQ__VECT)
        for m in re.finditer(r'\bgen\(\s*makevecteur\(', body):
            start = m.start()
            end = find_call_end(body, start + 3)
            if end < 0:
                continue
            inner = body[start + 4:end]
            args = split_args(inner)
            if len(args) == 2 and args[1] == '_SEQ__VECT' and args[0].startswith('makevecteur(') and args[0].endswith(')'):
                vargs = split_args(args[0][len('makevecteur('):-1])
                if len(vargs) in (2, 3):
                    repl = f"hp39_mk_seq{len(vargs)}({', '.join(vargs)})"
                    body = body[:start] + repl + body[end + 1:]
                    count += 1
                    changed = True
                    break
    return body, count

def main() -> int:
    txt = PAR.read_text()
    if MARKER in txt:
        print("input_parser.cc already compacted.")
        return 0
    m_fn = re.search(r'(static void hp39_reduce_cold\(.*?\n\{)(.*?)(\n\})', txt, re.S)
    assert m_fn, "Could not locate hp39_reduce_cold"
    new_body, cnt = transform_calls(m_fn.group(2))
    new_txt = txt[:m_fn.start()] + HELPERS + m_fn.group(1) + new_body + m_fn.group(3) + txt[m_fn.end():]
    PAR.write_text(new_txt)
    print(f"Factored {cnt} AST constructor calls in hp39_reduce_cold")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
