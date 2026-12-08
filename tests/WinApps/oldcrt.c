// A program built the way MinGW's and Windows' own small tools are: against msvcrt.dll, the C runtime Windows has carried since the 1990s, through an import library made from msvcrt.def; nothing of the compiler's own runtime is linked, so the start-up call, the stream layout its macros read, the variables imported as data and the names whose meaning that DLL fixed are all the DLL's
#include <stdarg.h>
#include <stddef.h>
#include <setjmp.h>

typedef __int64 oldtime;
typedef struct { char* _ptr; int _cnt; char* _base; int _flag; int _file; int _charbuf; int _bufsiz; char* _tmpfname; } FILE;
struct oldtm { int tm_sec, tm_min, tm_hour, tm_mday, tm_mon, tm_year, tm_wday, tm_yday, tm_isdst; };
struct oldtimeb { oldtime time; unsigned short millitm; short timezone; short dstflag; };
struct oldstat { unsigned st_dev; unsigned short st_ino; unsigned short st_mode; short st_nlink; short st_uid; short st_gid; unsigned st_rdev; long st_size; oldtime st_atime, st_mtime, st_ctime; };
struct oldstati64 { unsigned st_dev; unsigned short st_ino; unsigned short st_mode; short st_nlink; short st_uid; short st_gid; unsigned st_rdev; __int64 st_size; oldtime st_atime, st_mtime, st_ctime; };
struct oldfind { unsigned attrib; oldtime time_create, time_access, time_write; unsigned long size; char name[260]; };
struct oldcomplex { double x, y; };
struct oldstartup { int newmode; };

__declspec(dllimport) extern FILE _iob[];
__declspec(dllimport) extern int _fmode;
__declspec(dllimport) extern int _commode;
__declspec(dllimport) extern int __argc;
__declspec(dllimport) extern char** __argv;
__declspec(dllimport) extern char** _environ;
__declspec(dllimport) extern char** __initenv;
__declspec(dllimport) extern char* _acmdln;
__declspec(dllimport) extern char* _pgmptr;
__declspec(dllimport) extern double _HUGE;
__declspec(dllimport) extern int __mb_cur_max;
__declspec(dllimport) extern unsigned short* _pctype;
__declspec(dllimport) extern int _sys_nerr;
__declspec(dllimport) extern char* _sys_errlist[];

int __getmainargs(int* argc, char*** argv, char*** envp, int wildcards, struct oldstartup* info);
void __set_app_type(int type);
FILE* __iob_func(void);
int _filbuf(FILE* stream);
int _flsbuf(int value, FILE* stream);
__declspec(noreturn) void exit(int code);
int atexit(void (*function)(void));
int (*_onexit(int (*function)(void)))(void);
void _lock(int number);
void _unlock(int number);
int* _errno(void);
int printf(const char* format, ...);
int fprintf(FILE* stream, const char* format, ...);
int sprintf(char* buffer, const char* format, ...);
int _snprintf(char* buffer, size_t count, const char* format, ...);
int vsnprintf(char* buffer, size_t count, const char* format, va_list arguments);
int _vsnprintf(char* buffer, size_t count, const char* format, va_list arguments);
int _scprintf(const char* format, ...);
int swprintf(wchar_t* buffer, const wchar_t* format, ...);
int _snwprintf(wchar_t* buffer, size_t count, const wchar_t* format, ...);
int wprintf(const wchar_t* format, ...);
int sprintf_s(char* buffer, size_t size, const char* format, ...);
int _snprintf_s(char* buffer, size_t size, size_t count, const char* format, ...);
int sscanf(const char* text, const char* format, ...);
int swscanf(const wchar_t* text, const wchar_t* format, ...);
int fscanf(FILE* stream, const char* format, ...);
FILE* fopen(const char* name, const char* mode);
int fclose(FILE* stream);
int fputc(int value, FILE* stream);
int fputs(const char* text, FILE* stream);
int fputws(const wchar_t* text, FILE* stream);
char* fgets(char* buffer, int count, FILE* stream);
int ungetc(int value, FILE* stream);
void rewind(FILE* stream);
long ftell(FILE* stream);
void clearerr(FILE* stream);
int setvbuf(FILE* stream, char* buffer, int mode, size_t size);
void perror(const char* text);
int remove(const char* name);
oldtime time(oldtime* out);
struct oldtm* gmtime(const oldtime* time);
oldtime _mkgmtime(struct oldtm* tm);
double difftime(oldtime end, oldtime start);
size_t strftime(char* buffer, size_t size, const char* format, const struct oldtm* tm);
void _ftime(struct oldtimeb* out);
int _stat(const char* name, struct oldstat* out);
int _fstat(int descriptor, struct oldstat* out);
int _stati64(const char* name, struct oldstati64* out);
intptr_t _findfirst(const char* pattern, struct oldfind* found);
int _findnext(intptr_t search, struct oldfind* found);
int _findclose(intptr_t search);
intptr_t _spawnl(int mode, const char* program, const char* first, ...);
intptr_t _spawnv(int mode, const char* program, const char* const* arguments);
intptr_t _spawnlp(int mode, const char* program, const char* first, ...);
intptr_t _cwait(int* status, intptr_t process, int action);
int _pipe(int* descriptors, unsigned int size, int mode);
int _dup(int descriptor);
int _dup2(int from, int to);
int _open(const char* name, int flags, ...);
int _close(int descriptor);
int _read(int descriptor, void* buffer, unsigned int count);
int _write(int descriptor, const void* buffer, unsigned int count);
long _lseek(int descriptor, long offset, int origin);
long _tell(int descriptor);
long _filelength(int descriptor);
int _eof(int descriptor);
int _chsize(int descriptor, long size);
int _umask(int mode);
int _unlink(const char* name);
int _access(const char* name, int mode);
int _chdir(const char* name);
char* _getcwd(char* buffer, int size);
void _splitpath(const char* path, char* drive, char* directory, char* name, char* extension);
void _makepath(char* path, const char* drive, const char* directory, const char* name, const char* extension);
char* _fullpath(char* buffer, const char* path, size_t size);
char* _mktemp(char* pattern);
char* _tempnam(const char* directory, const char* prefix);
int _putenv(const char* text);
char* getenv(const char* name);
double _j0(double x);
double _j1(double x);
double _jn(int order, double x);
double _y0(double x);
double _y1(double x);
double _yn(int order, double x);
double _cabs(struct oldcomplex value);
char* _ecvt(double value, int count, int* point, int* sign);
char* _fcvt(double value, int count, int* point, int* sign);
char* _gcvt(double value, int count, char* buffer);
void* _memccpy(void* destination, const void* source, int value, size_t count);
void _swab(char* source, char* destination, int count);
void* _lfind(const void* key, const void* base, unsigned int* count, unsigned int size, int (*compare)(const void*, const void*));
void* _lsearch(const void* key, void* base, unsigned int* count, unsigned int size, int (*compare)(const void*, const void*));
unsigned char* _mbschr(const unsigned char* text, unsigned int value);
size_t _mbslen(const unsigned char* text);
int _mbsicmp(const unsigned char* left, const unsigned char* right);
int _strncoll(const char* left, const char* right, size_t count);
int _strnicoll(const char* left, const char* right, size_t count);
int _stricoll(const char* left, const char* right);
char* _strrev(char* text);
char* _strnset(char* text, int value, size_t count);
char* _itoa(int value, char* buffer, int radix);
int atoi(const char* text);
void qsort(void* base, size_t count, size_t size, int (*compare)(const void*, const void*));
void free(void* block);
size_t strlen(const char* text);
int strcmp(const char* left, const char* right);
int strncmp(const char* left, const char* right, size_t count);
char* strcpy(char* destination, const char* source);
char* strstr(const char* text, const char* find);
char* strchr(const char* text, int value);
void* memset(void* destination, int value, size_t count);
void* memcpy(void* destination, const void* source, size_t count);

#define EOF (-1)
#define stdin (&__iob_func()[0])
#define stdout (&__iob_func()[1])
#define stderr (&__iob_func()[2])
#define getc(stream) (--(stream)->_cnt >= 0 ? 0xff & *(stream)->_ptr++ : _filbuf(stream))
#define putc(value, stream) (--(stream)->_cnt >= 0 ? 0xff & (*(stream)->_ptr++ = (char)(value)) : _flsbuf((value), (stream)))
#define feof(stream) ((stream)->_flag & 0x10)
#define ferror(stream) ((stream)->_flag & 0x20)
#define fileno(stream) ((stream)->_file)
#define errno (*_errno())

int _fltused = 1;

static char text[512];
static char word[128];
static wchar_t wide[128];
static char names[8][64];

static int Bounded(char* buffer, size_t count, const char* format, ...)
{
	va_list arguments;
	va_start(arguments, format);
	int written = vsnprintf(buffer, count, format, arguments);
	va_end(arguments);
	return written;
}

static int CompareNames(const void* left, const void* right)
{
	return strcmp((const char*)left, (const char*)right);
}

static int CompareNumbers(const void* left, const void* right)
{
	return *(const int*)left - *(const int*)right;
}

static void Jumper(jmp_buf* buffer)
{
	longjmp(*buffer, 5);
}

static void First(void)
{
	printf("exit: first registered, last called\n");
}

static int Second(void)
{
	printf("exit: second registered\n");
	return 0;
}

static void Arguments(int argc, char** argv)
{
	printf("arguments: %d", argc - 1);
	for (int i = 1; i < argc; i++)
		printf(" [%s]", argv[i]);
	printf("\n");
	printf("tables: %d %d %d %d %d\n", __argc == argc, __argv == argv, strstr(_acmdln, "one") != NULL, strstr(_pgmptr, "oldcrt") != NULL, __initenv != NULL);
}

static void Streams(void)
{
	int count = 0, lines = 0, value;
	printf("streams: %d %d %d %d %d\n", (int)(stderr - stdin), fileno(stdin), fileno(stdout), fileno(stderr), &_iob[1] == stdout);
	for (const char* at = "put a character at a time\n"; *at != 0; at++)
		putc(*at, stdout);
	FILE* file = fopen("data\\tidy.sh", "rb");
	while ((value = getc(file)) != EOF)
	{
		count++;
		lines += value == '\n';
	}
	int ended = feof(file) != 0;
	ungetc('Z', file);
	int again = getc(file);
	fputc('x', file);
	int failed = ferror(file) != 0;
	clearerr(file);
	printf("getc: %d bytes %d lines, end %d, pushed %c, error %d then %d\n", count, lines, ended, again, failed, ferror(file) != 0);
	fclose(file);
	file = fopen("oldcrt.tmp", "w+");
	fprintf(file, "%d %s\n", 42, "text");
	rewind(file);
	int number = 0;
	int fields = fscanf(file, "%d %s", &number, word);
	long position = ftell(file);
	printf("file: %d %d %s at %ld\n", fields, number, word, position);
	fclose(file);
	remove("oldcrt.tmp");
	fprintf(stderr, "to the error stream %d\n", 2);
	errno = 2;
	perror("perror");
	fputws(L"a wide line\n", stdout);
	wprintf(L"wprintf: %s %S %d\n", L"wide", "narrow", 3);
}

static void Printing(void)
{
	printf("exponent: %e %E %g %G\n", 12345.678, 0.000123, 1e-10, 1e20);
	printf("widths: [%5d] [%-5d] [%05d] [%+d] [%x] [%#X] [%o] [%5.2f] [%-8s] [%.2s] [%c]\n", 42, 42, 42, 42, 255, 255, 8, 3.14159, "ab", "xyz", 'c');
	printf("sizes: %I64d %I64u %I32d %lld %Id %hd %ld\n", 1234567890123ll, 18446744073709551615ull, -5, -9876543210ll, (intptr_t)-7, -3, 100000L);
	printf("pointer: %p\n", (void*)(size_t)0xABCD1234);
	printf("wide: %S %ls %ws %C\n", L"one", L"two", L"three", L'w');
	sprintf(text, "%zu|%zd", (size_t)5, (size_t)6);
	printf("z: %s\n", text);
	strcpy(text, "zzzzzzzz");
	int cut = _snprintf(text, 4, "abcdef");
	printf("_snprintf: %d %s", cut, text);
	strcpy(text, "zzzzzzzz");
	int exact = _snprintf(text, 6, "abcdef");
	printf(" %d %s", exact, text);
	int whole = _snprintf(text, 8, "abc");
	printf(" %d %s\n", whole, text);
	strcpy(text, "zzzzzzzz");
	int bounded = Bounded(text, 4, "%s", "abcdef");
	printf("vsnprintf: %d %s\n", bounded, text);
	int counted = _scprintf("%d-%s", 42, "abc");
	int widened = swprintf(wide, L"%s %d", L"wide", 5);
	printf("counts: %d %d %S", counted, widened, wide);
	int wideCut = _snwprintf(wide, 3, L"abcdef");
	printf(" %d\n", wideCut);
	int secure = sprintf_s(text, 16, "%d", 77);
	printf("secure: %d %s", secure, text);
	int truncated = _snprintf_s(text, 8, (size_t)-1, "abcdefghijk");
	printf(" %d %s\n", truncated, text);
}

static void Scanning(void)
{
	int number = 0, other = 0, fields;
	unsigned hex = 0;
	float real = 0;
	__int64 big = 0;
	char two[3] = { 0, 0, 0 };
	fields = sscanf("42 3.5 word 0x1f", "%d %f %s %x", &number, &real, word, &hex);
	printf("scan: %d %d %.1f %s %u\n", fields, number, real, word, hex);
	fields = sscanf("12345678901 abc", "%I64d %2c", &big, two);
	printf("scan: %d %I64d %s\n", fields, big, two);
	fields = swscanf(L"7 wide", L"%d %s", &number, wide);
	printf("scan: %d %d %S\n", fields, number, wide);
	fields = sscanf("left,r", "%[^,],%c", word, two);
	printf("scan: %d %s %c\n", fields, word, two[0]);
	fields = sscanf("5 x", "%d %d", &number, &other);
	int nothing = sscanf("", "%d", &number);
	printf("scan: %d %d\n", fields, nothing);
}

static void Times(void)
{
	oldtime fixed = 1000000000, now = time(NULL), again;
	struct oldtm* tm = gmtime(&fixed);
	struct oldtimeb precise;
	printf("time: %d-%02d-%02d %02d:%02d:%02d weekday %d day %d\n", tm->tm_year + 1900, tm->tm_mon + 1, tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, tm->tm_wday, tm->tm_yday);
	strftime(text, 80, "%Y-%m-%d %H:%M:%S %A %B %j", tm);
	printf("strftime: %s\n", text);
	oldtime back = _mkgmtime(tm);
	time(&again);
	_ftime(&precise);
	printf("clock: %d %.0f %d %d %d\n", back == fixed, difftime(fixed + 60, fixed), now > 1700000000, again - now <= 2, precise.time - now <= 2 && precise.millitm < 1000);
}

static void Files(void)
{
	struct oldstat status;
	struct oldstati64 wideStatus;
	struct oldfind found;
	int count = 0;
	unsigned long total = 0;
	int result = _stat("data\\tidy.sh", &status);
	printf("stat: %d size %ld file %d links %d", result, status.st_size, (status.st_mode & 0xF000) == 0x8000, status.st_nlink);
	result = _stat("data", &status);
	printf(", %d directory %d", result, (status.st_mode & 0xF000) == 0x4000);
	result = _stat("nosuch.file", &status);
	printf(", %d errno %d", result, errno);
	result = _stati64("data\\tidy.sh", &wideStatus);
	printf(", %d size %I64d", result, wideStatus.st_size);
	FILE* file = fopen("data\\tidy.sh", "rb");
	result = _fstat(fileno(file), &status);
	fclose(file);
	printf(", %d size %ld\n", result, status.st_size);
	intptr_t search = _findfirst("data\\*.sh", &found);
	for (int more = search != -1 ? 0 : -1; more == 0 && count < 8; more = _findnext(search, &found))
	{
		strcpy(names[count++], found.name);
		total += found.size;
	}
	_findclose(search);
	qsort(names, count, sizeof(names[0]), CompareNames);
	printf("find: %d", count);
	for (int i = 0; i < count; i++)
		printf(" %s", names[i]);
	search = _findfirst("data\\*.nosuch", &found);
	printf(", %lu bytes, none %d errno %d\n", total, (int)search, errno);
}

static void Children(void)
{
	const char* list[4] = { "oldcrt", "child", "5", NULL };
	int status = 0, descriptors[2];
	intptr_t waited = _spawnl(0, _pgmptr, "oldcrt", "child", "7", NULL);
	intptr_t listed = _spawnv(0, _pgmptr, list);
	intptr_t process = _spawnl(1, _pgmptr, "oldcrt", "child", "1", NULL);
	intptr_t ended = _cwait(&status, process, 0);
	intptr_t missing = _spawnlp(0, "nosuchprogram", "nosuchprogram", NULL);
	printf("spawn: %d %d %d %d %d errno %d\n", (int)waited, (int)listed, ended == process, status, (int)missing, errno);
	int made = _pipe(descriptors, 512, 0x8000);
	int saved = _dup(1);
	_dup2(descriptors[1], 1);
	_close(descriptors[1]);
	intptr_t said = _spawnl(0, _pgmptr, "oldcrt", "say", NULL);
	_dup2(saved, 1);
	_close(saved);
	int length = _read(descriptors[0], text, 100);
	_close(descriptors[0]);
	text[length > 0 ? length : 0] = 0;
	char* end = strchr(text, '\r');
	if (end != NULL)
		*end = 0;
	printf("pipe: %d %d %d bytes [%s]\n", made, (int)said, length, text);
}

static void Paths(void)
{
	static char drive[8], directory[128], name[128], extension[32], full[300];
	char pattern[] = "oldXXXXXX";
	_splitpath("C:\\dir\\sub\\file.tar.gz", drive, directory, name, extension);
	_makepath(text, "D", "top\\in", "name", "txt");
	printf("split: [%s] [%s] [%s] [%s] made [%s]\n", drive, directory, name, extension, text);
	char* resolved = _fullpath(full, "data\\..\\data\\.\\tidy.sh", sizeof(full));
	int there = _access("data\\tidy.sh", 0), absent = _access("nosuch.file", 0);
	char* temporary = _mktemp(pattern);
	char* named = _tempnam("data", "pre");
	printf("paths: %d %d %d %d %d %d %d %d", resolved == full, full[1] == ':', strstr(full, "\\data\\tidy.sh") != NULL, there, absent, temporary == pattern, strlen(pattern) == 9 && strncmp(pattern, "old", 3) == 0 && strchr(pattern, 'X') == NULL, named != NULL && strstr(named, "pre") != NULL);
	free(named);
	char* current = _getcwd(full, sizeof(full));
	int entered = _chdir("data");
	int inside = _access("tidy.sh", 0);
	int left = _chdir("..");
	printf(" %d %d %d %d\n", current == full, entered, inside, left);
}

static void Sizes(void)
{
	char byte = 1;
	int descriptor = _open("oldcrt.bin", 0x8302, 0x180);
	_write(descriptor, "hello", 5);
	int grown = _chsize(descriptor, 100);
	long length = _filelength(descriptor);
	_lseek(descriptor, 50, 0);
	_read(descriptor, &byte, 1);
	int middle = _eof(descriptor);
	_lseek(descriptor, 0, 2);
	int atEnd = _eof(descriptor);
	long position = _tell(descriptor);
	_close(descriptor);
	_unlink("oldcrt.bin");
	int before = _umask(0x80);
	int after = _umask(0);
	printf("size: %d %ld %d %d %d %ld, umask %d %d, modes %d %d\n", grown, length, byte, middle, atEnd, position, before, after, _fmode, _commode);
}

static void Numbers(void)
{
	struct oldcomplex complex = { 3.0, 4.0 };
	int point, sign;
	printf("bessel: %.12g %.12g %.12g %.12g %.12g %.12g\n", _j0(1.0), _j1(1.0), _jn(2, 1.0), _y0(1.0), _y1(1.0), _yn(2, 1.0));
	printf("bessel: %.12g %.12g %.12g %.12g %.12g %.10g\n", _j0(30.0), _y1(30.0), _jn(5, 2.5), _jn(10, 50.0), _yn(3, 7.5), _j1(-2.0));
	printf("cabs: %g, huge %d\n", _cabs(complex), _HUGE > 1e308);
	char* digits = _ecvt(3.14159, 4, &point, &sign);
	printf("ecvt: %s %d %d", digits, point, sign);
	digits = _ecvt(-0.00123, 3, &point, &sign);
	printf(", %s %d %d", digits, point, sign);
	digits = _fcvt(3.14159, 2, &point, &sign);
	printf(", fcvt: %s %d %d", digits, point, sign);
	digits = _fcvt(0.001234, 5, &point, &sign);
	printf(", %s %d %d", digits, point, sign);
	digits = _fcvt(123.0, 0, &point, &sign);
	printf(", %s %d %d\n", digits, point, sign);
	printf("gcvt: %s", _gcvt(3.14, 5, text));
	printf(" %s", _gcvt(100.0, 5, text));
	printf(" %s", _gcvt(1e10, 5, text));
	printf(" %s", _gcvt(0.000012345, 3, text));
	printf(" %s", _gcvt(0.5, 3, text));
	printf(" %s\n", _gcvt(-2.5, 3, text));
}

static void Oddments(void)
{
	char pairs[] = "abcdef", swapped[8] = { 0 }, copied[16] = { 0 }, reversed[] = "reverse", filled[] = "filled";
	int table[6] = { 5, 3, 9, 0, 0, 0 }, key = 9, absent = 7;
	unsigned int count = 3;
	jmp_buf buffer;
	_swab(pairs, swapped, 6);
	char* past = (char*)_memccpy(copied, "hello world", ' ', 11);
	int* found = (int*)_lfind(&key, table, &count, sizeof(int), CompareNumbers);
	int* added = (int*)_lsearch(&absent, table, &count, sizeof(int), CompareNumbers);
	printf("oddments: %s %d [%s] %d %d %u %s %s %s\n", swapped, (int)(past - copied), copied, (int)(found - table), (int)(added - table), count, _strrev(reversed), _strnset(filled, '*', 3), _itoa(-255, text, 16));
	const unsigned char* bytes = (const unsigned char*)"a/b";
	printf("bytes: %d %d %d, collate %d %d %d\n", (int)(_mbschr(bytes, '/') - bytes), (int)_mbslen((const unsigned char*)"four"), _mbsicmp((const unsigned char*)"AB", (const unsigned char*)"ab"), _strncoll("abc", "abd", 2), _strnicoll("ABC", "abd", 2), _stricoll("abc", "ABC"));
	_putenv("OLDCRT=yes");
	int listed = 0;
	for (char** at = _environ; *at != NULL; at++)
		listed += strcmp(*at, "OLDCRT=yes") == 0;
	printf("environment: %d %s %d\n", listed, getenv("OLDCRT"), getenv("NOSUCHVARIABLE") == NULL);
	printf("data: %d %d %d %s\n", __mb_cur_max, (_pctype['A'] & 1) != 0, _sys_nerr, _sys_errlist[2]);
	int value = setjmp(buffer);
	if (value == 0)
		Jumper(&buffer);
	_lock(8);
	_unlock(8);
	printf("jump: %d\n", value);
}

static int Run(int argc, char** argv)
{
	setvbuf(stdout, NULL, 4, 0);
	setvbuf(stderr, NULL, 4, 0);
	if (argc >= 3 && strcmp(argv[1], "child") == 0)
		return atoi(argv[2]) + 35;
	if (argc >= 2 && strcmp(argv[1], "say") == 0)
	{
		printf("from the child\n");
		return 0;
	}
	Arguments(argc, argv);
	Streams();
	Printing();
	Scanning();
	Times();
	Files();
	Children();
	Paths();
	Sizes();
	Numbers();
	Oddments();
	atexit(First);
	_onexit(Second);
	return 3;
}

// What MinGW's start-up code does, in short: say what kind of program this is, have the DLL make the arguments with wildcards expanded, and leave through its exit
void start(void)
{
	int argc;
	char** argv;
	char** envp;
	struct oldstartup info = { 0 };
	__set_app_type(1);
	__getmainargs(&argc, &argv, &envp, 1, &info);
	exit(Run(argc, argv));
}
