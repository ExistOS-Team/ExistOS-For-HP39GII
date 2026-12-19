#include "InputAssist.h"
#include <cassert>
#include <cstdio>
#include <string>
#include <random>
#include <vector>
using namespace guide;
using std::string;
static Context at(const string &s,unsigned n) {return inspect(s.data(),unsigned(s.size()),n);}
static Context end(const string &s) {return at(s,s.size());}
static void field(const Context &ctx,const char *expected) {
    char text[16]{};assert(ctx.field(text) && !strcmp(text,expected));
}

static void badges() {
    char s[16];unsigned n=0;
    for(unsigned id=0;id<=255;++id) {
        for(unsigned c=0;c<=19;++c) {
            if (caption(id,s,c)) {
                assert(*s && strlen(s)<=c && strlen(s)<sizeof(s));++n;
            }
        }
    }
    assert(n>=700);
    assert(prompt(end("si")) && prompt(end("solve(x,")));
    assert(caption(prompt(end("solve(x,")),s,12) && !strcmp(s,"solve: var"));
    auto token=[](const string &t,unsigned at){return Token::get(t.data(),t.size(),at);};
    for (auto pre:{"","2+","-","sum([","f(1,","{","[","x:= ","x/","q+ "}) {
        string prefix=string(pre)+"sol";
        auto c=token(prefix,prefix.size());
        assert(c.ok && c.scan.options==1 && c.n==3 && c.start==strlen(pre));
        assert(c.matches(prefix.data(),"solution") && !c.matches(prefix.data(),"solve!"));
        const string original=prefix+" (q)";
        c=token(original,prefix.size());
        assert(c.ok && c.scan.forward==2 && !c.matches(original.data(),"solution"));
    }
    for(auto pre:{"2sol","2 sol","x sol","f(3)sol","$sol","'sol","a.sol","\\sol","\"ab sol","//sol","# sol"})
        assert(!token(pre,strlen(pre)).ok);
    for(auto suffix:{"a","_2","1","[3]",":=1",".x","\\"," \"abc\""})
        assert(!token(string("sol")+suffix,3).ok);
    assert(token("M",1).matches("M","M2"));
    assert(token("a_b",3).matches("a_b","a_b5"));
    assert(!token("a_b",3).matches("a_b","a_b"));
    assert(token("sum(,x,0,2)",4).scan.options==count);
    auto picker=[](const string &t,unsigned at){return Token::get(t.data(),t.size(),at,true);};
    auto upper=picker("SIN  (1)",3);
    assert(upper.ok && upper.scan.options==1 && upper.scan.forward==3);
    assert(!token("SIN  (1)",3).ok);
    const string longName="rectangular_coordinates";
    const string withArgs=longName+"([2,3])";
    auto longer=picker(withArgs,longName.size());
    assert(longer.ok && longer.n==longName.size() && longer.scan.forward==1);
    assert(!picker(withArgs,longName.size()-1).ok); // inside a name
    for (auto suffix:{":=2","[2]",".x","xyz"}) assert(!picker(string("nint")+suffix,4).ok);
    for (auto prefix:{"2nint","a.nint","//nint","\"nint","πnint"}) assert(!picker(prefix,strlen(prefix)).ok);
    assert(!picker(string(255,'x'),255).ok && !picker("nint",999).ok);
    printf("Guide: %u bounded labels; tokens, scope and existing openers OK\n",n);
}

int main() {
    badges();
    unsigned pairs=0,proposals=0;
    for(unsigned i=0;i<count;++i) {
        if (i) assert(strcmp(catalog[i-1].name,catalog[i].name)<0);
        string name=catalog[i].name;
        string demo=catalog[i].example;
        assert(demo.size()<=32 && demo.find(name+"(")==0 && demo.back()==')');
        assert(!::end(demo).obscured && ::end(demo).mate==int(name.size()));
        for (unsigned p=1;p<=name.size();++p) {
            for (auto after:{"","(x)","  (x)"," + 5",","}) {
                const string start="2+"+name.substr(0,p);
                const string draft=start+after;
                const auto c=at(draft,start.size());
                std::vector<unsigned> oracle;
                for(unsigned j=0;j<count;++j)
                    if (string(catalog[j].name).find(name.substr(0,p))==0) oracle.push_back(j);
                assert(c.options==oracle.size() && !c.obscured);
                for(unsigned k=0;k<oracle.size();++k) {
                    assert(c.first+k==oracle[k]);
                    Edit e{};assert(c.suggest(k,e));const string suffix=e.tail;
                    const bool existing=string(after).find('(')!=string::npos;
                    const auto actual=start+suffix+after;
                    const string prefix=string("2+")+catalog[oracle[k]].name;
                    const string expected=prefix+(existing?"":"()")+after;
                    const unsigned cursor=unsigned(start.size()+suffix.size()+e.forward-e.back);
                    assert(actual==expected && cursor && actual[cursor-1]=='(' && actual[cursor]==(existing?'x':')'));
                    ++proposals;
                }
                Edit none{};assert(!c.suggest(c.options,none));++pairs;
            }
        }
    }
    field(end("solve([x^2+y^2=1,x-y=0],"),"var");
    field(end("int(g(x,2),x,0,"),"hi?");
    field(end("limit(sin(x)/x,x,"),"at");
    field(end("solve(unknown(x,2,3), [x,"),"var");
    field(end("int(diff(x^3,"),"var");
    field(end("fsolve(x^2-4,"),"var");
    field(end("fsolve(x^2-4,x,"),"guess");
    field(end("diff(x^4,x,"),"n?");
    field(end("limit(sin(x)/x,x,0,"),"dir?");

    field(end("subst(z,\"x,\\\"y\","),"new");
    assert(end("x//si").obscured && end("\"si").obscured && end("# sin(").obscured);
    assert(end("x=2\nsi").options>=1);
    assert(end("x) + si").obscured && end("[x) + si").obscured);
    assert(end(string(25,'(')+"si").obscured);
    assert(!end(string(24,'(')+"si").obscured);
    for (auto text:{"3si","alpha_si","πsi","x.si","Sis","a#si","1e","2E","_si","ABCsi"})
        assert(!end(text).options);
    for (auto tail:{"x","[i]"," := 4","17","π",".1"," _z","="}) {
        string draft=string("si")+tail;
        if (*tail!='=') assert(!at(draft,2).options);
    }
    for (unsigned p=0;p<=11;++p) {
        const string quoted="\"(sin(x))\"";
        if (p<=quoted.size()) assert(at(quoted,p).mark<0);
    }
    const string e="solve([a,(b+c)],x)";
    for(unsigned i=0;i<e.size();++i) {
        const auto c=at(e,i);
        if (open(e[i]) || close(e[i])) {
            assert(c.mark==int(i) && c.mate>=0);
            const auto back=at(e,c.mate);assert(back.mate==int(i));
        }
    }
    assert(end("(x").mark==-1 && at("(x",0).mark==0 && at("(x",0).mate==-1);
    std::mt19937 rng(9230681);
    for (unsigned i=0;i<25000;++i) {
        string text,tail;unsigned id=none,num=0;
        const unsigned levels=1+rng()%12;
        std::vector<unsigned> openings;
        for(unsigned j=0;j<levels;++j) {
            const unsigned mode=j?rng()%4:0;
            if (!mode) {
                id=rng()%count;text+=catalog[id].name;
                openings.push_back(text.size());text+='(';tail=')'+tail;
                num=rng()%5;for(unsigned k=0;k<num;++k) text+="g([1,2],\"(,)\",z),";
            } else {
                if (mode==1) text+="f";
                openings.push_back(text.size());
                text+=" ([{"[mode==1?1:mode];tail=" )]}"[mode]+tail;
                for(unsigned k=0;k<mode;++k)text+="\"f(,)\",";
            }
        }
        text+="ei";
        const auto c=at(text+tail,text.size());
        assert(!c.obscured && c.options==2 && c.call==id && c.arg==num);
        for (bool fold:{false,true}) {
            const auto all=inspect((text+tail).c_str(),text.size()+tail.size(),text.size(),fold);
            const auto shortPath=inspect((text+tail).c_str(),text.size()+tail.size(),text.size(),fold,false);
            assert(all.obscured==shortPath.obscured && all.forward==shortPath.forward &&
                   all.first==shortPath.first && all.options==shortPath.options &&
                   all.call==shortPath.call && all.arg==shortPath.arg);
        }
        const auto all=text+tail;
        for(unsigned k=0;k<openings.size();++k) {
            const auto p=at(all,openings[k]);assert(p.mark==int(openings[k]) && p.mate==int(all.size()-k-1));
        }
    }
    printf("Hints: %u commands, %u prefixes, %u possible insertions, 25000 nested edit contexts; context %zu bytes\n",
           count,pairs,proposals,sizeof(Context));
}

