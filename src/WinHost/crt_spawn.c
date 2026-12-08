// The C runtime's ways of starting a program: spawn and exec in their spellings, waiting for a child, a command given to the command processor when the environment names one, a pipe to such a command, and single keys, which with no console come from standard input
#include "host.h"
#include "crt.h"

#define PhxSpawnWait 0
#define PhxSpawnNoWait 1
#define PhxSpawnOverlay 2
#define PhxSpawnNoWaitO 3
#define PhxSpawnDetach 4
#define PhxMaxListed 128
#define PhxMaxPiped 16
#define CREATE_UNICODE_ENVIRONMENT 0x400
#define STARTF_USESTDHANDLES 0x100
#define EOF (-1)
#define WEOF ((wint_t)0xFFFF)
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF

typedef struct { HANDLE hProcess; HANDLE hThread; DWORD dwProcessId; DWORD dwThreadId; } PROCESS_INFORMATION;

PHXAPI BOOL CreateProcessW(const wchar_t* application, wchar_t* commandLine, PVOID processAttributes, PVOID threadAttributes, BOOL inheritHandles, DWORD flags, PVOID environment, const wchar_t* directory, STARTUPINFOW* startup, PROCESS_INFORMATION* information);
PHXAPI DWORD SearchPathW(const wchar_t* path, const wchar_t* file, const wchar_t* extension, DWORD size, wchar_t* buffer, wchar_t** filePart);
DWORD GetFileAttributesW(const wchar_t* name);
BOOL GetExitCodeProcess(HANDLE process, DWORD* code);
PHXAPI BOOL SetHandleInformation(HANDLE handle, DWORD mask, DWORD flags);
PHXAPI wchar_t* _wgetenv(const wchar_t* name);
PHXAPI int _open_osfhandle(intptr_t handle, int flags);
PHXAPI FILE* _fdopen(int descriptor, const char* mode);
PHXAPI int fclose(FILE* stream);
PHXAPI int fputc(int value, FILE* stream);
PHXAPI wchar_t* wcspbrk(const wchar_t* text, const wchar_t* accept);

static struct { FILE* Stream; HANDLE Process; } s_piped[PhxMaxPiped];
static CRITICAL_SECTION s_pipedLock;
static volatile LONG s_pipedReady;
static int s_pushedKey = EOF;

// The program a spawn names: as given when it is a file, with .exe when that is one, and for the p spellings wherever the Path has it
static BOOL PhxFindProgram(const wchar_t* program, BOOL search, wchar_t* found)
{
	DWORD attributes = GetFileAttributesW(program);
	if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & 0x10) == 0 && wcslen(program) < MAX_PATH)
	{
		wcscpy(found, program);
		return TRUE;
	}
	if (wcslen(program) + 5 < MAX_PATH)
	{
		wcscpy(found, program);
		wcscat(found, L".exe");
		attributes = GetFileAttributesW(found);
		if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & 0x10) == 0)
			return TRUE;
	}
	return search && wcspbrk(program, L"\\/") == NULL && SearchPathW(NULL, program, L".exe", MAX_PATH, found, NULL) != 0;
}

// The runtime joins the arguments with spaces and nothing more, so one with a space in it arrives as two unless the caller quoted it, as on Windows; a given environment replaces the caller's
static intptr_t PhxSpawn(int mode, const wchar_t* program, const wchar_t* const* arguments, const wchar_t* const* environment, BOOL search)
{
	wchar_t found[MAX_PATH];
	if (program == NULL || arguments == NULL || mode < PhxSpawnWait || mode > PhxSpawnDetach)
	{
		errno = EINVAL;
		return -1;
	}
	if (!PhxFindProgram(program, search, found))
	{
		errno = ENOENT;
		return -1;
	}
	size_t lineLength = 1, blockLength = 2;
	for (int i = 0; arguments[i] != NULL; i++)
		lineLength += wcslen(arguments[i]) + 1;
	for (int i = 0; environment != NULL && environment[i] != NULL; i++)
		blockLength += wcslen(environment[i]) + 1;
	wchar_t* line = (wchar_t*)malloc(lineLength * sizeof(wchar_t));
	wchar_t* block = environment != NULL ? (wchar_t*)calloc(blockLength, sizeof(wchar_t)) : NULL;
	size_t used = 0;
	for (int i = 0; arguments[i] != NULL; i++)
	{
		if (i != 0)
			line[used++] = ' ';
		wcscpy(line + used, arguments[i]);
		used += wcslen(arguments[i]);
	}
	line[used] = 0;
	used = 0;
	for (int i = 0; environment != NULL && environment[i] != NULL; i++)
	{
		wcscpy(block + used, environment[i]);
		used += wcslen(environment[i]) + 1;
	}
	STARTUPINFOW startup;
	PROCESS_INFORMATION child;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	BOOL created = CreateProcessW(found, line, NULL, NULL, TRUE, block != NULL ? CREATE_UNICODE_ENVIRONMENT : 0, block, NULL, &startup, &child);
	free(line);
	free(block);
	if (!created)
	{
		errno = ENOENT;
		return -1;
	}
	CloseHandle(child.hThread);
	if (mode == PhxSpawnNoWait || mode == PhxSpawnNoWaitO)
		return (intptr_t)child.hProcess;
	DWORD code = 0;
	if (mode != PhxSpawnDetach)
	{
		WaitForSingleObject(child.hProcess, INFINITE);
		GetExitCodeProcess(child.hProcess, &code);
	}
	CloseHandle(child.hProcess);
	// exec has no process to replace this one with, so the caller ends as the new program does, with its exit code
	if (mode == PhxSpawnOverlay)
		exit((int)code);
	return (intptr_t)code;
}

static wchar_t** PhxWideList(const char* const* list)
{
	int count = 0;
	if (list == NULL)
		return NULL;
	while (list[count] != NULL)
		count++;
	wchar_t** wide = (wchar_t**)calloc((size_t)count + 1, sizeof(wchar_t*));
	for (int i = 0; i < count; i++)
		wide[i] = PhxWideFromAnsi(list[i]);
	return wide;
}

static void PhxFreeList(wchar_t** list)
{
	for (int i = 0; list != NULL && list[i] != NULL; i++)
		free(list[i]);
	free(list);
}

static intptr_t PhxSpawnNarrow(int mode, const char* program, const char* const* arguments, const char* const* environment, BOOL search)
{
	wchar_t* wideProgram = program != NULL ? PhxWideFromAnsi(program) : NULL;
	wchar_t** wideArguments = PhxWideList(arguments);
	wchar_t** wideEnvironment = PhxWideList(environment);
	intptr_t result = PhxSpawn(mode, wideProgram, (const wchar_t* const*)wideArguments, (const wchar_t* const*)wideEnvironment, search);
	free(wideProgram);
	PhxFreeList(wideArguments);
	PhxFreeList(wideEnvironment);
	return result;
}

PHXAPI intptr_t _wspawnv(int mode, const wchar_t* program, const wchar_t* const* arguments)
{
	return PhxSpawn(mode, program, arguments, NULL, FALSE);
}

PHXAPI intptr_t _wspawnve(int mode, const wchar_t* program, const wchar_t* const* arguments, const wchar_t* const* environment)
{
	return PhxSpawn(mode, program, arguments, environment, FALSE);
}

PHXAPI intptr_t _wspawnvp(int mode, const wchar_t* program, const wchar_t* const* arguments)
{
	return PhxSpawn(mode, program, arguments, NULL, TRUE);
}

PHXAPI intptr_t _wspawnvpe(int mode, const wchar_t* program, const wchar_t* const* arguments, const wchar_t* const* environment)
{
	return PhxSpawn(mode, program, arguments, environment, TRUE);
}

PHXAPI intptr_t _spawnv(int mode, const char* program, const char* const* arguments)
{
	return PhxSpawnNarrow(mode, program, arguments, NULL, FALSE);
}

PHXAPI intptr_t _spawnve(int mode, const char* program, const char* const* arguments, const char* const* environment)
{
	return PhxSpawnNarrow(mode, program, arguments, environment, FALSE);
}

PHXAPI intptr_t _spawnvp(int mode, const char* program, const char* const* arguments)
{
	return PhxSpawnNarrow(mode, program, arguments, NULL, TRUE);
}

PHXAPI intptr_t _spawnvpe(int mode, const char* program, const char* const* arguments, const char* const* environment)
{
	return PhxSpawnNarrow(mode, program, arguments, environment, TRUE);
}

PHXAPI intptr_t _wexecv(const wchar_t* program, const wchar_t* const* arguments)
{
	return PhxSpawn(PhxSpawnOverlay, program, arguments, NULL, FALSE);
}

PHXAPI intptr_t _wexecve(const wchar_t* program, const wchar_t* const* arguments, const wchar_t* const* environment)
{
	return PhxSpawn(PhxSpawnOverlay, program, arguments, environment, FALSE);
}

PHXAPI intptr_t _wexecvp(const wchar_t* program, const wchar_t* const* arguments)
{
	return PhxSpawn(PhxSpawnOverlay, program, arguments, NULL, TRUE);
}

PHXAPI intptr_t _wexecvpe(const wchar_t* program, const wchar_t* const* arguments, const wchar_t* const* environment)
{
	return PhxSpawn(PhxSpawnOverlay, program, arguments, environment, TRUE);
}

PHXAPI intptr_t _execv(const char* program, const char* const* arguments)
{
	return PhxSpawnNarrow(PhxSpawnOverlay, program, arguments, NULL, FALSE);
}

PHXAPI intptr_t _execve(const char* program, const char* const* arguments, const char* const* environment)
{
	return PhxSpawnNarrow(PhxSpawnOverlay, program, arguments, environment, FALSE);
}

PHXAPI intptr_t _execvp(const char* program, const char* const* arguments)
{
	return PhxSpawnNarrow(PhxSpawnOverlay, program, arguments, NULL, TRUE);
}

PHXAPI intptr_t _execvpe(const char* program, const char* const* arguments, const char* const* environment)
{
	return PhxSpawnNarrow(PhxSpawnOverlay, program, arguments, environment, TRUE);
}

// The l spellings list the arguments in the call, ended by a NULL, and the e ones among them have the environment after it
static const char* const* PhxListed(const char* first, va_list arguments, const char** list, BOOL withEnvironment)
{
	int count = 0;
	for (const char* argument = first; argument != NULL && count < PhxMaxListed - 1; argument = va_arg(arguments, const char*))
		list[count++] = argument;
	list[count] = NULL;
	return withEnvironment ? va_arg(arguments, const char* const*) : NULL;
}

PHXAPI intptr_t _spawnl(int mode, const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	PhxListed(first, arguments, list, FALSE);
	va_end(arguments);
	return PhxSpawnNarrow(mode, program, list, NULL, FALSE);
}

PHXAPI intptr_t _spawnle(int mode, const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	const char* const* environment = PhxListed(first, arguments, list, TRUE);
	va_end(arguments);
	return PhxSpawnNarrow(mode, program, list, environment, FALSE);
}

PHXAPI intptr_t _spawnlp(int mode, const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	PhxListed(first, arguments, list, FALSE);
	va_end(arguments);
	return PhxSpawnNarrow(mode, program, list, NULL, TRUE);
}

PHXAPI intptr_t _spawnlpe(int mode, const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	const char* const* environment = PhxListed(first, arguments, list, TRUE);
	va_end(arguments);
	return PhxSpawnNarrow(mode, program, list, environment, TRUE);
}

PHXAPI intptr_t _execl(const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	PhxListed(first, arguments, list, FALSE);
	va_end(arguments);
	return PhxSpawnNarrow(PhxSpawnOverlay, program, list, NULL, FALSE);
}

PHXAPI intptr_t _execle(const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	const char* const* environment = PhxListed(first, arguments, list, TRUE);
	va_end(arguments);
	return PhxSpawnNarrow(PhxSpawnOverlay, program, list, environment, FALSE);
}

PHXAPI intptr_t _execlp(const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	PhxListed(first, arguments, list, FALSE);
	va_end(arguments);
	return PhxSpawnNarrow(PhxSpawnOverlay, program, list, NULL, TRUE);
}

PHXAPI intptr_t _execlpe(const char* program, const char* first, ...)
{
	const char* list[PhxMaxListed];
	va_list arguments;
	va_start(arguments, first);
	const char* const* environment = PhxListed(first, arguments, list, TRUE);
	va_end(arguments);
	return PhxSpawnNarrow(PhxSpawnOverlay, program, list, environment, TRUE);
}

// Waits for a child started without waiting and gives its exit code; the handle is the caller's to have closed here
PHXAPI intptr_t _cwait(int* status, intptr_t process, int action)
{
	DWORD code = 0;
	(void)action;
	if (WaitForSingleObject((HANDLE)process, INFINITE) != WAIT_OBJECT_0 || !GetExitCodeProcess((HANDLE)process, &code))
	{
		errno = 10;
		return -1;
	}
	if (status != NULL)
		*status = (int)code;
	CloseHandle((HANDLE)process);
	return process;
}

// The command processor is whatever COMSPEC names, or failing that a cmd.exe found as any program is, which is the runtime's own order; Alloy ships none, so until one is put there a command has nothing to run it
static BOOL PhxCommandProcessor(wchar_t* path)
{
	const wchar_t* named = _wgetenv(L"COMSPEC");
	return (named != NULL && PhxFindProgram(named, FALSE, path)) || PhxFindProgram(L"cmd.exe", TRUE, path);
}

PHXAPI int _wsystem(const wchar_t* command)
{
	wchar_t processor[MAX_PATH];
	BOOL have = PhxCommandProcessor(processor);
	if (command == NULL)
		return have;
	if (!have)
	{
		errno = ENOENT;
		return -1;
	}
	const wchar_t* arguments[4] = { processor, L"/c", command, NULL };
	return (int)PhxSpawn(PhxSpawnWait, processor, arguments, NULL, FALSE);
}

PHXAPI int system(const char* command)
{
	wchar_t* wide = command != NULL ? PhxWideFromAnsi(command) : NULL;
	int result = _wsystem(wide);
	free(wide);
	return result;
}

// A command run with a pipe on its output, to read, or on its input, to write; the stream's close waits for it
PHXAPI FILE* _wpopen(const wchar_t* command, const wchar_t* mode)
{
	wchar_t processor[MAX_PATH];
	HANDLE read, write;
	if (command == NULL || mode == NULL || (mode[0] != 'r' && mode[0] != 'w'))
	{
		errno = EINVAL;
		return NULL;
	}
	if (!PhxCommandProcessor(processor) || !CreatePipe(&read, &write, NULL, 0))
	{
		errno = ENOENT;
		return NULL;
	}
	if (_InterlockedCompareExchange(&s_pipedReady, 1, 0) == 0)
		InitializeCriticalSection(&s_pipedLock);
	BOOL reading = mode[0] == 'r';
	HANDLE ours = reading ? read : write;
	HANDLE theirs = reading ? write : read;
	size_t length = wcslen(processor) + wcslen(command) + 8;
	wchar_t* line = (wchar_t*)malloc(length * sizeof(wchar_t));
	wcscpy(line, processor);
	wcscat(line, L" /c ");
	wcscat(line, command);
	STARTUPINFOW startup;
	PROCESS_INFORMATION child;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	startup.dwFlags = STARTF_USESTDHANDLES;
	startup.hStdInput = reading ? GetStdHandle(STD_INPUT_HANDLE) : theirs;
	startup.hStdOutput = reading ? theirs : GetStdHandle(STD_OUTPUT_HANDLE);
	startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
	BOOL created = CreateProcessW(processor, line, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child);
	free(line);
	CloseHandle(theirs);
	int descriptor = created ? _open_osfhandle((intptr_t)ours, wcschr(mode, 'b') != NULL ? 0x8000 : 0x4000) : -1;
	FILE* stream = descriptor >= 0 ? _fdopen(descriptor, reading ? "r" : "w") : NULL;
	if (stream == NULL)
	{
		CloseHandle(ours);
		errno = created ? EMFILE : ENOENT;
		return NULL;
	}
	CloseHandle(child.hThread);
	EnterCriticalSection(&s_pipedLock);
	for (int i = 0; i < PhxMaxPiped; i++)
	{
		if (s_piped[i].Stream == NULL)
		{
			s_piped[i].Stream = stream;
			s_piped[i].Process = child.hProcess;
			break;
		}
	}
	LeaveCriticalSection(&s_pipedLock);
	return stream;
}

PHXAPI FILE* _popen(const char* command, const char* mode)
{
	wchar_t* wideCommand = command != NULL ? PhxWideFromAnsi(command) : NULL;
	wchar_t* wideMode = mode != NULL ? PhxWideFromAnsi(mode) : NULL;
	FILE* stream = _wpopen(wideCommand, wideMode);
	free(wideCommand);
	free(wideMode);
	return stream;
}

PHXAPI int _pclose(FILE* stream)
{
	HANDLE process = NULL;
	if (s_pipedReady != 0)
	{
		EnterCriticalSection(&s_pipedLock);
		for (int i = 0; i < PhxMaxPiped && stream != NULL; i++)
		{
			if (s_piped[i].Stream == stream)
			{
				process = s_piped[i].Process;
				s_piped[i].Stream = NULL;
				break;
			}
		}
		LeaveCriticalSection(&s_pipedLock);
	}
	if (process == NULL)
	{
		errno = EBADF;
		return -1;
	}
	DWORD code = 0;
	fclose(stream);
	WaitForSingleObject(process, INFINITE);
	GetExitCodeProcess(process, &code);
	CloseHandle(process);
	return (int)code;
}

// A key at a time, from the console when there is one; without one there is no keyboard to ask, so the next byte of standard input stands for the next key, and what is put to the screen goes to standard output
PHXAPI int _getch(void)
{
	BYTE value;
	DWORD read = 0;
	if (s_pushedKey != EOF)
	{
		int pushed = s_pushedKey;
		s_pushedKey = EOF;
		return pushed;
	}
	int key = PhxConsoleKey();
	if (key != -2)
		return key < 0 ? EOF : key;
	return ReadFile(GetStdHandle(STD_INPUT_HANDLE), &value, 1, &read, NULL) && read == 1 ? value : EOF;
}

PHXAPI int _putch(int value)
{
	return fputc(value, stdout);
}

PHXAPI int _getche(void)
{
	int value = _getch();
	if (value != EOF)
		_putch(value);
	return value;
}

PHXAPI int _ungetch(int value)
{
	if (value == EOF || s_pushedKey != EOF)
		return EOF;
	s_pushedKey = value;
	return value;
}

// No key is ever waiting: asking would mean reading, and a program that polls must not block
PHXAPI int _kbhit(void)
{
	return s_pushedKey != EOF || PhxConsoleKeyWaiting();
}

PHXAPI wint_t _getwch(void)
{
	int value = _getch();
	return value == EOF ? WEOF : (wint_t)value;
}

PHXAPI wint_t _getwche(void)
{
	int value = _getche();
	return value == EOF ? WEOF : (wint_t)value;
}

PHXAPI wint_t _putwch(wchar_t value)
{
	return _putch(value < 0x80 ? value : '?') == EOF ? WEOF : value;
}

PHXAPI int _cputs(const char* text)
{
	return fputs(text, stdout) < 0 ? -1 : 0;
}
