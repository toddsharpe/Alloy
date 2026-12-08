// Handles as Windows makes them: every one a multiple of four, the two low bits a program's own to keep flags in, which each call that takes a handle passes over. A command interpreter keeps what it knows of a program it started in those bits of the program's handle
#include <stdio.h>
#include <windows.h>

static HANDLE Tagged(HANDLE handle, int bits)
{
	return (HANDLE)((ULONG_PTR)handle | (ULONG_PTR)bits);
}

static HANDLE Show(const char* what, HANDLE handle)
{
	printf("%s: %s, low bits %d\n", what, handle != NULL && handle != INVALID_HANDLE_VALUE ? "made" : "none", (int)((ULONG_PTR)handle & 3));
	return handle;
}

static DWORD WINAPI Nothing(PVOID parameter)
{
	(void)parameter;
	return 0;
}

static void Kinds(void)
{
	HANDLE read = NULL;
	HANDLE write = NULL;
	HANDLE copy = NULL;
	char text[8] = { 0 };
	DWORD moved = 0;
	HANDLE event = Show("event", CreateEventW(NULL, TRUE, FALSE, NULL));
	Show("mutex", CreateMutexW(NULL, FALSE, NULL));
	Show("semaphore", CreateSemaphoreW(NULL, 0, 1, NULL));
	HANDLE file = Show("file", CreateFileW(L"corpus\\fox.txt", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL));
	Show("mapping", CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, NULL));
	CreatePipe(&read, &write, NULL, 0);
	Show("pipe to read", read);
	Show("pipe to write", write);
	HANDLE thread = Show("thread", CreateThread(NULL, 0, Nothing, NULL, 0, NULL));
	Show("this process", OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, GetCurrentProcessId()));
	DuplicateHandle(GetCurrentProcess(), event, GetCurrentProcess(), &copy, 0, FALSE, DUPLICATE_SAME_ACCESS);
	Show("duplicate", copy);
	Show("standard output", GetStdHandle(STD_OUTPUT_HANDLE));

	printf("set through bit 1: %d\n", SetEvent(Tagged(event, 1)));
	printf("wait on the handle itself: %lu\n", WaitForSingleObject(event, 0));
	printf("wait through bit 2: %lu\n", WaitForSingleObject(Tagged(copy, 2), 0));
	printf("reset through both: %d\n", ResetEvent(Tagged(event, 3)));
	printf("wait after: %lu\n", WaitForSingleObject(event, 0));
	printf("thread through bit 1: %lu\n", WaitForSingleObject(Tagged(thread, 1), 5000));
	printf("write through bit 2: %d", WriteFile(Tagged(write, 2), "pipe", 4, &moved, NULL));
	printf(" %lu\n", moved);
	printf("read through bit 1: %d", ReadFile(Tagged(read, 1), text, 4, &moved, NULL));
	printf(" %lu %s\n", moved, text);
	printf("file through both: %d", ReadFile(Tagged(file, 3), text, 3, &moved, NULL));
	text[3] = 0;
	printf(" %lu %s\n", moved, text);
	printf("close through both: %d\n", CloseHandle(Tagged(copy, 3)));
	printf("close again: %d\n", CloseHandle(copy));
}

// What a command interpreter does: it waits for the program and asks how it ended through a handle with its own flags in it
static void Child(void)
{
	wchar_t line[] = L"cmd.exe /c exit 3";
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION started = { 0 };
	DWORD code = 0;
	if (!CreateProcessW(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &startup, &started))
	{
		printf("child: not started, %lu\n", GetLastError());
		return;
	}
	Show("child", started.hProcess);
	Show("its thread", started.hThread);
	printf("wait through bit 1: %lu\n", WaitForSingleObject(Tagged(started.hProcess, 1), 30000));
	printf("exit code through bit 2: %d", GetExitCodeProcess(Tagged(started.hProcess, 2), &code));
	printf(" %lu\n", code);
	CloseHandle(started.hThread);
	printf("close through bit 1: %d\n", CloseHandle(Tagged(started.hProcess, 1)));
}

int main(void)
{
	Kinds();
	fflush(stdout);
	Child();
	return 0;
}
