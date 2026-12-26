#pragma once
#include <stdint.h>
// An emitter must restart at byte 0 every time, using the same frozen input.
// This API never replaces an existing destination or removes a foreign temp.
namespace verified_csv {
enum class Result:uint8_t { OK,Exists,Io,Stopped,Format };
struct Sink;
using Emit=Result (*)(Sink &,void *);
struct Sink {
    bool bytes(const void *,unsigned);
private:
    friend Result publish(const char *,const char *,Emit,void *);
    void *file;
    bool reading;
};
Result publish(const char *name,const char *temp,Emit emit,void *ctx);
}
