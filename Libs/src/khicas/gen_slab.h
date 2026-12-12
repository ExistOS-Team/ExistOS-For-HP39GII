// Private to gen.cc, included inside namespace giac. GPL-3.0-or-later.
// ARM926 has CLZ and long multiply only in ARM mode. Avoid libgcc calls
// for both bitmap lookups and division by the constant slot size.
#if defined(__GNUC__) && defined(__thumb__) && defined(__ARM_ARCH_5TEJ__)
#define GIAC_SLAB_HOT __attribute__((target("arm"), optimize("O2")))
#else
#define GIAC_SLAB_HOT
#endif

// Both bitmap levels are MSB first, preserving lowest-address allocation.
// A set summary bit means that the corresponding used[] word has a hole.
template<class Slot, unsigned Words>
struct small_slab {
  static_assert(sizeof(unsigned)==4 && Words>0 && Words<=32, "invalid bitmap size");
  unsigned available;
  unsigned used[Words];

  constexpr small_slab() : available(~0u << (32-Words)), used() {}

  GIAC_SLAB_HOT Slot * take(Slot * base){
    if (!base || !available)
      return 0;
    const unsigned word=__builtin_clz(available);
    const unsigned bits=used[word];
    const unsigned bit=__builtin_clz(~bits);
    const unsigned updated=bits | (0x80000000u >> bit);
    used[word]=updated;
    if (updated==~0u)
      available &= ~(0x80000000u >> word);
    return base + word*32 + bit;
  }

  GIAC_SLAB_HOT bool release(Slot * base, void * obj){
    const size_t offset=size_t(obj)-size_t(base);
    if (!base || offset>=Words*32*sizeof(Slot))
      return false;
    // Never forward an interior slab pointer to free or release its owner.
    if (offset%sizeof(Slot))
      return true;
    const unsigned index=offset/sizeof(Slot);
    const unsigned word=index/32;
    if (sizeof(Slot)==16 || sizeof(Slot)==48)
      *static_cast<unsigned *>(obj)=0;
    used[word] &= ~(0x80000000u >> (index%32));
    available |= 0x80000000u >> word;
    return true;
  }

  size_t free_bytes() const {
    size_t count=0;
    for (unsigned i=0;i<Words;++i)
      count+=__builtin_popcount(~used[i]);
    return count*sizeof(Slot);
  }
};

four_int * tab16=0;
six_int * tab24=0;
twelve_int * tab48=0;
static small_slab<four_int,8> slab16;
static small_slab<six_int,16> slab24;
static small_slab<twelve_int,8> slab48;
#ifdef ALLOC32
eight_int * tab32=0;
static small_slab<eight_int,ALLOC32/32> slab32;
#endif

GIAC_SLAB_HOT static void * allocfast(size_t size){
  void * p=0;
  switch (size){
  case 24: p=slab24.take(tab24); break;
  case 16: p=slab16.take(tab16); break;
#if defined(HP39) && !defined(ALLOC32)
  // HP39 ref_vecteur is 32 bytes. Share the otherwise idle EQW slots,
  // keeping the fixed memory map and the same heap fallback on exhaustion.
  case 32:
#endif
  case 48: p=slab48.take(tab48); break;
#ifdef ALLOC32
  case 32: p=slab32.take(tab32); break;
#endif
  }
  if (p)
    return p;
  p=malloc(size);
#ifndef NO_STDEXCEPT
  if (!p)
    throw std::bad_alloc();
#endif
  return p;
}

GIAC_SLAB_HOT static void deletefast(void * obj){
  if (slab24.release(tab24,obj) || slab16.release(tab16,obj) ||
      slab48.release(tab48,obj))
    return;
#ifdef ALLOC32
  if (slab32.release(tab32,obj))
    return;
#endif
  free(obj);
}
#undef GIAC_SLAB_HOT

size_t freeslotmem(){
  size_t bytes=slab16.free_bytes()+slab24.free_bytes()+slab48.free_bytes();
#ifdef ALLOC32
  bytes+=slab32.free_bytes();
#endif
  return bytes;
}
