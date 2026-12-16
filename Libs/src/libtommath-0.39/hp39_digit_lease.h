/* Private adapter: keep all mp_int capacities, exchange and zero-fill
 * contracts unchanged. Standalone LibTomMath without Giac uses the heap.
 * Nothing here changes mp_digit, MP_PREC, the parser or serialization. */
#ifndef HP39_DIGIT_LEASE_H
#define HP39_DIGIT_LEASE_H
#if defined(__GNUC__) && defined(MP_28BIT) && MP_PREC == 32 && \
    ((defined(__ARM_ARCH_5TEJ__) && defined(__NEWLIB__)) || defined(HP39))
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
extern void *hp39_digit_lease(void *, unsigned) __attribute__((weak));
#ifdef __cplusplus
}
#endif
static inline mp_digit *s_hp_digits(int n) {
  if (hp39_digit_lease && (n==32 || n==64)) {
    void *p=hp39_digit_lease(NULL,(unsigned)n);
    if (p) return OPT_CAST(mp_digit) p;
  }
  return OPT_CAST(mp_digit) XMALLOC(sizeof(mp_digit)*n);
}
static inline void s_hp_release(mp_digit *p,int n) {
  if (!hp39_digit_lease || !hp39_digit_lease(p,(unsigned)n)) XFREE(p);
}
static inline mp_digit *s_hp_resize(mp_digit *p,int old_n,int n) {
  if (!p || !hp39_digit_lease || !hp39_digit_lease(p,0))
    return OPT_CAST(mp_digit) XREALLOC(p,sizeof(mp_digit)*n);
  /* Never pass leased storage to realloc. The old lease and all its digits
   * stay live until the new allocation has succeeded. */
  mp_digit *replacement=OPT_CAST(mp_digit) XMALLOC(sizeof(mp_digit)*n);
  if (!replacement) return NULL;
  memcpy(replacement,p,sizeof(mp_digit)*(old_n<n?old_n:n));
  hp39_digit_lease(p,(unsigned)old_n);
  return replacement;
}
#else
#define s_hp_digits(n) OPT_CAST(mp_digit) XMALLOC(sizeof(mp_digit)*(n))
#define s_hp_release(p,n) XFREE(p)
#define s_hp_resize(p,m,n) OPT_CAST(mp_digit) XREALLOC(p,sizeof(mp_digit)*(n))
#endif

/* Deliberately no lazy state: every limb, including the high tail above
 * used, is zero before the lease or heap allocation becomes observable. */
#if defined(__GNUC__) && !defined(__clang__) && defined(__ARM_ARCH_5TEJ__) && !defined(__thumb__)
__attribute__((optimize("O2","no-tree-loop-distribute-patterns")))
#endif
static inline void s_hp_zero_all(mp_digit *p,int n) {
  if (n == 32 || n == 64) {
    do {
      p[0]=p[1]=p[2]=p[3]=p[4]=p[5]=p[6]=p[7]=0;
      p[8]=p[9]=p[10]=p[11]=p[12]=p[13]=p[14]=p[15]=0;
      p+=16; n-=16;
    } while (n);
  } else {
    int i;
    for (i=0;i<n;++i) p[i]=0;
  }
}
#endif
