#pragma once
#include <stdint.h>
namespace graph_form {
enum class Shape:uint8_t { Param,Polar,Field,Explicit,Region,Implicit };
struct Field { const char *label; bool formula; };
unsigned formulaCount(Shape shape);
unsigned fieldCount(Shape shape);
Field field(Shape shape,unsigned i);
unsigned step(Shape shape,unsigned i,int direction);
struct Session {
    bool confirm=false,tools=false,localA=false,validating=false,cancelValidation=false,plotOnSave=false;
    uint8_t tool=0;
    void clear(){confirm=tools=localA=validating=cancelValidation=plotOnSave=false;tool=0;}
};
// Per-native-object, not global Giac variables. Candidate range is validated
// before commit. One active backup in the scene controller, not another plot.
struct Parameter {
    double value=1.,min=-3.,max=3.,step=.5;
    bool enabled=false;
    bool valid()const;
    bool setRange(double low,double high,double increment);
    bool advance(int direction);
};
}
