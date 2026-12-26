"""Narrow 32-bit flex character class tables without dropping a token or changing scanning.
Leave original initializers untouched; fail if a regenerated table ever exceeds 255.
Run from candidate root: python3 work/tools/compact_flex.py --check
"""
import pathlib,re,sys
p=pathlib.Path("work/Libs/src/khicas/input_lexer.cc")
src=p.read_text()
for name,length in (("ec",256),("meta",136)):
    pat=r"static yyconst (flex_int32_t|unsigned char) (yy_"+name+r")\[(\d+)\]\s*=\s*\{([^}]+)"
    m=re.search(pat,src); assert m and int(m[3])==length
    vals=list(map(int,re.findall(r"-?\d+",m[4])))
    assert len(vals)==length and min(vals)>=0 and max(vals)<=255
    print(name,length,min(vals),max(vals),sum(vals))
    if "--check" in sys.argv: assert m[1]=="unsigned char"
    else: src=src[:m.start(1)]+"unsigned char"+src[m.end(1):]
if "--check" not in sys.argv: p.write_text(src)
