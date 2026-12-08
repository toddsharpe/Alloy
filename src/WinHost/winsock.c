// Winsock's own start and end, and no sockets yet: a program that loads ws2_32 as it starts (Go's runtime and its file package both do) finds the library there, and one that asks for a socket is told the network is down
#include "host.h"
#include "crt.h"

#define WSAEFAULT 10014
#define WSAENETDOWN 10050
#define WSAVERNOTSUPPORTED 10092
#define INVALID_SOCKET (~(SOCKET)0)
#define SOCKET_ERROR (-1)

typedef ULONG_PTR SOCKET;

BOOL GetComputerNameW(wchar_t* buffer, DWORD* size);

typedef struct
{
	WORD wVersion;
	WORD wHighVersion;
	USHORT iMaxSockets;
	USHORT iMaxUdpDg;
	char* lpVendorInfo;
	char szDescription[257];
	char szSystemStatus[129];
} WSADATA;

// The ordinals ws2_32.dll and wsock32.dll have kept since Winsock 1.1, by which an import library binds these functions
const char* PhxWinsockOrdinalName(DWORD ordinal)
{
	static const struct { WORD Ordinal; const char* Name; } names[] =
	{
		{ 1, "accept" }, { 2, "bind" }, { 3, "closesocket" }, { 4, "connect" }, { 5, "getpeername" }, { 6, "getsockname" },
		{ 7, "getsockopt" }, { 8, "htonl" }, { 9, "htons" }, { 10, "ioctlsocket" }, { 11, "inet_addr" }, { 12, "inet_ntoa" },
		{ 13, "listen" }, { 14, "ntohl" }, { 15, "ntohs" }, { 16, "recv" }, { 17, "recvfrom" }, { 18, "select" },
		{ 19, "send" }, { 20, "sendto" }, { 21, "setsockopt" }, { 22, "shutdown" }, { 23, "socket" }, { 51, "gethostbyaddr" },
		{ 52, "gethostbyname" }, { 53, "getprotobyname" }, { 54, "getprotobynumber" }, { 55, "getservbyname" }, { 56, "getservbyport" }, { 57, "gethostname" },
		{ 101, "WSAAsyncSelect" }, { 102, "WSAAsyncGetHostByAddr" }, { 103, "WSAAsyncGetHostByName" }, { 104, "WSAAsyncGetProtoByNumber" }, { 105, "WSAAsyncGetProtoByName" }, { 106, "WSAAsyncGetServByPort" },
		{ 107, "WSAAsyncGetServByName" }, { 108, "WSACancelAsyncRequest" }, { 109, "WSASetBlockingHook" }, { 110, "WSAUnhookBlockingHook" }, { 111, "WSAGetLastError" }, { 112, "WSASetLastError" },
		{ 113, "WSACancelBlockingCall" }, { 114, "WSAIsBlocking" }, { 115, "WSAStartup" }, { 116, "WSACleanup" }, { 151, "__WSAFDIsSet" },
	};
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
	{
		if (names[i].Ordinal == ordinal)
			return names[i].Name;
	}
	return NULL;
}

PHXAPI int WSAStartup(WORD version, WSADATA* data)
{
	if ((version & 0xFF) < 1)
		return WSAVERNOTSUPPORTED;
	memset(data, 0, sizeof(WSADATA));
	data->wVersion = (version & 0xFF) >= 2 ? 0x0202 : version;
	data->wHighVersion = 0x0202;
	strcpy(data->szDescription, "WinSock 2.0");
	strcpy(data->szSystemStatus, "Running");
	return 0;
}

PHXAPI int WSACleanup(void)
{
	return 0;
}

PHXAPI int WSAGetLastError(void)
{
	return (int)GetLastError();
}

PHXAPI void WSASetLastError(int error)
{
	SetLastError((DWORD)error);
}

PHXAPI int WSAEnumProtocolsW(int* protocols, PVOID buffer, DWORD* length)
{
	(void)protocols;
	(void)buffer;
	(void)length;
	SetLastError(WSAENETDOWN);
	return SOCKET_ERROR;
}

PHXAPI SOCKET WSASocketW(int family, int type, int protocol, PVOID info, DWORD group, DWORD flags)
{
	(void)family;
	(void)type;
	(void)protocol;
	(void)info;
	(void)group;
	(void)flags;
	SetLastError(WSAENETDOWN);
	return INVALID_SOCKET;
}

PHXAPI SOCKET socket(int family, int type, int protocol)
{
	return WSASocketW(family, type, protocol, NULL, 0, 0);
}

PHXAPI int closesocket(SOCKET socket)
{
	return CloseHandle((HANDLE)socket) ? 0 : SOCKET_ERROR;
}

// A socket's finished I/O is asked about as a file's is
PHXAPI BOOL WSAGetOverlappedResult(SOCKET socket, OVERLAPPED* overlapped, DWORD* bytes, BOOL wait, DWORD* flags)
{
	if (flags != NULL)
		*flags = 0;
	return GetOverlappedResultEx((HANDLE)socket, overlapped, bytes, wait ? INFINITE : 0, FALSE);
}

// The machine's name as Winsock gives it, which here is the computer's: enough for hostname.exe, and it needs no network
PHXAPI int GetHostNameW(wchar_t* name, int size)
{
	DWORD length = size > 0 ? (DWORD)size : 0;
	if (name == NULL || !GetComputerNameW(name, &length))
	{
		WSASetLastError(WSAEFAULT);
		return SOCKET_ERROR;
	}
	return 0;
}

PHXAPI int gethostname(char* name, int size)
{
	wchar_t wide[256];
	if (name == NULL || GetHostNameW(wide, 256) != 0 || WideCharToMultiByte(0, 0, wide, -1, name, size, NULL, NULL) == 0)
	{
		WSASetLastError(WSAEFAULT);
		return SOCKET_ERROR;
	}
	return 0;
}

// The system's text for a Winsock error (mswsock), in a block LocalFree lets go, or NULL when it has none
PHXAPI wchar_t* GetSocketErrorMessageW(int error)
{
	wchar_t* text = NULL;
	return FormatMessageW(0x100 | 0x200 | 0x1000, NULL, (DWORD)error, 0, (wchar_t*)&text, 0, NULL) != 0 ? text : NULL;
}
