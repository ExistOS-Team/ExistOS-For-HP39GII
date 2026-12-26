#pragma once
#include <stdint.h>
namespace study {namespace analysis {struct State;}}
namespace lab_book {struct Book;}
namespace response_bridge {
enum class Status:uint8_t { OK,Occupied,Invalid,Memory,Io,SlotsFull,Stopped };
Status toBook(const study::analysis::State &,lab_book::Book &,bool (*stop)());
Status toCsv(const study::analysis::State &,char (&published)[13],bool (*stop)());
}
