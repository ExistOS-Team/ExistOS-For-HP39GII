#!/usr/bin/env python3
"""Safely guard invisible non-debug *logptr(contextptr) << desktop warnings under #ifndef HP39.

Preserves 100% of:
- User-visible _print / print(...) / gprintf / dConsolePut / debug_print output
- All debug_infolevel(...) diagnostic branches
- Any statement whose operands contain potentially side-effecting calls
"""
from __future__ import annotations
import argparse, pathlib, re

ROOT = pathlib.Path(__file__).resolve().parents[3]
KHICAS = ROOT / "work/Libs/src/khicas"

TARGETS = [
    "moyal.cc", "solve.cc", "intg.cc", "vecteur.cc", "misc.cc", "gen.cc",
    "usual.cc", "plot.cc", "maple.cc", "gauss.cc", "prog.cc", "global.cc",
]

ALLOWED_FUNCS = {
    "logptr", "gettext", "print", "print_INT_", "localize", "endl", "size",
    "front", "back", "c_str", "evalf", "evalf_double", "type", "subtype",
    "is_zero", "is_undef", "abs", "fabs", "int", "double", "unsigned", "char",
    "string", "gen", "debug_ptr", "language", "xcas_mode", "calc_mode",
    "python_compat", "print_program_syntax", "what",
}

LINE_RE = re.compile(r'^(\s*)\*logptr\([^)]*\)\s*<<.*;\s*(?://.*)?$')
SKIP_CTX = ("debug_infolevel", "_print(", "gprintf(", "dConsolePut", "debug_print", "HP39_PRUNED_WARN")

def is_safe_log_line(line: str, prev_lines: list[str]) -> bool:
    if not LINE_RE.match(line):
        return False
    # Never touch inside an existing guard or debug/print context
    ctx = "\n".join(prev_lines[-8:]) + "\n" + line
    if any(k in ctx for k in SKIP_CTX):
        return False
    # Strip string and char literals before checking function calls / assignments
    stripped = re.sub(r'"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', '""', line)
    stripped = re.sub(r'//.*$', '', stripped)
    # Must be a single statement (only 1 semicolon)
    if stripped.count(';') != 1:
        return False
    # Reject assignments or increments/decrements inside operands
    if re.search(r'(?<![!<>=])=(?!=)|\+\+|--', stripped):
        return False
    # Reject unbalanced parens or braces
    if stripped.count('(') != stripped.count(')') or '{' in stripped or '}' in stripped:
        return False
    # Only allow known read-only functions in operands
    calls = set(re.findall(r'\b([A-Za-z_]\w*)\s*\(', stripped))
    if calls - ALLOWED_FUNCS:
        return False
    return True

def process_file(path: pathlib.Path, apply: bool) -> int:
    lines = path.read_text(errors="ignore").splitlines()
    out = []
    count = 0
    in_print_fn = False
    for i, line in enumerate(lines):
        if re.search(r'\bgen\s+_print\s*\(|\b_print_?s?\s*\(', line):
            in_print_fn = True
        elif in_print_fn and re.match(r'^  \}', line):
            in_print_fn = False

        if not in_print_fn and is_safe_log_line(line, lines[max(0, i-8):i]):
            indent = LINE_RE.match(line).group(1)
            out.append("#ifndef HP39 /* HP39_PRUNED_WARN */")
            out.append(line)
            out.append("#else")
            out.append(f"{indent}(void)0;")
            out.append("#endif")
            count += 1
        else:
            out.append(line)
    if apply and count:
        path.write_text("\n".join(out) + "\n")
    return count

def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--apply", action="store_true")
    args = ap.parse_args()
    total = 0
    for name in TARGETS:
        p = KHICAS / name
        if p.exists():
            n = process_file(p, args.apply)
            print(f"  {name:14s}: {n:3d} lines")
            total += n
    print(f"Total guarded non-debug *logptr warning lines: {total} (apply={args.apply})")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
