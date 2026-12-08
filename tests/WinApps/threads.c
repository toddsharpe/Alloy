// Threads and thread-local storage: each thread gets its own copy of __declspec(thread) data with its initial value, Tls and Fls slots, a critical section and events
#include <windows.h>
#include <stdio.h>

#define Threads 4
#define Rounds 20000

static __declspec(thread) int t_value = 100;
static __declspec(thread) char t_name[16] = "initial";
static CRITICAL_SECTION s_lock;
static LONG s_interlocked;
static int s_guarded;
static DWORD s_tlsSlot;
static HANDLE s_start;
static int s_results[Threads];

static DWORD WINAPI Worker(LPVOID parameter)
{
	int index = (int)(INT_PTR)parameter;
	WaitForSingleObject(s_start, INFINITE);
	int initial = t_value;
	t_value += index;
	TlsSetValue(s_tlsSlot, (LPVOID)(INT_PTR)(index + 1));
	for (int i = 0; i < Rounds; i++)
	{
		InterlockedIncrement(&s_interlocked);
		EnterCriticalSection(&s_lock);
		s_guarded++;
		LeaveCriticalSection(&s_lock);
	}
	s_results[index] = initial == 100 && t_value == 100 + index && t_name[0] == 'i' && (int)(INT_PTR)TlsGetValue(s_tlsSlot) == index + 1;
	return (DWORD)(index * 10);
}

int main(void)
{
	HANDLE threads[Threads];
	InitializeCriticalSection(&s_lock);
	s_tlsSlot = TlsAlloc();
	s_start = CreateEventW(NULL, TRUE, FALSE, NULL);
	t_value = 5;
	for (int i = 0; i < Threads; i++)
		threads[i] = CreateThread(NULL, 0, Worker, (LPVOID)(INT_PTR)i, 0, NULL);
	SetEvent(s_start);
	DWORD wait = WaitForMultipleObjects(Threads, threads, TRUE, 30000);
	printf("wait %lu\n", wait);
	for (int i = 0; i < Threads; i++)
	{
		DWORD code = 0;
		GetExitCodeThread(threads[i], &code);
		printf("thread %d: tls %s, exit code %lu\n", i, s_results[i] ? "ok" : "WRONG", code);
		CloseHandle(threads[i]);
	}
	printf("interlocked %ld, guarded %d, main thread value %d\n", s_interlocked, s_guarded, t_value);
	DeleteCriticalSection(&s_lock);
	return 0;
}
