#include <stdint.h>

/* 64-bit integer division */
uint64_t __udivmoddi4(uint64_t n, uint64_t d, uint64_t *rem) {
    uint64_t q = 0, r = 0;
    for (int i = 63; i >= 0; i--) {
        r = (r << 1) | ((n >> i) & 1ULL);
        if (r >= d) {
            r -= d;
            q |= (1ULL << i);
        }
    }
    if (rem) *rem = r;
    return q;
}

uint64_t __udivdi3(uint64_t n, uint64_t d) {
    return __udivmoddi4(n, d, 0);
}

int64_t __divdi3(int64_t a, int64_t b) {
    int neg = 0;
    uint64_t ua = (uint64_t)a, ub = (uint64_t)b;
    if (a < 0) { ua = -ua; neg ^= 1; }
    if (b < 0) { ub = -ub; neg ^= 1; }
    uint64_t q = __udivmoddi4(ua, ub, 0);
    return neg ? -(int64_t)q : (int64_t)q;
}

/* IEEE-754 bit helpers */
static inline uint64_t d2u(double d) { union { double d; uint64_t u; } x = { .d = d }; return x.u; }
static inline double u2d(uint64_t u) { union { double d; uint64_t u; } x = { .u = u }; return x.d; }
static inline uint32_t f2u(float f)  { union { float f; uint32_t u; } x = { .f = f }; return x.u; }
static inline float u2f(uint32_t u)  { union { float f; uint32_t u; } x = { .u = u }; return x.f; }

static int d_isnan(uint64_t u) {
    return ((u >> 52) & 0x7FF) == 0x7FF && (u & 0xFFFFFFFFFFFFFULL) != 0;
}

int __unorddf2(double a, double b) {
    return d_isnan(d2u(a)) || d_isnan(d2u(b));
}

static int d_cmp(double a, double b, int nan_ret) {
    uint64_t ua = d2u(a), ub = d2u(b);
    if (d_isnan(ua) || d_isnan(ub)) return nan_ret;
    if (((ua | ub) << 1) == 0) return 0; /* +0 == -0 */
    int sa = (int)(ua >> 63), sb = (int)(ub >> 63);
    if (sa != sb) return sa ? -1 : 1;
    if (ua == ub) return 0;
    return (ua < ub) ^ sa ? -1 : 1;
}

int __eqdf2(double a, double b) { return d_cmp(a, b, 1); }
int __nedf2(double a, double b) { return d_cmp(a, b, 1); }
int __ltdf2(double a, double b) { return d_cmp(a, b, 1); }
int __gedf2(double a, double b) { return d_cmp(a, b, -1); }

double __extendsfdf2(float a) {
    uint32_t u = f2u(a);
    uint64_t sign = ((uint64_t)(u >> 31)) << 63;
    uint32_t exp = (u >> 23) & 0xFF;
    uint32_t frac = u & 0x7FFFFF;
    if (exp == 0xFF) return u2d(sign | (0x7FFULL << 52) | ((uint64_t)frac << 29));
    if (exp == 0) {
        if (frac == 0) return u2d(sign);
        while (!(frac & 0x800000)) { frac <<= 1; exp--; }
        exp++; frac &= 0x7FFFFF;
    }
    return u2d(sign | ((uint64_t)(exp + (1023 - 127)) << 52) | ((uint64_t)frac << 29));
}

float __truncdfsf2(double a) {
    uint64_t u = d2u(a);
    uint32_t sign = (uint32_t)((u >> 32) & 0x80000000U);
    int exp = (int)((u >> 52) & 0x7FF);
    uint64_t frac = u & 0xFFFFFFFFFFFFFULL;
    if (exp == 0x7FF) return u2f(sign | 0x7F800000U | (uint32_t)(frac >> 29) | (frac ? 1U : 0U));
    if (exp == 0) return u2f(sign);
    int nexp = exp - (1023 - 127);
    if (nexp >= 255) return u2f(sign | 0x7F800000U);
    if (nexp <= 0) return u2f(sign);
    return u2f(sign | ((uint32_t)nexp << 23) | (uint32_t)(frac >> 29));
}

double __floatunsidf(uint32_t a) {
    if (a == 0) return u2d(0);
    int lz = __builtin_clz(a);
    int exp = 1023 + (31 - lz);
    uint64_t mant = ((uint64_t)a << (lz + 21)) & 0xFFFFFFFFFFFFFULL;
    return u2d(((uint64_t)exp << 52) | mant);
}

double __floatsidf(int32_t a) {
    if (a == 0) return u2d(0);
    uint64_t sign = (a < 0) ? (1ULL << 63) : 0;
    uint32_t ua = (a < 0) ? (uint32_t)(-a) : (uint32_t)a;
    return u2d(sign | d2u(__floatunsidf(ua)));
}

float __floatsisf(int32_t a) {
    return __truncdfsf2(__floatsidf(a));
}

uint32_t __fixunsdfsi(double a) {
    uint64_t u = d2u(a);
    if (u >> 63) return 0;
    int exp = (int)((u >> 52) & 0x7FF) - 1023;
    if (exp < 0) return 0;
    if (exp >= 32) return 0xFFFFFFFFU;
    uint64_t mant = (u & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    if (exp >= 52) return (uint32_t)(mant << (exp - 52));
    return (uint32_t)(mant >> (52 - exp));
}

int32_t __fixdfsi(double a) {
    uint64_t u = d2u(a);
    int sign = (int)(u >> 63);
    int exp = (int)((u >> 52) & 0x7FF) - 1023;
    if (exp < 0) return 0;
    if (exp >= 31) return sign ? (int32_t)0x80000000 : 0x7FFFFFFF;
    uint64_t mant = (u & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    int32_t r = (int32_t)(mant >> (52 - exp));
    return sign ? -r : r;
}

int32_t __fixsfsi(float a) {
    return __fixdfsi(__extendsfdf2(a));
}

double __adddf3(double a, double b) {
    uint64_t ua = d2u(a), ub = d2u(b);
    if ((ua << 1) == 0) return b;
    if ((ub << 1) == 0) return a;
    int sa = (int)(ua >> 63), sb = (int)(ub >> 63);
    int ea = (int)((ua >> 52) & 0x7FF), eb = (int)((ub >> 52) & 0x7FF);
    if (ea == 0x7FF) return a;
    if (eb == 0x7FF) return b;
    uint64_t ma = ((ua & 0xFFFFFFFFFFFFFULL) | (ea ? (1ULL << 52) : 0)) << 3;
    uint64_t mb = ((ub & 0xFFFFFFFFFFFFFULL) | (eb ? (1ULL << 52) : 0)) << 3;
    if (ea < eb) {
        int diff = eb - ea;
        ma = (diff >= 60) ? 0 : (ma >> diff);
        ea = eb;
    } else if (eb < ea) {
        int diff = ea - eb;
        mb = (diff >= 60) ? 0 : (mb >> diff);
    }
    uint64_t mr;
    int sr = sa;
    if (sa == sb) {
        mr = ma + mb;
    } else if (ma >= mb) {
        mr = ma - mb;
    } else {
        mr = mb - ma;
        sr = sb;
    }
    if (mr == 0) return u2d(0);
    while (mr >= (1ULL << 56)) { mr >>= 1; ea++; }
    while (mr < (1ULL << 55) && ea > 0) { mr <<= 1; ea--; }
    if (ea >= 0x7FF) return u2d(((uint64_t)sr << 63) | (0x7FFULL << 52));
    uint64_t frac = (mr >> 3) & 0xFFFFFFFFFFFFFULL;
    return u2d(((uint64_t)sr << 63) | ((uint64_t)ea << 52) | frac);
}

double __subdf3(double a, double b) {
    return __adddf3(a, u2d(d2u(b) ^ (1ULL << 63)));
}

double __muldf3(double a, double b) {
    uint64_t ua = d2u(a), ub = d2u(b);
    uint64_t sr = (ua ^ ub) & (1ULL << 63);
    int ea = (int)((ua >> 52) & 0x7FF), eb = (int)((ub >> 52) & 0x7FF);
    if (ea == 0 || eb == 0) return u2d(sr);
    if (ea == 0x7FF || eb == 0x7FF) return u2d(sr | (0x7FFULL << 52));
    uint64_t ma = (ua & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    uint64_t mb = (ub & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    uint64_t a_lo = ma & 0xFFFFFFFFULL, a_hi = ma >> 32;
    uint64_t b_lo = mb & 0xFFFFFFFFULL, b_hi = mb >> 32;
    uint64_t p0 = a_lo * b_lo;
    uint64_t p1 = a_lo * b_hi + (p0 >> 32);
    uint64_t p2 = a_hi * b_lo + (p1 & 0xFFFFFFFFULL);
    uint64_t hi = a_hi * b_hi + (p1 >> 32) + (p2 >> 32);
    uint64_t lo = (p2 << 32) | (p0 & 0xFFFFFFFFULL);
    /* 106-bit product is in (hi << 64) | lo; bit 105 is bit 41 of hi, bit 52 is bit 52 of lo */
    int er = ea + eb - 1023;
    uint64_t mr;
    if (hi & (1ULL << 41)) {
        mr = (hi << 11) | (lo >> 53);
        er++;
    } else {
        mr = (hi << 12) | (lo >> 52);
    }
    if (er <= 0) return u2d(sr);
    if (er >= 0x7FF) return u2d(sr | (0x7FFULL << 52));
    return u2d(sr | ((uint64_t)er << 52) | (mr & 0xFFFFFFFFFFFFFULL));
}

double __divdf3(double a, double b) {
    uint64_t ua = d2u(a), ub = d2u(b);
    uint64_t sr = (ua ^ ub) & (1ULL << 63);
    int ea = (int)((ua >> 52) & 0x7FF), eb = (int)((ub >> 52) & 0x7FF);
    if (eb == 0) return u2d(sr | (0x7FFULL << 52));
    if (ea == 0) return u2d(sr);
    uint64_t ma = (ua & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    uint64_t mb = (ub & 0xFFFFFFFFFFFFFULL) | (1ULL << 52);
    int er = ea - eb + 1023;
    if (ma < mb) { ma <<= 1; er--; }
    uint64_t mr = 0;
    for (int i = 52; i >= 0; i--) {
        if (ma >= mb) {
            ma -= mb;
            mr |= (1ULL << i);
        }
        ma <<= 1;
    }
    if (er <= 0) return u2d(sr);
    if (er >= 0x7FF) return u2d(sr | (0x7FFULL << 52));
    return u2d(sr | ((uint64_t)er << 52) | (mr & 0xFFFFFFFFFFFFFULL));
}

float __addsf3(float a, float b) { return __truncdfsf2(__adddf3(__extendsfdf2(a), __extendsfdf2(b))); }
float __mulsf3(float a, float b) { return __truncdfsf2(__muldf3(__extendsfdf2(a), __extendsfdf2(b))); }
float __divsf3(float a, float b) { return __truncdfsf2(__divdf3(__extendsfdf2(a), __extendsfdf2(b))); }
