// Files through Win32 and the C runtime: handles and what they say about their files, sharing, copying, moving, deleting and the error each refusal gives, directory listings, system message text, and stat
#include <windows.h>
#include <direct.h>
#include <errno.h>
#include <io.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static const char* Tail(const wchar_t* path)
{
	static char tail[64];
	const wchar_t* at = wcsstr(path, L"files_tmp");
	WideCharToMultiByte(CP_UTF8, 0, at != NULL ? at : L"?", -1, tail, sizeof(tail), NULL, NULL);
	return tail;
}

static DWORD Fails(BOOL succeeded)
{
	return succeeded ? 0 : GetLastError();
}

static void Handles(void)
{
	HANDLE file = CreateFileW(L"files_tmp\\data.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
	DWORD created = GetLastError();
	DWORD written = 0, read = 0;
	char buffer[16] = "";
	WriteFile(file, "0123456789", 10, &written, NULL);
	LARGE_INTEGER position, size;
	position.QuadPart = -4;
	SetFilePointerEx(file, position, &position, FILE_END);
	ReadFile(file, buffer, sizeof(buffer), &read, NULL);
	GetFileSizeEx(file, &size);
	printf("handles: created %lu, wrote %lu, at %lld read %lu [%s], size %lld, type %lu\n", created, written, position.QuadPart, read, buffer, size.QuadPart, GetFileType(file));

	BY_HANDLE_FILE_INFORMATION information;
	FILE_STANDARD_INFO standard;
	FILE_BASIC_INFO basic;
	wchar_t path[MAX_PATH];
	BOOL got = GetFileInformationByHandle(file, &information);
	BOOL gotStandard = GetFileInformationByHandleEx(file, FileStandardInfo, &standard, sizeof(standard));
	BOOL gotBasic = GetFileInformationByHandleEx(file, FileBasicInfo, &basic, sizeof(basic));
	DWORD length = GetFinalPathNameByHandleW(file, path, MAX_PATH, FILE_NAME_NORMALIZED);
	printf("information: %d directory %d size %lu links %lu | %d %lld directory %d pending %d | %d directory %d | %d %.4ls %s\n", got, (information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, information.nFileSizeLow, information.nNumberOfLinks, gotStandard, standard.EndOfFile.QuadPart, standard.Directory, standard.DeletePending, gotBasic, (basic.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, length == wcslen(path), path, Tail(path));

	HANDLE second = CreateFileW(L"files_tmp\\.\\data.bin", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	DWORD unshared = second == INVALID_HANDLE_VALUE ? GetLastError() : 0;
	DWORD held = Fails(DeleteFileW(L"files_tmp\\data.bin"));
	CloseHandle(file);
	file = CreateFileW(L"files_tmp\\data.bin", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	second = CreateFileW(L"files_tmp\\.\\data.bin", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	HANDLE writer = CreateFileW(L"files_tmp\\data.bin", GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	DWORD unwritable = writer == INVALID_HANDLE_VALUE ? GetLastError() : 0;
	BY_HANDLE_FILE_INFORMATION other;
	GetFileInformationByHandle(file, &information);
	GetFileInformationByHandle(second, &other);
	printf("sharing: a second open of a file held alone %lu, deleting it %lu, two readers are one file %d on one volume %d, a writer among them %lu\n", unshared, held, information.nFileIndexLow == other.nFileIndexLow && information.nFileIndexHigh == other.nFileIndexHigh, information.dwVolumeSerialNumber == other.dwVolumeSerialNumber, unwritable);
	CloseHandle(second);
	CloseHandle(file);

	HANDLE directory = CreateFileW(L"files_tmp", 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	HANDLE refused = CreateFileW(L"files_tmp", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	DWORD refusal = GetLastError();
	got = GetFileInformationByHandle(directory, &information);
	gotStandard = GetFileInformationByHandleEx(directory, FileStandardInfo, &standard, sizeof(standard));
	GetFinalPathNameByHandleW(directory, path, MAX_PATH, VOLUME_NAME_NONE);
	printf("directory: opened %d, without the flag %d error %lu, %d directory %d, %d directory %d, %s\n", directory != INVALID_HANDLE_VALUE, refused != INVALID_HANDLE_VALUE, refusal, got, (information.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, gotStandard, standard.Directory, Tail(path));
	CloseHandle(directory);
}

static void Changes(void)
{
	DWORD results[5];
	results[0] = Fails(CopyFileW(L"files_tmp\\data.bin", L"files_tmp\\copy.bin", TRUE));
	results[1] = Fails(CopyFileW(L"files_tmp\\data.bin", L"files_tmp\\copy.bin", TRUE));
	results[2] = Fails(CopyFileW(L"files_tmp\\data.bin", L"files_tmp\\copy.bin", FALSE));
	results[3] = Fails(CopyFileW(L"files_tmp\\none.bin", L"files_tmp\\copy.bin", FALSE));
	printf("copy: %lu, again %lu, over it %lu, missing %lu\n", results[0], results[1], results[2], results[3]);

	CreateDirectoryW(L"files_tmp\\inner", NULL);
	results[0] = Fails(MoveFileExW(L"files_tmp\\copy.bin", L"files_tmp\\inner\\moved.bin", 0));
	CopyFileW(L"files_tmp\\data.bin", L"files_tmp\\copy.bin", TRUE);
	results[1] = Fails(MoveFileExW(L"files_tmp\\copy.bin", L"files_tmp\\inner\\moved.bin", 0));
	results[2] = Fails(MoveFileExW(L"files_tmp\\copy.bin", L"files_tmp\\inner\\moved.bin", MOVEFILE_REPLACE_EXISTING));
	results[3] = Fails(MoveFileExW(L"files_tmp\\copy.bin", L"files_tmp\\elsewhere.bin", 0));
	printf("move: %lu, onto a file %lu, replacing it %lu, missing %lu\n", results[0], results[1], results[2], results[3]);

	WIN32_FIND_DATAW found;
	HANDLE find = FindFirstFileW(L"files_tmp\\inner\\*", &found);
	int files = 0, directories = 0;
	ULONGLONG bytes = 0;
	do
	{
		if (wcscmp(found.cFileName, L".") == 0 || wcscmp(found.cFileName, L"..") == 0)
			continue;
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
			directories++;
		else
			files++;
		bytes += found.nFileSizeLow;
	} while (FindNextFileW(find, &found));
	DWORD ended = GetLastError();
	FindClose(find);
	find = FindFirstFileW(L"files_tmp\\inner\\*.txt", &found);
	DWORD unmatched = GetLastError();
	printf("find: %d files %d directories %llu bytes, ended %lu, no match %d error %lu\n", files, directories, bytes, ended, find == INVALID_HANDLE_VALUE, unmatched);

	results[0] = Fails(DeleteFileW(L"files_tmp\\inner"));
	results[1] = Fails(RemoveDirectoryW(L"files_tmp\\inner\\moved.bin"));
	results[2] = Fails(RemoveDirectoryW(L"files_tmp\\inner"));
	results[3] = Fails(DeleteFileW(L"files_tmp\\none.bin"));
	printf("delete: a directory as a file %lu, a file as a directory %lu, a directory with a file in it %lu, a missing file %lu\n", results[0], results[1], results[2], results[3]);

	HANDLE doomed = CreateFileW(L"files_tmp\\inner\\moved.bin", GENERIC_READ | DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
	FILE_DISPOSITION_INFO disposition = { TRUE };
	BOOL marked = SetFileInformationByHandle(doomed, FileDispositionInfo, &disposition, sizeof(disposition));
	CloseHandle(doomed);
	BOOL gone = GetFileAttributesW(L"files_tmp\\inner\\moved.bin") == INVALID_FILE_ATTRIBUTES;
	HANDLE temporary = CreateFileW(L"files_tmp\\inner\\temporary.bin", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
	BOOL there = GetFileAttributesW(L"files_tmp\\inner\\temporary.bin") != INVALID_FILE_ATTRIBUTES;
	CloseHandle(temporary);
	BOOL after = GetFileAttributesW(L"files_tmp\\inner\\temporary.bin") == INVALID_FILE_ATTRIBUTES;
	printf("marked %d and gone %d, delete on close there %d then gone %d, the empty directory %lu\n", marked, gone, there, after, Fails(RemoveDirectoryW(L"files_tmp\\inner")));
}

static void Messages(void)
{
	static const DWORD codes[] = { ERROR_FILE_NOT_FOUND, ERROR_ACCESS_DENIED, ERROR_SHARING_VIOLATION, ERROR_DIR_NOT_EMPTY, ERROR_ALREADY_EXISTS };
	char text[256];
	for (int i = 0; i < 5; i++)
	{
		DWORD length = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, codes[i], MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US), text, sizeof(text), NULL);
		printf("%lu: %lu [%.*s]%s\n", codes[i], length, (int)strcspn(text, "\r\n"), text, length >= 2 && text[length - 2] == '\r' && text[length - 1] == '\n' ? " ends the line" : "");
	}
	wchar_t* allocated = NULL;
	DWORD_PTR inserts[] = { (DWORD_PTR)L"two", 255, (DWORD_PTR)L"one" };
	DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_ARGUMENT_ARRAY, L"%3 then %1, %2!04x! and 100%%%n", 0, 0, (wchar_t*)&allocated, 0, (va_list*)inserts);
	printf("inserts: %lu [%.*ls] ends the line %d\n", length, (int)wcscspn(allocated, L"\r\n"), allocated, length >= 2 && allocated[length - 2] == '\r');
	LocalFree(allocated);
	DWORD unknown = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, 0x2FFFFFFF, 0, text, sizeof(text), NULL);
	DWORD unknownError = GetLastError();
	DWORD tooSmall = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, ERROR_FILE_NOT_FOUND, 0, text, 8, NULL);
	DWORD smallError = GetLastError();
	printf("no such message %lu error %lu, too small %lu error %lu\n", unknown, unknownError, tooSmall, smallError);
}

static const char* Here(void)
{
	static char directory[260];
	_getcwd(directory, sizeof(directory));
	const char* last = strrchr(directory, '\\');
	return last != NULL ? last + 1 : "?";
}

static void Runtime(void)
{
	struct _stat64 information;
	int made = _mkdir("files_tmp\\made");
	int again = _mkdir("files_tmp\\made");
	int error = errno;
	char start[260];
	_getcwd(start, sizeof(start));
	printf("runtime: starts on a drive %d, mkdir %d again %d errno %d", start[1] == ':' && start[2] != 0, made, again, error);
	FILE* file = fopen("files_tmp\\made\\text.txt", "w");
	fputs("twelve bytes", file);
	fclose(file);
	int result = _stat64("files_tmp\\made\\text.txt", &information);
	printf(", stat %d mode %o size %lld links %d", result, information.st_mode, information.st_size, information.st_nlink);
	result = _stat64("files_tmp\\made", &information);
	printf(", directory %d mode %o", result, information.st_mode);
	result = _stat64("files_tmp\\none", &information);
	error = errno;
	printf(", missing %d errno %d\n", result, error);

	file = fopen("files_tmp\\made\\text.txt", "r");
	result = _fstat64(_fileno(file), &information);
	fclose(file);
	int readable = _access("files_tmp\\made\\text.txt", 4);
	int missing = _access("files_tmp\\none", 0);
	error = errno;
	printf("fstat %d mode %o size %lld, access %d %d errno %d", result, information.st_mode, information.st_size, readable, missing, error);
	result = _rmdir("files_tmp\\made");
	error = errno;
	printf(", rmdir with a file in it %d errno %d", result, error);
	int removed = remove("files_tmp\\made\\text.txt");
	result = _rmdir("files_tmp\\made");
	int entered = _chdir("files_tmp");
	printf(", remove %d, rmdir %d, chdir %d to %s", removed, result, entered, Here());
	printf(" and back %d\n", _chdir(".."));
}

int main(void)
{
	RemoveDirectoryW(L"files_tmp");
	if (!CreateDirectoryW(L"files_tmp", NULL))
	{
		printf("files_tmp is in the way: error %lu\n", GetLastError());
		return 1;
	}
	Handles();
	Changes();
	Messages();
	Runtime();
	DWORD deleted = Fails(DeleteFileW(L"files_tmp\\data.bin"));
	printf("cleaned up: %lu %lu\n", deleted, Fails(RemoveDirectoryW(L"files_tmp")));
	return 0;
}
