// Paths: Windows names to the kernel's and back (C: is the Alloy root, the only drive), full path resolution against the current directory, and the string helpers the host shares
#include "host.h"
#include "crt.h"

void PhxWideCopy(wchar_t* destination, const wchar_t* source, size_t capacity)
{
	size_t i = 0;
	for (; i + 1 < capacity && source[i] != 0; i++)
		destination[i] = source[i];
	if (capacity != 0)
		destination[i] = 0;
}

size_t PhxWideLength(const wchar_t* text)
{
	return wcslen(text);
}

// UTF-8 to UTF-16 and back in blocks the caller frees
wchar_t* PhxWideFromAnsi(const char* text)
{
	if (text == NULL)
		return NULL;
	int length = MultiByteToWideChar(65001, 0, text, -1, NULL, 0);
	wchar_t* wide = (wchar_t*)malloc(((size_t)length + 1) * sizeof(wchar_t));
	MultiByteToWideChar(65001, 0, text, -1, wide, length);
	wide[length] = 0;
	return wide;
}

char* PhxAnsiFromWide(const wchar_t* text)
{
	if (text == NULL)
		return NULL;
	int length = WideCharToMultiByte(65001, 0, text, -1, NULL, 0, NULL, NULL);
	char* bytes = (char*)malloc((size_t)length + 1);
	WideCharToMultiByte(65001, 0, text, -1, bytes, length, NULL, NULL);
	bytes[length] = 0;
	return bytes;
}

static const wchar_t* PhxSkipPrefix(const wchar_t* path)
{
	if (path[0] == '\\' && (path[1] == '\\' || path[1] == '?') && (path[2] == '?' || path[2] == '.') && path[3] == '\\')
		path += 4;
	if (((path[0] | 32) >= 'a' && (path[0] | 32) <= 'z') && path[1] == ':')
		path += 2;
	return path;
}

// The kernel takes either slash and any case, and resolves a relative path against the process's directory itself
int PhxPathToAlloy(const wchar_t* path, char* out, int capacity)
{
	if (path == NULL || capacity < 2)
		return -1;
	const wchar_t* at = PhxSkipPrefix(path);
	int length = 0;
	if (at != path && at[0] == 0)
		out[length++] = at[-1] == ':' && path[0] != '\\' && at == path + 2 ? '.' : '/';
	for (; *at != 0; at++)
	{
		if (length + 1 >= capacity)
			return -1;
		out[length++] = *at < 0x80 ? (char)*at : '?';
	}
	while (length > 1 && (out[length - 1] == '\\' || out[length - 1] == '/'))
		length--;
	out[length] = 0;
	return length;
}

int PhxPathToAlloyA(const char* path, char* out, int capacity)
{
	wchar_t wide[MAX_PATH];
	size_t i = 0;
	for (; path[i] != 0 && i < MAX_PATH - 1; i++)
		wide[i] = (wchar_t)(BYTE)path[i];
	wide[i] = 0;
	return PhxPathToAlloy(wide, out, capacity);
}

int PhxPathToWindows(const char* path, wchar_t* out, int capacity)
{
	int length = 0;
	if (capacity < 4)
		return -1;
	out[length++] = 'C';
	out[length++] = ':';
	if (path[0] != '/' && path[0] != '\\')
		out[length++] = '\\';
	for (; *path != 0 && length + 1 < capacity; path++)
		out[length++] = *path == '/' ? '\\' : (wchar_t)(BYTE)*path;
	out[length] = 0;
	return length;
}

int PhxCurrentDirectory(wchar_t* out, int capacity)
{
	char directory[MAX_PATH];
	LONG64 length = PhxSyscall2(PhxSysGetCurrentDirectory, directory, sizeof(directory) - 1);
	if (length <= 0)
	{
		directory[0] = '/';
		length = 1;
	}
	directory[length] = 0;
	return PhxPathToWindows(directory, out, capacity);
}

// An absolute, tidy "C:\..." from any path form: relative to the current directory, either slash, "." and ".." folded away
int PhxFullPath(const wchar_t* path, wchar_t* out, int capacity)
{
	wchar_t combined[MAX_PATH * 2];
	const wchar_t* at = PhxSkipPrefix(path);
	size_t length = 0;
	if (at[0] != '\\' && at[0] != '/')
	{
		wchar_t current[MAX_PATH];
		PhxCurrentDirectory(current, MAX_PATH);
		PhxWideCopy(combined, current + 2, MAX_PATH);
		length = wcslen(combined);
		if (length == 0 || combined[length - 1] != '\\')
			combined[length++] = '\\';
	}
	for (; *at != 0 && length + 1 < MAX_PATH * 2; at++)
		combined[length++] = *at == '/' ? '\\' : *at;
	combined[length] = 0;

	if (capacity < 4)
		return -1;
	int written = 0;
	out[written++] = 'C';
	out[written++] = ':';
	for (const wchar_t* segment = combined; *segment != 0;)
	{
		while (*segment == '\\')
			segment++;
		const wchar_t* end = segment;
		while (*end != 0 && *end != '\\')
			end++;
		size_t segmentLength = (size_t)(end - segment);
		if (segmentLength == 2 && segment[0] == '.' && segment[1] == '.')
		{
			while (written > 2 && out[written - 1] != '\\')
				written--;
			if (written > 2)
				written--;
		}
		else if (segmentLength != 0 && !(segmentLength == 1 && segment[0] == '.'))
		{
			if (written + (int)segmentLength + 2 > capacity)
				return -1;
			out[written++] = '\\';
			memcpy(out + written, segment, segmentLength * sizeof(wchar_t));
			written += (int)segmentLength;
		}
		segment = end;
	}
	if (written == 2)
		out[written++] = '\\';
	out[written] = 0;
	return written;
}
