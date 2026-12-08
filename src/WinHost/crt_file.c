// The C runtime's calls about files by name: the current directory, making and removing directories, whether a path can be reached, and stat
#include "host.h"
#include "crt.h"

#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define FILE_TYPE_DISK 1
#define ERROR_DIR_NOT_EMPTY 145
#define ERROR_ALREADY_EXISTS 183
#define ERROR_DIRECTORY 267
#define PhxModeDirectory 0x41FF
#define PhxModeFile 0x81B6
#define PhxModeExecute 0x49
#define PhxModeCharacter 0x2000
#define PhxModePipe 0x1000
#define PhxFileSeconds 1767225600

DWORD GetCurrentDirectoryW(DWORD size, wchar_t* buffer);
BOOL SetCurrentDirectoryW(const wchar_t* name);
BOOL CreateDirectoryW(const wchar_t* name, PVOID security);
BOOL RemoveDirectoryW(const wchar_t* name);
DWORD GetFileAttributesW(const wchar_t* name);
BOOL GetFileSizeEx(HANDLE file, LONGLONG* size);
intptr_t _get_osfhandle(int descriptor);

typedef struct { DWORD dwFileAttributes; FILETIME ftCreationTime; FILETIME ftLastAccessTime; FILETIME ftLastWriteTime; DWORD nFileSizeHigh; DWORD nFileSizeLow; } PhxAttributeData;
BOOL GetFileAttributesExW(const wchar_t* name, int level, PhxAttributeData* data);

// stat's two shapes on x64: a 64-bit size, and the 32-bit one plain stat means
typedef struct { DWORD st_dev; WORD st_ino; WORD st_mode; short st_nlink; short st_uid; short st_gid; DWORD st_rdev; __int64 st_size; __time64_t st_atime; __time64_t st_mtime; __time64_t st_ctime; } PhxStat64;
typedef struct { DWORD st_dev; WORD st_ino; WORD st_mode; short st_nlink; short st_uid; short st_gid; DWORD st_rdev; long st_size; __time64_t st_atime; __time64_t st_mtime; __time64_t st_ctime; } PhxStat64i32;

PHXAPI wchar_t* _wgetcwd(wchar_t* buffer, int size)
{
	wchar_t directory[MAX_PATH];
	DWORD length = GetCurrentDirectoryW(MAX_PATH, directory);
	if (buffer == NULL)
	{
		size = size > (int)length + 1 ? size : (int)length + 1;
		buffer = (wchar_t*)malloc((size_t)size * sizeof(wchar_t));
	}
	if (buffer == NULL || (int)length >= size)
	{
		errno = buffer == NULL ? ENOMEM : ERANGE;
		return NULL;
	}
	memcpy(buffer, directory, ((size_t)length + 1) * sizeof(wchar_t));
	return buffer;
}

PHXAPI char* _getcwd(char* buffer, int size)
{
	wchar_t directory[MAX_PATH];
	GetCurrentDirectoryW(MAX_PATH, directory);
	char* bytes = PhxAnsiFromWide(directory);
	int length = (int)strlen(bytes);
	if (buffer == NULL)
	{
		size = size > length + 1 ? size : length + 1;
		buffer = (char*)malloc((size_t)size);
	}
	if (buffer == NULL || length >= size)
	{
		errno = buffer == NULL ? ENOMEM : ERANGE;
		free(bytes);
		return NULL;
	}
	memcpy(buffer, bytes, (size_t)length + 1);
	free(bytes);
	return buffer;
}

static int PhxDirectoryResult(BOOL succeeded)
{
	DWORD error = succeeded ? ERROR_SUCCESS : GetLastError();
	if (!succeeded)
		errno = error == ERROR_ALREADY_EXISTS ? EEXIST : error == ERROR_DIR_NOT_EMPTY ? ENOTEMPTY : error == ERROR_DIRECTORY ? ENOTDIR : ENOENT;
	return succeeded ? 0 : -1;
}

PHXAPI int _wchdir(const wchar_t* path)
{
	return PhxDirectoryResult(SetCurrentDirectoryW(path));
}

PHXAPI int _wmkdir(const wchar_t* path)
{
	return PhxDirectoryResult(CreateDirectoryW(path, NULL));
}

PHXAPI int _wrmdir(const wchar_t* path)
{
	return PhxDirectoryResult(RemoveDirectoryW(path));
}

// errno when the path is not there; with a mode that asks to write, anything that is there can be written
PHXAPI errno_t _waccess_s(const wchar_t* path, int mode)
{
	(void)mode;
	return GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES ? ENOENT : 0;
}

PHXAPI int _waccess(const wchar_t* path, int mode)
{
	errno_t error = _waccess_s(path, mode);
	if (error != 0)
		errno = error;
	return error == 0 ? 0 : -1;
}

static void PhxFillStat(PhxStat64* out, DWORD device, WORD mode, __int64 size)
{
	memset(out, 0, sizeof(PhxStat64));
	out->st_dev = device;
	out->st_rdev = device;
	out->st_mode = mode;
	out->st_nlink = 1;
	out->st_size = size;
	out->st_atime = PhxFileSeconds;
	out->st_mtime = PhxFileSeconds;
	out->st_ctime = PhxFileSeconds;
}

// Everything may be read and written; what may be executed is a directory or a file named as a program
PHXAPI int _wstat64(const wchar_t* path, PhxStat64* out)
{
	PhxAttributeData data;
	if (!GetFileAttributesExW(path, 0, &data))
	{
		errno = ENOENT;
		return -1;
	}
	const wchar_t* extension = wcsrchr(path, '.');
	BOOL program = extension != NULL && (_wcsicmp(extension, L".exe") == 0 || _wcsicmp(extension, L".bat") == 0 || _wcsicmp(extension, L".cmd") == 0 || _wcsicmp(extension, L".com") == 0);
	BOOL directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	PhxFillStat(out, 2, (WORD)(directory ? PhxModeDirectory : PhxModeFile | (program ? PhxModeExecute : 0)), ((__int64)data.nFileSizeHigh << 32) | data.nFileSizeLow);
	return 0;
}

PHXAPI int _fstat64(int descriptor, PhxStat64* out)
{
	HANDLE handle = (HANDLE)_get_osfhandle(descriptor);
	DWORD type = handle == INVALID_HANDLE_VALUE ? 0 : GetFileType(handle);
	LONGLONG size = 0;
	if (type == 0 || (type == FILE_TYPE_DISK && !GetFileSizeEx(handle, &size)))
	{
		errno = EBADF;
		return -1;
	}
	PhxFillStat(out, (DWORD)descriptor, (WORD)(type == FILE_TYPE_DISK ? PhxModeFile : type == FILE_TYPE_CHAR ? PhxModeCharacter : PhxModePipe), size);
	return 0;
}

// The shape with a 32-bit size fails for a file too large to say
static int PhxNarrowStat(int result, const PhxStat64* full, PhxStat64i32* out)
{
	if (result != 0)
		return result;
	if (full->st_size > 0x7FFFFFFF)
	{
		errno = EOVERFLOW;
		return -1;
	}
	memset(out, 0, sizeof(PhxStat64i32));
	out->st_dev = full->st_dev;
	out->st_rdev = full->st_rdev;
	out->st_mode = full->st_mode;
	out->st_nlink = full->st_nlink;
	out->st_size = (long)full->st_size;
	out->st_atime = full->st_atime;
	out->st_mtime = full->st_mtime;
	out->st_ctime = full->st_ctime;
	return 0;
}

PHXAPI int _wstat64i32(const wchar_t* path, PhxStat64i32* out)
{
	PhxStat64 full;
	return PhxNarrowStat(_wstat64(path, &full), &full, out);
}

PHXAPI int _fstat64i32(int descriptor, PhxStat64i32* out)
{
	PhxStat64 full;
	return PhxNarrowStat(_fstat64(descriptor, &full), &full, out);
}

// The narrow names are the wide ones with the path converted
#define PHX_NARROW_PATH(result, name, wide, parameters, arguments) \
	PHXAPI result name parameters \
	{ \
		wchar_t* path = PhxWideFromAnsi(narrow); \
		result value = wide arguments; \
		free(path); \
		return value; \
	}

PHX_NARROW_PATH(int, _chdir, _wchdir, (const char* narrow), (path))
PHX_NARROW_PATH(int, _mkdir, _wmkdir, (const char* narrow), (path))
PHX_NARROW_PATH(int, _rmdir, _wrmdir, (const char* narrow), (path))
PHX_NARROW_PATH(int, _access, _waccess, (const char* narrow, int mode), (path, mode))
PHX_NARROW_PATH(errno_t, _access_s, _waccess_s, (const char* narrow, int mode), (path, mode))
PHX_NARROW_PATH(int, _stat64, _wstat64, (const char* narrow, PhxStat64* out), (path, out))
PHX_NARROW_PATH(int, _stat64i32, _wstat64i32, (const char* narrow, PhxStat64i32* out), (path, out))
