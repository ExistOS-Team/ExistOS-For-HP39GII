#include <tommath.h>
#include <stdint.h>
#ifdef BN_MP_TORADIX_C
/* LibTomMath, multiple-precision integer library -- Tom St Denis
 *
 * LibTomMath is a library that provides multiple-precision
 * integer arithmetic as well as number theoretic functionality.
 *
 * The library was designed directly after the MPI library by
 * Michael Fromberger but has been written from scratch with
 * additional optimizations in place.
 *
 * The library is free for all purposes without any express
 * guarantee it works.
 *
 * Tom St Denis, tomstdenis@gmail.com, http://math.libtomcrypt.com
 */

#ifdef MP_28BIT
/* 28-bit limb by 10^9, using two native long multiplies on ARM926.
 * v = (remainder << 28) | limb is < 10^9 * 2^28 < 2^58.
 * With K = floor(2^58 / 10^9), floor(v*K / 2^58) underestimates
 * floor(v / 10^9) by at most one. Their provisional remainder is
 * therefore < 2*10^9 and its low 32 bits are the whole remainder. */
static uint32_t s_div_decimal28(uint32_t limb, uint32_t *remainder)
{
  const uint32_t base = UINT32_C(1000000000);
  const uint32_t recip = UINT32_C(288230376);
  const uint32_t lo = (*remainder << 28) | limb;
  const uint32_t hi = *remainder >> 4;
  const uint64_t top = (uint64_t)hi * recip + (((uint64_t)lo * recip) >> 32);
  uint32_t q = (uint32_t)(top >> 26);
  uint32_t r = lo - q * base;
  if (r >= base) {
    r -= base;
    ++q;
  }
  *remainder = r;
  return q;
}

static int s_decimal28(const mp_int *a, char *str)
{
  const int count = a->used;
  mp_digit small[4], *work = small;
  int i, n = count;
  char *first;
  if (count > 4) {
    work = OPT_CAST(mp_digit) XMALLOC(sizeof(*work) * count);
    if (!work) return MP_MEM;
  }
  for (i = 0; i < count; ++i) work[i] = a->dp[i];
  if (a->sign == MP_NEG) *str++ = '-';
  first = str;
  while (n) {
    uint32_t remainder = 0;
    if (n == 1) {
      /* A single 28-bit limb is strictly smaller than 10^9. */
      remainder = (uint32_t)work[0];
      n = 0;
    } else {
      for (i = n - 1; i >= 0; --i)
        work[i] = s_div_decimal28((uint32_t)work[i], &remainder);
      while (n && work[n - 1] == 0) --n;
    }
    /* Least significant first. Only the top group drops leading zeroes. */
    for (i = 0; i < 9; ++i) {
      const uint32_t q = remainder / UINT32_C(10);
      *str++ = (char)('0' + (remainder - q * UINT32_C(10)));
      remainder = q;
      if (!n && !remainder) break;
    }
  }
  if (work != small) XFREE(work);
  bn_reverse((unsigned char *)first, (int)(str - first));
  *str = 0;
  return MP_OKAY;
}

static int s_pow2_28(const mp_int *a, char *str, unsigned shift)
{
  int i;
  unsigned bits = 0;
  mp_digit value = 0, mask = ((mp_digit)1 << shift) - 1;
  char *first;
  if (a->sign == MP_NEG) *str++ = '-';
  first = str;
  for (i = 0; i < a->used; ++i) {
    value |= a->dp[i] << bits;
    if (i + 1 == a->used) {
      do {
        *str++ = mp_s_rmap[value & mask];
        value >>= shift;
      } while (value);
      break;
    }
    bits += 28;
    while (bits >= shift) {
      *str++ = mp_s_rmap[value & mask];
      value >>= shift;
      bits -= shift;
    }
  }
  bn_reverse((unsigned char *)first, (int)(str - first));
  *str = 0;
  return MP_OKAY;
}
#endif

/* stores a bignum as a ASCII string in a given radix (2..64) */
int mp_toradix (mp_int * a, char *str, int radix)
{
  int     res, digs;
  mp_int  t;
  mp_digit d;
  char   *_s = str;

  /* check range of the radix */
  if (radix < 2 || radix > 64) {
    return MP_VAL;
  }

  /* quick out if its zero */
  if (mp_iszero(a) == 1) {
     *str++ = '0';
     *str = '\0';
     return MP_OKAY;
  }

#ifdef MP_28BIT
  if (radix == 10) return s_decimal28(a, str);
  /* At most 3 retained bits + the next 28-bit limb. */
  if (radix == 2 || radix == 8 || radix == 16)
    return s_pow2_28(a, str, radix == 2 ? 1 : radix == 8 ? 3 : 4);
#endif

  if ((res = mp_init_copy (&t, a)) != MP_OKAY) {
    return res;
  }

  /* if it is negative output a - */
  if (t.sign == MP_NEG) {
    ++_s;
    *str++ = '-';
    t.sign = MP_ZPOS;
  }

  digs = 0;
  while (mp_iszero (&t) == 0) {
    if ((res = mp_div_d (&t, (mp_digit) radix, &t, &d)) != MP_OKAY) {
      mp_clear (&t);
      return res;
    }
    *str++ = mp_s_rmap[d];
    ++digs;
  }

  /* reverse the digits of the string.  In this case _s points
   * to the first digit [exluding the sign] of the number]
   */
  bn_reverse ((unsigned char *)_s, digs);

  /* append a NULL so the string is properly terminated */
  *str = '\0';

  mp_clear (&t);
  return MP_OKAY;
}

#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_toradix.c,v $ */
/* $Revision: 1.3 $ */
/* $Date: 2006/03/31 14:18:44 $ */
