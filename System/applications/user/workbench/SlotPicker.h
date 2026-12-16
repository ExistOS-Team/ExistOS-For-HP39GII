#pragma once
#include <stdint.h>
#include <stdio.h>

// Small value types shared by the operation picker and its tests. Shapes
// come from the existing slot index; no matrix or vector is copied here.
namespace workbook {
struct Shape {
    unsigned rows,columns;
    bool empty() const {return !rows;}
    bool usable(bool grid) const {
        return rows && columns && (grid ? rows<=5 && columns<=5 : rows<=24 && columns==1);
    }
};
enum class Rule:uint8_t { Any,Square,Tall,Multiply,Equal,Triple };
struct Item {
    const char *name,*formula;
    Rule rule;
    bool two()const{return rule>=Rule::Multiply;}
    const char *issue(Shape a,Shape b,bool grid)const{
        if (a.empty()) return "A is empty. Edit its slot first";
        if (!a.usable(grid)) return "A is outside editor limits";
        if (two()) {
            if (b.empty()) return "B is empty. Edit its slot first";
            if (!b.usable(grid)) return "B is outside editor limits";
        }
        switch(rule) {
        case Rule::Square:if(a.rows!=a.columns) return "Needs a square matrix";break;
        case Rule::Tall:if(a.rows<a.columns) return "Use at least as many rows as columns";break;
        case Rule::Multiply:
            if(a.columns!=b.rows) return "Columns of A must match rows of B";
            break;
        case Rule::Equal:
            if(a.rows!=b.rows || a.columns!=b.columns)
                return grid?"Use matching dimensions":"Use equal lengths";
            break;
        case Rule::Triple:
            if(a.rows!=3 || b.rows!=3) return "Cross product needs two triples";
            break;
        default:break;
        }
        return nullptr;
    }
};
constexpr Item matrices[]={
    {"Determinant","det(M%u)",Rule::Square},
    {"Inverse","inv(M%u)",Rule::Square},
    {"Row reduction","rref(M%u)",Rule::Any},
    {"Transpose","tran(M%u)",Rule::Any},
    {"Rank","rank(M%u)",Rule::Any},
    {"Trace","trace(M%u)",Rule::Square},
    {"Eigenvalues","eigenvals(M%u)",Rule::Square},
    {"Eigenvectors","eigenvects(M%u)",Rule::Square},
    {"LU factors","lu(M%u)",Rule::Tall},
    {"QR factors","qr(M%u)",Rule::Tall},
    {"Multiply","M%u*M%u",Rule::Multiply},
    {"Add","M%u+M%u",Rule::Equal},
    {"Subtract","M%u-M%u",Rule::Equal}
};
constexpr Item vectors[]={
    {"Dot product","dot(L%u,L%u)",Rule::Equal},
    {"Cross product","cross(L%u,L%u)",Rule::Triple},
    {"Length","l2norm(L%u)",Rule::Any},
    {"Add","L%u+L%u",Rule::Equal},
    {"Subtract","L%u-L%u",Rule::Equal},
    {"Sum","sum(L%u)",Rule::Any},
    {"Absolute values","abs(L%u)",Rule::Any}
};
struct Picker {
    uint8_t item,other;
    bool second,active;
    static unsigned count(bool grid) {
        return grid?sizeof(matrices)/sizeof(*matrices):sizeof(vectors)/sizeof(*vectors);
    }
    void start(unsigned slot) {
        item=0;other=uint8_t((slot+1)%9);
        second=false;active=true;
    }
    const Item &choice(bool grid) const {
        return grid?matrices[item]:vectors[item];
    }
    uint8_t a(uint8_t s) const {return second?other:s;}
    uint8_t b(uint8_t s) const {return second?s:other;}
    uint8_t flip(uint8_t s) {
        const uint8_t x=other;other=s;
        second=!second;return x;
    }
    uint8_t change(bool grid,uint8_t s,bool back) {
        const unsigned n=count(grid);
        item=uint8_t((item+(back?n-1:1))%n);
        return second&&!choice(grid).two() ? flip(s):s;
    }
    bool emit(bool grid,uint8_t s,char (&expr)[32]) const {
        if (item>=count(grid) || s>=9 || other>=9) return false;
        const int n=snprintf(expr,sizeof(expr),choice(grid).formula,unsigned(a(s))+1,unsigned(b(s))+1);
        return n>0 && unsigned(n)<sizeof(expr);
    }
};
static_assert(sizeof(Picker)==4,"Keep slot operations within the existing modal budget");
} // namespace workbook
