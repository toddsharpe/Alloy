// Processes: a child started with CreateProcess gets the command line, environment and directory Windows would give it, carried in the kernel's start data to the host that runs it
#include "host.h"
#include "crt.h"

#define ERROR_FILE_NOT_FOUND 2
#define ERROR_BAD_EXE_FORMAT 193
#define ERROR_FILENAME_EXCED_RANGE 206
#define CREATE_UNICODE_ENVIRONMENT 0x400
#define FILE_ATTRIBUTE_DIRECTORY 0x10
#define INVALID_FILE_ATTRIBUTES 0xFFFFFFFF
#define PhxMaxKernelLine 255

typedef struct { HANDLE hProcess; HANDLE hThread; DWORD dwProcessId; DWORD dwThreadId; } PROCESS_INFORMATION;
typedef struct { ULONG64 StdInput, StdOutput, StdError, Flags, Domain, Data, DataLength; } PhxStartInfo;

DWORD GetFileAttributesW(const wchar_t* name);
DWORD GetFullPathNameW(const wchar_t* name, DWORD size, wchar_t* buffer, wchar_t** filePart);
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buffer, DWORD size);

static BOOL PhxIsProgramFile(const wchar_t* path)
{
	DWORD attributes = GetFileAttributesW(path);
	return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

// A name in a directory, as it is and then with .exe when its last part has no extension
static BOOL PhxTryProgram(const wchar_t* directory, const wchar_t* name, wchar_t* found)
{
	wchar_t candidate[MAX_PATH];
	size_t at = 0;
	if (directory != NULL)
	{
		for (; directory[at] != 0 && at < MAX_PATH - 2; at++)
			candidate[at] = directory[at];
		if (at != 0 && candidate[at - 1] != '\\' && candidate[at - 1] != '/')
			candidate[at++] = '\\';
	}
	size_t start = at;
	for (size_t i = 0; name[i] != 0 && at < MAX_PATH - 5; i++)
		candidate[at++] = name[i];
	candidate[at] = 0;
	if (at == start)
		return FALSE;
	if (PhxIsProgramFile(candidate))
		return GetFullPathNameW(candidate, MAX_PATH, found, NULL) != 0;
	const wchar_t* part = candidate + start;
	for (const wchar_t* c = part; *c != 0; c++)
	{
		if (*c == '\\' || *c == '/')
			part = c + 1;
	}
	if (wcschr(part, '.') != NULL)
		return FALSE;
	memcpy(candidate + at, L".exe", 5 * sizeof(wchar_t));
	return PhxIsProgramFile(candidate) && GetFullPathNameW(candidate, MAX_PATH, found, NULL) != 0;
}

// The program a command line names: its first word, quoted or not, looked for where Windows looks (beside the running program, in the current directory, then along Path) unless it says where it is
static BOOL PhxFindProgram(const wchar_t* application, const wchar_t* commandLine, wchar_t* found)
{
	wchar_t name[MAX_PATH];
	size_t length = 0;
	if (application != NULL)
	{
		PhxWideCopy(name, application, MAX_PATH);
		return PhxTryProgram(NULL, name, found);
	}
	const wchar_t* from = commandLine;
	while (*from == ' ' || *from == '\t')
		from++;
	wchar_t end = *from == '"' ? (wchar_t)'"' : (wchar_t)' ';
	if (*from == '"')
		from++;
	for (; from[length] != 0 && from[length] != end && (end == '"' || from[length] != '\t') && length < MAX_PATH - 1; length++)
		name[length] = from[length];
	name[length] = 0;
	if (wcschr(name, '\\') != NULL || wcschr(name, '/') != NULL || wcschr(name, ':') != NULL)
		return PhxTryProgram(NULL, name, found);
	if (PhxTryProgram(g_host.ProgramDirectory, name, found) || PhxTryProgram(NULL, name, found))
		return TRUE;
	wchar_t* path = (wchar_t*)malloc(4096 * sizeof(wchar_t));
	DWORD pathLength = GetEnvironmentVariableW(L"Path", path, 4096);
	BOOL result = FALSE;
	if (pathLength != 0 && pathLength < 4096)
	{
		for (wchar_t* directory = path; directory != NULL && !result;)
		{
			wchar_t* next = wcschr(directory, ';');
			if (next != NULL)
				*next++ = 0;
			result = *directory != 0 && PhxTryProgram(directory, name, found);
			directory = next;
		}
	}
	free(path);
	return result;
}

// What follows the program's name on a command line, from the space before it
static const wchar_t* PhxArguments(const wchar_t* commandLine)
{
	const wchar_t* at = commandLine;
	while (*at == ' ' || *at == '\t')
		at++;
	if (*at == '"')
	{
		for (at++; *at != 0 && *at != '"'; at++)
		{
		}
		return *at == '"' ? at + 1 : at;
	}
	while (*at != 0 && *at != ' ' && *at != '\t')
		at++;
	return at;
}

// An environment block's length in characters with both of its terminators
static size_t PhxBlockLength(const wchar_t* block)
{
	size_t length = 0;
	while (block[length] != 0)
		length += wcslen(block + length) + 1;
	return length + 1;
}

static BOOL PhxIsScript(const wchar_t* path)
{
	const wchar_t* extension = wcsrchr(path, '.');
	return extension != NULL && (_wcsicmp(extension, L".cmd") == 0 || _wcsicmp(extension, L".bat") == 0);
}

// The programs this process started, by process id, the newest written over the oldest: what it may be asked of one later is which program it is, which is how a shell learns whether to wait for it
#define PhxMaxChildren 32
typedef struct { DWORD Id; wchar_t Program[MAX_PATH]; } PhxChild;
static PhxChild s_children[PhxMaxChildren];
static DWORD s_childCount;
static PhxLock s_childLock;

static void PhxRememberChild(DWORD id, const wchar_t* program)
{
	PhxLockAcquire(&s_childLock);
	PhxChild* child = &s_children[s_childCount++ % PhxMaxChildren];
	child->Id = id;
	if (GetFullPathNameW(program, MAX_PATH, child->Program, NULL) == 0)
		PhxWideCopy(child->Program, program, MAX_PATH);
	PhxLockRelease(&s_childLock);
}

// The path of the program a process handle is running, when this process started it
BOOL PhxChildProgram(HANDLE process, wchar_t* program)
{
	BOOL found = FALSE;
	LONG64 id = PhxSyscall1(PhxSysGetProcessId, process);
	PhxLockAcquire(&s_childLock);
	for (int i = 0; i < PhxMaxChildren && !found && id > 0; i++)
	{
		found = s_children[i].Id == (DWORD)id;
		if (found)
			PhxWideCopy(program, s_children[i].Program, MAX_PATH);
	}
	PhxLockRelease(&s_childLock);
	return found;
}

static ULONG64 PhxInheritable(HANDLE handle)
{
	return handle == NULL || handle == INVALID_HANDLE_VALUE || handle == PhxLogHandle || handle == PhxCurrentProcessHandle || handle == PhxCurrentThreadHandle ? 0 : (ULONG64)handle;
}

PHXAPI BOOL CreateProcessW(const wchar_t* application, wchar_t* commandLine, PVOID processAttributes, PVOID threadAttributes, BOOL inheritHandles, DWORD flags, PVOID environment, const wchar_t* directory, STARTUPINFOW* startup, PROCESS_INFORMATION* information)
{
	(void)processAttributes;
	(void)threadAttributes;
	(void)inheritHandles;
	wchar_t program[MAX_PATH];
	char line[PhxMaxKernelLine + 1];
	if ((application == NULL && commandLine == NULL) || !PhxFindProgram(application, commandLine != NULL ? commandLine : L"", program))
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return FALSE;
	}
	// A script is run by the command interpreter ComSpec names, which is given the whole line in quotes after /c, as Windows runs one
	if (PhxIsScript(program))
	{
		wchar_t processor[MAX_PATH];
		DWORD named = GetEnvironmentVariableW(L"ComSpec", processor, MAX_PATH);
		if (named == 0 || named >= MAX_PATH || PhxIsScript(processor) || !PhxIsProgramFile(processor))
		{
			SetLastError(ERROR_FILE_NOT_FOUND);
			return FALSE;
		}
		const wchar_t* script = commandLine != NULL ? commandLine : application;
		const wchar_t* quote = commandLine != NULL ? L"" : L"\"";
		wchar_t* scriptLine = (wchar_t*)malloc((wcslen(processor) + wcslen(script) + 16) * sizeof(wchar_t));
		wcscpy(scriptLine, L"\"");
		wcscat(scriptLine, processor);
		wcscat(scriptLine, L"\" /c \"");
		wcscat(scriptLine, quote);
		wcscat(scriptLine, script);
		wcscat(scriptLine, quote);
		wcscat(scriptLine, L"\"");
		BOOL created = CreateProcessW(processor, scriptLine, processAttributes, threadAttributes, inheritHandles, flags, environment, directory, startup, information);
		free(scriptLine);
		return created;
	}
	int lineLength = PhxPathToAlloy(program, line, PhxMaxKernelLine);
	if (lineLength <= 0)
	{
		SetLastError(ERROR_FILENAME_EXCED_RANGE);
		return FALSE;
	}
	// The kernel's line names the image and has room for the arguments an Alloy program reads from it; a Windows program's host takes the whole line from the start data
	const wchar_t* arguments = commandLine != NULL ? PhxArguments(commandLine) : L"";
	for (size_t i = 0; arguments[i] != 0 && lineLength < PhxMaxKernelLine; i++)
		line[lineLength++] = arguments[i] < 0x80 ? (char)arguments[i] : '?';

	wchar_t* quoted = NULL;
	if (commandLine == NULL)
	{
		size_t length = wcslen(application);
		quoted = (wchar_t*)malloc((length + 3) * sizeof(wchar_t));
		quoted[0] = '"';
		memcpy(quoted + 1, application, length * sizeof(wchar_t));
		quoted[length + 1] = '"';
		quoted[length + 2] = 0;
	}
	const wchar_t* childLine = commandLine != NULL ? commandLine : quoted;
	wchar_t* ownBlock = NULL;
	const wchar_t* block = (const wchar_t*)environment;
	if (environment == NULL)
	{
		block = ownBlock = GetEnvironmentStringsW();
	}
	else if ((flags & CREATE_UNICODE_ENVIRONMENT) == 0)
	{
		const char* narrow = (const char*)environment;
		size_t bytes = 0;
		while (narrow[bytes] != 0)
			bytes += strlen(narrow + bytes) + 1;
		ownBlock = (wchar_t*)malloc((bytes + 2) * sizeof(wchar_t));
		int converted = MultiByteToWideChar(65001, 0, narrow, (int)bytes + 1, ownBlock, (int)bytes + 1);
		ownBlock[converted] = 0;
		block = ownBlock;
	}
	size_t lineChars = wcslen(childLine) + 1;
	size_t blockChars = PhxBlockLength(block);
	size_t directoryChars = directory != NULL ? wcslen(directory) + 1 : 1;
	size_t dataLength = sizeof(PhxStartBlock) + (lineChars + blockChars + directoryChars) * sizeof(wchar_t);
	PhxStartBlock* data = (PhxStartBlock*)calloc(1, dataLength);
	data->Magic = PhxStartMagic;
	data->CommandLineChars = (DWORD)lineChars;
	data->EnvironmentChars = (DWORD)blockChars;
	data->DirectoryChars = (DWORD)directoryChars;
	wchar_t* text = (wchar_t*)(data + 1);
	memcpy(text, childLine, lineChars * sizeof(wchar_t));
	memcpy(text + lineChars, block, blockChars * sizeof(wchar_t));
	if (directory != NULL)
		memcpy(text + lineChars + blockChars, directory, directoryChars * sizeof(wchar_t));
	if (environment == NULL)
		FreeEnvironmentStringsW(ownBlock);
	else
		free(ownBlock);
	free(quoted);

	// The child's streams are the ones the caller names, or the caller's own, and the child is told which of them are the console's; the kernel log needs no handle, being where a process with none writes
	BOOL named = startup != NULL && (startup->dwFlags & STARTF_USESTDHANDLES) != 0;
	HANDLE streams[3] = { named ? startup->hStdInput : GetStdHandle(STD_INPUT_HANDLE), named ? startup->hStdOutput : GetStdHandle(STD_OUTPUT_HANDLE), named ? startup->hStdError : GetStdHandle(STD_ERROR_HANDLE) };
	PhxStartInfo start;
	memset(&start, 0, sizeof(start));
	start.StdInput = PhxInheritable(streams[0]);
	start.StdOutput = PhxInheritable(streams[1]);
	start.StdError = PhxInheritable(streams[2]);
	PhxDescribeConsole(streams, data);
	start.Data = (ULONG64)data;
	start.DataLength = dataLength;
	LONG64 process = PhxSyscall4(PhxSysCreateProcess, line, lineLength, 0, &start);
	free(data);
	if (process <= 0)
	{
		SetLastError(ERROR_BAD_EXE_FORMAT);
		return FALSE;
	}
	// The kernel gives out no handle to the child's first thread, so an event stands in: it can be closed, and nothing waits on it
	information->hProcess = (HANDLE)process;
	information->hThread = PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL);
	information->dwProcessId = (DWORD)PhxSyscall1(PhxSysGetProcessId, process);
	information->dwThreadId = information->dwProcessId;
	PhxRememberChild(information->dwProcessId, program);
	return TRUE;
}

PHXAPI BOOL CreateProcessA(const char* application, char* commandLine, PVOID processAttributes, PVOID threadAttributes, BOOL inheritHandles, DWORD flags, PVOID environment, const char* directory, STARTUPINFOW* startup, PROCESS_INFORMATION* information)
{
	wchar_t* wideApplication = application != NULL ? PhxWideFromAnsi(application) : NULL;
	wchar_t* wideLine = commandLine != NULL ? PhxWideFromAnsi(commandLine) : NULL;
	wchar_t* wideDirectory = directory != NULL ? PhxWideFromAnsi(directory) : NULL;
	BOOL result = CreateProcessW(wideApplication, wideLine, processAttributes, threadAttributes, inheritHandles, flags, environment, wideDirectory, startup, information);
	free(wideApplication);
	free(wideLine);
	free(wideDirectory);
	return result;
}

PHXAPI HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD processId)
{
	(void)access;
	(void)inherit;
	LONG64 process = PhxSyscall1(PhxSysOpenProcess, processId);
	if (process <= 0)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	return (HANDLE)process;
}

PHXAPI DWORD GetProcessId(HANDLE process)
{
	if (process == PhxCurrentProcessHandle)
		return GetCurrentProcessId();
	LONG64 id = PhxSyscall1(PhxSysGetProcessId, process);
	if (id <= 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return 0;
	}
	return (DWORD)id;
}

// The program a name means, searched for as CreateProcess does when no directory is given
PHXAPI DWORD SearchPathW(const wchar_t* path, const wchar_t* fileName, const wchar_t* extension, DWORD size, wchar_t* buffer, wchar_t** filePart)
{
	wchar_t found[MAX_PATH];
	wchar_t name[MAX_PATH];
	PhxWideCopy(name, fileName, MAX_PATH - 5);
	if (extension != NULL && wcsrchr(name, '.') == NULL)
		wcscat(name, extension);
	BOOL located = FALSE;
	if (path != NULL)
	{
		wchar_t* copy = _wcsdup(path);
		for (wchar_t* directory = copy; directory != NULL && !located;)
		{
			wchar_t* next = wcschr(directory, ';');
			if (next != NULL)
				*next++ = 0;
			wchar_t candidate[MAX_PATH];
			PhxWideCopy(candidate, directory, MAX_PATH - 1);
			size_t length = wcslen(candidate);
			if (length != 0 && candidate[length - 1] != '\\' && length + wcslen(name) + 1 < MAX_PATH)
				wcscat(candidate, L"\\");
			if (wcslen(candidate) + wcslen(name) < MAX_PATH)
			{
				wcscat(candidate, name);
				located = PhxIsProgramFile(candidate) && GetFullPathNameW(candidate, MAX_PATH, found, NULL) != 0;
			}
			directory = next;
		}
		free(copy);
	}
	else
	{
		wchar_t quoted[MAX_PATH + 2];
		quoted[0] = '"';
		PhxWideCopy(quoted + 1, name, MAX_PATH);
		wcscat(quoted, L"\"");
		located = PhxIsProgramFile(name) ? GetFullPathNameW(name, MAX_PATH, found, NULL) != 0 : PhxFindProgram(NULL, quoted, found);
	}
	if (!located)
	{
		SetLastError(ERROR_FILE_NOT_FOUND);
		return 0;
	}
	DWORD length = (DWORD)wcslen(found);
	if (length >= size)
		return length + 1;
	memcpy(buffer, found, (length + 1) * sizeof(wchar_t));
	if (filePart != NULL)
	{
		wchar_t* slash = wcsrchr(buffer, '\\');
		*filePart = slash != NULL ? slash + 1 : buffer;
	}
	return length;
}
