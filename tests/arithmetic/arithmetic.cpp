// Semantic checks for the bounded Calc-only EXACT proof. No Giac linkage.
#define CALC_ARITHMETIC_PURE_TEST
#include "../../System/applications/user/calc/CalcArithmetic.h"
#include <cassert>
#include <cstdio>
#include <string>

using CalcArithmetic::Parser;
using CalcArithmetic::Ratio;

static int cases = 0;
static void accept(const std::string &text, int numerator, int denominator = 1) {
    assert(text.size() <= 191 && denominator > 0);
    Parser parser;
    Ratio out = {0,0};
    assert(parser.exact(text.c_str(), out));
    assert(out.n == numerator && out.d == denominator);
    ++cases;
}

static void decline(const std::string &text) {
    Parser parser;
    Ratio out = {17,23};
    assert(!parser.exact(text.c_str(), out));
    assert(out.n == 17 && out.d == 23);
    ++cases;
}

int main() {
    static_assert(sizeof(Parser) <= 164, "unexpected target frame growth");
    accept("0", 0);
    accept("-0", 0);
    accept("-(-1)", 1);
    accept("0/7", 0);
    accept("2+3*4", 14);
    accept("2^3",8);
    accept("-2^2",-4);
    accept("(-2)^2",4);
    accept("3^0",1);
    accept("5*2^3+1",41);
    accept("(3+1)^3",64);
    accept("2^30",1073741824);
    accept("2^3/4",2);
    accept("(2+3)*4", 20);
    accept("1/2/3/4", 1, 24);
    accept("1/(2+3/(4+5))", 3, 7);
    accept("(-6/11)*(-11/4)", 3, 2);
    accept("(-2)-(-3)", 1);
    accept("(1/2-1/3)/(9-7)", 1, 12);
    accept("(1/2-1/3)*12", 2);
    accept("2147483647", 2147483647);
    accept("-2147483647", -2147483647);
    accept("2147483647/2147483647", 1);
    accept("46340*46340", 2147395600);
    accept(std::string(16,'(')+"1"+std::string(16,')'), 1);
    decline(std::string(17,'(')+"1"+std::string(17,')'));
    std::string line("1");
    for (int i=1; i<96; ++i) line += "+1";
    accept(line, 96);
    for (const char *text : {"", "0.", "01", "0x10", "02+3", "1.5", "1E2", "2^31", "0^0", "2^3^2", "2^-1", "2^01", "(2/3)^3", "2^", "2i",
                             "+2", "1+-2", "2/-3", "1/(-3)", "(1/2-1/3)/(7-9)", "3/(4-4)",
                             "2(3)", "(3)4", "1 2", "1+ 2", "2//1", "0/0", "0/(-7)", "()",
                             "1+", "(-)", "(--1)", "((2)", "(1))", "(1-3)/0", "1+ans", "q:=1",
                             "2147483648", "-2147483648", "2147483647+1", "46341*46341",
                             "1/2147483647+1/2147483647", "(2147483647*2)/2",
                             "123456789123456789", "1/2147483647/2"}) {
        decline(text);
    }
    // Independent denominator and sign checks from a simple common denominator.
    for (int a=-16; a<=16; ++a) for (int b=1; b<=15; ++b) for (int c=1; c<=17; ++c) {
        std::string expr="("+std::to_string(a)+"/"+std::to_string(b)+")-1/"+std::to_string(c);
        int n=a*c-b, d=b*c;
        for (int factor=2; factor<=d; ++factor) {
            while (n%factor==0 && d%factor==0) { n/=factor; d/=factor; }
        }
        accept(expr, n, d);
    }
    using CalcArithmetic::IntegerArray;
    for (const char *text : {"", "[]", "[[]]", "[[1],[2,3]]", "[[1],2]", "[[],[2]]",
                             "[[1]]]", "[,1]", "[1,,2]", "[1,]", "[[[1]]]", "[1.0]", "[-]",
                             "[-2147483648]", "[2147483648]", "[+1]", "[02]", "[1, 2]",
                             "[1,2][0]", "list[[1,2]]", "[1/2,1/3]", "[1,ans]", "[2*3]"}) {
        IntegerArray v;
        assert(!v.read(text));
        ++cases;
    }
    for (unsigned m=1; m<=9; ++m) for (unsigned n=1; n<=9; ++n) {
        std::string s="[";
        for (unsigned i=0; i<m; ++i) {
            if (i) s+=",";
            s+="[";
            for (unsigned j=0; j<n; ++j) {
                if (j) s+=",";
                s+=std::to_string((i+j)%10);
            }
            s+="]";
        }
        s+="]";
        assert(s.size()<=191);
        IntegerArray v;
        assert(v.read(s.c_str()) && v.matrix && v.cols==n && v.count==m*n);
        for (unsigned i=0; i<m*n; ++i) assert(v.cell[i]==int((i/n+i%n)%10));
        ++cases;
    }
    IntegerArray edge,last;
    assert(edge.read("[-0,-2147483647,2147483647]") && !edge.matrix && edge.count==3);
    assert(edge.cell[0]==0 && edge.cell[1]==-2147483647 && edge.cell[2]==2147483647);
    std::string list="[1";
    for (int i=1; i<95; ++i) list+=",1";
    assert(last.read((list+"]").c_str()) && last.count==95);
    IntegerArray extra;
    assert(!extra.read((list+",1]").c_str()));
    cases+=3;
    std::printf("%d bounded EXACT arithmetic checks\n", cases);
}
