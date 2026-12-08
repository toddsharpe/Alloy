// The Windows host's one header: on top of the Win32 layer's, the PE structures the loader reads, the module table, and what the host's files share
#pragma once
#include "win32.h"

// Every function a Windows program may import is exported from the host's own image, whose export directory is the name table imports resolve against
#define PHXAPI __declspec(dllexport)

typedef unsigned short USHORT;
typedef unsigned char BOOLEAN;
typedef const wchar_t* PCWSTR;
typedef const char* PCSTR;
typedef long NTSTATUS;
typedef void* HKEY;
typedef void* HWND;
typedef unsigned int UINT;
typedef DWORD* PDWORD;

#define MAX_PATH 260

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
