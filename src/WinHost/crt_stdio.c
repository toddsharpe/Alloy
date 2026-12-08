// The C runtime's streams and file descriptors for programs: FILE over Win32 handles with buffering, text mode's line ends, the standard three, and the low-level calls beneath
#include "host.h"
#include "crt.h"

#define PhxStreamCanRead 0x1
#define PhxStreamCanWrite 0x2
#define PhxStreamText 0x8
#define PhxStreamEof 0x10
#define PhxStreamError 0x20
#define PhxStreamUnbuffered 0x40
#define PhxStreamLine 0x80
#define PhxStreamOwnsBuffer 0x100
#define PhxStreamOpen 0x200
#define PhxStreamDevice 0x400
#define PhxStreamWriting 0x800
#define PhxStreamStatic 0x1000
#define PhxBufferSize 4096
#define PhxMaxStreams 512
#define PhxMaxDescriptors 512
#define PhxDescriptorOpen 1
#define PhxDescriptorText 2
#define PhxDescriptorAppend 4

#define GENERIC_READ 0x80000000
#define GENERIC_WRITE 0x40000000
#define FILE_APPEND_DATA 0x4
#define CREATE_NEW 1
#define CREATE_ALWAYS 2
#define OPEN_EXISTING 3
#define OPEN_ALWAYS 4
#define TRUNCATE_EXISTING 5
#define EOF (-1)
#define WEOF ((wint_t)0xFFFF)
#define _IOLBF 0x40
#define _IONBF 0x4
#define _O_WRONLY 0x1
#define _O_RDWR 0x2
#define _O_APPEND 0x8
#define _O_CREAT 0x100
#define _O_TRUNC 0x200
#define _O_EXCL 0x400
#define _O_TEXT 0x4000
#define _O_BINARY 0x8000

HANDLE CreateFileW(const wchar_t* name, DWORD access, DWORD share, PVOID security, DWORD disposition, DWORD flags, HANDLE template);
BOOL SetFilePointerEx(HANDLE file, LONGLONG distance, LONGLONG* position, DWORD method);
BOOL GetFileSizeEx(HANDLE file, LONGLONG* size);
BOOL DeleteFileW(const wchar_t* name);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);

struct PhxStream
{
	DWORD Flags;
	int Descriptor;
	BYTE* Buffer;
	size_t Capacity;
	size_t Count;
	size_t Position;
	BYTE Pushed[4];
	int PushedCount;
	char* SharedBase;
	char* SharedNext;
	int SharedCount;
	CRITICAL_SECTION Lock;
};

typedef struct { HANDLE Handle; DWORD Flags; } PhxDescriptor;

static FILE s_standard[3];
static FILE* s_streams[PhxMaxStreams];
static PhxDescriptor s_descriptors[PhxMaxDescriptors];
static CRITICAL_SECTION s_tableLock;
static int s_defaultMode = _O_TEXT;
static int s_commitMode;

static HANDLE PhxDescriptorHandle(int descriptor)
{
	if (descriptor < 0 || descriptor >= PhxMaxDescriptors || (s_descriptors[descriptor].Flags & PhxDescriptorOpen) == 0)
		return INVALID_HANDLE_VALUE;
	return descriptor < 3 ? GetStdHandle((DWORD)(-10 - descriptor)) : s_descriptors[descriptor].Handle;
}

static int PhxAllocateDescriptor(HANDLE handle, DWORD flags)
{
	EnterCriticalSection(&s_tableLock);
	int descriptor = -1;
	for (int i = 3; i < PhxMaxDescriptors && descriptor < 0; i++)
	{
		if ((s_descriptors[i].Flags & PhxDescriptorOpen) == 0)
			descriptor = i;
	}
	if (descriptor >= 0)
	{
		s_descriptors[descriptor].Handle = handle;
		s_descriptors[descriptor].Flags = flags | PhxDescriptorOpen;
	}
	LeaveCriticalSection(&s_tableLock);
	if (descriptor < 0)
		errno = EMFILE;
	return descriptor;
}

// Standard output to the kernel log or a console is flushed after every call, as the UCRT does for a character device; to a pipe or a file it is fully buffered, and standard error never waits
void PhxInitializeStreams(void)
{
	InitializeCriticalSection(&s_tableLock);
	for (int i = 0; i < 3; i++)
	{
		FILE* stream = &s_standard[i];
		s_descriptors[i].Flags = PhxDescriptorOpen | PhxDescriptorText;
		stream->Flags = PhxStreamOpen | PhxStreamText | PhxStreamStatic | (i == 0 ? PhxStreamCanRead : PhxStreamCanWrite);
		if (i == 2)
			stream->Flags |= PhxStreamUnbuffered;
		else if (i == 1 && GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_CHAR)
			stream->Flags |= PhxStreamDevice;
		stream->Descriptor = i;
		InitializeCriticalSection(&stream->Lock);
		s_streams[i] = stream;
	}
}

void PhxLockStream(FILE* stream)
{
	EnterCriticalSection(&stream->Lock);
}

void PhxUnlockStream(FILE* stream)
{
	LeaveCriticalSection(&stream->Lock);
}

static BOOL PhxWriteAll(FILE* stream, const BYTE* bytes, size_t count)
{
	HANDLE handle = PhxDescriptorHandle(stream->Descriptor);
	while (count > 0)
	{
		DWORD written = 0;
		if (!WriteFile(handle, bytes, count > 0x40000000 ? 0x40000000 : (DWORD)count, &written, NULL) || written == 0)
		{
			stream->Flags |= PhxStreamError;
			return FALSE;
		}
		bytes += written;
		count -= written;
	}
	return TRUE;
}

static int PhxFlushLocked(FILE* stream)
{
	int result = 0;
	if ((stream->Flags & PhxStreamWriting) != 0 && stream->Count > 0 && !PhxWriteAll(stream, stream->Buffer, stream->Count))
		result = EOF;
	if ((stream->Flags & PhxStreamWriting) != 0)
		stream->Count = 0;
	stream->Flags &= ~PhxStreamWriting;
	return result;
}

static void PhxEnsureBuffer(FILE* stream)
{
	if (stream->Buffer != NULL)
		return;
	stream->Buffer = (BYTE*)malloc(PhxBufferSize);
	stream->Capacity = PhxBufferSize;
	stream->Flags |= PhxStreamOwnsBuffer;
}

// Unread input is given back to the file so the position is where the program thinks it is
static void PhxDropInput(FILE* stream)
{
	if ((stream->Flags & PhxStreamWriting) == 0 && stream->Position < stream->Count)
		SetFilePointerEx(PhxDescriptorHandle(stream->Descriptor), -(LONGLONG)(stream->Count - stream->Position), NULL, 1);
	if ((stream->Flags & PhxStreamWriting) == 0)
	{
		stream->Count = 0;
		stream->Position = 0;
	}
	stream->PushedCount = 0;
}

static void PhxPutByte(FILE* stream, BYTE value)
{
	if (stream->Count == stream->Capacity)
	{
		PhxWriteAll(stream, stream->Buffer, stream->Count);
		stream->Count = 0;
	}
	stream->Buffer[stream->Count++] = value;
}

// The caller holds the lock; text mode writes a line feed as carriage return and line feed
size_t PhxStreamWrite(FILE* stream, const void* bytes, size_t count)
{
	if ((stream->Flags & PhxStreamCanWrite) == 0)
	{
		stream->Flags |= PhxStreamError;
		errno = EBADF;
		return 0;
	}
	PhxEnsureBuffer(stream);
	if ((stream->Flags & PhxStreamWriting) == 0)
	{
		PhxDropInput(stream);
		stream->Flags |= PhxStreamWriting;
	}
	const BYTE* source = (const BYTE*)bytes;
	BOOL newline = FALSE;
	if ((stream->Flags & PhxStreamText) != 0)
	{
		for (size_t i = 0; i < count; i++)
		{
			if (source[i] == '\n')
			{
				PhxPutByte(stream, '\r');
				newline = TRUE;
			}
			PhxPutByte(stream, source[i]);
		}
	}
	else
	{
		size_t done = 0;
		while (done < count)
		{
			if (stream->Count == stream->Capacity)
			{
				PhxWriteAll(stream, stream->Buffer, stream->Count);
				stream->Count = 0;
			}
			size_t room = stream->Capacity - stream->Count;
			size_t chunk = count - done < room ? count - done : room;
			memcpy(stream->Buffer + stream->Count, source + done, chunk);
			stream->Count += chunk;
			done += chunk;
		}
		newline = (stream->Flags & PhxStreamLine) != 0 && memchr(bytes, '\n', count) != NULL;
	}
	if ((stream->Flags & PhxStreamUnbuffered) != 0 || ((stream->Flags & PhxStreamLine) != 0 && newline))
		PhxFlushLocked(stream);
	return (stream->Flags & PhxStreamError) != 0 ? 0 : count;
}

// The end of one output call: a device shows what was written now, not when the buffer fills
void PhxStreamPrinted(FILE* stream)
{
	if ((stream->Flags & PhxStreamDevice) != 0)
		PhxFlushLocked(stream);
}

void PhxFlushStreams(void)
{
	for (int i = 0; i < PhxMaxStreams; i++)
	{
		FILE* stream = s_streams[i];
		if (stream == NULL || (stream->Flags & PhxStreamOpen) == 0 || !TryEnterCriticalSection(&stream->Lock))
			continue;
		PhxFlushLocked(stream);
		LeaveCriticalSection(&stream->Lock);
	}
}

// Fills the input buffer; a prompt waiting in standard output goes out first
static BOOL PhxFill(FILE* stream)
{
	if ((stream->Flags & PhxStreamCanRead) == 0)
	{
		stream->Flags |= PhxStreamError;
		errno = EBADF;
		return FALSE;
	}
	PhxEnsureBuffer(stream);
	PhxFlushLocked(stream);
	if (stream == &s_standard[0] && TryEnterCriticalSection(&s_standard[1].Lock))
	{
		PhxFlushLocked(&s_standard[1]);
		LeaveCriticalSection(&s_standard[1].Lock);
	}
	DWORD read = 0;
	stream->Count = 0;
	stream->Position = 0;
	if (!ReadFile(PhxDescriptorHandle(stream->Descriptor), stream->Buffer, (DWORD)stream->Capacity, &read, NULL) && GetLastError() != 109)
	{
		stream->Flags |= PhxStreamError;
		return FALSE;
	}
	if (read == 0)
	{
		stream->Flags |= PhxStreamEof;
		return FALSE;
	}
	stream->Count = read;
	return TRUE;
}

static int PhxRawByte(FILE* stream)
{
	if ((stream->Flags & PhxStreamWriting) != 0 || stream->Position >= stream->Count)
	{
		if (!PhxFill(stream))
			return EOF;
	}
	return stream->Buffer[stream->Position++];
}

// Text mode reads carriage return and line feed as a line feed; a carriage return alone stays
static int PhxGetByte(FILE* stream)
{
	if (stream->PushedCount > 0)
		return stream->Pushed[--stream->PushedCount];
	int value = PhxRawByte(stream);
	if (value != '\r' || (stream->Flags & PhxStreamText) == 0)
		return value;
	int next = PhxRawByte(stream);
	if (next == '\n')
		return '\n';
	if (next != EOF)
		stream->Position--;
	else
		stream->Flags &= ~PhxStreamEof;
	return '\r';
}

PHXAPI FILE* __acrt_iob_func(unsigned index)
{
	return index < 3 ? &s_standard[index] : NULL;
}

PHXAPI int fflush(FILE* stream)
{
	if (stream == NULL)
	{
		PhxFlushStreams();
		return 0;
	}
	PhxLockStream(stream);
	int result = PhxFlushLocked(stream);
	PhxUnlockStream(stream);
	return result;
}

PHXAPI size_t fwrite(const void* buffer, size_t size, size_t count, FILE* stream)
{
	if (size == 0 || count == 0)
		return 0;
	PhxLockStream(stream);
	size_t written = PhxStreamWrite(stream, buffer, size * count);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return written / size;
}

PHXAPI int fputs(const char* text, FILE* stream)
{
	size_t length = strlen(text);
	PhxLockStream(stream);
	size_t written = PhxStreamWrite(stream, text, length);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return written == length ? 0 : EOF;
}

PHXAPI int puts(const char* text)
{
	FILE* stream = &s_standard[1];
	size_t length = strlen(text);
	PhxLockStream(stream);
	size_t written = PhxStreamWrite(stream, text, length) + PhxStreamWrite(stream, "\n", 1);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return written == length + 1 ? 0 : EOF;
}

PHXAPI int fputc(int value, FILE* stream)
{
	BYTE byte = (BYTE)value;
	PhxLockStream(stream);
	size_t written = PhxStreamWrite(stream, &byte, 1);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return written == 1 ? byte : EOF;
}

PHXAPI int putc(int value, FILE* stream)
{
	return fputc(value, stream);
}

PHXAPI int putchar(int value)
{
	return fputc(value, &s_standard[1]);
}

PHXAPI int _fputchar(int value)
{
	return fputc(value, &s_standard[1]);
}

PHXAPI wint_t fputwc(wchar_t value, FILE* stream)
{
	char bytes[4];
	int length = WideCharToMultiByte(65001, 0, &value, 1, bytes, sizeof(bytes), NULL, NULL);
	PhxLockStream(stream);
	size_t written = PhxStreamWrite(stream, bytes, (size_t)length);
	PhxStreamPrinted(stream);
	PhxUnlockStream(stream);
	return written == (size_t)length ? value : WEOF;
}

PHXAPI wint_t putwc(wchar_t value, FILE* stream)
{
	return fputwc(value, stream);
}

PHXAPI wint_t putwchar(wchar_t value)
{
	return fputwc(value, &s_standard[1]);
}

PHXAPI int fputws(const wchar_t* text, FILE* stream)
{
	char* bytes = PhxAnsiFromWide(text);
	int result = fputs(bytes, stream);
	free(bytes);
	return result;
}

PHXAPI int _putws(const wchar_t* text)
{
	int result = fputws(text, &s_standard[1]);
	return result == EOF ? EOF : fputc('\n', &s_standard[1]) == EOF ? EOF : 0;
}

PHXAPI int fgetc(FILE* stream)
{
	PhxLockStream(stream);
	int value = PhxGetByte(stream);
	PhxUnlockStream(stream);
	return value;
}

PHXAPI int getc(FILE* stream)
{
	return fgetc(stream);
}

PHXAPI int getchar(void)
{
	return fgetc(&s_standard[0]);
}

PHXAPI int _fgetchar(void)
{
	return fgetc(&s_standard[0]);
}

PHXAPI int ungetc(int value, FILE* stream)
{
	if (value == EOF)
		return EOF;
	PhxLockStream(stream);
	int result = EOF;
	if (stream->PushedCount < (int)sizeof(stream->Pushed))
	{
		stream->Pushed[stream->PushedCount++] = (BYTE)value;
		stream->Flags &= ~PhxStreamEof;
		result = (BYTE)value;
	}
	PhxUnlockStream(stream);
	return result;
}

PHXAPI char* fgets(char* buffer, int size, FILE* stream)
{
	if (size <= 0)
		return NULL;
	PhxLockStream(stream);
	int length = 0;
	while (length < size - 1)
	{
		int value = PhxGetByte(stream);
		if (value == EOF)
			break;
		buffer[length++] = (char)value;
		if (value == '\n')
			break;
	}
	buffer[length] = 0;
	PhxUnlockStream(stream);
	return length == 0 ? NULL : buffer;
}

// scanf's reads, made with the stream locked: a byte, and one given back
int PhxStreamGet(FILE* stream)
{
	return PhxGetByte(stream);
}

void PhxStreamUnget(FILE* stream, int value)
{
	if (value == EOF || stream->PushedCount >= (int)sizeof(stream->Pushed))
		return;
	stream->Pushed[stream->PushedCount++] = (BYTE)value;
	stream->Flags &= ~PhxStreamEof;
}

// One UTF-8 sequence from the stream as UTF-16; above the basic plane only the first unit of the pair is returned
int PhxStreamGetWide(FILE* stream)
{
	int lead = PhxGetByte(stream);
	if (lead == EOF)
		return EOF;
	int extra = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
	DWORD code = extra == 0 ? (DWORD)lead : (DWORD)lead & (0x3F >> extra);
	for (int i = 0; i < extra; i++)
	{
		int next = PhxGetByte(stream);
		if (next == EOF)
			break;
		code = (code << 6) | ((DWORD)next & 0x3F);
	}
	return code >= 0x10000 ? (int)(0xD800 + ((code - 0x10000) >> 10)) : (int)code;
}

// A UTF-16 unit given back as the UTF-8 bytes it was read from, last byte first since the bytes pushed come out in reverse
void PhxStreamUngetWide(FILE* stream, int value)
{
	if (value == EOF)
		return;
	if (value >= 0x800)
		PhxStreamUnget(stream, 0x80 | (value & 0x3F));
	if (value >= 0x80)
		PhxStreamUnget(stream, 0x80 | ((value >> (value >= 0x800 ? 6 : 0)) & 0x3F));
	PhxStreamUnget(stream, value < 0x80 ? value : value < 0x800 ? 0xC0 | (value >> 6) : 0xE0 | (value >> 12));
}

PHXAPI wint_t fgetwc(FILE* stream)
{
	PhxLockStream(stream);
	int value = PhxStreamGetWide(stream);
	PhxUnlockStream(stream);
	return value == EOF ? WEOF : (wint_t)value;
}

PHXAPI wint_t ungetwc(wint_t value, FILE* stream)
{
	if (value == WEOF)
		return WEOF;
	PhxLockStream(stream);
	PhxStreamUngetWide(stream, value);
	PhxUnlockStream(stream);
	return value;
}

PHXAPI wint_t getwc(FILE* stream)
{
	return fgetwc(stream);
}

PHXAPI wchar_t* fgetws(wchar_t* buffer, int size, FILE* stream)
{
	int length = 0;
	while (length < size - 1)
	{
		wint_t value = fgetwc(stream);
		if (value == WEOF)
			break;
		buffer[length++] = value;
		if (value == '\n')
			break;
	}
	if (size > 0)
		buffer[length] = 0;
	return length == 0 ? NULL : buffer;
}

PHXAPI size_t fread(void* buffer, size_t size, size_t count, FILE* stream)
{
	size_t total = size * count;
	if (total == 0)
		return 0;
	BYTE* destination = (BYTE*)buffer;
	size_t done = 0;
	PhxLockStream(stream);
	while (done < total)
	{
		if ((stream->Flags & PhxStreamText) != 0 || stream->PushedCount > 0 || (stream->Flags & PhxStreamWriting) != 0 || stream->Position >= stream->Count)
		{
			int value = PhxGetByte(stream);
			if (value == EOF)
				break;
			destination[done++] = (BYTE)value;
			continue;
		}
		size_t available = stream->Count - stream->Position;
		size_t chunk = total - done < available ? total - done : available;
		memcpy(destination + done, stream->Buffer + stream->Position, chunk);
		stream->Position += chunk;
		done += chunk;
	}
	PhxUnlockStream(stream);
	return done / size;
}

PHXAPI int _fseeki64(FILE* stream, __int64 offset, int origin)
{
	PhxLockStream(stream);
	PhxFlushLocked(stream);
	if (origin == 1 && stream->Position < stream->Count)
		offset -= (__int64)(stream->Count - stream->Position) + stream->PushedCount;
	stream->Count = 0;
	stream->Position = 0;
	stream->PushedCount = 0;
	stream->Flags &= ~PhxStreamEof;
	BOOL moved = SetFilePointerEx(PhxDescriptorHandle(stream->Descriptor), offset, NULL, (DWORD)origin);
	PhxUnlockStream(stream);
	if (!moved)
		errno = EINVAL;
	return moved ? 0 : -1;
}

PHXAPI int fseek(FILE* stream, long offset, int origin)
{
	return _fseeki64(stream, offset, origin);
}

PHXAPI __int64 _ftelli64(FILE* stream)
{
	LONGLONG position = 0;
	PhxLockStream(stream);
	BOOL known = SetFilePointerEx(PhxDescriptorHandle(stream->Descriptor), 0, &position, 1);
	if ((stream->Flags & PhxStreamWriting) != 0)
		position += (LONGLONG)stream->Count;
	else
		position -= (LONGLONG)(stream->Count - stream->Position) + stream->PushedCount;
	PhxUnlockStream(stream);
	if (!known)
		errno = EBADF;
	return known ? position : -1;
}

PHXAPI long ftell(FILE* stream)
{
	return (long)_ftelli64(stream);
}

PHXAPI void rewind(FILE* stream)
{
	_fseeki64(stream, 0, 0);
	stream->Flags &= ~PhxStreamError;
}

PHXAPI int fgetpos(FILE* stream, __int64* position)
{
	*position = _ftelli64(stream);
	return *position < 0 ? -1 : 0;
}

PHXAPI int fsetpos(FILE* stream, const __int64* position)
{
	return _fseeki64(stream, *position, 0);
}

PHXAPI int feof(FILE* stream)
{
	return (stream->Flags & PhxStreamEof) != 0;
}

PHXAPI int ferror(FILE* stream)
{
	return (stream->Flags & PhxStreamError) != 0;
}

PHXAPI void clearerr(FILE* stream)
{
	stream->Flags &= ~(PhxStreamEof | PhxStreamError);
}

PHXAPI int _fileno(FILE* stream)
{
	return stream->Descriptor;
}

PHXAPI int setvbuf(FILE* stream, char* buffer, int mode, size_t size)
{
	PhxLockStream(stream);
	PhxFlushLocked(stream);
	stream->Flags &= ~(PhxStreamUnbuffered | PhxStreamLine);
	if (mode == _IONBF)
		stream->Flags |= PhxStreamUnbuffered;
	else if (mode == _IOLBF)
		stream->Flags |= PhxStreamLine;
	if (buffer != NULL && size >= 2)
	{
		if ((stream->Flags & PhxStreamOwnsBuffer) != 0)
			free(stream->Buffer);
		stream->Flags &= ~PhxStreamOwnsBuffer;
		stream->Buffer = (BYTE*)buffer;
		stream->Capacity = size;
		stream->Count = 0;
		stream->Position = 0;
	}
	PhxUnlockStream(stream);
	return 0;
}

PHXAPI void setbuf(FILE* stream, char* buffer)
{
	setvbuf(stream, buffer, buffer != NULL ? 0 : _IONBF, 512);
}

PHXAPI void _lock_file(FILE* stream)
{
	PhxLockStream(stream);
}

PHXAPI void _unlock_file(FILE* stream)
{
	PhxUnlockStream(stream);
}

static FILE* PhxNewStream(int descriptor, DWORD flags)
{
	FILE* stream = (FILE*)calloc(1, sizeof(FILE));
	stream->Flags = flags | PhxStreamOpen;
	stream->Descriptor = descriptor;
	InitializeCriticalSection(&stream->Lock);
	EnterCriticalSection(&s_tableLock);
	int slot = -1;
	for (int i = 3; i < PhxMaxStreams && slot < 0; i++)
	{
		if (s_streams[i] == NULL)
			slot = i;
	}
	if (slot >= 0)
		s_streams[slot] = stream;
	LeaveCriticalSection(&s_tableLock);
	if (slot >= 0)
		return stream;
	DeleteCriticalSection(&stream->Lock);
	free(stream);
	errno = EMFILE;
	return NULL;
}

// fopen's mode string as Win32 access and disposition, and the stream's own flags
static BOOL PhxParseMode(const wchar_t* mode, DWORD* access, DWORD* disposition, DWORD* flags)
{
	BOOL update = FALSE;
	BOOL binary = s_defaultMode == _O_BINARY;
	BOOL exclusive = FALSE;
	for (const wchar_t* at = mode + 1; *at != 0 && *at != ','; at++)
	{
		if (*at == '+')
			update = TRUE;
		else if (*at == 'b')
			binary = TRUE;
		else if (*at == 't')
			binary = FALSE;
		else if (*at == 'x')
			exclusive = TRUE;
	}
	*flags = binary ? 0 : PhxStreamText;
	if (mode[0] == 'r')
	{
		*access = GENERIC_READ | (update ? GENERIC_WRITE : 0);
		*disposition = OPEN_EXISTING;
		*flags |= PhxStreamCanRead | (update ? PhxStreamCanWrite : 0);
	}
	else if (mode[0] == 'w')
	{
		*access = GENERIC_WRITE | (update ? GENERIC_READ : 0);
		*disposition = exclusive ? CREATE_NEW : CREATE_ALWAYS;
		*flags |= PhxStreamCanWrite | (update ? PhxStreamCanRead : 0);
	}
	else if (mode[0] == 'a')
	{
		*access = FILE_APPEND_DATA | (update ? GENERIC_READ : 0);
		*disposition = OPEN_ALWAYS;
		*flags |= PhxStreamCanWrite | (update ? PhxStreamCanRead : 0);
	}
	else
	{
		return FALSE;
	}
	return TRUE;
}

PHXAPI FILE* _wfopen(const wchar_t* name, const wchar_t* mode)
{
	DWORD access;
	DWORD disposition;
	DWORD flags;
	if (name == NULL || mode == NULL || !PhxParseMode(mode, &access, &disposition, &flags))
	{
		errno = EINVAL;
		return NULL;
	}
	HANDLE handle = CreateFileW(name, access, 3, NULL, disposition, 0x80, NULL);
	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = GetLastError() == 80 ? EEXIST : GetLastError() == 5 ? EACCES : ENOENT;
		return NULL;
	}
	int descriptor = PhxAllocateDescriptor(handle, ((flags & PhxStreamText) != 0 ? PhxDescriptorText : 0) | (mode[0] == 'a' ? PhxDescriptorAppend : 0));
	FILE* stream = descriptor < 0 ? NULL : PhxNewStream(descriptor, flags);
	if (stream == NULL)
	{
		if (descriptor >= 0)
			s_descriptors[descriptor].Flags = 0;
		CloseHandle(handle);
	}
	return stream;
}

PHXAPI FILE* fopen(const char* name, const char* mode)
{
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* wideMode = PhxWideFromAnsi(mode);
	FILE* stream = _wfopen(wideName, wideMode);
	free(wideName);
	free(wideMode);
	return stream;
}

PHXAPI errno_t fopen_s(FILE** stream, const char* name, const char* mode)
{
	*stream = fopen(name, mode);
	return *stream != NULL ? 0 : errno;
}

PHXAPI errno_t _wfopen_s(FILE** stream, const wchar_t* name, const wchar_t* mode)
{
	*stream = _wfopen(name, mode);
	return *stream != NULL ? 0 : errno;
}

PHXAPI FILE* _fsopen(const char* name, const char* mode, int share)
{
	(void)share;
	return fopen(name, mode);
}

PHXAPI FILE* _wfsopen(const wchar_t* name, const wchar_t* mode, int share)
{
	(void)share;
	return _wfopen(name, mode);
}

PHXAPI FILE* _fdopen(int descriptor, const char* mode)
{
	if (PhxDescriptorHandle(descriptor) == INVALID_HANDLE_VALUE || mode == NULL)
	{
		errno = EBADF;
		return NULL;
	}
	DWORD flags = (s_descriptors[descriptor].Flags & PhxDescriptorText) != 0 ? PhxStreamText : 0;
	flags |= mode[0] == 'r' ? PhxStreamCanRead : PhxStreamCanWrite;
	if (strchr(mode, '+') != NULL)
		flags |= PhxStreamCanRead | PhxStreamCanWrite;
	if (strchr(mode, 'b') != NULL)
		flags &= ~(DWORD)PhxStreamText;
	return PhxNewStream(descriptor, flags);
}

PHXAPI int _close(int descriptor)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = EBADF;
		return -1;
	}
	if (descriptor >= 3)
	{
		CloseHandle(handle);
		s_descriptors[descriptor].Flags = 0;
	}
	return 0;
}

PHXAPI int fclose(FILE* stream)
{
	if (stream == NULL || (stream->Flags & PhxStreamOpen) == 0)
	{
		errno = EINVAL;
		return EOF;
	}
	PhxLockStream(stream);
	int result = PhxFlushLocked(stream);
	PhxDropInput(stream);
	_close(stream->Descriptor);
	if ((stream->Flags & PhxStreamOwnsBuffer) != 0)
		free(stream->Buffer);
	stream->Buffer = NULL;
	stream->Capacity = 0;
	stream->Count = 0;
	stream->Flags &= PhxStreamStatic;
	PhxUnlockStream(stream);
	if ((stream->Flags & PhxStreamStatic) != 0)
		return result;
	EnterCriticalSection(&s_tableLock);
	for (int i = 3; i < PhxMaxStreams; i++)
	{
		if (s_streams[i] == stream)
			s_streams[i] = NULL;
	}
	LeaveCriticalSection(&s_tableLock);
	DeleteCriticalSection(&stream->Lock);
	free(stream);
	return result;
}

PHXAPI int _fcloseall(void)
{
	int closed = 0;
	for (int i = 3; i < PhxMaxStreams; i++)
	{
		if (s_streams[i] != NULL && fclose(s_streams[i]) == 0)
			closed++;
	}
	return closed;
}

PHXAPI int _flushall(void)
{
	PhxFlushStreams();
	return 0;
}

// A standard stream pointed at a file: the descriptor keeps its number and the handle behind it changes
PHXAPI FILE* freopen(const char* name, const char* mode, FILE* stream)
{
	DWORD access;
	DWORD disposition;
	DWORD flags;
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* wideMode = PhxWideFromAnsi(mode);
	HANDLE handle = INVALID_HANDLE_VALUE;
	if (wideName != NULL && wideMode != NULL && PhxParseMode(wideMode, &access, &disposition, &flags))
		handle = CreateFileW(wideName, access, 3, NULL, disposition, 0x80, NULL);
	free(wideName);
	free(wideMode);
	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = ENOENT;
		return NULL;
	}
	PhxLockStream(stream);
	PhxFlushLocked(stream);
	PhxDropInput(stream);
	if (stream->Descriptor < 3)
	{
		extern BOOL SetStdHandle(DWORD which, HANDLE handle);
		SetStdHandle((DWORD)(-10 - stream->Descriptor), handle);
	}
	else
	{
		CloseHandle(s_descriptors[stream->Descriptor].Handle);
		s_descriptors[stream->Descriptor].Handle = handle;
	}
	stream->Flags = (stream->Flags & (PhxStreamStatic | PhxStreamOwnsBuffer)) | PhxStreamOpen | flags;
	PhxUnlockStream(stream);
	return stream;
}

PHXAPI int _isatty(int descriptor)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	return handle != INVALID_HANDLE_VALUE && GetFileType(handle) == FILE_TYPE_CHAR ? 0x40 : 0;
}

PHXAPI intptr_t _get_osfhandle(int descriptor)
{
	return (intptr_t)PhxDescriptorHandle(descriptor);
}

PHXAPI int _open_osfhandle(intptr_t handle, int flags)
{
	return PhxAllocateDescriptor((HANDLE)handle, ((flags & _O_TEXT) != 0 ? PhxDescriptorText : 0) | ((flags & _O_APPEND) != 0 ? PhxDescriptorAppend : 0));
}

PHXAPI int _setmode(int descriptor, int mode)
{
	if (PhxDescriptorHandle(descriptor) == INVALID_HANDLE_VALUE)
	{
		errno = EBADF;
		return -1;
	}
	int previous = (s_descriptors[descriptor].Flags & PhxDescriptorText) != 0 ? _O_TEXT : _O_BINARY;
	BOOL text = mode != _O_BINARY;
	s_descriptors[descriptor].Flags = (s_descriptors[descriptor].Flags & ~(DWORD)PhxDescriptorText) | (text ? PhxDescriptorText : 0);
	for (int i = 0; i < PhxMaxStreams; i++)
	{
		FILE* stream = s_streams[i];
		if (stream != NULL && stream->Descriptor == descriptor)
			stream->Flags = (stream->Flags & ~(DWORD)PhxStreamText) | (text ? PhxStreamText : 0);
	}
	return previous;
}

PHXAPI int _wopen(const wchar_t* name, int flags, int mode)
{
	(void)mode;
	DWORD access = (flags & _O_RDWR) != 0 ? GENERIC_READ | GENERIC_WRITE : (flags & _O_WRONLY) != 0 ? GENERIC_WRITE : GENERIC_READ;
	DWORD disposition = (flags & _O_CREAT) == 0 ? ((flags & _O_TRUNC) != 0 ? TRUNCATE_EXISTING : OPEN_EXISTING) : (flags & _O_EXCL) != 0 ? CREATE_NEW : (flags & _O_TRUNC) != 0 ? CREATE_ALWAYS : OPEN_ALWAYS;
	if ((flags & _O_APPEND) != 0 && (flags & _O_RDWR) == 0)
		access = FILE_APPEND_DATA;
	HANDLE handle = CreateFileW(name, access, 3, NULL, disposition, 0x80, NULL);
	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = GetLastError() == 80 ? EEXIST : GetLastError() == 5 ? EACCES : ENOENT;
		return -1;
	}
	BOOL text = (flags & _O_BINARY) == 0 && ((flags & _O_TEXT) != 0 || s_defaultMode == _O_TEXT);
	int descriptor = PhxAllocateDescriptor(handle, (text ? PhxDescriptorText : 0) | ((flags & _O_APPEND) != 0 ? PhxDescriptorAppend : 0));
	if (descriptor < 0)
		CloseHandle(handle);
	return descriptor;
}

PHXAPI int _open(const char* name, int flags, int mode)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	int descriptor = _wopen(wide, flags, mode);
	free(wide);
	return descriptor;
}

PHXAPI int _write(int descriptor, const void* buffer, unsigned count)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	if (handle == INVALID_HANDLE_VALUE)
	{
		errno = EBADF;
		return -1;
	}
	const BYTE* bytes = (const BYTE*)buffer;
	BOOL text = (s_descriptors[descriptor].Flags & PhxDescriptorText) != 0;
	unsigned done = 0;
	while (done < count)
	{
		BYTE chunk[1024];
		unsigned length = 0;
		unsigned start = done;
		while (done < count && length < sizeof(chunk) - 1)
		{
			if (text && bytes[done] == '\n')
				chunk[length++] = '\r';
			chunk[length++] = bytes[done++];
		}
		DWORD written = 0;
		if (!WriteFile(handle, chunk, length, &written, NULL) || written != length)
		{
			errno = ENOSPC;
			return start == 0 ? -1 : (int)start;
		}
	}
	return (int)count;
}

PHXAPI int _read(int descriptor, void* buffer, unsigned count)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	DWORD read = 0;
	if (handle == INVALID_HANDLE_VALUE || (!ReadFile(handle, buffer, count, &read, NULL) && GetLastError() != 109))
	{
		errno = EBADF;
		return -1;
	}
	if ((s_descriptors[descriptor].Flags & PhxDescriptorText) == 0)
		return (int)read;
	BYTE* bytes = (BYTE*)buffer;
	DWORD kept = 0;
	for (DWORD i = 0; i < read; i++)
	{
		if (bytes[i] == '\r' && i + 1 < read && bytes[i + 1] == '\n')
			continue;
		bytes[kept++] = bytes[i];
	}
	return (int)kept;
}

PHXAPI __int64 _lseeki64(int descriptor, __int64 offset, int origin)
{
	LONGLONG position;
	if (!SetFilePointerEx(PhxDescriptorHandle(descriptor), offset, &position, (DWORD)origin))
	{
		errno = EBADF;
		return -1;
	}
	return position;
}

PHXAPI long _lseek(int descriptor, long offset, int origin)
{
	return (long)_lseeki64(descriptor, offset, origin);
}

PHXAPI __int64 _telli64(int descriptor)
{
	return _lseeki64(descriptor, 0, 1);
}

PHXAPI long _tell(int descriptor)
{
	return (long)_lseeki64(descriptor, 0, 1);
}

PHXAPI __int64 _filelengthi64(int descriptor)
{
	LONGLONG size;
	if (!GetFileSizeEx(PhxDescriptorHandle(descriptor), &size))
	{
		errno = EBADF;
		return -1;
	}
	return size;
}

PHXAPI long _filelength(int descriptor)
{
	return (long)_filelengthi64(descriptor);
}

PHXAPI int _commit(int descriptor)
{
	return PhxDescriptorHandle(descriptor) == INVALID_HANDLE_VALUE ? -1 : 0;
}

PHXAPI int _wremove(const wchar_t* name)
{
	if (DeleteFileW(name))
		return 0;
	errno = ENOENT;
	return -1;
}

PHXAPI int remove(const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	int result = _wremove(wide);
	free(wide);
	return result;
}

PHXAPI int _unlink(const char* name)
{
	return remove(name);
}

PHXAPI int _wunlink(const wchar_t* name)
{
	return _wremove(name);
}

PHXAPI int _wrename(const wchar_t* from, const wchar_t* to)
{
	if (MoveFileExW(from, to, 0))
		return 0;
	errno = GetLastError() == 183 ? EEXIST : ENOENT;
	return -1;
}

PHXAPI int rename(const char* from, const char* to)
{
	wchar_t* wideFrom = PhxWideFromAnsi(from);
	wchar_t* wideTo = PhxWideFromAnsi(to);
	int result = _wrename(wideFrom, wideTo);
	free(wideFrom);
	free(wideTo);
	return result;
}

PHXAPI int* __p__commode(void)
{
	return &s_commitMode;
}

PHXAPI int* __p__fmode(void)
{
	return &s_defaultMode;
}

PHXAPI errno_t _set_fmode(int mode)
{
	s_defaultMode = mode == _O_BINARY ? _O_BINARY : _O_TEXT;
	return 0;
}

PHXAPI errno_t _get_fmode(int* mode)
{
	*mode = s_defaultMode;
	return 0;
}

PHXAPI int _set_output_format(int format)
{
	(void)format;
	return 0;
}

PHXAPI int _getmaxstdio(void)
{
	return PhxMaxStreams;
}

PHXAPI int _setmaxstdio(int maximum)
{
	return maximum <= PhxMaxStreams ? maximum : -1;
}

// The C++ library's file buffers ask to share a stream's buffer by its pointers. These three are a buffer that is always empty, so every read and write of theirs comes through the stream's own calls
PHXAPI errno_t _get_stream_buffer_pointers(FILE* stream, char*** base, char*** next, int** count)
{
	if (stream == NULL)
		return EINVAL;
	if (base != NULL)
		*base = &stream->SharedBase;
	if (next != NULL)
		*next = &stream->SharedNext;
	if (count != NULL)
		*count = &stream->SharedCount;
	return 0;
}
