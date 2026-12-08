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
PHXAPI BOOL SetEndOfFile(HANDLE file);
BOOL DeleteFileW(const wchar_t* name);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);

// What a stream keeps beyond the part old programs can see
typedef struct
{
	DWORD Flags;
	BYTE* Buffer;
	size_t Capacity;
	size_t Count;
	size_t Position;
	BYTE Pushed[4];
	int PushedCount;
	CRITICAL_SECTION Lock;
} PhxStreamState;

// A stream begins as msvcrt.dll's FILE does: 48 bytes, which old programs index __iob_func() by and whose fields their getc, putc, feof, ferror and fileno macros read. The buffer they see is always empty, so each such read and write comes through _filbuf and _flsbuf, and msvcp140's through the stream's own calls
struct PhxStream
{
	char* SharedNext;
	int SharedCount;
	char* SharedBase;
	int OldFlags;
	int Descriptor;
	int OldCharacter;
	int OldBufferSize;
	PhxStreamState* State;
};

typedef char PhxStreamIsOldSize[sizeof(struct PhxStream) == 48 ? 1 : -1];

typedef struct { HANDLE Handle; DWORD Flags; } PhxDescriptor;

// msvcrt.dll exports the three standard streams as this table, and the two modes below as variables
PHXAPI FILE _iob[3];
static PhxStreamState s_standardState[3];
static FILE* s_streams[PhxMaxStreams];
static PhxDescriptor s_descriptors[PhxMaxDescriptors];
static CRITICAL_SECTION s_tableLock;
PHXAPI int _fmode;
PHXAPI int _commode;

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
		FILE* stream = &_iob[i];
		stream->State = &s_standardState[i];
		s_descriptors[i].Flags = PhxDescriptorOpen | PhxDescriptorText;
		stream->State->Flags = PhxStreamOpen | PhxStreamText | PhxStreamStatic | (i == 0 ? PhxStreamCanRead : PhxStreamCanWrite);
		if (i == 2)
			stream->State->Flags |= PhxStreamUnbuffered;
		else if (i == 1 && GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) == FILE_TYPE_CHAR)
			stream->State->Flags |= PhxStreamDevice;
		stream->Descriptor = i;
		InitializeCriticalSection(&stream->State->Lock);
		s_streams[i] = stream;
	}
}

void PhxLockStream(FILE* stream)
{
	EnterCriticalSection(&stream->State->Lock);
}

// The end of file and error marks are also kept where old programs' feof and ferror macros look, under msvcrt's own bit values
void PhxUnlockStream(FILE* stream)
{
	stream->OldFlags = (int)(stream->State->Flags & (PhxStreamEof | PhxStreamError));
	stream->SharedCount = 0;
	LeaveCriticalSection(&stream->State->Lock);
}

static BOOL PhxWriteAll(FILE* stream, const BYTE* bytes, size_t count)
{
	HANDLE handle = PhxDescriptorHandle(stream->Descriptor);
	while (count > 0)
	{
		DWORD written = 0;
		if (!WriteFile(handle, bytes, count > 0x40000000 ? 0x40000000 : (DWORD)count, &written, NULL) || written == 0)
		{
			stream->State->Flags |= PhxStreamError;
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
	if ((stream->State->Flags & PhxStreamWriting) != 0 && stream->State->Count > 0 && !PhxWriteAll(stream, stream->State->Buffer, stream->State->Count))
		result = EOF;
	if ((stream->State->Flags & PhxStreamWriting) != 0)
		stream->State->Count = 0;
	stream->State->Flags &= ~PhxStreamWriting;
	return result;
}

static void PhxEnsureBuffer(FILE* stream)
{
	if (stream->State->Buffer != NULL)
		return;
	stream->State->Buffer = (BYTE*)malloc(PhxBufferSize);
	stream->State->Capacity = PhxBufferSize;
	stream->State->Flags |= PhxStreamOwnsBuffer;
}

// Unread input is given back to the file so the position is where the program thinks it is
static void PhxDropInput(FILE* stream)
{
	if ((stream->State->Flags & PhxStreamWriting) == 0 && stream->State->Position < stream->State->Count)
		SetFilePointerEx(PhxDescriptorHandle(stream->Descriptor), -(LONGLONG)(stream->State->Count - stream->State->Position), NULL, 1);
	if ((stream->State->Flags & PhxStreamWriting) == 0)
	{
		stream->State->Count = 0;
		stream->State->Position = 0;
	}
	stream->State->PushedCount = 0;
}

static void PhxPutByte(FILE* stream, BYTE value)
{
	if (stream->State->Count == stream->State->Capacity)
	{
		PhxWriteAll(stream, stream->State->Buffer, stream->State->Count);
		stream->State->Count = 0;
	}
	stream->State->Buffer[stream->State->Count++] = value;
}

// The caller holds the lock; text mode writes a line feed as carriage return and line feed
size_t PhxStreamWrite(FILE* stream, const void* bytes, size_t count)
{
	if ((stream->State->Flags & PhxStreamCanWrite) == 0)
	{
		stream->State->Flags |= PhxStreamError;
		errno = EBADF;
		return 0;
	}
	PhxEnsureBuffer(stream);
	if ((stream->State->Flags & PhxStreamWriting) == 0)
	{
		PhxDropInput(stream);
		stream->State->Flags |= PhxStreamWriting;
	}
	const BYTE* source = (const BYTE*)bytes;
	BOOL newline = FALSE;
	if ((stream->State->Flags & PhxStreamText) != 0)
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
			if (stream->State->Count == stream->State->Capacity)
			{
				PhxWriteAll(stream, stream->State->Buffer, stream->State->Count);
				stream->State->Count = 0;
			}
			size_t room = stream->State->Capacity - stream->State->Count;
			size_t chunk = count - done < room ? count - done : room;
			memcpy(stream->State->Buffer + stream->State->Count, source + done, chunk);
			stream->State->Count += chunk;
			done += chunk;
		}
		newline = (stream->State->Flags & PhxStreamLine) != 0 && memchr(bytes, '\n', count) != NULL;
	}
	if ((stream->State->Flags & PhxStreamUnbuffered) != 0 || ((stream->State->Flags & PhxStreamLine) != 0 && newline))
		PhxFlushLocked(stream);
	return (stream->State->Flags & PhxStreamError) != 0 ? 0 : count;
}

// The end of one output call: a device shows what was written now, not when the buffer fills
void PhxStreamPrinted(FILE* stream)
{
	if ((stream->State->Flags & PhxStreamDevice) != 0)
		PhxFlushLocked(stream);
}

void PhxFlushStreams(void)
{
	for (int i = 0; i < PhxMaxStreams; i++)
	{
		FILE* stream = s_streams[i];
		if (stream == NULL || (stream->State->Flags & PhxStreamOpen) == 0 || !TryEnterCriticalSection(&stream->State->Lock))
			continue;
		PhxFlushLocked(stream);
		LeaveCriticalSection(&stream->State->Lock);
	}
}

// Fills the input buffer; a prompt waiting in standard output goes out first
static BOOL PhxFill(FILE* stream)
{
	if ((stream->State->Flags & PhxStreamCanRead) == 0)
	{
		stream->State->Flags |= PhxStreamError;
		errno = EBADF;
		return FALSE;
	}
	PhxEnsureBuffer(stream);
	PhxFlushLocked(stream);
	if (stream == &_iob[0] && TryEnterCriticalSection(&_iob[1].State->Lock))
	{
		PhxFlushLocked(&_iob[1]);
		LeaveCriticalSection(&_iob[1].State->Lock);
	}
	DWORD read = 0;
	stream->State->Count = 0;
	stream->State->Position = 0;
	if (!ReadFile(PhxDescriptorHandle(stream->Descriptor), stream->State->Buffer, (DWORD)stream->State->Capacity, &read, NULL) && GetLastError() != 109)
	{
		stream->State->Flags |= PhxStreamError;
		return FALSE;
	}
	if (read == 0)
	{
		stream->State->Flags |= PhxStreamEof;
		return FALSE;
	}
	stream->State->Count = read;
	return TRUE;
}

static int PhxRawByte(FILE* stream)
{
	if ((stream->State->Flags & PhxStreamWriting) != 0 || stream->State->Position >= stream->State->Count)
	{
		if (!PhxFill(stream))
			return EOF;
	}
	return stream->State->Buffer[stream->State->Position++];
}

// Text mode reads carriage return and line feed as a line feed; a carriage return alone stays
static int PhxGetByte(FILE* stream)
{
	if (stream->State->PushedCount > 0)
		return stream->State->Pushed[--stream->State->PushedCount];
	int value = PhxRawByte(stream);
	if (value != '\r' || (stream->State->Flags & PhxStreamText) == 0)
		return value;
	int next = PhxRawByte(stream);
	if (next == '\n')
		return '\n';
	if (next != EOF)
		stream->State->Position--;
	else
		stream->State->Flags &= ~PhxStreamEof;
	return '\r';
}

PHXAPI FILE* __acrt_iob_func(unsigned index)
{
	return index < 3 ? &_iob[index] : NULL;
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
	FILE* stream = &_iob[1];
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
	return fputc(value, &_iob[1]);
}

PHXAPI int _fputchar(int value)
{
	return fputc(value, &_iob[1]);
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
	return fputwc(value, &_iob[1]);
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
	int result = fputws(text, &_iob[1]);
	return result == EOF ? EOF : fputc('\n', &_iob[1]) == EOF ? EOF : 0;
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
	return fgetc(&_iob[0]);
}

PHXAPI int _fgetchar(void)
{
	return fgetc(&_iob[0]);
}

// A character given back that is the one last read is un-read where it lies in the buffer, so the position a program then asks for is the true one; a line feed that was a pair in a text stream goes back over both bytes
static BOOL PhxStepBack(FILE* stream, int value)
{
	PhxStreamState* state = stream->State;
	if (state->PushedCount != 0 || (state->Flags & PhxStreamWriting) != 0 || state->Position == 0 || state->Position > state->Count || state->Buffer[state->Position - 1] != (BYTE)value)
		return FALSE;
	if (value == '\n' && (state->Flags & PhxStreamText) != 0 && state->Position >= 2 && state->Buffer[state->Position - 2] == '\r')
		state->Position--;
	state->Position--;
	return TRUE;
}

PHXAPI int ungetc(int value, FILE* stream)
{
	if (value == EOF)
		return EOF;
	PhxLockStream(stream);
	int result = EOF;
	if (PhxStepBack(stream, (BYTE)value))
		result = (BYTE)value;
	else if (stream->State->PushedCount < (int)sizeof(stream->State->Pushed))
	{
		stream->State->Pushed[stream->State->PushedCount++] = (BYTE)value;
		result = (BYTE)value;
	}
	if (result != EOF)
		stream->State->Flags &= ~PhxStreamEof;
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
	if (value == EOF)
		return;
	if (!PhxStepBack(stream, value))
	{
		if (stream->State->PushedCount >= (int)sizeof(stream->State->Pushed))
			return;
		stream->State->Pushed[stream->State->PushedCount++] = (BYTE)value;
	}
	stream->State->Flags &= ~PhxStreamEof;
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
		if ((stream->State->Flags & PhxStreamText) != 0 || stream->State->PushedCount > 0 || (stream->State->Flags & PhxStreamWriting) != 0 || stream->State->Position >= stream->State->Count)
		{
			int value = PhxGetByte(stream);
			if (value == EOF)
				break;
			destination[done++] = (BYTE)value;
			continue;
		}
		size_t available = stream->State->Count - stream->State->Position;
		size_t chunk = total - done < available ? total - done : available;
		memcpy(destination + done, stream->State->Buffer + stream->State->Position, chunk);
		stream->State->Position += chunk;
		done += chunk;
	}
	PhxUnlockStream(stream);
	return done / size;
}

PHXAPI int _fseeki64(FILE* stream, __int64 offset, int origin)
{
	PhxLockStream(stream);
	PhxFlushLocked(stream);
	if (origin == 1 && stream->State->Position < stream->State->Count)
		offset -= (__int64)(stream->State->Count - stream->State->Position) + stream->State->PushedCount;
	stream->State->Count = 0;
	stream->State->Position = 0;
	stream->State->PushedCount = 0;
	stream->State->Flags &= ~PhxStreamEof;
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
	if ((stream->State->Flags & PhxStreamWriting) != 0)
		position += (LONGLONG)stream->State->Count;
	else
		position -= (LONGLONG)(stream->State->Count - stream->State->Position) + stream->State->PushedCount;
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
	PhxLockStream(stream);
	stream->State->Flags &= ~PhxStreamError;
	PhxUnlockStream(stream);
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
	return (stream->State->Flags & PhxStreamEof) != 0;
}

PHXAPI int ferror(FILE* stream)
{
	return (stream->State->Flags & PhxStreamError) != 0;
}

PHXAPI void clearerr(FILE* stream)
{
	PhxLockStream(stream);
	stream->State->Flags &= ~(PhxStreamEof | PhxStreamError);
	PhxUnlockStream(stream);
}

PHXAPI int _fileno(FILE* stream)
{
	return stream->Descriptor;
}

PHXAPI int setvbuf(FILE* stream, char* buffer, int mode, size_t size)
{
	PhxLockStream(stream);
	PhxFlushLocked(stream);
	stream->State->Flags &= ~(PhxStreamUnbuffered | PhxStreamLine);
	if (mode == _IONBF)
		stream->State->Flags |= PhxStreamUnbuffered;
	else if (mode == _IOLBF)
		stream->State->Flags |= PhxStreamLine;
	if (buffer != NULL && size >= 2)
	{
		if ((stream->State->Flags & PhxStreamOwnsBuffer) != 0)
			free(stream->State->Buffer);
		stream->State->Flags &= ~PhxStreamOwnsBuffer;
		stream->State->Buffer = (BYTE*)buffer;
		stream->State->Capacity = size;
		stream->State->Count = 0;
		stream->State->Position = 0;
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
	FILE* stream = (FILE*)calloc(1, sizeof(FILE) + sizeof(PhxStreamState));
	stream->State = (PhxStreamState*)(stream + 1);
	stream->State->Flags = flags | PhxStreamOpen;
	stream->Descriptor = descriptor;
	InitializeCriticalSection(&stream->State->Lock);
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
	DeleteCriticalSection(&stream->State->Lock);
	free(stream);
	errno = EMFILE;
	return NULL;
}

// fopen's mode string as Win32 access and disposition, and the stream's own flags
static BOOL PhxParseMode(const wchar_t* mode, DWORD* access, DWORD* disposition, DWORD* flags)
{
	BOOL update = FALSE;
	BOOL binary = _fmode == _O_BINARY;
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
	if (stream == NULL || (stream->State->Flags & PhxStreamOpen) == 0)
	{
		errno = EINVAL;
		return EOF;
	}
	PhxLockStream(stream);
	int result = PhxFlushLocked(stream);
	PhxDropInput(stream);
	_close(stream->Descriptor);
	if ((stream->State->Flags & PhxStreamOwnsBuffer) != 0)
		free(stream->State->Buffer);
	stream->State->Buffer = NULL;
	stream->State->Capacity = 0;
	stream->State->Count = 0;
	stream->State->Flags &= PhxStreamStatic;
	PhxUnlockStream(stream);
	if ((stream->State->Flags & PhxStreamStatic) != 0)
		return result;
	EnterCriticalSection(&s_tableLock);
	for (int i = 3; i < PhxMaxStreams; i++)
	{
		if (s_streams[i] == stream)
			s_streams[i] = NULL;
	}
	LeaveCriticalSection(&s_tableLock);
	DeleteCriticalSection(&stream->State->Lock);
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
	stream->State->Flags = (stream->State->Flags & (PhxStreamStatic | PhxStreamOwnsBuffer)) | PhxStreamOpen | flags;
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
			stream->State->Flags = (stream->State->Flags & ~(DWORD)PhxStreamText) | (text ? PhxStreamText : 0);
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
	BOOL text = (flags & _O_BINARY) == 0 && ((flags & _O_TEXT) != 0 || _fmode != _O_BINARY);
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
	return &_commode;
}

PHXAPI int* __p__fmode(void)
{
	return &_fmode;
}

PHXAPI errno_t _set_fmode(int mode)
{
	_fmode = mode == _O_BINARY ? _O_BINARY : _O_TEXT;
	return 0;
}

PHXAPI errno_t _get_fmode(int* mode)
{
	*mode = _fmode;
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

// A second descriptor for the same file: its own handle to it, with the first one's mode
PHXAPI int _dup(int descriptor)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	HANDLE copy;
	if (handle == INVALID_HANDLE_VALUE || !DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, 0, TRUE, 2))
	{
		errno = EBADF;
		return -1;
	}
	int result = PhxAllocateDescriptor(copy, s_descriptors[descriptor].Flags & ~(DWORD)PhxDescriptorOpen);
	if (result < 0)
		CloseHandle(copy);
	return result;
}

// Makes one descriptor mean what another does, closing what it meant before unless another of the standard three still means that handle; for the standard three the process's standard handle changes with it, which is what a child started afterwards is given
PHXAPI int _dup2(int from, int to)
{
	HANDLE handle = PhxDescriptorHandle(from);
	HANDLE copy;
	if (handle == INVALID_HANDLE_VALUE || to < 0 || to >= PhxMaxDescriptors)
	{
		errno = EBADF;
		return -1;
	}
	if (from == to)
		return 0;
	if (!DuplicateHandle(GetCurrentProcess(), handle, GetCurrentProcess(), &copy, 0, TRUE, 2))
	{
		errno = EMFILE;
		return -1;
	}
	if (to < 3)
		fflush(&_iob[to]);
	HANDLE previous = PhxDescriptorHandle(to);
	EnterCriticalSection(&s_tableLock);
	s_descriptors[to].Handle = copy;
	s_descriptors[to].Flags = s_descriptors[from].Flags | PhxDescriptorOpen;
	LeaveCriticalSection(&s_tableLock);
	if (to < 3)
		SetStdHandle((DWORD)(-10 - to), copy);
	BOOL shared = to < 3 && (previous == GetStdHandle(STD_INPUT_HANDLE) || previous == GetStdHandle(STD_OUTPUT_HANDLE) || previous == GetStdHandle(STD_ERROR_HANDLE));
	if (previous != INVALID_HANDLE_VALUE && !shared)
		CloseHandle(previous);
	return 0;
}

// A pipe as two descriptors, the reading end first
PHXAPI int _pipe(int* descriptors, unsigned size, int mode)
{
	HANDLE read, write;
	if (descriptors == NULL || !CreatePipe(&read, &write, NULL, size))
	{
		errno = descriptors == NULL ? EINVAL : EMFILE;
		return -1;
	}
	DWORD flags = (mode & _O_BINARY) == 0 && ((mode & _O_TEXT) != 0 || _fmode != _O_BINARY) ? PhxDescriptorText : 0;
	descriptors[0] = PhxAllocateDescriptor(read, flags);
	descriptors[1] = descriptors[0] < 0 ? -1 : PhxAllocateDescriptor(write, flags);
	if (descriptors[1] >= 0)
		return 0;
	if (descriptors[0] >= 0)
		_close(descriptors[0]);
	else
		CloseHandle(read);
	CloseHandle(write);
	return -1;
}

// Opening with a share mode: every open here shares, so the mode asked for is not looked at
PHXAPI int _wsopen(const wchar_t* name, int flags, int share, int mode)
{
	(void)share;
	return _wopen(name, flags, mode);
}

PHXAPI int _sopen(const char* name, int flags, int share, int mode)
{
	(void)share;
	return _open(name, flags, mode);
}

PHXAPI errno_t _wsopen_s(int* descriptor, const wchar_t* name, int flags, int share, int mode)
{
	(void)share;
	if (descriptor == NULL || name == NULL)
		return EINVAL;
	*descriptor = _wopen(name, flags, mode);
	return *descriptor < 0 ? errno : 0;
}

PHXAPI errno_t _sopen_s(int* descriptor, const char* name, int flags, int share, int mode)
{
	(void)share;
	if (descriptor == NULL || name == NULL)
		return EINVAL;
	*descriptor = _open(name, flags, mode);
	return *descriptor < 0 ? errno : 0;
}

PHXAPI int _wcreat(const wchar_t* name, int mode)
{
	return _wopen(name, _O_CREAT | _O_TRUNC | _O_RDWR, mode);
}

PHXAPI int _creat(const char* name, int mode)
{
	return _open(name, _O_CREAT | _O_TRUNC | _O_RDWR, mode);
}

PHXAPI int _eof(int descriptor)
{
	__int64 length = _filelengthi64(descriptor);
	__int64 position = _telli64(descriptor);
	return length < 0 || position < 0 ? -1 : position >= length;
}

// A file's length set to a size: longer by writing zeros, which is what Windows fills with, shorter by SetEndOfFile, and the position is left where it was
PHXAPI errno_t _chsize_s(int descriptor, __int64 size)
{
	HANDLE handle = PhxDescriptorHandle(descriptor);
	__int64 length = _filelengthi64(descriptor);
	LONGLONG position, end;
	if (handle == INVALID_HANDLE_VALUE || length < 0 || size < 0 || !SetFilePointerEx(handle, 0, &position, 1))
		return size < 0 ? EINVAL : EBADF;
	errno_t result = 0;
	if (size > length)
	{
		static const BYTE zeros[4096];
		SetFilePointerEx(handle, 0, &end, 2);
		for (__int64 left = size - length; left > 0 && result == 0;)
		{
			DWORD written = 0;
			DWORD count = left > (__int64)sizeof(zeros) ? (DWORD)sizeof(zeros) : (DWORD)left;
			if (!WriteFile(handle, zeros, count, &written, NULL) || written == 0)
				result = ENOSPC;
			left -= written;
		}
	}
	else if (size < length && (!SetFilePointerEx(handle, size, &end, 0) || !SetEndOfFile(handle)))
	{
		result = EACCES;
	}
	SetFilePointerEx(handle, position, &end, 0);
	return result;
}

PHXAPI int _chsize(int descriptor, long size)
{
	errno_t result = _chsize_s(descriptor, size);
	if (result == 0)
		return 0;
	errno = result;
	return -1;
}

// Regions of a file are not locked against other processes, and each open already shares
PHXAPI int _locking(int descriptor, int mode, long count)
{
	(void)mode;
	(void)count;
	if (PhxDescriptorHandle(descriptor) != INVALID_HANDLE_VALUE)
		return 0;
	errno = EBADF;
	return -1;
}

static int s_fileMask;

// The permission mask is kept and given back, and changes nothing: files have no permissions here
PHXAPI int _umask(int mask)
{
	int previous = s_fileMask;
	s_fileMask = mask & 0x180;
	return previous;
}

PHXAPI errno_t _umask_s(int mask, int* previous)
{
	if (previous == NULL || (mask & ~0x180) != 0)
		return EINVAL;
	*previous = _umask(mask);
	return 0;
}
