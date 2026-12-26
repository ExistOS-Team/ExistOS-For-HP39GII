#pragma once
#include "ComplexMath.h"
#include "../calc/CalcDecimal.h"
#include <string.h>
namespace plane {
struct Inspection {
    XY z;
    char original[64];
    uint8_t output;
    Why why;
    bool degrees,visible;
    void select(bool back){output=uint8_t((output+(back?4:1))%5);why=Why::OK;}
    double value()const{return output==1?z.x:output==2?z.y:output==3?z.modulus():z.phase(degrees);}
    void single(unsigned i,char (&text)[32])const {
        calc_decimal::format(text,i==1?z.x:i==2?z.y:i==3?z.modulus():z.phase(degrees),14);
    }
    bool write(char (&dest)[192]){
        if(!visible)return false;
        if(!output){strcpy(dest,original);return true;}
        if(output==4&&z.zero()){why=Why::NoArg;return false;}
        char t[32];calc_decimal::format(t,value(),17);strcpy(dest,t);return true;
    }
};
}
