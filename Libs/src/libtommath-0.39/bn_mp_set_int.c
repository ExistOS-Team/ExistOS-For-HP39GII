#include <tommath.h>
#ifdef BN_MP_SET_INT_C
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

/* set a 32-bit const */
int mp_set_int (mp_int * a, unsigned long b)
{
  int     x, res;

  mp_zero (a);
  
#if defined(MP_28BIT) && ULONG_MAX == 0xffffffffUL
  /* HP39: split the u32 directly, as in LibTomMath 1.3 MP_SET_UNSIGNED.
   * mp_zero above preserves the 0.39 sign and clears every allocated digit.
   * The original loop may request up to three slots including its temporary
   * carry. For smaller/shrunk buffers keep its growth and MP_MEM behavior. */
  if (a->alloc >= 3) {
    a->dp[0] = b & MP_MASK;
    a->dp[1] = b >> 28;
    a->used = a->dp[1] != 0 ? 2 : (a->dp[0] != 0);
    return MP_OKAY;
  }
#endif

  /* set four bits at a time */
  for (x = 0; x < 8; x++) {
    /* shift the number up four bits */
    if ((res = mp_mul_2d (a, 4, a)) != MP_OKAY) {
      return res;
    }

    /* OR in the top four bits of the source */
    a->dp[0] |= (b >> 28) & 15;

    /* shift the source up to the next four bits */
    b <<= 4;

    /* ensure that digits are not clamped off */
    a->used += 1;
  }
  mp_clamp (a);
  return MP_OKAY;
}
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_set_int.c,v $ */
/* $Revision: 1.3 $ */
/* $Date: 2006/03/31 14:18:44 $ */
