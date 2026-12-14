#include <tommath.h>
#ifdef BN_MP_READ_RADIX_C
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

/* read a string [ASCII] in a given radix */
int mp_read_radix (mp_int * a, const char *str, int radix)
{
  int     y, res, neg;
  char    ch;

  /* zero the digit bignum */
  mp_zero(a);

  /* make sure the radix is ok */
  if (radix < 2 || radix > 64) {
    return MP_VAL;
  }

  /* if the leading digit is a 
   * minus set the sign to negative. 
   */
  if (*str == '-') {
    ++str;
    neg = MP_NEG;
  } else {
    neg = MP_ZPOS;
  }

  /* set the integer to the default of zero */
  mp_zero (a);
  
#ifdef MP_28BIT
  /* HP39 decimal input: combine up to eight digits. Both the factor
   * and the carry fit in one limb; a 28x27-bit product fits mp_word.
   * Retain the legacy sign, prefix and stop-at-first-invalid behaviour. */
  if (radix == 10) {
    while (*str >= '0' && *str <= '9') {
      mp_digit factor = 1, carry = 0;
      int i;
      do {
        carry = carry * 10 + (mp_digit)(*str++ - '0');
        factor *= 10;
      } while (factor < 100000000UL && *str >= '0' && *str <= '9');
      if (a->used == a->alloc && (res = mp_grow(a, a->used + 1)) != MP_OKAY)
        return res;
      for (i = 0; i < a->used; ++i) {
        const mp_word v = (mp_word)a->dp[i] * factor + carry;
        a->dp[i] = (mp_digit)v & MP_MASK;
        carry = (mp_digit)(v >> 28);
      }
      if (carry) a->dp[a->used++] = carry;
    }
    if (a->used) a->sign = neg;
    return MP_OKAY;
  }
#endif

  /* process each digit of the string */
  while (*str) {
    /* if the radix < 36 the conversion is case insensitive
     * this allows numbers like 1AB and 1ab to represent the same  value
     * [e.g. in hex]
     */
    ch = (char) ((radix < 36) ? toupper (*str) : *str);
    for (y = 0; y < 64; y++) {
      if (ch == mp_s_rmap[y]) {
         break;
      }
    }

    /* if the char was found in the map 
     * and is less than the given radix add it
     * to the number, otherwise exit the loop. 
     */
    if (y < radix) {
      if ((res = mp_mul_d (a, (mp_digit) radix, a)) != MP_OKAY) {
         return res;
      }
      if ((res = mp_add_d (a, (mp_digit) y, a)) != MP_OKAY) {
         return res;
      }
    } else {
      break;
    }
    ++str;
  }
  
  /* set the sign only if a != 0 */
  if (mp_iszero(a) != 1) {
     a->sign = neg;
  }
  return MP_OKAY;
}
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_read_radix.c,v $ */
/* $Revision: 1.4 $ */
/* $Date: 2006/03/31 14:18:44 $ */
