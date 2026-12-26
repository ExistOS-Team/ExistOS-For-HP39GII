"""Test SI consistency through Desk input and the linked Calc mksa worker."""
from pathlib import Path
import ast,math,operator,re,sys
from numeric import Calc,answer
from editor import replay

def factor(s):
    def value(n):
        if isinstance(n,ast.Constant) and type(n.value) in (int,float):
            return float(n.value)
        assert isinstance(n,ast.BinOp)
        return {ast.Mult:operator.mul,ast.Div:operator.truediv}[type(n.op)](value(n.left),value(n.right))
    return value(ast.parse(s,mode='eval').body)

def check(path):
    source=(Path(__file__).resolve().parents[2]/'System/applications/user/workbench/Measures.h').read_text()
    c=Calc(path)
    dimensions={'length':'m','temp':'K','mass':'kg','speed':'(m*s^-1)','area':'(m^2)','volume':'(m^3)',
                'duration':'s','pressure':'(kg*m^-1*s^-2)','energy':'(kg*m^2*s^-2)',
                'power':'(kg*m^2*s^-3)','force':'(kg*m*s^-2)','angle':'','freq':'(s^-1)','accel':'(m*s^-2)'}
    def probe(tag,expected,dim=None):
        out=answer(c,'mksa(1'+tag+')')
        value,sep,units=out.partition('_')
        assert dim is None or units==dim,(tag,out,dim)
        assert math.isclose(float(value),expected,rel_tol=6e-9),(tag,out,expected)
        return out
    count=0
    for name,rows in re.findall(r'(?:static constexpr|HP39_UNIT_TABLE) Measure (\w+)\[\]\s*=\s*\{(.*?)\};',source,re.S):
        for label,expr,tag in re.findall(r'\{"([^"]+)",([^,]+),"([^"]+)"\}',rows):
            scale=factor(expr)
            if name=='volume':scale*=1e-3
            if name=='angle':scale*=math.pi/180
            # MKSA strips the dimensionless radian, it does not change
            # angular speed to cycles per second like the Frequency tool.
            if label=='rad/s':scale*=2*math.pi
            print(name,label,tag,probe(tag,scale,dimensions[name]))
            count+=1
    assert count==91,count
    constants=dict(re.findall(r'\{"([^"]+)","[^"]+","([^"]+)",.*?Origin::',source))
    pairs={'_u':'u','_Faraday_':'F','_alpha_':'a','_mp_':'mp','_me_':'me','_qe_':'e','_h_':'h',
           '_G_':'G','_mu0_':'mu0','_epsilon0_':'eps0','_R_':'R','_k_':'k','_NA_':'NA'}
    for tag,label in pairs.items():
        print(label,tag,probe(tag,float(constants[label])))
    for tag,pounds in [('_ton',2000),('_tonUK',2240)]:
        print(tag,probe(tag,pounds*0.45359237,'kg'))
    print('PASS',count,'unit labels,',len(pairs),'constants, two ton mappings')
    for keys,prefix in [('SH F5 1 5 SH F2 ENTER . .',b'E\t(5_m)\t5_m'),
                        ('SH F5 0 F3 F5 ENTER . .',b'E\t299792458\t299792458'),
                        ('SH F5 0 F4 ENTER . .',b'E\t(299792458_(m/s))\t299792458_(m/s)')]:
        _,hist=replay(path,keys,True)
        assert prefix in hist,(keys,hist)
    print('PASS ARM Units and Constants, transfer with and without unit')
if __name__=='__main__':check(Path(sys.argv[1]))
