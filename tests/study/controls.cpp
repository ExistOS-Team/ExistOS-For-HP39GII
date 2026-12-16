#include "CurveKeys.h"
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <string>
using namespace workbook;
struct Host {
    static bool parse(const char *text,double &v) {
        char *end=nullptr;v=strtod(text,&end);return end!=text && !*end && isfinite(v);
    }
    static void format(char (&line)[32],double v) {snprintf(line,sizeof(line),"%.14g",v);}
};
struct Driver {
    bool on;
    unsigned calls,lines;
    bool eval(double t,track::Point &p) {++calls;p={cos(t),sin(t)};return true;}
    bool stop(){return on;}
    void line(track::Segment) {++lines;}
};
int main() {
    using plane::Action;
    plane::Sheet<Host> f{};f.init(true);
    auto tap=[&](Key key,bool shift) {return algebra(f,key,shift);};
    assert(tap(Key::Second,false)==Task::Idle && f.op==Action::Add);
    assert(tap(Key::First,false)==Task::Idle && f.op==Action::Convert);
    assert(tap(Key::Other,false)==Task::Text && tap(Key::Digit,false)==Task::Text);
    assert(tap(Key::Third,false)==Task::Idle && f.src[0].polarInput);
    assert(tap(Key::Plus,false)==Task::Idle && f.op==Action::Add);
    for(int i=0;i<4;++i)assert(tap(Key::Enter,false)==Task::Idle);
    assert(f.visible && f.z.x==4 && f.z.y==2);
    assert(tap(Key::Second,false)==Task::Idle && f.output==4);
    assert(tap(Key::Fourth,false)==Task::Copy && tap(Key::Enter,false)==Task::Insert);
    assert(tap(Key::Back,false)==Task::Idle && !f.visible);
    assert(tap(Key::First,false)==Task::Idle && f.op==Action::Convert && f.focus==0);
    assert(tap(Key::First,false)==Task::Idle && f.op==Action::Root);
    assert(tap(Key::Enter,true)==Task::Idle && f.visible && f.z.y==1);
    assert(tap(Key::First,false)==Task::Idle);
    assert(tap(Key::Fourth,false)==Task::Idle && f.raw[0][0]==0);
    assert(tap(Key::Back,false)==Task::Close);
    Picker p{};uint8_t slot=0;
    auto go=[&](Key k,int digit,bool blocked){
        return slots(p,true,slot,k,false,digit,blocked?"needs two inputs":nullptr);
    };
    p.start(slot);
    assert(go(Key::Fourth,0,true)==Task::Refused && go(Key::Fifth,0,true)==Task::Refused);
    for (int j=0;j<3;++j) assert(go(Key::Up,0,false)==Task::Idle);
    assert(p.item==10 && go(Key::First,0,false)==Task::Idle && p.second && slot==1);
    assert(go(Key::Digit,9,false)==Task::Idle && p.a(slot)==0 && p.b(slot)==8);
    assert(go(Key::Third,0,false)==Task::Cell && go(Key::Enter,0,false)==Task::Calculate);
    char line[32];assert(p.emit(true,slot,line) && !strcmp(line,"M1*M9"));
    assert(go(Key::Fourth,0,false)==Task::Insert);
    assert(go(Key::Up,0,false)==Task::Idle && !p.second && slot==0);
    assert(go(Key::Back,0,false)==Task::Close && !p.active);
    track::Navigator nav{};nav.init(248,87,{0,2*plane::pi});
    Driver d{};using track::Status;using track::Page;
    auto &chart=nav.plot;
    assert(chart.fit(d)==Status::OK && chart.page==Page::Chart);
    auto press=[&](Key k,bool shift) {return nav.press(d,k,shift);};
    assert(press(Key::Second,false)==Task::Idle && chart.page==Page::Trace);
    assert(press(Key::Left,true)==Task::Idle && chart.index==120);
    assert(press(Key::Up,false)==Task::Idle && chart.index==88);
    assert(press(Key::Fourth,false)==Task::Idle && chart.drawTangent);
    assert(press(Key::Fifth,false)==Task::Copy);
    assert(press(Key::Second,false)==Task::Idle && chart.page==Page::Chart);
    assert(press(Key::Third,false)==Task::Idle && chart.page==Page::First);
    const unsigned cx=chart.cx,calls=d.calls;
    assert(press(Key::Left,true)==Task::Idle && chart.cx+1u==cx);
    assert(press(Key::Left,false)==Task::Idle && chart.cx+7u==cx);
    assert(press(Key::Enter,false)==Task::Idle && chart.page==Page::Last);
    assert(press(Key::Back,false)==Task::Idle && chart.page==Page::First);
    assert(press(Key::Fifth,false)==Task::Idle && chart.page==Page::Last && d.calls==calls);
    const double unit=chart.view.unit;
    assert(press(Key::Fifth,false)==Task::Idle && chart.view.unit<unit);
    assert(press(Key::Fourth,false)==Task::Idle && chart.page==Page::Info);
    assert(press(Key::Fourth,false)==Task::Idle && nav.area);
    assert(press(Key::Fifth,false)==Task::Copy);
    assert(press(Key::Back,false)==Task::Idle && chart.page==Page::Chart);
    assert(press(Key::Fifth,true)==Task::Idle && chart.quality==track::Detail::Fine);
    assert(press(Key::Fifth,true)==Task::Idle && chart.quality==track::Detail::Fast);
    assert(press(Key::Fifth,true)==Task::Idle && chart.quality==track::Detail::Normal);
    d.on=true;
    assert(press(Key::Plus,false)==Task::Input && nav.status==Status::Stopped && !chart.ready);
    printf("Controllers: two worksheet modes, dual slot focus, chart / trace / corners / statistics / detail / stop; %zu bytes\n",sizeof(nav));
}

