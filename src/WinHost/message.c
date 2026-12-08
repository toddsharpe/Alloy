// FormatMessage: the text Windows has for the system's error codes, and a message written by the caller with its numbered inserts put in
#include "host.h"
#include "crt.h"

#define FORMAT_MESSAGE_ALLOCATE_BUFFER 0x100
#define FORMAT_MESSAGE_IGNORE_INSERTS 0x200
#define FORMAT_MESSAGE_FROM_STRING 0x400
#define FORMAT_MESSAGE_FROM_HMODULE 0x800
#define FORMAT_MESSAGE_FROM_SYSTEM 0x1000
#define FORMAT_MESSAGE_ARGUMENT_ARRAY 0x2000
#define FORMAT_MESSAGE_MAX_WIDTH_MASK 0xFF

typedef struct { DWORD Code; const char* Text; } PhxMessage;

static const PhxMessage s_messages[] =
{
	{ 0, "The operation completed successfully." },
	{ 1, "Incorrect function." },
	{ 2, "The system cannot find the file specified." },
	{ 3, "The system cannot find the path specified." },
	{ 4, "The system cannot open the file." },
	{ 5, "Access is denied." },
	{ 6, "The handle is invalid." },
	{ 8, "Not enough memory resources are available to process this command." },
	{ 13, "The data is invalid." },
	{ 14, "Not enough memory resources are available to complete this operation." },
	{ 15, "The system cannot find the drive specified." },
	{ 16, "The directory cannot be removed." },
	{ 17, "The system cannot move the file to a different disk drive." },
	{ 18, "There are no more files." },
	{ 19, "The media is write protected." },
	{ 21, "The device is not ready." },
	{ 31, "A device attached to the system is not functioning." },
	{ 32, "The process cannot access the file because it is being used by another process." },
	{ 33, "The process cannot access the file because another process has locked a portion of the file." },
	{ 38, "Reached the end of the file." },
	{ 39, "The disk is full." },
	{ 50, "The request is not supported." },
	{ 53, "The network path was not found." },
	{ 80, "The file exists." },
	{ 87, "The parameter is incorrect." },
	{ 109, "The pipe has been ended." },
	{ 110, "The system cannot open the device or file specified." },
	{ 112, "There is not enough space on the disk." },
	{ 120, "This function is not supported on this system." },
	{ 122, "The data area passed to a system call is too small." },
	{ 123, "The filename, directory name, or volume label syntax is incorrect." },
	{ 126, "The specified module could not be found." },
	{ 127, "The specified procedure could not be found." },
	{ 145, "The directory is not empty." },
	{ 161, "The specified path is invalid." },
	{ 183, "Cannot create a file when that file already exists." },
	{ 203, "The system could not find the environment option that was entered." },
	{ 206, "The filename or extension is too long." },
	{ 232, "The pipe is being closed." },
	{ 234, "More data is available." },
	{ 258, "The wait operation timed out." },
	{ 259, "No more data is available." },
	{ 267, "The directory name is invalid." },
	{ 288, "Attempt to release mutex not owned by caller." },
	{ 298, "Too many posts were made to a semaphore." },
	{ 317, "The system cannot find message text for message number 0x%1 in the message file for %2." },
	{ 995, "The I/O operation has been aborted because of either a thread exit or an application request." },
	{ 996, "Overlapped I/O event is not in a signaled state." },
	{ 997, "Overlapped I/O operation is in progress." },
	{ 998, "Invalid access to memory location." },
	{ 1168, "Element not found." },
	{ 1223, "The operation was canceled by the user." },
	{ 1460, "This operation returned because the timeout period expired." },
	{ 10035, "A non-blocking socket operation could not be completed immediately." },
	{ 10048, "Only one usage of each socket address (protocol/network address/port) is normally permitted." },
	{ 10054, "An existing connection was forcibly closed by the remote host." },
	{ 10060, "A connection attempt failed because the connected party did not properly respond after a period of time, or established connection failed because connected host has failed to respond." },
	{ 10061, "No connection could be made because the target machine actively refused it." },
};

// The text being built, which grows as it must
typedef struct
{
	wchar_t* Text;
	size_t Length;
	size_t Capacity;
} PhxMessageText;

static void PhxAppend(PhxMessageText* text, const wchar_t* units, size_t count)
{
	if (text->Length + count + 1 > text->Capacity)
	{
		size_t capacity = (text->Length + count + 1) * 2;
		wchar_t* grown = (wchar_t*)realloc(text->Text, capacity * sizeof(wchar_t));
		if (grown == NULL)
			return;
		text->Text = grown;
		text->Capacity = capacity;
	}
	memcpy(text->Text + text->Length, units, count * sizeof(wchar_t));
	text->Length += count;
	text->Text[text->Length] = 0;
}

static void PhxAppendNarrow(PhxMessageText* text, const char* bytes)
{
	wchar_t* wide = PhxWideFromAnsi(bytes);
	if (wide != NULL)
		PhxAppend(text, wide, wcslen(wide));
	free(wide);
}

// One insert: a string by default, in the caller's kind of text, or the argument through printf when the message gives a format between exclamation marks
static void PhxAppendInsert(PhxMessageText* text, ULONG64 argument, const wchar_t* format, size_t formatLength, BOOL narrow)
{
	wchar_t last = formatLength != 0 ? format[formatLength - 1] : 's';
	if (last == 's' || last == 'S')
	{
		BOOL narrowString = (last == 's') == narrow;
		if (argument == 0)
			PhxAppend(text, L"(null)", 6);
		else if (narrowString)
			PhxAppendNarrow(text, (const char*)argument);
		else
			PhxAppend(text, (const wchar_t*)argument, wcslen((const wchar_t*)argument));
		return;
	}
	if (last == 'c' || last == 'C')
	{
		wchar_t unit = (wchar_t)argument;
		PhxAppend(text, &unit, 1);
		return;
	}
	char specification[40];
	char formatted[80];
	size_t length = 0;
	specification[length++] = '%';
	for (size_t i = 0; i < formatLength && length < sizeof(specification) - 1; i++)
		specification[length++] = (char)format[i];
	specification[length] = 0;
	__stdio_common_vsprintf(2, formatted, sizeof(formatted), specification, NULL, (va_list)&argument);
	PhxAppendNarrow(text, formatted);
}

// The message with its escapes and inserts worked out; a %0 ends it there, with no line end after
static void PhxExpand(PhxMessageText* text, const wchar_t* source, DWORD flags, const ULONG64* arguments, BOOL narrow)
{
	BOOL ignoreInserts = (flags & FORMAT_MESSAGE_IGNORE_INSERTS) != 0;
	BOOL oneLine = (flags & FORMAT_MESSAGE_MAX_WIDTH_MASK) == FORMAT_MESSAGE_MAX_WIDTH_MASK;
	for (const wchar_t* at = source; *at != 0; at++)
	{
		if (oneLine && (*at == '\r' || *at == '\n'))
		{
			if (*at == '\r' && at[1] == '\n')
				at++;
			PhxAppend(text, L" ", 1);
			continue;
		}
		if (*at != '%' || ignoreInserts || at[1] == 0)
		{
			PhxAppend(text, at, 1);
			continue;
		}
		at++;
		if (*at == '0')
			return;
		if (*at < '1' || *at > '9')
		{
			if (*at == 'n')
				PhxAppend(text, L"\r\n", 2);
			else
				PhxAppend(text, *at == 't' ? L"\t" : *at == 'b' ? L" " : *at == 'r' ? L"\r" : at, 1);
			continue;
		}
		int number = *at - '0';
		if (at[1] >= '0' && at[1] <= '9')
			number = number * 10 + (*++at - '0');
		const wchar_t* format = NULL;
		size_t formatLength = 0;
		if (at[1] == '!')
		{
			format = at + 2;
			while (format[formatLength] != 0 && format[formatLength] != '!')
				formatLength++;
			at = format[formatLength] == '!' ? format + formatLength : format + formatLength - 1;
		}
		if (arguments != NULL)
			PhxAppendInsert(text, arguments[number - 1], format, formatLength, narrow);
	}
}

// The finished text in a block the caller frees, or NULL with the error set when there is no such message
static wchar_t* PhxBuildMessage(DWORD flags, const void* source, DWORD messageId, DWORD languageId, va_list* arguments, BOOL narrow)
{
	PhxMessageText text = { NULL, 0, 0 };
	wchar_t* pattern = NULL;
	BOOL fromModule = FALSE;
	if ((flags & FORMAT_MESSAGE_FROM_STRING) != 0 && source != NULL)
	{
		pattern = narrow ? PhxWideFromAnsi((const char*)source) : _wcsdup((const wchar_t*)source);
	}
	else if ((flags & FORMAT_MESSAGE_FROM_HMODULE) != 0)
	{
		pattern = PhxModuleMessage((HMODULE)source, messageId, languageId);
		fromModule = pattern == NULL && (flags & FORMAT_MESSAGE_FROM_SYSTEM) == 0;
	}
	if (pattern == NULL && (flags & (FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_FROM_STRING)) == FORMAT_MESSAGE_FROM_SYSTEM)
	{
		for (size_t i = 0; i < sizeof(s_messages) / sizeof(s_messages[0]) && pattern == NULL; i++)
		{
			if (s_messages[i].Code != messageId)
				continue;
			PhxAppendNarrow(&text, s_messages[i].Text);
			PhxAppend(&text, L"\r\n", 2);
			pattern = text.Text;
			memset(&text, 0, sizeof(text));
		}
	}
	if (pattern == NULL)
	{
		if (!fromModule)
			SetLastError(ERROR_MR_MID_NOT_FOUND);
		return NULL;
	}
	// Without the array flag the inserts are a va_list, whose arguments on x64 are the same eight-byte slots an array has
	const ULONG64* inserts = arguments == NULL ? NULL : (flags & FORMAT_MESSAGE_ARGUMENT_ARRAY) != 0 ? (const ULONG64*)arguments : (const ULONG64*)*arguments;
	PhxAppend(&text, L"", 0);
	PhxExpand(&text, pattern, flags, inserts, narrow);
	free(pattern);
	return text.Text;
}

DWORD FormatMessageW(DWORD flags, const void* source, DWORD messageId, DWORD languageId, wchar_t* buffer, DWORD size, va_list* arguments)
{
	wchar_t* text = PhxBuildMessage(flags, source, messageId, languageId, arguments, FALSE);
	if (text == NULL)
		return 0;
	DWORD length = (DWORD)wcslen(text);
	if ((flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) != 0)
	{
		wchar_t* block = (wchar_t*)LocalAlloc(0, ((size_t)(length > size ? length : size) + 1) * sizeof(wchar_t));
		if (block != NULL)
			memcpy(block, text, ((size_t)length + 1) * sizeof(wchar_t));
		*(wchar_t**)buffer = block;
	}
	else if (length < size)
	{
		memcpy(buffer, text, ((size_t)length + 1) * sizeof(wchar_t));
	}
	else
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		length = 0;
	}
	free(text);
	return length;
}

PHXAPI DWORD FormatMessageA(DWORD flags, const void* source, DWORD messageId, DWORD languageId, char* buffer, DWORD size, va_list* arguments)
{
	wchar_t* text = PhxBuildMessage(flags, source, messageId, languageId, arguments, TRUE);
	if (text == NULL)
		return 0;
	char* bytes = PhxAnsiFromWide(text);
	DWORD length = (DWORD)strlen(bytes);
	free(text);
	if ((flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) != 0)
	{
		char* block = (char*)LocalAlloc(0, (size_t)(length > size ? length : size) + 1);
		if (block != NULL)
			memcpy(block, bytes, (size_t)length + 1);
		*(char**)buffer = block;
	}
	else if (length < size)
	{
		memcpy(buffer, bytes, (size_t)length + 1);
	}
	else
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		length = 0;
	}
	free(bytes);
	return length;
}
