// Named pipes within one process: the kernel's pipes run one way, so a pipe that goes both ways is two of them behind one handle, and the name is where the client's end waits for CreateFile to take it
#include "host.h"
#include "crt.h"

#define ERROR_FILE_NOT_FOUND 2
#define ERROR_PIPE_BUSY 231
#define ERROR_PIPE_CONNECTED 535
#define ERROR_IO_PENDING 997
#define FILE_FLAG_OVERLAPPED 0x40000000
#define PIPE_ACCESS_INBOUND 1
#define PIPE_ACCESS_OUTBOUND 2
#define PhxMaxDuplex 32
#define PhxMaxNamedPipes 16

typedef struct
{
	wchar_t Name[96];
	HANDLE Server;
	HANDLE ClientRead;
	HANDLE ClientWrite;
	BOOL Connected;
	OVERLAPPED* Connecting;
} PhxNamedPipe;

static CRITICAL_SECTION s_pipeLock;
static PhxNamedPipe s_namedPipes[PhxMaxNamedPipes];
static struct { HANDLE Read; HANDLE Write; } s_duplex[PhxMaxDuplex];
static LONG s_duplexCount;

void PhxInitializePipes(void)
{
	InitializeCriticalSection(&s_pipeLock);
}

// The handle a write through this one goes to: its own, unless it is the reading half of a two-way pipe
HANDLE PhxPipeWriteSide(HANDLE handle)
{
	if (s_duplexCount == 0)
		return handle;
	HANDLE write = handle;
	EnterCriticalSection(&s_pipeLock);
	for (int i = 0; i < PhxMaxDuplex; i++)
	{
		if (s_duplex[i].Read == handle)
		{
			write = s_duplex[i].Write;
			break;
		}
	}
	LeaveCriticalSection(&s_pipeLock);
	return write;
}

// Called with the lock held
static void PhxPairDuplex(HANDLE read, HANDLE write)
{
	for (int i = 0; i < PhxMaxDuplex; i++)
	{
		if (s_duplex[i].Read == NULL)
		{
			s_duplex[i].Read = read;
			s_duplex[i].Write = write;
			s_duplexCount++;
			return;
		}
	}
}

// The part of a pipe's name after \\.\pipe\, or NULL when the name is not a pipe's
const wchar_t* PhxPipeName(const wchar_t* name)
{
	if (name == NULL || name[0] != '\\' || name[1] != '\\' || (name[2] != '.' && name[2] != '?') || name[3] != '\\' || _wcsnicmp(name + 4, L"pipe\\", 5) != 0 || name[9] == 0)
		return NULL;
	return name + 9;
}

PHXAPI HANDLE CreateNamedPipeW(const wchar_t* name, DWORD openMode, DWORD pipeMode, DWORD maxInstances, DWORD outSize, DWORD inSize, DWORD timeout, PVOID attributes)
{
	(void)pipeMode;
	(void)maxInstances;
	(void)outSize;
	(void)inSize;
	(void)timeout;
	(void)attributes;
	const wchar_t* pipeName = PhxPipeName(name);
	BOOL inbound = (openMode & PIPE_ACCESS_INBOUND) != 0;
	BOOL outbound = (openMode & PIPE_ACCESS_OUTBOUND) != 0;
	HANDLE toServer[2] = { NULL, NULL };
	HANDLE toClient[2] = { NULL, NULL };
	if (pipeName == NULL || wcslen(pipeName) >= 96 || (!inbound && !outbound))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return INVALID_HANDLE_VALUE;
	}
	EnterCriticalSection(&s_pipeLock);
	PhxNamedPipe* pipe = NULL;
	BOOL taken = FALSE;
	for (int i = 0; i < PhxMaxNamedPipes; i++)
	{
		if (s_namedPipes[i].Server == NULL && pipe == NULL)
			pipe = &s_namedPipes[i];
		else if (s_namedPipes[i].Server != NULL && _wcsicmp(s_namedPipes[i].Name, pipeName) == 0)
			taken = TRUE;
	}
	HANDLE server = INVALID_HANDLE_VALUE;
	if (taken || pipe == NULL || (inbound && !CreatePipe(&toServer[0], &toServer[1], NULL, 0)) || (outbound && !CreatePipe(&toClient[0], &toClient[1], NULL, 0)))
	{
		if (toServer[0] != NULL)
		{
			PhxBaseCloseHandle(toServer[0]);
			PhxBaseCloseHandle(toServer[1]);
		}
		SetLastError(taken ? ERROR_PIPE_BUSY : ERROR_NOT_ENOUGH_MEMORY);
	}
	else
	{
		server = inbound ? toServer[0] : toClient[1];
		if (inbound && outbound)
			PhxPairDuplex(server, toClient[1]);
		memset(pipe, 0, sizeof(PhxNamedPipe));
		PhxWideCopy(pipe->Name, pipeName, 96);
		pipe->Server = server;
		pipe->ClientRead = toClient[0];
		pipe->ClientWrite = toServer[1];
		if ((openMode & FILE_FLAG_OVERLAPPED) != 0)
			PhxMarkAsync(server);
	}
	LeaveCriticalSection(&s_pipeLock);
	return server;
}

PHXAPI HANDLE CreateNamedPipeA(const char* name, DWORD openMode, DWORD pipeMode, DWORD maxInstances, DWORD outSize, DWORD inSize, DWORD timeout, PVOID attributes)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	HANDLE pipe = CreateNamedPipeW(wide, openMode, pipeMode, maxInstances, outSize, inSize, timeout, attributes);
	free(wide);
	return pipe;
}

// CreateFile on a pipe's name takes the client's end, once; a server waiting in ConnectNamedPipe hears of it
HANDLE PhxOpenNamedPipe(const wchar_t* pipeName, DWORD flags)
{
	HANDLE client = INVALID_HANDLE_VALUE;
	OVERLAPPED* connecting = NULL;
	DWORD error = ERROR_FILE_NOT_FOUND;
	EnterCriticalSection(&s_pipeLock);
	for (int i = 0; i < PhxMaxNamedPipes; i++)
	{
		PhxNamedPipe* pipe = &s_namedPipes[i];
		if (pipe->Server == NULL || _wcsicmp(pipe->Name, pipeName) != 0)
			continue;
		if (pipe->Connected)
		{
			error = ERROR_PIPE_BUSY;
			break;
		}
		client = pipe->ClientRead != NULL ? pipe->ClientRead : pipe->ClientWrite;
		if (pipe->ClientRead != NULL && pipe->ClientWrite != NULL)
			PhxPairDuplex(pipe->ClientRead, pipe->ClientWrite);
		pipe->ClientRead = NULL;
		pipe->ClientWrite = NULL;
		pipe->Connected = TRUE;
		connecting = pipe->Connecting;
		pipe->Connecting = NULL;
		break;
	}
	LeaveCriticalSection(&s_pipeLock);
	if (client == INVALID_HANDLE_VALUE)
	{
		SetLastError(error);
		return client;
	}
	if ((flags & FILE_FLAG_OVERLAPPED) != 0)
		PhxMarkAsync(client);
	if (connecting != NULL)
	{
		HANDLE event = connecting->hEvent;
		connecting->InternalHigh = 0;
		connecting->Internal = 0;
		WakeByAddressAll(&connecting->Internal);
		if (event != NULL)
			SetEvent(event);
	}
	SetLastError(ERROR_SUCCESS);
	return client;
}

// Waits for the client, which may already be there; with an OVERLAPPED the wait is left pending for PhxOpenNamedPipe to finish
PHXAPI BOOL ConnectNamedPipe(HANDLE server, OVERLAPPED* overlapped)
{
	for (;;)
	{
		DWORD error = ERROR_INVALID_HANDLE;
		EnterCriticalSection(&s_pipeLock);
		for (int i = 0; i < PhxMaxNamedPipes; i++)
		{
			PhxNamedPipe* pipe = &s_namedPipes[i];
			if (pipe->Server != server)
				continue;
			error = pipe->Connected ? ERROR_PIPE_CONNECTED : ERROR_IO_PENDING;
			if (!pipe->Connected && overlapped != NULL)
			{
				overlapped->Internal = STATUS_PENDING;
				pipe->Connecting = overlapped;
			}
			break;
		}
		LeaveCriticalSection(&s_pipeLock);
		if (error != ERROR_IO_PENDING || overlapped != NULL)
		{
			SetLastError(error);
			return FALSE;
		}
		Sleep(1);
	}
}

PHXAPI BOOL DisconnectNamedPipe(HANDLE server)
{
	(void)server;
	return TRUE;
}

PHXAPI BOOL WaitNamedPipeW(const wchar_t* name, DWORD timeout)
{
	(void)timeout;
	const wchar_t* pipeName = PhxPipeName(name);
	BOOL waiting = FALSE;
	EnterCriticalSection(&s_pipeLock);
	for (int i = 0; i < PhxMaxNamedPipes && pipeName != NULL && !waiting; i++)
		waiting = s_namedPipes[i].Server != NULL && !s_namedPipes[i].Connected && _wcsicmp(s_namedPipes[i].Name, pipeName) == 0;
	LeaveCriticalSection(&s_pipeLock);
	if (!waiting)
		SetLastError(ERROR_FILE_NOT_FOUND);
	return waiting;
}

// A closing handle takes with it the writing half it stands for, and a server's name with the client's end nobody took
void PhxPipeHandleClosing(HANDLE handle)
{
	HANDLE also[3] = { NULL, NULL, NULL };
	EnterCriticalSection(&s_pipeLock);
	for (int i = 0; i < PhxMaxDuplex && s_duplexCount != 0; i++)
	{
		if (s_duplex[i].Read == handle)
		{
			also[0] = s_duplex[i].Write;
			s_duplex[i].Read = NULL;
			s_duplex[i].Write = NULL;
			s_duplexCount--;
			break;
		}
	}
	for (int i = 0; i < PhxMaxNamedPipes; i++)
	{
		if (s_namedPipes[i].Server == handle && handle != NULL)
		{
			also[1] = s_namedPipes[i].ClientRead;
			also[2] = s_namedPipes[i].ClientWrite;
			memset(&s_namedPipes[i], 0, sizeof(PhxNamedPipe));
			break;
		}
	}
	LeaveCriticalSection(&s_pipeLock);
	for (int i = 0; i < 3; i++)
	{
		if (also[i] != NULL)
			PhxBaseCloseHandle(also[i]);
	}
}
