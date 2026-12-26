#pragma once
#include <stdint.h>
namespace lab_book {struct Book;}
namespace calc_internal {
struct CalcState;struct GridEditor;
void openBookComparison(CalcState*,lab_book::Book&);
void workbookMenuKey(CalcState*,uint32_t);
void workbookStudyKey(CalcState*,uint32_t);
void leaveBook(CalcState*,GridEditor&,lab_book::Book&);
}
