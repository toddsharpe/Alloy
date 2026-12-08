// The C runtime the host exports to programs, declared for the host's own files that use it
#pragma once

typedef unsigned short wint_t;
typedef unsigned __int64 uintptr_t;
typedef int errno_t;
typedef __int64 __time64_t;

// Compiler intrinsics the host uses
void* _ReturnAddress(void);
void* _AddressOfReturnAddress(void);
unsigned char _BitScanReverse64(unsigned long* index, unsigned __int64 mask);
unsigned char _BitScanForward64(unsigned long* index, unsigned __int64 mask);
unsigned __int64 _umul128(unsigned __int64 a, unsigned __int64 b, unsigned __int64* high);
__int64 _InterlockedExchange64(__int64 volatile* target, __int64 value);
__int64 _InterlockedIncrement64(__int64 volatile* target);
#pragma intrinsic(_ReturnAddress, _AddressOfReturnAddress, _BitScanReverse64, _BitScanForward64, _umul128, _InterlockedExchange64, _InterlockedIncrement64)

// Strings (the layer's crt.c and crt_string.c)
size_t strnlen(const char* text, size_t max);
char* strcpy(char* destination, const char* source);
PHXAPI char* strncpy(char* destination, const char* source, size_t count);
char* strcat(char* destination, const char* source);
PHXAPI char* strchr(const char* text, int c);
PHXAPI char* strrchr(const char* text, int c);
PHXAPI char* strstr(const char* text, const char* find);
int _stricmp(const char* left, const char* right);
PHXAPI int _strnicmp(const char* left, const char* right, size_t count);
PHXAPI char* _strdup(const char* text);
void* memchr(const void* buffer, int c, size_t count);
unsigned long strtoul(const char* text, char** end, int base);
unsigned __int64 strtoull(const char* text, char** end, int base);
size_t wcslen(const wchar_t* text);
PHXAPI size_t wcsnlen(const wchar_t* text, size_t max);
wchar_t* wcscpy(wchar_t* destination, const wchar_t* source);
PHXAPI wchar_t* wcsncpy(wchar_t* destination, const wchar_t* source, size_t count);
wchar_t* wcscat(wchar_t* destination, const wchar_t* source);
PHXAPI wchar_t* wcschr(const wchar_t* text, wchar_t c);
PHXAPI wchar_t* wcsrchr(const wchar_t* text, wchar_t c);
PHXAPI wchar_t* wcsstr(const wchar_t* text, const wchar_t* find);
int wcscmp(const wchar_t* left, const wchar_t* right);
int wcsncmp(const wchar_t* left, const wchar_t* right, size_t count);
PHXAPI int _wcsicmp(const wchar_t* left, const wchar_t* right);
PHXAPI int _wcsnicmp(const wchar_t* left, const wchar_t* right, size_t count);
PHXAPI wchar_t* _wcsdup(const wchar_t* text);
PHXAPI int isalpha(int c);
PHXAPI int isdigit(int c);
PHXAPI int isxdigit(int c);
PHXAPI int isspace(int c);
PHXAPI int iswspace(wint_t c);
PHXAPI int tolower(int c);
PHXAPI int toupper(int c);
PHXAPI wint_t towlower(wint_t c);
PHXAPI wint_t towupper(wint_t c);
PHXAPI void* realloc(void* block, size_t size);
PHXAPI size_t _msize(void* block);

// errno, per thread
PHXAPI int* _errno(void);
#define errno (*_errno())
#define EPERM 1
#define ENOENT 2
#define EIO 5
#define EBADF 9
#define ENOMEM 12
#define EACCES 13
#define EEXIST 17
#define ENOTDIR 20
#define EINVAL 22
#define EMFILE 24
#define ENOSPC 28
#define EDOM 33
#define ERANGE 34
#define ENOTEMPTY 41
#define EOVERFLOW 132
#define EILSEQ 42
#define STRUNCATE 80

// Formatting for the host's own text, by the printf programs get: always terminated, and the length is what was written
int PhxFormat(char* buffer, size_t capacity, const char* format, ...);

// printf's engine (crt_printf.c): an output takes units of the kind it says it is, chars or wchar_ts, and counts them
typedef struct PhxOutput
{
	void (*Write)(struct PhxOutput* output, const void* units, size_t count);
	BOOL Wide;
	int Total;
} PhxOutput;

int PhxPrintf(PhxOutput* output, BOOL wideFormat, const void* format, va_list arguments, unsigned __int64 options);

// Streams (crt_stdio.c); PhxStreamWrite and PhxStreamPrinted are called with the stream locked
typedef struct PhxStream FILE;
PHXAPI FILE* __acrt_iob_func(unsigned index);
#define stdin (__acrt_iob_func(0))
#define stdout (__acrt_iob_func(1))
#define stderr (__acrt_iob_func(2))
void PhxInitializeStreams(void);
void PhxLockStream(FILE* stream);
void PhxUnlockStream(FILE* stream);
size_t PhxStreamWrite(FILE* stream, const void* bytes, size_t count);
void PhxStreamPrinted(FILE* stream);
void PhxFlushStreams(void);
int PhxStreamGet(FILE* stream);
void PhxStreamUnget(FILE* stream, int value);
int PhxStreamGetWide(FILE* stream);
void PhxStreamUngetWide(FILE* stream, int value);
PHXAPI int fputs(const char* text, FILE* stream);
PHXAPI int fflush(FILE* stream);
int __stdio_common_vsprintf(unsigned __int64 options, char* buffer, size_t count, const char* format, PVOID locale, va_list arguments);

// Startup and exit (crt_start.c)
void PhxInitializeRuntime(void);
void PhxInitializeOldRuntime(void);
int _crt_atexit(_PVFV function);
int _crt_at_quick_exit(_PVFV function);
void PhxStartClock(void);
PHXAPI void _cexit(void);
PHXAPI __declspec(noreturn) void exit(int code);
PHXAPI __declspec(noreturn) void _exit(int code);

// Numbers (crt_convert.c)
PHXAPI double strtod(const char* text, char** end);
PHXAPI long strtol(const char* text, char** end, int base);
PHXAPI __int64 strtoll(const char* text, char** end, int base);
