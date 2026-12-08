// Files and directories: Win32's calls over the kernel's, whose handles are the HANDLEs programs hold; C: is the Alloy volume's root
#include "host.h"
#include "crt.h"

#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define GENERIC_ALL 0x10000000
#define GENERIC_EXECUTE 0x20000000
#define FILE_EXECUTE 0x20
#define DELETE 0x10000
#define FILE_READ_DATA 0x1
#define FILE_WRITE_DATA 0x2
#define FILE_APPEND_DATA 0x4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000
#define FILE_FLAG_OVERLAPPED 0x40000000
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define INVALID_SET_FILE_POINTER 0xFFFFFFFF
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_ACCESS_DENIED 5
#define ERROR_NO_MORE_FILES 18
#define ERROR_SHARING_VIOLATION 32
#define ERROR_FILE_EXISTS 80
#define ERROR_ALREADY_EXISTS 183
#define ERROR_NEGATIVE_SEEK 131
#define ERROR_DIR_NOT_EMPTY 145
#define ERROR_INVALID_FUNCTION 1
#define ERROR_DIRECTORY 267
#define PhxFindMagic 0x444E4946
#define PhxFileTime 134116992000000000ull

// A FindFirstFile handle: the whole directory read at once, and the pattern its names are held against
typedef struct
{
	DWORD Magic;
	DWORD Next;
	DWORD Count;
	PhxDirectoryEntry* Entries;
	wchar_t Pattern[MAX_PATH];
} PhxFind;

// The kernel keeps no file times yet: every file dates from the start of 2026
void PhxSetFileTimes(FILETIME* creation, FILETIME* access, FILETIME* write)
{
	FILETIME time = { (DWORD)PhxFileTime, (DWORD)(PhxFileTime >> 32) };
	*creation = time;
	*access = time;
	*write = time;
}

// Whether a path names something, and what: a directory lists, a file opens
BOOL PhxStat(const char* path, int length, ULONG64* size, BOOL* directory)
{
	PhxDirectoryEntry entry;
	PhxDirectoryListing listing = { (ULONG64)&entry, 1, 0 };
	if (PhxSyscall3(PhxSysListDirectory, path, length, &listing) >= 0)
	{
		*size = 0;
		*directory = TRUE;
		return TRUE;
	}
	LONG64 file = PhxSyscall4(PhxSysOpenFile, path, length, PhxFileRead, PhxOpenExisting);
	if (file <= 0)
		return FALSE;
	LONG64 fileSize = PhxSyscall1(PhxSysGetFileSize, file);
	PhxSyscall1(PhxSysCloseHandle, file);
	*size = fileSize < 0 ? 0 : (ULONG64)fileSize;
	*directory = FALSE;
	return TRUE;
}

PHXAPI HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template)
{
	(void)security;
	(void)template;
	const wchar_t* pipeName = PhxPipeName(name);
	if (pipeName != NULL)
		return PhxOpenNamedPipe(pipeName, flags);
	HANDLE device = PhxOpenDevice(name, access, disposition);
	if (device != NULL)
		return device;
	char path[MAX_PATH];
	int length = PhxPathToAlloy(name, path, sizeof(path));
	if (length <= 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	ULONG64 size;
	BOOL directory;
	BOOL exists = PhxStat(path, length, &size, &directory);
	// What the handle may do, in the share mode's bits: an open that asks only about the file shares with anything
	DWORD uses = ((access & (GENERIC_READ | GENERIC_EXECUTE | GENERIC_ALL | FILE_READ_DATA | FILE_EXECUTE)) != 0 ? 1 : 0) | ((access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA)) != 0 ? 2 : 0) | ((access & (DELETE | GENERIC_ALL)) != 0 ? 4 : 0);
	if (exists && !PhxSharingAllows(name, uses, share))
	{
		SetLastError(ERROR_SHARING_VIOLATION);
		return INVALID_HANDLE_VALUE;
	}
	// A directory opens only to be asked about, which the backup flag says is wanted; the kernel opens files alone, so its handle is an event standing in
	if (exists && directory && (flags & FILE_FLAG_BACKUP_SEMANTICS) != 0 && (disposition == OPEN_EXISTING || disposition == OPEN_ALWAYS))
	{
		HANDLE handle = PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL);
		if (handle == NULL)
		{
			SetLastError(ERROR_NOT_ENOUGH_MEMORY);
			return INVALID_HANDLE_VALUE;
		}
		PhxRememberFile(handle, name, uses, share, TRUE, FALSE);
		SetLastError(disposition == OPEN_ALWAYS ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
		return handle;
	}
	if ((exists && directory) || (exists && disposition == CREATE_NEW) || (!exists && (disposition == OPEN_EXISTING || disposition == TRUNCATE_EXISTING)))
	{
		SetLastError(exists && directory ? ERROR_ACCESS_DENIED : exists ? ERROR_FILE_EXISTS : ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	ULONG64 kernelAccess = 0;
	if ((access & (GENERIC_READ | GENERIC_ALL | FILE_READ_DATA)) != 0)
		kernelAccess |= PhxFileRead;
	if ((access & (GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA)) != 0)
		kernelAccess |= PhxFileWrite;
	else if ((access & FILE_APPEND_DATA) != 0)
		kernelAccess |= PhxFileAppend;
	ULONG64 create = disposition == OPEN_EXISTING ? PhxOpenExisting : disposition == OPEN_ALWAYS ? PhxOpenAlways : PhxCreateAlways;
	if (create != PhxOpenExisting)
		kernelAccess |= PhxFileWrite;
	if (kernelAccess == 0)
		kernelAccess = PhxFileRead;
	LONG64 file = PhxSyscall4(PhxSysOpenFile, path, length, kernelAccess, create);
	if (file <= 0)
	{
		SetLastError(exists ? ERROR_ACCESS_DENIED : ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	PhxRememberFile((HANDLE)file, name, uses, share, FALSE, (flags & FILE_FLAG_DELETE_ON_CLOSE) != 0);
	if ((flags & FILE_FLAG_OVERLAPPED) != 0)
		PhxMarkAsync((HANDLE)file);
	SetLastError(exists && (disposition == CREATE_ALWAYS || disposition == OPEN_ALWAYS) ? ERROR_ALREADY_EXISTS : ERROR_SUCCESS);
	return (HANDLE)file;
}

PHXAPI HANDLE CreateFileA(const char* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	HANDLE file = CreateFileW(wide, access, share, security, disposition, flags, template);
	free(wide);
	return file;
}

PHXAPI BOOL SetFilePointerEx(HANDLE file, LONGLONG distance, LONGLONG* position, DWORD method)
{
	LONG64 result = PhxSyscall3(PhxSysSeekFile, file, distance, method);
	if (result < 0)
	{
		SetLastError(result == -3 ? ERROR_INVALID_HANDLE : ERROR_NEGATIVE_SEEK);
		return FALSE;
	}
	if (position != NULL)
		*position = result;
	return TRUE;
}

PHXAPI DWORD SetFilePointer(HANDLE file, LONG distance, LONG* distanceHigh, DWORD method)
{
	LONGLONG position;
	LONGLONG full = distanceHigh != NULL ? (LONGLONG)(((ULONGLONG)(DWORD)*distanceHigh << 32) | (DWORD)distance) : distance;
	if (!SetFilePointerEx(file, full, &position, method))
		return INVALID_SET_FILE_POINTER;
	if (distanceHigh != NULL)
		*distanceHigh = (LONG)(position >> 32);
	SetLastError(ERROR_SUCCESS);
	return (DWORD)position;
}

PHXAPI BOOL GetFileSizeEx(HANDLE file, LONGLONG* size)
{
	LONG64 result = PhxSyscall1(PhxSysGetFileSize, file);
	if (result < 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	*size = result;
	return TRUE;
}

PHXAPI DWORD GetFileSize(HANDLE file, DWORD* high)
{
	LONGLONG size;
	if (!GetFileSizeEx(file, &size))
		return 0xFFFFFFFF;
	if (high != NULL)
		*high = (DWORD)(size >> 32);
	SetLastError(ERROR_SUCCESS);
	return (DWORD)size;
}

// A file ends where its position is: beyond the end the gap is written as zeros, at the end nothing changes, and before it the call is refused, the kernel not yet being able to shorten a file. The null device has no end to set
PHXAPI BOOL SetEndOfFile(HANDLE file)
{
	static const BYTE zeros[4096];
	LONGLONG position, size;
	if (PhxDeviceKind(file) == PhxNullDevice)
	{
		SetLastError(ERROR_INVALID_FUNCTION);
		return FALSE;
	}
	if (!SetFilePointerEx(file, 0, &position, 1) || !GetFileSizeEx(file, &size))
		return FALSE;
	if (position < size)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	SetFilePointerEx(file, 0, NULL, 2);
	for (LONGLONG left = position - size; left > 0;)
	{
		DWORD written = 0, chunk = left > (LONGLONG)sizeof(zeros) ? (DWORD)sizeof(zeros) : (DWORD)left;
		if (!WriteFile(file, zeros, chunk, &written, NULL) || written == 0)
		{
			SetFilePointerEx(file, position, NULL, 0);
			SetLastError(ERROR_DISK_FULL);
			return FALSE;
		}
		left -= written;
	}
	return TRUE;
}

// Every write reaches the volume's cache as it is made; there is nothing held back in the process to flush. The null device refuses, as it does on Windows
PHXAPI BOOL FlushFileBuffers(HANDLE file)
{
	if (PhxDeviceKind(file) == PhxNullDevice)
	{
		SetLastError(ERROR_INVALID_FUNCTION);
		return FALSE;
	}
	return TRUE;
}

// A device is there whether or not a file is, with the attributes Windows gives one, which a command interpreter asks for before it copies from one
PHXAPI DWORD GetFileAttributesW(const wchar_t* name)
{
	char path[MAX_PATH];
	ULONG64 size;
	BOOL directory;
	if (name != NULL && PhxDeviceName(name) != 0)
	{
		if (PhxDeviceDirectory(name))
			return FILE_ATTRIBUTE_ARCHIVE;
		SetLastError(ERROR_PATH_NOT_FOUND);
		return INVALID_FILE_ATTRIBUTES;
	}
	int length = PhxPathToAlloy(name, path, sizeof(path));
	if (length <= 0 || !PhxStat(path, length, &size, &directory))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_FILE_ATTRIBUTES;
	}
	return directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
}

// Whether the directory a device is named in is there, as it must be for the device to be: the null device is in every directory, which is how an old script asks whether a directory exists
BOOL PhxDeviceDirectory(const wchar_t* name)
{
	wchar_t directory[MAX_PATH];
	size_t length = 0;
	if (wcsncmp(name, L"\\\\.\\", 4) == 0)
		return TRUE;
	for (size_t i = 0; name[i] != 0; i++)
	{
		if (name[i] == '\\' || name[i] == '/')
			length = i + 1;
	}
	if (length == 0)
		return TRUE;
	if (length >= MAX_PATH)
		return FALSE;
	memcpy(directory, name, length * sizeof(wchar_t));
	directory[length] = 0;
	DWORD attributes = GetFileAttributesW(directory);
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

PHXAPI DWORD GetFileAttributesA(const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	DWORD attributes = GetFileAttributesW(wide);
	free(wide);
	return attributes;
}

// A device has attributes and nothing else a file has: asked for the rest, Windows refuses, each name in its own way
PHXAPI BOOL GetFileAttributesExW(const wchar_t* name, int level, WIN32_FILE_ATTRIBUTE_DATA* data)
{
	(void)level;
	char path[MAX_PATH];
	ULONG64 size;
	BOOL directory;
	int device = name != NULL ? PhxDeviceName(name) : 0;
	if (device != 0)
	{
		SetLastError(!PhxDeviceDirectory(name) ? ERROR_PATH_NOT_FOUND : device == PhxNameCon || device == PhxNameNul ? ERROR_INVALID_PARAMETER : ERROR_INVALID_FUNCTION);
		return FALSE;
	}
	int length = PhxPathToAlloy(name, path, sizeof(path));
	if (length <= 0 || !PhxStat(path, length, &size, &directory))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	data->dwFileAttributes = directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
	PhxSetFileTimes(&data->ftCreationTime, &data->ftLastAccessTime, &data->ftLastWriteTime);
	data->nFileSizeHigh = (DWORD)(size >> 32);
	data->nFileSizeLow = (DWORD)size;
	return TRUE;
}

// How many names a directory holds, up to one, or less than nothing when the path is no directory
static LONG64 PhxFirstEntry(const char* path, int length)
{
	PhxDirectoryEntry entry;
	PhxDirectoryListing listing = { (ULONG64)&entry, 1, 0 };
	return PhxSyscall3(PhxSysListDirectory, path, length, &listing);
}

BOOL PhxDirectoryIsEmpty(const wchar_t* name)
{
	char path[MAX_PATH];
	int length = PhxPathToAlloy(name, path, sizeof(path));
	return length > 0 && PhxFirstEntry(path, length) == 0;
}

// A file is deleted as a file and a directory removed as a directory, and only an empty one; the error says which of those it was not
static BOOL PhxDelete(const wchar_t* name, BOOL wantDirectory)
{
	char path[MAX_PATH];
	ULONG64 size;
	BOOL directory;
	int length = PhxPathToAlloy(name, path, sizeof(path));
	DWORD error = ERROR_SUCCESS;
	if (length <= 0 || !PhxStat(path, length, &size, &directory))
		error = ERROR_FILE_NOT_FOUND;
	else if (directory != wantDirectory)
		error = wantDirectory ? ERROR_DIRECTORY : ERROR_ACCESS_DENIED;
	else if (directory && PhxFirstEntry(path, length) > 0)
		error = ERROR_DIR_NOT_EMPTY;
	else if (!PhxSharingAllows(name, 4, 7))
		error = ERROR_SHARING_VIOLATION;
	else if (PhxSyscall2(PhxSysDeleteFile, path, length) != 0)
		error = ERROR_ACCESS_DENIED;
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

// A device is not to be deleted
PHXAPI BOOL DeleteFileW(const wchar_t* name)
{
	if (name != NULL && PhxDeviceName(name) != 0)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	return PhxDelete(name, FALSE);
}

PHXAPI BOOL DeleteFileA(const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL deleted = DeleteFileW(wide);
	free(wide);
	return deleted;
}

PHXAPI BOOL RemoveDirectoryW(const wchar_t* name)
{
	return PhxDelete(name, TRUE);
}

PHXAPI BOOL CreateDirectoryW(const wchar_t* name, PVOID security)
{
	(void)security;
	char path[MAX_PATH];
	ULONG64 size;
	BOOL directory;
	int length = PhxPathToAlloy(name, path, sizeof(path));
	if (length > 0 && PhxStat(path, length, &size, &directory))
	{
		SetLastError(ERROR_ALREADY_EXISTS);
		return FALSE;
	}
	if (length <= 0 || PhxSyscall2(PhxSysCreateDirectory, path, length) != 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

PHXAPI BOOL CreateDirectoryA(const char* name, PVOID security)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL created = CreateDirectoryW(wide, security);
	free(wide);
	return created;
}

PHXAPI BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags)
{
	char fromPath[MAX_PATH];
	char toPath[MAX_PATH];
	int fromLength = PhxPathToAlloy(from, fromPath, sizeof(fromPath));
	int toLength = PhxPathToAlloy(to, toPath, sizeof(toPath));
	if (fromLength <= 0 || toLength <= 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return FALSE;
	}
	if (!PhxSharingAllows(from, 4, 7))
	{
		SetLastError(ERROR_SHARING_VIOLATION);
		return FALSE;
	}
	if ((flags & 1) != 0)
		PhxSyscall2(PhxSysDeleteFile, toPath, toLength);
	if (PhxSyscall4(PhxSysMoveFile, fromPath, fromLength, toPath, toLength) != 0)
	{
		ULONG64 size;
		BOOL directory;
		SetLastError(PhxStat(toPath, toLength, &size, &directory) ? ERROR_ALREADY_EXISTS : ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

PHXAPI BOOL MoveFileW(const wchar_t* from, const wchar_t* to)
{
	return MoveFileExW(from, to, 0);
}

// DOS wildcards without regard to case: * is any run, ? any one character, and "*.*" every name as it always has been
static BOOL PhxMatch(const wchar_t* pattern, const wchar_t* name)
{
	for (; *pattern != 0; pattern++, name++)
	{
		if (*pattern == '*')
		{
			while (pattern[1] == '*')
				pattern++;
			if (pattern[1] == 0 || (pattern[1] == '.' && pattern[2] == '*' && pattern[3] == 0))
				return TRUE;
			for (; *name != 0; name++)
			{
				if (PhxMatch(pattern + 1, name))
					return TRUE;
			}
			return PhxMatch(pattern + 1, name);
		}
		if (*name == 0 || (*pattern != '?' && towlower(*pattern) != towlower(*name)))
			return FALSE;
	}
	return *name == 0;
}

PHXAPI BOOL FindNextFileW(HANDLE handle, WIN32_FIND_DATAW* data)
{
	PhxFind* find = (PhxFind*)handle;
	if (find == NULL || handle == INVALID_HANDLE_VALUE || find->Magic != PhxFindMagic)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	while (find->Next < find->Count)
	{
		const PhxDirectoryEntry* entry = &find->Entries[find->Next++];
		wchar_t name[MAX_PATH];
		size_t length = 0;
		for (; entry->Name[length] != 0 && length < MAX_PATH - 1; length++)
			name[length] = (wchar_t)(BYTE)entry->Name[length];
		name[length] = 0;
		if (!PhxMatch(find->Pattern, name))
			continue;
		memset(data, 0, sizeof(WIN32_FIND_DATAW));
		data->dwFileAttributes = entry->Directory != 0 ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
		PhxSetFileTimes(&data->ftCreationTime, &data->ftLastAccessTime, &data->ftLastWriteTime);
		data->nFileSizeHigh = (DWORD)(entry->Size >> 32);
		data->nFileSizeLow = (DWORD)entry->Size;
		memcpy(data->cFileName, name, (length + 1) * sizeof(wchar_t));
		return TRUE;
	}
	SetLastError(ERROR_NO_MORE_FILES);
	return FALSE;
}

// The name of a device as it was written, after any directory and a device's prefix
static const wchar_t* PhxDeviceLast(const wchar_t* name)
{
	const wchar_t* last = name;
	for (const wchar_t* at = name; *at != 0; at++)
	{
		if (*at == '\\' || *at == '/')
			last = at + 1;
	}
	return last;
}

// A search for a device finds it, an empty file of that name in a directory that is there, as a search on Windows does; a command interpreter looks for what it is to copy this way before it opens it
static HANDLE PhxFindDevice(const wchar_t* name, WIN32_FIND_DATAW* data)
{
	if (!PhxDeviceDirectory(name))
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	PhxFind* find = (PhxFind*)calloc(1, sizeof(PhxFind));
	find->Magic = PhxFindMagic;
	find->Entries = (PhxDirectoryEntry*)calloc(1, sizeof(PhxDirectoryEntry));
	find->Count = 1;
	find->Pattern[0] = '*';
	name = PhxDeviceLast(name);
	for (int i = 0; name[i] != 0 && name[i] != ':' && i < 15; i++)
		find->Entries[0].Name[i] = (char)name[i];
	FindNextFileW(find, data);
	return find;
}

PHXAPI HANDLE FindFirstFileExW(const wchar_t* name, int level, WIN32_FIND_DATAW* data, int searchOp, PVOID filter, DWORD flags)
{
	(void)level;
	(void)searchOp;
	(void)filter;
	(void)flags;
	wchar_t full[MAX_PATH];
	char path[MAX_PATH];
	if (name != NULL && PhxDeviceName(name) != 0)
		return PhxFindDevice(name, data);
	if (name == NULL || PhxFullPath(name, full, MAX_PATH) <= 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	wchar_t* slash = wcsrchr(full, '\\');
	PhxFind* find = (PhxFind*)calloc(1, sizeof(PhxFind));
	find->Magic = PhxFindMagic;
	PhxWideCopy(find->Pattern, slash + 1, MAX_PATH);
	slash[slash == full + 2 ? 1 : 0] = 0;
	int length = PhxPathToAlloy(full, path, sizeof(path));
	DWORD capacity = 64;
	find->Entries = (PhxDirectoryEntry*)malloc(capacity * sizeof(PhxDirectoryEntry));
	// Every directory but a root holds itself and its parent on Windows, first in the listing; a program that walks a tree looks for them, and dir shows them
	for (int dot = 1; dot <= 2 && wcslen(full) > 3; dot++)
	{
		PhxDirectoryEntry* entry = &find->Entries[find->Count++];
		memset(entry, 0, sizeof(PhxDirectoryEntry));
		memset(entry->Name, '.', (size_t)dot);
		entry->Directory = 1;
	}
	PhxDirectoryListing listing = { 0, 0, 0 };
	// The kernel gives a directory a few names at a time and none when there are no more
	for (;;)
	{
		if (find->Count == capacity)
		{
			capacity *= 2;
			find->Entries = (PhxDirectoryEntry*)realloc(find->Entries, capacity * sizeof(PhxDirectoryEntry));
		}
		listing.Entries = (ULONG64)(find->Entries + find->Count);
		listing.Count = capacity - find->Count;
		LONG64 read = PhxSyscall3(PhxSysListDirectory, path, length, &listing);
		if (read < 0)
		{
			free(find->Entries);
			free(find);
			SetLastError(ERROR_PATH_NOT_FOUND);
			return INVALID_HANDLE_VALUE;
		}
		if (read == 0)
			break;
		find->Count += (DWORD)read;
	}
	if (!FindNextFileW(find, data))
	{
		free(find->Entries);
		free(find);
		SetLastError(ERROR_FILE_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	return find;
}

PHXAPI HANDLE FindFirstFileW(const wchar_t* name, WIN32_FIND_DATAW* data)
{
	return FindFirstFileExW(name, 0, data, 0, NULL, 0);
}

PHXAPI BOOL FindClose(HANDLE handle)
{
	PhxFind* find = (PhxFind*)handle;
	if (find == NULL || handle == INVALID_HANDLE_VALUE || find->Magic != PhxFindMagic)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	find->Magic = 0;
	free(find->Entries);
	free(find);
	return TRUE;
}

// The full path of a device, which is one whatever directory it is asked about: the device prefix and the name without its directory or its colon
static int PhxDevicePath(const wchar_t* name, wchar_t* full)
{
	wcscpy(full, L"\\\\.\\");
	wcscat(full, PhxDeviceLast(name));
	int length = (int)wcslen(full);
	if (full[length - 1] == ':')
		full[--length] = 0;
	return length;
}

// The length without the terminator when the path fits, the size needed with it when it doesn't. A command interpreter tells that copy con reads what is typed by the device prefix on the full path
PHXAPI DWORD GetFullPathNameW(const wchar_t* name, DWORD size, wchar_t* buffer, wchar_t** filePart)
{
	wchar_t full[MAX_PATH];
	int length = name == NULL || name[0] == 0 ? -1 : PhxDeviceName(name) != 0 ? PhxDevicePath(name, full) : PhxFullPath(name, full, MAX_PATH);
	if (length <= 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	if ((DWORD)length >= size)
		return (DWORD)length + 1;
	memcpy(buffer, full, ((size_t)length + 1) * sizeof(wchar_t));
	// A device named without its prefix has no file part
	if (filePart != NULL)
	{
		wchar_t* slash = wcsrchr(buffer, '\\');
		BOOL device = PhxDeviceName(name) != 0 && wcsncmp(name, L"\\\\.\\", 4) != 0;
		*filePart = slash != NULL && slash[1] != 0 && !device ? slash + 1 : NULL;
	}
	return (DWORD)length;
}

PHXAPI DWORD GetCurrentDirectoryW(DWORD size, wchar_t* buffer)
{
	wchar_t directory[MAX_PATH];
	int length = PhxCurrentDirectory(directory, MAX_PATH);
	if (length < 0)
		return 0;
	if ((DWORD)length >= size)
		return (DWORD)length + 1;
	memcpy(buffer, directory, ((size_t)length + 1) * sizeof(wchar_t));
	return (DWORD)length;
}

PHXAPI BOOL SetCurrentDirectoryW(const wchar_t* name)
{
	char path[MAX_PATH];
	int length = PhxPathToAlloy(name, path, sizeof(path));
	if (length <= 0 || PhxSyscall2(PhxSysSetCurrentDirectory, path, length) != 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

PHXAPI DWORD GetTempPathW(DWORD size, wchar_t* buffer)
{
	static const wchar_t path[] = L"C:\\tmp\\";
	static volatile LONG s_made;
	DWORD length = sizeof(path) / sizeof(wchar_t) - 1;
	// On Windows the directory is always there, so it is made the first time a program asks where it is
	if (_InterlockedExchange(&s_made, 1) == 0)
		PhxSyscall2(PhxSysCreateDirectory, "/tmp", 4);
	if (length >= size)
		return length + 1;
	memcpy(buffer, path, sizeof(path));
	return length;
}

// Alloy has one name for a file, so the long and the short form of a path that exists are the path itself
PHXAPI DWORD GetLongPathNameW(const wchar_t* path, wchar_t* buffer, DWORD size)
{
	if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES)
		return 0;
	DWORD length = (DWORD)wcslen(path);
	if (length >= size)
		return length + 1;
	memmove(buffer, path, ((size_t)length + 1) * sizeof(wchar_t));
	return length;
}

PHXAPI DWORD GetShortPathNameW(const wchar_t* path, wchar_t* buffer, DWORD size)
{
	return GetLongPathNameW(path, buffer, size);
}
