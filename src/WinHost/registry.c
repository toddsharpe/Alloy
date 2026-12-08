// The registry: the keys every Windows program expects to find, made in each process as it first asks for one, and over them what programs have written, kept in a file every process reads so that one sees what another wrote
#include "host.h"
#include "crt.h"

#define ERROR_FILE_NOT_FOUND 2
#define ERROR_BAD_NETPATH 53
#define ERROR_BAD_PATHNAME 161
#define ERROR_MORE_DATA 234
#define ERROR_NO_MORE_ITEMS 259
#define ERROR_NOACCESS 998
#define ERROR_KEY_DELETED 1018
#define ERROR_CHILD_MUST_BE_VOLATILE 1021
#define ERROR_PRIVILEGE_NOT_HELD 1314
#define ERROR_DATATYPE_MISMATCH 1629
#define ERROR_UNSUPPORTED_TYPE 1630
#define PhxStatusBufferOverflow ((NTSTATUS)0x80000005)
#define PhxStatusBufferTooSmall ((NTSTATUS)0xC0000023)
#define PhxStatusInvalidParameter ((NTSTATUS)0xC000000D)
#define PhxStatusNotSupported ((NTSTATUS)0xC00000BB)

#define REG_NONE 0
#define REG_SZ 1
#define REG_EXPAND_SZ 2
#define REG_BINARY 3
#define REG_DWORD 4
#define REG_MULTI_SZ 7
#define REG_OPTION_VOLATILE 1
#define REG_CREATED_NEW_KEY 1
#define REG_OPENED_EXISTING_KEY 2
#define RRF_RT_ANY 0xFFFF
#define RRF_NOEXPAND 0x10000000
#define RRF_ZEROONFAILURE 0x20000000

#define PhxKeyAllAccess 0xF003F
#define PhxMaximumAllowed 0x02000000
#define PhxKeyWriteRights (2 | PhxMaximumAllowed | 0x40000000 | 0x10000000)
#define PhxCodePage 65001
#define PhxNoGeneration (~(ULONG64)0)
#define PhxRegistryFile "/etc/registry.reg"
#define PhxRegistryLock "/etc/registry.lock"
#define PhxGenerationLine "; Alloy registry, generation "
#define PhxLastLine "; end\r\n"

#define PhxUser L"HKEY_USERS\\S-1-5-21-0-0-0-1000"
#define PhxSoftware L"HKEY_LOCAL_MACHINE\\SOFTWARE\\"
#define PhxVersion PhxSoftware L"Microsoft\\Windows NT\\CurrentVersion"
#define PhxWindows PhxSoftware L"Microsoft\\Windows\\CurrentVersion"
#define PhxClasses PhxSoftware L"Classes\\"
#define PhxControlSet L"HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\"
#define PhxControl PhxControlSet L"Control\\"
#define PhxEnvironment PhxControl L"Session Manager\\Environment"
#define PhxProcessors L"HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor"
#define PhxInternational PhxUser L"\\Control Panel\\International"

DWORD ExpandEnvironmentStringsW(const wchar_t* source, wchar_t* destination, DWORD size);
BOOL GetComputerNameW(wchar_t* buffer, DWORD* size);

// A value every process starts with is BuiltIn; Changed when a program wrote over it and Deleted when one removed it, which are what the file has to say about it
typedef struct PhxValue
{
	struct PhxValue* Next;
	wchar_t* Name;
	BYTE* Data;
	DWORD Type;
	DWORD Size;
	BOOL BuiltIn;
	BOOL Changed;
	BOOL Deleted;
} PhxValue;

// A key every process starts with stays where it is when a program deletes it, marked Deleted, so that the file can say it is gone
typedef struct PhxKey
{
	struct PhxKey* Parent;
	struct PhxKey* Next;
	struct PhxKey* Children;
	PhxValue* Values;
	wchar_t* Name;
	FILETIME Written;
	BOOL BuiltIn;
	BOOL Deleted;
	BOOL Volatile;
} PhxKey;

// A handle is a path, followed again at each call: the keys are made anew whenever another process has changed the file
typedef struct PhxOpenKey
{
	struct PhxOpenKey* Next;
	wchar_t* Path;
	DWORD Access;
} PhxOpenKey;

typedef struct { char* Bytes; size_t Length; size_t Capacity; } PhxWriter;
typedef struct { const wchar_t* Path; const wchar_t* Name; DWORD Type; const wchar_t* Text; DWORD Number; } PhxDefault;
typedef struct { DWORD Handle; const wchar_t* Path; } PhxRoot;

// The handles Windows defines and the keys they stand for; the current user is one of the users, and the classes and the configuration are parts of the machine's
static const PhxRoot s_roots[] =
{
	{ 0x80000000, PhxSoftware L"Classes" },
	{ 0x80000001, PhxUser },
	{ 0x80000002, L"HKEY_LOCAL_MACHINE" },
	{ 0x80000003, L"HKEY_USERS" },
	{ 0x80000005, PhxControlSet L"Hardware Profiles\\Current" },
	{ 0x80000007, PhxUser L"\\Software\\Classes\\Local Settings" },
};

// What every process finds before any program has written: a row with no name makes its key alone, and one with no text is a number
static const PhxDefault s_defaults[] =
{
	{ PhxVersion, L"ProductName", REG_SZ, L"Windows 10 Pro", 0 },
	{ PhxVersion, L"EditionID", REG_SZ, L"Professional", 0 },
	{ PhxVersion, L"InstallationType", REG_SZ, L"Client", 0 },
	{ PhxVersion, L"CurrentVersion", REG_SZ, L"6.3", 0 },
	{ PhxVersion, L"CurrentBuild", REG_SZ, L"19045", 0 },
	{ PhxVersion, L"CurrentBuildNumber", REG_SZ, L"19045", 0 },
	{ PhxVersion, L"CurrentMajorVersionNumber", REG_DWORD, NULL, 10 },
	{ PhxVersion, L"CurrentMinorVersionNumber", REG_DWORD, NULL, 0 },
	{ PhxVersion, L"ReleaseId", REG_SZ, L"2009", 0 },
	{ PhxVersion, L"DisplayVersion", REG_SZ, L"22H2", 0 },
	{ PhxVersion, L"CurrentType", REG_SZ, L"Multiprocessor Free", 0 },
	{ PhxVersion, L"SystemRoot", REG_SZ, L"C:\\Windows", 0 },
	{ PhxVersion, L"PathName", REG_SZ, L"C:\\Windows", 0 },
	{ PhxVersion, L"RegisteredOwner", REG_SZ, L"alloy", 0 },
	{ PhxWindows, L"ProgramFilesDir", REG_SZ, L"C:\\Program Files", 0 },
	{ PhxWindows, L"CommonFilesDir", REG_SZ, L"C:\\Program Files\\Common Files", 0 },
	{ PhxWindows, L"ProgramFilesDir (x86)", REG_SZ, L"C:\\Program Files (x86)", 0 },
	{ PhxWindows, L"CommonFilesDir (x86)", REG_SZ, L"C:\\Program Files (x86)\\Common Files", 0 },
	{ PhxWindows, L"ProgramW6432Dir", REG_SZ, L"C:\\Program Files", 0 },
	{ PhxWindows, L"CommonW6432Dir", REG_SZ, L"C:\\Program Files\\Common Files", 0 },
	{ PhxSoftware L"Microsoft\\Command Processor", L"EnableExtensions", REG_DWORD, NULL, 1 },
	{ PhxSoftware L"Microsoft\\Command Processor", L"DefaultColor", REG_DWORD, NULL, 0 },
	{ PhxSoftware L"Microsoft\\Command Processor", L"CompletionChar", REG_DWORD, NULL, 0x40 },
	{ PhxSoftware L"Microsoft\\Command Processor", L"PathCompletionChar", REG_DWORD, NULL, 0x40 },
	{ PhxSoftware L"Microsoft\\Cryptography", L"MachineGuid", REG_SZ, L"a110f00d-0000-4000-8000-000000000001", 0 },
	{ PhxSoftware L"Policies\\Microsoft", NULL, REG_NONE, NULL, 0 },
	{ PhxClasses L".txt", L"", REG_SZ, L"txtfile", 0 },
	{ PhxClasses L".txt", L"Content Type", REG_SZ, L"text/plain", 0 },
	{ PhxClasses L".txt", L"PerceivedType", REG_SZ, L"text", 0 },
	{ PhxClasses L".exe", L"", REG_SZ, L"exefile", 0 },
	{ PhxClasses L".exe", L"Content Type", REG_SZ, L"application/x-msdownload", 0 },
	{ PhxClasses L".com", L"", REG_SZ, L"comfile", 0 },
	{ PhxClasses L".bat", L"", REG_SZ, L"batfile", 0 },
	{ PhxClasses L".cmd", L"", REG_SZ, L"cmdfile", 0 },
	{ PhxClasses L".dll", L"", REG_SZ, L"dllfile", 0 },
	{ PhxClasses L"txtfile", L"", REG_SZ, L"Text Document", 0 },
	{ PhxClasses L"dllfile", L"", REG_SZ, L"Application Extension", 0 },
	{ PhxClasses L"exefile", L"", REG_SZ, L"Application", 0 },
	{ PhxClasses L"exefile\\shell\\open\\command", L"", REG_SZ, L"\"%1\" %*", 0 },
	{ PhxClasses L"comfile", L"", REG_SZ, L"MS-DOS Application", 0 },
	{ PhxClasses L"comfile\\shell\\open\\command", L"", REG_SZ, L"\"%1\" %*", 0 },
	{ PhxClasses L"batfile", L"", REG_SZ, L"Windows Batch File", 0 },
	{ PhxClasses L"batfile\\shell\\open\\command", L"", REG_SZ, L"\"%1\" %*", 0 },
	{ PhxClasses L"cmdfile", L"", REG_SZ, L"Windows Command Script", 0 },
	{ PhxClasses L"cmdfile\\shell\\open\\command", L"", REG_SZ, L"\"%1\" %*", 0 },
	{ PhxControl L"Nls\\CodePage", L"MACCP", REG_SZ, L"10000", 0 },
	{ PhxControl L"Nls\\Language", L"Default", REG_SZ, L"0409", 0 },
	{ PhxControl L"Nls\\Language", L"InstallLanguage", REG_SZ, L"0409", 0 },
	{ PhxControl L"Nls\\Locale", L"", REG_SZ, L"00000409", 0 },
	{ PhxEnvironment, L"ComSpec", REG_EXPAND_SZ, L"C:\\bin\\cmd.exe", 0 },
	{ PhxEnvironment, L"OS", REG_SZ, L"Windows_NT", 0 },
	{ PhxEnvironment, L"Path", REG_EXPAND_SZ, L"C:\\bin;%SystemRoot%\\System32", 0 },
	{ PhxEnvironment, L"PATHEXT", REG_SZ, L".COM;.EXE;.BAT;.CMD", 0 },
	{ PhxEnvironment, L"PROCESSOR_ARCHITECTURE", REG_SZ, L"AMD64", 0 },
	{ PhxEnvironment, L"TEMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ PhxEnvironment, L"TMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ PhxEnvironment, L"windir", REG_EXPAND_SZ, L"%SystemRoot%", 0 },
	{ PhxControl L"ProductOptions", L"ProductType", REG_SZ, L"WinNT", 0 },
	{ PhxControl L"FileSystem", L"LongPathsEnabled", REG_DWORD, NULL, 0 },
	{ PhxControl L"TimeZoneInformation", L"Bias", REG_DWORD, NULL, 0 },
	{ PhxControl L"TimeZoneInformation", L"ActiveTimeBias", REG_DWORD, NULL, 0 },
	{ PhxControl L"TimeZoneInformation", L"StandardBias", REG_DWORD, NULL, 0 },
	{ PhxControl L"TimeZoneInformation", L"DaylightBias", REG_DWORD, NULL, 0 },
	{ PhxControl L"TimeZoneInformation", L"TimeZoneKeyName", REG_SZ, L"UTC", 0 },
	{ PhxControl L"TimeZoneInformation", L"StandardName", REG_SZ, L"Coordinated Universal Time", 0 },
	{ PhxControl L"TimeZoneInformation", L"DaylightName", REG_SZ, L"Coordinated Universal Time", 0 },
	{ PhxControlSet L"Services\\Tcpip\\Parameters", L"Domain", REG_SZ, L"", 0 },
	{ PhxControlSet L"Hardware Profiles\\Current\\Software", NULL, REG_NONE, NULL, 0 },
	{ PhxControlSet L"Hardware Profiles\\Current\\System", NULL, REG_NONE, NULL, 0 },
	{ L"HKEY_USERS\\.DEFAULT\\Environment", L"TEMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ L"HKEY_USERS\\.DEFAULT\\Environment", L"TMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ L"HKEY_USERS\\.DEFAULT\\Software", NULL, REG_NONE, NULL, 0 },
	{ PhxUser L"\\Environment", L"TEMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ PhxUser L"\\Environment", L"TMP", REG_EXPAND_SZ, L"%SystemDrive%\\tmp", 0 },
	{ PhxUser L"\\Software\\Microsoft", NULL, REG_NONE, NULL, 0 },
	{ PhxUser L"\\Software\\Classes\\Local Settings", NULL, REG_NONE, NULL, 0 },
	{ PhxUser L"\\Console", NULL, REG_NONE, NULL, 0 },
	{ PhxUser L"\\Control Panel\\Desktop", NULL, REG_NONE, NULL, 0 },
	{ PhxUser L"\\Keyboard Layout\\Preload", L"1", REG_SZ, L"00000409", 0 },
	{ PhxInternational, L"LocaleName", REG_SZ, L"en-US", 0 },
	{ PhxInternational, L"Locale", REG_SZ, L"00000409", 0 },
	{ PhxInternational, L"sLanguage", REG_SZ, L"ENU", 0 },
	{ PhxInternational, L"sCountry", REG_SZ, L"United States", 0 },
	{ PhxInternational, L"sShortDate", REG_SZ, L"M/d/yyyy", 0 },
	{ PhxInternational, L"sLongDate", REG_SZ, L"dddd, MMMM d, yyyy", 0 },
	{ PhxInternational, L"sTimeFormat", REG_SZ, L"h:mm:ss tt", 0 },
	{ PhxInternational, L"sShortTime", REG_SZ, L"h:mm tt", 0 },
	{ PhxInternational, L"sDate", REG_SZ, L"/", 0 },
	{ PhxInternational, L"sTime", REG_SZ, L":", 0 },
	{ PhxInternational, L"s1159", REG_SZ, L"AM", 0 },
	{ PhxInternational, L"s2359", REG_SZ, L"PM", 0 },
	{ PhxInternational, L"sDecimal", REG_SZ, L".", 0 },
	{ PhxInternational, L"sThousand", REG_SZ, L",", 0 },
	{ PhxInternational, L"sList", REG_SZ, L",", 0 },
	{ PhxInternational, L"sCurrency", REG_SZ, L"$", 0 },
	{ PhxInternational, L"sNegativeSign", REG_SZ, L"-", 0 },
	{ PhxInternational, L"iMeasure", REG_SZ, L"1", 0 },
	{ PhxInternational, L"iDate", REG_SZ, L"0", 0 },
	{ PhxInternational, L"iTime", REG_SZ, L"0", 0 },
	{ PhxInternational, L"iFirstDayOfWeek", REG_SZ, L"6", 0 },
};

static CRITICAL_SECTION s_lock;
static PhxKey* s_root;
static PhxOpenKey* s_open;
static ULONG64 s_generation;
static LONG64 s_fileLock;
static BOOL s_changed;
static BOOL s_building;

void PhxInitializeRegistry(void)
{
	InitializeCriticalSection(&s_lock);
}

static BOOL PhxIsText(DWORD type)
{
	return type == REG_SZ || type == REG_EXPAND_SZ || type == REG_MULTI_SZ;
}

// Names are told apart without regard to case, and put in order that way too
static int PhxCompareNames(const wchar_t* left, size_t leftLength, const wchar_t* right, size_t rightLength)
{
	for (size_t i = 0; i < leftLength && i < rightLength; i++)
	{
		wint_t a = towupper(left[i]);
		wint_t b = towupper(right[i]);
		if (a != b)
			return a < b ? -1 : 1;
	}
	return leftLength == rightLength ? 0 : leftLength < rightLength ? -1 : 1;
}

// The child of a key by name; one a program deleted is found only by whoever asks for those too
static PhxKey* PhxFindChild(PhxKey* key, const wchar_t* name, size_t length, BOOL deleted)
{
	for (PhxKey* child = key->Children; child != NULL; child = child->Next)
	{
		int order = PhxCompareNames(child->Name, wcslen(child->Name), name, length);
		if (order == 0)
			return child->Deleted && !deleted ? NULL : child;
		if (order > 0)
			break;
	}
	return NULL;
}

// Children are kept in the order Windows lists them, by name
static void PhxLinkChild(PhxKey* key, PhxKey* child)
{
	PhxKey** link = &key->Children;
	size_t length = wcslen(child->Name);
	while (*link != NULL && PhxCompareNames((*link)->Name, wcslen((*link)->Name), child->Name, length) < 0)
		link = &(*link)->Next;
	child->Parent = key;
	child->Next = *link;
	*link = child;
}

static void PhxUnlinkChild(PhxKey* child)
{
	for (PhxKey** link = &child->Parent->Children; *link != NULL; link = &(*link)->Next)
	{
		if (*link == child)
		{
			*link = child->Next;
			break;
		}
	}
}

static PhxKey* PhxAddChild(PhxKey* key, const wchar_t* name, size_t length, BOOL isVolatile)
{
	PhxKey* child = calloc(1, sizeof(PhxKey));
	wchar_t* copy = malloc((length + 1) * sizeof(wchar_t));
	if (child == NULL || copy == NULL)
	{
		free(child);
		free(copy);
		return NULL;
	}
	memcpy(copy, name, length * sizeof(wchar_t));
	copy[length] = 0;
	child->Name = copy;
	child->BuiltIn = s_building;
	child->Volatile = isVolatile;
	GetSystemTimeAsFileTime(&child->Written);
	PhxLinkChild(key, child);
	return child;
}

static PhxValue* PhxFindValue(PhxKey* key, const wchar_t* name, BOOL deleted)
{
	if (name == NULL)
		name = L"";
	for (PhxValue* value = key->Values; value != NULL; value = value->Next)
	{
		if (_wcsicmp(value->Name, name) == 0)
			return value->Deleted && !deleted ? NULL : value;
	}
	return NULL;
}

// Sets a value, a new one going after the others: Windows lists values in the order they were made
static LONG PhxStoreValue(PhxKey* key, const wchar_t* name, DWORD type, const void* data, DWORD size)
{
	PhxValue* value = PhxFindValue(key, name, TRUE);
	BYTE* copy = malloc(size > 0 ? size : 1);
	if (copy == NULL)
		return ERROR_NOT_ENOUGH_MEMORY;
	if (size > 0)
		memcpy(copy, data, size);
	if (value == NULL)
	{
		value = calloc(1, sizeof(PhxValue));
		wchar_t* copyName = value != NULL ? _wcsdup(name != NULL ? name : L"") : NULL;
		if (copyName == NULL)
		{
			free(value);
			free(copy);
			return ERROR_NOT_ENOUGH_MEMORY;
		}
		value->Name = copyName;
		value->BuiltIn = s_building;
		PhxValue** link = &key->Values;
		while (*link != NULL)
			link = &(*link)->Next;
		*link = value;
	}
	else
	{
		free(value->Data);
		value->Changed = value->BuiltIn && !s_building;
		value->Deleted = FALSE;
	}
	value->Data = copy;
	value->Type = type;
	value->Size = size;
	GetSystemTimeAsFileTime(&key->Written);
	return ERROR_SUCCESS;
}

// Removes a value; one every process starts with stays as a mark that it is gone
static void PhxDropValue(PhxKey* key, PhxValue* value)
{
	if (value->BuiltIn)
	{
		free(value->Data);
		value->Data = NULL;
		value->Size = 0;
		value->Deleted = TRUE;
		return;
	}
	for (PhxValue** link = &key->Values; *link != NULL; link = &(*link)->Next)
	{
		if (*link == value)
		{
			*link = value->Next;
			break;
		}
	}
	free(value->Name);
	free(value->Data);
	free(value);
}

// Frees a key that is in no list any more, with its values and everything below it
static void PhxFreeKey(PhxKey* key)
{
	while (key->Children != NULL)
	{
		PhxKey* child = key->Children;
		key->Children = child->Next;
		PhxFreeKey(child);
	}
	while (key->Values != NULL)
	{
		PhxValue* value = key->Values;
		key->Values = value->Next;
		free(value->Name);
		free(value->Data);
		free(value);
	}
	free(key->Name);
	free(key);
}

// Empties a key of its values and of the keys below it
static void PhxEmptyKey(PhxKey* key);

// Removes a key and all below it; one every process starts with stays as a mark that it is gone, and so do those of its values and children that were there from the start
static void PhxRemoveKey(PhxKey* key)
{
	if (!key->BuiltIn)
	{
		PhxUnlinkChild(key);
		PhxFreeKey(key);
		return;
	}
	PhxEmptyKey(key);
	key->Deleted = TRUE;
}

static void PhxEmptyKey(PhxKey* key)
{
	PhxKey* nextKey;
	PhxValue* nextValue;
	for (PhxKey* child = key->Children; child != NULL; child = nextKey)
	{
		nextKey = child->Next;
		if (!child->Deleted)
			PhxRemoveKey(child);
	}
	for (PhxValue* value = key->Values; value != NULL; value = nextValue)
	{
		nextValue = value->Next;
		PhxDropValue(key, value);
	}
}

static BOOL PhxHasChildren(const PhxKey* key)
{
	for (const PhxKey* child = key->Children; child != NULL; child = child->Next)
	{
		if (!child->Deleted)
			return TRUE;
	}
	return FALSE;
}

// Follows a path of names down from a key, making what is missing when asked to; empty names between backslashes are passed over, as Windows passes over them
static LONG PhxWalk(PhxKey* key, const wchar_t* path, BOOL create, BOOL isVolatile, PhxKey** found, BOOL* made)
{
	if (made != NULL)
		*made = FALSE;
	while (path != NULL && *path != 0)
	{
		size_t length = 0;
		while (path[length] != 0 && path[length] != '\\')
			length++;
		if (length > 255)
			return create ? ERROR_INVALID_PARAMETER : ERROR_FILE_NOT_FOUND;
		PhxKey* child = length > 0 ? PhxFindChild(key, path, length, create) : key;
		if (child == NULL && !create)
			return ERROR_FILE_NOT_FOUND;
		if (child == NULL || child->Deleted)
		{
			if (key->Volatile && !isVolatile && !s_building)
				return ERROR_CHILD_MUST_BE_VOLATILE;
			if (child == NULL && (child = PhxAddChild(key, path, length, isVolatile || key->Volatile)) == NULL)
				return ERROR_NOT_ENOUGH_MEMORY;
			child->Deleted = FALSE;
			if (made != NULL)
				*made = TRUE;
		}
		key = child;
		path += length;
		if (*path == '\\')
			path++;
	}
	*found = key;
	return ERROR_SUCCESS;
}

// The names from the top down to a key, with backslashes between
static wchar_t* PhxKeyPath(const PhxKey* key)
{
	size_t length = 1;
	for (const PhxKey* at = key; at->Parent != NULL; at = at->Parent)
		length += wcslen(at->Name) + 1;
	wchar_t* path = malloc(length * sizeof(wchar_t));
	if (path == NULL)
		return NULL;
	size_t end = length > 1 ? length - 2 : 0;
	path[end] = 0;
	for (const PhxKey* at = key; at->Parent != NULL; at = at->Parent)
	{
		size_t part = wcslen(at->Name);
		end -= part;
		memcpy(path + end, at->Name, part * sizeof(wchar_t));
		if (at->Parent->Parent != NULL)
			path[--end] = '\\';
	}
	return path;
}

static void PhxPut(PhxWriter* writer, const char* bytes, size_t count)
{
	if (writer->Length + count > writer->Capacity)
	{
		size_t capacity = (writer->Capacity + count) * 2 + 4096;
		char* grown = realloc(writer->Bytes, capacity);
		if (grown == NULL)
			return;
		writer->Bytes = grown;
		writer->Capacity = capacity;
	}
	memcpy(writer->Bytes + writer->Length, bytes, count);
	writer->Length += count;
}

static void PhxPutText(PhxWriter* writer, const char* text)
{
	PhxPut(writer, text, strlen(text));
}

// UTF-16 as UTF-8, half of a pair alone written as it is so that it reads back the same; between quotes a backslash goes before a quote or a backslash
static void PhxPutWide(PhxWriter* writer, const wchar_t* chars, size_t count, BOOL quoted)
{
	for (size_t i = 0; i < count; i++)
	{
		DWORD c = chars[i];
		char bytes[5];
		size_t length = 0;
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < count && chars[i + 1] >= 0xDC00 && chars[i + 1] < 0xE000)
			c = 0x10000 + ((c - 0xD800) << 10) + (chars[++i] - 0xDC00);
		if (quoted && (c == '"' || c == '\\'))
			bytes[length++] = '\\';
		if (c < 0x80)
			bytes[length++] = (char)c;
		else if (c < 0x800)
			bytes[length++] = (char)(0xC0 | (c >> 6));
		else if (c < 0x10000)
			bytes[length++] = (char)(0xE0 | (c >> 12));
		else
			bytes[length++] = (char)(0xF0 | (c >> 18));
		if (c >= 0x10000)
			bytes[length++] = (char)(0x80 | ((c >> 12) & 0x3F));
		if (c >= 0x800)
			bytes[length++] = (char)(0x80 | ((c >> 6) & 0x3F));
		if (c >= 0x80)
			bytes[length++] = (char)(0x80 | (c & 0x3F));
		PhxPut(writer, bytes, length);
	}
}

// UTF-8 back to UTF-16, which is never more units than there were bytes
static wchar_t* PhxDecode(const char* bytes, size_t count, size_t* length)
{
	wchar_t* chars = malloc((count + 1) * sizeof(wchar_t));
	size_t made = 0;
	if (chars == NULL)
		return NULL;
	for (size_t i = 0; i < count;)
	{
		BYTE lead = (BYTE)bytes[i++];
		int more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
		DWORD c = more > 0 ? (DWORD)(lead & (0x3F >> more)) : lead;
		for (; more > 0 && i < count && ((BYTE)bytes[i] & 0xC0) == 0x80; more--)
			c = (c << 6) | ((BYTE)bytes[i++] & 0x3F);
		if (c >= 0x10000)
		{
			chars[made++] = (wchar_t)(0xD800 + ((c - 0x10000) >> 10));
			c = 0xDC00 + ((c - 0x10000) & 0x3FF);
		}
		chars[made++] = (wchar_t)c;
	}
	chars[made] = 0;
	*length = made;
	return chars;
}

static BOOL PhxHasLineBreak(const wchar_t* text)
{
	for (; *text != 0; text++)
	{
		if (*text == '\r' || *text == '\n')
			return TRUE;
	}
	return FALSE;
}

// A value as a line of the file, in the manner of a .reg file: text between quotes when it is text and nothing else, a number as dword, anything else as its bytes; a minus says the value was deleted
static void PhxWriteValue(PhxWriter* writer, const PhxValue* value)
{
	static const char digits[] = "0123456789abcdef";
	const wchar_t* text = (const wchar_t*)value->Data;
	size_t chars = value->Size / sizeof(wchar_t);
	char number[32];
	BOOL plain = !value->Deleted && (value->Type == REG_SZ || value->Type == REG_EXPAND_SZ) && value->Size % sizeof(wchar_t) == 0 && chars > 0 && text[chars - 1] == 0;
	for (size_t i = 0; plain && i + 1 < chars; i++)
		plain = text[i] != 0 && text[i] != '\r' && text[i] != '\n';
	if (value->Name[0] == 0)
	{
		PhxPutText(writer, "@=");
	}
	else
	{
		PhxPutText(writer, "\"");
		PhxPutWide(writer, value->Name, wcslen(value->Name), TRUE);
		PhxPutText(writer, "\"=");
	}
	if (value->Deleted)
	{
		PhxPutText(writer, "-");
	}
	else if (plain)
	{
		PhxPutText(writer, value->Type == REG_SZ ? "\"" : "expand:\"");
		PhxPutWide(writer, text, chars - 1, TRUE);
		PhxPutText(writer, "\"");
	}
	else if (value->Type == REG_DWORD && value->Size == 4)
	{
		PhxFormat(number, sizeof(number), "dword:%08x", *(const DWORD*)value->Data);
		PhxPutText(writer, number);
	}
	else
	{
		PhxFormat(number, sizeof(number), value->Type == REG_BINARY ? "hex:" : "hex(%x):", value->Type);
		PhxPutText(writer, number);
		for (DWORD i = 0; i < value->Size; i++)
		{
			number[0] = ',';
			number[1] = digits[value->Data[i] >> 4];
			number[2] = digits[value->Data[i] & 15];
			PhxPut(writer, i == 0 ? number + 1 : number, i == 0 ? 2 : 3);
		}
	}
	PhxPutText(writer, "\r\n");
}

// A key's lines in the file, and those of the keys below it: only what differs from what every process starts with, and nothing volatile, which lives in one process alone
static void PhxWriteKey(PhxWriter* writer, const PhxKey* key)
{
	if (key->Volatile || PhxHasLineBreak(key->Name))
		return;
	BOOL differs = key->Parent != NULL && (!key->BuiltIn || key->Deleted);
	for (const PhxValue* value = key->Values; value != NULL && !differs; value = value->Next)
		differs = !value->BuiltIn || value->Changed || value->Deleted;
	wchar_t* path = differs ? PhxKeyPath(key) : NULL;
	BOOL named = path != NULL;
	if (named)
	{
		PhxPutText(writer, key->Deleted ? "[-" : "[");
		PhxPutWide(writer, path, wcslen(path), FALSE);
		PhxPutText(writer, "]\r\n");
		free(path);
	}
	if (key->Deleted)
		return;
	for (const PhxValue* value = key->Values; value != NULL && named; value = value->Next)
	{
		if ((!value->BuiltIn || value->Changed || value->Deleted) && !PhxHasLineBreak(value->Name))
			PhxWriteValue(writer, value);
	}
	for (const PhxKey* child = key->Children; child != NULL; child = child->Next)
		PhxWriteKey(writer, child);
}

static LONG64 PhxOpenFile(const char* path, ULONG64 access, ULONG64 create)
{
	return PhxSyscall4(PhxSysOpenFile, path, strlen(path), access, create);
}

// The kernel lets one process at a time write a file, which makes a file held open for writing a lock between processes: whoever changes the registry holds it from reading the file to writing it back
static LONG64 PhxLockFile(void)
{
	for (int attempt = 0; attempt < 3000; attempt++)
	{
		LONG64 file = PhxOpenFile(PhxRegistryLock, PhxFileWrite, PhxOpenAlways);
		if (file > 0)
			return file;
		LONG64 probe = PhxOpenFile(PhxRegistryLock, PhxFileRead, PhxOpenExisting);
		if (probe <= 0 && attempt > 0)
			break;
		if (probe > 0)
			PhxSyscall1(PhxSysCloseHandle, probe);
		else
			PhxSyscall2(PhxSysCreateDirectory, "/etc", 4);
		Sleep(1);
	}
	return 0;
}

// The generation a file's first line gives: none for a file that does not say, which is one being written at this moment or one cut short
static ULONG64 PhxParseGeneration(const char* text)
{
	ULONG64 generation = 0;
	if (strncmp(text, PhxGenerationLine, sizeof(PhxGenerationLine) - 1) != 0)
		return PhxNoGeneration;
	const char* digit = text + sizeof(PhxGenerationLine) - 1;
	while (*digit >= '0' && *digit <= '9')
		generation = generation * 10 + (ULONG64)(*digit++ - '0');
	return *digit == '\r' ? generation : PhxNoGeneration;
}

// The generation of the file as it is now, 0 when there is no file
static ULONG64 PhxFileGeneration(void)
{
	char head[64];
	LONG64 file = PhxOpenFile(PhxRegistryFile, PhxFileRead, PhxOpenExisting);
	if (file <= 0)
		return 0;
	LONG64 read = PhxSyscall3(PhxSysReadFile, file, head, sizeof(head) - 1);
	PhxSyscall1(PhxSysCloseHandle, file);
	head[read > 0 ? read : 0] = 0;
	return PhxParseGeneration(head);
}

// The whole file with a terminator after it; NULL when there is none
static char* PhxReadRegistry(size_t* length)
{
	LONG64 file = PhxOpenFile(PhxRegistryFile, PhxFileRead, PhxOpenExisting);
	if (file <= 0)
		return NULL;
	LONG64 size = PhxSyscall1(PhxSysGetFileSize, file);
	size_t total = 0;
	char* text = malloc((size_t)(size > 0 ? size : 0) + 1);
	while (text != NULL && (LONG64)total < size)
	{
		LONG64 read = PhxSyscall3(PhxSysReadFile, file, text + total, (size_t)size - total);
		if (read <= 0)
			break;
		total += (size_t)read;
	}
	PhxSyscall1(PhxSysCloseHandle, file);
	if (text != NULL)
		text[total] = 0;
	*length = total;
	return text;
}

// Writes the file whole under the next generation, which is how every other process learns there is something new to read
static void PhxSave(void)
{
	PhxWriter writer = { NULL, 0, 0 };
	char head[64];
	ULONG64 next = s_generation == PhxNoGeneration ? 1 : s_generation + 1;
	PhxFormat(head, sizeof(head), PhxGenerationLine "%llu\r\n", next);
	PhxPutText(&writer, head);
	PhxPutText(&writer, "; What programs have written over the keys every process starts with; rewritten whole at each change\r\n");
	PhxWriteKey(&writer, s_root);
	PhxPutText(&writer, PhxLastLine);
	s_changed = FALSE;
	// The kernel does not empty a file another process has open, as one reading it has for a moment
	for (int attempt = 0; attempt < 1000; attempt++)
	{
		LONG64 file = PhxOpenFile(PhxRegistryFile, PhxFileWrite, PhxCreateAlways);
		if (file > 0)
		{
			for (size_t total = 0; total < writer.Length;)
			{
				LONG64 wrote = PhxSyscall3(PhxSysWriteFile, file, writer.Bytes + total, writer.Length - total);
				if (wrote <= 0)
					break;
				total += (size_t)wrote;
			}
			PhxSyscall1(PhxSysCloseHandle, file);
			s_generation = next;
			break;
		}
		LONG64 probe = PhxOpenFile(PhxRegistryFile, PhxFileRead, PhxOpenExisting);
		if (probe <= 0 && attempt > 0)
			break;
		if (probe > 0)
			PhxSyscall1(PhxSysCloseHandle, probe);
		Sleep(1);
	}
	free(writer.Bytes);
}

static int PhxHexDigit(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Reads text between quotes, taking away the backslash before a quote or a backslash, and gives where the closing quote is followed; NULL when the line ends first
static const char* PhxReadQuoted(const char* at, const char* end, wchar_t** text, size_t* length)
{
	char* bytes = malloc((size_t)(end - at) + 1);
	size_t count = 0;
	*text = NULL;
	if (bytes == NULL)
		return NULL;
	for (at++; at < end && *at != '"'; at++)
	{
		if (*at == '\\' && at + 1 < end)
			at++;
		bytes[count++] = *at;
	}
	if (at < end)
		*text = PhxDecode(bytes, count, length);
	free(bytes);
	return *text != NULL ? at + 1 : NULL;
}

// A line that names a key makes it, or with a minus removes it; the lines after it are that key's values
static PhxKey* PhxParseKey(const char* line, const char* end)
{
	PhxKey* key = NULL;
	size_t length = 0;
	BOOL remove = line[1] == '-';
	const char* start = line + (remove ? 2 : 1);
	while (end > line && end[-1] != ']')
		end--;
	if (end - 1 < start)
		return NULL;
	wchar_t* path = PhxDecode(start, (size_t)(end - 1 - start), &length);
	if (path == NULL)
		return NULL;
	if (remove)
	{
		if (PhxWalk(s_root, path, FALSE, FALSE, &key, NULL) == ERROR_SUCCESS && key != s_root)
			PhxRemoveKey(key);
		key = NULL;
	}
	else if (PhxWalk(s_root, path, TRUE, FALSE, &key, NULL) != ERROR_SUCCESS)
	{
		key = NULL;
	}
	free(path);
	return key;
}

static void PhxParseBytes(PhxKey* key, const wchar_t* name, const char* at, const char* end)
{
	DWORD type = REG_BINARY;
	DWORD count = 0;
	if (at < end && *at == '(')
	{
		type = 0;
		for (at++; at < end && PhxHexDigit(*at) >= 0; at++)
			type = (type << 4) | (DWORD)PhxHexDigit(*at);
		if (at < end && *at == ')')
			at++;
	}
	if (at >= end || *at != ':')
		return;
	BYTE* bytes = malloc((size_t)(end - at));
	if (bytes == NULL)
		return;
	for (at++; at + 1 < end; at++)
	{
		if (PhxHexDigit(at[0]) < 0 || PhxHexDigit(at[1]) < 0)
			continue;
		bytes[count++] = (BYTE)((PhxHexDigit(at[0]) << 4) | PhxHexDigit(at[1]));
		at++;
	}
	PhxStoreValue(key, name, type, bytes, count);
	free(bytes);
}

static void PhxParseValue(PhxKey* key, const char* at, const char* end)
{
	wchar_t* name = NULL;
	wchar_t* text = NULL;
	size_t length = 0;
	if (*at == '@')
	{
		name = _wcsdup(L"");
		at++;
	}
	else
	{
		at = PhxReadQuoted(at, end, &name, &length);
	}
	if (at != NULL && name != NULL && at < end && *at == '=')
	{
		at++;
		BOOL expand = end - at > 7 && memcmp(at, "expand:", 7) == 0 && at[7] == '"';
		if (end - at == 1 && *at == '-')
		{
			PhxValue* value = PhxFindValue(key, name, FALSE);
			if (value != NULL)
				PhxDropValue(key, value);
		}
		else if (at < end && (*at == '"' || expand))
		{
			if (PhxReadQuoted(expand ? at + 7 : at, end, &text, &length) != NULL)
				PhxStoreValue(key, name, expand ? REG_EXPAND_SZ : REG_SZ, text, (DWORD)((length + 1) * sizeof(wchar_t)));
		}
		else if (end - at > 6 && memcmp(at, "dword:", 6) == 0)
		{
			DWORD number = 0;
			for (at += 6; at < end && PhxHexDigit(*at) >= 0; at++)
				number = (number << 4) | (DWORD)PhxHexDigit(*at);
			PhxStoreValue(key, name, REG_DWORD, &number, 4);
		}
		else if (end - at > 3 && memcmp(at, "hex", 3) == 0)
		{
			PhxParseBytes(key, name, at + 3, end);
		}
	}
	free(name);
	free(text);
}

static void PhxParse(const char* text)
{
	PhxKey* current = NULL;
	while (*text != 0)
	{
		const char* end = text;
		while (*end != 0 && *end != '\n')
			end++;
		const char* stop = end > text && end[-1] == '\r' ? end - 1 : end;
		if (*text == '[')
			current = PhxParseKey(text, stop);
		else if (current != NULL && (*text == '"' || *text == '@'))
			PhxParseValue(current, text, stop);
		text = *end != 0 ? end + 1 : end;
	}
}

static PhxKey* PhxDefaultKey(const wchar_t* path, BOOL isVolatile)
{
	PhxKey* key = NULL;
	return PhxWalk(s_root, path, TRUE, isVolatile, &key, NULL) == ERROR_SUCCESS ? key : NULL;
}

static void PhxDefaultText(PhxKey* key, const wchar_t* name, DWORD type, const wchar_t* text)
{
	if (key != NULL)
		PhxStoreValue(key, name, type, text, (DWORD)((wcslen(text) + 1) * sizeof(wchar_t)));
}

static void PhxDefaultAscii(PhxKey* key, const wchar_t* name, const char* text)
{
	wchar_t wide[128];
	size_t length = 0;
	for (; text[length] != 0 && length < 127; length++)
		wide[length] = (wchar_t)(BYTE)text[length];
	wide[length] = 0;
	PhxDefaultText(key, name, REG_SZ, wide);
}

// The processors as Windows describes them, one key each, from what the processor says of itself
static void PhxDescribeProcessors(void)
{
	int info[4];
	char vendor[13];
	char brand[49];
	char text[96];
	wchar_t path[128];
	__cpuid(info, 0);
	int leaves = info[0];
	memcpy(vendor, &info[1], 4);
	memcpy(vendor + 4, &info[3], 4);
	memcpy(vendor + 8, &info[2], 4);
	vendor[12] = 0;
	__cpuid(info, 1);
	int stepping = info[0] & 15;
	int model = (info[0] >> 4) & 15;
	int family = (info[0] >> 8) & 15;
	if (family == 6 || family == 15)
		model |= ((info[0] >> 16) & 15) << 4;
	if (family == 15)
		family += (info[0] >> 20) & 255;
	memset(brand, 0, sizeof(brand));
	__cpuid(info, (int)0x80000000);
	for (int leaf = 0; leaf < 3 && (DWORD)info[0] >= 0x80000004; leaf++)
	{
		int words[4];
		__cpuid(words, (int)(0x80000002 + (DWORD)leaf));
		memcpy(brand + leaf * 16, words, 16);
	}
	const char* name = brand;
	while (*name == ' ')
		name++;
	DWORD megahertz = 0;
	if (leaves >= 0x16)
	{
		__cpuid(info, 0x16);
		megahertz = (DWORD)info[0] & 0xFFFF;
	}
	PhxDefaultKey(L"HKEY_LOCAL_MACHINE\\HARDWARE", TRUE);
	for (DWORD i = 0; i < (DWORD)g_phx.Processors && i < 256; i++)
	{
		PhxFormat(text, sizeof(text), "\\%u", i);
		PhxWideCopy(path, PhxProcessors, 100);
		for (size_t at = wcslen(path), from = 0; text[from] != 0; from++)
		{
			path[at++] = (wchar_t)text[from];
			path[at] = 0;
		}
		PhxKey* key = PhxDefaultKey(path, TRUE);
		if (key == NULL)
			return;
		PhxDefaultAscii(key, L"ProcessorNameString", *name != 0 ? name : vendor);
		PhxDefaultAscii(key, L"VendorIdentifier", vendor);
		PhxFormat(text, sizeof(text), "%s Family %d Model %d Stepping %d", memcmp(vendor, "AuthenticAMD", 12) == 0 ? "AMD64" : "Intel64", family, model, stepping);
		PhxDefaultAscii(key, L"Identifier", text);
		if (megahertz != 0)
			PhxStoreValue(key, L"~MHz", REG_DWORD, &megahertz, 4);
	}
}

// Makes the keys every process starts with: the table, and what has to be asked of the machine and of this process
static void PhxBuildDefaults(void)
{
	static const wchar_t* const session[] = { L"USERNAME", L"USERPROFILE", L"HOMEDRIVE", L"HOMEPATH", L"APPDATA", L"LOCALAPPDATA", L"USERDOMAIN" };
	char text[32];
	wchar_t wide[260];
	DWORD size = 260;
	s_building = TRUE;
	for (size_t i = 0; i < sizeof(s_defaults) / sizeof(s_defaults[0]); i++)
	{
		const PhxDefault* row = &s_defaults[i];
		PhxKey* key = PhxDefaultKey(row->Path, FALSE);
		if (key != NULL && row->Name != NULL && row->Text != NULL)
			PhxDefaultText(key, row->Name, row->Type, row->Text);
		else if (key != NULL && row->Name != NULL)
			PhxStoreValue(key, row->Name, REG_DWORD, &row->Number, 4);
	}
	PhxFormat(text, sizeof(text), "%u", PhxCodePage);
	PhxDefaultAscii(PhxDefaultKey(PhxControl L"Nls\\CodePage", FALSE), L"ACP", text);
	PhxDefaultAscii(PhxDefaultKey(PhxControl L"Nls\\CodePage", FALSE), L"OEMCP", text);
	PhxFormat(text, sizeof(text), "%u", (DWORD)g_phx.Processors);
	PhxDefaultAscii(PhxDefaultKey(PhxEnvironment, FALSE), L"NUMBER_OF_PROCESSORS", text);
	if (GetComputerNameW(wide, &size))
	{
		PhxDefaultText(PhxDefaultKey(PhxControl L"ComputerName\\ComputerName", FALSE), L"ComputerName", REG_SZ, wide);
		PhxDefaultText(PhxDefaultKey(PhxControl L"ComputerName\\ActiveComputerName", FALSE), L"ComputerName", REG_SZ, wide);
		PhxDefaultText(PhxDefaultKey(PhxControlSet L"Services\\Tcpip\\Parameters", FALSE), L"Hostname", REG_SZ, wide);
	}
	PhxDescribeProcessors();
	PhxKey* key = PhxDefaultKey(PhxUser L"\\Volatile Environment", TRUE);
	for (size_t i = 0; i < sizeof(session) / sizeof(session[0]); i++)
	{
		DWORD length = GetEnvironmentVariableW(session[i], wide, 260);
		if (length > 0 && length < 260)
			PhxDefaultText(key, session[i], REG_SZ, wide);
	}
	s_building = FALSE;
}

// What was volatile lives in this process alone and is in no file: it goes from the old keys to the new, to where it was if that is still there
static void PhxCarryVolatile(PhxKey* old, PhxKey* fresh)
{
	PhxKey* next;
	for (PhxKey* child = old->Children; child != NULL; child = next)
	{
		next = child->Next;
		PhxKey* twin = PhxFindChild(fresh, child->Name, wcslen(child->Name), TRUE);
		if (!child->Volatile)
		{
			if (!child->Deleted && twin != NULL && !twin->Deleted)
				PhxCarryVolatile(child, twin);
			continue;
		}
		if (twin != NULL)
		{
			PhxUnlinkChild(twin);
			PhxFreeKey(twin);
		}
		PhxUnlinkChild(child);
		PhxLinkChild(fresh, child);
	}
}

// Makes the keys anew: what every process starts with, then what the file says programs have changed
static void PhxReload(void)
{
	char* text = NULL;
	size_t length = 0;
	ULONG64 generation = 0;
	int attempts = s_fileLock > 0 ? 3 : 300;
	// A file without its last line is being written by another process at this moment, and is whole a moment later unless whoever wrote it died at it
	for (int attempt = 0; attempt < attempts; attempt++)
	{
		free(text);
		text = PhxReadRegistry(&length);
		generation = text != NULL ? PhxParseGeneration(text) : 0;
		if (text == NULL || (generation != PhxNoGeneration && length >= sizeof(PhxLastLine) - 1 && memcmp(text + length - (sizeof(PhxLastLine) - 1), PhxLastLine, sizeof(PhxLastLine) - 1) == 0))
			break;
		Sleep(1);
	}
	PhxKey* old = s_root;
	PhxKey* fresh = calloc(1, sizeof(PhxKey));
	if (fresh == NULL || (fresh->Name = _wcsdup(L"")) == NULL)
	{
		free(fresh);
		free(text);
		return;
	}
	s_root = fresh;
	PhxBuildDefaults();
	if (text != NULL)
		PhxParse(text);
	if (old != NULL)
	{
		PhxCarryVolatile(old, fresh);
		PhxFreeKey(old);
	}
	s_generation = generation;
	free(text);
}

// Every call starts here: one that may change something holds the lock between processes, and all of them see what other processes have written since the last
static void PhxBegin(BOOL writing)
{
	EnterCriticalSection(&s_lock);
	if (writing)
		s_fileLock = PhxLockFile();
	if (s_root == NULL || PhxFileGeneration() != s_generation)
		PhxReload();
}

static LONG PhxEnd(LONG result)
{
	if (s_changed && s_root != NULL)
		PhxSave();
	if (s_fileLock > 0)
		PhxSyscall1(PhxSysCloseHandle, s_fileLock);
	s_fileLock = 0;
	LeaveCriticalSection(&s_lock);
	return result;
}

static BOOL PhxIsPredefined(HKEY handle)
{
	ULONG_PTR value = (ULONG_PTR)handle;
	return ((value >> 32) == 0 || (value >> 32) == 0xFFFFFFFF) && (DWORD)value >= 0x80000000 && (DWORD)value <= 0x80000007;
}

static const wchar_t* PhxRootPath(HKEY handle)
{
	for (size_t i = 0; PhxIsPredefined(handle) && i < sizeof(s_roots) / sizeof(s_roots[0]); i++)
	{
		if (s_roots[i].Handle == (DWORD)(ULONG_PTR)handle)
			return s_roots[i].Path;
	}
	return NULL;
}

// The key a handle stands for and what the handle may do; a handle whose key has been deleted finds nothing where its path led
static LONG PhxResolve(HKEY handle, PhxKey** key, DWORD* access)
{
	const wchar_t* path = PhxRootPath(handle);
	LONG missing = ERROR_FILE_NOT_FOUND;
	*access = PhxKeyAllAccess;
	if (s_root == NULL)
		return ERROR_NOT_ENOUGH_MEMORY;
	if (path == NULL)
	{
		PhxOpenKey* open = s_open;
		while (open != NULL && open != (PhxOpenKey*)handle)
			open = open->Next;
		if (open == NULL)
			return ERROR_INVALID_HANDLE;
		path = open->Path;
		*access = open->Access;
		missing = ERROR_KEY_DELETED;
	}
	return PhxWalk(s_root, path, FALSE, FALSE, key, NULL) == ERROR_SUCCESS ? ERROR_SUCCESS : missing;
}

// A path below a handle: a backslash in front is an error everywhere but under the classes, where Windows lets it by
static LONG PhxResolvePath(HKEY handle, const wchar_t* subKey, PhxKey** key, DWORD* access, const wchar_t** rest)
{
	LONG error = PhxResolve(handle, key, access);
	*rest = subKey;
	if (error != ERROR_SUCCESS || subKey == NULL || subKey[0] != '\\')
		return error;
	if (!PhxIsPredefined(handle) || (DWORD)(ULONG_PTR)handle != 0x80000000)
		return ERROR_BAD_PATHNAME;
	*rest = subKey + 1;
	return ERROR_SUCCESS;
}

static LONG PhxNewHandle(const PhxKey* key, DWORD access, HKEY* result)
{
	PhxOpenKey* open = malloc(sizeof(PhxOpenKey));
	wchar_t* path = PhxKeyPath(key);
	if (open == NULL || path == NULL)
	{
		free(open);
		free(path);
		return ERROR_NOT_ENOUGH_MEMORY;
	}
	open->Path = path;
	open->Access = access;
	open->Next = s_open;
	s_open = open;
	*result = (HKEY)open;
	return ERROR_SUCCESS;
}

static LONG PhxOpenAt(HKEY handle, const wchar_t* subKey, DWORD access, HKEY* result)
{
	PhxKey* key;
	DWORD parentAccess;
	*result = NULL;
	LONG error = PhxResolvePath(handle, subKey, &key, &parentAccess, &subKey);
	if (error == ERROR_SUCCESS)
		error = PhxWalk(key, subKey, FALSE, FALSE, &key, NULL);
	return error != ERROR_SUCCESS ? error : PhxNewHandle(key, access, result);
}

static LONG PhxCreateAt(HKEY handle, const wchar_t* subKey, DWORD options, DWORD access, HKEY* result, DWORD* disposition)
{
	PhxKey* key;
	DWORD parentAccess;
	BOOL made = FALSE;
	*result = NULL;
	LONG error = PhxResolvePath(handle, subKey, &key, &parentAccess, &subKey);
	if (error == ERROR_SUCCESS)
		error = PhxWalk(key, subKey, TRUE, (options & REG_OPTION_VOLATILE) != 0, &key, &made);
	if (error != ERROR_SUCCESS)
		return error;
	if (made && !key->Volatile)
		s_changed = TRUE;
	if (disposition != NULL)
		*disposition = made ? REG_CREATED_NEW_KEY : REG_OPENED_EXISTING_KEY;
	return PhxNewHandle(key, access, result);
}

// Text in the narrow width, of as many characters as were given whether or not there are terminators among them
static char* PhxNarrow(const wchar_t* text, DWORD chars, DWORD* length)
{
	int needed = chars > 0 ? WideCharToMultiByte(PhxCodePage, 0, text, (int)chars, NULL, 0, NULL, NULL) : 0;
	char* narrow = malloc((size_t)needed + 1);
	if (narrow != NULL && needed > 0)
		WideCharToMultiByte(PhxCodePage, 0, text, (int)chars, narrow, needed, NULL, NULL);
	*length = (DWORD)needed;
	return narrow;
}

// Gives a value's data to a caller: its size always, and the bytes when there is room; text for a caller of the narrow width is converted, and text stored without its terminator gets one after its last whole character that the size does not count
static LONG PhxCopyOut(DWORD type, const BYTE* stored, DWORD storedSize, BOOL ansi, BYTE* data, DWORD* size)
{
	const BYTE* bytes = stored;
	DWORD length = storedSize;
	DWORD unit = ansi ? 1 : 2;
	char* narrow = NULL;
	LONG result = ERROR_SUCCESS;
	if (ansi && PhxIsText(type))
	{
		narrow = PhxNarrow((const wchar_t*)stored, storedSize / 2, &length);
		if (narrow == NULL)
			return ERROR_NOT_ENOUGH_MEMORY;
		bytes = (const BYTE*)narrow;
	}
	if (data != NULL && *size < length)
	{
		result = ERROR_MORE_DATA;
	}
	else if (data != NULL)
	{
		DWORD ends = length / unit * unit;
		memcpy(data, bytes, length);
		if (PhxIsText(type) && ends >= unit && *size - ends >= unit && (bytes[ends - 1] != 0 || bytes[ends - unit] != 0))
			memset(data + ends, 0, unit);
	}
	if (size != NULL)
		*size = length;
	free(narrow);
	return result;
}

static LONG PhxQueryAt(HKEY handle, const wchar_t* name, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size, BOOL ansi)
{
	PhxKey* key;
	DWORD access;
	if ((data != NULL && size == NULL) || reserved != NULL)
		return ERROR_INVALID_PARAMETER;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	PhxValue* value = PhxFindValue(key, name, FALSE);
	if (type != NULL)
		*type = value != NULL ? value->Type : REG_NONE;
	return value == NULL ? ERROR_FILE_NOT_FOUND : PhxCopyOut(value->Type, value->Data, value->Size, ansi, data, size);
}

static LONG PhxSetAt(HKEY handle, const wchar_t* name, DWORD type, const BYTE* data, DWORD size)
{
	PhxKey* key;
	DWORD access;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	if ((access & PhxKeyWriteRights) == 0)
		return ERROR_ACCESS_DENIED;
	if (data == NULL && size != 0)
		return ERROR_NOACCESS;
	error = PhxStoreValue(key, name, type, data, size);
	if (error == ERROR_SUCCESS && !key->Volatile)
		s_changed = TRUE;
	return error;
}

static LONG PhxDeleteValueAt(HKEY handle, const wchar_t* name)
{
	PhxKey* key;
	DWORD access;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	if ((access & PhxKeyWriteRights) == 0)
		return ERROR_ACCESS_DENIED;
	PhxValue* value = PhxFindValue(key, name, FALSE);
	if (value == NULL)
		return ERROR_FILE_NOT_FOUND;
	PhxDropValue(key, value);
	if (!key->Volatile)
		s_changed = TRUE;
	return ERROR_SUCCESS;
}

// Whether a key is one the handles Windows defines stand for, or one of the two at the top: those are not deleted
static BOOL PhxIsFixed(const PhxKey* key)
{
	PhxKey* root = NULL;
	for (size_t i = 0; i < sizeof(s_roots) / sizeof(s_roots[0]); i++)
	{
		if (PhxWalk(s_root, s_roots[i].Path, FALSE, FALSE, &root, NULL) == ERROR_SUCCESS && root == key)
			return TRUE;
	}
	return key->Parent == NULL || key->Parent == s_root;
}

// Deletes a key, which must have none below it, or as a tree deletes it with all below it; a tree with no name is what is in the key the handle stands for, and the key stays
static LONG PhxDeleteAt(HKEY handle, const wchar_t* subKey, BOOL tree)
{
	PhxKey* key;
	PhxKey* base;
	DWORD access;
	LONG error = PhxResolvePath(handle, subKey, &base, &access, &subKey);
	if (error == ERROR_SUCCESS)
		error = PhxWalk(base, subKey, FALSE, FALSE, &key, NULL);
	if (error != ERROR_SUCCESS)
		return error;
	BOOL inside = tree && key == base;
	if ((!tree && PhxHasChildren(key)) || (!inside && PhxIsFixed(key)))
		return ERROR_ACCESS_DENIED;
	if (!key->Volatile)
		s_changed = TRUE;
	if (inside)
		PhxEmptyKey(key);
	else
		PhxRemoveKey(key);
	return ERROR_SUCCESS;
}

// A name given to a caller in the width asked for: the count becomes its length without the terminator, and one there is no room for with its terminator is not given
static LONG PhxNameOut(const wchar_t* text, void* name, DWORD* nameSize, BOOL ansi)
{
	DWORD length = ansi ? (DWORD)WideCharToMultiByte(PhxCodePage, 0, text, -1, NULL, 0, NULL, NULL) - 1 : (DWORD)wcslen(text);
	if (*nameSize <= length)
		return ERROR_MORE_DATA;
	if (ansi)
		WideCharToMultiByte(PhxCodePage, 0, text, -1, (char*)name, (int)*nameSize, NULL, NULL);
	else
		memcpy(name, text, ((size_t)length + 1) * sizeof(wchar_t));
	*nameSize = length;
	return ERROR_SUCCESS;
}

static LONG PhxEnumKeyAt(HKEY handle, DWORD index, void* name, DWORD* nameSize, FILETIME* written, BOOL ansi)
{
	PhxKey* key;
	DWORD access;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	PhxKey* child = key->Children;
	while (child != NULL && (child->Deleted || index-- > 0))
		child = child->Next;
	if (child == NULL)
		return ERROR_NO_MORE_ITEMS;
	if (written != NULL)
		*written = child->Written;
	return PhxNameOut(child->Name, name, nameSize, ansi);
}

static LONG PhxEnumValueAt(HKEY handle, DWORD index, void* name, DWORD* nameSize, DWORD* type, BYTE* data, DWORD* size, BOOL ansi)
{
	PhxKey* key;
	DWORD access;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	PhxValue* value = key->Values;
	while (value != NULL && (value->Deleted || index-- > 0))
		value = value->Next;
	if (value == NULL)
		return ERROR_NO_MORE_ITEMS;
	if (type != NULL)
		*type = value->Type;
	error = PhxNameOut(value->Name, name, nameSize, ansi);
	LONG copied = PhxCopyOut(value->Type, value->Data, value->Size, ansi, error == ERROR_SUCCESS ? data : NULL, size);
	return error != ERROR_SUCCESS ? error : copied;
}

static LONG PhxQueryInfoAt(HKEY handle, DWORD* subKeys, DWORD* longestKey, DWORD* values, DWORD* longestName, DWORD* longestData, FILETIME* written)
{
	PhxKey* key;
	DWORD access;
	DWORD counts[5] = { 0, 0, 0, 0, 0 };
	DWORD* results[5] = { subKeys, longestKey, values, longestName, longestData };
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return error;
	for (const PhxKey* child = key->Children; child != NULL; child = child->Next)
	{
		DWORD length = (DWORD)wcslen(child->Name);
		if (child->Deleted)
			continue;
		counts[0]++;
		counts[1] = length > counts[1] ? length : counts[1];
	}
	for (const PhxValue* value = key->Values; value != NULL; value = value->Next)
	{
		DWORD length = (DWORD)wcslen(value->Name);
		if (value->Deleted)
			continue;
		counts[2]++;
		counts[3] = length > counts[3] ? length : counts[3];
		counts[4] = value->Size > counts[4] ? value->Size : counts[4];
	}
	for (int i = 0; i < 5; i++)
	{
		if (results[i] != NULL)
			*results[i] = counts[i];
	}
	if (written != NULL)
		*written = key->Written;
	return ERROR_SUCCESS;
}

// Text with the names between percent signs put in from the environment
static wchar_t* PhxExpand(const wchar_t* text, DWORD chars)
{
	wchar_t* source = malloc(((size_t)chars + 1) * sizeof(wchar_t));
	if (source == NULL)
		return NULL;
	memcpy(source, text, (size_t)chars * sizeof(wchar_t));
	source[chars] = 0;
	DWORD needed = ExpandEnvironmentStringsW(source, NULL, 0);
	wchar_t* grown = malloc(((size_t)needed + 1) * sizeof(wchar_t));
	if (grown != NULL)
	{
		grown[0] = 0;
		ExpandEnvironmentStringsW(source, grown, needed + 1);
	}
	free(source);
	return grown;
}

// RegGetValue's way with text: what it gives always ends in a terminator, where it cannot look at the text it asks for room for one more, and for text it expanded it says the larger of the two sizes
static LONG PhxTextOut(const BYTE* stored, DWORD storedSize, DWORD unexpanded, BOOL ansi, BYTE* data, DWORD* size)
{
	const BYTE* bytes = stored;
	DWORD length = storedSize;
	DWORD unit = ansi ? 1 : 2;
	char* narrow = NULL;
	LONG result = ERROR_SUCCESS;
	if (size == NULL)
		return ERROR_SUCCESS;
	if (ansi)
	{
		narrow = PhxNarrow((const wchar_t*)stored, storedSize / 2, &length);
		if (narrow == NULL)
			return ERROR_NOT_ENOUGH_MEMORY;
		bytes = (const BYTE*)narrow;
		unexpanded /= 2;
	}
	BOOL ended = length >= unit && bytes[length - 1] == 0 && bytes[length - unit] == 0;
	DWORD whole = ended ? length : length + unit;
	DWORD says = unexpanded > whole ? unexpanded : whole;
	if (unexpanded == 0 && (data == NULL || *size < length))
		says = length + unit;
	if (data != NULL && *size < whole)
	{
		result = ERROR_MORE_DATA;
	}
	else if (data != NULL)
	{
		memcpy(data, bytes, length);
		if (!ended)
			memset(data + length, 0, unit);
	}
	*size = says;
	free(narrow);
	return result;
}

static LONG PhxGetAt(HKEY handle, const wchar_t* subKey, const wchar_t* name, DWORD flags, DWORD* type, BYTE* data, DWORD* size, BOOL ansi)
{
	static const DWORD masks[12] = { 1, 2, 4, 8, 16, 0, 0, 32, 0, 0, 0, 64 };
	PhxKey* key;
	DWORD access;
	DWORD unexpanded = 0;
	DWORD room = data != NULL && size != NULL ? *size : 0;
	wchar_t* grown = NULL;
	if ((data != NULL && size == NULL) || ((flags & 4) != 0 && (flags & RRF_NOEXPAND) == 0 && (flags & RRF_RT_ANY) != RRF_RT_ANY))
		return ERROR_INVALID_PARAMETER;
	LONG error = PhxResolvePath(handle, subKey, &key, &access, &subKey);
	if (error == ERROR_SUCCESS)
		error = PhxWalk(key, subKey, FALSE, FALSE, &key, NULL);
	PhxValue* value = error == ERROR_SUCCESS ? PhxFindValue(key, name, FALSE) : NULL;
	if (value == NULL)
		return error != ERROR_SUCCESS ? error : ERROR_FILE_NOT_FOUND;
	DWORD valueType = value->Type;
	DWORD storedSize = value->Size;
	const BYTE* stored = value->Data;
	if (valueType == REG_EXPAND_SZ && (flags & RRF_NOEXPAND) == 0)
	{
		grown = PhxExpand((const wchar_t*)stored, storedSize / 2);
		if (grown == NULL)
			return ERROR_NOT_ENOUGH_MEMORY;
		unexpanded = storedSize > 2 ? storedSize : 2;
		stored = (const BYTE*)grown;
		storedSize = (DWORD)((wcslen(grown) + 1) * sizeof(wchar_t));
		valueType = REG_SZ;
	}
	DWORD wanted = flags & RRF_RT_ANY;
	if (wanted != RRF_RT_ANY && (valueType >= 12 || (wanted & masks[valueType]) == 0))
		error = ERROR_UNSUPPORTED_TYPE;
	else if (valueType == REG_BINARY && ((wanted == 0x18 && storedSize != 4) || (wanted == 0x48 && storedSize != 8)))
		error = ERROR_DATATYPE_MISMATCH;
	if (type != NULL)
		*type = valueType;
	if (error == ERROR_SUCCESS)
		error = PhxIsText(valueType) ? PhxTextOut(stored, storedSize, unexpanded, ansi, data, size) : PhxCopyOut(valueType, stored, storedSize, FALSE, data, size);
	if (error != ERROR_SUCCESS && data != NULL && (flags & RRF_ZEROONFAILURE) != 0)
		memset(data, 0, room);
	free(grown);
	return error;
}

// A key as the native call tells of it: its name, which with the whole path is spelled the way the kernel of Windows spells it, its time and its counts, sizes in bytes; the flags are ones nothing here sets
static NTSTATUS PhxDescribeKey(HKEY handle, int information, BYTE* buffer, ULONG length, ULONG* needed)
{
	PhxKey* key;
	DWORD access;
	DWORD counts[5] = { 0, 0, 0, 0, 0 };
	DWORD fixed[12];
	FILETIME written;
	ULONG fixedSize = 0;
	LONG error = PhxResolve(handle, &key, &access);
	if (error != ERROR_SUCCESS)
		return PhxStatusFromError((DWORD)error);
	PhxQueryInfoAt(handle, &counts[0], &counts[1], &counts[2], &counts[3], &counts[4], &written);
	wchar_t* path = PhxKeyPath(key);
	if (path == NULL)
		return PhxStatusFromError(ERROR_NOT_ENOUGH_MEMORY);
	BOOL machine = _wcsnicmp(path, L"HKEY_LOCAL_MACHINE", 18) == 0;
	const wchar_t* below = path + (machine ? 18 : 10);
	wchar_t* whole = malloc((wcslen(below) + 20) * sizeof(wchar_t));
	if (whole == NULL)
	{
		free(path);
		return PhxStatusFromError(ERROR_NOT_ENOUGH_MEMORY);
	}
	PhxWideCopy(whole, machine ? L"\\REGISTRY\\MACHINE" : L"\\REGISTRY\\USER", 20);
	memcpy(whole + wcslen(whole), below, (wcslen(below) + 1) * sizeof(wchar_t));
	const wchar_t* name = information == 3 ? whole : key->Name;
	ULONG nameBytes = (ULONG)(wcslen(name) * sizeof(wchar_t));
	memset(fixed, 0, sizeof(fixed));
	memcpy(fixed, &written, sizeof(written));
	if (information == 0)
	{
		fixed[3] = nameBytes;
		fixedSize = 16;
	}
	else if (information == 1)
	{
		fixed[3] = 0xFFFFFFFF;
		fixed[5] = nameBytes;
		fixedSize = 24;
	}
	else if (information == 2)
	{
		fixed[3] = 0xFFFFFFFF;
		fixed[5] = counts[0];
		fixed[6] = counts[1] * 2;
		fixed[8] = counts[2];
		fixed[9] = counts[3] * 2;
		fixed[10] = counts[4];
		fixedSize = 44;
		nameBytes = 0;
	}
	else if (information == 3)
	{
		fixed[0] = nameBytes;
		fixed[1] = 0;
		fixedSize = 4;
	}
	else if (information == 4)
	{
		fixed[3] = counts[0];
		fixed[4] = counts[1] * 2;
		fixed[5] = counts[2];
		fixed[6] = counts[3] * 2;
		fixed[7] = counts[4];
		fixed[8] = nameBytes;
		fixedSize = 36;
		nameBytes = 0;
	}
	else if (information == 5 || information == 7)
	{
		memset(fixed, 0, sizeof(fixed));
		fixedSize = information == 5 ? 12 : 4;
		nameBytes = 0;
	}
	NTSTATUS status = fixedSize == 0 ? PhxStatusInvalidParameter : length < fixedSize ? PhxStatusBufferTooSmall : length - fixedSize < nameBytes ? PhxStatusBufferOverflow : 0;
	if (needed != NULL && fixedSize != 0)
		*needed = fixedSize + nameBytes;
	if (fixedSize != 0 && length >= fixedSize)
	{
		memcpy(buffer, fixed, fixedSize);
		memcpy(buffer + fixedSize, name, length - fixedSize < nameBytes ? length - fixedSize : nameBytes);
	}
	free(whole);
	free(path);
	return status;
}

// Copies a key's values and the keys below it into another
static LONG PhxCopyKeys(const PhxKey* from, PhxKey* to)
{
	LONG error = ERROR_SUCCESS;
	for (const PhxValue* value = from->Values; value != NULL && error == ERROR_SUCCESS; value = value->Next)
	{
		if (!value->Deleted)
			error = PhxStoreValue(to, value->Name, value->Type, value->Data, value->Size);
	}
	for (const PhxKey* child = from->Children; child != NULL && error == ERROR_SUCCESS; child = child->Next)
	{
		PhxKey* copy = NULL;
		if (child->Deleted)
			continue;
		error = PhxWalk(to, child->Name, TRUE, to->Volatile, &copy, NULL);
		if (error == ERROR_SUCCESS)
			error = PhxCopyKeys(child, copy);
	}
	return error;
}

static LONG PhxCopyAt(HKEY source, const wchar_t* subKey, HKEY destination)
{
	PhxKey* from;
	PhxKey* to;
	DWORD access;
	LONG error = PhxResolvePath(source, subKey, &from, &access, &subKey);
	if (error == ERROR_SUCCESS)
		error = PhxWalk(from, subKey, FALSE, FALSE, &from, NULL);
	if (error == ERROR_SUCCESS)
		error = PhxResolve(destination, &to, &access);
	for (const PhxKey* at = to; error == ERROR_SUCCESS && at != NULL; at = at->Parent)
	{
		if (at == from)
			error = ERROR_ACCESS_DENIED;
	}
	if (error != ERROR_SUCCESS)
		return error;
	if (!to->Volatile)
		s_changed = TRUE;
	return PhxCopyKeys(from, to);
}

PHXAPI LONG RegOpenKeyExW(HKEY key, const wchar_t* subKey, DWORD options, DWORD access, HKEY* result)
{
	(void)options;
	if (result == NULL)
		return ERROR_INVALID_PARAMETER;
	PhxBegin(FALSE);
	return PhxEnd(PhxOpenAt(key, subKey, access, result));
}

PHXAPI LONG RegOpenKeyExA(HKEY key, const char* subKey, DWORD options, DWORD access, HKEY* result)
{
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegOpenKeyExW(key, wide, options, access, result);
	free(wide);
	return error;
}

// The oldest open gives back the handle it was given when there is no name to follow
PHXAPI LONG RegOpenKeyW(HKEY key, const wchar_t* subKey, HKEY* result)
{
	if (result == NULL)
		return ERROR_INVALID_PARAMETER;
	if (subKey != NULL && subKey[0] != 0)
		return RegOpenKeyExW(key, subKey, 0, PhxMaximumAllowed, result);
	*result = key;
	return ERROR_SUCCESS;
}

PHXAPI LONG RegOpenKeyA(HKEY key, const char* subKey, HKEY* result)
{
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegOpenKeyW(key, wide, result);
	free(wide);
	return error;
}

PHXAPI LONG RegOpenCurrentUser(DWORD access, HKEY* result)
{
	return RegOpenKeyExW((HKEY)(ULONG_PTR)0x80000001, NULL, 0, access, result);
}

PHXAPI LONG RegOpenUserClassesRoot(HANDLE token, DWORD options, DWORD access, HKEY* result)
{
	(void)token;
	return RegOpenKeyExW((HKEY)(ULONG_PTR)0x80000001, L"Software\\Classes", options, access, result);
}

PHXAPI LONG RegCreateKeyExW(HKEY key, const wchar_t* subKey, DWORD reserved, wchar_t* className, DWORD options, DWORD access, PVOID security, HKEY* result, DWORD* disposition)
{
	(void)className;
	(void)security;
	if (result == NULL || reserved != 0)
		return ERROR_INVALID_PARAMETER;
	PhxBegin(TRUE);
	return PhxEnd(PhxCreateAt(key, subKey, options, access, result, disposition));
}

PHXAPI LONG RegCreateKeyExA(HKEY key, const char* subKey, DWORD reserved, char* className, DWORD options, DWORD access, PVOID security, HKEY* result, DWORD* disposition)
{
	(void)className;
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegCreateKeyExW(key, wide, reserved, NULL, options, access, security, result, disposition);
	free(wide);
	return error;
}

PHXAPI LONG RegCreateKeyW(HKEY key, const wchar_t* subKey, HKEY* result)
{
	return RegCreateKeyExW(key, subKey, 0, NULL, 0, PhxMaximumAllowed, NULL, result, NULL);
}

PHXAPI LONG RegCreateKeyA(HKEY key, const char* subKey, HKEY* result)
{
	return RegCreateKeyExA(key, subKey, 0, NULL, 0, PhxMaximumAllowed, NULL, result, NULL);
}

PHXAPI LONG RegCloseKey(HKEY key)
{
	LONG result = ERROR_INVALID_HANDLE;
	if (PhxIsPredefined(key))
		return ERROR_SUCCESS;
	EnterCriticalSection(&s_lock);
	for (PhxOpenKey** link = &s_open; *link != NULL; link = &(*link)->Next)
	{
		PhxOpenKey* open = *link;
		if (open != (PhxOpenKey*)key)
			continue;
		*link = open->Next;
		free(open->Path);
		free(open);
		result = ERROR_SUCCESS;
		break;
	}
	LeaveCriticalSection(&s_lock);
	return result;
}

PHXAPI LONG RegQueryValueExW(HKEY key, const wchar_t* name, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	PhxBegin(FALSE);
	return PhxEnd(PhxQueryAt(key, name, reserved, type, data, size, FALSE));
}

PHXAPI LONG RegQueryValueExA(HKEY key, const char* name, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	PhxBegin(FALSE);
	LONG error = PhxEnd(PhxQueryAt(key, wide, reserved, type, data, size, TRUE));
	free(wide);
	return error;
}

PHXAPI LONG RegGetValueW(HKEY key, const wchar_t* subKey, const wchar_t* name, DWORD flags, DWORD* type, PVOID data, DWORD* size)
{
	PhxBegin(FALSE);
	return PhxEnd(PhxGetAt(key, subKey, name, flags, type, data, size, FALSE));
}

PHXAPI LONG RegGetValueA(HKEY key, const char* subKey, const char* name, DWORD flags, DWORD* type, PVOID data, DWORD* size)
{
	wchar_t* wideKey = PhxWideFromAnsi(subKey);
	wchar_t* wideName = PhxWideFromAnsi(name);
	PhxBegin(FALSE);
	LONG error = PhxEnd(PhxGetAt(key, wideKey, wideName, flags, type, data, size, TRUE));
	free(wideKey);
	free(wideName);
	return error;
}

// Text counted without its terminator has it counted when it is there after the count, as NT does
PHXAPI LONG RegSetValueExW(HKEY key, const wchar_t* name, DWORD reserved, DWORD type, const BYTE* data, DWORD size)
{
	const wchar_t* text = (const wchar_t*)data;
	(void)reserved;
	if (data != NULL && size >= sizeof(wchar_t) && PhxIsText(type) && text[size / sizeof(wchar_t) - 1] != 0 && text[size / sizeof(wchar_t)] == 0)
		size += sizeof(wchar_t);
	PhxBegin(TRUE);
	return PhxEnd(PhxSetAt(key, name, type, data, size));
}

PHXAPI LONG RegSetValueExA(HKEY key, const char* name, DWORD reserved, DWORD type, const BYTE* data, DWORD size)
{
	wchar_t* wideName = PhxWideFromAnsi(name);
	wchar_t* wide = NULL;
	(void)reserved;
	if (data != NULL && size > 0 && PhxIsText(type))
	{
		if (data[size - 1] != 0 && data[size] == 0)
			size++;
		int chars = MultiByteToWideChar(PhxCodePage, 0, (const char*)data, (int)size, NULL, 0);
		wide = malloc(((size_t)chars + 1) * sizeof(wchar_t));
		if (wide != NULL)
		{
			MultiByteToWideChar(PhxCodePage, 0, (const char*)data, (int)size, wide, chars);
			data = (const BYTE*)wide;
			size = (DWORD)chars * sizeof(wchar_t);
		}
	}
	PhxBegin(TRUE);
	LONG error = PhxEnd(PhxSetAt(key, wideName, type, data, size));
	free(wide);
	free(wideName);
	return error;
}

PHXAPI LONG RegSetKeyValueW(HKEY key, const wchar_t* subKey, const wchar_t* name, DWORD type, const void* data, DWORD size)
{
	HKEY target = key;
	LONG error = subKey != NULL && subKey[0] != 0 ? RegCreateKeyExW(key, subKey, 0, NULL, 0, 2, NULL, &target, NULL) : ERROR_SUCCESS;
	if (error != ERROR_SUCCESS)
		return error;
	error = RegSetValueExW(target, name, 0, type, data, size);
	if (target != key)
		RegCloseKey(target);
	return error;
}

PHXAPI LONG RegSetKeyValueA(HKEY key, const char* subKey, const char* name, DWORD type, const void* data, DWORD size)
{
	HKEY target = key;
	LONG error = subKey != NULL && subKey[0] != 0 ? RegCreateKeyExA(key, subKey, 0, NULL, 0, 2, NULL, &target, NULL) : ERROR_SUCCESS;
	if (error != ERROR_SUCCESS)
		return error;
	error = RegSetValueExA(target, name, 0, type, data, size);
	if (target != key)
		RegCloseKey(target);
	return error;
}

// The oldest calls read and write the unnamed value of a key as text
PHXAPI LONG RegSetValueW(HKEY key, const wchar_t* subKey, DWORD type, const wchar_t* data, DWORD size)
{
	(void)size;
	if (type != REG_SZ || data == NULL)
		return ERROR_INVALID_PARAMETER;
	return RegSetKeyValueW(key, subKey, NULL, type, data, (DWORD)((wcslen(data) + 1) * sizeof(wchar_t)));
}

PHXAPI LONG RegSetValueA(HKEY key, const char* subKey, DWORD type, const char* data, DWORD size)
{
	(void)size;
	if (type != REG_SZ || data == NULL)
		return ERROR_INVALID_PARAMETER;
	return RegSetKeyValueA(key, subKey, NULL, type, data, (DWORD)strlen(data) + 1);
}

PHXAPI LONG RegQueryValueW(HKEY key, const wchar_t* subKey, wchar_t* data, LONG* size)
{
	HKEY target = key;
	LONG error = subKey != NULL && subKey[0] != 0 ? RegOpenKeyExW(key, subKey, 0, PhxMaximumAllowed, &target) : ERROR_SUCCESS;
	if (error != ERROR_SUCCESS)
		return error;
	error = RegQueryValueExW(target, NULL, NULL, NULL, (BYTE*)data, (DWORD*)size);
	if (target != key)
		RegCloseKey(target);
	if (error != ERROR_FILE_NOT_FOUND)
		return error;
	if (data != NULL)
		data[0] = 0;
	if (size != NULL)
		*size = sizeof(wchar_t);
	return ERROR_SUCCESS;
}

PHXAPI LONG RegQueryValueA(HKEY key, const char* subKey, char* data, LONG* size)
{
	HKEY target = key;
	LONG error = subKey != NULL && subKey[0] != 0 ? RegOpenKeyExA(key, subKey, 0, PhxMaximumAllowed, &target) : ERROR_SUCCESS;
	if (error != ERROR_SUCCESS)
		return error;
	error = RegQueryValueExA(target, NULL, NULL, NULL, (BYTE*)data, (DWORD*)size);
	if (target != key)
		RegCloseKey(target);
	if (error != ERROR_FILE_NOT_FOUND)
		return error;
	if (data != NULL)
		data[0] = 0;
	if (size != NULL)
		*size = 1;
	return ERROR_SUCCESS;
}

PHXAPI LONG RegDeleteValueW(HKEY key, const wchar_t* name)
{
	PhxBegin(TRUE);
	return PhxEnd(PhxDeleteValueAt(key, name));
}

PHXAPI LONG RegDeleteValueA(HKEY key, const char* name)
{
	wchar_t* wide = PhxWideFromAnsi(name);
	LONG error = RegDeleteValueW(key, wide);
	free(wide);
	return error;
}

PHXAPI LONG RegDeleteKeyValueW(HKEY key, const wchar_t* subKey, const wchar_t* name)
{
	HKEY target = key;
	LONG error = subKey != NULL && subKey[0] != 0 ? RegOpenKeyExW(key, subKey, 0, 2, &target) : ERROR_SUCCESS;
	if (error != ERROR_SUCCESS)
		return error;
	error = RegDeleteValueW(target, name);
	if (target != key)
		RegCloseKey(target);
	return error;
}

PHXAPI LONG RegDeleteKeyValueA(HKEY key, const char* subKey, const char* name)
{
	wchar_t* wideKey = PhxWideFromAnsi(subKey);
	wchar_t* wideName = PhxWideFromAnsi(name);
	LONG error = RegDeleteKeyValueW(key, wideKey, wideName);
	free(wideKey);
	free(wideName);
	return error;
}

PHXAPI LONG RegDeleteKeyExW(HKEY key, const wchar_t* subKey, DWORD access, DWORD reserved)
{
	(void)access;
	(void)reserved;
	if (subKey == NULL)
		return ERROR_INVALID_PARAMETER;
	PhxBegin(TRUE);
	return PhxEnd(PhxDeleteAt(key, subKey, FALSE));
}

PHXAPI LONG RegDeleteKeyExA(HKEY key, const char* subKey, DWORD access, DWORD reserved)
{
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegDeleteKeyExW(key, wide, access, reserved);
	free(wide);
	return error;
}

PHXAPI LONG RegDeleteKeyW(HKEY key, const wchar_t* subKey)
{
	return RegDeleteKeyExW(key, subKey, 0, 0);
}

PHXAPI LONG RegDeleteKeyA(HKEY key, const char* subKey)
{
	return RegDeleteKeyExA(key, subKey, 0, 0);
}

PHXAPI LONG RegDeleteTreeW(HKEY key, const wchar_t* subKey)
{
	PhxBegin(TRUE);
	return PhxEnd(PhxDeleteAt(key, subKey, TRUE));
}

PHXAPI LONG RegDeleteTreeA(HKEY key, const char* subKey)
{
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegDeleteTreeW(key, wide);
	free(wide);
	return error;
}

PHXAPI LONG RegCopyTreeW(HKEY source, const wchar_t* subKey, HKEY destination)
{
	PhxBegin(TRUE);
	return PhxEnd(PhxCopyAt(source, subKey, destination));
}

PHXAPI LONG RegCopyTreeA(HKEY source, const char* subKey, HKEY destination)
{
	wchar_t* wide = PhxWideFromAnsi(subKey);
	LONG error = RegCopyTreeW(source, wide, destination);
	free(wide);
	return error;
}

// No key here has a class, so a caller that asks for one gets the empty one
static LONG PhxNoClass(void* className, DWORD* classSize, DWORD unit)
{
	if (className != NULL && classSize == NULL)
		return ERROR_INVALID_PARAMETER;
	if (className != NULL && *classSize > 0)
		memset(className, 0, unit);
	if (classSize != NULL)
		*classSize = 0;
	return ERROR_SUCCESS;
}

PHXAPI LONG RegEnumKeyExW(HKEY key, DWORD index, wchar_t* name, DWORD* nameSize, DWORD* reserved, wchar_t* className, DWORD* classSize, FILETIME* written)
{
	if (name == NULL || nameSize == NULL || reserved != NULL || PhxNoClass(className, classSize, sizeof(wchar_t)) != ERROR_SUCCESS)
		return ERROR_INVALID_PARAMETER;
	PhxBegin(FALSE);
	return PhxEnd(PhxEnumKeyAt(key, index, name, nameSize, written, FALSE));
}

PHXAPI LONG RegEnumKeyExA(HKEY key, DWORD index, char* name, DWORD* nameSize, DWORD* reserved, char* className, DWORD* classSize, FILETIME* written)
{
	if (name == NULL || nameSize == NULL || reserved != NULL || PhxNoClass(className, classSize, 1) != ERROR_SUCCESS)
		return ERROR_INVALID_PARAMETER;
	PhxBegin(FALSE);
	return PhxEnd(PhxEnumKeyAt(key, index, name, nameSize, written, TRUE));
}

PHXAPI LONG RegEnumKeyW(HKEY key, DWORD index, wchar_t* name, DWORD size)
{
	return RegEnumKeyExW(key, index, name, &size, NULL, NULL, NULL, NULL);
}

PHXAPI LONG RegEnumKeyA(HKEY key, DWORD index, char* name, DWORD size)
{
	return RegEnumKeyExA(key, index, name, &size, NULL, NULL, NULL, NULL);
}

PHXAPI LONG RegEnumValueW(HKEY key, DWORD index, wchar_t* name, DWORD* nameSize, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	if (name == NULL || nameSize == NULL || reserved != NULL || (data != NULL && size == NULL))
		return ERROR_INVALID_PARAMETER;
	PhxBegin(FALSE);
	return PhxEnd(PhxEnumValueAt(key, index, name, nameSize, type, data, size, FALSE));
}

PHXAPI LONG RegEnumValueA(HKEY key, DWORD index, char* name, DWORD* nameSize, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	if (name == NULL || nameSize == NULL || reserved != NULL || (data != NULL && size == NULL))
		return ERROR_INVALID_PARAMETER;
	PhxBegin(FALSE);
	return PhxEnd(PhxEnumValueAt(key, index, name, nameSize, type, data, size, TRUE));
}

PHXAPI LONG RegQueryInfoKeyW(HKEY key, wchar_t* className, DWORD* classSize, DWORD* reserved, DWORD* subKeys, DWORD* longestKey, DWORD* longestClass, DWORD* values, DWORD* longestName, DWORD* longestData, DWORD* security, FILETIME* written)
{
	if (reserved != NULL || PhxNoClass(className, classSize, sizeof(wchar_t)) != ERROR_SUCCESS)
		return ERROR_INVALID_PARAMETER;
	if (longestClass != NULL)
		*longestClass = 0;
	if (security != NULL)
		*security = 0;
	PhxBegin(FALSE);
	return PhxEnd(PhxQueryInfoAt(key, subKeys, longestKey, values, longestName, longestData, written));
}

PHXAPI LONG RegQueryInfoKeyA(HKEY key, char* className, DWORD* classSize, DWORD* reserved, DWORD* subKeys, DWORD* longestKey, DWORD* longestClass, DWORD* values, DWORD* longestName, DWORD* longestData, DWORD* security, FILETIME* written)
{
	if (PhxNoClass(className, classSize, 1) != ERROR_SUCCESS)
		return ERROR_INVALID_PARAMETER;
	return RegQueryInfoKeyW(key, NULL, NULL, reserved, subKeys, longestKey, longestClass, values, longestName, longestData, security, written);
}

// Every change is in the file before the call that made it returns, so there is nothing to flush but the handle is still looked at
PHXAPI LONG RegFlushKey(HKEY key)
{
	PhxKey* found;
	DWORD access;
	PhxBegin(FALSE);
	return PhxEnd(PhxResolve(key, &found, &access));
}

// Nobody is told of changes: one who asks to be signalled never is, and one who waits for a change waits
PHXAPI LONG RegNotifyChangeKeyValue(HKEY key, BOOL subtree, DWORD filter, HANDLE event, BOOL asynchronous)
{
	(void)subtree;
	(void)filter;
	(void)event;
	LONG error = RegFlushKey(key);
	while (error == ERROR_SUCCESS && !asynchronous)
		Sleep(INFINITE);
	return error;
}

PHXAPI LONG RegDisablePredefinedCache(void)
{
	return ERROR_SUCCESS;
}

PHXAPI LONG RegDisablePredefinedCacheEx(void)
{
	return ERROR_SUCCESS;
}

// The registry of another machine is out of reach; this one's own name, or none, is this one
PHXAPI LONG RegConnectRegistryW(const wchar_t* machine, HKEY key, HKEY* result)
{
	wchar_t name[64];
	DWORD size = 64;
	if (machine != NULL && machine[0] == '\\' && machine[1] == '\\')
		machine += 2;
	if (machine != NULL && machine[0] != 0 && (!GetComputerNameW(name, &size) || _wcsicmp(machine, name) != 0))
		return ERROR_BAD_NETPATH;
	return RegOpenKeyExW(key, NULL, 0, PhxMaximumAllowed, result);
}

PHXAPI LONG RegConnectRegistryA(const char* machine, HKEY key, HKEY* result)
{
	wchar_t* wide = PhxWideFromAnsi(machine);
	LONG error = RegConnectRegistryW(wide, key, result);
	free(wide);
	return error;
}

PHXAPI NTSTATUS NtQueryKey(HANDLE key, int information, PVOID buffer, ULONG length, ULONG* needed)
{
	PhxBegin(FALSE);
	return (NTSTATUS)PhxEnd((LONG)PhxDescribeKey((HKEY)key, information, buffer, length, needed));
}

// What can be set on a key by the native call is its flags for the virtual registry of old programs, of which there is none
PHXAPI NTSTATUS NtSetInformationKey(HANDLE key, int information, PVOID buffer, ULONG length)
{
	(void)information;
	(void)buffer;
	(void)length;
	LONG error = RegFlushKey((HKEY)key);
	return error != ERROR_SUCCESS ? PhxStatusFromError((DWORD)error) : PhxStatusNotSupported;
}

// Keys go to files and come from them by a privilege nobody here holds
PHXAPI LONG RegSaveKeyExW(HKEY key, const wchar_t* file, PVOID security, DWORD flags)
{
	(void)key;
	(void)file;
	(void)security;
	(void)flags;
	return ERROR_PRIVILEGE_NOT_HELD;
}

PHXAPI LONG RegSaveKeyExA(HKEY key, const char* file, PVOID security, DWORD flags)
{
	(void)file;
	return RegSaveKeyExW(key, NULL, security, flags);
}

PHXAPI LONG RegSaveKeyW(HKEY key, const wchar_t* file, PVOID security)
{
	return RegSaveKeyExW(key, file, security, 0);
}

PHXAPI LONG RegSaveKeyA(HKEY key, const char* file, PVOID security)
{
	return RegSaveKeyExA(key, file, security, 0);
}

PHXAPI LONG RegRestoreKeyW(HKEY key, const wchar_t* file, DWORD flags)
{
	return RegSaveKeyExW(key, file, NULL, flags);
}

PHXAPI LONG RegRestoreKeyA(HKEY key, const char* file, DWORD flags)
{
	return RegSaveKeyExA(key, file, NULL, flags);
}

PHXAPI LONG RegLoadKeyW(HKEY key, const wchar_t* subKey, const wchar_t* file)
{
	(void)subKey;
	return RegSaveKeyExW(key, file, NULL, 0);
}

PHXAPI LONG RegLoadKeyA(HKEY key, const char* subKey, const char* file)
{
	(void)subKey;
	return RegSaveKeyExA(key, file, NULL, 0);
}

PHXAPI LONG RegUnLoadKeyW(HKEY key, const wchar_t* subKey)
{
	return RegSaveKeyExW(key, subKey, NULL, 0);
}

PHXAPI LONG RegUnLoadKeyA(HKEY key, const char* subKey)
{
	return RegSaveKeyExA(key, subKey, NULL, 0);
}
