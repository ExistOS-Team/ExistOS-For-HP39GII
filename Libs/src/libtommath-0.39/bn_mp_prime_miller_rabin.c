#include <tommath.h>
#ifdef BN_MP_PRIME_MILLER_RABIN_C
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


#if defined(MP_28BIT) && UINT_MAX == 0xffffffffU
/* For R=2^32, inv*n == -1 (mod R).  Both products fit in mp_word;
 * their sum might need 65 bits.  Add the high halves and the carry
 * explicitly: p_low + (q*n)_low is R iff p_low != 0, else zero.
 * With operands < n < R the quotient is < 2*n, so subtract once. */
static inline unsigned s_mr_mul32 (unsigned a, unsigned b,
                                   unsigned n, unsigned inv)
{
   const mp_word p = (mp_word)a * b;
   const unsigned q = (unsigned)p * inv;
   const mp_word z = (p >> 32) + (((mp_word)q * n) >> 32) + ((unsigned)p != 0u);
   return (unsigned)(z >= n ? z - n : z);
}

/* Same strong probable-prime round, including non-coprime bases.
 * Keep residues in Montgomery form for the whole round.  The caller
 * retains its original trial division and number/order of witnesses. */
/* Return -1 for all out-of-model inputs; the caller will use 0.39.
 * Keep this optional code in its own section on the ARM build. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int s_mr_fast32 (const mp_int *a, const mp_int *b)
{
   unsigned n, base;
   if (b->sign != MP_ZPOS || b->used != 1 || b->dp[0] <= 1u ||
       a->sign != MP_ZPOS ||
       (a->used != 1 && (a->used != 2 || a->dp[1] >= 16u)) ||
       (a->dp[0] & 1u) == 0u) return -1;
   n = (unsigned)a->dp[0] | (a->used == 2 ? (unsigned)a->dp[1] << 28 : 0u);
   base = (unsigned)b->dp[0];
   if (base >= n) return -1;

   unsigned inv = 1u, d = n - 1u, s = 0, j;
   const unsigned one = (unsigned)(((mp_word)1u << 32) % n);
   unsigned x = (unsigned)(((mp_word)base << 32) % n), y = one;
   for (j = 0; j < 5u; ++j) inv *= 2u - n * inv;
   inv = 0u - inv;
   while ((d & 1u) == 0u) { ++s; d >>= 1; }
   for (;;) {
      if ((d & 1u) != 0u) y = s_mr_mul32(y, x, n, inv);
      d >>= 1;
      if (d == 0u) break;
      x = s_mr_mul32(x, x, n, inv);
   }
   if (y == one || y == n - one) return MP_YES;
   for (j = 1; j < s; ++j) {
      y = s_mr_mul32(y, y, n, inv);
      if (y == n - one) return MP_YES;
      if (y == one) break;
   }
   return MP_NO;
}
#endif

/* Miller-Rabin test of "a" to the base of "b" as described in 
 * HAC pp. 139 Algorithm 4.24
 *
 * Sets result to 0 if definitely composite or 1 if probably prime.
 * Randomly the chance of error is no more than 1/4 and often 
 * very much lower.
 */
#if defined(MP_28BIT) && UINT_MAX == 0xffffffffU
/* Preserve the legacy wide routine intact.  On ARM the public dispatcher
 * shares an existing page tail with the single-word fast path; the wide
 * routine stays in the math group without moving its neighbouring code. */
#if defined(__GNUC__)
__attribute__((noinline))
#endif
static int s_mr_general (mp_int * a, mp_int * b, int *result)
#else
int mp_prime_miller_rabin (mp_int * a, mp_int * b, int *result)
#endif
{
  mp_int  n1, y, r;
  int     s, j, err;

  /* default */
  *result = MP_NO;

  /* ensure b > 1 */
  if (mp_cmp_d(b, 1) != MP_GT) {
     return MP_VAL;
  }     

  /* get n1 = a - 1 */
  if ((err = mp_init_copy (&n1, a)) != MP_OKAY) {
    return err;
  }
  if ((err = mp_sub_d (&n1, 1, &n1)) != MP_OKAY) {
    goto LBL_N1;
  }

  /* set 2**s * r = n1 */
  if ((err = mp_init_copy (&r, &n1)) != MP_OKAY) {
    goto LBL_N1;
  }

  /* count the number of least significant bits
   * which are zero
   */
  s = mp_cnt_lsb(&r);

  /* now divide n - 1 by 2**s */
  if ((err = mp_div_2d (&r, s, &r, NULL)) != MP_OKAY) {
    goto LBL_R;
  }

  /* compute y = b**r mod a */
  if ((err = mp_init (&y)) != MP_OKAY) {
    goto LBL_R;
  }
  if ((err = mp_exptmod (b, &r, a, &y)) != MP_OKAY) {
    goto LBL_Y;
  }

  /* if y != 1 and y != n1 do */
  if (mp_cmp_d (&y, 1) != MP_EQ && mp_cmp (&y, &n1) != MP_EQ) {
    j = 1;
    /* while j <= s-1 and y != n1 */
    while ((j <= (s - 1)) && mp_cmp (&y, &n1) != MP_EQ) {
      if ((err = mp_sqrmod (&y, a, &y)) != MP_OKAY) {
         goto LBL_Y;
      }

      /* if y == 1 then composite */
      if (mp_cmp_d (&y, 1) == MP_EQ) {
         goto LBL_Y;
      }

      ++j;
    }

    /* if y != n1 then composite */
    if (mp_cmp (&y, &n1) != MP_EQ) {
      goto LBL_Y;
    }
  }

  /* probably prime now */
  *result = MP_YES;
LBL_Y:mp_clear (&y);
LBL_R:mp_clear (&r);
LBL_N1:mp_clear (&n1);
  return err;
}

#if defined(MP_28BIT) && UINT_MAX == 0xffffffffU
int mp_prime_miller_rabin (mp_int * a, mp_int * b, int *result)
{
  int small;
  *result = MP_NO;
  small = s_mr_fast32(a, b);
  if (small < 0) return s_mr_general(a, b, result);
  *result = small;
  return MP_OKAY;
}
#endif
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_prime_miller_rabin.c,v $ */
/* $Revision: 1.3 $ */
/* $Date: 2006/03/31 14:18:44 $ */
