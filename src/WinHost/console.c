// The console. A program that Alloy's terminal started, or that a program with a console started, has its streams on the terminal's pipes: what is typed comes in on one a line at a time, as the terminal's own editing sends it, and what is written goes out on the other as UTF-8. The start data says which of the three streams are the console's and how large its screen is; the handles that are those pipes are marked here, and for them the console calls answer as Windows' do, the few things done to the screen going out as the escape sequences the terminal knows. A program started any other way has no console and is told so, as Windows tells one started without one. With it the handle, machine and volume questions that have one answer here
#include "host.h"
#include "crt.h"

#define DRIVE_FIXED 3
#define DRIVE_NO_ROOT_DIR 1
#define ERROR_MORE_DATA 234
#define ERROR_INVALID_FUNCTION 1
#define ERROR_PATH_NOT_FOUND 3
#define ERROR_BROKEN_PIPE 109
#define ERROR_NO_DATA 232
#define ERROR_NOACCESS 998
#define GENERIC_WRITE 0x40000000
#define GENERIC_ALL 0x10000000
#define TRUNCATE_EXISTING 5
#define PhxVolumeSerial 0xA110F00D
#define PhxMaxMarks 64
#define PhxLineRoom 1024
#define PhxMaxEvents 128
#define PhxLineInput 0x2
#define PhxKeyEvent 1
#define PhxMaxHandlers 16
#define PhxCloseEvent 2
#define PhxControlExit 0xC000013A

typedef struct { SHORT X; SHORT Y; } PhxCoord;
typedef struct { SHORT Left; SHORT Top; SHORT Right; SHORT Bottom; } PhxSmallRect;
typedef struct { PhxCoord Size; PhxCoord Cursor; WORD Attributes; PhxSmallRect Window; PhxCoord MaximumWindow; } PhxScreenInfo;
typedef struct { DWORD Bytes; PhxScreenInfo Info; WORD PopupAttributes; BOOL FullscreenSupported; DWORD Colors[16]; } PhxScreenInfoEx;
typedef BOOL (*PhxControlHandler)(DWORD event);
typedef struct { WORD EventType; WORD Unused; BOOL KeyDown; WORD RepeatCount; WORD VirtualKey; WORD ScanCode; wchar_t Character; DWORD ControlKeys; } PhxInputRecord;
typedef struct { HANDLE Handle; int Kind; } PhxConsoleMark;

static CRITICAL_SECTION s_consoleLock;
static CRITICAL_SECTION s_keysLock;
static PhxConsoleMark s_marks[PhxMaxMarks];
static volatile LONG s_marked;
static BOOL s_attached;
static HANDLE s_keys;
static HANDLE s_screen;
static PhxCoord s_size = { 80, 25 };
static PhxCoord s_cursor;
static WORD s_attributes = 7;
static DWORD s_inputMode = 0x1F7;
static DWORD s_outputMode = 0x3;
static int s_sequence;
static wchar_t s_title[MAX_PATH];
static BYTE s_line[PhxLineRoom + 2];
static DWORD s_lineLength;
static DWORD s_lineAt;
static BOOL s_afterReturn = TRUE;
static int s_pushed = -1;
static wchar_t s_low;
static int s_released = -1;
static PhxControlHandler s_handlers[PhxMaxHandlers];
static DWORD s_handlerCount;
static BOOL s_ended;

void PhxInitializeConsole(void)
{
	InitializeCriticalSection(&s_consoleLock);
	InitializeCriticalSection(&s_keysLock);
}

// Which device a handle is, an end of the console or the null device, or 0 when it is neither, as every handle is in a program that has opened no device
int PhxDeviceKind(HANDLE handle)
{
	int kind = 0;
	if (s_marked == 0 || handle == NULL || handle == INVALID_HANDLE_VALUE)
		return 0;
	EnterCriticalSection(&s_consoleLock);
	for (int i = 0; i < PhxMaxMarks && kind == 0; i++)
	{
		if (s_marks[i].Handle == handle)
			kind = s_marks[i].Kind;
	}
	LeaveCriticalSection(&s_consoleLock);
	return kind;
}

static void PhxMarkDevice(HANDLE handle, int kind)
{
	EnterCriticalSection(&s_consoleLock);
	for (int i = 0; i < PhxMaxMarks; i++)
	{
		if (s_marks[i].Handle == NULL)
		{
			s_marks[i].Handle = handle;
			s_marks[i].Kind = kind;
			s_marked++;
			break;
		}
	}
	LeaveCriticalSection(&s_consoleLock);
}

// A handle that is closed is a device's no longer: the kernel gives its number to the next thing opened
void PhxDeviceHandleClosing(HANDLE handle)
{
	if (s_marked == 0)
		return;
	EnterCriticalSection(&s_consoleLock);
	for (int i = 0; i < PhxMaxMarks; i++)
	{
		if (s_marks[i].Handle != handle)
			continue;
		s_marks[i].Handle = NULL;
		s_marked--;
	}
	LeaveCriticalSection(&s_consoleLock);
}

// A second handle to a device is that device too
void PhxDeviceDuplicated(HANDLE source, HANDLE duplicate)
{
	int kind = PhxDeviceKind(source);
	if (kind != 0)
		PhxMarkDevice(duplicate, kind);
}

// The streams the start data names are the console's: each gets its mark, and a handle to each end is kept apart from them, since a program closes and replaces its streams and still has its console
void PhxAttachConsole(const BYTE* streams, SHORT columns, SHORT rows, SHORT cursorX, SHORT cursorY)
{
	for (int i = 0; i < 3; i++)
	{
		HANDLE stream = g_phx.StdHandles[i];
		HANDLE* kept = i == 0 ? &s_keys : &s_screen;
		if (streams[i] == PhxLogStream)
			g_phx.StdHandles[i] = PhxLogHandle;
		if (streams[i] == 0 || streams[i] == PhxLogStream || stream == NULL || stream == INVALID_HANDLE_VALUE || stream == PhxLogHandle)
			continue;
		if (streams[i] == PhxNullDevice)
		{
			PhxMarkDevice(stream, PhxNullDevice);
			continue;
		}
		if (*kept == NULL)
		{
			LONG64 copy = PhxSyscall1(PhxSysDuplicateHandle, stream);
			if (copy <= 0)
				continue;
			*kept = (HANDLE)copy;
		}
		s_attached = TRUE;
		PhxMarkDevice(stream, i == 0 ? PhxConsoleInput : PhxConsoleOutput);
	}
	if (columns > 0 && rows > 0)
	{
		s_size.X = columns;
		s_size.Y = rows;
	}
	s_cursor.X = cursorX >= 0 && cursorX < s_size.X ? cursorX : 0;
	s_cursor.Y = cursorY >= 0 && cursorY < s_size.Y ? cursorY : (SHORT)(s_size.Y - 1);
}

// What a child is told of the streams it is given: which are the console's, with the size of the screen and where the cursor was left, which are the null device, a handle saying nothing of what it is a handle to, and which are the kernel log
void PhxDescribeConsole(const HANDLE* streams, PhxStartBlock* block)
{
	for (int i = 0; i < 3; i++)
	{
		int kind = PhxDeviceKind(streams[i]);
		block->Streams[i] = (BYTE)(streams[i] == PhxLogHandle ? PhxLogStream : kind == PhxNullDevice ? PhxNullDevice : kind == (i == 0 ? PhxConsoleInput : PhxConsoleOutput));
	}
	if (!s_attached)
		return;
	block->Columns = s_size.X;
	block->Rows = s_size.Y;
	block->CursorX = s_cursor.X;
	block->CursorY = s_cursor.Y;
}

// Follows what was written to where it leaves the cursor, as far as can be known from here: the screen is the terminal's and other programs write to it too
static void PhxFollowCursor(const BYTE* bytes, DWORD count)
{
	for (DWORD i = 0; i < count; i++)
	{
		BYTE value = bytes[i];
		if (s_sequence == 1)
			s_sequence = value == '[' ? 2 : 0;
		else if (s_sequence == 2)
			s_sequence = value >= 0x40 && value <= 0x7E ? 0 : 2;
		else if (value == 0x1B)
			s_sequence = 1;
		else if (value == '\r')
			s_cursor.X = 0;
		else if (value == '\n')
			s_cursor.X = s_size.X;
		else if (value == '\b')
			s_cursor.X -= s_cursor.X > 0;
		else if (value == '\t')
			s_cursor.X = (SHORT)((s_cursor.X + 8) & ~7);
		else if (value >= 0x20 && (value & 0xC0) != 0x80)
			s_cursor.X++;
		if (s_cursor.X >= s_size.X)
		{
			s_cursor.X = 0;
			s_cursor.Y += s_cursor.Y < s_size.Y - 1;
		}
	}
}

// Everything written to the console goes out by the one pipe, whichever handle it was written to, so that what a program says on its output and on its errors comes out in the order it said it
DWORD PhxConsoleWrite(const void* buffer, DWORD count, DWORD* moved)
{
	*moved = 0;
	LONG64 result = PhxSyscall3(PhxSysWriteFile, s_screen, buffer, count);
	if (result < 0)
		return result == PhxErrorClosed ? ERROR_NO_DATA : result == -1 ? ERROR_NOACCESS : ERROR_INVALID_HANDLE;
	EnterCriticalSection(&s_consoleLock);
	PhxFollowCursor((const BYTE*)buffer, (DWORD)result);
	LeaveCriticalSection(&s_consoleLock);
	*moved = (DWORD)result;
	return ERROR_SUCCESS;
}

static void PhxConsoleEmit(const char* text)
{
	DWORD moved;
	PhxConsoleWrite(text, (DWORD)strlen(text), &moved);
}

static void PhxClearScreen(void)
{
	PhxConsoleEmit("\x1b[H\x1b[2J");
	EnterCriticalSection(&s_consoleLock);
	s_cursor.X = 0;
	s_cursor.Y = 0;
	LeaveCriticalSection(&s_consoleLock);
}

// A program's handlers for what the console tells it, kept in the order they were set. Setting none is asking that Ctrl+C be ignored, which no key here sends
PHXAPI BOOL SetConsoleCtrlHandler(PVOID handler, BOOL add)
{
	BOOL done = handler == NULL;
	EnterCriticalSection(&s_consoleLock);
	if (!done && add && s_handlerCount < PhxMaxHandlers)
	{
		s_handlers[s_handlerCount++] = (PhxControlHandler)handler;
		done = TRUE;
	}
	for (DWORD i = s_handlerCount; !done && !add && i-- > 0;)
	{
		if (s_handlers[i] != (PhxControlHandler)handler)
			continue;
		memmove(&s_handlers[i], &s_handlers[i + 1], (s_handlerCount - i - 1) * sizeof(PhxControlHandler));
		s_handlerCount--;
		done = TRUE;
	}
	LeaveCriticalSection(&s_consoleLock);
	if (!done)
		SetLastError(ERROR_INVALID_PARAMETER);
	return done;
}

// The terminal going is the console's window closing. A program is told once that there is nothing more to read; one that reads the console again has no notion of its end, as a command interpreter at its prompt has none, so its handlers hear of the close, the newest first until one says it has seen to it, and the process ends as Windows ends it
static void PhxTerminalGone(void)
{
	if (!s_ended)
	{
		s_ended = TRUE;
		return;
	}
	for (DWORD i = s_handlerCount; i-- > 0;)
	{
		if (s_handlers[i](PhxCloseEvent))
			break;
	}
	ExitProcess(PhxControlExit);
}

// One line from the terminal, ended as the console of Windows ends one, with a carriage return and a line feed, whichever of the two the terminal sent; FALSE when the terminal has gone with nothing typed. Called with the keys' lock held
static BOOL PhxReadLine(void)
{
	s_lineLength = 0;
	s_lineAt = 0;
	for (;;)
	{
		BYTE value;
		if (s_pushed >= 0)
		{
			value = (BYTE)s_pushed;
			s_pushed = -1;
		}
		else if (PhxSyscall3(PhxSysReadFile, s_keys, &value, 1) != 1)
		{
			return s_lineLength != 0;
		}
		BOOL afterReturn = s_afterReturn;
		s_afterReturn = FALSE;
		// The line feed after a carriage return is the same press of Enter, here when it is already waiting and at the next read when it is not
		if (value == '\n' && afterReturn && s_lineLength == 0)
			continue;
		if (value == '\r')
		{
			BYTE next;
			if (PhxSyscall1(PhxSysPeekPipe, s_keys) <= 0 || PhxSyscall3(PhxSysReadFile, s_keys, &next, 1) != 1)
				s_afterReturn = TRUE;
			else if (next != '\n')
				s_pushed = next;
		}
		if (value == '\r' || value == '\n')
		{
			s_line[s_lineLength++] = '\r';
			s_line[s_lineLength++] = '\n';
			return TRUE;
		}
		if (s_lineLength < PhxLineRoom)
			s_line[s_lineLength++] = value;
	}
}

// With line input off a program wants keys, and until the terminal sends them one at a time a line stands for the keys on it: its end is the one carriage return that Enter is, and what a read has no room for is dropped with the line. TRUE when lines are wanted whole
static BOOL PhxLinesWanted(void)
{
	if ((s_inputMode & PhxLineInput) != 0)
		return TRUE;
	if (s_lineLength - s_lineAt >= 2 && s_line[s_lineLength - 2] == '\r' && s_line[s_lineLength - 1] == '\n')
		s_lineLength--;
	return FALSE;
}

// A read of the console as bytes. To whoever reads it as a file a line that starts with Ctrl+Z is the end of the input, and nothing is read
DWORD PhxConsoleRead(void* buffer, DWORD count, DWORD* moved, BOOL asFile)
{
	DWORD error = ERROR_SUCCESS;
	*moved = 0;
	if (count == 0)
		return ERROR_SUCCESS;
	EnterCriticalSection(&s_keysLock);
	if (s_lineAt == s_lineLength && !PhxReadLine())
	{
		error = ERROR_BROKEN_PIPE;
	}
	else if (asFile && s_lineAt == 0 && s_line[0] == 0x1A)
	{
		s_lineAt = s_lineLength;
	}
	else
	{
		BOOL lines = PhxLinesWanted();
		DWORD taken = s_lineLength - s_lineAt < count ? s_lineLength - s_lineAt : count;
		memcpy(buffer, s_line + s_lineAt, taken);
		s_lineAt = lines ? s_lineAt + taken : s_lineLength;
		*moved = taken;
	}
	LeaveCriticalSection(&s_keysLock);
	return error;
}

// The next key for the C runtime's own key calls, or -1 when the terminal has gone; -2 when there is no console to read one from
int PhxConsoleKey(void)
{
	int key = -1;
	if (!s_attached || s_keys == NULL)
		return -2;
	EnterCriticalSection(&s_keysLock);
	if (s_lineAt < s_lineLength || PhxReadLine())
		key = s_line[s_lineAt];
	s_lineAt = s_lineLength;
	LeaveCriticalSection(&s_keysLock);
	if (key < 0)
		PhxTerminalGone();
	return key;
}

// Whether a key waits to be read, for the C runtime's question
BOOL PhxConsoleKeyWaiting(void)
{
	if (!s_attached || s_keys == NULL)
		return FALSE;
	EnterCriticalSection(&s_keysLock);
	BOOL waiting = s_lineAt < s_lineLength || s_pushed >= 0 || PhxSyscall1(PhxSysPeekPipe, s_keys) > 0;
	LeaveCriticalSection(&s_keysLock);
	return waiting;
}

// One character of the line's UTF-8, a byte that is not UTF-8 read as the replacement character
static DWORD PhxNextCharacter(void)
{
	BYTE lead = s_line[s_lineAt++];
	int more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;
	if (lead < 0x80)
		return lead;
	if (lead < 0xC0 || s_lineAt + more > s_lineLength)
		return 0xFFFD;
	DWORD code = lead & (0x3F >> more);
	for (int i = 0; i < more; i++)
	{
		if ((s_line[s_lineAt] & 0xC0) != 0x80)
			return 0xFFFD;
		code = (code << 6) | (s_line[s_lineAt++] & 0x3F);
	}
	return code;
}

// Nothing read is how the end of the terminal shows to a program reading its console, the first time it reads there
BOOL ReadConsoleW(HANDLE console, void* buffer, DWORD count, DWORD* read, PVOID control)
{
	(void)control;
	wchar_t* characters = (wchar_t*)buffer;
	DWORD taken = 0;
	if (PhxDeviceKind(console) != PhxConsoleInput)
	{
		if (read != NULL)
			*read = 0;
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	EnterCriticalSection(&s_keysLock);
	if (s_low != 0 && count != 0)
	{
		characters[taken++] = s_low;
		s_low = 0;
	}
	else if (count != 0 && s_lineAt == s_lineLength && !PhxReadLine())
	{
		LeaveCriticalSection(&s_keysLock);
		PhxTerminalGone();
		if (read != NULL)
			*read = 0;
		return TRUE;
	}
	BOOL lines = PhxLinesWanted();
	while (taken < count && s_lineAt < s_lineLength)
	{
		DWORD code = PhxNextCharacter();
		if (code < 0x10000)
		{
			characters[taken++] = (wchar_t)code;
			continue;
		}
		wchar_t low = (wchar_t)(0xDC00 + (code & 0x3FF));
		characters[taken++] = (wchar_t)(0xD7C0 + (code >> 10));
		if (taken < count)
			characters[taken++] = low;
		else
			s_low = low;
	}
	if (!lines)
		s_lineAt = s_lineLength;
	LeaveCriticalSection(&s_keysLock);
	if (read != NULL)
		*read = taken;
	return TRUE;
}

PHXAPI BOOL ReadConsoleA(HANDLE console, PVOID buffer, DWORD count, DWORD* read, PVOID control)
{
	(void)control;
	DWORD moved = 0;
	DWORD error = PhxDeviceKind(console) == PhxConsoleInput ? PhxConsoleRead(buffer, count, &moved, FALSE) : ERROR_INVALID_HANDLE;
	if (read != NULL)
		*read = moved;
	if (error == ERROR_BROKEN_PIPE)
		PhxTerminalGone();
	if (error != ERROR_SUCCESS && error != ERROR_BROKEN_PIPE)
		SetLastError(error);
	return error == ERROR_SUCCESS || error == ERROR_BROKEN_PIPE;
}

BOOL WriteConsoleW(HANDLE console, const void* buffer, DWORD count, DWORD* written, PVOID reserved)
{
	if (PhxDeviceKind(console) != PhxConsoleOutput)
		return PhxBaseWriteConsoleW(console, buffer, count, written, reserved);
	const wchar_t* characters = (const wchar_t*)buffer;
	char bytes[256];
	DWORD used = 0;
	DWORD moved;
	DWORD error = ERROR_SUCCESS;
	for (DWORD i = 0; i < count && error == ERROR_SUCCESS;)
	{
		DWORD code = characters[i++];
		if (code >= 0xD800 && code < 0xDC00 && i < count && characters[i] >= 0xDC00 && characters[i] < 0xE000)
			code = 0x10000 + ((code - 0xD800) << 10) + (characters[i++] - 0xDC00);
		else if (code >= 0xD800 && code < 0xE000)
			code = 0xFFFD;
		if (code < 0x80)
		{
			bytes[used++] = (char)code;
		}
		else if (code < 0x800)
		{
			bytes[used++] = (char)(0xC0 | (code >> 6));
			bytes[used++] = (char)(0x80 | (code & 0x3F));
		}
		else
		{
			if (code >= 0x10000)
				bytes[used++] = (char)(0xF0 | (code >> 18));
			bytes[used++] = (char)(code >= 0x10000 ? 0x80 | ((code >> 12) & 0x3F) : 0xE0 | (code >> 12));
			bytes[used++] = (char)(0x80 | ((code >> 6) & 0x3F));
			bytes[used++] = (char)(0x80 | (code & 0x3F));
		}
		if (used > sizeof(bytes) - 4 || i == count)
		{
			error = PhxConsoleWrite(bytes, used, &moved);
			used = 0;
		}
	}
	if (error != ERROR_SUCCESS)
	{
		SetLastError(error);
		return FALSE;
	}
	if (written != NULL)
		*written = count;
	return TRUE;
}

// The console's output code page is UTF-8, so bytes written to it are text already
PHXAPI BOOL WriteConsoleA(HANDLE console, const void* buffer, DWORD count, DWORD* written, PVOID reserved)
{
	(void)reserved;
	DWORD moved = 0;
	DWORD error = PhxDeviceKind(console) == PhxConsoleOutput ? PhxConsoleWrite(buffer, count, &moved) : ERROR_INVALID_HANDLE;
	if (written != NULL)
		*written = moved;
	if (error != ERROR_SUCCESS)
		SetLastError(error);
	return error == ERROR_SUCCESS;
}

// The modes are kept for the program that set them, each process having its own: the terminal edits a line and shows it whatever they say
BOOL GetConsoleMode(HANDLE console, DWORD* mode)
{
	int kind = PhxDeviceKind(console);
	if (kind != PhxConsoleInput && kind != PhxConsoleOutput)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	*mode = kind == PhxConsoleInput ? s_inputMode : s_outputMode;
	return TRUE;
}

PHXAPI BOOL SetConsoleMode(HANDLE console, DWORD mode)
{
	int kind = PhxDeviceKind(console);
	if (kind != PhxConsoleInput && kind != PhxConsoleOutput)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (kind == PhxConsoleInput)
		s_inputMode = mode;
	else
		s_outputMode = mode;
	return TRUE;
}

// TRUE for a handle to the screen; one that is not is refused as every console call refuses it
static BOOL PhxIsScreen(HANDLE console)
{
	if (PhxDeviceKind(console) == PhxConsoleOutput)
		return TRUE;
	SetLastError(ERROR_INVALID_HANDLE);
	return FALSE;
}

static BOOL PhxIsKeys(HANDLE console)
{
	if (PhxDeviceKind(console) == PhxConsoleInput)
		return TRUE;
	SetLastError(ERROR_INVALID_HANDLE);
	return FALSE;
}

// The screen is its window: as many rows and columns as the terminal showed when the program started, with the cursor where this program's own writing has left it
static void PhxScreenFacts(PhxScreenInfo* info)
{
	EnterCriticalSection(&s_consoleLock);
	info->Size = s_size;
	info->Cursor = s_cursor;
	info->Attributes = s_attributes;
	info->Window.Left = 0;
	info->Window.Top = 0;
	info->Window.Right = (SHORT)(s_size.X - 1);
	info->Window.Bottom = (SHORT)(s_size.Y - 1);
	info->MaximumWindow = s_size;
	LeaveCriticalSection(&s_consoleLock);
}

PHXAPI BOOL GetConsoleScreenBufferInfo(HANDLE console, PVOID info)
{
	if (!PhxIsScreen(console))
		return FALSE;
	PhxScreenFacts((PhxScreenInfo*)info);
	return TRUE;
}

PHXAPI BOOL GetConsoleScreenBufferInfoEx(HANDLE console, PVOID info)
{
	static const DWORD colors[16] = { 0x0C0C0C, 0xDA3700, 0x0EA113, 0xDD963A, 0x1F0FC5, 0x981788, 0x009CC1, 0xCCCCCC, 0x767676, 0xFF783B, 0x0CC616, 0xD6D661, 0x5648E7, 0x9E00B4, 0xA5F1F9, 0xF2F2F2 };
	PhxScreenInfoEx* whole = (PhxScreenInfoEx*)info;
	if (!PhxIsScreen(console))
		return FALSE;
	if (whole->Bytes != sizeof(PhxScreenInfoEx))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	PhxScreenFacts(&whole->Info);
	whole->PopupAttributes = 0xF5;
	whole->FullscreenSupported = FALSE;
	memcpy(whole->Colors, colors, sizeof(colors));
	return TRUE;
}

// A color goes to the terminal as the escape sequence for it; the background is said too, for a terminal that shows one
PHXAPI BOOL SetConsoleTextAttribute(HANDLE console, WORD attributes)
{
	static const char order[8] = { '0', '4', '2', '6', '1', '5', '3', '7' };
	char text[24];
	if (!PhxIsScreen(console))
		return FALSE;
	if (attributes == s_attributes)
		return TRUE;
	s_attributes = attributes;
	if ((attributes & 0xFF) == 7)
	{
		PhxConsoleEmit("\x1b[m");
		return TRUE;
	}
	int length = 0;
	text[length++] = 0x1B;
	text[length++] = '[';
	text[length++] = (attributes & 0x08) != 0 ? '9' : '3';
	text[length++] = order[attributes & 7];
	text[length++] = ';';
	if ((attributes & 0x80) != 0)
	{
		text[length++] = '1';
		text[length++] = '0';
	}
	else
	{
		text[length++] = '4';
	}
	text[length++] = order[(attributes >> 4) & 7];
	text[length++] = 'm';
	text[length] = 0;
	PhxConsoleEmit(text);
	return TRUE;
}

// The terminal moves its cursor along the line it is on and no further, so that is all that is asked of it; the place is remembered either way
PHXAPI BOOL SetConsoleCursorPosition(HANDLE console, DWORD position)
{
	char text[16];
	SHORT x = (SHORT)(position & 0xFFFF);
	SHORT y = (SHORT)(position >> 16);
	if (!PhxIsScreen(console))
		return FALSE;
	if (x < 0 || y < 0 || x >= s_size.X || y >= s_size.Y)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	EnterCriticalSection(&s_consoleLock);
	BOOL sameRow = y == s_cursor.Y;
	BOOL moved = x != s_cursor.X;
	s_cursor.X = x;
	s_cursor.Y = y;
	LeaveCriticalSection(&s_consoleLock);
	if (sameRow && moved)
	{
		PhxFormat(text, sizeof(text), "\x1b[%dG", x + 1);
		PhxConsoleEmit(text);
	}
	return TRUE;
}

// Filling the whole screen from its first corner is how a program clears it, and so is scrolling everything off the top; a part of the screen cannot be reached and is left as it is
PHXAPI BOOL FillConsoleOutputCharacterW(HANDLE console, wchar_t character, DWORD length, DWORD position, DWORD* written)
{
	(void)character;
	if (!PhxIsScreen(console))
		return FALSE;
	if (position == 0 && length >= (DWORD)s_size.X * (DWORD)s_size.Y)
		PhxClearScreen();
	if (written != NULL)
		*written = length;
	return TRUE;
}

PHXAPI BOOL FillConsoleOutputCharacterA(HANDLE console, char character, DWORD length, DWORD position, DWORD* written)
{
	return FillConsoleOutputCharacterW(console, (wchar_t)character, length, position, written);
}

PHXAPI BOOL FillConsoleOutputAttribute(HANDLE console, WORD attribute, DWORD length, DWORD position, DWORD* written)
{
	(void)attribute;
	(void)position;
	if (!PhxIsScreen(console))
		return FALSE;
	if (written != NULL)
		*written = length;
	return TRUE;
}

// The one scroll there is: the whole screen moved to above its top, which is how a command interpreter clears it, giving a rectangle a row longer than the screen
PHXAPI BOOL ScrollConsoleScreenBufferW(HANDLE console, const void* scroll, const void* clip, DWORD origin, const void* fill)
{
	(void)clip;
	(void)fill;
	const PhxSmallRect* from = (const PhxSmallRect*)scroll;
	SHORT y = (SHORT)(origin >> 16);
	if (!PhxIsScreen(console))
		return FALSE;
	SHORT last = from->Bottom < s_size.Y - 1 ? from->Bottom : (SHORT)(s_size.Y - 1);
	if (from->Top <= 0 && from->Bottom >= s_size.Y - 1 && last + (y - from->Top) < 0)
		PhxClearScreen();
	return TRUE;
}

// The screen is the size the terminal's window makes it: it can be told the size it has and no other
PHXAPI BOOL SetConsoleScreenBufferSize(HANDLE console, DWORD size)
{
	if (!PhxIsScreen(console))
		return FALSE;
	if ((SHORT)(size & 0xFFFF) == s_size.X && (SHORT)(size >> 16) == s_size.Y)
		return TRUE;
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

PHXAPI BOOL SetConsoleWindowInfo(HANDLE console, BOOL absolute, const void* window)
{
	const PhxSmallRect* asked = (const PhxSmallRect*)window;
	if (!PhxIsScreen(console))
		return FALSE;
	if (absolute && asked->Left == 0 && asked->Top == 0 && asked->Right == s_size.X - 1 && asked->Bottom == s_size.Y - 1)
		return TRUE;
	SetLastError(ERROR_INVALID_PARAMETER);
	return FALSE;
}

// The cursor is the terminal's to draw: a quarter of a cell high and showing is what Windows says of a new console
PHXAPI BOOL GetConsoleCursorInfo(HANDLE console, PVOID info)
{
	if (!PhxIsScreen(console))
		return FALSE;
	((DWORD*)info)[0] = 25;
	((DWORD*)info)[1] = TRUE;
	return TRUE;
}

PHXAPI BOOL SetConsoleCursorInfo(HANDLE console, const void* info)
{
	(void)info;
	return PhxIsScreen(console);
}

// A size of nothing is how this one says it failed
PHXAPI DWORD GetLargestConsoleWindowSize(HANDLE console)
{
	if (!PhxIsScreen(console))
		return 0;
	return (DWORD)(WORD)s_size.X | ((DWORD)(WORD)s_size.Y << 16);
}

// The next key of the line. Enter's line feed is not one, nor is a character past the first plane. Called with the keys' lock held
static BOOL PhxNextKey(DWORD* code)
{
	while (s_lineAt < s_lineLength)
	{
		*code = PhxNextCharacter();
		if (*code < 0x10000 && (*code != '\n' || s_lineAt < s_lineLength))
			return TRUE;
	}
	return FALSE;
}

// A key as the console reports one: a letter or a digit is its own virtual key, and a control character is its letter with Ctrl down unless a key of its own types it
static void PhxKeyRecord(PhxInputRecord* event, DWORD code, BOOL press)
{
	BOOL control = code >= 1 && code <= 26 && code != '\b' && code != '\t' && code != '\r';
	memset(event, 0, sizeof(PhxInputRecord));
	event->EventType = PhxKeyEvent;
	event->KeyDown = press;
	event->RepeatCount = 1;
	if (control)
		event->VirtualKey = (WORD)(code + 'A' - 1);
	else if (code >= 'a' && code <= 'z')
		event->VirtualKey = (WORD)(code - 'a' + 'A');
	else if (code <= ' ' || (code >= '0' && code <= '9') || (code >= 'A' && code <= 'Z'))
		event->VirtualKey = (WORD)code;
	event->Character = (wchar_t)code;
	event->ControlKeys = control ? 0x8 : code >= 'A' && code <= 'Z' ? 0x10 : 0;
}

// Whether what was typed is already in this process, where a wait on the pipe from the terminal does not see it
BOOL PhxConsoleInputHeld(void)
{
	return s_attached && (s_released >= 0 || s_lineAt < s_lineLength || s_pushed >= 0);
}

// What was typed as key events, a press and a release for each key of a line. The line keeps what is only looked at, so a read of characters after a look finds them; a press taken is its character read, and its release is owed to the next call. A call that takes events waits for a line. FALSE when the terminal has gone with nothing typed
static BOOL PhxTakeEvents(HANDLE console, PVOID records, DWORD length, DWORD* read, BOOL keep)
{
	PhxInputRecord* events = (PhxInputRecord*)records;
	DWORD taken = 0;
	DWORD code = 0;
	BOOL gone = FALSE;
	if (read != NULL)
		*read = 0;
	if (!PhxIsKeys(console))
		return FALSE;
	EnterCriticalSection(&s_keysLock);
	if (s_released < 0 && s_lineAt == s_lineLength)
	{
		LONG64 waiting = keep && s_pushed < 0 ? (LONG64)PhxSyscall1(PhxSysPeekPipe, s_keys) : 1;
		gone = waiting < 0 || (waiting > 0 && !PhxReadLine());
	}
	DWORD start = s_lineAt;
	int released = s_released;
	if (released >= 0 && taken < length)
	{
		PhxKeyRecord(&events[taken++], (DWORD)released, FALSE);
		released = -1;
	}
	while (taken < length && PhxNextKey(&code))
	{
		PhxKeyRecord(&events[taken++], code, TRUE);
		if (taken < length)
			PhxKeyRecord(&events[taken++], code, FALSE);
		else
			released = (int)code;
	}
	if (keep)
	{
		s_lineAt = start;
	}
	else
	{
		s_released = released;
		if (s_lineLength - s_lineAt == 1 && s_line[s_lineAt] == '\n')
			s_lineAt = s_lineLength;
	}
	LeaveCriticalSection(&s_keysLock);
	if (read != NULL)
		*read = taken;
	if (gone && !keep)
		PhxTerminalGone();
	if (gone)
		SetLastError(ERROR_BROKEN_PIPE);
	return !gone;
}

PHXAPI BOOL ReadConsoleInputW(HANDLE console, PVOID records, DWORD length, DWORD* read)
{
	return PhxTakeEvents(console, records, length, read, FALSE);
}

PHXAPI BOOL ReadConsoleInputA(HANDLE console, PVOID records, DWORD length, DWORD* read)
{
	return PhxTakeEvents(console, records, length, read, FALSE);
}

PHXAPI BOOL PeekConsoleInputW(HANDLE console, PVOID records, DWORD length, DWORD* read)
{
	return PhxTakeEvents(console, records, length, read, TRUE);
}

PHXAPI BOOL PeekConsoleInputA(HANDLE console, PVOID records, DWORD length, DWORD* read)
{
	return PhxTakeEvents(console, records, length, read, TRUE);
}

PHXAPI BOOL GetNumberOfConsoleInputEvents(HANDLE console, DWORD* count)
{
	PhxInputRecord events[PhxMaxEvents];
	return PhxTakeEvents(console, events, PhxMaxEvents, count, TRUE);
}

// What was typed and not yet read is thrown away, here and in the pipe from the terminal
PHXAPI BOOL FlushConsoleInputBuffer(HANDLE console)
{
	BYTE dropped[256];
	if (!PhxIsKeys(console))
		return FALSE;
	EnterCriticalSection(&s_keysLock);
	s_lineAt = s_lineLength = 0;
	s_pushed = -1;
	s_released = -1;
	s_low = 0;
	for (LONG64 waiting; (waiting = PhxSyscall1(PhxSysPeekPipe, s_keys)) > 0;)
	{
		if (PhxSyscall3(PhxSysReadFile, s_keys, dropped, waiting < (LONG64)sizeof(dropped) ? (ULONG64)waiting : sizeof(dropped)) <= 0)
			break;
	}
	LeaveCriticalSection(&s_keysLock);
	return TRUE;
}

// A console's title is the program's path until one is set; the terminal's window does not show it
PHXAPI DWORD GetConsoleTitleW(wchar_t* title, DWORD size)
{
	if (!s_attached)
	{
		if (size != 0)
			title[0] = 0;
		SetLastError(ERROR_INVALID_HANDLE);
		return 0;
	}
	const wchar_t* text = s_title[0] != 0 ? s_title : g_host.Program->Path;
	DWORD length = (DWORD)wcslen(text);
	if (size != 0)
		PhxWideCopy(title, text, size);
	SetLastError(ERROR_SUCCESS);
	return length < size ? length : size != 0 ? size - 1 : 0;
}

PHXAPI BOOL SetConsoleTitleW(const wchar_t* title)
{
	if (!s_attached)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	PhxWideCopy(s_title, title, MAX_PATH);
	return TRUE;
}

PHXAPI BOOL SetConsoleTitleA(const char* title)
{
	wchar_t* wide = PhxWideFromAnsi(title);
	BOOL set = SetConsoleTitleW(wide);
	free(wide);
	return set;
}

// A process has the console it was started with or none: it cannot take its parent's, which it has already, or have a window of its own made, and one it lets go of is gone
PHXAPI BOOL AttachConsole(DWORD processId)
{
	(void)processId;
	SetLastError(s_attached ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE);
	return FALSE;
}

PHXAPI BOOL AllocConsole(void)
{
	SetLastError(s_attached ? ERROR_ACCESS_DENIED : ERROR_INVALID_HANDLE);
	return FALSE;
}

PHXAPI BOOL FreeConsole(void)
{
	if (!s_attached)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	EnterCriticalSection(&s_consoleLock);
	memset(s_marks, 0, sizeof(s_marks));
	s_attached = FALSE;
	LeaveCriticalSection(&s_consoleLock);
	return TRUE;
}

// Ctrl+C and Ctrl+Break are not sent to anyone yet
PHXAPI BOOL GenerateConsoleCtrlEvent(DWORD event, DWORD group)
{
	(void)event;
	(void)group;
	SetLastError(s_attached ? ERROR_NOT_SUPPORTED : ERROR_INVALID_HANDLE);
	return FALSE;
}

PHXAPI HWND GetConsoleWindow(void)
{
	return NULL;
}

PHXAPI BOOL SetConsoleCP(UINT codePage)
{
	return codePage == 65001;
}

PHXAPI BOOL SetConsoleOutputCP(UINT codePage)
{
	return codePage == 65001;
}

// Which device a file name is: CON, CONIN$ and CONOUT$ are the console and NUL the null device, a colon after the name allowed and a device's prefix before it, and 0 for a name that is a file's. The console's names are devices on their own; NUL is one at the end of a path too, as Windows still has it
int PhxDeviceName(const wchar_t* name)
{
	static const wchar_t* const names[] = { L"CON", L"CONIN$", L"CONOUT$", L"NUL" };
	if (wcsncmp(name, L"\\\\.\\", 4) == 0)
		name += 4;
	const wchar_t* last = name;
	for (const wchar_t* at = name; *at != 0; at++)
	{
		if (*at == '\\' || *at == '/')
			last = at + 1;
	}
	for (int i = 0; i < 4; i++)
	{
		const wchar_t* candidate = i + 1 == PhxNameNul ? last : name;
		size_t length = wcslen(names[i]);
		if (_wcsnicmp(candidate, names[i], length) == 0 && (candidate[length] == 0 || (candidate[length] == ':' && candidate[length + 1] == 0)))
			return i + 1;
	}
	return 0;
}

// The null device opened: it is there in every directory that is, however it is asked for but to be emptied, and the kernel has the device itself, which a child can be handed
static HANDLE PhxOpenNull(const wchar_t* name, DWORD disposition)
{
	LONG64 device = !PhxDeviceDirectory(name) || disposition == TRUNCATE_EXISTING ? 0 : PhxSyscall0(PhxSysOpenNull);
	if (device <= 0)
	{
		SetLastError(disposition == TRUNCATE_EXISTING ? ERROR_INVALID_FUNCTION : ERROR_PATH_NOT_FOUND);
		return INVALID_HANDLE_VALUE;
	}
	PhxMarkDevice((HANDLE)device, PhxNullDevice);
	SetLastError(ERROR_SUCCESS);
	return (HANDLE)device;
}

// CONIN$, CONOUT$ and CON name the console a program has, each open a new handle to the end asked for, CON's by whether it is opened to read or to write; NULL when the name is no device's, and no handle when there is no console or the program was not given that end of it
HANDLE PhxOpenDevice(const wchar_t* name, DWORD access, DWORD disposition)
{
	int which = PhxDeviceName(name);
	if (which == PhxNameNul)
		return PhxOpenNull(name, disposition);
	BOOL keys = which == PhxNameConIn || (which == PhxNameCon && (access & (GENERIC_WRITE | GENERIC_ALL)) == 0);
	BOOL screen = which != 0 && !keys;
	if (!keys && !screen)
		return NULL;
	HANDLE end = !s_attached ? NULL : keys ? s_keys : s_screen;
	LONG64 copy = end != NULL ? PhxSyscall1(PhxSysDuplicateHandle, end) : 0;
	if (copy <= 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return INVALID_HANDLE_VALUE;
	}
	PhxMarkDevice((HANDLE)copy, keys ? PhxConsoleInput : PhxConsoleOutput);
	SetLastError(ERROR_SUCCESS);
	return (HANDLE)copy;
}

// A second handle to what a handle names, in this process: the kernel's for its own objects, and the host's records follow for the files and mappings it knows
BOOL DuplicateHandle(HANDLE sourceProcess, HANDLE source, HANDLE targetProcess, HANDLE* target, DWORD access, BOOL inherit, DWORD options)
{
	(void)access;
	(void)inherit;
	BOOL fromHere = sourceProcess == PhxCurrentProcessHandle || PhxSyscall1(PhxSysGetProcessId, sourceProcess) == (LONG64)GetCurrentProcessId();
	BOOL toHere = target == NULL || targetProcess == PhxCurrentProcessHandle || PhxSyscall1(PhxSysGetProcessId, targetProcess) == (LONG64)GetCurrentProcessId();
	// Another process's handles are out of reach. Closing one there, which is how a shell takes back what a child inherited, has nothing to close: a child here is given its three streams and no more
	if (!fromHere && target == NULL && (options & 1) != 0)
		return TRUE;
	if (!fromHere || !toHere)
	{
		SetLastError(ERROR_ACCESS_DENIED);
		return FALSE;
	}
	if (target == NULL)
		return (options & 1) == 0 || CloseHandle(source);
	LONG64 handle;
	if (source == PhxLogHandle)
		handle = (LONG64)(ULONG_PTR)PhxLogHandle;
	else if (source == PhxCurrentThreadHandle)
		handle = PhxSyscall0(PhxSysOpenCurrentThread);
	else if (source == PhxCurrentProcessHandle)
		handle = PhxSyscall1(PhxSysOpenProcess, GetCurrentProcessId());
	else
		handle = PhxSyscall1(PhxSysDuplicateHandle, source);
	if (handle <= 0)
	{
		SetLastError(ERROR_INVALID_HANDLE);
		return FALSE;
	}
	if (source != PhxLogHandle && source != PhxCurrentThreadHandle && source != PhxCurrentProcessHandle)
	{
		PhxAdoptDuplicate(source, (HANDLE)handle);
		PhxDuplicateSection(source, (HANDLE)handle);
		PhxDeviceDuplicated(source, (HANDLE)handle);
		if (PhxIsAsync(source))
			PhxMarkAsync((HANDLE)handle);
		if ((options & 1) != 0)
			CloseHandle(source);
	}
	*target = (HANDLE)handle;
	return TRUE;
}

PHXAPI BOOL GetHandleInformation(HANDLE handle, DWORD* flags)
{
	(void)handle;
	*flags = 0;
	return TRUE;
}

PHXAPI BOOL SetHandleInformation(HANDLE handle, DWORD mask, DWORD flags)
{
	(void)handle;
	(void)mask;
	(void)flags;
	return TRUE;
}

static BOOL PhxCopyName(const wchar_t* name, wchar_t* buffer, DWORD* size)
{
	DWORD length = (DWORD)wcslen(name);
	if (buffer == NULL || *size <= length)
	{
		*size = length + 1;
		SetLastError(ERROR_MORE_DATA);
		return FALSE;
	}
	memcpy(buffer, name, (length + 1) * sizeof(wchar_t));
	*size = length;
	return TRUE;
}

PHXAPI BOOL GetComputerNameExW(int format, wchar_t* buffer, DWORD* size)
{
	(void)format;
	return PhxCopyName(L"ALLOY", buffer, size);
}

PHXAPI BOOL GetComputerNameW(wchar_t* buffer, DWORD* size)
{
	return PhxCopyName(L"ALLOY", buffer, size);
}

PHXAPI BOOL GetUserNameW(wchar_t* buffer, DWORD* size)
{
	DWORD length = *size;
	BOOL copied = PhxCopyName(L"alloy", buffer, &length);
	*size = copied ? length + 1 : length;
	if (!copied)
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
	return copied;
}

// The profile directory is where USERPROFILE points; the size counts the terminator, as userenv has it
PHXAPI BOOL GetUserProfileDirectoryW(HANDLE token, wchar_t* buffer, DWORD* size)
{
	(void)token;
	DWORD length = *size;
	BOOL copied = PhxCopyName(L"C:\\home", buffer, &length);
	*size = copied ? length + 1 : length;
	if (!copied)
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
	return copied;
}

// One volume, C:, which is the Alloy partition
PHXAPI DWORD GetLogicalDrives(void)
{
	return 1 << 2;
}

PHXAPI DWORD GetLogicalDriveStringsW(DWORD size, wchar_t* buffer)
{
	if (size < 5)
		return 5;
	memcpy(buffer, L"C:\\\0", 5 * sizeof(wchar_t));
	return 4;
}

PHXAPI UINT GetDriveTypeW(const wchar_t* root)
{
	return root == NULL || ((root[0] == 'C' || root[0] == 'c' || root[0] == '\\' || root[0] == '/') ) ? DRIVE_FIXED : DRIVE_NO_ROOT_DIR;
}

PHXAPI DWORD QueryDosDeviceW(const wchar_t* device, wchar_t* target, DWORD size)
{
	static const wchar_t volume[] = L"\\Device\\HarddiskVolume1\0";
	DWORD length = sizeof(volume) / sizeof(wchar_t);
	if (device == NULL || (device[0] != 'C' && device[0] != 'c') || device[1] != ':' || device[2] != 0)
	{
		SetLastError(ERROR_PATH_NOT_FOUND);
		return 0;
	}
	if (size < length)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(target, volume, length * sizeof(wchar_t));
	return length;
}

PHXAPI BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* name, DWORD nameSize, DWORD* serial, DWORD* maximumComponent, DWORD* flags, wchar_t* fileSystem, DWORD fileSystemSize)
{
	(void)root;
	if (name != NULL && nameSize > 5)
		memcpy(name, L"Alloy", 6 * sizeof(wchar_t));
	if (serial != NULL)
		*serial = PhxVolumeSerial;
	if (maximumComponent != NULL)
		*maximumComponent = 255;
	if (flags != NULL)
		*flags = 0x6;
	if (fileSystem != NULL && fileSystemSize > 5)
		memcpy(fileSystem, L"FAT32", 6 * sizeof(wchar_t));
	return TRUE;
}

PHXAPI BOOL GetVolumePathNameW(const wchar_t* fileName, wchar_t* volume, DWORD size)
{
	(void)fileName;
	if (size < 4)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	memcpy(volume, L"C:\\", 4 * sizeof(wchar_t));
	return TRUE;
}

// Fibers are not here, so no thread is one; the stack a handler is promised after an overflow is noted and that is all
PHXAPI BOOL IsThreadAFiber(void)
{
	return FALSE;
}

PHXAPI BOOL SetThreadStackGuarantee(ULONG* size)
{
	static ULONG s_guarantee;
	ULONG previous = s_guarantee;
	if (*size != 0)
		s_guarantee = *size;
	*size = previous;
	return TRUE;
}

// Random bytes for whoever asks, under each of the names Windows has given the request
PHXAPI BOOL ProcessPrng(BYTE* buffer, SIZE_T count)
{
	return BCryptGenRandom(NULL, buffer, (ULONG)count, 2) == 0;
}

PHXAPI BOOLEAN SystemFunction036(PVOID buffer, ULONG count)
{
	return BCryptGenRandom(NULL, (BYTE*)buffer, count, 2) == 0;
}
