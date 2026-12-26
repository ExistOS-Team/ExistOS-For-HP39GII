#include "FileSpot.h"
#include <stdint.h>
#include <cstdio>
#include <cassert>
#include <cstring>
#include <vector>
#include <string>

using filefind::Search;
struct E {const char *name; bool is_dir;};
struct Fixture {
    uint32_t before=0x458abc02u;
    char pool[64]={};
    uint32_t after=0x092182fcu;
    void intact()const {assert(before==0x458abc02u && after==0x092182fcu);}
};
static std::string fold(std::string s) {
    for(auto &c:s)if(c>='A'&&c<='Z')c+=32;
    return s;
}
static unsigned seed=48671;
static unsigned next(){seed=seed*1664525U+1013904223U;return seed;}
static E entries[256];
static std::string names[256];
static std::string lc[256];
static unsigned long n_select=0,n_keys=0,n_shown=0;
static void check(Search &s,unsigned n,unsigned anchor) {
    s.index(entries,n,anchor);
    std::vector<unsigned> ref;
    unsigned rank=0;
    for(unsigned i=0;i<n;++i) {
        if(s.filter()==Search::Folders && !entries[i].is_dir)continue;
        if(s.filter()==Search::Scripts && (entries[i].is_dir || lc[i].size()<3 || lc[i].substr(lc[i].size()-3)!=".py"))continue;
        if(lc[i].find(s.query())==std::string::npos)continue;
        if(i==anchor)rank=unsigned(ref.size());
        ref.push_back(i);
    }
    assert(s.saved()==n && s.rank()==rank && s.count()==ref.size());
    assert(s.id(s.count())==Search::Capacity);
    for(unsigned i=0;i<ref.size();++i) {
        assert(s.id(i)==ref[i]);
        assert(s.nextId(ref[i])==(i+1<ref.size()?ref[i+1]:unsigned(Search::Capacity)));
        ++n_select;
        char surface[34];
        s.label(entries[ref[i]].name,surface);
        const std::string label(surface);
        assert(label.size()<=33 && fold(label).find(s.query())!=std::string::npos);
        for(char c:label)assert(c>=32 && c<=126);
        ++n_shown;
    }
    const unsigned direction[]={KEY_DOWN,KEY_UP,KEY_RIGHT,KEY_LEFT};
    for(unsigned j=0;j<96;++j) {
        const unsigned r=next()%4;
        const int delta[]={1,-1,Search::Rows,-Search::Rows};
        const int i=int(rank)+delta[r];
        rank=ref.empty()||i<0?0:unsigned(i)>=ref.size()?unsigned(ref.size())-1:unsigned(i);
        s.press(direction[r],j%2==0);
        assert(s.rank()==rank && s.first()<=rank && rank<s.first()+Search::Rows);
        ++n_keys;
    }
    assert(s.press(KEY_F5,false)==(ref.size()?Search::Accept:Search::Ignore));
    assert(s.press(KEY_ENTER,true)==Search::Ignore && s.press(KEY_BACKSPACE,true)!=Search::Accept);
    assert(s.press(KEY_F6,false)==Search::Cancel && s.press(KEY_ON,false)==Search::Cancel);
}
int main() {
    Fixture f;
    Search s(f.pool);
    for(unsigned i=0;i<256;++i){
        names[i]=(i%3?"Solution_":"TEST_")+std::to_string(i);
        if(i%5==0)names[i]="\x81\x90\\"+names[i];
        if(i%21==0)names[i]=std::string(190,'a')+names[i];
        if(i%27==0)names[i]+=" Show ";
        names[i]+=i%4==1?".pY":i%7==0?".PY":".txt";
        lc[i]=fold(names[i]);entries[i]={names[i].c_str(),i%9==0};
    }
    assert(!s.active());
    // One more matching name than a full visible page. The page key
    // moves five, keeps the real last result, and never wraps to zero.
    static_assert(Search::Rows==5,"five guest-visible search results");
    const E boundary[]={{"0.py",false},{"0.txt",false},{"1.py",false},
        {"2.py",false},{"3.py",false},{"4.py",false},{"5.py",false}};
    s.open(true);s.index(boundary,7);
    assert(s.count()==6 && s.first()==0 && s.rank()==0 && s.id(0)==0);
    assert(s.press(KEY_RIGHT,false)==Search::Redraw);
    assert(s.rank()==5 && s.first()==1 && s.id(5)==6);
    assert(s.press(KEY_DOWN,false)==Search::Ignore && s.press(KEY_RIGHT,true)==Search::Ignore);
    assert(s.press(KEY_LEFT,false)==Search::Redraw && s.first()==0 && s.rank()==0);
    assert(s.press(KEY_F3,false)==Search::Rebuild);s.index(boundary,7);
    assert(!s.count() && !s.first() && !s.rank() && s.id(0)==Search::Capacity);
    assert(s.press(KEY_LEFT,false)==Search::Ignore && s.press(KEY_F5,false)==Search::Ignore);
    for(unsigned n=0;n<=256;++n) {
        s.open(false);assert(s.active());
        check(s,n,n?n-1:0);
        s.open(true);check(s,n,0);
        s.open(false);s.press(KEY_F3,false);check(s,n,0);
        f.intact();
    }
    s.open(false);
    s.index(entries,256,255);
    assert(s.count()==256 && s.rank()==255 && s.id(255)==255);
    s.index(entries,257,0);
    assert(s.count()==0);
    s.index(static_cast<const E *>(nullptr),256);
    assert(!s.count());
    for(unsigned i=0;i<256;++i) {
        s.open(false);
        for(unsigned k=0;k<26;++k)assert(s.press(KEY_VARS,false)==(k<21?Search::Rebuild:Search::Ignore));
        assert(strlen(s.query())==21);
        check(s,i,0);
        s.press(KEY_F4,false);
        assert(!s.numeric() && !*s.query() && s.filter()==Search::All);
        const unsigned keys[]={KEY_MULTIPLICATION,KEY_COMMA,KEY_LEFTBRACKET,KEY_5,KEY_4,KEY_LOG,KEY_COMMA,KEY_DIVISION,KEY_NEGATIVE,KEY_NUM,KEY_1,KEY_3};
        for(unsigned k:keys)s.press(k,false);
        assert(std::string(s.query())=="solution_13");
        check(s,i,0);
        f.intact();
    }
    static const unsigned kinds[]={KEY_F1,KEY_F2,KEY_F3,KEY_F4,KEY_PLOT,KEY_ALPHA,KEY_0,KEY_DOT,KEY_PLUS,KEY_X2,KEY_7,KEY_2,KEY_SUBTRACTION,KEY_BACKSPACE};
    s.open(false);
    for(unsigned i=0;i<10000;++i) {
        s.press(kinds[(next()>>9)%14],false);
        const unsigned n=(next()>>4)%257;
        const unsigned anchor=(next()>>9)%256;
        check(s,n,anchor);
        f.intact();
    }
    s.close();assert(!s.active()&&!f.pool[0]);
    printf("File Finder: 0..256 names, %lu index/select, %lu visible names, %lu arrow/page actions\n",n_select,n_shown,n_keys);
}
