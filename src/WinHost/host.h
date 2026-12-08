// The Windows host's one header: on top of the Win32 layer's, the PE structures the loader reads, the module table, and what the host's files share
#pragma once
#include "win32.h"

// Every function a Windows program may import is exported from the host's own image, whose export directory is the name table imports resolve against
#define PHXAPI __declspec(dllexport)

typedef unsigned short USHORT;
typedef short SHORT;
typedef unsigned char BOOLEAN;
typedef const wchar_t* PCWSTR;
typedef const char* PCSTR;
typedef long NTSTATUS;
typedef void* HKEY;
typedef void* HWND;
typedef unsigned int UINT;
typedef DWORD* PDWORD;

#define MAX_PATH 260
#define STATUS_SUCCESS 0
#define STATUS_PENDING 0x103
#define ERROR_ACCESS_DENIED 5
#define ERROR_READ_FAULT 30
#define ERROR_DISK_FULL 112
#define STARTF_USESTDHANDLES 0x100

typedef struct { ULONG_PTR Internal; ULONG_PTR InternalHigh; DWORD Offset; DWORD OffsetHigh; HANDLE hEvent; } OVERLAPPED;
typedef struct { union { NTSTATUS Status; PVOID Pointer; }; ULONG_PTR Information; } IO_STATUS_BLOCK;
typedef struct { USHORT Length; USHORT MaximumLength; wchar_t* Buffer; } UNICODE_STRING;
typedef struct { ULONG Length; HANDLE RootDirectory; UNICODE_STRING* ObjectName; ULONG Attributes; PVOID SecurityDescriptor; PVOID SecurityQualityOfService; } OBJECT_ATTRIBUTES;

// What a host hands the host of a child it starts, through the kernel's start data: which of the three streams are the console's, with the size of its screen and where its cursor was, and after this header three runs of UTF-16, each with its terminator (the command line, the environment block, the directory to start in or nothing)
#define PhxStartMagic 0x54535457
typedef struct
{
	DWORD Magic;
	DWORD CommandLineChars;
	DWORD EnvironmentChars;
	DWORD DirectoryChars;
	BYTE Streams[4];
	SHORT Columns;
	SHORT Rows;
	SHORT CursorX;
	SHORT CursorY;
} PhxStartBlock;

// What Alloy's terminal hands a program it starts (Alloy.Sdk ConsoleStart): the program's streams are the terminal's, whose screen is this many characters across and down with the cursor here
#define PhxConsoleMagic 0x534E4F43
typedef struct
{
	DWORD Magic;
	SHORT Columns;
	SHORT Rows;
	SHORT CursorX;
	SHORT CursorY;
} PhxConsoleBlock;

// PE32+ on disk and in memory (winnt.h), the fields the loader reads
typedef struct
{
	WORD Magic;
	BYTE Reserved0[0x3C - 2];
	LONG NtOffset;
} PhxDosHeader;

typedef struct { DWORD VirtualAddress; DWORD Size; } PhxDataDirectory;

typedef struct
{
	DWORD Signature;
	WORD Machine;
	WORD NumberOfSections;
	DWORD TimeDateStamp;
	DWORD PointerToSymbolTable;
	DWORD NumberOfSymbols;
	WORD SizeOfOptionalHeader;
	WORD Characteristics;
	WORD Magic;
	BYTE LinkerVersion[2];
	DWORD SizeOfCode;
	DWORD SizeOfInitializedData;
	DWORD SizeOfUninitializedData;
	DWORD AddressOfEntryPoint;
	DWORD BaseOfCode;
	ULONGLONG ImageBase;
	DWORD SectionAlignment;
	DWORD FileAlignment;
	WORD OsVersion[2];
	WORD ImageVersion[2];
	WORD SubsystemVersion[2];
	DWORD Win32VersionValue;
	DWORD SizeOfImage;
	DWORD SizeOfHeaders;
	DWORD CheckSum;
	WORD Subsystem;
	WORD DllCharacteristics;
	ULONGLONG SizeOfStackReserve;
	ULONGLONG SizeOfStackCommit;
	ULONGLONG SizeOfHeapReserve;
	ULONGLONG SizeOfHeapCommit;
	DWORD LoaderFlags;
	DWORD NumberOfRvaAndSizes;
	PhxDataDirectory Directories[16];
} PhxNtHeaders;

typedef struct
{
	BYTE Name[8];
	DWORD VirtualSize;
	DWORD VirtualAddress;
	DWORD SizeOfRawData;
	DWORD PointerToRawData;
	DWORD Reserved[3];
	DWORD Characteristics;
} PhxSectionHeader;

typedef struct
{
	DWORD OriginalFirstThunk;
	DWORD TimeDateStamp;
	DWORD ForwarderChain;
	DWORD Name;
	DWORD FirstThunk;
} PhxImportDescriptor;

typedef struct
{
	DWORD Characteristics;
	DWORD TimeDateStamp;
	WORD Version[2];
	DWORD Name;
	DWORD Base;
	DWORD NumberOfFunctions;
	DWORD NumberOfNames;
	DWORD AddressOfFunctions;
	DWORD AddressOfNames;
	DWORD AddressOfNameOrdinals;
} PhxExportDirectory;

#define PhxDosMagic 0x5A4D
#define PhxNtSignature 0x00004550
#define PhxMachineAmd64 0x8664
#define PhxOptionalMagic64 0x20B
#define PhxFileRelocsStripped 0x0001
#define PhxFileDll 0x2000
#define PhxDirectoryExport 0
#define PhxDirectoryImport 1
#define PhxDirectoryResource 2
#define PhxDirectoryException 3
#define PhxDirectoryRelocation 5
#define PhxDirectoryTls 9
#define PhxDirectoryLoadConfig 10
#define PhxSectionExecute 0x20000000
#define PhxSectionRead 0x40000000
#define PhxSectionWrite 0x80000000

// One loaded image: the host itself first (every Windows system DLL name means it), then the program, then the DLLs it brought or loaded
typedef struct PhxModule
{
	BYTE* Base;
	SIZE_T Size;
	const RUNTIME_FUNCTION* Functions;
	DWORD FunctionCount;
	const IMAGE_TLS_DIRECTORY64* Tls;
	DWORD TlsIndex;
	PVOID EntryPoint;
	BOOL IsDll;
	BOOL Attached;
	LONG References;
	wchar_t Path[MAX_PATH];
	const wchar_t* Name;
	BYTE LoaderEntry[0x120];
} PhxModule;

#define PhxMaxModules 256
#define PhxMaxTlsModules 128

// The host's own state (host.c)
typedef struct
{
	PhxModule* Program;
	wchar_t* CommandLineW;
	char* CommandLineA;
	wchar_t ProgramDirectory[MAX_PATH];
} PhxHost;

extern PhxHost g_host;

// The environment (host.c)
PHXAPI wchar_t* GetEnvironmentStringsW(void);
PHXAPI BOOL FreeEnvironmentStringsW(wchar_t* block);
PHXAPI BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value);

// Modules (module.c)
void PhxInitializeModules(void);
PhxModule* PhxLoadProgram(const wchar_t* path);
PhxModule* PhxLoadModule(const wchar_t* name, const wchar_t* directory, BOOL staticLoad);
PhxModule* PhxFindModuleByAddress(const void* address);
PhxModule* PhxFindModuleByHandle(HMODULE module);
PhxModule* PhxHostModule(void);
PVOID PhxFindModuleExport(PhxModule* module, const char* name, DWORD ordinal);
const PhxNtHeaders* PhxImageHeaders(const BYTE* base);
void PhxRunModuleEntries(DWORD reason);
void PhxAttachThreadModules(PhxTeb* teb);
void PhxDetachThreadModules(PhxTeb* teb);
const char* PhxOrdinalName(const char* dll, DWORD ordinal);
const char* PhxWinsockOrdinalName(DWORD ordinal);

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
	wchar_t cFileName[MAX_PATH];
	wchar_t cAlternateFileName[14];
} WIN32_FIND_DATAW;

typedef struct
{
	DWORD dwFileAttributes;
	FILETIME ftCreationTime;
	FILETIME ftLastAccessTime;
	FILETIME ftLastWriteTime;
	DWORD nFileSizeHigh;
	DWORD nFileSizeLow;
} WIN32_FILE_ATTRIBUTE_DATA;

// Paths (path.c): Windows names to the kernel's and back, C: being the Alloy root
int PhxPathToAlloy(const wchar_t* path, char* out, int capacity);
int PhxPathToWindows(const char* path, wchar_t* out, int capacity);
int PhxPathToAlloyA(const char* path, char* out, int capacity);
int PhxFullPath(const wchar_t* path, wchar_t* out, int capacity);
int PhxCurrentDirectory(wchar_t* out, int capacity);
size_t PhxWideLength(const wchar_t* text);
void PhxWideCopy(wchar_t* destination, const wchar_t* source, size_t capacity);
wchar_t* PhxWideFromAnsi(const char* text);
char* PhxAnsiFromWide(const wchar_t* text);

// The layer's functions the host stands in for, under the names base.h gives them, for the cases the host hands on
HANDLE PhxBaseCreateThread(PVOID attributes, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, PVOID parameter, DWORD flags, DWORD* threadId);
BOOL PhxBaseCloseHandle(HANDLE handle);
HANDLE PhxBaseCreateEventW(PVOID attributes, BOOL manualReset, BOOL initialState, const wchar_t* name);
DWORD PhxBaseGetFileType(HANDLE file);
void PhxBaseRtlRestoreContext(CONTEXT* context, EXCEPTION_RECORD* record);

// Exceptions (seh.c, host.asm)
void PhxInitializeHostExceptions(void);
RUNTIME_FUNCTION* PhxLookupDynamicFunction(DWORD64 pc, DWORD64* imageBase);
PVOID PhxCallOnContext(PVOID (*callback)(EXCEPTION_RECORD*, CONTEXT*), EXCEPTION_RECORD* record, CONTEXT* context);

// Files (file.c) and what the host remembers of the handles CreateFileW gave out (fileinfo.c)
BOOL PhxStat(const char* path, int length, ULONG64* size, BOOL* directory);
void PhxSetFileTimes(FILETIME* creation, FILETIME* access, FILETIME* write);
void PhxInitializeFiles(void);
BOOL PhxSharingAllows(const wchar_t* name, DWORD access, DWORD share);
void PhxRememberFile(HANDLE handle, const wchar_t* name, DWORD access, DWORD share, BOOL directory, BOOL deleteOnClose);
BOOL PhxCloseOpenFile(HANDLE handle, BOOL* result);
BOOL PhxDirectoryIsEmpty(const wchar_t* name);
BOOL PhxIsDiskFile(HANDLE handle);
BOOL PhxOpenFilePath(HANDLE handle, wchar_t* path, BOOL* directory);
void PhxAdoptDuplicate(HANDLE source, HANDLE duplicate);

// Reads, writes and alertable waits (io.c), the native calls (native.c), mappings (mapping.c)
void PhxInitializeIo(void);
void PhxIoThreadExit(void);
void PhxIoHandleClosing(HANDLE handle);
void PhxMarkAsync(HANDLE handle);
BOOL PhxIsAsync(HANDLE handle);
PHXAPI BOOL CreatePipe(HANDLE* read, HANDLE* write, PVOID attributes, DWORD size);
DWORD PhxBaseWaitForSingleObject(HANDLE handle, DWORD milliseconds);
DWORD PhxBaseWaitForMultipleObjectsEx(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds, BOOL alertable);
void PhxInitializePipes(void);
HANDLE PhxPipeWriteSide(HANDLE handle);
const wchar_t* PhxPipeName(const wchar_t* name);
HANDLE PhxOpenNamedPipe(const wchar_t* pipeName, DWORD flags);
void PhxPipeHandleClosing(HANDLE handle);
void PhxInitializeNative(void);
PHXAPI DWORD RtlNtStatusToDosError(NTSTATUS status);
NTSTATUS PhxStatusFromError(DWORD error);
void PhxInitializeMappings(void);
void PhxInitializeResources(void);
HMODULE PhxLoadDataFile(const wchar_t* name, DWORD flags);
BOOL PhxFreeDataFile(HMODULE handle);
wchar_t* PhxModuleMessage(HMODULE module, DWORD id, DWORD language);
void PhxInitializePorts(void);
PHXAPI BOOL GetOverlappedResultEx(HANDLE file, OVERLAPPED* overlapped, DWORD* bytes, DWORD milliseconds, BOOL alertable);
void PhxPostCompletion(HANDLE file, OVERLAPPED* overlapped, DWORD bytes, BOOL atOnce);
void PhxPortHandleClosing(HANDLE handle);
void PhxInitializeSnapshots(void);
BOOL PhxChildProgram(HANDLE process, wchar_t* program);

// The devices a handle may be (console.c): an end of the console, the keys or the screen, or the null device
#define PhxConsoleInput 1
#define PhxConsoleOutput 2
#define PhxNullDevice 3
// What a child is told of a stream that is the kernel log, which is no handle the kernel can pass: left untold, its errors would follow its output wherever that was sent
#define PhxLogStream 4
// The devices a file name may be: the console by its three names, and the null device
#define PhxNameCon 1
#define PhxNameConIn 2
#define PhxNameConOut 3
#define PhxNameNul 4
void PhxInitializeConsole(void);
void PhxAttachConsole(const BYTE* streams, SHORT columns, SHORT rows, SHORT cursorX, SHORT cursorY);
void PhxDescribeConsole(const HANDLE* streams, PhxStartBlock* block);
int PhxDeviceKind(HANDLE handle);
void PhxDeviceHandleClosing(HANDLE handle);
void PhxDeviceDuplicated(HANDLE source, HANDLE duplicate);
DWORD PhxConsoleRead(void* buffer, DWORD count, DWORD* moved, BOOL asFile);
DWORD PhxConsoleWrite(const void* buffer, DWORD count, DWORD* moved);
int PhxConsoleKey(void);
BOOL PhxConsoleKeyWaiting(void);
BOOL PhxConsoleInputHeld(void);
int PhxDeviceName(const wchar_t* name);
HANDLE PhxOpenDevice(const wchar_t* name, DWORD access, DWORD disposition);
BOOL PhxDeviceDirectory(const wchar_t* name);
BOOL PhxBaseWriteConsoleW(HANDLE console, const void* buffer, DWORD count, DWORD* written, PVOID reserved);
void PhxInitializeRegistry(void);
void PhxSnapshotHandleClosing(HANDLE handle);
BOOL PhxCloseSection(HANDLE handle, BOOL* result);
BOOL PhxDuplicateSection(HANDLE source, HANDLE duplicate);

// Locks and waits (sync.c)
void PhxInitializeSync(void);
void PhxSyncThreadExit(void);
PHXAPI BOOL WaitOnAddress(volatile void* address, void* compare, SIZE_T size, DWORD milliseconds);
PHXAPI void WakeByAddressSingle(void* address);
PHXAPI void WakeByAddressAll(void* address);
PHXAPI void WakeAllConditionVariable(CONDITION_VARIABLE* variable);
PHXAPI BOOL ReleaseSemaphore(HANDLE semaphore, LONG count, LONG* previous);
PHXAPI BOOL ReleaseMutex(HANDLE mutex);

// One timer on the pool's timer thread (threadpool.c): Due is called on that thread when the time comes, with no lock held
typedef struct PhxTimer
{
	struct PhxTimer* Next;
	ULONG64 When;
	DWORD Period;
	BOOL Active;
	void (*Due)(struct PhxTimer* timer);
	PVOID Context;
} PhxTimer;

void PhxInitializeThreadPool(void);
void PhxSetTimer(PhxTimer* timer, ULONG64 when, DWORD period);
BOOL PhxCancelTimer(PhxTimer* timer);
ULONG64 PhxDueFromFileTime(LONGLONG due);

// The kernel's calls (Abi/Syscalls.cs) which the layer itself never needed
#define PhxSysCreateSemaphore 0x605
#define PhxSysReleaseSemaphore 0x606
#define PhxSysCreateMutex 0x607
#define PhxSysReleaseMutex 0x608
#define PhxSysCreateProcess 0x201
#define PhxSysOpenProcess 0x203
#define PhxSysDuplicateHandle 0x501
#define PhxSysOpenFile 0x400
#define PhxSysSeekFile 0x402
#define PhxSysGetFileSize 0x403
#define PhxSysCreatePipe 0x405
#define PhxSysPeekPipe 0x406
#define PhxSysDeleteFile 0x407
#define PhxSysMoveFile 0x408
#define PhxSysCreateDirectory 0x409
#define PhxSysListDirectory 0x40A
#define PhxSysGetCurrentDirectory 0x40B
#define PhxSysSetCurrentDirectory 0x40C
#define PhxSysOpenNull 0x40D

#define PhxFileRead 1
#define PhxFileWrite 2
#define PhxFileAppend 6
#define PhxOpenExisting 0
#define PhxCreateAlways 1
#define PhxOpenAlways 2
#define PhxSeekBegin 0
#define PhxSeekCurrent 1
#define PhxSeekEnd 2

typedef struct { char Name[256]; ULONG64 Size; DWORD Directory; DWORD Reserved; } PhxDirectoryEntry;
typedef struct { ULONG64 Entries; ULONG64 Count; ULONG64 Index; } PhxDirectoryListing;
