// The registry as a program uses it: keys made, opened, listed and deleted under HKEY_CURRENT_USER\Software, values of each type written and read back in both widths, the sizes and errors the calls give, a child process reading what its parent wrote, and the keys Windows keeps for every program to read
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

#define ROOT L"Software\\AlloyWinTest"

static HKEY Make(HKEY parent, const wchar_t* name)
{
	HKEY key = NULL;
	RegCreateKeyExW(parent, name, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &key, NULL);
	return key;
}

static LONG Opens(HKEY parent, const wchar_t* name)
{
	HKEY key = NULL;
	LONG result = RegOpenKeyExW(parent, name, 0, KEY_READ, &key);
	if (result == ERROR_SUCCESS)
		RegCloseKey(key);
	return result;
}

static void Keys(void)
{
	HKEY root = NULL, child = NULL, again = NULL;
	DWORD how = 0;
	LONG missing = Opens(HKEY_CURRENT_USER, ROOT);
	LONG made = RegCreateKeyExW(HKEY_CURRENT_USER, ROOT, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &root, &how);
	DWORD first = how;
	LONG deep = RegCreateKeyExW(root, L"One\\Two\\Three", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &child, &how);
	DWORD second = how;
	LONG reopened = RegCreateKeyExW(root, L"one\\TWO", 0, NULL, 0, KEY_READ, NULL, &again, &how);
	printf("keys: missing %ld, made %ld how %lu, deep %ld how %lu, again %ld how %lu\n", missing, made, first, deep, second, reopened, how);
	RegCloseKey(child);
	RegCloseKey(again);
	LONG empty = Opens(root, L"");
	LONG null = Opens(root, NULL);
	LONG slash = Opens(root, L"\\One");
	LONG trailing = Opens(root, L"One\\");
	LONG doubled = Opens(root, L"One\\\\Two");
	LONG absent = Opens(root, L"One\\Nope\\Three");
	LONG badHandle = Opens((HKEY)(ULONG_PTR)0x1234, L"x");
	LONG noResult = RegOpenKeyExW(root, L"One", 0, KEY_READ, NULL);
	printf("open: empty %ld, null %ld, slash %ld, trailing %ld, doubled %ld, absent %ld, bad handle %ld, no result %ld\n", empty, null, slash, trailing, doubled, absent, badHandle, noResult);
	RegCloseKey(root);
}

static void Show(HKEY key, const wchar_t* name)
{
	BYTE data[64];
	DWORD type = 99, size = sizeof(data);
	memset(data, 0xEE, sizeof(data));
	LONG result = RegQueryValueExW(key, name, NULL, &type, data, &size);
	printf("  %ls: %ld type %lu size %lu", name != NULL ? name : L"(default)", result, type, size);
	for (DWORD i = 0; result == ERROR_SUCCESS && i < size && i < 16; i++)
		printf(" %02X", data[i]);
	printf("\n");
}

// Every byte of a value and the two after them, which say whether the call ended the text itself
static void Whole(HKEY key, const wchar_t* label, const wchar_t* name)
{
	BYTE data[80];
	DWORD type = 99, size = 64;
	memset(data, 0xEE, sizeof(data));
	LONG result = RegQueryValueExW(key, name, NULL, &type, data, &size);
	printf("  %ls: %ld type %lu size %lu", label, result, type, size);
	for (DWORD i = 0; result == ERROR_SUCCESS && i < size + 2 && i < 66; i++)
		printf("%s%02X", i == size ? " +" : " ", data[i]);
	printf("\n");
}

static void Values(void)
{
	HKEY key = Make(HKEY_CURRENT_USER, ROOT L"\\Values");
	DWORD number = 0x12345678, type = 99, size = 0;
	ULONGLONG big = 0x1122334455667788ULL;
	BYTE bytes[3] = { 1, 2, 3 }, tiny[4];
	LONG results[8];
	results[0] = RegSetValueExW(key, L"text", 0, REG_SZ, (const BYTE*)L"hello", 12);
	results[1] = RegSetValueExW(key, L"expand", 0, REG_EXPAND_SZ, (const BYTE*)L"%ALLOYREG%\\x", 26);
	results[2] = RegSetValueExW(key, L"number", 0, REG_DWORD, (const BYTE*)&number, 4);
	results[3] = RegSetValueExW(key, L"big", 0, REG_QWORD, (const BYTE*)&big, 8);
	results[4] = RegSetValueExW(key, L"bytes", 0, REG_BINARY, bytes, 3);
	results[5] = RegSetValueExW(key, L"many", 0, REG_MULTI_SZ, (const BYTE*)L"a\0bb\0", 14);
	results[6] = RegSetValueExW(key, L"none", 0, REG_NONE, NULL, 0);
	results[7] = RegSetValueExW(key, NULL, 0, REG_SZ, (const BYTE*)L"dflt", 10);
	printf("set: %ld %ld %ld %ld %ld %ld %ld %ld\n", results[0], results[1], results[2], results[3], results[4], results[5], results[6], results[7]);
	Show(key, L"text");
	Show(key, L"expand");
	Show(key, L"number");
	Show(key, L"big");
	Show(key, L"bytes");
	Show(key, L"many");
	Show(key, L"none");
	Show(key, NULL);
	Show(key, L"");
	Show(key, L"TEXT");
	Show(key, L"nothing");
	LONG sizeOnly = RegQueryValueExW(key, L"text", NULL, &type, NULL, &size);
	DWORD asked = size;
	size = 4;
	LONG tooSmall = RegQueryValueExW(key, L"text", NULL, NULL, tiny, &size);
	DWORD needed = size;
	LONG noSize = RegQueryValueExW(key, L"text", NULL, NULL, tiny, NULL);
	LONG nothing = RegQueryValueExW(key, L"text", NULL, NULL, NULL, NULL);
	printf("sizes: size only %ld %lu type %lu, too tiny %ld %lu, no size %ld, nothing asked %ld\n", sizeOnly, asked, type, tooSmall, needed, noSize, nothing);
	LONG replaced = RegSetValueExW(key, L"text", 0, REG_DWORD, (const BYTE*)&number, 4);
	Show(key, L"text");
	LONG removed = RegDeleteValueW(key, L"TEXT");
	LONG removedAgain = RegDeleteValueW(key, L"text");
	printf("replace %ld, delete %ld, again %ld\n", replaced, removed, removedAgain);
	RegCloseKey(key);
}

static void Widths(void)
{
	HKEY key = Make(HKEY_CURRENT_USER, ROOT L"\\Widths");
	char narrow[32];
	wchar_t wide[32];
	DWORD type = 0, size = 0;
	SetEnvironmentVariableW(L"ALLOYREG", L"grown");
	LONG setNarrow = RegSetValueExA(key, "narrow", 0, REG_SZ, (const BYTE*)"abc", 4);
	LONG setCut = RegSetValueExW(key, L"cut", 0, REG_SZ, (const BYTE*)L"hello", 10);
	LONG setExpand = RegSetValueExW(key, L"expand", 0, REG_EXPAND_SZ, (const BYTE*)L"%ALLOYREG%\\x", 26);
	printf("widths: set %ld %ld %ld\n", setNarrow, setCut, setExpand);
	Show(key, L"narrow");
	Show(key, L"cut");
	size = sizeof(narrow);
	memset(narrow, 0x7E, sizeof(narrow));
	LONG readNarrow = RegQueryValueExA(key, "cut", NULL, &type, (BYTE*)narrow, &size);
	printf("  cut as bytes: %ld type %lu size %lu [%.5s] next %d\n", readNarrow, type, size, narrow, narrow[5]);
	size = 0;
	LONG sizeNarrow = RegQueryValueExA(key, "narrow", NULL, NULL, NULL, &size);
	printf("  narrow as bytes: %ld size %lu\n", sizeNarrow, size);
	size = sizeof(wide);
	memset(wide, 0x7E, sizeof(wide));
	LONG got = RegGetValueW(key, NULL, L"cut", RRF_RT_REG_SZ, &type, wide, &size);
	printf("get: cut %ld type %lu size %lu [%ls]\n", got, type, size, wide);
	size = sizeof(wide);
	LONG grown = RegGetValueW(key, NULL, L"expand", RRF_RT_ANY, &type, wide, &size);
	printf("get: expand %ld type %lu size %lu [%ls]\n", grown, type, size, grown == ERROR_SUCCESS ? wide : L"");
	size = sizeof(wide);
	LONG kept = RegGetValueW(key, NULL, L"expand", RRF_RT_ANY | RRF_NOEXPAND, &type, wide, &size);
	printf("get: kept %ld type %lu size %lu [%ls]\n", kept, type, size, kept == ERROR_SUCCESS ? wide : L"");
	size = sizeof(wide);
	LONG wrongType = RegGetValueW(key, NULL, L"cut", RRF_RT_REG_DWORD, &type, wide, &size);
	size = sizeof(wide);
	LONG below = RegGetValueW(HKEY_CURRENT_USER, ROOT L"\\Widths", L"narrow", RRF_RT_REG_SZ, NULL, wide, &size);
	size = sizeof(wide);
	LONG noKey = RegGetValueW(HKEY_CURRENT_USER, ROOT L"\\Nowhere", L"narrow", RRF_RT_REG_SZ, NULL, wide, &size);
	size = 2;
	LONG tight = RegGetValueW(key, NULL, L"cut", RRF_RT_REG_SZ, NULL, wide, &size);
	printf("get: wrong type %ld, below %ld, no key %ld, tight %ld needs %lu\n", wrongType, below, noKey, tight, size);
	DWORD ended = 2, cutSize = 0, endedSize = 0, longSize = sizeof(wide), longType = 0;
	LONG tightEnded = RegGetValueW(key, NULL, L"narrow", RRF_RT_REG_SZ, NULL, wide, &ended);
	LONG askCut = RegGetValueW(key, NULL, L"cut", RRF_RT_REG_SZ, NULL, NULL, &cutSize);
	LONG askEnded = RegGetValueW(key, NULL, L"narrow", RRF_RT_REG_SZ, NULL, NULL, &endedSize);
	printf("get: tight ended %ld needs %lu, size of cut %ld %lu, of ended %ld %lu\n", tightEnded, ended, askCut, cutSize, askEnded, endedSize);
	SetEnvironmentVariableW(L"ALLOYREG", L"grown a good deal longer");
	LONG longer = RegGetValueW(key, NULL, L"expand", RRF_RT_ANY, &longType, wide, &longSize);
	DWORD askLong = 0;
	LONG askLonger = RegGetValueW(key, NULL, L"expand", RRF_RT_ANY, NULL, NULL, &askLong);
	printf("get: longer %ld type %lu size %lu [%ls], asked %ld %lu\n", longer, longType, longSize, longer == ERROR_SUCCESS ? wide : L"", askLonger, askLong);
	RegCloseKey(key);
}

#define MARKS L"na\"me\\with]marks="
#define ODDKEY L"key]with[brackets \x00e9"

// Names and text that a registry kept in a file of lines has to take care over, read back after another process has written, when Alloy has read its file anew
static void Tricky(void)
{
	HKEY key = Make(HKEY_CURRENT_USER, ROOT L"\\Tricky");
	static const wchar_t text[] = L"caf\x00e9 \"quoted\" back\\slash \xD83D\xDE00";
	static const wchar_t lines[] = L"one\r\ntwo";
	static const wchar_t unended[3] = { 'a', 'b', 'c' };
	static const BYTE bytes[3] = { 1, 2, 3 };
	LONG results[7];
	results[0] = RegSetValueExW(key, MARKS, 0, REG_SZ, (const BYTE*)text, sizeof(text));
	results[1] = RegSetValueExW(key, L"lines", 0, REG_SZ, (const BYTE*)lines, sizeof(lines));
	results[2] = RegSetValueExW(key, L"odd", 0, REG_SZ, (const BYTE*)"abc", 3);
	results[3] = RegSetValueExW(key, L"unended", 0, REG_EXPAND_SZ, (const BYTE*)unended, 4);
	results[4] = RegSetValueExW(key, L"empty", 0, REG_SZ, (const BYTE*)L"", 2);
	results[5] = RegSetValueExW(key, L"nothing at all", 0, REG_SZ, NULL, 0);
	results[6] = RegSetValueExW(key, L"odd type", 0, 0x1234, bytes, 3);
	printf("tricky: set %ld %ld %ld %ld %ld %ld %ld\n", results[0], results[1], results[2], results[3], results[4], results[5], results[6]);
	RegCloseKey(Make(key, ODDKEY));
	RegCloseKey(key);
}

static void Reread(void)
{
	HKEY key = NULL, values = NULL;
	wchar_t name[64];
	DWORD size = 64;
	RegOpenKeyExW(HKEY_CURRENT_USER, ROOT L"\\Tricky", 0, KEY_READ, &key);
	RegOpenKeyExW(HKEY_CURRENT_USER, ROOT L"\\Values", 0, KEY_READ, &values);
	printf("reread:\n");
	Whole(key, L"marks", MARKS);
	Whole(key, L"lines", L"lines");
	Whole(key, L"odd", L"odd");
	Whole(key, L"unended", L"unended");
	Whole(key, L"empty", L"empty");
	Whole(key, L"nothing at all", L"nothing at all");
	Whole(key, L"odd type", L"odd type");
	Whole(values, L"expand", L"expand");
	Whole(values, L"big", L"big");
	Whole(values, L"many", L"many");
	Whole(values, L"none", L"none");
	Whole(values, L"(default)", NULL);
	name[0] = 0;
	LONG listed = RegEnumKeyExW(key, 0, name, &size, NULL, NULL, NULL, NULL);
	printf("  key: %ld length %lu, same %d, opens %ld\n", listed, size, wcscmp(name, ODDKEY) == 0, Opens(key, ODDKEY));
	RegCloseKey(values);
	RegCloseKey(key);
}

static void Listing(void)
{
	HKEY key = Make(HKEY_CURRENT_USER, ROOT L"\\List");
	static const wchar_t* const children[] = { L"banana", L"Apple", L"cherry", L"apple pie" };
	static const wchar_t* const names[] = { L"zeta", L"Alpha", L"mid" };
	wchar_t name[32];
	BYTE data[32];
	DWORD subKeys = 0, longestKey = 0, values = 0, longestName = 0, longestData = 0, size, dataSize, type;
	for (int i = 0; i < 4; i++)
		RegCloseKey(Make(key, children[i]));
	for (int i = 0; i < 3; i++)
		RegSetValueExW(key, names[i], 0, REG_BINARY, (const BYTE*)"0123456789", (DWORD)(3 + i * 3));
	LONG info = RegQueryInfoKeyW(key, NULL, NULL, NULL, &subKeys, &longestKey, NULL, &values, &longestName, &longestData, NULL, NULL);
	printf("info: %ld keys %lu longest %lu, values %lu longest name %lu data %lu\n", info, subKeys, longestKey, values, longestName, longestData);
	printf("keys:");
	for (DWORD i = 0; i < 6; i++)
	{
		size = 32;
		LONG result = RegEnumKeyExW(key, i, name, &size, NULL, NULL, NULL, NULL);
		if (result != ERROR_SUCCESS)
		{
			printf(" %ld", result);
			break;
		}
		printf(" [%ls]%lu", name, size);
	}
	printf("\nvalues:");
	for (DWORD i = 0; i < 6; i++)
	{
		size = 32;
		dataSize = sizeof(data);
		LONG result = RegEnumValueW(key, i, name, &size, NULL, &type, data, &dataSize);
		if (result != ERROR_SUCCESS)
		{
			printf(" %ld", result);
			break;
		}
		printf(" [%ls]%lu type %lu size %lu", name, size, type, dataSize);
	}
	size = 3;
	LONG shortKey = RegEnumKeyExW(key, 1, name, &size, NULL, NULL, NULL, NULL);
	DWORD keyNeeds = size;
	size = 3;
	LONG shortName = RegEnumValueW(key, 0, name, &size, NULL, NULL, NULL, NULL);
	DWORD nameNeeds = size;
	size = 32;
	dataSize = 2;
	LONG shortData = RegEnumValueW(key, 0, name, &size, NULL, &type, data, &dataSize);
	printf("\nshort: key %ld %lu, name %ld %lu, data %ld %lu\n", shortKey, keyNeeds, shortName, nameNeeds, shortData, dataSize);
	RegCloseKey(key);
}

static void Removal(void)
{
	HKEY root = NULL, reader = NULL, stale = NULL, made = NULL;
	DWORD number = 1, size = 4;
	RegOpenKeyExW(HKEY_CURRENT_USER, ROOT, 0, KEY_ALL_ACCESS, &root);
	LONG withChildren = RegDeleteKeyW(root, L"One");
	LONG leaf = RegDeleteKeyW(root, L"One\\Two\\Three");
	LONG leafAgain = RegDeleteKeyW(root, L"One\\Two\\Three");
	printf("delete: with children %ld, leaf %ld, again %ld\n", withChildren, leaf, leafAgain);
	RegOpenKeyExW(root, L"One\\Two", 0, KEY_ALL_ACCESS, &stale);
	LONG under = RegDeleteKeyW(root, L"One\\Two");
	LONG query = RegQueryValueExW(stale, L"x", NULL, NULL, NULL, &size);
	LONG write = RegSetValueExW(stale, L"x", 0, REG_DWORD, (const BYTE*)&number, 4);
	LONG closed = RegCloseKey(stale);
	printf("stale: deleted %ld, query %ld, write %ld, close %ld\n", under, query, write, closed);
	RegOpenKeyExW(root, L"List", 0, KEY_READ, &reader);
	LONG readOnlyWrite = RegSetValueExW(reader, L"x", 0, REG_DWORD, (const BYTE*)&number, 4);
	LONG readOnlyMake = RegCreateKeyExW(reader, L"New", 0, NULL, 0, KEY_READ, NULL, &made, NULL);
	LONG readOnlyDelete = RegDeleteValueW(reader, L"zeta");
	RegCloseKey(reader);
	printf("read only: write %ld, make %ld, delete %ld\n", readOnlyWrite, readOnlyMake, readOnlyDelete);
	LONG tree = RegDeleteTreeW(root, L"List");
	LONG treeAgain = RegDeleteTreeW(root, L"List");
	LONG listGone = Opens(root, L"List");
	LONG below = RegDeleteTreeW(root, NULL);
	LONG valuesGone = Opens(root, L"Values");
	LONG rootStays = Opens(HKEY_CURRENT_USER, ROOT);
	printf("tree: %ld, again %ld, gone %ld, all below %ld, gone %ld, root stays %ld\n", tree, treeAgain, listGone, below, valuesGone, rootStays);
	RegCloseKey(root);
}

static void Volatile(void)
{
	HKEY root = Make(HKEY_CURRENT_USER, ROOT), brief = NULL, lasting = NULL;
	DWORD how = 0;
	LONG made = RegCreateKeyExW(root, L"Brief", 0, NULL, REG_OPTION_VOLATILE, KEY_ALL_ACCESS, NULL, &brief, &how);
	LONG under = RegCreateKeyExW(brief, L"Lasting", 0, NULL, 0, KEY_ALL_ACCESS, NULL, &lasting, NULL);
	printf("volatile: made %ld how %lu, lasting child %ld\n", made, how, under);
	if (under == ERROR_SUCCESS)
		RegCloseKey(lasting);
	RegCloseKey(brief);
	RegDeleteTreeW(root, L"Brief");
	RegCloseKey(root);
}

static void Child(const char* self)
{
	HKEY key = Make(HKEY_CURRENT_USER, ROOT L"\\Shared");
	STARTUPINFOA startup;
	PROCESS_INFORMATION child;
	char line[600];
	wchar_t answer[32];
	DWORD code = 99, size = sizeof(answer), type = 0;
	RegSetValueExW(key, L"question", 0, REG_SZ, (const BYTE*)L"from the parent", 32);
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	sprintf(line, "\"%s\" child", self);
	fflush(stdout);
	if (CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child))
	{
		WaitForSingleObject(child.hProcess, INFINITE);
		GetExitCodeProcess(child.hProcess, &code);
		CloseHandle(child.hThread);
		CloseHandle(child.hProcess);
	}
	answer[0] = 0;
	LONG result = RegQueryValueExW(key, L"answer", NULL, &type, (BYTE*)answer, &size);
	printf("parent: child exit %lu, answer %ld [%ls]\n", code, result, answer);
	RegCloseKey(key);
}

static int AsChild(void)
{
	HKEY key = NULL;
	wchar_t question[32];
	DWORD size = sizeof(question), type = 0;
	question[0] = 0;
	LONG opened = RegOpenKeyExW(HKEY_CURRENT_USER, ROOT L"\\Shared", 0, KEY_ALL_ACCESS, &key);
	LONG read = opened == ERROR_SUCCESS ? RegQueryValueExW(key, L"question", NULL, &type, (BYTE*)question, &size) : opened;
	printf("child: open %ld, question %ld [%ls]\n", opened, read, question);
	if (opened == ERROR_SUCCESS)
	{
		RegSetValueExW(key, L"answer", 0, REG_SZ, (const BYTE*)L"from the child", 30);
		RegCloseKey(key);
	}
	return 3;
}

static void Kept(const wchar_t* path, const wchar_t* name, DWORD wanted)
{
	static BYTE data[65536];
	DWORD type = 99, size = sizeof(data);
	LONG result = RegGetValueW(HKEY_LOCAL_MACHINE, path, name, RRF_RT_ANY | RRF_NOEXPAND, &type, data, &size);
	printf("  %ls: %ld type %s, %s\n", name, result, type == wanted ? "as expected" : "other", result == ERROR_SUCCESS && size > 0 ? "has data" : "empty");
}

static void System(void)
{
	HKEY user = NULL;
	DWORD extensions = 0, major = 0, size = 4;
	printf("system:\n");
	Kept(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName", REG_SZ);
	Kept(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber", REG_SZ);
	Kept(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"SystemRoot", REG_SZ);
	Kept(L"SYSTEM\\CurrentControlSet\\Control\\Nls\\CodePage", L"ACP", REG_SZ);
	Kept(L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"Path", REG_EXPAND_SZ);
	Kept(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", REG_SZ);
	RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentMajorVersionNumber", RRF_RT_REG_DWORD, NULL, &major, &size);
	size = 4;
	RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Command Processor", L"EnableExtensions", RRF_RT_REG_DWORD, NULL, &extensions, &size);
	LONG environment = Opens(HKEY_CURRENT_USER, L"Environment");
	LONG software = Opens(HKEY_CURRENT_USER, L"Software");
	LONG classes = Opens(HKEY_CLASSES_ROOT, L".txt");
	LONG users = Opens(HKEY_USERS, L".DEFAULT");
	LONG config = Opens(HKEY_CURRENT_CONFIG, NULL);
	LONG current = RegOpenCurrentUser(KEY_READ, &user);
	if (current == ERROR_SUCCESS)
		RegCloseKey(user);
	printf("  major version %lu, command extensions %lu\n", major, extensions);
	printf("  opens: environment %ld, software %ld, classes %ld, users %ld, config %ld, current user %ld\n", environment, software, classes, users, config, current);
}

int main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "child") == 0)
		return AsChild();
	RegDeleteTreeW(HKEY_CURRENT_USER, ROOT);
	RegDeleteKeyW(HKEY_CURRENT_USER, ROOT);
	Keys();
	Values();
	Widths();
	Listing();
	Tricky();
	Child(argv[0]);
	Reread();
	Removal();
	Volatile();
	LONG last = RegDeleteKeyW(HKEY_CURRENT_USER, ROOT);
	LONG after = Opens(HKEY_CURRENT_USER, ROOT);
	printf("end: delete %ld, open %ld\n", last, after);
	System();
	return 0;
}
