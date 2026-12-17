"""Matching physical Shift keycaps share Files clipboard with VARS."""
import sys
from desktop_panel import Desktop, KEYS
from files_r6 import ManagedVolume

def main(elf):
    KEYS.update(SH=64, LP=42, RP=43, VARS=24)
    v=ManagedVolume({b'/src.txt':b'data'},[b'/box',b'/next'])
    d=Desktop(elf,v)
    def keys(seq):
        for k in seq.split():d.verify(k)
    keys('F2 9 SH LP 0 ENTER VARS 4')
    assert v.files[b'/box/src.txt']==v.files[b'/src.txt']==b'data'
    keys('VIEWS 9 VARS 3 0 DOWN ENTER SH RP')
    assert v.files[b'/next/src.txt']==b'data' and b'/src.txt' not in v.files
    keys('SH RP')
    assert d.text('fm_notice')==b'Nothing to paste'
    # Viewer, Finder and Name entry own the parenthesis keys.
    keys('ENTER SH LP SH RP')
    assert d.num('viewer_active') and not d.text('fm_notice')
    keys('F6 MATH SH LP SH RP F6')
    keys('VARS 6 SH LP SH RP ENTER')
    assert b'/next/lm' in v.files
    print('PASS physical Files Copy/Paste, shared VARS clipboard, modal precedence')

if __name__=='__main__':main(sys.argv[1])
