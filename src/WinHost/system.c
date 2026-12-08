// What a command interpreter asks of the system besides files and processes, most of it to hear that there is none: file times compared, attribute lists for a new process, the facts of a process and its token, event tracing, security descriptors, the native forms of a path, and the shell's helpers Windows keeps in optional API sets
#include "host.h"
#include "crt.h"

#define ERROR_INVALID_FUNCTION 1
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_HANDLE_EOF 38
#define ERROR_NOT_SUPPORTED 50
#define ERROR_FILENAME_EXCED_RANGE 206
#define ERROR_NO_MORE_FILES 18
#define STATUS_PRIVILEGE_NOT_HELD ((NTSTATUS)0xC0000061)
#define ERROR_PARTIAL_COPY 299
#define ERROR_NO_NETWORK 1222
#define ERROR_PRIVILEGE_NOT_HELD 1314
#define ERROR_NONE_MAPPED 1332
#define STATUS_INVALID_INFO_CLASS ((NTSTATUS)0xC0000003)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)
#define STATUS_INVALID_HANDLE ((NTSTATUS)0xC0000008)
#define STATUS_INVALID_DEVICE_REQUEST ((NTSTATUS)0xC0000010)
#define STATUS_ACCESS_DENIED ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_NAME_INVALID ((NTSTATUS)0xC0000033)
#define STATUS_NO_TOKEN ((NTSTATUS)0xC000007C)
#define STATUS_NOT_SUPPORTED ((NTSTATUS)0xC00000BB)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define MEM_COMMIT_STATE 0x1000
#define PhxAttributeEntrySize 24
#define PhxAttributeHeaderSize 24

typedef struct { HANDLE hProcess; HANDLE hThread; DWORD dwProcessId; DWORD dwThreadId; } PROCESS_INFORMATION;
typedef struct { UNICODE_STRING RelativeName; HANDLE ContainingDirectory; PVOID CurDirRef; } RTL_RELATIVE_NAME_U;
typedef struct { DWORD Size; DWORD Flags; BOOL* Cancel; PVOID Progress; PVOID Context; } PhxCopyParameters;

PHXAPI BOOL CreateProcessW(const wchar_t* application, wchar_t* commandLine, PVOID processAttributes, PVOID threadAttributes, BOOL inheritHandles, DWORD flags, PVOID environment, const wchar_t* directory, STARTUPINFOW* startup, PROCESS_INFORMATION* information);
PHXAPI BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);
PHXAPI PVOID RtlGetCurrentPeb(void);
PHXAPI DWORD GetFullPathNameW(const wchar_t* name, DWORD size, wchar_t* buffer, wchar_t** filePart);
PHXAPI WORD SetThreadUILanguage(WORD language);
PHXAPI BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists);
PHXAPI BOOL CreateDirectoryW(const wchar_t* name, PVOID security);
PHXAPI BOOL IsTextUnicode(const void* buffer, int size, int* result);
PHXAPI DWORD RtlNtStatusToDosError(NTSTATUS status);

PHXAPI LONG CompareFileTime(const FILETIME* first, const FILETIME* second)
{
	ULONGLONG a = ((ULONGLONG)first->dwHighDateTime << 32) | first->dwLowDateTime;
	ULONGLONG b = ((ULONGLONG)second->dwHighDateTime << 32) | second->dwLowDateTime;
	return a < b ? -1 : a > b ? 1 : 0;
}

// A move is over at once here, so there is no progress to report
PHXAPI BOOL MoveFileWithProgressW(const wchar_t* from, const wchar_t* to, PVOID routine, PVOID data, DWORD flags)
{
	(void)routine;
	(void)data;
	return MoveFileExW(from, to, flags);
}

// No file here is a device with controls of its own
PHXAPI BOOL DeviceIoControl(HANDLE device, DWORD code, PVOID input, DWORD inputSize, PVOID output, DWORD outputSize, DWORD* returned, OVERLAPPED* overlapped)
{
	(void)device;
	(void)code;
	(void)input;
	(void)inputSize;
	(void)output;
	(void)outputSize;
	(void)overlapped;
	if (returned != NULL)
		*returned = 0;
	SetLastError(ERROR_INVALID_FUNCTION);
	return FALSE;
}

PHXAPI BOOL SetThreadLocale(DWORD locale)
{
	(void)locale;
	return TRUE;
}

PHXAPI BOOL SetLocalTime(const SYSTEMTIME* time)
{
	(void)time;
	SetLastError(ERROR_PRIVILEGE_NOT_HELD);
	return FALSE;
}

// A process reads its own memory through this; another's is not to be had
PHXAPI BOOL ReadProcessMemory(HANDLE process, const void* address, PVOID buffer, SIZE_T size, SIZE_T* read)
{
	MEMORY_BASIC_INFORMATION region;
	BOOL readable = process == GetCurrentProcess() && VirtualQuery(address, &region, sizeof(region)) != 0 && region.State == MEM_COMMIT_STATE && (const BYTE*)address + size <= (const BYTE*)region.BaseAddress + region.RegionSize;
	if (readable)
		memcpy(buffer, address, size);
	else
		SetLastError(ERROR_PARTIAL_COPY);
	if (read != NULL)
		*read = readable ? size : 0;
	return readable;
}

// The current directory is searched for a program unless the environment says not to, and then only for a name with no directory in it
PHXAPI BOOL NeedCurrentDirectoryForExePathW(const wchar_t* name)
{
	if (GetEnvironmentVariableW(L"NoDefaultCurrentDirectoryInExePath", NULL, 0) == 0)
		return TRUE;
	return name != NULL && wcschr(name, '\\') != NULL;
}

// There is one user, so a process made for a token is a process
PHXAPI BOOL CreateProcessAsUserW(HANDLE token, const wchar_t* application, wchar_t* commandLine, PVOID processAttributes, PVOID threadAttributes, BOOL inheritHandles, DWORD flags, PVOID environment, const wchar_t* directory, STARTUPINFOW* startup, PROCESS_INFORMATION* information)
{
	(void)token;
	return CreateProcessW(application, commandLine, processAttributes, threadAttributes, inheritHandles, flags, environment, directory, startup, information);
}

// The list of extra attributes for a new process is kept as the program fills it and not acted on: a count, a capacity, and an attribute, a value and a size for each
PHXAPI BOOL InitializeProcThreadAttributeList(PVOID list, DWORD count, DWORD flags, SIZE_T* size)
{
	(void)flags;
	SIZE_T needed = PhxAttributeHeaderSize + (SIZE_T)count * PhxAttributeEntrySize;
	if (size == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	if (list == NULL || *size < needed)
	{
		*size = needed;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memset(list, 0, needed);
	((DWORD*)list)[1] = count;
	*size = needed;
	return TRUE;
}

PHXAPI BOOL UpdateProcThreadAttribute(PVOID list, DWORD flags, ULONG_PTR attribute, PVOID value, SIZE_T size, PVOID previous, SIZE_T* returned)
{
	(void)flags;
	(void)previous;
	(void)returned;
	DWORD* header = (DWORD*)list;
	if (list == NULL || header[0] >= header[1])
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	ULONG_PTR* entry = (ULONG_PTR*)((BYTE*)list + PhxAttributeHeaderSize + (SIZE_T)header[0]++ * PhxAttributeEntrySize);
	entry[0] = attribute;
	entry[1] = (ULONG_PTR)value;
	entry[2] = size;
	return TRUE;
}

PHXAPI void DeleteProcThreadAttributeList(PVOID list)
{
	(void)list;
}

// Threads are reached by the handle their creation gave, not by number
PHXAPI HANDLE OpenThread(DWORD access, BOOL inherit, DWORD id)
{
	(void)access;
	(void)inherit;
	(void)id;
	SetLastError(ERROR_INVALID_PARAMETER);
	return NULL;
}

PHXAPI BOOL GetThreadGroupAffinity(HANDLE thread, GROUP_AFFINITY* affinity)
{
	(void)thread;
	memset(affinity, 0, sizeof(GROUP_AFFINITY));
	affinity->Mask = g_phx.Processors >= 64 ? ~(ULONG_PTR)0 : ((ULONG_PTR)1 << g_phx.Processors) - 1;
	return TRUE;
}

// A program's own path, or that of a program it started; any other process's is not known to this one
PHXAPI BOOL QueryFullProcessImageNameW(HANDLE process, DWORD flags, wchar_t* name, DWORD* size)
{
	(void)flags;
	wchar_t program[MAX_PATH];
	DWORD length = process == GetCurrentProcess() && size != NULL ? GetModuleFileNameW(NULL, name, *size) : 0;
	if (process != GetCurrentProcess() && size != NULL && PhxChildProgram(process, program))
	{
		length = (DWORD)wcslen(program);
		if (length < *size)
			memcpy(name, program, ((size_t)length + 1) * sizeof(wchar_t));
	}
	if (length == 0 || length >= *size)
	{
		SetLastError(length == 0 ? ERROR_ACCESS_DENIED : ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	*size = length;
	return TRUE;
}

// The Windows Runtime is not here to start; a program that only starts it on its way to something else is told it did
PHXAPI LONG RoInitialize(int type)
{
	(void)type;
	return 0;
}

PHXAPI void RoUninitialize(void)
{
}

// Event tracing: a provider registers and writes, and nothing listens
PHXAPI ULONG EventRegister(const void* provider, PVOID callback, PVOID context, ULONGLONG* handle)
{
	(void)provider;
	(void)callback;
	(void)context;
	if (handle != NULL)
		*handle = 0;
	return 0;
}

PHXAPI ULONG EventUnregister(ULONGLONG handle)
{
	(void)handle;
	return 0;
}

PHXAPI ULONG EventSetInformation(ULONGLONG handle, int class, PVOID information, ULONG length)
{
	(void)handle;
	(void)class;
	(void)information;
	(void)length;
	return 0;
}

PHXAPI ULONG EventWriteTransfer(ULONGLONG handle, PVOID descriptor, const void* activity, const void* related, ULONG count, PVOID data)
{
	(void)handle;
	(void)descriptor;
	(void)activity;
	(void)related;
	(void)count;
	(void)data;
	return 0;
}

PHXAPI ULONG EventWrite(ULONGLONG handle, PVOID descriptor, ULONG count, PVOID data)
{
	(void)handle;
	(void)descriptor;
	(void)count;
	(void)data;
	return 0;
}

PHXAPI BOOL EventEnabled(ULONGLONG handle, PVOID descriptor)
{
	(void)handle;
	(void)descriptor;
	return FALSE;
}

PHXAPI BOOL EventProviderEnabled(ULONGLONG handle, BYTE level, ULONGLONG keyword)
{
	(void)handle;
	(void)level;
	(void)keyword;
	return FALSE;
}

// Files have no owners or access lists here
PHXAPI BOOL GetFileSecurityW(const wchar_t* name, DWORD information, PVOID descriptor, DWORD length, DWORD* needed)
{
	(void)name;
	(void)information;
	(void)descriptor;
	(void)length;
	if (needed != NULL)
		*needed = 0;
	SetLastError(ERROR_NOT_SUPPORTED);
	return FALSE;
}

PHXAPI BOOL GetSecurityDescriptorOwner(PVOID descriptor, PVOID* owner, BOOL* defaulted)
{
	(void)descriptor;
	if (owner != NULL)
		*owner = NULL;
	if (defaulted != NULL)
		*defaulted = FALSE;
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

PHXAPI BOOL RevertToSelf(void)
{
	return TRUE;
}

// The shell's helpers a command interpreter reaches through optional API sets, which the host reports as absent: each says it could not, for a program that calls it anyway
PHXAPI BOOL CmdBatNotificationStub(BOOL begin)
{
	(void)begin;
	return FALSE;
}

PHXAPI void DoSHChangeNotify(LONG event, UINT flags, const void* first, const void* second)
{
	(void)event;
	(void)flags;
	(void)first;
	(void)second;
}

PHXAPI HANDLE FindFirstStreamWStub(const wchar_t* name, int level, PVOID data, DWORD flags)
{
	(void)name;
	(void)level;
	(void)data;
	(void)flags;
	SetLastError(ERROR_HANDLE_EOF);
	return INVALID_HANDLE_VALUE;
}

PHXAPI BOOL FindNextStreamWStub(HANDLE find, PVOID data)
{
	(void)find;
	(void)data;
	SetLastError(ERROR_HANDLE_EOF);
	return FALSE;
}

PHXAPI ULONG GetVDMCurrentDirectoriesStub(ULONG size, char* buffer)
{
	(void)size;
	(void)buffer;
	return 0;
}

PHXAPI BOOL LookupAccountSidWStub(const wchar_t* system, PVOID sid, wchar_t* name, DWORD* nameSize, wchar_t* domain, DWORD* domainSize, int* use)
{
	(void)system;
	(void)sid;
	(void)name;
	(void)nameSize;
	(void)domain;
	(void)domainSize;
	(void)use;
	SetLastError(ERROR_NONE_MAPPED);
	return FALSE;
}

PHXAPI BOOL MessageBeepStub(UINT type)
{
	(void)type;
	return TRUE;
}

PHXAPI BOOL QueryFullProcessImageNameWStub(HANDLE process, DWORD flags, wchar_t* name, DWORD* size)
{
	return QueryFullProcessImageNameW(process, flags, name, size);
}

PHXAPI ULONG SaferWorker(PVOID first, PVOID second, PVOID third, PVOID fourth)
{
	(void)first;
	(void)second;
	(void)third;
	(void)fourth;
	return 0;
}

PHXAPI ULONG ShellExecuteWorker(PVOID first, PVOID second, PVOID third, PVOID fourth)
{
	(void)first;
	(void)second;
	(void)third;
	(void)fourth;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI BOOL ShellExecuteExW(PVOID information)
{
	(void)information;
	SetLastError(ERROR_FILE_NOT_FOUND);
	return FALSE;
}

PHXAPI wchar_t* BrandingFormatString(const wchar_t* format)
{
	(void)format;
	return NULL;
}

PHXAPI DWORD WNetAddConnection2WStub(PVOID resource, const wchar_t* password, const wchar_t* user, DWORD flags)
{
	(void)resource;
	(void)password;
	(void)user;
	(void)flags;
	return ERROR_NO_NETWORK;
}

PHXAPI DWORD WNetCancelConnection2WStub(const wchar_t* name, DWORD flags, BOOL force)
{
	(void)name;
	(void)flags;
	(void)force;
	return ERROR_NO_NETWORK;
}

PHXAPI DWORD WNetGetConnectionWStub(const wchar_t* local, wchar_t* remote, DWORD* length)
{
	(void)local;
	(void)remote;
	(void)length;
	return ERROR_NO_NETWORK;
}

PHXAPI NTSTATUS NtCancelSynchronousIoFile(HANDLE thread, PVOID request, PVOID status)
{
	(void)thread;
	(void)request;
	(void)status;
	return STATUS_NOT_FOUND;
}

PHXAPI NTSTATUS NtFsControlFile(HANDLE file, HANDLE event, PVOID routine, PVOID context, PVOID status, ULONG code, PVOID input, ULONG inputSize, PVOID output, ULONG outputSize)
{
	(void)file;
	(void)event;
	(void)routine;
	(void)context;
	(void)status;
	(void)code;
	(void)input;
	(void)inputSize;
	(void)output;
	(void)outputSize;
	return STATUS_INVALID_DEVICE_REQUEST;
}

// There are no tokens: one user runs everything, and a program that asks who is told it may not know
PHXAPI NTSTATUS NtOpenProcessToken(HANDLE process, DWORD access, HANDLE* token)
{
	(void)process;
	(void)access;
	if (token != NULL)
		*token = NULL;
	return STATUS_ACCESS_DENIED;
}

PHXAPI NTSTATUS NtOpenThreadToken(HANDLE thread, DWORD access, BOOLEAN asSelf, HANDLE* token)
{
	(void)thread;
	(void)access;
	(void)asSelf;
	if (token != NULL)
		*token = NULL;
	return STATUS_NO_TOKEN;
}

PHXAPI NTSTATUS NtQueryInformationToken(HANDLE token, int class, PVOID buffer, ULONG length, ULONG* returned)
{
	(void)token;
	(void)class;
	(void)buffer;
	(void)length;
	if (returned != NULL)
		*returned = 0;
	return STATUS_INVALID_HANDLE;
}

// A process's own facts: where its environment block is, its number and its parent's, and zero for the questions about debuggers and error modes; another process's are not given out
PHXAPI NTSTATUS NtQueryInformationProcess(HANDLE process, int class, PVOID buffer, ULONG length, ULONG* returned)
{
	ULONG_PTR basic[6] = { 0, (ULONG_PTR)RtlGetCurrentPeb(), 0, 8, GetCurrentProcessId(), 0 };
	ULONG_PTR zero = 0;
	const void* source = class == 0 ? (const void*)basic : (const void*)&zero;
	ULONG size = class == 0 ? sizeof(basic) : class == 7 || class == 26 ? sizeof(ULONG_PTR) : sizeof(ULONG);
	if (class != 0 && class != 7 && class != 12 && class != 26 && class != 29 && class != 31)
		return STATUS_INVALID_INFO_CLASS;
	if (process != GetCurrentProcess())
		return STATUS_NOT_SUPPORTED;
	if (returned != NULL)
		*returned = size;
	if (buffer == NULL || length < size)
		return STATUS_INFO_LENGTH_MISMATCH;
	memcpy(buffer, source, size);
	return 0;
}

PHXAPI NTSTATUS NtSetInformationProcess(HANDLE process, int class, PVOID buffer, ULONG length)
{
	(void)process;
	(void)class;
	(void)buffer;
	(void)length;
	return 0;
}

PHXAPI BOOLEAN RtlCreateUnicodeStringFromAsciiz(UNICODE_STRING* string, const char* source)
{
	wchar_t* wide = PhxWideFromAnsi(source != NULL ? source : "");
	size_t length = wide != NULL ? wcslen(wide) : 0;
	if (wide == NULL || length >= 0x7FFF)
	{
		free(wide);
		memset(string, 0, sizeof(UNICODE_STRING));
		return FALSE;
	}
	string->Buffer = wide;
	string->Length = (USHORT)(length * sizeof(wchar_t));
	string->MaximumLength = (USHORT)((length + 1) * sizeof(wchar_t));
	return TRUE;
}

// A path as the native calls take it: the whole path with \??\ before it, in a block RtlFreeUnicodeString or the heap lets go, and the place its last component starts
PHXAPI NTSTATUS RtlDosPathNameToNtPathName_U_WithStatus(const wchar_t* path, UNICODE_STRING* native, wchar_t** filePart, PVOID relative)
{
	wchar_t full[MAX_PATH];
	wchar_t* last = NULL;
	if (relative != NULL)
		memset(relative, 0, sizeof(RTL_RELATIVE_NAME_U));
	DWORD length = path != NULL ? GetFullPathNameW(path, MAX_PATH, full, &last) : 0;
	if (length == 0 || length >= MAX_PATH)
		return STATUS_OBJECT_NAME_INVALID;
	wchar_t* buffer = (wchar_t*)malloc(((size_t)length + 5) * sizeof(wchar_t));
	memcpy(buffer, L"\\??\\", 4 * sizeof(wchar_t));
	memcpy(buffer + 4, full, ((size_t)length + 1) * sizeof(wchar_t));
	native->Buffer = buffer;
	native->Length = (USHORT)((length + 4) * sizeof(wchar_t));
	native->MaximumLength = (USHORT)((length + 5) * sizeof(wchar_t));
	if (filePart != NULL)
		*filePart = last != NULL ? buffer + 4 + (last - full) : NULL;
	return 0;
}

PHXAPI BOOLEAN RtlDosPathNameToNtPathName_U(const wchar_t* path, UNICODE_STRING* native, wchar_t** filePart, PVOID relative)
{
	return RtlDosPathNameToNtPathName_U_WithStatus(path, native, filePart, relative) == 0;
}

PHXAPI NTSTATUS RtlDosPathNameToRelativeNtPathName_U_WithStatus(const wchar_t* path, UNICODE_STRING* native, wchar_t** filePart, PVOID relative)
{
	return RtlDosPathNameToNtPathName_U_WithStatus(path, native, filePart, relative);
}

PHXAPI BOOLEAN RtlDosPathNameToRelativeNtPathName_U(const wchar_t* path, UNICODE_STRING* native, wchar_t** filePart, PVOID relative)
{
	return RtlDosPathNameToNtPathName_U_WithStatus(path, native, filePart, relative) == 0;
}

PHXAPI void RtlReleaseRelativeName(PVOID relative)
{
	(void)relative;
}

PHXAPI char RtlFindLeastSignificantBit(ULONGLONG value)
{
	for (char bit = 0; bit < 64; bit++)
	{
		if ((value >> bit) & 1)
			return bit;
	}
	return -1;
}

PHXAPI char RtlFindMostSignificantBit(ULONGLONG value)
{
	for (char bit = 63; bit >= 0; bit--)
	{
		if ((value >> bit) & 1)
			return bit;
	}
	return -1;
}

PHXAPI BOOLEAN RtlFreeHeap(HANDLE heap, ULONG flags, PVOID block)
{
	return (BOOLEAN)HeapFree(heap, flags, block);
}

PHXAPI PVOID RtlAllocateHeap(HANDLE heap, ULONG flags, SIZE_T size)
{
	return HeapAlloc(heap, flags, size);
}

// The lockdown policy (wldp.dll): there is none, so any file may run and no setting is found
PHXAPI LONG WldpCanExecuteFile(const void* host, int options, HANDLE file, const wchar_t* audit, int* result)
{
	(void)host;
	(void)options;
	(void)file;
	(void)audit;
	if (result != NULL)
		*result = 1;
	return 0;
}

PHXAPI LONG WldpGetApplicationSettingBoolean(const wchar_t* id, const wchar_t* setting, BOOL* result)
{
	(void)id;
	(void)setting;
	if (result != NULL)
		*result = FALSE;
	return (LONG)0x80070490;
}

PHXAPI LONG WldpQueryWindowsLockdownMode(int* mode)
{
	if (mode != NULL)
		*mode = 0;
	return 0;
}

PHXAPI LONG WldpGetLockdownPolicy(PVOID host, DWORD* state, DWORD flags)
{
	(void)host;
	(void)flags;
	if (state != NULL)
		*state = 0;
	return 0;
}

// Serial ports: there are none, so no handle is one
PHXAPI BOOL GetCommState(HANDLE file, PVOID state)
{
	(void)file;
	(void)state;
	SetLastError(ERROR_INVALID_FUNCTION);
	return FALSE;
}

PHXAPI BOOL SetCommState(HANDLE file, PVOID state)
{
	return GetCommState(file, state);
}

PHXAPI BOOL GetCommTimeouts(HANDLE file, PVOID timeouts)
{
	return GetCommState(file, timeouts);
}

PHXAPI BOOL SetCommTimeouts(HANDLE file, PVOID timeouts)
{
	return GetCommState(file, timeouts);
}

// The one volume is mounted at the root of its drive and nowhere else, and has a name of the kind Windows gives every volume
PHXAPI BOOL GetVolumeNameForVolumeMountPointW(const wchar_t* point, wchar_t* name, DWORD size)
{
	static const wchar_t volume[] = L"\\\\?\\Volume{a110f00d-0000-4000-8000-000000000000}\\";
	BOOL root = point != NULL && (point[0] == 'C' || point[0] == 'c') && point[1] == ':' && point[2] == '\\' && point[3] == 0;
	if (!root || name == NULL || size < sizeof(volume) / sizeof(wchar_t))
	{
		SetLastError(!root ? ERROR_INVALID_PARAMETER : ERROR_FILENAME_EXCED_RANGE);
		return FALSE;
	}
	memcpy(name, volume, sizeof(volume));
	return TRUE;
}

PHXAPI BOOL DeleteVolumeMountPointW(const wchar_t* point)
{
	(void)point;
	SetLastError(ERROR_ACCESS_DENIED);
	return FALSE;
}

PHXAPI HANDLE FindFirstVolumeMountPointWStub(const wchar_t* root, wchar_t* point, DWORD size)
{
	(void)root;
	(void)point;
	(void)size;
	SetLastError(ERROR_NO_MORE_FILES);
	return INVALID_HANDLE_VALUE;
}

PHXAPI BOOL FindNextVolumeMountPointWStub(HANDLE find, wchar_t* point, DWORD size)
{
	(void)find;
	(void)point;
	(void)size;
	SetLastError(ERROR_NO_MORE_FILES);
	return FALSE;
}

PHXAPI BOOL FindVolumeMountPointCloseStub(HANDLE find)
{
	(void)find;
	return TRUE;
}

PHXAPI WORD SetThreadUILanguageStub(WORD language)
{
	return SetThreadUILanguage(language);
}

// The newer copy call is the older one with its options in a structure; the only one acted on is failing when the target exists
PHXAPI LONG CopyFile2(const wchar_t* from, const wchar_t* to, const PhxCopyParameters* parameters)
{
	if (CopyFileW(from, to, parameters != NULL && (parameters->Flags & 1) != 0))
		return 0;
	DWORD error = GetLastError();
	return (LONG)(0x80070000 | (error & 0xFFFF));
}

PHXAPI BOOL CreateDirectoryExW(const wchar_t* template, const wchar_t* name, PVOID security)
{
	(void)template;
	return CreateDirectoryW(name, security);
}

// Privileges belong to tokens, of which there are none: nothing is held and nothing can be taken up
PHXAPI NTSTATUS NtAdjustPrivilegesToken(HANDLE token, BOOLEAN disableAll, PVOID state, ULONG length, PVOID previous, ULONG* returned)
{
	(void)token;
	(void)disableAll;
	(void)state;
	(void)length;
	(void)previous;
	(void)returned;
	return STATUS_INVALID_HANDLE;
}

PHXAPI NTSTATUS RtlAdjustPrivilege(ULONG privilege, BOOLEAN enable, BOOLEAN thread, BOOLEAN* was)
{
	(void)privilege;
	(void)enable;
	(void)thread;
	if (was != NULL)
		*was = FALSE;
	return STATUS_PRIVILEGE_NOT_HELD;
}

PHXAPI NTSTATUS NtQuerySecurityObject(HANDLE object, ULONG information, PVOID descriptor, ULONG length, ULONG* needed)
{
	(void)object;
	(void)information;
	(void)descriptor;
	(void)length;
	if (needed != NULL)
		*needed = 0;
	return STATUS_NOT_SUPPORTED;
}

PHXAPI NTSTATUS RtlCreateSystemVolumeInformationFolder(const UNICODE_STRING* volume)
{
	(void)volume;
	return STATUS_NOT_SUPPORTED;
}

PHXAPI BOOLEAN RtlIsTextUnicode(const void* buffer, ULONG size, ULONG* result)
{
	return (BOOLEAN)IsTextUnicode(buffer, (int)size, (int*)result);
}

PHXAPI void RtlSetLastWin32ErrorAndNtStatusFromNtStatus(NTSTATUS status)
{
	SetLastError(RtlNtStatusToDosError(status));
}

PHXAPI SIZE_T RtlSizeHeap(HANDLE heap, ULONG flags, const void* block)
{
	return HeapSize(heap, flags, block);
}

// Windows' tools count how they are used for its makers; nobody is counting here
PHXAPI HANDLE WinSqmStartSession(const void* session, DWORD id, DWORD flags)
{
	(void)session;
	(void)id;
	(void)flags;
	return NULL;
}

PHXAPI NTSTATUS WinSqmEndSession(HANDLE session)
{
	(void)session;
	return 0;
}

PHXAPI void WinSqmSetDWORD(HANDLE session, DWORD id, DWORD value)
{
	(void)session;
	(void)id;
	(void)value;
}

PHXAPI void WinSqmSetDWORD64(HANDLE session, DWORD id, ULONGLONG value)
{
	(void)session;
	(void)id;
	(void)value;
}

PHXAPI void WinSqmSetString(HANDLE session, DWORD id, const wchar_t* value)
{
	(void)session;
	(void)id;
	(void)value;
}

PHXAPI void WinSqmAddToStreamEx(HANDLE session, DWORD id, DWORD count, PVOID entries, DWORD flags)
{
	(void)session;
	(void)id;
	(void)count;
	(void)entries;
	(void)flags;
}
