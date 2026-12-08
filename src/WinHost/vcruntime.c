// vcruntime140.dll's C side for programs that link it as a DLL: the per-thread exception slots the startup code reads, and the small calls the compiler's own runtime pieces make. Its C++ side is the real DLL's business
#include "host.h"
#include "crt.h"

void RtlUnwind(PVOID targetFrame, PVOID targetIp, EXCEPTION_RECORD* record, PVOID returnValue);
BOOL InitializeCriticalSectionEx(CRITICAL_SECTION* section, DWORD spinCount, DWORD flags);

static __declspec(thread) PVOID t_currentException;
static __declspec(thread) PVOID t_currentContext;
static __declspec(thread) int t_processingThrow;
static PVOID s_translator;

PHXAPI PVOID* __current_exception(void)
{
	return &t_currentException;
}

PHXAPI PVOID* __current_exception_context(void)
{
	return &t_currentContext;
}

PHXAPI int* __processing_throw(void)
{
	return &t_processingThrow;
}

PHXAPI PVOID _set_se_translator(PVOID translator)
{
	return _InterlockedExchangePointer(&s_translator, translator);
}

PHXAPI void _local_unwind(PVOID frame, PVOID target)
{
	RtlUnwind(frame, target, NULL, NULL);
}

PHXAPI __declspec(noreturn) void __report_gsfailure(ULONG64 cookie)
{
	(void)cookie;
	PhxFlushStreams();
	PhxFatal(0xC0000409, "winhost: a stack buffer overrun was detected (called from %p)", _ReturnAddress());
}

PHXAPI void __telemetry_main_invoke_trigger(PVOID instance)
{
	(void)instance;
}

PHXAPI void __telemetry_main_return_trigger(PVOID instance)
{
	(void)instance;
}

PHXAPI DWORD __vcrt_GetModuleFileNameW(HMODULE module, wchar_t* buffer, DWORD size)
{
	return GetModuleFileNameW(module, buffer, size);
}

PHXAPI HMODULE __vcrt_GetModuleHandleW(const wchar_t* name)
{
	return GetModuleHandleW(name);
}

PHXAPI HMODULE __vcrt_LoadLibraryExW(const wchar_t* name, HANDLE file, DWORD flags)
{
	return LoadLibraryExW(name, file, flags);
}

PHXAPI BOOL __vcrt_InitializeCriticalSectionEx(CRITICAL_SECTION* section, DWORD spinCount, DWORD flags)
{
	return InitializeCriticalSectionEx(section, spinCount, flags);
}
