#include "../../System/applications/user/calc/CalcHistory.h"
#include <cassert>
#include <deque>
#include <random>
#include <string>

static_assert(sizeof(CalcHistoryText) == 256, "history RAM budget");

static void findInputCases() {
    struct Row { char expr[192]; };
    CalcHistory<Row,20> history;
    char pi[192];
    auto query=[&](unsigned count,int focus,const std::string &s) {
        int reference=-1;
        int i=focus<0 ? int(count) : focus;
        if (!s.empty()) for (unsigned hops=0;hops<count;hops++) {
            i=i==0 ? int(count)-1 : i-1;
            if (std::string(history[i].expr).find(s)!=std::string::npos) {reference=i;break;}
        }
        assert(history.findInput(count,focus,s.data(),s.size(),pi,sizeof(pi))==reference);
    };
    std::mt19937 gen(0x391269);
    const std::string alpha="xxyz0123()+^.-\\/ \x80\xC2\xB1";
    auto word=[&](unsigned n) {
        std::string s;
        while (n--) s+=alpha[gen()%alpha.size()];
        return s;
    };
    for (unsigned i=0;i<20;++i) {
        memset(history[i].expr,'a',191);
        history[i].expr[191]=0;
    }
    const std::string all(191,'a');
    history[7].expr[190]='b';
    for (int i=-1;i<20;++i) {
        query(20,i,all);query(20,i,all.substr(0,190)+"b");
        query(20,i,all.substr(0,190)+"c");
        query(20,i,"");query(20,i,"A");
    }
    for (unsigned t=0;t<3000;++t) {
        const unsigned count=1+gen()%20;
        for (unsigned i=0;i<count;++i) {
            const auto s=word(gen()%192);
            memcpy(history[i].expr,s.c_str(),s.size()+1);
        }
        history.erase(gen()%count,count);
        const int focus=int(gen()%(count+1))-1;
        query(count-1,focus>=int(count-1) ? -1 : focus,word(1+gen()%91));
        for (unsigned u=0;u<3;++u) {
            const std::string s=history[gen()%count].expr;
            query(count,focus,s.substr(gen()%(s.size()+1),1+gen()%191));
        }
    }
    assert(history.findInput(21,-1,"a",1,pi,sizeof(pi))==-1);
    assert(history.findInput(20,20,"a",1,pi,sizeof(pi))==-1);
    assert(history.findInput(20,-2,"a",1,pi,sizeof(pi))==-1);
    assert(history.findInput(20,-1,"ab",2,pi,1)==-1);
    assert(history.findInput(20,-1,all.c_str(),192,pi,sizeof(pi))==-1);
    assert(history.findInput(20,-1,nullptr,1,pi,sizeof(pi))==-1);
    assert(history.findInput(20,-1,"a",1,nullptr,1)==-1);
}

static void packedCases() {
    struct Entry : CalcPackedText { unsigned id; };
    constexpr unsigned count=64, bytes=20*(CALC_EXPR_MAX+CALC_OUT_MAX);
    CalcPackedHistory<Entry,count,bytes> history;
    struct Record {std::string a,b,c; unsigned id;};
    std::deque<Record> model;
    unsigned used=0, n=0, wrapped=0;
    auto size=[](const Record &e){return unsigned(e.a.size()+e.b.size()+2+(e.c.empty()?0:e.c.size()+1));};
    auto erase=[&](unsigned at) {
        history.erase(at,model.size());used-=size(model[at]);model.erase(model.begin()+at);
    };
    auto append=[&](std::string a,std::string b,std::string c) {
        const auto f=history.fields(a.c_str(),b.c_str(),c.c_str());
        Record row{a,b,f.alt?c:"",++n};
        assert(size(row)==f.size());
        while(model.size()==count || used+size(row)>bytes) erase(0);
        assert(history.prepare(model.size(),f));
        assert(history.fits(model.size(),f));
        auto &e=history.append(model.size(),a.c_str(),b.c_str(),c.c_str(),f);
        e.id=n;
        if (e.start+e.bytes>bytes)++wrapped;
        used+=size(row);model.push_back(row);
    };
    auto verify=[&]() {
        assert(history.occupied()==used);
        for(unsigned i=0;i<model.size();++i) {
            const auto &e=history[i]; const auto &m=model[i];
            assert(e.expr==m.a && e.result==m.b && e.alternate()==m.c && e.id==m.id);
        }
    };
    for(unsigned i=0;i<280;++i) {
        append(std::string(191,'0'+i%10),std::string(255,'0'+(i+1)%10),"");
        assert(model.size()==(i<20 ? i+1 : 20));
        verify();
    }
    std::mt19937 gen(612934);
    for(unsigned i=0;i<32000;++i) {
        if(i%307==0){model.clear();history.clear();used=0;}
        else if(!model.empty() && gen()%4==0) erase(gen()%model.size());
        else {
            unsigned a=1+gen()%191,b=1+gen()%255,c=gen()%67;
            if(i%12<6){a=2+gen()%53;b=1+gen()%29;}
            append(std::string(a,char(33+gen()%91)),std::string(b,char(33+gen()%91)),
                   std::string(c,char(35+gen()%89)));
        }
        verify();
    }
    assert(wrapped>20);
}

int main() {
    packedCases();
    findInputCases();
    CalcHistoryText value;
    auto v=CalcHistoryText::View::Original;
    std::string max(255, '9'), shortText(63, 'x');
    assert(value.setResult(max.c_str(), "1"));
    assert(!strcmp(value.result, max.c_str()) && !*value.alternate() && !value.toggle(v));
    assert(!value.setResult((max + "1").c_str(), ""));
    assert(value.setResult(shortText.c_str(), "1/3"));
    assert(value.toggle(v) && !strcmp(value.shown(v), "1/3"));
    assert(!strcmp(value.result, shortText.c_str()) && !strcmp(value.alternate(), "1/3"));
    assert(value.toggle(v) && !strcmp(value.shown(v), shortText.c_str()));
    auto old=CalcHistoryText::View::Archived;
    assert(!value.toggle(old) && !strcmp(value.shown(old), shortText.c_str()));
    assert(value.setResult((shortText + "x").c_str(), "1/3") && !value.toggle(v));
    assert(value.setResult("x", nullptr) && !value.toggle(v));

    std::string left(60,'A'), right(194,'B');
    assert(value.setResult(left.c_str(), right.c_str(), true));
    assert(!strcmp(value.alternate(), right.c_str()) && value.toggle(v) && value.toggle(v));
    assert(value.setResult(left.c_str(), (right+"!").c_str(), true));
    assert(!*value.alternate() && !value.toggle(v));
    assert(value.setResult(max.c_str(), "x", true) && !*value.alternate());
    assert(value.setResult("1/3","0.333") && !strcmp(value.alternate(),"0.333"));
    assert(value.setResult("x","",true) && !*value.alternate());

    CalcHistory<int, 20> entries;
    std::deque<int> model;
    std::mt19937 rng(39);
    for (int i = 0; i < 20000; ++i) {
        if (!model.empty() && rng()%4 == 0) {
            size_t pos = rng()%model.size();
            entries.erase(pos, model.size());
            model.erase(model.begin()+pos);
        } else {
            if (model.size() == 20) {
                entries.erase(0, 20);
                model.pop_front();
            }
            entries[model.size()] = i;
            model.push_back(i);
        }
        for (unsigned j=0; j<model.size(); ++j) assert(entries[j] == model[j]);
    }

    char buf[CALC_EXPR_MAX] = "56";
    int len = 2, cursor = 1;
    assert(!insertCalcText(buf, sizeof(buf), len, cursor, max.c_str(), 0));
    assert(!strcmp(buf, "56") && len == 2 && cursor == 1);
    assert(insertCalcText(buf, sizeof(buf), len, cursor, "sqrt()", 1));
    assert(!strcmp(buf, "5sqrt()6") && len == 8 && cursor == 6);
    std::string fill(183, '3');
    assert(insertCalcText(buf, sizeof(buf), len, cursor, fill.c_str(), 0));
    assert(len == 191 && !insertCalcText(buf, sizeof(buf), len, cursor, "2", 0));
    assert(std::string(buf) == "5sqrt("+fill+")6");
}
