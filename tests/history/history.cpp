#include "../../System/applications/user/calc/CalcHistory.h"
#include <cassert>
#include <deque>
#include <random>
#include <string>

static_assert(sizeof(CalcHistoryText) == 256, "history RAM budget");

int main() {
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
