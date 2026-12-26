#include "GraphForm.h"
#include <cmath>
namespace graph_form {
unsigned formulaCount(Shape s){return s==Shape::Param||s==Shape::Field?2:1;}
unsigned fieldCount(Shape s){return formulaCount(s)+(s==Shape::Param||s==Shape::Polar?2:0);}
Field field(Shape s,unsigned i){
    if(i>=fieldCount(s))return {"",false};
    if(i>=formulaCount(s))return {i==formulaCount(s)?"t min":"t max",false};
    switch(s){
    case Shape::Param:return {i?"y(t)":"x(t)",true};
    case Shape::Polar:return {"r(t)",true};
    case Shape::Field:return {i?"v(x,y)":"u(x,y)",true};
    case Shape::Implicit:return {"F=0",true};
    case Shape::Region:return {"F<=0",true};
    default:return {"y(x)",true};
    }
}
unsigned step(Shape s,unsigned i,int d){
    const unsigned n=fieldCount(s);if(i>=n)return 0;
    return d<0?(i?i-1:0):d>0&&i+1<n?i+1:i;
}
bool Parameter::valid()const{return max>min&&std::isfinite(max-min)&&step>0.&&std::isfinite(step)&&value>=min&&value<=max;}
bool Parameter::setRange(double lo,double hi,double inc){
    Parameter next=*this;next.min=lo;next.max=hi;next.step=inc;
    if(next.value<lo)next.value=lo;
    if(next.value>hi)next.value=hi;
    if(!next.valid())return false;
    *this=next;return true;
}
bool Parameter::advance(int dir){
    if(!valid()||!dir)return false;
    double next=dir<0?value-step:value+step;
    if(next<min)next=min;
    if(next>max)next=max;
    if(next==value)return false;
    value=next;return true;
}
}
