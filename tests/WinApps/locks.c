// Locks and the thread pool: slim locks, condition variables, one-time initialization, semaphores, mutexes, names, waits on an address, waitable timers, and the pool's work items, timers and waits
#include <windows.h>
#include <stdio.h>

#define Threads 4
#define Rounds 20000
#define Items 2000

static SRWLOCK s_srw = SRWLOCK_INIT;
static int s_first, s_second, s_torn;
static CRITICAL_SECTION s_queueLock;
static CONDITION_VARIABLE s_notEmpty = CONDITION_VARIABLE_INIT;
static CONDITION_VARIABLE s_notFull = CONDITION_VARIABLE_INIT;
static int s_queue[8], s_queued, s_produced;
static LONG64 s_consumed;
static INIT_ONCE s_once = INIT_ONCE_STATIC_INIT;
static LONG s_initialized, s_inside, s_most, s_calls;
static HANDLE s_semaphore, s_mutex, s_done;
static volatile LONG s_address;

static void Run(LPTHREAD_START_ROUTINE routine)
{
	HANDLE threads[Threads];
	for (int i = 0; i < Threads; i++)
		threads[i] = CreateThread(NULL, 0, routine, (LPVOID)(INT_PTR)i, 0, NULL);
	WaitForMultipleObjects(Threads, threads, TRUE, INFINITE);
	for (int i = 0; i < Threads; i++)
		CloseHandle(threads[i]);
}

static DWORD WINAPI SlimWorker(LPVOID parameter)
{
	for (int i = 0; i < Rounds; i++)
	{
		if ((i + (int)(INT_PTR)parameter) % 4 == 0)
		{
			AcquireSRWLockExclusive(&s_srw);
			s_first++;
			s_second++;
			ReleaseSRWLockExclusive(&s_srw);
		}
		else
		{
			AcquireSRWLockShared(&s_srw);
			if (s_first != s_second)
				s_torn++;
			ReleaseSRWLockShared(&s_srw);
		}
	}
	return 0;
}

static DWORD WINAPI QueueWorker(LPVOID parameter)
{
	BOOL producer = (int)(INT_PTR)parameter % 2 == 0;
	for (;;)
	{
		EnterCriticalSection(&s_queueLock);
		if (producer)
		{
			while (s_queued == 8)
				SleepConditionVariableCS(&s_notFull, &s_queueLock, INFINITE);
			if (s_produced == Items)
			{
				LeaveCriticalSection(&s_queueLock);
				return 0;
			}
			s_queue[s_queued++] = ++s_produced;
			WakeConditionVariable(&s_notEmpty);
		}
		else
		{
			while (s_queued == 0 && s_produced < Items)
				SleepConditionVariableCS(&s_notEmpty, &s_queueLock, INFINITE);
			if (s_queued == 0)
			{
				LeaveCriticalSection(&s_queueLock);
				return 0;
			}
			s_consumed += s_queue[--s_queued];
			WakeConditionVariable(&s_notFull);
			if (s_produced == Items)
				WakeAllConditionVariable(&s_notEmpty);
		}
		LeaveCriticalSection(&s_queueLock);
	}
}

static BOOL CALLBACK InitializeOnce(PINIT_ONCE once, PVOID parameter, PVOID* context)
{
	(void)once;
	Sleep(20);
	InterlockedIncrement(&s_initialized);
	*context = parameter;
	return TRUE;
}

static DWORD WINAPI OnceWorker(LPVOID parameter)
{
	PVOID context = NULL;
	(void)parameter;
	InitOnceExecuteOnce(&s_once, InitializeOnce, (PVOID)0x1230, &context);
	return context == (PVOID)0x1230 ? 0 : 1;
}

static DWORD WINAPI SemaphoreWorker(LPVOID parameter)
{
	(void)parameter;
	for (int i = 0; i < 50; i++)
	{
		WaitForSingleObject(s_semaphore, INFINITE);
		LONG inside = InterlockedIncrement(&s_inside);
		LONG most = s_most;
		while (inside > most && InterlockedCompareExchange(&s_most, inside, most) != most)
			most = s_most;
		SwitchToThread();
		InterlockedDecrement(&s_inside);
		ReleaseSemaphore(s_semaphore, 1, NULL);
	}
	return 0;
}

static DWORD WINAPI MutexWorker(LPVOID parameter)
{
	(void)parameter;
	DWORD wait = WaitForSingleObject(s_mutex, 0);
	BOOL released = ReleaseMutex(s_mutex);
	DWORD error = GetLastError();
	printf("another thread: wait %lu, release %d error %lu\n", wait, released, released ? 0 : error);
	return 0;
}

static DWORD WINAPI AddressWorker(LPVOID parameter)
{
	LONG zero = 0;
	(void)parameter;
	while (s_address == 0)
		WaitOnAddress(&s_address, &zero, sizeof(zero), INFINITE);
	SetEvent(s_done);
	return 0;
}

static void Locks(void)
{
	Run(SlimWorker);
	printf("slim lock: %d %d torn %d, try %d", s_first, s_second, s_torn, TryAcquireSRWLockExclusive(&s_srw));
	printf(" %d\n", TryAcquireSRWLockShared(&s_srw));
	ReleaseSRWLockExclusive(&s_srw);

	InitializeCriticalSection(&s_queueLock);
	Run(QueueWorker);
	EnterCriticalSection(&s_queueLock);
	BOOL woken = SleepConditionVariableCS(&s_notFull, &s_queueLock, 20);
	DWORD error = GetLastError();
	LeaveCriticalSection(&s_queueLock);
	printf("queue: produced %d consumed %lld, timed out %d error %lu\n", s_produced, s_consumed, !woken, error);

	Run(OnceWorker);
	BOOL pending = TRUE;
	PVOID context = NULL;
	InitOnceBeginInitialize(&s_once, INIT_ONCE_CHECK_ONLY, &pending, &context);
	printf("once: %ld time, pending %d context %p\n", s_initialized, pending, context);

	s_semaphore = CreateSemaphoreW(NULL, 2, 2, NULL);
	Run(SemaphoreWorker);
	LONG previous = -1;
	BOOL over = ReleaseSemaphore(s_semaphore, 1, &previous);
	error = GetLastError();
	printf("semaphore: never more than two inside %d, release past the maximum %d error %lu", s_most >= 1 && s_most <= 2, over, error);
	WaitForSingleObject(s_semaphore, 0);
	ReleaseSemaphore(s_semaphore, 1, &previous);
	WaitForSingleObject(s_semaphore, 0);
	WaitForSingleObject(s_semaphore, 0);
	printf(", previous %ld, wait when empty %lu\n", previous, WaitForSingleObject(s_semaphore, 0));
	CloseHandle(s_semaphore);

	s_mutex = CreateMutexW(NULL, TRUE, NULL);
	printf("mutex: again %lu\n", WaitForSingleObject(s_mutex, 0));
	HANDLE thread = CreateThread(NULL, 0, MutexWorker, NULL, 0, NULL);
	WaitForSingleObject(thread, INFINITE);
	CloseHandle(thread);
	BOOL once = ReleaseMutex(s_mutex);
	BOOL twice = ReleaseMutex(s_mutex);
	BOOL thrice = ReleaseMutex(s_mutex);
	error = GetLastError();
	printf("mutex: released %d %d %d error %lu\n", once, twice, thrice, error);
	thread = CreateThread(NULL, 0, MutexWorker, NULL, 0, NULL);
	WaitForSingleObject(thread, INFINITE);
	CloseHandle(thread);
	CloseHandle(s_mutex);

	HANDLE named = CreateEventW(NULL, TRUE, FALSE, L"alloy-test-event");
	DWORD firstError = GetLastError();
	HANDLE again = CreateEventW(NULL, TRUE, FALSE, L"alloy-test-event");
	DWORD secondError = GetLastError();
	HANDLE opened = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"alloy-test-event");
	HANDLE missing = OpenEventW(EVENT_ALL_ACCESS, FALSE, L"alloy-no-such-event");
	error = GetLastError();
	SetEvent(named);
	printf("names: %lu %lu, set through one and waited through the others %lu %lu, missing %d error %lu\n", firstError, secondError, WaitForSingleObject(again, 0), WaitForSingleObject(opened, 0), missing == NULL, error);
	CloseHandle(named);
	CloseHandle(again);
	printf("names: still set after two closes %lu\n", WaitForSingleObject(opened, 0));
	CloseHandle(opened);

	s_done = CreateEventW(NULL, TRUE, FALSE, NULL);
	thread = CreateThread(NULL, 0, AddressWorker, NULL, 0, NULL);
	LONG zero = 0;
	BOOL same = WaitOnAddress(&s_address, &zero, sizeof(zero), 20);
	error = GetLastError();
	InterlockedExchange(&s_address, 1);
	WakeByAddressAll((PVOID)&s_address);
	printf("address: timed out %d error %lu, woken %lu, changed %d\n", !same, error, WaitForSingleObject(s_done, 10000), WaitOnAddress(&s_address, &zero, sizeof(zero), 0));
	WaitForSingleObject(thread, INFINITE);
	CloseHandle(thread);

	HANDLE other = CreateEventW(NULL, TRUE, FALSE, NULL);
	ResetEvent(s_done);
	DWORD signalled = SignalObjectAndWait(s_done, other, 0, FALSE);
	printf("signal and wait: %lu %lu\n", signalled, WaitForSingleObject(s_done, 0));
	CloseHandle(other);

	HANDLE timer = CreateWaitableTimerW(NULL, TRUE, NULL);
	LARGE_INTEGER due, frequency, before, after;
	due.QuadPart = -300000;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&before);
	DWORD early = WaitForSingleObject(timer, 0);
	SetWaitableTimer(timer, &due, 0, NULL, NULL, FALSE);
	DWORD fired = WaitForSingleObject(timer, 10000);
	QueryPerformanceCounter(&after);
	LONGLONG elapsed = (after.QuadPart - before.QuadPart) * 1000 / frequency.QuadPart;
	printf("waitable timer: before %lu, fired %lu, no sooner than asked %d, cancel %d\n", early, fired, elapsed >= 25 && elapsed < 5000, CancelWaitableTimer(timer));
	CloseHandle(timer);
}

static void CALLBACK Work(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WORK work)
{
	(void)instance;
	(void)work;
	InterlockedIncrement((LONG*)context);
}

static void CALLBACK Simple(PTP_CALLBACK_INSTANCE instance, PVOID context)
{
	InterlockedIncrement(&s_calls);
	SetEventWhenCallbackReturns(instance, (HANDLE)context);
}

static DWORD WINAPI Routine(LPVOID context)
{
	InterlockedIncrement(&s_calls);
	SetEvent((HANDLE)context);
	return 0;
}

static void CALLBACK Tick(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_TIMER timer)
{
	(void)instance;
	(void)timer;
	if (InterlockedIncrement(&s_calls) == 3)
		SetEvent((HANDLE)context);
}

static void CALLBACK Waited(PTP_CALLBACK_INSTANCE instance, PVOID context, PTP_WAIT wait, TP_WAIT_RESULT result)
{
	(void)instance;
	(void)wait;
	s_calls = (LONG)result + 1000;
	SetEvent((HANDLE)context);
}

static void CALLBACK Registered(PVOID context, BOOLEAN timedOut)
{
	s_calls = timedOut ? 2000 : 3000;
	SetEvent((HANDLE)context);
}

static void Pool(void)
{
	LONG count = 0;
	PTP_WORK work = CreateThreadpoolWork(Work, &count, NULL);
	for (int i = 0; i < 100; i++)
		SubmitThreadpoolWork(work);
	WaitForThreadpoolWorkCallbacks(work, FALSE);
	CloseThreadpoolWork(work);
	printf("work: %ld callbacks\n", count);

	HANDLE done = CreateEventW(NULL, TRUE, FALSE, NULL);
	TrySubmitThreadpoolCallback(Simple, done, NULL);
	DWORD first = WaitForSingleObject(done, 10000);
	ResetEvent(done);
	QueueUserWorkItem(Routine, done, 0);
	DWORD second = WaitForSingleObject(done, 10000);
	printf("simple callbacks: %lu %lu, %ld calls\n", first, second, s_calls);

	s_calls = 0;
	ResetEvent(done);
	PTP_TIMER timer = CreateThreadpoolTimer(Tick, done, NULL);
	ULARGE_INTEGER due;
	FILETIME when;
	due.QuadPart = (ULONGLONG)-100000LL;
	when.dwLowDateTime = due.LowPart;
	when.dwHighDateTime = due.HighPart;
	SetThreadpoolTimer(timer, &when, 10, 0);
	BOOL set = IsThreadpoolTimerSet(timer);
	DWORD third = WaitForSingleObject(done, 10000);
	SetThreadpoolTimer(timer, NULL, 0, 0);
	WaitForThreadpoolTimerCallbacks(timer, TRUE);
	printf("timer: set %d, three periods %lu, set after cancelling %d\n", set, third, IsThreadpoolTimerSet(timer));
	CloseThreadpoolTimer(timer);

	HANDLE signal = CreateEventW(NULL, TRUE, FALSE, NULL);
	ResetEvent(done);
	PTP_WAIT wait = CreateThreadpoolWait(Waited, done, NULL);
	SetThreadpoolWait(wait, signal, NULL);
	SetEvent(signal);
	WaitForSingleObject(done, 10000);
	WaitForThreadpoolWaitCallbacks(wait, FALSE);
	LONG signalled = s_calls;
	ResetEvent(signal);
	ResetEvent(done);
	SetThreadpoolWait(wait, signal, &when);
	WaitForSingleObject(done, 10000);
	WaitForThreadpoolWaitCallbacks(wait, FALSE);
	printf("wait: signalled %ld, timed out %ld\n", signalled, s_calls);
	CloseThreadpoolWait(wait);

	HANDLE registered = NULL;
	ResetEvent(done);
	RegisterWaitForSingleObject(&registered, signal, Registered, done, INFINITE, WT_EXECUTEONLYONCE);
	SetEvent(signal);
	DWORD waited = WaitForSingleObject(done, 10000);
	BOOL unregistered = UnregisterWaitEx(registered, INVALID_HANDLE_VALUE);
	printf("registered wait: %lu, %ld, unregistered %d\n", waited, s_calls, unregistered != 0);

	HANDLE queued = NULL;
	ResetEvent(done);
	CreateTimerQueueTimer(&queued, NULL, Registered, done, 10, 0, WT_EXECUTEONLYONCE);
	waited = WaitForSingleObject(done, 10000);
	BOOL deleted = DeleteTimerQueueTimer(NULL, queued, INVALID_HANDLE_VALUE);
	printf("timer queue: %lu, %ld, deleted %d\n", waited, s_calls, deleted != 0);
	CloseHandle(signal);
	CloseHandle(done);
}

int main(void)
{
	Locks();
	Pool();
	return 0;
}
