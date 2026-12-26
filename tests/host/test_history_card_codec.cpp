#include "CalcHistoryCodec.h"
#include <cassert>
#include <cstring>
#include <initializer_list>
using namespace history_card;
int main(){
 char s[100];Fields f{};
 auto parse=[&](const char *v){strcpy(s,v);return decode(s,f);};
 assert(parse("\r\n")==Record::Blank);assert(parse("no separator")==Record::Invalid);
 assert(parse("A\t2")==Record::Valid&&!strcmp(f.expr,"A")&&!f.approximate);
 assert(parse("A\t2\t2.0\t2\r\n")==Record::Valid&&f.approximate&&!strcmp(f.alternate,"2"));
 assert(parse("!\tx\tError")==Record::Valid&&f.error);
 assert(parse("E\tx\t1\t1\t2")==Record::Invalid);
 assert(parse("\tx")==Record::Invalid);assert(parse("E\t1\t")==Record::Invalid);
 for(auto s:{"x*y","sin(x)+cos(y)","x*y/(x+y)"})assert(graphView(s)==Graph::Surface);
 for(auto s:{"x","sqrt(x)+2","sin(x)/cos(x)"})assert(graphView(s)==Graph::Curve);
 for(auto s:{"foo(x)","x:=y","x+y;purge(x)","[x,y]","y","xy+6","x1+y"})assert(graphView(s)==Graph::None);
}
