// Included only inside namespace giac, after gen_slab.h.
// 24-byte table: IX-B can still use words 0..7. Monomials share only
// words 8..9 (single slots) and 10..11 (even aligned pairs); words
// 12..15 remain untouched. Original slab clients may use any vacant bit.
static_assert(sizeof(hp39_mono)==12 && alignof(hp39_mono)<=alignof(six_int),
              "HP39 monomial slot ABI");
static_assert(sizeof(slab24.used)==16*sizeof(unsigned) && sizeof(six_int)==24,
              "HP39 shared bitmap");
static_assert(sizeof(std::vector<hp39_mono>)==3*sizeof(void *),
              "HP39 ordinary vector layout");
#if defined(__GNUC__) && defined(__thumb__) && defined(__ARM_ARCH_5TEJ__)
#define HP39_MONO_HOT __attribute__((target("arm"), optimize("O2")))
#else
#define HP39_MONO_HOT
#endif

std::size_t hp39_mono_max() noexcept {
  return __PTRDIFF_MAX__/sizeof(hp39_mono);
}

static HP39_MONO_HOT hp39_mono * hp39_mono_allocate_impl(std::size_t n);
static HP39_MONO_HOT void hp39_mono_deallocate_impl(hp39_mono *p,std::size_t n) noexcept;

hp39_mono * hp39_mono_allocate(std::size_t n) {
  return hp39_mono_allocate_impl(n);
}

void hp39_mono_deallocate(hp39_mono *p,std::size_t n) noexcept {
  hp39_mono_deallocate_impl(p,n);
}

static HP39_MONO_HOT hp39_mono * hp39_mono_allocate_impl(std::size_t n) {
  if (tab24 && n && n<=4) {
    const bool pair=n>2;
    const unsigned first=pair ? 10 : 8;
    for (unsigned w=first;w<first+2;++w) {
      const unsigned vacant=~slab24.used[w];
      const unsigned pick=pair ? (vacant & (vacant<<1) & 0xaaaaaaaau) : vacant;
      if (!pick) continue;
      const unsigned bit=__builtin_clz(pick);
      const unsigned run=(pair ? 0xc0000000u : 0x80000000u)>>bit;
      slab24.used[w]|=run;
      if (slab24.used[w]==~0u) slab24.available&=~(0x80000000u>>w);
      return reinterpret_cast<hp39_mono *>(tab24+w*32+bit);
    }
  }
  if (n>hp39_mono_max()) std::__throw_bad_alloc();
  return static_cast<hp39_mono *>(::operator new(n*sizeof(hp39_mono)));
}

static HP39_MONO_HOT void hp39_mono_deallocate_impl(hp39_mono *p,std::size_t n) noexcept {
  const std::size_t offset=std::size_t(p)-std::size_t(tab24);
  if (!tab24 || offset>=16*32*sizeof(six_int)) {
    ::operator delete(p);
    return;
  }
  // Deallocate never infers size from a stale element or a capacity header.
  if (offset%sizeof(six_int) || n==0 || n>4) return;
  const unsigned slot=offset/sizeof(six_int);
  const unsigned word=slot>>5;
  const bool pair=n>2;
  if (pair ? (word<10 || word>11 || (slot&1)) : (word<8 || word>9)) return;
  const unsigned run=(pair ? 0xc0000000u : 0x80000000u)>>(slot&31);
  if ((slab24.used[word]&run)!=run) return;
  slab24.used[word]&=~run;
  slab24.available|=0x80000000u>>word;
}
#undef HP39_MONO_HOT
