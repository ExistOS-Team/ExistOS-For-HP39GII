#pragma once
#include <stdint.h>
struct CalcPyMatrix {
    double values[25];
    uint8_t rows, cols, slot, rounded;
};
enum CalcPyMatrixStatus { PYMAT_OK, PYMAT_EMPTY, PYMAT_OCCUPIED, PYMAT_TYPE, PYMAT_PRECISION, PYMAT_UNAVAILABLE, PYMAT_MEMORY, PYMAT_STORAGE };
