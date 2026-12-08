// The first program: the C runtime starts, formats, reads its arguments and returns its exit code
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int s_exits;

static void AtExit(void)
{
	printf("atexit %d\n", ++s_exits);
}

int main(int argc, char** argv)
{
	printf("hello from %s\n", argc > 0 && strrchr(argv[0], '\\') != NULL ? strrchr(argv[0], '\\') + 1 : "?");
	for (int i = 1; i < argc; i++)
		printf("argument %d: [%s]\n", i, argv[i]);
	printf("%d %5d|%-5d|%05d %u %x %X %#x %o %c %s %.3s %%\n", -42, 42, 42, 42, 4000000000u, 255, 255, 255, 8, 'c', "text", "truncated");
	printf("%lld %llu %I64d %zu %p\n", -9000000000000000000ll, 18000000000000000000ull, 1234567890123ll, (size_t)123456, (void*)0x1234ABCD);
	printf("%f %.2f %10.3f %e %g %g %g\n", 3.14159265, 2.5, -1.5, 12345.678, 0.0001, 1e20, 100.0);
	char buffer[64];
	int length = snprintf(buffer, sizeof(buffer), "%s-%d", "snprintf", 7);
	printf("%s (%d)\n", buffer, length);
	fflush(stdout);
	fprintf(stderr, "to stderr\n");
	fputs("fputs\n", stdout);
	puts("puts");
	putchar('!');
	putchar('\n');
	char* block = (char*)malloc(100);
	strcpy(block, "heap");
	block = (char*)realloc(block, 100000);
	printf("%s %d\n", block, atoi("123") + (int)strtol("0x10", NULL, 16));
	free(block);
	atexit(AtExit);
	atexit(AtExit);
	fflush(stdout);
	return 7;
}
