// The Windows host: the program the kernel starts in place of a Windows executable. It maps the executable and its DLLs, gives them the Win32 functions it exports, and calls the entry point
#include "host.h"
#include "crt.h"

BOOL SetCurrentDirectoryW(const wchar_t* name);
DWORD GetFileAttributesW(const wchar_t* name);

#define STILL_ACTIVE 259
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define PhxMaxEnvironment 256

PhxHost g_host;

static CRITICAL_SECTION s_environmentLock;
static wchar_t* s_environment[PhxMaxEnvironment];
static int s_environmentCount;
static volatile LONG s_exiting;

int PhxFormat(char* buffer, size_t capacity, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int length = __stdio_common_vsprintf(2, buffer, capacity, format, NULL, arguments);
	va_end(arguments);
	return length < 0 ? 0 : (size_t)length < capacity ? length : (int)capacity - 1;
}

// Environment names compare without case; an entry is one "NAME=value" block
static int PhxFindVariable(const wchar_t* name, size_t nameLength)
{
	for (int i = 0; i < s_environmentCount; i++)
	{
		if (_wcsnicmp(s_environment[i], name, nameLength) == 0 && s_environment[i][nameLength] == '=')
			return i;
	}
	return -1;
}

static BOOL PhxSetVariable(const wchar_t* name, const wchar_t* value)
{
	size_t nameLength = wcslen(name);
	if (nameLength == 0 || wcschr(name + 1, '=') != NULL)
		return FALSE;
	EnterCriticalSection(&s_environmentLock);
	int index = PhxFindVariable(name, nameLength);
	BOOL done = TRUE;
	if (value == NULL)
	{
		if (index >= 0)
		{
			free(s_environment[index]);
			s_environment[index] = s_environment[--s_environmentCount];
		}
	}
	else if (index < 0 && s_environmentCount == PhxMaxEnvironment)
	{
		done = FALSE;
	}
	else
	{
		size_t valueLength = wcslen(value);
		wchar_t* entry = (wchar_t*)malloc((nameLength + valueLength + 2) * sizeof(wchar_t));
		memcpy(entry, name, nameLength * sizeof(wchar_t));
		entry[nameLength] = '=';
		memcpy(entry + nameLength + 1, value, (valueLength + 1) * sizeof(wchar_t));
		if (index >= 0)
		{
			free(s_environment[index]);
			s_environment[index] = entry;
		}
		else
		{
			s_environment[s_environmentCount++] = entry;
		}
	}
	LeaveCriticalSection(&s_environmentLock);
	return done;
}

// Alloy has no environment to inherit yet, so every program starts with what a Windows program expects to find
static void PhxBuildEnvironment(void)
{
	static const wchar_t* const defaults[][2] =
	{
		{ L"SystemRoot", L"C:\\Windows" }, { L"windir", L"C:\\Windows" }, { L"SystemDrive", L"C:" }, { L"HOMEDRIVE", L"C:" }, { L"HOMEPATH", L"\\home" }, { L"USERPROFILE", L"C:\\home" },
		{ L"APPDATA", L"C:\\home\\AppData\\Roaming" }, { L"LOCALAPPDATA", L"C:\\home\\AppData\\Local" }, { L"ProgramData", L"C:\\ProgramData" }, { L"ProgramFiles", L"C:\\Program Files" },
		{ L"TEMP", L"C:\\tmp" }, { L"TMP", L"C:\\tmp" }, { L"Path", L"C:\\bin;C:\\Windows\\System32" }, { L"PATHEXT", L".COM;.EXE;.BAT;.CMD" }, { L"ComSpec", L"C:\\bin\\cmd.exe" },
		{ L"OS", L"Windows_NT" }, { L"COMPUTERNAME", L"ALLOY" }, { L"USERNAME", L"alloy" }, { L"USERDOMAIN", L"ALLOY" }, { L"PROCESSOR_ARCHITECTURE", L"AMD64" },
	};
	InitializeCriticalSection(&s_environmentLock);
	for (size_t i = 0; i < sizeof(defaults) / sizeof(defaults[0]); i++)
		PhxSetVariable(defaults[i][0], defaults[i][1]);
	wchar_t processors[12];
	int digits = 0;
	char text[12];
	PhxFormat(text, sizeof(text), "%u", g_phx.Processors);
	for (; text[digits] != 0; digits++)
		processors[digits] = (wchar_t)text[digits];
	processors[digits] = 0;
	PhxSetVariable(L"NUMBER_OF_PROCESSORS", processors);
}

// The command interpreter is the file ComSpec names. Alloy ships none, so where that names nothing and a cmd.exe sits beside the program being run, ComSpec is made to name that one
static void PhxChooseCommandProcessor(void)
{
	int index = PhxFindVariable(L"ComSpec", 7);
	wchar_t beside[MAX_PATH];
	if ((index >= 0 && GetFileAttributesW(s_environment[index] + 8) != INVALID_FILE_ATTRIBUTES) || wcslen(g_host.ProgramDirectory) + 9 >= MAX_PATH)
		return;
	wcscpy(beside, g_host.ProgramDirectory);
	wcscat(beside, L"\\cmd.exe");
	if (GetFileAttributesW(beside) != INVALID_FILE_ATTRIBUTES)
		PhxSetVariable(L"ComSpec", beside);
}

DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buffer, DWORD size)
{
	DWORD result = 0;
	EnterCriticalSection(&s_environmentLock);
	size_t nameLength = name != NULL ? wcslen(name) : 0;
	int index = nameLength != 0 ? PhxFindVariable(name, nameLength) : -1;
	if (index < 0)
	{
		SetLastError(ERROR_ENVVAR_NOT_FOUND);
	}
	else
	{
		const wchar_t* value = s_environment[index] + nameLength + 1;
		size_t length = wcslen(value);
		if (length < size)
		{
			memcpy(buffer, value, (length + 1) * sizeof(wchar_t));
			result = (DWORD)length;
			SetLastError(ERROR_SUCCESS);
		}
		else
		{
			result = (DWORD)length + 1;
		}
	}
	LeaveCriticalSection(&s_environmentLock);
	return result;
}

PHXAPI DWORD GetEnvironmentVariableA(const char* name, char* buffer, DWORD size)
{
	wchar_t* wideName = PhxWideFromAnsi(name);
	DWORD needed = GetEnvironmentVariableW(wideName, NULL, 0);
	DWORD result = 0;
	if (needed != 0)
	{
		wchar_t* wide = (wchar_t*)malloc(needed * sizeof(wchar_t));
		GetEnvironmentVariableW(wideName, wide, needed);
		char* value = PhxAnsiFromWide(wide);
		size_t length = strlen(value);
		if (length < size)
		{
			memcpy(buffer, value, length + 1);
			result = (DWORD)length;
		}
		else
		{
			result = (DWORD)length + 1;
		}
		free(value);
		free(wide);
	}
	else if (GetLastError() == ERROR_SUCCESS && size != 0)
	{
		buffer[0] = 0;
	}
	free(wideName);
	return result;
}

PHXAPI BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value)
{
	if (name == NULL || !PhxSetVariable(name, value))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	return TRUE;
}

PHXAPI BOOL SetEnvironmentVariableA(const char* name, const char* value)
{
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* wideValue = PhxWideFromAnsi(value);
	BOOL done = SetEnvironmentVariableW(wideName, wideValue);
	free(wideName);
	free(wideValue);
	return done;
}

// One block of "NAME=value" strings with an empty one at the end, which the caller frees
PHXAPI wchar_t* GetEnvironmentStringsW(void)
{
	EnterCriticalSection(&s_environmentLock);
	size_t total = 1;
	for (int i = 0; i < s_environmentCount; i++)
		total += wcslen(s_environment[i]) + 1;
	wchar_t* block = (wchar_t*)malloc((total + 1) * sizeof(wchar_t));
	wchar_t* at = block;
	for (int i = 0; i < s_environmentCount; i++)
	{
		size_t length = wcslen(s_environment[i]) + 1;
		memcpy(at, s_environment[i], length * sizeof(wchar_t));
		at += length;
	}
	at[0] = 0;
	at[1] = 0;
	LeaveCriticalSection(&s_environmentLock);
	return block;
}

PHXAPI BOOL FreeEnvironmentStringsW(wchar_t* block)
{
	free(block);
	return TRUE;
}

// The whole environment at once, from a block of NAME=value entries that ends with an empty one: a command interpreter puts one back this way when a script's local changes end
PHXAPI BOOL SetEnvironmentStringsW(wchar_t* block)
{
	if (block == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	EnterCriticalSection(&s_environmentLock);
	while (s_environmentCount > 0)
		free(s_environment[--s_environmentCount]);
	for (const wchar_t* entry = block; *entry != 0 && s_environmentCount < PhxMaxEnvironment; entry += wcslen(entry) + 1)
	{
		if (wcschr(entry + 1, '=') != NULL)
			s_environment[s_environmentCount++] = _wcsdup(entry);
	}
	LeaveCriticalSection(&s_environmentLock);
	return TRUE;
}

PHXAPI char* GetEnvironmentStringsA(void)
{
	wchar_t* wide = GetEnvironmentStringsW();
	size_t length = 0;
	while (wide[length] != 0 || wide[length + 1] != 0)
		length++;
	int bytes = WideCharToMultiByte(65001, 0, wide, (int)length + 2, NULL, 0, NULL, NULL);
	char* block = (char*)malloc((size_t)bytes + 2);
	WideCharToMultiByte(65001, 0, wide, (int)length + 2, block, bytes, NULL, NULL);
	free(wide);
	return block;
}

PHXAPI BOOL FreeEnvironmentStringsA(char* block)
{
	free(block);
	return TRUE;
}

// %NAME% replaced by its value, left alone when there is no such variable; the count includes the terminator
PHXAPI DWORD ExpandEnvironmentStringsW(const wchar_t* source, wchar_t* destination, DWORD size)
{
	DWORD length = 0;
	for (const wchar_t* at = source; *at != 0;)
	{
		const wchar_t* close = *at == '%' ? wcschr(at + 1, '%') : NULL;
		wchar_t name[128];
		DWORD needed = 0;
		if (close != NULL && close - at - 1 < 127 && close != at + 1)
		{
			memcpy(name, at + 1, (size_t)(close - at - 1) * sizeof(wchar_t));
			name[close - at - 1] = 0;
			needed = GetEnvironmentVariableW(name, length < size ? destination + length : NULL, length < size ? size - length : 0);
		}
		if (needed != 0)
		{
			length += needed > (length < size ? size - length : 0) ? needed - 1 : needed;
			at = close + 1;
			continue;
		}
		if (length < size)
			destination[length] = *at;
		length++;
		at++;
	}
	if (length < size)
		destination[length] = 0;
	else if (size != 0)
		destination[size - 1] = 0;
	return length + 1;
}

wchar_t* GetCommandLineW(void)
{
	return g_host.CommandLineW;
}

PHXAPI char* GetCommandLineA(void)
{
	return g_host.CommandLineA;
}

void GetStartupInfoW(STARTUPINFOW* info)
{
	memset(info, 0, sizeof(STARTUPINFOW));
	info->cb = sizeof(STARTUPINFOW);
	info->dwFlags = STARTF_USESTDHANDLES;
	info->hStdInput = GetStdHandle(STD_INPUT_HANDLE);
	info->hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
	info->hStdError = GetStdHandle(STD_ERROR_HANDLE);
}

PHXAPI void GetStartupInfoA(STARTUPINFOW* info)
{
	GetStartupInfoW(info);
}

PHXAPI BOOL SetStdHandle(DWORD which, HANDLE handle)
{
	if (which != STD_INPUT_HANDLE && which != STD_OUTPUT_HANDLE && which != STD_ERROR_HANDLE)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	g_phx.StdHandles[STD_INPUT_HANDLE - which] = handle;
	return TRUE;
}

PHXAPI BOOLEAN RtlDllShutdownInProgress(void)
{
	return s_exiting != 0;
}

// DLLs hear that the process is ending once, on the thread that ends it, and the C runtime's streams are written out as its DLL would on the way; atexit lists belong to exit and are not run
__declspec(noreturn) void ExitProcess(DWORD exitCode)
{
	if (_InterlockedExchange(&s_exiting, 1) == 0)
		PhxRunModuleEntries(DLL_PROCESS_DETACH);
	PhxFlushStreams();
	PhxLogFlush();
	PhxSyscall1(PhxSysExitProcess, (ULONG64)exitCode);
	for (;;)
	{
	}
}

BOOL TerminateProcess(HANDLE process, DWORD exitCode)
{
	if (process != PhxCurrentProcessHandle)
	{
		SetLastError(ERROR_NOT_SUPPORTED);
		return FALSE;
	}
	PhxLogFlush();
	PhxSyscall1(PhxSysExitProcess, (ULONG64)exitCode);
	return TRUE;
}

PHXAPI __declspec(noreturn) void ExitThread(DWORD exitCode)
{
	PhxTeb* teb = PhxCurrentTeb();
	PhxRunModuleEntries(DLL_THREAD_DETACH);
	PhxSyncThreadExit();
	PhxIoThreadExit();
	PhxDetachThread(teb);
	PhxDetachThreadModules(teb);
	PhxSyscall1(PhxSysExitThread, exitCode);
	for (;;)
	{
	}
}

typedef struct { LPTHREAD_START_ROUTINE Start; PVOID Parameter; } PhxHostThreadStart;

// Every thread a program creates: its TLS blocks and the DLLs' thread attach first, and leaving by ExitThread so they hear the detach
static DWORD PhxHostThreadEntry(PVOID argument)
{
	PhxHostThreadStart start = *(PhxHostThreadStart*)argument;
	free(argument);
	PhxAttachThreadModules(PhxCurrentTeb());
	PhxRunModuleEntries(DLL_THREAD_ATTACH);
	ExitThread(start.Start(start.Parameter));
}

HANDLE CreateThread(PVOID attributes, SIZE_T stackSize, LPTHREAD_START_ROUTINE start, PVOID parameter, DWORD flags, DWORD* threadId)
{
	PhxHostThreadStart* block = (PhxHostThreadStart*)malloc(sizeof(PhxHostThreadStart));
	block->Start = start;
	block->Parameter = parameter;
	HANDLE thread = PhxBaseCreateThread(attributes, stackSize, PhxHostThreadEntry, block, flags, threadId);
	if (thread == NULL)
		free(block);
	return thread;
}

PHXAPI BOOL GetExitCodeThread(HANDLE thread, DWORD* exitCode)
{
	LONG64 code = PhxSyscall1(PhxSysGetExitCode, thread);
	*exitCode = (DWORD)code;
	return TRUE;
}

PHXAPI BOOL GetExitCodeProcess(HANDLE process, DWORD* exitCode)
{
	if (process == PhxCurrentProcessHandle)
	{
		*exitCode = STILL_ACTIVE;
		return TRUE;
	}
	*exitCode = (DWORD)PhxSyscall1(PhxSysGetExitCode, process);
	return TRUE;
}

// The command line as Windows programs parse it: the program's full path, in quotes if it has a space, then the arguments as they were typed
static void PhxBuildCommandLine(const wchar_t* programPath)
{
	const char* line = g_phx.Peb->CommandLine;
	size_t length = g_phx.Peb->CommandLineLength < sizeof(g_phx.Peb->CommandLine) ? (size_t)g_phx.Peb->CommandLineLength : sizeof(g_phx.Peb->CommandLine);
	size_t skip = 0;
	while (skip < length && line[skip] != ' ')
		skip++;
	size_t pathLength = wcslen(programPath);
	BOOL quote = wcschr(programPath, ' ') != NULL;
	wchar_t* wide = (wchar_t*)malloc((pathLength + (length - skip) + 4) * sizeof(wchar_t));
	size_t at = 0;
	if (quote)
		wide[at++] = '"';
	memcpy(wide + at, programPath, pathLength * sizeof(wchar_t));
	at += pathLength;
	if (quote)
		wide[at++] = '"';
	at += (size_t)MultiByteToWideChar(65001, 0, line + skip, (int)(length - skip), wide + at, (int)(length - skip));
	wide[at] = 0;
	g_host.CommandLineW = wide;
	g_host.CommandLineA = PhxAnsiFromWide(wide);
}

// A child of another Windows program starts with what its parent's host sent: the command line exactly as CreateProcess was given it, the environment the parent chose or had, and the directory it named
static BOOL PhxAdoptStartBlock(void)
{
	const PhxStartBlock* block = (const PhxStartBlock*)g_phx.Peb->StartData;
	ULONG64 length = g_phx.Peb->StartDataLength;
	if (block == NULL || length < sizeof(PhxStartBlock) || block->Magic != PhxStartMagic)
		return FALSE;
	ULONG64 chars = (ULONG64)block->CommandLineChars + block->EnvironmentChars + block->DirectoryChars;
	if (block->CommandLineChars == 0 || block->EnvironmentChars == 0 || block->DirectoryChars == 0 || sizeof(PhxStartBlock) + chars * sizeof(wchar_t) > length)
		return FALSE;
	const wchar_t* line = (const wchar_t*)(block + 1);
	const wchar_t* environment = line + block->CommandLineChars;
	const wchar_t* directory = environment + block->EnvironmentChars;
	if (line[block->CommandLineChars - 1] != 0 || environment[block->EnvironmentChars - 1] != 0 || directory[block->DirectoryChars - 1] != 0)
		return FALSE;
	g_host.CommandLineW = _wcsdup(line);
	g_host.CommandLineA = PhxAnsiFromWide(line);
	while (s_environmentCount > 0)
		free(s_environment[--s_environmentCount]);
	for (const wchar_t* entry = environment; *entry != 0 && entry < directory; entry += wcslen(entry) + 1)
	{
		const wchar_t* equals = wcschr(entry + 1, '=');
		if (equals == NULL || equals - entry >= 256)
			continue;
		wchar_t name[256];
		memcpy(name, entry, (size_t)(equals - entry) * sizeof(wchar_t));
		name[equals - entry] = 0;
		PhxSetVariable(name, equals + 1);
	}
	if (directory[0] != 0)
		SetCurrentDirectoryW(directory);
	PhxAttachConsole(block->Streams, block->Columns, block->Rows, block->CursorX, block->CursorY);
	return TRUE;
}

// A program Alloy's terminal started has all three of its streams on the terminal
static void PhxAdoptConsoleBlock(void)
{
	static const BYTE all[3] = { 1, 1, 1 };
	const PhxConsoleBlock* block = (const PhxConsoleBlock*)g_phx.Peb->StartData;
	if (block != NULL && g_phx.Peb->StartDataLength >= sizeof(PhxConsoleBlock) && block->Magic == PhxConsoleMagic)
		PhxAttachConsole(all, block->Columns, block->Rows, block->CursorX, block->CursorY);
}

static void PhxSetUnicodeString(BYTE* at, const wchar_t* text)
{
	size_t length = wcslen(text);
	*(WORD*)at = (WORD)(length * sizeof(wchar_t));
	*(WORD*)(at + 2) = (WORD)((length + 1) * sizeof(wchar_t));
	*(const wchar_t**)(at + 8) = text;
}

// What runtimes read from the PEB without asking: the process parameters (the C runtime reads their flags when it exits), the heap, the processor count and the Windows version
static void PhxBuildProcessBlock(const wchar_t* programPath)
{
	static BYTE s_parameters[0x440];
	static wchar_t s_directory[MAX_PATH];
	BYTE* peb = (BYTE*)g_phx.Peb;
	PhxCurrentDirectory(s_directory, MAX_PATH - 1);
	if (s_directory[wcslen(s_directory) - 1] != '\\')
		wcscat(s_directory, L"\\");
	*(DWORD*)s_parameters = sizeof(s_parameters);
	*(DWORD*)(s_parameters + 0x04) = sizeof(s_parameters);
	*(DWORD*)(s_parameters + 0x08) = 1;
	*(HANDLE*)(s_parameters + 0x20) = GetStdHandle(STD_INPUT_HANDLE);
	*(HANDLE*)(s_parameters + 0x28) = GetStdHandle(STD_OUTPUT_HANDLE);
	*(HANDLE*)(s_parameters + 0x30) = GetStdHandle(STD_ERROR_HANDLE);
	PhxSetUnicodeString(s_parameters + 0x38, s_directory);
	PhxSetUnicodeString(s_parameters + 0x50, g_host.ProgramDirectory);
	PhxSetUnicodeString(s_parameters + 0x60, g_host.Program->Path);
	PhxSetUnicodeString(s_parameters + 0x70, g_host.CommandLineW);
	*(wchar_t**)(s_parameters + 0x80) = GetEnvironmentStringsW();
	PhxSetUnicodeString(s_parameters + 0xB0, programPath);
	PhxSetUnicodeString(s_parameters + 0xC0, L"WinSta0\\Default");
	*(PVOID*)(peb + 0x20) = s_parameters;
	*(HANDLE*)(peb + 0x30) = GetProcessHeap();
	*(DWORD*)(peb + 0xB8) = g_phx.Processors;
	*(DWORD*)(peb + 0x118) = 10;
	*(DWORD*)(peb + 0x11C) = 0;
	*(WORD*)(peb + 0x120) = 19045;
	*(DWORD*)(peb + 0x124) = 2;
}

static DWORD PhxProgramThread(PVOID parameter)
{
	(void)parameter;
	PhxRunModuleEntries(DLL_PROCESS_ATTACH);
	ExitProcess(((DWORD (*)(PVOID))g_host.Program->EntryPoint)(g_phx.Peb));
}

// The layer has started and calls this as its program: argv[0] is the Windows program's path as the kernel resolved it
int wmain(int argc, wchar_t** argv)
{
	PhxInitializeSync();
	PhxInitializeThreadPool();
	PhxInitializeFiles();
	PhxInitializeIo();
	PhxInitializePipes();
	PhxInitializeNative();
	PhxInitializeMappings();
	PhxInitializeResources();
	PhxInitializePorts();
	PhxInitializeSnapshots();
	PhxInitializeRegistry();
	PhxInitializeConsole();
	PhxInitializeModules();
	PhxInitializeHostExceptions();
	PhxBuildEnvironment();
	BOOL started = PhxAdoptStartBlock();
	if (!started)
		PhxAdoptConsoleBlock();
	if (argc < 1)
		PhxFatal(0xC0000135, "winhost: no program to run");

	wchar_t path[MAX_PATH];
	char alloyPath[MAX_PATH];
	size_t length = 0;
	for (; argv[0][length] != 0 && length < MAX_PATH - 1; length++)
		alloyPath[length] = (char)argv[0][length];
	alloyPath[length] = 0;
	wchar_t typed[MAX_PATH];
	PhxPathToWindows(alloyPath, typed, MAX_PATH);
	PhxFullPath(typed, path, MAX_PATH);
	PhxWideCopy(g_host.ProgramDirectory, path, MAX_PATH);
	wchar_t* slash = wcsrchr(g_host.ProgramDirectory, '\\');
	if (slash != NULL)
		*slash = 0;
	PhxChooseCommandProcessor();
	if (!started)
		PhxBuildCommandLine(path);

	PhxModule* program = PhxLoadProgram(path);
	if (program == NULL || program->EntryPoint == NULL || program->IsDll)
		PhxFatal(0xC000007B, "winhost: %s is not a program Alloy can run", alloyPath);

	PhxBuildProcessBlock(path);
	PhxInitializeRuntime();
	PhxInitializeOldRuntime();

	// The first thread's stack is the host's megabyte; a program that asks for more starts on a thread with what it asked for
	const PhxNtHeaders* headers = PhxImageHeaders(program->Base);
	if (headers->SizeOfStackReserve > 0x100000)
	{
		HANDLE thread = CreateThread(NULL, (SIZE_T)headers->SizeOfStackReserve, PhxProgramThread, NULL, 0, NULL);
		if (thread != NULL)
		{
			WaitForSingleObject(thread, INFINITE);
			DWORD code = 0;
			GetExitCodeThread(thread, &code);
			ExitProcess(code);
		}
	}
	PhxProgramThread(NULL);
	return 0;
}
