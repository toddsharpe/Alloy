// Completion ports, which the kernel does not have: a port is a queue in the host behind a handle that is a kernel event standing in, a file joins one by a note beside its handle, and what io.c finishes on that file is posted there
#include "host.h"
#include "crt.h"

#define ERROR_ABANDONED_WAIT_0 735
#define FILE_SKIP_COMPLETION_PORT_ON_SUCCESS 1
#define PhxMaxPorts 16
#define PhxMaxJoined 256

typedef struct
{
	ULONG_PTR lpCompletionKey;
	OVERLAPPED* lpOverlapped;
	ULONG_PTR Internal;
	DWORD dwNumberOfBytesTransferred;
} OVERLAPPED_ENTRY;

typedef struct PhxPacket
{
	struct PhxPacket* Next;
	ULONG_PTR Key;
	OVERLAPPED* Overlapped;
	NTSTATUS Status;
	DWORD Bytes;
} PhxPacket;

typedef struct
{
	HANDLE Handle;
	PhxPacket* First;
	PhxPacket* Last;
	CONDITION_VARIABLE Ready;
} PhxPort;

static CRITICAL_SECTION s_portLock;
static PhxPort s_ports[PhxMaxPorts];
static struct { HANDLE File; HANDLE Port; ULONG_PTR Key; DWORD Modes; } s_joined[PhxMaxJoined];
static volatile LONG s_joinedCount;

void PhxInitializePorts(void)
{
	InitializeCriticalSection(&s_portLock);
}

// Called with the lock held
static PhxPort* PhxFindPort(HANDLE handle)
{
	for (int i = 0; i < PhxMaxPorts && handle != NULL; i++)
	{
		if (s_ports[i].Handle == handle)
			return &s_ports[i];
	}
	return NULL;
}

// Makes a port, or with a file joins it to one under a key: Windows lets a file join once, and only one opened for overlapped I/O
PHXAPI HANDLE CreateIoCompletionPort(HANDLE file, HANDLE existing, ULONG_PTR key, DWORD threads)
{
	(void)threads;
	DWORD error = ERROR_SUCCESS;
	HANDLE made = NULL;
	if (file != INVALID_HANDLE_VALUE && !PhxIsAsync(file))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return NULL;
	}
	EnterCriticalSection(&s_portLock);
	PhxPort* port = PhxFindPort(existing);
	if (existing == NULL)
	{
		for (int i = 0; i < PhxMaxPorts && port == NULL; i++)
		{
			if (s_ports[i].Handle == NULL)
				port = &s_ports[i];
		}
		made = port != NULL ? PhxBaseCreateEventW(NULL, TRUE, FALSE, NULL) : NULL;
		if (made == NULL)
			error = ERROR_NOT_ENOUGH_MEMORY;
	}
	else if (port == NULL)
	{
		error = ERROR_INVALID_HANDLE;
	}
	int slot = -1;
	for (int i = 0; i < PhxMaxJoined && error == ERROR_SUCCESS && file != INVALID_HANDLE_VALUE; i++)
	{
		if (s_joined[i].File == file)
			error = ERROR_INVALID_PARAMETER;
		else if (s_joined[i].File == NULL && slot < 0)
			slot = i;
	}
	if (error == ERROR_SUCCESS && file != INVALID_HANDLE_VALUE && slot < 0)
		error = ERROR_NOT_ENOUGH_MEMORY;
	HANDLE result = NULL;
	if (error == ERROR_SUCCESS)
	{
		if (made != NULL)
		{
			port->Handle = made;
			port->First = NULL;
			port->Last = NULL;
		}
		if (slot >= 0)
		{
			s_joined[slot].File = file;
			s_joined[slot].Port = port->Handle;
			s_joined[slot].Key = key;
			s_joined[slot].Modes = 0;
			s_joinedCount++;
		}
		result = port->Handle;
	}
	LeaveCriticalSection(&s_portLock);
	if (error != ERROR_SUCCESS)
	{
		if (made != NULL)
			PhxBaseCloseHandle(made);
		SetLastError(error);
	}
	return result;
}

static BOOL PhxPostPacket(HANDLE handle, DWORD bytes, ULONG_PTR key, OVERLAPPED* overlapped, NTSTATUS status)
{
	PhxPacket* packet = (PhxPacket*)calloc(1, sizeof(PhxPacket));
	packet->Key = key;
	packet->Overlapped = overlapped;
	packet->Status = status;
	packet->Bytes = bytes;
	EnterCriticalSection(&s_portLock);
	PhxPort* port = PhxFindPort(handle);
	if (port != NULL)
	{
		if (port->Last != NULL)
			port->Last->Next = packet;
		else
			port->First = packet;
		port->Last = packet;
		WakeConditionVariable(&port->Ready);
	}
	LeaveCriticalSection(&s_portLock);
	if (port == NULL)
	{
		free(packet);
		SetLastError(ERROR_INVALID_HANDLE);
	}
	return port != NULL;
}

PHXAPI BOOL PostQueuedCompletionStatus(HANDLE port, DWORD bytes, ULONG_PTR key, OVERLAPPED* overlapped)
{
	return PhxPostPacket(port, bytes, key, overlapped, STATUS_SUCCESS);
}

// What io.c finished on a file goes to the port the file joined, unless it finished at once and the file asked not to be told of those
void PhxPostCompletion(HANDLE file, OVERLAPPED* overlapped, DWORD bytes, BOOL atOnce)
{
	if (s_joinedCount == 0)
		return;
	HANDLE port = NULL;
	ULONG_PTR key = 0;
	EnterCriticalSection(&s_portLock);
	for (int i = 0; i < PhxMaxJoined; i++)
	{
		if (s_joined[i].File == file)
		{
			if (!atOnce || (s_joined[i].Modes & FILE_SKIP_COMPLETION_PORT_ON_SUCCESS) == 0)
				port = s_joined[i].Port;
			key = s_joined[i].Key;
			break;
		}
	}
	LeaveCriticalSection(&s_portLock);
	if (port != NULL)
		PhxPostPacket(port, bytes, key, overlapped, (NTSTATUS)overlapped->Internal);
}

PHXAPI BOOL SetFileCompletionNotificationModes(HANDLE file, BYTE modes)
{
	EnterCriticalSection(&s_portLock);
	for (int i = 0; i < PhxMaxJoined; i++)
	{
		if (s_joined[i].File == file)
		{
			s_joined[i].Modes = modes;
			break;
		}
	}
	LeaveCriticalSection(&s_portLock);
	return TRUE;
}

// Takes up to count packets, waiting for the first; none, with the error set, when the time runs out or the port is closed
static ULONG PhxTakePackets(HANDLE handle, PhxPacket* packets, ULONG count, DWORD milliseconds)
{
	ULONG taken = 0;
	DWORD error = ERROR_SUCCESS;
	BOOL waited = FALSE;
	ULONGLONG deadline = milliseconds == INFINITE ? 0 : GetTickCount64() + milliseconds;
	EnterCriticalSection(&s_portLock);
	while (taken == 0 && error == ERROR_SUCCESS)
	{
		PhxPort* port = PhxFindPort(handle);
		if (port == NULL)
		{
			error = waited ? ERROR_ABANDONED_WAIT_0 : ERROR_INVALID_HANDLE;
			break;
		}
		while (port->First != NULL && taken < count)
		{
			PhxPacket* packet = port->First;
			port->First = packet->Next;
			if (port->First == NULL)
				port->Last = NULL;
			packets[taken++] = *packet;
			free(packet);
		}
		if (taken != 0)
			break;
		ULONGLONG now = milliseconds == INFINITE ? 0 : GetTickCount64();
		if (milliseconds != INFINITE && now >= deadline)
		{
			error = WAIT_TIMEOUT;
			break;
		}
		waited = TRUE;
		SleepConditionVariableCS(&port->Ready, &s_portLock, milliseconds == INFINITE ? INFINITE : (DWORD)(deadline - now));
	}
	LeaveCriticalSection(&s_portLock);
	if (taken == 0)
		SetLastError(error);
	return taken;
}

// One packet; FALSE with the OVERLAPPED given back means the I/O it stands for failed, FALSE without one that nothing came
PHXAPI BOOL GetQueuedCompletionStatus(HANDLE port, DWORD* bytes, ULONG_PTR* key, OVERLAPPED** overlapped, DWORD milliseconds)
{
	PhxPacket packet;
	*overlapped = NULL;
	if (PhxTakePackets(port, &packet, 1, milliseconds) == 0)
		return FALSE;
	*bytes = packet.Bytes;
	*key = packet.Key;
	*overlapped = packet.Overlapped;
	DWORD error = RtlNtStatusToDosError(packet.Status);
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

PHXAPI BOOL GetQueuedCompletionStatusEx(HANDLE port, OVERLAPPED_ENTRY* entries, ULONG count, ULONG* removed, DWORD milliseconds, BOOL alertable)
{
	(void)alertable;
	PhxPacket stack[16];
	PhxPacket* packets = count <= 16 ? stack : (PhxPacket*)malloc((size_t)count * sizeof(PhxPacket));
	ULONG taken = PhxTakePackets(port, packets, count, milliseconds);
	DWORD error = GetLastError();
	for (ULONG i = 0; i < taken; i++)
	{
		entries[i].lpCompletionKey = packets[i].Key;
		entries[i].lpOverlapped = packets[i].Overlapped;
		entries[i].Internal = (ULONG_PTR)(DWORD)packets[i].Status;
		entries[i].dwNumberOfBytesTransferred = packets[i].Bytes;
	}
	if (packets != stack)
		free(packets);
	*removed = taken;
	if (taken == 0)
		SetLastError(error);
	return taken != 0;
}

// A closing file leaves its port; a closing port drops what nobody took and lets go of whoever waits on it
void PhxPortHandleClosing(HANDLE handle)
{
	PhxPacket* dropped = NULL;
	EnterCriticalSection(&s_portLock);
	for (int i = 0; i < PhxMaxJoined && s_joinedCount != 0; i++)
	{
		if (s_joined[i].File == handle && handle != NULL)
		{
			s_joined[i].File = NULL;
			s_joinedCount--;
			break;
		}
	}
	PhxPort* port = PhxFindPort(handle);
	if (port != NULL)
	{
		dropped = port->First;
		port->First = NULL;
		port->Last = NULL;
		port->Handle = NULL;
		WakeAllConditionVariable(&port->Ready);
	}
	LeaveCriticalSection(&s_portLock);
	while (dropped != NULL)
	{
		PhxPacket* next = dropped->Next;
		free(dropped);
		dropped = next;
	}
}
