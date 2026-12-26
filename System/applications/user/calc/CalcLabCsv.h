#pragma once
#include <stdint.h>
namespace lab_book {struct Book;}
namespace lab_csv {
enum class Status:uint8_t { OK,NoFile,Exists,Io,Full,Format,Memory,Protected,Empty,Stopped };
struct Report {Status status;uint16_t row;uint8_t col;};
Report exchange(lab_book::Book &,unsigned slot,bool writing,bool (*stop)());
}
