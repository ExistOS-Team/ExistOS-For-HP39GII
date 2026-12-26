#pragma once
#include "UILang.h"

// Render-only state; never use localized words as CAS tokens, units or persisted IDs.
static inline const char *uiAngleLabel(bool degrees) {
    return degrees ? UI_TR("DEG","角度") : UI_TR("RAD","弧度");
}
