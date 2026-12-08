// File mappings without a pager behind them: a view of a file is memory the file was read into, written back when a writable view is flushed or unmapped; a mapping of no file is memory all its views share. Names are the process's own
#include "host.h"
#include "crt.h"

#define FILE_MAP_COPY 0x1
#define FILE_MAP_WRITE 0x2
#define FILE_MAP_EXECUTE 0x20
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_ALREADY_EXISTS 183
#define ERROR_INVALID_ADDRESS 487
#define ERROR_FILE_INVALID 1006
#define ERROR_MAPPED_ALIGNMENT 1132
#define PhxSectionChunk 0x10000

typedef struct PhxSection
{
	struct PhxSection* Next;
	LONG References;
	HANDLE File;
	ULONGLONG Size;
	BOOL Writable;
	BYTE* Memory;
	wchar_t Name[MAX_PATH];
} PhxSection;

// A mapping's handle is a kernel event standing in, since the kernel has no such object: the number is the program's to hold and to close
typedef struct PhxSectionHandle
{
	struct PhxSectionHandle* Next;
	HANDLE Handle;
	PhxSection* Section;
} PhxSectionHandle;

typedef struct PhxView
{
	struct PhxView* Next;
	BYTE* Base;
	SIZE_T Size;
	ULONGLONG Offset;
	PhxSection* Section;
	BOOL WriteBack;
	BOOL Owned;
} PhxView;

static CRITICAL_SECTION s_sectionLock;
static PhxSection* s_sections;
static PhxSectionHandle* s_sectionHandles;
static PhxView* s_views;

void PhxInitializeMappings(void)
{
	InitializeCriticalSection(&s_sectionLock);
}

// Called with the lock held: the section goes with its last handle or view, whichever is later
static void PhxReleaseSection(PhxSection* section)
{
	if (--section->References != 0)
		return;
	for (PhxSection** link = &s_sections; *link != NULL; link = &(*link)->Next)
	{
		if (*link == section)
		{
			*link = section->Next;
			break;
		}
	}
	if (section->File != NULL)
		PhxSyscall1(PhxSysCloseHandle, section->File);
	if (section->Memory != NULL)
		VirtualFree(section->Memory, 0, MEM_RELEASE);
	free(section);
}

static HANDLE PhxNewSectionHandle(PhxSection* section)
{
	PhxSectionHandle* record = (PhxSectionHandle*)calloc(1, sizeof(PhxSectionHandle));
	record->Handle = PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL);
	record->Section = section;
	record->Next = s_sectionHandles;
	s_sectionHandles = record;
	section->References++;
	return record->Handle;
}

static PhxSection* PhxFindSectionByName(const wchar_t* name)
{
	for (PhxSection* section = s_sections; section != NULL; section = section->Next)
	{
		if (section->Name[0] != 0 && _wcsicmp(section->Name, name) == 0)
			return section;
	}
	return NULL;
}

// Moves bytes between a view's memory and its file at the view's place, the file's position being put back afterwards since the handle may share it with the program's own; called with the lock held
static BOOL PhxTransferView(PhxSection* section, ULONGLONG offset, BYTE* memory, SIZE_T size, BOOL write)
{
	LONG64 saved = PhxSyscall3(PhxSysSeekFile, section->File, 0, PhxSeekCurrent);
	BOOL done = PhxSyscall3(PhxSysSeekFile, section->File, offset, PhxSeekBegin) >= 0;
	for (SIZE_T at = 0; done && at < size;)
	{
		SIZE_T chunk = size - at < PhxSectionChunk ? size - at : PhxSectionChunk;
		LONG64 moved = PhxSyscall3(write ? PhxSysWriteFile : PhxSysReadFile, section->File, memory + at, chunk);
		if (moved <= 0)
		{
			done = !write && moved == 0;
			break;
		}
		at += (SIZE_T)moved;
	}
	if (saved >= 0)
		PhxSyscall3(PhxSysSeekFile, section->File, saved, PhxSeekBegin);
	return done;
}

PHXAPI HANDLE CreateFileMappingW(HANDLE file, PVOID attributes, DWORD protect, DWORD sizeHigh, DWORD sizeLow, const wchar_t* name)
{
	(void)attributes;
	ULONGLONG size = ((ULONGLONG)sizeHigh << 32) | sizeLow;
	DWORD kind = protect & 0xFF;
	BOOL writable = kind == PAGE_READWRITE || kind == PAGE_EXECUTE_READWRITE;
	DWORD error = ERROR_SUCCESS;
	HANDLE handle = NULL;
	EnterCriticalSection(&s_sectionLock);
	PhxSection* section = name != NULL ? PhxFindSectionByName(name) : NULL;
	if (section != NULL)
	{
		handle = PhxNewSectionHandle(section);
		error = ERROR_ALREADY_EXISTS;
	}
	else if ((section = (PhxSection*)calloc(1, sizeof(PhxSection))) == NULL)
	{
		error = ERROR_NOT_ENOUGH_MEMORY;
	}
	else if (file == INVALID_HANDLE_VALUE)
	{
		section->Memory = size != 0 ? (BYTE*)VirtualAlloc(NULL, (SIZE_T)size, MEM_RESERVE | MEM_COMMIT, kind == PAGE_EXECUTE_READWRITE ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE) : NULL;
		error = size == 0 ? ERROR_INVALID_PARAMETER : section->Memory == NULL ? ERROR_NOT_ENOUGH_MEMORY : ERROR_SUCCESS;
	}
	else
	{
		// The mapping outlives the program's handle, so it takes one of its own: the file opened again by its path, or failing that a second handle to the same open file
		wchar_t path[MAX_PATH];
		char alloyPath[MAX_PATH];
		BOOL directory = FALSE;
		LONG64 own = 0;
		if (PhxOpenFilePath(file, path, &directory) && !directory)
		{
			int length = PhxPathToAlloy(path, alloyPath, sizeof(alloyPath));
			own = length > 0 ? PhxSyscall4(PhxSysOpenFile, alloyPath, length, writable ? PhxFileRead | PhxFileWrite : PhxFileRead, PhxOpenExisting) : 0;
		}
		if (own <= 0 && !directory)
			own = PhxSyscall1(PhxSysDuplicateHandle, file);
		LONG64 fileSize = own > 0 ? PhxSyscall1(PhxSysGetFileSize, own) : -1;
		if (fileSize < 0)
		{
			error = ERROR_INVALID_HANDLE;
		}
		else
		{
			section->File = (HANDLE)own;
			if (size == 0)
				size = (ULONGLONG)fileSize;
			if (size == 0)
				error = ERROR_FILE_INVALID;
			else if (size > (ULONGLONG)fileSize && !writable)
				error = ERROR_NOT_ENOUGH_MEMORY;
			else if (size > (ULONGLONG)fileSize)
			{
				// A mapping larger than its file makes the file that large
				BYTE* zeros = (BYTE*)calloc(1, PhxSectionChunk);
				for (ULONGLONG at = (ULONGLONG)fileSize; at < size && error == ERROR_SUCCESS; at += PhxSectionChunk)
				{
					SIZE_T chunk = size - at < PhxSectionChunk ? (SIZE_T)(size - at) : PhxSectionChunk;
					if (!PhxTransferView(section, at, zeros, chunk, TRUE))
						error = ERROR_DISK_FULL;
				}
				free(zeros);
			}
		}
		if (error != ERROR_SUCCESS && own > 0)
			PhxSyscall1(PhxSysCloseHandle, own);
	}
	if (handle == NULL && section != NULL && error == ERROR_SUCCESS)
	{
		section->Size = size;
		section->Writable = writable;
		if (name != NULL)
			PhxWideCopy(section->Name, name, MAX_PATH);
		section->Next = s_sections;
		s_sections = section;
		handle = PhxNewSectionHandle(section);
	}
	else if (handle == NULL)
	{
		free(section);
	}
	LeaveCriticalSection(&s_sectionLock);
	SetLastError(error);
	return handle;
}

PHXAPI HANDLE CreateFileMappingA(HANDLE file, PVOID attributes, DWORD protect, DWORD sizeHigh, DWORD sizeLow, const char* name)
{
	wchar_t* wide = name != NULL ? PhxWideFromAnsi(name) : NULL;
	HANDLE mapping = CreateFileMappingW(file, attributes, protect, sizeHigh, sizeLow, wide);
	DWORD error = GetLastError();
	free(wide);
	SetLastError(error);
	return mapping;
}

PHXAPI HANDLE OpenFileMappingW(DWORD access, BOOL inherit, const wchar_t* name)
{
	(void)access;
	(void)inherit;
	EnterCriticalSection(&s_sectionLock);
	PhxSection* section = name != NULL ? PhxFindSectionByName(name) : NULL;
	HANDLE handle = section != NULL ? PhxNewSectionHandle(section) : NULL;
	LeaveCriticalSection(&s_sectionLock);
	if (handle == NULL)
		SetLastError(ERROR_FILE_NOT_FOUND);
	return handle;
}

PHXAPI HANDLE OpenFileMappingA(DWORD access, BOOL inherit, const char* name)
{
	wchar_t* wide = name != NULL ? PhxWideFromAnsi(name) : NULL;
	HANDLE mapping = OpenFileMappingW(access, inherit, wide);
	free(wide);
	return mapping;
}

PHXAPI PVOID MapViewOfFileEx(HANDLE mapping, DWORD access, DWORD offsetHigh, DWORD offsetLow, SIZE_T bytes, PVOID address)
{
	ULONGLONG offset = ((ULONGLONG)offsetHigh << 32) | offsetLow;
	BOOL writes = (access & FILE_MAP_WRITE) != 0;
	BOOL copies = !writes && (access & FILE_MAP_COPY) != 0;
	DWORD error = ERROR_SUCCESS;
	BYTE* base = NULL;
	EnterCriticalSection(&s_sectionLock);
	PhxSection* section = NULL;
	for (PhxSectionHandle* record = s_sectionHandles; record != NULL && section == NULL; record = record->Next)
		section = record->Handle == mapping ? record->Section : NULL;
	PhxView* view = section != NULL ? (PhxView*)calloc(1, sizeof(PhxView)) : NULL;
	if (view == NULL)
	{
		error = ERROR_INVALID_HANDLE;
	}
	else if ((offset & 0xFFFF) != 0)
	{
		error = ERROR_MAPPED_ALIGNMENT;
	}
	else if (offset > section->Size || bytes > section->Size - offset || (writes && !section->Writable))
	{
		error = ERROR_ACCESS_DENIED;
	}
	else
	{
		SIZE_T size = bytes != 0 ? bytes : (SIZE_T)(section->Size - offset);
		if (section->Memory != NULL)
		{
			base = section->Memory + offset;
		}
		else if ((base = (BYTE*)VirtualAlloc(address, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)) == NULL)
		{
			error = address != NULL ? ERROR_INVALID_ADDRESS : ERROR_NOT_ENOUGH_MEMORY;
		}
		else if (!PhxTransferView(section, offset, base, size, FALSE))
		{
			VirtualFree(base, 0, MEM_RELEASE);
			base = NULL;
			error = ERROR_READ_FAULT;
		}
		else
		{
			// A view only read is memory only readable, so a stray write faults here as it does on Windows
			DWORD old;
			view->Owned = TRUE;
			view->WriteBack = writes;
			if (!writes && !copies)
				VirtualProtect(base, size, (access & FILE_MAP_EXECUTE) != 0 ? PAGE_EXECUTE_READ : PAGE_READONLY, &old);
		}
		if (base != NULL)
		{
			view->Base = base;
			view->Size = size;
			view->Offset = offset;
			view->Section = section;
			view->Next = s_views;
			s_views = view;
			section->References++;
		}
	}
	if (base == NULL)
		free(view);
	LeaveCriticalSection(&s_sectionLock);
	if (base == NULL)
		SetLastError(error);
	return base;
}

PHXAPI PVOID MapViewOfFile(HANDLE mapping, DWORD access, DWORD offsetHigh, DWORD offsetLow, SIZE_T bytes)
{
	return MapViewOfFileEx(mapping, access, offsetHigh, offsetLow, bytes, NULL);
}

// Writes a writable view's memory to its file: from the address given to the view's end, or as many bytes as asked
PHXAPI BOOL FlushViewOfFile(const void* address, SIZE_T bytes)
{
	BOOL done = FALSE;
	EnterCriticalSection(&s_sectionLock);
	for (PhxView* view = s_views; view != NULL; view = view->Next)
	{
		const BYTE* at = (const BYTE*)address;
		if (at < view->Base || at >= view->Base + view->Size)
			continue;
		SIZE_T skip = (SIZE_T)(at - view->Base);
		SIZE_T size = bytes != 0 && bytes < view->Size - skip ? bytes : view->Size - skip;
		done = !view->WriteBack || PhxTransferView(view->Section, view->Offset + skip, view->Base + skip, size, TRUE);
		break;
	}
	LeaveCriticalSection(&s_sectionLock);
	if (!done)
		SetLastError(ERROR_INVALID_ADDRESS);
	return done;
}

PHXAPI BOOL UnmapViewOfFile(const void* address)
{
	PhxView* view = NULL;
	EnterCriticalSection(&s_sectionLock);
	for (PhxView** link = &s_views; *link != NULL; link = &(*link)->Next)
	{
		if ((*link)->Base == (const BYTE*)address)
		{
			view = *link;
			*link = view->Next;
			break;
		}
	}
	if (view != NULL)
	{
		if (view->WriteBack)
			PhxTransferView(view->Section, view->Offset, view->Base, view->Size, TRUE);
		if (view->Owned)
			VirtualFree(view->Base, 0, MEM_RELEASE);
		PhxReleaseSection(view->Section);
		free(view);
	}
	LeaveCriticalSection(&s_sectionLock);
	if (view == NULL)
		SetLastError(ERROR_INVALID_ADDRESS);
	return view != NULL;
}

// A second handle to a mapping, when the first is one
BOOL PhxDuplicateSection(HANDLE source, HANDLE duplicate)
{
	PhxSectionHandle* record = NULL;
	EnterCriticalSection(&s_sectionLock);
	for (PhxSectionHandle* known = s_sectionHandles; known != NULL && record == NULL; known = known->Next)
	{
		if (known->Handle != source)
			continue;
		record = (PhxSectionHandle*)calloc(1, sizeof(PhxSectionHandle));
		record->Handle = duplicate;
		record->Section = known->Section;
		record->Section->References++;
	}
	if (record != NULL)
	{
		record->Next = s_sectionHandles;
		s_sectionHandles = record;
	}
	LeaveCriticalSection(&s_sectionLock);
	return record != NULL;
}

// Closes a mapping's handle, if it is one; views already mapped stay until they are unmapped
BOOL PhxCloseSection(HANDLE handle, BOOL* result)
{
	PhxSectionHandle* record = NULL;
	EnterCriticalSection(&s_sectionLock);
	for (PhxSectionHandle** link = &s_sectionHandles; *link != NULL; link = &(*link)->Next)
	{
		if ((*link)->Handle == handle)
		{
			record = *link;
			*link = record->Next;
			break;
		}
	}
	if (record != NULL)
		PhxReleaseSection(record->Section);
	LeaveCriticalSection(&s_sectionLock);
	if (record == NULL)
		return FALSE;
	*result = PhxBaseCloseHandle(handle);
	free(record);
	return TRUE;
}
