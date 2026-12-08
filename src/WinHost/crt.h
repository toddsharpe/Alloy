// The C runtime the host exports to programs, declared for the host's own files that use it
#pragma once

typedef unsigned short wint_t;
typedef int errno_t;
typedef __int64 __time64_t;

// Compiler intrinsics the host uses
void* _ReturnAddress(void);
void* _AddressOfReturnAddress(void);
unsigned char _BitScanReverse64(unsigned long* index, unsigned __int64 mask);
unsigned char _BitScanForward64(unsigned long* index, unsigned __int64 mask);
unsigned __int64 _umul128(unsigned __int64 a, unsigned __int64 b, unsigned __int64* high);
#pragma intrinsic(_ReturnAddress, _AddressOfReturnAddress, _BitScanReverse64, _BitScanForward64, _umul128)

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
#define EINVAL 22
#define EMFILE 24
#define ENOSPC 28
#define ERANGE 34
#define EILSEQ 42
#define STRUNCATE 80

// Formatting with the layer's PhxFormatV, for the host's own messages
int PhxFormat(char* buffer, size_t capacity, const char* format, ...);
