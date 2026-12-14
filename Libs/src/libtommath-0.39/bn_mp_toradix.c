#include <tommath.h>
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
/* ARM926 has no hardware divide. A remainder < 100000 and one half
 * limb fit in 31 bits; dividing by the constant uses a multiply/shift.
 * Keep the magnitude in one private buffer, never mutate the operand. */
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
    mp_digit remainder = 0;
    for (i = n - 1; i >= 0; --i) {
      const mp_digit x = work[i];
      const mp_digit high = (remainder << 14) | (x >> 14);
      const mp_digit q = high / 100000UL;
      const mp_digit low = ((high - q * 100000UL) << 14) | (x & 16383UL);
      const mp_digit r = low / 100000UL;
      remainder = low - r * 100000UL;
      work[i] = (q << 14) | r;
    }
    while (n && work[n - 1] == 0) --n;
    /* Least significant first. Only the top group drops leading zeroes. */
    for (i = 0; i < 5; ++i) {
      const mp_digit q = remainder / 10UL;
      *str++ = (char)('0' + (remainder - q * 10UL));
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
