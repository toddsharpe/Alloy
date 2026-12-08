// What the host remembers of the handles CreateFileW gave out (the path, whether it is a directory, whether closing it deletes the file) and the calls that ask a handle about its file or change it
#include "host.h"
#include "crt.h"

#define FILE_TYPE_DISK 1
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define FILE_ATTRIBUTE_ARCHIVE 0x20
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_NO_MORE_FILES 18
#define ERROR_BAD_LENGTH 24
#define ERROR_DIR_NOT_EMPTY 145
#define ERROR_MORE_DATA 234
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define PhxVolumeSerial 0xA110F00D
#define PhxCopyBuffer 0x10000

enum { PhxFileBasicInfo = 0, PhxFileStandardInfo = 1, PhxFileNameInfo = 2, PhxFileRenameInfo = 3, PhxFileDispositionInfo = 4, PhxFileAttributeTagInfo = 9, PhxFileIdBothDirectoryInfo = 10, PhxFileIdBothDirectoryRestartInfo = 11, PhxFileFullDirectoryInfo = 14, PhxFileFullDirectoryRestartInfo = 15, PhxFileIdInfo = 18, PhxFileDispositionInfoEx = 21 };
enum { PhxListDot, PhxListDotDot, PhxListEntry, PhxListEnd };

HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
BOOL DeleteFileW(const wchar_t* name);
BOOL RemoveDirectoryW(const wchar_t* name);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);
DWORD GetFileAttributesW(const wchar_t* name);
DWORD GetTempPathW(DWORD size, wchar_t* buffer);
HANDLE FindFirstFileW(const wchar_t* name, WIN32_FIND_DATAW* data);
BOOL FindNextFileW(HANDLE handle, WIN32_FIND_DATAW* data);
BOOL FindClose(HANDLE handle);
BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, wchar_t* fileSystem, DWORD fileSystemSize);

// Where a directory's handle is in being read through it: the entry to give next, and the search the entries come from
typedef struct
{
	HANDLE Find;
	int Stage;
	WIN32_FIND_DATAW Entry;
} PhxListing;

typedef struct PhxOpenFile
{
	struct PhxOpenFile* Next;
	HANDLE Handle;
	BOOL Directory;
	BOOL DeleteOnClose;
	DWORD Access;
	DWORD Share;
	PhxListing* Listing;
	wchar_t Path[MAX_PATH];
} PhxOpenFile;

typedef struct
{
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD dwVolumeSerialNumber;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
	DWORD nNumberOfLinks;
	DWORD nFileIndexHigh;
	DWORD nFileIndexLow;
} BY_HANDLE_FILE_INFORMATION;

typedef struct { FILETIME CreationTime; FILETIME LastAccessTime; FILETIME LastWriteTime; FILETIME ChangeTime; DWORD FileAttributes; DWORD Reserved; } PhxBasicInfo;
typedef struct { LONGLONG AllocationSize; LONGLONG EndOfFile; DWORD NumberOfLinks; BOOLEAN DeletePending; BOOLEAN Directory; } PhxStandardInfo;
typedef struct { DWORD FileNameLength; wchar_t FileName[1]; } PhxNameInfo;
typedef struct { DWORD FileAttributes; DWORD ReparseTag; } PhxAttributeTagInfo;
typedef struct { ULONGLONG VolumeSerialNumber; ULONGLONG FileId[2]; } PhxIdInfo;
typedef struct { DWORD Flags; HANDLE RootDirectory; DWORD FileNameLength; wchar_t FileName[1]; } PhxRenameInfo;

// What a handle's file is, gathered at the moment of asking
typedef struct
{
	wchar_t Path[MAX_PATH];
	ULONGLONG Size;
	ULONGLONG Identity;
	DWORD Attributes;
	BOOL DeletePending;
} PhxFileFacts;

static CRITICAL_SECTION s_fileLock;
static PhxOpenFile* s_files;

void PhxInitializeFiles(void)
{
	InitializeCriticalSection(&s_fileLock);
}

// Whether a path may be opened to read, write or delete (bits 1, 2 and 4, the share mode's own) beside the handles already open on it: each side must allow what the other does. Only this process's handles are known
BOOL PhxSharingAllows(const wchar_t* name, DWORD access, DWORD share)
{
	wchar_t path[MAX_PATH];
	BOOL allowed = TRUE;
	if (PhxFullPath(name, path, MAX_PATH) <= 0)
		return TRUE;
	EnterCriticalSection(&s_fileLock);
	for (PhxOpenFile* file = s_files; file != NULL && allowed; file = file->Next)
		allowed = _wcsicmp(file->Path, path) != 0 || ((access & ~file->Share) == 0 && (file->Access & ~share) == 0);
	LeaveCriticalSection(&s_fileLock);
	return allowed;
}

void PhxRememberFile(HANDLE handle, const wchar_t* name, DWORD access, DWORD share, BOOL directory, BOOL deleteOnClose)
{
	PhxOpenFile* file = (PhxOpenFile*)calloc(1, sizeof(PhxOpenFile));
	if (file == NULL)
		return;
	file->Handle = handle;
	file->Access = access;
	file->Share = share & 7;
	file->Directory = directory;
	file->DeleteOnClose = deleteOnClose;
	if (PhxFullPath(name, file->Path, MAX_PATH) <= 0)
		file->Path[0] = 0;
	EnterCriticalSection(&s_fileLock);
	file->Next = s_files;
	s_files = file;
	LeaveCriticalSection(&s_fileLock);
}

// A copy of what is remembered, since the record may go as soon as the lock does
static BOOL PhxFindOpenFile(HANDLE handle, PhxOpenFile* copy)
{
	BOOL found = FALSE;
	EnterCriticalSection(&s_fileLock);
	for (PhxOpenFile* file = s_files; file != NULL && !found; file = file->Next)
	{
		if (file->Handle == handle)
		{
			*copy = *file;
			found = TRUE;
		}
	}
	LeaveCriticalSection(&s_fileLock);
	return found;
}

// Changes what is remembered: the mark for deletion, or the path after a rename
static BOOL PhxUpdateOpenFile(HANDLE handle, const BOOL* deleteOnClose, const wchar_t* path)
{
	BOOL found = FALSE;
	EnterCriticalSection(&s_fileLock);
	for (PhxOpenFile* file = s_files; file != NULL && !found; file = file->Next)
	{
		if (file->Handle != handle)
			continue;
		if (deleteOnClose != NULL)
			file->DeleteOnClose = *deleteOnClose;
		if (path != NULL)
			PhxWideCopy(file->Path, path, MAX_PATH);
		found = TRUE;
	}
	LeaveCriticalSection(&s_fileLock);
	if (!found)
		SetLastError(ERROR_INVALID_HANDLE);
	return found;
}

// Closes a handle CreateFileW gave out, if it is one: the record goes before the handle, whose number may be given out again at once, and a file marked for deletion goes after
BOOL PhxCloseOpenFile(HANDLE handle, BOOL* result)
{
	PhxOpenFile* file = NULL;
	EnterCriticalSection(&s_fileLock);
	for (PhxOpenFile** link = &s_files; *link != NULL; link = &(*link)->Next)
	{
		if ((*link)->Handle == handle)
		{
			file = *link;
			*link = file->Next;
			break;
		}
	}
	LeaveCriticalSection(&s_fileLock);
	if (file == NULL)
		return FALSE;
	*result = PhxBaseCloseHandle(handle);
	if (file->Listing != NULL && file->Listing->Find != INVALID_HANDLE_VALUE)
		FindClose(file->Listing->Find);
	free(file->Listing);
	if (file->DeleteOnClose && file->Directory)
		RemoveDirectoryW(file->Path);
	else if (file->DeleteOnClose)
		DeleteFileW(file->Path);
	free(file);
	return TRUE;
}

BOOL PhxIsDiskFile(HANDLE handle)
{
	PhxOpenFile known;
	return PhxFindOpenFile(handle, &known) && !known.Directory;
}

BOOL PhxOpenFilePath(HANDLE handle, wchar_t* path, BOOL* directory)
{
	PhxOpenFile known;
	if (!PhxFindOpenFile(handle, &known))
		return FALSE;
	PhxWideCopy(path, known.Path, MAX_PATH);
	*directory = known.Directory;
	return TRUE;
}

// A second handle to an open file is remembered as the first is, apart from the mark for deletion, which stays with the first
void PhxAdoptDuplicate(HANDLE source, HANDLE duplicate)
{
	PhxOpenFile known;
	if (PhxFindOpenFile(source, &known))
		PhxRememberFile(duplicate, known.Path, known.Access, known.Share, known.Directory, FALSE);
}

DWORD GetFileType(HANDLE file)
{
	PhxOpenFile known;
	if (!PhxFindOpenFile(file, &known))
		return PhxBaseGetFileType(file);
	SetLastError(ERROR_SUCCESS);
	return FILE_TYPE_DISK;
}

// A file has no number of its own on Alloy, so its identity is its path's hash, which two handles to one file share
static ULONGLONG PhxPathIdentity(const wchar_t* path)
{
	ULONGLONG hash = 0xCBF29CE484222325ULL;
	for (; *path != 0; path++)
		hash = (hash ^ towlower(*path)) * 0x100000001B3ULL;
	return hash;
}

static BOOL PhxGetFileFacts(HANDLE handle, PhxFileFacts* facts)
{
	PhxOpenFile file;
	BOOL known = PhxFindOpenFile(handle, &file);
	memset(facts, 0, sizeof(PhxFileFacts));
	facts->Attributes = known && file.Directory ? FILE_ATTRIBUTE_DIRECTORY : FILE_ATTRIBUTE_ARCHIVE;
	facts->Identity = (ULONGLONG)handle;
	if (known)
	{
		PhxWideCopy(facts->Path, file.Path, MAX_PATH);
		facts->Identity = PhxPathIdentity(file.Path);
		facts->DeletePending = file.DeleteOnClose;
		if (file.Directory)
			return TRUE;
	}
	LONG64 size = PhxSyscall1(PhxSysGetFileSize, handle);
	if (size < 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	facts->Size = (ULONGLONG)size;
	return TRUE;
}

PHXAPI BOOL GetFileInformationByHandle(HANDLE handle, BY_HANDLE_FILE_INFORMATION* information)
{
	PhxFileFacts facts;
	if (!PhxGetFileFacts(handle, &facts))
		return FALSE;
	memset(information, 0, sizeof(BY_HANDLE_FILE_INFORMATION));
	information->dwFileAttributes = facts.Attributes;
	PhxSetFileTimes(&information->ftCreationTime, &information->ftLastAccessTime, &information->ftLastWriteTime);
	information->dwVolumeSerialNumber = PhxVolumeSerial;
	information->nFileSizeHigh = (DWORD)(facts.Size >> 32);
	information->nFileSizeLow = (DWORD)facts.Size;
	information->nNumberOfLinks = 1;
	information->nFileIndexHigh = (DWORD)(facts.Identity >> 32);
	information->nFileIndexLow = (DWORD)facts.Identity;
	return TRUE;
}

static void PhxSetDotEntry(WIN32_FIND_DATAW* entry, const wchar_t* name)
{
	memset(entry, 0, sizeof(WIN32_FIND_DATAW));
	entry->dwFileAttributes = FILE_ATTRIBUTE_DIRECTORY;
	PhxSetFileTimes(&entry->ftCreationTime, &entry->ftLastAccessTime, &entry->ftLastWriteTime);
	PhxWideCopy(entry->cFileName, name, MAX_PATH);
}

static void PhxStartSearch(PhxListing* listing, const wchar_t* path)
{
	wchar_t pattern[MAX_PATH + 2];
	PhxWideCopy(pattern, path, MAX_PATH);
	size_t length = wcslen(pattern);
	if (length != 0 && pattern[length - 1] != '\\')
		pattern[length++] = '\\';
	pattern[length] = '*';
	pattern[length + 1] = 0;
	listing->Find = FindFirstFileW(pattern, &listing->Entry);
	listing->Stage = listing->Find != INVALID_HANDLE_VALUE ? PhxListEntry : PhxListEnd;
}

// Puts the entry after the current one in the listing: "." and ".." come first, as every directory but a root has them on Windows, then what a search of the directory finds
static void PhxAdvanceListing(PhxListing* listing, const wchar_t* path)
{
	if (listing->Stage == PhxListDot)
	{
		PhxSetDotEntry(&listing->Entry, L"..");
		listing->Stage = PhxListDotDot;
	}
	else if (listing->Stage == PhxListDotDot)
	{
		PhxStartSearch(listing, path);
	}
	else if (listing->Stage == PhxListEntry && !FindNextFileW(listing->Find, &listing->Entry))
	{
		listing->Stage = PhxListEnd;
	}
}

// A directory read through its handle, which is how Go lists one: each call fills the buffer with as many entries as fit, chained by offsets, and the handle keeps its place until a restart class or its close. The two layouts share their first 68 bytes; the one with ids has a short name and the id before the name
static BOOL PhxListDirectory(HANDLE handle, int kind, BYTE* buffer, DWORD size)
{
	BOOL withId = kind == PhxFileIdBothDirectoryInfo || kind == PhxFileIdBothDirectoryRestartInfo;
	BOOL restart = kind == PhxFileIdBothDirectoryRestartInfo || kind == PhxFileFullDirectoryRestartInfo;
	DWORD nameOffset = withId ? 104 : 68;
	DWORD error = ERROR_SUCCESS;
	DWORD used = 0;
	BYTE* previous = NULL;
	EnterCriticalSection(&s_fileLock);
	PhxOpenFile* file = s_files;
	while (file != NULL && file->Handle != handle)
		file = file->Next;
	if (file == NULL || !file->Directory)
	{
		LeaveCriticalSection(&s_fileLock);
		SetLastError(file == NULL ? ERROR_INVALID_HANDLE : ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	PhxListing* listing = file->Listing;
	if (listing != NULL && restart)
	{
		if (listing->Find != INVALID_HANDLE_VALUE)
			FindClose(listing->Find);
		free(listing);
		listing = NULL;
	}
	if (listing == NULL)
	{
		listing = (PhxListing*)calloc(1, sizeof(PhxListing));
		listing->Find = INVALID_HANDLE_VALUE;
		file->Listing = listing;
		if (wcslen(file->Path) > 3)
			PhxSetDotEntry(&listing->Entry, L".");
		else
			PhxStartSearch(listing, file->Path);
	}
	while (listing->Stage != PhxListEnd)
	{
		const WIN32_FIND_DATAW* entry = &listing->Entry;
		DWORD nameBytes = (DWORD)(wcslen(entry->cFileName) * sizeof(wchar_t));
		DWORD length = (nameOffset + nameBytes + 7) & ~7u;
		if (used + length > size)
			break;
		BYTE* at = buffer + used;
		LONGLONG fileSize = (LONGLONG)(((ULONGLONG)entry->nFileSizeHigh << 32) | entry->nFileSizeLow);
		LONGLONG allocated = (fileSize + 4095) & ~4095LL;
		memset(at, 0, length);
		memcpy(at + 8, &entry->ftCreationTime, 8);
		memcpy(at + 16, &entry->ftLastAccessTime, 8);
		memcpy(at + 24, &entry->ftLastWriteTime, 8);
		memcpy(at + 32, &entry->ftLastWriteTime, 8);
		memcpy(at + 40, &fileSize, 8);
		memcpy(at + 48, &allocated, 8);
		memcpy(at + 56, &entry->dwFileAttributes, 4);
		memcpy(at + 60, &nameBytes, 4);
		if (withId)
		{
			wchar_t full[MAX_PATH * 2 + 2];
			PhxWideCopy(full, file->Path, MAX_PATH);
			wcscat(full, L"\\");
			wcscat(full, entry->cFileName);
			ULONGLONG identity = PhxPathIdentity(full);
			memcpy(at + 96, &identity, 8);
		}
		memcpy(at + nameOffset, entry->cFileName, nameBytes);
		if (previous != NULL)
		{
			DWORD offset = (DWORD)(at - previous);
			memcpy(previous, &offset, 4);
		}
		previous = at;
		used += length;
		PhxAdvanceListing(listing, file->Path);
	}
	if (used == 0)
		error = listing->Stage == PhxListEnd ? ERROR_NO_MORE_FILES : ERROR_BAD_LENGTH;
	LeaveCriticalSection(&s_fileLock);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

PHXAPI BOOL GetFileInformationByHandleEx(HANDLE handle, int kind, PVOID buffer, DWORD size)
{
	if (kind == PhxFileIdBothDirectoryInfo || kind == PhxFileIdBothDirectoryRestartInfo || kind == PhxFileFullDirectoryInfo || kind == PhxFileFullDirectoryRestartInfo)
		return PhxListDirectory(handle, kind, (BYTE*)buffer, size);
	PhxFileFacts facts;
	if (!PhxGetFileFacts(handle, &facts))
		return FALSE;
	BOOL directory = (facts.Attributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
	DWORD needed = kind == PhxFileBasicInfo ? sizeof(PhxBasicInfo) : kind == PhxFileStandardInfo ? sizeof(PhxStandardInfo) : kind == PhxFileNameInfo ? sizeof(PhxNameInfo) : kind == PhxFileAttributeTagInfo ? sizeof(PhxAttributeTagInfo) : kind == PhxFileIdInfo ? sizeof(PhxIdInfo) : 0;
	if (needed == 0 || size < needed)
	{
		SetLastError(needed == 0 ? ERROR_INVALID_PARAMETER : ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memset(buffer, 0, needed);
	if (kind == PhxFileBasicInfo)
	{
		PhxBasicInfo* basic = (PhxBasicInfo*)buffer;
		PhxSetFileTimes(&basic->CreationTime, &basic->LastAccessTime, &basic->LastWriteTime);
		basic->ChangeTime = basic->LastWriteTime;
		basic->FileAttributes = facts.Attributes;
	}
	else if (kind == PhxFileStandardInfo)
	{
		PhxStandardInfo* standard = (PhxStandardInfo*)buffer;
		standard->AllocationSize = (LONGLONG)((facts.Size + 4095) & ~4095ULL);
		standard->EndOfFile = (LONGLONG)facts.Size;
		standard->NumberOfLinks = 1;
		standard->DeletePending = (BOOLEAN)facts.DeletePending;
		standard->Directory = (BOOLEAN)directory;
	}
	else if (kind == PhxFileNameInfo)
	{
		// The name is the path without its drive, and as much of it as fits is given with the whole length
		PhxNameInfo* name = (PhxNameInfo*)buffer;
		const wchar_t* path = facts.Path[0] != 0 ? facts.Path + 2 : L"";
		DWORD bytes = (DWORD)(wcslen(path) * sizeof(wchar_t));
		DWORD room = size - (DWORD)PhxOffsetOf(PhxNameInfo, FileName);
		name->FileNameLength = bytes;
		memcpy(name->FileName, path, bytes < room ? bytes : room);
		if (bytes > room)
		{
			SetLastError(ERROR_MORE_DATA);
			return FALSE;
		}
	}
	else if (kind == PhxFileAttributeTagInfo)
	{
		((PhxAttributeTagInfo*)buffer)->FileAttributes = facts.Attributes;
	}
	else
	{
		PhxIdInfo* id = (PhxIdInfo*)buffer;
		id->VolumeSerialNumber = PhxVolumeSerial;
		id->FileId[0] = facts.Identity;
	}
	return TRUE;
}

PHXAPI BOOL SetFileInformationByHandle(HANDLE handle, int kind, PVOID buffer, DWORD size)
{
	if (kind == PhxFileDispositionInfo || kind == PhxFileDispositionInfoEx)
	{
		// Windows refuses the mark for a directory with anything in it, which is how a caller learns it must empty it first
		BOOL marked = kind == PhxFileDispositionInfo ? *(BYTE*)buffer != 0 : (*(DWORD*)buffer & 1) != 0;
		PhxOpenFile file;
		if (marked && PhxFindOpenFile(handle, &file) && file.Directory && !PhxDirectoryIsEmpty(file.Path))
		{
			SetLastError(ERROR_DIR_NOT_EMPTY);
			return FALSE;
		}
		return PhxUpdateOpenFile(handle, &marked, NULL);
	}
	if (kind == PhxFileRenameInfo)
	{
		PhxRenameInfo* rename = (PhxRenameInfo*)buffer;
		PhxOpenFile file;
		wchar_t target[MAX_PATH];
		wchar_t full[MAX_PATH];
		DWORD length = rename->FileNameLength / sizeof(wchar_t);
		if (size < sizeof(PhxRenameInfo) || length >= MAX_PATH || !PhxFindOpenFile(handle, &file))
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return FALSE;
		}
		memcpy(target, rename->FileName, length * sizeof(wchar_t));
		target[length] = 0;
		if (PhxFullPath(target, full, MAX_PATH) <= 0 || !MoveFileExW(file.Path, full, (rename->Flags & 1) != 0 ? 1 : 0))
			return FALSE;
		return PhxUpdateOpenFile(handle, NULL, full);
	}
	if (kind == PhxFileBasicInfo)
	{
		PhxFileFacts facts;
		return PhxGetFileFacts(handle, &facts);
	}
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

// The path a handle was opened by, made whole: with the drive as Windows writes a long path, or from the root when the volume is not wanted
PHXAPI DWORD GetFinalPathNameByHandleW(HANDLE handle, wchar_t* buffer, DWORD size, DWORD flags)
{
	PhxOpenFile file;
	wchar_t path[MAX_PATH + 8];
	if (!PhxFindOpenFile(handle, &file) || file.Path[0] == 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return 0;
	}
	if ((flags & 4) != 0)
	{
		wcscpy(path, file.Path + 2);
	}
	else
	{
		wcscpy(path, L"\\\\?\\");
		wcscat(path, file.Path);
	}
	DWORD length = (DWORD)wcslen(path);
	if (length >= size)
		return length + 1;
	memcpy(buffer, path, ((size_t)length + 1) * sizeof(wchar_t));
	return length;
}

PHXAPI BOOL GetFileTime(HANDLE handle, FILETIME* creation, FILETIME* access, FILETIME* write)
{
	PhxFileFacts facts;
	FILETIME times[3];
	if (!PhxGetFileFacts(handle, &facts))
		return FALSE;
	PhxSetFileTimes(&times[0], &times[1], &times[2]);
	if (creation != NULL)
		*creation = times[0];
	if (access != NULL)
		*access = times[1];
	if (write != NULL)
		*write = times[2];
	return TRUE;
}

// Times and attributes are not kept, so setting them succeeds for a file that is there and changes nothing
PHXAPI BOOL SetFileTime(HANDLE handle, const FILETIME* creation, const FILETIME* access, const FILETIME* write)
{
	PhxFileFacts facts;
	(void)creation;
	(void)access;
	(void)write;
	return PhxGetFileFacts(handle, &facts);
}

PHXAPI BOOL SetFileAttributesW(const wchar_t* name, DWORD attributes)
{
	(void)attributes;
	return GetFileAttributesW(name) != INVALID_FILE_ATTRIBUTES;
}

PHXAPI BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists)
{
	HANDLE source = CreateFileW(from, GENERIC_READ, 1, NULL, OPEN_EXISTING, 0, NULL);
	if (source == INVALID_HANDLE_VALUE)
		return FALSE;
	HANDLE target = CreateFileW(to, GENERIC_WRITE, 0, NULL, failIfExists ? CREATE_NEW : CREATE_ALWAYS, 0, NULL);
	if (target == INVALID_HANDLE_VALUE)
	{
		DWORD error = GetLastError();
		CloseHandle(source);
		SetLastError(error);
		return FALSE;
	}
	BYTE* buffer = (BYTE*)malloc(PhxCopyBuffer);
	BOOL copied = buffer != NULL;
	DWORD read = 0;
	DWORD written = 0;
	while (copied && ReadFile(source, buffer, PhxCopyBuffer, &read, NULL) && read != 0)
		copied = WriteFile(target, buffer, read, &written, NULL) && written == read;
	DWORD error = copied ? ERROR_SUCCESS : GetLastError();
	free(buffer);
	CloseHandle(source);
	CloseHandle(target);
	if (!copied)
		DeleteFileW(to);
	SetLastError(error);
	return copied;
}

PHXAPI BOOL CreateHardLinkW(const wchar_t* link, const wchar_t* existing, PVOID security)
{
	(void)link;
	(void)existing;
	(void)security;
	SetLastError(ERROR_NOT_SUPPORTED);
	return FALSE;
}

PHXAPI BOOLEAN CreateSymbolicLinkW(const wchar_t* link, const wchar_t* target, DWORD flags)
{
	(void)link;
	(void)target;
	(void)flags;
	SetLastError(ERROR_NOT_SUPPORTED);
	return FALSE;
}

// The kernel does not yet say how full the volume is
PHXAPI BOOL GetDiskFreeSpaceExW(const wchar_t* directory, ULONGLONG* available, ULONGLONG* total, ULONGLONG* unused)
{
	(void)directory;
	(void)available;
	(void)total;
	(void)unused;
	SetLastError(ERROR_NOT_SUPPORTED);
	return FALSE;
}

// There is one volume, so a handle's volume is it
PHXAPI BOOL GetVolumeInformationByHandleW(HANDLE handle, wchar_t* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, wchar_t* fileSystem, DWORD fileSystemSize)
{
	(void)handle;
	return GetVolumeInformationW(NULL, name, nameSize, serial, maximumComponent, flags, fileSystem, fileSystemSize);
}

PHXAPI DWORD GetTempPath2W(DWORD size, wchar_t* buffer)
{
	return GetTempPathW(size, buffer);
}

PHXAPI BOOL AreFileApisANSI(void)
{
	return TRUE;
}
