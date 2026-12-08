// Structured exceptions: faults reach __except filters, __finally blocks run on the way out, RaiseException carries its arguments, vectored handlers come first, and longjmp unwinds
#include <windows.h>
#include <stdio.h>
#include <setjmp.h>

static jmp_buf s_jump;
static int s_vectored;

static LONG CALLBACK Vectored(EXCEPTION_POINTERS* pointers)
{
	if (pointers->ExceptionRecord->ExceptionCode == 0xE0000001)
		s_vectored++;
	return EXCEPTION_CONTINUE_SEARCH;
}

static int Filter(DWORD code, EXCEPTION_POINTERS* pointers)
{
	printf("filter: code %08lX, %lu parameters, first %llu\n", code, pointers->ExceptionRecord->NumberParameters, pointers->ExceptionRecord->NumberParameters != 0 ? (unsigned long long)pointers->ExceptionRecord->ExceptionInformation[0] : 0ull);
	return EXCEPTION_EXECUTE_HANDLER;
}

static void Fault(volatile int* address)
{
	__try
	{
		*address = 1;
	}
	__finally
	{
		printf("finally: abnormal %d\n", AbnormalTermination());
	}
}

static void Deep(int depth)
{
	volatile char pad[64];
	pad[0] = (char)depth;
	if (depth == 0)
		longjmp(s_jump, 42);
	__try
	{
		Deep(depth - 1);
	}
	__finally
	{
		if (depth == 3)
			printf("finally during longjmp at depth %d\n", depth);
	}
}

int main(void)
{
	__try
	{
		Fault(NULL);
		printf("not reached\n");
	}
	__except (Filter(GetExceptionCode(), GetExceptionInformation()))
	{
		printf("except: access violation handled\n");
	}

	PVOID handler = AddVectoredExceptionHandler(1, Vectored);
	ULONG_PTR arguments[2] = { 11, 22 };
	__try
	{
		RaiseException(0xE0000001, 0, 2, arguments);
		printf("not reached\n");
	}
	__except (Filter(GetExceptionCode(), GetExceptionInformation()))
	{
		printf("except: raised, vectored saw %d\n", s_vectored);
	}
	RemoveVectoredExceptionHandler(handler);

	__try
	{
		__try
		{
			RaiseException(0xE0000002, 0, 0, NULL);
		}
		__except (GetExceptionCode() == 0xE0000003 ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
		{
			printf("wrong handler\n");
		}
	}
	__except (EXCEPTION_EXECUTE_HANDLER)
	{
		printf("except: outer handler took %08lX\n", GetExceptionCode());
	}

	__try
	{
		RaiseException(0xE0000004, 0, 0, NULL);
		printf("continued after a continuable exception\n");
	}
	__except (GetExceptionCode() == 0xE0000004 ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH)
	{
		printf("not reached\n");
	}

	int value = setjmp(s_jump);
	if (value == 0)
		Deep(5);
	else
		printf("longjmp returned %d\n", value);

	__try
	{
		volatile int zero = 0;
		printf("%d\n", 10 / zero);
	}
	__except (GetExceptionCode() == EXCEPTION_INT_DIVIDE_BY_ZERO ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
	{
		printf("except: divide by zero\n");
	}
	printf("done\n");
	return 0;
}
