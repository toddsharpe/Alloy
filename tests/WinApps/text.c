// What programs take from user32, shlwapi and kernel32 for text in place of the C runtime: the order the system sorts in, case, the lstr calls, wsprintf, trimming and searching, the Path calls, dates and times written to a picture, and a few small calls beside them
#include <windows.h>
#include <shlwapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ENGLISH 0x0409

static int CompareOne(const void* left, const void* right)
{
	return lstrcmpW((const wchar_t*)left, (const wchar_t*)right);
}

// Every printable ASCII character sorted as one-character strings, then pairs that show how case, hyphens, apostrophes, digits and length weigh
static void Order(void)
{
	static const wchar_t* pairs[][2] =
	{
		{ L"a", L"B" }, { L"abc", L"ABC" }, { L"ABC", L"abd" }, { L"coop", L"co-op" }, { L"co-op", L"coot" }, { L"it's", L"its" }, { L"its", L"itt" }, { L"a1", L"a10" }, { L"a2", L"a10" },
		{ L"abc", L"abcd" }, { L"", L"a" }, { L"a b", L"ab" }, { L"a_b", L"ab" }, { L"Z", L"a" }, { L"resume", L"Resume" }, { L"-a", L"a" }, { L"a-", L"a" }, { L"aB", L"Ab" }, { L"a.b", L"a,b" }, { L"same", L"same" }, { L"co-op", L"Coop" }, { L"a-b", L"ab-" }, { L"it's", L"it-s" },
	};
	wchar_t table[95][2];
	char sorted[96];
	for (int i = 0; i < 95; i++)
	{
		table[i][0] = (wchar_t)(0x20 + i);
		table[i][1] = 0;
	}
	qsort(table, 95, sizeof(table[0]), CompareOne);
	for (int i = 0; i < 95; i++)
		sorted[i] = (char)table[i][0];
	sorted[95] = 0;
	printf("order: [%s]\n", sorted);
	printf("lstrcmp:");
	for (int i = 0; i < (int)(sizeof(pairs) / sizeof(pairs[0])); i++)
		printf(" %d", lstrcmpW(pairs[i][0], pairs[i][1]));
	printf("\nlstrcmpi:");
	for (int i = 0; i < (int)(sizeof(pairs) / sizeof(pairs[0])); i++)
		printf(" %d", lstrcmpiW(pairs[i][0], pairs[i][1]));
	int string = CompareStringW(ENGLISH, SORT_STRINGSORT, L"co-op", -1, L"coop", -1);
	int word = CompareStringW(ENGLISH, 0, L"co-op", -1, L"coop", -1);
	int counted = CompareStringW(ENGLISH, NORM_IGNORECASE, L"ABCx", 3, L"abcy", 3);
	int narrow = CompareStringA(ENGLISH, NORM_IGNORECASE, "Narrow", -1, "narrow", -1);
	int ordinal = CompareStringOrdinal(L"a", -1, L"B", -1, FALSE);
	int ordinalCase = CompareStringOrdinal(L"a", -1, L"B", -1, TRUE);
	printf("\ncompare: %d %d %d %d %d %d, lstrcmpA %d %d %d\n", string, word, counted, narrow, ordinal, ordinalCase, lstrcmpA("b", "a"), lstrcmpiA("x", "X"), lstrcmpA("a", "B"));
}

static void Case(void)
{
	wchar_t wide[] = L"Mixed Case 123";
	char narrow[] = "Mixed Case 123";
	const wchar_t* text = L"abc";
	wchar_t copy[16] = L"";
	char bytes[16] = "ab";
	printf("case: %ls", CharUpperW(wide));
	printf(" %ls", CharLowerW(wide));
	printf(" %s", CharUpperA(narrow));
	printf(" %s", CharLowerA(narrow));
	printf(" %c %c\n", (char)(ULONG_PTR)CharUpperW((wchar_t*)(ULONG_PTR)L'q'), (char)(ULONG_PTR)CharLowerA((char*)(ULONG_PTR)'Q'));
	printf("classes: %d %d %d %d %d %d %d\n", IsCharAlphaW(L'x') != 0, IsCharAlphaW(L'1') != 0, IsCharAlphaNumericW(L'1') != 0, IsCharUpperW(L'X') != 0, IsCharLowerW(L'X') != 0, IsCharAlphaA('-') != 0, IsCharAlphaNumericA('z') != 0);
	printf("steps: %d %d %d %d\n", (int)(CharNextW(text) - text), (int)(CharNextW(text + 3) - text), (int)(CharPrevW(text, text + 2) - text), (int)(CharPrevW(text, text) - text));
	lstrcpynW(copy, L"abcdef", 4);
	lstrcatA(bytes, "cd");
	printf("copies: %ls %s %d %d\n", copy, bytes, lstrlenW(copy), lstrlenA(bytes));
}

static void Formats(void)
{
	char narrow[1100];
	wchar_t wide[128];
	char brief[8] = "zzzzzzz";
	int first = wsprintfA(narrow, "%d %s %5u|%-4x|%c %ls %I64d %#X", -5, "str", 42u, 255, 'z', L"wide", 1234567890123LL, 255);
	printf("wsprintf: %d [%s]\n", first, narrow);
	int second = wsprintfW(wide, L"%s %hs %d %lu", L"wide", "narrow", 7, 4000000000UL);
	printf("wsprintf: %d [%ls]\n", second, wide);
	int cut = wnsprintfA(brief, 5, "%s", "truncated");
	printf("wnsprintf: %d [%s]", cut, brief);
	int whole = wnsprintfA(brief, 8, "%d", 123);
	printf(" %d [%s]\n", whole, brief);
}

static void Searching(void)
{
	wchar_t trimmed[] = L"  \tpadded text.. ";
	char bytes[] = "xxhixx";
	const wchar_t* text = L"The Quick brown";
	BOOL wideTrimmed = StrTrimW(trimmed, L" \t.");
	BOOL bytesTrimmed = StrTrimA(bytes, "x");
	BOOL nothing = StrTrimA(bytes, "x");
	printf("trim: %d [%ls] %d [%s] %d\n", wideTrimmed, trimmed, bytesTrimmed, bytes, nothing);
	const wchar_t* found = StrStrW(text, L"Quick");
	const wchar_t* folded = StrStrIW(text, L"BROWN");
	const wchar_t* missing = StrStrW(text, L"quick");
	const wchar_t* letter = StrChrW(text, L'Q');
	const wchar_t* last = StrRChrW(text, NULL, L'o');
	printf("search: %d %d %d %d %d", (int)(found - text), (int)(folded - text), missing == NULL, (int)(letter - text), (int)(last - text));
	printf(", %d %d %d, %d %d %d\n", StrCmpNIW(L"ABCx", L"abcy", 3), StrCmpNW(L"abc", L"abd", 2), StrCmpIW(L"same", L"SAME"), StrToIntW(L" 42x"), StrToIntA("-7"), StrToIntW(L"x"));
	wchar_t* copy = StrDupW(L"duplicate");
	printf("dup: %ls\n", copy);
	LocalFree(copy);
}

static void ShowSpec(const wchar_t* path)
{
	wchar_t buffer[MAX_PATH];
	lstrcpyW(buffer, path);
	BOOL removed = PathRemoveFileSpecW(buffer);
	printf(" [%ls %d]", buffer, removed);
}

static void ShowCombined(const wchar_t* directory, const wchar_t* file)
{
	wchar_t buffer[MAX_PATH] = L"?";
	wchar_t* result = PathCombineW(buffer, directory, file);
	printf(" [%ls %d]", buffer, result == buffer);
}

static void ShowCanonical(const wchar_t* path)
{
	wchar_t buffer[MAX_PATH] = L"?";
	BOOL result = PathCanonicalizeW(buffer, path);
	printf(" [%ls %d]", buffer, result);
}

static void Paths(void)
{
	wchar_t buffer[MAX_PATH];
	printf("relative: %d %d %d %d %d %d\n", PathIsRelativeW(L"a\\b"), PathIsRelativeW(L"\\a"), PathIsRelativeW(L"C:\\a"), PathIsRelativeW(L"C:a"), PathIsRelativeW(L""), PathIsRelativeA("..\\x"));
	printf("names: [%ls] [%ls] [%ls] [%ls] [%s]\n", PathFindFileNameW(L"C:\\dir\\file.txt"), PathFindFileNameW(L"file"), PathFindFileNameW(L"C:\\dir\\"), PathFindFileNameW(L"C:"), PathFindFileNameA("a/b\\c.d"));
	printf("extensions: [%ls] [%ls] [%ls] [%ls] [%s]\n", PathFindExtensionW(L"a.b\\c"), PathFindExtensionW(L"x.tar.gz"), PathFindExtensionW(L"noext"), PathFindExtensionW(L".hidden"), PathFindExtensionA("dir.x\\name.ext"));
	printf("specs:");
	ShowSpec(L"C:\\dir\\file.txt");
	ShowSpec(L"C:\\file");
	ShowSpec(L"file");
	ShowSpec(L"\\\\server\\share\\x");
	ShowSpec(L"C:\\");
	ShowSpec(L"\\top");
	ShowSpec(L"dir\\sub\\");
	printf("\ncombined:");
	ShowCombined(L"C:\\a\\b", L"..\\c");
	ShowCombined(L"C:\\a", L"D:\\x");
	ShowCombined(L"C:\\a", L"\\x");
	ShowCombined(NULL, L"x\\y");
	ShowCombined(L"C:\\a\\", L"b");
	ShowCombined(L"rel", L"more\\.\\x");
	ShowCombined(L"C:\\a", NULL);
	printf("\ncanonical:");
	ShowCanonical(L"C:\\a\\.\\b\\..\\c");
	ShowCanonical(L"C:\\..");
	ShowCanonical(L"a\\..\\..\\b");
	ShowCanonical(L"C:\\a\\");
	ShowCanonical(L"C:\\a\\b\\..");
	ShowCanonical(L"");
	lstrcpyW(buffer, L"C:\\a");
	BOOL appended = PathAppendW(buffer, L"\\b\\..\\c");
	printf("\nappend: [%ls %d]", buffer, appended);
	lstrcpyW(buffer, L"C:\\a");
	wchar_t* end = PathAddBackslashW(buffer);
	printf(" [%ls %d]", buffer, (int)(end - buffer));
	end = PathRemoveBackslashW(buffer);
	printf(" [%ls %d]", buffer, (int)(end - buffer));
	lstrcpyW(buffer, L"C:\\dir\\name.old");
	PathRenameExtensionW(buffer, L".new");
	printf(" [%ls]", buffer);
	PathRemoveExtensionW(buffer);
	printf(" [%ls]", buffer);
	BOOL added = PathAddExtensionW(buffer, L".add");
	printf(" [%ls %d]", buffer, added);
	PathStripPathW(buffer);
	printf(" [%ls]\n", buffer);
	printf("match: %d %d %d %d %d %d\n", PathMatchSpecW(L"file.txt", L"*.txt"), PathMatchSpecW(L"file.txt", L"*.c;*.TXT"), PathMatchSpecW(L"file.txt", L"f?le.*"), PathMatchSpecW(L"file.txt", L"*.doc"), PathMatchSpecA("abc", "a*c"), PathMatchSpecW(L"file.txt", L"file"));
	printf("there: %d %d %d %d %d %d %d\n", PathFileExistsW(L"data\\tidy.sh"), PathFileExistsA("data\\nosuch"), PathIsDirectoryW(L"data") != 0, PathIsDirectoryW(L"data\\tidy.sh") != 0, PathIsRootW(L"C:\\"), PathIsRootW(L"C:\\a"), PathIsUNCW(L"\\\\server\\share"));
}

static void Dates(void)
{
	SYSTEMTIME when = { 2024, 2, 0, 29, 15, 4, 5, 0 };
	SYSTEMTIME early = { 1999, 12, 0, 5, 0, 30, 9, 0 };
	wchar_t text[128];
	char narrow[128];
	int length = GetDateFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | DATE_SHORTDATE, &when, NULL, text, 128);
	printf("date: %d [%ls]", length, text);
	length = GetDateFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | DATE_LONGDATE, &when, NULL, text, 128);
	printf(" %d [%ls]", length, text);
	length = GetDateFormatW(ENGLISH, 0, &when, L"ddd, dd MMM yy 'at' yyyy", text, 128);
	printf(" %d [%ls]", length, text);
	length = GetDateFormatW(ENGLISH, 0, &early, L"d/M/y dddd MMMM 'it''s'", text, 128);
	printf(" %d [%ls]", length, text);
	length = GetDateFormatA(ENGLISH, 0, &early, "yyyy-MM-dd", narrow, 128);
	printf(" %d [%s]", length, narrow);
	int needed = GetDateFormatW(ENGLISH, 0, &when, L"yyyy", NULL, 0);
	int brief = GetDateFormatW(ENGLISH, 0, &when, L"yyyy", text, 3);
	printf(" %d %d %lu\n", needed, brief, GetLastError());
	length = GetTimeFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE, &when, NULL, text, 128);
	printf("time: %d [%ls]", length, text);
	length = GetTimeFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | TIME_NOSECONDS, &when, NULL, text, 128);
	printf(" [%ls]", text);
	length = GetTimeFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | TIME_NOTIMEMARKER, &when, NULL, text, 128);
	printf(" [%ls]", text);
	length = GetTimeFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | TIME_FORCE24HOURFORMAT, &when, NULL, text, 128);
	printf(" [%ls]", text);
	length = GetTimeFormatW(ENGLISH, LOCALE_NOUSEROVERRIDE | TIME_NOMINUTESORSECONDS, &when, NULL, text, 128);
	printf(" [%ls]", text);
	length = GetTimeFormatW(ENGLISH, 0, &early, L"HH'h'mm t h:m:s tt", text, 128);
	printf(" [%ls]", text);
	length = GetTimeFormatA(ENGLISH, 0, &early, "hh:mm:ss", narrow, 128);
	printf(" %d [%s]\n", length, narrow);
}

static void Small(void)
{
	static const wchar_t wideText[] = L"Wide text here";
	int tests = 0;
	DWORD handle = 1;
	char oem[8];
	printf("muldiv: %d %d %d %d %d %d\n", MulDiv(7, 5, 2), MulDiv(-7, 5, 2), MulDiv(1, 1, 0), MulDiv(0x7FFFFFFF, 2, 1), MulDiv(100, 3, 7), MulDiv(7, -5, 2));
	BOOL plain = IsTextUnicode("plain bytes!", 12, NULL);
	BOOL wide = IsTextUnicode(wideText, sizeof(wideText) - 2, NULL);
	tests = IS_TEXT_UNICODE_SIGNATURE;
	BOOL marked = IsTextUnicode("\xFF\xFE" "a\0b\0", 6, &tests);
	printf("unicode: %d %d %d %d\n", plain != 0, wide != 0, marked != 0, tests);
	CharToOemA("abc", oem);
	HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 100);
	char* locked = (char*)GlobalLock(block);
	int zeroed = locked != NULL && locked[0] == 0 && locked[99] == 0;
	SIZE_T size = GlobalSize(block);
	GlobalUnlock(block);
	HGLOBAL freed = GlobalFree(block);
	printf("small: %s %d %d %d\n", oem, zeroed, size >= 100, freed == NULL);
	BOOL lowered = SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
	DWORD class = GetPriorityClass(GetCurrentProcess());
	SetPriorityClass(GetCurrentProcess(), NORMAL_PRIORITY_CLASS);
	SetLastError(0);
	BOOL none = SetProcessAffinityMask(GetCurrentProcess(), 0);
	DWORD noneError = GetLastError();
	DWORD version = GetFileVersionInfoSizeW(L"text.exe", &handle);
	printf("process: %d %lx %lx %d %lu, version %lu %lu\n", lowered, class, GetPriorityClass(GetCurrentProcess()), none, noneError, version, handle);
}

int main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	Order();
	Case();
	Formats();
	Searching();
	Paths();
	Dates();
	Small();
	return 0;
}
