// The C runtime's ground floor beyond the layer's: the rest of the heap calls and errno, one per thread
#include "host.h"
#include "crt.h"

static __declspec(thread) int t_errno;
static __declspec(thread) unsigned long t_doserrno;

PHXAPI int* _errno(void)
{
	return &t_errno;
}

PHXAPI unsigned long* __doserrno(void)
{
	return &t_doserrno;
}

PHXAPI void* realloc(void* block, size_t size)
{
	if (block == NULL)
		return malloc(size);
	if (size == 0)
	{
		free(block);
		return NULL;
	}
	void* moved = HeapReAlloc(GetProcessHeap(), 0, block, size);
	if (moved == NULL)
		errno = ENOMEM;
	return moved;
}

PHXAPI size_t _msize(void* block)
{
	return HeapSize(GetProcessHeap(), 0, block);
}

PHXAPI void* _recalloc(void* block, size_t count, size_t size)
{
	size_t old = block != NULL ? _msize(block) : 0;
	size_t total = count * size;
	if (size != 0 && total / size != count)
		return NULL;
	BYTE* moved = (BYTE*)realloc(block, total);
	if (moved != NULL && total > old)
		memset(moved + old, 0, total - old);
	return moved;
}
