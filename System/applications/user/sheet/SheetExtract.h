#pragma once
#include "SheetHost.h"
#include "SheetExpr.h"
namespace sheet {
enum Binding : uint8_t { Together, Separate, One };
struct Selection {
    uint8_t count, changed, selected;
    Binding mode;
    bool trig;
    uint8_t diff[32];
    const char *inspect(const Capture &h);
    const char *build(const Capture &h, Book &out, Program &program, Angle angle) const;
};
bool appendSnippet(Book &b, Program &p, const Snippet &snip);
bool newFromSnippet(Book &b, Program &p, const Snippet &snip);
} // namespace sheet
