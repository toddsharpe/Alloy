// Completion ports, the shared data page, process snapshots, a directory read through its handle and the small calls a Go program makes as it starts: what the host does itself, which must match Windows line for line
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <windows.h>
#include <tlhelp32.h>
#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

typedef struct
{
	HANDLE Port;
	DWORD Timeout;
	BOOL Result;
	DWORD Error;
	DWORD Bytes;
	ULONG_PTR Key;
	OVERLAPPED* Overlapped;
} Waiter;

static DWORD WINAPI Wait(LPVOID parameter)
{
	Waiter* waiter = (Waiter*)parameter;
	waiter->Result = GetQueuedCompletionStatus(waiter->Port, &waiter->Bytes, &waiter->Key, &waiter->Overlapped, waiter->Timeout);
	waiter->Error = waiter->Result ? 0 : GetLastError();
	return 0;
}

// Writes through the pipe's client end and waits until the write is done
static void Send(HANDLE client, const char* text)
{
	OVERLAPPED writing;
	DWORD moved;
	memset(&writing, 0, sizeof(writing));
	WriteFile(client, text, (DWORD)strlen(text), NULL, &writing);
	GetOverlappedResult(client, &writing, &moved, TRUE);
}

static void Ports(void)
{
	HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 0);
	DWORD bytes = 99, error;
	ULONG_PTR key = 99;
	OVERLAPPED* overlapped = (OVERLAPPED*)1;
	BOOL empty = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 0);
	error = GetLastError();
	printf("port: %d empty %d %lu %d\n", port != NULL, empty, error, overlapped == NULL);

	// Packets come out in the order they were posted, one at a time or several
	OVERLAPPED first, second;
	OVERLAPPED_ENTRY entries[8];
	ULONG removed = 0;
	PostQueuedCompletionStatus(port, 10, 1, &first);
	PostQueuedCompletionStatus(port, 20, 2, &second);
	PostQueuedCompletionStatus(port, 30, 3, NULL);
	BOOL several = GetQueuedCompletionStatusEx(port, entries, 2, &removed, 0, FALSE);
	printf("posted: %d %lu [%lu %llu %d] [%lu %llu %d]", several, removed, entries[0].dwNumberOfBytesTransferred, (unsigned long long)entries[0].lpCompletionKey, entries[0].lpOverlapped == &first,
		entries[1].dwNumberOfBytesTransferred, (unsigned long long)entries[1].lpCompletionKey, entries[1].lpOverlapped == &second);
	BOOL one = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 0);
	printf(" %d %lu %llu %d", one, bytes, (unsigned long long)key, overlapped == NULL);
	several = GetQueuedCompletionStatusEx(port, entries, 8, &removed, 0, FALSE);
	error = GetLastError();
	printf(" none %d %lu\n", several, error);

	// A thread that waits is given what is posted; a wait with a time gives up when it has passed
	Waiter waiter;
	memset(&waiter, 0, sizeof(waiter));
	waiter.Port = port;
	waiter.Timeout = INFINITE;
	HANDLE thread = CreateThread(NULL, 0, Wait, &waiter, 0, NULL);
	Sleep(50);
	PostQueuedCompletionStatus(port, 5, 77, &first);
	WaitForSingleObject(thread, 5000);
	CloseHandle(thread);
	ULONGLONG before = GetTickCount64();
	empty = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 80);
	error = GetLastError();
	ULONGLONG took = GetTickCount64() - before;
	printf("waiter: %d %lu %llu %d timed %d %lu %d\n", waiter.Result, waiter.Bytes, (unsigned long long)waiter.Key, waiter.Overlapped == &first, empty, error, took >= 40 && took < 3000);

	// A file joins a port once, and only one opened for overlapped I/O
	HANDLE server = CreateNamedPipeA("\\\\.\\pipe\\alloy_ports", PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, NULL);
	HANDLE client = CreateFileA("\\\\.\\pipe\\alloy_ports", GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
	HANDLE joined = CreateIoCompletionPort(server, port, 5, 0);
	HANDLE again = CreateIoCompletionPort(server, port, 6, 0);
	DWORD againError = GetLastError();
	HANDLE plain = CreateFileA("ports_tmp.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	HANDLE refused = CreateIoCompletionPort(plain, port, 7, 0);
	DWORD refusedError = GetLastError();
	CloseHandle(plain);
	DeleteFileA("ports_tmp.bin");
	printf("join: %d %d %d %d %lu %d %lu\n", server != INVALID_HANDLE_VALUE, client != INVALID_HANDLE_VALUE, joined == port, again == NULL, againError, refused == NULL, refusedError);

	// A read that had to wait is told of at the port when the bytes come, and so is one that found them there
	char buffer[32];
	OVERLAPPED reading;
	DWORD moved = 99;
	memset(&reading, 0, sizeof(reading));
	memset(buffer, 0, sizeof(buffer));
	BOOL read = ReadFile(server, buffer, sizeof(buffer) - 1, NULL, &reading);
	DWORD readError = GetLastError();
	empty = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 0);
	Send(client, "ping");
	BOOL told = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 5000);
	printf("pending: %d %lu %d then %d %lu %llu %d %s", read, readError, empty, told, bytes, (unsigned long long)key, overlapped == &reading, buffer);
	Send(client, "pong!");
	memset(&reading, 0, sizeof(reading));
	memset(buffer, 0, sizeof(buffer));
	ReadFile(server, buffer, sizeof(buffer) - 1, NULL, &reading);
	told = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 5000);
	printf(" ready %d %lu %llu %d %s\n", told, bytes, (unsigned long long)key, overlapped == &reading, buffer);

	// A file can ask not to be told of what finished at once; what had to wait is still told of
	BOOL modes = SetFileCompletionNotificationModes(server, FILE_SKIP_COMPLETION_PORT_ON_SUCCESS);
	Send(client, "third");
	memset(&reading, 0, sizeof(reading));
	memset(buffer, 0, sizeof(buffer));
	read = ReadFile(server, buffer, sizeof(buffer) - 1, &moved, &reading);
	empty = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 100);
	error = GetLastError();
	printf("skip: %d %d %lu %s %d %lu", modes, read, moved, buffer, empty, error);
	memset(&reading, 0, sizeof(reading));
	memset(buffer, 0, sizeof(buffer));
	read = ReadFile(server, buffer, sizeof(buffer) - 1, NULL, &reading);
	Send(client, "four");
	told = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 5000);
	printf(" waited %d %d %lu %s\n", read, told, bytes, buffer);

	// A cancelled read and one whose other end went away come to the port as failures, with their OVERLAPPED
	memset(&reading, 0, sizeof(reading));
	ReadFile(server, buffer, sizeof(buffer) - 1, NULL, &reading);
	BOOL cancelled = CancelIoEx(server, &reading);
	told = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 5000);
	error = GetLastError();
	printf("failed: %d %d %lu %d", cancelled, told, error, overlapped == &reading);
	memset(&reading, 0, sizeof(reading));
	ReadFile(server, buffer, sizeof(buffer) - 1, NULL, &reading);
	CloseHandle(client);
	told = GetQueuedCompletionStatus(port, &bytes, &key, &overlapped, 5000);
	error = GetLastError();
	printf(" gone %d %lu %d\n", told, error, overlapped == &reading);
	CloseHandle(server);

	// Closing the port lets go of whoever waits on it
	memset(&waiter, 0, sizeof(waiter));
	waiter.Port = port;
	waiter.Timeout = INFINITE;
	thread = CreateThread(NULL, 0, Wait, &waiter, 0, NULL);
	Sleep(100);
	BOOL closed = CloseHandle(port);
	DWORD ended = WaitForSingleObject(thread, 5000);
	CloseHandle(thread);
	printf("closed: %d %lu %d %lu %d\n", closed, ended, waiter.Result, waiter.Error, waiter.Overlapped == NULL);
}

// The page every Windows process has at this address, which Go's clock reads without a call
static void Shared(void)
{
	volatile LONGLONG* interruptTime = (volatile LONGLONG*)0x7FFE0008;
	volatile LONGLONG* systemTime = (volatile LONGLONG*)0x7FFE0014;
	LONGLONG before = *interruptTime;
	Sleep(60);
	LONGLONG elapsed = *interruptTime - before;
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	LONGLONG apart = (((LONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime) - *systemTime;
	if (apart < 0)
		apart = -apart;
	printf("shared: %d %d %lu %x\n", elapsed >= 300000 && elapsed < 30000000, apart < 10000000, *(ULONG*)0x7FFE026C, *(USHORT*)0x7FFE002C);
}

// The parent of a process as a snapshot has it, with the process's name and how many rows there were
static DWORD ParentOf(DWORD id, char* name, size_t capacity, int* rows)
{
	PROCESSENTRY32 entry;
	DWORD parent = 0;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	entry.dwSize = sizeof(entry);
	for (BOOL more = Process32First(snapshot, &entry); more; more = Process32Next(snapshot, &entry))
	{
		(*rows)++;
		if (entry.th32ProcessID != id)
			continue;
		parent = entry.th32ParentProcessID;
		for (size_t i = 0; i < capacity - 1 && entry.szExeFile[i] != 0; i++)
			name[i] = (char)tolower((unsigned char)entry.szExeFile[i]);
	}
	CloseHandle(snapshot);
	return parent;
}

static void Snapshots(void)
{
	char name[MAX_PATH], parentName[MAX_PATH], line[MAX_PATH + 64];
	int rows = 0, parentRows = 0, wideRows = 0;
	memset(name, 0, sizeof(name));
	memset(parentName, 0, sizeof(parentName));
	DWORD parent = ParentOf(GetCurrentProcessId(), name, sizeof(name), &rows);
	ParentOf(parent, parentName, sizeof(parentName), &parentRows);

	PROCESSENTRY32W wide;
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	wide.dwSize = 0;
	BOOL unsized = Process32FirstW(snapshot, &wide);
	DWORD unsizedError = GetLastError();
	wide.dwSize = sizeof(wide);
	BOOL found = FALSE;
	for (BOOL more = Process32FirstW(snapshot, &wide); more; more = Process32NextW(snapshot, &wide))
	{
		wideRows++;
		if (wide.th32ProcessID == GetCurrentProcessId())
			found = _wcsicmp(wide.szExeFile, L"ports.exe") == 0 && wide.cntThreads >= 1;
	}
	DWORD endError = GetLastError();
	BOOL closed = CloseHandle(snapshot);
	printf("snapshot: %s %d %d %d unsized %d %lu wide %d %d end %lu %d", name, rows > 1, parent != 0, parentName[0] != 0, unsized, unsizedError, found, wideRows > 1, endError, closed);

	// A child finds this process as its parent
	STARTUPINFOA startup;
	PROCESS_INFORMATION child;
	DWORD code = 0;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	snprintf(line, sizeof(line), "ports.exe parent %lu", GetCurrentProcessId());
	BOOL created = CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &child);
	WaitForSingleObject(child.hProcess, 20000);
	GetExitCodeProcess(child.hProcess, &code);
	CloseHandle(child.hThread);
	CloseHandle(child.hProcess);
	printf(" child %d %lu\n", created, code);
}

static void Put(const char* path, const char* text)
{
	DWORD moved;
	HANDLE file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	WriteFile(file, text, (DWORD)strlen(text), &moved, NULL);
	CloseHandle(file);
}

static int CompareRows(const void* left, const void* right)
{
	return strcmp((const char*)left, (const char*)right);
}

// A directory's entries read through its handle, which is how Go lists one: a buffer at a time, each entry pointing to the next
static void Listing(void)
{
	CreateDirectoryA("ports_tmp", NULL);
	CreateDirectoryA("ports_tmp\\sub", NULL);
	Put("ports_tmp\\one.txt", "abc");
	Put("ports_tmp\\second file.txt", "0123456789");
	Put("ports_tmp\\z.bin", "");
	HANDLE directory = CreateFileA("ports_tmp", FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);

	static char rows[16][96];
	union { FILE_FULL_DIR_INFO Info; BYTE Bytes[160]; } few;
	int count = 0, calls = 0;
	FILE_INFO_BY_HANDLE_CLASS kind = FileFullDirectoryRestartInfo;
	while (count < 12 && GetFileInformationByHandleEx(directory, kind, &few, sizeof(few)))
	{
		calls++;
		kind = FileFullDirectoryInfo;
		for (FILE_FULL_DIR_INFO* info = &few.Info; count < 12; info = (FILE_FULL_DIR_INFO*)((BYTE*)info + info->NextEntryOffset))
		{
			char name[64];
			int length = WideCharToMultiByte(CP_UTF8, 0, info->FileName, (int)(info->FileNameLength / sizeof(WCHAR)), name, sizeof(name) - 1, NULL, NULL);
			name[length] = 0;
			snprintf(rows[count++], sizeof(rows[0]), "%s%s:%lld", name, (info->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? "/" : "", info->EndOfFile.QuadPart);
			if (info->NextEntryOffset == 0)
				break;
		}
	}
	DWORD endError = GetLastError();
	qsort(rows, (size_t)count, sizeof(rows[0]), CompareRows);
	printf("listing:");
	for (int i = 0; i < count; i++)
		printf(" %s", rows[i]);
	printf(" end %lu several %d\n", endError, calls > 1);

	// The same again from the start in the form that carries file ids, all in one buffer
	union { FILE_ID_BOTH_DIR_INFO Info; BYTE Bytes[2048]; } many;
	int ids = 0, named = 0;
	BOOL listed = GetFileInformationByHandleEx(directory, FileIdBothDirectoryRestartInfo, &many, sizeof(many));
	for (FILE_ID_BOTH_DIR_INFO* info = &many.Info; listed; info = (FILE_ID_BOTH_DIR_INFO*)((BYTE*)info + info->NextEntryOffset))
	{
		ids++;
		if (info->FileNameLength == 7 * sizeof(WCHAR) && memcmp(info->FileName, L"one.txt", 7 * sizeof(WCHAR)) == 0 && info->EndOfFile.QuadPart == 3)
			named++;
		if (info->NextEntryOffset == 0)
			break;
	}
	BOOL more = GetFileInformationByHandleEx(directory, FileIdBothDirectoryInfo, &many, sizeof(many));
	endError = GetLastError();
	DWORD component = 0, flags = 0;
	BOOL volume = GetVolumeInformationByHandleW(directory, NULL, 0, NULL, &component, &flags, NULL, 0);
	CloseHandle(directory);
	DeleteFileA("ports_tmp\\one.txt");
	DeleteFileA("ports_tmp\\second file.txt");
	DeleteFileA("ports_tmp\\z.bin");
	RemoveDirectoryA("ports_tmp\\sub");
	BOOL removed = RemoveDirectoryA("ports_tmp");
	printf("ids: %d %d %d more %d %lu volume %d %lu removed %d\n", listed, ids, named, more, endError, volume, component, removed);
}

typedef LONG (NTAPI* QueryFile)(HANDLE file, void* status, void* information, ULONG length, int kind);
typedef LONG (NTAPI* DelayExecution)(BOOLEAN alertable, LARGE_INTEGER* interval);
typedef LONG (NTAPI* WaitObject)(HANDLE handle, BOOLEAN alertable, LARGE_INTEGER* timeout);
typedef void* (NTAPI* CurrentPeb)(void);
typedef UINT (WINAPI* Period)(UINT milliseconds);

// The calls Go's runtime makes on its way up, and the ways it sleeps
static void Small(void)
{
	ULONGLONG before = GetTickCount64();
	DWORD waited = WaitForSingleObject(GetCurrentProcess(), 80);
	ULONGLONG took = GetTickCount64() - before;
	HANDLE timer = CreateWaitableTimerExW(NULL, NULL, 2, TIMER_ALL_ACCESS);
	LARGE_INTEGER due;
	due.QuadPart = -200000;
	BOOL set = SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
	DWORD fired = WaitForSingleObject(timer, 5000);
	CloseHandle(timer);
	printf("sleeps: %lu %d timer %d %d %lu", waited, took >= 40 && took < 3000, timer != NULL, set, fired);

	HMODULE ntdll = GetModuleHandleA("ntdll.dll");
	DelayExecution delay = (DelayExecution)GetProcAddress(ntdll, "NtDelayExecution");
	WaitObject wait = (WaitObject)GetProcAddress(ntdll, "NtWaitForSingleObject");
	HANDLE never = CreateEventA(NULL, TRUE, FALSE, NULL);
	before = GetTickCount64();
	LONG delayed = delay(FALSE, &due);
	LONG timedOut = wait(never, FALSE, &due);
	took = GetTickCount64() - before;
	SetEvent(never);
	LONG signalled = wait(never, FALSE, NULL);
	CloseHandle(never);
	printf(" native %lx %lx %lx %d\n", delayed, timedOut, signalled, took >= 20 && took < 3000);

	// Whether a handle waits for each read and write is asked of the handle itself
	QueryFile query = (QueryFile)GetProcAddress(ntdll, "NtQueryInformationFile");
	ULONG_PTR status[2];
	ULONG waits = 99, overlaps = 99;
	HANDLE plain = CreateFileA("ports_tmp.bin", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	HANDLE overlapped = CreateFileA("ports_tmp.bin", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
	LONG first = query(plain, status, &waits, sizeof(waits), 16);
	LONG second = query(overlapped, status, &overlaps, sizeof(overlaps), 16);
	CloseHandle(overlapped);
	CloseHandle(plain);
	DeleteFileA("ports_tmp.bin");
	printf("mode: %lx %lx %lx %lx", first, waits, second, overlaps);

	HMODULE winmm = LoadLibraryA("winmm.dll");
	Period begin = (Period)GetProcAddress(winmm, "timeBeginPeriod");
	Period end = (Period)GetProcAddress(winmm, "timeEndPeriod");
	CurrentPeb peb = (CurrentPeb)GetProcAddress(ntdll, "RtlGetCurrentPeb");
	WSADATA data;
	memset(&data, 0, sizeof(data));
	int started = WSAStartup(MAKEWORD(2, 2), &data);
	int stopped = WSACleanup();
	UINT began = begin(1);
	UINT ended = end(1);
	UINT unmatched = end(1);
	printf(" period %u %u %u peb %d boost %d winsock %d %x %d\n", began, ended, unmatched, peb() == (void*)__readgsqword(0x60), SetProcessPriorityBoost(GetCurrentProcess(), TRUE), started, data.wVersion, stopped);
}

int main(int argc, char** argv)
{
	if (argc > 2 && strcmp(argv[1], "parent") == 0)
	{
		char name[MAX_PATH];
		int rows = 0;
		memset(name, 0, sizeof(name));
		return ParentOf(GetCurrentProcessId(), name, sizeof(name), &rows) == strtoul(argv[2], NULL, 10) ? 42 : 41;
	}
	Ports();
	Shared();
	Snapshots();
	Listing();
	Small();
	return 0;
}
