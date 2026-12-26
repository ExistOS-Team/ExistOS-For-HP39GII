#include "../../System/applications/user/calc/CalcNaturalEdit.h"
#include <cassert>
#include <cstring>
using namespace CalcNaturalEdit;

int main() {
    char b[192]; int c;
    auto load=[&](const char* s) { std::strcpy(b,s); c=std::strlen(s); };
    auto eq=[&](const char* s,int p) { assert(!std::strcmp(s,b)); assert(c==p); };
    const auto from=[&](const char *s,int end,int start) {
        assert(completeAtomStart(s,end,std::strlen(s))==start);
    };
    from("1+sqrt(49)+3",10,2);
    from("1+sqrt(49)+3",9,-1);        // inside radical
    from("sqrt(sqrt(49))",13,5);     // nested atom, not the outer one
    from("1+((1)/(2))",11,2);
    from("1+(1)/(2)",9,2);
    from("1+x^2",5,2);
    from("1+x**2",6,2);
    from("1+(x^2)!",8,2);
    from("1+sum(x,x,1,9)",14,2);
    from("1e-3+42",7,-1);
    from("1+x^234",5,-1);          // interior of exponent token
    from("1+x^2!",5,-1);           // postfix has not ended yet
    from("a\nsqrt(4)",9,2);
    from("sqrt(1\n+2)",10,-1);     // never span equation rows
    from("\"(1)\"",4,-1);
    from("`(1)`",4,-1);
    Insertion m={-1,-1,-1,-1};
    load("1+2"); assert(insert(b,sizeof b,c,Kind::Fraction,-1,&m));
    assert(m.a==2 && m.b==3 && m.front==2 && m.tail==5); eq("1+((2)/())",8);
    assert(move(b,c,-1)==4); assert(move(b,5,1)==8);
    assert(horizontal(b,2,1)==4); assert(horizontal(b,5,1)==8);
    assert(horizontal(b,8,1)==10); assert(horizontal(b,10,-1)==8);
    assert(horizontal(b,8,-1)==5); assert(horizontal(b,4,-1)==2);
    assert(firstRequired(b)==8); assert(unwrap(b,c)); eq("1+2",3);
    load("1+2"); assert(insert(b,sizeof b,c,Kind::Fraction,0)); eq("((1+2)/())",8);
    load(""); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("(()/())",2);
    assert(nextSlot(b,2)==5); assert(unwrap(b,c)); eq("",0);
    load("log10(100)"); const int callEnd=c;
    assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((log10(100))/())",callEnd+5);
    load("atan2(y,x)"); assert(insert(b,sizeof b,c,Kind::Power)); eq("atan2(y,x)^()",12);
    load("ans[0,2]"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((ans[0,2])/())",13);
    load("1e-3"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((1e-3)/())",9);
    load("-2"); assert(insert(b,sizeof b,c,Kind::Square)); eq("-2^2",4);
    load("-2"); assert(insert(b,sizeof b,c,Kind::Square,0)); eq("(-2)^2",6);
    load("2^sin(x)"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((2^sin(x))/())",13);
    load("2^2"); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^2)^2",7);
    load("2^(3)"); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^(3))^2",9);
    load("a^b^c"); assert(insert(b,sizeof b,c,Kind::Power)); eq("(a^b^c)^()",9);
    load("-2^2"); assert(insert(b,sizeof b,c,Kind::Square)); eq("-(2^2)^2",8);
    load("2 * x ^ -2"); assert(insert(b,sizeof b,c,Kind::Square)); eq("2 * (x ^ -2)^2",14);
    load("2^1e-3"); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^1e-3)^2",10);
    load("3!"); assert(insert(b,sizeof b,c,Kind::Square)); eq("3!^2",4);
    load("2^(3)!"); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^(3)!)^2",10);
    load("2^3!!"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((2^3!!)/())",10);
    load("!"); assert(!insert(b,sizeof b,c,Kind::Fraction)); eq("!",1);
    load("x^!"); assert(!insert(b,sizeof b,c,Kind::Square)); eq("x^!",3);
    load("3^2"); assert(insert(b,sizeof b,c,Kind::Factorial)); eq("(3^2)!",6);
    load("x+3!"); assert(insert(b,sizeof b,c,Kind::Factorial)); eq("x+3!!",5);
    load("2^(3)"); c=4; assert(insert(b,sizeof b,c,Kind::Factorial)); eq("2^(3!)",5);
    load("2^(3)"); assert(!insert(b,8,c,Kind::Factorial)); eq("2^(3)",5);
    load("x+1"); assert(insert(b,sizeof b,c,Kind::Factorial,0)); eq("(x+1)!",6);
    load("2^3   "); assert(insert(b,sizeof b,c,Kind::Factorial)); eq("(2^3   )!",9);
    load("2^(3) !"); assert(horizontal(b,1,1,c)<0 && move(b,1,-1)<0);
    load("2^(3) [0]"); assert(horizontal(b,1,1,c)<0 && move(b,3,1)<0);
    load("2^(3)+1"); assert(horizontal(b,1,1,c)==3 && move(b,1,-1)==3);
    load("3!"); c=1; assert(insert(b,sizeof b,c,Kind::Square)); eq("(3^2)!",5);
    load("3!"); c=1; assert(insert(b,sizeof b,c,Kind::Power)); eq("(3^())!",4);
    load("2^3"); c=1; assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^2)^3",5);
    load("x+1!"); c=3; assert(insert(b,sizeof b,c,Kind::Power,0)); eq("((x+1)^())!",8);
    load("a[0]"); c=1; assert(insert(b,sizeof b,c,Kind::Square)); eq("(a^2)[0]",5);
    load("3!=2"); c=1; assert(insert(b,sizeof b,c,Kind::Square)); eq("3^2!=2",3);
    load("2**3"); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2**3)^2",8);
    load("2**-3 "); assert(insert(b,sizeof b,c,Kind::Square)); eq("(2**-3 )^2",10);
    load("2**3"); c=1; assert(insert(b,sizeof b,c,Kind::Square)); eq("(2^2)**3",5);
    load("2**3"); c=2; assert(!insert(b,sizeof b,c,Kind::Root)); eq("2**3",2);
    load("2**"); assert(!insert(b,sizeof b,c,Kind::Power)); eq("2**",3);
    load("2(3+4)"); c=1; assert(!insert(b,sizeof b,c,Kind::Square)); eq("2(3+4)",1);
    load("2(3+4)"); c=1; assert(!insert(b,sizeof b,c,Kind::Root)); eq("2(3+4)",1);
    load("sin(12)"); c=4; assert(!insert(b,sizeof b,c,Kind::Square)); eq("sin(12)",4);
    load("sin(12)"); c=4; assert(insert(b,sizeof b,c,Kind::Square,6)); eq("sin(12^2)",8);
    load("12.25"); c=2; assert(!insert(b,sizeof b,c,Kind::Fraction)); eq("12.25",2);
    load("12.25"); c=3; assert(!insert(b,sizeof b,c,Kind::Square)); eq("12.25",3);
    load(".5E+2"); c=3; assert(!insert(b,sizeof b,c,Kind::Square)); eq(".5E+2",3);
    load(".5E+2"); c=4; assert(!insert(b,sizeof b,c,Kind::Root)); eq(".5E+2",4);
    load("a1e-3"); assert(insert(b,sizeof b,c,Kind::Square)); eq("a1e-3^2",7);
    load("1.e-3"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((1.e-3)/())",10);
    load("1e-3"); c=2; assert(!insert(b,sizeof b,c,Kind::Square,0)); eq("1e-3",2);
    load("3!=2"); c=2; assert(!insert(b,sizeof b,c,Kind::Root)); eq("3!=2",2);
    load("2^(3)**4"); assert(horizontal(b,1,1,c)<0 && move(b,1,-1)<0);
    load("2^(3)(4)"); assert(horizontal(b,1,1,c)<0 && move(b,1,-1)<0);
    load("2**(3)/(4)"); // **(...) now has the same explicit raised slot as ^(...).
    assert(horizontal(b,1,1,c)==4 && horizontal(b,4,-1,c)==1);
    assert(move(b,1,-1)==4 && move(b,5,1)==1);
    assert(horizontal(b,5,1,c)==6 && horizontal(b,6,-1,c)==5);
    load("2^2 x"); assert(!insert(b,sizeof b,c,Kind::Square)); eq("2^2 x",5);
    load("2(3+4)"); assert(!insert(b,sizeof b,c,Kind::Square)); eq("2(3+4)",6);
    load("2^2 x"); c=3; assert(!insert(b,sizeof b,c,Kind::Square)); eq("2^2 x",3);
    load("1..2e-3"); c=5; assert(!insert(b,sizeof b,c,Kind::Square)); eq("1..2e-3",5);
    load("1..2e-3"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("1..((2e-3)/())",12);
    load("1...2"); assert(!insert(b,sizeof b,c,Kind::Fraction)); eq("1...2",5);
    load("2^^3"); assert(!insert(b,sizeof b,c,Kind::Square)); eq("2^^3",4);
    load("2^"); assert(!insert(b,sizeof b,c,Kind::Fraction)); eq("2^",2);
    load("2^  "); assert(!insert(b,sizeof b,c,Kind::Power)); eq("2^  ",4);
    load("2^(3)"); c=4; assert(insert(b,sizeof b,c,Kind::Square)); eq("2^(3^2)",6);
    load("2^sin(x)"); assert(insert(b,sizeof b,c,Kind::Fraction,0)); eq("((2^sin(x))/())",13);
    load("(a)/(b)^2");
    assert(horizontal(b,2,1,c)<0 && horizontal(b,5,-1,c)<0);
    assert(move(b,2,1)<0);
    load("(a)/(b) \t!"); assert(horizontal(b,2,1,c)<0 && move(b,2,1)<0);
    load("(a)/(b) ^2"); assert(horizontal(b,2,1,c)<0 && move(b,2,1)<0);
    load("(a)/(b) +2"); assert(horizontal(b,2,1,c)==5 && move(b,2,1)==6);
    load("((a)/(b))^2");
    assert(horizontal(b,3,1,c)==6 && horizontal(b,6,-1,c)==3);
    assert(horizontal(b,7,1,c)==9 && horizontal(b,9,-1,c)==7);
    assert(horizontal(b,1,-1,c)<0);
    load("((1)/(((2)/(3))))");
    const int path[][2]={{0,2},{3,6},{6,8},{9,12},{13,15},{15,17}};
    for (const auto& e : path) {
        assert(horizontal(b,e[0],1,c)==e[1]);
        assert(horizontal(b,e[1],-1,c)==e[0]);
    }
    assert(move(b,2,1)==6 && move(b,8,1)==12 && move(b,12,-1)==8);
    // Shared roles address actual byte boundaries, without editing source.
    load("int(x,x,,)");
    assert(operatorBoundary(b,c,5,1,true,nullptr)==10);
    assert(operatorBoundary(b,c,5,-1,true,nullptr)==8);
    assert(operatorBoundary(b,c,8,-1,true,nullptr)==4);
    assert(operatorBoundary(b,c,7,1,true,nullptr)==10);
    assert(operatorBoundary(b,c,8,1,true,nullptr)==9);
    assert(operatorBoundary(b,c,10,-1,true,nullptr)==8);
    assert(move(b,5,-1)==9 && move(b,5,1)==8);
    assert(operatorBoundary(b,c,5,1,false,nullptr)<0);
    load("diff(x,x,y)");
    assert(operatorBoundary(b,c,6,1,true,nullptr)<0);
    assert(operatorBoundary(b,c,6,-1,true,nullptr)<0);
    assert(horizontal(b,0,1,c)<0);
    load("sum(x,x,,)");
    assert(move(b,5,1)==8); // lower, not the adjacent x
    assert(operatorBoundary(b,c,5,1,true,nullptr)==10);
    load("limit(x,x,0,)");
    assert(move(b,7,1)==11); // approach point, not the adjacent x
    load("sqrt(123)"); assert(horizontal(b,7,1,c)<0 && horizontal(b,7,-1,c)<0);
    assert(horizontal(b,0,1,c)==5 && horizontal(b,5,-1,c)==0);
    assert(horizontal(b,8,1,c)==9 && horizontal(b,9,-1,c)==8);
    load("foo ()"); assert(firstRequired(b)<0);
    load("foo(  )"); assert(firstRequired(b)<0);
    load("[]"); assert(firstRequired(b)<0);
    load("log10(  )"); assert(firstRequired(b)==6);
    load("sin ()"); assert(firstRequired(b)==5);
    load("((x)/( \t))"); assert(firstRequired(b)==6);
    load("x^(  )+cos( )"); assert(firstRequired(b)==3);
    assert(nextSlot(b,3)==11);
    load("x^( 2 )+tan( )"); assert(firstRequired(b)==12);
    load("foo()"); assert(firstRequired(b)<0);
    assert(insert(b,sizeof b,c,Kind::Power)); eq("foo()^()",7);
    assert(unwrap(b,c)); eq("foo()",5);
    load("sin (x)"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((sin (x))/())",12);
    load("a[0][1]"); assert(insert(b,sizeof b,c,Kind::Fraction)); eq("((a[0][1])/())",12);
    load("\"sqrt() ( ) / ()\""); assert(firstRequired(b)<0);
    c=5; assert(!insert(b,sizeof b,c,Kind::Root));
    load("`sqrt()`"); assert(firstRequired(b)<0);
    load(""); assert(insert(b,sizeof b,c,Kind::Root)); eq("sqrt()",5);
    assert(firstRequired(b)==5); assert(unwrap(b,c)); eq("",0);
    load("a"); assert(!insert(b,5,c,Kind::Fraction,-1,&m)); eq("a",1);
    assert(m.a==2 && m.b==3 && m.front==2 && m.tail==5);
    std::memset(b,'(',95); std::memset(b+95,')',96); b[191]=0;
    assert(firstRequired(b)==95);
    b[95]=']'; assert(firstRequired(b)<0);
    std::memset(b,'x',191); b[191]=0; c=191;
    assert(!insert(b,sizeof b,c,Kind::Root)); assert(c==191 && std::strlen(b)==191);

    // protectedBackspace: true ONLY for invisible 2D template scaffolding.
    auto prot=[&](const char *s,int pos,bool want) {
        assert(protectedBackspace(s,pos,std::strlen(s))==want);
    };
    // Matrices, lists, sets, ordinary calls and literals: editable delimiters/commas.
    prot("[1,2,3]",3,false);
    prot("[1,2,3]",7,false);
    prot("[1,2,3]",1,false);
    prot("[[1,2],[3,4]]",4,false);
    prot("[[1,2],[3,4]]",7,false);
    prot("[[1,2],[3,4]]",6,false);
    prot("[[1,2],[3,4]]",1,false);
    prot("matrix[[1,2],[3,4]]",10,false);
    prot("list[1,2,3]",7,false);
    prot("{1,2}",3,false);
    prot("{}",1,false);
    prot("[]",1,false);
    prot("()",1,false);
    prot("(1+2)",1,false);
    prot("(1+2)",5,false);
    prot("1+]",3,false);
    prot("1+)",3,false);
    prot("1+}",3,false);
    prot("gcd(12,8)",7,false);
    prot("round(2/3,1)",10,false);
    prot("solve(x^2=4,x)",12,false);
    prot("sin(9)",4,false);
    prot("sin()",4,false);
    prot("A[0,1]",4,false);
    prot("1,2",2,false);
    // Literal (non-projected) overloads of normally-projected names.
    prot("abs([1,2])",4,false);
    prot("abs([1,2])",7,false);
    prot("abs([1,2])",10,false);
    prot("binomial(n,p)",11,false);
    prot("diff(x,x,y)",9,false);
    prot("int(\"ff\",16)",9,false);
    prot("root(-8,3)",8,false);
    // Projected 2D calls, fractions and grouped powers: protect hidden syntax only.
    prot("sqrt(49)",5,true);
    prot("sqrt(49)",8,true);
    prot("abs(-2)",4,true);
    prot("abs(-2)",7,true);
    prot("root(64,3)",8,true);
    prot("surd(-27,3)",9,true);
    prot("comb(5,2)",7,true);
    prot("binomial(5,2)",11,true);
    prot("logb(8,2)",7,true);
    prot("int(x,x,0,1)",6,true);
    prot("integrate(x,x,0,1)",12,true);
    prot("sum(x,x,1,3)",6,true);
    prot("product(x,x,1,3)",10,true);
    prot("limit(x,x,0,1)",8,true);
    prot("diff(x^2,x,2)",9,true);
    prot("derive(x^2,x,2)",11,true);
    prot("((1)/(2))",2,true);
    prot("((1)/(2))",4,true);
    prot("((1)/(2))",6,true);
    prot("((1)/(2))",9,true);
    prot("(1)/(2)",1,true);
    prot("(1)/(2)",3,true);
    prot("(1)/(2)",5,true);
    prot("(1)/(2)",7,true);
    prot("2^(3)",3,true);
    prot("2^(3)",5,true);
    prot("2**(3)",4,true);
    prot("2^(3)!",4,false);
    // Mixed nesting: inner visible containers stay editable, outer 2D stays protected.
    prot("[((1)/(2)),((3)/(4))]",11,false);
    prot("[((1)/(2)),((3)/(4))]",6,true);
    prot("int([1,2],x,0,1)",7,false);
    prot("int([1,2],x,0,1)",10,true);
    prot("(([1,2])/([3,4]))",5,false);
    prot("(([1,2])/([3,4]))",9,true);
    // Quotes, depth >= 5 raw fallback, and 2-row equations.
    prot("\"a,b\"",3,false);
    prot("\"(1)\"",2,false);
    prot("[[[[[sqrt(4)]]]]]",10,false);
    prot("x+y=5\n[1,2]",9,false);
    prot("((1)/(2))=x\n((3)/(4))=y",17,true);
    // Deep fallback is drawn as raw ASCII, so each character remains reachable.
    load("[[[[[sqrt(4)]]]]]");
    assert(horizontal(b,5,1,c)<0 && horizontal(b,10,-1,c)<0);
    load("[[[[[root(8,3)]]]]]");
    assert(horizontal(b,5,1,c)<0 && horizontal(b,12,-1,c)<0);
    assert(operatorBoundary(b,c,11,1,true,nullptr)<0);
    load("[[[[sqrt(4)]]]]");
    assert(horizontal(b,4,1,c)==9 && horizontal(b,9,-1,c)==4);
    // abs/sqrt literal overloads no longer skip visible '(' on horizontal arrows.
    load("abs([1,2])"); assert(horizontal(b,0,1,c)<0 && horizontal(b,4,-1,c)<0);
    load("abs(list[1,2])"); assert(horizontal(b,0,1,c)<0 && horizontal(b,4,-1,c)<0);
    load("abs(matrix[[1,2]])"); assert(horizontal(b,0,1,c)<0 && horizontal(b,4,-1,c)<0);
    load("abs(1,2)"); assert(horizontal(b,0,1,c)<0 && horizontal(b,4,-1,c)<0);
    load("sqrt(1,2)"); assert(horizontal(b,0,1,c)<0 && horizontal(b,5,-1,c)<0);
    load("abs(-2)"); assert(horizontal(b,0,1,c)==4 && horizontal(b,4,-1,c)==0);
    load("sqrt(49)"); assert(horizontal(b,0,1,c)==5 && horizontal(b,5,-1,c)==0);
}
