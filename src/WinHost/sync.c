// Locks and waits for programs beyond the layer's critical sections and events: waiting on an address, slim reader/writer locks, condition variables, one-time initialization, the kernel's semaphores and mutexes, names for all of them within the process, and waitable timers
#include "host.h"
#include "crt.h"

#define ERROR_FILE_NOT_FOUND 2
#define ERROR_GEN_FAILURE 31
#define ERROR_ALREADY_EXISTS 183
#define ERROR_NOT_OWNER 288
#define ERROR_TOO_MANY_POSTS 298
#define PhxParkBuckets 64
#define PhxWakeBatch 32
#define PhxSrwExclusive 1
#define PhxSrwWaiting 2
#define PhxSrwShared 4
#define PhxOnceRunning 1
#define PhxOnceDone 2
#define PhxOnceMask 3
#define INIT_ONCE_CHECK_ONLY 1
#define INIT_ONCE_INIT_FAILED 4

// One thread parked on an address; it lives on that thread's stack and is touched only under its bucket's lock
typedef struct PhxParked
{
	struct PhxParked* Next;
	const void* Address;
	HANDLE Event;
	BOOL Woken;
} PhxParked;

typedef struct
{
	CRITICAL_SECTION Lock;
	PhxParked* First;
} PhxParkBucket;

typedef struct PhxNamedObject
{
	struct PhxNamedObject* Next;
	wchar_t* Name;
	HANDLE Handle;
	LONG References;
} PhxNamedObject;

typedef struct PhxWaitableTimer
{
	struct PhxWaitableTimer* Next;
	HANDLE Handle;
	PhxTimer Timer;
} PhxWaitableTimer;

static PhxParkBucket s_buckets[PhxParkBuckets];
static CRITICAL_SECTION s_objectLock;
static PhxNamedObject* s_named;
static PhxWaitableTimer* s_waitableTimers;
static __declspec(thread) HANDLE t_parkEvent;

void PhxInitializeSync(void)
{
	for (int i = 0; i < PhxParkBuckets; i++)
		InitializeCriticalSection(&s_buckets[i].Lock);
	InitializeCriticalSection(&s_objectLock);
}

// A thread's parking event goes with the thread
void PhxSyncThreadExit(void)
{
	if (t_parkEvent != NULL)
		PhxBaseCloseHandle(t_parkEvent);
	t_parkEvent = NULL;
}

static PhxParkBucket* PhxBucketFor(const void* address)
{
	return &s_buckets[(((ULONG64)address >> 3) * 0x9E3779B97F4A7C15ULL) >> 58];
}

// Sleeps while the value at the address is still the one the caller saw; the comparison and the parking are one step under the bucket's lock, so a wake between them is not lost
PHXAPI BOOL WaitOnAddress(volatile void* address, void* compare, SIZE_T size, DWORD milliseconds)
{
	PhxParkBucket* bucket = PhxBucketFor((const void*)address);
	PhxParked parked;
	EnterCriticalSection(&bucket->Lock);
	if (memcmp((const void*)address, compare, size) != 0)
	{
		LeaveCriticalSection(&bucket->Lock);
		return TRUE;
	}
	if (t_parkEvent == NULL)
		t_parkEvent = PhxBaseCreateEventW(NULL, FALSE, FALSE, NULL);
	parked.Next = NULL;
	parked.Address = (const void*)address;
	parked.Event = t_parkEvent;
	parked.Woken = FALSE;
	PhxParked** link = &bucket->First;
	while (*link != NULL)
		link = &(*link)->Next;
	*link = &parked;
	LeaveCriticalSection(&bucket->Lock);

	DWORD result = WaitForSingleObject(parked.Event, milliseconds);
	EnterCriticalSection(&bucket->Lock);
	BOOL woken = parked.Woken;
	for (link = &bucket->First; !woken && *link != NULL; link = &(*link)->Next)
	{
		if (*link == &parked)
		{
			*link = parked.Next;
			break;
		}
	}
	LeaveCriticalSection(&bucket->Lock);
	// A waker that chose this thread as the wait timed out is about to set the event, which must not be left set for the next wait
	if (woken && result != WAIT_OBJECT_0)
		WaitForSingleObject(parked.Event, INFINITE);
	if (!woken)
		SetLastError(ERROR_TIMEOUT);
	return woken;
}

static void PhxWakeAddress(const void* address, BOOL all)
{
	PhxParkBucket* bucket = PhxBucketFor(address);
	HANDLE events[PhxWakeBatch];
	int count;
	do
	{
		count = 0;
		EnterCriticalSection(&bucket->Lock);
		for (PhxParked** link = &bucket->First; *link != NULL && count < (all ? PhxWakeBatch : 1);)
		{
			PhxParked* parked = *link;
			if (parked->Address != address)
			{
				link = &parked->Next;
				continue;
			}
			*link = parked->Next;
			parked->Woken = TRUE;
			events[count++] = parked->Event;
		}
		LeaveCriticalSection(&bucket->Lock);
		for (int i = 0; i < count; i++)
			SetEvent(events[i]);
	} while (all && count == PhxWakeBatch);
}

PHXAPI void WakeByAddressSingle(void* address)
{
	PhxWakeAddress(address, FALSE);
}

PHXAPI void WakeByAddressAll(void* address)
{
	PhxWakeAddress(address, TRUE);
}

// A slim lock is one word: an exclusive bit, a count of readers, and a bit that says someone is parked on the word. Whoever frees the lock with that bit set wakes everyone parked, and they try again
PHXAPI void InitializeSRWLock(volatile LONG64* lock)
{
	*lock = 0;
}

static void PhxSrwPark(volatile LONG64* lock, LONG64 state)
{
	if ((state & PhxSrwWaiting) == 0 && _InterlockedCompareExchange64(lock, state | PhxSrwWaiting, state) != state)
		return;
	state |= PhxSrwWaiting;
	WaitOnAddress(lock, &state, sizeof(state), INFINITE);
}

PHXAPI void AcquireSRWLockExclusive(volatile LONG64* lock)
{
	for (int spins = 0;; spins++)
	{
		LONG64 state = *lock;
		if ((state & ~(LONG64)PhxSrwWaiting) == 0)
		{
			if (_InterlockedCompareExchange64(lock, state | PhxSrwExclusive, state) == state)
				return;
		}
		else if (spins >= 64)
		{
			PhxSrwPark(lock, state);
		}
	}
}

// A reader stands behind anyone already parked, so a stream of readers cannot keep a writer out
PHXAPI void AcquireSRWLockShared(volatile LONG64* lock)
{
	for (int spins = 0;; spins++)
	{
		LONG64 state = *lock;
		if ((state & (PhxSrwExclusive | PhxSrwWaiting)) == 0)
		{
			if (_InterlockedCompareExchange64(lock, state + PhxSrwShared, state) == state)
				return;
		}
		else if (spins >= 64 || (state & PhxSrwWaiting) != 0)
		{
			PhxSrwPark(lock, state);
		}
	}
}

PHXAPI BOOLEAN TryAcquireSRWLockExclusive(volatile LONG64* lock)
{
	return _InterlockedCompareExchange64(lock, PhxSrwExclusive, 0) == 0;
}

PHXAPI BOOLEAN TryAcquireSRWLockShared(volatile LONG64* lock)
{
	for (;;)
	{
		LONG64 state = *lock;
		if ((state & (PhxSrwExclusive | PhxSrwWaiting)) != 0)
			return FALSE;
		if (_InterlockedCompareExchange64(lock, state + PhxSrwShared, state) == state)
			return TRUE;
	}
}

PHXAPI void ReleaseSRWLockExclusive(volatile LONG64* lock)
{
	for (;;)
	{
		LONG64 state = *lock;
		if (_InterlockedCompareExchange64(lock, 0, state) != state)
			continue;
		if ((state & PhxSrwWaiting) != 0)
			WakeByAddressAll((void*)lock);
		return;
	}
}

PHXAPI void ReleaseSRWLockShared(volatile LONG64* lock)
{
	for (;;)
	{
		LONG64 state = *lock;
		LONG64 next = state - PhxSrwShared == PhxSrwWaiting ? 0 : state - PhxSrwShared;
		if (_InterlockedCompareExchange64(lock, next, state) != state)
			continue;
		if (next == 0 && (state & PhxSrwWaiting) != 0)
			WakeByAddressAll((void*)lock);
		return;
	}
}

// A condition variable is a count of wakes: a sleeper notes it while it still holds the lock and parks only if no wake came since
static BOOL PhxConditionWait(CONDITION_VARIABLE* variable, LONG64 sequence, DWORD milliseconds)
{
	return WaitOnAddress(&variable->Ptr, &sequence, sizeof(sequence), milliseconds);
}

BOOL SleepConditionVariableCS(CONDITION_VARIABLE* variable, CRITICAL_SECTION* section, DWORD milliseconds)
{
	LONG64 sequence = *(volatile LONG64*)&variable->Ptr;
	LeaveCriticalSection(section);
	BOOL woken = PhxConditionWait(variable, sequence, milliseconds);
	EnterCriticalSection(section);
	if (!woken)
		SetLastError(ERROR_TIMEOUT);
	return woken;
}

PHXAPI BOOL SleepConditionVariableSRW(CONDITION_VARIABLE* variable, volatile LONG64* lock, DWORD milliseconds, ULONG flags)
{
	LONG64 sequence = *(volatile LONG64*)&variable->Ptr;
	BOOL shared = (flags & 1) != 0;
	if (shared)
		ReleaseSRWLockShared(lock);
	else
		ReleaseSRWLockExclusive(lock);
	BOOL woken = PhxConditionWait(variable, sequence, milliseconds);
	if (shared)
		AcquireSRWLockShared(lock);
	else
		AcquireSRWLockExclusive(lock);
	if (!woken)
		SetLastError(ERROR_TIMEOUT);
	return woken;
}

void WakeConditionVariable(CONDITION_VARIABLE* variable)
{
	_InterlockedIncrement64((volatile LONG64*)&variable->Ptr);
	WakeByAddressSingle(&variable->Ptr);
}

PHXAPI void WakeAllConditionVariable(CONDITION_VARIABLE* variable)
{
	_InterlockedIncrement64((volatile LONG64*)&variable->Ptr);
	WakeByAddressAll(&variable->Ptr);
}

// One-time initialization: zero before, a running mark while one thread is at it, then the context with the done mark in its low bits
PHXAPI void InitOnceInitialize(volatile LONG64* once)
{
	*once = 0;
}

PHXAPI BOOL InitOnceBeginInitialize(volatile LONG64* once, DWORD flags, BOOL* pending, PVOID* context)
{
	for (;;)
	{
		LONG64 state = *once;
		if ((state & PhxOnceMask) == PhxOnceDone)
		{
			if (pending != NULL)
				*pending = FALSE;
			if (context != NULL)
				*context = (PVOID)(state & ~(LONG64)PhxOnceMask);
			return TRUE;
		}
		if ((flags & INIT_ONCE_CHECK_ONLY) != 0)
		{
			SetLastError(ERROR_GEN_FAILURE);
			return FALSE;
		}
		if (state == 0 && _InterlockedCompareExchange64(once, PhxOnceRunning, 0) == 0)
		{
			if (pending != NULL)
				*pending = TRUE;
			return TRUE;
		}
		if (state == PhxOnceRunning)
			WaitOnAddress(once, &state, sizeof(state), INFINITE);
	}
}

PHXAPI BOOL InitOnceComplete(volatile LONG64* once, DWORD flags, PVOID context)
{
	LONG64 next = (flags & INIT_ONCE_INIT_FAILED) != 0 ? 0 : ((LONG64)context & ~(LONG64)PhxOnceMask) | PhxOnceDone;
	_InterlockedExchange64(once, next);
	WakeByAddressAll((void*)once);
	return TRUE;
}

PHXAPI BOOL InitOnceExecuteOnce(volatile LONG64* once, BOOL (*function)(PVOID once, PVOID parameter, PVOID* context), PVOID parameter, PVOID* context)
{
	BOOL pending = FALSE;
	PVOID result = NULL;
	InitOnceBeginInitialize(once, 0, &pending, &result);
	if (pending)
	{
		BOOL succeeded = function((PVOID)once, parameter, &result);
		InitOnceComplete(once, succeeded ? 0 : INIT_ONCE_INIT_FAILED, result);
		if (!succeeded)
			return FALSE;
	}
	if (context != NULL)
		*context = result;
	return TRUE;
}

// Names are the process's own: a second create or an open of a name gets the first one's handle, which closes when the last of them closes it
static HANDLE PhxOpenNamed(const wchar_t* name)
{
	HANDLE handle = NULL;
	if (name == NULL)
		return NULL;
	EnterCriticalSection(&s_objectLock);
	for (PhxNamedObject* object = s_named; object != NULL && handle == NULL; object = object->Next)
	{
		if (_wcsicmp(object->Name, name) == 0)
		{
			object->References++;
			handle = object->Handle;
		}
	}
	LeaveCriticalSection(&s_objectLock);
	return handle;
}

static HANDLE PhxNameObject(const wchar_t* name, HANDLE handle)
{
	if (name != NULL && handle != NULL)
	{
		PhxNamedObject* object = (PhxNamedObject*)malloc(sizeof(PhxNamedObject));
		object->Name = _wcsdup(name);
		object->Handle = handle;
		object->References = 1;
		EnterCriticalSection(&s_objectLock);
		object->Next = s_named;
		s_named = object;
		LeaveCriticalSection(&s_objectLock);
	}
	SetLastError(handle != NULL ? ERROR_SUCCESS : ERROR_INVALID_PARAMETER);
	return handle;
}

static HANDLE PhxExistingNamed(const wchar_t* name)
{
	HANDLE handle = PhxOpenNamed(name);
	if (handle != NULL)
		SetLastError(ERROR_ALREADY_EXISTS);
	return handle;
}

static HANDLE PhxOpenOnly(const wchar_t* name)
{
	HANDLE handle = PhxOpenNamed(name);
	if (handle == NULL)
		SetLastError(ERROR_FILE_NOT_FOUND);
	return handle;
}

// What the host's own tables hold about a handle goes when the handle does; FALSE when another opener of its name still has it
static BOOL PhxClosingHandle(HANDLE handle)
{
	BOOL close = TRUE;
	PhxWaitableTimer* timer = NULL;
	EnterCriticalSection(&s_objectLock);
	for (PhxNamedObject** link = &s_named; *link != NULL; link = &(*link)->Next)
	{
		PhxNamedObject* object = *link;
		if (object->Handle != handle)
			continue;
		close = --object->References == 0;
		if (close)
		{
			*link = object->Next;
			free(object->Name);
			free(object);
		}
		break;
	}
	for (PhxWaitableTimer** link = &s_waitableTimers; close && *link != NULL; link = &(*link)->Next)
	{
		if ((*link)->Handle == handle)
		{
			timer = *link;
			*link = timer->Next;
			break;
		}
	}
	LeaveCriticalSection(&s_objectLock);
	if (timer != NULL)
	{
		PhxCancelTimer(&timer->Timer);
		free(timer);
	}
	return close;
}

// The two low bits of a handle are the program's own, so what the host remembers of a handle is found without them
BOOL CloseHandle(HANDLE handle)
{
	BOOL result;
	if (handle != PhxCurrentProcessHandle && handle != PhxCurrentThreadHandle)
		handle = (HANDLE)((ULONG_PTR)handle & ~(ULONG_PTR)3);
	PhxIoHandleClosing(handle);
	PhxPipeHandleClosing(handle);
	PhxPortHandleClosing(handle);
	PhxSnapshotHandleClosing(handle);
	PhxConsoleHandleClosing(handle);
	if (PhxCloseOpenFile(handle, &result) || PhxCloseSection(handle, &result))
		return result;
	return PhxClosingHandle(handle) ? PhxBaseCloseHandle(handle) : TRUE;
}

HANDLE CreateEventW(PVOID attributes, BOOL manualReset, BOOL initialState, const wchar_t* name)
{
	HANDLE existing = PhxExistingNamed(name);
	return existing != NULL ? existing : PhxNameObject(name, PhxBaseCreateEventW(attributes, manualReset, initialState, NULL));
}

HANDLE CreateEventExW(PVOID attributes, const wchar_t* name, DWORD flags, DWORD access)
{
	(void)access;
	return CreateEventW(attributes, (flags & 1) != 0, (flags & 2) != 0, name);
}

PHXAPI HANDLE CreateEventA(PVOID attributes, BOOL manualReset, BOOL initialState, const char* name)
{
	wchar_t* wide = name != NULL ? PhxWideFromAnsi(name) : NULL;
	HANDLE handle = CreateEventW(attributes, manualReset, initialState, wide);
	free(wide);
	return handle;
}

PHXAPI HANDLE OpenEventW(DWORD access, BOOL inherit, const wchar_t* name)
{
	(void)access;
	(void)inherit;
	return PhxOpenOnly(name);
}

PHXAPI BOOL PulseEvent(HANDLE event)
{
	return SetEvent(event) && ResetEvent(event);
}

PHXAPI HANDLE CreateSemaphoreExW(PVOID attributes, LONG initial, LONG maximum, const wchar_t* name, DWORD flags, DWORD access)
{
	(void)attributes;
	(void)flags;
	(void)access;
	HANDLE existing = PhxExistingNamed(name);
	if (existing != NULL)
		return existing;
	LONG64 handle = initial < 0 ? -1 : PhxSyscall2(PhxSysCreateSemaphore, initial, maximum);
	return PhxNameObject(name, handle < 0 ? NULL : (HANDLE)handle);
}

PHXAPI HANDLE CreateSemaphoreW(PVOID attributes, LONG initial, LONG maximum, const wchar_t* name)
{
	return CreateSemaphoreExW(attributes, initial, maximum, name, 0, 0);
}

PHXAPI HANDLE CreateSemaphoreA(PVOID attributes, LONG initial, LONG maximum, const char* name)
{
	wchar_t* wide = name != NULL ? PhxWideFromAnsi(name) : NULL;
	HANDLE handle = CreateSemaphoreExW(attributes, initial, maximum, wide, 0, 0);
	free(wide);
	return handle;
}

PHXAPI HANDLE OpenSemaphoreW(DWORD access, BOOL inherit, const wchar_t* name)
{
	(void)access;
	(void)inherit;
	return PhxOpenOnly(name);
}

PHXAPI BOOL ReleaseSemaphore(HANDLE semaphore, LONG count, LONG* previous)
{
	LONG64 result = PhxSyscall2(PhxSysReleaseSemaphore, semaphore, count);
	if (result < 0)
	{
		SetLastError(result == -3 ? ERROR_INVALID_HANDLE : ERROR_TOO_MANY_POSTS);
		return FALSE;
	}
	if (previous != NULL)
		*previous = (LONG)result;
	return TRUE;
}

PHXAPI HANDLE CreateMutexExW(PVOID attributes, const wchar_t* name, DWORD flags, DWORD access)
{
	(void)attributes;
	(void)access;
	HANDLE existing = PhxExistingNamed(name);
	if (existing != NULL)
		return existing;
	LONG64 handle = PhxSyscall1(PhxSysCreateMutex, (flags & 1) != 0);
	return PhxNameObject(name, handle < 0 ? NULL : (HANDLE)handle);
}

PHXAPI HANDLE CreateMutexW(PVOID attributes, BOOL owned, const wchar_t* name)
{
	return CreateMutexExW(attributes, name, owned ? 1 : 0, 0);
}

PHXAPI HANDLE CreateMutexA(PVOID attributes, BOOL owned, const char* name)
{
	wchar_t* wide = name != NULL ? PhxWideFromAnsi(name) : NULL;
	HANDLE handle = CreateMutexExW(attributes, wide, owned ? 1 : 0, 0);
	free(wide);
	return handle;
}

PHXAPI HANDLE OpenMutexW(DWORD access, BOOL inherit, const wchar_t* name)
{
	(void)access;
	(void)inherit;
	return PhxOpenOnly(name);
}

PHXAPI BOOL ReleaseMutex(HANDLE mutex)
{
	LONG64 result = PhxSyscall1(PhxSysReleaseMutex, mutex);
	if (result < 0)
		SetLastError(result == -3 ? ERROR_INVALID_HANDLE : ERROR_NOT_OWNER);
	return result >= 0;
}

// The signal and the wait are two steps here, where Windows makes them one
PHXAPI DWORD SignalObjectAndWait(HANDLE signal, HANDLE wait, DWORD milliseconds, BOOL alertable)
{
	if (PhxSyscall1(PhxSysSetEvent, signal) < 0 && PhxSyscall1(PhxSysReleaseMutex, signal) < 0 && PhxSyscall2(PhxSysReleaseSemaphore, signal, 1) < 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return WAIT_FAILED;
	}
	return WaitForSingleObjectEx(wait, milliseconds, alertable);
}

// A waitable timer is an event the timer thread sets when the time comes
static void PhxWaitableTimerDue(PhxTimer* timer)
{
	SetEvent((HANDLE)timer->Context);
}

PHXAPI HANDLE CreateWaitableTimerExW(PVOID attributes, const wchar_t* name, DWORD flags, DWORD access)
{
	(void)access;
	HANDLE existing = PhxExistingNamed(name);
	if (existing != NULL)
		return existing;
	HANDLE handle = PhxBaseCreateEventW(attributes, (flags & 1) != 0, FALSE, NULL);
	if (handle != NULL)
	{
		PhxWaitableTimer* timer = (PhxWaitableTimer*)calloc(1, sizeof(PhxWaitableTimer));
		timer->Handle = handle;
		timer->Timer.Due = PhxWaitableTimerDue;
		timer->Timer.Context = handle;
		EnterCriticalSection(&s_objectLock);
		timer->Next = s_waitableTimers;
		s_waitableTimers = timer;
		LeaveCriticalSection(&s_objectLock);
	}
	return PhxNameObject(name, handle);
}

PHXAPI HANDLE CreateWaitableTimerW(PVOID attributes, BOOL manualReset, const wchar_t* name)
{
	return CreateWaitableTimerExW(attributes, name, manualReset ? 1 : 0, 0);
}

static PhxWaitableTimer* PhxFindWaitableTimer(HANDLE handle)
{
	PhxWaitableTimer* timer;
	EnterCriticalSection(&s_objectLock);
	for (timer = s_waitableTimers; timer != NULL && timer->Handle != handle; timer = timer->Next)
	{
	}
	LeaveCriticalSection(&s_objectLock);
	if (timer == NULL)
		SetLastError(ERROR_INVALID_HANDLE);
	return timer;
}

// The due time is a file time when positive and 100 ns units from now when negative; completion routines are not called
PHXAPI BOOL SetWaitableTimerEx(HANDLE handle, const LONGLONG* due, LONG period, PVOID routine, PVOID argument, PVOID context, ULONG tolerance)
{
	(void)routine;
	(void)argument;
	(void)context;
	(void)tolerance;
	PhxWaitableTimer* timer = PhxFindWaitableTimer(handle);
	if (timer == NULL)
		return FALSE;
	ResetEvent(handle);
	PhxSetTimer(&timer->Timer, PhxDueFromFileTime(*due), (DWORD)period);
	return TRUE;
}

PHXAPI BOOL SetWaitableTimer(HANDLE handle, const LONGLONG* due, LONG period, PVOID routine, PVOID argument, BOOL resume)
{
	(void)resume;
	return SetWaitableTimerEx(handle, due, period, routine, argument, NULL, 0);
}

PHXAPI BOOL CancelWaitableTimer(HANDLE handle)
{
	PhxWaitableTimer* timer = PhxFindWaitableTimer(handle);
	if (timer == NULL)
		return FALSE;
	PhxCancelTimer(&timer->Timer);
	return TRUE;
}
