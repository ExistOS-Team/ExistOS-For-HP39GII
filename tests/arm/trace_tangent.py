"""APPS/SYMB/PLOT: numeric derivative snapshot, real clipboard, real paste."""
import argparse,hashlib
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R, UC_ARM_REG_SP as SP
from keypad import run,FatFs,ENGINE,TEXT,word
from slope import ABS,BIG,GIAC,MIXED

def trace(expr='X X2',x='NEG 2',deg=False):
    return ('F4 ' if deg else '')+'SYMB DOWN '+expr+' ENTER . PLOT . . 2 MATH 6 '+x+' ENTER '
class Session:
    def __init__(self,path,keys,*,save=None):
        panel=bytearray(128*127)
        self.keys=keys.split()
        self.notes=[];self.req=[];self.mode=[];self.ticks=[];self.areas=[];self.changed=[]
        self.fb=0;self.count=0
        def observe(c,key,fb):
            if key is not None:
                current=bytes(c.u.mem_read(fb,128*127))
                assert current==panel,('missing LCD update',key,len(self.ticks))
                self.ticks.append(current);self.areas.append(self.count);self.count=0
                return
            def transfer(u,pc,n,data):
                buf,x0,y0,x1=[u.reg_read(R+i)for i in range(4)]
                y1=c.read32(u.reg_read(SP))
                assert buf==fb and 0<=x0<=x1<256 and 0<=y0<=y1<127
                self.count+=(x1-x0+1)*(y1-y0+1)
                source=u.mem_read(fb,len(panel))
                for y in range(y0,y1+1):
                    a,z=y*128+x0//2,y*128+x1//2
                    left,right=panel[a],panel[z]
                    panel[a:z+1]=source[a:z+1]
                    if x0&1:panel[a]=(left & 240)|(panel[a]&15)
                    if not x1&1:panel[z]=(right & 15)|(panel[z]&240)
            def submit(u,pc,n,data):
                expr=bytes(u.mem_read(u.reg_read(R+1),192)).split(b'\0',1)[0]
                self.req.append(expr)
                self.mode.append((u.reg_read(R+2),u.reg_read(R+3)))
            def toast(u,pc,n,data):
                msg=bytes(u.mem_read(u.reg_read(R+1),60)).split(b'\0',1)[0]
                self.notes.append(msg)
            def setting(u,pc,n,data):self.changed.append(data)
            a=ENGINE+0x7f00
            c.u.mem_write(a,bytes.fromhex('1eff2fe1'))
            c.u.mem_write(TEXT+56,word(a))
            c.u.hook_add(UC_HOOK_CODE,transfer,begin=a,end=a)
            for k,off in c.sym.items():
                a=off&~1
                if k.startswith('_ZN12_GLOBAL__N_1L8setToastE'):fn=toast
                elif k.startswith('_ZN10CalcEngine9beginEvalEPKcbb'):fn=submit
                elif k in ('config_set_calc_approx','config_set_calc_deg'):fn=setting
                else:continue
                c.u.hook_add(UC_HOOK_CODE,fn,k,begin=a,end=a)
            c.u.ctl_flush_tb()
        volume=FatFs(save or {})
        run(path,volume,keys+' HOME',settings=True,observe=observe)
        self.history=volume.files.get('/calc_history.bak',volume.files.get('/calc_history.txt',b''))
        assert len(self.keys)==len(self.ticks),(len(self.keys),len(self.ticks))
        assert all(len(n)<=47 for n in self.notes)

    def last(self,key):
        return len(self.keys)-1-self.keys[::-1].index(key)
    def digest(self):
        return hashlib.sha256(b''.join(self.ticks)).hexdigest()


def run_trace(elf,baseline=None):
    # Every case enters through the keyboard and actual LCD driver; no
    # state is injected into the expression, slots or clipboard.
    line=b'(-4.0*(x+2.0)+4.0)'
    tail=' SH RP ENTER . .'
    seed='2 3 SH LP ON '
    count=steps=0
    pictures=hashlib.sha256()
    def one(keys,want,toast,units=False,*,result=None,match=False):
        nonlocal count,steps
        s=Session(elf,keys)
        assert s.req==want,(keys,s.req,s.notes)
        assert s.mode==[(0,int(units))]*len(want),(keys,s.mode)
        assert s.changed==(['config_set_calc_deg']if units else []),(keys,s.changed)
        assert s.notes[-1].startswith(toast),(keys,s.notes)
        assert b'!\t'not in s.history,(keys,s.history)
        if result is not None:assert s.history.endswith(b'\t'+result+b'\n'),s.history
        if not want:assert not s.history
        if match and baseline:
            old=Session(baseline,keys)
            assert s.digest()==old.digest() and s.areas==old.areas,(keys,'ordinary trace regression')
            assert s.req==old.req and s.history==old.history and s.notes==old.notes
        pictures.update(b''.join(s.ticks))
        count+=1;steps+=len(s.keys)
        return s
    # Explicit copies return to the editor. They do not submit or modify
    # the previous expression, Ans, the curve or the current angle mode.
    one(trace()+'5 MATH F3',[],b'Copied ~tangent')
    one('2 3 '+trace()+'5 MATH F2 ENTER . .',[b'23'],b'Copied ~slope',result=b'23')
    one('4 1 ENTER . . '+trace()+'5 MATH F3 TIMES 2 ENTER . .',
        [b'41',b'ans*2'],b'Copied ~tangent',result=b'82')
    one(trace()+'5 MATH F2 SH RP X2 ENTER . .',[b'(-4.0)^2'],b'Copied ~slope',result=b'16')
    one(trace()+'5 MATH F1'+tail,[b'(-2.0)'],b'Copied ~x',result=b'-2')
    one(trace()+'5 SH F4 F3'+tail,[line],b'Copied ~tangent')
    one(trace()+'5 MATH 5 . . MATH F3'+tail,[line],b'Copied ~tangent')
    # A manually submitted new line at 0 reads -4, while f2=x^2 remains 0.
    for slot,value in (('',b'(-4.0)'),('2 ',b'0.0')):
        one(trace()+'5 MATH F3 SH RP PLOT . . '+slot+'MATH 6 0 ENTER MATH F2 ON'+tail,[value],b'Copied ~y')
    one(trace('X X2','0 DOT 1 2 3')+'5 MATH F3'+tail,[b'(0.246*(x-0.123)+0.015129)'],b'Copied ~tangent')
    one(trace('SIN X RP','0',True)+'5 MATH F3'+tail,[b'(0.017453292519943295*x)'],b'Copied ~tangent',True)
    one(trace('X'+BIG,'0')+'5 MATH F3'+tail,[b'(1.0*x+1000000000000000.0)'],b'Copied ~tangent')
    one(trace('LP X MINUS 1 RP SLASH LP X PLUS 1 RP','0')+'5 MATH F3'+tail,
        [b'(2.0*x-1.0)'],b'Copied est. tangent')
    one(trace('1 SLASH LP 1 PLUS X X2 RP','0')+'5 MATH F3'+tail,
        [b'(0.0*x+1.0)'],b'Copied est. tangent')
    # Reject unsafe conversions; the old 23 must still paste and evaluate.
    for expression,key in [(ABS,'F2'),('1 SLASH X','F3'),('SH X2 X RP','F3'),
            ('1 PLUS LP '+ABS+' RP SLASH 1 '+'0 '*15,'F2'),
            ('X PLUS LP '+ABS+' RP SLASH 1 '+'0 '*7,'F3')]:
        one(seed+trace(expression,'0')+'5 MATH '+key+' F6'+tail,
            [b'23'],b'No stable slope to copy',result=b'23')
    one(seed+trace(GIAC,'0 DOT 2 5')+'5 MATH F3 F6'+tail,[b'23'],b'Need fast curve',result=b'23')
    one(seed+MIXED+' 2 5 MATH F3 F6'+tail,[b'23'],b'Use explicit y=f(x)',result=b'23')
    for switch in ('','5 5 '):
        one(trace()+switch+'MATH F3'+tail,[b'[-2.0,4.0]'],b'Copied ~[x,y]',match=True)
    print('PASS trace tangent',count,'sessions',steps,'LCD-checked keys',
          pictures.hexdigest(),flush=True)


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline',help='Same-compiler ELF, compare ordinary copy controls')
    args=p.parse_args()
    run_trace(args.elf,args.baseline)
