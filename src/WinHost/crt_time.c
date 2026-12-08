// The C runtime's clock and calendar for programs. Alloy keeps UTC and has no time zones, so local time is UTC
#include "host.h"
#include "crt.h"

#define PhxSecondsPerDay 86400
#define PhxFileTimeEpoch 116444736000000000LL
#define PhxMaxTime 0x793582AFFLL

typedef struct
{
	int tm_sec;
	int tm_min;
	int tm_hour;
	int tm_mday;
	int tm_mon;
	int tm_year;
	int tm_wday;
	int tm_yday;
	int tm_isdst;
} PhxTm;

typedef struct { __time64_t Time; unsigned short Milliseconds; short TimeZone; short Daylight; } PhxTimeb;
typedef struct { __time64_t Seconds; long Nanoseconds; } PhxTimespec;

static const char* const s_days[7] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char* const s_months[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
static ULONGLONG s_clockStart;
static long s_timezone;
static int s_daylight;
static long s_dstBias;
static char* s_zoneNames[2] = { "UTC", "UTC" };
static __declspec(thread) PhxTm t_tm;
static __declspec(thread) char t_text[32];

void PhxStartClock(void)
{
	s_clockStart = GetTickCount64();
}

// Days since 1970-01-01 from a date in the proleptic Gregorian calendar and back, by 400-year eras
static __int64 PhxDaysFromDate(__int64 year, int month, int day)
{
	year -= month <= 2;
	__int64 era = (year >= 0 ? year : year - 399) / 400;
	int yearOfEra = (int)(year - era * 400);
	int dayOfYear = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
	int dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
	return era * 146097 + dayOfEra - 719468;
}

static void PhxDateFromDays(__int64 days, int* year, int* month, int* day)
{
	days += 719468;
	__int64 era = (days >= 0 ? days : days - 146096) / 146097;
	int dayOfEra = (int)(days - era * 146097);
	int yearOfEra = (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 - dayOfEra / 146096) / 365;
	int dayOfYear = dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
	int shifted = (5 * dayOfYear + 2) / 153;
	*day = dayOfYear - (153 * shifted + 2) / 5 + 1;
	*month = shifted < 10 ? shifted + 3 : shifted - 9;
	*year = (int)(yearOfEra + era * 400) + (*month <= 2);
}

PHXAPI __time64_t _time64(__time64_t* out)
{
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	__time64_t seconds = (((__int64)now.dwHighDateTime << 32 | now.dwLowDateTime) - PhxFileTimeEpoch) / 10000000;
	if (out != NULL)
		*out = seconds;
	return seconds;
}

PHXAPI long _time32(long* out)
{
	long seconds = (long)_time64(NULL);
	if (out != NULL)
		*out = seconds;
	return seconds;
}

// Milliseconds since the program started
PHXAPI long clock(void)
{
	return (long)(GetTickCount64() - s_clockStart);
}

PHXAPI double _difftime64(__time64_t end, __time64_t start)
{
	return (double)(end - start);
}

PHXAPI errno_t _gmtime64_s(PhxTm* tm, const __time64_t* time)
{
	if (tm == NULL || time == NULL || *time < 0 || *time > PhxMaxTime)
	{
		if (tm != NULL)
			memset(tm, 0xFF, sizeof(PhxTm));
		return EINVAL;
	}
	__int64 days = *time / PhxSecondsPerDay;
	int seconds = (int)(*time % PhxSecondsPerDay);
	int year;
	int month;
	int day;
	PhxDateFromDays(days, &year, &month, &day);
	tm->tm_sec = seconds % 60;
	tm->tm_min = seconds / 60 % 60;
	tm->tm_hour = seconds / 3600;
	tm->tm_mday = day;
	tm->tm_mon = month - 1;
	tm->tm_year = year - 1900;
	tm->tm_wday = (int)((days + 4) % 7);
	tm->tm_yday = (int)(days - PhxDaysFromDate(year, 1, 1));
	tm->tm_isdst = 0;
	return 0;
}

PHXAPI PhxTm* _gmtime64(const __time64_t* time)
{
	errno_t error = _gmtime64_s(&t_tm, time);
	if (error != 0)
		errno = error;
	return error == 0 ? &t_tm : NULL;
}

PHXAPI errno_t _localtime64_s(PhxTm* tm, const __time64_t* time)
{
	return _gmtime64_s(tm, time);
}

PHXAPI PhxTm* _localtime64(const __time64_t* time)
{
	return _gmtime64(time);
}

// Fields out of range carry into the next larger, and the structure comes back in normal form with its weekday and day of year
PHXAPI __time64_t _mkgmtime64(PhxTm* tm)
{
	__int64 months = (__int64)tm->tm_year * 12 + tm->tm_mon;
	__int64 year = 1900 + (months >= 0 ? months / 12 : (months - 11) / 12);
	int month = (int)(months - (year - 1900) * 12);
	__int64 days = PhxDaysFromDate(year, month + 1, 1) + tm->tm_mday - 1;
	__time64_t time = days * PhxSecondsPerDay + (__int64)tm->tm_hour * 3600 + (__int64)tm->tm_min * 60 + tm->tm_sec;
	if (_gmtime64_s(tm, &time) != 0)
	{
		errno = EINVAL;
		return -1;
	}
	return time;
}

PHXAPI __time64_t _mktime64(PhxTm* tm)
{
	return _mkgmtime64(tm);
}

PHXAPI errno_t asctime_s(char* buffer, size_t size, const PhxTm* tm)
{
	if (buffer == NULL || size < 26 || tm == NULL || tm->tm_wday < 0 || tm->tm_wday > 6 || tm->tm_mon < 0 || tm->tm_mon > 11)
		return EINVAL;
	PhxFormat(buffer, size, "%.3s %.3s %2d %02d:%02d:%02d %d\n", s_days[tm->tm_wday], s_months[tm->tm_mon], tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_year + 1900);
	return 0;
}

PHXAPI char* asctime(const PhxTm* tm)
{
	return asctime_s(t_text, sizeof(t_text), tm) == 0 ? t_text : NULL;
}

PHXAPI errno_t _ctime64_s(char* buffer, size_t size, const __time64_t* time)
{
	PhxTm tm;
	errno_t error = _gmtime64_s(&tm, time);
	return error != 0 ? error : asctime_s(buffer, size, &tm);
}

PHXAPI char* _ctime64(const __time64_t* time)
{
	return _ctime64_s(t_text, sizeof(t_text), time) == 0 ? t_text : NULL;
}

typedef struct
{
	char* Buffer;
	size_t Size;
	size_t Used;
	BOOL Full;
} PhxTimeText;

static void PhxTimePut(PhxTimeText* text, const char* characters, size_t count)
{
	if (text->Used + count >= text->Size)
	{
		text->Full = TRUE;
		return;
	}
	memcpy(text->Buffer + text->Used, characters, count);
	text->Used += count;
}

static void PhxTimeNumber(PhxTimeText* text, int value, int width, char pad, BOOL plain)
{
	char digits[16];
	int length = PhxFormat(digits, sizeof(digits), plain ? "%d" : pad == ' ' ? "%*d" : "%0*d", plain ? value : width, value);
	PhxTimePut(text, digits, (size_t)length);
}

// The ISO 8601 week a date belongs to and that week's year, which near January 1 is not the date's own
static int PhxIsoWeek(const PhxTm* tm, int* year)
{
	int weekday = (tm->tm_wday + 6) % 7;
	int week = (tm->tm_yday - weekday + 10) / 7;
	*year = tm->tm_year + 1900;
	if (week < 1)
	{
		int previous = *year - 1;
		BOOL leap = (previous % 4 == 0 && previous % 100 != 0) || previous % 400 == 0;
		int days = tm->tm_yday + (leap ? 366 : 365);
		*year = previous;
		return (days - weekday + 10) / 7;
	}
	BOOL leap = (*year % 4 == 0 && *year % 100 != 0) || *year % 400 == 0;
	if (week == 53 && tm->tm_yday - weekday + 3 >= (leap ? 366 : 365))
	{
		*year += 1;
		return 1;
	}
	return week;
}

static void PhxTimeFormat(PhxTimeText* text, const char* format, const PhxTm* tm)
{
	for (const char* at = format; *at != 0 && !text->Full; at++)
	{
		if (*at != '%')
		{
			PhxTimePut(text, at, 1);
			continue;
		}
		BOOL plain = FALSE;
		at++;
		if (*at == '#')
		{
			plain = TRUE;
			at++;
		}
		if (*at == 'E' || *at == 'O')
			at++;
		int isoYear;
		int hour12 = tm->tm_hour % 12 == 0 ? 12 : tm->tm_hour % 12;
		switch (*at)
		{
		case 'a':
			PhxTimePut(text, s_days[tm->tm_wday % 7], 3);
			break;
		case 'A':
			PhxTimePut(text, s_days[tm->tm_wday % 7], strlen(s_days[tm->tm_wday % 7]));
			break;
		case 'b':
		case 'h':
			PhxTimePut(text, s_months[tm->tm_mon % 12], 3);
			break;
		case 'B':
			PhxTimePut(text, s_months[tm->tm_mon % 12], strlen(s_months[tm->tm_mon % 12]));
			break;
		case 'c':
			PhxTimeFormat(text, plain ? "%A, %B %d, %Y %H:%M:%S" : "%a %b %e %H:%M:%S %Y", tm);
			break;
		case 'C':
			PhxTimeNumber(text, (tm->tm_year + 1900) / 100, 2, '0', plain);
			break;
		case 'd':
			PhxTimeNumber(text, tm->tm_mday, 2, '0', plain);
			break;
		case 'D':
			PhxTimeFormat(text, "%m/%d/%y", tm);
			break;
		case 'e':
			PhxTimeNumber(text, tm->tm_mday, 2, ' ', plain);
			break;
		case 'F':
			PhxTimeFormat(text, "%Y-%m-%d", tm);
			break;
		case 'g':
			PhxIsoWeek(tm, &isoYear);
			PhxTimeNumber(text, isoYear % 100, 2, '0', plain);
			break;
		case 'G':
			PhxIsoWeek(tm, &isoYear);
			PhxTimeNumber(text, isoYear, 4, '0', plain);
			break;
		case 'H':
			PhxTimeNumber(text, tm->tm_hour, 2, '0', plain);
			break;
		case 'I':
			PhxTimeNumber(text, hour12, 2, '0', plain);
			break;
		case 'j':
			PhxTimeNumber(text, tm->tm_yday + 1, 3, '0', plain);
			break;
		case 'm':
			PhxTimeNumber(text, tm->tm_mon + 1, 2, '0', plain);
			break;
		case 'M':
			PhxTimeNumber(text, tm->tm_min, 2, '0', plain);
			break;
		case 'n':
			PhxTimePut(text, "\n", 1);
			break;
		case 'p':
			PhxTimePut(text, tm->tm_hour < 12 ? "AM" : "PM", 2);
			break;
		case 'r':
			PhxTimeFormat(text, "%I:%M:%S %p", tm);
			break;
		case 'R':
			PhxTimeFormat(text, "%H:%M", tm);
			break;
		case 'S':
			PhxTimeNumber(text, tm->tm_sec, 2, '0', plain);
			break;
		case 't':
			PhxTimePut(text, "\t", 1);
			break;
		case 'T':
		case 'X':
			PhxTimeFormat(text, "%H:%M:%S", tm);
			break;
		case 'u':
			PhxTimeNumber(text, tm->tm_wday == 0 ? 7 : tm->tm_wday, 1, '0', plain);
			break;
		case 'U':
			PhxTimeNumber(text, (tm->tm_yday + 7 - tm->tm_wday) / 7, 2, '0', plain);
			break;
		case 'V':
			PhxTimeNumber(text, PhxIsoWeek(tm, &isoYear), 2, '0', plain);
			break;
		case 'w':
			PhxTimeNumber(text, tm->tm_wday, 1, '0', plain);
			break;
		case 'W':
			PhxTimeNumber(text, (tm->tm_yday + 7 - (tm->tm_wday + 6) % 7) / 7, 2, '0', plain);
			break;
		case 'x':
			PhxTimeFormat(text, plain ? "%A, %B %d, %Y" : "%m/%d/%y", tm);
			break;
		case 'y':
			PhxTimeNumber(text, (tm->tm_year + 1900) % 100, 2, '0', plain);
			break;
		case 'Y':
			PhxTimeNumber(text, tm->tm_year + 1900, 4, '0', plain);
			break;
		case 'z':
			PhxTimePut(text, "+0000", 5);
			break;
		case 'Z':
			PhxTimePut(text, s_zoneNames[0], strlen(s_zoneNames[0]));
			break;
		case '%':
			PhxTimePut(text, "%", 1);
			break;
		default:
			text->Full = TRUE;
			break;
		}
		if (*at == 0)
			break;
	}
}

// The count of characters written, or zero with nothing promised about the buffer when the text did not fit
PHXAPI size_t strftime(char* buffer, size_t size, const char* format, const PhxTm* tm)
{
	PhxTimeText text = { buffer, size, 0, FALSE };
	if (buffer == NULL || size == 0 || format == NULL || tm == NULL)
	{
		errno = EINVAL;
		return 0;
	}
	PhxTimeFormat(&text, format, tm);
	if (text.Full)
	{
		buffer[0] = 0;
		errno = ERANGE;
		return 0;
	}
	buffer[text.Used] = 0;
	return text.Used;
}

PHXAPI size_t _strftime_l(char* buffer, size_t size, const char* format, const PhxTm* tm, PVOID locale)
{
	(void)locale;
	return strftime(buffer, size, format, tm);
}

PHXAPI size_t wcsftime(wchar_t* buffer, size_t size, const wchar_t* format, const PhxTm* tm)
{
	char* narrowFormat = PhxAnsiFromWide(format);
	char* narrow = (char*)malloc(size * 3 + 1);
	size_t length = strftime(narrow, size * 3 + 1, narrowFormat, tm);
	int converted = length != 0 ? MultiByteToWideChar(65001, 0, narrow, (int)length, buffer, (int)size - 1) : 0;
	free(narrowFormat);
	free(narrow);
	if (size != 0)
		buffer[converted] = 0;
	return (size_t)converted;
}

PHXAPI errno_t _ftime64_s(PhxTimeb* time)
{
	FILETIME now;
	GetSystemTimeAsFileTime(&now);
	__int64 ticks = ((__int64)now.dwHighDateTime << 32 | now.dwLowDateTime) - PhxFileTimeEpoch;
	time->Time = ticks / 10000000;
	time->Milliseconds = (unsigned short)(ticks / 10000 % 1000);
	time->TimeZone = 0;
	time->Daylight = 0;
	return 0;
}

PHXAPI void _ftime64(PhxTimeb* time)
{
	_ftime64_s(time);
}

PHXAPI int _timespec64_get(PhxTimespec* time, int base)
{
	FILETIME now;
	if (base != 1)
		return 0;
	GetSystemTimeAsFileTime(&now);
	__int64 ticks = ((__int64)now.dwHighDateTime << 32 | now.dwLowDateTime) - PhxFileTimeEpoch;
	time->Seconds = ticks / 10000000;
	time->Nanoseconds = (long)(ticks % 10000000) * 100;
	return base;
}

PHXAPI void _tzset(void)
{
}

PHXAPI long* __timezone(void)
{
	return &s_timezone;
}

PHXAPI int* __daylight(void)
{
	return &s_daylight;
}

PHXAPI long* __dstbias(void)
{
	return &s_dstBias;
}

PHXAPI char** __tzname(void)
{
	return s_zoneNames;
}

PHXAPI errno_t _get_timezone(long* seconds)
{
	*seconds = 0;
	return 0;
}

PHXAPI errno_t _get_daylight(int* hours)
{
	*hours = 0;
	return 0;
}

PHXAPI errno_t _get_dstbias(long* seconds)
{
	*seconds = 0;
	return 0;
}

PHXAPI errno_t _get_tzname(size_t* length, char* buffer, size_t size, int index)
{
	const char* name = s_zoneNames[index != 0];
	*length = strlen(name) + 1;
	if (buffer == NULL || size < *length)
		return buffer == NULL && size == 0 ? 0 : ERANGE;
	memcpy(buffer, name, *length);
	return 0;
}

// What the C++ library's locale asks the C runtime for: the names of days and months in one string, each short name then the long one after a colon, and the time names as a block it only hands back to _Strftime
PHXAPI char* _Getdays(void)
{
	return _strdup(":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday");
}

PHXAPI char* _Getmonths(void)
{
	return _strdup(":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December");
}

PHXAPI wchar_t* _W_Getdays(void)
{
	return _wcsdup(L":Sun:Sunday:Mon:Monday:Tue:Tuesday:Wed:Wednesday:Thu:Thursday:Fri:Friday:Sat:Saturday");
}

PHXAPI wchar_t* _W_Getmonths(void)
{
	return _wcsdup(L":Jan:January:Feb:February:Mar:March:Apr:April:May:May:Jun:June:Jul:July:Aug:August:Sep:September:Oct:October:Nov:November:Dec:December");
}

PHXAPI void* _Gettnames(void)
{
	return calloc(1, 16);
}

PHXAPI void* _W_Gettnames(void)
{
	return calloc(1, 16);
}

PHXAPI size_t _Strftime(char* buffer, size_t size, const char* format, const PhxTm* tm, void* names)
{
	(void)names;
	return strftime(buffer, size, format, tm);
}

PHXAPI size_t _Wcsftime(wchar_t* buffer, size_t size, const wchar_t* format, const PhxTm* tm, void* names)
{
	(void)names;
	return wcsftime(buffer, size, format, tm);
}
