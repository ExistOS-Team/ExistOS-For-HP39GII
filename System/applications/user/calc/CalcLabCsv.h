#pragma once
#include <stdint.h>
namespace lab_book {struct Book;}
namespace lab_csv {
enum class Status:uint8_t { OK,NoFile,Exists,Io,Full,Format,Memory,Protected,Empty,Stopped };
struct Report {Status status;uint16_t row;uint8_t col;};
Report exchange(lab_book::Book &,unsigned slot,bool writing,bool (*stop)());
// Named Files import is a read-only staged snapshot. The legacy root-slot
// contract and on-disk worksheet ABI remain unchanged.
enum class Header:uint8_t { Automatic, None, First };
constexpr unsigned labelBytes=64;
struct Preview { char label[4][labelBytes+1]{}; uint16_t missing=0; uint8_t width=0; bool header=false; };
char delimiter(const char *path);
Report preview(lab_book::Book &stage,const char *path,Header choice,Preview &info,bool (*stop)());
// Read-only field review. Keep the first physical source line for each extreme;
// line 1 is the optional header. Never cap, synthesize, or import observations.
constexpr unsigned rangeRows=4096;
struct Extrema { double low=0,high=0; uint16_t used=0,firstLow=0,firstHigh=0; };
struct Range { Extrema field[4]{}; uint16_t rows=0; };
void stagedRange(const lab_book::Book &,const Preview &,Range &);
Report scanRange(const char *,Header,Preview &,Range &,bool (*stop)());
}
