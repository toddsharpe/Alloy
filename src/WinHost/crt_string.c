// The C runtime's strings for programs: the narrow and wide string functions, character classes, and conversion between UTF-8 and UTF-16
#include "host.h"
#include "crt.h"

#pragma function(strcat, wcslen, wcscpy, wcscat, wcscmp, memchr)

PHXAPI char* strncpy(char* destination, const char* source, size_t count)
{
	size_t i = 0;
	for (; i < count && source[i] != 0; i++)
		destination[i] = source[i];
	for (; i < count; i++)
		destination[i] = 0;
	return destination;
}

char* strcat(char* destination, const char* source)
{
	strcpy(destination + strlen(destination), source);
	return destination;
}

PHXAPI char* strncat(char* destination, const char* source, size_t count)
{
	char* end = destination + strlen(destination);
	size_t i = 0;
	for (; i < count && source[i] != 0; i++)
		end[i] = source[i];
	end[i] = 0;
	return destination;
}

PHXAPI char* strchr(const char* text, int c)
{
	for (;; text++)
	{
		if (*text == (char)c)
			return (char*)text;
		if (*text == 0)
			return NULL;
	}
}

PHXAPI char* strrchr(const char* text, int c)
{
	const char* found = NULL;
	for (;; text++)
	{
		if (*text == (char)c)
			found = text;
		if (*text == 0)
			return (char*)found;
	}
}

PHXAPI char* strstr(const char* text, const char* find)
{
	size_t length = strlen(find);
	if (length == 0)
		return (char*)text;
	for (; *text != 0; text++)
	{
		if (*text == *find && strncmp(text, find, length) == 0)
			return (char*)text;
	}
	return NULL;
}

PHXAPI size_t strspn(const char* text, const char* accept)
{
	size_t count = 0;
	while (text[count] != 0 && strchr(accept, text[count]) != NULL)
		count++;
	return count;
}

PHXAPI size_t strcspn(const char* text, const char* reject)
{
	size_t count = 0;
	while (text[count] != 0 && strchr(reject, text[count]) == NULL)
		count++;
	return count;
}

PHXAPI char* strpbrk(const char* text, const char* accept)
{
	text += strcspn(text, accept);
	return *text != 0 ? (char*)text : NULL;
}

PHXAPI char* strtok_s(char* text, const char* delimiters, char** context)
{
	if (text == NULL)
		text = *context;
	if (text == NULL)
		return NULL;
	text += strspn(text, delimiters);
	if (*text == 0)
	{
		*context = NULL;
		return NULL;
	}
	char* end = text + strcspn(text, delimiters);
	*context = *end != 0 ? end + 1 : NULL;
	*end = 0;
	return text;
}

PHXAPI char* strtok(char* text, const char* delimiters)
{
	static __declspec(thread) char* t_context;
	return strtok_s(text, delimiters, &t_context);
}

PHXAPI char* _strdup(const char* text)
{
	if (text == NULL)
		return NULL;
	size_t size = strlen(text) + 1;
	char* copy = (char*)malloc(size);
	if (copy != NULL)
		memcpy(copy, text, size);
	return copy;
}

PHXAPI char* strdup(const char* text)
{
	return _strdup(text);
}

PHXAPI int tolower(int c)
{
	return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

PHXAPI int toupper(int c)
{
	return c >= 'a' && c <= 'z' ? c - 32 : c;
}

PHXAPI int _tolower(int c)
{
	return c + 32;
}

PHXAPI int _toupper(int c)
{
	return c - 32;
}

PHXAPI int _strnicmp(const char* left, const char* right, size_t count)
{
	for (; count > 0; left++, right++, count--)
	{
		int a = tolower((BYTE)*left);
		int b = tolower((BYTE)*right);
		if (a != b || a == 0)
			return a - b;
	}
	return 0;
}

PHXAPI int _strcmpi(const char* left, const char* right)
{
	return _stricmp(left, right);
}

PHXAPI int _memicmp(const void* left, const void* right, size_t count)
{
	return _strnicmp((const char*)left, (const char*)right, count) == 0 ? 0 : _strnicmp((const char*)left, (const char*)right, count);
}

PHXAPI int strcoll(const char* left, const char* right)
{
	return strcmp(left, right);
}

PHXAPI int _stricoll(const char* left, const char* right)
{
	return _stricmp(left, right);
}

PHXAPI size_t strxfrm(char* destination, const char* source, size_t count)
{
	size_t length = strlen(source);
	if (count != 0)
	{
		strncpy(destination, source, count - 1);
		destination[count - 1] = 0;
	}
	return length;
}

PHXAPI char* _strlwr(char* text)
{
	for (char* at = text; *at != 0; at++)
		*at = (char)tolower((BYTE)*at);
	return text;
}

PHXAPI char* _strupr(char* text)
{
	for (char* at = text; *at != 0; at++)
		*at = (char)toupper((BYTE)*at);
	return text;
}

PHXAPI errno_t _strlwr_s(char* text, size_t size)
{
	(void)size;
	_strlwr(text);
	return 0;
}

PHXAPI errno_t _strupr_s(char* text, size_t size)
{
	(void)size;
	_strupr(text);
	return 0;
}

PHXAPI char* _strrev(char* text)
{
	size_t length = strlen(text);
	for (size_t i = 0; i < length / 2; i++)
	{
		char c = text[i];
		text[i] = text[length - 1 - i];
		text[length - 1 - i] = c;
	}
	return text;
}

void* memchr(const void* buffer, int c, size_t count)
{
	const BYTE* bytes = (const BYTE*)buffer;
	for (size_t i = 0; i < count; i++)
	{
		if (bytes[i] == (BYTE)c)
			return (void*)(bytes + i);
	}
	return NULL;
}

PHXAPI errno_t memcpy_s(void* destination, size_t size, const void* source, size_t count)
{
	if (count == 0)
		return 0;
	if (destination == NULL)
		return EINVAL;
	if (source == NULL || size < count)
	{
		memset(destination, 0, size);
		return source == NULL ? EINVAL : ERANGE;
	}
	memcpy(destination, source, count);
	return 0;
}

PHXAPI errno_t memmove_s(void* destination, size_t size, const void* source, size_t count)
{
	if (count == 0)
		return 0;
	if (destination == NULL || source == NULL)
		return EINVAL;
	if (size < count)
		return ERANGE;
	memmove(destination, source, count);
	return 0;
}

PHXAPI errno_t strcat_s(char* destination, size_t size, const char* source)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	size_t used = strnlen(destination, size);
	if (source == NULL || used == size)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = strlen(source);
	if (used + length >= size)
	{
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination + used, source, length + 1);
	return 0;
}

PHXAPI errno_t strncpy_s(char* destination, size_t size, const char* source, size_t count)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	if (source == NULL)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = strnlen(source, count);
	if (length >= size)
	{
		if (count == (size_t)-1)
		{
			memcpy(destination, source, size - 1);
			destination[size - 1] = 0;
			return STRUNCATE;
		}
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination, source, length);
	destination[length] = 0;
	return 0;
}

PHXAPI errno_t strncat_s(char* destination, size_t size, const char* source, size_t count)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	size_t used = strnlen(destination, size);
	if (source == NULL || used == size)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = strnlen(source, count);
	if (used + length >= size)
	{
		if (count == (size_t)-1)
		{
			memcpy(destination + used, source, size - used - 1);
			destination[size - 1] = 0;
			return STRUNCATE;
		}
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination + used, source, length);
	destination[used + length] = 0;
	return 0;
}

// Character classes for the C locale; the wide ones add Latin-1, Greek and Cyrillic letters, which is where case mapping is a fixed offset
PHXAPI int isupper(int c) { return c >= 'A' && c <= 'Z'; }
PHXAPI int islower(int c) { return c >= 'a' && c <= 'z'; }
PHXAPI int isalpha(int c) { return isupper(c) || islower(c); }
PHXAPI int isdigit(int c) { return c >= '0' && c <= '9'; }
PHXAPI int isxdigit(int c) { return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
PHXAPI int isspace(int c) { return c == ' ' || (c >= 9 && c <= 13); }
PHXAPI int isalnum(int c) { return isalpha(c) || isdigit(c); }
PHXAPI int isprint(int c) { return c >= 32 && c < 127; }
PHXAPI int isgraph(int c) { return c > 32 && c < 127; }
PHXAPI int iscntrl(int c) { return (c >= 0 && c < 32) || c == 127; }
PHXAPI int ispunct(int c) { return isgraph(c) && !isalnum(c); }
PHXAPI int isblank(int c) { return c == ' ' || c == '\t'; }
PHXAPI int __isascii(int c) { return c >= 0 && c < 128; }
PHXAPI int __toascii(int c) { return c & 0x7F; }
PHXAPI int __iscsym(int c) { return isalnum(c) || c == '_'; }
PHXAPI int __iscsymf(int c) { return isalpha(c) || c == '_'; }
PHXAPI int isleadbyte(int c) { (void)c; return 0; }

// The classic table behind _pctype and __pctype_func: 257 entries so that EOF indexes it too
#define PhxUpper 0x1
#define PhxLowerBit 0x2
#define PhxDigitBit 0x4
#define PhxSpace 0x8
#define PhxPunct 0x10
#define PhxControl 0x20
#define PhxBlank 0x40
#define PhxHex 0x80
#define PhxAlpha 0x100

static WORD s_ctype[257];
static BOOL s_ctypeReady;

static const WORD* PhxCtypeTable(void)
{
	if (!s_ctypeReady)
	{
		for (int c = 0; c < 128; c++)
		{
			WORD bits = 0;
			if (isupper(c))
				bits |= PhxUpper | PhxAlpha;
			if (islower(c))
				bits |= PhxLowerBit | PhxAlpha;
			if (isdigit(c))
				bits |= PhxDigitBit;
			if (isspace(c))
				bits |= PhxSpace;
			if (ispunct(c))
				bits |= PhxPunct;
			if (iscntrl(c))
				bits |= PhxControl;
			if (c == ' ')
				bits |= PhxBlank;
			if (isxdigit(c))
				bits |= PhxHex;
			s_ctype[c + 1] = bits;
		}
		s_ctypeReady = TRUE;
	}
	return s_ctype + 1;
}

PHXAPI const WORD* __pctype_func(void)
{
	return PhxCtypeTable();
}

PHXAPI const WORD** __p__pctype(void)
{
	static const WORD* s_table;
	s_table = PhxCtypeTable();
	return &s_table;
}

PHXAPI int _isctype(int c, int mask)
{
	return c >= -1 && c < 256 ? (PhxCtypeTable()[c] & mask) : 0;
}

PHXAPI int _isctype_l(int c, int mask, PVOID locale)
{
	(void)locale;
	return _isctype(c, mask);
}

PHXAPI int ___mb_cur_max_func(void)
{
	return 4;
}

PHXAPI int ___mb_cur_max_l_func(PVOID locale)
{
	(void)locale;
	return 4;
}

PHXAPI UINT ___lc_codepage_func(void)
{
	return 65001;
}

PHXAPI UINT ___lc_collate_cp_func(void)
{
	return 65001;
}

PHXAPI wint_t towlower(wint_t c)
{
	if (c < 0x80)
		return (wint_t)(c >= 'A' && c <= 'Z' ? c + 32 : c);
	if ((c >= 0xC0 && c <= 0xDE && c != 0xD7) || (c >= 0x391 && c <= 0x3AB && c != 0x3A2) || (c >= 0x410 && c <= 0x42F))
		return (wint_t)(c + 32);
	if (c >= 0x400 && c <= 0x40F)
		return (wint_t)(c + 80);
	if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && (c < 0x138 || c > 0x148) && c != 0x178 && c != 0x17F)
		return (wint_t)((c >= 0x139 && c <= 0x148) || c >= 0x179 ? (c & 1 ? c + 1 : c) : (c & 1 ? c : c + 1));
	return c;
}

PHXAPI wint_t towupper(wint_t c)
{
	if (c < 0x80)
		return (wint_t)(c >= 'a' && c <= 'z' ? c - 32 : c);
	if ((c >= 0xE0 && c <= 0xFE && c != 0xF7) || (c >= 0x3B1 && c <= 0x3CB && c != 0x3C2) || (c >= 0x430 && c <= 0x44F))
		return (wint_t)(c - 32);
	if (c >= 0x450 && c <= 0x45F)
		return (wint_t)(c - 80);
	if (c == 0xFF)
		return 0x178;
	if (c >= 0x100 && c <= 0x17F && c != 0x130 && c != 0x131 && (c < 0x138 || c > 0x148) && c != 0x178 && c != 0x17F)
		return (wint_t)((c >= 0x139 && c <= 0x148) || c >= 0x179 ? (c & 1 ? c : c - 1) : (c & 1 ? c - 1 : c));
	return c;
}

PHXAPI int iswupper(wint_t c) { return towlower(c) != c; }
PHXAPI int iswlower(wint_t c) { return towupper(c) != c || c == 0xDF; }
PHXAPI int iswalpha(wint_t c) { return c < 0x80 ? isalpha(c) : (c >= 0xC0 && c != 0xD7 && c != 0xF7 && (c < 0x2000 || c > 0x2BFF) && (c < 0xD800 || c > 0xF8FF)) || c == 0xAA || c == 0xB5 || c == 0xBA; }
PHXAPI int iswdigit(wint_t c) { return c >= '0' && c <= '9'; }
PHXAPI int iswxdigit(wint_t c) { return c < 0x80 && isxdigit(c); }
PHXAPI int iswspace(wint_t c) { return c == ' ' || (c >= 9 && c <= 13) || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) || c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000; }
PHXAPI int iswalnum(wint_t c) { return iswalpha(c) || iswdigit(c); }
PHXAPI int iswcntrl(wint_t c) { return c < 32 || (c >= 0x7F && c < 0xA0); }
PHXAPI int iswprint(wint_t c) { return !iswcntrl(c) && c != 0xFFFF && c != 0xFFFE; }
PHXAPI int iswgraph(wint_t c) { return iswprint(c) && !iswspace(c); }
PHXAPI int iswpunct(wint_t c) { return iswgraph(c) && !iswalnum(c); }
PHXAPI int iswblank(wint_t c) { return c == ' ' || c == '\t'; }
PHXAPI int iswascii(wint_t c) { return c < 0x80; }

PHXAPI int iswctype(wint_t c, WORD mask)
{
	int result = 0;
	if ((mask & PhxUpper) != 0)
		result |= iswupper(c);
	if ((mask & PhxLowerBit) != 0)
		result |= iswlower(c);
	if ((mask & PhxDigitBit) != 0)
		result |= iswdigit(c);
	if ((mask & PhxSpace) != 0)
		result |= iswspace(c);
	if ((mask & PhxPunct) != 0)
		result |= iswpunct(c);
	if ((mask & PhxControl) != 0)
		result |= iswcntrl(c);
	if ((mask & PhxBlank) != 0)
		result |= iswblank(c);
	if ((mask & PhxHex) != 0)
		result |= iswxdigit(c);
	if ((mask & PhxAlpha) != 0)
		result |= iswalpha(c);
	return result;
}

size_t wcslen(const wchar_t* text)
{
	size_t length = 0;
	while (text[length] != 0)
		length++;
	return length;
}

PHXAPI size_t wcsnlen(const wchar_t* text, size_t max)
{
	size_t length = 0;
	while (length < max && text[length] != 0)
		length++;
	return length;
}

wchar_t* wcscpy(wchar_t* destination, const wchar_t* source)
{
	wchar_t* out = destination;
	while ((*out++ = *source++) != 0)
	{
	}
	return destination;
}

PHXAPI wchar_t* wcsncpy(wchar_t* destination, const wchar_t* source, size_t count)
{
	size_t i = 0;
	for (; i < count && source[i] != 0; i++)
		destination[i] = source[i];
	for (; i < count; i++)
		destination[i] = 0;
	return destination;
}

wchar_t* wcscat(wchar_t* destination, const wchar_t* source)
{
	wcscpy(destination + wcslen(destination), source);
	return destination;
}

PHXAPI wchar_t* wcsncat(wchar_t* destination, const wchar_t* source, size_t count)
{
	wchar_t* end = destination + wcslen(destination);
	size_t i = 0;
	for (; i < count && source[i] != 0; i++)
		end[i] = source[i];
	end[i] = 0;
	return destination;
}

int wcscmp(const wchar_t* left, const wchar_t* right)
{
	for (; *left == *right; left++, right++)
	{
		if (*left == 0)
			return 0;
	}
	return *left < *right ? -1 : 1;
}

PHXAPI int _wcsicmp(const wchar_t* left, const wchar_t* right)
{
	for (;; left++, right++)
	{
		wint_t a = towlower(*left);
		wint_t b = towlower(*right);
		if (a != b)
			return a < b ? -1 : 1;
		if (a == 0)
			return 0;
	}
}

PHXAPI int _wcsnicmp(const wchar_t* left, const wchar_t* right, size_t count)
{
	for (; count > 0; left++, right++, count--)
	{
		wint_t a = towlower(*left);
		wint_t b = towlower(*right);
		if (a != b)
			return a < b ? -1 : 1;
		if (a == 0)
			return 0;
	}
	return 0;
}

PHXAPI int wcscoll(const wchar_t* left, const wchar_t* right)
{
	return wcscmp(left, right);
}

PHXAPI int _wcsicoll(const wchar_t* left, const wchar_t* right)
{
	return _wcsicmp(left, right);
}

PHXAPI size_t wcsxfrm(wchar_t* destination, const wchar_t* source, size_t count)
{
	size_t length = wcslen(source);
	if (count != 0)
	{
		wcsncpy(destination, source, count - 1);
		destination[count - 1] = 0;
	}
	return length;
}

PHXAPI wchar_t* wcschr(const wchar_t* text, wchar_t c)
{
	for (;; text++)
	{
		if (*text == c)
			return (wchar_t*)text;
		if (*text == 0)
			return NULL;
	}
}

PHXAPI wchar_t* wcsrchr(const wchar_t* text, wchar_t c)
{
	const wchar_t* found = NULL;
	for (;; text++)
	{
		if (*text == c)
			found = text;
		if (*text == 0)
			return (wchar_t*)found;
	}
}

PHXAPI wchar_t* wcsstr(const wchar_t* text, const wchar_t* find)
{
	size_t length = wcslen(find);
	if (length == 0)
		return (wchar_t*)text;
	for (; *text != 0; text++)
	{
		if (*text == *find && wcsncmp(text, find, length) == 0)
			return (wchar_t*)text;
	}
	return NULL;
}

PHXAPI size_t wcsspn(const wchar_t* text, const wchar_t* accept)
{
	size_t count = 0;
	while (text[count] != 0 && wcschr(accept, text[count]) != NULL)
		count++;
	return count;
}

PHXAPI size_t wcscspn(const wchar_t* text, const wchar_t* reject)
{
	size_t count = 0;
	while (text[count] != 0 && wcschr(reject, text[count]) == NULL)
		count++;
	return count;
}

PHXAPI wchar_t* wcspbrk(const wchar_t* text, const wchar_t* accept)
{
	text += wcscspn(text, accept);
	return *text != 0 ? (wchar_t*)text : NULL;
}

PHXAPI wchar_t* wcstok_s(wchar_t* text, const wchar_t* delimiters, wchar_t** context)
{
	if (text == NULL)
		text = *context;
	if (text == NULL)
		return NULL;
	text += wcsspn(text, delimiters);
	if (*text == 0)
	{
		*context = NULL;
		return NULL;
	}
	wchar_t* end = text + wcscspn(text, delimiters);
	*context = *end != 0 ? end + 1 : NULL;
	*end = 0;
	return text;
}

// The UCRT's wcstok takes the context as C11 has it; msvcrt's two-argument one keeps it per thread
PHXAPI wchar_t* wcstok(wchar_t* text, const wchar_t* delimiters, wchar_t** context)
{
	static __declspec(thread) wchar_t* t_context;
	return wcstok_s(text, delimiters, context != NULL ? context : &t_context);
}

PHXAPI wchar_t* _wcsdup(const wchar_t* text)
{
	if (text == NULL)
		return NULL;
	size_t size = (wcslen(text) + 1) * sizeof(wchar_t);
	wchar_t* copy = (wchar_t*)malloc(size);
	if (copy != NULL)
		memcpy(copy, text, size);
	return copy;
}

PHXAPI wchar_t* _wcslwr(wchar_t* text)
{
	for (wchar_t* at = text; *at != 0; at++)
		*at = towlower(*at);
	return text;
}

PHXAPI wchar_t* _wcsupr(wchar_t* text)
{
	for (wchar_t* at = text; *at != 0; at++)
		*at = towupper(*at);
	return text;
}

PHXAPI errno_t _wcslwr_s(wchar_t* text, size_t size)
{
	(void)size;
	_wcslwr(text);
	return 0;
}

PHXAPI errno_t _wcsupr_s(wchar_t* text, size_t size)
{
	(void)size;
	_wcsupr(text);
	return 0;
}

PHXAPI wchar_t* _wcsrev(wchar_t* text)
{
	size_t length = wcslen(text);
	for (size_t i = 0; i < length / 2; i++)
	{
		wchar_t c = text[i];
		text[i] = text[length - 1 - i];
		text[length - 1 - i] = c;
	}
	return text;
}

PHXAPI errno_t wcscpy_s(wchar_t* destination, size_t size, const wchar_t* source)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	if (source == NULL)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = wcslen(source);
	if (length >= size)
	{
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination, source, (length + 1) * sizeof(wchar_t));
	return 0;
}

PHXAPI errno_t wcscat_s(wchar_t* destination, size_t size, const wchar_t* source)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	size_t used = wcsnlen(destination, size);
	if (source == NULL || used == size)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = wcslen(source);
	if (used + length >= size)
	{
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination + used, source, (length + 1) * sizeof(wchar_t));
	return 0;
}

PHXAPI errno_t wcsncpy_s(wchar_t* destination, size_t size, const wchar_t* source, size_t count)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	if (source == NULL)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = wcsnlen(source, count);
	if (length >= size)
	{
		if (count == (size_t)-1)
		{
			memcpy(destination, source, (size - 1) * sizeof(wchar_t));
			destination[size - 1] = 0;
			return STRUNCATE;
		}
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination, source, length * sizeof(wchar_t));
	destination[length] = 0;
	return 0;
}

PHXAPI errno_t wcsncat_s(wchar_t* destination, size_t size, const wchar_t* source, size_t count)
{
	if (destination == NULL || size == 0)
		return EINVAL;
	size_t used = wcsnlen(destination, size);
	if (source == NULL || used == size)
	{
		destination[0] = 0;
		return EINVAL;
	}
	size_t length = wcsnlen(source, count);
	if (used + length >= size)
	{
		destination[0] = 0;
		return ERANGE;
	}
	memcpy(destination + used, source, length * sizeof(wchar_t));
	destination[used + length] = 0;
	return 0;
}

PHXAPI wchar_t* wmemchr(const wchar_t* buffer, wchar_t c, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		if (buffer[i] == c)
			return (wchar_t*)(buffer + i);
	}
	return NULL;
}

PHXAPI int wmemcmp(const wchar_t* left, const wchar_t* right, size_t count)
{
	for (size_t i = 0; i < count; i++)
	{
		if (left[i] != right[i])
			return left[i] < right[i] ? -1 : 1;
	}
	return 0;
}

PHXAPI wchar_t* wmemcpy(wchar_t* destination, const wchar_t* source, size_t count)
{
	return (wchar_t*)memcpy(destination, source, count * sizeof(wchar_t));
}

PHXAPI wchar_t* wmemmove(wchar_t* destination, const wchar_t* source, size_t count)
{
	return (wchar_t*)memmove(destination, source, count * sizeof(wchar_t));
}

PHXAPI wchar_t* wmemset(wchar_t* destination, wchar_t c, size_t count)
{
	for (size_t i = 0; i < count; i++)
		destination[i] = c;
	return destination;
}

// The runtime's multibyte encoding is UTF-8 throughout, as the console's is
static int PhxDecodeUtf8(const BYTE* bytes, size_t count, DWORD* code)
{
	if (count == 0)
		return -2;
	BYTE lead = bytes[0];
	if (lead < 0x80)
	{
		*code = lead;
		return 1;
	}
	int length = lead >= 0xF0 && lead <= 0xF4 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC2 && lead < 0xE0 ? 2 : 0;
	if (length == 0 || lead > 0xF4)
		return -1;
	if (count < (size_t)length)
		return -2;
	DWORD value = lead & (0xFF >> (length + 1));
	for (int i = 1; i < length; i++)
	{
		if ((bytes[i] & 0xC0) != 0x80)
			return -1;
		value = (value << 6) | (bytes[i] & 0x3F);
	}
	if ((length == 3 && value < 0x800) || (length == 4 && (value < 0x10000 || value > 0x10FFFF)) || (value >= 0xD800 && value <= 0xDFFF))
		return -1;
	*code = value;
	return length;
}

static int PhxEncodeUtf8Code(DWORD code, char* out)
{
	if (code < 0x80)
	{
		out[0] = (char)code;
		return 1;
	}
	if (code < 0x800)
	{
		out[0] = (char)(0xC0 | (code >> 6));
		out[1] = (char)(0x80 | (code & 0x3F));
		return 2;
	}
	if (code < 0x10000)
	{
		out[0] = (char)(0xE0 | (code >> 12));
		out[1] = (char)(0x80 | ((code >> 6) & 0x3F));
		out[2] = (char)(0x80 | (code & 0x3F));
		return 3;
	}
	out[0] = (char)(0xF0 | (code >> 18));
	out[1] = (char)(0x80 | ((code >> 12) & 0x3F));
	out[2] = (char)(0x80 | ((code >> 6) & 0x3F));
	out[3] = (char)(0x80 | (code & 0x3F));
	return 4;
}

PHXAPI int mbtowc(wchar_t* wide, const char* bytes, size_t count)
{
	if (bytes == NULL)
		return 0;
	DWORD code;
	int length = PhxDecodeUtf8((const BYTE*)bytes, count, &code);
	if (length < 0)
	{
		errno = EILSEQ;
		return -1;
	}
	if (wide != NULL)
		*wide = code >= 0x10000 ? 0xFFFD : (wchar_t)code;
	return code == 0 ? 0 : length;
}

PHXAPI int mblen(const char* bytes, size_t count)
{
	return mbtowc(NULL, bytes, count);
}

PHXAPI int _mbtowc_l(wchar_t* wide, const char* bytes, size_t count, PVOID locale)
{
	(void)locale;
	return mbtowc(wide, bytes, count);
}

PHXAPI size_t mbrtowc(wchar_t* wide, const char* bytes, size_t count, PVOID state)
{
	(void)state;
	if (bytes == NULL)
		return 0;
	DWORD code;
	int length = PhxDecodeUtf8((const BYTE*)bytes, count, &code);
	if (length == -1)
	{
		errno = EILSEQ;
		return (size_t)-1;
	}
	if (length == -2)
		return (size_t)-2;
	if (wide != NULL)
		*wide = code >= 0x10000 ? 0xFFFD : (wchar_t)code;
	return code == 0 ? 0 : (size_t)length;
}

PHXAPI size_t mbrlen(const char* bytes, size_t count, PVOID state)
{
	return mbrtowc(NULL, bytes, count, state);
}

PHXAPI int wctomb(char* bytes, wchar_t wide)
{
	if (bytes == NULL)
		return 0;
	return PhxEncodeUtf8Code(wide, bytes);
}

PHXAPI errno_t wctomb_s(int* converted, char* bytes, size_t size, wchar_t wide)
{
	char encoded[4];
	int length = PhxEncodeUtf8Code(wide, encoded);
	if (bytes != NULL && size < (size_t)length)
		return ERANGE;
	if (bytes != NULL)
		memcpy(bytes, encoded, (size_t)length);
	if (converted != NULL)
		*converted = length;
	return 0;
}

PHXAPI size_t wcrtomb(char* bytes, wchar_t wide, PVOID state)
{
	(void)state;
	char scratch[4];
	return (size_t)PhxEncodeUtf8Code(wide, bytes != NULL ? bytes : scratch);
}

PHXAPI wint_t btowc(int c)
{
	return c >= 0 && c < 0x80 ? (wint_t)c : (wint_t)0xFFFF;
}

PHXAPI int wctob(wint_t c)
{
	return c < 0x80 ? (int)c : -1;
}

// With no destination both return the length needed, without the terminator
PHXAPI size_t mbstowcs(wchar_t* wide, const char* bytes, size_t count)
{
	size_t length = strlen(bytes);
	size_t written = 0;
	for (size_t at = 0; at < length;)
	{
		DWORD code;
		int consumed = PhxDecodeUtf8((const BYTE*)bytes + at, length - at, &code);
		if (consumed < 0)
		{
			code = (BYTE)bytes[at];
			consumed = 1;
		}
		at += (size_t)consumed;
		size_t units = code >= 0x10000 ? 2 : 1;
		if (wide != NULL)
		{
			if (written + units > count)
				return written;
			if (units == 2)
			{
				wide[written] = (wchar_t)(0xD800 + ((code - 0x10000) >> 10));
				wide[written + 1] = (wchar_t)(0xDC00 + ((code - 0x10000) & 0x3FF));
			}
			else
			{
				wide[written] = (wchar_t)code;
			}
		}
		written += units;
	}
	if (wide != NULL && written < count)
		wide[written] = 0;
	return written;
}

PHXAPI size_t wcstombs(char* bytes, const wchar_t* wide, size_t count)
{
	size_t written = 0;
	for (size_t at = 0; wide[at] != 0; at++)
	{
		DWORD code = wide[at];
		if (code >= 0xD800 && code < 0xDC00 && wide[at + 1] >= 0xDC00 && wide[at + 1] < 0xE000)
		{
			code = 0x10000 + ((code - 0xD800) << 10) + (wide[at + 1] - 0xDC00);
			at++;
		}
		char encoded[4];
		size_t length = (size_t)PhxEncodeUtf8Code(code, encoded);
		if (bytes != NULL)
		{
			if (written + length > count)
				return written;
			memcpy(bytes + written, encoded, length);
		}
		written += length;
	}
	if (bytes != NULL && written < count)
		bytes[written] = 0;
	return written;
}

PHXAPI errno_t mbstowcs_s(size_t* converted, wchar_t* wide, size_t size, const char* bytes, size_t count)
{
	size_t needed = mbstowcs(NULL, bytes, 0);
	if (wide == NULL)
	{
		if (converted != NULL)
			*converted = needed + 1;
		return 0;
	}
	size_t limit = count < size - 1 ? count : size - 1;
	if (needed > limit && count != (size_t)-1 && needed > count)
		needed = limit;
	if (needed >= size)
	{
		wide[0] = 0;
		return ERANGE;
	}
	mbstowcs(wide, bytes, needed);
	wide[needed] = 0;
	if (converted != NULL)
		*converted = needed + 1;
	return 0;
}

PHXAPI errno_t wcstombs_s(size_t* converted, char* bytes, size_t size, const wchar_t* wide, size_t count)
{
	size_t needed = wcstombs(NULL, wide, 0);
	if (bytes == NULL)
	{
		if (converted != NULL)
			*converted = needed + 1;
		return 0;
	}
	if (count != (size_t)-1 && needed > count)
		needed = count;
	if (needed >= size)
	{
		bytes[0] = 0;
		return ERANGE;
	}
	size_t written = wcstombs(bytes, wide, needed);
	bytes[written] = 0;
	if (converted != NULL)
		*converted = written + 1;
	return 0;
}

PHXAPI size_t mbsrtowcs(wchar_t* wide, const char** bytes, size_t count, PVOID state)
{
	(void)state;
	size_t written = mbstowcs(wide, *bytes, count);
	if (wide != NULL && written < count)
		*bytes = NULL;
	return written;
}

PHXAPI size_t wcsrtombs(char* bytes, const wchar_t** wide, size_t count, PVOID state)
{
	(void)state;
	size_t written = wcstombs(bytes, *wide, count);
	if (bytes != NULL && written < count)
		*wide = NULL;
	return written;
}

PHXAPI size_t _mbstrlen(const char* bytes)
{
	return mbstowcs(NULL, bytes, 0);
}
