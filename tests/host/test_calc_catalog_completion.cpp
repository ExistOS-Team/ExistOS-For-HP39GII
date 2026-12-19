#include "CalcCatalog.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {
char lower(char c) {
    return c >= 'A' && c <= 'Z' ? c + ('a'-'A') : c;
}

std::string normalized(std::string_view text) {
    std::string out(text);
    std::transform(text.begin(), text.end(), out.begin(), lower);
    return out;
}
}

int main() {
    const int total=calcCatalogTotalCount();
    assert(total>255);
    std::vector<std::pair<std::string,int>> inventory;
    std::set<std::string> queries{
        "", "x", "z", "zzz", "log", "transpose", "liST2", "listmat", "mat2", "normal_",
        "count_", "sQRT", std::string(2048,'a'), "!", "_", "1", "tr-", std::string("a\0b",3)
    };
    for (int i=0;i<total;++i) {
        const std::string name=normalized(calcCatalogGet(i)->name);
        inventory.emplace_back(name,i);
        for (size_t n=1;n<=name.size();++n) {
            auto p=name.substr(0,n);
            queries.insert(p);
            p[0]-='a'-'A';
            queries.insert(p);
        }
    }
    std::stable_sort(inventory.begin(),inventory.end(),[](const auto &a,const auto &b){return a.first<b.first;});
    for (unsigned i=0;i<inventory.size();++i)
        assert(calcCatalogCompletionId(i)==inventory[i].second);
    assert(calcCatalogCompletionId(total)==-1);
    assert(calcCatalogCompletionId(0xffffffffu)==-1);
    const char bounded[2]={'S','Q'};
    auto r=calcCatalogCompletionPrefix(bounded,sizeof bounded);
    assert(r.count && normalized(calcCatalogGet(calcCatalogCompletionId(r.begin))->name).find("sq")==0);
    assert(calcCatalogCompletionPrefix(nullptr,3).count==0);
    for (const auto &q:queries) {
        const std::string key=normalized(q);
        std::vector<int> expected;
        if (!q.empty())
            for (const auto &entry:inventory)
                if (entry.first.compare(0,key.size(),key)==0) expected.push_back(entry.second);
        auto result=calcCatalogCompletionPrefix(q.data(),q.size());
        assert(result.count==expected.size());
        for (unsigned j=0;j<result.count;++j) assert(calcCatalogCompletionId(result.begin+j)==expected[j]);
    }
    std::cout<<"PASS "<<queries.size()<<" literal prefixes; "<<total<<" ordered MATH commands, high IDs and bounded input\n";
}
