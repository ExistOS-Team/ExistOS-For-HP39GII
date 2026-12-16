#include <tommath.h>
#ifdef BN_MP_DIV_2D_C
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

/* shift right by a certain bit count (store quotient in c, optional remainder in d) */
int mp_div_2d (mp_int * a, int b, mp_int * c, mp_int * d)
{
  mp_digit D, r, rr;
  int     x, res;
  mp_int  t;
  char t_used;

  /* if the shift count is <= 0 then we do no work */
  if (b <= 0) {
    res = mp_copy (a, c);
    if (d != NULL) {
      mp_zero (d);
    }
    return res;
  }

  t_used = a==d;

  /* HP39: the 2^p-d reduction passes (a, p, q, a). Copy the quotient
   * source first (LibTomMath 1.3), then mask the dividend in-place. Only
   * reuse the current buffer when it has exactly the old temporary's
   * capacity and no copy can need growth. Keep 0.39 behavior otherwise. */
  if (t_used && c != a && a->alloc == MP_PREC && c->alloc >= a->used) {
    if ((res = mp_copy (a, c)) != MP_OKAY) return res;
    if ((res = mp_mod_2d (a, b, d)) != MP_OKAY) return res;
    /* The old mp_init + mp_exch gave the remainder a zeroed tail. */
    for (x = d->used; x < d->alloc; ++x) d->dp[x] = 0;
    t_used = 0;
  } else {
    if (t_used && (res = mp_init (&t)) != MP_OKAY) return res;
    if (d != NULL) {
      if ((res = mp_mod_2d (a, b, t_used?&t:d)) != MP_OKAY) {
        if (t_used) mp_clear (&t);
        return res;
      }
    }
    if ((res = mp_copy (a, c)) != MP_OKAY) {
      if (t_used) mp_clear (&t);
      return res;
    }
  }

  /* shift by as many digits in the bit count */
  if (b >= (int)DIGIT_BIT) {
    mp_rshd (c, b / DIGIT_BIT);
  }

  /* shift any bit count < DIGIT_BIT */
  D = (mp_digit) (b % DIGIT_BIT);
  if (D != 0) {
    register mp_digit *tmpc, mask, shift;

    /* mask */
    mask = (((mp_digit)1) << D) - 1;

    /* shift for lsb */
    shift = DIGIT_BIT - D;

    /* Start one past the used digits; never form dp - 1 for zero. */
    tmpc = c->dp + c->used;

    /* carry */
    r = 0;
    for (x = c->used - 1; x >= 0; x--) {
      /* get the lower  bits of this word in a temp */
      rr = *--tmpc & mask;

      /* shift the current word and mix in the carry bits from the previous word */
      *tmpc = (*tmpc >> D) | (r << shift);

      /* set the carry to the carry bits of the current word found above */
      r = rr;
    }
  }
  mp_clamp (c);
  if (t_used && d != NULL) {
    mp_exch (&t, d);
  }
  if (t_used) mp_clear (&t);
  return MP_OKAY;
}
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_div_2d.c,v $ */
/* $Revision: 1.3 $ */
/* $Date: 2006/03/31 14:18:44 $ */
