// The registry as programs find it on Alloy: there is none yet, so no key opens and nothing can be written, and every program takes the path it has for a missing setting
#include "host.h"
#include "crt.h"

#define ERROR_FILE_NOT_FOUND 2
#define ERROR_ACCESS_DENIED 5
#define ERROR_NO_MORE_ITEMS 259

PHXAPI LONG RegOpenKeyExW(HKEY key, const wchar_t* subKey, DWORD options, DWORD access, HKEY* result)
{
	(void)key;
	(void)subKey;
	(void)options;
	(void)access;
	if (result != NULL)
		*result = NULL;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI LONG RegOpenKeyExA(HKEY key, const char* subKey, DWORD options, DWORD access, HKEY* result)
{
	(void)subKey;
	return RegOpenKeyExW(key, NULL, options, access, result);
}

PHXAPI LONG RegOpenKeyW(HKEY key, const wchar_t* subKey, HKEY* result)
{
	return RegOpenKeyExW(key, subKey, 0, 0, result);
}

PHXAPI LONG RegCreateKeyExW(HKEY key, const wchar_t* subKey, DWORD reserved, wchar_t* className, DWORD options, DWORD access, PVOID security, HKEY* result, DWORD* disposition)
{
	(void)key;
	(void)subKey;
	(void)reserved;
	(void)className;
	(void)options;
	(void)access;
	(void)security;
	(void)disposition;
	if (result != NULL)
		*result = NULL;
	return ERROR_ACCESS_DENIED;
}

PHXAPI LONG RegCloseKey(HKEY key)
{
	(void)key;
	return ERROR_SUCCESS;
}

PHXAPI LONG RegQueryValueExW(HKEY key, const wchar_t* name, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	(void)key;
	(void)name;
	(void)reserved;
	(void)type;
	(void)data;
	(void)size;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI LONG RegQueryValueExA(HKEY key, const char* name, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	(void)name;
	return RegQueryValueExW(key, NULL, reserved, type, data, size);
}

PHXAPI LONG RegGetValueW(HKEY key, const wchar_t* subKey, const wchar_t* name, DWORD flags, DWORD* type, PVOID data, DWORD* size)
{
	(void)key;
	(void)subKey;
	(void)name;
	(void)flags;
	(void)type;
	(void)data;
	(void)size;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI LONG RegEnumKeyExW(HKEY key, DWORD index, wchar_t* name, DWORD* nameSize, DWORD* reserved, wchar_t* className, DWORD* classSize, FILETIME* written)
{
	(void)key;
	(void)index;
	(void)name;
	(void)nameSize;
	(void)reserved;
	(void)className;
	(void)classSize;
	(void)written;
	return ERROR_NO_MORE_ITEMS;
}

PHXAPI LONG RegEnumValueW(HKEY key, DWORD index, wchar_t* name, DWORD* nameSize, DWORD* reserved, DWORD* type, BYTE* data, DWORD* size)
{
	(void)key;
	(void)index;
	(void)name;
	(void)nameSize;
	(void)reserved;
	(void)type;
	(void)data;
	(void)size;
	return ERROR_NO_MORE_ITEMS;
}

PHXAPI LONG RegQueryInfoKeyW(HKEY key, wchar_t* className, DWORD* classSize, DWORD* reserved, DWORD* subKeys, DWORD* maxSubKey, DWORD* maxClass, DWORD* values, DWORD* maxName, DWORD* maxValue, DWORD* security, FILETIME* written)
{
	(void)key;
	(void)className;
	(void)classSize;
	(void)reserved;
	(void)subKeys;
	(void)maxSubKey;
	(void)maxClass;
	(void)values;
	(void)maxName;
	(void)maxValue;
	(void)security;
	(void)written;
	return ERROR_INVALID_HANDLE;
}

PHXAPI LONG RegSetValueExW(HKEY key, const wchar_t* name, DWORD reserved, DWORD type, const BYTE* data, DWORD size)
{
	(void)key;
	(void)name;
	(void)reserved;
	(void)type;
	(void)data;
	(void)size;
	return ERROR_ACCESS_DENIED;
}

PHXAPI LONG RegDeleteValueW(HKEY key, const wchar_t* name)
{
	(void)key;
	(void)name;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI LONG RegDeleteKeyW(HKEY key, const wchar_t* subKey)
{
	(void)key;
	(void)subKey;
	return ERROR_FILE_NOT_FOUND;
}

PHXAPI LONG RegFlushKey(HKEY key)
{
	(void)key;
	return ERROR_SUCCESS;
}

PHXAPI LONG RegNotifyChangeKeyValue(HKEY key, BOOL subtree, DWORD filter, HANDLE event, BOOL asynchronous)
{
	(void)key;
	(void)subtree;
	(void)filter;
	(void)event;
	(void)asynchronous;
	return ERROR_INVALID_HANDLE;
}
