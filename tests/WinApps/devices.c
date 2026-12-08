// The console's names as the file calls see them: devices whatever directory they are asked about, which a command interpreter looks up as it would a file before it copies from one. And the handlers a program sets for what its console tells it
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
	static const wchar_t* const names[] = { L"con", L"CON", L"Con:", L"conin$", L"CONOUT$", L"\\\\.\\con", L"corpus\\con", L"nowhere\\con", L"con.txt", L"console", L"corpus\\fox.txt" };
	for (int i = 0; i < (int)(sizeof(names) / sizeof(names[0])); i++)
		Full(names[i]);
	Attributes(L"con");
	Attributes(L"CONIN$");
	Attributes(L"conout$");
	Attributes(L"console");
	Find(L"con");
	Find(L"CON");
	Find(L"conin$");
	Find(L"console");
	Handlers();
	return 0;
}
