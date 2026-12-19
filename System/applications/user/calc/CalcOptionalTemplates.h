#pragma once

// Visible optional fields are editor scaffolding. A menu insertion records
// just the commas it synthesized; literal/copy-pasted blanks stay invalid.
static constexpr char kIntTemplate[] = "int(,x,,)";
static constexpr char kIntegrateTemplate[] = "integrate(,x,,)";
static constexpr char kDiffTemplate[] = "diff(,x,)";
static constexpr char kLimitTemplate[] = "limit(,x,0,)";
static constexpr char kRoundTemplate[] = "round(,)";
static constexpr char kProductTemplate[] = "product(,x,,)";

