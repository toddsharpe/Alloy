// The C runtime as a DLL (built /MD): every line here is printed by ucrtbase on Windows and by the host on Alloy, and the two must match
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <inttypes.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>

static void Formats(void)
{
	printf("[%5d] [%-5d] [%05d] [%+d] [% d] [%x] [%#X] [%#o] [%.0d] [%.3d]\n", 42, 42, 42, 42, 42, 255, 255, 8, 0, 7);
	printf("[%10s] [%-10s] [%.2s] [%c] [%5c] [%%]\n", "right", "left", "cut", 'x', 'y');
	printf("[%hhd] [%hd] [%ld] [%lld] [%zu] [%td] [%jd] [%I64u] [%I32d]\n", (char)-1, (short)-2, -3L, -4LL, (size_t)5, (ptrdiff_t)-6, (intmax_t)-7, 8ULL, 9);
	printf("[%u] [%lu] [%llu] [%llx] [%#llo]\n", 4294967295u, 4294967295ul, 18446744073709551615ull, 0xFEDCBA9876543210ull, 8ull);
	printf("[%f] [%.0f] [%.1f] [%10.4f] [%-10.2f] [%+.3f] [%#.0f] [%010.3f]\n", 3.14159265358979, 2.5, 0.05, 1234.56789, 1.005, 2.0, 3.0, -1.5);
	printf("[%e] [%.2E] [%g] [%g] [%g] [%g] [%G] [%#g]\n", 12345.6789, 0.000123456, 100000.0, 1000000.0, 0.0001, 0.00001, 1e-10, 1.5);
	printf("[%a] [%A] [%.2a] [%a]\n", 1.0, 0.5, 3.14159, 0.0);
	printf("[%f] [%f] [%e] [%g]\n", INFINITY, -INFINITY, DBL_MAX, -0.0);
	printf("[%.15g] [%.17g] [%.20f] [%.30e]\n", 0.1, 0.1, 0.1, 1.0 / 3.0);
	printf("[%g] [%g] [%.3g] [%.10g] [%.0e] [%.0g]\n", DBL_MIN, 5e-324, 123456.0, 123456789.123, 2.5, 0.5);
	printf("[%.40g]\n", 5e-324);
	printf("[%f]\n", 1e22);
	printf("[%ls] [%lc] [%S] [%hs]\n", L"wide", L'w', L"upper", "narrow");
	printf("[%*d] [%-*d] [%.*f] [%*.*s]\n", 6, 42, 6, 42, 2, 3.14159, 8, 3, "abcdef");
	char small[8];
	int length = snprintf(small, sizeof(small), "%s", "longer than eight");
	printf("[%s] %d\n", small, length);
	length = _snprintf(small, sizeof(small), "%s", "exactly8");
	printf("%d [%.8s]\n", length, small);
	length = _snprintf(small, sizeof(small), "%s", "more than eight");
	printf("%d [%.8s]\n", length, small);
	length = snprintf(NULL, 0, "%d apples", 12);
	printf("%d\n", length);
	wchar_t wide[32];
	length = swprintf(wide, 32, L"%d-%s-%ls-%hs", 5, L"ws", L"wls", "hs");
	printf("[%ls] %d\n", wide, length);
	char secure[16];
	length = sprintf_s(secure, sizeof(secure), "%s %d", "secure", 1);
	printf("[%s] %d\n", secure, length);
	length = _snprintf_s(secure, sizeof(secure), _TRUNCATE, "%s", "this one is truncated");
	printf("[%s] %d\n", secure, length);
}

static void Numbers(void)
{
	char* end;
	long value = strtol("0x1Fzz", &end, 0);
	printf("%ld [%s] %d %d\n", value, end, atoi("  -123abc"), atoi("+7"));
	printf("%ld %ld %ld %lld\n", strtol("077", NULL, 0), strtol("zz", NULL, 36), strtol("-101", NULL, 2), strtoll("-9223372036854775808", NULL, 10));
	errno = 0;
	value = strtol("99999999999", NULL, 10);
	printf("%ld %d\n", value, errno == ERANGE);
	errno = 0;
	unsigned long long huge = strtoull("18446744073709551616", NULL, 10);
	printf("%llu %d %lu\n", huge, errno == ERANGE, strtoul("4294967295", NULL, 10));
	value = strtol("none", &end, 10);
	printf("%ld [%s]\n", value, end);
	printf("%.17g %.17g %.17g %.17g\n", strtod("0.1", NULL), strtod("1e308", NULL), strtod("2.2250738585072011e-308", NULL), strtod("4.9e-324", NULL));
	double parsed = strtod("  -1.5e+2xyz", &end);
	printf("%.17g [%s] %.17g %.17g %.17g\n", parsed, end, strtod("0x1.8p1", NULL), strtod(".5", NULL), strtod("5.", NULL));
	printf("%g %g %g %g\n", strtod("inf", NULL), strtod("-INFINITY", NULL), strtod("1e999", NULL), strtod("1e-999", NULL));
	printf("%.9g %.9g %.9g\n", strtof("3.4028235e38", NULL), strtof("1.17549435e-38", NULL), strtof("0.1", NULL));
	printf("%.17g\n", strtod("9007199254740993", NULL));
	printf("%.17g\n", strtod("1.00000000000000011102230246251565404236316680908203125", NULL));
	printf("%.17g\n", strtod("1.00000000000000011102230246251565404236316680908203126", NULL));
	printf("%.17g %.17g\n", strtod("123456789012345678901234567890", NULL), atof("-0.000001"));
	char text[72];
	printf("%s ", _itoa(-255, text, 16));
	printf("%s ", _itoa(-255, text, 10));
	printf("%s ", _i64toa(-9000000000000000000ll, text, 10));
	printf("%s ", _ultoa(4000000000ul, text, 2));
	printf("%s\n", _ui64toa(18446744073709551615ull, text, 36));
	printf("%d %ld %lld %g\n", _wtoi(L"321"), wcstol(L"-0x20", NULL, 16), _wtoi64(L"123456789012"), wcstod(L"2.5e3", NULL));
	printf("%d %ld %lld\n", abs(-5), labs(-6L), llabs(-7LL));
	div_t divided = div(-7, 2);
	lldiv_t dividedLong = lldiv(1000000000000ll, 7);
	printf("%d %d %lld %lld\n", divided.quot, divided.rem, dividedLong.quot, dividedLong.rem);
}

static int CompareInts(const void* left, const void* right)
{
	int a = *(const int*)left;
	int b = *(const int*)right;
	return a < b ? -1 : a > b;
}

static int CompareStrings(const void* left, const void* right)
{
	return strcmp(*(const char* const*)left, *(const char* const*)right);
}

static void Sorting(void)
{
	static int values[1000];
	unsigned seed = 12345;
	for (int i = 0; i < 1000; i++)
	{
		seed = seed * 1103515245 + 12345;
		values[i] = (int)(seed >> 8) % 100000;
	}
	qsort(values, 1000, sizeof(int), CompareInts);
	int sorted = 1;
	for (int i = 1; i < 1000; i++)
		sorted &= values[i - 1] <= values[i];
	int key = values[500];
	int* found = (int*)bsearch(&key, values, 1000, sizeof(int), CompareInts);
	int missing = -5;
	printf("sorted %d first %d last %d found %d missing %d\n", sorted, values[0], values[999], found != NULL && *found == key, bsearch(&missing, values, 1000, sizeof(int), CompareInts) == NULL);
	const char* words[] = { "pear", "apple", "fig", "banana", "cherry", "apple" };
	qsort((void*)words, 6, sizeof(words[0]), CompareStrings);
	for (int i = 0; i < 6; i++)
		printf("%s%c", words[i], i == 5 ? '\n' : ' ');
	srand(1);
	int first = rand();
	int second = rand();
	printf("rand %d %d %d\n", first, second, RAND_MAX);
}

static void Text(void)
{
	char buffer[64];
	strcpy(buffer, "Hello");
	strcat(buffer, ", ");
	strncat(buffer, "World!!!", 5);
	printf("[%s] %zu %d %d\n", buffer, strlen(buffer), strcmp("abc", "abd") < 0, _stricmp("HeLLo", "hello"));
	printf("[%s] [%s] [%s] %d\n", strchr(buffer, 'W'), strrchr(buffer, 'l'), strstr(buffer, "lo,"), strstr(buffer, "xyz") == NULL);
	printf("%zu %zu %d\n", strspn("aabbcc", "ab"), strcspn("hello world", " "), memcmp("abc", "abd", 3) < 0);
	char list[] = "one,two;;three";
	int tokens = 0;
	for (char* token = strtok(list, ",;"); token != NULL; token = strtok(NULL, ",;"))
		printf("%s%d=%s", tokens == 0 ? "" : " ", tokens, token), tokens++;
	printf("\n");
	printf("%c%c %d%d%d%d%d %d%d\n", toupper('a'), tolower('Z'), isalpha('x') != 0, isdigit('5') != 0, isspace('\t') != 0, ispunct('!') != 0, isxdigit('g') != 0, isupper('A') != 0, isalnum('_') != 0);
	wchar_t wide[32];
	wcscpy(wide, L"wide");
	wcscat(wide, L" text");
	size_t converted = mbstowcs(wide + 9, "+mb", 8);
	printf("[%ls] %zu %zu %d\n", wide, wcslen(wide), converted, wcscmp(wide, L"wide text+mb"));
	char narrow[32];
	converted = wcstombs(narrow, L"from wide", sizeof(narrow));
	printf("[%s] %zu %d\n", narrow, converted, _wcsicmp(L"ABC", L"abc"));
	char moved[] = "0123456789";
	memmove(moved + 2, moved, 5);
	printf("[%s] [%s]\n", moved, (char*)memchr(moved, '7', sizeof(moved)));
	char* copy = _strdup("duplicate");
	printf("[%s] [%s]\n", copy, _strupr(copy));
	free(copy);
}

static void Math(void)
{
	printf("%.10g %.10g %.10g %.10g %.10g\n", sin(1.0), cos(1.0), tan(1.0), atan2(1.0, 2.0), asin(0.5));
	printf("%.10g %.10g %.10g %.10g %.10g\n", exp(1.0), log(10.0), log10(1000.0), log2(8.0), pow(2.0, 0.5));
	printf("%.10g %g %g %g %g %g\n", sqrt(2.0), floor(-1.5), ceil(-1.5), fmod(7.5, 2.0), fabs(-3.0), cbrt(27.0));
	printf("%g %g %g %g %g %g\n", round(2.5), round(-2.5), trunc(-2.7), nearbyint(2.5), rint(3.5), hypot(3.0, 4.0));
	int exponent;
	double fraction = frexp(48.0, &exponent);
	printf("%g %d %g %g %g %g\n", fraction, exponent, ldexp(1.5, 4), fmax(1.0, 2.0), fmin(1.0, 2.0), copysign(3.0, -0.0));
	printf("%ld %ld %lld %g %g\n", lround(-2.5), lrint(2.5), llround(1e10 + 0.5), exp2(10.0), remainder(7.0, 2.0));
	printf("%d %d %d %d %d %d\n", isnan(NAN), isinf(INFINITY), isfinite(1.0), signbit(-0.0) != 0, isnormal(DBL_MIN / 2), fpclassify(0.0) == FP_ZERO);
	printf("%.6g %.6g %.6g %.6g\n", (double)sinf(1.0f), (double)sqrtf(2.0f), (double)powf(2.0f, 10.0f), (double)floorf(-0.5f));
	printf("%.10g %.10g %.10g\n", sinh(1.0), cosh(1.0), tanh(1.0));
	printf("%.12g %.12g %.12g %.12g %.12g %.12g\n", erf(0.5), erf(-2.0), erfc(0.5), erfc(3.0), erfc(10.0), erfc(-1.0));
	printf("%.12g %.12g %.12g %.12g %.12g %.12g\n", tgamma(5.0), tgamma(0.5), tgamma(-1.5), tgamma(10.5), tgamma(1e-5), tgamma(100.0));
	printf("%.12g %.12g %.12g %.12g %.12g %.12g\n", _j0(2.5), _j1(2.5), _jn(3, 12.0), _y0(2.5), _y1(40.0), _yn(4, 6.0));
}

static void Time(void)
{
	__time64_t moment = 1767225600 + 86400 * 45 + 3600 * 13 + 60 * 7 + 9;
	struct tm* utc = _gmtime64(&moment);
	char text[128];
	printf("%d-%02d-%02d %02d:%02d:%02d wday %d yday %d\n", utc->tm_year + 1900, utc->tm_mon + 1, utc->tm_mday, utc->tm_hour, utc->tm_min, utc->tm_sec, utc->tm_wday, utc->tm_yday);
	strftime(text, sizeof(text), "%Y-%m-%d %H:%M:%S %a %A %b %B %j %U %W %w %y %p %I %e %D %F %T %R %%", utc);
	printf("%s\n", text);
	strftime(text, sizeof(text), "%c | %x | %X | %#d %#H | %G %V %u %C %h", utc);
	printf("%s\n", text);
	printf("%s", asctime(utc));
	__time64_t early = 1767225600 + 86400 * 4 + 3600 * 5;
	utc = _gmtime64(&early);
	strftime(text, sizeof(text), "%c | %e | %#c | %#x | %I %p | %U %W %V %g | %j", utc);
	printf("%s\n", text);
	printf("%s", asctime(utc));
	struct tm fields = { 0 };
	fields.tm_year = 126;
	fields.tm_mon = 13;
	fields.tm_mday = 31;
	fields.tm_hour = 25;
	__time64_t made = _mkgmtime64(&fields);
	printf("%lld %d-%02d-%02d %02d wday %d yday %d\n", (long long)made, fields.tm_year + 1900, fields.tm_mon + 1, fields.tm_mday, fields.tm_hour, fields.tm_wday, fields.tm_yday);
	__time64_t zero = 0;
	utc = _gmtime64(&zero);
	printf("%d %d %d %d\n", utc->tm_year, utc->tm_yday, utc->tm_wday, time(NULL) > 1700000000);
}

static void Files(void)
{
	const char* name = "crt_test.tmp";
	FILE* file = fopen(name, "w");
	if (file == NULL)
	{
		printf("fopen for writing failed: %s\n", strerror(errno));
		return;
	}
	fprintf(file, "line %d\n", 1);
	fputs("line 2\n", file);
	fputc('3', file);
	fwrite("\nlast", 1, 5, file);
	printf("tell %ld\n", ftell(file));
	fclose(file);

	file = fopen(name, "rb");
	unsigned char bytes[64];
	size_t read = fread(bytes, 1, sizeof(bytes), file);
	printf("%zu bytes:", read);
	for (size_t i = 0; i < read; i++)
		printf(" %02x", bytes[i]);
	printf(" eof %d\n", feof(file) != 0);
	fclose(file);

	file = fopen(name, "r");
	char line[32];
	while (fgets(line, sizeof(line), file) != NULL)
		printf("[%.*s]%s", (int)strcspn(line, "\n"), line, strchr(line, '\n') != NULL ? "" : " (no newline)\n");
	printf("eof %d error %d\n", feof(file) != 0, ferror(file) != 0);
	rewind(file);
	int first = fgetc(file);
	ungetc('L', file);
	int again = fgetc(file);
	fseek(file, -4, SEEK_END);
	fgets(line, sizeof(line), file);
	printf("%c %c [%s] %ld\n", first, again, line, ftell(file));
	fclose(file);

	file = fopen(name, "ab");
	fputs("+appended", file);
	fclose(file);
	file = fopen(name, "rb+");
	fseek(file, 0, SEEK_END);
	long size = ftell(file);
	fseek(file, 0, SEEK_SET);
	fwrite("LINE", 1, 4, file);
	fseek(file, 0, SEEK_SET);
	read = fread(bytes, 1, 6, file);
	printf("size %ld [%.6s]\n", size, bytes);
	fclose(file);

	printf("remove %d again %d\n", remove(name), remove(name));
	file = fopen(name, "r");
	printf("missing %d %s\n", file == NULL, strerror(errno));
	printf("%s | %s | %s\n", strerror(EACCES), strerror(EINVAL), strerror(ERANGE));
}

static jmp_buf s_jump;
static int s_signals;

static void Scanning(void)
{
	int a = 0, b = 0, c = 0, count = 0;
	unsigned hex = 0;
	long long big = 0;
	short small = 0;
	unsigned char tiny = 0;
	double d = 0;
	float f = 0;
	char word[32] = "", set[32] = "", pair[3] = "";
	wchar_t wide[32] = L"";
	double d2 = 0, d3 = 0, d4 = 0;
	int end = 0;
	int got = sscanf("  42 -17 0x1F 077 abc", "%d %d %i %i %31s%n", &a, &b, &c, &count, word, &end);
	printf("%d: %d %d %d %d [%s] %d\n", got, a, b, c, count, word, end);
	got = sscanf("ff 123456789012345 -5 200", "%x %lld %hd %hhu", &hex, &big, &small, &tiny);
	printf("%d: %u %lld %d %u\n", got, hex, big, small, tiny);
	got = sscanf("3.25 -1e3 0x1p4 inf .5x", "%lf %f %lf %lf %lf", &d, &f, &d2, &d3, &d4);
	printf("%d: %g %g %g %g %g\n", got, d, f, d2, d3, d4);
	got = sscanf("key = value with spaces; rest", " %31[a-z] = %31[^;];%n", word, set, &count);
	printf("%d: [%s] [%s] %d\n", got, word, set, count);
	got = sscanf("12345678", "%3d%*2d%2d%c", &a, &b, pair);
	printf("%d: %d %d %c\n", got, a, b, pair[0]);
	got = sscanf("xyz", "%2c", pair);
	printf("%d: [%s]\n", got, pair);
	printf("%d %d %d\n", sscanf("", "%d", &a), sscanf("   ", "%d", &a), sscanf("abc", "%d", &a));
	printf("%d %d\n", sscanf("7 %", "%d %%", &a), sscanf("1,2,x", "%d,%d,%d", &a, &b, &c));
	got = sscanf("wide text", "%ls %31S", wide, wide + 16);
	printf("%d: [%ls] [%ls]\n", got, wide, wide + 16);
	got = swscanf(L"10 twenty 3.5", L"%d %31ls %lf", &a, wide, &d);
	printf("%d: %d [%ls] %g\n", got, a, wide, d);
	got = swscanf(L"narrow 0x10", L"%31hs %i", word, &a);
	printf("%d: [%s] %d\n", got, word, a);
	got = sscanf_s("fits toolongtofit", "%s %s", word, (unsigned)sizeof(word), set, 4u);
	printf("%d: [%s] [%s]\n", got, word, set);

	const char* name = "crt_scan.tmp";
	FILE* file = fopen(name, "w");
	if (file == NULL)
		return;
	fputs("3 apples 1.5\n4 pears 2.25\nend\n", file);
	fclose(file);
	file = fopen(name, "r");
	while ((got = fscanf(file, "%d %31s %lf", &a, word, &d)) == 3)
		printf("%d %s at %.2f\n", a, word, d);
	int next = fgetc(file);
	printf("stopped with %d at '%c', then %d\n", got, next, fscanf(file, "%*s %d", &a));
	fclose(file);
	remove(name);
}

static void Deep(int depth)
{
	if (depth == 0)
		longjmp(s_jump, 42);
	Deep(depth - 1);
}

static void OnSignal(int number)
{
	s_signals += number;
}

static void Control(void)
{
	int jumped = setjmp(s_jump);
	if (jumped == 0)
		Deep(10);
	printf("longjmp %d\n", jumped);
	signal(SIGINT, OnSignal);
	raise(SIGINT);
	void (*previous)(int) = signal(SIGTERM, OnSignal);
	raise(SIGTERM);
	printf("signals %d default %d\n", s_signals, previous == SIG_DFL);
	printf("env %d %d\n", getenv("SystemRoot") != NULL, getenv("NO_SUCH_VARIABLE_HERE") == NULL);
	_putenv("CRT_TEST=value one");
	printf("[%s]\n", getenv("crt_test"));
	_putenv("CRT_TEST=");
	printf("%d\n", getenv("CRT_TEST") == NULL);
	char* block = (char*)calloc(10, 10);
	int zero = 1;
	for (int i = 0; i < 100; i++)
		zero &= block[i] == 0;
	block = (char*)realloc(block, 1 << 20);
	block[(1 << 20) - 1] = 1;
	printf("heap %d %d\n", zero, block != NULL);
	free(block);
}

static void First(void)
{
	printf("atexit first registered, last run\n");
}

static void Second(void)
{
	printf("atexit second\n");
}

static void Leave(void)
{
	printf("leaving without a newline or a flush");
	exit(3);
}

int main(void)
{
	Formats();
	Numbers();
	Sorting();
	Text();
	Math();
	Time();
	Files();
	Scanning();
	Control();
	atexit(First);
	atexit(Second);
	fflush(stdout);
	fprintf(stderr, "stderr is not buffered: ");
	fprintf(stderr, "%d\n", 1);
	Leave();
	return 0;
}
