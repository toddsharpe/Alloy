// The C runtime's calls about names: searching a directory, taking a path apart and putting one together, full paths, temporary names and files, a file's times and mode, and drives
#include "host.h"
#include "crt.h"

#define PhxMaxPath 260
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define offsetof(type, member) ((size_t)&((type*)0)->member)
#define PhxTimeBase 116444736000000000ull
#define FILE_ATTRIBUTE_NORMAL 0x80
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define FILE_WRITE_ATTRIBUTES 0x100
#define CREATE_NEW 1
#define OPEN_EXISTING 3
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000

typedef struct
{
	unsigned attrib;
	__time64_t time_create;
	__time64_t time_access;
	__time64_t time_write;
	__int64 size;
	wchar_t name[PhxMaxPath];
} PhxWideFound64;

typedef struct
{
	unsigned attrib;
	__time64_t time_create;
	__time64_t time_access;
	__time64_t time_write;
	unsigned long size;
	wchar_t name[PhxMaxPath];
} PhxWideFound64i32;

typedef struct
{
	unsigned attrib;
	__time64_t time_create;
	__time64_t time_access;
	__time64_t time_write;
	__int64 size;
	char name[PhxMaxPath];
} PhxFound64;

typedef struct
{
	unsigned attrib;
	__time64_t time_create;
	__time64_t time_access;
	__time64_t time_write;
	unsigned long size;
	char name[PhxMaxPath];
} PhxFound64i32;

typedef struct
{
	__time64_t actime;
	__time64_t modtime;
} PhxFileTimes64;

HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* data);
BOOL FindNextFileW(HANDLE find, WIN32_FIND_DATAW* data);
BOOL FindClose(HANDLE find);
HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
DWORD GetFullPathNameW(const wchar_t* name, DWORD size, wchar_t* buffer, wchar_t** filePart);
DWORD GetTempPathW(DWORD size, wchar_t* buffer);
DWORD GetFileAttributesW(const wchar_t* name);
PHXAPI size_t strcspn(const char* text, const char* reject);
PHXAPI BOOL SetFileTime(HANDLE handle, const FILETIME* creation, const FILETIME* access, const FILETIME* write);
PHXAPI intptr_t _get_osfhandle(int descriptor);
PHXAPI int _open_osfhandle(intptr_t handle, int flags);
PHXAPI FILE* _fdopen(int descriptor, const char* mode);
PHXAPI int _close(int descriptor);
PHXAPI wchar_t* _wgetcwd(wchar_t* buffer, int size);
PHXAPI char* _getcwd(char* buffer, int size);
PHXAPI char* getenv(const char* name);

static __time64_t PhxTimeOf(FILETIME time)
{
	ULONGLONG ticks = ((ULONGLONG)time.dwHighDateTime << 32) | time.dwLowDateTime;
	return ticks < PhxTimeBase ? -1 : (__time64_t)((ticks - PhxTimeBase) / 10000000);
}

// What the directory says of one entry, in the widest of the four forms; a file with no attributes set is 0 to the C runtime
static void PhxFoundFrom(const WIN32_FIND_DATAW* data, PhxWideFound64* found)
{
	found->attrib = data->dwFileAttributes == FILE_ATTRIBUTE_NORMAL ? 0 : data->dwFileAttributes;
	found->time_create = PhxTimeOf(data->ftCreationTime);
	found->time_access = PhxTimeOf(data->ftLastAccessTime);
	found->time_write = PhxTimeOf(data->ftLastWriteTime);
	found->size = (__int64)(((ULONGLONG)data->nFileSizeHigh << 32) | data->nFileSizeLow);
	wcscpy(found->name, data->cFileName);
}

PHXAPI intptr_t _wfindfirst64(const wchar_t* pattern, PhxWideFound64* found)
{
	WIN32_FIND_DATAW data;
	HANDLE search = pattern == NULL || found == NULL ? INVALID_HANDLE_VALUE : FindFirstFileW(pattern, &data);
	if (search == INVALID_HANDLE_VALUE)
	{
		errno = pattern == NULL || found == NULL ? EINVAL : ENOENT;
		return -1;
	}
	PhxFoundFrom(&data, found);
	return (intptr_t)search;
}

PHXAPI int _wfindnext64(intptr_t search, PhxWideFound64* found)
{
	WIN32_FIND_DATAW data;
	if (found == NULL || !FindNextFileW((HANDLE)search, &data))
	{
		errno = found == NULL ? EINVAL : ENOENT;
		return -1;
	}
	PhxFoundFrom(&data, found);
	return 0;
}

static void PhxNarrowFound(const PhxWideFound64* wide, PhxFound64* found)
{
	char* name = PhxAnsiFromWide(wide->name);
	memcpy(found, wide, offsetof(PhxWideFound64, name));
	strncpy(found->name, name, PhxMaxPath - 1);
	found->name[PhxMaxPath - 1] = 0;
	free(name);
}

PHXAPI intptr_t _findfirst64(const char* pattern, PhxFound64* found)
{
	PhxWideFound64 wide;
	wchar_t* widePattern = pattern == NULL ? NULL : PhxWideFromAnsi(pattern);
	intptr_t search = found == NULL ? _wfindfirst64(NULL, NULL) : _wfindfirst64(widePattern, &wide);
	free(widePattern);
	if (search != -1)
		PhxNarrowFound(&wide, found);
	return search;
}

PHXAPI int _findnext64(intptr_t search, PhxFound64* found)
{
	PhxWideFound64 wide;
	int result = found == NULL ? _wfindnext64(search, NULL) : _wfindnext64(search, &wide);
	if (result == 0)
		PhxNarrowFound(&wide, found);
	return result;
}

// The forms with a 32-bit length are the same up to it, with the name straight after
PHXAPI intptr_t _wfindfirst64i32(const wchar_t* pattern, PhxWideFound64i32* found)
{
	PhxWideFound64 wide;
	intptr_t search = found == NULL ? _wfindfirst64(NULL, NULL) : _wfindfirst64(pattern, &wide);
	if (search != -1)
	{
		memcpy(found, &wide, offsetof(PhxWideFound64, size));
		found->size = (unsigned long)wide.size;
		wcscpy(found->name, wide.name);
	}
	return search;
}

PHXAPI int _wfindnext64i32(intptr_t search, PhxWideFound64i32* found)
{
	PhxWideFound64 wide;
	int result = found == NULL ? _wfindnext64(search, NULL) : _wfindnext64(search, &wide);
	if (result == 0)
	{
		memcpy(found, &wide, offsetof(PhxWideFound64, size));
		found->size = (unsigned long)wide.size;
		wcscpy(found->name, wide.name);
	}
	return result;
}

PHXAPI intptr_t _findfirst64i32(const char* pattern, PhxFound64i32* found)
{
	PhxFound64 full;
	intptr_t search = found == NULL ? _findfirst64(pattern, NULL) : _findfirst64(pattern, &full);
	if (search != -1)
	{
		memcpy(found, &full, offsetof(PhxFound64, size));
		found->size = (unsigned long)full.size;
		strcpy(found->name, full.name);
	}
	return search;
}

PHXAPI int _findnext64i32(intptr_t search, PhxFound64i32* found)
{
	PhxFound64 full;
	int result = found == NULL ? _findnext64(search, NULL) : _findnext64(search, &full);
	if (result == 0)
	{
		memcpy(found, &full, offsetof(PhxFound64, size));
		found->size = (unsigned long)full.size;
		strcpy(found->name, full.name);
	}
	return result;
}

PHXAPI int _findclose(intptr_t search)
{
	if (FindClose((HANDLE)search))
		return 0;
	errno = EINVAL;
	return -1;
}

// A path's four parts by where they end: the drive at its colon, the directory at the last slash of either kind, the extension from the last dot after that. A part that is not wanted is NULL with size 0; one that does not fit empties them all
PHXAPI errno_t _wsplitpath_s(const wchar_t* path, wchar_t* drive, size_t driveSize, wchar_t* directory, size_t directorySize, wchar_t* name, size_t nameSize, wchar_t* extension, size_t extensionSize)
{
	wchar_t* parts[4] = { drive, directory, name, extension };
	size_t sizes[4] = { driveSize, directorySize, nameSize, extensionSize };
	const wchar_t* starts[5];
	errno_t result = path == NULL ? EINVAL : 0;
	for (int i = 0; i < 4 && result == 0; i++)
	{
		if ((parts[i] == NULL) != (sizes[i] == 0))
			result = EINVAL;
	}
	if (result == 0)
	{
		starts[0] = path;
		starts[1] = path[0] != 0 && path[1] == ':' ? path + 2 : path;
		starts[2] = starts[1];
		for (const wchar_t* at = starts[1]; *at != 0; at++)
		{
			if (*at == '\\' || *at == '/')
				starts[2] = at + 1;
		}
		starts[4] = starts[2] + wcslen(starts[2]);
		starts[3] = starts[4];
		for (const wchar_t* at = starts[2]; *at != 0; at++)
		{
			if (*at == '.')
				starts[3] = at;
		}
		for (int i = 0; i < 4 && result == 0; i++)
		{
			size_t length = (size_t)(starts[i + 1] - starts[i]);
			if (parts[i] == NULL)
				continue;
			if (length >= sizes[i])
				result = ERANGE;
			else
				memcpy(parts[i], starts[i], length * sizeof(wchar_t));
			if (result == 0)
				parts[i][length] = 0;
		}
	}
	for (int i = 0; i < 4 && result != 0; i++)
	{
		if (parts[i] != NULL && sizes[i] != 0)
			parts[i][0] = 0;
	}
	if (result != 0)
		errno = result;
	return result;
}

// The form without sizes trusts each buffer to hold the most its part can be
PHXAPI void _wsplitpath(const wchar_t* path, wchar_t* drive, wchar_t* directory, wchar_t* name, wchar_t* extension)
{
	_wsplitpath_s(path, drive, drive != NULL ? 3 : 0, directory, directory != NULL ? 256 : 0, name, name != NULL ? 256 : 0, extension, extension != NULL ? 256 : 0);
}

PHXAPI errno_t _splitpath_s(const char* path, char* drive, size_t driveSize, char* directory, size_t directorySize, char* name, size_t nameSize, char* extension, size_t extensionSize)
{
	char* parts[4] = { drive, directory, name, extension };
	size_t sizes[4] = { driveSize, directorySize, nameSize, extensionSize };
	wchar_t wide[4][PhxMaxPath];
	wchar_t* widePath = path == NULL ? NULL : PhxWideFromAnsi(path);
	errno_t result = widePath != NULL && wcslen(widePath) >= PhxMaxPath ? ERANGE : 0;
	for (int i = 0; i < 4 && result == 0; i++)
	{
		if ((parts[i] == NULL) != (sizes[i] == 0))
			result = EINVAL;
	}
	if (result == 0)
		result = _wsplitpath_s(widePath, wide[0], PhxMaxPath, wide[1], PhxMaxPath, wide[2], PhxMaxPath, wide[3], PhxMaxPath);
	free(widePath);
	for (int i = 0; i < 4 && result == 0; i++)
	{
		char* narrow = PhxAnsiFromWide(wide[i]);
		if (parts[i] != NULL && strlen(narrow) >= sizes[i])
			result = ERANGE;
		else if (parts[i] != NULL)
			strcpy(parts[i], narrow);
		free(narrow);
	}
	for (int i = 0; i < 4 && result != 0; i++)
	{
		if (parts[i] != NULL && sizes[i] != 0)
			parts[i][0] = 0;
	}
	if (result != 0)
		errno = result;
	return result;
}

PHXAPI void _splitpath(const char* path, char* drive, char* directory, char* name, char* extension)
{
	_splitpath_s(path, drive, drive != NULL ? 3 : 0, directory, directory != NULL ? 256 : 0, name, name != NULL ? 256 : 0, extension, extension != NULL ? 256 : 0);
}

// The parts put together again: the drive's letter gets its colon, the directory a closing backslash and the extension its dot when they came without
PHXAPI errno_t _wmakepath_s(wchar_t* path, size_t size, const wchar_t* drive, const wchar_t* directory, const wchar_t* name, const wchar_t* extension)
{
	wchar_t built[PhxMaxPath * 4];
	size_t length = 0;
	if (path == NULL || size == 0)
		return EINVAL;
	if (drive != NULL && drive[0] != 0)
	{
		built[length++] = drive[0];
		built[length++] = ':';
	}
	for (const wchar_t* at = directory; at != NULL && *at != 0 && length < PhxMaxPath * 4 - 8; at++)
		built[length++] = *at;
	if (directory != NULL && directory[0] != 0 && built[length - 1] != '\\' && built[length - 1] != '/')
		built[length++] = '\\';
	for (const wchar_t* at = name; at != NULL && *at != 0 && length < PhxMaxPath * 4 - 8; at++)
		built[length++] = *at;
	if (extension != NULL && extension[0] != 0 && extension[0] != '.')
		built[length++] = '.';
	for (const wchar_t* at = extension; at != NULL && *at != 0 && length < PhxMaxPath * 4 - 8; at++)
		built[length++] = *at;
	built[length] = 0;
	if (length >= size)
	{
		path[0] = 0;
		errno = ERANGE;
		return ERANGE;
	}
	memcpy(path, built, (length + 1) * sizeof(wchar_t));
	return 0;
}

PHXAPI void _wmakepath(wchar_t* path, const wchar_t* drive, const wchar_t* directory, const wchar_t* name, const wchar_t* extension)
{
	_wmakepath_s(path, PhxMaxPath, drive, directory, name, extension);
}

PHXAPI errno_t _makepath_s(char* path, size_t size, const char* drive, const char* directory, const char* name, const char* extension)
{
	wchar_t built[PhxMaxPath * 4];
	wchar_t* parts[4] = { drive != NULL ? PhxWideFromAnsi(drive) : NULL, directory != NULL ? PhxWideFromAnsi(directory) : NULL, name != NULL ? PhxWideFromAnsi(name) : NULL, extension != NULL ? PhxWideFromAnsi(extension) : NULL };
	errno_t result = path == NULL || size == 0 ? EINVAL : _wmakepath_s(built, PhxMaxPath * 4, parts[0], parts[1], parts[2], parts[3]);
	for (int i = 0; i < 4; i++)
		free(parts[i]);
	if (result != 0)
		return result;
	char* narrow = PhxAnsiFromWide(built);
	if (strlen(narrow) >= size)
	{
		path[0] = 0;
		errno = result = ERANGE;
	}
	else
	{
		strcpy(path, narrow);
	}
	free(narrow);
	return result;
}

PHXAPI void _makepath(char* path, const char* drive, const char* directory, const char* name, const char* extension)
{
	_makepath_s(path, PhxMaxPath, drive, directory, name, extension);
}

// A path made whole against the current directory; with no buffer the result is allocated for the caller to free
PHXAPI wchar_t* _wfullpath(wchar_t* buffer, const wchar_t* path, size_t size)
{
	wchar_t full[PhxMaxPath * 2];
	DWORD length = GetFullPathNameW(path == NULL || path[0] == 0 ? L"." : path, PhxMaxPath * 2, full, NULL);
	if (length == 0 || length >= PhxMaxPath * 2)
	{
		errno = ENOENT;
		return NULL;
	}
	if (buffer == NULL)
		return _wcsdup(full);
	if (length >= size)
	{
		errno = ERANGE;
		return NULL;
	}
	wcscpy(buffer, full);
	return buffer;
}

PHXAPI char* _fullpath(char* buffer, const char* path, size_t size)
{
	wchar_t* widePath = path == NULL ? NULL : PhxWideFromAnsi(path);
	wchar_t* wide = _wfullpath(NULL, widePath, 0);
	free(widePath);
	if (wide == NULL)
		return NULL;
	char* full = PhxAnsiFromWide(wide);
	free(wide);
	if (buffer == NULL)
		return full;
	char* result = strlen(full) < size ? strcpy(buffer, full) : NULL;
	if (result == NULL)
		errno = ERANGE;
	free(full);
	return result;
}

// A template's six closing X become a letter and five digits of the process's id, the letter moving on until the name is one no file has
PHXAPI errno_t _wmktemp_s(wchar_t* template, size_t size)
{
	size_t length = template == NULL ? 0 : wcsnlen(template, size);
	if (template == NULL || length >= size || length < 6 || wcscmp(template + length - 6, L"XXXXXX") != 0)
	{
		if (template != NULL && size != 0)
			template[0] = 0;
		errno = EINVAL;
		return EINVAL;
	}
	DWORD id = GetCurrentProcessId();
	for (int i = 0; i < 5; i++, id /= 10)
		template[length - 1 - i] = (wchar_t)('0' + id % 10);
	for (wchar_t letter = 'a'; letter <= 'z'; letter++)
	{
		template[length - 6] = letter;
		if (GetFileAttributesW(template) == INVALID_FILE_ATTRIBUTES)
			return 0;
	}
	template[0] = 0;
	errno = EEXIST;
	return EEXIST;
}

PHXAPI wchar_t* _wmktemp(wchar_t* template)
{
	return template != NULL && _wmktemp_s(template, wcslen(template) + 1) == 0 ? template : NULL;
}

PHXAPI errno_t _mktemp_s(char* template, size_t size)
{
	size_t length = template == NULL ? 0 : strnlen(template, size);
	if (template == NULL || length >= size || length < 6)
	{
		if (template != NULL && size != 0)
			template[0] = 0;
		errno = EINVAL;
		return EINVAL;
	}
	wchar_t* wide = PhxWideFromAnsi(template);
	errno_t result = _wmktemp_s(wide, wcslen(wide) + 1);
	for (int i = 0; i < 6 && result == 0; i++)
		template[length - 6 + i] = (char)wide[wcslen(wide) - 6 + i];
	if (result != 0)
		template[0] = 0;
	free(wide);
	return result;
}

PHXAPI char* _mktemp(char* template)
{
	return template != NULL && _mktemp_s(template, strlen(template) + 1) == 0 ? template : NULL;
}

static volatile LONG s_temporaryCount;

// A name no file has, in a directory: the prefix, the process's id and a count
static BOOL PhxTemporaryName(const wchar_t* directory, const wchar_t* prefix, wchar_t* name)
{
	for (int tries = 0; tries < 1000; tries++)
	{
		char tail[40];
		size_t length = wcslen(directory);
		PhxFormat(tail, sizeof(tail), "%x%x.tmp", GetCurrentProcessId(), (unsigned)_InterlockedIncrement(&s_temporaryCount));
		if (length + wcslen(prefix) + strlen(tail) + 2 > PhxMaxPath)
			return FALSE;
		wcscpy(name, directory);
		if (length != 0 && name[length - 1] != '\\' && name[length - 1] != '/')
			name[length++] = '\\';
		wcscpy(name + length, prefix);
		length += wcslen(prefix);
		for (size_t i = 0; tail[i] != 0; i++)
			name[length++] = (wchar_t)tail[i];
		name[length] = 0;
		if (GetFileAttributesW(name) == INVALID_FILE_ATTRIBUTES)
			return TRUE;
	}
	return FALSE;
}

PHXAPI wchar_t* _wtmpnam(wchar_t* buffer)
{
	static wchar_t s_name[PhxMaxPath];
	wchar_t directory[PhxMaxPath];
	if (GetTempPathW(PhxMaxPath, directory) == 0)
		wcscpy(directory, L".");
	return PhxTemporaryName(directory, L"s", buffer != NULL ? buffer : s_name) ? (buffer != NULL ? buffer : s_name) : NULL;
}

PHXAPI char* tmpnam(char* buffer)
{
	static char s_name[PhxMaxPath];
	wchar_t wide[PhxMaxPath];
	if (_wtmpnam(wide) == NULL)
		return NULL;
	char* narrow = PhxAnsiFromWide(wide);
	char* result = strlen(narrow) < PhxMaxPath ? strcpy(buffer != NULL ? buffer : s_name, narrow) : NULL;
	free(narrow);
	return result;
}

// An allocated name in the directory TMP names if there is one, else the one given, else the temporary directory
PHXAPI char* _tempnam(const char* directory, const char* prefix)
{
	wchar_t name[PhxMaxPath], fallback[PhxMaxPath];
	const char* chosen = getenv("TMP") != NULL ? getenv("TMP") : directory;
	wchar_t* wideDirectory = chosen != NULL ? PhxWideFromAnsi(chosen) : NULL;
	wchar_t* widePrefix = PhxWideFromAnsi(prefix != NULL ? prefix : "");
	if (GetTempPathW(PhxMaxPath, fallback) == 0)
		wcscpy(fallback, L".");
	BOOL made = PhxTemporaryName(wideDirectory != NULL && GetFileAttributesW(wideDirectory) != INVALID_FILE_ATTRIBUTES ? wideDirectory : fallback, widePrefix, name);
	free(wideDirectory);
	free(widePrefix);
	return made ? PhxAnsiFromWide(name) : NULL;
}

// A file for reading and writing that is gone when it is closed
PHXAPI FILE* tmpfile(void)
{
	wchar_t name[PhxMaxPath];
	if (_wtmpnam(name) == NULL)
		return NULL;
	HANDLE handle = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, NULL);
	if (handle == INVALID_HANDLE_VALUE)
		return NULL;
	int descriptor = _open_osfhandle((intptr_t)handle, 0x8000);
	FILE* stream = descriptor < 0 ? NULL : _fdopen(descriptor, "w+b");
	if (stream == NULL && descriptor >= 0)
		_close(descriptor);
	else if (stream == NULL)
		CloseHandle(handle);
	return stream;
}

PHXAPI errno_t tmpfile_s(FILE** stream)
{
	if (stream == NULL)
		return EINVAL;
	*stream = tmpfile();
	return *stream != NULL ? 0 : EMFILE;
}

static FILETIME PhxFileTimeOf(__time64_t time)
{
	ULONGLONG ticks = (ULONGLONG)time * 10000000 + PhxTimeBase;
	FILETIME result = { (DWORD)ticks, (DWORD)(ticks >> 32) };
	return result;
}

// A file's access and write times set, to now when none are given
static int PhxSetTimes(HANDLE handle, const PhxFileTimes64* times)
{
	FILETIME access, write;
	if (times != NULL)
	{
		access = PhxFileTimeOf(times->actime);
		write = PhxFileTimeOf(times->modtime);
	}
	else
	{
		GetSystemTimeAsFileTime(&access);
		write = access;
	}
	if (handle != INVALID_HANDLE_VALUE && SetFileTime(handle, NULL, &access, &write))
		return 0;
	errno = handle == INVALID_HANDLE_VALUE ? ENOENT : EACCES;
	return -1;
}

PHXAPI int _wutime64(const wchar_t* name, const PhxFileTimes64* times)
{
	HANDLE handle = CreateFileW(name, FILE_WRITE_ATTRIBUTES, 7, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	int result = PhxSetTimes(handle, times);
	if (handle != INVALID_HANDLE_VALUE)
		CloseHandle(handle);
	return result;
}

PHXAPI int _utime64(const char* name, const PhxFileTimes64* times)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	int result = _wutime64(wide, times);
	free(wide);
	return result;
}

PHXAPI int _futime64(int descriptor, const PhxFileTimes64* times)
{
	HANDLE handle = (HANDLE)_get_osfhandle(descriptor);
	if (handle != INVALID_HANDLE_VALUE)
		return PhxSetTimes(handle, times);
	errno = EBADF;
	return -1;
}

// A file's mode is whether it may be written, which is not kept: the call is right about whether the file is there
PHXAPI int _wchmod(const wchar_t* name, int mode)
{
	(void)mode;
	if (GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES)
		return 0;
	errno = ENOENT;
	return -1;
}

PHXAPI int _chmod(const char* name, int mode)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	int result = _wchmod(wide, mode);
	free(wide);
	return result;
}

// There is one drive, C, the third
PHXAPI int _getdrive(void)
{
	return 3;
}

PHXAPI unsigned long _getdrives(void)
{
	return 1 << 2;
}

PHXAPI int _chdrive(int drive)
{
	if (drive == 3)
		return 0;
	errno = EACCES;
	return -1;
}

PHXAPI wchar_t* _wgetdcwd(int drive, wchar_t* buffer, int size)
{
	if (drive == 0 || drive == 3)
		return _wgetcwd(buffer, size);
	errno = EACCES;
	return NULL;
}

PHXAPI char* _getdcwd(int drive, char* buffer, int size)
{
	if (drive == 0 || drive == 3)
		return _getcwd(buffer, size);
	errno = EACCES;
	return NULL;
}

// A file looked for in the current directory and then in each directory an environment variable lists; the full path, or an empty one when it is in none
PHXAPI errno_t _searchenv_s(const char* file, const char* variable, char* path, size_t size)
{
	char candidate[PhxMaxPath * 2];
	if (file == NULL || variable == NULL || path == NULL || size == 0)
		return EINVAL;
	path[0] = 0;
	const char* list = getenv(variable);
	const char* at = "";
	for (BOOL current = TRUE; at != NULL; current = FALSE)
	{
		size_t length = strcspn(at, ";");
		if (length + strlen(file) + 2 < sizeof(candidate))
		{
			memcpy(candidate, at, length);
			if (length != 0 && candidate[length - 1] != '\\' && candidate[length - 1] != '/')
				candidate[length++] = '\\';
			strcpy(candidate + length, file);
			wchar_t* wide = PhxWideFromAnsi(candidate);
			DWORD attributes = GetFileAttributesW(wide);
			free(wide);
			if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & 0x10) == 0)
			{
				char* full = _fullpath(NULL, candidate, 0);
				errno_t result = full != NULL && strlen(full) < size ? 0 : ERANGE;
				if (result == 0)
					strcpy(path, full);
				free(full);
				return result;
			}
		}
		at = current ? list : at[length] == ';' ? at + length + 1 : NULL;
	}
	errno = ENOENT;
	return ENOENT;
}

PHXAPI void _searchenv(const char* file, const char* variable, char* path)
{
	_searchenv_s(file, variable, path, PhxMaxPath);
}
