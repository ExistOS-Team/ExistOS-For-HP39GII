// Included in gen.cc, after gen_slab.h. Giac CAS has a single owner.
// 32-byte table, words 8..10 short, 11 wide. Ordinary clients can use *every*
// vacant slot. Up to 24 128 B and four 256 B leases; no new static RAM.
static_assert(sizeof(eight_int)==32 && sizeof(slab32.used)==12*sizeof(unsigned),
              "HP39 digit pool layout");
static_assert(sizeof(mp_digit)==4 && MP_PREC==32 && DIGIT_BIT==28 &&
              alignof(mp_digit)<=alignof(eight_int), "HP39 LibTomMath ABI");

#if defined(__GNUC__) && defined(__thumb__) && defined(__ARM_ARCH_5TEJ__)
#define HP39_LIMB_HOT __attribute__((target("arm"), optimize("O2")))
#else
#define HP39_LIMB_HOT
#endif
// Null pointer: borrow. Existing pointer + zero: ownership only.
// Existing pointer + exact capacity: release. Return null for ordinary heap.
extern "C" HP39_LIMB_HOT void *hp39_digit_lease(void *p,unsigned digits) {
  if (!tab32) return nullptr;
  const bool wide=digits==64;
  unsigned word=wide ? 11 : 8;
  const unsigned pattern=wide ? 0xff000000u : 0xf0000000u;
  if (p) {
    const std::size_t off=std::size_t(p)-std::size_t(tab32);
    if (off>=sizeof(eight_int)*384) return nullptr;
    if (!digits) return p;
    // Only release a whole live run in the bank for this capacity.
    word=unsigned(off>>10);
    if ((digits!=32 && !wide) || (wide ? word!=11 : (word<8 || word>10)) ||
        (off & (4u*digits-1u))) return p;
    const unsigned mask=pattern>>((off/32)&31);
    if ((slab32.used[word]&mask)!=mask) return p;
    slab32.used[word]&=~mask;
    slab32.available|=0x80000000u>>word;
    return p;
  }
  if (digits!=32 && !wide) return nullptr;
  unsigned vacant;
  for (;;) {
    vacant=~slab32.used[word];
    vacant&=vacant<<1;
    vacant&=vacant<<2;
    if (wide) vacant&=vacant<<4;
    vacant&=wide ? 0x80808080u : 0x88888888u;
    if (vacant) break;
    if (word>=10) return nullptr;
    ++word;
  }
  const unsigned bit=__builtin_clz(vacant);
  slab32.used[word]|=pattern>>bit;
  if (slab32.used[word]==~0u) slab32.available&=~(0x80000000u>>word);
  return tab32+word*32+bit;
}
#undef HP39_LIMB_HOT
