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
