// The path and name calls that take or give text in the program's bytes rather than UTF-16: each converts and calls the wide one, the code page being UTF-8
#include "host.h"
#include "crt.h"

#define GENERIC_WRITE 0x40000000
#define CREATE_NEW 1
#define ERROR_FILE_EXISTS 80
#define ERROR_BUFFER_OVERFLOW 111
#define ERROR_DIRECTORY 267
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_NORMAL 0x80
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF

typedef struct
{
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
	DWORD dwReserved0;
	DWORD dwReserved1;
	char cFileName[MAX_PATH];
	char cAlternateFileName[14];
} WIN32_FIND_DATAA;

HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
DWORD GetFileAttributesW(const wchar_t* name);
BOOL GetFileAttributesExW(const wchar_t* name, int level, WIN32_FILE_ATTRIBUTE_DATA* data);
BOOL SetFileAttributesW(const wchar_t* name, DWORD attributes);
BOOL RemoveDirectoryW(const wchar_t* name);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);
BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists);
BOOL FindNextFileW(HANDLE handle, WIN32_FIND_DATAW* data);
HANDLE FindFirstFileExW(const wchar_t* name, int level, WIN32_FIND_DATAW* data, int searchOp, PVOID filter, DWORD flags);
DWORD GetFullPathNameW(const wchar_t* name, DWORD size, wchar_t* buffer, wchar_t** filePart);
DWORD GetCurrentDirectoryW(DWORD size, wchar_t* buffer);
BOOL SetCurrentDirectoryW(const wchar_t* name);
DWORD GetTempPathW(DWORD size, wchar_t* buffer);
DWORD GetLongPathNameW(const wchar_t* path, wchar_t* buffer, DWORD size);
DWORD GetSystemDirectoryW(wchar_t* buffer, DWORD size);
DWORD GetWindowsDirectoryW(wchar_t* buffer, DWORD size);
DWORD SearchPathW(const wchar_t* path, const wchar_t* fileName, const wchar_t* extension, DWORD size, wchar_t* buffer, wchar_t** filePart);
DWORD ExpandEnvironmentStringsW(const wchar_t* source, wchar_t* destination, DWORD size);
BOOL GetComputerNameW(wchar_t* buffer, DWORD* size);
BOOL GetUserNameW(wchar_t* buffer, DWORD* size);
UINT GetDriveTypeW(const wchar_t* root);
BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, wchar_t* fileSystem, DWORD fileSystemSize);

// A wide result in the program's bytes by the rule the path calls share: the length when it fits, the size needed with its terminator when it does not
static DWORD PhxReturnAnsi(const wchar_t* wide, char* buffer, DWORD size)
{
	char* text = PhxAnsiFromWide(wide);
	DWORD length = (DWORD)strlen(text);
	if (buffer != NULL && length < size)
		memcpy(buffer, text, (size_t)length + 1);
	else
		length++;
	free(text);
	return length;
}

// The same for a full path, with the place its last component starts when the caller wants it
static DWORD PhxReturnAnsiPath(const wchar_t* wide, char* buffer, DWORD size, char** filePart)
{
	DWORD length = PhxReturnAnsi(wide, buffer, size);
	if (filePart != NULL && length < size)
	{
		char* slash = strrchr(buffer, '\\');
		*filePart = slash != NULL && slash[1] != 0 ? slash + 1 : NULL;
	}
	return length;
}

PHXAPI DWORD GetCurrentDirectoryA(DWORD size, char* buffer)
{
	wchar_t wide[MAX_PATH];
	DWORD length = GetCurrentDirectoryW(MAX_PATH, wide);
	return length == 0 || length >= MAX_PATH ? 0 : PhxReturnAnsi(wide, buffer, size);
}

PHXAPI BOOL SetCurrentDirectoryA(const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL set = SetCurrentDirectoryW(wide);
	free(wide);
	return set;
}

PHXAPI DWORD GetFullPathNameA(const char* name, DWORD size, char* buffer, char** filePart)
{
	wchar_t full[MAX_PATH];
	wchar_t* wide = PhxWideFromAnsi(name);
	DWORD length = GetFullPathNameW(wide, MAX_PATH, full, NULL);
	free(wide);
	return length == 0 || length >= MAX_PATH ? 0 : PhxReturnAnsiPath(full, buffer, size, filePart);
}

PHXAPI DWORD GetTempPathA(DWORD size, char* buffer)
{
	wchar_t wide[MAX_PATH];
	DWORD length = GetTempPathW(MAX_PATH, wide);
	return length == 0 || length >= MAX_PATH ? 0 : PhxReturnAnsi(wide, buffer, size);
}

PHXAPI DWORD GetLongPathNameA(const char* path, char* buffer, DWORD size)
{
	wchar_t full[MAX_PATH];
	wchar_t* wide = PhxWideFromAnsi(path);
	DWORD length = wide == NULL ? 0 : GetLongPathNameW(wide, full, MAX_PATH);
	free(wide);
	return length == 0 || length >= MAX_PATH ? 0 : PhxReturnAnsi(full, buffer, size);
}

PHXAPI DWORD GetShortPathNameA(const char* path, char* buffer, DWORD size)
{
	return GetLongPathNameA(path, buffer, size);
}

PHXAPI UINT GetSystemDirectoryA(char* buffer, UINT size)
{
	wchar_t wide[MAX_PATH];
	GetSystemDirectoryW(wide, MAX_PATH);
	return PhxReturnAnsi(wide, buffer, size);
}

PHXAPI UINT GetWindowsDirectoryA(char* buffer, UINT size)
{
	wchar_t wide[MAX_PATH];
	GetWindowsDirectoryW(wide, MAX_PATH);
	return PhxReturnAnsi(wide, buffer, size);
}

PHXAPI DWORD SearchPathA(const char* path, const char* fileName, const char* extension, DWORD size, char* buffer, char** filePart)
{
	wchar_t found[MAX_PATH];
	wchar_t* widePath = PhxWideFromAnsi(path);
	wchar_t* wideName = PhxWideFromAnsi(fileName);
	wchar_t* wideExtension = PhxWideFromAnsi(extension);
	DWORD length = wideName == NULL ? 0 : SearchPathW(widePath, wideName, wideExtension, MAX_PATH, found, NULL);
	free(widePath);
	free(wideName);
	free(wideExtension);
	return length == 0 || length >= MAX_PATH ? 0 : PhxReturnAnsiPath(found, buffer, size, filePart);
}

// The count includes the terminator, as the wide call's does
PHXAPI DWORD ExpandEnvironmentStringsA(const char* source, char* destination, DWORD size)
{
	wchar_t* wide = PhxWideFromAnsi(source);
	DWORD needed = ExpandEnvironmentStringsW(wide, NULL, 0);
	wchar_t* expanded = (wchar_t*)malloc((size_t)needed * sizeof(wchar_t));
	ExpandEnvironmentStringsW(wide, expanded, needed);
	DWORD length = PhxReturnAnsi(expanded, destination, size);
	free(expanded);
	free(wide);
	return length < size ? length + 1 : length;
}

static void PhxFindDataToAnsi(const WIN32_FIND_DATAW* wide, WIN32_FIND_DATAA* data)
{
	memcpy(data, wide, (size_t)((const char*)wide->cFileName - (const char*)wide));
	WideCharToMultiByte(65001, 0, wide->cFileName, -1, data->cFileName, MAX_PATH, NULL, NULL);
	data->cFileName[MAX_PATH - 1] = 0;
	WideCharToMultiByte(65001, 0, wide->cAlternateFileName, -1, data->cAlternateFileName, 14, NULL, NULL);
	data->cAlternateFileName[13] = 0;
}

PHXAPI HANDLE FindFirstFileExA(const char* name, int level, WIN32_FIND_DATAA* data, int searchOp, PVOID filter, DWORD flags)
{
	WIN32_FIND_DATAW found;
	wchar_t* wide = PhxWideFromAnsi(name);
	HANDLE find = FindFirstFileExW(wide, level, &found, searchOp, filter, flags);
	free(wide);
	if (find != INVALID_HANDLE_VALUE)
		PhxFindDataToAnsi(&found, data);
	return find;
}

PHXAPI HANDLE FindFirstFileA(const char* name, WIN32_FIND_DATAA* data)
{
	return FindFirstFileExA(name, 0, data, 0, NULL, 0);
}

PHXAPI BOOL FindNextFileA(HANDLE handle, WIN32_FIND_DATAA* data)
{
	WIN32_FIND_DATAW found;
	BOOL more = FindNextFileW(handle, &found);
	if (more)
		PhxFindDataToAnsi(&found, data);
	return more;
}

PHXAPI BOOL MoveFileExA(const char* from, const char* to, DWORD flags)
{
	wchar_t* wideFrom = PhxWideFromAnsi(from);
	wchar_t* wideTo = PhxWideFromAnsi(to);
	BOOL moved = MoveFileExW(wideFrom, wideTo, flags);
	free(wideFrom);
	free(wideTo);
	return moved;
}

PHXAPI BOOL MoveFileA(const char* from, const char* to)
{
	return MoveFileExA(from, to, 0);
}

PHXAPI BOOL CopyFileA(const char* from, const char* to, BOOL failIfExists)
{
	wchar_t* wideFrom = PhxWideFromAnsi(from);
	wchar_t* wideTo = PhxWideFromAnsi(to);
	BOOL copied = CopyFileW(wideFrom, wideTo, failIfExists);
	free(wideFrom);
	free(wideTo);
	return copied;
}

PHXAPI BOOL RemoveDirectoryA(const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL removed = RemoveDirectoryW(wide);
	free(wide);
	return removed;
}

PHXAPI BOOL GetFileAttributesExA(const char* name, int level, WIN32_FILE_ATTRIBUTE_DATA* data)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL found = GetFileAttributesExW(wide, level, data);
	free(wide);
	return found;
}

PHXAPI BOOL SetFileAttributesA(const char* name, DWORD attributes)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL set = SetFileAttributesW(wide, attributes);
	free(wide);
	return set;
}

// Both names are plain ASCII, so the counts the wide calls leave are byte counts too
static BOOL PhxNameAnsi(BOOL (*get)(wchar_t* buffer, DWORD* size), char* buffer, DWORD* size)
{
	wchar_t wide[32];
	DWORD capacity = *size;
	DWORD wideSize = buffer == NULL ? 0 : capacity < 32 ? capacity : 32;
	BOOL got = get(wide, &wideSize);
	*size = wideSize;
	if (got)
		WideCharToMultiByte(65001, 0, wide, -1, buffer, (int)capacity, NULL, NULL);
	return got;
}

PHXAPI BOOL GetComputerNameA(char* buffer, DWORD* size)
{
	return PhxNameAnsi(GetComputerNameW, buffer, size);
}

PHXAPI BOOL GetUserNameA(char* buffer, DWORD* size)
{
	return PhxNameAnsi(GetUserNameW, buffer, size);
}

PHXAPI UINT GetDriveTypeA(const char* root)
{
	wchar_t* wide = PhxWideFromAnsi(root);
	UINT type = GetDriveTypeW(wide);
	free(wide);
	return type;
}

PHXAPI BOOL GetVolumeInformationA(const char* root, char* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, char* fileSystem, DWORD fileSystemSize)
{
	wchar_t wideName[32];
	wchar_t wideSystem[32];
	wchar_t* wideRoot = PhxWideFromAnsi(root);
	wideName[0] = 0;
	wideSystem[0] = 0;
	BOOL got = GetVolumeInformationW(wideRoot, wideName, 32, serial, maximumComponent, flags, wideSystem, 32);
	free(wideRoot);
	if (got && name != NULL && nameSize != 0)
		WideCharToMultiByte(65001, 0, wideName, -1, name, (int)nameSize, NULL, NULL);
	if (got && fileSystem != NULL && fileSystemSize != 0)
		WideCharToMultiByte(65001, 0, wideSystem, -1, fileSystem, (int)fileSystemSize, NULL, NULL);
	return got;
}

// A name nobody has in a directory: the prefix's first three characters, a number in hexadecimal and .tmp. When the caller leaves the number to the host the file is created empty, which is what keeps the name
PHXAPI UINT GetTempFileNameW(const wchar_t* path, const wchar_t* prefix, UINT unique, wchar_t* name)
{
	static volatile LONG64 s_next;
	size_t length = path == NULL ? 0 : wcslen(path);
	DWORD attributes = length == 0 || length > MAX_PATH - 14 ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(path);
	if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
	{
		SetLastError(length > MAX_PATH - 14 ? ERROR_BUFFER_OVERFLOW : ERROR_DIRECTORY);
		return 0;
	}
	for (int attempt = 0; attempt < 0x10000; attempt++)
	{
		UINT number = unique != 0 ? unique & 0xFFFF : (UINT)((GetTickCount64() + (ULONGLONG)_InterlockedIncrement64(&s_next) * 7919) & 0xFFFF);
		if (number == 0)
			continue;
		memcpy(name, path, length * sizeof(wchar_t));
		wchar_t* at = name + length;
		if (at[-1] != '\\' && at[-1] != '/')
			*at++ = '\\';
		for (int i = 0; i < 3 && prefix != NULL && prefix[i] != 0; i++)
			*at++ = prefix[i];
		BOOL leading = TRUE;
		for (int shift = 12; shift >= 0; shift -= 4)
		{
			UINT digit = (number >> shift) & 0xF;
			if (digit == 0 && leading && shift != 0)
				continue;
			leading = FALSE;
			*at++ = (wchar_t)(digit < 10 ? '0' + digit : 'A' + digit - 10);
		}
		memcpy(at, L".tmp", 5 * sizeof(wchar_t));
		if (unique != 0)
			return number;
		HANDLE file = CreateFileW(name, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
		if (file != INVALID_HANDLE_VALUE)
		{
			CloseHandle(file);
			return number;
		}
		if (GetLastError() != ERROR_FILE_EXISTS)
			return 0;
	}
	SetLastError(ERROR_FILE_EXISTS);
	return 0;
}

PHXAPI UINT GetTempFileNameA(const char* path, const char* prefix, UINT unique, char* name)
{
	wchar_t wideName[MAX_PATH];
	wchar_t* widePath = PhxWideFromAnsi(path);
	wchar_t* widePrefix = PhxWideFromAnsi(prefix);
	UINT number = GetTempFileNameW(widePath, widePrefix, unique, wideName);
	free(widePath);
	free(widePrefix);
	if (number != 0)
		WideCharToMultiByte(65001, 0, wideName, -1, name, MAX_PATH, NULL, NULL);
	return number;
}
