// The string and path helpers small programs take from user32, shlwapi and kernel32 in place of the C runtime's: case and stepping by character, the lstr calls, wsprintf, the OEM conversions (the OEM code page being the one code page there is), trimming, searching, the Path calls, and ntdll's conversions by byte count
#include "host.h"
#include "crt.h"

#define PhxFormatLimit 1024
#define CP_ACP 0
#define PhxOldPrintf (4 | 8 | 16)
#define PhxLegacyEnd 1
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)

PHXAPI int __stdio_common_vswprintf(unsigned __int64 options, wchar_t* buffer, size_t count, const wchar_t* format, PVOID locale, va_list arguments);
PHXAPI int CompareStringW(DWORD locale, DWORD flags, const wchar_t* left, int leftCount, const wchar_t* right, int rightCount);
DWORD GetFileAttributesW(const wchar_t* name);
PHXAPI int iswalpha(wint_t c);
PHXAPI int iswalnum(wint_t c);
PHXAPI int iswupper(wint_t c);
PHXAPI int iswlower(wint_t c);
PHXAPI int iswspace(wint_t c);
PHXAPI wchar_t* wcsstr(const wchar_t* text, const wchar_t* find);
PHXAPI int _wcsnicmp(const wchar_t* left, const wchar_t* right, size_t count);

static BOOL PhxIsAtom(const void* text)
{
	return ((ULONG_PTR)text >> 16) == 0;
}

static char PhxUpperByte(char c)
{
	return c >= 'a' && c <= 'z' ? (char)(c - 32) : c;
}

static char PhxLowerByte(char c)
{
	return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

// A pointer whose upper bits are clear is a single character, converted and handed back the same way
PHXAPI wchar_t* CharUpperW(wchar_t* text)
{
	if (PhxIsAtom(text))
		return (wchar_t*)(ULONG_PTR)towupper((wchar_t)(ULONG_PTR)text);
	for (wchar_t* at = text; *at != 0; at++)
		*at = towupper(*at);
	return text;
}

PHXAPI wchar_t* CharLowerW(wchar_t* text)
{
	if (PhxIsAtom(text))
		return (wchar_t*)(ULONG_PTR)towlower((wchar_t)(ULONG_PTR)text);
	for (wchar_t* at = text; *at != 0; at++)
		*at = towlower(*at);
	return text;
}

PHXAPI char* CharUpperA(char* text)
{
	if (PhxIsAtom(text))
		return (char*)(ULONG_PTR)(BYTE)PhxUpperByte((char)(ULONG_PTR)text);
	for (char* at = text; *at != 0; at++)
		*at = PhxUpperByte(*at);
	return text;
}

PHXAPI char* CharLowerA(char* text)
{
	if (PhxIsAtom(text))
		return (char*)(ULONG_PTR)(BYTE)PhxLowerByte((char)(ULONG_PTR)text);
	for (char* at = text; *at != 0; at++)
		*at = PhxLowerByte(*at);
	return text;
}

PHXAPI wchar_t* CharNextW(const wchar_t* text)
{
	return (wchar_t*)(*text != 0 ? text + 1 : text);
}

PHXAPI wchar_t* CharPrevW(const wchar_t* start, const wchar_t* text)
{
	return (wchar_t*)(text > start ? text - 1 : start);
}

PHXAPI char* CharNextA(const char* text)
{
	return (char*)(*text != 0 ? text + 1 : text);
}

PHXAPI char* CharPrevA(const char* start, const char* text)
{
	return (char*)(text > start ? text - 1 : start);
}

PHXAPI char* CharNextExA(WORD codePage, const char* text, DWORD flags)
{
	(void)codePage;
	(void)flags;
	return CharNextA(text);
}

PHXAPI char* CharPrevExA(WORD codePage, const char* start, const char* text, DWORD flags)
{
	(void)codePage;
	(void)flags;
	return CharPrevA(start, text);
}

PHXAPI BOOL IsCharAlphaW(wchar_t c)
{
	return iswalpha(c) != 0;
}

PHXAPI BOOL IsCharAlphaNumericW(wchar_t c)
{
	return iswalnum(c) != 0;
}

PHXAPI BOOL IsCharUpperW(wchar_t c)
{
	return iswupper(c) != 0;
}

PHXAPI BOOL IsCharLowerW(wchar_t c)
{
	return iswlower(c) != 0;
}

PHXAPI BOOL IsCharAlphaA(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

PHXAPI BOOL IsCharAlphaNumericA(char c)
{
	return IsCharAlphaA(c) || (c >= '0' && c <= '9');
}

PHXAPI BOOL IsCharUpperA(char c)
{
	return c >= 'A' && c <= 'Z';
}

PHXAPI BOOL IsCharLowerA(char c)
{
	return c >= 'a' && c <= 'z';
}

// Text for the console's code page is the same text: bytes are copied, and wide text goes through the one conversion
PHXAPI BOOL CharToOemBuffA(const char* source, char* destination, DWORD count)
{
	memmove(destination, source, count);
	return TRUE;
}

PHXAPI BOOL OemToCharBuffA(const char* source, char* destination, DWORD count)
{
	memmove(destination, source, count);
	return TRUE;
}

PHXAPI BOOL CharToOemA(const char* source, char* destination)
{
	return CharToOemBuffA(source, destination, (DWORD)strlen(source) + 1);
}

PHXAPI BOOL OemToCharA(const char* source, char* destination)
{
	return OemToCharBuffA(source, destination, (DWORD)strlen(source) + 1);
}

PHXAPI BOOL CharToOemBuffW(const wchar_t* source, char* destination, DWORD count)
{
	WideCharToMultiByte(CP_ACP, 0, source, (int)count, destination, (int)count, NULL, NULL);
	return TRUE;
}

PHXAPI BOOL OemToCharBuffW(const char* source, wchar_t* destination, DWORD count)
{
	MultiByteToWideChar(CP_ACP, 0, source, (int)count, destination, (int)count);
	return TRUE;
}

PHXAPI BOOL CharToOemW(const wchar_t* source, char* destination)
{
	int needed = WideCharToMultiByte(CP_ACP, 0, source, -1, NULL, 0, NULL, NULL);
	WideCharToMultiByte(CP_ACP, 0, source, -1, destination, needed, NULL, NULL);
	return TRUE;
}

PHXAPI BOOL OemToCharW(const char* source, wchar_t* destination)
{
	int needed = MultiByteToWideChar(CP_ACP, 0, source, -1, NULL, 0);
	MultiByteToWideChar(CP_ACP, 0, source, -1, destination, needed);
	return TRUE;
}

// The lstr calls: comparison as the locale orders text, with a missing string before any other, and copies that give back the destination
static int PhxCompareText(const wchar_t* left, const wchar_t* right, int count, DWORD flags)
{
	if (left == NULL || right == NULL)
		return left == right ? 0 : left == NULL ? -1 : 1;
	int leftCount = count, rightCount = count;
	for (int i = 0; count >= 0 && i < count; i++)
	{
		if (left[i] == 0)
		{
			leftCount = i;
			break;
		}
	}
	for (int i = 0; count >= 0 && i < count; i++)
	{
		if (right[i] == 0)
		{
			rightCount = i;
			break;
		}
	}
	return CompareStringW(0x0400, flags, left, leftCount, right, rightCount) - 2;
}

static int PhxCompareBytes(const char* left, const char* right, int count, DWORD flags)
{
	if (left == NULL || right == NULL)
		return left == right ? 0 : left == NULL ? -1 : 1;
	wchar_t* wideLeft = PhxWideFromAnsi(left);
	wchar_t* wideRight = PhxWideFromAnsi(right);
	int result = PhxCompareText(wideLeft, wideRight, count, flags);
	free(wideLeft);
	free(wideRight);
	return result;
}

PHXAPI int lstrcmpW(const wchar_t* left, const wchar_t* right)
{
	return PhxCompareText(left, right, -1, 0);
}

PHXAPI int lstrcmpiW(const wchar_t* left, const wchar_t* right)
{
	return PhxCompareText(left, right, -1, 1);
}

PHXAPI int lstrcmpA(const char* left, const char* right)
{
	return PhxCompareBytes(left, right, -1, 0);
}

PHXAPI int lstrcmpiA(const char* left, const char* right)
{
	return PhxCompareBytes(left, right, -1, 1);
}

PHXAPI wchar_t* lstrcpyW(wchar_t* destination, const wchar_t* source)
{
	return destination == NULL || source == NULL ? NULL : wcscpy(destination, source);
}

PHXAPI wchar_t* lstrcatW(wchar_t* destination, const wchar_t* source)
{
	return destination == NULL || source == NULL ? NULL : wcscat(destination, source);
}

// The count is the destination's size, and the copy always ends
PHXAPI wchar_t* lstrcpynW(wchar_t* destination, const wchar_t* source, int count)
{
	int i = 0;
	if (destination == NULL || source == NULL || count <= 0)
		return NULL;
	for (; i < count - 1 && source[i] != 0; i++)
		destination[i] = source[i];
	destination[i] = 0;
	return destination;
}

PHXAPI char* lstrcpyA(char* destination, const char* source)
{
	return destination == NULL || source == NULL ? NULL : strcpy(destination, source);
}

PHXAPI char* lstrcatA(char* destination, const char* source)
{
	return destination == NULL || source == NULL ? NULL : strcat(destination, source);
}

PHXAPI char* lstrcpynA(char* destination, const char* source, int count)
{
	int i = 0;
	if (destination == NULL || source == NULL || count <= 0)
		return NULL;
	for (; i < count - 1 && source[i] != 0; i++)
		destination[i] = source[i];
	destination[i] = 0;
	return destination;
}

PHXAPI int CompareStringA(DWORD locale, DWORD flags, const char* left, int leftCount, const char* right, int rightCount)
{
	if (left == NULL || right == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	int wideLeftCount = MultiByteToWideChar(CP_ACP, 0, left, leftCount, NULL, 0);
	int wideRightCount = MultiByteToWideChar(CP_ACP, 0, right, rightCount, NULL, 0);
	wchar_t* wideLeft = (wchar_t*)malloc(((size_t)wideLeftCount + 1) * sizeof(wchar_t));
	wchar_t* wideRight = (wchar_t*)malloc(((size_t)wideRightCount + 1) * sizeof(wchar_t));
	MultiByteToWideChar(CP_ACP, 0, left, leftCount, wideLeft, wideLeftCount);
	MultiByteToWideChar(CP_ACP, 0, right, rightCount, wideRight, wideRightCount);
	int result = CompareStringW(locale, flags, wideLeft, leftCount < 0 ? -1 : wideLeftCount, wideRight, rightCount < 0 ? -1 : wideRightCount);
	free(wideLeft);
	free(wideRight);
	return result;
}

// user32's printf: the C runtime's engine in its older habits, no more than 1024 characters, and the count of what was stored
PHXAPI int wvsprintfW(wchar_t* buffer, const wchar_t* format, va_list arguments)
{
	int written = __stdio_common_vswprintf(PhxOldPrintf | PhxLegacyEnd, buffer, PhxFormatLimit + 1, format, NULL, arguments);
	if (written < 0 || written > PhxFormatLimit)
	{
		buffer[PhxFormatLimit] = 0;
		return PhxFormatLimit;
	}
	return written;
}

PHXAPI int wvsprintfA(char* buffer, const char* format, va_list arguments)
{
	int written = __stdio_common_vsprintf(PhxOldPrintf | PhxLegacyEnd, buffer, PhxFormatLimit + 1, format, NULL, arguments);
	if (written < 0 || written > PhxFormatLimit)
	{
		buffer[PhxFormatLimit] = 0;
		return PhxFormatLimit;
	}
	return written;
}

PHXAPI int wsprintfW(wchar_t* buffer, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int written = wvsprintfW(buffer, format, arguments);
	va_end(arguments);
	return written;
}

PHXAPI int wsprintfA(char* buffer, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int written = wvsprintfA(buffer, format, arguments);
	va_end(arguments);
	return written;
}

// shlwapi's bounded forms: the count is the buffer's size, the text always ends, and one that did not fit is reported as -1
PHXAPI int wvnsprintfW(wchar_t* buffer, int count, const wchar_t* format, va_list arguments)
{
	if (count <= 0)
		return -1;
	int written = __stdio_common_vswprintf(PhxOldPrintf | PhxLegacyEnd, buffer, (size_t)count, format, NULL, arguments);
	if (written < 0 || written >= count)
	{
		buffer[count - 1] = 0;
		return -1;
	}
	return written;
}

PHXAPI int wvnsprintfA(char* buffer, int count, const char* format, va_list arguments)
{
	if (count <= 0)
		return -1;
	int written = __stdio_common_vsprintf(PhxOldPrintf | PhxLegacyEnd, buffer, (size_t)count, format, NULL, arguments);
	if (written < 0 || written >= count)
	{
		buffer[count - 1] = 0;
		return -1;
	}
	return written;
}

PHXAPI int wnsprintfW(wchar_t* buffer, int count, const wchar_t* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int written = wvnsprintfW(buffer, count, format, arguments);
	va_end(arguments);
	return written;
}

PHXAPI int wnsprintfA(char* buffer, int count, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int written = wvnsprintfA(buffer, count, format, arguments);
	va_end(arguments);
	return written;
}

// Removes the given characters from both ends and says whether any were there
PHXAPI BOOL StrTrimW(wchar_t* text, const wchar_t* trim)
{
	if (text == NULL || trim == NULL)
		return FALSE;
	size_t length = wcslen(text), start = 0;
	while (length > 0 && wcschr(trim, text[length - 1]) != NULL)
		length--;
	while (start < length && wcschr(trim, text[start]) != NULL)
		start++;
	BOOL trimmed = start != 0 || text[length] != 0;
	memmove(text, text + start, (length - start) * sizeof(wchar_t));
	text[length - start] = 0;
	return trimmed;
}

PHXAPI BOOL StrTrimA(char* text, const char* trim)
{
	if (text == NULL || trim == NULL)
		return FALSE;
	size_t length = strlen(text), start = 0;
	while (length > 0 && strchr(trim, text[length - 1]) != NULL)
		length--;
	while (start < length && strchr(trim, text[start]) != NULL)
		start++;
	BOOL trimmed = start != 0 || text[length] != 0;
	memmove(text, text + start, length - start);
	text[length - start] = 0;
	return trimmed;
}

PHXAPI wchar_t* StrChrW(const wchar_t* text, wchar_t find)
{
	for (; text != NULL && *text != 0; text++)
	{
		if (*text == find)
			return (wchar_t*)text;
	}
	return NULL;
}

PHXAPI wchar_t* StrChrIW(const wchar_t* text, wchar_t find)
{
	for (; text != NULL && *text != 0; text++)
	{
		if (towlower(*text) == towlower(find))
			return (wchar_t*)text;
	}
	return NULL;
}

PHXAPI wchar_t* StrRChrW(const wchar_t* text, const wchar_t* end, wchar_t find)
{
	const wchar_t* last = NULL;
	for (; text != NULL && *text != 0 && (end == NULL || text < end); text++)
	{
		if (*text == find)
			last = text;
	}
	return (wchar_t*)last;
}

PHXAPI char* StrChrA(const char* text, WORD find)
{
	for (; text != NULL && *text != 0; text++)
	{
		if ((BYTE)*text == find)
			return (char*)text;
	}
	return NULL;
}

PHXAPI char* StrRChrA(const char* text, const char* end, WORD find)
{
	const char* last = NULL;
	for (; text != NULL && *text != 0 && (end == NULL || text < end); text++)
	{
		if ((BYTE)*text == find)
			last = text;
	}
	return (char*)last;
}

PHXAPI wchar_t* StrStrW(const wchar_t* text, const wchar_t* find)
{
	return text == NULL || find == NULL || *find == 0 ? NULL : wcsstr(text, find);
}

PHXAPI wchar_t* StrStrIW(const wchar_t* text, const wchar_t* find)
{
	if (text == NULL || find == NULL || *find == 0)
		return NULL;
	size_t length = wcslen(find);
	for (; *text != 0; text++)
	{
		if (_wcsnicmp(text, find, length) == 0)
			return (wchar_t*)text;
	}
	return NULL;
}

PHXAPI char* StrStrA(const char* text, const char* find)
{
	return text == NULL || find == NULL || *find == 0 ? NULL : strstr(text, find);
}

PHXAPI char* StrStrIA(const char* text, const char* find)
{
	if (text == NULL || find == NULL || *find == 0)
		return NULL;
	size_t length = strlen(find);
	for (; *text != 0; text++)
	{
		if (_strnicmp(text, find, length) == 0)
			return (char*)text;
	}
	return NULL;
}

PHXAPI int StrCmpW(const wchar_t* left, const wchar_t* right)
{
	return PhxCompareText(left, right, -1, 0);
}

PHXAPI int StrCmpIW(const wchar_t* left, const wchar_t* right)
{
	return PhxCompareText(left, right, -1, 1);
}

PHXAPI int StrCmpNW(const wchar_t* left, const wchar_t* right, int count)
{
	return count <= 0 ? 0 : PhxCompareText(left, right, count, 0);
}

PHXAPI int StrCmpNIW(const wchar_t* left, const wchar_t* right, int count)
{
	return count <= 0 ? 0 : PhxCompareText(left, right, count, 1);
}

PHXAPI int StrCmpNA(const char* left, const char* right, int count)
{
	return count <= 0 ? 0 : PhxCompareBytes(left, right, count, 0);
}

PHXAPI int StrCmpNIA(const char* left, const char* right, int count)
{
	return count <= 0 ? 0 : PhxCompareBytes(left, right, count, 1);
}

// Digits, with a minus sign before them if there is one, from the very first character: a blank there makes it zero
PHXAPI int StrToIntW(const wchar_t* text)
{
	int value = 0;
	BOOL negative = text != NULL && *text == '-';
	for (text += negative; text != NULL && *text >= '0' && *text <= '9'; text++)
		value = value * 10 + (*text - '0');
	return negative ? -value : value;
}

PHXAPI int StrToIntA(const char* text)
{
	int value = 0;
	BOOL negative = text != NULL && *text == '-';
	for (text += negative; text != NULL && *text >= '0' && *text <= '9'; text++)
		value = value * 10 + (*text - '0');
	return negative ? -value : value;
}

PHXAPI wchar_t* StrDupW(const wchar_t* text)
{
	size_t bytes = (wcslen(text != NULL ? text : L"") + 1) * sizeof(wchar_t);
	wchar_t* copy = (wchar_t*)LocalAlloc(0x40, bytes);
	if (copy != NULL && text != NULL)
		memcpy(copy, text, bytes);
	return copy;
}

PHXAPI char* StrDupA(const char* text)
{
	size_t bytes = strlen(text != NULL ? text : "") + 1;
	char* copy = (char*)LocalAlloc(0x40, bytes);
	if (copy != NULL && text != NULL)
		memcpy(copy, text, bytes);
	return copy;
}

static BOOL PhxIsSeparator(wchar_t c)
{
	return c == '\\' || c == '/';
}

// A path is relative unless it begins at a root or names a drive
PHXAPI BOOL PathIsRelativeW(const wchar_t* path)
{
	return path == NULL || path[0] == 0 || !(path[0] == '\\' || (path[1] == ':' && iswalpha(path[0])));
}

PHXAPI BOOL PathIsRelativeA(const char* path)
{
	return path == NULL || path[0] == 0 || !(path[0] == '\\' || (path[1] == ':' && IsCharAlphaA(path[0])));
}

PHXAPI BOOL PathIsUNCW(const wchar_t* path)
{
	return path != NULL && path[0] == '\\' && path[1] == '\\' && path[2] != '?';
}

PHXAPI BOOL PathIsRootW(const wchar_t* path)
{
	if (path == NULL || path[0] == 0)
		return FALSE;
	if (path[0] == '\\' && path[1] == 0)
		return TRUE;
	return iswalpha(path[0]) && path[1] == ':' && path[2] == '\\' && path[3] == 0;
}

// The name starts after the last separator or drive colon that has something after it
PHXAPI wchar_t* PathFindFileNameW(const wchar_t* path)
{
	const wchar_t* name = path;
	for (const wchar_t* at = path; at != NULL && *at != 0; at++)
	{
		if ((PhxIsSeparator(*at) || *at == ':') && at[1] != 0 && !PhxIsSeparator(at[1]))
			name = at + 1;
	}
	return (wchar_t*)name;
}

PHXAPI char* PathFindFileNameA(const char* path)
{
	const char* name = path;
	for (const char* at = path; at != NULL && *at != 0; at++)
	{
		if ((PhxIsSeparator(*at) || *at == ':') && at[1] != 0 && !PhxIsSeparator(at[1]))
			name = at + 1;
	}
	return (char*)name;
}

// The extension is the last dot of the last component, and the end of the path when there is none
PHXAPI wchar_t* PathFindExtensionW(const wchar_t* path)
{
	const wchar_t* dot = NULL;
	if (path == NULL)
		return NULL;
	for (; *path != 0; path++)
	{
		if (*path == '.')
			dot = path;
		else if (PhxIsSeparator(*path) || *path == ' ')
			dot = NULL;
	}
	return (wchar_t*)(dot != NULL ? dot : path);
}

PHXAPI char* PathFindExtensionA(const char* path)
{
	const char* dot = NULL;
	if (path == NULL)
		return NULL;
	for (; *path != 0; path++)
	{
		if (*path == '.')
			dot = path;
		else if (PhxIsSeparator(*path) || *path == ' ')
			dot = NULL;
	}
	return (char*)(dot != NULL ? dot : path);
}

PHXAPI BOOL PathFileExistsW(const wchar_t* path)
{
	return path != NULL && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

PHXAPI BOOL PathIsDirectoryW(const wchar_t* path)
{
	DWORD attributes = path != NULL ? GetFileAttributesW(path) : INVALID_FILE_ATTRIBUTES;
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & 0x10) != 0 ? 0x10 : 0;
}

PHXAPI BOOL PathFileExistsA(const char* path)
{
	wchar_t* wide = path != NULL ? PhxWideFromAnsi(path) : NULL;
	BOOL exists = PathFileExistsW(wide);
	free(wide);
	return exists;
}

PHXAPI BOOL PathIsDirectoryA(const char* path)
{
	wchar_t* wide = path != NULL ? PhxWideFromAnsi(path) : NULL;
	BOOL directory = PathIsDirectoryW(wide);
	free(wide);
	return directory;
}

PHXAPI void PathRemoveExtensionW(wchar_t* path)
{
	wchar_t* extension = PathFindExtensionW(path);
	if (extension != NULL)
		*extension = 0;
}

PHXAPI void PathRemoveExtensionA(char* path)
{
	char* extension = PathFindExtensionA(path);
	if (extension != NULL)
		*extension = 0;
}

PHXAPI BOOL PathRenameExtensionW(wchar_t* path, const wchar_t* extension)
{
	wchar_t* old = PathFindExtensionW(path);
	if (old == NULL || extension == NULL || (size_t)(old - path) + wcslen(extension) >= MAX_PATH)
		return FALSE;
	wcscpy(old, extension);
	return TRUE;
}

PHXAPI BOOL PathAddExtensionW(wchar_t* path, const wchar_t* extension)
{
	wchar_t* old = PathFindExtensionW(path);
	if (old == NULL || *old != 0)
		return FALSE;
	return PathRenameExtensionW(path, extension != NULL ? extension : L".exe");
}

PHXAPI void PathStripPathW(wchar_t* path)
{
	wchar_t* name = PathFindFileNameW(path);
	if (name != NULL && name != path)
		memmove(path, name, (wcslen(name) + 1) * sizeof(wchar_t));
}

PHXAPI void PathStripPathA(char* path)
{
	char* name = PathFindFileNameA(path);
	if (name != NULL && name != path)
		memmove(path, name, strlen(name) + 1);
}

// Leaves the directory: the last component goes with its separator, but a root keeps the separator that makes it one
PHXAPI BOOL PathRemoveFileSpecW(wchar_t* path)
{
	if (path == NULL || path[0] == 0)
		return FALSE;
	wchar_t* cut = path;
	wchar_t* at = path;
	if (PhxIsSeparator(at[0]) && PhxIsSeparator(at[1]))
		cut = at += 2;
	else if (PhxIsSeparator(at[0]))
		cut = ++at;
	else if (at[1] == ':')
	{
		at += 2;
		cut = PhxIsSeparator(*at) ? ++at : at;
	}
	for (; *at != 0; at++)
	{
		if (PhxIsSeparator(*at))
			cut = at;
	}
	BOOL removed = *cut != 0;
	*cut = 0;
	return removed;
}

PHXAPI wchar_t* PathAddBackslashW(wchar_t* path)
{
	size_t length = path != NULL ? wcslen(path) : MAX_PATH;
	if (length + 1 >= MAX_PATH)
		return NULL;
	if (length != 0 && path[length - 1] != '\\')
	{
		path[length++] = '\\';
		path[length] = 0;
	}
	return path + length;
}

PHXAPI wchar_t* PathRemoveBackslashW(wchar_t* path)
{
	size_t length = path != NULL ? wcslen(path) : 0;
	if (length == 0)
		return path;
	if (path[length - 1] == '\\' && !PathIsRootW(path))
		path[length - 1] = 0;
	return path + length - 1;
}

// A path without its . and .. components: one step up takes the component before it, at a root there is nothing to take, and a relative path that steps up past its own beginning becomes one from the root, as it does on Windows
PHXAPI BOOL PathCanonicalizeW(wchar_t* destination, const wchar_t* path)
{
	if (destination == NULL || path == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	size_t root = 0, used;
	if (iswalpha(path[0]) && path[1] == ':')
		root = path[2] == '\\' ? 3 : 2;
	else if (path[0] == '\\' && path[1] == '\\')
		root = 2;
	else if (path[0] == '\\')
		root = 1;
	wchar_t result[MAX_PATH];
	if (wcslen(path) >= MAX_PATH)
	{
		destination[0] = 0;
		return FALSE;
	}
	memcpy(result, path, root * sizeof(wchar_t));
	used = root;
	for (const wchar_t* at = path + root; *at != 0;)
	{
		size_t length = 0;
		while (at[length] != 0 && at[length] != '\\')
			length++;
		if (length == 2 && at[0] == '.' && at[1] == '.')
		{
			while (used > root && result[used - 1] != '\\')
				used--;
			if (used > root)
				used--;
			if (used == 0)
			{
				result[0] = '\\';
				root = used = 1;
			}
		}
		else if (!(length == 1 && at[0] == '.') && length != 0)
		{
			if (used > root)
				result[used++] = '\\';
			memcpy(result + used, at, length * sizeof(wchar_t));
			used += length;
		}
		at += length;
		if (*at == '\\')
		{
			at++;
			if (*at == 0 && used > root && used + 1 < MAX_PATH)
				result[used++] = '\\';
		}
	}
	if (used == 0)
		result[used++] = '\\';
	else if (used == 2 && result[1] == ':')
		result[used++] = '\\';
	result[used] = 0;
	wcscpy(destination, result);
	return TRUE;
}

// A directory and a file made one path; a file that is itself rooted stands alone
PHXAPI wchar_t* PathCombineW(wchar_t* destination, const wchar_t* directory, const wchar_t* file)
{
	wchar_t joined[MAX_PATH * 2];
	if (destination == NULL || (directory == NULL && file == NULL))
	{
		if (destination != NULL)
			destination[0] = 0;
		return NULL;
	}
	if (file == NULL || file[0] == 0)
		wcsncpy(joined, directory, MAX_PATH);
	else if (directory == NULL || directory[0] == 0 || (!PathIsRelativeW(file) && !(file[0] == '\\' && file[1] != '\\')))
		wcsncpy(joined, file, MAX_PATH);
	else if (file[0] == '\\')
	{
		size_t root = iswalpha(directory[0]) && directory[1] == ':' ? 2 : 0;
		memcpy(joined, directory, root * sizeof(wchar_t));
		wcsncpy(joined + root, file, MAX_PATH);
	}
	else
	{
		wcsncpy(joined, directory, MAX_PATH);
		joined[MAX_PATH - 1] = 0;
		size_t length = wcslen(joined);
		if (length != 0 && joined[length - 1] != '\\')
			joined[length++] = '\\';
		wcsncpy(joined + length, file, MAX_PATH);
	}
	joined[MAX_PATH * 2 - 1] = 0;
	if (wcslen(joined) >= MAX_PATH || !PathCanonicalizeW(destination, joined))
	{
		destination[0] = 0;
		return NULL;
	}
	return destination;
}

PHXAPI BOOL PathAppendW(wchar_t* path, const wchar_t* more)
{
	if (path == NULL || more == NULL)
		return FALSE;
	while (PathIsUNCW(more) ? FALSE : *more == '\\')
		more++;
	return PathCombineW(path, path, more) != NULL;
}

static void PhxNarrowPath(const wchar_t* wide, char* path)
{
	WideCharToMultiByte(CP_ACP, 0, wide, -1, path, MAX_PATH, NULL, NULL);
	path[MAX_PATH - 1] = 0;
}

PHXAPI BOOL PathRemoveFileSpecA(char* path)
{
	wchar_t wide[MAX_PATH];
	if (path == NULL || MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH) == 0)
		return FALSE;
	BOOL removed = PathRemoveFileSpecW(wide);
	PhxNarrowPath(wide, path);
	return removed;
}

PHXAPI char* PathAddBackslashA(char* path)
{
	size_t length = path != NULL ? strlen(path) : MAX_PATH;
	if (length + 1 >= MAX_PATH)
		return NULL;
	if (length != 0 && path[length - 1] != '\\')
	{
		path[length++] = '\\';
		path[length] = 0;
	}
	return path + length;
}

PHXAPI BOOL PathCanonicalizeA(char* destination, const char* path)
{
	wchar_t wide[MAX_PATH], result[MAX_PATH];
	if (destination == NULL || path == NULL || MultiByteToWideChar(CP_ACP, 0, path, -1, wide, MAX_PATH) == 0 || !PathCanonicalizeW(result, wide))
		return FALSE;
	PhxNarrowPath(result, destination);
	return TRUE;
}

PHXAPI char* PathCombineA(char* destination, const char* directory, const char* file)
{
	wchar_t wideDirectory[MAX_PATH], wideFile[MAX_PATH], result[MAX_PATH];
	if (destination == NULL)
		return NULL;
	destination[0] = 0;
	if (directory != NULL && MultiByteToWideChar(CP_ACP, 0, directory, -1, wideDirectory, MAX_PATH) == 0)
		return NULL;
	if (file != NULL && MultiByteToWideChar(CP_ACP, 0, file, -1, wideFile, MAX_PATH) == 0)
		return NULL;
	if (PathCombineW(result, directory != NULL ? wideDirectory : NULL, file != NULL ? wideFile : NULL) == NULL)
		return NULL;
	PhxNarrowPath(result, destination);
	return destination;
}

PHXAPI BOOL PathAppendA(char* path, const char* more)
{
	if (path == NULL || more == NULL)
		return FALSE;
	while (*more == '\\' && more[1] != '\\')
		more++;
	char joined[MAX_PATH];
	if (PathCombineA(joined, path, more) == NULL)
		return FALSE;
	strcpy(path, joined);
	return TRUE;
}

// A name against a pattern of * and ?, without regard to case; several patterns may be given between semicolons
static BOOL PhxMatchOne(const wchar_t* name, const wchar_t* pattern, const wchar_t* patternEnd)
{
	const wchar_t* star = NULL;
	const wchar_t* resume = NULL;
	while (*name != 0)
	{
		if (pattern < patternEnd && *pattern == '*')
		{
			star = pattern++;
			resume = name;
		}
		else if (pattern < patternEnd && (*pattern == '?' || towlower(*pattern) == towlower(*name)))
		{
			pattern++;
			name++;
		}
		else if (star != NULL)
		{
			pattern = star + 1;
			name = ++resume;
		}
		else
			return FALSE;
	}
	while (pattern < patternEnd && *pattern == '*')
		pattern++;
	return pattern == patternEnd;
}

PHXAPI BOOL PathMatchSpecW(const wchar_t* name, const wchar_t* patterns)
{
	if (name == NULL || patterns == NULL)
		return FALSE;
	for (const wchar_t* at = patterns; *at != 0;)
	{
		while (*at == ' ')
			at++;
		const wchar_t* end = at;
		while (*end != 0 && *end != ';')
			end++;
		if (PhxMatchOne(name, at, end))
			return TRUE;
		at = *end == ';' ? end + 1 : end;
	}
	return FALSE;
}

PHXAPI BOOL PathMatchSpecA(const char* name, const char* patterns)
{
	if (name == NULL || patterns == NULL)
		return FALSE;
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* widePatterns = PhxWideFromAnsi(patterns);
	BOOL matched = PathMatchSpecW(wideName, widePatterns);
	free(wideName);
	free(widePatterns);
	return matched;
}

// ntdll's conversions count in bytes on both sides and stop where the destination ends
PHXAPI NTSTATUS RtlMultiByteToUnicodeN(wchar_t* destination, ULONG destinationBytes, ULONG* resultBytes, const char* source, ULONG sourceBytes)
{
	wchar_t* wide = (wchar_t*)malloc(((size_t)sourceBytes + 1) * sizeof(wchar_t));
	int count = sourceBytes != 0 ? MultiByteToWideChar(CP_ACP, 0, source, (int)sourceBytes, wide, (int)sourceBytes) : 0;
	ULONG bytes = (ULONG)count * sizeof(wchar_t);
	BOOL cut = bytes > destinationBytes;
	if (cut)
		bytes = destinationBytes & ~1u;
	memcpy(destination, wide, bytes);
	free(wide);
	if (resultBytes != NULL)
		*resultBytes = bytes;
	return cut ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

PHXAPI NTSTATUS RtlOemToUnicodeN(wchar_t* destination, ULONG destinationBytes, ULONG* resultBytes, const char* source, ULONG sourceBytes)
{
	return RtlMultiByteToUnicodeN(destination, destinationBytes, resultBytes, source, sourceBytes);
}

PHXAPI NTSTATUS RtlUnicodeToMultiByteN(char* destination, ULONG destinationBytes, ULONG* resultBytes, const wchar_t* source, ULONG sourceBytes)
{
	int count = (int)(sourceBytes / sizeof(wchar_t));
	int needed = count != 0 ? WideCharToMultiByte(CP_ACP, 0, source, count, NULL, 0, NULL, NULL) : 0;
	char* bytes = (char*)malloc((size_t)needed + 1);
	if (needed != 0)
		WideCharToMultiByte(CP_ACP, 0, source, count, bytes, needed, NULL, NULL);
	BOOL cut = (ULONG)needed > destinationBytes;
	ULONG copied = cut ? destinationBytes : (ULONG)needed;
	memcpy(destination, bytes, copied);
	free(bytes);
	if (resultBytes != NULL)
		*resultBytes = copied;
	return cut ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

PHXAPI NTSTATUS RtlUnicodeToOemN(char* destination, ULONG destinationBytes, ULONG* resultBytes, const wchar_t* source, ULONG sourceBytes)
{
	return RtlUnicodeToMultiByteN(destination, destinationBytes, resultBytes, source, sourceBytes);
}

PHXAPI NTSTATUS RtlMultiByteToUnicodeSize(ULONG* bytes, const char* source, ULONG sourceBytes)
{
	*bytes = sourceBytes != 0 ? (ULONG)MultiByteToWideChar(CP_ACP, 0, source, (int)sourceBytes, NULL, 0) * sizeof(wchar_t) : 0;
	return STATUS_SUCCESS;
}

PHXAPI NTSTATUS RtlUnicodeToMultiByteSize(ULONG* bytes, const wchar_t* source, ULONG sourceBytes)
{
	int count = (int)(sourceBytes / sizeof(wchar_t));
	*bytes = count != 0 ? (ULONG)WideCharToMultiByte(CP_ACP, 0, source, count, NULL, 0, NULL, NULL) : 0;
	return STATUS_SUCCESS;
}

// Whether bytes look like UTF-16: a byte-order mark says so, and failing that most characters having an empty upper byte, as text in Latin letters does; each test asked for is answered in the flags
PHXAPI BOOL IsTextUnicode(const void* buffer, int size, int* result)
{
	const BYTE* bytes = (const BYTE*)buffer;
	int asked = result != NULL && *result != 0 ? *result : 0xFFFF, found = 0;
	int words = size / 2, plain = 0, low = 0;
	if (buffer == NULL || size < 2)
	{
		if (result != NULL)
			*result = 0;
		return FALSE;
	}
	if (bytes[0] == 0xFF && bytes[1] == 0xFE)
		found |= 0x8;
	if (bytes[0] == 0xFE && bytes[1] == 0xFF)
		found |= 0x80;
	if ((size & 1) != 0)
		found |= 0x200;
	for (int i = 0; i < words; i++)
	{
		if (bytes[i * 2 + 1] == 0 && bytes[i * 2] != 0)
			plain++;
		if (bytes[i * 2 + 1] == 0 && bytes[i * 2] != 0 && bytes[i * 2] < 0x80)
			low++;
		if (bytes[i * 2] == 0 || bytes[i * 2 + 1] == 0)
			found |= 0x1000;
	}
	if (low == words)
		found |= 0x1;
	if (plain * 2 > words)
		found |= 0x2;
	if (result != NULL)
		*result = found & asked;
	return (found & asked & 0xB) != 0 && (found & 0x280) == 0;
}
