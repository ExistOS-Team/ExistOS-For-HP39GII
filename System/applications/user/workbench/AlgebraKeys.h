#pragma once
#include "ComplexSheet.h"
#include "SlotPicker.h"
namespace workbook {
// Key meanings are local to a panel, never installed globally. Text entry
// and any persistent action still belong to the host editor / worker.
enum class Key:uint8_t {
    Other,Left,Right,Up,Down,First,Second,Third,Fourth,Fifth,Back,Enter,
    Plus,Minus,Times,Divide,Digit,Ops
};
enum class Task:uint8_t {
    Idle,Text,Close,Copy,Insert,Matrix,Vector,Cell,Calculate,Input,Refused
};
template<class Decimal>
inline Task algebra(plane::Sheet<Decimal> &s,Key key,bool shift) {
    using plane::Action;
    s.why=plane::Why::OK;
    if (s.visible) {
        if (key==Key::First || key==Key::Back) {s.visible=false;s.fresh=true;}
        else if (key==Key::Second || key==Key::Left || key==Key::Up) s.select(true);
        else if (key==Key::Third || key==Key::Right || key==Key::Down) s.select(false);
        else if (key==Key::Fourth) return Task::Copy;
        else if (key==Key::Fifth || key==Key::Enter) return Task::Insert;
        return Task::Idle;
    }
    switch(key) {
    case Key::Back:return Task::Close;
    case Key::First:case Key::Left:s.action(Action((unsigned(s.op)+8)%9));break;
    case Key::Second:case Key::Right:s.action(Action((unsigned(s.op)+1)%9));break;
    case Key::Third:s.toggle();break;
    case Key::Fourth:s.clear();break;
    case Key::Plus:s.action(Action::Add);break;
    case Key::Minus:s.action(Action::Subtract);break;
    case Key::Times:s.action(Action::Product);break;
    case Key::Divide:s.action(Action::Divide);break;
    case Key::Up:case Key::Down:s.move(key==Key::Up);break;
    case Key::Enter:if (shift || s.focus+1u==s.fields()) s.run();else s.move(false);break;
    case Key::Fifth:s.run();break;
    default:return Task::Text;
    }
    return Task::Idle;
}
inline Task slots(Picker &p,bool grid,uint8_t &slot,Key key,bool shift,int digit,
                  const char *issue) {
    switch (key) {
    case Key::Back:case Key::Ops:p.active=false;return Task::Close;
    case Key::First:if (p.choice(grid).two()) slot=p.flip(slot);break;
    case Key::Second:case Key::Up:case Key::Down:
        slot=p.change(grid,slot,key==Key::Up || (key==Key::Second && shift));break;
    case Key::Third:return Task::Cell;
    case Key::Fourth:return issue ? Task::Refused:Task::Insert;
    case Key::Fifth:case Key::Enter:return issue ? Task::Refused:Task::Calculate;
    case Key::Left:case Key::Right:slot=uint8_t((slot+(key==Key::Left?8:1))%9);break;
    case Key::Digit:if (digit>=1 && digit<=9) slot=uint8_t(digit-1);break;
    default:break;
    }
    return Task::Idle;
}
} // namespace workbook
