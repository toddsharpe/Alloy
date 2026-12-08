// scanf for programs: one engine over strings and streams, narrow and wide, with the size arguments of the bounds-checked forms
#include "host.h"
#include "crt.h"

#define PhxScanSecure 1
#define PhxScanLegacyWide 2
#define PhxScanEnd (-1)
#define PhxNoWidth 0x7FFFFFFF

PHXAPI float strtof(const char* text, char** end);

// Where the units come from: the chars or wchar_ts of a string, or a stream's bytes, read as UTF-8 when the format is wide
typedef struct
{
	const char* Narrow;
	const wchar_t* Wide;
	size_t Length;
	size_t Position;
	FILE* Stream;
	BOOL WideUnits;
	size_t Consumed;
} PhxInput;

// Where the text of %c, %s and %[ goes: the code is a UTF-8 sequence or a surrogate pair in progress when the input and the argument differ in kind
typedef struct
{
	char* Narrow;
	wchar_t* Wide;
	size_t Capacity;
	size_t Count;
	BOOL Overflow;
	DWORD Code;
	int Pending;
} PhxScanSink;

static int PhxScanGet(PhxInput* input)
{
	int unit = PhxScanEnd;
	if (input->Stream != NULL)
	{
		unit = input->WideUnits ? PhxStreamGetWide(input->Stream) : PhxStreamGet(input->Stream);
	}
	else if (input->Position < input->Length)
	{
		unit = input->Wide != NULL ? input->Wide[input->Position] : (BYTE)input->Narrow[input->Position];
		if (unit == 0)
			unit = PhxScanEnd;
		else
			input->Position++;
	}
	if (unit != PhxScanEnd)
		input->Consumed++;
	return unit;
}

static void PhxScanUnget(PhxInput* input, int unit)
{
	if (unit == PhxScanEnd)
		return;
	input->Consumed--;
	if (input->Stream == NULL)
		input->Position--;
	else if (input->WideUnits)
		PhxStreamUngetWide(input->Stream, unit);
	else
		PhxStreamUnget(input->Stream, unit);
}

// The next unit of a field that still has room for one
static int PhxTake(PhxInput* input, int* left)
{
	if (*left <= 0)
		return PhxScanEnd;
	int unit = PhxScanGet(input);
	if (unit != PhxScanEnd)
		(*left)--;
	return unit;
}

static BOOL PhxScanSpace(BOOL wide, int unit)
{
	return unit != PhxScanEnd && (wide ? iswspace((wint_t)unit) : isspace(unit));
}

static void PhxSkipSpace(PhxInput* input)
{
	int unit = PhxScanGet(input);
	while (PhxScanSpace(input->WideUnits, unit))
		unit = PhxScanGet(input);
	PhxScanUnget(input, unit);
}

static int PhxFormatUnit(const void* format, BOOL wide, size_t index)
{
	return wide ? ((const wchar_t*)format)[index] : (BYTE)((const char*)format)[index];
}

static int PhxDigitValue(int unit)
{
	if (unit >= '0' && unit <= '9')
		return unit - '0';
	if (unit >= 'a' && unit <= 'z')
		return unit - 'a' + 10;
	if (unit >= 'A' && unit <= 'Z')
		return unit - 'A' + 10;
	return 99;
}

// A sign, a prefix when the base allows one, and digits; a 0x with no digit after it is the number zero and the x is left
static BOOL PhxScanInteger(PhxInput* input, int base, int width, unsigned __int64* result)
{
	int left = width > 0 ? width : PhxNoWidth;
	unsigned __int64 value = 0;
	int digits = 0;
	BOOL negative = FALSE;
	int unit = PhxTake(input, &left);
	if (unit == '-' || unit == '+')
	{
		negative = unit == '-';
		unit = PhxTake(input, &left);
	}
	if (unit == '0' && (base == 0 || base == 16))
	{
		digits = 1;
		unit = PhxTake(input, &left);
		if (unit == 'x' || unit == 'X')
		{
			int after = PhxTake(input, &left);
			if (PhxDigitValue(after) < 16)
			{
				base = 16;
				unit = after;
			}
			else
			{
				PhxScanUnget(input, after);
				PhxScanUnget(input, unit);
				unit = PhxScanEnd;
			}
		}
		else if (base == 0)
		{
			base = 8;
		}
	}
	if (base == 0)
		base = 10;
	for (; PhxDigitValue(unit) < base; unit = PhxTake(input, &left))
	{
		value = value * (unsigned)base + (unsigned)PhxDigitValue(unit);
		digits++;
	}
	PhxScanUnget(input, unit);
	*result = negative ? 0 - value : value;
	return digits > 0;
}

static void PhxStoreInteger(void* target, int size, unsigned __int64 value)
{
	if (size == 1)
		*(BYTE*)target = (BYTE)value;
	else if (size == 2)
		*(WORD*)target = (WORD)value;
	else if (size == 4)
		*(DWORD*)target = (DWORD)value;
	else
		*(unsigned __int64*)target = value;
}

// Takes what could be a number in either notation, lets strtod say how much of it was one, and gives the rest back
static BOOL PhxScanFloat(PhxInput* input, int width, BOOL isDouble, void* target)
{
	char text[160];
	int left = width > 0 ? width : PhxNoWidth;
	int length = 0;
	int mantissa = 0;
	BOOL hex = FALSE;
	BOOL point = FALSE;
	BOOL exponent = FALSE;
	BOOL digits = FALSE;
	int unit = PhxTake(input, &left);
	if (unit == '+' || unit == '-')
	{
		text[length++] = (char)unit;
		unit = PhxTake(input, &left);
	}
	if (unit == 'i' || unit == 'I' || unit == 'n' || unit == 'N')
	{
		for (; unit != PhxScanEnd && unit < 0x80 && isalpha(unit) && mantissa < 8; unit = PhxTake(input, &left), mantissa++)
			text[length++] = (char)unit;
	}
	else
	{
		for (; unit != PhxScanEnd && unit < 0x80 && length < (int)sizeof(text) - 1; unit = PhxTake(input, &left), mantissa++)
		{
			int previous = length > 0 ? text[length - 1] | 0x20 : 0;
			int mark = hex ? 'p' : 'e';
			if (hex && !exponent ? isxdigit(unit) : isdigit(unit))
				digits = TRUE;
			else if (unit == '.' && !point && !exponent)
				point = TRUE;
			else if ((unit | 0x20) == 'x' && !hex && mantissa == 1 && previous == ('0' | 0x20))
				hex = TRUE;
			else if ((unit | 0x20) == mark && digits && !exponent)
				exponent = TRUE;
			else if (!((unit == '+' || unit == '-') && exponent && previous == mark))
				break;
			text[length++] = (char)unit;
		}
	}
	PhxScanUnget(input, unit);
	text[length] = 0;

	char* end = text;
	double asDouble = 0;
	float asFloat = 0;
	if (isDouble)
		asDouble = strtod(text, &end);
	else
		asFloat = strtof(text, &end);
	for (int i = length - 1; i >= (int)(end - text); i--)
		PhxScanUnget(input, (BYTE)text[i]);
	if (end == text)
		return FALSE;
	if (target != NULL && isDouble)
		*(double*)target = asDouble;
	else if (target != NULL)
		*(float*)target = asFloat;
	return TRUE;
}

static void PhxSinkStore(PhxScanSink* sink, DWORD element)
{
	if (sink->Count >= sink->Capacity)
	{
		sink->Overflow = TRUE;
		return;
	}
	if (sink->Wide != NULL)
		sink->Wide[sink->Count] = (wchar_t)element;
	else if (sink->Narrow != NULL)
		sink->Narrow[sink->Count] = (char)element;
	sink->Count++;
}

// One unit of input as the kind of text the argument holds: UTF-8 bytes become UTF-16 units and the reverse, a character at a time
static void PhxSinkPut(PhxScanSink* sink, int unit, BOOL wideInput, BOOL wideTarget)
{
	if (wideInput == wideTarget)
	{
		PhxSinkStore(sink, (DWORD)unit);
		return;
	}
	if (!wideInput)
	{
		if (sink->Pending > 0 && (unit & 0xC0) == 0x80)
		{
			sink->Code = (sink->Code << 6) | ((DWORD)unit & 0x3F);
			if (--sink->Pending > 0)
				return;
		}
		else if (unit >= 0xC0)
		{
			sink->Pending = unit >= 0xF0 ? 3 : unit >= 0xE0 ? 2 : 1;
			sink->Code = (DWORD)unit & (0x3F >> sink->Pending);
			return;
		}
		else
		{
			sink->Pending = 0;
			sink->Code = (DWORD)unit;
		}
		if (sink->Code >= 0x10000)
		{
			PhxSinkStore(sink, 0xD800 + ((sink->Code - 0x10000) >> 10));
			PhxSinkStore(sink, 0xDC00 + ((sink->Code - 0x10000) & 0x3FF));
		}
		else
		{
			PhxSinkStore(sink, sink->Code);
		}
		return;
	}
	DWORD code = (DWORD)unit;
	if (code >= 0xD800 && code < 0xDC00)
	{
		sink->Code = code;
		return;
	}
	if (code >= 0xDC00 && code < 0xE000 && sink->Code != 0)
		code = 0x10000 + ((sink->Code - 0xD800) << 10) + (code - 0xDC00);
	sink->Code = 0;
	if (code < 0x80)
	{
		PhxSinkStore(sink, code);
		return;
	}
	int extra = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
	PhxSinkStore(sink, ((0xF0 << (3 - extra)) & 0xF0) | (code >> (6 * extra)));
	for (int i = extra - 1; i >= 0; i--)
		PhxSinkStore(sink, 0x80 | ((code >> (6 * i)) & 0x3F));
}

// Whether the unit is in the set written between the format's brackets, where a-z is a range and a hyphen at either end is itself
static BOOL PhxInSet(const void* format, BOOL wide, size_t start, size_t end, int unit)
{
	for (size_t i = start; i < end; i++)
	{
		int low = PhxFormatUnit(format, wide, i);
		if (i + 2 < end && PhxFormatUnit(format, wide, i + 1) == '-')
		{
			int high = PhxFormatUnit(format, wide, i + 2);
			if ((unit >= low && unit <= high) || (unit >= high && unit <= low))
				return TRUE;
			i += 2;
		}
		else if (unit == low)
		{
			return TRUE;
		}
	}
	return FALSE;
}

// The count of arguments assigned, or EOF when the input ran out before any was
static int PhxScan(PhxInput* input, BOOL wideFormat, const void* format, va_list arguments, unsigned __int64 options)
{
	BOOL secure = (options & PhxScanSecure) != 0;
	BOOL naturallyWide = wideFormat && (options & PhxScanLegacyWide) != 0;
	int assigned = 0;
	BOOL failed = FALSE;
	size_t at = 0;
	while (!failed)
	{
		int directive = PhxFormatUnit(format, wideFormat, at);
		if (directive == 0)
			break;
		at++;
		if (PhxScanSpace(wideFormat, directive))
		{
			PhxSkipSpace(input);
			continue;
		}
		if (directive != '%')
		{
			int unit = PhxScanGet(input);
			if (unit != directive)
			{
				PhxScanUnget(input, unit);
				failed = TRUE;
			}
			continue;
		}

		BOOL suppress = FALSE;
		int width = 0;
		int size = 4;
		int kind = 0;
		BOOL isDouble = FALSE;
		if (PhxFormatUnit(format, wideFormat, at) == '*')
		{
			suppress = TRUE;
			at++;
		}
		for (int digit = PhxFormatUnit(format, wideFormat, at); digit >= '0' && digit <= '9'; digit = PhxFormatUnit(format, wideFormat, ++at))
			width = width * 10 + (digit - '0');
		int prefix = PhxFormatUnit(format, wideFormat, at);
		int second = prefix != 0 ? PhxFormatUnit(format, wideFormat, at + 1) : 0;
		if (prefix == 'h')
		{
			size = second == 'h' ? 1 : 2;
			kind = 1;
			at += second == 'h' ? 2 : 1;
		}
		else if (prefix == 'l')
		{
			size = second == 'l' ? 8 : 4;
			kind = 2;
			isDouble = TRUE;
			at += second == 'l' ? 2 : 1;
		}
		else if (prefix == 'L' || prefix == 'j' || prefix == 'z' || prefix == 't')
		{
			size = 8;
			isDouble = prefix == 'L';
			at++;
		}
		else if (prefix == 'w')
		{
			kind = 2;
			at++;
		}
		else if (prefix == 'I')
		{
			int third = second != 0 ? PhxFormatUnit(format, wideFormat, at + 2) : 0;
			BOOL sized = (second == '6' && third == '4') || (second == '3' && third == '2');
			size = second == '3' && third == '2' ? 4 : 8;
			at += sized ? 3 : 1;
		}
		int conversion = PhxFormatUnit(format, wideFormat, at);
		if (conversion == 0)
			break;
		at++;

		if (conversion == 'n')
		{
			if (!suppress)
				PhxStoreInteger(va_arg(arguments, void*), size, input->Consumed);
			continue;
		}
		if (conversion != 'c' && conversion != 'C' && conversion != '[')
			PhxSkipSpace(input);
		BOOL matched = FALSE;
		switch (conversion)
		{
		case '%':
		{
			int unit = PhxScanGet(input);
			if (unit != '%')
			{
				PhxScanUnget(input, unit);
				failed = TRUE;
			}
			continue;
		}
		case 'd':
		case 'i':
		case 'u':
		case 'o':
		case 'x':
		case 'X':
		case 'p':
		{
			unsigned __int64 value = 0;
			matched = PhxScanInteger(input, conversion == 'd' || conversion == 'u' ? 10 : conversion == 'i' ? 0 : conversion == 'o' ? 8 : 16, width, &value);
			if (matched && !suppress)
				PhxStoreInteger(va_arg(arguments, void*), conversion == 'p' ? 8 : size, value);
			break;
		}
		case 'e':
		case 'E':
		case 'f':
		case 'F':
		case 'g':
		case 'G':
		case 'a':
		case 'A':
			matched = PhxScanFloat(input, width, isDouble, suppress ? NULL : va_arg(arguments, void*));
			break;
		case 'c':
		case 'C':
		case 's':
		case 'S':
		case '[':
		{
			BOOL character = conversion == 'c' || conversion == 'C';
			BOOL wideTarget = kind == 2 || (kind == 0 && (conversion == 'C' || conversion == 'S' ? !wideFormat : naturallyWide));
			BOOL negate = FALSE;
			size_t setStart = 0;
			size_t setEnd = 0;
			if (conversion == '[')
			{
				negate = PhxFormatUnit(format, wideFormat, at) == '^';
				at += negate ? 1 : 0;
				setStart = at;
				if (PhxFormatUnit(format, wideFormat, at) == ']')
					at++;
				while (PhxFormatUnit(format, wideFormat, at) != 0 && PhxFormatUnit(format, wideFormat, at) != ']')
					at++;
				setEnd = at;
				at += PhxFormatUnit(format, wideFormat, at) == ']' ? 1 : 0;
			}
			PhxScanSink sink;
			memset(&sink, 0, sizeof(sink));
			sink.Capacity = ~(size_t)0;
			if (!suppress)
			{
				void* target = va_arg(arguments, void*);
				sink.Wide = wideTarget ? (wchar_t*)target : NULL;
				sink.Narrow = wideTarget ? NULL : (char*)target;
				if (secure)
					sink.Capacity = va_arg(arguments, unsigned);
			}
			int left = width > 0 ? width : character ? 1 : PhxNoWidth;
			int taken = 0;
			for (int unit = PhxTake(input, &left); unit != PhxScanEnd; unit = PhxTake(input, &left), taken++)
			{
				if (!character && (conversion == '[' ? PhxInSet(format, wideFormat, setStart, setEnd, unit) == negate : PhxScanSpace(input->WideUnits, unit)))
				{
					PhxScanUnget(input, unit);
					break;
				}
				PhxSinkPut(&sink, unit, input->WideUnits, wideTarget);
			}
			matched = taken > 0 && (!character || left == 0);
			if (matched && !character)
				PhxSinkStore(&sink, 0);
			if (sink.Overflow)
			{
				matched = FALSE;
				if (sink.Capacity > 0 && sink.Wide != NULL)
					sink.Wide[0] = 0;
				else if (sink.Capacity > 0)
					sink.Narrow[0] = 0;
			}
			break;
		}
		default:
			break;
		}
		if (!matched)
		{
			failed = TRUE;
			continue;
		}
		assigned += suppress ? 0 : 1;
	}
	if (failed && assigned == 0)
	{
		int unit = PhxScanGet(input);
		if (unit == PhxScanEnd)
			return -1;
		PhxScanUnget(input, unit);
	}
	return assigned;
}

PHXAPI int __stdio_common_vsscanf(unsigned __int64 options, const char* buffer, size_t count, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	PhxInput input;
	memset(&input, 0, sizeof(input));
	input.Narrow = buffer;
	input.Length = count;
	return PhxScan(&input, FALSE, format, arguments, options);
}

PHXAPI int __stdio_common_vswscanf(unsigned __int64 options, const wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	PhxInput input;
	memset(&input, 0, sizeof(input));
	input.Wide = buffer;
	input.Length = count;
	input.WideUnits = TRUE;
	return PhxScan(&input, TRUE, format, arguments, options);
}

static int PhxScanStream(FILE* stream, BOOL wide, const void* format, va_list arguments, unsigned __int64 options)
{
	PhxInput input;
	memset(&input, 0, sizeof(input));
	input.Stream = stream;
	input.WideUnits = wide;
	PhxLockStream(stream);
	int result = PhxScan(&input, wide, format, arguments, options);
	PhxUnlockStream(stream);
	return result;
}

PHXAPI int __stdio_common_vfscanf(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxScanStream(stream, FALSE, format, arguments, options);
}

PHXAPI int __stdio_common_vfwscanf(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments)
{
	(void)locale;
	return PhxScanStream(stream, TRUE, format, arguments, options);
}
