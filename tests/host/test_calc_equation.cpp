#include "../../System/applications/user/calc/CalcEquation.h"
#include <assert.h>
#include <stdio.h>

static void expect(const char *text, unsigned n, unsigned target, const char *expected) {
    const auto info = calc_eq::analyze(text);
    assert(info.rows && info.count == n);
    char cmd[192], original[192];
    assert(calc_eq::command(text, info, target, true, cmd, sizeof(cmd)));
    assert(strcmp(cmd, expected) == 0);
    assert(calc_eq::restore(cmd, original, sizeof(original)));
    assert(strcmp(original, text) == 0);
    assert(!calc_eq::command(text, info, target, true, cmd, strlen(expected)));
}

int main() {
    expect("2*x+3=7", 1, 0, "solve(2*x+3=7,x)");
    expect("t^2=9", 1, 0, "solve(t^2=9,t)");
    expect("a*x+b=0", 3, 1, "solve(a*x+b=0,x)");
    expect("x+y=5", 2, 1, "solve(x+y=5,y)");
    expect("x+y=5\nx-y=1", 2, 0, "solve([x+y=5,x-y=1],[x,y])");
    expect("y^2+x^2=5\nx+y=3", 2, 0, "solve([y^2+x^2=5,x+y=3],[y,x])");
    expect("atan2(y,x)=0\nx+y=3", 2, 0, "solve([atan2(y,x)=0,x+y=3],[y,x])");
    expect("1e-3+x=1E+2", 1, 0, "solve(1e-3+x=1E+2,x)");
    expect("1/sin(x)=2^sin(x)", 1, 0, "solve(1/sin(x)=2^sin(x),x)");
    expect("log10(100)*x=pi+ans+infinity", 1, 0, "solve(log10(100)*x=pi+ans+infinity,x)");
    expect("xy=1", 1, 0, "solve(xy=1,xy)");
    const char *not_intent[] = {
        "", "1+1=2", "2x=2", "2(x+1)=4", "x^2+3*x+2", "x:=3", "x==1",
        "x<=1", "x!=1", "x=1=2", "solve(x^2=4,x)", "fsolve(x=1,x)",
        "x=y:=2", "int(x,x,0,y)=2", "ans[0,2]=x", "x=_m",
        "[x=1,y=2]", "sin(x=y)=3", "\"x = y\"", "x=1\n", "x=1\ny=",
        "x=1\ny=2\nz=3", "a+b+c+d+f=1", "x=(y:=2)", "x=y//z",
        "x=atan2(,y)", "x=sin()", "x=sin(1,)", "x=1;purge(x)", "x=1e-", "x=++y", "x=--y"
    };
    for (const char *s : not_intent) {
        if (calc_eq::analyze(s).rows) fprintf(stderr, "Unexpected solve intent: %s\n", s);
        assert(!calc_eq::analyze(s).rows);
    }
    const char *guarded[] = {
        "(x-1)/(x-1)=x", "0/x=x", "x/0=1", "x/(0-2)=1",
        "x/1e-999999=1", "x/1e+309=1", "1/2^x=x", "x^3^(-2)=2",
        "x^-2=1", "x^(-2)=1", "x^0=1", "x^0.5=2", "x^(1/2)=2",
        "sqrt(x)^2=-1", "exp(ln(x))=-1", "sin(x)=0", "log10(100)*x=1",
        "x+y=5\ny/0=2"
    };
    const char *ordinary[] = {
        "2*x+3=7", "x^(2)=2", "x^2=2", "x^((+2))=2", "x*(-2)=6",
        "x/2=1", "x/(2)=1", "x/(-2)=1", "x/-2=1", "x/((-2.5e-3))=1",
        "1e-3+x=1E+2", "x/.5=1", "x^2/2=1", "abs(x)=1", "x+y=5\nx-y=1"
    };
    for (const char *s : guarded)
        assert(calc_eq::analyze(s).rows && calc_eq::requiresDomainCheck(s));
    for (const char *s : ordinary)
        assert(calc_eq::analyze(s).rows && !calc_eq::requiresDomainCheck(s));
    expect("x**2=4", 1, 0, "solve(x**2=4,x)");
    assert(!calc_eq::requiresDomainCheck("x**2=4"));
    assert(calc_eq::requiresDomainCheck("1/2**x=x"));
    assert(calc_eq::requiresDomainCheck("x**3**(-2)=2"));
    assert(calc_eq::requiresDomainCheck("sinh(x)=1"));
    assert(calc_eq::requiresDomainCheck("cosh(x)=1"));
    assert(calc_eq::requiresDomainCheck("tanh(x)=1"));
    char cmd[192] = {};
    assert(!calc_eq::restore("solve([x=1,y=2],[y,x])",cmd,sizeof(cmd)));
    assert(!calc_eq::restore("solve(x=9,x,",cmd,sizeof(cmd)));
    assert(calc_eq::command("x=1\ny=2",calc_eq::analyze("x=1\ny=2"),0,false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"[x=1,y=2]"));
    assert(calc_eq::resultText("solve(x^2=9,x)","list[-3,3]",false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"x in {-3,3}"));
    assert(calc_eq::resultText("solve(2*x+3=7,x)","list[2]",false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"x = 2"));
    assert(calc_eq::resultText("solve([x+y=5,x-y=1],[x,y])","list[[3,2]]",false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"(x,y): [[3,2]]"));
    assert(calc_eq::resultText("solve(x=x,x)","list[x]",false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"x: [x]"));
    assert(calc_eq::resultText("solve(x=x+1,x)","[]",false,cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"x: []"));
    assert(!calc_eq::resultText("solve(x=1,x)","list[x>1]",false,cmd,sizeof(cmd)));
    assert(!calc_eq::resultText("solve(0/x=x,x)","list[0]",false,cmd,sizeof(cmd)));
    assert(calc_eq::restore("solve(0/x=x,x)",cmd,sizeof(cmd)));
    assert(!strcmp(cmd,"0/x=x"));
    assert(!calc_eq::restore("solve(x=1,x )",cmd,sizeof(cmd)));
    assert(!calc_eq::restore("solve([x=1\ny=2],[x,y])",cmd,sizeof(cmd)));
    assert(!calc_eq::restore("solve([x=1,y=2], [x,y])",cmd,sizeof(cmd)));
    assert(!calc_eq::restore("solve([x=1,y=2],[x,y])_",cmd,sizeof(cmd)));
    uint8_t label = 0;
    assert(calc_eq::resultText("solve(x+y=7,y)","list[7-x]",false,cmd,sizeof(cmd),&label));
    assert(!strcmp(cmd,"y = 7-x") && label && label < 192);
    assert(calc_eq::resultText("solve(x+y=7,y)","list[6.9]",true,cmd,sizeof(cmd),&label));
    assert(!strcmp(cmd,"y ~ 6.9"));
    label = 0;
    assert(!calc_eq::resultText("solve(sinh(x)=1,x)","list[1]",false,cmd,sizeof(cmd),&label));
    assert(label == 255);
}
