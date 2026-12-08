// Reading and writing as Windows programs ask for them: at an offset, without waiting for a pipe, with a routine to call at the end; the calls queued to a thread, which it runs when it waits alertably; and pipes
#include "host.h"
#include "crt.h"

#define ERROR_HANDLE_EOF 38
#define ERROR_BROKEN_PIPE 109
#define ERROR_NO_DATA 232
#define ERROR_OPERATION_ABORTED 995
#define ERROR_IO_INCOMPLETE 996
#define ERROR_IO_PENDING 997
#define ERROR_NOACCESS 998
#define ERROR_NOT_FOUND 1168
#define WAIT_IO_COMPLETION 0xC0
#define PhxMaxAsync 256
#define PhxWriteAtEnd (~0ULL)

typedef void (*PhxCompletionRoutine)(DWORD error, DWORD bytes, OVERLAPPED* overlapped);
typedef void (*PhxApcRoutine)(ULONG_PTR parameter);

// One call queued to a thread: a routine of the program's own, or the end of a read or write it started with ReadFileEx or WriteFileEx
typedef struct PhxApc
{
	struct PhxApc* Next;
	PhxApcRoutine Routine;
	ULONG_PTR Parameter;
	PhxCompletionRoutine Completion;
	DWORD Error;
	DWORD Bytes;
	OVERLAPPED* Overlapped;
} PhxApc;

// What a thread has queued to it, and the event that ends its alertable waits
typedef struct PhxThreadRecord
{
	struct PhxThreadRecord* Next;
	DWORD ThreadId;
	HANDLE Alert;
	PhxApc* First;
	PhxApc* Last;
} PhxThreadRecord;

// A read that found its pipe empty: a pool thread waits for the pipe or for the cancellation, then finishes it
typedef struct PhxPending
{
	struct PhxPending* Next;
	HANDLE File;
	OVERLAPPED* Overlapped;
	void* Buffer;
	DWORD Count;
	HANDLE Cancel;
	DWORD ThreadId;
	PhxCompletionRoutine Routine;
} PhxPending;

DWORD GetThreadId(HANDLE thread);
BOOL QueueUserWorkItem(LPTHREAD_START_ROUTINE function, PVOID context, ULONG flags);

static CRITICAL_SECTION s_ioLock;
static CRITICAL_SECTION s_positionLock;
static PhxThreadRecord* s_records;
static PhxPending* s_pending;
static HANDLE s_async[PhxMaxAsync];
static __declspec(thread) PhxThreadRecord* t_record;

void PhxInitializeIo(void)
{
	InitializeCriticalSection(&s_ioLock);
	InitializeCriticalSection(&s_positionLock);
}

// A handle opened for overlapped use: only on these does a read that would wait come back pending, as on Windows
void PhxMarkAsync(HANDLE handle)
{
	EnterCriticalSection(&s_ioLock);
	for (int i = 0; i < PhxMaxAsync; i++)
	{
		if (s_async[i] == NULL)
		{
			s_async[i] = handle;
			break;
		}
	}
	LeaveCriticalSection(&s_ioLock);
}

BOOL PhxIsAsync(HANDLE handle)
{
	BOOL found = FALSE;
	EnterCriticalSection(&s_ioLock);
	for (int i = 0; i < PhxMaxAsync && !found; i++)
		found = s_async[i] == handle;
	LeaveCriticalSection(&s_ioLock);
	return found;
}

// The record of a thread by its id, made on first need since another thread may queue to one that has not waited yet; called with the lock held
static PhxThreadRecord* PhxRecordFor(DWORD threadId)
{
	for (PhxThreadRecord* record = s_records; record != NULL; record = record->Next)
	{
		if (record->ThreadId == threadId)
			return record;
	}
	PhxThreadRecord* record = (PhxThreadRecord*)calloc(1, sizeof(PhxThreadRecord));
	record->ThreadId = threadId;
	record->Alert = PhxBaseCreateEventW(NULL, FALSE, FALSE, NULL);
	record->Next = s_records;
	s_records = record;
	return record;
}

static void PhxQueueApc(DWORD threadId, PhxApc* apc)
{
	EnterCriticalSection(&s_ioLock);
	PhxThreadRecord* record = PhxRecordFor(threadId);
	apc->Next = NULL;
	if (record->Last != NULL)
		record->Last->Next = apc;
	else
		record->First = apc;
	record->Last = apc;
	SetEvent(record->Alert);
	LeaveCriticalSection(&s_ioLock);
}

// Runs what is queued to the calling thread, oldest first; a routine may queue more, which runs too
static BOOL PhxRunApcs(void)
{
	BOOL ran = FALSE;
	for (;;)
	{
		EnterCriticalSection(&s_ioLock);
		if (t_record == NULL)
			t_record = PhxRecordFor(GetCurrentThreadId());
		PhxApc* apc = t_record->First;
		if (apc != NULL)
		{
			t_record->First = apc->Next;
			if (apc->Next == NULL)
				t_record->Last = NULL;
		}
		LeaveCriticalSection(&s_ioLock);
		if (apc == NULL)
			return ran;
		ran = TRUE;
		if (apc->Completion != NULL)
			apc->Completion(apc->Error, apc->Bytes, apc->Overlapped);
		else
			apc->Routine(apc->Parameter);
		free(apc);
	}
}

// A thread's record goes with the thread, and what was still queued to it is dropped as Windows drops it
void PhxIoThreadExit(void)
{
	DWORD threadId = GetCurrentThreadId();
	PhxThreadRecord* found = NULL;
	EnterCriticalSection(&s_ioLock);
	for (PhxThreadRecord** link = &s_records; *link != NULL; link = &(*link)->Next)
	{
		if ((*link)->ThreadId == threadId)
		{
			found = *link;
			*link = found->Next;
			break;
		}
	}
	LeaveCriticalSection(&s_ioLock);
	t_record = NULL;
	if (found == NULL)
		return;
	for (PhxApc* apc = found->First; apc != NULL;)
	{
		PhxApc* next = apc->Next;
		free(apc);
		apc = next;
	}
	PhxBaseCloseHandle(found->Alert);
	free(found);
}

// A wait that also ends when something is queued to the thread, which it then runs; the alert event may outlive what set it, so a wake with nothing to run waits again
static DWORD PhxAlertableWait(DWORD count, const HANDLE* handles, DWORD milliseconds)
{
	HANDLE all[16];
	ULONG64 start = GetTickCount64();
	for (;;)
	{
		if (PhxRunApcs())
			return WAIT_IO_COMPLETION;
		for (DWORD i = 0; i < count; i++)
			all[i] = handles[i];
		all[count] = t_record->Alert;
		ULONG64 elapsed = GetTickCount64() - start;
		DWORD left = milliseconds == INFINITE ? INFINITE : elapsed >= milliseconds ? 0 : milliseconds - (DWORD)elapsed;
		DWORD result = PhxBaseWaitForMultipleObjectsEx(count + 1, all, FALSE, left, FALSE);
		if (result != WAIT_OBJECT_0 + count)
			return result;
	}
}

DWORD SleepEx(DWORD milliseconds, BOOL alertable)
{
	if (!alertable)
	{
		Sleep(milliseconds);
		return 0;
	}
	return PhxAlertableWait(0, NULL, milliseconds) == WAIT_IO_COMPLETION ? WAIT_IO_COMPLETION : 0;
}

// A wait on the console for something typed is a wait on the pipe from the terminal, unless a line already read from it is still held here
DWORD WaitForSingleObject(HANDLE handle, DWORD milliseconds)
{
	if (PhxConsoleKind(handle) == PhxConsoleInput && PhxConsoleInputHeld())
		return WAIT_OBJECT_0;
	return PhxBaseWaitForSingleObject(handle, milliseconds);
}

DWORD WaitForSingleObjectEx(HANDLE handle, DWORD milliseconds, BOOL alertable)
{
	return alertable ? PhxAlertableWait(1, &handle, milliseconds) : WaitForSingleObject(handle, milliseconds);
}

DWORD WaitForMultipleObjectsEx(DWORD count, const HANDLE* handles, BOOL waitAll, DWORD milliseconds, BOOL alertable)
{
	for (DWORD i = 0; i < count && !waitAll; i++)
	{
		if (PhxConsoleKind(handles[i]) == PhxConsoleInput && PhxConsoleInputHeld())
			return WAIT_OBJECT_0 + i;
	}
	if (!alertable || waitAll || count == 0 || count >= 16)
		return PhxBaseWaitForMultipleObjectsEx(count, handles, waitAll, milliseconds, FALSE);
	return PhxAlertableWait(count, handles, milliseconds);
}

PHXAPI DWORD QueueUserAPC(PhxApcRoutine routine, HANDLE thread, ULONG_PTR parameter)
{
	DWORD threadId = GetThreadId(thread);
	PhxApc* apc = threadId != 0 ? (PhxApc*)calloc(1, sizeof(PhxApc)) : NULL;
	if (apc == NULL)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return 0;
	}
	apc->Routine = routine;
	apc->Parameter = parameter;
	PhxQueueApc(threadId, apc);
	return 1;
}

PHXAPI BOOL QueueUserAPC2(PhxApcRoutine routine, HANDLE thread, ULONG_PTR parameter, DWORD flags)
{
	(void)flags;
	return QueueUserAPC(routine, thread, parameter) != 0;
}

// One read as the kernel does it, and Windows' error for how it ended: a pipe whose writer has gone is broken, a file at its end reads nothing, and with no input at all there is nothing to read
static DWORD PhxReadNow(HANDLE file, void* buffer, DWORD count, DWORD* moved)
{
	*moved = 0;
	if (file == PhxLogHandle)
		return ERROR_SUCCESS;
	if (PhxConsoleKind(file) == PhxConsoleInput)
		return PhxConsoleRead(buffer, count, moved, TRUE);
	if (file == NULL || file == INVALID_HANDLE_VALUE || file == PhxCurrentThreadHandle || file == PhxCurrentProcessHandle)
		return ERROR_INVALID_HANDLE;
	LONG64 result = PhxSyscall3(PhxSysReadFile, file, buffer, count);
	if (result == PhxErrorClosed || (result == 0 && count != 0 && PhxSyscall1(PhxSysPeekPipe, file) == PhxErrorClosed))
		return ERROR_BROKEN_PIPE;
	if (result < 0)
		return result == -1 ? ERROR_NOACCESS : result == -10 ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE;
	*moved = (DWORD)result;
	return ERROR_SUCCESS;
}

static DWORD PhxWriteNow(HANDLE file, const void* buffer, DWORD count, DWORD* moved)
{
	*moved = 0;
	if (file == PhxLogHandle)
	{
		PhxLogWrite((const char*)buffer, count);
		*moved = count;
		return ERROR_SUCCESS;
	}
	if (PhxConsoleKind(file) == PhxConsoleOutput)
		return PhxConsoleWrite(buffer, count, moved);
	if (file == NULL || file == INVALID_HANDLE_VALUE || file == PhxCurrentThreadHandle || file == PhxCurrentProcessHandle)
		return ERROR_INVALID_HANDLE;
	LONG64 result = PhxSyscall3(PhxSysWriteFile, PhxPipeWriteSide(file), buffer, count);
	if (result == PhxErrorClosed)
		return ERROR_NO_DATA;
	if (result < 0)
		return result == -1 ? ERROR_NOACCESS : result == -10 ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE;
	*moved = (DWORD)result;
	return ERROR_SUCCESS;
}

// A read or write at a place in a file (or at its end), which moves the file's position there first as Windows does for a handle that is not overlapped; anything but a file has no places
static DWORD PhxTransferAt(HANDLE file, BOOL write, void* buffer, DWORD count, const ULONGLONG* offset, DWORD* moved)
{
	if (offset == NULL || !PhxIsDiskFile(file))
		return write ? PhxWriteNow(file, buffer, count, moved) : PhxReadNow(file, buffer, count, moved);
	EnterCriticalSection(&s_positionLock);
	LONG64 sought = *offset == PhxWriteAtEnd ? PhxSyscall3(PhxSysSeekFile, file, 0, PhxSeekEnd) : PhxSyscall3(PhxSysSeekFile, file, *offset, PhxSeekBegin);
	DWORD error = sought < 0 ? ERROR_INVALID_PARAMETER : write ? PhxWriteNow(file, buffer, count, moved) : PhxReadNow(file, buffer, count, moved);
	LeaveCriticalSection(&s_positionLock);
	if (error == ERROR_SUCCESS && !write && *moved == 0 && count != 0)
		error = ERROR_HANDLE_EOF;
	return error;
}

// The end of a read or write that was given an OVERLAPPED: its status and count go where GetOverlappedResult reads them, then its routine is queued to the thread that asked, or its event is set and the port its file joined is told. The event is read first because the program may free the structure as soon as the status is there; one that failed at once is told to nobody but its caller
static void PhxCompleteIo(HANDLE file, OVERLAPPED* overlapped, DWORD error, DWORD bytes, DWORD threadId, PhxCompletionRoutine routine, BOOL atOnce)
{
	HANDLE event = overlapped->hEvent;
	overlapped->InternalHigh = bytes;
	overlapped->Internal = (ULONG_PTR)(DWORD)PhxStatusFromError(error);
	WakeByAddressAll(&overlapped->Internal);
	if (routine != NULL)
	{
		PhxApc* apc = (PhxApc*)calloc(1, sizeof(PhxApc));
		apc->Completion = routine;
		apc->Error = error;
		apc->Bytes = bytes;
		apc->Overlapped = overlapped;
		PhxQueueApc(threadId, apc);
		return;
	}
	if (event != NULL)
		SetEvent(event);
	if (!atOnce || error == ERROR_SUCCESS)
		PhxPostCompletion(file, overlapped, bytes, atOnce);
}

// The start of one: pending until it ends, and its event (which a routine's caller may use for anything) not yet set
static void PhxBeginIo(OVERLAPPED* overlapped, PhxCompletionRoutine routine)
{
	HANDLE event = overlapped->hEvent;
	overlapped->Internal = STATUS_PENDING;
	overlapped->InternalHigh = 0;
	if (routine == NULL && event != NULL)
		ResetEvent(event);
}

static DWORD PhxPendingRead(PVOID parameter)
{
	PhxPending* pending = (PhxPending*)parameter;
	HANDLE handles[2] = { pending->File, pending->Cancel };
	DWORD moved = 0;
	DWORD which = PhxBaseWaitForMultipleObjectsEx(2, handles, FALSE, INFINITE, FALSE);
	DWORD error = which == WAIT_OBJECT_0 ? PhxReadNow(pending->File, pending->Buffer, pending->Count, &moved) : ERROR_OPERATION_ABORTED;
	EnterCriticalSection(&s_ioLock);
	for (PhxPending** link = &s_pending; *link != NULL; link = &(*link)->Next)
	{
		if (*link == pending)
		{
			*link = pending->Next;
			break;
		}
	}
	LeaveCriticalSection(&s_ioLock);
	PhxCompleteIo(pending->File, pending->Overlapped, error, moved, pending->ThreadId, pending->Routine, FALSE);
	PhxBaseCloseHandle(pending->Cancel);
	free(pending);
	return 0;
}

// A read with an OVERLAPPED: done at once when it can be (a file always can), left pending on an overlapped pipe that is empty
static BOOL PhxStartRead(HANDLE file, void* buffer, DWORD count, DWORD* read, OVERLAPPED* overlapped, PhxCompletionRoutine routine)
{
	DWORD moved = 0;
	PhxBeginIo(overlapped, routine);
	if (PhxIsAsync(file) && PhxSyscall1(PhxSysPeekPipe, file) == 0)
	{
		PhxPending* pending = (PhxPending*)calloc(1, sizeof(PhxPending));
		pending->File = file;
		pending->Overlapped = overlapped;
		pending->Buffer = buffer;
		pending->Count = count;
		pending->Cancel = PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL);
		pending->ThreadId = GetCurrentThreadId();
		pending->Routine = routine;
		EnterCriticalSection(&s_ioLock);
		pending->Next = s_pending;
		s_pending = pending;
		LeaveCriticalSection(&s_ioLock);
		QueueUserWorkItem(PhxPendingRead, pending, 0);
		if (routine != NULL)
			return TRUE;
		SetLastError(ERROR_IO_PENDING);
		return FALSE;
	}
	ULONGLONG offset = ((ULONGLONG)overlapped->OffsetHigh << 32) | overlapped->Offset;
	DWORD error = PhxTransferAt(file, FALSE, buffer, count, &offset, &moved);
	if (read != NULL)
		*read = moved;
	if (error != ERROR_SUCCESS && routine != NULL)
	{
		SetLastError(error);
		return FALSE;
	}
	PhxCompleteIo(file, overlapped, error, moved, GetCurrentThreadId(), routine, TRUE);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

static BOOL PhxStartWrite(HANDLE file, const void* buffer, DWORD count, DWORD* written, OVERLAPPED* overlapped, PhxCompletionRoutine routine)
{
	DWORD moved = 0;
	PhxBeginIo(overlapped, routine);
	ULONGLONG offset = ((ULONGLONG)overlapped->OffsetHigh << 32) | overlapped->Offset;
	if (overlapped->Offset == 0xFFFFFFFF && overlapped->OffsetHigh == 0xFFFFFFFF)
		offset = PhxWriteAtEnd;
	DWORD error = PhxTransferAt(file, TRUE, (void*)buffer, count, &offset, &moved);
	if (written != NULL)
		*written = moved;
	if (error != ERROR_SUCCESS && routine != NULL)
	{
		SetLastError(error);
		return FALSE;
	}
	PhxCompleteIo(file, overlapped, error, moved, GetCurrentThreadId(), routine, TRUE);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

BOOL ReadFile(HANDLE file, void* buffer, DWORD count, DWORD* read, PVOID overlapped)
{
	if (overlapped != NULL)
		return PhxStartRead(file, buffer, count, read, (OVERLAPPED*)overlapped, NULL);
	DWORD moved = 0;
	DWORD error = PhxReadNow(file, buffer, count, &moved);
	if (read != NULL)
		*read = moved;
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

BOOL WriteFile(HANDLE file, const void* buffer, DWORD count, DWORD* written, PVOID overlapped)
{
	if (overlapped != NULL)
		return PhxStartWrite(file, buffer, count, written, (OVERLAPPED*)overlapped, NULL);
	DWORD moved = 0;
	DWORD error = PhxWriteNow(file, buffer, count, &moved);
	if (written != NULL)
		*written = moved;
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

PHXAPI BOOL ReadFileEx(HANDLE file, void* buffer, DWORD count, OVERLAPPED* overlapped, PhxCompletionRoutine routine)
{
	return PhxStartRead(file, buffer, count, NULL, overlapped, routine);
}

PHXAPI BOOL WriteFileEx(HANDLE file, const void* buffer, DWORD count, OVERLAPPED* overlapped, PhxCompletionRoutine routine)
{
	return PhxStartWrite(file, buffer, count, NULL, overlapped, routine);
}

PHXAPI BOOL GetOverlappedResultEx(HANDLE file, OVERLAPPED* overlapped, DWORD* bytes, DWORD milliseconds, BOOL alertable)
{
	(void)file;
	(void)alertable;
	ULONG_PTR pending = STATUS_PENDING;
	while (overlapped->Internal == STATUS_PENDING)
	{
		if (milliseconds == 0)
		{
			SetLastError(ERROR_IO_INCOMPLETE);
			return FALSE;
		}
		if (!WaitOnAddress(&overlapped->Internal, &pending, sizeof(ULONG_PTR), milliseconds))
		{
			SetLastError(WAIT_TIMEOUT);
			return FALSE;
		}
	}
	if (bytes != NULL)
		*bytes = (DWORD)overlapped->InternalHigh;
	DWORD error = RtlNtStatusToDosError((NTSTATUS)overlapped->Internal);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

PHXAPI BOOL GetOverlappedResult(HANDLE file, OVERLAPPED* overlapped, DWORD* bytes, BOOL wait)
{
	return GetOverlappedResultEx(file, overlapped, bytes, wait ? INFINITE : 0, FALSE);
}

// Cancels what is pending on a handle (one operation, or all with no OVERLAPPED given); each then ends with ERROR_OPERATION_ABORTED
PHXAPI BOOL CancelIoEx(HANDLE file, OVERLAPPED* overlapped)
{
	BOOL any = FALSE;
	EnterCriticalSection(&s_ioLock);
	for (PhxPending* pending = s_pending; pending != NULL; pending = pending->Next)
	{
		if (pending->File == file && (overlapped == NULL || pending->Overlapped == overlapped))
		{
			SetEvent(pending->Cancel);
			any = TRUE;
		}
	}
	LeaveCriticalSection(&s_ioLock);
	if (!any)
		SetLastError(ERROR_NOT_FOUND);
	return any;
}

PHXAPI BOOL CancelIo(HANDLE file)
{
	CancelIoEx(file, NULL);
	return TRUE;
}

PHXAPI BOOL CancelSynchronousIo(HANDLE thread)
{
	(void)thread;
	SetLastError(ERROR_NOT_FOUND);
	return FALSE;
}

// Before a handle closes, what is pending on it is cancelled and has finished, so no pool thread is left waiting on a number that may be given out again
void PhxIoHandleClosing(HANDLE handle)
{
	for (;;)
	{
		BOOL any = FALSE;
		EnterCriticalSection(&s_ioLock);
		for (PhxPending* pending = s_pending; pending != NULL; pending = pending->Next)
		{
			if (pending->File == handle)
			{
				SetEvent(pending->Cancel);
				any = TRUE;
			}
		}
		for (int i = 0; i < PhxMaxAsync && !any; i++)
		{
			if (s_async[i] == handle)
				s_async[i] = NULL;
		}
		LeaveCriticalSection(&s_ioLock);
		if (!any)
			return;
		Sleep(1);
	}
}

// The native calls beneath ReadFile and WriteFile, which finish before they return here: an offset of -2 (or none) means the file's own position, and for a write -1 means its end
PHXAPI NTSTATUS NtReadFile(HANDLE file, HANDLE event, PVOID apcRoutine, PVOID apcContext, IO_STATUS_BLOCK* status, PVOID buffer, ULONG length, LONGLONG* byteOffset, ULONG* key)
{
	(void)apcRoutine;
	(void)apcContext;
	(void)key;
	DWORD moved = 0;
	ULONGLONG offset = byteOffset != NULL ? (ULONGLONG)*byteOffset : 0;
	DWORD error = PhxTransferAt(file, FALSE, buffer, length, byteOffset != NULL && *byteOffset >= 0 ? &offset : NULL, &moved);
	if (error == ERROR_SUCCESS && moved == 0 && length != 0 && PhxIsDiskFile(file))
		error = ERROR_HANDLE_EOF;
	NTSTATUS result = PhxStatusFromError(error);
	status->Status = result;
	status->Information = moved;
	if (event != NULL)
		SetEvent(event);
	return result;
}

PHXAPI NTSTATUS NtWriteFile(HANDLE file, HANDLE event, PVOID apcRoutine, PVOID apcContext, IO_STATUS_BLOCK* status, const void* buffer, ULONG length, LONGLONG* byteOffset, ULONG* key)
{
	(void)apcRoutine;
	(void)apcContext;
	(void)key;
	DWORD moved = 0;
	ULONGLONG offset = byteOffset == NULL ? 0 : *byteOffset == -1 ? PhxWriteAtEnd : (ULONGLONG)*byteOffset;
	DWORD error = PhxTransferAt(file, TRUE, (void*)buffer, length, byteOffset != NULL && *byteOffset >= -1 ? &offset : NULL, &moved);
	NTSTATUS result = PhxStatusFromError(error);
	status->Status = result;
	status->Information = moved;
	if (event != NULL)
		SetEvent(event);
	return result;
}

// A pipe is the kernel's: two handles, bytes written to one read from the other, and the reader sees the end when the last writer closes
PHXAPI BOOL CreatePipe(HANDLE* read, HANDLE* write, PVOID attributes, DWORD size)
{
	(void)attributes;
	(void)size;
	ULONG64 ends[2];
	if (PhxSyscall1(PhxSysCreatePipe, ends) < 0)
	{
		SetLastError(ERROR_NOT_ENOUGH_MEMORY);
		return FALSE;
	}
	*read = (HANDLE)ends[0];
	*write = (HANDLE)ends[1];
	return TRUE;
}

// How much a pipe holds; the kernel does not show the bytes without taking them, so none are copied out
PHXAPI BOOL PeekNamedPipe(HANDLE pipe, void* buffer, DWORD size, DWORD* read, DWORD* available, DWORD* leftInMessage)
{
	(void)buffer;
	(void)size;
	LONG64 count = PhxSyscall1(PhxSysPeekPipe, pipe);
	if (count < 0)
	{
		SetLastError(count == PhxErrorClosed ? ERROR_BROKEN_PIPE : ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (read != NULL)
		*read = 0;
	if (available != NULL)
		*available = (DWORD)count;
	if (leftInMessage != NULL)
		*leftInMessage = 0;
	return TRUE;
}

PHXAPI BOOL SetNamedPipeHandleState(HANDLE pipe, DWORD* mode, DWORD* maxCollection, DWORD* collectTimeout)
{
	(void)pipe;
	(void)mode;
	(void)maxCollection;
	(void)collectTimeout;
	return TRUE;
}
