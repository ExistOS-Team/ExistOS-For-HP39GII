#pragma once

#include <stdint.h>

// UI and worker exchange a copy via the VARS mailbox. No borrowed Giac
// objects or pointers to the editor survive a popup close.
enum CalcGridCommand : uint8_t { GRID_INDEX, GRID_READ, GRID_SAVE, GRID_CLEAR, GRID_STATS, GRID_PY_READ, GRID_PY_PREVIEW, GRID_PY_WRITE };
enum CalcGridError : uint8_t {
    GRID_OK, GRID_BAD_SHAPE, GRID_BAD_CELL, GRID_TOO_LONG, GRID_IO, GRID_CANCELLED,
    GRID_RESTORE_FAILED, GRID_SLOT_LIMIT, GRID_LENGTH, GRID_NOT_REAL, GRID_PRECISION,
    GRID_NO_MEMORY, GRID_OCCUPIED
};

struct CalcGrid {
    CalcGridCommand cmd;
    bool matrix;
    // GRID_STATS: slot selects X, cols selects Y (0=none, 1..9). On
    // failure rows/cols identify the bad row (1-based) and list, if known.
    uint8_t slot, rows, cols;
    CalcGridError error;
    // 0 empty, 255 incompatible, otherwise rows*8+cols or list length.
    uint8_t sizes[9];
    // Room for a signed 17-digit double with exponent and terminator.
    char cells[25][26];

    char *cell(int row, int col) { return cells[matrix ? 5*row + col : row]; }
    void name(char out[3]) const {
        out[0] = matrix ? 'M' : 'L';
        out[1] = '1' + slot;
        out[2] = 0;
    }
};
