#include "PythonScratch.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <random>
#include <string>

using namespace pyapp;
using std::string;

static void matching() {
    auto find=[](const string &s,int pos) {return lens::locate(s.c_str(),int(s.size()),pos);};
    for(auto raw:{"print('(')", "f(\"x]\\\"}\")", "f('''\n(()\n''')", "g(r'''#]''')",
                  "(x # ) ignored\n)", "(\"a\\\nb\")", "(f'({x})')", "(b'123')",
                  "(\"\"\"\\\"\"\\\" ( ] \n\"\"\")"}) {
        const string v=raw;
        const auto first=v.find('(');
        assert(find(v,int(first)).mate==int(v.size())-1);
        assert(find(v,int(v.size())).mate==int(first));
        for (int k=int(first)+1;k<int(v.size())-1;++k)
            if (lens::symbol(v[k])) assert(!find(v,k).live());
    }
    for (auto raw:{"(]", "([)]", "(", "(\n", "(')", "(\"a\n\")", "(\"\"\"ok\")","}(", ")()"}) {
        const string v=raw;
        assert(!find(v,int(v.find('('))).live());
    }
    assert(!find(string(41,'(')+string(41,')'),0).live());
    assert(find(string(40,'[')+string(40,']'),0).mate==79);
    assert(!find("x",0).live() && !find("()",3).live());
    for (int i=0;i<10;++i) for (int j=0;j<lens::Columns;++j) for(int glyph=1;glyph<=6;++glyph) {
        const uint16_t w=lens::cell(i,j,glyph);
        assert(w && lens::row(w)==i && lens::column(w)==j && lens::symbol(lens::glyph(w))==glyph);
    }
    assert(!lens::cell(3,34,1) && !lens::cell(10,32,1) && !lens::cell(-1,0,1) && !lens::cell(9,-1,1));
    std::mt19937 rng(293481);
    int count=0;
    for (unsigned trial=0;trial<3000;++trial) {
        string text,closers;
        int where[18];
        const int depth=1+rng()%18;
        for (int j=0;j<depth;++j) {
            const int k=int(rng()%3);
            where[j]=text.size();
            text+="([{"[k]; closers=")]}"[k]+closers;
            switch(rng()%4) {
                case 0:text+="u,'(b)',";break;
                case 1:text+="\"\"\"a\n[ ]\"\"\",";break;
                case 2:text+="1, # [( ]\n";break;
                default:text+="x{},";break;
            }
        }
        text+=closers;Scratch a{};
        assert(a.load(text.c_str(),int(text.size())));
        for (int j=0;j<depth;++j) {
            a.pos=where[j];
            const int end=int(text.size())-1-j;
            assert(find(text,a.pos).mate==end && find(text,end).mate==a.pos);
            a.edit(KEY_PLOT,false,0);assert(a.pos==end && a.numbered && !a.warn);
            a.edit(KEY_PLOT,false,0);assert(a.pos==where[j] && !a.dirty && text==a.text);
            count+=2;
        }
    }
    printf("Python Lens: %d pair jumps and 2040 reversible cell marks\n",count);
}

static void navigator() {
    const string s(1024,'\n');
    Scratch a{};assert(a.load(s.c_str(),1024));
    assert(a.lineCount()==1025 && a.width()==39);
    a.edit(KEY_NUM,false,0);assert(a.width()==34);
    for (int i=1;i<=1025;++i) {
        a.edit(KEY_NUM,true,0);
        assert(a.palette==4 && a.target()==a.line()+1);
        for(char c:std::to_string(i))a.edit(KEY_0,false,c);
        assert(a.target()==i);
        a.edit(KEY_ENTER,false,0);
        assert(!a.palette && a.line()==i-1 && a.pos==i-1 && !a.dirty);
        assert(a.scroll(a.line())==0);
    }
    a.edit(KEY_NUM,true,0);a.edit(KEY_F1,false,0);
    assert(a.target()==1);a.edit(KEY_RIGHT,false,0);assert(a.target()==11);
    a.edit(KEY_DOWN,false,0);assert(a.target()==12);
    a.edit(KEY_F2,false,0);assert(a.target()==1025);
    for(int i=0;i<5;++i)a.edit(KEY_9,false,'9');
    assert(a.target()==9999 && a.warn);
    a.edit(KEY_ENTER,false,0);assert(a.warn && a.palette==4 && a.pos==1024);
    a.edit(KEY_BACKSPACE,false,0);assert(a.target()==999 && !a.warn);
    a.edit(KEY_ON,false,0);assert(!a.palette && !a.dirty && a.pos==1024 && s==a.text);
    for(int i=0;i<lens::Examples;++i) {
        Scratch b{};b.edit(KEY_F4,true,0);assert(b.palette==5);
        for(int j=0;j<i;++j)b.edit(KEY_DOWN,false,0);
        b.edit(KEY_ENTER,false,0);
        const auto &demo=lens::sample(i);
        const string v=demo.code;
        assert(v==b.text && !b.palette && b.numbered && !b.pos && b.dirty);
        assert(strlen(demo.aim)<=40 && v.size()<=1024);
        b.edit(KEY_F4,true,0);b.edit(KEY_F5,false,0);
        assert(b.warn && v==b.text && !b.pos);
        b.edit(KEY_ON,false,0);assert(!b.palette && v==b.text);
    }
    Scratch f{};string longrow(1024,'x');
    assert(f.load(longrow.c_str(),1024));
    for(int i=0;i<=1024;++i) {
        f.pos=i;
        for (int k=0;k<2;++k) {
            f.edit(KEY_NUM,false,0);
            assert(f.scroll(0)==i && f.left<=i && f.left+f.width()>=i && f.left+f.width()<=1024);
        }
    }
    assert(!f.dirty && longrow==f.text);
    printf("Python Lens: every 1..1025 row, all 5 templates, 2050 viewport changes, %zu B draft\n",sizeof(a));
}

int main() {matching();navigator();}
