// The names of devices as the file calls see them, the console's and the null device's, which a command interpreter looks up as it would a file before it copies from one; the null device read, written and given to a child; and the handlers a program sets for what its console tells it
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>

// The full path of a file is the machine's own, so only what a device's says is shown
static void Full(const wchar_t* name)
{
	wchar_t full[MAX_PATH] = L"";
	wchar_t* part = NULL;
	DWORD length = GetFullPathNameW(name, MAX_PATH, full, &part);
	if (length == 0)
		printf("full path of %ls: none, %lu\n", name, GetLastError());
	else if (wcsncmp(full, L"\\\\.\\", 4) != 0)
		printf("full path of %ls: a file's\n", name);
	else
		printf("full path of %ls: %lu %ls, name %ls\n", name, length, full, part != NULL ? part : L"(none)");
}

static void Attributes(const wchar_t* name)
{
	WIN32_FILE_ATTRIBUTE_DATA data;
	DWORD attributes = GetFileAttributesW(name);
	if (attributes == INVALID_FILE_ATTRIBUTES)
		printf("attributes of %ls: none, %lu\n", name, GetLastError());
	else
		printf("attributes of %ls: %lx\n", name, attributes);
	if (!GetFileAttributesExW(name, GetFileExInfoStandard, &data))
		printf("  asked for with its size: none, %lu\n", GetLastError());
	else
		printf("  asked for with its size: %lx, %lu\n", data.dwFileAttributes, data.nFileSizeLow);
}

static void Find(const wchar_t* name)
{
	WIN32_FIND_DATAW data;
	HANDLE find = FindFirstFileW(name, &data);
	if (find == INVALID_HANDLE_VALUE)
	{
		printf("search for %ls: none, %lu\n", name, GetLastError());
		return;
	}
	printf("search for %ls: %ls, attributes %lx, size %lu", name, data.cFileName, data.dwFileAttributes, data.nFileSizeLow);
	printf(", another %d", FindNextFileW(find, &data));
	printf(" %lu\n", GetLastError());
	FindClose(find);
}

// The null device opened as a file: what is written is taken and gone, a read finds the end, and it is a character device with no size, place or facts to ask for
static void Null(void)
{
	char text[16] = "untouched";
	DWORD moved = 99;
	LARGE_INTEGER size;
	BY_HANDLE_FILE_INFORMATION facts;
	HANDLE nul = CreateFileW(L"nul", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	printf("nul opened: %s\n", nul != INVALID_HANDLE_VALUE ? "yes" : "no");
	printf("its type: %lu\n", GetFileType(nul));
	printf("written: %d", WriteFile(nul, "dropped", 7, &moved, NULL));
	printf(" %lu\n", moved);
	moved = 99;
	printf("read: %d", ReadFile(nul, text, sizeof(text), &moved, NULL));
	printf(" %lu %s\n", moved, text);
	SetLastError(0);
	printf("size: %lx", GetFileSize(nul, NULL));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("size as a large number: %d", GetFileSizeEx(nul, &size));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("moved to 5: %lx", SetFilePointer(nul, 5, NULL, FILE_BEGIN));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("flushed: %d", FlushFileBuffers(nul));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("asked about: %d", GetFileInformationByHandle(nul, &facts));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("ended here: %d", SetEndOfFile(nul));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("a console's mode: %d", GetConsoleMode(nul, &moved));
	printf(" %lu\n", GetLastError());
	printf("closed: %d\n", CloseHandle(nul));
}

static void Open(const wchar_t* name, DWORD access, DWORD disposition, const char* how)
{
	SetLastError(0);
	HANDLE file = CreateFileW(name, access, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, disposition, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD error = GetLastError();
	printf("%ls %s: %s, %lu", name, how, file != INVALID_HANDLE_VALUE ? "opened" : "not opened", error);
	if (file != INVALID_HANDLE_VALUE)
	{
		printf(", type %lu", GetFileType(file));
		CloseHandle(file);
	}
	printf("\n");
}

// The C runtime's streams on the null device, which it takes for a terminal as it takes any character device
static void Streams(void)
{
	FILE* out = fopen("nul", "w");
	printf("fopen to write: %s\n", out != NULL ? "yes" : "no");
	if (out != NULL)
	{
		printf("  a terminal to the runtime: %d\n", _isatty(_fileno(out)) != 0);
		printf("  printed: %d\n", fprintf(out, "nothing to see"));
		printf("  closed: %d\n", fclose(out));
	}
	FILE* in = fopen("NUL", "r");
	printf("fopen to read: %s\n", in != NULL ? "yes" : "no");
	if (in != NULL)
	{
		printf("  first character: %d\n", fgetc(in));
		printf("  at its end: %d\n", feof(in) != 0);
		fclose(in);
	}
	SetLastError(0);
	printf("deleted: %d", DeleteFileW(L"nul"));
	printf(" %lu\n", GetLastError());
}

// A program given the null device for its input and its output reads no answer and prints nowhere, and says which by how it ends
static void Child(void)
{
	SECURITY_ATTRIBUTES inherit = { sizeof(inherit), NULL, TRUE };
	HANDLE nul = CreateFileW(L"nul", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, NULL);
	wchar_t line[] = L"cmd.exe /c echo unseen& set /p answer=& if defined answer (exit 5) else (exit 7)";
	STARTUPINFOW startup = { sizeof(startup) };
	PROCESS_INFORMATION started = { 0 };
	DWORD code = 0;
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = nul;
	startup.hStdOutput = nul;
	startup.hStdError = nul;
	fflush(stdout);
	if (!CreateProcessW(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &started))
	{
		printf("child: not started, %lu\n", GetLastError());
		return;
	}
	WaitForSingleObject(started.hProcess, 30000);
	GetExitCodeProcess(started.hProcess, &code);
	printf("child with nul for its streams ended with %lu\n", code);
	CloseHandle(started.hThread);
	CloseHandle(started.hProcess);
	CloseHandle(nul);
}

static BOOL WINAPI First(DWORD event)
{
	(void)event;
	return FALSE;
}

static BOOL WINAPI Second(DWORD event)
{
	(void)event;
	return TRUE;
}

static void Handlers(void)
{
	printf("set: %d\n", SetConsoleCtrlHandler(First, TRUE));
	printf("set again: %d\n", SetConsoleCtrlHandler(First, TRUE));
	printf("taken away: %d\n", SetConsoleCtrlHandler(First, FALSE));
	printf("and its second setting: %d\n", SetConsoleCtrlHandler(First, FALSE));
	SetLastError(0);
	printf("one that is not set: %d", SetConsoleCtrlHandler(First, FALSE));
	printf(" %lu\n", GetLastError());
	SetLastError(0);
	printf("one never set: %d", SetConsoleCtrlHandler(Second, FALSE));
	printf(" %lu\n", GetLastError());
	printf("Ctrl+C ignored: %d\n", SetConsoleCtrlHandler(NULL, TRUE));
	printf("and heeded again: %d\n", SetConsoleCtrlHandler(NULL, FALSE));
}

int main(void)
{
	static const wchar_t* const names[] = { L"con", L"CON", L"Con:", L"conin$", L"CONOUT$", L"\\\\.\\con", L"corpus\\con", L"nowhere\\con", L"con.txt", L"console", L"corpus\\fox.txt", L"nul", L"NUL", L"Nul:", L"\\\\.\\nul", L"corpus\\nul", L"nowhere\\nul", L"nul.txt", L"null" };
	for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
		Full(names[i]);
	Attributes(L"con");
	Attributes(L"CONIN$");
	Attributes(L"conout$");
	Attributes(L"console");
	Attributes(L"nul");
	Attributes(L"corpus\\nul");
	Attributes(L"nowhere\\nul");
	Find(L"con");
	Find(L"CON");
	Find(L"conin$");
	Find(L"console");
	Find(L"nul");
	Find(L"corpus\\nul");
	Null();
	Open(L"NUL", GENERIC_WRITE, CREATE_ALWAYS, "made anew");
	Open(L"nul", GENERIC_WRITE, CREATE_NEW, "made only if new");
	Open(L"nul", GENERIC_WRITE, TRUNCATE_EXISTING, "emptied");
	Open(L"nul:", GENERIC_READ, OPEN_EXISTING, "with a colon");
	Open(L"\\\\.\\NUL", GENERIC_READ, OPEN_EXISTING, "as a device");
	Open(L"corpus\\nul", GENERIC_READ, OPEN_EXISTING, "in a directory");
	Open(L"nowhere\\nul", GENERIC_READ, OPEN_EXISTING, "in no directory");
	Open(L"nul.txt", GENERIC_READ, OPEN_EXISTING, "with an extension");
	Streams();
	Child();
	Handlers();
	return 0;
}
