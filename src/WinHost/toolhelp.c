// Tool help snapshots: the kernel's list of processes as it stood when the snapshot was made, behind a handle that is a kernel event standing in
#include "host.h"
#include "crt.h"

#define ERROR_NO_MORE_FILES 18
#define ERROR_BAD_LENGTH 24
#define TH32CS_SNAPPROCESS 2
#define PhxMaxSnapshots 8
#define PhxMaxSnapshotRows 128

typedef struct
{
	DWORD dwSize;
	DWORD cntUsage;
	DWORD th32ProcessID;
	ULONG_PTR th32DefaultHeapID;
	DWORD th32ModuleID;
	DWORD cntThreads;
	DWORD th32ParentProcessID;
	LONG pcPriClassBase;
	DWORD dwFlags;
	wchar_t szExeFile[MAX_PATH];
} PROCESSENTRY32W;

typedef struct
{
	DWORD dwSize;
	DWORD cntUsage;
	DWORD th32ProcessID;
	ULONG_PTR th32DefaultHeapID;
	DWORD th32ModuleID;
	DWORD cntThreads;
	DWORD th32ParentProcessID;
	LONG pcPriClassBase;
	DWORD dwFlags;
	char szExeFile[MAX_PATH];
} PROCESSENTRY32;

typedef struct
{
	HANDLE Handle;
	PhxProcessEntry* Rows;
	int Count;
	int Next;
} PhxSnapshot;

static CRITICAL_SECTION s_snapshotLock;
static PhxSnapshot s_snapshots[PhxMaxSnapshots];

void PhxInitializeSnapshots(void)
{
	InitializeCriticalSection(&s_snapshotLock);
}

// Any of Windows' flags makes a snapshot, but only the one for processes puts rows in it: the thread, module and heap walks are not exported
PHXAPI HANDLE CreateToolhelp32Snapshot(DWORD flags, DWORD processId)
{
	(void)processId;
	PhxProcessEntry* rows = NULL;
	LONG64 count = 0;
	if ((flags & TH32CS_SNAPPROCESS) != 0)
	{
		rows = (PhxProcessEntry*)malloc(PhxMaxSnapshotRows * sizeof(PhxProcessEntry));
		count = rows != NULL ? PhxSyscall2(PhxSysGetProcesses, rows, PhxMaxSnapshotRows) : -1;
	}
	HANDLE handle = count >= 0 ? PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL) : NULL;
	PhxSnapshot* snapshot = NULL;
	EnterCriticalSection(&s_snapshotLock);
	for (int i = 0; i < PhxMaxSnapshots && handle != NULL && snapshot == NULL; i++)
	{
		if (s_snapshots[i].Handle == NULL)
			snapshot = &s_snapshots[i];
	}
	if (snapshot != NULL)
	{
		snapshot->Handle = handle;
		snapshot->Rows = rows;
		snapshot->Count = (int)count;
		snapshot->Next = 0;
	}
	LeaveCriticalSection(&s_snapshotLock);
	if (snapshot != NULL)
		return handle;
	if (handle != NULL)
		PhxBaseCloseHandle(handle);
	free(rows);
	SetLastError(ERROR_NOT_ENOUGH_MEMORY);
	return INVALID_HANDLE_VALUE;
}

// The first row again or the one after the last given; FALSE with the error set when the handle is no snapshot or its rows have run out
static BOOL PhxSnapshotRow(HANDLE handle, BOOL first, PhxProcessEntry* row)
{
	DWORD error = ERROR_INVALID_HANDLE;
	EnterCriticalSection(&s_snapshotLock);
	for (int i = 0; i < PhxMaxSnapshots && handle != NULL; i++)
	{
		PhxSnapshot* snapshot = &s_snapshots[i];
		if (snapshot->Handle != handle)
			continue;
		if (first)
			snapshot->Next = 0;
		error = snapshot->Next < snapshot->Count ? ERROR_SUCCESS : ERROR_NO_MORE_FILES;
		if (error == ERROR_SUCCESS)
			*row = snapshot->Rows[snapshot->Next++];
		break;
	}
	LeaveCriticalSection(&s_snapshotLock);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

static BOOL PhxProcessRowW(HANDLE handle, BOOL first, PROCESSENTRY32W* entry)
{
	PhxProcessEntry row;
	if (entry == NULL || entry->dwSize < sizeof(PROCESSENTRY32W))
	{
		SetLastError(ERROR_BAD_LENGTH);
		return FALSE;
	}
	if (!PhxSnapshotRow(handle, first, &row))
		return FALSE;
	memset(entry, 0, sizeof(PROCESSENTRY32W));
	entry->dwSize = sizeof(PROCESSENTRY32W);
	entry->th32ProcessID = row.Id;
	entry->cntThreads = row.Threads;
	entry->th32ParentProcessID = row.Parent;
	entry->pcPriClassBase = 8;
	for (int i = 0; i < (int)sizeof(row.Name) - 1 && row.Name[i] != 0; i++)
		entry->szExeFile[i] = (wchar_t)(BYTE)row.Name[i];
	return TRUE;
}

static BOOL PhxProcessRowA(HANDLE handle, BOOL first, PROCESSENTRY32* entry)
{
	PhxProcessEntry row;
	if (entry == NULL || entry->dwSize < sizeof(PROCESSENTRY32))
	{
		SetLastError(ERROR_BAD_LENGTH);
		return FALSE;
	}
	if (!PhxSnapshotRow(handle, first, &row))
		return FALSE;
	memset(entry, 0, sizeof(PROCESSENTRY32));
	entry->dwSize = sizeof(PROCESSENTRY32);
	entry->th32ProcessID = row.Id;
	entry->cntThreads = row.Threads;
	entry->th32ParentProcessID = row.Parent;
	entry->pcPriClassBase = 8;
	for (int i = 0; i < (int)sizeof(row.Name) - 1 && row.Name[i] != 0; i++)
		entry->szExeFile[i] = row.Name[i];
	return TRUE;
}

PHXAPI BOOL Process32FirstW(HANDLE snapshot, PROCESSENTRY32W* entry)
{
	return PhxProcessRowW(snapshot, TRUE, entry);
}

PHXAPI BOOL Process32NextW(HANDLE snapshot, PROCESSENTRY32W* entry)
{
	return PhxProcessRowW(snapshot, FALSE, entry);
}

PHXAPI BOOL Process32First(HANDLE snapshot, PROCESSENTRY32* entry)
{
	return PhxProcessRowA(snapshot, TRUE, entry);
}

PHXAPI BOOL Process32Next(HANDLE snapshot, PROCESSENTRY32* entry)
{
	return PhxProcessRowA(snapshot, FALSE, entry);
}

void PhxSnapshotHandleClosing(HANDLE handle)
{
	PhxProcessEntry* rows = NULL;
	EnterCriticalSection(&s_snapshotLock);
	for (int i = 0; i < PhxMaxSnapshots && handle != NULL; i++)
	{
		if (s_snapshots[i].Handle == handle)
		{
			rows = s_snapshots[i].Rows;
			s_snapshots[i].Rows = NULL;
			s_snapshots[i].Handle = NULL;
			break;
		}
	}
	LeaveCriticalSection(&s_snapshotLock);
	free(rows);
}
