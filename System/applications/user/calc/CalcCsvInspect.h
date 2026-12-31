#pragma once
#include "CalcLabCsv.h"
class UI_Display;
namespace calc_internal {
enum class CsvReturn { Back, Files, Shutdown, Memory, Stale };
const char *filesImportError(lab_csv::Report,char (&)[80]);
CsvReturn inspectCsv(UI_Display *,const char *,const lab_book::Book *,
                     const lab_csv::Preview &,unsigned,lab_csv::Header);
}
