// Processes, pipes, waits that take calls, reads and writes at offsets and without waiting, and file mappings: what the host does itself, which must match Windows line for line
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

// This program run again as the child of itself: what it prints goes to the pipe its parent reads
static int Child(int argc, char** argv)
{
	const char* mode = argc > 2 ? argv[2] : "";
	if (strcmp(mode, "echo") == 0)
	{
		char input[256];
		size_t length = fread(input, 1, sizeof(input) - 1, stdin);
		while (length > 0 && (input[length - 1] == '\n' || input[length - 1] == '\r'))
			length--;
		input[length] = 0;
		for (size_t i = 0; i < length; i++)
			input[i] = (char)toupper((unsigned char)input[i]);
		const char* variable = getenv("PROC_TEST");
		printf("child:");
		for (int i = 3; i < argc; i++)
			printf(" [%s]", argv[i]);
		printf(" env=%s input=%s\n", variable != NULL ? variable : "(none)", input);
		return 42;
	}
	if (strcmp(mode, "env") == 0)
	{
		const char* alpha = getenv("ALPHA");
		const char* beta = getenv("BETA");
		const char* inherited = getenv("PROC_TEST");
		printf("child: ALPHA=%s BETA=%s PROC_TEST=%s\n", alpha != NULL ? alpha : "(none)", beta != NULL ? beta : "(none)", inherited != NULL ? inherited : "(none)");
		return 0;
	}
	if (strcmp(mode, "cwd") == 0)
	{
		char directory[MAX_PATH];
		GetCurrentDirectoryA(sizeof(directory), directory);
		const char* last = strrchr(directory, '\\');
		printf("child: in %s\n", last != NULL ? last + 1 : directory);
		return 3;
	}
	if (strcmp(mode, "wait") == 0)
	{
		char byte;
		while (fread(&byte, 1, 1, stdin) == 1)
		{
		}
		return 7;
	}
	return 99;
}

typedef struct
{
	PROCESS_INFORMATION Process;
	HANDLE Input;
	HANDLE Output;
} Started;

// Starts the child with its input and output on pipes, whose other ends stay here and are not inherited
static BOOL Start(const char* arguments, void* environment, const char* directory, Started* started)
{
	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
	HANDLE inRead, outWrite;
	char line[512];
	STARTUPINFOA startup;
	CreatePipe(&inRead, &started->Input, &inherit, 0);
	CreatePipe(&started->Output, &outWrite, &inherit, 0);
	SetHandleInformation(started->Input, HANDLE_FLAG_INHERIT, 0);
	SetHandleInformation(started->Output, HANDLE_FLAG_INHERIT, 0);
	snprintf(line, sizeof(line), "proc.exe child %s", arguments);
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = inRead;
	startup.hStdOutput = outWrite;
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	BOOL created = CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, environment, directory, &startup, &started->Process);
	CloseHandle(inRead);
	CloseHandle(outWrite);
	return created;
}

// Gives the child its input, reads everything it prints, and waits for it; returns its exit code
static DWORD Finish(Started* started, const char* input, char* output, size_t capacity)
{
	DWORD moved, code = 0;
	size_t total = 0;
	if (input != NULL)
		WriteFile(started->Input, input, (DWORD)strlen(input), &moved, NULL);
	CloseHandle(started->Input);
	while (total < capacity - 1 && ReadFile(started->Output, output + total, (DWORD)(capacity - 1 - total), &moved, NULL) && moved != 0)
		total += moved;
	while (total > 0 && (output[total - 1] == '\n' || output[total - 1] == '\r'))
		total--;
	output[total] = 0;
	DWORD waited = WaitForSingleObject(started->Process.hProcess, 20000);
	GetExitCodeProcess(started->Process.hProcess, &code);
	CloseHandle(started->Process.hThread);
	CloseHandle(started->Process.hProcess);
	CloseHandle(started->Output);
	return waited == WAIT_OBJECT_0 ? code : 0xDEAD;
}

static void Children(void)
{
	Started started;
	char output[512];
	char block[512];
	char root[MAX_PATH];
	DWORD code;

	SetEnvironmentVariableA("PROC_TEST", "inherited");
	BOOL created = Start("echo \"two words\" three", NULL, NULL, &started);
	code = created ? Finish(&started, "hello child\n", output, sizeof(output)) : 0;
	printf("children: %d %lu [%s]\n", created, code, created ? output : "");

	// An environment of the caller's choosing replaces the inherited one; Windows itself wants SystemRoot kept
	GetEnvironmentVariableA("SystemRoot", root, sizeof(root));
	int length = sprintf(block, "ALPHA=1%cBETA=two%cSystemRoot=%s%c", 0, 0, root, 0);
	block[length] = 0;
	created = Start("env", block, NULL, &started);
	code = created ? Finish(&started, NULL, output, sizeof(output)) : 0;
	printf("%d %lu [%s]\n", created, code, created ? output : "");

	created = Start("cwd", NULL, "corpus", &started);
	code = created ? Finish(&started, NULL, output, sizeof(output)) : 0;
	printf("%d %lu [%s]\n", created, code, created ? output : "");

	// A running child is still active and its handle is not signaled; it ends when its input does
	created = Start("wait", NULL, NULL, &started);
	DWORD early = WaitForSingleObject(started.Process.hProcess, 100);
	DWORD active = 0;
	GetExitCodeProcess(started.Process.hProcess, &active);
	BOOL sameId = GetProcessId(started.Process.hProcess) == started.Process.dwProcessId && started.Process.dwProcessId != GetCurrentProcessId();
	code = Finish(&started, NULL, output, sizeof(output));
	printf("running: %lu %lu %d then %lu\n", early, active, sameId, code);

	STARTUPINFOA startup;
	PROCESS_INFORMATION process;
	char missing[] = "no_such_program.exe argument";
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	created = CreateProcessA(NULL, missing, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &process);
	DWORD error = GetLastError();
	printf("missing: %d %lu\n", created, error);
}

static int s_order[4];
static int s_orderCount;
static HANDLE s_ready;
static DWORD s_completedError = 99, s_completedBytes = 99;

static void CALLBACK Note(ULONG_PTR parameter)
{
	s_order[s_orderCount++] = (int)parameter;
}

static DWORD WINAPI Sleeper(LPVOID parameter)
{
	(void)parameter;
	SetEvent(s_ready);
	return SleepEx(INFINITE, TRUE) + (DWORD)s_order[2];
}

static void CALLBACK Completed(DWORD error, DWORD bytes, LPOVERLAPPED overlapped)
{
	(void)overlapped;
	s_completedError = error;
	s_completedBytes = bytes;
}

static void Pipes(void)
{
	HANDLE read, write;
	char buffer[64];
	DWORD moved, empty, full, left;

	CreatePipe(&read, &write, NULL, 0);
	PeekNamedPipe(read, NULL, 0, NULL, &empty, NULL);
	WriteFile(write, "abcde", 5, &moved, NULL);
	PeekNamedPipe(read, NULL, 0, NULL, &full, NULL);
	memset(buffer, 0, sizeof(buffer));
	ReadFile(read, buffer, 3, &moved, NULL);
	PeekNamedPipe(read, NULL, 0, NULL, &left, NULL);
	CloseHandle(write);
	ReadFile(read, buffer + 8, 16, &moved, NULL);
	BOOL more = ReadFile(read, buffer + 16, 16, &moved, NULL);
	DWORD error = GetLastError();
	printf("pipes: %lu %lu %s %lu %s %d %lu\n", empty, full, buffer, left, buffer + 8, more, error);
	CloseHandle(read);

	// Reads and writes at places in a file, on a handle that waits for each
	HANDLE file = CreateFileA("proc_tmp.bin", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	OVERLAPPED at;
	DWORD written, counted = 0;
	memset(&at, 0, sizeof(at));
	WriteFile(file, "0123456789", 10, &written, &at);
	at.Offset = 4;
	WriteFile(file, "XY", 2, &moved, &at);
	at.Offset = 3;
	memset(buffer, 0, sizeof(buffer));
	ReadFile(file, buffer, 4, &moved, &at);
	BOOL result = GetOverlappedResult(file, &at, &counted, FALSE);
	at.Offset = 100;
	BOOL beyond = ReadFile(file, buffer + 8, 4, NULL, &at);
	error = GetLastError();
	printf("offsets: %lu %s %lu %d %lu beyond %d %lu\n", written, buffer, moved, result, counted, beyond, error);

	// Calls queued to a thread run when it waits alertably, in order, and that ends the wait
	QueueUserAPC(Note, GetCurrentThread(), 1);
	QueueUserAPC(Note, GetCurrentThread(), 2);
	DWORD first = SleepEx(0, TRUE);
	DWORD second = SleepEx(0, TRUE);
	HANDLE never = CreateEventA(NULL, TRUE, FALSE, NULL);
	DWORD third = WaitForSingleObjectEx(never, 20, TRUE);
	s_ready = CreateEventA(NULL, TRUE, FALSE, NULL);
	HANDLE thread = CreateThread(NULL, 0, Sleeper, NULL, 0, NULL);
	WaitForSingleObject(s_ready, 5000);
	QueueUserAPC(Note, thread, 100);
	WaitForSingleObject(thread, 5000);
	DWORD slept = 0;
	GetExitCodeThread(thread, &slept);
	printf("calls: %lu %lu %lu order %d %d other %lu\n", first, second, third, s_order[0], s_order[1], slept);
	CloseHandle(thread);

	// A read that ends by calling a routine, on a handle opened for that
	HANDLE again = CreateFileA("proc_tmp.bin", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, NULL);
	memset(&at, 0, sizeof(at));
	at.Offset = 2;
	memset(buffer, 0, sizeof(buffer));
	BOOL began = ReadFileEx(again, buffer, 5, &at, Completed);
	DWORD waited = SleepEx(5000, TRUE);
	printf("routine: %d %lu error %lu bytes %lu [%s]\n", began, waited, s_completedError, s_completedBytes, buffer);
	CloseHandle(again);
	CloseHandle(file);

	// A pipe opened for overlapped use: a read with nothing to read stays pending until there is, or until it is cancelled
	char name[64];
	sprintf(name, "\\\\.\\pipe\\alloy_proc_%lu", GetCurrentProcessId());
	HANDLE server = CreateNamedPipeA(name, PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, NULL);
	HANDLE client = CreateFileA(name, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	OVERLAPPED pending;
	memset(&pending, 0, sizeof(pending));
	pending.hEvent = never;
	BOOL connected = ConnectNamedPipe(server, &pending);
	DWORD connectError = GetLastError();
	memset(buffer, 0, sizeof(buffer));
	began = ReadFile(server, buffer, 16, NULL, &pending);
	DWORD beginError = GetLastError();
	DWORD before = WaitForSingleObject(pending.hEvent, 30);
	WriteFile(client, "ping", 4, &moved, NULL);
	DWORD after = WaitForSingleObject(pending.hEvent, 5000);
	counted = 0;
	result = GetOverlappedResult(server, &pending, &counted, FALSE);
	printf("pending: %d %lu %d %lu %lu %lu %d %lu %s\n", connected, connectError, began, beginError, before, after, result, counted, buffer);

	ReadFile(server, buffer, 16, NULL, &pending);
	BOOL cancelled = CancelIoEx(server, &pending);
	result = GetOverlappedResult(server, &pending, &counted, TRUE);
	error = GetLastError();
	CloseHandle(client);
	began = ReadFile(server, buffer, 16, NULL, &pending);
	beginError = GetLastError();
	printf("cancelled: %d %d %lu broken %d %lu\n", cancelled, result, error, began, beginError);
	CloseHandle(server);

	// A pipe that goes both ways, and a name nobody made
	strcat(name, "_both");
	server = CreateNamedPipeA(name, PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0, NULL);
	client = CreateFileA(name, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
	memset(buffer, 0, sizeof(buffer));
	WriteFile(client, "up", 2, &moved, NULL);
	ReadFile(server, buffer, 16, &moved, NULL);
	WriteFile(server, "down", 4, &moved, NULL);
	ReadFile(client, buffer + 8, 16, &moved, NULL);
	HANDLE absent = CreateFileA("\\\\.\\pipe\\alloy_proc_absent", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	error = GetLastError();
	printf("duplex: %s %s absent %d %lu\n", buffer, buffer + 8, absent == INVALID_HANDLE_VALUE, error);
	CloseHandle(client);
	CloseHandle(server);
	CloseHandle(never);
}

static unsigned char Pattern(size_t index)
{
	return (unsigned char)(index * 7 + 3);
}

static void Mappings(void)
{
	enum { Size = 100000 };
	unsigned char* bytes = (unsigned char*)malloc(Size);
	DWORD moved;
	for (size_t i = 0; i < Size; i++)
		bytes[i] = Pattern(i);
	HANDLE file = CreateFileA("proc_tmp.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	WriteFile(file, bytes, Size, &moved, NULL);
	free(bytes);

	// A view outlives the mapping's handle, and is the file's bytes
	HANDLE mapping = CreateFileMappingA(file, NULL, PAGE_READONLY, 0, 0, NULL);
	const unsigned char* view = (const unsigned char*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
	CloseHandle(mapping);
	unsigned long sum = 0;
	for (size_t i = 0; view != NULL && i < Size; i++)
		sum += view[i];
	int byte = view != NULL ? view[65537] : -1;
	BOOL unmapped = UnmapViewOfFile(view);
	BOOL twice = UnmapViewOfFile(view);
	DWORD error = GetLastError();
	printf("mapped: %lu %d %d %d %lu\n", sum, byte, unmapped, twice, error);

	// A writable view at an offset reaches the file when it is flushed; offsets go by 64 KB
	mapping = CreateFileMappingA(file, NULL, PAGE_READWRITE, 0, 0, NULL);
	unsigned char* writable = (unsigned char*)MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 65536, 100);
	int there = writable != NULL ? writable[5] == Pattern(65541) : -1;
	if (writable != NULL)
		memcpy(writable + 10, "MAPPED", 6);
	BOOL flushed = FlushViewOfFile(writable, 0);
	UnmapViewOfFile(writable);
	char text[16];
	memset(text, 0, sizeof(text));
	SetFilePointer(file, 65546, NULL, FILE_BEGIN);
	ReadFile(file, text, 6, &moved, NULL);
	void* unaligned = MapViewOfFile(mapping, FILE_MAP_READ, 0, 4096, 100);
	error = GetLastError();
	CloseHandle(mapping);
	printf("views: %d %d %s unaligned %d %lu\n", there, flushed, text, unaligned != NULL, error);

	// A mapping larger than its file grows the file, with zeros
	mapping = CreateFileMappingA(file, NULL, PAGE_READWRITE, 0, 200000, NULL);
	DWORD grown = GetFileSize(file, NULL);
	view = (const unsigned char*)MapViewOfFile(mapping, FILE_MAP_READ, 0, 131072, 0);
	int last = view != NULL ? view[200000 - 131072 - 1] : -1;
	UnmapViewOfFile(view);
	CloseHandle(mapping);
	HANDLE nothing = CreateFileA("proc_empty.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	mapping = CreateFileMappingA(nothing, NULL, PAGE_READONLY, 0, 0, NULL);
	error = GetLastError();
	CloseHandle(nothing);
	printf("grown: %lu %d empty %d %lu\n", grown, last, mapping != NULL, error);

	// Memory with a name and no file: every view of it is the same bytes
	char name[64];
	sprintf(name, "alloy_proc_shared_%lu", GetCurrentProcessId());
	HANDLE shared = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, name);
	DWORD firstError = GetLastError();
	HANDLE second = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, name);
	DWORD secondError = GetLastError();
	char* one = (char*)MapViewOfFile(shared, FILE_MAP_ALL_ACCESS, 0, 0, 0);
	const char* other = (const char*)MapViewOfFile(second, FILE_MAP_READ, 0, 0, 0);
	if (one != NULL)
		strcpy(one, "shared words");
	HANDLE opened = OpenFileMappingA(FILE_MAP_READ, FALSE, "alloy_proc_nothing");
	error = GetLastError();
	printf("shared: %lu %lu [%s] %d %lu\n", firstError, secondError, other != NULL ? other : "", opened != NULL, error);
	UnmapViewOfFile(one);
	UnmapViewOfFile(other);
	CloseHandle(shared);
	CloseHandle(second);

	// A second handle to an open file shares its position and outlives the first
	HANDLE twin = NULL;
	unsigned char a[4], b[4], c[4];
	SetFilePointer(file, 0, NULL, FILE_BEGIN);
	BOOL duplicated = DuplicateHandle(GetCurrentProcess(), file, GetCurrentProcess(), &twin, 0, FALSE, DUPLICATE_SAME_ACCESS);
	ReadFile(file, a, 4, &moved, NULL);
	ReadFile(twin, b, 4, &moved, NULL);
	CloseHandle(file);
	BOOL still = ReadFile(twin, c, 4, &moved, NULL);
	CloseHandle(twin);
	BOOL deleted = DeleteFileA("proc_tmp.bin");
	DeleteFileA("proc_empty.bin");
	printf("twin: %d %d %d %d %d deleted %d\n", duplicated, a[0], b[0], still, c[0], deleted);
}

typedef struct { union { LONG Status; PVOID Pointer; } u; ULONG_PTR Information; } IoStatus;
typedef LONG (NTAPI* NativeTransfer)(HANDLE file, HANDLE event, PVOID routine, PVOID context, IoStatus* status, PVOID buffer, ULONG length, LARGE_INTEGER* offset, ULONG* key);
typedef ULONG (NTAPI* NativeError)(LONG status);

// The native calls beneath ReadFile and WriteFile, which Rust's standard library uses directly, and status codes as errors
static void Native(void)
{
	HMODULE ntdll = GetModuleHandleA("ntdll.dll");
	NativeTransfer write = (NativeTransfer)GetProcAddress(ntdll, "NtWriteFile");
	NativeTransfer read = (NativeTransfer)GetProcAddress(ntdll, "NtReadFile");
	NativeError toError = (NativeError)GetProcAddress(ntdll, "RtlNtStatusToDosError");
	HANDLE file = CreateFileA("proc_tmp.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	IoStatus status;
	LARGE_INTEGER offset;
	char text[] = "native bytes";
	char buffer[16];
	memset(buffer, 0, sizeof(buffer));
	LONG wrote = write(file, NULL, NULL, NULL, &status, text, 12, NULL, NULL);
	ULONG_PTR written = status.Information;
	offset.QuadPart = 7;
	LONG got = read(file, NULL, NULL, NULL, &status, buffer, 5, &offset, NULL);
	ULONG_PTR count = status.Information;
	offset.QuadPart = 50;
	LONG beyond = read(file, NULL, NULL, NULL, &status, buffer + 8, 5, &offset, NULL);
	CloseHandle(file);
	DeleteFileA("proc_tmp.bin");
	ULONG notFound = toError((LONG)0xC0000034), end = toError((LONG)0xC0000011), broken = toError((LONG)0xC000014B), denied = toError((LONG)0xC0000022);
	printf("native: %lx %lu %lx %lu %s %lx errors %lu %lu %lu %lu\n", wrote, (unsigned long)written, got, (unsigned long)count, buffer, beyond, notFound, end, broken, denied);
	printf("machine: drive %d fiber %d\n", (GetLogicalDrives() & 4) != 0, IsThreadAFiber());
}

// The calls that take a path as bytes: the directory, a full path and its last part, a search, a temporary name and variables written out
static void Names(void)
{
	char directory[MAX_PATH], full[MAX_PATH], tiny[4], temporary[MAX_PATH], expanded[64];
	char* part = NULL;
	WIN32_FIND_DATAA found;
	DWORD length = GetCurrentDirectoryA(sizeof(directory), directory);
	DWORD fullLength = GetFullPathNameA("corpus\\fox.txt", sizeof(full), full, &part);
	BOOL under = fullLength == length + 15 && strncmp(full, directory, length) == 0;
	DWORD needed = GetFullPathNameA("corpus\\fox.txt", sizeof(tiny), tiny, NULL);
	int count = 0;
	HANDLE find = FindFirstFileA("corpus\\*.txt", &found);
	for (BOOL more = find != INVALID_HANDLE_VALUE; more; more = FindNextFileA(find, &found))
		count++;
	FindClose(find);
	UINT number = GetTempFileNameA(".", "pr", 0, temporary);
	BOOL made = GetFileAttributesA(temporary) != INVALID_FILE_ATTRIBUTES;
	BOOL shaped = strncmp(temporary, ".\\pr", 4) == 0 && strcmp(temporary + strlen(temporary) - 4, ".tmp") == 0;
	BOOL removed = DeleteFileA(temporary);
	SetEnvironmentVariableA("PROC_NAME", "value");
	ExpandEnvironmentStringsA("a %PROC_NAME% b %PROC_NONE%", expanded, sizeof(expanded));
	printf("names: %d %s %lu files %d temp %d %d %d %d [%s]\n", under, part, needed - fullLength, count, number != 0, made, shaped, removed, expanded);
}

int main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "child") == 0)
		return Child(argc, argv);
	Children();
	Pipes();
	Mappings();
	Native();
	Names();
	return 0;
}
