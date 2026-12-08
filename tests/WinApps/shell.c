// The command interpreter from a program's side: system, _popen in both directions, and a script given to CreateProcess, each of which runs cmd.exe
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>

static void Commands(void)
{
	int present = system(NULL) != 0;
	printf("interpreter %d\n", present);
	fflush(stdout);
	int echoed = system("echo from system");
	int code = system("exit 3");
	int missing = system("nosuchcommand 2>nul");
	printf("system: %d %d %d\n", echoed, code, missing);
	fflush(stdout);
	int piped = system("findstr.exe fox corpus\\fox.txt | sort.exe /r");
	printf("piped: %d\n", piped);
	fflush(stdout);
}

static void Pipes(void)
{
	char line[256];
	int lines = 0;
	FILE* from = _popen("findstr.exe /n lazy corpus\\fox.txt", "r");
	while (from != NULL && fgets(line, sizeof(line), from) != NULL)
	{
		line[strcspn(line, "\r\n")] = 0;
		printf("read [%s]\n", line);
		lines++;
	}
	int closed = from != NULL ? _pclose(from) : -1;
	printf("popen read: %d lines, closed %d\n", lines, closed);
	fflush(stdout);
	FILE* to = _popen("sort.exe", "w");
	if (to != NULL)
		fputs("pear\napple\nmango\n", to);
	closed = to != NULL ? _pclose(to) : -1;
	printf("popen write: closed %d\n", closed);
	FILE* failing = _popen("exit 9", "r");
	closed = failing != NULL ? _pclose(failing) : -1;
	printf("popen exit: %d\n", closed);
	fflush(stdout);
}

static void Script(void)
{
	STARTUPINFOA startup;
	PROCESS_INFORMATION child;
	char line[] = "data\\script.cmd one \"two words\"";
	DWORD code = 0;
	memset(&startup, 0, sizeof(startup));
	startup.cb = sizeof(startup);
	if (!CreateProcessA(NULL, line, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &child))
	{
		printf("script: not started, %lu\n", GetLastError());
		return;
	}
	WaitForSingleObject(child.hProcess, INFINITE);
	GetExitCodeProcess(child.hProcess, &code);
	CloseHandle(child.hThread);
	CloseHandle(child.hProcess);
	printf("script: exit %lu\n", code);
}

int main(void)
{
	Commands();
	Pipes();
	Script();
	return 0;
}
