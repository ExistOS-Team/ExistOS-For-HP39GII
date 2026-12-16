#include <tommath.h>
//#include <limits>
extern "C" {
  void dConsolePut(const char *);
  void dConsolePutChar (char c);
  void dConsoleRedraw() ;
}

typedef mp_int mpz_t;

inline int mpz_init(mpz_t &  a){ return mp_init(&a);}
#ifdef HP39
// GMP reserves bits; LibTomMath mp_init_size reserves base-2^MP_DIGIT_BIT
// digits and adds its own padding. Preserve that padding even for zero.
// Subtract first so the ceiling is safe for INT_MAX as well.
inline int mpz_init2(mpz_t &a,int nbits){
  const int digits=nbits>0 ? 1+(nbits-1)/MP_DIGIT_BIT : 0;
  return mp_init_size(&a,digits);
}
#else
inline int mpz_init2(mpz_t &  a,int size){ return mp_init_size(&a,size);}
#endif
inline int mpz_init_set(mpz_t &  a,const mpz_t & b){ return mp_init_copy(&a,(mp_int *)&b);}
#if defined(HP39) && defined(MP_28BIT) && __SIZEOF_INT__ == 4 && __SIZEOF_LONG__ == 4
// Magnitude in unsigned arithmetic, including LONG_MIN.
inline void mpz_init_set_si(mpz_t &a,long b){
  const unsigned long bits=static_cast<unsigned long>(b);
  if (mp_init_set_int(&a,b<0 ? 0ul-bits : bits)==MP_OKAY && b<0)
    a.sign=MP_NEG;
}
#else
inline void mpz_init_set_si(mpz_t &  a,long b){ mp_init_set_int(&a,b>0?b:-b); if (b<0) mp_neg(&a,&a);}
#endif
inline int mpz_init_set_ui(mpz_t &  a,unsigned long b){ return mp_init_set_int(&a,b); }
inline void mpz_clear(mpz_t & a){ mp_clear(&a);}
inline int mpz_sgn(const mpz_t & a){ return mp_cmp_d((mp_int *)&a,0);}
inline int mpz_set(mpz_t &  a,const mpz_t & b){ return mp_copy((mp_int *)&b,&a);}
inline void mpz_set_ui(mpz_t &  a,unsigned int ui){ mp_set_int(&a,ui); }
#if defined(HP39) && defined(MP_28BIT) && __SIZEOF_INT__ == 4 && __SIZEOF_LONG__ == 4
inline void mpz_set_si(mpz_t &a,int b){
  const unsigned bits=static_cast<unsigned>(b);
  if (mp_set_int(&a,b<0 ? 0u-bits : bits)==MP_OKAY && b<0)
    a.sign=MP_NEG;
}
#else
inline void mpz_set_si(mpz_t &  a,int ui){ mp_set_int(&a,ui>0?ui:-ui); if (ui<0) mp_neg(&a,&a); }
#endif
inline int mpz_mod(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_mod((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_add(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_add((mp_int *)&a,(mp_int *)&b,&c); }
inline void mpz_add_ui(mpz_t & c,const mpz_t & a,unsigned int B){ mp_int b; mp_init_set_int(&b,B); mp_add((mp_int *)&a,&b,&c); mp_clear(&b); }
inline int mpz_sub(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_sub((mp_int *)&a,(mp_int *)&b,&c); }
inline void mpz_sub_ui(mpz_t & c,const mpz_t & a,unsigned int B){ mp_int b; mp_init_set_int(&b,B); mp_sub((mp_int *)&a,&b,&c); mp_clear(&b); }
inline int mpz_mul(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_mul((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_ior(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_or((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_xor(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_xor((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_and(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_and((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_pow_ui(mpz_t & c,const mpz_t & a,unsigned int B){ return mp_expt_d((mp_int *)&a,B,&c); }
inline void mpz_ui_pow_ui(mpz_t & c,unsigned int A,unsigned int B){ mp_int a ; mp_init_set_int(&a,A); mp_expt_d(&a,B,&c); mp_clear(&a);}
inline int mpz_powm(mpz_t & d,const mpz_t &  a,const mpz_t & b,const mpz_t & c){ return mp_exptmod((mp_int *)&a,(mp_int *)&b,(mp_int *)&c,&d); }
inline void mpz_powm_ui(mpz_t & d,const mpz_t &  a,unsigned int B,const mpz_t & c){ mp_int b; mp_init_set_int(&b,B); mp_exptmod((mp_int *)&a,&b,(mp_int *)&c,&d); mp_clear(&b);}
inline int mpz_gcd(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_gcd((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_gcdext(mpz_t & d,mpz_t & u, mpz_t & v,const mpz_t & a,const mpz_t & b){ return mp_exteuclid((mp_int *)&a,(mp_int *)&b,&u,&v,&d); }
inline int gcdint(int a,int b){
  int r;
  while (b){
    r=a%b;
    a=b;
    b=r;
  }
  return a<0?-a:a;
}
inline int mpz_lcm(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_lcm((mp_int *)&a,(mp_int *)&b,&c); }
inline void mpz_mul_ui(mpz_t & c,mpz_t & a,unsigned int B){ mp_mul_d(&a,B,&c); } // { mp_int b; mp_init_set_int(&b,B); mp_mul((mp_int *)&a,&b,&c); mp_clear(&b); }
inline int mpz_mul_2exp(mpz_t & c,const mpz_t & a,unsigned int B){ return mp_mul_2d((mp_int *)&a,B,&c); }
inline void mpz_tdiv_q_2exp(mpz_t & c,const mpz_t & a,unsigned int B){ mp_int d; mp_init(&d); mp_div_2d((mp_int *)&a,B,&c,&d); mp_clear(&d); }
inline void mpz_tdiv_r_2exp(mpz_t & d,const mpz_t & a,unsigned int B){ mp_int c; mp_init(&c); mp_div_2d((mp_int *)&a,B,&c,&d); mp_clear(&c); }
inline void mpz_addmul(mpz_t & c,const mpz_t & a,const mpz_t & b){ mp_int ab; mp_init(&ab); mp_mul((mp_int *)&a,(mp_int *)&b,&ab);  mp_add(&c,&ab,&c); mp_clear(&ab); }
inline void mpz_addmul_ui(mpz_t & c,const mpz_t & a,unsigned int B){ mp_int ab,b; mp_init(&ab); mp_init_set_int(&b,B); mp_mul((mp_int *)&a,&b,&ab);  mp_add(&c,&ab,&c); mp_clear(&ab); mp_clear(&b); }
inline void mpz_submul(mpz_t & c,const mpz_t & a,const mpz_t & b){ mp_int ab; mp_init(&ab); mp_mul((mp_int *)&a,(mp_int *)&b,&ab);  mp_sub(&c,&ab,&c); mp_clear(&ab); }
inline void mpz_submul_ui(mpz_t & c,const mpz_t & a,unsigned int B){ mp_int ab; mp_init(&ab); mp_int b; mp_init_set_int(&b,B); mp_mul((mp_int *)&a,&b,&ab);  mp_sub(&c,&ab,&c); mp_clear(&ab); mp_clear(&b);}
inline int mpz_fdiv_r(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_mod((mp_int *)&a,(mp_int *)&b,&c); }
inline int mpz_tdiv_r(mpz_t & c,const mpz_t & a,const mpz_t & b){ return mp_mod((mp_int *)&a,(mp_int *)&b,&c); }
inline void mpz_fdiv_r_ui(mpz_t & c,const mpz_t & a,unsigned b){ mp_digit C; mp_mod_d((mp_int *)&a,b,&C); mp_set_int(&c,C); }
inline void mpz_fdiv_q_ui(mpz_t & c,const mpz_t & a,unsigned b){ mp_digit C; mp_div_d((mp_int *)&a,b,&c,&C);}
inline void mpz_divexact_ui(mpz_t & c,const mpz_t & a,unsigned b){ mp_digit C; mp_div_d((mp_int *)&a,b,&c,&C);}
inline void mpz_fdiv_qr_ui(mpz_t & c,mpz_t& d,const mpz_t & a,unsigned b){ mp_digit D; mp_div_d((mp_int *)&a,b,&c,&D); mp_set_int(&d,D); }
inline void mpz_fdiv_q(mpz_t & c,const mpz_t & a,const mpz_t & b){ mp_int d; mp_init(&d); mp_div((mp_int *)&a,(mp_int *)&b,&c,&d); mp_clear(&d); }
inline void mpz_tdiv_q(mpz_t & c,const mpz_t & a,const mpz_t & b){ mp_int d; mp_init(&d); mp_div((mp_int *)&a,(mp_int *)&b,&c,&d); mp_clear(&d); }
inline int mpz_fdiv_qr(mpz_t & c,mpz_t & d,const mpz_t & a,const mpz_t & b){ return mp_div((mp_int *)&a,(mp_int *)&b,&c,&d); }
inline int mpz_tdiv_qr(mpz_t & c,mpz_t & d,const mpz_t & a,const mpz_t & b){ return mp_div((mp_int *)&a,(mp_int *)&b,&c,&d); }
inline int mpz_sqrt(mpz_t &  a,const mpz_t & b){ return mp_sqrt((mp_int *)&b,&a);}
inline int mpz_sqr(mpz_t &  a,const mpz_t & b){ return mp_sqr((mp_int *)&b,&a);}
inline int mpz_neg(mpz_t &  a,const mpz_t & b){ return mp_neg((mp_int *)&b,&a);}
inline int mpz_abs(mpz_t &  a,const mpz_t & b){ return mp_abs((mp_int *)&b,&a);}
inline int mpz_cmp(const mpz_t &  a,const mpz_t & b){ return mp_cmp((mp_int *)&a,(mp_int *)&b);}
inline int mpz_cmp_ui(const mpz_t &  a,unsigned int B){ return mp_cmp_d((mp_int *)&a,B);}
#if defined(HP39) && defined(MP_28BIT) && UINT_MAX == 0xffffffffU
// Compare a normalized signed-magnitude integer with a 32-bit int in place.
// Use unsigned subtraction for INT_MIN; no temporary bignum, heap, or write.
inline int mpz_cmp_si(const mpz_t &a,int b){
  const bool neg=b<0;
  if ((a.sign==MP_NEG)!=neg) return neg ? MP_GT : MP_LT;
  const int dir=neg ? MP_LT : MP_GT;
  if (a.used>2) return dir;
  const unsigned mag=neg ? 0u-unsigned(b) : unsigned(b);
  const mp_digit hi=a.used==2 ? a.dp[1] : 0;
  const mp_digit lo=a.used ? a.dp[0] : 0;
  if (hi!=(mag>>28)) return hi>(mag>>28) ? dir : -dir;
  if (lo!=(mag&MP_MASK)) return lo>(mag&MP_MASK) ? dir : -dir;
  return MP_EQ;
}
#else
inline int mpz_cmp_si(const mpz_t &  a,int B){ mp_int b; int res; mp_init(&b); mpz_set_si(b,B); res=mp_cmp((mp_int *)&a,&b); mp_clear(&b); return res;}
#endif
inline int mpz_sizeinbase(const mpz_t & a,int radix){ int size; mp_radix_size((mp_int *)&a,radix,&size); return size; }
inline int mpz_get_si(const mpz_t & a){
#if defined(HP39) && defined(MP_28BIT) && __SIZEOF_INT__ == 4 && __SIZEOF_LONG__ == 4
  // Match the signed low 32 bits of the old target ABI. Never flip
  // the sign of a const operand, even briefly. This conversion also
  // avoids negating INT_MIN or narrowing an out-of-range unsigned value.
  if (!a.used) return 0;
  unsigned bits=a.dp[0];
  if (a.used>1) bits|=unsigned(a.dp[1])<<28;
  if (a.sign==MP_NEG) bits=0u-bits;
  return (bits>>31) ? -1-int(~bits) : int(bits);
#else
#if 1
  if (a.sign!=MP_NEG)
    return mp_get_int((mp_int *)&a);
  mp_int * ptr=(mp_int *)&a;
  mp_neg(ptr,ptr);
  long u=mp_get_int(ptr);
  mp_neg(ptr,ptr);
  return -u;
#else
  mp_int tmp,res;
  mp_init_set_int(&tmp,1<<16); mp_init(&res);
  mp_mul(&tmp,&tmp,&tmp);
  int neg = a.sign==MP_NEG?-1:1;
  if (neg){
    mp_copy((mp_int*)&a,&res);
    res.sign=MP_ZPOS;
    mp_mod(&res,&tmp,&res);
  }
  else
    mp_mod((mp_int *)&a,&tmp,&res);
  if (res.sign==MP_NEG)
    mp_add(&res,&tmp,&res);
  char s[16];
  mp_toradix(&res,s,10);
  mp_clear(&tmp);
  mp_clear(&res);
  return neg*strtol(s,0,10);
#endif
#endif
} // WARNING
inline unsigned mpz_get_ui(const mpz_t & a){
#if 1
  return mp_get_int((mp_int *)&a);
#else
  mp_int tmp,res;
  mp_init_set_int(&tmp,1<<16); mp_init(&res);
  mp_mul(&tmp,&tmp,&tmp);
  mp_mod((mp_int *)&a,&tmp,&res);
  if (res.sign==MP_NEG)
    mp_add(&res,&tmp,&res);
  char s[16];
  mp_toradix(&res,s,10);
  mp_clear(&tmp);
  mp_clear(&res);
  return strtol(s,0,10);
#endif
} // WARNING
inline int mpz_gcd_ui(mpz_t * c,const mpz_t & a,unsigned B){ 
  mpz_t b; mp_init_set_int(&b,B); 
  mp_mod((mp_int *)&a,&b,&b);
  int res=mpz_get_ui(b); 
  mp_clear(&b);
  return gcdint(B,res);
}
inline int mpz_set_str(mpz_t &  z,char * s,int base){return mp_read_radix(&z,s,base);}
inline int mpz_get_str(char * s,int base,const mpz_t &  z){return mp_toradix((mp_int *)&z,s,base);}
#ifdef HP39
// Convert a sign/magnitude LibTomMath integer directly to binary64.
// Keep 53 bits and round ties to even using the first discarded bit and
// all lower limbs. No decimal scratch buffer, reparsing or heap allocation.
// Dividing by 2^64 first also keeps a huge denominator finite when its
// reciprocal is a representable subnormal (see evalf_FRAC).
inline double hp39_scaled_double(const mpz_t &z,int down) {
  const int bits=mp_count_bits(const_cast<mp_int *>(&z));
  if (!bits) return 0.0;
  const bool neg=z.sign==MP_NEG;
  if (bits>1024+down)
    return neg ? -__builtin_huge_val() : __builtin_huge_val();
  const int cut=bits>53 ? bits-53 : 0;
  const int last=cut/DIGIT_BIT, shift=cut%DIGIT_BIT;
  unsigned long long mantissa=0;
  for (int i=z.used-1;i>last;--i)
    mantissa=(mantissa<<DIGIT_BIT)|z.dp[i];
  mantissa=(mantissa<<(DIGIT_BIT-shift))|(z.dp[last]>>shift);
  if (cut) {
    const int k=(cut-1)/DIGIT_BIT;
    const mp_digit half=mp_digit(1)<<((cut-1)%DIGIT_BIT);
    if (z.dp[k]&half) {
      bool round=(mantissa&1) || (z.dp[k]&(half-1));
      for (int i=0;!round && i<k;++i) round=z.dp[i]!=0;
      if (round) ++mantissa;
    }
  }
  const double value=__builtin_ldexp(double(mantissa),cut-down);
  return neg ? -value : value;
}
inline __attribute__((noinline)) double mpz_get_d(const mpz_t &z) {
  return hp39_scaled_double(z,0);
}
#else
inline double mpz_get_d(const mpz_t & z){
  if (mp_count_bits((mp_int *)&z)>1023) {
#if defined NSPIRE || defined FXCG || defined HP39
    return 1e300/1e-300;
#else
    return std::numeric_limits<double>::infinity();
#endif
  }
  char s[512]; 
  mp_toradix((mp_int *)&z,s,10);
  // dConsolePut(s); dConsolePutChar('\n');
#if 0 // def NSPIRE
  return Strtod(s,0);
#else
  return strtod(s,0);
#endif
}
#endif
inline void mpz_set_d(mpz_t & z,double d){ 
#if 1
  unsigned long long u=*(unsigned long long*)(&d);
  unsigned long long m=u & 0x000fffffffffffffULL;
  long mh=(1<<24)+(m>>28);
  long ml=m&0x0fffffff;
  u >>= 52;
  int e=u%(1<<11);
  e -= 1024+51;
  u >>= 11;
  if (u)
    mh=-mh;
  mpz_set_si(z,mh);
  mpz_mul_2exp(z,z,28);
  if (u)
    mpz_sub_ui(z,z,ml);
  else
    mpz_add_ui(z,z,ml);
  if (e>0)
    mpz_mul_2exp(z,z,e);
  if (e<0)
    mpz_tdiv_q_2exp(z,z,-e);
#else
  char ch[32];
  sprintf(ch,"%.14g",d);
  mp_read_radix(&z,ch,10);
#endif
}
inline void mpz_fac_ui(mpz_t & z,unsigned int i){
  mpz_set_ui(z,1);
  for (unsigned long int j=2;j<=i;j++){
    mpz_mul_ui(z,z,j);
  }
}
inline int mpz_invert(mpz_t & res,const mpz_t & a,const mpz_t & m){
  mp_int v, d;
  mp_init(&v); mp_init(&d);
  mp_exteuclid((mp_int *)&a,(mp_int *)&m,&res,&v,&d);
  int r=!mpz_cmp_ui(d,1);
  mp_clear(&v); mp_clear(&d);
  return r;
}

inline int mpz_probab_prime_p(const mpz_t & a,int){
  int result;
  mp_prime_is_prime((mp_int *)&a, mp_prime_rabin_miller_trials(mp_count_bits((mp_int *)&a)),&result);
  return result;
}
inline int mpz_legendre(const mpz_t & a,const mpz_t & n){
  int result;
  mp_jacobi((mp_int *)&a,(mp_int *)&n,&result);
  return result;
}
inline int mpz_jacobi(const mpz_t & a,const mpz_t & n){
  int result;
  mp_jacobi((mp_int *)&a,(mp_int *)&n,&result);
  return result;
}
inline bool mpz_perfect_square_p(const mpz_t & a){
  int res;
  mp_is_square((mp_int *)&a,&res);
  return res!=0;
}
// Read-only magnitude Hamming distance. The legacy mp_xor signature
// is (left, right, destination); neither source may be used as scratch.
inline int hpCountDigit(mp_digit v){
#if defined(MP_28BIT) && defined(__GNUC__) && __SIZEOF_INT__ == 4
  return __builtin_popcount((unsigned)v);
#else
  int n=0;
  while (v){ v &= v-1; ++n; }
  return n;
#endif
}
inline int mpz_popcount(const mpz_t &a){
  int n=0;
  for (int i=0;i<a.used;++i) n+=hpCountDigit(a.dp[i]);
  return n;
}
inline int mpz_hamdist(const mpz_t &a,const mpz_t &b){
  const mpz_t &longer=a.used>b.used?a:b;
  int i=0,n=0;
  for (;i<a.used && i<b.used;++i)
    n+=hpCountDigit(a.dp[i]^b.dp[i]);
  for (;i<longer.used;++i) n+=hpCountDigit(longer.dp[i]);
  return n;
}
#if defined(HP39) && defined(MP_28BIT) && __SIZEOF_INT__ == 4
// Match the previous mpz_set_ui conversion for a mixed small/large pair.
// The view is valid only during this read-only call and owns no heap.
inline int hp39HamdistWord(const mpz_t &a,unsigned word){
  mp_digit digits[2]={word & MP_MASK,word>>28};
  const mpz_t view={digits[1]?2:digits[0]?1:0,2,MP_ZPOS,digits};
  return mpz_hamdist(a,view);
}
#endif

#define LONGFLOAT_DOUBLE
typedef double mpf_t;
#define mpf_clear(x) 
#define mpf_init(x) 
#define mpf_init_set(x,y) x=y
#define mpf_init_set_d(x,y) x=y
#define mpf_init_set_si(x,y) x=y
#define mpf_set_z(x,y) 
#define mpf_set(x,y) x=y
inline int mpf_set_str(double & x,const char * s,int base){ if (base!=10) return 1; x=strtod(s,0); return 0; } 
#define mpf_get_d(x) x
#define mpf_add(x,y,z) x=y+z
#define mpf_sub(x,y,z) x=y-z
#define mpf_mul(x,y,z) x=y*z
#define mpf_neg(x,y) x=-y
#define mpf_ui_div(z,x,y) z=x/y
#define mpf_sqrt(x,y) x=sqrt(y)
#define mpf_sgn(x) x>0?1:-1
