#pragma once
// One Graph workspace menu geometry and selection contract. The data model
// contains no CalcState, CAS worker, plot sampling, mutable object or heap.
class UI_Display;
namespace calc_graph_menu {
constexpr unsigned fullRows=6, detailRows=5;
struct Page {
    unsigned count, selected, visible;
    constexpr unsigned first() const {return selected/visible*visible;}
    constexpr unsigned end() const {return first()+visible<count?first()+visible:count;}
    constexpr int choice(int number) const {
        const unsigned i=first()+unsigned(number);
        return number>=0 && unsigned(number)<visible && i<count?int(i):-1;
    }
    constexpr unsigned step(int dir) const {
        const unsigned pages=(count+visible-1)/visible;
        return pages ? ((first()/visible+pages+dir)%pages)*visible : 0;
    }
};
static_assert(Page{11,8,6}.choice(0)==6 && Page{11,8,6}.choice(5)==-1);
static_assert(Page{7,5,5}.step(1)==0);
const char *nativeLabel(unsigned action);
const char *nativeDesc(unsigned action);
void header(UI_Display *d,const char *title,const char *object,const char *angle,
            bool shift=false,const Page *page=nullptr);
void row(UI_Display *d,const Page &p,unsigned index,const char *label);
void scroll(UI_Display *d,const Page &p);
}
