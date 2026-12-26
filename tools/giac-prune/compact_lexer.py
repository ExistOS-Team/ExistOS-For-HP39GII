#!/usr/bin/env python3
"""Deterministic table-compaction for hp39_lex_cold in input_lexer.cc.

Replaces uniform single-statement Flex action cases with compact sorted ROM tables
plus binary search, preserving 100% identical token/yylval/index_status semantics.
"""
from __future__ import annotations
import pathlib, re, sys

ROOT = pathlib.Path(__file__).resolve().parents[3]
LEX = ROOT / "work/Libs/src/khicas/input_lexer.cc"

GEN_CONSTANTS = {"plus_inf", "minus_inf", "unsigned_inf", "undef", "cst_i", "cst_pi", "cst_e", "i__IDNT_e", "e__IDNT_e", "theta__IDNT_e", "cst_euler_gamma"}

PAT_AT = re.compile(
    r'^(?:index_status\(yyextra\)\s*=\s*([01])\s*;\s*)?'
    r'\(\*yylval\)\s*=\s*gen\(\s*(at_\w+)(?:\s*,\s*(-?\d+))?\s*\)\s*;\s*'
    r'(?:index_status\(yyextra\)\s*=\s*([01])\s*;\s*)?'
    r'return\s+(T_\w+|TI_\w+)\s*;$'
)
PAT_INT = re.compile(
    r'^(?:index_status\(yyextra\)\s*=\s*([01])\s*;\s*)?'
    r'\(\*yylval\)\s*=\s*(-?\w+)\s*;\s*'
    r'(?:\(\*yylval\)\.subtype\s*=\s*(\w+)\s*;\s*)?'
    r'(?:index_status\(yyextra\)\s*=\s*([01])\s*;\s*)?'
    r'return\s+(T_\w+|TI_\w+)\s*;$'
)
PAT_TOK = re.compile(
    r'^(?:index_status\(yyextra\)\s*=\s*([01])\s*;\s*)?'
    r'return\s+(T_\w+|TI_\w+)\s*;$'
)

MARKER = "/* HP39_COMPACT_LEX_TABLES */"

def main() -> int:
    txt = LEX.read_text()
    if MARKER in txt:
        print("input_lexer.cc already compacted.")
        return 0

    m_fn = re.search(r'(static int hp39_lex_cold\(int yy_act,yyscan_t yyscanner,bool &emitted\)\n\{)(.*?)(\n\})', txt, re.S)
    assert m_fn, "Could not locate hp39_lex_cold"
    fn_head, fn_body, fn_tail = m_fn.group(1), m_fn.group(2), m_fn.group(3)

    sw_pos = fn_body.find("  switch (yy_act)\n    {")
    assert sw_pos >= 0
    pre_sw = fn_body[:sw_pos]
    sw_body = fn_body[sw_pos:]

    parts = re.split(r'(\ncase \d+:\n)', sw_body)
    at_rows = []
    int_rows = []
    tok_rows = []
    new_parts = [parts[0]]

    for i in range(1, len(parts), 2):
        case_hdr = parts[i]
        block = parts[i + 1]
        act = int(re.search(r'case (\d+):', case_hdr).group(1))
        m_act = re.search(r'(?:^|\n)#line \d+ "input_lexer\.ll"\n(.*?)\n\tYY_BREAK', block, re.S)
        # Only compact if there is no fallthrough label or trailing code after YY_BREAK
        if m_act:
            after = block[m_act.end():]
            # Check that 'after' has only whitespace / comments (no extra code)
            after_clean = re.sub(r'/\*.*?\*/', '', after, flags=re.S).strip()
            code = m_act.group(1).strip()
            if not after_clean:
                m1 = PAT_AT.match(code)
                if m1:
                    idx = m1.group(1) if m1.group(1) is not None else (m1.group(4) if m1.group(4) is not None else "-1")
                    at_sym = m1.group(2)
                    sub = m1.group(3) if m1.group(3) is not None else "0"
                    tok = m1.group(5)
                    at_rows.append((act, tok, at_sym, int(sub), int(idx)))
                    continue
                m2 = PAT_INT.match(code)
                if m2 and m2.group(2) not in GEN_CONSTANTS and not m2.group(2).startswith("at_"):
                    idx = m2.group(1) if m2.group(1) is not None else (m2.group(4) if m2.group(4) is not None else "-1")
                    val = m2.group(2)
                    sub = m2.group(3) if m2.group(3) is not None else "0"
                    tok = m2.group(5)
                    int_rows.append((act, tok, val, sub, int(idx)))
                    continue
                m3 = PAT_TOK.match(code)
                if m3:
                    idx = m3.group(1) if m3.group(1) is not None else "-1"
                    tok = m3.group(2)
                    tok_rows.append((act, tok, int(idx)))
                    continue
        new_parts.append(case_hdr)
        new_parts.append(block)

    at_rows.sort(key=lambda r: r[0])
    int_rows.sort(key=lambda r: r[0])
    tok_rows.sort(key=lambda r: r[0])

    # Build compact static tables + binary search dispatch
    lines = [
        MARKER,
        "  struct Hp39LexAt { uint16_t act; uint16_t tok; const unary_function_ptr * const *at; int8_t sub; int8_t idx; };",
        "  static const Hp39LexAt kAt[] = {",
    ]
    for act, tok, at_sym, sub, idx in at_rows:
        lines.append(f"    {{{act}, {tok}, &{at_sym}, {sub}, {idx}}},")
    lines += [
        "  };",
        "  {",
        "    unsigned lo = 0, hi = sizeof(kAt)/sizeof(kAt[0]);",
        "    while (lo < hi) {",
        "      unsigned mid = (lo + hi) >> 1;",
        "      if (kAt[mid].act < (unsigned)yy_act) lo = mid + 1; else hi = mid;",
        "    }",
        "    if (lo < sizeof(kAt)/sizeof(kAt[0]) && kAt[lo].act == (unsigned)yy_act) {",
        "      if (kAt[lo].idx >= 0) index_status(yyextra) = kAt[lo].idx;",
        "      (*yylval) = gen(*kAt[lo].at, kAt[lo].sub);",
        "      return kAt[lo].tok;",
        "    }",
        "  }",
        "  struct Hp39LexInt { uint16_t act; uint16_t tok; int16_t val; int16_t sub; int8_t idx; };",
        "  static const Hp39LexInt kInt[] = {",
    ]
    for act, tok, val, sub, idx in int_rows:
        lines.append(f"    {{{act}, {tok}, (int16_t)({val}), (int16_t)({sub}), {idx}}},")
    lines += [
        "  };",
        "  {",
        "    unsigned lo = 0, hi = sizeof(kInt)/sizeof(kInt[0]);",
        "    while (lo < hi) {",
        "      unsigned mid = (lo + hi) >> 1;",
        "      if (kInt[mid].act < (unsigned)yy_act) lo = mid + 1; else hi = mid;",
        "    }",
        "    if (lo < sizeof(kInt)/sizeof(kInt[0]) && kInt[lo].act == (unsigned)yy_act) {",
        "      if (kInt[lo].idx >= 0) index_status(yyextra) = kInt[lo].idx;",
        "      (*yylval) = (int)kInt[lo].val;",
        "      if (kInt[lo].sub) (*yylval).subtype = kInt[lo].sub;",
        "      return kInt[lo].tok;",
        "    }",
        "  }",
        "  struct Hp39LexTok { uint16_t act; uint16_t tok; int8_t idx; };",
        "  static const Hp39LexTok kTok[] = {",
    ]
    for act, tok, idx in tok_rows:
        lines.append(f"    {{{act}, {tok}, {idx}}},")
    lines += [
        "  };",
        "  {",
        "    unsigned lo = 0, hi = sizeof(kTok)/sizeof(kTok[0]);",
        "    while (lo < hi) {",
        "      unsigned mid = (lo + hi) >> 1;",
        "      if (kTok[mid].act < (unsigned)yy_act) lo = mid + 1; else hi = mid;",
        "    }",
        "    if (lo < sizeof(kTok)/sizeof(kTok[0]) && kTok[lo].act == (unsigned)yy_act) {",
        "      if (kTok[lo].idx >= 0) index_status(yyextra) = kTok[lo].idx;",
        "      return kTok[lo].tok;",
        "    }",
        "  }",
    ]

    dispatch_block = "\n".join(lines) + "\n"
    new_fn = fn_head + pre_sw + dispatch_block + "".join(new_parts) + fn_tail
    new_txt = txt[:m_fn.start()] + new_fn + txt[m_fn.end():]
    LEX.write_text(new_txt)
    print(f"Compacted hp39_lex_cold: at={len(at_rows)}, int={len(int_rows)}, tok={len(tok_rows)} (total {len(at_rows)+len(int_rows)+len(tok_rows)} cases)")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
