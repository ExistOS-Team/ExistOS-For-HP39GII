"""Exercise the Study Desk through both real entry points and the ARM UI loop."""
from pathlib import Path
import hashlib, argparse
from fatfs import FatFs
from keypad import run, KEYS

def check(elf,screen=None):
    KEYS.update(A=24,B=33,C=26,D=19,E=32,F=41,POW=49,ALPHA=56)
    samples=[
        ('desk','1 F2 0 F5',True,'32','32'),
        ('guide','F4 RIGHT RIGHT RIGHT RIGHT RIGHT RIGHT F6 1 F2 0 F5',True,'32','32'),
        ('draft','2 PLUS SH F5 1 F2 0 ENTER',False,'2+32','34'),
        ('feet','F5 0 1 F3 1 2 ENTER',False,'3.6576',None),
        ('speed','SH F5 1 F2 F2 F2 1 0 F5',False,'36','36'),
        ('gravity','2 DOWN F5',True,'(980665/100000)','196133/20000'),
        ('charge','SH F5 2 RIGHT F5',False,'(1602176634*10^(-28))',None),
        ('xor','SH F5 3 F4 F6 F4 F6 F3 F3 1 ENTER F5',False,'254','254'),
        ('minus','3 DOWN F F F F F2 RIGHT F5',True,'(-1)','-1'),
        ('signed','3 F2 NEG 3 2 7 6 8 SLASH 2 ENTER ENTER',True,'(-16384)','-16384'),
        ('wide','SH F5 3 F1 F1 DOWN '+' '.join(['F']*16)+' F5',False,'18446744073709551615','18446744073709551615'),
        ('cancel','6 UP F6 2 F6 3 F6 1 F6 F6 7',True,'7','7'),
        ('absolute','1 F2 NEG 2 7 4 ENTER BS 3 ENTER',True,'(-459.4)',None),
        ('mil','1 F2 F3 NEG 4 5 9 DOT 6 7 DOWN RIGHT RIGHT F5',True,'0','0'),
        ('scientific','1 F2 F2 F2 1 POW NEG 3 F5',True,'0.0036',None),
        ('pending','3 5 PLUS 6 F6 F5',True,'5','5'),
        ('division','3 5 SLASH 0 ENTER F6 F5',True,'5','5')
    ]
    rows={}
    for tag,keys,direct,expected,answer in samples:
        vol=FatFs()
        screens=[]
        def track(c,key,fb):
            if key is None:return
            frame=bytes(c.u.mem_read(fb,128*127))
            if screen:screen(tag,len(screens),key,frame)
            screens.append(hashlib.sha256(frame).hexdigest())
        run(elf,vol,keys+' ENTER . . HOME',desk=direct,observe=track)
        h=vol.files.get('/calc_history.txt',b'')
        prefix=b'E\t'+expected.encode()+b'\t'
        assert h.count(prefix)==1,(tag,expected,h)
        result=h.split(prefix)[1].split(b'\n')[0].split(b'\t')[0]
        assert result and (answer is None or result==answer.encode()),(tag,h)
        assert vol.writes==1
        rows[tag]={'frames':screens,'history':h.hex()}
        print('PASS',tag,len(screens),result.decode(errors='replace'))
    return rows
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    a=p.parse_args()
    check(a.elf)
