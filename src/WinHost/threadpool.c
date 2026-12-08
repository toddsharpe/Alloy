// The thread pool: work items, timers and waits whose callbacks run on worker threads started as the queue needs them, the one thread that keeps every timer, and the older calls that are the same things under other names
#include "host.h"
#include "crt.h"

#define PhxPoolMaximum 512
#define PhxWorkerIdleMs 30000
#define WT_EXECUTEONLYONCE 8

enum { PhxPoolWork, PhxPoolSimple, PhxPoolTimer, PhxPoolWait, PhxPoolRoutine, PhxPoolQueueTimer, PhxPoolRegistered };

// What a callback asked to have done when it returns
typedef struct
{
	HANDLE Event;
	HANDLE Semaphore;
	DWORD SemaphoreCount;
	HANDLE Mutex;
	CRITICAL_SECTION* Section;
	HMODULE Library;
} PhxCallbackInstance;

// One work item, timer or wait: Outstanding counts its callbacks queued or running, and a closed object is freed when that reaches zero
typedef struct PhxPoolObject
{
	int Kind;
	LONG Outstanding;
	BOOL Closing;
	PVOID Callback;
	PVOID Context;
	ULONG Flags;
	PhxTimer Timer;
	HANDLE WaitHandle;
	HANDLE Cancel;
	HANDLE Waiter;
	DWORD WaiterId;
	DWORD WaitTimeout;
} PhxPoolObject;

typedef struct PhxPoolItem
{
	struct PhxPoolItem* Next;
	PhxPoolObject* Object;
	DWORD Argument;
} PhxPoolItem;

static CRITICAL_SECTION s_poolLock;
static CONDITION_VARIABLE s_poolWork;
static CONDITION_VARIABLE s_poolDone;
static PhxPoolItem* s_first;
static PhxPoolItem* s_last;
static LONG s_workers;
static LONG s_idle;
static LONG s_maximum = 64;
static CRITICAL_SECTION s_timerLock;
static CONDITION_VARIABLE s_timerChanged;
static CONDITION_VARIABLE s_timerIdle;
static PhxTimer* s_timers;
static PhxTimer* s_firing;
static DWORD s_timerThread;

void PhxInitializeThreadPool(void)
{
	InitializeCriticalSection(&s_poolLock);
	InitializeCriticalSection(&s_timerLock);
}

static void PhxRunCallback(PhxPoolObject* object, DWORD argument)
{
	PhxCallbackInstance instance;
	memset(&instance, 0, sizeof(instance));
	switch (object->Kind)
	{
	case PhxPoolWork:
	case PhxPoolTimer:
		((void (*)(PVOID, PVOID, PVOID))object->Callback)(&instance, object->Context, object);
		break;
	case PhxPoolSimple:
		((void (*)(PVOID, PVOID))object->Callback)(&instance, object->Context);
		break;
	case PhxPoolWait:
		((void (*)(PVOID, PVOID, PVOID, DWORD))object->Callback)(&instance, object->Context, object, argument);
		break;
	case PhxPoolRoutine:
		((LPTHREAD_START_ROUTINE)object->Callback)(object->Context);
		break;
	default:
		((void (*)(PVOID, BOOLEAN))object->Callback)(object->Context, TRUE);
		break;
	}
	if (instance.Event != NULL)
		SetEvent(instance.Event);
	if (instance.Semaphore != NULL)
		ReleaseSemaphore(instance.Semaphore, (LONG)instance.SemaphoreCount, NULL);
	if (instance.Mutex != NULL)
		ReleaseMutex(instance.Mutex);
	if (instance.Section != NULL)
		LeaveCriticalSection(instance.Section);
	if (instance.Library != NULL)
		FreeLibrary(instance.Library);
}

static void PhxFreeObject(PhxPoolObject* object)
{
	if (object->Cancel != NULL)
		CloseHandle(object->Cancel);
	free(object);
}

// A worker leaves after half a minute with nothing to do, down to one
static DWORD PhxPoolWorker(PVOID parameter)
{
	(void)parameter;
	EnterCriticalSection(&s_poolLock);
	for (;;)
	{
		while (s_first == NULL)
		{
			s_idle++;
			BOOL woken = SleepConditionVariableCS(&s_poolWork, &s_poolLock, PhxWorkerIdleMs);
			s_idle--;
			if (!woken && s_first == NULL && s_workers > 1)
			{
				s_workers--;
				LeaveCriticalSection(&s_poolLock);
				return 0;
			}
		}
		PhxPoolItem* item = s_first;
		s_first = item->Next;
		if (s_first == NULL)
			s_last = NULL;
		LeaveCriticalSection(&s_poolLock);
		PhxPoolObject* object = item->Object;
		PhxRunCallback(object, item->Argument);
		free(item);
		EnterCriticalSection(&s_poolLock);
		BOOL release = --object->Outstanding == 0 && object->Closing;
		WakeAllConditionVariable(&s_poolDone);
		if (release)
			PhxFreeObject(object);
	}
}

// Another worker starts whenever something is queued and none is idle, since the ones there are may all be blocked
static void PhxQueue(PhxPoolObject* object, DWORD argument)
{
	PhxPoolItem* item = (PhxPoolItem*)malloc(sizeof(PhxPoolItem));
	item->Next = NULL;
	item->Object = object;
	item->Argument = argument;
	BOOL start = FALSE;
	EnterCriticalSection(&s_poolLock);
	object->Outstanding++;
	if (s_last != NULL)
		s_last->Next = item;
	else
		s_first = item;
	s_last = item;
	if (s_idle > 0)
	{
		WakeConditionVariable(&s_poolWork);
	}
	else if (s_workers < s_maximum)
	{
		s_workers++;
		start = TRUE;
	}
	LeaveCriticalSection(&s_poolLock);
	if (start)
	{
		HANDLE thread = CreateThread(NULL, 0, PhxPoolWorker, NULL, 0, NULL);
		if (thread != NULL)
			CloseHandle(thread);
	}
}

static PhxPoolObject* PhxNewObject(int kind, PVOID callback, PVOID context)
{
	PhxPoolObject* object = (PhxPoolObject*)calloc(1, sizeof(PhxPoolObject));
	object->Kind = kind;
	object->Callback = callback;
	object->Context = context;
	return object;
}

// Callbacks still queued are dropped when asked, and the rest are waited for
static void PhxWaitForCallbacks(PhxPoolObject* object, BOOL cancelPending)
{
	EnterCriticalSection(&s_poolLock);
	if (cancelPending)
	{
		PhxPoolItem* last = NULL;
		for (PhxPoolItem** link = &s_first; *link != NULL;)
		{
			PhxPoolItem* item = *link;
			if (item->Object != object)
			{
				last = item;
				link = &item->Next;
				continue;
			}
			*link = item->Next;
			object->Outstanding--;
			free(item);
		}
		s_last = last;
	}
	while (object->Outstanding > 0)
		SleepConditionVariableCS(&s_poolDone, &s_poolLock, INFINITE);
	LeaveCriticalSection(&s_poolLock);
}

static void PhxCloseObject(PhxPoolObject* object)
{
	EnterCriticalSection(&s_poolLock);
	BOOL release = object->Outstanding == 0;
	object->Closing = TRUE;
	LeaveCriticalSection(&s_poolLock);
	if (release)
		PhxFreeObject(object);
}

PVOID CreateThreadpoolWork(PTP_WORK_CALLBACK callback, PVOID context, PTP_CALLBACK_ENVIRON environment)
{
	(void)environment;
	return PhxNewObject(PhxPoolWork, (PVOID)callback, context);
}

void SubmitThreadpoolWork(PVOID work)
{
	PhxQueue((PhxPoolObject*)work, 0);
}

PHXAPI void WaitForThreadpoolWorkCallbacks(PVOID work, BOOL cancelPending)
{
	PhxWaitForCallbacks((PhxPoolObject*)work, cancelPending);
}

void CloseThreadpoolWork(PVOID work)
{
	PhxCloseObject((PhxPoolObject*)work);
}

PHXAPI BOOL TrySubmitThreadpoolCallback(PVOID callback, PVOID context, PVOID environment)
{
	(void)environment;
	PhxPoolObject* object = PhxNewObject(PhxPoolSimple, callback, context);
	object->Closing = TRUE;
	PhxQueue(object, 0);
	return TRUE;
}

PHXAPI BOOL QueueUserWorkItem(LPTHREAD_START_ROUTINE function, PVOID context, ULONG flags)
{
	(void)flags;
	PhxPoolObject* object = PhxNewObject(PhxPoolRoutine, (PVOID)function, context);
	object->Closing = TRUE;
	PhxQueue(object, 0);
	return TRUE;
}

// The timer thread: it sleeps until the earliest timer is due and calls it with the lock released, so a timer may set or cancel timers; a cancel waits out a call in progress
static DWORD PhxTimerThread(PVOID parameter)
{
	(void)parameter;
	EnterCriticalSection(&s_timerLock);
	for (;;)
	{
		ULONG64 now = GetTickCount64();
		ULONG64 earliest = ~0ULL;
		PhxTimer* due = NULL;
		for (PhxTimer** link = &s_timers; *link != NULL; link = &(*link)->Next)
		{
			PhxTimer* timer = *link;
			if (timer->When > now)
			{
				earliest = timer->When < earliest ? timer->When : earliest;
				continue;
			}
			due = timer;
			if (timer->Period != 0)
			{
				timer->When = now + timer->Period;
			}
			else
			{
				*link = timer->Next;
				timer->Active = FALSE;
			}
			break;
		}
		if (due == NULL)
		{
			SleepConditionVariableCS(&s_timerChanged, &s_timerLock, earliest == ~0ULL ? INFINITE : earliest - now > 0x7FFFFFFF ? 0x7FFFFFFF : (DWORD)(earliest - now));
			continue;
		}
		s_firing = due;
		LeaveCriticalSection(&s_timerLock);
		due->Due(due);
		EnterCriticalSection(&s_timerLock);
		s_firing = NULL;
		WakeAllConditionVariable(&s_timerIdle);
	}
}

static void PhxUnlinkTimer(PhxTimer* timer)
{
	for (PhxTimer** link = &s_timers; *link != NULL; link = &(*link)->Next)
	{
		if (*link == timer)
		{
			*link = timer->Next;
			break;
		}
	}
	timer->Active = FALSE;
}

void PhxSetTimer(PhxTimer* timer, ULONG64 when, DWORD period)
{
	BOOL start = FALSE;
	EnterCriticalSection(&s_timerLock);
	if (!timer->Active)
	{
		timer->Next = s_timers;
		s_timers = timer;
		timer->Active = TRUE;
	}
	timer->When = when;
	timer->Period = period;
	if (s_timerThread == 0)
	{
		s_timerThread = 1;
		start = TRUE;
	}
	WakeConditionVariable(&s_timerChanged);
	LeaveCriticalSection(&s_timerLock);
	if (start)
	{
		HANDLE thread = CreateThread(NULL, 0, PhxTimerThread, NULL, 0, &s_timerThread);
		if (thread != NULL)
			CloseHandle(thread);
	}
}

// TRUE when the timer was set; on return its routine is not running, unless it is the caller
BOOL PhxCancelTimer(PhxTimer* timer)
{
	EnterCriticalSection(&s_timerLock);
	BOOL active = timer->Active;
	if (active)
		PhxUnlinkTimer(timer);
	while (s_firing == timer && GetCurrentThreadId() != s_timerThread)
		SleepConditionVariableCS(&s_timerIdle, &s_timerLock, INFINITE);
	LeaveCriticalSection(&s_timerLock);
	return active;
}

// A due time as Windows gives them, a file time when positive and 100 ns units from now when negative, as a tick count
ULONG64 PhxDueFromFileTime(LONGLONG due)
{
	ULONG64 now = GetTickCount64();
	if (due < 0)
		return now + (ULONG64)(-due + 9999) / 10000;
	FILETIME current;
	GetSystemTimeAsFileTime(&current);
	LONGLONG ahead = due - (((LONGLONG)current.dwHighDateTime << 32) | current.dwLowDateTime);
	return ahead <= 0 ? now : now + (ULONG64)(ahead + 9999) / 10000;
}

static void PhxPoolTimerDue(PhxTimer* timer)
{
	PhxQueue((PhxPoolObject*)timer->Context, 0);
}

static PhxPoolObject* PhxNewTimerObject(int kind, PVOID callback, PVOID context)
{
	PhxPoolObject* object = PhxNewObject(kind, callback, context);
	object->Timer.Due = PhxPoolTimerDue;
	object->Timer.Context = object;
	return object;
}

PHXAPI PVOID CreateThreadpoolTimer(PVOID callback, PVOID context, PVOID environment)
{
	(void)environment;
	return PhxNewTimerObject(PhxPoolTimer, callback, context);
}

PHXAPI BOOL SetThreadpoolTimerEx(PVOID timer, const LONGLONG* due, DWORD period, DWORD window)
{
	(void)window;
	PhxPoolObject* object = (PhxPoolObject*)timer;
	if (due == NULL)
		return PhxCancelTimer(&object->Timer);
	BOOL active = object->Timer.Active;
	PhxSetTimer(&object->Timer, PhxDueFromFileTime(*due), period);
	return active;
}

PHXAPI void SetThreadpoolTimer(PVOID timer, const LONGLONG* due, DWORD period, DWORD window)
{
	SetThreadpoolTimerEx(timer, due, period, window);
}

PHXAPI BOOL IsThreadpoolTimerSet(PVOID timer)
{
	return ((PhxPoolObject*)timer)->Timer.Active;
}

PHXAPI void WaitForThreadpoolTimerCallbacks(PVOID timer, BOOL cancelPending)
{
	PhxWaitForCallbacks((PhxPoolObject*)timer, cancelPending);
}

PHXAPI void CloseThreadpoolTimer(PVOID timer)
{
	PhxCancelTimer(&((PhxPoolObject*)timer)->Timer);
	PhxCloseObject((PhxPoolObject*)timer);
}

// A wait has a thread of its own for as long as it is set, which queues the callback when the handle is signaled or the time runs out
static DWORD PhxPoolWaiter(PVOID parameter)
{
	PhxPoolObject* object = (PhxPoolObject*)parameter;
	HANDLE handles[2] = { object->Cancel, object->WaitHandle };
	for (;;)
	{
		DWORD result = WaitForMultipleObjectsEx(2, handles, FALSE, object->WaitTimeout, FALSE);
		if (result != WAIT_OBJECT_0 + 1 && result != WAIT_TIMEOUT)
			return 0;
		if (object->Kind == PhxPoolWait)
		{
			PhxQueue(object, result == WAIT_TIMEOUT ? WAIT_TIMEOUT : WAIT_OBJECT_0);
			return 0;
		}
		((void (*)(PVOID, BOOLEAN))object->Callback)(object->Context, result == WAIT_TIMEOUT);
		if ((object->Flags & WT_EXECUTEONLYONCE) != 0)
			return 0;
	}
}

static void PhxStopWaiter(PhxPoolObject* object)
{
	if (object->Waiter == NULL)
		return;
	SetEvent(object->Cancel);
	if (GetCurrentThreadId() != object->WaiterId)
		WaitForSingleObject(object->Waiter, INFINITE);
	CloseHandle(object->Waiter);
	object->Waiter = NULL;
	ResetEvent(object->Cancel);
}

static void PhxStartWaiter(PhxPoolObject* object, HANDLE handle, DWORD timeout)
{
	object->WaitHandle = handle;
	object->WaitTimeout = timeout;
	object->Waiter = CreateThread(NULL, 0x10000, PhxPoolWaiter, object, 0, &object->WaiterId);
}

PHXAPI PVOID CreateThreadpoolWait(PVOID callback, PVOID context, PVOID environment)
{
	(void)environment;
	PhxPoolObject* object = PhxNewObject(PhxPoolWait, callback, context);
	object->Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
	return object;
}

PHXAPI BOOL SetThreadpoolWaitEx(PVOID wait, HANDLE handle, const LONGLONG* timeout, PVOID reserved)
{
	(void)reserved;
	PhxPoolObject* object = (PhxPoolObject*)wait;
	BOOL active = object->Waiter != NULL;
	PhxStopWaiter(object);
	if (handle != NULL)
		PhxStartWaiter(object, handle, timeout == NULL ? INFINITE : (DWORD)(PhxDueFromFileTime(*timeout) - GetTickCount64()));
	return active;
}

PHXAPI void SetThreadpoolWait(PVOID wait, HANDLE handle, const LONGLONG* timeout)
{
	SetThreadpoolWaitEx(wait, handle, timeout, NULL);
}

PHXAPI void WaitForThreadpoolWaitCallbacks(PVOID wait, BOOL cancelPending)
{
	PhxWaitForCallbacks((PhxPoolObject*)wait, cancelPending);
}

PHXAPI void CloseThreadpoolWait(PVOID wait)
{
	PhxStopWaiter((PhxPoolObject*)wait);
	PhxCloseObject((PhxPoolObject*)wait);
}

// The older registered wait: its callback runs on the waiting thread, again each time the handle is signaled unless it asked for once
PHXAPI BOOL RegisterWaitForSingleObject(HANDLE* registered, HANDLE handle, PVOID callback, PVOID context, ULONG milliseconds, ULONG flags)
{
	PhxPoolObject* object = PhxNewObject(PhxPoolRegistered, callback, context);
	object->Cancel = CreateEventW(NULL, TRUE, FALSE, NULL);
	object->Flags = flags;
	PhxStartWaiter(object, handle, milliseconds);
	*registered = object;
	return object->Waiter != NULL;
}

PHXAPI BOOL UnregisterWaitEx(HANDLE registered, HANDLE completion)
{
	PhxPoolObject* object = (PhxPoolObject*)registered;
	BOOL own = GetCurrentThreadId() == object->WaiterId;
	object->Flags |= WT_EXECUTEONLYONCE;
	PhxStopWaiter(object);
	if (completion != NULL && completion != INVALID_HANDLE_VALUE)
		SetEvent(completion);
	if (!own)
		PhxFreeObject(object);
	return TRUE;
}

PHXAPI BOOL UnregisterWait(HANDLE registered)
{
	return UnregisterWaitEx(registered, NULL);
}

// Timer queues: every queue is the one timer thread, and a queue's handle is only something to give back
PHXAPI HANDLE CreateTimerQueue(void)
{
	return malloc(8);
}

PHXAPI BOOL DeleteTimerQueueEx(HANDLE queue, HANDLE completion)
{
	free(queue);
	if (completion != NULL && completion != INVALID_HANDLE_VALUE)
		SetEvent(completion);
	return TRUE;
}

PHXAPI BOOL DeleteTimerQueue(HANDLE queue)
{
	return DeleteTimerQueueEx(queue, NULL);
}

PHXAPI BOOL CreateTimerQueueTimer(HANDLE* timer, HANDLE queue, PVOID callback, PVOID context, DWORD due, DWORD period, ULONG flags)
{
	(void)queue;
	(void)flags;
	PhxPoolObject* object = PhxNewTimerObject(PhxPoolQueueTimer, callback, context);
	PhxSetTimer(&object->Timer, GetTickCount64() + due, period);
	*timer = object;
	return TRUE;
}

PHXAPI BOOL ChangeTimerQueueTimer(HANDLE queue, HANDLE timer, ULONG due, ULONG period)
{
	(void)queue;
	PhxSetTimer(&((PhxPoolObject*)timer)->Timer, GetTickCount64() + due, period);
	return TRUE;
}

PHXAPI BOOL DeleteTimerQueueTimer(HANDLE queue, HANDLE timer, HANDLE completion)
{
	(void)queue;
	PhxPoolObject* object = (PhxPoolObject*)timer;
	PhxCancelTimer(&object->Timer);
	if (completion == INVALID_HANDLE_VALUE)
		PhxWaitForCallbacks(object, TRUE);
	else if (completion != NULL)
		SetEvent(completion);
	PhxCloseObject(object);
	return TRUE;
}

// Pools and cleanup groups: there is one pool, and a group is not told about its members
PHXAPI PVOID CreateThreadpool(PVOID reserved)
{
	(void)reserved;
	return malloc(8);
}

PHXAPI void CloseThreadpool(PVOID pool)
{
	free(pool);
}

PHXAPI void SetThreadpoolThreadMaximum(PVOID pool, DWORD maximum)
{
	(void)pool;
	s_maximum = maximum == 0 ? 1 : maximum > PhxPoolMaximum ? PhxPoolMaximum : (LONG)maximum;
}

PHXAPI BOOL SetThreadpoolThreadMinimum(PVOID pool, DWORD minimum)
{
	(void)pool;
	(void)minimum;
	return TRUE;
}

PHXAPI PVOID CreateThreadpoolCleanupGroup(void)
{
	return malloc(8);
}

PHXAPI void CloseThreadpoolCleanupGroupMembers(PVOID group, BOOL cancelPending, PVOID context)
{
	(void)group;
	(void)cancelPending;
	(void)context;
}

PHXAPI void CloseThreadpoolCleanupGroup(PVOID group)
{
	free(group);
}

PHXAPI BOOL CallbackMayRunLong(PVOID instance)
{
	(void)instance;
	return TRUE;
}

PHXAPI void DisassociateCurrentThreadFromCallback(PVOID instance)
{
	(void)instance;
}

PHXAPI void SetEventWhenCallbackReturns(PVOID instance, HANDLE event)
{
	((PhxCallbackInstance*)instance)->Event = event;
}

PHXAPI void ReleaseSemaphoreWhenCallbackReturns(PVOID instance, HANDLE semaphore, DWORD count)
{
	((PhxCallbackInstance*)instance)->Semaphore = semaphore;
	((PhxCallbackInstance*)instance)->SemaphoreCount = count;
}

PHXAPI void ReleaseMutexWhenCallbackReturns(PVOID instance, HANDLE mutex)
{
	((PhxCallbackInstance*)instance)->Mutex = mutex;
}

PHXAPI void LeaveCriticalSectionWhenCallbackReturns(PVOID instance, CRITICAL_SECTION* section)
{
	((PhxCallbackInstance*)instance)->Section = section;
}

PHXAPI void FreeLibraryWhenCallbackReturns(PVOID instance, HMODULE library)
{
	((PhxCallbackInstance*)instance)->Library = library;
}
