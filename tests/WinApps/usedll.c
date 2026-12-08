// DLLs: one bound at load through the import table, the same one found again by name, exports by GetProcAddress, and a system DLL's function looked up at run time
#include <windows.h>
#include <stdio.h>

__declspec(dllimport) int PluginValue;
__declspec(dllimport) int PluginAdd(int a, int b);
__declspec(dllimport) int PluginCounter(void);
__declspec(dllimport) int PluginAttached(void);

static DWORD WINAPI Worker(LPVOID parameter)
{
	(void)parameter;
	return (DWORD)PluginCounter();
}

int main(void)
{
	printf("import: %d + %d = %d, data %d\n", 2, 3, PluginAdd(2, 3), PluginValue);
	int first = PluginCounter();
	int second = PluginCounter();
	printf("counter %d %d\n", first, second);
	HANDLE thread = CreateThread(NULL, 0, Worker, NULL, 0, NULL);
	WaitForSingleObject(thread, INFINITE);
	DWORD code = 0;
	GetExitCodeThread(thread, &code);
	printf("counter on another thread %lu, attached %d\n", code, PluginAttached());

	HMODULE module = LoadLibraryA("plugin.dll");
	HMODULE again = GetModuleHandleA("plugin");
	char path[MAX_PATH];
	DWORD length = GetModuleFileNameA(module, path, MAX_PATH);
	const char* name = length != 0 && strrchr(path, '\\') != NULL ? strrchr(path, '\\') + 1 : "?";
	printf("LoadLibrary %s, same handle %d\n", name, module != NULL && module == again);
	int (*add)(int, int) = (int (*)(int, int))GetProcAddress(module, "PluginAdd");
	void (*upper)(char*) = (void (*)(char*))GetProcAddress(module, "PluginUpper");
	char text[] = "shouted";
	if (upper != NULL)
		upper(text);
	printf("GetProcAddress: %d, %s, missing %p\n", add != NULL ? add(40, 2) : -1, text, (void*)GetProcAddress(module, "NoSuchExport"));

	HMODULE kernel = GetModuleHandleA("kernel32.dll");
	DWORD (WINAPI* tick)(void) = (DWORD (WINAPI*)(void))GetProcAddress(kernel, "GetCurrentProcessId");
	printf("kernel32 %d, GetCurrentProcessId %d\n", kernel != NULL, tick != NULL && tick() == GetCurrentProcessId());
	HMODULE missing = LoadLibraryA("nosuch.dll");
	DWORD error = GetLastError();
	printf("missing library %p, error %lu\n", (void*)missing, error);
	FreeLibrary(module);
	return 0;
}
