// Modules: mapping an unmodified PE image from the disk, its relocations, imports and exports, per-thread TLS blocks, DLL entry points, and the Win32 module functions over the table
#include "host.h"
#include "crt.h"

#define PhxDefaultCookie 0x00002B992DDFA232ull
#define PhxStubSize 32
#define PhxStubChunk 0x10000
#define PhxThreadRecordOffset 0x140

typedef BOOL (*PhxDllMain)(PVOID instance, DWORD reason, PVOID reserved);

// What the host keeps for each thread: the vector behind gs:[0x58] with one block per module that has TLS, and the allocations to free
typedef struct PhxThreadRecord
{
	struct PhxThreadRecord* Next;
	PhxTeb* Teb;
	PVOID Vector[PhxMaxTlsModules];
	PVOID Allocations[PhxMaxTlsModules];
} PhxThreadRecord;

static PhxModule s_hostModule;
static PhxModule* s_modules[PhxMaxModules];
static volatile LONG s_moduleCount;
static PhxModule* s_initOrder[PhxMaxModules];
static LONG s_initCount;
static PhxModule* s_tlsOwners[PhxMaxTlsModules];
static DWORD s_tlsCount = 1;
static CRITICAL_SECTION s_loaderLock;
static PhxLock s_threadLock;
static PhxThreadRecord* s_threads;
static BYTE* s_stubNext;
static BYTE* s_stubEnd;
static BYTE s_loaderData[0x58];

// The Windows DLLs the host itself stands in for; any other name must be a file
static const char* const s_builtinNames[] =
{
	"kernel32", "kernelbase", "ntdll", "advapi32", "user32", "gdi32", "shell32", "ole32", "oleaut32", "combase", "bcrypt", "bcryptprimitives", "crypt32", "cryptbase",
	"msvcrt", "ucrtbase", "vcruntime140", "vcruntime140_1", "psapi", "version", "winmm", "userenv", "shlwapi", "ws2_32", "wsock32", "mswsock", "iphlpapi", "secur32", "sspicli",
	"netapi32", "powrprof", "dbghelp", "imm32", "comctl32", "comdlg32", "rpcrt4", "dnsapi", "winhttp", "wininet", "setupapi", "wintrust", "uxtheme", "dwmapi", "profapi", "ntmarta", "wldp",
};

// Never a file, whatever the program ships: these are the system itself
static const char* const s_coreNames[] = { "kernel32", "kernelbase", "ntdll", "advapi32", "user32", "gdi32", "msvcrt", "ucrtbase" };

static void PhxLoaderLog(const char* format, ...)
{
	char line[400];
	va_list arguments;
	va_start(arguments, format);
	int length = PhxFormatV(line, sizeof(line), format, arguments);
	va_end(arguments);
	PhxLogFlush();
	PhxSyscall2(PhxSysDebugPrint, line, length < (int)sizeof(line) ? (size_t)length : sizeof(line) - 1);
}

const PhxNtHeaders* PhxImageHeaders(const BYTE* base)
{
	const PhxDosHeader* dos = (const PhxDosHeader*)base;
	if (base == NULL || dos->Magic != PhxDosMagic)
		return NULL;
	const PhxNtHeaders* headers = (const PhxNtHeaders*)(base + dos->NtOffset);
	return headers->Signature == PhxNtSignature && headers->Magic == PhxOptionalMagic64 ? headers : NULL;
}

static const PhxDataDirectory* PhxImageDirectory(const BYTE* base, DWORD index)
{
	const PhxNtHeaders* headers = PhxImageHeaders(base);
	if (headers == NULL || index >= headers->NumberOfRvaAndSizes || headers->Directories[index].Size == 0)
		return NULL;
	return &headers->Directories[index];
}

PhxModule* PhxHostModule(void)
{
	return &s_hostModule;
}

// Lock free, since the unwinder asks from any thread and from inside the exception dispatcher: the table only grows, and its count moves last
PhxModule* PhxFindModuleByAddress(const void* address)
{
	LONG count = s_moduleCount;
	for (LONG i = 0; i < count; i++)
	{
		PhxModule* module = s_modules[i];
		if ((const BYTE*)address >= module->Base && (const BYTE*)address < module->Base + module->Size)
			return module;
	}
	return NULL;
}

PhxModule* PhxFindModuleByHandle(HMODULE handle)
{
	BYTE* base = (BYTE*)((ULONG_PTR)handle & ~(ULONG_PTR)3);
	if (base == NULL)
		return g_host.Program;
	LONG count = s_moduleCount;
	for (LONG i = 0; i < count; i++)
	{
		if (s_modules[i]->Base == base)
			return s_modules[i];
	}
	return NULL;
}

// A name as programs give it: a path or not, an extension or not, any case; compared with a module's file name
static BOOL PhxNameIs(const wchar_t* name, const wchar_t* fileName)
{
	const wchar_t* last = name;
	for (const wchar_t* at = name; *at != 0; at++)
	{
		if (*at == '\\' || *at == '/')
			last = at + 1;
	}
	size_t i = 0;
	for (; last[i] != 0 && fileName[i] != 0; i++)
	{
		if (towlower(last[i]) != towlower(fileName[i]))
			return FALSE;
	}
	if (last[i] == 0 && fileName[i] == 0)
		return TRUE;
	return last[i] == 0 && _wcsicmp(fileName + i, L".dll") == 0;
}

static BOOL PhxInList(const wchar_t* name, const char* const* list, size_t count)
{
	wchar_t candidate[64];
	for (size_t i = 0; i < count; i++)
	{
		size_t length = 0;
		for (; list[i][length] != 0; length++)
			candidate[length] = (wchar_t)list[i][length];
		candidate[length] = 0;
		if (PhxNameIs(name, candidate))
			return TRUE;
		memcpy(candidate + length, L".dll", 5 * sizeof(wchar_t));
		if (PhxNameIs(name, candidate))
			return TRUE;
	}
	return FALSE;
}

static BOOL PhxIsApiSet(const wchar_t* name)
{
	return _wcsnicmp(name, L"api-ms-", 7) == 0 || _wcsnicmp(name, L"ext-ms-", 7) == 0;
}

static PhxModule* PhxFindLoaded(const wchar_t* name)
{
	LONG count = s_moduleCount;
	for (LONG i = 1; i < count; i++)
	{
		if (PhxNameIs(name, s_modules[i]->Name) || _wcsicmp(name, s_modules[i]->Path) == 0)
			return s_modules[i];
	}
	return NULL;
}

// The host's stand-in for a call nothing implements: the program finds out when it makes the call, not when it loads, and the log says which
__declspec(noreturn) static void PhxUnimplemented(const char* what)
{
	PVOID caller = _ReturnAddress();
	PhxModule* module = PhxFindModuleByAddress(caller);
	if (module != NULL)
		PhxLoaderLog("winhost: %s is not implemented (called from %ls+0x%X)", what, module->Name, (DWORD)((BYTE*)caller - module->Base));
	else
		PhxLoaderLog("winhost: %s is not implemented (called from %p)", what, caller);
	PhxSyscall1(PhxSysExitProcess, 0xC0000139);
	for (;;)
	{
	}
}

// mov rcx, what; mov rax, PhxUnimplemented; jmp rax
static PVOID PhxMakeStub(const char* dll, const char* name, DWORD ordinal)
{
	char text[300];
	int length = name != NULL ? PhxFormat(text, sizeof(text), "%s!%s", dll, name) : PhxFormat(text, sizeof(text), "%s!#%u", dll, ordinal);
	char* what = (char*)malloc((size_t)length + 1);
	memcpy(what, text, (size_t)length + 1);
	if (s_stubNext == NULL || s_stubNext + PhxStubSize > s_stubEnd)
	{
		s_stubNext = (BYTE*)VirtualAlloc(NULL, PhxStubChunk, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
		s_stubEnd = s_stubNext + PhxStubChunk;
	}
	BYTE* stub = s_stubNext;
	s_stubNext += PhxStubSize;
	stub[0] = 0x48;
	stub[1] = 0xB9;
	*(PVOID*)(stub + 2) = what;
	stub[10] = 0x48;
	stub[11] = 0xB8;
	*(PVOID*)(stub + 12) = (PVOID)&PhxUnimplemented;
	stub[20] = 0xFF;
	stub[21] = 0xE0;
	return stub;
}

static PVOID PhxFindExportIn(PhxModule* module, const char* name, DWORD ordinal, int depth);

// "MODULE.Function" or "MODULE.#ordinal", an export that lives in another DLL
static PVOID PhxResolveForwarder(PhxModule* module, const char* forwarder, int depth)
{
	wchar_t dll[64];
	size_t length = 0;
	while (forwarder[length] != 0 && forwarder[length] != '.' && length < 58)
	{
		dll[length] = (wchar_t)forwarder[length];
		length++;
	}
	if (forwarder[length] != '.' || depth > 8)
		return NULL;
	memcpy(dll + length, L".dll", 5 * sizeof(wchar_t));
	wchar_t directory[MAX_PATH];
	PhxWideCopy(directory, module->Path, MAX_PATH);
	wchar_t* slash = wcsrchr(directory, '\\');
	if (slash != NULL)
		*slash = 0;
	PhxModule* target = PhxLoadModule(dll, directory, TRUE);
	if (target == NULL)
		return NULL;
	const char* symbol = forwarder + length + 1;
	if (symbol[0] == '#')
		return PhxFindExportIn(target, NULL, (DWORD)strtoul(symbol + 1, NULL, 10), depth + 1);
	return PhxFindExportIn(target, symbol, 0, depth + 1);
}

// The export directory by name (the linker sorts the names, so a binary search) or by ordinal
static PVOID PhxFindExportIn(PhxModule* module, const char* name, DWORD ordinal, int depth)
{
	const PhxDataDirectory* directory = PhxImageDirectory(module->Base, PhxDirectoryExport);
	if (directory == NULL)
		return NULL;
	const PhxExportDirectory* exports = (const PhxExportDirectory*)(module->Base + directory->VirtualAddress);
	const DWORD* functions = (const DWORD*)(module->Base + exports->AddressOfFunctions);
	DWORD index;
	if (name != NULL)
	{
		const DWORD* names = (const DWORD*)(module->Base + exports->AddressOfNames);
		const WORD* ordinals = (const WORD*)(module->Base + exports->AddressOfNameOrdinals);
		DWORD low = 0;
		DWORD high = exports->NumberOfNames;
		index = 0xFFFFFFFF;
		while (low < high)
		{
			DWORD middle = low + (high - low) / 2;
			int order = strcmp(name, (const char*)(module->Base + names[middle]));
			if (order == 0)
			{
				index = ordinals[middle];
				break;
			}
			if (order < 0)
				high = middle;
			else
				low = middle + 1;
		}
	}
	else
	{
		index = ordinal - exports->Base;
	}
	if (index >= exports->NumberOfFunctions || functions[index] == 0)
		return NULL;
	DWORD rva = functions[index];
	if (rva >= directory->VirtualAddress && rva < directory->VirtualAddress + directory->Size)
		return PhxResolveForwarder(module, (const char*)(module->Base + rva), depth);
	return module->Base + rva;
}

PVOID PhxFindModuleExport(PhxModule* module, const char* name, DWORD ordinal)
{
	return PhxFindExportIn(module, name, ordinal, 0);
}

// Imports by ordinal from a DLL the host stands in for need that DLL's ordinal table: Winsock is the one whose import library binds that way, and the command interpreter asks the lockdown policy two questions by number
const char* PhxOrdinalName(const char* dll, DWORD ordinal)
{
	if (_strnicmp(dll, "ws2_32", 6) == 0 || _strnicmp(dll, "wsock32", 7) == 0)
		return PhxWinsockOrdinalName(ordinal);
	if (_strnicmp(dll, "wldp", 4) == 0)
		return ordinal == 2 ? "WldpCanExecuteFile" : ordinal == 10 ? "WldpGetApplicationSettingBoolean" : NULL;
	return NULL;
}

// The C++ exception runtime (the frame handlers, the throw, run-time types) is Microsoft's own when its DLLs are on the disk: Windows' components take those functions from the C runtime, which carries a copy, and the host has none of its own
static PVOID PhxFindInCppRuntime(const char* dll, const char* name)
{
	static const wchar_t* const libraries[] = { L"vcruntime140.dll", L"vcruntime140_1.dll" };
	if (_strnicmp(dll, "api-ms-win-crt-", 15) != 0 && _strnicmp(dll, "ucrtbase", 8) != 0 && _strnicmp(dll, "msvcrt", 6) != 0)
		return NULL;
	for (int i = 0; i < 2; i++)
	{
		PhxModule* library = PhxLoadModule(libraries[i], g_host.ProgramDirectory, TRUE);
		PVOID address = library != NULL && library != &s_hostModule ? PhxFindExportIn(library, name, 0, 0) : NULL;
		if (address != NULL)
			return address;
	}
	return NULL;
}

// What a throw leaves for the code that catches it (the exception in flight, how many are) is kept by the runtime that threw, so these come from the same DLLs as the throw when they are there
static BOOL PhxIsExceptionState(const char* name)
{
	static const char* const names[] = { "__current_exception", "__current_exception_context", "__processing_throw", "__uncaught_exception", "__uncaught_exceptions" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
	{
		if (strcmp(name, names[i]) == 0)
			return TRUE;
	}
	return FALSE;
}

// In the host a function may have one version for one DLL, exported as dll$name, ahead of the one every DLL shares. The names the UCRT keeps for Windows' own components, _o_ and the plain name, are the plain functions
static PVOID PhxFindBuiltin(const char* dll, const char* name)
{
	char qualified[200];
	size_t length = 0;
	PVOID thrower = PhxIsExceptionState(name) ? PhxFindInCppRuntime(dll, name) : NULL;
	if (thrower != NULL)
		return thrower;
	while (dll[length] != 0 && dll[length] != '.' && length < 60)
	{
		char c = dll[length];
		qualified[length++] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
	}
	qualified[length++] = '$';
	size_t nameLength = strlen(name);
	if (nameLength < sizeof(qualified) - length)
	{
		memcpy(qualified + length, name, nameLength + 1);
		PVOID address = PhxFindExportIn(&s_hostModule, qualified, 0, 0);
		if (address != NULL)
			return address;
	}
	PVOID shared = PhxFindExportIn(&s_hostModule, name, 0, 0);
	if (shared == NULL && name[0] == '_' && name[1] == 'o' && name[2] == '_')
		shared = PhxFindBuiltin(dll, name + 3);
	return shared != NULL ? shared : PhxFindInCppRuntime(dll, name);
}

static LONG64 PhxReadAt(LONG64 file, ULONG64 offset, BYTE* buffer, SIZE_T count)
{
	if (PhxSyscall3(PhxSysSeekFile, file, offset, PhxSeekBegin) < 0)
		return -1;
	SIZE_T total = 0;
	while (total < count)
	{
		LONG64 read = PhxSyscall3(PhxSysReadFile, file, buffer + total, count - total);
		if (read <= 0)
			break;
		total += (SIZE_T)read;
	}
	return (LONG64)total;
}

// Base relocations: only DIR64 and padding appear in x64 images. An image with none that was let move has nothing that needs them, as a library of resources alone has not
static BOOL PhxRelocate(BYTE* base, SIZE_T size, ULONGLONG preferred)
{
	const PhxDataDirectory* directory = PhxImageDirectory(base, PhxDirectoryRelocation);
	LONG64 delta = (LONG64)((ULONGLONG)base - preferred);
	if (delta == 0 || directory == NULL)
		return TRUE;
	const BYTE* block = base + directory->VirtualAddress;
	const BYTE* end = block + directory->Size;
	while (block + 8 <= end)
	{
		DWORD page = *(const DWORD*)block;
		DWORD blockSize = *(const DWORD*)(block + 4);
		if (blockSize < 8 || block + blockSize > end)
			return FALSE;
		for (const WORD* entry = (const WORD*)(block + 8); (const BYTE*)entry + 2 <= block + blockSize; entry++)
		{
			DWORD type = *entry >> 12;
			SIZE_T target = (SIZE_T)page + (*entry & 0xFFF);
			if (type == 0)
				continue;
			if (type != 10 || target + 8 > size)
				return FALSE;
			*(LONG64*)(base + target) += delta;
		}
		block += blockSize;
	}
	return TRUE;
}

static DWORD PhxSectionProtection(DWORD characteristics)
{
	if ((characteristics & PhxSectionExecute) != 0)
		return (characteristics & PhxSectionWrite) != 0 ? PAGE_EXECUTE_READWRITE : PAGE_EXECUTE_READ;
	return (characteristics & PhxSectionWrite) != 0 ? PAGE_READWRITE : PAGE_READONLY;
}

static void PhxProtectSections(BYTE* base)
{
	const PhxNtHeaders* headers = PhxImageHeaders(base);
	const PhxSectionHeader* sections = (const PhxSectionHeader*)((const BYTE*)&headers->Magic + headers->SizeOfOptionalHeader);
	DWORD old;
	WORD count = headers->NumberOfSections;
	VirtualProtect(base, headers->SizeOfHeaders, PAGE_READONLY, &old);
	for (WORD i = 0; i < count; i++)
	{
		DWORD size = sections[i].VirtualSize > sections[i].SizeOfRawData ? sections[i].VirtualSize : sections[i].SizeOfRawData;
		if (size != 0)
			VirtualProtect(base + sections[i].VirtualAddress, size, PhxSectionProtection(sections[i].Characteristics), &old);
	}
}

// As Windows' loader does for an image built with /GS that hasn't made its own cookie yet
static void PhxInitializeCookie(PhxModule* module)
{
	const PhxDataDirectory* directory = PhxImageDirectory(module->Base, PhxDirectoryLoadConfig);
	if (directory == NULL || directory->Size < 0x60)
		return;
	const BYTE* config = module->Base + directory->VirtualAddress;
	if (*(const DWORD*)config < 0x60)
		return;
	ULONGLONG* cookie = *(ULONGLONG**)(config + 0x58);
	if ((BYTE*)cookie < module->Base || (BYTE*)cookie + 8 > module->Base + module->Size || *cookie != PhxDefaultCookie)
		return;
	ULONGLONG value = (__rdtsc() ^ (ULONGLONG)module->Base ^ ((ULONGLONG)GetCurrentThreadId() << 20)) & 0x0000FFFFFFFFFFFFull;
	*cookie = value == PhxDefaultCookie || value == 0 ? PhxDefaultCookie + 1 : value;
}

static void PhxAllocateTlsBlock(PhxThreadRecord* thread, PhxModule* module)
{
	const IMAGE_TLS_DIRECTORY64* tls = module->Tls;
	size_t imageSize = (size_t)(tls->EndAddressOfRawData - tls->StartAddressOfRawData);
	size_t size = imageSize + tls->SizeOfZeroFill;
	DWORD alignCode = (tls->Characteristics >> 20) & 0xF;
	size_t alignment = alignCode > 4 ? (size_t)1 << (alignCode - 1) : 16;
	BYTE* allocation = (BYTE*)malloc(size + alignment);
	BYTE* block = (BYTE*)(((ULONG_PTR)allocation + alignment - 1) & ~(ULONG_PTR)(alignment - 1));
	memcpy(block, (const void*)tls->StartAddressOfRawData, imageSize);
	memset(block + imageSize, 0, tls->SizeOfZeroFill);
	thread->Allocations[module->TlsIndex] = allocation;
	thread->Vector[module->TlsIndex] = block;
}

// A module with TLS gets the next index and a block in every thread there already is
static void PhxRegisterTls(PhxModule* module)
{
	const PhxDataDirectory* directory = PhxImageDirectory(module->Base, PhxDirectoryTls);
	if (directory == NULL || s_tlsCount >= PhxMaxTlsModules)
		return;
	module->Tls = (const IMAGE_TLS_DIRECTORY64*)(module->Base + directory->VirtualAddress);
	PhxLockAcquire(&s_threadLock);
	module->TlsIndex = s_tlsCount;
	s_tlsOwners[s_tlsCount++] = module;
	for (PhxThreadRecord* thread = s_threads; thread != NULL; thread = thread->Next)
		PhxAllocateTlsBlock(thread, module);
	PhxLockRelease(&s_threadLock);
	if (module->Tls->AddressOfIndex != 0)
		*(DWORD*)module->Tls->AddressOfIndex = module->TlsIndex;
}

// The entry in the lists behind PEB.Ldr, which debuggers, runtimes and a few programs walk themselves
static void PhxLinkLoaderEntry(BYTE* entry, BYTE* base, SIZE_T size, PVOID entryPoint, const wchar_t* path, const wchar_t* name)
{
	typedef struct PhxListEntry { struct PhxListEntry* Flink; struct PhxListEntry* Blink; } PhxListEntry;
	for (int list = 0; list < 3; list++)
	{
		PhxListEntry* head = (PhxListEntry*)(s_loaderData + 0x10 + list * 0x10);
		PhxListEntry* link = (PhxListEntry*)(entry + list * 0x10);
		link->Flink = head;
		link->Blink = head->Blink;
		head->Blink->Flink = link;
		head->Blink = link;
	}
	*(PVOID*)(entry + 0x30) = base;
	*(PVOID*)(entry + 0x38) = entryPoint;
	*(DWORD*)(entry + 0x40) = (DWORD)size;
	const wchar_t* strings[2] = { path, name };
	for (int i = 0; i < 2; i++)
	{
		BYTE* unicodeString = entry + 0x48 + i * 0x10;
		size_t length = wcslen(strings[i]);
		*(WORD*)unicodeString = (WORD)(length * sizeof(wchar_t));
		*(WORD*)(unicodeString + 2) = (WORD)((length + 1) * sizeof(wchar_t));
		*(const wchar_t**)(unicodeString + 8) = strings[i];
	}
}

static void PhxAddModule(PhxModule* module)
{
	const wchar_t* slash = wcsrchr(module->Path, '\\');
	module->Name = slash != NULL ? slash + 1 : module->Path;
	const PhxDataDirectory* exceptions = PhxImageDirectory(module->Base, PhxDirectoryException);
	if (exceptions != NULL)
	{
		module->Functions = (const RUNTIME_FUNCTION*)(module->Base + exceptions->VirtualAddress);
		module->FunctionCount = exceptions->Size / sizeof(RUNTIME_FUNCTION);
	}
	module->References = 1;
	s_modules[s_moduleCount] = module;
	_InterlockedIncrement(&s_moduleCount);
}

static BOOL PhxResolveImports(PhxModule* module)
{
	const PhxDataDirectory* directory = PhxImageDirectory(module->Base, PhxDirectoryImport);
	if (directory == NULL)
		return TRUE;
	wchar_t importerDirectory[MAX_PATH];
	PhxWideCopy(importerDirectory, module->Path, MAX_PATH);
	wchar_t* slash = wcsrchr(importerDirectory, '\\');
	if (slash != NULL)
		*slash = 0;
	int missing = 0;
	for (const PhxImportDescriptor* descriptor = (const PhxImportDescriptor*)(module->Base + directory->VirtualAddress); descriptor->Name != 0; descriptor++)
	{
		const char* dll = (const char*)(module->Base + descriptor->Name);
		wchar_t wideName[MAX_PATH];
		size_t nameLength = 0;
		for (; dll[nameLength] != 0 && nameLength < MAX_PATH - 1; nameLength++)
			wideName[nameLength] = (wchar_t)(BYTE)dll[nameLength];
		wideName[nameLength] = 0;
		PhxModule* provider = PhxLoadModule(wideName, importerDirectory, TRUE);
		if (provider == NULL)
			PhxLoaderLog("winhost: %ls needs %s, which is not on the disk", module->Name, dll);
		const ULONGLONG* lookup = (const ULONGLONG*)(module->Base + (descriptor->OriginalFirstThunk != 0 ? descriptor->OriginalFirstThunk : descriptor->FirstThunk));
		PVOID* table = (PVOID*)(module->Base + descriptor->FirstThunk);
		for (; *lookup != 0; lookup++, table++)
		{
			BOOL byOrdinal = (*lookup >> 63) != 0;
			const char* name = byOrdinal ? NULL : (const char*)(module->Base + (DWORD)*lookup + 2);
			DWORD ordinal = byOrdinal ? (DWORD)(*lookup & 0xFFFF) : 0;
			PVOID address = NULL;
			if (provider == &s_hostModule)
			{
				if (byOrdinal)
					name = PhxOrdinalName(dll, ordinal);
				address = name != NULL ? PhxFindBuiltin(dll, name) : NULL;
			}
			else if (provider != NULL)
			{
				address = PhxFindExportIn(provider, name, ordinal, 0);
			}
			if (address == NULL)
			{
				if (provider != NULL && name != NULL)
					PhxLoaderLog("winhost: %ls imports %s!%s, which is not implemented", module->Name, dll, name);
				else if (provider != NULL)
					PhxLoaderLog("winhost: %ls imports %s!#%u, which is not implemented", module->Name, dll, ordinal);
				address = PhxMakeStub(dll, name, ordinal);
				missing++;
			}
			*table = address;
		}
	}
	return TRUE;
}

// Maps the image at its preferred base, or anywhere when that is taken and it can be relocated, a section at a time straight from the file
static PhxModule* PhxMapImage(const wchar_t* path, BOOL resolve)
{
	char alloyPath[MAX_PATH];
	int pathLength = PhxPathToAlloy(path, alloyPath, sizeof(alloyPath));
	LONG64 file = pathLength <= 0 ? -1 : PhxSyscall4(PhxSysOpenFile, alloyPath, pathLength, PhxFileRead, PhxOpenExisting);
	if (file <= 0)
		return NULL;
	BYTE* start = (BYTE*)malloc(0x1000);
	LONG64 startLength = PhxReadAt(file, 0, start, 0x1000);
	const PhxNtHeaders* headers = startLength >= 0x200 ? PhxImageHeaders(start) : NULL;
	if (headers == NULL || (const BYTE*)headers + sizeof(PhxNtHeaders) > start + startLength || headers->Machine != PhxMachineAmd64 || headers->SizeOfImage == 0)
	{
		free(start);
		PhxSyscall1(PhxSysCloseHandle, file);
		return NULL;
	}
	SIZE_T size = headers->SizeOfImage;
	ULONGLONG preferred = headers->ImageBase;
	BOOL relocatable = (headers->Characteristics & PhxFileRelocsStripped) == 0;
	DWORD headerSize = headers->SizeOfHeaders;
	free(start);

	BYTE* base = (BYTE*)VirtualAlloc((PVOID)preferred, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (base == NULL && relocatable)
		base = (BYTE*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (base == NULL || headerSize > size || PhxReadAt(file, 0, base, headerSize) != (LONG64)headerSize)
	{
		PhxLoaderLog("winhost: no room for %ls at %p (%u KB)", path, (PVOID)preferred, (DWORD)(size / 1024));
		PhxSyscall1(PhxSysCloseHandle, file);
		return NULL;
	}
	headers = PhxImageHeaders(base);
	const PhxSectionHeader* sections = (const PhxSectionHeader*)((const BYTE*)&headers->Magic + headers->SizeOfOptionalHeader);
	BOOL loaded = TRUE;
	for (WORD i = 0; i < headers->NumberOfSections && loaded; i++)
	{
		DWORD rawSize = sections[i].SizeOfRawData;
		if (sections[i].VirtualSize != 0 && sections[i].VirtualSize < rawSize)
			rawSize = sections[i].VirtualSize;
		if (rawSize == 0 || sections[i].PointerToRawData == 0)
			continue;
		loaded = (SIZE_T)sections[i].VirtualAddress + rawSize <= size && PhxReadAt(file, sections[i].PointerToRawData, base + sections[i].VirtualAddress, rawSize) == (LONG64)rawSize;
	}
	PhxSyscall1(PhxSysCloseHandle, file);
	if (!loaded || !PhxRelocate(base, size, preferred))
	{
		PhxLoaderLog("winhost: %ls is not a loadable image", path);
		VirtualFree(base, 0, MEM_RELEASE);
		return NULL;
	}

	PhxModule* module = (PhxModule*)calloc(1, sizeof(PhxModule));
	module->Base = base;
	module->Size = size;
	module->IsDll = (headers->Characteristics & PhxFileDll) != 0;
	module->EntryPoint = headers->AddressOfEntryPoint != 0 ? base + headers->AddressOfEntryPoint : NULL;
	PhxWideCopy(module->Path, path, MAX_PATH);
	PhxAddModule(module);
	PhxLinkLoaderEntry(module->LoaderEntry, base, size, module->EntryPoint, module->Path, module->Name);
	if (resolve)
	{
		PhxResolveImports(module);
		PhxInitializeCookie(module);
		PhxProtectSections(base);
		PhxRegisterTls(module);
		s_initOrder[s_initCount++] = module;
	}
	return module;
}

static BOOL PhxFileExists(const wchar_t* path)
{
	char alloyPath[MAX_PATH];
	int length = PhxPathToAlloy(path, alloyPath, sizeof(alloyPath));
	LONG64 file = length <= 0 ? -1 : PhxSyscall4(PhxSysOpenFile, alloyPath, length, PhxFileRead, PhxOpenExisting);
	if (file <= 0)
		return FALSE;
	PhxSyscall1(PhxSysCloseHandle, file);
	return TRUE;
}

// A DLL by name: one already loaded, the host for a system name, a file beside the importer, the program or in System32, then the host for the names it stands in for
PhxModule* PhxLoadModule(const wchar_t* name, const wchar_t* directory, BOOL staticLoad)
{
	(void)staticLoad;
	wchar_t fileName[MAX_PATH];
	PhxWideCopy(fileName, name, MAX_PATH - 5);
	const wchar_t* lastSlash = NULL;
	const wchar_t* lastDot = NULL;
	for (const wchar_t* at = fileName; *at != 0; at++)
	{
		if (*at == '\\' || *at == '/')
			lastSlash = at;
		else if (*at == '.')
			lastDot = at;
	}
	if (lastDot == NULL || (lastSlash != NULL && lastDot < lastSlash))
		wcscat(fileName, L".dll");

	EnterCriticalSection(&s_loaderLock);
	PhxModule* module = PhxFindLoaded(fileName);
	if (module == NULL && (PhxIsApiSet(fileName) || PhxInList(fileName, s_coreNames, sizeof(s_coreNames) / sizeof(s_coreNames[0]))))
		module = &s_hostModule;
	if (module == NULL && lastSlash != NULL)
	{
		wchar_t full[MAX_PATH];
		if (PhxFullPath(fileName, full, MAX_PATH) > 0)
			module = PhxMapImage(full, TRUE);
	}
	else if (module == NULL)
	{
		const wchar_t* directories[3] = { directory, g_host.ProgramDirectory, L"C:\\Windows\\System32" };
		for (int i = 0; i < 3 && module == NULL; i++)
		{
			wchar_t candidate[MAX_PATH];
			if (directories[i] == NULL || directories[i][0] == 0 || wcslen(directories[i]) + wcslen(fileName) + 2 > MAX_PATH)
				continue;
			PhxWideCopy(candidate, directories[i], MAX_PATH);
			wcscat(candidate, L"\\");
			wcscat(candidate, fileName);
			if (PhxFileExists(candidate))
				module = PhxMapImage(candidate, TRUE);
		}
		if (module == NULL && PhxInList(fileName, s_builtinNames, sizeof(s_builtinNames) / sizeof(s_builtinNames[0])))
			module = &s_hostModule;
	}
	LeaveCriticalSection(&s_loaderLock);
	return module;
}

static void PhxRunTlsCallbacks(PhxModule* module, DWORD reason)
{
	if (module->Tls == NULL)
		return;
	for (PIMAGE_TLS_CALLBACK* callback = (PIMAGE_TLS_CALLBACK*)module->Tls->AddressOfCallBacks; callback != NULL && *callback != NULL; callback++)
		(*callback)(module->Base, reason, NULL);
}

// Process attach runs once per module, dependencies first; thread attach and detach reach every module that has been attached
void PhxRunModuleEntries(DWORD reason)
{
	EnterCriticalSection(&s_loaderLock);
	if (reason == DLL_PROCESS_ATTACH || reason == DLL_THREAD_ATTACH)
	{
		for (LONG i = 0; i < s_initCount; i++)
		{
			PhxModule* module = s_initOrder[i];
			if ((reason == DLL_PROCESS_ATTACH) == module->Attached)
				continue;
			module->Attached = TRUE;
			PhxRunTlsCallbacks(module, reason);
			if (module->IsDll && module->EntryPoint != NULL && !((PhxDllMain)module->EntryPoint)(module->Base, reason, (PVOID)1) && reason == DLL_PROCESS_ATTACH)
				PhxLoaderLog("winhost: %ls failed to initialize", module->Name);
		}
	}
	else
	{
		for (LONG i = s_initCount - 1; i >= 0; i--)
		{
			PhxModule* module = s_initOrder[i];
			if (!module->Attached)
				continue;
			if (module->IsDll && module->EntryPoint != NULL)
				((PhxDllMain)module->EntryPoint)(module->Base, reason, reason == DLL_PROCESS_DETACH ? (PVOID)1 : NULL);
			PhxRunTlsCallbacks(module, reason);
		}
	}
	LeaveCriticalSection(&s_loaderLock);
}

// Every thread gets the vector, with the host's own block (the layer's, index 0) and a block for each module's TLS
void PhxAttachThreadModules(PhxTeb* teb)
{
	PhxThreadRecord* thread = (PhxThreadRecord*)calloc(1, sizeof(PhxThreadRecord));
	thread->Teb = teb;
	thread->Vector[0] = teb->TlsArray[0];
	PhxLockAcquire(&s_threadLock);
	for (DWORD index = 1; index < s_tlsCount; index++)
		PhxAllocateTlsBlock(thread, s_tlsOwners[index]);
	thread->Next = s_threads;
	s_threads = thread;
	PhxLockRelease(&s_threadLock);
	*(PhxThreadRecord**)((BYTE*)teb + PhxThreadRecordOffset) = thread;
	teb->ThreadLocalStoragePointer = thread->Vector;
}

void PhxDetachThreadModules(PhxTeb* teb)
{
	PhxThreadRecord* thread = *(PhxThreadRecord**)((BYTE*)teb + PhxThreadRecordOffset);
	if (thread == NULL)
		return;
	PhxLockAcquire(&s_threadLock);
	for (PhxThreadRecord** link = &s_threads; *link != NULL; link = &(*link)->Next)
	{
		if (*link == thread)
		{
			*link = thread->Next;
			break;
		}
	}
	PhxLockRelease(&s_threadLock);
	teb->ThreadLocalStoragePointer = teb->TlsArray;
	*(PhxThreadRecord**)((BYTE*)teb + PhxThreadRecordOffset) = NULL;
	for (DWORD index = 1; index < PhxMaxTlsModules; index++)
		free(thread->Allocations[index]);
	free(thread);
}

// The host's own image is module 0 under kernel32's name; the lists behind PEB.Ldr start again, since the program must come first in them
void PhxInitializeModules(void)
{
	InitializeCriticalSection(&s_loaderLock);
	for (int list = 0; list < 3; list++)
	{
		PVOID* head = (PVOID*)(s_loaderData + 0x10 + list * 0x10);
		head[0] = head;
		head[1] = head;
	}
	*(DWORD*)s_loaderData = sizeof(s_loaderData);
	s_loaderData[4] = TRUE;
	*(PVOID*)((BYTE*)g_phx.Peb + 0x18) = s_loaderData;

	s_hostModule.Base = g_phx.ImageBase;
	s_hostModule.Size = g_phx.ImageSize;
	s_hostModule.IsDll = TRUE;
	s_hostModule.Attached = TRUE;
	PhxWideCopy(s_hostModule.Path, L"C:\\Windows\\System32\\kernel32.dll", MAX_PATH);
	PhxAddModule(&s_hostModule);
	PhxAttachThreadModules(PhxCurrentTeb());
}

// The program itself: mapped and linked first so it heads the module lists, then the three names the system DLLs are looked up by, all of them the host
PhxModule* PhxLoadProgram(const wchar_t* path)
{
	static BYTE s_systemEntries[3][0x120];
	static const wchar_t* const s_systemPaths[3] = { L"C:\\Windows\\System32\\ntdll.dll", L"C:\\Windows\\System32\\KERNEL32.DLL", L"C:\\Windows\\System32\\KERNELBASE.dll" };
	EnterCriticalSection(&s_loaderLock);
	PhxModule* program = PhxMapImage(path, FALSE);
	if (program != NULL)
	{
		g_host.Program = program;
		*(PVOID*)((BYTE*)g_phx.Peb + 0x10) = program->Base;
		for (int i = 0; i < 3; i++)
			PhxLinkLoaderEntry(s_systemEntries[i], s_hostModule.Base, s_hostModule.Size, NULL, s_systemPaths[i], wcsrchr(s_systemPaths[i], '\\') + 1);
		PhxResolveImports(program);
		PhxInitializeCookie(program);
		PhxProtectSections(program->Base);
		PhxRegisterTls(program);
		s_initOrder[s_initCount++] = program;
	}
	LeaveCriticalSection(&s_loaderLock);
	return program;
}

HMODULE GetModuleHandleW(const wchar_t* name)
{
	PhxModule* module = NULL;
	if (name == NULL)
		module = g_host.Program;
	else if ((module = PhxFindLoaded(name)) == NULL && (PhxIsApiSet(name) || PhxInList(name, s_builtinNames, sizeof(s_builtinNames) / sizeof(s_builtinNames[0]))))
		module = &s_hostModule;
	if (module == NULL)
	{
		SetLastError(ERROR_MOD_NOT_FOUND);
		return NULL;
	}
	return (HMODULE)module->Base;
}

PHXAPI HMODULE GetModuleHandleA(const char* name)
{
	if (name == NULL)
		return GetModuleHandleW(NULL);
	wchar_t* wide = PhxWideFromAnsi(name);
	HMODULE module = GetModuleHandleW(wide);
	free(wide);
	return module;
}

BOOL GetModuleHandleExW(DWORD flags, const wchar_t* name, HMODULE* module)
{
	if ((flags & 4) != 0)
	{
		PhxModule* found = PhxFindModuleByAddress(name);
		*module = found != NULL ? (HMODULE)found->Base : NULL;
	}
	else
	{
		*module = GetModuleHandleW(name);
	}
	if (*module == NULL)
	{
		SetLastError(ERROR_MOD_NOT_FOUND);
		return FALSE;
	}
	return TRUE;
}

PHXAPI BOOL GetModuleHandleExA(DWORD flags, const char* name, HMODULE* module)
{
	if ((flags & 4) != 0 || name == NULL)
		return GetModuleHandleExW(flags, (const wchar_t*)name, module);
	wchar_t* wide = PhxWideFromAnsi(name);
	BOOL found = GetModuleHandleExW(flags, wide, module);
	free(wide);
	return found;
}

HMODULE LoadLibraryExW(const wchar_t* name, HANDLE file, DWORD flags)
{
	(void)file;
	if (name == NULL || name[0] == 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	if ((flags & 0x62) != 0)
		return PhxLoadDataFile(name, flags);
	wchar_t directory[MAX_PATH];
	PhxCurrentDirectory(directory, MAX_PATH);
	PhxModule* module = PhxLoadModule(name, directory, FALSE);
	if (module == NULL)
	{
		SetLastError(ERROR_MOD_NOT_FOUND);
		return NULL;
	}
	PhxRunModuleEntries(DLL_PROCESS_ATTACH);
	return (HMODULE)module->Base;
}

PHXAPI HMODULE LoadLibraryW(const wchar_t* name)
{
	return LoadLibraryExW(name, NULL, 0);
}

PHXAPI HMODULE LoadLibraryExA(const char* name, HANDLE file, DWORD flags)
{
	if (name == NULL)
		return LoadLibraryExW(NULL, file, flags);
	wchar_t* wide = PhxWideFromAnsi(name);
	HMODULE module = LoadLibraryExW(wide, file, flags);
	free(wide);
	return module;
}

PHXAPI HMODULE LoadLibraryA(const char* name)
{
	return LoadLibraryExA(name, NULL, 0);
}

// No module is ever unmapped: code that outlives its last FreeLibrary is a common bug, and the address space is not short. A file loaded for its data is let go, the low bits of its handle saying it is one
BOOL FreeLibrary(HMODULE module)
{
	return ((ULONG_PTR)module & 3) != 0 ? PhxFreeDataFile(module) : TRUE;
}

PHXAPI BOOL DisableThreadLibraryCalls(HMODULE module)
{
	(void)module;
	return TRUE;
}

PVOID GetProcAddress(HMODULE handle, const char* name)
{
	PhxModule* module = PhxFindModuleByHandle(handle);
	PVOID address = NULL;
	BOOL byOrdinal = (ULONG_PTR)name <= 0xFFFF;
	if (module == &s_hostModule)
		address = byOrdinal ? NULL : PhxFindExportIn(module, name, 0, 0);
	else if (module != NULL)
		address = PhxFindExportIn(module, byOrdinal ? NULL : name, byOrdinal ? (DWORD)(ULONG_PTR)name : 0, 0);
	if (address == NULL)
		SetLastError(module == NULL ? ERROR_MOD_NOT_FOUND : ERROR_PROC_NOT_FOUND);
	return address;
}

DWORD GetModuleFileNameW(HMODULE handle, wchar_t* buffer, DWORD size)
{
	PhxModule* module = PhxFindModuleByHandle(handle);
	if (module == NULL || size == 0)
	{
		SetLastError(module == NULL ? ERROR_MOD_NOT_FOUND : ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	size_t length = wcslen(module->Path);
	if (length >= size)
	{
		memcpy(buffer, module->Path, (size - 1) * sizeof(wchar_t));
		buffer[size - 1] = 0;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return size;
	}
	memcpy(buffer, module->Path, (length + 1) * sizeof(wchar_t));
	return (DWORD)length;
}

PHXAPI DWORD GetModuleFileNameA(HMODULE handle, char* buffer, DWORD size)
{
	wchar_t wide[MAX_PATH];
	DWORD length = GetModuleFileNameW(handle, wide, MAX_PATH);
	if (length == 0 || size == 0)
		return 0;
	DWORD copied = 0;
	for (; copied < length && copied < size - 1; copied++)
		buffer[copied] = (char)wide[copied];
	buffer[copied] = 0;
	if (copied < length)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return size;
	}
	return copied;
}

// The unwinder's lookups, over every module's exception directory rather than the one image's
RUNTIME_FUNCTION* RtlLookupFunctionEntry(DWORD64 pc, DWORD64* imageBase, PVOID historyTable)
{
	(void)historyTable;
	PhxModule* module = PhxFindModuleByAddress((const void*)pc);
	if (module == NULL)
		return PhxLookupDynamicFunction(pc, imageBase);
	if (module->Functions == NULL)
		return NULL;
	*imageBase = (DWORD64)module->Base;
	DWORD rva = (DWORD)(pc - (DWORD64)module->Base);
	DWORD low = 0;
	DWORD high = module->FunctionCount;
	while (low < high)
	{
		DWORD middle = low + (high - low) / 2;
		const RUNTIME_FUNCTION* function = &module->Functions[middle];
		if (rva < function->BeginAddress)
			high = middle;
		else if (rva >= function->EndAddress)
			low = middle + 1;
		else
			return (RUNTIME_FUNCTION*)function;
	}
	return NULL;
}

PVOID RtlPcToFileHeader(PVOID pc, PVOID* base)
{
	PhxModule* module = PhxFindModuleByAddress(pc);
	*base = module != NULL ? module->Base : NULL;
	return *base;
}

// What a delay-loaded import describes itself with, as Windows' own programs are built: the DLL's name, where its handle is kept, and the address and name tables the import's slot is one of
typedef struct
{
	DWORD Attributes;
	DWORD NameRva;
	DWORD HandleRva;
	DWORD AddressTableRva;
	DWORD NameTableRva;
	DWORD BoundTableRva;
	DWORD UnloadTableRva;
	DWORD TimeStamp;
} PhxDelayDescriptor;

static ULONG_PTR PhxDelayFailed(void)
{
	SetLastError(ERROR_PROC_NOT_FOUND);
	return 0;
}

PHXAPI PVOID DelayLoadFailureHook(const char* dllName, const char* procedure)
{
	PhxLoaderLog("winhost: delay-loaded %s!%s is not implemented", dllName, (ULONG_PTR)procedure > 0xFFFF ? procedure : "(by ordinal)");
	return (PVOID)PhxDelayFailed;
}

// An import left for its first call: the DLL is loaded then, the function found by the name or ordinal its slot has, and the slot filled so that later calls go straight there; one that cannot be found gets a function that fails
PHXAPI PVOID ResolveDelayLoadedAPI(PVOID parentBase, const PhxDelayDescriptor* descriptor, PVOID failureDllHook, PVOID failureSystemHook, PVOID* slot, ULONG flags)
{
	BYTE* base = (BYTE*)parentBase;
	const char* dllName = (const char*)(base + descriptor->NameRva);
	size_t index = (size_t)(slot - (PVOID*)(base + descriptor->AddressTableRva));
	ULONG64 entry = ((const ULONG64*)(base + descriptor->NameTableRva))[index];
	const char* procedure = (entry >> 63) != 0 ? (const char*)(ULONG_PTR)(entry & 0xFFFF) : (const char*)(base + (DWORD)entry + 2);
	HMODULE module = LoadLibraryA(dllName);
	const char* known = (ULONG_PTR)procedure <= 0xFFFF && PhxFindModuleByHandle(module) == &s_hostModule ? PhxOrdinalName(dllName, (DWORD)(ULONG_PTR)procedure) : NULL;
	PVOID address = module != NULL ? GetProcAddress(module, known != NULL ? known : procedure) : NULL;
	DWORD old;
	(void)failureDllHook;
	(void)failureSystemHook;
	(void)flags;
	if (address == NULL)
		address = DelayLoadFailureHook(dllName, procedure);
	else if (descriptor->HandleRva != 0 && VirtualProtect(base + descriptor->HandleRva, sizeof(HMODULE), PAGE_READWRITE, &old))
	{
		*(HMODULE*)(base + descriptor->HandleRva) = module;
		VirtualProtect(base + descriptor->HandleRva, sizeof(HMODULE), old, &old);
	}
	if (VirtualProtect(slot, sizeof(PVOID), PAGE_READWRITE, &old))
	{
		*slot = address;
		VirtualProtect(slot, sizeof(PVOID), old, &old);
	}
	return address;
}
