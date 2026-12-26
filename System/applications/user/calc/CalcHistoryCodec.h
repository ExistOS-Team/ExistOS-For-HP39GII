#pragma once
// Format and routing of a completed history card. This module does not own
// calculator state, allocate a buffer, execute CAS, or depend on the display.
namespace history_card {
enum class Record { Blank, Valid, Invalid };
struct Fields {const char *expr,*result,*alternate; bool error,approximate;};
Record decode(char *writableLine,Fields &out);
enum class Graph { None, Curve, Surface };
Graph graphView(const char *completeResult);
}
