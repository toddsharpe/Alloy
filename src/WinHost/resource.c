// Resources: the tree in an image's .rsrc section by type, name and language, read from a loaded module, from a file a program opened only for its data, or from the language file Windows keeps beside a program (en-US\name.exe.mui), which is where its own tools have their text; string tables, message tables and version blocks are read out of it
#include "host.h"
#include "crt.h"

#define RT_STRING 6
#define RT_MESSAGETABLE 11
#define RT_VERSION 16
#define GENERIC_READ 0x80000000
#define FILE_SHARE_READ 1
#define OPEN_EXISTING 3
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_BAD_EXE_FORMAT 193
#define ERROR_MR_MID_NOT_FOUND 317
#define ERROR_RESOURCE_DATA_NOT_FOUND 1812
#define ERROR_RESOURCE_TYPE_NOT_FOUND 1813
#define ERROR_RESOURCE_NAME_NOT_FOUND 1814
#define ERROR_RESOURCE_LANG_NOT_FOUND 1815
#define ERROR_RESOURCE_ENUM_USER_STOP 15106
#define LOAD_LIBRARY_AS_DATAFILE 0x2
#define LOAD_LIBRARY_AS_IMAGE_RESOURCE 0x20
#define RESOURCE_ENUM_LN 1
#define RESOURCE_ENUM_MUI 2
#define CP_ACP 0
#define PhxEnglish 0x0409
#define PhxDirectoryFlag 0x80000000
#define PhxNameLimit 256

PHXAPI HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
BOOL GetFileSizeEx(HANDLE file, LONGLONG* size);
PHXAPI DWORD SearchPathW(const wchar_t* path, const wchar_t* file, const wchar_t* extension, DWORD size, wchar_t* buffer, wchar_t** filePart);
PHXAPI WORD GetThreadUILanguage(void);
PHXAPI int GetUserDefaultLocaleName(wchar_t* name, int size);
PHXAPI int _wcsnicmp(const wchar_t* left, const wchar_t* right, size_t count);

typedef struct
{
	DWORD Characteristics;
	DWORD TimeDateStamp;
	WORD Version[2];
	WORD NamedCount;
	WORD IdCount;
} PhxResourceDirectory;

typedef struct
{
	DWORD Name;
	DWORD Offset;
} PhxResourceEntry;

typedef struct
{
	DWORD OffsetToData;
	DWORD Size;
	DWORD CodePage;
	DWORD Reserved;
} PhxResourceData;

// One place resources are read from: a loaded module, or a file read in for its data, either as it lies on disk (Raw) or laid out as an image would be
typedef struct PhxResourceSource
{
	struct PhxResourceSource* Next;
	HMODULE Handle;
	BYTE* Memory;
	SIZE_T Size;
	BOOL Raw;
	BOOL Owned;
	const BYTE* Root;
	DWORD RootSize;
	struct PhxResourceSource* Language;
	BOOL LanguageSought;
	wchar_t Path[MAX_PATH];
} PhxResourceSource;

typedef BOOL (*PhxEnumTypeW)(HMODULE module, wchar_t* type, LONG_PTR parameter);
typedef BOOL (*PhxEnumNameW)(HMODULE module, const wchar_t* type, wchar_t* name, LONG_PTR parameter);
typedef BOOL (*PhxEnumLanguageW)(HMODULE module, const wchar_t* type, const wchar_t* name, WORD language, LONG_PTR parameter);
typedef BOOL (*PhxEnumTypeA)(HMODULE module, char* type, LONG_PTR parameter);
typedef BOOL (*PhxEnumNameA)(HMODULE module, const char* type, char* name, LONG_PTR parameter);
typedef BOOL (*PhxEnumLanguageA)(HMODULE module, const char* type, const char* name, WORD language, LONG_PTR parameter);

static CRITICAL_SECTION s_resourceLock;
static PhxResourceSource* s_sources;

void PhxInitializeResources(void)
{
	InitializeCriticalSection(&s_resourceLock);
}

static BOOL PhxIsNumber(const void* name)
{
	return ((ULONG_PTR)name >> 16) == 0;
}

// Where a relative address is in a source: that far from the start of an image, and through the section table in a file read as it lies on disk
static const BYTE* PhxResourceAt(const PhxResourceSource* source, DWORD rva, DWORD size)
{
	if (!source->Raw)
		return (SIZE_T)rva + size <= source->Size ? source->Memory + rva : NULL;
	DWORD pe = *(const DWORD*)(source->Memory + 0x3C);
	WORD count = *(const WORD*)(source->Memory + pe + 6);
	const PhxSectionHeader* sections = (const PhxSectionHeader*)(source->Memory + pe + 24 + *(const WORD*)(source->Memory + pe + 20));
	for (WORD i = 0; i < count; i++)
	{
		if (rva < sections[i].VirtualAddress || rva - sections[i].VirtualAddress >= sections[i].SizeOfRawData)
			continue;
		SIZE_T offset = (SIZE_T)sections[i].PointerToRawData + (rva - sections[i].VirtualAddress);
		return offset + size <= source->Size ? source->Memory + offset : NULL;
	}
	return NULL;
}

// Checks that the memory is a PE image of either width with its section table inside it, and finds the resource directory; FALSE is not an image at all
static BOOL PhxAdoptImage(PhxResourceSource* source)
{
	const BYTE* memory = source->Memory;
	SIZE_T size = source->Size;
	if (size < 0x40 || *(const WORD*)memory != PhxDosMagic)
		return FALSE;
	DWORD pe = *(const DWORD*)(memory + 0x3C);
	if ((SIZE_T)pe + 24 + 96 > size || *(const DWORD*)(memory + pe) != PhxNtSignature)
		return FALSE;
	WORD sectionCount = *(const WORD*)(memory + pe + 6);
	WORD optionalSize = *(const WORD*)(memory + pe + 20);
	SIZE_T directories = (SIZE_T)pe + 24 + (*(const WORD*)(memory + pe + 24) == PhxOptionalMagic64 ? 112 : 96);
	if ((SIZE_T)pe + 24 + optionalSize + (SIZE_T)sectionCount * sizeof(PhxSectionHeader) > size || directories + 24 > size)
		return FALSE;
	DWORD rva = *(const DWORD*)(memory + directories + 16);
	DWORD length = *(const DWORD*)(memory + directories + 20);
	if (*(const DWORD*)(memory + directories - 4) < 3 || rva == 0 || length < sizeof(PhxResourceDirectory))
		return TRUE;
	source->Root = PhxResourceAt(source, rva, length);
	source->RootSize = source->Root != NULL ? length : 0;
	return TRUE;
}

static void PhxLinkSource(PhxResourceSource* source)
{
	source->Next = s_sources;
	s_sources = source;
}

static void PhxUnlinkSource(PhxResourceSource* source)
{
	PhxResourceSource** link = &s_sources;
	while (*link != NULL && *link != source)
		link = &(*link)->Next;
	if (*link != NULL)
		*link = source->Next;
	if (source->Owned)
		VirtualFree(source->Memory, 0, MEM_RELEASE);
	free(source);
}

// A file read in for its resources; the handle a program gets is its address with a low bit set, 1 for the file as it lies and 2 for an image's layout, which is how Windows marks them too. As it lies, any file will do, one that is no image simply having no resources
static PhxResourceSource* PhxReadSource(const wchar_t* path, BOOL raw)
{
	HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return NULL;
	LONGLONG length = 0;
	BYTE* memory = NULL;
	if (GetFileSizeEx(file, &length) && length > 0 && length < 0x40000000)
		memory = (BYTE*)VirtualAlloc(NULL, (SIZE_T)length, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	DWORD done = 0;
	for (DWORD read = 1; memory != NULL && done < (DWORD)length && read != 0; done += read)
	{
		if (!ReadFile(file, memory + done, (DWORD)length - done, &read, NULL))
			break;
	}
	CloseHandle(file);
	PhxResourceSource* source = (PhxResourceSource*)calloc(1, sizeof(PhxResourceSource));
	source->Memory = memory;
	source->Size = (SIZE_T)length;
	source->Raw = TRUE;
	source->Owned = TRUE;
	if (memory == NULL || done != (DWORD)length || (!PhxAdoptImage(source) && !raw))
	{
		if (memory != NULL)
			VirtualFree(memory, 0, MEM_RELEASE);
		free(source);
		SetLastError(ERROR_BAD_EXE_FORMAT);
		return NULL;
	}
	if (!raw)
	{
		DWORD pe = *(const DWORD*)(memory + 0x3C);
		DWORD imageSize = *(const DWORD*)(memory + pe + 24 + 56);
		DWORD headerSize = *(const DWORD*)(memory + pe + 24 + 60);
		const PhxSectionHeader* sections = (const PhxSectionHeader*)(memory + pe + 24 + *(const WORD*)(memory + pe + 20));
		BYTE* image = imageSize >= headerSize && headerSize <= source->Size ? (BYTE*)VirtualAlloc(NULL, imageSize, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) : NULL;
		BOOL laid = image != NULL;
		if (laid)
			memcpy(image, memory, headerSize);
		for (WORD i = 0; laid && i < *(const WORD*)(memory + pe + 6); i++)
		{
			DWORD count = sections[i].VirtualSize != 0 && sections[i].VirtualSize < sections[i].SizeOfRawData ? sections[i].VirtualSize : sections[i].SizeOfRawData;
			if (count == 0 || sections[i].PointerToRawData == 0)
				continue;
			laid = (SIZE_T)sections[i].VirtualAddress + count <= imageSize && (SIZE_T)sections[i].PointerToRawData + count <= source->Size;
			if (laid)
				memcpy(image + sections[i].VirtualAddress, memory + sections[i].PointerToRawData, count);
		}
		VirtualFree(memory, 0, MEM_RELEASE);
		if (!laid)
		{
			if (image != NULL)
				VirtualFree(image, 0, MEM_RELEASE);
			free(source);
			SetLastError(ERROR_BAD_EXE_FORMAT);
			return NULL;
		}
		source->Memory = image;
		source->Size = imageSize;
		source->Raw = FALSE;
		source->Root = NULL;
		source->RootSize = 0;
		PhxAdoptImage(source);
	}
	source->Handle = (HMODULE)((ULONG_PTR)source->Memory | (raw ? 1 : 2));
	PhxWideCopy(source->Path, path, MAX_PATH);
	return source;
}

// What LoadLibraryEx gives for a file wanted only for its data: nothing in it runs and none of its imports are looked at
HMODULE PhxLoadDataFile(const wchar_t* name, DWORD flags)
{
	wchar_t path[MAX_PATH];
	BOOL hasDirectory = FALSE;
	for (const wchar_t* at = name; *at != 0; at++)
		hasDirectory = hasDirectory || *at == '\\' || *at == '/' || *at == ':';
	DWORD found = hasDirectory ? (DWORD)PhxFullPath(name, path, MAX_PATH) : SearchPathW(NULL, name, L".dll", MAX_PATH, path, NULL);
	if (found == 0 || found >= MAX_PATH)
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return NULL;
	}
	PhxResourceSource* source = PhxReadSource(path, (flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE) == 0);
	if (source == NULL)
		return NULL;
	EnterCriticalSection(&s_resourceLock);
	PhxLinkSource(source);
	LeaveCriticalSection(&s_resourceLock);
	return source->Handle;
}

BOOL PhxFreeDataFile(HMODULE handle)
{
	EnterCriticalSection(&s_resourceLock);
	PhxResourceSource* source = s_sources;
	while (source != NULL && (source->Handle != handle || !source->Owned))
		source = source->Next;
	if (source != NULL)
	{
		if (source->Language != NULL)
			PhxUnlinkSource(source->Language);
		PhxUnlinkSource(source);
	}
	LeaveCriticalSection(&s_resourceLock);
	if (source == NULL)
		SetLastError(ERROR_INVALID_HANDLE);
	return source != NULL;
}

// The source behind a handle: a file a program loaded for its data, or a loaded module, noted the first time it is asked about
static PhxResourceSource* PhxSourceOf(HMODULE handle)
{
	PhxModule* module = ((ULONG_PTR)handle & 3) == 0 ? PhxFindModuleByHandle(handle) : NULL;
	HMODULE key = module != NULL ? (HMODULE)module->Base : handle;
	EnterCriticalSection(&s_resourceLock);
	PhxResourceSource* source = s_sources;
	while (source != NULL && source->Handle != key)
		source = source->Next;
	if (source == NULL && module != NULL)
	{
		source = (PhxResourceSource*)calloc(1, sizeof(PhxResourceSource));
		source->Handle = key;
		source->Memory = module->Base;
		source->Size = module->Size;
		PhxWideCopy(source->Path, module->Path, MAX_PATH);
		PhxAdoptImage(source);
		PhxLinkSource(source);
	}
	LeaveCriticalSection(&s_resourceLock);
	return source;
}

// The language file that goes with a source: the same file name with .mui after it, in a directory beside it named for the language, looked for once
static PhxResourceSource* PhxLanguageSource(PhxResourceSource* source)
{
	EnterCriticalSection(&s_resourceLock);
	if (!source->LanguageSought && source->Path[0] != 0)
	{
		source->LanguageSought = TRUE;
		wchar_t language[85];
		wchar_t path[MAX_PATH];
		const wchar_t* fileName = source->Path;
		for (const wchar_t* at = source->Path; *at != 0; at++)
		{
			if (*at == '\\' || *at == '/')
				fileName = at + 1;
		}
		size_t directory = (size_t)(fileName - source->Path);
		if (GetUserDefaultLocaleName(language, 85) > 0 && directory + wcslen(language) + wcslen(fileName) + 6 < MAX_PATH)
		{
			DWORD error = GetLastError();
			memcpy(path, source->Path, directory * sizeof(wchar_t));
			path[directory] = 0;
			wcscat(path, language);
			wcscat(path, L"\\");
			wcscat(path, fileName);
			wcscat(path, L".mui");
			source->Language = PhxReadSource(path, TRUE);
			if (source->Language != NULL)
				PhxLinkSource(source->Language);
			SetLastError(error);
		}
	}
	PhxResourceSource* language = source->Language;
	LeaveCriticalSection(&s_resourceLock);
	return language;
}

// The source an entry a program holds lies in, since the entry may have come from a module's language file
static PhxResourceSource* PhxSourceHolding(const void* entry)
{
	EnterCriticalSection(&s_resourceLock);
	PhxResourceSource* source = s_sources;
	while (source != NULL && (source->Root == NULL || (const BYTE*)entry < source->Root || (const BYTE*)entry + sizeof(PhxResourceData) > source->Root + source->RootSize))
		source = source->Next;
	LeaveCriticalSection(&s_resourceLock);
	return source;
}

// A directory at an offset from the root, or NULL when it would not lie inside the section
static const PhxResourceDirectory* PhxDirectoryAt(const PhxResourceSource* source, DWORD offset)
{
	if (source->Root == NULL || (SIZE_T)offset + sizeof(PhxResourceDirectory) > source->RootSize)
		return NULL;
	const PhxResourceDirectory* directory = (const PhxResourceDirectory*)(source->Root + offset);
	SIZE_T entries = (SIZE_T)directory->NamedCount + directory->IdCount;
	return offset + sizeof(PhxResourceDirectory) + entries * sizeof(PhxResourceEntry) <= source->RootSize ? directory : NULL;
}

static const PhxResourceDirectory* PhxDirectoryOf(const PhxResourceSource* source, const PhxResourceEntry* entry)
{
	return entry != NULL && (entry->Offset & PhxDirectoryFlag) != 0 ? PhxDirectoryAt(source, entry->Offset & ~PhxDirectoryFlag) : NULL;
}

// A name as a program gives it is a number when it is a small integer in place of a pointer, or text that is # and digits
static BOOL PhxNameNumber(const wchar_t* name, DWORD* number)
{
	if (PhxIsNumber(name))
	{
		*number = (DWORD)(ULONG_PTR)name;
		return TRUE;
	}
	if (name[0] != '#' || name[1] == 0)
		return FALSE;
	*number = 0;
	for (const wchar_t* at = name + 1; *at != 0; at++)
	{
		if (*at < '0' || *at > '9')
			return FALSE;
		*number = *number * 10 + (DWORD)(*at - '0');
	}
	return TRUE;
}

// The entry of a directory with the number or the name asked for; names are kept in capitals and compared without regard to case
static const PhxResourceEntry* PhxFindEntry(const PhxResourceSource* source, const PhxResourceDirectory* directory, const wchar_t* name)
{
	const PhxResourceEntry* entries = (const PhxResourceEntry*)(directory + 1);
	DWORD count = (DWORD)directory->NamedCount + directory->IdCount;
	DWORD number;
	if (PhxNameNumber(name, &number))
	{
		for (DWORD i = 0; i < count; i++)
		{
			if (entries[i].Name == number)
				return &entries[i];
		}
		return NULL;
	}
	size_t length = wcslen(name);
	for (DWORD i = 0; i < count; i++)
	{
		DWORD offset = entries[i].Name & ~PhxDirectoryFlag;
		if ((entries[i].Name & PhxDirectoryFlag) == 0 || (SIZE_T)offset + 2 > source->RootSize)
			continue;
		const WORD* stored = (const WORD*)(source->Root + offset);
		if (*stored == length && (SIZE_T)offset + 2 + length * 2 <= source->RootSize && _wcsnicmp((const wchar_t*)(stored + 1), name, length) == 0)
			return &entries[i];
	}
	return NULL;
}

// The language to use: the one asked for, that language in general, then the neutral one; when none was asked for, the thread's, English, and whatever comes first
static const PhxResourceEntry* PhxFindLanguage(const PhxResourceDirectory* directory, WORD language)
{
	const PhxResourceEntry* entries = (const PhxResourceEntry*)(directory + 1);
	DWORD count = (DWORD)directory->NamedCount + directory->IdCount;
	WORD thread = GetThreadUILanguage();
	WORD wanted[6] = { language, (WORD)(language & 0x3FF), 0, thread, (WORD)(thread & 0x3FF), PhxEnglish };
	int wantedCount = (language & 0x3FF) == 0 ? 6 : 3;
	for (int i = 0; i < wantedCount; i++)
	{
		for (DWORD j = 0; j < count; j++)
		{
			if (entries[j].Name == wanted[i])
				return &entries[j];
		}
	}
	return (language & 0x3FF) == 0 && count != 0 ? &entries[0] : NULL;
}

// The data entry for a type, a name and a language in one source; the error says which of the three was not there
static const PhxResourceData* PhxFindIn(const PhxResourceSource* source, const wchar_t* type, const wchar_t* name, WORD language)
{
	const PhxResourceDirectory* root = PhxDirectoryAt(source, 0);
	if (root == NULL)
	{
		SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND);
		return NULL;
	}
	const PhxResourceDirectory* names = PhxDirectoryOf(source, PhxFindEntry(source, root, type));
	if (names == NULL)
	{
		SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
		return NULL;
	}
	const PhxResourceDirectory* languages = PhxDirectoryOf(source, PhxFindEntry(source, names, name));
	if (languages == NULL)
	{
		SetLastError(ERROR_RESOURCE_NAME_NOT_FOUND);
		return NULL;
	}
	const PhxResourceEntry* entry = PhxFindLanguage(languages, language);
	if (entry == NULL || (entry->Offset & PhxDirectoryFlag) != 0 || (SIZE_T)entry->Offset + sizeof(PhxResourceData) > source->RootSize)
	{
		SetLastError(ERROR_RESOURCE_LANG_NOT_FOUND);
		return NULL;
	}
	return (const PhxResourceData*)(source->Root + entry->Offset);
}

// A resource is looked for in the module and then in its language file; of the two errors the one that got further is kept, their numbers rising with how far each got
PHXAPI HANDLE FindResourceExW(HMODULE module, const wchar_t* type, const wchar_t* name, WORD language)
{
	PhxResourceSource* source = PhxSourceOf(module);
	if (source == NULL || type == NULL || name == NULL)
	{
		SetLastError(source == NULL ? ERROR_RESOURCE_DATA_NOT_FOUND : ERROR_INVALID_PARAMETER);
		return NULL;
	}
	const PhxResourceData* found = PhxFindIn(source, type, name, language);
	if (found == NULL)
	{
		DWORD error = GetLastError();
		PhxResourceSource* other = PhxLanguageSource(source);
		found = other != NULL ? PhxFindIn(other, type, name, language) : NULL;
		if (found == NULL && (other == NULL || GetLastError() < error))
			SetLastError(error);
	}
	return (HANDLE)found;
}

PHXAPI HANDLE FindResourceW(HMODULE module, const wchar_t* name, const wchar_t* type)
{
	return FindResourceExW(module, type, name, 0);
}

PHXAPI HANDLE FindResourceExA(HMODULE module, const char* type, const char* name, WORD language)
{
	wchar_t* wideType = type != NULL && !PhxIsNumber(type) ? PhxWideFromAnsi(type) : NULL;
	wchar_t* wideName = name != NULL && !PhxIsNumber(name) ? PhxWideFromAnsi(name) : NULL;
	HANDLE found = FindResourceExW(module, wideType != NULL ? wideType : (const wchar_t*)type, wideName != NULL ? wideName : (const wchar_t*)name, language);
	free(wideType);
	free(wideName);
	return found;
}

PHXAPI HANDLE FindResourceA(HMODULE module, const char* name, const char* type)
{
	return FindResourceExA(module, type, name, 0);
}

PHXAPI DWORD SizeofResource(HMODULE module, HANDLE resource)
{
	(void)module;
	return resource != NULL && PhxSourceHolding(resource) != NULL ? ((const PhxResourceData*)resource)->Size : 0;
}

// The bytes themselves, which are part of the image and need no loading
PHXAPI HANDLE LoadResource(HMODULE module, HANDLE resource)
{
	(void)module;
	PhxResourceSource* source = resource != NULL ? PhxSourceHolding(resource) : NULL;
	const PhxResourceData* entry = (const PhxResourceData*)resource;
	const BYTE* data = source != NULL ? PhxResourceAt(source, entry->OffsetToData, entry->Size) : NULL;
	if (data == NULL)
		SetLastError(resource == NULL ? ERROR_INVALID_PARAMETER : source == NULL ? ERROR_INVALID_HANDLE : ERROR_RESOURCE_DATA_NOT_FOUND);
	return (HANDLE)data;
}

PHXAPI PVOID LockResource(HANDLE data)
{
	return data;
}

PHXAPI BOOL FreeResource(HANDLE data)
{
	(void)data;
	return FALSE;
}

// An entry's name as a callback is given it: the number itself, or the text copied out with an end, the tree keeping a length in its place
static wchar_t* PhxEntryName(const PhxResourceSource* source, const PhxResourceEntry* entry, wchar_t* buffer)
{
	if ((entry->Name & PhxDirectoryFlag) == 0)
		return (wchar_t*)(ULONG_PTR)entry->Name;
	DWORD offset = entry->Name & ~PhxDirectoryFlag;
	WORD length = (SIZE_T)offset + 2 <= source->RootSize ? *(const WORD*)(source->Root + offset) : 0;
	if (length >= PhxNameLimit || (SIZE_T)offset + 2 + (SIZE_T)length * 2 > source->RootSize)
		length = 0;
	memcpy(buffer, source->Root + offset + 2, (size_t)length * 2);
	buffer[length] = 0;
	return buffer;
}

// The directory a listing walks in one source: the root, a type's names, or a name's languages
static const PhxResourceDirectory* PhxListingOf(const PhxResourceSource* source, const wchar_t* type, const wchar_t* name)
{
	const PhxResourceDirectory* directory = PhxDirectoryAt(source, 0);
	if (directory != NULL && type != NULL)
		directory = PhxDirectoryOf(source, PhxFindEntry(source, directory, type));
	if (directory != NULL && name != NULL)
		directory = PhxDirectoryOf(source, PhxFindEntry(source, directory, name));
	return directory;
}

// Every entry at one level, from the module and then from its language file where the module did not have the same one, each handed to the callback until it says to stop
static BOOL PhxEnumerate(HMODULE module, const wchar_t* type, const wchar_t* name, PVOID callback, LONG_PTR parameter, DWORD flags)
{
	PhxResourceSource* sources[2] = { PhxSourceOf(module), NULL };
	if (sources[0] == NULL)
	{
		SetLastError(ERROR_RESOURCE_DATA_NOT_FOUND);
		return FALSE;
	}
	PhxResourceSource* own = sources[0];
	sources[1] = flags == 0 || (flags & RESOURCE_ENUM_MUI) != 0 ? PhxLanguageSource(sources[0]) : NULL;
	const PhxResourceDirectory* first = PhxListingOf(sources[0], type, name);
	if (flags != 0 && (flags & RESOURCE_ENUM_LN) == 0)
		sources[0] = NULL;
	BOOL any = FALSE;
	for (int i = 0; i < 2; i++)
	{
		const PhxResourceDirectory* directory = sources[i] != NULL ? PhxListingOf(sources[i], type, name) : NULL;
		if (directory == NULL)
			continue;
		any = TRUE;
		const PhxResourceEntry* entries = (const PhxResourceEntry*)(directory + 1);
		for (DWORD j = 0; j < (DWORD)directory->NamedCount + directory->IdCount; j++)
		{
			wchar_t buffer[PhxNameLimit];
			wchar_t* entryName = PhxEntryName(sources[i], &entries[j], buffer);
			if (i == 1 && sources[0] != NULL && first != NULL && PhxFindEntry(sources[0], first, entryName) != NULL)
				continue;
			BOOL more = type == NULL ? ((PhxEnumTypeW)callback)(module, entryName, parameter) : name == NULL ? ((PhxEnumNameW)callback)(module, type, entryName, parameter) : ((PhxEnumLanguageW)callback)(module, type, name, (WORD)entries[j].Name, parameter);
			if (!more)
			{
				SetLastError(ERROR_RESOURCE_ENUM_USER_STOP);
				return FALSE;
			}
		}
	}
	if (!any)
		SetLastError(PhxDirectoryAt(own, 0) == NULL && (sources[1] == NULL || PhxDirectoryAt(sources[1], 0) == NULL) ? ERROR_RESOURCE_DATA_NOT_FOUND : PhxListingOf(own, type, NULL) == NULL && (sources[1] == NULL || PhxListingOf(sources[1], type, NULL) == NULL) ? ERROR_RESOURCE_TYPE_NOT_FOUND : ERROR_RESOURCE_NAME_NOT_FOUND);
	return any;
}

PHXAPI BOOL EnumResourceTypesExW(HMODULE module, PhxEnumTypeW callback, LONG_PTR parameter, DWORD flags, WORD language)
{
	(void)language;
	return PhxEnumerate(module, NULL, NULL, (PVOID)callback, parameter, flags);
}

PHXAPI BOOL EnumResourceTypesW(HMODULE module, PhxEnumTypeW callback, LONG_PTR parameter)
{
	return PhxEnumerate(module, NULL, NULL, (PVOID)callback, parameter, 0);
}

PHXAPI BOOL EnumResourceNamesExW(HMODULE module, const wchar_t* type, PhxEnumNameW callback, LONG_PTR parameter, DWORD flags, WORD language)
{
	(void)language;
	return PhxEnumerate(module, type, NULL, (PVOID)callback, parameter, flags);
}

PHXAPI BOOL EnumResourceNamesW(HMODULE module, const wchar_t* type, PhxEnumNameW callback, LONG_PTR parameter)
{
	return PhxEnumerate(module, type, NULL, (PVOID)callback, parameter, 0);
}

PHXAPI BOOL EnumResourceLanguagesExW(HMODULE module, const wchar_t* type, const wchar_t* name, PhxEnumLanguageW callback, LONG_PTR parameter, DWORD flags, WORD language)
{
	(void)language;
	return PhxEnumerate(module, type, name, (PVOID)callback, parameter, flags);
}

PHXAPI BOOL EnumResourceLanguagesW(HMODULE module, const wchar_t* type, const wchar_t* name, PhxEnumLanguageW callback, LONG_PTR parameter)
{
	return PhxEnumerate(module, type, name, (PVOID)callback, parameter, 0);
}

// The byte forms list through the wide ones, each name turned to bytes on its way to the program's callback
typedef struct
{
	PVOID Callback;
	LONG_PTR Parameter;
	const char* Type;
	const char* Name;
} PhxNarrowListing;

static char* PhxNarrowName(const wchar_t* name, char* buffer)
{
	if (PhxIsNumber(name))
		return (char*)name;
	WideCharToMultiByte(CP_ACP, 0, name, -1, buffer, PhxNameLimit, NULL, NULL);
	buffer[PhxNameLimit - 1] = 0;
	return buffer;
}

static BOOL PhxNarrowType(HMODULE module, wchar_t* type, LONG_PTR parameter)
{
	const PhxNarrowListing* listing = (const PhxNarrowListing*)parameter;
	char buffer[PhxNameLimit];
	return ((PhxEnumTypeA)listing->Callback)(module, PhxNarrowName(type, buffer), listing->Parameter);
}

static BOOL PhxNarrowEntry(HMODULE module, const wchar_t* type, wchar_t* name, LONG_PTR parameter)
{
	(void)type;
	const PhxNarrowListing* listing = (const PhxNarrowListing*)parameter;
	char buffer[PhxNameLimit];
	return ((PhxEnumNameA)listing->Callback)(module, listing->Type, PhxNarrowName(name, buffer), listing->Parameter);
}

static BOOL PhxNarrowLanguage(HMODULE module, const wchar_t* type, const wchar_t* name, WORD language, LONG_PTR parameter)
{
	(void)type;
	(void)name;
	const PhxNarrowListing* listing = (const PhxNarrowListing*)parameter;
	return ((PhxEnumLanguageA)listing->Callback)(module, listing->Type, listing->Name, language, listing->Parameter);
}

PHXAPI BOOL EnumResourceTypesA(HMODULE module, PhxEnumTypeA callback, LONG_PTR parameter)
{
	PhxNarrowListing listing = { (PVOID)callback, parameter, NULL, NULL };
	return PhxEnumerate(module, NULL, NULL, (PVOID)PhxNarrowType, (LONG_PTR)&listing, 0);
}

PHXAPI BOOL EnumResourceNamesA(HMODULE module, const char* type, PhxEnumNameA callback, LONG_PTR parameter)
{
	PhxNarrowListing listing = { (PVOID)callback, parameter, type, NULL };
	wchar_t* wideType = !PhxIsNumber(type) ? PhxWideFromAnsi(type) : NULL;
	BOOL listed = PhxEnumerate(module, wideType != NULL ? wideType : (const wchar_t*)type, NULL, (PVOID)PhxNarrowEntry, (LONG_PTR)&listing, 0);
	free(wideType);
	return listed;
}

PHXAPI BOOL EnumResourceLanguagesA(HMODULE module, const char* type, const char* name, PhxEnumLanguageA callback, LONG_PTR parameter)
{
	PhxNarrowListing listing = { (PVOID)callback, parameter, type, name };
	wchar_t* wideType = !PhxIsNumber(type) ? PhxWideFromAnsi(type) : NULL;
	wchar_t* wideName = !PhxIsNumber(name) ? PhxWideFromAnsi(name) : NULL;
	BOOL listed = PhxEnumerate(module, wideType != NULL ? wideType : (const wchar_t*)type, wideName != NULL ? wideName : (const wchar_t*)name, (PVOID)PhxNarrowLanguage, (LONG_PTR)&listing, 0);
	free(wideType);
	free(wideName);
	return listed;
}

// A string by number: sixteen to a block, the block's name being the number over sixteen and one more, and each string a length and its text with no end; a number its block has no text for is not an error, as it is not on Windows
static const wchar_t* PhxFindString(HMODULE module, UINT id, int* length)
{
	HANDLE found = FindResourceExW(module, (const wchar_t*)(ULONG_PTR)RT_STRING, (const wchar_t*)(ULONG_PTR)(((id & 0xFFFF) >> 4) + 1), 0);
	const WORD* at = found != NULL ? (const WORD*)LoadResource(module, found) : NULL;
	if (at == NULL)
		return NULL;
	const WORD* end = at + SizeofResource(module, found) / 2;
	for (UINT i = 0; i < (id & 15) && at < end; i++)
		at += 1 + *at;
	if (at >= end || *at == 0 || at + 1 + *at > end)
		return NULL;
	*length = *at;
	return (const wchar_t*)(at + 1);
}

// With no room given, the buffer receives a pointer to the string where it lies in the image
PHXAPI int LoadStringW(HMODULE module, UINT id, wchar_t* buffer, int size)
{
	if (buffer == NULL)
		return 0;
	int length = 0;
	const wchar_t* text = PhxFindString(module, id, &length);
	if (text == NULL)
	{
		if (size > 0)
			buffer[0] = 0;
		return 0;
	}
	if (size == 0)
	{
		*(const wchar_t**)buffer = text;
		return length;
	}
	if (length > size - 1)
		length = size - 1;
	memcpy(buffer, text, (size_t)length * sizeof(wchar_t));
	buffer[length] = 0;
	return length;
}

PHXAPI int LoadStringA(HMODULE module, UINT id, char* buffer, int size)
{
	if (buffer == NULL || size <= 0)
		return 0;
	int length = 0;
	const wchar_t* text = PhxFindString(module, id, &length);
	int written = text != NULL && size > 1 ? WideCharToMultiByte(CP_ACP, 0, text, length, buffer, size - 1, NULL, NULL) : 0;
	if (text != NULL && written == 0 && size > 1)
	{
		// What does not fit is cut where the room ends
		char* whole = (char*)malloc((size_t)length * 3 + 1);
		int bytes = WideCharToMultiByte(CP_ACP, 0, text, length, whole, length * 3, NULL, NULL);
		written = bytes < size - 1 ? bytes : size - 1;
		memcpy(buffer, whole, (size_t)written);
		free(whole);
	}
	buffer[written] = 0;
	return written;
}

// A module's text for a message number, in a block the caller frees: the table is ranges of numbers, each a run of entries that are a length, a flag for UTF-16 and the text with its end
wchar_t* PhxModuleMessage(HMODULE module, DWORD id, DWORD language)
{
	HANDLE found = FindResourceExW(module, (const wchar_t*)(ULONG_PTR)RT_MESSAGETABLE, (const wchar_t*)(ULONG_PTR)1, (WORD)language);
	const BYTE* table = found != NULL ? (const BYTE*)LoadResource(module, found) : NULL;
	DWORD size = table != NULL ? SizeofResource(module, found) : 0;
	if (size < 4)
		return NULL;
	DWORD blocks = *(const DWORD*)table;
	for (DWORD i = 0; i < blocks && 4 + ((SIZE_T)i + 1) * 12 <= size; i++)
	{
		const DWORD* block = (const DWORD*)(table + 4 + (SIZE_T)i * 12);
		if (id < block[0] || id > block[1])
			continue;
		SIZE_T at = block[2];
		for (DWORD number = block[0]; at + 4 <= size; number++)
		{
			WORD length = *(const WORD*)(table + at);
			WORD flags = *(const WORD*)(table + at + 2);
			if (length < 4 || at + length > size)
				break;
			if (number != id)
			{
				at += length;
				continue;
			}
			size_t count = (flags & 1) != 0 ? ((size_t)length - 4) / 2 : (size_t)length - 4;
			wchar_t* text = (wchar_t*)calloc(count + 1, sizeof(wchar_t));
			if ((flags & 1) != 0)
				memcpy(text, table + at + 4, count * sizeof(wchar_t));
			else
				MultiByteToWideChar(CP_ACP, 0, (const char*)(table + at + 4), (int)strnlen((const char*)(table + at + 4), count), text, (int)count);
			return text;
		}
		break;
	}
	SetLastError(ERROR_MR_MID_NOT_FOUND);
	return NULL;
}

// A file's version block as its resource holds it, with the size Windows reports for it: twice the block and four, the spare half being where the byte forms of the calls put text they convert
static DWORD PhxReadVersion(const wchar_t* file, PVOID data, DWORD size)
{
	HMODULE module = file != NULL ? PhxLoadDataFile(file, LOAD_LIBRARY_AS_DATAFILE) : NULL;
	if (module == NULL)
		return 0;
	HANDLE found = FindResourceExW(module, (const wchar_t*)(ULONG_PTR)RT_VERSION, (const wchar_t*)(ULONG_PTR)1, 0);
	const BYTE* block = found != NULL ? (const BYTE*)LoadResource(module, found) : NULL;
	DWORD length = block != NULL ? SizeofResource(module, found) : 0;
	DWORD error = length != 0 ? 0 : GetLastError();
	if (length != 0 && data != NULL)
	{
		memset(data, 0, size);
		memcpy(data, block, length < size ? length : size);
		if (size >= length + 4)
			memcpy((BYTE*)data + length, "FE2X", 4);
	}
	PhxFreeDataFile(module);
	SetLastError(error);
	return length != 0 ? length * 2 + 4 : 0;
}

PHXAPI DWORD GetFileVersionInfoSizeExW(DWORD flags, const wchar_t* file, DWORD* handle)
{
	(void)flags;
	if (handle != NULL)
		*handle = 0;
	return PhxReadVersion(file, NULL, 0);
}

PHXAPI DWORD GetFileVersionInfoSizeW(const wchar_t* file, DWORD* handle)
{
	return GetFileVersionInfoSizeExW(0, file, handle);
}

PHXAPI DWORD GetFileVersionInfoSizeExA(DWORD flags, const char* file, DWORD* handle)
{
	wchar_t* wide = file != NULL ? PhxWideFromAnsi(file) : NULL;
	DWORD size = GetFileVersionInfoSizeExW(flags, wide, handle);
	free(wide);
	return size;
}

PHXAPI DWORD GetFileVersionInfoSizeA(const char* file, DWORD* handle)
{
	return GetFileVersionInfoSizeExA(0, file, handle);
}

PHXAPI BOOL GetFileVersionInfoExW(DWORD flags, const wchar_t* file, DWORD handle, DWORD size, PVOID data)
{
	(void)flags;
	(void)handle;
	if (data == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return PhxReadVersion(file, data, size) != 0;
}

PHXAPI BOOL GetFileVersionInfoW(const wchar_t* file, DWORD handle, DWORD size, PVOID data)
{
	return GetFileVersionInfoExW(0, file, handle, size, data);
}

PHXAPI BOOL GetFileVersionInfoExA(DWORD flags, const char* file, DWORD handle, DWORD size, PVOID data)
{
	wchar_t* wide = file != NULL ? PhxWideFromAnsi(file) : NULL;
	BOOL read = GetFileVersionInfoExW(flags, wide, handle, size, data);
	free(wide);
	return read;
}

PHXAPI BOOL GetFileVersionInfoA(const char* file, DWORD handle, DWORD size, PVOID data)
{
	return GetFileVersionInfoExA(0, file, handle, size, data);
}

// One node of a version block: its length, its value's length, whether the value is text, a key, and after the value its children, each on a four-byte boundary
typedef struct
{
	WORD Length;
	WORD ValueLength;
	WORD Type;
	wchar_t Key[1];
} PhxVersionNode;

static const BYTE* PhxVersionValue(const PhxVersionNode* node)
{
	size_t key = (wcslen(node->Key) + 1) * sizeof(wchar_t);
	return (const BYTE*)node + ((6 + key + 3) & ~(size_t)3);
}

static const PhxVersionNode* PhxVersionChild(const PhxVersionNode* node, const wchar_t* key, size_t keyLength)
{
	const BYTE* end = (const BYTE*)node + node->Length;
	size_t valueBytes = node->Type == 1 ? (size_t)node->ValueLength * sizeof(wchar_t) : node->ValueLength;
	const BYTE* at = PhxVersionValue(node) + ((valueBytes + 3) & ~(size_t)3);
	while (at + 8 <= end)
	{
		const PhxVersionNode* child = (const PhxVersionNode*)at;
		if (child->Length < 8 || at + child->Length > end)
			break;
		if (_wcsnicmp(child->Key, key, keyLength) == 0 && child->Key[keyLength] == 0)
			return child;
		at += (child->Length + 3) & ~3;
	}
	return NULL;
}

// The node a path of keys leads to from the top of the block, \ alone being the top
static const PhxVersionNode* PhxVersionFind(const void* block, const wchar_t* path)
{
	const PhxVersionNode* node = (const PhxVersionNode*)block;
	while (node != NULL && path != NULL && *path != 0)
	{
		while (*path == '\\' || *path == '/')
			path++;
		size_t length = 0;
		while (path[length] != 0 && path[length] != '\\' && path[length] != '/')
			length++;
		if (length != 0)
			node = PhxVersionChild(node, path, length);
		path += length;
	}
	return node;
}

// A value in a version block by its path: the fixed numbers at the top, the list of translations, or one of the strings; a text value's length counts characters and its end
PHXAPI BOOL VerQueryValueW(const void* block, const wchar_t* subBlock, PVOID* buffer, UINT* length)
{
	const PhxVersionNode* node = block != NULL ? PhxVersionFind(block, subBlock != NULL ? subBlock : L"\\") : NULL;
	if (buffer != NULL)
		*buffer = node != NULL ? (PVOID)PhxVersionValue(node) : NULL;
	if (length != NULL)
		*length = node != NULL ? node->ValueLength : 0;
	if (node == NULL)
		SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
	return node != NULL;
}

PHXAPI BOOL VerQueryValueA(const void* block, const char* subBlock, PVOID* buffer, UINT* length)
{
	wchar_t* wide = subBlock != NULL ? PhxWideFromAnsi(subBlock) : NULL;
	const PhxVersionNode* node = block != NULL ? PhxVersionFind(block, wide != NULL ? wide : L"\\") : NULL;
	free(wide);
	const PhxVersionNode* top = (const PhxVersionNode*)block;
	PVOID value = node != NULL ? (PVOID)PhxVersionValue(node) : NULL;
	UINT count = node != NULL ? node->ValueLength : 0;
	if (node != NULL && node->Type == 1 && node != top)
	{
		// Text is given in bytes, written into the spare half of the block at the place its position in the first half picks
		size_t position = (size_t)((const BYTE*)value - (const BYTE*)block);
		char* narrow = (char*)block + top->Length + 4 + position;
		count = (UINT)WideCharToMultiByte(CP_ACP, 0, (const wchar_t*)value, -1, narrow, (int)(top->Length - position), NULL, NULL);
		value = narrow;
	}
	if (buffer != NULL)
		*buffer = value;
	if (length != NULL)
		*length = count;
	if (node == NULL)
		SetLastError(ERROR_RESOURCE_TYPE_NOT_FOUND);
	return node != NULL;
}

PHXAPI DWORD VerLanguageNameW(DWORD language, wchar_t* buffer, DWORD size)
{
	const wchar_t* name = (language & 0xFFFF) == PhxEnglish ? L"English (United States)" : (language & 0xFFFF) == 0 ? L"Language Neutral" : L"Unknown language";
	DWORD length = (DWORD)wcslen(name);
	if (buffer != NULL && size != 0)
		PhxWideCopy(buffer, name, size);
	return length < size ? length : size != 0 ? size - 1 : 0;
}

PHXAPI DWORD VerLanguageNameA(DWORD language, char* buffer, DWORD size)
{
	wchar_t wide[64];
	VerLanguageNameW(language, wide, 64);
	DWORD written = buffer != NULL && size != 0 ? (DWORD)WideCharToMultiByte(CP_ACP, 0, wide, -1, buffer, (int)size, NULL, NULL) : 0;
	return written != 0 ? written - 1 : 0;
}
