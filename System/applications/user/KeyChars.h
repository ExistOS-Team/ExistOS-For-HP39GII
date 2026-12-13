#pragma once

#include <stdint.h>
#include "keyboard_gii39.h"

// Keep the physical ALPHA legends identical in Calc and Python input().
static inline char mapAlphaChar(uint32_t key, bool upper) {
    char ch = 0;
    switch (key) {
    case KEY_VARS:           ch = 'a'; break;
    case KEY_MATH:           ch = 'b'; break;
    case KEY_ABC:            ch = 'c'; break;
    case KEY_XTPHIN:         ch = 'd'; break;
    case KEY_SIN:            ch = 'e'; break;
    case KEY_COS:            ch = 'f'; break;
    case KEY_TAN:            ch = 'g'; break;
    case KEY_LN:             ch = 'h'; break;
    case KEY_LOG:            ch = 'i'; break;
    case KEY_X2:             ch = 'j'; break;
    case KEY_XY:             ch = 'k'; break;
    case KEY_LEFTBRACKET:    ch = 'l'; break;
    case KEY_RIGHTBRACKET:   ch = 'm'; break;
    case KEY_DIVISION:       ch = 'n'; break;
    case KEY_COMMA:          ch = 'o'; break;
    case KEY_7:              ch = 'p'; break;
    case KEY_8:              ch = 'q'; break;
    case KEY_9:              ch = 'r'; break;
    case KEY_MULTIPLICATION: ch = 's'; break;
    case KEY_4:              ch = 't'; break;
    case KEY_5:              ch = 'u'; break;
    case KEY_6:              ch = 'v'; break;
    case KEY_SUBTRACTION:    ch = 'w'; break;
    case KEY_1:              ch = 'x'; break;
    case KEY_2:              ch = 'y'; break;
    case KEY_3:              ch = 'z'; break;
    case KEY_PLUS:           return ' ';
    case KEY_0:              return '"';
    case KEY_DOT:            return ':';
    case KEY_NEGATIVE:       return ';';
    default:                 return 0;
    }
    if (upper && ch >= 'a' && ch <= 'z') {
        ch = (char)(ch - 'a' + 'A');
    }
    return ch;
}
