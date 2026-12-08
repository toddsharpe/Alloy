// The C runtime's small general library for programs: sorting and searching, random numbers, integer arithmetic helpers, error text, assertions, and the one locale there is
#include "host.h"
#include "crt.h"

ULONG64 PhxRandom64(void);

typedef int (*PhxCompare)(const void* left, const void* right);
typedef int (*PhxCompareContext)(void* context, const void* left, const void* right);

typedef struct
{
	size_t Size;
	PhxCompare Compare;
	PhxCompareContext CompareContext;
	void* Context;
} PhxSorter;

static int PhxOrder(const PhxSorter* sorter, const BYTE* left, const BYTE* right)
{
	return sorter->CompareContext != NULL ? sorter->CompareContext(sorter->Context, left, right) : sorter->Compare(left, right);
}

static void PhxSwap(BYTE* left, BYTE* right, size_t size)
{
	for (; size > 0; size--, left++, right++)
	{
		BYTE held = *left;
		*left = *right;
		*right = held;
	}
}

// Quicksort around the median of three, the smaller side by recursion and the larger by looping, with insertion sort for short runs
static void PhxSort(const PhxSorter* sorter, BYTE* base, size_t count)
{
	size_t size = sorter->Size;
	while (count > 8)
	{
		BYTE* middle = base + (count / 2) * size;
		BYTE* last = base + (count - 1) * size;
		if (PhxOrder(sorter, base, middle) > 0)
			PhxSwap(base, middle, size);
		if (PhxOrder(sorter, base, last) > 0)
			PhxSwap(base, last, size);
		if (PhxOrder(sorter, middle, last) > 0)
			PhxSwap(middle, last, size);
		PhxSwap(base, middle, size);
		size_t low = 0;
		size_t high = count;
		for (;;)
		{
			do
			{
				low++;
			} while (low < count && PhxOrder(sorter, base + low * size, base) < 0);
			do
			{
				high--;
			} while (PhxOrder(sorter, base + high * size, base) > 0);
			if (low >= high)
				break;
			PhxSwap(base + low * size, base + high * size, size);
		}
		PhxSwap(base, base + high * size, size);
		size_t after = count - high - 1;
		if (high < after)
		{
			PhxSort(sorter, base, high);
			base += (high + 1) * size;
			count = after;
		}
		else
		{
			PhxSort(sorter, base + (high + 1) * size, after);
			count = high;
		}
	}
	for (size_t i = 1; i < count; i++)
	{
		for (size_t j = i; j > 0 && PhxOrder(sorter, base + (j - 1) * size, base + j * size) > 0; j--)
			PhxSwap(base + (j - 1) * size, base + j * size, size);
	}
}

PHXAPI void qsort(void* base, size_t count, size_t size, PhxCompare compare)
{
	PhxSorter sorter = { size, compare, NULL, NULL };
	if (base != NULL && size != 0 && compare != NULL)
		PhxSort(&sorter, (BYTE*)base, count);
}

PHXAPI void qsort_s(void* base, size_t count, size_t size, PhxCompareContext compare, void* context)
{
	PhxSorter sorter = { size, NULL, compare, context };
	if (base != NULL && size != 0 && compare != NULL)
		PhxSort(&sorter, (BYTE*)base, count);
}

static void* PhxSearch(const PhxSorter* sorter, const void* key, const BYTE* base, size_t count)
{
	while (count > 0)
	{
		const BYTE* middle = base + (count / 2) * sorter->Size;
		int order = PhxOrder(sorter, (const BYTE*)key, middle);
		if (order == 0)
			return (void*)middle;
		if (order > 0)
		{
			base = middle + sorter->Size;
			count -= count / 2 + 1;
		}
		else
		{
			count /= 2;
		}
	}
	return NULL;
}

PHXAPI void* bsearch(const void* key, const void* base, size_t count, size_t size, PhxCompare compare)
{
	PhxSorter sorter = { size, compare, NULL, NULL };
	return PhxSearch(&sorter, key, (const BYTE*)base, count);
}

PHXAPI void* bsearch_s(const void* key, const void* base, size_t count, size_t size, PhxCompareContext compare, void* context)
{
	PhxSorter sorter = { size, NULL, compare, context };
	return PhxSearch(&sorter, key, (const BYTE*)base, count);
}

// Microsoft's generator and its constants, a seed per thread: programs print what it returns
static __declspec(thread) unsigned long t_seed = 1;

PHXAPI void srand(unsigned seed)
{
	t_seed = seed;
}

PHXAPI int rand(void)
{
	t_seed = t_seed * 214013 + 2531011;
	return (int)((t_seed >> 16) & 0x7FFF);
}

PHXAPI errno_t rand_s(unsigned* value)
{
	if (value == NULL)
		return EINVAL;
	*value = (unsigned)PhxRandom64();
	return 0;
}

#pragma function(abs, labs, llabs, _abs64)
int abs(int value)
{
	return value < 0 ? -value : value;
}

long labs(long value)
{
	return value < 0 ? -value : value;
}

__int64 llabs(__int64 value)
{
	return value < 0 ? -value : value;
}

__int64 _abs64(__int64 value)
{
	return value < 0 ? -value : value;
}

PHXAPI __int64 imaxabs(__int64 value)
{
	return value < 0 ? -value : value;
}

// div, ldiv and lldiv have prototypes built into the compiler with types of its own, so they are exported under those names from these (exports.c)
typedef struct { int Quotient; int Remainder; } PhxDivision;
typedef struct { __int64 Quotient; __int64 Remainder; } PhxLongDivision;

PhxDivision PhxDiv(int numerator, int denominator)
{
	PhxDivision result = { numerator / denominator, numerator % denominator };
	return result;
}

PhxDivision PhxLongDiv(long numerator, long denominator)
{
	PhxDivision result = { numerator / denominator, numerator % denominator };
	return result;
}

PhxLongDivision PhxLongLongDiv(__int64 numerator, __int64 denominator)
{
	PhxLongDivision result = { numerator / denominator, numerator % denominator };
	return result;
}

PHXAPI PhxLongDivision imaxdiv(__int64 numerator, __int64 denominator)
{
	PhxLongDivision result = { numerator / denominator, numerator % denominator };
	return result;
}

#pragma function(_rotl, _rotr, _lrotl, _lrotr, _rotl64, _rotr64, _byteswap_ushort, _byteswap_ulong, _byteswap_uint64)
unsigned _rotl(unsigned value, int shift)
{
	return (value << (shift & 31)) | (value >> ((32 - shift) & 31));
}

unsigned _rotr(unsigned value, int shift)
{
	return (value >> (shift & 31)) | (value << ((32 - shift) & 31));
}

unsigned long _lrotl(unsigned long value, int shift)
{
	return (value << (shift & 31)) | (value >> ((32 - shift) & 31));
}

unsigned long _lrotr(unsigned long value, int shift)
{
	return (value >> (shift & 31)) | (value << ((32 - shift) & 31));
}

unsigned __int64 _rotl64(unsigned __int64 value, int shift)
{
	return (value << (shift & 63)) | (value >> ((64 - shift) & 63));
}

unsigned __int64 _rotr64(unsigned __int64 value, int shift)
{
	return (value >> (shift & 63)) | (value << ((64 - shift) & 63));
}

unsigned short _byteswap_ushort(unsigned short value)
{
	return (unsigned short)((value << 8) | (value >> 8));
}

unsigned long _byteswap_ulong(unsigned long value)
{
	return (value << 24) | ((value & 0xFF00) << 8) | ((value >> 8) & 0xFF00) | (value >> 24);
}

unsigned __int64 _byteswap_uint64(unsigned __int64 value)
{
	return ((unsigned __int64)_byteswap_ulong((unsigned long)value) << 32) | _byteswap_ulong((unsigned long)(value >> 32));
}

// The UCRT's messages for the errno values it has
static const char* const s_errors[] =
{
	"No error", "Operation not permitted", "No such file or directory", "No such process", "Interrupted function call", "Input/output error", "No such device or address", "Arg list too long",
	"Exec format error", "Bad file descriptor", "No child processes", "Resource temporarily unavailable", "Not enough space", "Permission denied", "Bad address", "Unknown error", "Resource device",
	"File exists", "Improper link", "No such device", "Not a directory", "Is a directory", "Invalid argument", "Too many open files in system", "Too many open files",
	"Inappropriate I/O control operation", "Unknown error", "File too large", "No space left on device", "Invalid seek", "Read-only file system", "Too many links", "Broken pipe", "Domain error",
	"Result too large", "Unknown error", "Resource deadlock avoided", "Unknown error", "Filename too long", "No locks available", "Function not implemented", "Directory not empty", "Illegal byte sequence",
};

#define PhxErrorCount ((int)(sizeof(s_errors) / sizeof(s_errors[0])))

static const char* PhxErrorText(int error)
{
	return error >= 0 && error < PhxErrorCount ? s_errors[error] : "Unknown error";
}

// A copy in the thread's own buffer, as the UCRT returns: two calls in one expression show the same text
PHXAPI char* strerror(int error)
{
	static __declspec(thread) char t_error[96];
	const char* message = PhxErrorText(error);
	memcpy(t_error, message, strlen(message) + 1);
	return t_error;
}

PHXAPI errno_t strerror_s(char* buffer, size_t size, int error)
{
	const char* message = PhxErrorText(error);
	if (buffer == NULL || size == 0)
		return EINVAL;
	size_t length = strlen(message);
	if (length >= size)
		length = size - 1;
	memcpy(buffer, message, length);
	buffer[length] = 0;
	return 0;
}

// The message of the current errno after a prefix, with the line end the UCRT puts on this one
PHXAPI char* _strerror(const char* prefix)
{
	static __declspec(thread) char t_message[160];
	if (prefix != NULL && prefix[0] != 0)
		PhxFormat(t_message, sizeof(t_message), "%.100s: %s\n", prefix, PhxErrorText(errno));
	else
		PhxFormat(t_message, sizeof(t_message), "%s\n", PhxErrorText(errno));
	return t_message;
}

PHXAPI wchar_t* _wcserror(int error)
{
	static __declspec(thread) wchar_t t_message[64];
	const char* message = PhxErrorText(error);
	size_t length = 0;
	for (; message[length] != 0 && length < 63; length++)
		t_message[length] = (wchar_t)message[length];
	t_message[length] = 0;
	return t_message;
}

PHXAPI void perror(const char* prefix)
{
	fflush(stdout);
	fputs(_strerror(prefix), stderr);
}

PHXAPI void _wperror(const wchar_t* prefix)
{
	char* narrow = prefix != NULL ? PhxAnsiFromWide(prefix) : NULL;
	perror(narrow);
	free(narrow);
}

PHXAPI int* __sys_nerr(void)
{
	static int s_count = PhxErrorCount;
	return &s_count;
}

PHXAPI char** __sys_errlist(void)
{
	return (char**)s_errors;
}

PHXAPI errno_t _get_errno(int* value)
{
	*value = errno;
	return 0;
}

PHXAPI errno_t _set_errno(int value)
{
	errno = value;
	return 0;
}

PHXAPI errno_t _get_doserrno(unsigned long* value)
{
	extern unsigned long* __doserrno(void);
	*value = *__doserrno();
	return 0;
}

PHXAPI errno_t _set_doserrno(unsigned long value)
{
	extern unsigned long* __doserrno(void);
	*__doserrno() = value;
	return 0;
}

// What assert expands to: the message on standard error, then abort
PHXAPI __declspec(noreturn) void _wassert(const wchar_t* message, const wchar_t* file, unsigned line)
{
	char* narrowMessage = PhxAnsiFromWide(message);
	char* narrowFile = PhxAnsiFromWide(file);
	char text[600];
	PhxFormat(text, sizeof(text), "Assertion failed: %.250s, file %.250s, line %u\n", narrowMessage, narrowFile, line);
	fflush(stdout);
	fputs(text, stderr);
	abort();
}

PHXAPI __declspec(noreturn) void _assert(const char* message, const char* file, unsigned line)
{
	char text[600];
	PhxFormat(text, sizeof(text), "Assertion failed: %.250s, file %.250s, line %u\n", message, file, line);
	fflush(stdout);
	fputs(text, stderr);
	abort();
}

PHXAPI int _getpid(void)
{
	return (int)GetCurrentProcessId();
}

// There is no command processor to hand a command to
PHXAPI int system(const char* command)
{
	if (command == NULL)
		return 0;
	errno = ENOENT;
	return -1;
}

PHXAPI int _wsystem(const wchar_t* command)
{
	if (command == NULL)
		return 0;
	errno = ENOENT;
	return -1;
}

// One locale, C with UTF-8 text: every name is accepted and that is what is in force
typedef struct
{
	char* decimal_point;
	char* thousands_sep;
	char* grouping;
	char* int_curr_symbol;
	char* currency_symbol;
	char* mon_decimal_point;
	char* mon_thousands_sep;
	char* mon_grouping;
	char* positive_sign;
	char* negative_sign;
	char int_frac_digits;
	char frac_digits;
	char p_cs_precedes;
	char p_sep_by_space;
	char n_cs_precedes;
	char n_sep_by_space;
	char p_sign_posn;
	char n_sign_posn;
	wchar_t* _W_decimal_point;
	wchar_t* _W_thousands_sep;
	wchar_t* _W_int_curr_symbol;
	wchar_t* _W_currency_symbol;
	wchar_t* _W_mon_decimal_point;
	wchar_t* _W_mon_thousands_sep;
	wchar_t* _W_positive_sign;
	wchar_t* _W_negative_sign;
} PhxLocaleConventions;

static PhxLocaleConventions s_conventions = { ".", "", "", "", "", "", "", "", "", "", 127, 127, 127, 127, 127, 127, 127, 127, L".", L"", L"", L"", L"", L"", L"", L"" };
static PVOID s_locale[2];
static wchar_t* s_localeNames[6];

PHXAPI char* setlocale(int category, const char* locale)
{
	(void)category;
	(void)locale;
	return "C";
}

PHXAPI wchar_t* _wsetlocale(int category, const wchar_t* locale)
{
	(void)category;
	(void)locale;
	return L"C";
}

PHXAPI PhxLocaleConventions* localeconv(void)
{
	return &s_conventions;
}

PHXAPI PVOID _create_locale(int category, const char* locale)
{
	(void)category;
	(void)locale;
	return s_locale;
}

PHXAPI PVOID _wcreate_locale(int category, const wchar_t* locale)
{
	(void)category;
	(void)locale;
	return s_locale;
}

PHXAPI PVOID _get_current_locale(void)
{
	return s_locale;
}

PHXAPI void _free_locale(PVOID locale)
{
	(void)locale;
}

PHXAPI wchar_t** ___lc_locale_name_func(void)
{
	return s_localeNames;
}

PHXAPI void _lock_locales(void)
{
}

PHXAPI void _unlock_locales(void)
{
}

// The count of characters in a string no longer than a limit, which the C++ library asks for by this name
PHXAPI size_t __strncnt(const char* text, size_t count)
{
	return strnlen(text, count);
}

static int (*s_newHandler)(size_t size);

// operator new calls the handler when malloc has nothing, and tries again for as long as the handler says it freed something
PHXAPI PVOID _set_new_handler(int (*handler)(size_t size))
{
	return _InterlockedExchangePointer((void* volatile*)&s_newHandler, (void*)handler);
}

int _callnewh(size_t size)
{
	int (*handler)(size_t size) = s_newHandler;
	return handler != NULL ? handler(size) : 0;
}
