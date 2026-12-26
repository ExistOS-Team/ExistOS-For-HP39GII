#pragma once
#include <stdint.h>

// Typed state machine enums shared across CalcApp, CalcPlotApp, and CalcDataApp.
// Replaces legacy numeric labOrigin (0/1..9/10..18/20/22/23/24) and packed labNav bitmasks.
enum class GridRole : uint8_t {
    SlotEditor = 0,  // M1..M9 or L1..L9 CAS slot browser/editor/tools
    Workbook,        // Unified Data Workbook (Book)
    ImportFromList,  // Pick L1..L9 source list to import into Book
    ExportToList     // Pick empty L1..L9 destination list to export from Book
};

enum class DataReturnTarget : uint8_t {
    Calc = 0,        // Return to Calc workspace
    Desktop,         // Return to Desktop Apps launcher
    Plot,            // Return to 2D Plot graph
    Symb             // Return to 2D SYMB / object list
};

enum class DataTab : uint8_t {
    Table = 0,       // Worksheet cells
    Stats,           // Column stats & measurement / 1-sample t-test
    Fit              // Model fit, residuals, model compare, calibration, replicate fit
};

enum class DataSubModal : uint8_t {
    None = 0,
    Calibration,     // CalcCalibration.h forward/inverse linear query on Book
    RepFit           // CalcReplicateFit.h pure-error lack-of-fit F-test on Book
};

inline DataTab dataTabForPage(uint8_t page) {
    if (page == 0 || page == 3 || page == 8 || page == 9 || page == 13 ||
        page == 15 || page == 16 || page == 17 || page == 20 || page == 21 || page == 22)
        return DataTab::Table;
    if (page == 2 || page == 4 || page == 12)
        return DataTab::Stats;
    return DataTab::Fit;
}

struct CalQuery {
    char input[26];
    bool inverse, fresh, nativeLine;
    double xMin, xMax; // actual finite unmasked X domain at query entry
};

namespace calc_internal {
struct CalcState;
// Wave 3B/3D handoff: open Probability | Test pre-linked to Data column `col` (0..3).
void openProbTestForColumn(CalcState *st, unsigned col);
} // namespace calc_internal
