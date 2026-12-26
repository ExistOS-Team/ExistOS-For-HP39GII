#pragma once
#include "DatumNavigation.h"
#include "GridNavigation.h"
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
enum class Rule:uint8_t { Any,Square,Tall,Multiply,Equal,Triple,Augmented,Generate,Power,Solve };
struct Item {
    const char *name,*formula;
    Rule rule;
    bool two()const{return rule>=Rule::Multiply&&rule!=Rule::Augmented&&rule!=Rule::Generate&&rule!=Rule::Power;}
    const char *issue(Shape a,Shape b,bool grid,bool zh=false)const{
        if(rule==Rule::Generate)return nullptr;
        if (a.empty()) return (zh ? "\x1f" "A 为空，请先编辑槽位" : "A is empty. Edit its slot first");
        if (!a.usable(grid)) return (zh ? "\x1f" "A 超出编辑范围" : "A is outside editor limits");
        if (two()) {
            if (b.empty()) return (zh ? "\x1f" "B 为空，请先编辑槽位" : "B is empty. Edit its slot first");
            if (!b.usable(grid)) return (zh ? "\x1f" "B 超出编辑范围" : "B is outside editor limits");
        }
        switch(rule) {
        case Rule::Augmented:
            if(a.rows<2||a.rows>4||a.columns!=a.rows+1){
                return zh?"\x1f" "需要增广矩阵 [A|b]":"Need 2..4 rows, cols=rows+1";
            }
            break;
        case Rule::Power:case Rule::Square:if(a.rows!=a.columns) return (zh ? "\x1f" "需要一个方阵" : "Needs a square matrix");break;
        case Rule::Tall:if(a.rows<a.columns) return (zh ? "\x1f" "行数不能少于列数" : "Use at least as many rows as columns");break;
        case Rule::Multiply:
            if(a.columns!=b.rows) return (zh ? "\x1f" "A 列数应等于 B 行数" : "Columns of A must match rows of B");
            break;
        case Rule::Solve:
            if(a.rows!=a.columns||a.rows!=b.rows)return zh?"\x1f" "A需方阵，B行数同A":"Square A, matching rows of B";
            break;
        case Rule::Equal:
            if(a.rows!=b.rows || a.columns!=b.columns)
                return grid?(zh ? "\x1f" "形状必须相同" : "Use matching dimensions"):(zh ? "\x1f" "长度必须相同" : "Use equal lengths");
            break;
        case Rule::Triple:
            if(a.rows!=3 || b.rows!=3) return (zh ? "\x1f" "叉积需要两个三维向量" : "Cross product needs two triples");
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
    {"Subtract","M%u-M%u",Rule::Equal},
    {"SVD","svd(M%u)",Rule::Any},
    {"Linear system","M%u -> Solver",Rule::Augmented},
    {"Build matrix","",Rule::Generate},
    {"Condition no.","cond(M%u,2)",Rule::Any},
    {"Pseudo-inverse","pinv(M%u)",Rule::Any},
    {"Matrix power","M%u^(%d)",Rule::Power},
    {"Solve AX=B","inv(M%u)*M%u",Rule::Solve}
};
constexpr Item vectors[]={
    {"Dot product","dot(L%u,L%u)",Rule::Equal},
    {"Cross product","cross(L%u,L%u)",Rule::Triple},
    {"Length","l2norm(L%u)",Rule::Any},
    {"Add","L%u+L%u",Rule::Equal},
    {"Subtract","L%u-L%u",Rule::Equal},
    {"Sum","sum(L%u)",Rule::Any},
    {"Absolute values","abs(L%u)",Rule::Any},
    {"Mean","mean(L%u)",Rule::Any},
    {"Std deviation","stddev(L%u)",Rule::Any},
    {"Median","median(L%u)",Rule::Any},
    {"Sort","sort(L%u)",Rule::Any},
    {"Variance","variance(L%u)",Rule::Any}
};
enum class View:uint8_t { Menu,Operands,Pending,Result,Destination,Saving,BuildMenu,BuildForm };
struct Picker {
    uint8_t item,other;
    View view:3;
    bool direct:1;
    bool second:1,active:1,savable:1,approximate:1;
    uint8_t pane;
    // In Result only: high nibble is the one-based last saved slot (0 = none).
    // It does not alter operands until the person requests a new operation.
    unsigned resultDetail() const {return pane&3;}
    unsigned savedResult() const {return pane>>4;}
    void markSaved(unsigned slot) {pane=uint8_t((slot+1)<<4);}
    void toggleDetail() {pane=uint8_t(pane^2);}
    static unsigned option(bool grid,unsigned pos){
        static constexpr uint8_t order[]={0,1,2,10,6,14,3,13,4,5,7,8,9,11,12,15,16,17,18,19};
        static_assert(sizeof(order)==sizeof(matrices)/sizeof(*matrices),"matrix menu covers every item");
        return grid?order[pos]:pos;
    }
    unsigned position(bool grid)const{
        for(unsigned i=0;i<count(grid);++i)if(option(grid,i)==item)return i;
        return 0;
    }
    unsigned page(bool grid)const{return position(grid)/10;}
    void select(bool grid,unsigned pos){if(pos<count(grid))item=uint8_t(option(grid,pos));}
    void moveMenu(bool grid,int delta){
        unsigned p=position(grid),n=count(grid);select(grid,datum::PageCursor::movePaged(p,n,2,10,delta).index);
    }
    void turn(bool grid,int dir){
        select(grid,deskgrid::turn(position(grid),count(grid),10,dir));
    }
    static unsigned count(bool grid) {
        return grid?sizeof(matrices)/sizeof(*matrices):sizeof(vectors)/sizeof(*vectors);
    }
    void start(unsigned slot) {
        item=0;other=uint8_t((slot+1)%9);
        second=false;active=true;view=View::Menu;pane=0;direct=savable=approximate=false;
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
    void openOperands(bool grid,uint8_t &slot) {
        if(second&&!choice(grid).two())slot=flip(slot);
        if(choice(grid).rule==Rule::Power){other=101;pane=0;}
        else if(other>=9)other=uint8_t((slot+1)%9);
        view=View::Operands;
    }
    // The menu describes exactly the operands that confirmation would open.
    // Never change B focus, index, or saved exponent while merely rendering.
    bool menuExpr(bool grid,uint8_t slot,char (&expr)[32])const {
        if(item>=count(grid)||slot>=9||choice(grid).rule==Rule::Generate)return false;
        Picker preview=*this;preview.openOperands(grid,slot);return preview.emit(grid,slot,expr);
    }
    bool emit(bool grid,uint8_t s,char (&expr)[32]) const {
        if(item>=count(grid)||s>=9||choice(grid).rule==Rule::Generate)return false;
        if(choice(grid).rule==Rule::Power){
            const int n=snprintf(expr,sizeof(expr),choice(grid).formula,unsigned(s)+1,int(other)-99);
            return n>0&&unsigned(n)<sizeof(expr);
        }
        if(other>=9)return false;
        const int n=snprintf(expr,sizeof(expr),choice(grid).formula,unsigned(a(s))+1,unsigned(b(s))+1);
        return n>0 && unsigned(n)<sizeof(expr);
    }
};
static_assert(sizeof(Picker)==4,"Keep slot operations within the existing modal budget");
} // namespace workbook
