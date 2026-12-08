// The small kernel32 functions programs and their runtimes expect to find: version and system questions, pointers and lists, and the calls that have nothing to do on Alloy
#include "host.h"
#include "crt.h"

typedef struct
{
	DWORD dwOSVersionInfoSize;
	DWORD dwMajorVersion;
	DWORD dwMinorVersion;
	DWORD dwBuildNumber;
	DWORD dwPlatformId;
	wchar_t szCSDVersion[128];
} OSVERSIONINFOW;

// Windows 10 as far as version checks go, which is the API level the host aims at
#define PhxWindowsMajor 10
#define PhxWindowsMinor 0
#define PhxWindowsBuild 19045

PHXAPI PVOID DecodePointer(PVOID pointer)
{
	return pointer;
}

PHXAPI void InitializeSListHead(SLIST_HEADER* head)
{
	head->Next = NULL;
	head->Depth = 0;
}

PHXAPI WORD QueryDepthSList(SLIST_HEADER* head)
{
	return (WORD)head->Depth;
}

PHXAPI WORD GetMaximumProcessorGroupCount(void)
{
	return 1;
}

PHXAPI WORD GetActiveProcessorGroupCount(void)
{
	return 1;
}

PHXAPI DWORD GetActiveProcessorCount(WORD group)
{
	(void)group;
	return g_phx.Processors;
}

PHXAPI DWORD GetMaximumProcessorCount(WORD group)
{
	(void)group;
	return g_phx.Processors;
}

PHXAPI DWORD WaitForMultipleObjects(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds)
{
	return WaitForMultipleObjectsEx(count, handles, waitAll, milliseconds, FALSE);
}

PHXAPI DWORD GetVersion(void)
{
	return PhxWindowsMajor | (PhxWindowsMinor << 8) | (PhxWindowsBuild << 16);
}

PHXAPI BOOL GetVersionExW(OSVERSIONINFOW* info)
{
	DWORD size = info->dwOSVersionInfoSize;
	memset((BYTE*)info + sizeof(DWORD), 0, (size < sizeof(OSVERSIONINFOEXW) ? size : sizeof(OSVERSIONINFOEXW)) - sizeof(DWORD));
	info->dwMajorVersion = PhxWindowsMajor;
	info->dwMinorVersion = PhxWindowsMinor;
	info->dwBuildNumber = PhxWindowsBuild;
	info->dwPlatformId = 2;
	if (size >= sizeof(OSVERSIONINFOEXW))
		((OSVERSIONINFOEXW*)info)->wProductType = 1;
	return TRUE;
}

PHXAPI NTSTATUS RtlGetVersion(OSVERSIONINFOW* info)
{
	GetVersionExW(info);
	return 0;
}

PHXAPI void RtlGetNtVersionNumbers(DWORD* major, DWORD* minor, DWORD* build)
{
	if (major != NULL)
		*major = PhxWindowsMajor;
	if (minor != NULL)
		*minor = PhxWindowsMinor;
	if (build != NULL)
		*build = 0xF0000000 | PhxWindowsBuild;
}

PHXAPI DWORD GetTickCount(void)
{
	return (DWORD)GetTickCount64();
}

PHXAPI void GetSystemTimePreciseAsFileTime(FILETIME* time)
{
	GetSystemTimeAsFileTime(time);
}

PHXAPI BOOL QueryUnbiasedInterruptTime(ULONGLONG* time)
{
	*time = GetTickCount64() * 10000;
	return TRUE;
}

PHXAPI void GetNativeSystemInfo(SYSTEM_INFO* info)
{
	GetSystemInfo(info);
}

PHXAPI BOOL IsWow64Process(HANDLE process, BOOL* wow64)
{
	(void)process;
	*wow64 = FALSE;
	return TRUE;
}

PHXAPI DWORD SetErrorMode(DWORD mode)
{
	(void)mode;
	return 0;
}

PHXAPI DWORD GetErrorMode(void)
{
	return 0;
}

// Ctrl+C never arrives, so a handler is accepted and never called
PHXAPI BOOL SetConsoleCtrlHandler(PVOID handler, BOOL add)
{
	(void)handler;
	(void)add;
	return TRUE;
}

PHXAPI void OutputDebugStringA(const char* text)
{
	if (text != NULL)
		PhxLogWrite(text, strlen(text));
}

PHXAPI void OutputDebugStringW(const wchar_t* text)
{
	char* bytes = PhxAnsiFromWide(text);
	OutputDebugStringA(bytes);
	free(bytes);
}

static DWORD PhxCopyPath(const wchar_t* path, wchar_t* buffer, DWORD size)
{
	DWORD length = (DWORD)wcslen(path);
	if (length >= size)
		return length + 1;
	memcpy(buffer, path, ((size_t)length + 1) * sizeof(wchar_t));
	return length;
}

PHXAPI DWORD GetSystemDirectoryW(wchar_t* buffer, DWORD size)
{
	return PhxCopyPath(L"C:\\Windows\\System32", buffer, size);
}

PHXAPI DWORD GetWindowsDirectoryW(wchar_t* buffer, DWORD size)
{
	return PhxCopyPath(L"C:\\Windows", buffer, size);
}

PHXAPI BOOL HeapSetInformation(HANDLE heap, int information, PVOID buffer, SIZE_T length)
{
	(void)heap;
	(void)information;
	(void)buffer;
	(void)length;
	return TRUE;
}

PHXAPI BOOL HeapValidate(HANDLE heap, DWORD flags, const void* block)
{
	(void)heap;
	(void)flags;
	(void)block;
	return TRUE;
}

PHXAPI DWORD GetThreadId(HANDLE thread)
{
	if (thread == PhxCurrentThreadHandle)
		return GetCurrentThreadId();
	LONG64 id = PhxSyscall1(PhxSysGetThreadId, thread);
	return id < 0 ? 0 : (DWORD)id;
}

// A string from a module's resources (user32): the host reads no resources yet, so there is never one
PHXAPI int LoadStringW(HMODULE module, UINT id, wchar_t* buffer, int size)
{
	(void)module;
	(void)id;
	if (buffer != NULL && size > 0)
		buffer[0] = 0;
	return 0;
}

#define PhxSystemLeapSecondInformation 206
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)

// What ntdll is asked about the system by name: only whether leap seconds are on, which they are not
PHXAPI NTSTATUS NtQuerySystemInformation(int information, PVOID buffer, ULONG length, ULONG* returned)
{
	if (information != PhxSystemLeapSecondInformation)
		return STATUS_INVALID_INFO_CLASS;
	if (returned != NULL)
		*returned = 8;
	if (length < 8)
		return STATUS_INFO_LENGTH_MISMATCH;
	memset(buffer, 0, 8);
	return 0;
}

PHXAPI BOOL IsWow64Process2(HANDLE process, USHORT* processMachine, USHORT* nativeMachine)
{
	(void)process;
	*processMachine = 0;
	if (nativeMachine != NULL)
		*nativeMachine = PhxMachineAmd64;
	return TRUE;
}

// Scheduling is the kernel's own, so the boost a wake gives a thread on Windows is neither on nor off
PHXAPI BOOL SetProcessPriorityBoost(HANDLE process, BOOL disable)
{
	(void)process;
	(void)disable;
	return TRUE;
}

// Nothing reports errors to Microsoft from here, so the flags that steer that are kept and that is all
static DWORD s_werFlags;

PHXAPI LONG WerGetFlags(HANDLE process, DWORD* flags)
{
	(void)process;
	*flags = s_werFlags;
	return 0;
}

PHXAPI LONG WerSetFlags(DWORD flags)
{
	s_werFlags = flags;
	return 0;
}

// The multimedia timer's resolution is asked for by programs that want short sleeps; the kernel's tick is what it is, so only the count is kept, for the end that must have a beginning
#define TIMERR_NOCANDO 97
static volatile LONG s_timerPeriods;

PHXAPI UINT timeBeginPeriod(UINT period)
{
	if (period == 0)
		return TIMERR_NOCANDO;
	_InterlockedIncrement(&s_timerPeriods);
	return 0;
}

PHXAPI UINT timeEndPeriod(UINT period)
{
	for (LONG count = s_timerPeriods; period != 0 && count > 0; count = s_timerPeriods)
	{
		if (_InterlockedCompareExchange(&s_timerPeriods, count - 1, count) == count)
			return 0;
	}
	return TIMERR_NOCANDO;
}

PHXAPI DWORD timeGetTime(void)
{
	return (DWORD)GetTickCount64();
}

// A thread's name is kept nowhere yet
PHXAPI LONG SetThreadDescription(HANDLE thread, const wchar_t* description)
{
	(void)thread;
	(void)description;
	return 0;
}

// A process has one priority class, remembered and nothing more: Alloy's scheduler has no classes to move it between
static DWORD s_priorityClass = 0x20;

PHXAPI BOOL SetPriorityClass(HANDLE process, DWORD priority)
{
	(void)process;
	if (priority != 0x20 && priority != 0x40 && priority != 0x80 && priority != 0x100 && priority != 0x4000 && priority != 0x8000 && priority != 0x00100000 && priority != 0x00200000)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (priority < 0x00100000)
		s_priorityClass = priority;
	return TRUE;
}

PHXAPI DWORD GetPriorityClass(HANDLE process)
{
	(void)process;
	return s_priorityClass;
}

// Any set of the machine's processors is accepted, and the threads go on running where the scheduler puts them
PHXAPI BOOL SetProcessAffinityMask(HANDLE process, ULONG_PTR mask)
{
	ULONG_PTR allowed, all;
	GetProcessAffinityMask(process, &allowed, &all);
	if (mask == 0 || (mask & ~all) != 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return TRUE;
}

// The kernel does not yet say how full the volume is
PHXAPI BOOL GetDiskFreeSpaceW(const wchar_t* root, DWORD* sectorsPerCluster, DWORD* bytesPerSector, DWORD* freeClusters, DWORD* totalClusters)
{
	(void)root;
	(void)sectorsPerCluster;
	(void)bytesPerSector;
	(void)freeClusters;
	(void)totalClusters;
	SetLastError(ERROR_NOT_SUPPORTED);
	return FALSE;
}

PHXAPI BOOL GetDiskFreeSpaceA(const char* root, DWORD* sectorsPerCluster, DWORD* bytesPerSector, DWORD* freeClusters, DWORD* totalClusters)
{
	(void)root;
	return GetDiskFreeSpaceW(NULL, sectorsPerCluster, bytesPerSector, freeClusters, totalClusters);
}

PHXAPI DWORD GetTempPathA(DWORD size, char* buffer);

PHXAPI DWORD GetTempPath2A(DWORD size, char* buffer)
{
	return GetTempPathA(size, buffer);
}

// File names in bytes are in the one code page whichever way a program asks for them to be read
PHXAPI void SetFileApisToOEM(void)
{
}

PHXAPI void SetFileApisToANSI(void)
{
}

// No file's version resource is read yet, so every file is one without
PHXAPI DWORD GetFileVersionInfoSizeExW(DWORD flags, const wchar_t* file, DWORD* handle)
{
	(void)flags;
	(void)file;
	if (handle != NULL)
		*handle = 0;
	SetLastError(1813);
	return 0;
}

PHXAPI DWORD GetFileVersionInfoSizeW(const wchar_t* file, DWORD* handle)
{
	return GetFileVersionInfoSizeExW(0, file, handle);
}

PHXAPI DWORD GetFileVersionInfoSizeA(const char* file, DWORD* handle)
{
	(void)file;
	return GetFileVersionInfoSizeExW(0, NULL, handle);
}

PHXAPI BOOL GetFileVersionInfoExW(DWORD flags, const wchar_t* file, DWORD handle, DWORD size, PVOID data)
{
	(void)flags;
	(void)file;
	(void)handle;
	(void)size;
	(void)data;
	SetLastError(1813);
	return FALSE;
}

PHXAPI BOOL GetFileVersionInfoW(const wchar_t* file, DWORD handle, DWORD size, PVOID data)
{
	return GetFileVersionInfoExW(0, file, handle, size, data);
}

PHXAPI BOOL GetFileVersionInfoA(const char* file, DWORD handle, DWORD size, PVOID data)
{
	(void)file;
	return GetFileVersionInfoExW(0, NULL, handle, size, data);
}

PHXAPI BOOL VerQueryValueW(const void* block, const wchar_t* subBlock, PVOID* buffer, UINT* length)
{
	(void)block;
	(void)subBlock;
	if (buffer != NULL)
		*buffer = NULL;
	if (length != NULL)
		*length = 0;
	return FALSE;
}

PHXAPI BOOL VerQueryValueA(const void* block, const char* subBlock, PVOID* buffer, UINT* length)
{
	(void)subBlock;
	return VerQueryValueW(block, NULL, buffer, length);
}

PHXAPI NTSTATUS RtlVerifyVersionInfo(OSVERSIONINFOEXW* info, ULONG typeMask, ULONGLONG conditionMask)
{
	return VerifyVersionInfoW(info, typeMask, conditionMask) ? 0 : (NTSTATUS)0xC000035A;
}

// What a program prints for a debugger goes to the log
PHXAPI ULONG DbgPrint(const char* format, ...)
{
	char line[512];
	va_list arguments;
	va_start(arguments, format);
	int length = __stdio_common_vsprintf(1, line, sizeof(line), format, NULL, arguments);
	va_end(arguments);
	line[sizeof(line) - 1] = 0;
	if (length != 0)
		OutputDebugStringA(line);
	return 0;
}

PHXAPI ULONG DbgPrintEx(ULONG component, ULONG level, const char* format, ...)
{
	char line[512];
	va_list arguments;
	(void)component;
	(void)level;
	va_start(arguments, format);
	int length = __stdio_common_vsprintf(1, line, sizeof(line), format, NULL, arguments);
	va_end(arguments);
	line[sizeof(line) - 1] = 0;
	if (length != 0)
		OutputDebugStringA(line);
	return 0;
}

// The sets every edition of Windows has are here; the extension sets, which an edition may lack, are said to be absent, and a program that asks first goes without them
PHXAPI NTSTATUS ApiSetQueryApiSetPresence(const UNICODE_STRING* name, BOOLEAN* present)
{
	if (name == NULL || present == NULL)
		return (NTSTATUS)0xC000000D;
	*present = name->Length >= 14 && _wcsnicmp(name->Buffer, L"api-ms-", 7) == 0;
	return STATUS_SUCCESS;
}

PHXAPI NTSTATUS ApiSetQueryApiSetPresenceEx(const UNICODE_STRING* name, BOOLEAN* inSchema, BOOLEAN* present)
{
	NTSTATUS status = ApiSetQueryApiSetPresence(name, present);
	if (status == STATUS_SUCCESS && inSchema != NULL)
		*inSchema = *present;
	return status;
}

// a * b / c without losing the product's upper half, rounded to nearest, and -1 when it does not fit
PHXAPI int MulDiv(int number, int numerator, int denominator)
{
	if (denominator == 0)
		return -1;
	LONGLONG product = (LONGLONG)number * numerator;
	LONGLONG half = denominator < 0 ? -(LONGLONG)denominator / 2 : denominator / 2;
	LONGLONG result = ((product < 0) == (denominator < 0) ? product + (denominator < 0 ? -half : half) : product - (denominator < 0 ? -half : half)) / denominator;
	return result > 0x7FFFFFFF || result < -(LONGLONG)0x80000000 ? -1 : (int)result;
}

PHXAPI BOOL Beep(DWORD frequency, DWORD duration)
{
	(void)frequency;
	(void)duration;
	return TRUE;
}

// The global heap of 16-bit Windows is the heap: a handle is the block's address, locking gives it back, and nothing moves
PHXAPI HANDLE GlobalAlloc(UINT flags, SIZE_T size)
{
	return LocalAlloc(flags, size != 0 ? size : 1);
}

PHXAPI HANDLE GlobalFree(HANDLE memory)
{
	return LocalFree(memory);
}

PHXAPI PVOID GlobalLock(HANDLE memory)
{
	return memory;
}

PHXAPI BOOL GlobalUnlock(HANDLE memory)
{
	(void)memory;
	SetLastError(ERROR_SUCCESS);
	return FALSE;
}

PHXAPI HANDLE GlobalHandle(const void* memory)
{
	return (HANDLE)memory;
}

PHXAPI SIZE_T GlobalSize(HANDLE memory)
{
	return memory != NULL ? _msize(memory) : 0;
}

PHXAPI HANDLE GlobalReAlloc(HANDLE memory, SIZE_T size, UINT flags)
{
	SIZE_T old = memory != NULL ? _msize(memory) : 0;
	BYTE* block = (BYTE*)realloc(memory, size != 0 ? size : 1);
	if (block != NULL && (flags & 0x40) != 0 && size > old)
		memset(block + old, 0, size - old);
	return block;
}
