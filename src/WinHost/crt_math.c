// The math library beyond the layer's: C99's rounding, scaling and classification functions, the single-precision names, and what Microsoft's headers call for their isnan and signbit macros
#include "host.h"
#include "crt.h"

double sin(double x);
double cos(double x);
double tan(double x);
double asin(double x);
double acos(double x);
double atan(double x);
double atan2(double y, double x);
double exp(double x);
double log(double x);
double log2(double x);
double log10(double x);
double pow(double x, double y);
double sqrt(double x);
double fmod(double x, double y);
double sinh(double x);
double cosh(double x);
double tanh(double x);
double asinh(double x);
double acosh(double x);
double atanh(double x);
double cbrt(double x);
double modf(double x, double* integral);
double floor(double x);
double ceil(double x);

#define PhxSignBit 0x8000000000000000ULL
#define PhxExponentMask 0x7FF0000000000000ULL
#define PhxQuietNan 0x7FF8000000000000ULL
#define FP_INFINITE 1
#define FP_NAN 2
#define FP_NORMAL (-1)
#define FP_SUBNORMAL (-2)
#define FP_ZERO 0

static unsigned __int64 PhxBits(double x)
{
	union { double Value; unsigned __int64 Bits; } both;
	both.Value = x;
	return both.Bits;
}

static double PhxFromBits(unsigned __int64 bits)
{
	union { double Value; unsigned __int64 Bits; } both;
	both.Bits = bits;
	return both.Value;
}

static BOOL PhxNan(double x)
{
	return x != x;
}

static BOOL PhxInfinite(double x)
{
	return (PhxBits(x) & ~PhxSignBit) == PhxExponentMask;
}

#pragma function(fabs, lrint, fma, _hypot, _dclass, _fdclass, _ldclass, _dtest, _fdtest, _ldtest, _hypotf, lrintf, fmaf, log2f)
double fabs(double x)
{
	return PhxFromBits(PhxBits(x) & ~PhxSignBit);
}

PHXAPI double copysign(double x, double sign)
{
	return PhxFromBits((PhxBits(x) & ~PhxSignBit) | (PhxBits(sign) & PhxSignBit));
}

PHXAPI double _copysign(double x, double sign)
{
	return copysign(x, sign);
}

PHXAPI double _chgsign(double x)
{
	return PhxFromBits(PhxBits(x) ^ PhxSignBit);
}

PHXAPI double trunc(double x)
{
	unsigned __int64 bits = PhxBits(x);
	int exponent = (int)((bits >> 52) & 0x7FF) - 1023;
	if (exponent >= 52)
		return x;
	if (exponent < 0)
		return PhxFromBits(bits & PhxSignBit);
	return PhxFromBits(bits & ~((1ULL << (52 - exponent)) - 1));
}

// Halves go away from zero
PHXAPI double round(double x)
{
	double whole = trunc(x);
	return fabs(x - whole) >= 0.5 ? whole + copysign(1.0, x) : whole;
}

// Halves go to even, the rounding mode programs start in: adding and subtracting 2^52 leaves no fraction bits
PHXAPI double rint(double x)
{
	if (PhxNan(x) || fabs(x) >= 4503599627370496.0)
		return x;
	volatile double shifted = fabs(x) + 4503599627370496.0;
	return copysign(shifted - 4503599627370496.0, x);
}

PHXAPI double nearbyint(double x)
{
	return rint(x);
}

long lrint(double x)
{
	return (long)rint(x);
}

PHXAPI __int64 llrint(double x)
{
	return (__int64)rint(x);
}

PHXAPI long lround(double x)
{
	return (long)round(x);
}

PHXAPI __int64 llround(double x)
{
	return (__int64)round(x);
}

// x * 2^power in at most three multiplications, each by a power of two, so only the last can round
PHXAPI double scalbn(double x, int power)
{
	if (power > 1023)
	{
		x *= PhxFromBits(0x7FE0000000000000ULL);
		power -= 1023;
		if (power > 1023)
		{
			x *= PhxFromBits(0x7FE0000000000000ULL);
			power = power - 1023 > 1023 ? 1023 : power - 1023;
		}
	}
	else if (power < -1022)
	{
		x *= PhxFromBits(0x0360000000000000ULL);
		power += 969;
		if (power < -1022)
		{
			x *= PhxFromBits(0x0360000000000000ULL);
			power = power + 969 < -1022 ? -1022 : power + 969;
		}
	}
	return x * PhxFromBits((unsigned __int64)(0x3FF + power) << 52);
}

PHXAPI double scalbln(double x, long power)
{
	return scalbn(x, power);
}

PHXAPI double ldexp(double x, int power)
{
	return scalbn(x, power);
}

PHXAPI double _scalb(double x, long power)
{
	return scalbn(x, power);
}

// The fraction in [0.5, 1) and the power of two that goes with it
PHXAPI double frexp(double x, int* power)
{
	unsigned __int64 bits = PhxBits(x);
	int exponent = (int)((bits >> 52) & 0x7FF);
	*power = 0;
	if (exponent == 0x7FF || (bits & ~PhxSignBit) == 0)
		return x;
	if (exponent == 0)
	{
		bits = PhxBits(x * 18446744073709551616.0);
		exponent = (int)((bits >> 52) & 0x7FF) - 64;
	}
	*power = exponent - 1022;
	return PhxFromBits((bits & ~PhxExponentMask) | 0x3FE0000000000000ULL);
}

PHXAPI int ilogb(double x)
{
	int power;
	if ((PhxBits(x) & ~PhxSignBit) == 0)
		return (int)0x80000000;
	if (PhxNan(x) || PhxInfinite(x))
		return 0x7FFFFFFF;
	frexp(x, &power);
	return power - 1;
}

PHXAPI double logb(double x)
{
	if ((PhxBits(x) & ~PhxSignBit) == 0)
		return PhxFromBits(PhxExponentMask | PhxSignBit);
	if (PhxNan(x) || PhxInfinite(x))
		return x * x;
	return (double)ilogb(x);
}

PHXAPI double _logb(double x)
{
	return logb(x);
}

PHXAPI double fmax(double x, double y)
{
	if (PhxNan(x))
		return y;
	if (PhxNan(y))
		return x;
	return x > y || (x == y && (PhxBits(y) & PhxSignBit) != 0) ? x : y;
}

PHXAPI double fmin(double x, double y)
{
	if (PhxNan(x))
		return y;
	if (PhxNan(y))
		return x;
	return x < y || (x == y && (PhxBits(x) & PhxSignBit) != 0) ? x : y;
}

PHXAPI double fdim(double x, double y)
{
	if (PhxNan(x) || PhxNan(y))
		return x + y;
	return x > y ? x - y : 0.0;
}

// Not fused: the product is rounded before the sum
double fma(double x, double y, double z)
{
	return x * y + z;
}

// x minus the nearest multiple of y, ties to the even multiple; every step is exact
PHXAPI double remainder(double x, double y)
{
	double magnitude = fabs(y);
	if (PhxNan(x) || PhxNan(y) || PhxInfinite(x) || magnitude == 0.0)
		return PhxFromBits(PhxQuietNan);
	if (PhxInfinite(y))
		return x;
	double rest = magnitude < 8.9e307 ? fmod(fabs(x), 2 * magnitude) : fabs(x);
	double half = 0.5 * magnitude;
	if (rest > half)
	{
		rest -= magnitude;
		if (rest >= half)
			rest -= magnitude;
	}
	return (PhxBits(x) & PhxSignBit) != 0 ? -rest : rest;
}

PHXAPI double remquo(double x, double y, int* quotient)
{
	double rest = remainder(x, y);
	double count = y != 0.0 ? rint((x - rest) / y) : 0.0;
	*quotient = (int)((__int64)fmod(fabs(count), 2147483648.0) * (count < 0 ? -1 : 1));
	return rest;
}

PHXAPI double nan(const char* tag)
{
	(void)tag;
	return PhxFromBits(PhxQuietNan);
}

PHXAPI double nextafter(double x, double toward)
{
	unsigned __int64 bits = PhxBits(x);
	if (PhxNan(x) || PhxNan(toward))
		return x + toward;
	if (x == toward)
		return toward;
	if ((bits & ~PhxSignBit) == 0)
		return PhxFromBits((PhxBits(toward) & PhxSignBit) | 1);
	return PhxFromBits((x < toward) == ((bits & PhxSignBit) == 0) ? bits + 1 : bits - 1);
}

PHXAPI double nexttoward(double x, double toward)
{
	return nextafter(x, toward);
}

PHXAPI double _nextafter(double x, double toward)
{
	return nextafter(x, toward);
}

// Scaled by the larger so the squares cannot overflow
PHXAPI double hypot(double x, double y)
{
	double large = fabs(x);
	double small = fabs(y);
	if (PhxInfinite(x) || PhxInfinite(y))
		return PhxFromBits(PhxExponentMask);
	if (large < small)
	{
		double swap = large;
		large = small;
		small = swap;
	}
	if (large == 0.0 || PhxNan(large) || PhxNan(small))
		return large + small;
	double ratio = small / large;
	return large * sqrt(1.0 + ratio * ratio);
}

double _hypot(double x, double y)
{
	return hypot(x, y);
}

PHXAPI double exp2(double x)
{
	return pow(2.0, x);
}

// Kahan's corrections keep the digits a plain exp(x) - 1 and log(1 + x) lose near zero
PHXAPI double expm1(double x)
{
	double power = exp(x);
	if (power == 1.0)
		return x;
	if (power - 1.0 == -1.0 || PhxInfinite(power) || fabs(x) > 1.0)
		return power - 1.0;
	return (power - 1.0) * x / log(power);
}

PHXAPI double log1p(double x)
{
	double sum = 1.0 + x;
	if (sum == 1.0)
		return x;
	if (PhxInfinite(sum) || PhxNan(sum) || sum <= 0.0)
		return log(sum);
	return log(sum) * x / (sum - 1.0);
}

// What the headers' fpclassify, isnan, isinf and signbit are made of
short _dclass(double x)
{
	unsigned __int64 bits = PhxBits(x) & ~PhxSignBit;
	if (bits == 0)
		return FP_ZERO;
	if (bits < 0x0010000000000000ULL)
		return FP_SUBNORMAL;
	if (bits < PhxExponentMask)
		return FP_NORMAL;
	return bits == PhxExponentMask ? FP_INFINITE : FP_NAN;
}

short _fdclass(float x)
{
	return _dclass(x);
}

short _ldclass(double x)
{
	return _dclass(x);
}

short _dtest(double* x)
{
	return _dclass(*x);
}

short _fdtest(float* x)
{
	return _dclass(*x);
}

short _ldtest(double* x)
{
	return _dclass(*x);
}

PHXAPI int _dsign(double x)
{
	return (PhxBits(x) & PhxSignBit) != 0 ? 0x8000 : 0;
}

PHXAPI int _fdsign(float x)
{
	return _dsign(x);
}

PHXAPI int _ldsign(double x)
{
	return _dsign(x);
}

// Less 1, equal 2, greater 4, and nothing when either is a NaN
PHXAPI int _dpcomp(double x, double y)
{
	if (PhxNan(x) || PhxNan(y))
		return 0;
	return x < y ? 1 : x == y ? 2 : 4;
}

PHXAPI int _fdpcomp(float x, float y)
{
	return _dpcomp(x, y);
}

PHXAPI int _ldpcomp(double x, double y)
{
	return _dpcomp(x, y);
}

PHXAPI int _finite(double x)
{
	return (PhxBits(x) & PhxExponentMask) != PhxExponentMask;
}

PHXAPI int _isnan(double x)
{
	return PhxNan(x);
}

PHXAPI int _finitef(float x)
{
	return _finite(x);
}

PHXAPI int _isnanf(float x)
{
	return PhxNan(x);
}

PHXAPI int _fpclass(double x)
{
	BOOL negative = (PhxBits(x) & PhxSignBit) != 0;
	switch (_dclass(x))
	{
	case FP_NAN:
		return (PhxBits(x) & 0x0008000000000000ULL) != 0 ? 2 : 1;
	case FP_INFINITE:
		return negative ? 4 : 0x200;
	case FP_ZERO:
		return negative ? 0x20 : 0x40;
	case FP_SUBNORMAL:
		return negative ? 0x10 : 0x80;
	default:
		return negative ? 8 : 0x100;
	}
}

#pragma function(asinf, atanf, atan2f, expf, logf, log10f, powf, sinhf, coshf, tanhf)
#define PHX_FLOAT_1(name, call) PHXAPI float name(float x) { return (float)call(x); }
#define PHX_FLOAT_2(name, call) PHXAPI float name(float x, float y) { return (float)call(x, y); }
#define PHX_INTRINSIC_1(name, call) float name(float x) { return (float)call(x); }
#define PHX_INTRINSIC_2(name, call) float name(float x, float y) { return (float)call(x, y); }

PHX_FLOAT_1(fabsf, fabs)
PHX_INTRINSIC_1(asinf, asin)
PHX_INTRINSIC_1(atanf, atan)
PHX_INTRINSIC_2(atan2f, atan2)
PHX_INTRINSIC_1(expf, exp)
PHX_FLOAT_1(exp2f, exp2)
PHX_FLOAT_1(expm1f, expm1)
PHX_INTRINSIC_1(logf, log)
PHX_INTRINSIC_1(log2f, log2)
PHX_INTRINSIC_1(log10f, log10)
PHX_FLOAT_1(log1pf, log1p)
PHX_INTRINSIC_2(powf, pow)
PHX_INTRINSIC_1(sinhf, sinh)
PHX_INTRINSIC_1(coshf, cosh)
PHX_INTRINSIC_1(tanhf, tanh)
PHX_FLOAT_1(asinhf, asinh)
PHX_FLOAT_1(acoshf, acosh)
PHX_FLOAT_1(atanhf, atanh)
PHX_FLOAT_1(cbrtf, cbrt)
PHX_FLOAT_1(truncf, trunc)
PHX_FLOAT_1(rintf, rint)
PHX_FLOAT_1(nearbyintf, rint)
PHX_FLOAT_1(logbf, logb)
PHX_FLOAT_2(copysignf, copysign)
PHX_FLOAT_2(fmaxf, fmax)
PHX_FLOAT_2(fminf, fmin)
PHX_FLOAT_2(fdimf, fdim)
PHX_FLOAT_2(hypotf, hypot)
PHX_INTRINSIC_2(_hypotf, hypot)
PHX_FLOAT_2(remainderf, remainder)

// A float's halfway cases are exact in a double, so rounding there and narrowing is rounding once
PHXAPI float roundf(float x)
{
	return (float)round(x);
}

PHXAPI long lroundf(float x)
{
	return (long)round(x);
}

PHXAPI __int64 llroundf(float x)
{
	return (__int64)round(x);
}

long lrintf(float x)
{
	return (long)rint(x);
}

PHXAPI __int64 llrintf(float x)
{
	return (__int64)rint(x);
}

PHXAPI float scalbnf(float x, int power)
{
	return (float)scalbn(x, power);
}

PHXAPI float ldexpf(float x, int power)
{
	return (float)scalbn(x, power);
}

PHXAPI float frexpf(float x, int* power)
{
	return (float)frexp(x, power);
}

PHXAPI int ilogbf(float x)
{
	return ilogb(x);
}

PHXAPI float modff(float x, float* integral)
{
	double whole;
	float fraction = (float)modf(x, &whole);
	*integral = (float)whole;
	return fraction;
}

float fmaf(float x, float y, float z)
{
	return (float)((double)x * y + z);
}

PHXAPI float nanf(const char* tag)
{
	(void)tag;
	return (float)PhxFromBits(PhxQuietNan);
}

PHXAPI float nextafterf(float x, float toward)
{
	union { float Value; DWORD Bits; } both;
	both.Value = x;
	if (x != x || toward != toward)
		return x + toward;
	if (x == toward)
		return toward;
	if ((both.Bits & 0x7FFFFFFF) == 0)
		both.Bits = (toward < 0 ? 0x80000000 : 0) | 1;
	else
		both.Bits += (x < toward) == ((both.Bits & 0x80000000) == 0) ? 1 : (DWORD)-1;
	return both.Value;
}
