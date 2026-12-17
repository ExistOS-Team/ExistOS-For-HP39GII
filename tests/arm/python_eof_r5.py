"""Normal Python app keypad: locate a syntax error at virtual EOF."""
import argparse
from python_app import PythonKeys

def check(elf,fixed):
    for br,tail,wrapped,line,match in [
        (b'\n',b'if True:\n',0,18,'SyntaxError'),
        (b'\r\n',b'print(\r\n',0,18,'SyntaxError'),
        (b'\n',b'x=(' + b'1+'*45+b'\n',2,18,'SyntaxError'),
        (b'\n',b'print(',0,18,'SyntaxError'),
        (b'\r\n',b'print(\r\n\r\n\r\n',0,20,'SyntaxError'),
        (b'\n',b'print(1/0)\n',0,17,'ZeroDivisionError'),
    ]:
        data=(b'#before'+br)*16+tail
        w=PythonKeys(elf,{'/eof.py':data})
        w.tick('DOWN ENTER F5')
        output=w.execute()
        assert ('line %d'%line).encode() in output and match.encode() in output,output
        located=w.tick('F1')
        marks=[i for i in range(10) if located[(29+i*8)*128+122]!=255]
        assert marks==([9-wrapped] if fixed or match=='ZeroDivisionError' else []),marks
        if fixed:
            assert w.tick('F2 F1')==located
            w.tick('SH F1')
        w.finish()
        assert not w.disk.writes and w.disk.files['/eof.py']==data
        print('PASS EOF locate',br,line,wrapped,marks,flush=True)
    for tail,result in [(b'\0',None),(b'# comment\n',b'')]:
        w=PythonKeys(elf,{'/eof.py':b'#line\n'*16+tail})
        w.tick('DOWN ENTER F5')
        if result is None: assert not w.worker
        else: assert w.execute()==result
        w.finish()
        assert not w.disk.writes

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    a=p.parse_args()
    if a.baseline: check(a.baseline,False)
    check(a.elf,True)
