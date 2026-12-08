// Numbers from text and back for programs: the strto and ato families for narrow and wide strings, with floating point rounded correctly from any number of digits, and the itoa family
#include "host.h"
#include "crt.h"

#define PhxBigLimbs 128
#define PhxMaxDigits 800

typedef struct
{
	DWORD Limbs[PhxBigLimbs];
	int Count;
} PhxBig;

static BOOL PhxIsBlank(int c)
{
	return c == ' ' || (c >= '\t' && c <= '\r');
}

static int PhxDigitValue(int c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 10;
	return 99;
}

// The magnitude of an integer in any base, with C's prefixes; end is left at the text's start when there were no digits
static unsigned __int64 PhxParseInteger(const char* text, char** end, int base, BOOL* negative, BOOL* overflow)
{
	const char* at = text;
	unsigned __int64 value = 0;
	BOOL any = FALSE;
	*negative = FALSE;
	*overflow = FALSE;
	if (end != NULL)
		*end = (char*)text;
	if (base != 0 && (base < 2 || base > 36))
	{
		errno = EINVAL;
		return 0;
	}
	while (PhxIsBlank((BYTE)*at))
		at++;
	if (*at == '+' || *at == '-')
		*negative = *at++ == '-';
	if ((base == 0 || base == 16) && at[0] == '0' && (at[1] == 'x' || at[1] == 'X') && PhxDigitValue(at[2]) < 16)
	{
		at += 2;
		base = 16;
	}
	else if (base == 0)
	{
		base = at[0] == '0' ? 8 : 10;
	}
	for (;; at++)
	{
		int digit = PhxDigitValue(*at);
		if (digit >= base)
			break;
		any = TRUE;
		if (value > (~0ULL - (unsigned)digit) / (unsigned)base)
			*overflow = TRUE;
		else
			value = value * (unsigned)base + (unsigned)digit;
	}
	if (end != NULL && any)
		*end = (char*)at;
	return value;
}

PHXAPI __int64 strtoll(const char* text, char** end, int base)
{
	BOOL negative;
	BOOL overflow;
	unsigned __int64 value = PhxParseInteger(text, end, base, &negative, &overflow);
	if (overflow || value > (negative ? 0x8000000000000000ULL : 0x7FFFFFFFFFFFFFFFULL))
	{
		errno = ERANGE;
		return negative ? (__int64)0x8000000000000000ULL : 0x7FFFFFFFFFFFFFFFLL;
	}
	return negative ? (__int64)(0 - value) : (__int64)value;
}

PHXAPI long strtol(const char* text, char** end, int base)
{
	BOOL negative;
	BOOL overflow;
	unsigned __int64 value = PhxParseInteger(text, end, base, &negative, &overflow);
	if (overflow || value > (negative ? 0x80000000ULL : 0x7FFFFFFFULL))
	{
		errno = ERANGE;
		return negative ? (long)0x80000000 : 0x7FFFFFFF;
	}
	return negative ? (long)(0 - value) : (long)value;
}

// A minus sign negates in the unsigned type, as C says; only a magnitude past the type's range is an error
unsigned __int64 strtoull(const char* text, char** end, int base)
{
	BOOL negative;
	BOOL overflow;
	unsigned __int64 value = PhxParseInteger(text, end, base, &negative, &overflow);
	if (overflow)
	{
		errno = ERANGE;
		return ~0ULL;
	}
	return negative ? 0 - value : value;
}

unsigned long strtoul(const char* text, char** end, int base)
{
	BOOL negative;
	BOOL overflow;
	unsigned __int64 value = PhxParseInteger(text, end, base, &negative, &overflow);
	if (overflow || value > 0xFFFFFFFFULL)
	{
		errno = ERANGE;
		return 0xFFFFFFFF;
	}
	return negative ? 0 - (unsigned long)value : (unsigned long)value;
}

PHXAPI __int64 _strtoi64(const char* text, char** end, int base)
{
	return strtoll(text, end, base);
}

PHXAPI unsigned __int64 _strtoui64(const char* text, char** end, int base)
{
	return strtoull(text, end, base);
}

PHXAPI __int64 strtoimax(const char* text, char** end, int base)
{
	return strtoll(text, end, base);
}

PHXAPI unsigned __int64 strtoumax(const char* text, char** end, int base)
{
	return strtoull(text, end, base);
}

PHXAPI int atoi(const char* text)
{
	return (int)strtol(text, NULL, 10);
}

PHXAPI __int64 atoll(const char* text)
{
	return strtoll(text, NULL, 10);
}

PHXAPI __int64 _atoi64(const char* text)
{
	return strtoll(text, NULL, 10);
}

static void PhxBigSet(PhxBig* big, DWORD value)
{
	big->Limbs[0] = value;
	big->Count = value != 0 ? 1 : 0;
}

static void PhxBigMultiplyAdd(PhxBig* big, DWORD factor, DWORD addend)
{
	unsigned __int64 carry = addend;
	for (int i = 0; i < big->Count; i++)
	{
		carry += (unsigned __int64)big->Limbs[i] * factor;
		big->Limbs[i] = (DWORD)carry;
		carry >>= 32;
	}
	if (carry != 0 && big->Count < PhxBigLimbs)
		big->Limbs[big->Count++] = (DWORD)carry;
}

static void PhxBigPowerOfTen(PhxBig* big, int power)
{
	for (; power >= 9; power -= 9)
		PhxBigMultiplyAdd(big, 1000000000, 0);
	for (; power > 0; power--)
		PhxBigMultiplyAdd(big, 10, 0);
}

static int PhxBigBits(const PhxBig* big)
{
	if (big->Count == 0)
		return 0;
	unsigned long top;
	_BitScanReverse64(&top, big->Limbs[big->Count - 1]);
	return (big->Count - 1) * 32 + (int)top + 1;
}

static void PhxBigShiftLeft(PhxBig* big, int bits)
{
	int limbs = bits / 32;
	int rest = bits % 32;
	if (big->Count == 0 || bits == 0)
		return;
	int count = big->Count + limbs + 1;
	if (count > PhxBigLimbs)
		count = PhxBigLimbs;
	for (int i = count - 1; i >= 0; i--)
	{
		int from = i - limbs;
		unsigned __int64 pair = from >= 0 && from < big->Count ? (unsigned __int64)big->Limbs[from] << 32 : 0;
		if (from - 1 >= 0 && from - 1 < big->Count)
			pair |= big->Limbs[from - 1];
		big->Limbs[i] = (DWORD)(pair >> (32 - rest));
	}
	while (count > 0 && big->Limbs[count - 1] == 0)
		count--;
	big->Count = count;
}

static int PhxBigCompare(const PhxBig* left, const PhxBig* right)
{
	if (left->Count != right->Count)
		return left->Count > right->Count ? 1 : -1;
	for (int i = left->Count - 1; i >= 0; i--)
	{
		if (left->Limbs[i] != right->Limbs[i])
			return left->Limbs[i] > right->Limbs[i] ? 1 : -1;
	}
	return 0;
}

static void PhxBigSubtract(PhxBig* big, const PhxBig* amount)
{
	__int64 borrow = 0;
	for (int i = 0; i < big->Count; i++)
	{
		__int64 difference = (__int64)big->Limbs[i] - (i < amount->Count ? amount->Limbs[i] : 0) + borrow;
		big->Limbs[i] = (DWORD)difference;
		borrow = difference < 0 ? -1 : 0;
	}
	while (big->Count > 0 && big->Limbs[big->Count - 1] == 0)
		big->Count--;
}

// A value quotient * 2^(exponent - 63), the quotient's top bit set, rounded to nearest even into a double's or a float's bits; sticky says more nonzero bits lay below
static unsigned __int64 PhxRoundBinary(unsigned __int64 quotient, int exponent, BOOL sticky, BOOL single, BOOL* range)
{
	int mantissaBits = single ? 24 : 53;
	int minimum = single ? -126 : -1022;
	int bias = single ? 127 : 1023;
	unsigned __int64 infinity = single ? 0x7F800000ULL : 0x7FF0000000000000ULL;
	int keep = exponent < minimum ? mantissaBits - (minimum - exponent) : mantissaBits;
	if (keep < 0)
	{
		*range = TRUE;
		return 0;
	}
	int drop = 64 - keep;
	unsigned __int64 mantissa = keep == 0 ? 0 : quotient >> drop;
	BOOL half = ((quotient >> (drop - 1)) & 1) != 0;
	BOOL rest = sticky || (drop > 1 && (quotient & ((1ULL << (drop - 1)) - 1)) != 0);
	if (half && (rest || (mantissa & 1) != 0))
		mantissa++;
	unsigned __int64 bits = exponent < minimum ? mantissa : ((unsigned __int64)(exponent + bias) << (mantissaBits - 1)) + (mantissa - (1ULL << (mantissaBits - 1)));
	if (bits >= infinity)
	{
		*range = TRUE;
		return infinity;
	}
	if (bits == 0)
		*range = TRUE;
	return bits;
}

// digits * 10^exponent10 exactly: numerator and denominator as big integers, aligned so the quotient is in [1, 2), then 64 quotient bits by subtraction
static unsigned __int64 PhxDecimalToBits(const BYTE* digits, int count, int exponent10, BOOL sticky, BOOL single, BOOL* range)
{
	if (count == 0)
		return 0;
	if (count + exponent10 > 310 || count + exponent10 < -340)
	{
		*range = TRUE;
		return count + exponent10 > 0 ? (single ? 0x7F800000ULL : 0x7FF0000000000000ULL) : 0;
	}
	PhxBig numerator;
	PhxBig denominator;
	PhxBigSet(&numerator, 0);
	for (int i = 0; i < count; i++)
	{
		if (numerator.Count == 0)
			PhxBigSet(&numerator, digits[i]);
		else
			PhxBigMultiplyAdd(&numerator, 10, digits[i]);
	}
	PhxBigSet(&denominator, 1);
	if (exponent10 > 0)
		PhxBigPowerOfTen(&numerator, exponent10);
	else
		PhxBigPowerOfTen(&denominator, -exponent10);
	int shift = PhxBigBits(&numerator) - PhxBigBits(&denominator);
	if (shift > 0)
		PhxBigShiftLeft(&denominator, shift);
	else
		PhxBigShiftLeft(&numerator, -shift);
	if (PhxBigCompare(&numerator, &denominator) < 0)
	{
		PhxBigShiftLeft(&numerator, 1);
		shift--;
	}
	unsigned __int64 quotient = 0;
	for (int i = 0; i < 64; i++)
	{
		quotient <<= 1;
		if (PhxBigCompare(&numerator, &denominator) >= 0)
		{
			PhxBigSubtract(&numerator, &denominator);
			quotient |= 1;
		}
		PhxBigShiftLeft(&numerator, 1);
	}
	return PhxRoundBinary(quotient, shift, sticky || numerator.Count != 0, single, range);
}

static BOOL PhxMatchWord(const char* at, const char* word)
{
	for (; *word != 0; at++, word++)
	{
		if ((*at | 0x20) != *word)
			return FALSE;
	}
	return TRUE;
}

// A hexadecimal significand and a binary exponent: 0x1.8p3
static unsigned __int64 PhxParseHexFloat(const char* at, char** end, BOOL single, BOOL* range)
{
	unsigned __int64 quotient = 0;
	BOOL sticky = FALSE;
	BOOL any = FALSE;
	BOOL point = FALSE;
	int exponent = 0;
	for (;; at++)
	{
		int digit = PhxDigitValue(*at);
		if (*at == '.' && !point)
		{
			point = TRUE;
			continue;
		}
		if (digit >= 16)
			break;
		any = TRUE;
		if ((quotient >> 60) == 0)
		{
			quotient = (quotient << 4) | (unsigned)digit;
			exponent -= point ? 4 : 0;
		}
		else
		{
			sticky |= digit != 0;
			exponent += point ? 0 : 4;
		}
	}
	if (!any)
		return 0;
	*end = (char*)at;
	if ((*at == 'p' || *at == 'P') && (PhxDigitValue(at[1]) < 10 || ((at[1] == '+' || at[1] == '-') && PhxDigitValue(at[2]) < 10)))
	{
		BOOL negative = at[1] == '-';
		int power = 0;
		for (at += PhxDigitValue(at[1]) < 10 ? 1 : 2; PhxDigitValue(*at) < 10; at++)
			power = power < 100000 ? power * 10 + (*at - '0') : power;
		exponent += negative ? -power : power;
		*end = (char*)at;
	}
	if (quotient == 0)
		return 0;
	unsigned long top;
	_BitScanReverse64(&top, quotient);
	quotient <<= 63 - top;
	exponent += (int)top;
	if (exponent > 2000 || exponent < -2000)
	{
		*range = TRUE;
		return exponent > 0 ? (single ? 0x7F800000ULL : 0x7FF0000000000000ULL) : 0;
	}
	return PhxRoundBinary(quotient, exponent, sticky, single, range);
}

// The bits of the nearest double or float to the number at the start of the text, with the sign applied; end is left at the start when there is no number
static unsigned __int64 PhxParseFloat(const char* text, char** end, BOOL single)
{
	const char* at = text;
	unsigned __int64 sign = 0;
	unsigned __int64 bits = 0;
	BOOL range = FALSE;
	char* stop = (char*)text;
	while (PhxIsBlank((BYTE)*at))
		at++;
	if (*at == '+' || *at == '-')
		sign = *at++ == '-' ? (single ? 0x80000000ULL : 0x8000000000000000ULL) : 0;
	if (PhxMatchWord(at, "inf"))
	{
		stop = (char*)at + (PhxMatchWord(at, "infinity") ? 8 : 3);
		bits = single ? 0x7F800000ULL : 0x7FF0000000000000ULL;
	}
	else if (PhxMatchWord(at, "nan"))
	{
		stop = (char*)at + 3;
		const char* close = stop;
		if (*close == '(')
		{
			for (close++; PhxDigitValue(*close) < 36 || *close == '_'; close++)
			{
			}
			if (*close == ')')
				stop = (char*)close + 1;
		}
		bits = single ? 0x7FC00000ULL : 0x7FF8000000000000ULL;
	}
	else if (at[0] == '0' && (at[1] == 'x' || at[1] == 'X'))
	{
		stop = (char*)at + 1;
		bits = PhxParseHexFloat(at + 2, &stop, single, &range);
	}
	else
	{
		BYTE* digits = (BYTE*)malloc(PhxMaxDigits);
		int count = 0;
		int exponent10 = 0;
		BOOL sticky = FALSE;
		BOOL point = FALSE;
		BOOL any = FALSE;
		for (;; at++)
		{
			if (*at == '.' && !point)
			{
				point = TRUE;
				continue;
			}
			if (*at < '0' || *at > '9')
				break;
			any = TRUE;
			if (count == 0 && *at == '0')
			{
				exponent10 -= point ? 1 : 0;
			}
			else if (count < PhxMaxDigits)
			{
				digits[count++] = (BYTE)(*at - '0');
				exponent10 -= point ? 1 : 0;
			}
			else
			{
				sticky |= *at != '0';
				exponent10 += point ? 0 : 1;
			}
		}
		if (any)
		{
			stop = (char*)at;
			if ((*at == 'e' || *at == 'E') && (PhxDigitValue(at[1]) < 10 || ((at[1] == '+' || at[1] == '-') && PhxDigitValue(at[2]) < 10)))
			{
				BOOL negative = at[1] == '-';
				int power = 0;
				for (at += PhxDigitValue(at[1]) < 10 ? 1 : 2; PhxDigitValue(*at) < 10; at++)
					power = power < 100000 ? power * 10 + (*at - '0') : power;
				exponent10 += negative ? -power : power;
				stop = (char*)at;
			}
			while (count > 0 && digits[count - 1] == 0)
			{
				count--;
				exponent10++;
			}
			bits = PhxDecimalToBits(digits, count, exponent10, sticky, single, &range);
		}
		free(digits);
	}
	if (range)
		errno = ERANGE;
	if (end != NULL)
		*end = stop;
	return stop == text ? 0 : bits | sign;
}

PHXAPI double strtod(const char* text, char** end)
{
	union { unsigned __int64 Bits; double Value; } result;
	result.Bits = PhxParseFloat(text, end, FALSE);
	return result.Value;
}

PHXAPI float strtof(const char* text, char** end)
{
	union { DWORD Bits; float Value; } result;
	result.Bits = (DWORD)PhxParseFloat(text, end, TRUE);
	return result.Value;
}

PHXAPI double strtold(const char* text, char** end)
{
	return strtod(text, end);
}

PHXAPI double atof(const char* text)
{
	return strtod(text, NULL);
}

PHXAPI double _strtod_l(const char* text, char** end, PVOID locale)
{
	(void)locale;
	return strtod(text, end);
}

PHXAPI double _atof_l(const char* text, PVOID locale)
{
	(void)locale;
	return strtod(text, NULL);
}

// A number in a wide string is ASCII, so the narrow functions parse a copy and the end comes back by offset
static char* PhxNarrowNumber(const wchar_t* text)
{
	size_t length = 0;
	while (text[length] != 0 && text[length] < 128)
		length++;
	char* narrow = (char*)malloc(length + 1);
	for (size_t i = 0; i < length; i++)
		narrow[i] = (char)text[i];
	narrow[length] = 0;
	return narrow;
}

#define PHX_WIDE_NUMBER(type, name, call) \
	PHXAPI type name(const wchar_t* text, wchar_t** end, int base) \
	{ \
		char* narrow = PhxNarrowNumber(text); \
		char* stop; \
		type value = call(narrow, &stop, base); \
		if (end != NULL) \
			*end = (wchar_t*)text + (stop - narrow); \
		free(narrow); \
		return value; \
	}

PHX_WIDE_NUMBER(long, wcstol, strtol)
PHX_WIDE_NUMBER(unsigned long, wcstoul, strtoul)
PHX_WIDE_NUMBER(__int64, wcstoll, strtoll)
PHX_WIDE_NUMBER(unsigned __int64, wcstoull, strtoull)
PHX_WIDE_NUMBER(__int64, _wcstoi64, strtoll)
PHX_WIDE_NUMBER(unsigned __int64, _wcstoui64, strtoull)
PHX_WIDE_NUMBER(__int64, wcstoimax, strtoll)
PHX_WIDE_NUMBER(unsigned __int64, wcstoumax, strtoull)

PHXAPI double wcstod(const wchar_t* text, wchar_t** end)
{
	char* narrow = PhxNarrowNumber(text);
	char* stop;
	double value = strtod(narrow, &stop);
	if (end != NULL)
		*end = (wchar_t*)text + (stop - narrow);
	free(narrow);
	return value;
}

PHXAPI float wcstof(const wchar_t* text, wchar_t** end)
{
	char* narrow = PhxNarrowNumber(text);
	char* stop;
	float value = strtof(narrow, &stop);
	if (end != NULL)
		*end = (wchar_t*)text + (stop - narrow);
	free(narrow);
	return value;
}

PHXAPI double wcstold(const wchar_t* text, wchar_t** end)
{
	return wcstod(text, end);
}

PHXAPI double _wtof(const wchar_t* text)
{
	return wcstod(text, NULL);
}

PHXAPI int _wtoi(const wchar_t* text)
{
	return (int)wcstol(text, NULL, 10);
}

PHXAPI long _wtol(const wchar_t* text)
{
	return wcstol(text, NULL, 10);
}

PHXAPI __int64 _wtoll(const wchar_t* text)
{
	return wcstoll(text, NULL, 10);
}

PHXAPI __int64 _wtoi64(const wchar_t* text)
{
	return wcstoll(text, NULL, 10);
}

// The digits of a magnitude in a radix, into either kind of buffer; too small a buffer is left empty
static errno_t PhxIntegerToText(unsigned __int64 value, BOOL negative, int radix, void* buffer, size_t size, BOOL wide)
{
	char digits[72];
	size_t count = 0;
	if (buffer == NULL || size == 0 || radix < 2 || radix > 36)
		return EINVAL;
	do
	{
		unsigned digit = (unsigned)(value % (unsigned)radix);
		digits[count++] = (char)(digit < 10 ? '0' + digit : 'a' + digit - 10);
		value /= (unsigned)radix;
	} while (value != 0);
	if (negative)
		digits[count++] = '-';
	if (count + 1 > size)
	{
		if (wide)
			((wchar_t*)buffer)[0] = 0;
		else
			((char*)buffer)[0] = 0;
		return ERANGE;
	}
	for (size_t i = 0; i < count; i++)
	{
		if (wide)
			((wchar_t*)buffer)[i] = (wchar_t)digits[count - 1 - i];
		else
			((char*)buffer)[i] = digits[count - 1 - i];
	}
	if (wide)
		((wchar_t*)buffer)[count] = 0;
	else
		((char*)buffer)[count] = 0;
	return 0;
}

// Only base ten shows a sign; other bases show the value's bits
PHXAPI errno_t _itoa_s(int value, char* buffer, size_t size, int radix)
{
	BOOL negative = radix == 10 && value < 0;
	return PhxIntegerToText(negative ? 0 - (unsigned __int64)(__int64)value : (unsigned)value, negative, radix, buffer, size, FALSE);
}

PHXAPI errno_t _ltoa_s(long value, char* buffer, size_t size, int radix)
{
	return _itoa_s(value, buffer, size, radix);
}

PHXAPI errno_t _ultoa_s(unsigned long value, char* buffer, size_t size, int radix)
{
	return PhxIntegerToText(value, FALSE, radix, buffer, size, FALSE);
}

PHXAPI errno_t _i64toa_s(__int64 value, char* buffer, size_t size, int radix)
{
	BOOL negative = radix == 10 && value < 0;
	return PhxIntegerToText(negative ? 0 - (unsigned __int64)value : (unsigned __int64)value, negative, radix, buffer, size, FALSE);
}

PHXAPI errno_t _ui64toa_s(unsigned __int64 value, char* buffer, size_t size, int radix)
{
	return PhxIntegerToText(value, FALSE, radix, buffer, size, FALSE);
}

PHXAPI char* _itoa(int value, char* buffer, int radix)
{
	_itoa_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI char* _ltoa(long value, char* buffer, int radix)
{
	_itoa_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI char* _ultoa(unsigned long value, char* buffer, int radix)
{
	_ultoa_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI char* _i64toa(__int64 value, char* buffer, int radix)
{
	_i64toa_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI char* _ui64toa(unsigned __int64 value, char* buffer, int radix)
{
	_ui64toa_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI errno_t _itow_s(int value, wchar_t* buffer, size_t size, int radix)
{
	BOOL negative = radix == 10 && value < 0;
	return PhxIntegerToText(negative ? 0 - (unsigned __int64)(__int64)value : (unsigned)value, negative, radix, buffer, size, TRUE);
}

PHXAPI errno_t _ltow_s(long value, wchar_t* buffer, size_t size, int radix)
{
	return _itow_s(value, buffer, size, radix);
}

PHXAPI errno_t _ultow_s(unsigned long value, wchar_t* buffer, size_t size, int radix)
{
	return PhxIntegerToText(value, FALSE, radix, buffer, size, TRUE);
}

PHXAPI errno_t _i64tow_s(__int64 value, wchar_t* buffer, size_t size, int radix)
{
	BOOL negative = radix == 10 && value < 0;
	return PhxIntegerToText(negative ? 0 - (unsigned __int64)value : (unsigned __int64)value, negative, radix, buffer, size, TRUE);
}

PHXAPI errno_t _ui64tow_s(unsigned __int64 value, wchar_t* buffer, size_t size, int radix)
{
	return PhxIntegerToText(value, FALSE, radix, buffer, size, TRUE);
}

PHXAPI wchar_t* _itow(int value, wchar_t* buffer, int radix)
{
	_itow_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI wchar_t* _ltow(long value, wchar_t* buffer, int radix)
{
	_itow_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI wchar_t* _ultow(unsigned long value, wchar_t* buffer, int radix)
{
	_ultow_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI wchar_t* _i64tow(__int64 value, wchar_t* buffer, int radix)
{
	_i64tow_s(value, buffer, 72, radix);
	return buffer;
}

PHXAPI wchar_t* _ui64tow(unsigned __int64 value, wchar_t* buffer, int radix)
{
	_ui64tow_s(value, buffer, 72, radix);
	return buffer;
}
