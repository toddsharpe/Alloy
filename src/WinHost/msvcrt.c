// msvcrt.dll as the programs built for it expect: the start-up calls and the variables they read directly, the stream table by its old layout, printf and scanf by name with that DLL's habits, and the names whose sizes it fixed before the UCRT gave each size its own
#include "host.h"
#include "crt.h"

// The UCRT's option bits that make its formatting msvcrt's: %s and %c follow the format's own width, exponents have three digits; then how a full buffer ends and what is returned for one
#define PhxOldPrintf (4 | 8 | 16)
#define PhxOldScanf (2 | 4)
#define PhxLegacyEnd 1
#define PhxStandardCount 2
#define PhxSecureScanf 1
#define PhxOldLocks 64
#define EOF (-1)
#define WEOF ((wint_t)0xFFFF)

#define PHX_ALIAS(name, target) __pragma(comment(linker, "/EXPORT:" #name "=" #target))

typedef struct
{
	int NewMode;
} PhxOldStartupInfo;

typedef void (*PhxOldMathError)(void);

int __stdio_common_vsprintf_s(unsigned __int64 options, char* buffer, size_t count, const char* format, PVOID locale, va_list arguments);
int __stdio_common_vsnprintf_s(unsigned __int64 options, char* buffer, size_t count, size_t maxCount, const char* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vswprintf(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vswprintf_s(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vsnwprintf_s(unsigned __int64 options, wchar_t* buffer, size_t count, size_t maxCount, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfprintf(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfwprintf(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfprintf_s(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfwprintf_s(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vsscanf(unsigned __int64 options, const char* buffer, size_t count, const char* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vswscanf(unsigned __int64 options, const wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfscanf(unsigned __int64 options, FILE* stream, const char* format, PVOID locale, va_list arguments);
PHXAPI int __stdio_common_vfwscanf(unsigned __int64 options, FILE* stream, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int fputc(int value, FILE* stream);
PHXAPI int fgetc(FILE* stream);
PHXAPI wint_t fputwc(wchar_t value, FILE* stream);
PHXAPI wint_t fgetwc(FILE* stream);
PHXAPI size_t fread(void* buffer, size_t size, size_t count, FILE* stream);
PHXAPI size_t fwrite(const void* buffer, size_t size, size_t count, FILE* stream);
PHXAPI int _set_new_mode(int mode);
PHXAPI void _set_app_type(int type);
PHXAPI char* strerror(int error);
PHXAPI const WORD* __pctype_func(void);
PHXAPI double hypot(double x, double y);
PHXAPI void GetLocalTime(SYSTEMTIME* time);
HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* data);
BOOL FindNextFileW(HANDLE find, WIN32_FIND_DATAW* data);
BOOL FindClose(HANDLE find);
PHXAPI wchar_t* wcspbrk(const wchar_t* text, const wchar_t* accept);
PHXAPI void qsort(void* base, size_t count, size_t size, int (*compare)(const void*, const void*));
extern int __argc;
extern char** __argv;
extern wchar_t** __wargv;
extern char** _environ;
extern wchar_t** _wenviron;

// The variables old programs import as data; the arguments and the environment are with the code that builds them (crt_start.c), the stream table and the two file modes with the streams
PHXAPI char* _acmdln;
PHXAPI wchar_t* _wcmdln;
PHXAPI char** __initenv;
PHXAPI wchar_t** __winitenv;
PHXAPI double _HUGE;
PHXAPI long _timezone;
PHXAPI int _daylight;
PHXAPI long _dstbias;
PHXAPI char* _tzname[2] = { "UTC", "UTC" };
PHXAPI unsigned int _osplatform = 2;
PHXAPI unsigned int _osver = 19045;
PHXAPI unsigned int _winver = 0x0A00;
PHXAPI unsigned int _winmajor = 10;
PHXAPI unsigned int _winminor;
PHXAPI int __mb_cur_max = 1;
PHXAPI const WORD* _pctype;
PHXAPI int _sys_nerr = 43;
PHXAPI char* _sys_errlist[44];

static CRITICAL_SECTION s_oldLocks[PhxOldLocks];
static BOOL s_expanded;

// Called once the arguments and the environment have been built
void PhxInitializeOldRuntime(void)
{
	ULONGLONG infinity = 0x7FF0000000000000ull;
	memcpy(&_HUGE, &infinity, sizeof(_HUGE));
	_acmdln = g_host.CommandLineA;
	_wcmdln = g_host.CommandLineW;
	__initenv = _environ;
	__winitenv = _wenviron;
	_pctype = __pctype_func();
	for (int i = 0; i < _sys_nerr; i++)
		_sys_errlist[i] = _strdup(strerror(i));
	_sys_errlist[_sys_nerr] = _sys_errlist[0];
	for (int i = 0; i < PhxOldLocks; i++)
		InitializeCriticalSection(&s_oldLocks[i]);
}

static int PhxCompareNames(const void* left, const void* right)
{
	return wcscmp(*(wchar_t* const*)left, *(wchar_t* const*)right);
}

// msvcrt's start-up can expand * and ? in the arguments, as a shell would elsewhere: one that matches files becomes their names in order, with the directory it named, and one that matches nothing stays as written; quote marks do not spare an argument, as they do not on Windows
static void PhxExpandWildcards(void)
{
	int capacity = __argc + 16, count = 0;
	wchar_t** expanded = (wchar_t**)malloc(((size_t)capacity + 1) * sizeof(wchar_t*));
	for (int i = 0; i < __argc; i++)
	{
		wchar_t* argument = __wargv[i];
		int first = count;
		WIN32_FIND_DATAW found;
		HANDLE search = i == 0 || wcspbrk(argument, L"*?") == NULL ? INVALID_HANDLE_VALUE : FindFirstFileW(argument, &found);
		size_t prefix = 0;
		for (size_t at = 0; argument[at] != 0; at++)
		{
			if (argument[at] == '\\' || argument[at] == '/' || argument[at] == ':')
				prefix = at + 1;
		}
		for (BOOL more = search != INVALID_HANDLE_VALUE; more; more = FindNextFileW(search, &found))
		{
			if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
				continue;
			if (count == capacity)
				expanded = (wchar_t**)realloc(expanded, ((size_t)(capacity *= 2) + 1) * sizeof(wchar_t*));
			wchar_t* name = (wchar_t*)malloc((prefix + wcslen(found.cFileName) + 1) * sizeof(wchar_t));
			memcpy(name, argument, prefix * sizeof(wchar_t));
			wcscpy(name + prefix, found.cFileName);
			expanded[count++] = name;
		}
		if (search != INVALID_HANDLE_VALUE)
			FindClose(search);
		if (count != first)
		{
			qsort(expanded + first, (size_t)(count - first), sizeof(wchar_t*), PhxCompareNames);
			continue;
		}
		if (count == capacity)
			expanded = (wchar_t**)realloc(expanded, ((size_t)(capacity *= 2) + 1) * sizeof(wchar_t*));
		expanded[count++] = argument;
	}
	expanded[count] = NULL;
	char** narrow = (char**)malloc(((size_t)count + 1) * sizeof(char*));
	for (int i = 0; i < count; i++)
		narrow[i] = PhxAnsiFromWide(expanded[i]);
	narrow[count] = NULL;
	__wargv = expanded;
	__argv = narrow;
	__argc = count;
}

static void PhxOldArguments(int wildcards, PhxOldStartupInfo* information)
{
	if (wildcards != 0 && !s_expanded)
	{
		s_expanded = TRUE;
		PhxExpandWildcards();
	}
	if (information != NULL)
		_set_new_mode(information->NewMode);
}

PHXAPI int __getmainargs(int* count, char*** arguments, char*** environment, int wildcards, PhxOldStartupInfo* information)
{
	PhxOldArguments(wildcards, information);
	*count = __argc;
	*arguments = __argv;
	*environment = _environ;
	return 0;
}

PHXAPI int __wgetmainargs(int* count, wchar_t*** arguments, wchar_t*** environment, int wildcards, PhxOldStartupInfo* information)
{
	PhxOldArguments(wildcards, information);
	*count = __argc;
	*arguments = __wargv;
	*environment = _wenviron;
	return 0;
}

PHXAPI void __set_app_type(int type)
{
	_set_app_type(type);
}

// The start-up code's way out when the runtime cannot begin: the old numbered message and exit code 255
PHXAPI __declspec(noreturn) void _amsg_exit(int code)
{
	char line[48];
	PhxFormat(line, sizeof(line), "runtime error R6%03d\r\n", code);
	fputs(line, stderr);
	_exit(255);
}

PHXAPI int __lconv_init(void)
{
	return 0;
}

// A DLL keeps its own list of functions to call when it unloads; this adds one to the list the DLL's start-up code holds, growing it
PHXAPI _PVFV __dllonexit(_PVFV function, _PVFV** begin, _PVFV** end)
{
	size_t count = (size_t)(*end - *begin);
	_PVFV* grown = (_PVFV*)realloc(*begin, (count + 1) * sizeof(_PVFV));
	if (grown == NULL)
		return NULL;
	grown[count] = function;
	*begin = grown;
	*end = grown + count + 1;
	return function;
}

// The runtime's numbered locks, which old start-up code takes around its exit lists
PHXAPI void _lock(int number)
{
	if (number >= 0 && number < PhxOldLocks)
		EnterCriticalSection(&s_oldLocks[number]);
}

PHXAPI void _unlock(int number)
{
	if (number >= 0 && number < PhxOldLocks)
		LeaveCriticalSection(&s_oldLocks[number]);
}

PHXAPI FILE* __iob_func(void)
{
	return stdin;
}

// What the old getc and putc macros call when the buffer they look at is used up, which here it always is
PHXAPI int _filbuf(FILE* stream)
{
	return fgetc(stream);
}

PHXAPI int _flsbuf(int value, FILE* stream)
{
	return fputc(value & 0xFF, stream);
}

PHXAPI int _getw(FILE* stream)
{
	int value;
	return fread(&value, sizeof(value), 1, stream) == 1 ? value : EOF;
}

PHXAPI int _putw(int value, FILE* stream)
{
	return fwrite(&value, sizeof(value), 1, stream) == 1 ? value : EOF;
}

PHXAPI wint_t getwchar(void)
{
	return fgetwc(stdin);
}

PHXAPI wint_t _fgetwchar(void)
{
	return fgetwc(stdin);
}

PHXAPI wint_t _fputwchar(wchar_t value)
{
	return fputwc(value, stdout);
}

// A line from standard input without its end, into a buffer whose size the caller does not say
PHXAPI char* gets(char* buffer)
{
	size_t length = 0;
	int value = fgetc(stdin);
	if (value == EOF)
		return NULL;
	for (; value != EOF && value != '\n'; value = fgetc(stdin))
		buffer[length++] = (char)value;
	buffer[length] = 0;
	return buffer;
}

// printf by name. To a stream:
PHXAPI int vfprintf(FILE* stream, const char* format, va_list arguments)
{
	return __stdio_common_vfprintf(PhxOldPrintf, stream, format, NULL, arguments);
}

PHXAPI int fprintf(FILE* stream, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfprintf(stream, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vprintf(const char* format, va_list arguments)
{
	return vfprintf(stdout, format, arguments);
}

PHXAPI int printf(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfprintf(stdout, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vfwprintf(FILE* stream, const wchar_t* format, va_list arguments)
{
	return __stdio_common_vfwprintf(PhxOldPrintf, stream, format, NULL, arguments);
}

PHXAPI int fwprintf(FILE* stream, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfwprintf(stream, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vwprintf(const wchar_t* format, va_list arguments)
{
	return vfwprintf(stdout, format, arguments);
}

PHXAPI int wprintf(const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfwprintf(stdout, format, arguments);
	va_end(arguments);
	return result;
}

// To a buffer with a count: a result that does not fit is -1 and has no terminator, as this DLL has always had it; vsnprintf here is the same function, not C99's
PHXAPI int _vsnprintf(char* buffer, size_t count, const char* format, va_list arguments)
{
	int result = __stdio_common_vsprintf(PhxOldPrintf | PhxLegacyEnd, buffer, count, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHX_ALIAS(vsnprintf, _vsnprintf)

PHXAPI int _snprintf(char* buffer, size_t count, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnprintf(buffer, count, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _vsnwprintf(wchar_t* buffer, size_t count, const wchar_t* format, va_list arguments)
{
	int result = __stdio_common_vswprintf(PhxOldPrintf | PhxLegacyEnd, buffer, count, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHXAPI int _snwprintf(wchar_t* buffer, size_t count, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnwprintf(buffer, count, format, arguments);
	va_end(arguments);
	return result;
}

// To a buffer of no stated size; this DLL's swprintf and vswprintf are of that kind too, having been made before the standard gave them a count
PHXAPI int vsprintf(char* buffer, const char* format, va_list arguments)
{
	return _vsnprintf(buffer, (size_t)-1, format, arguments);
}

PHXAPI int sprintf(char* buffer, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnprintf(buffer, (size_t)-1, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vswprintf(wchar_t* buffer, const wchar_t* format, va_list arguments)
{
	return _vsnwprintf(buffer, (size_t)-1, format, arguments);
}

PHX_ALIAS(_vswprintf, vswprintf)

PHXAPI int swprintf(wchar_t* buffer, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnwprintf(buffer, (size_t)-1, format, arguments);
	va_end(arguments);
	return result;
}

PHX_ALIAS(_swprintf, swprintf)

// The length a format would come to
PHXAPI int _vscprintf(const char* format, va_list arguments)
{
	return __stdio_common_vsprintf(PhxOldPrintf | PhxStandardCount, NULL, 0, format, NULL, arguments);
}

PHXAPI int _scprintf(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vscprintf(format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _vscwprintf(const wchar_t* format, va_list arguments)
{
	return __stdio_common_vswprintf(PhxOldPrintf | PhxStandardCount, NULL, 0, format, NULL, arguments);
}

PHXAPI int _scwprintf(const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vscwprintf(format, arguments);
	va_end(arguments);
	return result;
}

// The checked forms, which refuse what does not fit
PHXAPI int vsprintf_s(char* buffer, size_t size, const char* format, va_list arguments)
{
	int result = __stdio_common_vsprintf_s(PhxOldPrintf, buffer, size, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHXAPI int sprintf_s(char* buffer, size_t size, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vsprintf_s(buffer, size, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _vsnprintf_s(char* buffer, size_t size, size_t count, const char* format, va_list arguments)
{
	int result = __stdio_common_vsnprintf_s(PhxOldPrintf, buffer, size, count, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHXAPI int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnprintf_s(buffer, size, count, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vswprintf_s(wchar_t* buffer, size_t size, const wchar_t* format, va_list arguments)
{
	int result = __stdio_common_vswprintf_s(PhxOldPrintf, buffer, size, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHXAPI int swprintf_s(wchar_t* buffer, size_t size, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vswprintf_s(buffer, size, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _vsnwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, va_list arguments)
{
	int result = __stdio_common_vsnwprintf_s(PhxOldPrintf, buffer, size, count, format, NULL, arguments);
	return result < 0 ? -1 : result;
}

PHXAPI int _snwprintf_s(wchar_t* buffer, size_t size, size_t count, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = _vsnwprintf_s(buffer, size, count, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vfprintf_s(FILE* stream, const char* format, va_list arguments)
{
	return __stdio_common_vfprintf_s(PhxOldPrintf, stream, format, NULL, arguments);
}

PHXAPI int fprintf_s(FILE* stream, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfprintf_s(stream, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vprintf_s(const char* format, va_list arguments)
{
	return vfprintf_s(stdout, format, arguments);
}

PHXAPI int printf_s(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfprintf_s(stdout, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vfwprintf_s(FILE* stream, const wchar_t* format, va_list arguments)
{
	return __stdio_common_vfwprintf_s(PhxOldPrintf, stream, format, NULL, arguments);
}

PHXAPI int fwprintf_s(FILE* stream, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfwprintf_s(stream, format, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int vwprintf_s(const wchar_t* format, va_list arguments)
{
	return vfwprintf_s(stdout, format, arguments);
}

PHXAPI int wprintf_s(const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfwprintf_s(stdout, format, arguments);
	va_end(arguments);
	return result;
}

// scanf by name, from text, a stream or standard input
PHXAPI int sscanf(const char* text, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vsscanf(PhxOldScanf, text, (size_t)-1, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _snscanf(const char* text, size_t count, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vsscanf(PhxOldScanf, text, count, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int fscanf(FILE* stream, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfscanf(PhxOldScanf, stream, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int scanf(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfscanf(PhxOldScanf, stdin, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int swscanf(const wchar_t* text, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vswscanf(PhxOldScanf, text, (size_t)-1, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int _snwscanf(const wchar_t* text, size_t count, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vswscanf(PhxOldScanf, text, count, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int fwscanf(FILE* stream, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfwscanf(PhxOldScanf, stream, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int wscanf(const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfwscanf(PhxOldScanf, stdin, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int sscanf_s(const char* text, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vsscanf(PhxOldScanf | PhxSecureScanf, text, (size_t)-1, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int fscanf_s(FILE* stream, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfscanf(PhxOldScanf | PhxSecureScanf, stream, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int scanf_s(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfscanf(PhxOldScanf | PhxSecureScanf, stdin, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int swscanf_s(const wchar_t* text, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vswscanf(PhxOldScanf | PhxSecureScanf, text, (size_t)-1, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int fwscanf_s(FILE* stream, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfwscanf(PhxOldScanf | PhxSecureScanf, stream, format, NULL, arguments);
	va_end(arguments);
	return result;
}

PHXAPI int wscanf_s(const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = __stdio_common_vfwscanf(PhxOldScanf | PhxSecureScanf, stdin, format, NULL, arguments);
	va_end(arguments);
	return result;
}

// Names this DLL gave one size, which on x64 is the 64-bit time and, for the plain stat and find names, a 32-bit length; the functions are the UCRT's under their exact names
PHX_ALIAS(time, _time64)
PHX_ALIAS(localtime, _localtime64)
PHX_ALIAS(gmtime, _gmtime64)
PHX_ALIAS(mktime, _mktime64)
PHX_ALIAS(ctime, _ctime64)
PHX_ALIAS(difftime, _difftime64)
PHX_ALIAS(_ftime, _ftime64)
PHX_ALIAS(_mkgmtime, _mkgmtime64)
PHX_ALIAS(_stat, _stat64i32)
PHX_ALIAS(_stati64, _stat64)
PHX_ALIAS(_fstat, _fstat64i32)
PHX_ALIAS(_fstati64, _fstat64)
PHX_ALIAS(_wstat, _wstat64i32)
PHX_ALIAS(_wstati64, _wstat64)
PHX_ALIAS(_findfirst, _findfirst64i32)
PHX_ALIAS(_findnext, _findnext64i32)
PHX_ALIAS(_findfirsti64, _findfirst64)
PHX_ALIAS(_findnexti64, _findnext64)
PHX_ALIAS(_wfindfirst, _wfindfirst64i32)
PHX_ALIAS(_wfindnext, _wfindnext64i32)
PHX_ALIAS(_wfindfirsti64, _wfindfirst64)
PHX_ALIAS(_wfindnexti64, _wfindnext64)
PHX_ALIAS(_utime, _utime64)
PHX_ALIAS(_wutime, _wutime64)
PHX_ALIAS(_futime, _futime64)

// With one locale, C, comparing for collation is comparing; and the old spellings of setjmp and iswctype
PHX_ALIAS(_strncoll, strncmp)
PHX_ALIAS(_strnicoll, _strnicmp)
PHX_ALIAS(_wcsncoll, wcsncmp)
PHX_ALIAS(_wcsnicoll, _wcsnicmp)
PHX_ALIAS(_setjmp, __intrinsic_setjmp)
PHX_ALIAS(setjmp, __intrinsic_setjmp)
PHX_ALIAS(_setjmpex, __intrinsic_setjmpex)
PHX_ALIAS(is_wctype, iswctype)

// terminate under the name a C++ compiler gives it, which this DLL exports for start-up code built as C++
__pragma(comment(linker, "/EXPORT:?terminate@@YAXXZ=terminate"))

PHXAPI wchar_t* wcstok_s(wchar_t* text, const wchar_t* delimiters, wchar_t** context);

// msvcrt's wcstok takes two arguments and keeps its place for the thread, where the UCRT's, which has the shared name, takes the place as a third: a program built for msvcrt leaves whatever was in that register, so it gets this one, under the name the loader looks for first
wchar_t* PhxOldWideToken(wchar_t* text, const wchar_t* delimiters)
{
	static __declspec(thread) wchar_t* t_place;
	return wcstok_s(text, delimiters, &t_place);
}

__pragma(comment(linker, "/EXPORT:msvcrt$wcstok=PhxOldWideToken"))

// The same variables through the functions newer headers reach them by
PHXAPI int* __p___mb_cur_max(void)
{
	return &__mb_cur_max;
}

PHXAPI long* __p__timezone(void)
{
	return &_timezone;
}

PHXAPI int* __p__daylight(void)
{
	return &_daylight;
}

PHXAPI long* __p__dstbias(void)
{
	return &_dstbias;
}

PHXAPI char** __p__tzname(void)
{
	return _tzname;
}

PHXAPI unsigned int* __p__osver(void)
{
	return &_osver;
}

PHXAPI unsigned int* __p__winver(void)
{
	return &_winver;
}

PHXAPI unsigned int* __p__winmajor(void)
{
	return &_winmajor;
}

PHXAPI unsigned int* __p__winminor(void)
{
	return &_winminor;
}

PHXAPI FILE* __p__iob(void)
{
	return stdin;
}

PHXAPI char*** __p___initenv(void)
{
	return &__initenv;
}

PHXAPI wchar_t*** __p___winitenv(void)
{
	return &__winitenv;
}

static int PhxOldFormat(char* buffer, size_t size, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int length = __stdio_common_vsprintf(PhxOldPrintf | PhxStandardCount, buffer, size, format, NULL, arguments);
	va_end(arguments);
	return length;
}

// A number's digits alone, the caller being told where the point goes and the sign: so many digits in all, the first of them the first that is not zero
PHXAPI char* _ecvt(double value, int count, int* point, int* sign)
{
	static char digits[352];
	char text[400];
	int used = 0;
	count = count < 0 ? 0 : count > 340 ? 340 : count;
	*sign = value < 0 || (value == 0 && 1.0 / value < 0);
	PhxOldFormat(text, sizeof(text), "%.*e", count > 0 ? count - 1 : 0, value < 0 ? -value : value);
	for (const char* at = text; *at != 0 && *at != 'e' && used < count; at++)
	{
		if (*at != '.')
			digits[used++] = *at;
	}
	digits[used] = 0;
	const char* exponent = strchr(text, 'e');
	*point = value == 0 || exponent == NULL ? 0 : (int)strtol(exponent + 1, NULL, 10) + 1;
	return digits;
}

// The same with the count being of digits after the point, so those before it come as well, and a number smaller than the last place leaves none
PHXAPI char* _fcvt(double value, int count, int* point, int* sign)
{
	static char digits[352];
	char text[400];
	int used = 0, whole = 0;
	BOOL leading = TRUE;
	count = count < 0 ? 0 : count > 30 ? 30 : count;
	*sign = value < 0 || (value == 0 && 1.0 / value < 0);
	PhxOldFormat(text, sizeof(text), "%.*f", count, value < 0 ? -value : value);
	const char* dot = strchr(text, '.');
	whole = dot != NULL ? (int)(dot - text) : (int)strlen(text);
	*point = whole;
	for (const char* at = text; *at != 0 && used < 350; at++)
	{
		if (*at == '.')
			continue;
		if (leading && *at == '0')
		{
			--*point;
			continue;
		}
		leading = FALSE;
		digits[used++] = *at;
	}
	digits[used] = 0;
	if (used == 0)
		*point = value == 0 ? 0 : -count;
	return digits;
}

// The shorter of the plain and the exponent forms to so many digits, in this DLL's own dress: a point even when nothing follows it
PHXAPI char* _gcvt(double value, int count, char* buffer)
{
	int point, sign;
	char* digits = _ecvt(value, count, &point, &sign);
	char* out = buffer;
	size_t length = strlen(digits);
	while (length > 1 && digits[length - 1] == '0')
		length--;
	if (sign)
		*out++ = '-';
	if (value != 0 && (point - 1 < -4 || point > count))
	{
		*out++ = digits[0];
		*out++ = '.';
		memcpy(out, digits + 1, length - 1);
		out += length - 1;
		PhxOldFormat(out, 8, "e%+04d", point - 1);
		return buffer;
	}
	if (point <= 0)
	{
		*out++ = '0';
		*out++ = '.';
		for (int i = point; i < 0 && value != 0; i++)
			*out++ = '0';
		if (value != 0)
		{
			memcpy(out, digits, length);
			out += length;
		}
		*out = 0;
		return buffer;
	}
	for (int i = 0; i < point; i++)
		*out++ = i < (int)length ? digits[i] : '0';
	*out++ = '.';
	for (int i = point; i < (int)length; i++)
		*out++ = digits[i];
	*out = 0;
	return buffer;
}

// Copies until a byte has been copied or the count runs out, and points past that byte when it was found
PHXAPI void* _memccpy(void* destination, const void* source, int value, size_t count)
{
	BYTE* to = (BYTE*)destination;
	const BYTE* from = (const BYTE*)source;
	for (size_t i = 0; i < count; i++)
	{
		to[i] = from[i];
		if (from[i] == (BYTE)value)
			return to + i + 1;
	}
	return NULL;
}

PHXAPI void _swab(char* source, char* destination, int count)
{
	for (int i = 0; i + 1 < count; i += 2)
	{
		char first = source[i];
		destination[i] = source[i + 1];
		destination[i + 1] = first;
	}
}

// The compiler knows these two by name, so each is defined under another and exported by the linker under its own
PHX_ALIAS(_strset, PhxByteSet)
PHX_ALIAS(_wcsset, PhxWideSet)
char* PhxByteSet(char* text, int value)
{
	for (char* at = text; *at != 0; at++)
		*at = (char)value;
	return text;
}

PHXAPI char* _strnset(char* text, int value, size_t count)
{
	for (size_t i = 0; i < count && text[i] != 0; i++)
		text[i] = (char)value;
	return text;
}

wchar_t* PhxWideSet(wchar_t* text, wchar_t value)
{
	for (wchar_t* at = text; *at != 0; at++)
		*at = value;
	return text;
}

PHXAPI wchar_t* _wcsnset(wchar_t* text, wchar_t value, size_t count)
{
	for (size_t i = 0; i < count && text[i] != 0; i++)
		text[i] = value;
	return text;
}

// The date and the time of day as eight characters each, in the order America writes them
PHXAPI char* _strdate(char* buffer)
{
	SYSTEMTIME now;
	GetLocalTime(&now);
	PhxOldFormat(buffer, 9, "%02d/%02d/%02d", now.wMonth, now.wDay, now.wYear % 100);
	return buffer;
}

PHXAPI char* _strtime(char* buffer)
{
	SYSTEMTIME now;
	GetLocalTime(&now);
	PhxOldFormat(buffer, 9, "%02d:%02d:%02d", now.wHour, now.wMinute, now.wSecond);
	return buffer;
}

PHXAPI void _sleep(unsigned long milliseconds)
{
	Sleep(milliseconds);
}

PHXAPI void _beep(unsigned frequency, unsigned duration)
{
	(void)frequency;
	(void)duration;
}

typedef struct
{
	double Real;
	double Imaginary;
} PhxComplex;

PHXAPI double _cabs(PhxComplex value)
{
	return hypot(value.Real, value.Imaginary);
}

// A search from the front of a table that is in no order; the second form adds what it did not find to the end and counts it
PHXAPI void* _lfind(const void* key, const void* base, unsigned int* count, unsigned int size, int (*compare)(const void*, const void*))
{
	const BYTE* at = (const BYTE*)base;
	for (unsigned int i = 0; i < *count; i++, at += size)
	{
		if (compare(key, at) == 0)
			return (void*)at;
	}
	return NULL;
}

PHXAPI void* _lsearch(const void* key, void* base, unsigned int* count, unsigned int size, int (*compare)(const void*, const void*))
{
	void* found = _lfind(key, base, count, size, compare);
	if (found != NULL)
		return found;
	found = (BYTE*)base + (size_t)*count * size;
	memcpy(found, key, size);
	++*count;
	return found;
}

// printf to the console, which here is standard output
PHXAPI int _cprintf(const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int result = vfprintf(stdout, format, arguments);
	va_end(arguments);
	return result;
}

// The multibyte string calls with a code page in which no byte leads another: each is its plain counterpart, and the few with no counterpart step by one byte
PHXAPI unsigned char _mbctype[257];

PHXAPI unsigned char* _mbsinc(const unsigned char* text)
{
	return (unsigned char*)text + 1;
}

PHXAPI unsigned char* _mbsdec(const unsigned char* start, const unsigned char* text)
{
	return text > start ? (unsigned char*)text - 1 : NULL;
}

PHXAPI unsigned char* _mbsninc(const unsigned char* text, size_t count)
{
	return text != NULL ? (unsigned char*)text + count : NULL;
}

PHXAPI unsigned int _mbsnextc(const unsigned char* text)
{
	return *text;
}

PHXAPI size_t _mbclen(const unsigned char* text)
{
	(void)text;
	return 1;
}

PHXAPI int _ismbblead(unsigned int value)
{
	(void)value;
	return 0;
}

PHXAPI int _ismbbtrail(unsigned int value)
{
	(void)value;
	return 0;
}

PHXAPI int _ismbslead(const unsigned char* start, const unsigned char* at)
{
	(void)start;
	(void)at;
	return 0;
}

PHXAPI int _ismbstrail(const unsigned char* start, const unsigned char* at)
{
	(void)start;
	(void)at;
	return 0;
}

PHXAPI int _getmbcp(void)
{
	return 0;
}

PHXAPI int _setmbcp(int codePage)
{
	(void)codePage;
	return 0;
}

PHX_ALIAS(_mbscmp, strcmp)
PHX_ALIAS(_mbsicmp, _stricmp)
PHX_ALIAS(_mbschr, strchr)
PHX_ALIAS(_mbsrchr, strrchr)
PHX_ALIAS(_mbsstr, strstr)
PHX_ALIAS(_mbslen, strlen)
PHX_ALIAS(_mbscpy, strcpy)
PHX_ALIAS(_mbscat, strcat)
PHX_ALIAS(_mbsdup, _strdup)
PHX_ALIAS(_mbstok, strtok)
PHX_ALIAS(_mbspbrk, strpbrk)
PHX_ALIAS(_mbsspn, strspn)
PHX_ALIAS(_mbscspn, strcspn)
PHX_ALIAS(_mbslwr, _strlwr)
PHX_ALIAS(_mbsupr, _strupr)
PHX_ALIAS(_mbsrev, _strrev)
PHX_ALIAS(_mbsset, PhxByteSet)
PHX_ALIAS(_mbsnset, _strnset)
PHX_ALIAS(_mbsnbset, _strnset)
PHX_ALIAS(_mbsncmp, strncmp)
PHX_ALIAS(_mbsnbcmp, strncmp)
PHX_ALIAS(_mbsnicmp, _strnicmp)
PHX_ALIAS(_mbsnbicmp, _strnicmp)
PHX_ALIAS(_mbsncpy, strncpy)
PHX_ALIAS(_mbsnbcpy, strncpy)
PHX_ALIAS(_mbsncat, strncat)
PHX_ALIAS(_mbsnbcat, strncat)
PHX_ALIAS(_mbsnbcnt, strnlen)
PHX_ALIAS(_mbsnccnt, strnlen)
PHX_ALIAS(utime, _utime64)
