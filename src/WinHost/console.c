// The console, which Alloy does not have: a program's streams are pipes, files or the kernel log, so every question about a console is answered as Windows answers a program that was started without one; with it the handle, machine and volume questions that have one answer here
#include "host.h"
#include "crt.h"

#define DRIVE_FIXED 3
#define DRIVE_NO_ROOT_DIR 1
#define ERROR_MORE_DATA 234
#define ERROR_INSUFFICIENT_BUFFER 122
#define ERROR_PATH_NOT_FOUND 3
#define PhxVolumeSerial 0xA110F00D

BOOL GetConsoleMode(HANDLE console, DWORD* mode)
{
	(void)console;
	(void)mode;
	SetLastError(ERROR_INVALID_HANDLE);
	return FALSE;
}

// Each of these needs a console to act on
#define PHX_NO_CONSOLE(name, parameters) \
	PHXAPI BOOL name parameters \
	{ \
		SetLastError(ERROR_INVALID_HANDLE); \
		return FALSE; \
	}

PHX_NO_CONSOLE(SetConsoleMode, (HANDLE console, DWORD mode))
PHX_NO_CONSOLE(GetConsoleScreenBufferInfo, (HANDLE console, PVOID info))
PHX_NO_CONSOLE(GetConsoleScreenBufferInfoEx, (HANDLE console, PVOID info))
PHX_NO_CONSOLE(SetConsoleTextAttribute, (HANDLE console, WORD attributes))
PHX_NO_CONSOLE(SetConsoleCursorPosition, (HANDLE console, DWORD position))
PHX_NO_CONSOLE(GetConsoleCursorInfo, (HANDLE console, PVOID info))
PHX_NO_CONSOLE(SetConsoleCursorInfo, (HANDLE console, const void* info))
PHX_NO_CONSOLE(FillConsoleOutputCharacterW, (HANDLE console, wchar_t character, DWORD length, DWORD position, DWORD* written))
PHX_NO_CONSOLE(FillConsoleOutputCharacterA, (HANDLE console, char character, DWORD length, DWORD position, DWORD* written))
PHX_NO_CONSOLE(FillConsoleOutputAttribute, (HANDLE console, WORD attribute, DWORD length, DWORD position, DWORD* written))
PHX_NO_CONSOLE(ScrollConsoleScreenBufferW, (HANDLE console, const void* scroll, const void* clip, DWORD origin, const void* fill))
PHX_NO_CONSOLE(SetConsoleScreenBufferSize, (HANDLE console, DWORD size))
PHX_NO_CONSOLE(SetConsoleWindowInfo, (HANDLE console, BOOL absolute, const void* window))

// A size of nothing is how this one says it failed
PHXAPI DWORD GetLargestConsoleWindowSize(HANDLE console)
{
	(void)console;
	SetLastError(ERROR_INVALID_HANDLE);
	return 0;
}
PHX_NO_CONSOLE(GetNumberOfConsoleInputEvents, (HANDLE console, DWORD* count))
PHX_NO_CONSOLE(ReadConsoleInputW, (HANDLE console, PVOID records, DWORD length, DWORD* read))
PHX_NO_CONSOLE(ReadConsoleInputA, (HANDLE console, PVOID records, DWORD length, DWORD* read))
PHX_NO_CONSOLE(PeekConsoleInputW, (HANDLE console, PVOID records, DWORD length, DWORD* read))
PHX_NO_CONSOLE(PeekConsoleInputA, (HANDLE console, PVOID records, DWORD length, DWORD* read))
PHX_NO_CONSOLE(FlushConsoleInputBuffer, (HANDLE console))
PHX_NO_CONSOLE(ReadConsoleA, (HANDLE console, PVOID buffer, DWORD count, DWORD* read, PVOID control))
PHX_NO_CONSOLE(WriteConsoleA, (HANDLE console, const void* buffer, DWORD count, DWORD* written, PVOID reserved))
PHX_NO_CONSOLE(SetConsoleTitleW, (const wchar_t* title))
PHX_NO_CONSOLE(SetConsoleTitleA, (const char* title))
PHX_NO_CONSOLE(AttachConsole, (DWORD processId))
PHX_NO_CONSOLE(FreeConsole, (void))
PHX_NO_CONSOLE(AllocConsole, (void))
PHX_NO_CONSOLE(GenerateConsoleCtrlEvent, (DWORD event, DWORD group))

PHXAPI DWORD GetConsoleTitleW(wchar_t* title, DWORD size)
{
	if (size != 0)
		title[0] = 0;
	SetLastError(ERROR_INVALID_HANDLE);
	return 0;
}

PHXAPI HWND GetConsoleWindow(void)
{
	return NULL;
}

PHXAPI BOOL SetConsoleCP(UINT codePage)
{
	return codePage == 65001;
}

PHXAPI BOOL SetConsoleOutputCP(UINT codePage)
{
	return codePage == 65001;
}

// A second handle to what a handle names, in this process: the kernel's for its own objects, and the host's records follow for the files and mappings it knows
BOOL DuplicateHandle(HANDLE sourceProcess, HANDLE source, HANDLE targetProcess, HANDLE* target, DWORD access, BOOL inherit, DWORD options)
{
	(void)access;
	(void)inherit;
	BOOL fromHere = sourceProcess == PhxCurrentProcessHandle || PhxSyscall1(PhxSysGetProcessId, sourceProcess) == (LONG64)GetCurrentProcessId();
	BOOL toHere = target == NULL || targetProcess == PhxCurrentProcessHandle || PhxSyscall1(PhxSysGetProcessId, targetProcess) == (LONG64)GetCurrentProcessId();
	// Another process's handles are out of reach. Closing one there, which is how a shell takes back what a child inherited, has nothing to close: a child here is given its three streams and no more
	if (!fromHere && target == NULL && (options & 1) != 0)
		return TRUE;
	if (!fromHere || !toHere)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	if (target == NULL)
		return (options & 1) == 0 || CloseHandle(source);
	LONG64 handle;
	if (source == PhxLogHandle)
		handle = (LONG64)(ULONG_PTR)PhxLogHandle;
	else if (source == PhxCurrentThreadHandle)
		handle = PhxSyscall0(PhxSysOpenCurrentThread);
	else if (source == PhxCurrentProcessHandle)
		handle = PhxSyscall1(PhxSysOpenProcess, GetCurrentProcessId());
	else
		handle = PhxSyscall1(PhxSysDuplicateHandle, source);
	if (handle <= 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (source != PhxLogHandle && source != PhxCurrentThreadHandle && source != PhxCurrentProcessHandle)
	{
		PhxAdoptDuplicate(source, (HANDLE)handle);
		PhxDuplicateSection(source, (HANDLE)handle);
		if (PhxIsAsync(source))
			PhxMarkAsync((HANDLE)handle);
		if ((options & 1) != 0)
			CloseHandle(source);
	}
	*target = (HANDLE)handle;
	return TRUE;
}

PHXAPI BOOL GetHandleInformation(HANDLE handle, DWORD* flags)
{
	(void)handle;
	*flags = 0;
	return TRUE;
}

PHXAPI BOOL SetHandleInformation(HANDLE handle, DWORD mask, DWORD flags)
{
	(void)handle;
	(void)mask;
	(void)flags;
	return TRUE;
}

static BOOL PhxCopyName(const wchar_t* name, wchar_t* buffer, DWORD* size)
{
	DWORD length = (DWORD)wcslen(name);
	if (buffer == NULL || *size <= length)
	{
		*size = length + 1;
		SetLastError(ERROR_MORE_DATA);
		return FALSE;
	}
	memcpy(buffer, name, (length + 1) * sizeof(wchar_t));
	*size = length;
	return TRUE;
}

PHXAPI BOOL GetComputerNameExW(int format, wchar_t* buffer, DWORD* size)
{
	(void)format;
	return PhxCopyName(L"ALLOY", buffer, size);
}

PHXAPI BOOL GetComputerNameW(wchar_t* buffer, DWORD* size)
{
	return PhxCopyName(L"ALLOY", buffer, size);
}

PHXAPI BOOL GetUserNameW(wchar_t* buffer, DWORD* size)
{
	DWORD length = *size;
	BOOL copied = PhxCopyName(L"alloy", buffer, &length);
	*size = copied ? length + 1 : length;
	if (!copied)
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
	return copied;
}

// The profile directory is where USERPROFILE points; the size counts the terminator, as userenv has it
PHXAPI BOOL GetUserProfileDirectoryW(HANDLE token, wchar_t* buffer, DWORD* size)
{
	(void)token;
	DWORD length = *size;
	BOOL copied = PhxCopyName(L"C:\\home", buffer, &length);
	*size = copied ? length + 1 : length;
	if (!copied)
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
	return copied;
}

// One volume, C:, which is the Alloy partition
PHXAPI DWORD GetLogicalDrives(void)
{
	return 1 << 2;
}

PHXAPI DWORD GetLogicalDriveStringsW(DWORD size, wchar_t* buffer)
{
	if (size < 5)
		return 5;
	memcpy(buffer, L"C:\\\0", 5 * sizeof(wchar_t));
	return 4;
}

PHXAPI UINT GetDriveTypeW(const wchar_t* root)
{
	return root == NULL || ((root[0] == 'C' || root[0] == 'c' || root[0] == '\\' || root[0] == '/') ) ? DRIVE_FIXED : DRIVE_NO_ROOT_DIR;
}

PHXAPI DWORD QueryDosDeviceW(const wchar_t* device, wchar_t* target, DWORD size)
{
	static const wchar_t volume[] = L"\\Device\\HarddiskVolume1\0";
	DWORD length = sizeof(volume) / sizeof(wchar_t);
	if (device == NULL || (device[0] != 'C' && device[0] != 'c') || device[1] != ':' || device[2] != 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return 0;
	}
	if (size < length)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(target, volume, length * sizeof(wchar_t));
	return length;
}

PHXAPI BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, wchar_t* fileSystem, DWORD fileSystemSize)
{
	(void)root;
	if (name != NULL && nameSize > 5)
		memcpy(name, L"Alloy", 6 * sizeof(wchar_t));
	if (serial != NULL)
		*serial = PhxVolumeSerial;
	if (maximumComponent != NULL)
		*maximumComponent = 255;
	if (flags != NULL)
		*flags = 0x6;
	if (fileSystem != NULL && fileSystemSize > 5)
		memcpy(fileSystem, L"FAT32", 6 * sizeof(wchar_t));
	return TRUE;
}

PHXAPI BOOL GetVolumePathNameW(const wchar_t* fileName, wchar_t* volume, DWORD size)
{
	(void)fileName;
	if (size < 4)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(volume, L"C:\\", 4 * sizeof(wchar_t));
	return TRUE;
}

// Fibers are not here, so no thread is one; the stack a handler is promised after an overflow is noted and that is all
PHXAPI BOOL IsThreadAFiber(void)
{
	return FALSE;
}

PHXAPI BOOL SetThreadStackGuarantee(ULONG* size)
{
	static ULONG s_guarantee;
	ULONG previous = s_guarantee;
	if (*size != 0)
		s_guarantee = *size;
	*size = previous;
	return TRUE;
}

// Random bytes for whoever asks, under each of the names Windows has given the request
PHXAPI BOOL ProcessPrng(BYTE* buffer, SIZE_T count)
{
	return BCryptGenRandom(NULL, buffer, (ULONG)count, 2) == 0;
}

PHXAPI BOOLEAN SystemFunction036(PVOID buffer, ULONG count)
{
	return BCryptGenRandom(NULL, (BYTE*)buffer, count, 2) == 0;
}
