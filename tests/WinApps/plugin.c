// A DLL for usedll: exports by name, a data export, its own thread-local data, and a DllMain that counts what the loader tells it
#include <windows.h>

static int s_attached;
static int s_threadAttaches;
static __declspec(thread) int t_counter = 1000;

__declspec(dllexport) int PluginValue = 31337;

__declspec(dllexport) int PluginAdd(int a, int b)
{
	return a + b;
}

__declspec(dllexport) int PluginCounter(void)
{
	return ++t_counter;
}

__declspec(dllexport) int PluginAttached(void)
{
	return s_attached * 100 + s_threadAttaches;
}

__declspec(dllexport) void PluginUpper(char* text)
{
	CharUpperBuffA(text, lstrlenA(text));
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved)
{
	(void)instance;
	(void)reserved;
	if (reason == DLL_PROCESS_ATTACH)
		s_attached++;
	else if (reason == DLL_THREAD_ATTACH)
		s_threadAttaches++;
	return TRUE;
}
