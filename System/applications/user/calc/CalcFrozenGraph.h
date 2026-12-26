#pragma once
#include "CalcLabModel.h"
namespace calc_data {
// Allocated only after an explicit Freeze, never for live graphs or empty scenes.
// The same normalized Fit predictor is used for live and frozen curves. Only
// the coefficients actually used to predict, r² and physical rows are saved.
struct ModelSnapshot {
    lab_model::Fit fit{};
    uint32_t excluded=0;
    uint8_t sourceRow[24]{};
};
static_assert(sizeof(ModelSnapshot)<=256,"frozen model scene budget");
}
