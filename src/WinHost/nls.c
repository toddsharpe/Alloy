// Code pages and locales: one locale, en-US, and one code page for narrow strings, UTF-8; character types, case mapping and comparison for what the C runtimes ask at startup
#include "host.h"
#include "crt.h"

#define CP_UTF8 65001
#define LOCALE_EN_US 0x0409
#define C1_UPPER 0x0001
#define C1_LOWER 0x0002
#define C1_DIGIT 0x0004
#define C1_SPACE 0x0008
#define C1_PUNCT 0x0010
#define C1_CNTRL 0x0020
#define C1_BLANK 0x0040
#define C1_XDIGIT 0x0080
#define C1_ALPHA 0x0100
#define C1_DEFINED 0x0200
#define CT_CTYPE1 1
#define CT_CTYPE2 2
#define CT_CTYPE3 4
#define LCMAP_LOWERCASE 0x100
#define LCMAP_UPPERCASE 0x200
#define LCMAP_SORTKEY 0x400
#define NORM_IGNORECASE 0x1
#define LINGUISTIC_IGNORECASE 0x10
#define NORM_IGNORESYMBOLS 0x4
#define SORT_STRINGSORT 0x1000
#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3
#define LOCALE_RETURN_NUMBER 0x20000000
#define ERROR_INVALID_FLAGS 1004

typedef struct { UINT MaxCharSize; BYTE DefaultChar[2]; BYTE LeadByte[12]; } CPINFO;
typedef BOOL (*LOCALE_ENUMPROCW)(wchar_t* locale);
typedef BOOL (*LOCALE_ENUMPROCEX)(wchar_t* locale, DWORD flags, intptr_t parameter);

PHXAPI UINT GetACP(void)
{
	return CP_UTF8;
}

PHXAPI UINT GetOEMCP(void)
{
	return CP_UTF8;
}

PHXAPI UINT GetConsoleCP(void)
{
	return CP_UTF8;
}

PHXAPI BOOL IsValidCodePage(UINT codePage)
{
	return codePage == CP_UTF8 || codePage == 1252 || codePage == 437 || codePage == 20127 || codePage == 28591 || codePage == 1200;
}

PHXAPI BOOL GetCPInfo(UINT codePage, CPINFO* info)
{
	if (codePage > 3 && !IsValidCodePage(codePage))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	memset(info, 0, sizeof(CPINFO));
	info->MaxCharSize = codePage <= 3 || codePage == CP_UTF8 ? 4 : 1;
	info->DefaultChar[0] = '?';
	return TRUE;
}

PHXAPI BOOL IsDBCSLeadByte(BYTE c)
{
	(void)c;
	return FALSE;
}

PHXAPI BOOL IsDBCSLeadByteEx(UINT codePage, BYTE c)
{
	(void)codePage;
	(void)c;
	return FALSE;
}

static WORD PhxCharType(wchar_t c)
{
	WORD type = C1_DEFINED;
	if (c < 0x20 || (c >= 0x7F && c < 0xA0))
		type |= C1_CNTRL;
	if (c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x2028 || c == 0x2029 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A))
		type |= C1_SPACE;
	if (c == ' ' || c == '\t' || c == 0xA0 || c == 0x3000)
		type |= C1_BLANK;
	if (c >= '0' && c <= '9')
		type |= C1_DIGIT | C1_XDIGIT;
	if ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))
		type |= C1_XDIGIT;
	if (towlower(c) != c)
		type |= C1_UPPER | C1_ALPHA;
	else if (towupper(c) != c || c == 0xDF || c == 0xFF)
		type |= C1_LOWER | C1_ALPHA;
	else if (c >= 0x100 && (type & (C1_SPACE | C1_CNTRL)) == 0 && !(c >= 0x2000 && c < 0x2070) && !(c >= 0x3000 && c < 0x3040))
		type |= C1_ALPHA;
	else if ((c > 0x20 && c < 0x7F && (type & (C1_DIGIT | C1_ALPHA)) == 0) || (c > 0xA0 && c < 0xC0) || c == 0xD7 || c == 0xF7 || (c >= 0x2010 && c < 0x2070) || (c > 0x3000 && c < 0x3040))
		type |= C1_PUNCT;
	return type;
}

PHXAPI BOOL GetStringTypeW(DWORD infoType, const wchar_t* text, int count, WORD* types)
{
	if (count < 0)
		count = (int)wcslen(text) + 1;
	for (int i = 0; i < count; i++)
		types[i] = infoType == CT_CTYPE1 ? PhxCharType(text[i]) : 0;
	return TRUE;
}

PHXAPI BOOL GetStringTypeExW(DWORD locale, DWORD infoType, const wchar_t* text, int count, WORD* types)
{
	(void)locale;
	return GetStringTypeW(infoType, text, count, types);
}

// Case mapping character for character; a sort key is the text itself, which sorts as an ordinal comparison does
PHXAPI int LCMapStringEx(const wchar_t* locale, DWORD flags, const wchar_t* source, int sourceCount, wchar_t* destination, int destinationCount, PVOID version, PVOID reserved, intptr_t sortHandle)
{
	(void)locale;
	(void)version;
	(void)reserved;
	(void)sortHandle;
	if (source == NULL || sourceCount == 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (sourceCount < 0)
		sourceCount = (int)wcslen(source) + 1;
	if ((flags & LCMAP_SORTKEY) != 0)
	{
		int needed = sourceCount * 2 + 1;
		if (destinationCount == 0)
			return needed;
		if (destinationCount < needed)
		{
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
			return 0;
		}
		BYTE* key = (BYTE*)destination;
		for (int i = 0; i < sourceCount; i++)
		{
			wchar_t c = (flags & NORM_IGNORECASE) != 0 ? towlower(source[i]) : source[i];
			key[i * 2] = (BYTE)(c >> 8) | 1;
			key[i * 2 + 1] = (BYTE)c | 1;
		}
		key[sourceCount * 2] = 0;
		return needed;
	}
	if (destinationCount == 0)
		return sourceCount;
	if (destinationCount < sourceCount)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	for (int i = 0; i < sourceCount; i++)
		destination[i] = (flags & LCMAP_UPPERCASE) != 0 ? towupper(source[i]) : (flags & LCMAP_LOWERCASE) != 0 ? towlower(source[i]) : source[i];
	return sourceCount;
}

PHXAPI int LCMapStringW(DWORD locale, DWORD flags, const wchar_t* source, int sourceCount, wchar_t* destination, int destinationCount)
{
	(void)locale;
	return LCMapStringEx(NULL, flags, source, sourceCount, destination, destinationCount, NULL, NULL, 0);
}

// Where a character stands in the order Windows sorts text in, which for ASCII was read off lstrcmp on Windows: the space, the symbols in nearly their ASCII order with the four of arithmetic last, the digits, then the letters without regard to case; 0 is a character with no place of its own, which the apostrophe and the hyphen are unless the caller asks for a string sort, and every symbol is when the caller ignores symbols
static int PhxSortWeight(wchar_t c, DWORD flags)
{
	static const char symbols[] = " !\"#$%&()*,./:;?@[\\]^_`{|}~+<=>";
	if (c >= 'a' && c <= 'z')
		return 0x200 + (c - 'a');
	if (c >= 'A' && c <= 'Z')
		return 0x200 + (c - 'A');
	if (c >= '0' && c <= '9')
		return 0x100 + (c - '0');
	if (c >= 0x80)
		return 0x1000 + towlower(c);
	if ((flags & NORM_IGNORESYMBOLS) != 0)
		return 0;
	if (c == '\'' || c == '-')
		return (flags & SORT_STRINGSORT) == 0 ? 0 : c == '\'' ? 0x40 + 13 : 0x40 + 21;
	const char* at = c != 0 ? strchr(symbols, (char)c) : NULL;
	return at != NULL ? 0x40 + 2 * (int)(at - symbols) : c == 0x7F ? 0xFF : 0x10 + c;
}

// Text compared as Windows compares it for people: first by the characters' places with case set aside, the shorter of two that agree coming first; then, when those are the same, by the first difference in case, small letters first; and last by the apostrophes and hyphens a word sort set aside, where the text that has one at the first place the two differ in them comes second, and an apostrophe comes before a hyphen
PHXAPI int CompareStringEx(const wchar_t* locale, DWORD flags, const wchar_t* left, int leftCount, const wchar_t* right, int rightCount, PVOID version, PVOID reserved, intptr_t parameter)
{
	(void)locale;
	(void)version;
	(void)reserved;
	(void)parameter;
	if (left == NULL || right == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (leftCount < 0)
		leftCount = (int)wcslen(left);
	if (rightCount < 0)
		rightCount = (int)wcslen(right);
	BOOL ignoreCase = (flags & (NORM_IGNORECASE | LINGUISTIC_IGNORECASE)) != 0;
	int i = 0, j = 0, byCase = 0, bySetAside = 0;
	for (;;)
	{
		int a = i < leftCount ? PhxSortWeight(left[i], flags) : -1;
		int b = j < rightCount ? PhxSortWeight(right[j], flags) : -1;
		if (a == 0 || b == 0)
		{
			if (bySetAside == 0 && (flags & NORM_IGNORESYMBOLS) == 0 && (a != b || left[i] != right[j]))
				bySetAside = b != 0 ? CSTR_GREATER_THAN : a != 0 ? CSTR_LESS_THAN : left[i] < right[j] ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
			i += a == 0;
			j += b == 0;
			continue;
		}
		if (a != b)
			return a < b ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
		if (a < 0)
			break;
		if (byCase == 0 && left[i] != right[j] && !ignoreCase)
			byCase = towlower(left[i]) == left[i] ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
		i++;
		j++;
	}
	if (byCase != 0)
		return byCase;
	return bySetAside != 0 ? bySetAside : CSTR_EQUAL;
}

PHXAPI int CompareStringW(DWORD locale, DWORD flags, const wchar_t* left, int leftCount, const wchar_t* right, int rightCount)
{
	(void)locale;
	return CompareStringEx(NULL, flags, left, leftCount, right, rightCount, NULL, NULL, 0);
}

// By the numbers of the code units and nothing else; without case, by those of the capital letters
PHXAPI int CompareStringOrdinal(const wchar_t* left, int leftCount, const wchar_t* right, int rightCount, BOOL ignoreCase)
{
	if (left == NULL || right == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if (leftCount < 0)
		leftCount = (int)wcslen(left);
	if (rightCount < 0)
		rightCount = (int)wcslen(right);
	for (int i = 0; i < leftCount && i < rightCount; i++)
	{
		wchar_t a = ignoreCase ? towupper(left[i]) : left[i];
		wchar_t b = ignoreCase ? towupper(right[i]) : right[i];
		if (a != b)
			return a < b ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
	}
	return leftCount == rightCount ? CSTR_EQUAL : leftCount < rightCount ? CSTR_LESS_THAN : CSTR_GREATER_THAN;
}

// The locale data programs read most: names, the number and date formats of en-US, and the code pages
PHXAPI int GetLocaleInfoEx(const wchar_t* locale, DWORD type, wchar_t* buffer, int size)
{
	(void)locale;
	static const struct { DWORD Type; const wchar_t* Text; DWORD Number; } entries[] =
	{
		{ 0x01, L"0409", LOCALE_EN_US }, { 0x02, L"English (United States)", 0 }, { 0x03, L"ENU", 0 }, { 0x04, L"English", 0 }, { 0x59, L"en", 0 }, { 0x5A, L"US", 0 }, { 0x5C, L"en-US", 0 },
		{ 0x1001, L"English", 0 }, { 0x1002, L"United States", 0 }, { 0x1004, L"65001", CP_UTF8 }, { 0x0B, L"65001", CP_UTF8 }, { 0x05, L"1", 1 }, { 0x06, L"United States", 0 }, { 0x07, L"USA", 0 },
		{ 0x0C, L",", 0 }, { 0x0D, L"1", 1 }, { 0x0E, L".", 0 }, { 0x0F, L",", 0 }, { 0x10, L"3;0", 3 }, { 0x11, L"2", 2 }, { 0x12, L"1", 1 }, { 0x13, L"0123456789", 0 }, { 0x14, L"$", 0 }, { 0x15, L"USD", 0 },
		{ 0x16, L".", 0 }, { 0x17, L",", 0 }, { 0x18, L"3;0", 3 }, { 0x19, L"2", 2 }, { 0x1A, L"2", 2 }, { 0x1B, L"0", 0 }, { 0x1C, L"0", 0 }, { 0x1D, L"/", 0 }, { 0x1E, L":", 0 },
		{ 0x1F, L"M/d/yyyy", 0 }, { 0x20, L"dddd, MMMM d, yyyy", 0 }, { 0x1003, L"h:mm:ss tt", 0 }, { 0x21, L"0", 0 }, { 0x23, L"0", 0 }, { 0x25, L"0", 0 }, { 0x28, L"AM", 0 }, { 0x29, L"PM", 0 },
		{ 0x50, L"+", 0 }, { 0x51, L"-", 0 }, { 0x1009, L"1", 1 }, { 0x100C, L"6", 6 }, { 0x100D, L"0", 0 }, { 0x100A, L"1", 1 },
		{ 0x2A, L"Monday", 0 }, { 0x2B, L"Tuesday", 0 }, { 0x2C, L"Wednesday", 0 }, { 0x2D, L"Thursday", 0 }, { 0x2E, L"Friday", 0 }, { 0x2F, L"Saturday", 0 }, { 0x30, L"Sunday", 0 },
		{ 0x31, L"Mon", 0 }, { 0x32, L"Tue", 0 }, { 0x33, L"Wed", 0 }, { 0x34, L"Thu", 0 }, { 0x35, L"Fri", 0 }, { 0x36, L"Sat", 0 }, { 0x37, L"Sun", 0 },
		{ 0x38, L"January", 0 }, { 0x39, L"February", 0 }, { 0x3A, L"March", 0 }, { 0x3B, L"April", 0 }, { 0x3C, L"May", 0 }, { 0x3D, L"June", 0 },
		{ 0x3E, L"July", 0 }, { 0x3F, L"August", 0 }, { 0x40, L"September", 0 }, { 0x41, L"October", 0 }, { 0x42, L"November", 0 }, { 0x43, L"December", 0 },
		{ 0x44, L"Jan", 0 }, { 0x45, L"Feb", 0 }, { 0x46, L"Mar", 0 }, { 0x47, L"Apr", 0 }, { 0x48, L"May", 0 }, { 0x49, L"Jun", 0 },
		{ 0x4A, L"Jul", 0 }, { 0x4B, L"Aug", 0 }, { 0x4C, L"Sep", 0 }, { 0x4D, L"Oct", 0 }, { 0x4E, L"Nov", 0 }, { 0x4F, L"Dec", 0 },
	};
	DWORD id = type & 0x0FFFFFFF;
	for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); i++)
	{
		if (entries[i].Type != id)
			continue;
		if ((type & LOCALE_RETURN_NUMBER) != 0)
		{
			if (size == 0)
				return 2;
			if (size < 2)
				break;
			*(DWORD*)buffer = entries[i].Number;
			return 2;
		}
		int length = (int)wcslen(entries[i].Text) + 1;
		if (size == 0)
			return length;
		if (size < length)
		{
			SetLastError(ERROR_INSUFFICIENT_BUFFER);
			return 0;
		}
		memcpy(buffer, entries[i].Text, (size_t)length * sizeof(wchar_t));
		return length;
	}
	SetLastError(ERROR_INVALID_FLAGS);
	return 0;
}

PHXAPI int GetLocaleInfoW(DWORD locale, DWORD type, wchar_t* buffer, int size)
{
	(void)locale;
	return GetLocaleInfoEx(NULL, type, buffer, size);
}

PHXAPI DWORD GetUserDefaultLCID(void)
{
	return LOCALE_EN_US;
}

PHXAPI DWORD GetSystemDefaultLCID(void)
{
	return LOCALE_EN_US;
}

PHXAPI DWORD GetThreadLocale(void)
{
	return LOCALE_EN_US;
}

PHXAPI WORD GetUserDefaultLangID(void)
{
	return LOCALE_EN_US;
}

PHXAPI WORD GetUserDefaultUILanguage(void)
{
	return LOCALE_EN_US;
}

PHXAPI BOOL IsValidLocale(DWORD locale, DWORD flags)
{
	(void)flags;
	return locale == LOCALE_EN_US || locale == 0x7F || locale == 0x400 || locale == 0x800 || locale == 0x09;
}

PHXAPI BOOL IsValidLocaleName(const wchar_t* name)
{
	return name == NULL || name[0] == 0 || _wcsicmp(name, L"en-US") == 0 || _wcsicmp(name, L"en") == 0;
}

static int PhxLocaleName(wchar_t* name, int size)
{
	static const wchar_t text[] = L"en-US";
	if (size < (int)(sizeof(text) / sizeof(wchar_t)))
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(name, text, sizeof(text));
	return (int)(sizeof(text) / sizeof(wchar_t));
}

PHXAPI int GetUserDefaultLocaleName(wchar_t* name, int size)
{
	return PhxLocaleName(name, size);
}

PHXAPI int GetSystemDefaultLocaleName(wchar_t* name, int size)
{
	return PhxLocaleName(name, size);
}

PHXAPI int LCIDToLocaleName(DWORD locale, wchar_t* name, int size, DWORD flags)
{
	(void)locale;
	(void)flags;
	return size == 0 ? 6 : PhxLocaleName(name, size);
}

PHXAPI DWORD LocaleNameToLCID(const wchar_t* name, DWORD flags)
{
	(void)flags;
	return IsValidLocaleName(name) ? LOCALE_EN_US : 0;
}

PHXAPI BOOL EnumSystemLocalesW(LOCALE_ENUMPROCW callback, DWORD flags)
{
	(void)flags;
	wchar_t locale[] = L"00000409";
	callback(locale);
	return TRUE;
}

PHXAPI BOOL EnumSystemLocalesEx(LOCALE_ENUMPROCEX callback, DWORD flags, intptr_t parameter, PVOID reserved)
{
	(void)reserved;
	wchar_t locale[] = L"en-US";
	callback(locale, flags, parameter);
	return TRUE;
}

PHXAPI int lstrlenA(const char* text)
{
	return text == NULL ? 0 : (int)strlen(text);
}

PHXAPI int lstrlenW(const wchar_t* text)
{
	return text == NULL ? 0 : (int)wcslen(text);
}

PHXAPI DWORD CharUpperBuffW(wchar_t* text, DWORD count)
{
	for (DWORD i = 0; i < count; i++)
		text[i] = towupper(text[i]);
	return count;
}

PHXAPI DWORD CharLowerBuffW(wchar_t* text, DWORD count)
{
	for (DWORD i = 0; i < count; i++)
		text[i] = towlower(text[i]);
	return count;
}

PHXAPI DWORD CharUpperBuffA(char* text, DWORD count)
{
	for (DWORD i = 0; i < count; i++)
		text[i] = (char)toupper((BYTE)text[i]);
	return count;
}

PHXAPI DWORD CharLowerBuffA(char* text, DWORD count)
{
	for (DWORD i = 0; i < count; i++)
		text[i] = (char)tolower((BYTE)text[i]);
	return count;
}
