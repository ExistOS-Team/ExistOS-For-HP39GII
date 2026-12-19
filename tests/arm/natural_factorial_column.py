"""Real Natural keys; manual entry semantics vs byte-exact recalled text."""
from pathlib import Path
import argparse
from natural_keys import KEYS
from natural_equation_review import run

def check(elf):
    for key,command,answer in [
        ('3 SH TIMES LEFT X2','(3^2)!','362880'),
        ('3 SH TIMES LEFT POW 2','(3^(2))!','362880'),
        ('2 POW 3 RIGHT SH LEFT RIGHT X2','(2^2)^(3)','64'),
        ('3 SH TIMES LEFT X2 BS','3!','6'),
        ('3 SH TIMES ABC 2','((3!)/(2))','3'),
        ('3 SH TIMES X2','3!^2','36'),('3 X2 SH TIMES','(3^2)!','362880'),
        ('2 POW 3 RIGHT SH TIMES','(2^(3))!','40320'),
        ('2 POW 3 SH TIMES','2^(3!)','64'),
        ('2 POW 3 RIGHT SH TIMES ABC 4','(((2^(3))!)/(4))','10080'),
        ('1 PLUS 2 SH F1 F5 SH TIMES','(1+2)!','6'),
        ('3 X2 SH TIMES BS','(3^2)!','362880'),('3 SH TIMES SH TIMES','3!!','720'),
        ('3 SH TIMES POW 2','3!^(2)','36'),('SH TIMES 3','!3','false'),
        ('1 2 3 4 5 ABC 1 UP 9','((123945)/(1))','123945'),
        ('5 ABC 1 2 3 4 5 UP 9 DOWN 7','((59)/(123745))','59/123745'),
    ]:
        req,h,_=run(elf,key+' ENTER . .')
        assert req==[command] and h[-1][2]==answer,(key,req,h)
    for raw,answer in [('2^(3)!','64'),('3^2!','9'),('3^2 !','9'),('(3^2)!','362880'),('3!!','720')]:
        req,h,_=run(elf,'UP F1 SH HOME F2 F5 F6 SH HOME F2 F5 F6 ENTER . .',raw)
        assert req==[raw] and h[-1][2]==answer,(raw,req,h)
    print('PASS 17 physical routes and 5 original-text round trips')
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('elf',type=Path);check(a.parse_args().elf)
