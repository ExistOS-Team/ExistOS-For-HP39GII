"""Read original Flex arrays left intact under the non-HP39 branch and regenerate the paired table. Run from project parent."""
from pathlib import Path
import re,sys
p=Path("work/Libs/src/khicas/input_lexer.cc");s=p.read_text()
def read(name):
    m=re.search(r"static yyconst flex_int16_t "+name+r"\[2185\]\s*=\s*\{([^}]+)\}\s*;",s)
    v=list(map(int,re.findall(r"-?\d+",m[1])));assert len(v)==2185 and all(0<=x<=32767 for x in v);return v
pairs=list(zip(read("yy_chk"),read("yy_nxt")))
out="/* Generated from the authoritative Flex arrays in input_lexer.cc. */\nstruct hp39_transition_row { flex_int16_t check, next; };\nstatic_assert(sizeof(hp39_transition_row)==4,\"two halfwords\");\nstatic const hp39_transition_row hp39_transition[] = {\n"+"".join(" "+",".join("{"+str(x)+","+str(y)+"}" for x,y in pairs[i:i+10])+",\n" for i in range(0,len(pairs),10))+"};\n"
dst=p.with_name("hp39_transition.inc")
if "--check" in sys.argv:assert dst.read_text()==out
else:dst.write_text(out)
print("Validated 2185 check/next pairs without changing Flex transition words")
