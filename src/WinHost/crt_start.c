// The C runtime's start and end for programs that link it as a DLL: arguments and environment as the startup code asks for them, initializer tables, exit in the UCRT's order, signals, threads and the handlers a program may install
#include "host.h"
#include "crt.h"

#define SIG_DFL ((PhxSignalHandler)0)
#define SIG_IGN ((PhxSignalHandler)1)
#define SIG_ERR ((PhxSignalHandler)-1)
#define SIGINT 2
#define SIGILL 4
#define SIGFPE 8
#define SIGSEGV 11
#define SIGTERM 15
#define SIGBREAK 21
#define SIGABRT 22
#define PhxSignalCount 23
#define EAGAIN 11

typedef void (*PhxSignalHandler)(int);
typedef void (*PhxThreadLocalCallback)(PVOID module, DWORD reason, PVOID reserved);
typedef void (*PhxInvalidParameterHandler)(const wchar_t* expression, const wchar_t* function, const wchar_t* file, unsigned line, uintptr_t reserved);

DWORD ResumeThread(HANDLE thread);
void PhxBase_cexit(void);

// The arguments, the environment and the program's name are variables msvcrt.dll exports under these names, which old programs read directly; the UCRT's programs reach the same ones through the __p_ calls
PHXAPI int __argc;
PHXAPI char** __argv;
PHXAPI wchar_t** __wargv;
PHXAPI char** _environ;
PHXAPI wchar_t** _wenviron;
PHXAPI char* _pgmptr;
PHXAPI wchar_t* _wpgmptr;
static CRITICAL_SECTION s_environmentLock;
static PhxThreadLocalCallback s_threadLocalExit;
static volatile LONG s_exitStarted;
static PhxSignalHandler s_signals[PhxSignalCount];
static _PVFV s_terminateHandler;
static _PVFV s_purecallHandler;
static PhxInvalidParameterHandler s_invalidParameterHandler;
static int s_newMode;
static int s_errorMode;
static unsigned s_abortBehavior = 2;

// Microsoft's rules: the program name ends at a space outside quotes; in an argument 2n backslashes and a quote are n backslashes and a quote mark, 2n+1 are n backslashes and a quote, and two quotes inside quotes are one
static void PhxParseCommandLine(const wchar_t* line, wchar_t** arguments, wchar_t* text, int* count, size_t* length)
{
	const wchar_t* at = line;
	size_t used = 0;
	int found = 1;
	BOOL quoted = FALSE;
	if (arguments != NULL)
		arguments[0] = text;
	for (; *at != 0 && (quoted || (*at != ' ' && *at != '\t')); at++)
	{
		if (*at == '"')
		{
			quoted = !quoted;
			continue;
		}
		if (text != NULL)
			text[used] = *at;
		used++;
	}
	if (text != NULL)
		text[used] = 0;
	used++;
	quoted = FALSE;
	for (;;)
	{
		while (*at == ' ' || *at == '\t')
			at++;
		if (*at == 0)
			break;
		if (arguments != NULL)
			arguments[found] = text + used;
		found++;
		for (;;)
		{
			BOOL copy = TRUE;
			size_t slashes = 0;
			for (; *at == '\\'; at++)
				slashes++;
			if (*at == '"')
			{
				if (slashes % 2 == 0 && quoted && at[1] == '"')
				{
					at++;
				}
				else if (slashes % 2 == 0)
				{
					copy = FALSE;
					quoted = !quoted;
				}
				slashes /= 2;
			}
			for (; slashes > 0; slashes--)
			{
				if (text != NULL)
					text[used] = '\\';
				used++;
			}
			if (*at == 0 || (!quoted && (*at == ' ' || *at == '\t')))
				break;
			if (copy && text != NULL)
				text[used] = *at;
			if (copy)
				used++;
			at++;
		}
		if (text != NULL)
			text[used] = 0;
		used++;
	}
	*count = found;
	*length = used;
}

// The C runtime's view of the environment is its own two tables, made once from the process's and changed only by putenv
static void PhxBuildRuntimeEnvironment(void)
{
	wchar_t* block = GetEnvironmentStringsW();
	int count = 0;
	for (const wchar_t* at = block; *at != 0; at += wcslen(at) + 1)
		count++;
	_wenviron = (wchar_t**)calloc((size_t)count + 1, sizeof(wchar_t*));
	_environ = (char**)calloc((size_t)count + 1, sizeof(char*));
	int index = 0;
	for (const wchar_t* at = block; *at != 0; at += wcslen(at) + 1)
	{
		_wenviron[index] = _wcsdup(at);
		_environ[index++] = PhxAnsiFromWide(at);
	}
	FreeEnvironmentStringsW(block);
}

// Called before any of the program's code runs, DLL entry points included
void PhxInitializeRuntime(void)
{
	InitializeCriticalSection(&s_environmentLock);
	PhxInitializeStreams();
	PhxStartClock();
	int count = 0;
	size_t length = 0;
	PhxParseCommandLine(g_host.CommandLineW, NULL, NULL, &count, &length);
	__wargv = (wchar_t**)malloc(((size_t)count + 1) * sizeof(wchar_t*) + length * sizeof(wchar_t));
	PhxParseCommandLine(g_host.CommandLineW, __wargv, (wchar_t*)(__wargv + count + 1), &count, &length);
	__wargv[count] = NULL;
	__argv = (char**)malloc(((size_t)count + 1) * sizeof(char*));
	for (int i = 0; i < count; i++)
		__argv[i] = PhxAnsiFromWide(__wargv[i]);
	__argv[count] = NULL;
	__argc = count;
	_wpgmptr = g_host.Program->Path;
	_pgmptr = PhxAnsiFromWide(_wpgmptr);
	PhxBuildRuntimeEnvironment();
}

PHXAPI int* __p___argc(void)
{
	return &__argc;
}

PHXAPI char*** __p___argv(void)
{
	return &__argv;
}

PHXAPI wchar_t*** __p___wargv(void)
{
	return &__wargv;
}

PHXAPI char*** __p__environ(void)
{
	return &_environ;
}

PHXAPI wchar_t*** __p__wenviron(void)
{
	return &_wenviron;
}

PHXAPI char** __p__acmdln(void)
{
	return &g_host.CommandLineA;
}

PHXAPI wchar_t** __p__wcmdln(void)
{
	return &g_host.CommandLineW;
}

PHXAPI char** __p__pgmptr(void)
{
	return &_pgmptr;
}

PHXAPI wchar_t** __p__wpgmptr(void)
{
	return &_wpgmptr;
}

PHXAPI errno_t _get_pgmptr(char** value)
{
	*value = _pgmptr;
	return 0;
}

PHXAPI errno_t _get_wpgmptr(wchar_t** value)
{
	*value = _wpgmptr;
	return 0;
}

PHXAPI char** _get_initial_narrow_environment(void)
{
	return _environ;
}

PHXAPI wchar_t** _get_initial_wide_environment(void)
{
	return _wenviron;
}

PHXAPI int _configure_wide_argv(int mode)
{
	(void)mode;
	return 0;
}

PHXAPI int _initialize_wide_environment(void)
{
	return 0;
}

PHXAPI char* getenv(const char* name)
{
	size_t length = strlen(name);
	for (char** at = _environ; *at != NULL; at++)
	{
		if (_strnicmp(*at, name, length) == 0 && (*at)[length] == '=')
			return *at + length + 1;
	}
	return NULL;
}

PHXAPI wchar_t* _wgetenv(const wchar_t* name)
{
	size_t length = wcslen(name);
	for (wchar_t** at = _wenviron; *at != NULL; at++)
	{
		if (_wcsnicmp(*at, name, length) == 0 && (*at)[length] == '=')
			return *at + length + 1;
	}
	return NULL;
}

PHXAPI errno_t getenv_s(size_t* required, char* buffer, size_t size, const char* name)
{
	const char* value = getenv(name);
	*required = value != NULL ? strlen(value) + 1 : 0;
	if (value == NULL || *required > size)
		return value == NULL ? 0 : ERANGE;
	memcpy(buffer, value, *required);
	return 0;
}

PHXAPI errno_t _wgetenv_s(size_t* required, wchar_t* buffer, size_t size, const wchar_t* name)
{
	const wchar_t* value = _wgetenv(name);
	*required = value != NULL ? wcslen(value) + 1 : 0;
	if (value == NULL || *required > size)
		return value == NULL ? 0 : ERANGE;
	memcpy(buffer, value, *required * sizeof(wchar_t));
	return 0;
}

PHXAPI errno_t _dupenv_s(char** buffer, size_t* count, const char* name)
{
	const char* value = getenv(name);
	*buffer = value != NULL ? _strdup(value) : NULL;
	if (count != NULL)
		*count = value != NULL ? strlen(value) + 1 : 0;
	return 0;
}

PHXAPI errno_t _wdupenv_s(wchar_t** buffer, size_t* count, const wchar_t* name)
{
	const wchar_t* value = _wgetenv(name);
	*buffer = value != NULL ? _wcsdup(value) : NULL;
	if (count != NULL)
		*count = value != NULL ? wcslen(value) + 1 : 0;
	return 0;
}

// One variable set or removed in the process's environment and in both of the runtime's tables
PHXAPI errno_t _wputenv_s(const wchar_t* name, const wchar_t* value)
{
	if (name == NULL || value == NULL || name[0] == 0 || wcschr(name, '=') != NULL)
		return EINVAL;
	BOOL remove = value[0] == 0;
	SetEnvironmentVariableW(name, remove ? NULL : value);
	size_t nameLength = wcslen(name);
	EnterCriticalSection(&s_environmentLock);
	int count = 0;
	int index = -1;
	for (; _wenviron[count] != NULL; count++)
	{
		if (index < 0 && _wcsnicmp(_wenviron[count], name, nameLength) == 0 && _wenviron[count][nameLength] == '=')
			index = count;
	}
	if (remove && index >= 0)
	{
		free(_wenviron[index]);
		free(_environ[index]);
		for (int i = index; i < count; i++)
		{
			_wenviron[i] = _wenviron[i + 1];
			_environ[i] = _environ[i + 1];
		}
	}
	else if (!remove)
	{
		wchar_t* entry = (wchar_t*)malloc((nameLength + wcslen(value) + 2) * sizeof(wchar_t));
		memcpy(entry, name, nameLength * sizeof(wchar_t));
		entry[nameLength] = '=';
		wcscpy(entry + nameLength + 1, value);
		if (index < 0)
		{
			_wenviron = (wchar_t**)realloc(_wenviron, ((size_t)count + 2) * sizeof(wchar_t*));
			_environ = (char**)realloc(_environ, ((size_t)count + 2) * sizeof(char*));
			_wenviron[count + 1] = NULL;
			_environ[count + 1] = NULL;
			index = count;
		}
		else
		{
			free(_wenviron[index]);
			free(_environ[index]);
		}
		_wenviron[index] = entry;
		_environ[index] = PhxAnsiFromWide(entry);
	}
	LeaveCriticalSection(&s_environmentLock);
	return 0;
}

PHXAPI errno_t _putenv_s(const char* name, const char* value)
{
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* wideValue = PhxWideFromAnsi(value);
	errno_t result = _wputenv_s(wideName, wideValue);
	free(wideName);
	free(wideValue);
	return result;
}

PHXAPI int _wputenv(const wchar_t* assignment)
{
	const wchar_t* equals = assignment != NULL ? wcschr(assignment, '=') : NULL;
	if (equals == NULL || equals == assignment)
		return -1;
	wchar_t* name = _wcsdup(assignment);
	name[equals - assignment] = 0;
	errno_t result = _wputenv_s(name, equals + 1);
	free(name);
	return result == 0 ? 0 : -1;
}

PHXAPI int _putenv(const char* assignment)
{
	wchar_t* wide = PhxWideFromAnsi(assignment);
	int result = _wputenv(wide);
	free(wide);
	return result;
}

PHXAPI void _initterm(_PVFV* first, _PVFV* last)
{
	for (; first < last; first++)
	{
		if (*first != NULL)
			(*first)();
	}
}

PHXAPI int _initterm_e(_PIFV* first, _PIFV* last)
{
	for (; first < last; first++)
	{
		int result = *first != NULL ? (*first)() : 0;
		if (result != 0)
			return result;
	}
	return 0;
}

PHXAPI void _register_thread_local_exe_atexit_callback(PhxThreadLocalCallback callback)
{
	s_threadLocalExit = callback;
}

// What exit does before the process ends, once: the executable's thread-local destructors, the atexit list, then the streams
PHXAPI void _cexit(void)
{
	if (_InterlockedExchange(&s_exitStarted, 1) != 0)
		return;
	if (s_threadLocalExit != NULL)
		s_threadLocalExit(NULL, DLL_PROCESS_DETACH, NULL);
	PhxBase_cexit();
	PhxFlushStreams();
}

PHXAPI void _c_exit(void)
{
}

PHXAPI __declspec(noreturn) void exit(int code)
{
	_cexit();
	ExitProcess((DWORD)code);
}

PHXAPI __declspec(noreturn) void _exit(int code)
{
	ExitProcess((DWORD)code);
}

PHXAPI __declspec(noreturn) void _Exit(int code)
{
	ExitProcess((DWORD)code);
}

PHXAPI __declspec(noreturn) void quick_exit(int code)
{
	ExitProcess((DWORD)code);
}

PHXAPI int atexit(_PVFV function)
{
	return _crt_atexit(function);
}

PHXAPI _PVFV _onexit(_PVFV function)
{
	return _crt_atexit(function) == 0 ? function : NULL;
}

PHXAPI int at_quick_exit(_PVFV function)
{
	return _crt_at_quick_exit(function);
}

PHXAPI PhxSignalHandler signal(int number, PhxSignalHandler handler)
{
	if (number <= 0 || number >= PhxSignalCount)
	{
		errno = EINVAL;
		return SIG_ERR;
	}
	return (PhxSignalHandler)_InterlockedExchangePointer((PVOID*)&s_signals[number], (PVOID)handler);
}

// A handler runs once and the signal goes back to its default, which ends the program with exit code 3
PHXAPI int raise(int number)
{
	if (number <= 0 || number >= PhxSignalCount)
	{
		errno = EINVAL;
		return -1;
	}
	PhxSignalHandler handler = s_signals[number];
	if (handler == SIG_IGN)
		return 0;
	if (handler == SIG_DFL)
		_exit(3);
	s_signals[number] = SIG_DFL;
	handler(number);
	return 0;
}

// The executable's startup code wraps main in a handler with this for a filter: a fault becomes its signal when the program installed a handler for one, and stays an exception otherwise
PHXAPI int _seh_filter_exe(unsigned long code, EXCEPTION_POINTERS* pointers)
{
	(void)pointers;
	int number = code == 0xC0000005 ? SIGSEGV : code == 0xC000001D || code == 0xC0000096 ? SIGILL : code >= 0xC000008D && code <= 0xC0000093 ? SIGFPE : 0;
	PhxSignalHandler handler = number != 0 ? s_signals[number] : SIG_DFL;
	if (handler == SIG_DFL)
		return EXCEPTION_CONTINUE_SEARCH;
	if (handler == SIG_IGN)
		return EXCEPTION_CONTINUE_EXECUTION;
	s_signals[number] = SIG_DFL;
	handler(number);
	return EXCEPTION_CONTINUE_EXECUTION;
}

PHXAPI int _XcptFilter(unsigned long code, EXCEPTION_POINTERS* pointers)
{
	return _seh_filter_exe(code, pointers);
}

// Windows ends an aborted program with a fail fast and says nothing; the line here is for whoever reads the log
__declspec(noreturn) void abort(void)
{
	if (s_signals[SIGABRT] != SIG_DFL)
		raise(SIGABRT);
	PhxFlushStreams();
	PhxFatal(0xC0000409, "winhost: abort() called");
}

PHXAPI __declspec(noreturn) void terminate(void)
{
	if (s_terminateHandler != NULL)
		s_terminateHandler();
	abort();
}

PHXAPI _PVFV set_terminate(_PVFV handler)
{
	return (_PVFV)_InterlockedExchangePointer((PVOID*)&s_terminateHandler, (PVOID)handler);
}

PHXAPI _PVFV _get_terminate(void)
{
	return s_terminateHandler;
}

PHXAPI _PVFV set_unexpected(_PVFV handler)
{
	(void)handler;
	return NULL;
}

PHXAPI _PVFV _get_unexpected(void)
{
	return NULL;
}

PHXAPI __declspec(noreturn) void unexpected(void)
{
	terminate();
}

PHXAPI __declspec(noreturn) void _purecall(void)
{
	if (s_purecallHandler != NULL)
		s_purecallHandler();
	PhxFlushStreams();
	PhxFatal(0xC0000409, "winhost: pure virtual function call");
}

PHXAPI _PVFV _set_purecall_handler(_PVFV handler)
{
	return (_PVFV)_InterlockedExchangePointer((PVOID*)&s_purecallHandler, (PVOID)handler);
}

PHXAPI _PVFV _get_purecall_handler(void)
{
	return s_purecallHandler;
}

PHXAPI PhxInvalidParameterHandler _set_invalid_parameter_handler(PhxInvalidParameterHandler handler)
{
	return (PhxInvalidParameterHandler)_InterlockedExchangePointer((PVOID*)&s_invalidParameterHandler, (PVOID)handler);
}

PHXAPI PhxInvalidParameterHandler _get_invalid_parameter_handler(void)
{
	return s_invalidParameterHandler;
}

PHXAPI PhxInvalidParameterHandler _set_thread_local_invalid_parameter_handler(PhxInvalidParameterHandler handler)
{
	return _set_invalid_parameter_handler(handler);
}

PHXAPI PhxInvalidParameterHandler _get_thread_local_invalid_parameter_handler(void)
{
	return s_invalidParameterHandler;
}

PHXAPI __declspec(noreturn) void _invoke_watson(const wchar_t* expression, const wchar_t* function, const wchar_t* file, unsigned line, uintptr_t reserved)
{
	(void)expression;
	(void)function;
	(void)file;
	(void)line;
	(void)reserved;
	PhxFlushStreams();
	PhxFatal(0xC0000409, "winhost: the C runtime was given an invalid parameter (called from %p)", _ReturnAddress());
}

// The program's handler may return, and then the function that found the bad argument returns its error
PHXAPI void _invalid_parameter(const wchar_t* expression, const wchar_t* function, const wchar_t* file, unsigned line, uintptr_t reserved)
{
	if (s_invalidParameterHandler == NULL)
		_invoke_watson(expression, function, file, line, reserved);
	s_invalidParameterHandler(expression, function, file, line, reserved);
}

PHXAPI void _invalid_parameter_noinfo(void)
{
	_invalid_parameter(NULL, NULL, NULL, 0, 0);
}

PHXAPI __declspec(noreturn) void _invalid_parameter_noinfo_noreturn(void)
{
	_invalid_parameter(NULL, NULL, NULL, 0, 0);
	_invoke_watson(NULL, NULL, NULL, 0, 0);
}

PHXAPI void _set_app_type(int type)
{
	(void)type;
}

PHXAPI void __setusermatherr(PVOID handler)
{
	(void)handler;
}

PHXAPI int _configthreadlocale(int flag)
{
	(void)flag;
	return 2;
}

PHXAPI int _set_new_mode(int mode)
{
	int previous = s_newMode;
	s_newMode = mode;
	return previous;
}

PHXAPI int _query_new_mode(void)
{
	return s_newMode;
}

PHXAPI int _set_error_mode(int mode)
{
	int previous = s_errorMode;
	if (mode >= 0 && mode <= 2)
		s_errorMode = mode;
	return previous;
}

PHXAPI unsigned _set_abort_behavior(unsigned flags, unsigned mask)
{
	unsigned previous = s_abortBehavior;
	s_abortBehavior = (s_abortBehavior & ~mask) | (flags & mask);
	return previous;
}

PHXAPI unsigned _controlfp(unsigned value, unsigned mask)
{
	(void)value;
	(void)mask;
	return 0x9001F;
}

PHXAPI errno_t _controlfp_s(unsigned* current, unsigned value, unsigned mask)
{
	if (current != NULL)
		*current = _controlfp(value, mask);
	return 0;
}

PHXAPI unsigned _control87(unsigned value, unsigned mask)
{
	return _controlfp(value, mask);
}

PHXAPI unsigned _clearfp(void)
{
	return 0;
}

PHXAPI unsigned _statusfp(void)
{
	return 0;
}

PHXAPI void _fpreset(void)
{
}

typedef struct
{
	unsigned (*Start)(void* argument);
	void (*StartVoid)(void* argument);
	void* Argument;
	HANDLE Thread;
} PhxRuntimeThread;

// A _beginthread thread owns its handle and closes it on the way out; a _beginthreadex thread's belongs to whoever started it
static DWORD PhxRuntimeThreadEntry(PVOID parameter)
{
	PhxRuntimeThread start = *(PhxRuntimeThread*)parameter;
	free(parameter);
	if (start.Start != NULL)
		return start.Start(start.Argument);
	start.StartVoid(start.Argument);
	CloseHandle(start.Thread);
	return 0;
}

PHXAPI uintptr_t _beginthreadex(void* security, unsigned stackSize, unsigned (*start)(void*), void* argument, unsigned flags, unsigned* threadId)
{
	PhxRuntimeThread* block = (PhxRuntimeThread*)calloc(1, sizeof(PhxRuntimeThread));
	block->Start = start;
	block->Argument = argument;
	DWORD id = 0;
	HANDLE thread = CreateThread(security, stackSize, PhxRuntimeThreadEntry, block, flags, &id);
	if (thread == NULL)
	{
		free(block);
		errno = EAGAIN;
		return 0;
	}
	if (threadId != NULL)
		*threadId = id;
	return (uintptr_t)thread;
}

PHXAPI uintptr_t _beginthread(void (*start)(void*), unsigned stackSize, void* argument)
{
	PhxRuntimeThread* block = (PhxRuntimeThread*)calloc(1, sizeof(PhxRuntimeThread));
	block->StartVoid = start;
	block->Argument = argument;
	HANDLE thread = CreateThread(NULL, stackSize, PhxRuntimeThreadEntry, block, CREATE_SUSPENDED, NULL);
	if (thread == NULL)
	{
		free(block);
		errno = EAGAIN;
		return (uintptr_t)-1;
	}
	block->Thread = thread;
	ResumeThread(thread);
	return (uintptr_t)thread;
}

PHXAPI __declspec(noreturn) void _endthreadex(unsigned code)
{
	extern __declspec(noreturn) void ExitThread(DWORD exitCode);
	ExitThread(code);
}

PHXAPI __declspec(noreturn) void _endthread(void)
{
	_endthreadex(0);
}
