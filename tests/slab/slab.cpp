// g++ -std=c++11 -O2 -fsanitize=address,undefined tests/slab/slab.cpp -o /tmp/test-slab && /tmp/test-slab
#include <cassert>
#include <cstdlib>
#include <new>
#include <random>
#include <set>

struct four_int { unsigned data[4]; };
struct six_int { unsigned data[6]; };
struct eight_int { unsigned data[8]; };
struct twelve_int { unsigned data[12]; };
#define HP39
#include "../../Libs/src/khicas/gen_slab.h"

template<class T, size_t N>
void exercise(T (&pool)[N], size_t request){
  const size_t total=freeslotmem();
  std::set<unsigned> holes;
  for (unsigned i=0;i<N;++i){
    assert(allocfast(request)==pool+i);
    assert(freeslotmem()==total-(i+1)*sizeof(T));
  }
  void * overflow=allocfast(request);
  assert(overflow && freeslotmem()==total-N*sizeof(T));
  deletefast(overflow);
  deletefast(reinterpret_cast<char *>(pool)+1);
  assert(freeslotmem()==total-N*sizeof(T));

  std::mt19937 random(123);
  for (unsigned n=0;n<50000;++n){
    const unsigned i=random()%N;
    if (holes.empty() || (random()&1)){
      if (!holes.insert(i).second)
        continue;
      pool[i].data[0]=42;
      deletefast(pool+i);
      assert(pool[i].data[0]==(sizeof(T)==24 ? 42u : 0u));
    } else {
      assert(allocfast(request)==pool+*holes.begin());
      holes.erase(holes.begin());
    }
    assert(freeslotmem()==total-(N-holes.size())*sizeof(T));
  }
  for (unsigned i=0;i<N;++i)
    if (!holes.count(i))
      deletefast(pool+i);
  assert(freeslotmem()==total);
}

int main(){
  deletefast(nullptr);
  assert(freeslotmem()==28672);
  for (unsigned size : {16,24,32,48,64})
    deletefast(allocfast(size));
  // Match the contiguous HP39 memory map, including both pool boundaries.
  static struct {
    four_int a[256];
    six_int b[512];
    eight_int c[384];
  } pools;
  static_assert(sizeof(pools)==28672, "unexpected padding");
  tab16=pools.a;
  tab24=pools.b;
  tab32=pools.c;
  tab48=0;
  exercise(pools.a,16);
  exercise(pools.b,24);
  exercise(pools.c,32);
  void *p16=allocfast(16), *p24=allocfast(24), *p32=allocfast(32);
  assert(p16==tab16 && p24==tab24 && p32==tab32);
  deletefast(static_cast<char *>(p32)+31);
  assert(freeslotmem()==28672-16-24-32);
  void *p48=allocfast(48);
  assert(p48 && freeslotmem()==28672-16-24-32);
  deletefast(p24);
  deletefast(p32);
  deletefast(p16);
  deletefast(p48);
  assert(freeslotmem()==28672);
}
