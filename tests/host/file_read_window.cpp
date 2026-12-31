#include "FileReadWindow.h"
#include <algorithm>
#include <cassert>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace fr=fileread;
struct Memory {
    std::string text;
    uint32_t size()const{return uint32_t(text.size());}
    uint32_t bad=UINT32_MAX;
    unsigned calls=0,maxCount=0;
    uint64_t bytes=0;
    static bool read(void *ctx,uint32_t pos,char *out,unsigned count){
        auto &m=*static_cast<Memory *>(ctx);
        assert(pos<=m.size()&&count<=m.size()-pos&&count<=fr::Capacity);
        ++m.calls;m.bytes+=count;m.maxCount=std::max(m.maxCount,count);
        if(pos<=m.bad&&m.bad-pos<count)return false;
        std::memcpy(out,m.text.data()+pos,count);return true;
    }
    fr::Source source(){return {this,read};}
};

static std::vector<uint32_t> ordinaryRows(const std::string &s){
    const auto first=s.data(), end=first+s.size();
    std::vector<uint32_t> result;
    for(auto p=first;p<end;){
        result.push_back(uint32_t(p-first));p=fr::line(p,end);
    }
    result.push_back(uint32_t(s.size()));
    return result;
}

static void resolve(Memory &m,bool sameRows){
    auto io=m.source();
    fr::Reader reader(m.size());
    std::vector<uint32_t> edges{0};
    uint32_t pos=0;
    while(pos<m.size()){
        const unsigned count=m.calls;
        assert(reader.move(pos,1,io)&&pos>edges.back());
        assert(m.calls-count<=2);
        // Neither the source codepoint nor the CRLF atom may be split.
        if(pos<m.size()){
            const unsigned b=uint8_t(m.text[pos]), left=uint8_t(m.text[pos-1]);
            if((b&0xc0)==0x80) {
                for(unsigned back=1;back<=3&&back<=pos;++back){
                    const char *q=m.text.data()+pos-back;
                    if((uint8_t(*q)&0xc0)==0x80)continue;
                    UIFontNext(q,m.text.data()+m.size());
                    assert(q<=m.text.data()+pos);
                    break;
                }
            }
            assert(!(b=='\n'&&left=='\r'));
        }
        edges.push_back(pos);
    }
    if(sameRows)assert(edges==ordinaryRows(m.text));
    // Start with only the tail and no checkpoints from a forward pass.
    fr::Reader reverse(m.size());
    auto it=edges.rbegin();
    pos=*it++;
    for(;it!=edges.rend();++it){
        const auto before=m.calls;
        assert(reverse.move(pos,-1,io)&&pos==*it);
        assert(m.calls-before<=2);
    }
    assert(pos==0&&reverse.move(pos,-1,io)&&pos==0);
    std::mt19937 rnd(39);
    for(unsigned trial=0;trial<5000;++trial){
        const uint32_t target=rnd()%m.size();
        pos=target;
        assert(reader.align(pos,io));
        auto edge=std::prev(std::upper_bound(edges.begin(),edges.end(),target));
        assert(pos==*edge);
        fr::Page page;
        const unsigned before=m.calls;
        assert(reader.page(pos,page,io));
        assert(m.calls-before<=3);
        assert(page.count&&page.row[0]==pos&&page.row[page.count]<=m.size());
        char screen[fr::TextBytes];
        for(unsigned row=0;row<page.count;++row){
            assert(page.row[row]==edge[row]);
            assert(reader.render(page.row[row],screen));
            const std::string source=m.text.substr(edge[row],edge[row+1]-edge[row]);
            char expected[fr::TextBytes];
            fr::line(source.data(),source.data()+source.size(),expected);
            assert(!std::strcmp(expected,screen));
        }
        assert(page.row[page.count]==edge[page.count]);
    }
}

static void nearFourGiB(){
    struct Sparse {
        unsigned calls=0;
        static bool read(void *p,uint32_t at,char *out,unsigned n){
            ++static_cast<Sparse*>(p)->calls;
            assert(at>UINT32_MAX-3*fr::Capacity&&n&&n<=fr::Capacity&&n<=UINT32_MAX-at);
            std::memset(out,'x',n);
            const char tail[]="tail END";
            for(unsigned i=0;i<n;++i)if(at+i>=UINT32_MAX-(sizeof(tail)-1))
                out[i]=tail[at+i-(UINT32_MAX-(sizeof(tail)-1))];
            return true;
        }
    } sparse;
    fr::Reader reader(UINT32_MAX);
    fr::Source io{&sparse,Sparse::read};
    uint32_t at=UINT32_MAX;
    assert(reader.move(at,-12,io)&&sparse.calls<=2);
    fr::Page page;
    assert(reader.page(at,page,io)&&page.count==12&&page.row[12]==UINT32_MAX);
    assert(sparse.calls<=2);
    char row[fr::TextBytes];
    assert(reader.render(page.row[11],row));
    assert(std::strstr(row,"END"));
}

int main(){
    Memory latin{std::string(195543,'Q')};
    resolve(latin,true);
    Memory wide;
    for(unsigned j=0;j<22000;++j)wide.text+="实";
    resolve(wide,true); // 1920 is divisible by a 60-byte full Han row
    Memory mixed;
    for(unsigned i=0;i<6000;++i){
        mixed.text+=(i%11==0?"":i%6==0?"`\xff\t null\x7f 命令测量":i%3==0?"readings: 42 天津":"reading 12");
        const char *breaks[]={"\r\n","\r","\n"};
        mixed.text+=breaks[i%3];
    }
    resolve(mixed,true);
    Memory longLine{std::string(fr::WindowBytes-1,'Q')};
    for(unsigned i=0;i<30000;++i)longLine.text+=i%4==0?"🙂":i%3==0?"度":i%2==0?"ä":"p";
    // Every seam is stable even when i) no newline exists, ii) its nominal
    // position is inside a supplementary-plane UTF-8 atom.
    resolve(longLine,false);
    nearFourGiB();

    // Failed refill cannot expose poisoned cache bytes, and a fresh retry works.
    Memory failure{std::string(30000,'y')};
    fr::Reader reader(failure.size());
    auto io=failure.source();
    uint32_t pos=0;
    fr::Page page;
    assert(reader.page(0,page,io)&&failure.calls==1);
    failure.bad=2100;
    pos=fr::WindowBytes+400;
    assert(!reader.align(pos,io)&&failure.calls==2);
    failure.bad=UINT32_MAX;
    assert(reader.align(pos,io)&&failure.calls==3);
    char row[fr::TextBytes];
    assert(reader.render(pos,row)&&std::strlen(row)==40);
    std::cout<<"PASS streaming spans, reverse/EOF, UTF-8 and CRLF seams, 5k seeks per corpus, 4 GiB virtual size and short read fallback; Reader "<<sizeof(fr::Reader)<<" B\n";
}
