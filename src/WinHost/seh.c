// Exceptions for programs: vectored handlers, frame-based dispatch and unwinding over every module's function tables, the C language handler, tables for generated code, and the last report
#include "host.h"
#include "crt.h"

#define EXCEPTION_UNWINDING 0x2
#define EXCEPTION_EXIT_UNWIND 0x4
#define EXCEPTION_STACK_INVALID 0x8
#define EXCEPTION_NESTED_CALL 0x10
#define EXCEPTION_TARGET_UNWIND 0x20
#define EXCEPTION_COLLIDED_UNWIND 0x40
#define STATUS_UNWIND 0xC0000027
#define STATUS_LONGJUMP 0x80000026
#define STATUS_UNWIND_CONSOLIDATE 0x80000029
#define STATUS_NONCONTINUABLE_EXCEPTION 0xC0000025
#define STATUS_INVALID_DISPOSITION 0xC0000026
#define STATUS_BAD_FUNCTION_TABLE 0xC00000FF
#define UNW_FLAG_EHANDLER 1
#define UNW_FLAG_UHANDLER 2

enum { ExceptionContinueExecution, ExceptionContinueSearch, ExceptionNestedException, ExceptionCollidedUnwind };

typedef struct
{
	DWORD64 ControlPc;
	DWORD64 ImageBase;
	RUNTIME_FUNCTION* FunctionEntry;
	DWORD64 EstablisherFrame;
	DWORD64 TargetIp;
	CONTEXT* ContextRecord;
	PVOID LanguageHandler;
	PVOID HandlerData;
	PVOID HistoryTable;
	DWORD ScopeIndex;
	DWORD Fill0;
} DISPATCHER_CONTEXT;

typedef int (*PhxLanguageHandler)(EXCEPTION_RECORD* record, PVOID frame, CONTEXT* context, DISPATCHER_CONTEXT* dispatch);
typedef RUNTIME_FUNCTION* (*PhxFunctionCallback)(DWORD64 pc, PVOID context);

// What RtlAddFunctionTable, RtlInstallFunctionTableCallback and RtlAddGrowableFunctionTable register: unwind data for code made at run time
typedef struct PhxDynamicTable
{
	struct PhxDynamicTable* Next;
	DWORD64 Base;
	DWORD64 End;
	RUNTIME_FUNCTION* Functions;
	DWORD Count;
	DWORD64 TableId;
	PhxFunctionCallback Callback;
	PVOID Context;
} PhxDynamicTable;

typedef struct PhxVectoredNode
{
	struct PhxVectoredNode* Next;
	PVECTORED_EXCEPTION_HANDLER Handler;
} PhxVectoredNode;

static PhxLock s_tableLock;
static PhxDynamicTable* s_tables;
static PhxLock s_vectoredLock;
static PhxVectoredNode* s_exceptionHandlers;
static PhxVectoredNode* s_continueHandlers;
static PTOP_LEVEL_EXCEPTION_FILTER s_unhandledFilter;

RUNTIME_FUNCTION* PhxLookupDynamicFunction(DWORD64 pc, DWORD64* imageBase)
{
	RUNTIME_FUNCTION* found = NULL;
	PhxLockAcquire(&s_tableLock);
	for (PhxDynamicTable* table = s_tables; table != NULL && found == NULL; table = table->Next)
	{
		if (pc < table->Base || pc >= table->End)
			continue;
		*imageBase = table->Base;
		if (table->Callback != NULL)
		{
			PhxFunctionCallback callback = table->Callback;
			PVOID context = table->Context;
			PhxLockRelease(&s_tableLock);
			return callback(pc, context);
		}
		DWORD rva = (DWORD)(pc - table->Base);
		for (DWORD i = 0; i < table->Count; i++)
		{
			if (rva >= table->Functions[i].BeginAddress && rva < table->Functions[i].EndAddress)
			{
				found = &table->Functions[i];
				break;
			}
		}
	}
	PhxLockRelease(&s_tableLock);
	return found;
}

static PhxDynamicTable* PhxAddTable(DWORD64 base, DWORD64 end, RUNTIME_FUNCTION* functions, DWORD count)
{
	PhxDynamicTable* table = (PhxDynamicTable*)calloc(1, sizeof(PhxDynamicTable));
	table->Base = base;
	table->End = end;
	table->Functions = functions;
	table->Count = count;
	PhxLockAcquire(&s_tableLock);
	table->Next = s_tables;
	s_tables = table;
	PhxLockRelease(&s_tableLock);
	return table;
}

static BOOL PhxRemoveTable(PhxDynamicTable* target, RUNTIME_FUNCTION* functions)
{
	PhxDynamicTable* removed = NULL;
	PhxLockAcquire(&s_tableLock);
	for (PhxDynamicTable** link = &s_tables; *link != NULL; link = &(*link)->Next)
	{
		if (*link == target || (functions != NULL && ((*link)->Functions == functions || (*link)->TableId == (DWORD64)functions)))
		{
			removed = *link;
			*link = removed->Next;
			break;
		}
	}
	PhxLockRelease(&s_tableLock);
	free(removed);
	return removed != NULL;
}

PHXAPI BOOLEAN RtlAddFunctionTable(RUNTIME_FUNCTION* functions, DWORD count, DWORD64 base)
{
	DWORD64 end = base;
	for (DWORD i = 0; i < count; i++)
	{
		if (base + functions[i].EndAddress > end)
			end = base + functions[i].EndAddress;
	}
	return PhxAddTable(base, end, functions, count) != NULL;
}

PHXAPI BOOLEAN RtlDeleteFunctionTable(RUNTIME_FUNCTION* functions)
{
	return (BOOLEAN)PhxRemoveTable(NULL, functions);
}

PHXAPI BOOLEAN RtlInstallFunctionTableCallback(DWORD64 tableId, DWORD64 base, DWORD length, PhxFunctionCallback callback, PVOID context, const wchar_t* outOfProcessDll)
{
	(void)outOfProcessDll;
	PhxDynamicTable* table = PhxAddTable(base, base + length, NULL, 0);
	table->TableId = tableId;
	table->Callback = callback;
	table->Context = context;
	return TRUE;
}

PHXAPI DWORD RtlAddGrowableFunctionTable(PVOID* handle, RUNTIME_FUNCTION* functions, DWORD count, DWORD maximum, ULONG_PTR rangeBase, ULONG_PTR rangeEnd)
{
	(void)maximum;
	*handle = PhxAddTable(rangeBase, rangeEnd, functions, count);
	return 0;
}

PHXAPI void RtlGrowFunctionTable(PVOID handle, DWORD count)
{
	PhxLockAcquire(&s_tableLock);
	((PhxDynamicTable*)handle)->Count = count;
	PhxLockRelease(&s_tableLock);
}

PHXAPI void RtlDeleteGrowableFunctionTable(PVOID handle)
{
	PhxRemoveTable((PhxDynamicTable*)handle, NULL);
}

static PVOID PhxAddVectored(PhxVectoredNode** list, ULONG first, PVECTORED_EXCEPTION_HANDLER handler)
{
	PhxVectoredNode* node = (PhxVectoredNode*)malloc(sizeof(PhxVectoredNode));
	node->Handler = handler;
	PhxLockAcquire(&s_vectoredLock);
	PhxVectoredNode** link = list;
	while (first == 0 && *link != NULL)
		link = &(*link)->Next;
	node->Next = *link;
	*link = node;
	PhxLockRelease(&s_vectoredLock);
	return node;
}

static ULONG PhxRemoveVectored(PhxVectoredNode** list, PVOID handle)
{
	ULONG removed = 0;
	PhxLockAcquire(&s_vectoredLock);
	for (PhxVectoredNode** link = list; *link != NULL; link = &(*link)->Next)
	{
		if (*link == handle)
		{
			*link = (*link)->Next;
			removed = 1;
			break;
		}
	}
	PhxLockRelease(&s_vectoredLock);
	return removed;
}

PVOID AddVectoredExceptionHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler)
{
	return PhxAddVectored(&s_exceptionHandlers, first, handler);
}

PHXAPI ULONG RemoveVectoredExceptionHandler(PVOID handle)
{
	return PhxRemoveVectored(&s_exceptionHandlers, handle);
}

PHXAPI PVOID AddVectoredContinueHandler(ULONG first, PVECTORED_EXCEPTION_HANDLER handler)
{
	return PhxAddVectored(&s_continueHandlers, first, handler);
}

PHXAPI ULONG RemoveVectoredContinueHandler(PVOID handle)
{
	return PhxRemoveVectored(&s_continueHandlers, handle);
}

PTOP_LEVEL_EXCEPTION_FILTER SetUnhandledExceptionFilter(PTOP_LEVEL_EXCEPTION_FILTER filter)
{
	return (PTOP_LEVEL_EXCEPTION_FILTER)_InterlockedExchangePointer((void* volatile*)&s_unhandledFilter, (void*)filter);
}

// The handlers are called without the lock, since one may add or remove another
static BOOL PhxCallVectored(PhxVectoredNode* volatile* list, EXCEPTION_POINTERS* pointers)
{
	PVECTORED_EXCEPTION_HANDLER handlers[32];
	int count = 0;
	PhxLockAcquire(&s_vectoredLock);
	for (PhxVectoredNode* node = *list; node != NULL && count < 32; node = node->Next)
		handlers[count++] = node->Handler;
	PhxLockRelease(&s_vectoredLock);
	for (int i = 0; i < count; i++)
	{
		if (handlers[i](pointers) == EXCEPTION_CONTINUE_EXECUTION)
			return TRUE;
	}
	return FALSE;
}

static void PhxDescribeAddress(DWORD64 address, char* out, size_t capacity)
{
	PhxModule* module = PhxFindModuleByAddress((const void*)address);
	if (module != NULL)
		PhxFormat(out, capacity, "%ls+0x%llX", module->Name, address - (DWORD64)module->Base);
	else
		PhxFormat(out, capacity, "%p", (PVOID)address);
}

static void PhxReportLine(const char* format, ...)
{
	char line[300];
	va_list arguments;
	va_start(arguments, format);
	int length = PhxFormatV(line, sizeof(line), format, arguments);
	va_end(arguments);
	PhxSyscall2(PhxSysDebugPrint, line, length < (int)sizeof(line) ? (size_t)length : sizeof(line) - 1);
}

// The last words of a program that faulted: where, in terms of its modules, the registers, and the callers the unwinder can find
static void PhxReportUnhandled(EXCEPTION_RECORD* record, CONTEXT* context)
{
	char where[160];
	PhxLogFlush();
	PhxDescribeAddress((DWORD64)record->ExceptionAddress, where, sizeof(where));
	PhxReportLine("winhost: unhandled exception 0x%08X at %s", record->ExceptionCode, where);
	if (record->ExceptionCode == STATUS_ACCESS_VIOLATION && record->NumberParameters >= 2)
		PhxReportLine("  %s address %016llX", record->ExceptionInformation[0] == 8 ? "executing" : record->ExceptionInformation[0] != 0 ? "writing" : "reading", (ULONG64)record->ExceptionInformation[1]);
	PhxReportLine("  rip=%016llX rsp=%016llX rbp=%016llX", context->Rip, context->Rsp, context->Rbp);
	PhxReportLine("  rax=%016llX rbx=%016llX rcx=%016llX rdx=%016llX", context->Rax, context->Rbx, context->Rcx, context->Rdx);
	PhxReportLine("  rsi=%016llX rdi=%016llX r8=%016llX r9=%016llX", context->Rsi, context->Rdi, context->R8, context->R9);
	PhxReportLine("  r10=%016llX r11=%016llX r12=%016llX r13=%016llX r14=%016llX r15=%016llX", context->R10, context->R11, context->R12, context->R13, context->R14, context->R15);
	CONTEXT walk = *context;
	PhxTeb* teb = PhxCurrentTeb();
	for (int frame = 0; frame < 24; frame++)
	{
		DWORD64 imageBase;
		RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(walk.Rip, &imageBase, NULL);
		if (walk.Rsp < (DWORD64)teb->StackLimit || walk.Rsp >= (DWORD64)teb->StackBase)
			break;
		if (function == NULL)
		{
			walk.Rip = *(DWORD64*)walk.Rsp;
			walk.Rsp += 8;
		}
		else
		{
			PVOID handlerData;
			DWORD64 establisher;
			RtlVirtualUnwind(0, imageBase, walk.Rip, function, &walk, &handlerData, &establisher, NULL);
		}
		if (walk.Rip == 0)
			break;
		PhxDescribeAddress(walk.Rip, where, sizeof(where));
		PhxReportLine("  called from %s", where);
	}
}

__declspec(noreturn) static void PhxTerminateUnhandled(EXCEPTION_RECORD* record, CONTEXT* context)
{
	PhxFlushStreams();
	PhxReportUnhandled(record, context);
	PhxSyscall1(PhxSysExitProcess, (ULONG64)record->ExceptionCode);
	for (;;)
	{
	}
}

LONG UnhandledExceptionFilter(EXCEPTION_POINTERS* pointers)
{
	PTOP_LEVEL_EXCEPTION_FILTER filter = s_unhandledFilter;
	if (filter != NULL)
	{
		LONG result = filter(pointers);
		if (result != EXCEPTION_CONTINUE_SEARCH)
			return result;
	}
	PhxReportUnhandled(pointers->ExceptionRecord, pointers->ContextRecord);
	return EXCEPTION_EXECUTE_HANDLER;
}

static BOOL PhxOnStack(DWORD64 address)
{
	PhxTeb* teb = PhxCurrentTeb();
	return address >= (DWORD64)teb->StackLimit && address < (DWORD64)teb->StackBase && (address & 7) == 0;
}

// One step of the walk both phases share: the frame's handler and establisher, and the context moved to its caller
static BOOL PhxUnwindFrame(DWORD handlerType, DISPATCHER_CONTEXT* dispatch, CONTEXT* context)
{
	dispatch->ImageBase = 0;
	dispatch->ScopeIndex = 0;
	dispatch->ControlPc = context->Rip;
	dispatch->FunctionEntry = RtlLookupFunctionEntry(context->Rip, &dispatch->ImageBase, dispatch->HistoryTable);
	if (dispatch->FunctionEntry != NULL)
	{
		dispatch->LanguageHandler = (PVOID)RtlVirtualUnwind(handlerType, dispatch->ImageBase, context->Rip, dispatch->FunctionEntry, context, &dispatch->HandlerData, &dispatch->EstablisherFrame, NULL);
		return TRUE;
	}
	if (!PhxOnStack(context->Rsp))
		return FALSE;
	dispatch->EstablisherFrame = context->Rsp;
	dispatch->LanguageHandler = NULL;
	context->Rip = *(DWORD64*)context->Rsp;
	context->Rsp += 8;
	return TRUE;
}

// The first pass: each frame's language handler, innermost first, until one continues execution or unwinds to itself
static BOOL PhxDispatchFrames(EXCEPTION_RECORD* record, CONTEXT* context)
{
	CONTEXT walk = *context;
	DISPATCHER_CONTEXT dispatch;
	memset(&dispatch, 0, sizeof(dispatch));
	dispatch.ContextRecord = &walk;
	for (int depth = 0; depth < 4096; depth++)
	{
		if (!PhxUnwindFrame(UNW_FLAG_EHANDLER, &dispatch, &walk) || !PhxOnStack(dispatch.EstablisherFrame))
			break;
		if (dispatch.LanguageHandler != NULL)
		{
			int disposition = ((PhxLanguageHandler)dispatch.LanguageHandler)(record, (PVOID)dispatch.EstablisherFrame, context, &dispatch);
			if (disposition == ExceptionContinueExecution)
				return TRUE;
			if (disposition == ExceptionNestedException)
				record->ExceptionFlags |= EXCEPTION_NESTED_CALL;
		}
		if (walk.Rip == 0 || !PhxOnStack(walk.Rsp))
			break;
	}
	return FALSE;
}

// Windows' order: vectored handlers, the frames, the unhandled filter; TRUE when a handler wants the context resumed
static BOOL PhxDispatchException(EXCEPTION_RECORD* record, CONTEXT* context)
{
	EXCEPTION_POINTERS pointers = { record, context };
	if (PhxCallVectored(&s_exceptionHandlers, &pointers) || PhxDispatchFrames(record, context))
	{
		PhxCallVectored(&s_continueHandlers, &pointers);
		return TRUE;
	}
	PTOP_LEVEL_EXCEPTION_FILTER filter = s_unhandledFilter;
	if (filter != NULL && filter(&pointers) == EXCEPTION_CONTINUE_EXECUTION)
		return TRUE;
	return FALSE;
}

static PVOID PhxDispatchFault(EXCEPTION_RECORD* record, CONTEXT* context)
{
	if (!PhxDispatchException(record, context))
		PhxTerminateUnhandled(record, context);
	PhxBaseRtlRestoreContext(context, record);
	return NULL;
}

// The kernel enters here on a fault in ring 3 with the record and context on this thread's stack; nothing called this frame, so the dispatch runs on one an unwind to an __except block can cross
static void PhxHostExceptionDispatcher(EXCEPTION_RECORD* record, CONTEXT* context)
{
	PhxCallOnContext(PhxDispatchFault, record, context);
}

void PhxInitializeHostExceptions(void)
{
	PhxSyscall1(PhxSysSetExceptionDispatcher, (ULONG64)&PhxHostExceptionDispatcher);
}

// The context handlers see is the caller's at the return from RaiseException, as if the call itself had faulted
void RaiseException(DWORD code, DWORD flags, DWORD count, const ULONG_PTR* arguments)
{
	CONTEXT context;
	EXCEPTION_RECORD record;
	RtlCaptureContext(&context);
	DWORD64 imageBase;
	RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(context.Rip, &imageBase, NULL);
	if (function != NULL)
	{
		PVOID handlerData;
		DWORD64 establisher;
		RtlVirtualUnwind(0, imageBase, context.Rip, function, &context, &handlerData, &establisher, NULL);
	}
	memset(&record, 0, sizeof(record));
	record.ExceptionCode = code;
	record.ExceptionFlags = flags & EXCEPTION_NONCONTINUABLE;
	record.ExceptionAddress = (PVOID)context.Rip;
	record.NumberParameters = arguments == NULL ? 0 : count > 15 ? 15 : count;
	for (DWORD i = 0; i < record.NumberParameters; i++)
		record.ExceptionInformation[i] = arguments[i];
	if (!PhxDispatchException(&record, &context))
		PhxTerminateUnhandled(&record, &context);
	PhxBaseRtlRestoreContext(&context, &record);
}

PHXAPI void RtlRaiseException(EXCEPTION_RECORD* record)
{
	CONTEXT context;
	RtlCaptureContext(&context);
	DWORD64 imageBase;
	RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(context.Rip, &imageBase, NULL);
	if (function != NULL)
	{
		PVOID handlerData;
		DWORD64 establisher;
		RtlVirtualUnwind(0, imageBase, context.Rip, function, &context, &handlerData, &establisher, NULL);
	}
	record->ExceptionAddress = (PVOID)context.Rip;
	if (!PhxDispatchException(record, &context))
		PhxTerminateUnhandled(record, &context);
	PhxBaseRtlRestoreContext(&context, record);
}

// A longjmp's record carries the jmp_buf whose registers the target resumes with; a consolidation's carries the function that picks where
void RtlRestoreContext(CONTEXT* context, EXCEPTION_RECORD* record)
{
	if (record != NULL && record->ExceptionCode == STATUS_LONGJUMP && record->NumberParameters >= 1)
	{
		const DWORD64* jump = (const DWORD64*)record->ExceptionInformation[0];
		context->Rbx = jump[1];
		context->Rsp = jump[2];
		context->Rbp = jump[3];
		context->Rsi = jump[4];
		context->Rdi = jump[5];
		context->R12 = jump[6];
		context->R13 = jump[7];
		context->R14 = jump[8];
		context->R15 = jump[9];
		context->Rip = jump[10];
		context->MxCsr = (DWORD)jump[11];
		*(WORD*)context->FltSave = (WORD)(jump[11] >> 32);
		memcpy(&context->Fx.Xmm[6], &jump[12], 10 * sizeof(M128A));
	}
	else if (record != NULL && record->ExceptionCode == STATUS_UNWIND_CONSOLIDATE && record->NumberParameters >= 1)
	{
		PVOID (*consolidate)(EXCEPTION_RECORD*, CONTEXT*) = (PVOID (*)(EXCEPTION_RECORD*, CONTEXT*))record->ExceptionInformation[0];
		context->Rip = (DWORD64)PhxCallOnContext(consolidate, record, context);
	}
	PhxBaseRtlRestoreContext(context, record);
}

// The second pass: every frame between here and the target runs its handler for unwinding, then the target resumes at targetIp with the return value in rax
void RtlUnwindEx(PVOID targetFrame, PVOID targetIp, EXCEPTION_RECORD* record, PVOID returnValue, CONTEXT* context, PVOID historyTable)
{
	CONTEXT local;
	CONTEXT next;
	EXCEPTION_RECORD ownRecord;
	DISPATCHER_CONTEXT dispatch;
	if (context == NULL)
		context = &local;
	RtlCaptureContext(context);
	next = *context;
	if (record == NULL)
	{
		memset(&ownRecord, 0, sizeof(ownRecord));
		ownRecord.ExceptionCode = STATUS_UNWIND;
		ownRecord.ExceptionAddress = (PVOID)context->Rip;
		record = &ownRecord;
	}
	record->ExceptionFlags |= EXCEPTION_UNWINDING | (targetFrame == NULL ? EXCEPTION_EXIT_UNWIND : 0);
	memset(&dispatch, 0, sizeof(dispatch));
	dispatch.EstablisherFrame = context->Rsp;
	dispatch.TargetIp = (DWORD64)targetIp;
	dispatch.ContextRecord = context;
	dispatch.HistoryTable = historyTable;
	for (;;)
	{
		if (!PhxUnwindFrame(UNW_FLAG_UHANDLER, &dispatch, &next) || !PhxOnStack(dispatch.EstablisherFrame))
		{
			record->ExceptionFlags |= EXCEPTION_STACK_INVALID;
			break;
		}
		if (dispatch.LanguageHandler != NULL)
		{
			if (targetFrame != NULL && dispatch.EstablisherFrame > (DWORD64)targetFrame)
				PhxFatal(STATUS_BAD_FUNCTION_TABLE, "winhost: an unwind went past its target frame %p", targetFrame);
			if (dispatch.EstablisherFrame == (DWORD64)targetFrame)
				record->ExceptionFlags |= EXCEPTION_TARGET_UNWIND;
			int disposition = ((PhxLanguageHandler)dispatch.LanguageHandler)(record, (PVOID)dispatch.EstablisherFrame, dispatch.ContextRecord, &dispatch);
			if (disposition != ExceptionContinueSearch && disposition != ExceptionCollidedUnwind)
				PhxFatal(STATUS_INVALID_DISPOSITION, "winhost: an unwind handler returned disposition %d", disposition);
			record->ExceptionFlags &= ~EXCEPTION_COLLIDED_UNWIND;
		}
		if (dispatch.EstablisherFrame == (DWORD64)targetFrame)
			break;
		if (next.Rip == 0)
		{
			if (targetFrame == NULL)
				PhxSyscall1(PhxSysExitThread, (ULONG64)returnValue);
			PhxFatal(STATUS_BAD_FUNCTION_TABLE, "winhost: an unwind never reached its target frame %p", targetFrame);
		}
		*context = next;
	}
	context->Rax = (DWORD64)returnValue;
	if (record->ExceptionCode != STATUS_UNWIND_CONSOLIDATE)
		context->Rip = (DWORD64)targetIp;
	RtlRestoreContext(context, record);
}

PHXAPI void RtlUnwind(PVOID targetFrame, PVOID targetIp, EXCEPTION_RECORD* record, PVOID returnValue)
{
	CONTEXT context;
	RtlUnwindEx(targetFrame, targetIp, record, returnValue, &context, NULL);
}

typedef struct { DWORD BeginAddress; DWORD EndAddress; DWORD HandlerAddress; DWORD JumpTarget; } PhxScopeRecord;
typedef struct { DWORD Count; PhxScopeRecord Records[1]; } PhxScopeTable;

// The language handler behind __try: filters run in the first pass, __finally blocks in the second, and a filter that accepts unwinds to its __except block
PHXAPI int __C_specific_handler(EXCEPTION_RECORD* record, PVOID frame, CONTEXT* context, DISPATCHER_CONTEXT* dispatch)
{
	const PhxScopeTable* table = (const PhxScopeTable*)dispatch->HandlerData;
	DWORD64 imageBase = dispatch->ImageBase;
	DWORD64 controlPc = dispatch->ControlPc;
	if ((record->ExceptionFlags & (EXCEPTION_UNWINDING | EXCEPTION_EXIT_UNWIND)) != 0)
	{
		for (DWORD i = dispatch->ScopeIndex; i < table->Count; i++)
		{
			const PhxScopeRecord* scope = &table->Records[i];
			if (controlPc < imageBase + scope->BeginAddress || controlPc >= imageBase + scope->EndAddress)
				continue;
			if (scope->JumpTarget != 0)
			{
				if ((record->ExceptionFlags & EXCEPTION_TARGET_UNWIND) != 0 && dispatch->TargetIp == imageBase + scope->JumpTarget)
					break;
				continue;
			}
			if ((record->ExceptionFlags & EXCEPTION_TARGET_UNWIND) != 0 && dispatch->TargetIp >= imageBase + scope->BeginAddress && dispatch->TargetIp < imageBase + scope->EndAddress)
				break;
			dispatch->ScopeIndex = i + 1;
			((void (*)(BOOLEAN, PVOID))(imageBase + scope->HandlerAddress))(TRUE, frame);
		}
		return ExceptionContinueSearch;
	}
	for (DWORD i = dispatch->ScopeIndex; i < table->Count; i++)
	{
		const PhxScopeRecord* scope = &table->Records[i];
		if (controlPc < imageBase + scope->BeginAddress || controlPc >= imageBase + scope->EndAddress || scope->JumpTarget == 0)
			continue;
		if (scope->HandlerAddress != EXCEPTION_EXECUTE_HANDLER)
		{
			EXCEPTION_POINTERS pointers = { record, context };
			LONG result = ((LONG (*)(EXCEPTION_POINTERS*, PVOID))(imageBase + scope->HandlerAddress))(&pointers, frame);
			if (result == EXCEPTION_CONTINUE_EXECUTION)
				return ExceptionContinueExecution;
			if (result == EXCEPTION_CONTINUE_SEARCH)
				continue;
		}
		RtlUnwindEx(frame, (PVOID)(imageBase + scope->JumpTarget), record, (PVOID)(ULONG_PTR)record->ExceptionCode, dispatch->ContextRecord, dispatch->HistoryTable);
	}
	return ExceptionContinueSearch;
}

PHXAPI int __C_specific_handler_noexcept(EXCEPTION_RECORD* record, PVOID frame, CONTEXT* context, DISPATCHER_CONTEXT* dispatch)
{
	return __C_specific_handler(record, frame, context, dispatch);
}

// Walks the caller's frames with the unwinder, across every module
WORD RtlCaptureStackBackTrace(DWORD skip, DWORD count, PVOID* frames, DWORD* hash)
{
	CONTEXT context;
	RtlCaptureContext(&context);
	WORD captured = 0;
	DWORD total = 0;
	while (captured < count)
	{
		DWORD64 imageBase;
		RUNTIME_FUNCTION* function = RtlLookupFunctionEntry(context.Rip, &imageBase, NULL);
		if (function == NULL)
		{
			if (context.Rip == 0 || !PhxOnStack(context.Rsp))
				break;
			context.Rip = *(DWORD64*)context.Rsp;
			context.Rsp += 8;
		}
		else
		{
			PVOID handlerData;
			DWORD64 establisher;
			RtlVirtualUnwind(0, imageBase, context.Rip, function, &context, &handlerData, &establisher, NULL);
		}
		if (context.Rip == 0)
			break;
		if (skip > 0)
		{
			skip--;
			continue;
		}
		frames[captured++] = (PVOID)context.Rip;
		total += (DWORD)context.Rip;
	}
	if (hash != NULL)
		*hash = total;
	return captured;
}
