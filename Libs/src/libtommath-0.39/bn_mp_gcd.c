#include <tommath.h>
#ifdef BN_MP_GCD_C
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

/* The 28-bit variant only: keep the public sign/alias/allocator conventions
 * below. All three helpers see 0 < u <= v, both odd. Never allocate or
 * consult global state here. The original path covers other limb formats. */
#if defined(MP_28BIT) && defined(__GNUC__) && (__SIZEOF_INT__ == 4)
/* x odd, x*x = 1 mod 8. Each Newton step doubles the valid low bits.
 * Unsigned wrap is deliberate; only the low 28 bits will be used. */
static mp_digit hp_gcd_inverse (mp_digit x)
{
  mp_digit a = x;
  int i;
  for (i = 0; i < 4; ++i) a *= 2u - a * x;
  return a & MP_MASK;
}

/* A final one-digit gcd. For long v, consume each digit by applying
 * (z + q*x)/B, q = -z/x mod B, B=2^28. At the end y = v*B^-n mod x:
 * stripping the power of B does not change gcd since x is odd.
 * 0 <= z <= x+B-1 keeps carry <= x. Mixed-precision callers may
 * pass a full odd unsigned word, so accumulate z in a double word. */
static mp_digit hp_gcd_digit (mp_digit x, const mp_int *v)
{
  mp_digit y;
  if (x == 1u) return 1u;
  if (v->used == 1)
    y = v->dp[0];
  else {
    const mp_digit mul = 0u - hp_gcd_inverse (x);
    int i;
    y = 0;
    for (i = 0; i < v->used; ++i) {
      mp_word z = (mp_word) y + v->dp[i];
      mp_digit q = ((mp_digit) z * mul) & MP_MASK;
      y = (mp_digit) (((mp_word) q * x + z) >> 28);
    }
  }
  if (!y) return x;
  y >>= __builtin_ctz ((unsigned) y);
  while (x != y) {
    if (x > y) {
      x -= y;
      x >>= __builtin_ctz ((unsigned) x);
    } else {
      y -= x;
      y >>= __builtin_ctz ((unsigned) y);
    }
  }
  return x;
}

/* Private Giac bridge: nonzero small integer against a sign/magnitude
 * integer. Strip the common two-part, then solve for the odd part
 * without a temporary dividend, quotient or remainder allocation. */
unsigned hp39_gcd_word (const mp_int *v, unsigned word)
{
  unsigned e, k = 0, odd;
  int i = 0;
  if (!word || !v->used) return word;
  e = (unsigned) __builtin_ctz (word);
  odd = word >> e;
  if (e) {
    while (i < v->used && !v->dp[i] && k < e) { k += 28; ++i; }
    if (i < v->used && k < e)
      k += (unsigned) __builtin_ctz ((unsigned) v->dp[i]);
    if (k > e) k = e;
  }
  return (unsigned) hp_gcd_digit (odd, v) << k;
}

/* At least two more digits in v implies v > B*u. Subtract q*u
 * (q < B) to cancel v[0]. The quotient by B stays positive, is smaller,
 * and has the same gcd with odd u. v can be even between passes. */
static void hp_gcd_gap (const mp_int *u, mp_int *v)
{
  const mp_digit inv = hp_gcd_inverse (u->dp[0]);
  do {
    int i;
    mp_digit borrow = 0, q = (v->dp[0] * inv) & MP_MASK;
    for (i = 0; i < u->used; ++i) {
      mp_word sub = (mp_word) q * u->dp[i] + borrow;
      mp_digit low = (mp_digit) sub & MP_MASK, orig = v->dp[i];
      borrow = (mp_digit) (sub >> 28) + (orig < low);
      if (i) v->dp[i-1] = (orig - low) & MP_MASK;
    }
    for (; i < v->used; ++i) {
      mp_digit orig = v->dp[i];
      v->dp[i-1] = (orig - borrow) & MP_MASK;
      borrow = (orig < borrow);
    }
    v->dp[--v->used] = 0;
    mp_clamp (v);
  } while (v->used - u->used >= 2);
}

/* Compare aligned top bits, but use exact low-bit parity. After i halvings
 * the errors in the two leading estimates are < i+1 common units and the
 * low words agree modulo 2^(28-i). If the order is uncertain, leave
 * that step for an exact comparison. Short uncertain batches revert;
 * longer prefixes commit only the already proved steps.
 *
 * At step i the exact operands are M*(u,v)/2^i. Each signed row's L1
 * norm is <= 2^i; a step subtracts at most two rows, or doubles a row.
 * No chosen step increases either positive operand. After 28 steps
 * (including exact rescaling), the two bottom digits vanish; both
 * transforms fit in place. */
static int hp_gcd_batch (mp_int *u, mp_int *v)
{
  const int n = v->used, m = u->used;
  int a = 1, b = 0, c = 0, d = 1, i;
  unsigned s = 31u - (unsigned) __builtin_clz ((unsigned) v->dp[n-1]);
  if (s > 2) s -= 2; else s = 0;
  unsigned hi = ((unsigned) v->dp[n-1] << (28-s)) | (v->dp[n-2] >> s);
  unsigned lo = (m == n ? (unsigned) u->dp[n-1] << (28-s) : 0u) |
                (u->dp[n-2] >> s);
  unsigned x = (unsigned) u->dp[0], y = (unsigned) v->dp[0];
  long long p = 0, q = 0;
  for (i = 0; i < 28; ++i) {
    unsigned margin = 2u * (unsigned) (i+1);
    if ((x & 1u) == 0) {
      x >>= 1; lo >>= 1;
      c *= 2; d *= 2;
    } else if ((y & 1u) == 0) {
      y >>= 1; hi >>= 1;
      a *= 2; b *= 2;
    } else if (lo > hi + margin) {
      x = (x-y) >> 1; lo = (lo-hi) >> 1;
      a -= c; b -= d; c *= 2; d *= 2;
    } else if (hi > lo + margin) {
      y = (y-x) >> 1; hi = (hi-lo) >> 1;
      c -= a; d -= b; a *= 2; b *= 2;
    } else {
      int scale;
      if (i < 4) return 0;
      /* Row norms <= 2^i, so signed products are within +/-2^28. */
      scale = 1 << (28-i);
      a *= scale; b *= scale; c *= scale; d *= scale;
      break;
    }
  }
  for (i = 0; i < n; ++i) {
    const int ux = i < m ? (int) u->dp[i] : 0, vy = (int) v->dp[i];
    mp_digit lp, lq;
    p += (long long) a * ux + (long long) b * vy;
    q += (long long) c * ux + (long long) d * vy;
    lp = (mp_digit) p & MP_MASK;
    lq = (mp_digit) q & MP_MASK;
    if (i) {
      u->dp[i-1] = lp;
      v->dp[i-1] = lq;
    }
    /* Exact signed divisions, including negative partial carries. */
    p = (p - (long long) lp) / (1LL << 28);
    q = (q - (long long) lq) / (1LL << 28);
  }
  if (m == n) u->dp[n-1] = (mp_digit) p;
  v->dp[n-1] = (mp_digit) q;
  mp_clamp (u);
  mp_clamp (v);
  return 1;
}
#endif

/* Greatest Common Divisor using the binary method */
int mp_gcd (mp_int * a, mp_int * b, mp_int * c)
{
  mp_int  u, v;
  int     k, u_lsb, v_lsb, res;

  /* either zero than gcd is the largest */
  if (mp_iszero (a) == MP_YES) {
    return mp_abs (b, c);
  }
  if (mp_iszero (b) == MP_YES) {
    return mp_abs (a, c);
  }

  /* In this LibTomMath version mp_init_copy leaves a live digit buffer
   * if its subsequent copy fails to grow. Also clear u when v cannot be
   * constructed. Separate init/copy without changing allocation order. */
  if ((res = mp_init (&u)) != MP_OKAY) {
    return res;
  }
  if ((res = mp_copy (a, &u)) != MP_OKAY ||
      (res = mp_init (&v)) != MP_OKAY) {
    goto LBL_U;
  }
  if ((res = mp_copy (b, &v)) != MP_OKAY) {
    goto LBL_V;
  }

  /* must be positive for the remainder of the algorithm */
  u.sign = v.sign = MP_ZPOS;

  /* B1.  Find the common power of two for u and v */
  u_lsb = mp_cnt_lsb(&u);
  v_lsb = mp_cnt_lsb(&v);
  k     = MIN(u_lsb, v_lsb);

  if (k > 0) {
     /* divide the power of two out */
     if ((res = mp_div_2d(&u, k, &u, NULL)) != MP_OKAY) {
        goto LBL_V;
     }

     if ((res = mp_div_2d(&v, k, &v, NULL)) != MP_OKAY) {
        goto LBL_V;
     }
  }

  /* divide any remaining factors of two out */
  if (u_lsb != k) {
     if ((res = mp_div_2d(&u, u_lsb - k, &u, NULL)) != MP_OKAY) {
        goto LBL_V;
     }
  }

  if (v_lsb != k) {
     if ((res = mp_div_2d(&v, v_lsb - k, &v, NULL)) != MP_OKAY) {
        goto LBL_V;
     }
  }

  while (mp_iszero(&v) == 0) {
     /* make sure v is the largest */
     int cmp = mp_cmp_mag (&u, &v);
     if (cmp == MP_EQ) break;
     if (cmp == MP_GT) {
        /* swap u and v to make sure v is >= u */
        mp_exch(&u, &v);
     }
     
#if defined(MP_28BIT) && defined(__GNUC__) && (__SIZEOF_INT__ == 4)
     if (u.used == 1) {
        u.dp[0] = hp_gcd_digit (u.dp[0], &v);
        break;
     }
     /* Matching low digits let one ordinary step remove at least a
      * complete limb (often many more for Mersenne inputs). */
     if (u.dp[0] != v.dp[0] && v.used - u.used >= 2) {
        hp_gcd_gap (&u, &v);
        if (mp_iseven (&v) && (res = mp_div_2d (&v, mp_cnt_lsb (&v), &v, NULL)) != MP_OKAY)
           goto LBL_V;
        continue;
     }
     if (u.dp[0] != v.dp[0] && hp_gcd_batch (&u, &v)) {
        if (mp_iseven (&u) && (res = mp_div_2d (&u, mp_cnt_lsb (&u), &u, NULL)) != MP_OKAY)
           goto LBL_V;
        if (mp_iseven (&v) && (res = mp_div_2d (&v, mp_cnt_lsb (&v), &v, NULL)) != MP_OKAY)
           goto LBL_V;
        continue;
     }
#endif
     /* subtract smallest from largest */
     if ((res = s_mp_sub(&v, &u, &v)) != MP_OKAY) {
        goto LBL_V;
     }
     
     /* Divide out all factors of two */
     if ((res = mp_div_2d(&v, mp_cnt_lsb(&v), &v, NULL)) != MP_OKAY) {
        goto LBL_V;
     } 
  } 

  /* Shift a private copy before writing c: mp_mul_2d may need to grow
   * after its initial copy, and a failed grow must not expose the odd
   * partial gcd as the caller's answer (in particular when c aliases a). */
  if (k && (res = mp_mul_2d (&u, k, &u)) != MP_OKAY) {
     goto LBL_V;
  }
  res = mp_copy (&u, c);
LBL_V:mp_clear (&v);
LBL_U:mp_clear (&u);
  return res;
}
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_gcd.c,v $ */
/* $Revision: 1.4 $ */
/* $Date: 2006/03/31 14:18:44 $ */
