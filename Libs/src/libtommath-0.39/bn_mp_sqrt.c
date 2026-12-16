#include <tommath.h>
#ifdef BN_MP_SQRT_C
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

#if defined(MP_28BIT) && defined(__GNUC__) && __SIZEOF_INT__ == 4
/* HP39 exact, base B=2^14. One input limb supplies one new root digit.
 * No floating point, no division of an mp_int, no mutable input alias.
 * The public entry point keeps the LibTomMath convention for 0 and negatives. */
unsigned hp39_sqrt_u32 (unsigned x)
{
  unsigned root = 0, bit;
  if (!x) return 0;
  bit = 1u << ((31u - (unsigned) __builtin_clz (x)) & ~1u);
  do {
    unsigned trial = root + bit;
    root >>= 1;
    if (x >= trial) { x -= trial; root += bit; }
    bit >>= 2;
  } while (bit);
  return root;
}

/* The high limb may be zero only for a one-limb input. */
static unsigned hp39_sqrt_pair (unsigned hi, unsigned lo, unsigned *rem)
{
  unsigned r, x;
  int j;
  if (!hi) {
    r = hp39_sqrt_u32 (lo);
    *rem = lo - r*r;
    return r;
  }
  r = hp39_sqrt_u32 (hi);
  x = hi - r*r;
  for (j = 26; j >= 0; j -= 2) {
    unsigned trial = (r << 2) + 1u;
    x = (x << 2) | ((lo >> j) & 3u);
    r <<= 1;
    if (x >= trial) { x -= trial; ++r; }
  }
  *rem = x;
  return r;
}

/* Prefix P=R^2+T, 0<=T<=2R. For a new limb w, take the largest d<B
 * with d*(2RB+d)<=T*B^2+w. Here R>=B. Let h=floor(2R/2^s) fit exactly
 * 16 bits and g=floor((TB+w/B)/2^s). d*h<=g<(d+1)*h+B from the
 * defining inequalities and d+1<=B. Since h>=B, g/h gives d or d+1.
 * R uses n limbs and T is zero-padded through index n. */
static unsigned hp39_estimate (const mp_digit *r, int n,
                               const mp_digit *t, unsigned w)
{
  unsigned top = r[n-1], j = 31u - (unsigned) __builtin_clz (top);
  unsigned h, g, d;
  if (n == 1) {
    /* The first root came from two significant limbs: 14<=j<=27. */
    h = j == 14 ? top << 1 : top >> (j-15);
    g = ((t[0] | (t[1] << 28)) << (28-j)) | (w >> j);
  } else {
    h = j >= 15 ? top >> (j-15) :
        (top << (15-j)) | (r[n-2] >> (13+j));
    g = (t[n-2] >> j) | (t[n-1] << (28-j));
    if (j == 27) g |= t[n] << 29;
  }
  d = g / h;
  return d < 0x4000u ? d : 0x3fffu;
}

static int hp39_extend_root (mp_digit *r, int n, mp_digit *t, unsigned w)
{
  unsigned d = hp39_estimate (r,n,t,w);
  mp_digit src = w, k = d << 15, borrow = d*d;
  int i, end = n+2;
  /* Subtract (2RB+d)*d from T*B^2+w. A product fits 57 bits plus
   * carry. Shift the old remainder in place, saving each word first. */
  for (i = 0; i < n; ++i) {
    mp_word sub = (mp_word) k * r[i] + borrow;
    mp_digit low = (mp_digit) sub & MP_MASK, next = t[i];
    borrow = (mp_digit) (sub >> 28) + (src < low);
    t[i] = (src - low) & MP_MASK;
    src = next;
  }
  {
    mp_digit low = borrow & MP_MASK, next = t[n];
    t[n] = (src - low) & MP_MASK;
    borrow = (borrow >> 28) + (src < low);
    t[n+1] = (next - borrow) & MP_MASK;
    borrow = next < borrow;
  }
  /* Commit the chosen digit, correcting at most one overestimate. */
  {
    mp_digit carry = d - borrow;
    for (i = 0; i < n; ++i) {
      mp_digit tmp = r[i];
      r[i] = ((tmp << 14) & MP_MASK) | carry;
      carry = tmp >> 14;
    }
    if (carry) r[n++] = carry;
  }
  if (borrow) {
    /* (R'+1)^2 - R'^2 = 2R'+1. Discard the wrapping sign carry. */
    mp_digit c = 1;
    for (i = 0; i < end; ++i) {
      mp_digit z = t[i] + c + (i < n ? (r[i] << 1) : 0);
      t[i] = z & MP_MASK;
      c = z >> 28;
    }
  }
  return n;
}

/* Optional root and exact-square flag. A failed allocation never exposes
 * a partial root; the source may also be the destination. */
int hp39_sqrt_integer (const mp_int *arg, mp_int *ret, int *exact)
{
  mp_int root, remainder;
  int n = arg->used, need, i, len, res;
  unsigned seed, rem;
  if (exact) *exact = MP_NO;
  if (!arg->dp || (ret && !ret->dp)) return MP_MEM;
  if (arg->sign == MP_NEG) return MP_VAL;
  if (!n) {
    if (ret) mp_zero (ret);
    return MP_OKAY;
  }
  seed = hp39_sqrt_pair (n >= 2 ? arg->dp[n-1] : 0,
                         arg->dp[n >= 2 ? n-2 : 0],&rem);
  if (n <= 2) {
    if (exact) *exact = rem == 0 ? MP_YES : MP_NO;
    if (ret) mp_set (ret,seed);
    return MP_OKAY;
  }
  need = (n >> 1) + (n & 1);
  res = need <= MP_PREC ? mp_init (&root) : mp_init_size (&root,need);
  if (res != MP_OKAY) return res;
  res = need+2 <= MP_PREC ? mp_init (&remainder) :
        mp_init_size (&remainder,need+2);
  if (res != MP_OKAY) {
    mp_clear (&root);
    return res;
  }
  root.dp[0] = seed;
  remainder.dp[0] = rem & MP_MASK;
  remainder.dp[1] = rem >> 28;
  len = 1;
  for (i = n-3; i >= 0; --i)
    len = hp39_extend_root (root.dp,len,remainder.dp,arg->dp[i]);
  root.used = len;
  remainder.used = len+1;
  if (exact) {
    mp_clamp (&remainder);
    *exact = remainder.used == 0 ? MP_YES : MP_NO;
  }
  if (ret) mp_exch (ret,&root);
  mp_clear (&remainder);
  mp_clear (&root);
  return MP_OKAY;
}

int mp_sqrt (mp_int *arg, mp_int *ret)
{
  return hp39_sqrt_integer (arg,ret,NULL);
}
#else
/* this function is less generic than mp_n_root, simpler and faster */
int mp_sqrt(mp_int *arg, mp_int *ret) 
{
  int res;
  mp_int t1,t2;

  /* must be positive */
  if (arg->sign == MP_NEG) {
    return MP_VAL;
  }

  /* easy out */
  if (mp_iszero(arg) == MP_YES) {
    mp_zero(ret);
    return MP_OKAY;
  }

  if ((res = mp_init_copy(&t1, arg)) != MP_OKAY) {
    return res;
  }

  if ((res = mp_init(&t2)) != MP_OKAY) {
    goto E2;
  }

  /* First approx. (not very bad for large arg) */
  mp_rshd (&t1,t1.used/2);

  /* t1 > 0  */ 
  if ((res = mp_div(arg,&t1,&t2,NULL)) != MP_OKAY) {
    goto E1;
  }
  if ((res = mp_add(&t1,&t2,&t1)) != MP_OKAY) {
    goto E1;
  }
  if ((res = mp_div_2(&t1,&t1)) != MP_OKAY) {
    goto E1;
  }
  /* And now t1 > sqrt(arg) */
  do { 
    if ((res = mp_div(arg,&t1,&t2,NULL)) != MP_OKAY) {
      goto E1;
    }
    if ((res = mp_add(&t1,&t2,&t1)) != MP_OKAY) {
      goto E1;
    }
    if ((res = mp_div_2(&t1,&t1)) != MP_OKAY) {
      goto E1;
    }
    /* t1 >= sqrt(arg) >= t2 at this point */
  } while (mp_cmp_mag(&t1,&t2) == MP_GT);

  mp_exch(&t1,ret);

E1: mp_clear(&t2);
E2: mp_clear(&t1);
  return res;
}

#endif
#endif

/* $Source: /cvs/libtom/libtommath/bn_mp_sqrt.c,v $ */
/* $Revision: 1.3 $ */
/* $Date: 2006/03/31 14:18:44 $ */
