// Exact positive square classes over Q. Private to sym2poly.cc.
// GPL-3.0-or-later. No global allocation, no guessed ranks.
namespace hp39_sqrt_fields {
  struct Rank {
    unsigned primes[32],basis[32];
    unsigned count,dimension;
    int work;
    void init() {
      count=dimension=0;
      work=1536;
      for (unsigned j=0;j<32;++j) basis[j]=0;
    }
    bool insert(unsigned n) {
      if (!n || n>0x7fffffffu) return false;
      unsigned mask=0;
      // Exact square-free parity mask. A trial or basis budget miss is
      // "unknown", never a proof. The last prime is handled without p*p
      // overflow (p is at most 46341 at the start of an iteration).
      for (unsigned p=2;n>1;p+=(p==2?1:2)) {
        if (--work<0) return false;
        if ((work&127)==0 && hp39_field_stop()) return false;
        if (p*p>n) p=n;
        if (n%p) continue;
        bool odd=false;
        do { n/=p; odd=!odd; } while (n%p==0);
        if (!odd) continue;
        unsigned bit=0;
        while (bit<count && primes[bit]!=p) ++bit;
        if (bit==count) {
          if (count==32) return false;
          primes[count++]=p;
        }
        mask|=1u<<bit;
      }
      // Galois sign characters form a vector space over F_2. A rank-r
      // span gives exactly 2^r independent products of square roots.
      while (mask) {
        const unsigned b=31u-__builtin_clz(mask);
        if (basis[b]) mask^=basis[b];
        else {
          basis[b]=mask;
          ++dimension;
          break;
        }
      }
      return true;
    }
    bool exceeds(unsigned max_length) const {
      // Degree d means a length d+1 vector, including the leading one.
      return dimension>=32 || (1u<<dimension)>=max_length;
    }
  };
}
