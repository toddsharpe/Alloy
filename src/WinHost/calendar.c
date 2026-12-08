// What programs ask Windows about dates, time zones and language beyond one locale's strings: calendars, the lists of date and time formats, the time zone (UTC, the only one Alloy keeps), preferred languages, and finding one string in another
#include "host.h"
#include "crt.h"

#define CAL_RETURN_NUMBER 0x20000000
#define FIND_STARTSWITH 0x00100000
#define FIND_ENDSWITH 0x00200000
#define FIND_FROMEND 0x00800000
#define PhxIgnoreCaseFlags 0x11

typedef struct
{
	LONG Bias;
	wchar_t StandardName[32];
	SYSTEMTIME StandardDate;
	LONG StandardBias;
	wchar_t DaylightName[32];
	SYSTEMTIME DaylightDate;
	LONG DaylightBias;
} TIME_ZONE_INFORMATION;

typedef struct
{
	TIME_ZONE_INFORMATION Zone;
	wchar_t TimeZoneKeyName[128];
	BOOLEAN DynamicDaylightTimeDisabled;
} DYNAMIC_TIME_ZONE_INFORMATION;

static const wchar_t* const s_dayNames[7] = { L"Monday", L"Tuesday", L"Wednesday", L"Thursday", L"Friday", L"Saturday", L"Sunday" };
static const wchar_t* const s_monthNames[13] = { L"January", L"February", L"March", L"April", L"May", L"June", L"July", L"August", L"September", L"October", L"November", L"December", L"" };

// The Gregorian calendar in English: a string for a calendar type, cut to the length the abbreviations have
static BOOL PhxCalendarText(DWORD type, wchar_t* out)
{
	const wchar_t* text = NULL;
	size_t limit = 80;
	if (type >= 7 && type <= 13)
	{
		text = s_dayNames[type - 7];
	}
	else if (type >= 14 && type <= 20)
	{
		text = s_dayNames[type - 14];
		limit = 3;
	}
	else if (type >= 21 && type <= 33)
	{
		text = s_monthNames[type - 21];
	}
	else if (type >= 34 && type <= 46)
	{
		text = s_monthNames[type - 34];
		limit = 3;
	}
	else if (type >= 49 && type <= 55)
	{
		text = s_dayNames[type - 49];
		limit = 2;
	}
	else
	{
		static const struct { DWORD Type; const wchar_t* Text; } others[] =
		{
			{ 2, L"Gregorian Calendar" }, { 4, L"A.D." }, { 5, L"M/d/yyyy" }, { 6, L"dddd, MMMM d, yyyy" }, { 47, L"MMMM yyyy" }, { 56, L"MMMM d" }, { 57, L"AD" }, { 59, L"Anno Domini" }, { 60, L"AD" },
		};
		for (size_t i = 0; i < sizeof(others) / sizeof(others[0]) && text == NULL; i++)
			text = others[i].Type == type ? others[i].Text : NULL;
	}
	if (text == NULL)
		return FALSE;
	size_t length = wcslen(text) < limit ? wcslen(text) : limit;
	memcpy(out, text, length * sizeof(wchar_t));
	out[length] = 0;
	return TRUE;
}

PHXAPI int GetCalendarInfoEx(const wchar_t* locale, DWORD calendar, const wchar_t* reserved, DWORD type, wchar_t* data, int size, DWORD* value)
{
	(void)locale;
	(void)calendar;
	(void)reserved;
	DWORD id = type & 0xFFFF;
	wchar_t text[96];
	if ((type & CAL_RETURN_NUMBER) != 0)
	{
		if (value == NULL || (id != 1 && id != 48))
		{
			SetLastError(ERROR_INVALID_PARAMETER);
			return 0;
		}
		*value = id == 1 ? 1 : 2049;
		return 2;
	}
	if (id == 1 || id == 48)
	{
		wcscpy(text, id == 1 ? L"1" : L"2049");
	}
	else if (!PhxCalendarText(id, text))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return 0;
	}
	int length = (int)wcslen(text) + 1;
	if (size == 0)
		return length;
	if (size < length)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	memcpy(data, text, (size_t)length * sizeof(wchar_t));
	return length;
}

PHXAPI int GetCalendarInfoW(DWORD locale, DWORD calendar, DWORD type, wchar_t* data, int size, DWORD* value)
{
	(void)locale;
	return GetCalendarInfoEx(NULL, calendar, NULL, type, data, size, value);
}

PHXAPI BOOL EnumCalendarInfoExEx(BOOL (*callback)(wchar_t* text, DWORD calendar, wchar_t* reserved, LONG64 parameter), const wchar_t* locale, DWORD calendar, const wchar_t* reserved, DWORD type, LONG64 parameter)
{
	(void)locale;
	(void)calendar;
	(void)reserved;
	wchar_t text[96];
	if (!PhxCalendarText(type & 0xFFFF, text))
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return FALSE;
	}
	callback(text, 1, NULL, parameter);
	return TRUE;
}

static BOOL PhxEnumFormats(BOOL (*callback)(wchar_t* text, LONG64 parameter), const wchar_t* const* formats, LONG64 parameter)
{
	for (; *formats != NULL; formats++)
	{
		wchar_t text[48];
		wcscpy(text, *formats);
		if (!callback(text, parameter))
			break;
	}
	return TRUE;
}

PHXAPI BOOL EnumTimeFormatsEx(BOOL (*callback)(wchar_t* text, LONG64 parameter), const wchar_t* locale, DWORD flags, LONG64 parameter)
{
	(void)locale;
	static const wchar_t* const withSeconds[] = { L"h:mm:ss tt", L"hh:mm:ss tt", L"H:mm:ss", L"HH:mm:ss", NULL };
	static const wchar_t* const withoutSeconds[] = { L"h:mm tt", L"hh:mm tt", L"H:mm", L"HH:mm", NULL };
	return PhxEnumFormats(callback, (flags & 2) != 0 ? withoutSeconds : withSeconds, parameter);
}

PHXAPI BOOL EnumDateFormatsExEx(BOOL (*callback)(wchar_t* text, DWORD calendar, LONG64 parameter), const wchar_t* locale, DWORD flags, LONG64 parameter)
{
	(void)locale;
	static const wchar_t* const shortDates[] = { L"M/d/yyyy", L"M/d/yy", L"MM/dd/yy", L"MM/dd/yyyy", L"yy/MM/dd", L"yyyy-MM-dd", L"dd-MMM-yy", NULL };
	static const wchar_t* const longDates[] = { L"dddd, MMMM d, yyyy", L"MMMM d, yyyy", L"dddd, d MMMM, yyyy", L"d MMMM, yyyy", NULL };
	static const wchar_t* const yearMonths[] = { L"MMMM yyyy", NULL };
	for (const wchar_t* const* format = (flags & 8) != 0 ? yearMonths : (flags & 2) != 0 ? longDates : shortDates; *format != NULL; format++)
	{
		wchar_t text[48];
		wcscpy(text, *format);
		if (!callback(text, 1, parameter))
			break;
	}
	return TRUE;
}

// One language, as a list ends: the name, its terminator and the list's
static BOOL PhxLanguageList(ULONG* count, wchar_t* buffer, ULONG* size)
{
	static const wchar_t list[7] = { 'e', 'n', '-', 'U', 'S', 0, 0 };
	*count = 1;
	if (buffer != NULL && *size < 7)
	{
		*size = 7;
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return FALSE;
	}
	if (buffer != NULL)
		memcpy(buffer, list, sizeof(list));
	*size = 7;
	return TRUE;
}

PHXAPI BOOL GetUserPreferredUILanguages(DWORD flags, ULONG* count, wchar_t* buffer, ULONG* size)
{
	(void)flags;
	return PhxLanguageList(count, buffer, size);
}

PHXAPI BOOL GetSystemPreferredUILanguages(DWORD flags, ULONG* count, wchar_t* buffer, ULONG* size)
{
	(void)flags;
	return PhxLanguageList(count, buffer, size);
}

PHXAPI BOOL GetThreadPreferredUILanguages(DWORD flags, ULONG* count, wchar_t* buffer, ULONG* size)
{
	(void)flags;
	return PhxLanguageList(count, buffer, size);
}

PHXAPI int ResolveLocaleName(const wchar_t* name, wchar_t* resolved, int size)
{
	(void)name;
	if (size < 6)
	{
		SetLastError(ERROR_INSUFFICIENT_BUFFER);
		return 0;
	}
	wcscpy(resolved, L"en-US");
	return 6;
}

static BOOL PhxSameUnits(const wchar_t* left, const wchar_t* right, int count, BOOL ignoreCase)
{
	for (int i = 0; i < count; i++)
	{
		if (left[i] != right[i] && (!ignoreCase || towlower(left[i]) != towlower(right[i])))
			return FALSE;
	}
	return TRUE;
}

// Where the value is in the source, by code units and optionally without case: from either end, or only at one of them
static int PhxFindString(DWORD flags, const wchar_t* source, int sourceLength, const wchar_t* value, int valueLength, BOOL ignoreCase, int* found)
{
	if (source == NULL || value == NULL)
	{
		SetLastError(ERROR_INVALID_PARAMETER);
		return -1;
	}
	if (sourceLength < 0)
		sourceLength = (int)wcslen(source);
	if (valueLength < 0)
		valueLength = (int)wcslen(value);
	BOOL fromEnd = (flags & (FIND_FROMEND | FIND_ENDSWITH)) != 0;
	BOOL anchored = (flags & (FIND_STARTSWITH | FIND_ENDSWITH)) != 0;
	int last = sourceLength - valueLength;
	SetLastError(ERROR_SUCCESS);
	for (int step = 0; step <= last; step++)
	{
		int at = fromEnd ? last - step : step;
		if (PhxSameUnits(source + at, value, valueLength, ignoreCase))
		{
			if (found != NULL)
				*found = valueLength;
			return at;
		}
		if (anchored)
			break;
	}
	return -1;
}

PHXAPI int FindNLSStringEx(const wchar_t* locale, DWORD flags, const wchar_t* source, int sourceLength, const wchar_t* value, int valueLength, int* found, PVOID version, PVOID reserved, LONG64 sortHandle)
{
	(void)locale;
	(void)version;
	(void)reserved;
	(void)sortHandle;
	return PhxFindString(flags, source, sourceLength, value, valueLength, (flags & PhxIgnoreCaseFlags) != 0, found);
}

PHXAPI int FindStringOrdinal(DWORD flags, const wchar_t* source, int sourceLength, const wchar_t* value, int valueLength, BOOL ignoreCase)
{
	return PhxFindString(flags, source, sourceLength, value, valueLength, ignoreCase, NULL);
}

static void PhxFillTimeZone(TIME_ZONE_INFORMATION* zone)
{
	memset(zone, 0, sizeof(TIME_ZONE_INFORMATION));
	wcscpy(zone->StandardName, L"Coordinated Universal Time");
	wcscpy(zone->DaylightName, L"Coordinated Universal Time");
}

PHXAPI DWORD GetTimeZoneInformation(TIME_ZONE_INFORMATION* zone)
{
	PhxFillTimeZone(zone);
	return 0;
}

PHXAPI DWORD GetDynamicTimeZoneInformation(DYNAMIC_TIME_ZONE_INFORMATION* zone)
{
	memset(zone, 0, sizeof(DYNAMIC_TIME_ZONE_INFORMATION));
	PhxFillTimeZone(&zone->Zone);
	wcscpy(zone->TimeZoneKeyName, L"UTC");
	return 0;
}

PHXAPI BOOL GetTimeZoneInformationForYear(WORD year, DYNAMIC_TIME_ZONE_INFORMATION* dynamic, TIME_ZONE_INFORMATION* zone)
{
	(void)year;
	(void)dynamic;
	PhxFillTimeZone(zone);
	return TRUE;
}

PHXAPI BOOL SystemTimeToTzSpecificLocalTime(const TIME_ZONE_INFORMATION* zone, const SYSTEMTIME* universal, SYSTEMTIME* local)
{
	(void)zone;
	*local = *universal;
	return TRUE;
}

PHXAPI BOOL FileTimeToLocalFileTime(const FILETIME* universal, FILETIME* local)
{
	*local = *universal;
	return TRUE;
}

PHXAPI BOOL LocalFileTimeToFileTime(const FILETIME* local, FILETIME* universal)
{
	*universal = *local;
	return TRUE;
}

PHXAPI void GetLocalTime(SYSTEMTIME* time)
{
	GetSystemTime(time);
}
