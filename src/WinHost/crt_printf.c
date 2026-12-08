// printf as the Universal CRT does it, for narrow and wide formats and outputs: flags, widths, every length prefix Microsoft's compilers emit, and floating point converted exactly
#include "host.h"
#include "crt.h"

#define PhxFlagLeft 1
#define PhxFlagPlus 2
#define PhxFlagSpace 4
#define PhxFlagAlternate 8
#define PhxFlagZero 16
#define PhxOptionLegacyTermination 1
#define PhxOptionStandardSnprintf 2
#define PhxOptionLegacyWide 4
#define PhxOptionThreeDigitExponent 16
#define PhxBigLimbs 36
#define PhxMaxIntegerDigits 320
#define PhxMaxFractionDigits 1080

enum { PhxSizeNone, PhxSizeChar, PhxSizeShort, PhxSizeLong, PhxSizeLongLong, PhxSizeWide };

static wchar_t PhxAt(const void* format, BOOL wide, size_t index)
{
	return wide ? ((const wchar_t*)format)[index] : (wchar_t)(BYTE)((const char*)format)[index];
}

// Narrow text is UTF-8 and wide text UTF-16; whichever the output isn't is converted on the way
static void PhxOutNarrow(PhxOutput* output, const char* text, size_t count)
{
	if (count == 0)
		return;
	if (!output->Wide)
	{
		output->Write(output, text, count);
		output->Total += (int)count;
		return;
	}
	wchar_t stack[256];
	wchar_t* wide = count <= 256 ? stack : (wchar_t*)malloc(count * sizeof(wchar_t));
	int converted = MultiByteToWideChar(65001, 0, text, (int)count, wide, (int)count);
	output->Write(output, wide, (size_t)converted);
	output->Total += converted;
	if (wide != stack)
		free(wide);
}

static void PhxOutWide(PhxOutput* output, const wchar_t* text, size_t count)
{
	if (count == 0)
		return;
	if (output->Wide)
	{
		output->Write(output, text, count);
		output->Total += (int)count;
		return;
	}
	char stack[512];
	char* bytes = count * 3 <= sizeof(stack) ? stack : (char*)malloc(count * 3);
	int converted = WideCharToMultiByte(65001, 0, text, (int)count, bytes, (int)(count * 3), NULL, NULL);
	output->Write(output, bytes, (size_t)converted);
	output->Total += converted;
	if (bytes != stack)
		free(bytes);
}

static void PhxOutRepeat(PhxOutput* output, char c, int count)
{
	char run[32];
	memset(run, c, sizeof(run));
	for (; count > 0; count -= (int)sizeof(run))
		PhxOutNarrow(output, run, count < (int)sizeof(run) ? (size_t)count : sizeof(run));
}

// A field: padding to the width on the side the flags say, a prefix (sign, 0x), zeros, then the body, which is narrow or wide
static void PhxOutField(PhxOutput* output, int flags, int width, const char* prefix, size_t prefixLength, int zeros, const char* body, const wchar_t* wideBody, size_t bodyLength, size_t bodyColumns)
{
	int padding = width - (int)prefixLength - zeros - (int)bodyColumns;
	if ((flags & PhxFlagLeft) == 0 && padding > 0)
		PhxOutRepeat(output, ' ', padding);
	PhxOutNarrow(output, prefix, prefixLength);
	PhxOutRepeat(output, '0', zeros);
	if (wideBody != NULL)
		PhxOutWide(output, wideBody, bodyLength);
	else
		PhxOutNarrow(output, body, bodyLength);
	if ((flags & PhxFlagLeft) != 0 && padding > 0)
		PhxOutRepeat(output, ' ', padding);
}

// Every decimal digit of mantissa * 2^exponent, which is finite for any double: the integer part by dividing a big number by ten, the fraction by multiplying one
static void PhxExactDecimal(unsigned __int64 mantissa, int exponent, char* integer, int* integerCount, char* fraction, int* fractionCount)
{
	DWORD limbs[PhxBigLimbs];
	memset(limbs, 0, sizeof(limbs));
	*integerCount = 0;
	*fractionCount = 0;
	unsigned __int64 whole = 0;
	if (exponent >= 0)
	{
		int limb = exponent / 32;
		int shift = exponent % 32;
		limbs[limb] = (DWORD)(mantissa << shift);
		limbs[limb + 1] = (DWORD)((mantissa << shift) >> 32);
		limbs[limb + 2] = shift == 0 ? 0 : (DWORD)(mantissa >> (64 - shift));
		int top = limb + 2;
		char reversed[PhxMaxIntegerDigits];
		int count = 0;
		while (top >= 0)
		{
			unsigned __int64 remainder = 0;
			for (int i = top; i >= 0; i--)
			{
				unsigned __int64 value = (remainder << 32) | limbs[i];
				limbs[i] = (DWORD)(value / 1000000000u);
				remainder = value % 1000000000u;
			}
			while (top >= 0 && limbs[top] == 0)
				top--;
			for (int digit = 0; digit < 9 && (top >= 0 || remainder != 0); digit++)
			{
				reversed[count++] = (char)('0' + remainder % 10);
				remainder /= 10;
			}
		}
		for (int i = 0; i < count; i++)
			integer[i] = reversed[count - 1 - i];
		*integerCount = count;
		return;
	}
	int bits = -exponent;
	unsigned __int64 fractionBits = mantissa;
	if (bits < 64)
	{
		whole = mantissa >> bits;
		fractionBits = mantissa & (((unsigned __int64)1 << bits) - 1);
	}
	char reversed[24];
	int count = 0;
	for (; whole != 0; whole /= 10)
		reversed[count++] = (char)('0' + whole % 10);
	for (int i = 0; i < count; i++)
		integer[i] = reversed[count - 1 - i];
	*integerCount = count;

	// The fraction as fixed point: the binary point sits above the top limb, so each multiply by ten carries one digit out
	int limbCount = (bits + 31) / 32;
	int shift = limbCount * 32 - bits;
	limbs[0] = (DWORD)(fractionBits << shift);
	if (limbCount > 1)
		limbs[1] = (DWORD)((fractionBits << shift) >> 32);
	if (limbCount > 2 && shift != 0)
		limbs[2] = (DWORD)(fractionBits >> (64 - shift));
	int low = 0;
	int digits = 0;
	while (low < limbCount && digits < PhxMaxFractionDigits)
	{
		unsigned __int64 carry = 0;
		for (int i = low; i < limbCount; i++)
		{
			unsigned __int64 value = (unsigned __int64)limbs[i] * 10 + carry;
			limbs[i] = (DWORD)value;
			carry = value >> 32;
		}
		fraction[digits++] = (char)('0' + carry);
		while (low < limbCount && limbs[low] == 0)
			low++;
	}
	*fractionCount = digits;
}

// Rounds a digit string to its first keep digits, to nearest with ties to even as the exact value decides; TRUE when the carry runs off the front, leaving zeros behind a one the caller supplies
static BOOL PhxRoundDigits(char* digits, int count, int keep)
{
	if (keep >= count)
		return FALSE;
	BOOL up = digits[keep] > '5';
	if (digits[keep] == '5')
	{
		up = keep > 0 && ((digits[keep - 1] - '0') & 1) != 0;
		for (int i = keep + 1; i < count && !up; i++)
			up = digits[i] != '0';
	}
	if (!up)
		return FALSE;
	for (int i = keep - 1; i >= 0; i--)
	{
		if (digits[i] != '9')
		{
			digits[i]++;
			return FALSE;
		}
		digits[i] = '0';
	}
	return TRUE;
}

static int PhxPutExponent(char* out, int exponent, BOOL upper, BOOL threeDigits)
{
	int length = 0;
	out[length++] = upper ? 'E' : 'e';
	out[length++] = exponent < 0 ? '-' : '+';
	if (exponent < 0)
		exponent = -exponent;
	if (exponent >= 100 || threeDigits)
		out[length++] = (char)('0' + exponent / 100);
	out[length++] = (char)('0' + exponent / 10 % 10);
	out[length++] = (char)('0' + exponent % 10);
	return length;
}

// The magnitude of a finite double as %e, %f or %g would print it, without sign or padding; out holds at least precision + 400 characters
static int PhxFormatFinite(unsigned __int64 mantissa, int exponent, char conversion, BOOL upper, int precision, BOOL alternate, BOOL threeDigits, char* out)
{
	char digits[PhxMaxIntegerDigits + PhxMaxFractionDigits + 8];
	int integerCount;
	int fractionCount;
	digits[0] = '0';
	PhxExactDecimal(mantissa, exponent, digits + 1, &integerCount, digits + 1 + PhxMaxIntegerDigits, &fractionCount);
	memmove(digits + 1 + integerCount, digits + 1 + PhxMaxIntegerDigits, (size_t)fractionCount);
	char* all = digits + 1;
	int total = integerCount + fractionCount;
	int first = 0;
	while (first < total && all[first] == '0')
		first++;
	BOOL zero = first == total;
	int decimalExponent = zero ? 0 : integerCount - 1 - first;
	if (precision < 0)
		precision = 6;
	BOOL strip = FALSE;
	if (conversion == 'g')
	{
		if (precision == 0)
			precision = 1;
		char probe[24];
		int kept = total - first < 20 ? total - first : 20;
		memcpy(probe, all + first, (size_t)kept);
		int rounded = decimalExponent + (!zero && precision < kept && PhxRoundDigits(probe, kept, precision) ? 1 : 0);
		if (!zero && precision >= 20 && precision < total - first)
		{
			char* copy = (char*)malloc((size_t)(total - first));
			memcpy(copy, all + first, (size_t)(total - first));
			rounded = decimalExponent + (PhxRoundDigits(copy, total - first, precision) ? 1 : 0);
			free(copy);
		}
		strip = !alternate;
		if (rounded < -4 || rounded >= precision)
		{
			conversion = 'e';
			precision--;
		}
		else
		{
			conversion = 'f';
			precision = precision - 1 - rounded;
		}
	}

	int length = 0;
	if (conversion == 'e')
	{
		char* significant = zero ? all : all + first;
		int available = zero ? 0 : total - first;
		if (!zero && PhxRoundDigits(significant, available, precision + 1))
		{
			significant[0] = '1';
			decimalExponent++;
		}
		out[length++] = available > 0 ? significant[0] : '0';
		int fractionStart = length;
		out[length++] = '.';
		for (int i = 1; i <= precision; i++)
			out[length++] = i < available ? significant[i] : '0';
		if (strip)
		{
			while (length > fractionStart + 1 && out[length - 1] == '0')
				length--;
		}
		if (length == fractionStart + 1 && !alternate)
			length--;
		return length + PhxPutExponent(out + length, decimalExponent, upper, threeDigits);
	}

	int keep = integerCount + precision;
	if (keep < total && PhxRoundDigits(all, total, keep))
	{
		all--;
		all[0] = '1';
		integerCount++;
		total++;
	}
	if (integerCount == 0)
		out[length++] = '0';
	for (int i = 0; i < integerCount; i++)
		out[length++] = all[i];
	int fractionStart = length;
	out[length++] = '.';
	for (int i = 0; i < precision; i++)
		out[length++] = integerCount + i < total ? all[integerCount + i] : '0';
	if (strip)
	{
		while (length > fractionStart + 1 && out[length - 1] == '0')
			length--;
	}
	if (length == fractionStart + 1 && !alternate)
		length--;
	return length;
}

// %a: the mantissa in hexadecimal and the binary exponent, exact by construction; a precision rounds the hex digits
static int PhxFormatHexFloat(unsigned __int64 bits, BOOL upper, int precision, BOOL alternate, char* out)
{
	const char* hex = upper ? "0123456789ABCDEF" : "0123456789abcdef";
	unsigned __int64 fraction = bits & 0x000FFFFFFFFFFFFFull;
	int biased = (int)((bits >> 52) & 0x7FF);
	unsigned __int64 lead = biased != 0 ? 1 : 0;
	int exponent = biased != 0 ? biased - 1023 : fraction != 0 ? -1022 : 0;
	if (precision >= 0 && precision < 13)
	{
		int dropped = (13 - precision) * 4;
		unsigned __int64 whole = (lead << 52) | fraction;
		unsigned __int64 remainder = whole & (((unsigned __int64)1 << dropped) - 1);
		unsigned __int64 half = (unsigned __int64)1 << (dropped - 1);
		whole >>= dropped;
		if (remainder > half || (remainder == half && (whole & 1) != 0))
			whole++;
		whole <<= dropped;
		lead = whole >> 52;
		fraction = whole & 0x000FFFFFFFFFFFFFull;
	}
	int length = 0;
	out[length++] = '0';
	out[length++] = upper ? 'X' : 'x';
	out[length++] = (char)('0' + lead);
	int digits = precision < 0 ? 13 : precision;
	if (digits > 0 || alternate)
		out[length++] = '.';
	for (int i = 0; i < digits; i++)
		out[length++] = i < 13 ? hex[(fraction >> (48 - i * 4)) & 0xF] : '0';
	out[length++] = upper ? 'P' : 'p';
	out[length++] = exponent < 0 ? '-' : '+';
	if (exponent < 0)
		exponent = -exponent;
	char reversed[8];
	int count = 0;
	do
	{
		reversed[count++] = (char)('0' + exponent % 10);
		exponent /= 10;
	} while (exponent != 0);
	while (count > 0)
		out[length++] = reversed[--count];
	return length;
}

static void PhxPrintFloat(PhxOutput* output, double value, wchar_t conversion, int flags, int width, int precision, unsigned __int64 options)
{
	unsigned __int64 bits;
	memcpy(&bits, &value, sizeof(bits));
	BOOL upper = conversion >= 'A' && conversion <= 'Z';
	char lower = (char)(conversion | 0x20);
	char prefix[2];
	size_t prefixLength = 0;
	if ((bits >> 63) != 0)
		prefix[prefixLength++] = '-';
	else if ((flags & PhxFlagPlus) != 0)
		prefix[prefixLength++] = '+';
	else if ((flags & PhxFlagSpace) != 0)
		prefix[prefixLength++] = ' ';
	int biased = (int)((bits >> 52) & 0x7FF);
	unsigned __int64 fraction = bits & 0x000FFFFFFFFFFFFFull;
	if (biased == 0x7FF)
	{
		const char* text = fraction == 0 ? (upper ? "INF" : "inf") : fraction == 0x0008000000000000ull && (bits >> 63) != 0 ? (upper ? "NAN(IND)" : "nan(ind)") : (upper ? "NAN" : "nan");
		PhxOutField(output, flags, width, prefix, prefixLength, 0, text, NULL, strlen(text), strlen(text));
		return;
	}
	char stack[512];
	size_t needed = (size_t)(precision < 0 ? 6 : precision) + 400;
	char* text = needed <= sizeof(stack) ? stack : (char*)malloc(needed);
	int length;
	if (lower == 'a')
		length = PhxFormatHexFloat(bits, upper, precision, (flags & PhxFlagAlternate) != 0, text);
	else
		length = PhxFormatFinite(biased != 0 ? fraction | 0x0010000000000000ull : fraction, biased != 0 ? biased - 1075 : -1074, lower, upper, precision, (flags & PhxFlagAlternate) != 0, (options & PhxOptionThreeDigitExponent) != 0, text);
	int zeros = (flags & (PhxFlagZero | PhxFlagLeft)) == PhxFlagZero && width > (int)prefixLength + length ? width - (int)prefixLength - length : 0;
	PhxOutField(output, flags, width, prefix, prefixLength, zeros, text, NULL, (size_t)length, (size_t)length);
	if (text != stack)
		free(text);
}

static void PhxPrintInteger(PhxOutput* output, unsigned __int64 value, BOOL negative, wchar_t conversion, int flags, int width, int precision)
{
	unsigned base = conversion == 'o' ? 8 : conversion == 'x' || conversion == 'X' ? 16 : 10;
	const char* symbols = conversion == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
	char reversed[24];
	char digits[24];
	int count = 0;
	for (unsigned __int64 rest = value; rest != 0; rest /= base)
		reversed[count++] = symbols[rest % base];
	for (int i = 0; i < count; i++)
		digits[i] = reversed[count - 1 - i];
	char prefix[3];
	size_t prefixLength = 0;
	if (negative)
		prefix[prefixLength++] = '-';
	else if ((conversion == 'd' || conversion == 'i') && (flags & PhxFlagPlus) != 0)
		prefix[prefixLength++] = '+';
	else if ((conversion == 'd' || conversion == 'i') && (flags & PhxFlagSpace) != 0)
		prefix[prefixLength++] = ' ';
	if ((flags & PhxFlagAlternate) != 0 && base == 16 && value != 0)
	{
		prefix[prefixLength++] = '0';
		prefix[prefixLength++] = (char)conversion;
	}
	int minimum = precision < 0 ? 1 : precision;
	if ((flags & PhxFlagAlternate) != 0 && base == 8 && minimum <= count)
		minimum = count + 1;
	int zeros = minimum > count ? minimum - count : 0;
	if (precision < 0 && (flags & (PhxFlagZero | PhxFlagLeft)) == PhxFlagZero && width > (int)prefixLength + count + zeros)
		zeros = width - (int)prefixLength - count;
	PhxOutField(output, flags, width, prefix, prefixLength, zeros, digits, NULL, (size_t)count, (size_t)count);
}

static void PhxPrintString(PhxOutput* output, const void* text, BOOL wide, int flags, int width, int precision)
{
	if (text == NULL)
	{
		text = "(null)";
		wide = FALSE;
	}
	if (wide)
	{
		const wchar_t* string = (const wchar_t*)text;
		size_t length = precision < 0 ? wcslen(string) : wcsnlen(string, (size_t)precision);
		size_t columns = length;
		if (!output->Wide)
		{
			columns = (size_t)WideCharToMultiByte(65001, 0, string, (int)length, NULL, 0, NULL, NULL);
			while (precision >= 0 && columns > (size_t)precision && length > 0)
				columns = (size_t)WideCharToMultiByte(65001, 0, string, (int)--length, NULL, 0, NULL, NULL);
		}
		PhxOutField(output, flags, width, NULL, 0, 0, NULL, string, length, columns);
		return;
	}
	const char* string = (const char*)text;
	size_t length = precision < 0 ? strlen(string) : strnlen(string, (size_t)precision);
	size_t columns = output->Wide ? (size_t)MultiByteToWideChar(65001, 0, string, (int)length, NULL, 0) : length;
	PhxOutField(output, flags, width, NULL, 0, 0, string, NULL, length, columns);
}

// The engine behind every printf: a narrow or wide format, an output of either width, and the UCRT's option bits
int PhxPrintf(PhxOutput* output, BOOL wideFormat, const void* format, va_list arguments, unsigned __int64 options)
{
	BOOL naturallyWide = wideFormat && (options & PhxOptionLegacyWide) != 0;
	size_t i = 0;
	output->Total = 0;
	for (;;)
	{
		size_t start = i;
		wchar_t c;
		while ((c = PhxAt(format, wideFormat, i)) != 0 && c != '%')
			i++;
		if (i > start && wideFormat)
			PhxOutWide(output, (const wchar_t*)format + start, i - start);
		else if (i > start)
			PhxOutNarrow(output, (const char*)format + start, i - start);
		if (c == 0)
			break;
		i++;

		int flags = 0;
		for (;; i++)
		{
			c = PhxAt(format, wideFormat, i);
			if (c == '-')
				flags |= PhxFlagLeft;
			else if (c == '+')
				flags |= PhxFlagPlus;
			else if (c == ' ')
				flags |= PhxFlagSpace;
			else if (c == '#')
				flags |= PhxFlagAlternate;
			else if (c == '0')
				flags |= PhxFlagZero;
			else
				break;
		}
		int width = 0;
		if (c == '*')
		{
			width = va_arg(arguments, int);
			if (width < 0)
			{
				flags |= PhxFlagLeft;
				width = -width;
			}
			c = PhxAt(format, wideFormat, ++i);
		}
		for (; c >= '0' && c <= '9'; c = PhxAt(format, wideFormat, ++i))
			width = width * 10 + (c - '0');
		int precision = -1;
		if (c == '.')
		{
			precision = 0;
			c = PhxAt(format, wideFormat, ++i);
			if (c == '*')
			{
				precision = va_arg(arguments, int);
				if (precision < 0)
					precision = -1;
				c = PhxAt(format, wideFormat, ++i);
			}
			for (; c >= '0' && c <= '9'; c = PhxAt(format, wideFormat, ++i))
				precision = precision * 10 + (c - '0');
		}
		int size = PhxSizeNone;
		if (c == 'h')
		{
			size = PhxAt(format, wideFormat, i + 1) == 'h' ? PhxSizeChar : PhxSizeShort;
			i += size == PhxSizeChar ? 2 : 1;
		}
		else if (c == 'l')
		{
			size = PhxAt(format, wideFormat, i + 1) == 'l' ? PhxSizeLongLong : PhxSizeLong;
			i += size == PhxSizeLongLong ? 2 : 1;
		}
		else if (c == 'j' || c == 'z' || c == 't')
		{
			size = PhxSizeLongLong;
			i++;
		}
		else if (c == 'L')
		{
			i++;
		}
		else if (c == 'w')
		{
			size = PhxSizeWide;
			i++;
		}
		else if (c == 'I')
		{
			wchar_t one = PhxAt(format, wideFormat, i + 1);
			wchar_t two = one != 0 ? PhxAt(format, wideFormat, i + 2) : 0;
			BOOL sized = (one == '6' && two == '4') || (one == '3' && two == '2');
			size = one == '3' && two == '2' ? PhxSizeNone : PhxSizeLongLong;
			i += sized ? 3 : 1;
		}
		c = PhxAt(format, wideFormat, i);
		if (c == 0)
			break;
		i++;

		switch (c)
		{
			case 'd':
			case 'i':
			{
				__int64 value = size == PhxSizeLongLong ? va_arg(arguments, __int64) : va_arg(arguments, int);
				if (size == PhxSizeChar)
					value = (signed char)value;
				else if (size == PhxSizeShort)
					value = (short)value;
				PhxPrintInteger(output, value < 0 ? (unsigned __int64)0 - (unsigned __int64)value : (unsigned __int64)value, value < 0, c, flags, width, precision);
				break;
			}
			case 'u':
			case 'o':
			case 'x':
			case 'X':
			{
				unsigned __int64 value = size == PhxSizeLongLong ? va_arg(arguments, unsigned __int64) : va_arg(arguments, unsigned int);
				if (size == PhxSizeChar)
					value = (BYTE)value;
				else if (size == PhxSizeShort)
					value = (WORD)value;
				PhxPrintInteger(output, value, FALSE, c, flags, width, precision);
				break;
			}
			case 'p':
				PhxPrintInteger(output, va_arg(arguments, unsigned __int64), FALSE, 'X', flags & PhxFlagLeft, width, 16);
				break;
			case 'e':
			case 'E':
			case 'f':
			case 'F':
			case 'g':
			case 'G':
			case 'a':
			case 'A':
				PhxPrintFloat(output, va_arg(arguments, double), c, flags, width, precision, options);
				break;
			case 'c':
			case 'C':
			{
				BOOL wide = size == PhxSizeLong || size == PhxSizeWide || (size != PhxSizeShort && size != PhxSizeChar && naturallyWide == (c == 'c'));
				int value = va_arg(arguments, int);
				wchar_t wideChar = (wchar_t)value;
				char narrowChar = (char)value;
				PhxOutField(output, flags, width, NULL, 0, 0, &narrowChar, wide ? &wideChar : NULL, 1, 1);
				break;
			}
			case 's':
			case 'S':
			{
				BOOL wide = size == PhxSizeLong || size == PhxSizeWide || (size != PhxSizeShort && size != PhxSizeChar && naturallyWide == (c == 's'));
				PhxPrintString(output, va_arg(arguments, const void*), wide, flags, width, precision);
				break;
			}
			case 'n':
				(void)va_arg(arguments, void*);
				break;
			case '%':
				PhxOutNarrow(output, "%", 1);
				break;
			default:
			{
				char unknown = (char)c;
				PhxOutNarrow(output, &unknown, 1);
				break;
			}
		}
	}
	return output->Total;
}

// An output into a caller's buffer, narrow or wide: what fits is stored, and everything is counted
typedef struct
{
	PhxOutput Output;
	BYTE* Buffer;
	size_t Capacity;
	size_t Used;
} PhxBufferOutput;

static void PhxBufferWrite(PhxOutput* output, const void* units, size_t count)
{
	PhxBufferOutput* buffer = (PhxBufferOutput*)output;
	size_t unit = output->Wide ? sizeof(wchar_t) : 1;
	size_t room = buffer->Capacity - buffer->Used;
	size_t copied = count < room ? count : room;
	memcpy(buffer->Buffer + buffer->Used * unit, units, copied * unit);
	buffer->Used += copied;
}

static void PhxTerminate(PhxBufferOutput* buffer, size_t index)
{
	if (buffer->Output.Wide)
		((wchar_t*)buffer->Buffer)[index] = 0;
	else
		buffer->Buffer[index] = 0;
}

// The three contracts sprintf's family has: C99 snprintf (always terminated, the full length returned), the old _snprintf (-1 and no terminator when it doesn't fit), and the rest (-1, terminated)
static int PhxPrintToBuffer(unsigned __int64 options, BOOL wide, void* destination, size_t count, const void* format, va_list arguments)
{
	PhxBufferOutput buffer;
	buffer.Output.Write = PhxBufferWrite;
	buffer.Output.Wide = wide;
	buffer.Buffer = (BYTE*)destination;
	buffer.Capacity = destination == NULL ? 0 : count;
	buffer.Used = 0;
	int length = PhxPrintf(&buffer.Output, wide, format, arguments, options);
	if (destination == NULL)
		return length;
	if ((options & PhxOptionStandardSnprintf) != 0)
	{
		if (count != 0)
			PhxTerminate(&buffer, (size_t)length < count ? (size_t)length : count - 1);
		return length;
	}
	if ((size_t)length < count)
	{
		PhxTerminate(&buffer, (size_t)length);
		return length;
	}
	if ((options & PhxOptionLegacyTermination) != 0)
		return (size_t)length == count ? length : -1;
	if (count != 0)
		PhxTerminate(&buffer, count - 1);
	return -1;
}

static int PhxPrintToBufferSecure(unsigned __int64 options, BOOL wide, void* destination, size_t count, size_t maxCount, const void* format, va_list arguments)
{
	if (destination == NULL || count == 0)
	{
		errno = EINVAL;
		return -1;
	}
	PhxBufferOutput buffer;
	buffer.Output.Write = PhxBufferWrite;
	buffer.Output.Wide = wide;
	buffer.Buffer = (BYTE*)destination;
	buffer.Capacity = count;
	buffer.Used = 0;
	BOOL truncate = maxCount == (size_t)-1;
	size_t limit = truncate || maxCount >= count ? count - 1 : maxCount;
	int length = PhxPrintf(&buffer.Output, wide, format, arguments, options);
	if ((size_t)length <= limit)
	{
		PhxTerminate(&buffer, (size_t)length);
		return length;
	}
	PhxTerminate(&buffer, truncate || maxCount < count ? limit : 0);
	if (!truncate && maxCount >= count)
		errno = ERANGE;
	return -1;
}

int __stdio_common_vsprintf(unsigned __int64 options, char* buffer, size_t count, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBuffer(options, FALSE, buffer, count, format, arguments);
}

PHXAPI int __stdio_common_vswprintf(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBuffer(options, TRUE, buffer, count, format, arguments);
}

int __stdio_common_vsprintf_s(unsigned __int64 options, char* buffer, size_t count, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBufferSecure(options, FALSE, buffer, count, count, format, arguments);
}

PHXAPI int __stdio_common_vswprintf_s(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBufferSecure(options, TRUE, buffer, count, count, format, arguments);
}

int __stdio_common_vsnprintf_s(unsigned __int64 options, char* buffer, size_t count, size_t maxCount, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBufferSecure(options, FALSE, buffer, count, maxCount, format, arguments);
}

PHXAPI int __stdio_common_vsnwprintf_s(unsigned __int64 options, wchar_t* buffer, size_t count, size_t maxCount, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBufferSecure(options, TRUE, buffer, count, maxCount, format, arguments);
}

PHXAPI int __stdio_common_vsprintf_p(unsigned __int64 options, char* buffer, size_t count, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBuffer(options, FALSE, buffer, count, format, arguments);
}

PHXAPI int __stdio_common_vswprintf_p(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToBuffer(options, TRUE, buffer, count, format, arguments);
}

// An output onto a stream, which is bytes whichever format wrote them; the stream is locked for the whole call so one printf is one piece
typedef struct
{
	PhxOutput Output;
	FILE* Stream;
} PhxStreamOutput;

static void PhxStreamOutputWrite(PhxOutput* output, const void* units, size_t count)
{
	PhxStreamWrite(((PhxStreamOutput*)output)->Stream, units, count);
}

static int PhxPrintToStream(unsigned __int64 options, FILE* stream, BOOL wideFormat, const void* format, va_list arguments)
{
	if (stream == NULL || format == NULL)
	{
		errno = EINVAL;
		return -1;
	}
	PhxStreamOutput output;
	output.Output.Write = PhxStreamOutputWrite;
	output.Output.Wide = FALSE;
	output.Stream = stream;
	PhxLockStream(stream);
	int length = PhxPrintf(&output.Output, wideFormat, format, arguments, options);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return length;
}

PHXAPI int __stdio_common_vfprintf(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToStream(options, stream, FALSE, format, arguments);
}

PHXAPI int __stdio_common_vfwprintf(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToStream(options, stream, TRUE, format, arguments);
}

PHXAPI int __stdio_common_vfprintf_s(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToStream(options, stream, FALSE, format, arguments);
}

PHXAPI int __stdio_common_vfwprintf_s(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToStream(options, stream, TRUE, format, arguments);
}

PHXAPI int __stdio_common_vfprintf_p(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxPrintToStream(options, stream, FALSE, format, arguments);
}
