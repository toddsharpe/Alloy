// The native calls (ntdll) that runtimes reach for beneath kernel32: files opened by object attributes, pipes made the way Rust's standard library makes them, questions about a handle's file and its volume, and status codes as Win32 errors
#include "host.h"
#include "crt.h"

#define STATUS_UNSUCCESSFUL 0xC0000001
#define STATUS_INVALID_INFO_CLASS 0xC0000003
#define STATUS_INFO_LENGTH_MISMATCH 0xC0000004
#define STATUS_INVALID_PARAMETER 0xC000000D
#define STATUS_OBJECT_NAME_INVALID 0xC0000033
#define STATUS_FILE_IS_A_DIRECTORY 0xC00000BA
#define STATUS_NOT_A_DIRECTORY 0xC0000103
#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define FILE_READ_DATA 0x1
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define FILE_FLAG_BACKUP_SEMANTICS 0x02000000
#define FILE_FLAG_DELETE_ON_CLOSE 0x04000000
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define FILE_TYPE_DISK 1
#define FILE_TYPE_CHAR 2
#define PhxOptionDirectory 0x1
#define PhxOptionSynchronous 0x30
#define PhxOptionNotDirectory 0x40
#define PhxOptionDeleteOnClose 0x1000
#define PhxMaxPipePairs 32

HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
BOOL CreateDirectoryW(const wchar_t* name, PVOID security);
BOOL RemoveDirectoryW(const wchar_t* name);
BOOL DeleteFileW(const wchar_t* name);
DWORD GetFileAttributesW(const wchar_t* name);
BOOL GetFileInformationByHandleEx(HANDLE file, int information, PVOID buffer, DWORD size);
BOOL SetFileInformationByHandle(HANDLE file, int information, PVOID buffer, DWORD size);
BOOL SetFilePointerEx(HANDLE file, LONGLONG distance, LONGLONG* position, DWORD method);

// Status codes and the Win32 errors they stand for, in both directions; the first entry for an error is the status it becomes
static const struct { DWORD Status; DWORD Error; } s_statuses[] =
{
	{ 0, 0 }, { STATUS_PENDING, 997 }, { 0xC0000011, 38 }, { 0xC000014B, 109 }, { 0xC00000B1, 232 }, { 0xC0000120, 995 }, { 0xC0000008, 6 }, { 0xC0000022, 5 }, { 0xC0000034, 2 }, { 0xC000003A, 3 },
	{ 0xC0000043, 32 }, { 0xC0000035, 183 }, { 0xC0000035, 80 }, { 0xC0000101, 145 }, { STATUS_INVALID_PARAMETER, 87 }, { 0xC00000BB, 50 }, { 0xC0000017, 8 }, { 0xC0000017, 14 }, { 0xC0000005, 998 },
	{ 0xC000007F, 112 }, { STATUS_NOT_A_DIRECTORY, 267 }, { STATUS_FILE_IS_A_DIRECTORY, 5 }, { STATUS_OBJECT_NAME_INVALID, 123 }, { 0xC0000033, 161 }, { STATUS_INVALID_INFO_CLASS, 87 }, { STATUS_INFO_LENGTH_MISMATCH, 24 },
	{ 0xC0000023, 122 }, { 0x80000005, 234 }, { 0xC0000002, 120 }, { 0xC0000010, 1 }, { 0xC0000225, 1168 }, { 0xC0000056, 5 }, { 0xC0000121, 5 }, { 0xC00000BA, 5 }, { 0x80000006, 18 }, { 0xC000000F, 2 },
	{ 0xC0000102, 87 }, { 0xC00000B5, 121 }, { 0x00000102, 258 }, { 0xC0000054, 33 }, { 0xC000009A, 1450 }, { 0xC0000061, 1314 }, { 0xC000000E, 2 }, { 0xC0000039, 161 }, { 0xC00000CC, 67 },
};

PHXAPI DWORD RtlNtStatusToDosError(NTSTATUS status)
{
	for (size_t i = 0; i < sizeof(s_statuses) / sizeof(s_statuses[0]); i++)
	{
		if (s_statuses[i].Status == (DWORD)status)
			return s_statuses[i].Error;
	}
	return status >= 0 ? 0 : 317;
}

// The process block, which Go's runtime writes a flag into as it does on Windows; the byte it sets is one Alloy does not use
PHXAPI PVOID RtlGetCurrentPeb(void)
{
	return g_phx.Peb;
}

// The native waits: a time is 100 ns units, negative from now, and a missing one is forever
static DWORD PhxNativeTimeout(const LONGLONG* time)
{
	if (time == NULL)
		return INFINITE;
	LONGLONG units = *time < 0 ? -*time : 0;
	return (DWORD)((units + 9999) / 10000);
}

PHXAPI NTSTATUS NtWaitForSingleObject(HANDLE handle, BOOLEAN alertable, const LONGLONG* time)
{
	DWORD result = WaitForSingleObjectEx(handle, PhxNativeTimeout(time), alertable);
	return result == WAIT_FAILED ? PhxStatusFromError(GetLastError()) : (NTSTATUS)result;
}

PHXAPI NTSTATUS NtDelayExecution(BOOLEAN alertable, const LONGLONG* time)
{
	return SleepEx(PhxNativeTimeout(time), alertable) != 0 ? (NTSTATUS)0xC0 : STATUS_SUCCESS;
}

PHXAPI DWORD RtlNtStatusToDosErrorNoTeb(NTSTATUS status)
{
	return RtlNtStatusToDosError(status);
}

NTSTATUS PhxStatusFromError(DWORD error)
{
	for (size_t i = 0; i < sizeof(s_statuses) / sizeof(s_statuses[0]); i++)
	{
		if (s_statuses[i].Error == error)
			return (NTSTATUS)s_statuses[i].Status;
	}
	return (NTSTATUS)STATUS_UNSUCCESSFUL;
}

PHXAPI void RtlInitUnicodeString(UNICODE_STRING* string, const wchar_t* source)
{
	size_t length = source != NULL ? wcslen(source) : 0;
	string->Length = (USHORT)(length * sizeof(wchar_t));
	string->MaximumLength = (USHORT)(source != NULL ? (length + 1) * sizeof(wchar_t) : 0);
	string->Buffer = (wchar_t*)source;
}

PHXAPI void RtlFreeUnicodeString(UNICODE_STRING* string)
{
	free(string->Buffer);
	memset(string, 0, sizeof(UNICODE_STRING));
}

PHXAPI NTSTATUS NtClose(HANDLE handle)
{
	return CloseHandle(handle) ? STATUS_SUCCESS : (NTSTATUS)0xC0000008;
}

// The two ends of a pipe made by NtCreateNamedPipeFile: the server's is handed out at once, the client's when it is opened by name relative to the server's
static CRITICAL_SECTION s_nativeLock;
static struct { HANDLE Server; HANDLE Client; } s_pipePairs[PhxMaxPipePairs];
static HANDLE s_pipeRoots[4];

void PhxInitializeNative(void)
{
	InitializeCriticalSection(&s_nativeLock);
}

static BOOL PhxIsPipeRoot(HANDLE handle)
{
	BOOL found = FALSE;
	EnterCriticalSection(&s_nativeLock);
	for (int i = 0; i < 4 && !found; i++)
		found = handle != NULL && s_pipeRoots[i] == handle;
	LeaveCriticalSection(&s_nativeLock);
	return found;
}

static HANDLE PhxTakePipeClient(HANDLE server)
{
	HANDLE client = NULL;
	EnterCriticalSection(&s_nativeLock);
	for (int i = 0; i < PhxMaxPipePairs && client == NULL; i++)
	{
		if (server != NULL && s_pipePairs[i].Server == server)
		{
			client = s_pipePairs[i].Client;
			s_pipePairs[i].Server = NULL;
			s_pipePairs[i].Client = NULL;
		}
	}
	LeaveCriticalSection(&s_nativeLock);
	return client;
}

// An object's name as a Win32 path: \??\C:\dir becomes C:\dir, a name under a directory handle is joined to that directory's path
static BOOL PhxNativePath(const OBJECT_ATTRIBUTES* attributes, wchar_t* path)
{
	const UNICODE_STRING* name = attributes->ObjectName;
	size_t length = name != NULL ? name->Length / sizeof(wchar_t) : 0;
	const wchar_t* text = name != NULL ? name->Buffer : NULL;
	size_t at = 0;
	if (attributes->RootDirectory != NULL)
	{
		BOOL directory;
		if (!PhxOpenFilePath(attributes->RootDirectory, path, &directory))
			return FALSE;
		at = wcslen(path);
		if (length != 0 && at < MAX_PATH - 1 && path[at - 1] != '\\')
			path[at++] = '\\';
	}
	else if (length >= 4 && text[0] == '\\' && text[1] == '?' && text[2] == '?' && text[3] == '\\')
	{
		text += 4;
		length -= 4;
	}
	if (at + length >= MAX_PATH)
		return FALSE;
	for (size_t i = 0; i < length; i++)
		path[at++] = text[i];
	path[at] = 0;
	return at != 0;
}

PHXAPI NTSTATUS NtCreateFile(HANDLE* handle, DWORD access, OBJECT_ATTRIBUTES* attributes, IO_STATUS_BLOCK* status, LONGLONG* allocationSize, ULONG fileAttributes, ULONG share, ULONG disposition, ULONG options, PVOID ea, ULONG eaLength)
{
	(void)allocationSize;
	(void)fileAttributes;
	(void)ea;
	(void)eaLength;
	static const DWORD dispositions[] = { CREATE_ALWAYS, OPEN_EXISTING, CREATE_NEW, OPEN_ALWAYS, TRUNCATE_EXISTING, CREATE_ALWAYS };
	const UNICODE_STRING* name = attributes->ObjectName;
	size_t length = name != NULL ? name->Length / sizeof(wchar_t) : 0;
	NTSTATUS result = STATUS_SUCCESS;
	HANDLE opened = NULL;
	ULONG_PTR information = 1;
	wchar_t path[MAX_PATH];
	// The pipe file system itself is opened only to make pipes under it, and a pipe's own handle with no name names its other end
	if (attributes->RootDirectory == NULL && length >= 18 && _wcsnicmp(name->Buffer, L"\\Device\\NamedPipe\\", 18) == 0 && length == 18)
	{
		opened = PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL);
		EnterCriticalSection(&s_nativeLock);
		for (int i = 0; i < 4; i++)
		{
			if (s_pipeRoots[i] == NULL)
			{
				s_pipeRoots[i] = opened;
				break;
			}
		}
		LeaveCriticalSection(&s_nativeLock);
	}
	else if (length == 0 && (opened = PhxTakePipeClient(attributes->RootDirectory)) != NULL)
	{
		if ((options & PhxOptionSynchronous) == 0)
			PhxMarkAsync(opened);
	}
	else if (disposition > 5 || !PhxNativePath(attributes, path))
	{
		result = (NTSTATUS)STATUS_OBJECT_NAME_INVALID;
	}
	else
	{
		DWORD existing = GetFileAttributesW(path);
		BOOL isDirectory = existing != INVALID_FILE_ATTRIBUTES && (existing & FILE_ATTRIBUTE_DIRECTORY) != 0;
		if (existing != INVALID_FILE_ATTRIBUTES && isDirectory && (options & PhxOptionNotDirectory) != 0)
			result = (NTSTATUS)STATUS_FILE_IS_A_DIRECTORY;
		else if (existing != INVALID_FILE_ATTRIBUTES && !isDirectory && (options & PhxOptionDirectory) != 0)
			result = (NTSTATUS)STATUS_NOT_A_DIRECTORY;
		else if (existing == INVALID_FILE_ATTRIBUTES && (options & PhxOptionDirectory) != 0 && (disposition == 2 || disposition == 3) && !CreateDirectoryW(path, NULL))
			result = PhxStatusFromError(GetLastError());
		if (result == STATUS_SUCCESS)
		{
			DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | ((options & PhxOptionDeleteOnClose) != 0 ? FILE_FLAG_DELETE_ON_CLOSE : 0);
			DWORD how = (options & PhxOptionDirectory) != 0 ? OPEN_EXISTING : dispositions[disposition];
			opened = CreateFileW(path, access, share, NULL, how, flags, NULL);
			if (opened == INVALID_HANDLE_VALUE)
				result = PhxStatusFromError(GetLastError());
			else
				information = existing == INVALID_FILE_ATTRIBUTES ? 2 : disposition == 0 || disposition >= 4 ? 3 : 1;
		}
	}
	*handle = result == STATUS_SUCCESS ? opened : NULL;
	status->Status = result;
	status->Information = result == STATUS_SUCCESS ? information : 0;
	return result;
}

PHXAPI NTSTATUS NtOpenFile(HANDLE* handle, DWORD access, OBJECT_ATTRIBUTES* attributes, IO_STATUS_BLOCK* status, ULONG share, ULONG options)
{
	return NtCreateFile(handle, access, attributes, status, NULL, 0, share, 1, options, NULL, 0);
}

// A file or an empty directory removed by its native name
PHXAPI NTSTATUS NtDeleteFile(OBJECT_ATTRIBUTES* attributes)
{
	wchar_t path[MAX_PATH];
	if (attributes == NULL || !PhxNativePath(attributes, path))
		return (NTSTATUS)STATUS_OBJECT_NAME_INVALID;
	DWORD existing = GetFileAttributesW(path);
	BOOL isDirectory = existing != INVALID_FILE_ATTRIBUTES && (existing & FILE_ATTRIBUTE_DIRECTORY) != 0;
	return (isDirectory ? RemoveDirectoryW(path) : DeleteFileW(path)) ? STATUS_SUCCESS : PhxStatusFromError(GetLastError());
}

// A pipe with no name under the pipe file system, as Rust's standard library makes the pipes to a child: the server's end reads if it asked to, and without a synchronous option its reads may be left pending
PHXAPI NTSTATUS NtCreateNamedPipeFile(HANDLE* handle, DWORD access, OBJECT_ATTRIBUTES* attributes, IO_STATUS_BLOCK* status, ULONG share, ULONG disposition, ULONG options, ULONG type, ULONG readMode, ULONG completionMode, ULONG maxInstances, ULONG inQuota, ULONG outQuota, LONGLONG* timeout)
{
	(void)share;
	(void)disposition;
	(void)type;
	(void)readMode;
	(void)completionMode;
	(void)maxInstances;
	(void)inQuota;
	(void)outQuota;
	(void)timeout;
	HANDLE read, write;
	NTSTATUS result = STATUS_SUCCESS;
	if (!PhxIsPipeRoot(attributes->RootDirectory) || (attributes->ObjectName != NULL && attributes->ObjectName->Length != 0))
	{
		result = (NTSTATUS)0xC00000BB;
	}
	else if (!CreatePipe(&read, &write, NULL, 0))
	{
		result = (NTSTATUS)0xC000009A;
	}
	else
	{
		BOOL reads = (access & (GENERIC_READ | FILE_READ_DATA)) != 0;
		HANDLE server = reads ? read : write;
		BOOL kept = FALSE;
		EnterCriticalSection(&s_nativeLock);
		for (int i = 0; i < PhxMaxPipePairs && !kept; i++)
		{
			if (s_pipePairs[i].Server == NULL)
			{
				s_pipePairs[i].Server = server;
				s_pipePairs[i].Client = reads ? write : read;
				kept = TRUE;
			}
		}
		LeaveCriticalSection(&s_nativeLock);
		if ((options & PhxOptionSynchronous) == 0)
			PhxMarkAsync(server);
		*handle = server;
	}
	status->Status = result;
	status->Information = result == STATUS_SUCCESS ? 2 : 0;
	return result;
}

// What kind of device a handle's file is on, and the little a volume says about itself; the kernel log is a character device that is no console, as NUL is, which is how a runtime tells it from a terminal
PHXAPI NTSTATUS NtQueryVolumeInformationFile(HANDLE file, IO_STATUS_BLOCK* status, PVOID buffer, ULONG length, int information)
{
	NTSTATUS result = STATUS_SUCCESS;
	ULONG_PTR written = 0;
	DWORD type = GetFileType(file);
	if (information == 4 && length >= 8)
	{
		((DWORD*)buffer)[0] = type == FILE_TYPE_DISK ? 0x07 : type == FILE_TYPE_CHAR ? 0x15 : 0x11;
		((DWORD*)buffer)[1] = type == FILE_TYPE_DISK ? 0x20 : 0;
		written = 8;
	}
	else if (information == 5 && length >= 12 + 5 * sizeof(wchar_t))
	{
		((DWORD*)buffer)[0] = 0x6;
		((DWORD*)buffer)[1] = 255;
		((DWORD*)buffer)[2] = 5 * sizeof(wchar_t);
		memcpy((BYTE*)buffer + 12, L"FAT32", 5 * sizeof(wchar_t));
		written = 12 + 5 * sizeof(wchar_t);
	}
	else
	{
		result = information == 4 || information == 5 ? (NTSTATUS)STATUS_INFO_LENGTH_MISMATCH : (NTSTATUS)STATUS_INVALID_INFO_CLASS;
	}
	status->Status = result;
	status->Information = written;
	return result;
}

// The native information classes that have a Win32 one, by its number, or -1
static int PhxWin32Class(int information)
{
	switch (information)
	{
		case 4: return 0;
		case 5: return 1;
		case 9: return 2;
		case 10: return 3;
		case 13: return 4;
		case 35: return 9;
		case 59: return 18;
		case 64: return 21;
		default: return -1;
	}
}

PHXAPI NTSTATUS NtQueryInformationFile(HANDLE file, IO_STATUS_BLOCK* status, PVOID buffer, ULONG length, int information)
{
	NTSTATUS result = STATUS_SUCCESS;
	int win32 = PhxWin32Class(information);
	if (information == 14 && length >= 8)
	{
		if (!SetFilePointerEx(file, 0, (LONGLONG*)buffer, 1))
			result = PhxStatusFromError(GetLastError());
	}
	else if (information == 16 && length >= 4)
	{
		// The mode says whether the handle waits for its I/O (FILE_SYNCHRONOUS_IO_NONALERT), which is how Go tells an overlapped handle it was given
		*(ULONG*)buffer = PhxIsAsync(file) ? 0 : 0x20;
		length = 4;
	}
	else if (win32 < 0 || win32 == 3 || win32 == 4 || win32 == 21)
	{
		result = (NTSTATUS)STATUS_INVALID_INFO_CLASS;
	}
	else if (!GetFileInformationByHandleEx(file, win32, buffer, length))
	{
		result = PhxStatusFromError(GetLastError());
	}
	status->Status = result;
	status->Information = result == STATUS_SUCCESS ? length : 0;
	return result;
}

PHXAPI NTSTATUS NtSetInformationFile(HANDLE file, IO_STATUS_BLOCK* status, PVOID buffer, ULONG length, int information)
{
	NTSTATUS result = STATUS_SUCCESS;
	int win32 = PhxWin32Class(information);
	if (information == 14 && length >= 8)
	{
		if (!SetFilePointerEx(file, *(LONGLONG*)buffer, NULL, 0))
			result = PhxStatusFromError(GetLastError());
	}
	else if (win32 != 0 && win32 != 3 && win32 != 4 && win32 != 21)
	{
		result = (NTSTATUS)STATUS_INVALID_INFO_CLASS;
	}
	else if (!SetFileInformationByHandle(file, win32, buffer, length))
	{
		result = PhxStatusFromError(GetLastError());
	}
	status->Status = result;
	status->Information = 0;
	return result;
}
