// Resources as a Windows program reads them: found by type, name and language, listed, as strings, as messages, as a version block, and from files loaded only for their data
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENGLISH 0x0409
#define GERMAN 0x0407
#define DATA MAKEINTRESOURCEW(10)
#define STRINGS MAKEINTRESOURCEW(6)

static void Show(const char* label, HMODULE module, HRSRC found)
{
	if (found == NULL)
	{
		printf(" %s=<%lu>", label, GetLastError());
		return;
	}
	DWORD size = SizeofResource(module, found);
	const char* data = (const char*)LockResource(LoadResource(module, found));
	printf(" %s=%lu[%s]", label, size, data);
}

static void Find(void)
{
	HMODULE self = GetModuleHandleW(NULL);
	printf("find:");
	Show("id", NULL, FindResourceW(NULL, MAKEINTRESOURCEW(10), DATA));
	Show("self", self, FindResourceW(self, MAKEINTRESOURCEW(10), DATA));
	Show("hash", NULL, FindResourceW(NULL, L"#10", L"#10"));
	Show("name", NULL, FindResourceW(NULL, L"NOTES", L"TEXTFILE"));
	Show("lower", NULL, FindResourceW(NULL, L"notes", L"textfile"));
	Show("bytes", NULL, FindResourceA(NULL, "Notes", "TextFile"));
	Show("mixed", NULL, FindResourceW(NULL, MAKEINTRESOURCEW(20), L"TEXTFILE"));
	printf("\nmissing:");
	SetLastError(0);
	Show("type", NULL, FindResourceW(NULL, MAKEINTRESOURCEW(10), L"NOPE"));
	SetLastError(0);
	Show("name", NULL, FindResourceW(NULL, MAKEINTRESOURCEW(11), DATA));
	SetLastError(0);
	Show("text", NULL, FindResourceW(NULL, L"NOSUCH", L"TEXTFILE"));
	SetLastError(0);
	Show("hash", NULL, FindResourceW(NULL, L"#1x", DATA));
	SetLastError(0);
	Show("module", (HMODULE)0x12340000, FindResourceW((HMODULE)0x12340000, MAKEINTRESOURCEW(10), DATA));
	SetLastError(0);
	HGLOBAL none = LoadResource(NULL, NULL);
	printf(" load=%d<%lu> size=%lu\n", none != NULL, GetLastError(), SizeofResource(NULL, NULL));
}

static void Languages(void)
{
	static const WORD multi[] = { 0, ENGLISH, GERMAN, 0x0C07, 0x040C, 0x0007, 0x0009, 0x0400, 0x0800 };
	static const WORD few[] = { 0, ENGLISH, GERMAN, 0x040C, 0x0C0C };
	static const wchar_t* const names[] = { L"ONLYDE", L"PLAIN", L"BOTH" };
	printf("multi:");
	for (int i = 0; i < (int)(sizeof(multi) / sizeof(multi[0])); i++)
	{
		char label[8];
		sprintf(label, "%04x", multi[i]);
		SetLastError(0);
		Show(label, NULL, FindResourceExW(NULL, DATA, L"MULTI", multi[i]));
	}
	printf("\n");
	for (int n = 0; n < 3; n++)
	{
		printf("%ls:", names[n]);
		for (int i = 0; i < (int)(sizeof(few) / sizeof(few[0])); i++)
		{
			char label[8];
			sprintf(label, "%04x", few[i]);
			SetLastError(0);
			Show(label, NULL, FindResourceExW(NULL, DATA, names[n], few[i]));
		}
		printf("\n");
	}
}

static int s_limit;

static BOOL CALLBACK OneType(HMODULE module, LPWSTR type, LONG_PTR parameter)
{
	(void)module;
	(void)parameter;
	if (IS_INTRESOURCE(type))
		printf(" %u", (unsigned)(ULONG_PTR)type);
	else
		printf(" %ls", type);
	return TRUE;
}

static BOOL CALLBACK OneName(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR parameter)
{
	(void)module;
	(void)type;
	(void)parameter;
	if (IS_INTRESOURCE(name))
		printf(" %u", (unsigned)(ULONG_PTR)name);
	else
		printf(" %ls", name);
	return s_limit == 0 || --s_limit > 0;
}

static BOOL CALLBACK OneNameA(HMODULE module, LPCSTR type, LPSTR name, LONG_PTR parameter)
{
	(void)module;
	(void)parameter;
	if (IS_INTRESOURCE(name))
		printf(" %s/%u", IS_INTRESOURCE(type) ? "#" : type, (unsigned)(ULONG_PTR)name);
	else
		printf(" %s/%s", IS_INTRESOURCE(type) ? "#" : type, name);
	return TRUE;
}

static BOOL CALLBACK OneLanguage(HMODULE module, LPCWSTR type, LPCWSTR name, WORD language, LONG_PTR parameter)
{
	(void)module;
	(void)type;
	(void)name;
	(void)parameter;
	printf(" %04x", language);
	return TRUE;
}

static void Listing(void)
{
	printf("types:");
	BOOL types = EnumResourceTypesW(NULL, OneType, 0);
	printf(" (%d)\ndata:", types);
	BOOL data = EnumResourceNamesW(NULL, DATA, OneName, 0);
	printf(" (%d), files:", data);
	BOOL files = EnumResourceNamesW(NULL, L"textfile", OneName, 0);
	printf(" (%d), bytes:", files);
	BOOL bytes = EnumResourceNamesA(NULL, "TEXTFILE", OneNameA, 0);
	printf(" (%d)\nstrings:", bytes);
	BOOL strings = EnumResourceNamesW(NULL, STRINGS, OneName, 0);
	printf(" (%d), languages:", strings);
	BOOL languages = EnumResourceLanguagesW(NULL, DATA, L"MULTI", OneLanguage, 0);
	printf(" (%d)\nstopped:", languages);
	s_limit = 2;
	SetLastError(0);
	BOOL stopped = EnumResourceNamesW(NULL, DATA, OneName, 0);
	DWORD stopError = GetLastError();
	s_limit = 0;
	SetLastError(0);
	BOOL noType = EnumResourceNamesW(NULL, L"NOPE", OneName, 0);
	DWORD noTypeError = GetLastError();
	SetLastError(0);
	BOOL noName = EnumResourceLanguagesW(NULL, DATA, L"NOPE", OneLanguage, 0);
	DWORD noNameError = GetLastError();
	printf(" (%d %lu), none %d %lu, %d %lu\n", stopped, stopError, noType, noTypeError, noName, noNameError);
}

static void Strings(void)
{
	static const UINT ids[] = { 1, 2, 17, 300, 301, 400, 999, 0x10001 };
	wchar_t wide[64];
	char narrow[64];
	printf("strings:");
	for (int i = 0; i < (int)(sizeof(ids) / sizeof(ids[0])); i++)
	{
		wcscpy(wide, L"untouched");
		SetLastError(0);
		int length = LoadStringW(NULL, ids[i], wide, 64);
		DWORD error = GetLastError();
		printf(" %u=%d[%ls]<%lu>", ids[i], length, wide, error);
	}
	wcscpy(wide, L"untouched");
	int cut = LoadStringW(NULL, 2, wide, 11);
	const wchar_t* where = NULL;
	int inPlace = LoadStringW(NULL, 17, (wchar_t*)&where, 0);
	printf("\ncut: %d[%ls], in place %d[%.*ls]", cut, wide, inPlace, inPlace, where != NULL ? where : L"");
	strcpy(narrow, "untouched");
	int bytes = LoadStringA(NULL, 2, narrow, 64);
	printf(", bytes %d[%s]", bytes, narrow);
	strcpy(narrow, "untouched");
	int cutBytes = LoadStringA(NULL, 2, narrow, 5);
	printf(" %d[%s]", cutBytes, narrow);
	strcpy(narrow, "untouched");
	SetLastError(0);
	int noBytes = LoadStringA(NULL, 999, narrow, 64);
	printf(" %d[%s]<%lu>\n", noBytes, narrow, GetLastError());
}

// A message on one line: its line ends shown as marks
static const char* Flat(const wchar_t* text, DWORD length)
{
	static char buffers[4][160];
	static int next;
	char* flat = buffers[next++ & 3];
	DWORD at = 0;
	for (; at < length && at < 159; at++)
		flat[at] = text[at] == '\r' ? '^' : text[at] == '\n' ? '$' : (char)text[at];
	flat[at] = 0;
	return flat;
}

static void Message(const char* label, DWORD flags, HMODULE module, DWORD id, DWORD language, DWORD_PTR* arguments)
{
	wchar_t text[160];
	SetLastError(0);
	DWORD length = FormatMessageW(flags | (arguments != NULL ? FORMAT_MESSAGE_ARGUMENT_ARRAY : 0), module, id, language, text, 160, (va_list*)arguments);
	DWORD error = GetLastError();
	if (length == 0)
		printf(" %s=<%lu>", label, error);
	else
		printf(" %s=%lu[%s]", label, length, Flat(text, length));
}

static void Messages(void)
{
	DWORD_PTR hello[] = { (DWORD_PTR)L"Ada", 3 };
	DWORD_PTR distant[] = { (DWORD_PTR)L"x", 7 };
	printf("messages:");
	Message("hello", FORMAT_MESSAGE_FROM_HMODULE, NULL, 1, 0, hello);
	Message("plain", FORMAT_MESSAGE_FROM_HMODULE, NULL, 2, 0, NULL);
	Message("far", FORMAT_MESSAGE_FROM_HMODULE, GetModuleHandleW(NULL), 0x100, 0, distant);
	Message("raw", FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, 1, 0, NULL);
	printf("\nlanguages:");
	Message("german", FORMAT_MESSAGE_FROM_HMODULE, NULL, 2, GERMAN, NULL);
	Message("english", FORMAT_MESSAGE_FROM_HMODULE, NULL, 2, ENGLISH, NULL);
	Message("french", FORMAT_MESSAGE_FROM_HMODULE, NULL, 2, 0x040C, NULL);
	Message("missing", FORMAT_MESSAGE_FROM_HMODULE, NULL, 3, 0, NULL);
	Message("between", FORMAT_MESSAGE_FROM_HMODULE, NULL, 0x80, 0, NULL);
	Message("both", FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM, NULL, 2, 0, NULL);
	Message("system", FORMAT_MESSAGE_FROM_HMODULE | FORMAT_MESSAGE_FROM_SYSTEM, NULL, 5, 0, NULL);
	char narrow[160];
	DWORD bytes = FormatMessageA(FORMAT_MESSAGE_FROM_HMODULE, NULL, 2, 0, narrow, 160, NULL);
	for (DWORD i = 0; i < bytes; i++)
		narrow[i] = narrow[i] == '\r' ? '^' : narrow[i] == '\n' ? '$' : narrow[i];
	printf(" bytes=%lu[%s]\n", bytes, bytes != 0 ? narrow : "");
}

static void Version(void)
{
	wchar_t path[MAX_PATH];
	GetModuleFileNameW(NULL, path, MAX_PATH);
	DWORD handle = 1;
	DWORD size = GetFileVersionInfoSizeW(path, &handle);
	BYTE* block = (BYTE*)calloc(1, size + 16);
	BOOL read = GetFileVersionInfoW(path, 0, size, block);
	VS_FIXEDFILEINFO* fixed = NULL;
	UINT fixedLength = 0;
	BOOL top = VerQueryValueW(block, L"\\", (void**)&fixed, &fixedLength);
	printf("version: %d %d %lu %d %u", size > 0, read, handle, top, fixedLength);
	if (top && fixed != NULL)
		printf(" %08lx file %u.%u.%u.%u product %u.%u.%u.%u type %lu", fixed->dwSignature, HIWORD(fixed->dwFileVersionMS), LOWORD(fixed->dwFileVersionMS), HIWORD(fixed->dwFileVersionLS), LOWORD(fixed->dwFileVersionLS), HIWORD(fixed->dwProductVersionMS), LOWORD(fixed->dwProductVersionMS), HIWORD(fixed->dwProductVersionLS), LOWORD(fixed->dwProductVersionLS), fixed->dwFileType);
	WORD* translation = NULL;
	UINT translationLength = 0;
	BOOL translated = VerQueryValueW(block, L"\\VarFileInfo\\Translation", (void**)&translation, &translationLength);
	printf(", translation %d %u %04x %u\n", translated, translationLength, translated ? translation[0] : 0, translated ? translation[1] : 0);
	static const wchar_t* const keys[] = { L"\\StringFileInfo\\040904b0\\CompanyName", L"\\StringFileInfo\\040904B0\\FileVersion", L"\\stringfileinfo\\040904b0\\productname", L"\\StringFileInfo\\040904b0\\Missing", L"\\StringFileInfo\\040704b0\\CompanyName", L"\\StringFileInfo", L"StringFileInfo\\040904b0\\ProductName" };
	printf("values:");
	for (int i = 0; i < (int)(sizeof(keys) / sizeof(keys[0])); i++)
	{
		wchar_t* value = NULL;
		UINT length = 77;
		SetLastError(0);
		BOOL found = VerQueryValueW(block, keys[i], (void**)&value, &length);
		DWORD error = GetLastError();
		if (found && i != 5)
			printf(" %u[%ls]", length, value);
		else
			printf(" %d/%u<%lu>", found, length, error);
	}
	char* narrow = NULL;
	UINT narrowLength = 0;
	BOOL bytes = VerQueryValueA(block, "\\StringFileInfo\\040904b0\\FileDescription", (void**)&narrow, &narrowLength);
	printf(", bytes %d %u[%s]\n", bytes, narrowLength, bytes ? narrow : "");
	free(block);
	SetLastError(0);
	DWORD plain = GetFileVersionInfoSizeW(L"resdll.dll", NULL);
	DWORD plainError = GetLastError();
	SetLastError(0);
	DWORD text = GetFileVersionInfoSizeW(L"data\\people.json", NULL);
	DWORD textError = GetLastError();
	SetLastError(0);
	DWORD absent = GetFileVersionInfoSizeA("nosuch.dll", NULL);
	DWORD absentError = GetLastError();
	printf("without: %lu<%lu> %lu<%lu> %lu<%lu>\n", plain, plainError, text, textError, absent, absentError);
}

static void DataFile(const char* label, const wchar_t* name, DWORD flags)
{
	SetLastError(0);
	HMODULE module = LoadLibraryExW(name, NULL, flags);
	if (module == NULL)
	{
		printf("%s: <%lu>\n", label, GetLastError());
		return;
	}
	wchar_t wide[64] = L"";
	int length = LoadStringW(module, 7, wide, 64);
	printf("%s: bits %u,", label, (unsigned)((ULONG_PTR)module & 3));
	Show("five", module, FindResourceW(module, MAKEINTRESOURCEW(5), DATA));
	printf(" string %d[%ls]", length, wide);
	Message("message", FORMAT_MESSAGE_FROM_HMODULE, module, 1, 0, NULL);
	SetLastError(0);
	FARPROC entry = GetProcAddress(module, "Nothing");
	DWORD entryError = GetLastError();
	BOOL freed = FreeLibrary(module);
	printf(" entry %d<%lu> freed %d\n", entry != NULL, entryError, freed);
}

static void Files(void)
{
	DataFile("data file", L"resdll.dll", LOAD_LIBRARY_AS_DATAFILE);
	DataFile("image", L"resdll.dll", LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	DataFile("both", L"resdll.dll", LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	DataFile("exclusive", L".\\resdll.dll", LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE);
	DataFile("loaded", L"resdll.dll", 0);
	DataFile("absent", L"nosuch.dll", LOAD_LIBRARY_AS_DATAFILE);
	DataFile("absent image", L"nosuch.dll", LOAD_LIBRARY_AS_IMAGE_RESOURCE);
	DataFile("not an image", L"data\\people.json", LOAD_LIBRARY_AS_IMAGE_RESOURCE);
}

int main(void)
{
	Find();
	Languages();
	Listing();
	Strings();
	Messages();
	Version();
	Files();
	return 0;
}
