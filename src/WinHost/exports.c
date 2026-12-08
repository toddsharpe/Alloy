// The host's export table is what a program's imports resolve against. The host's own functions are exported where they are defined; here are the Win32 layer's, the layer's C runtime and the compiler runtime's
#include "host.h"

#define PHX_EXPORT(name) __pragma(comment(linker, "/EXPORT:" #name))

PHX_WIN32_FUNCTIONS(PHX_EXPORT)

// The layer's C runtime (crt.c, memory.c, win32.asm)
#define PHX_CRT_FUNCTIONS(X) \
	X(malloc) X(calloc) X(free) X(_aligned_malloc) X(_aligned_free) X(_callnewh) X(strlen) X(strnlen) X(strcmp) X(strncmp) X(_stricmp) X(wcsncmp) X(strcpy) X(strcpy_s) \
	X(strtoul) X(strtoull) X(atol) X(abort) X(terminate) X(__stdio_common_vsprintf) X(__stdio_common_vsprintf_s) X(__stdio_common_vsnprintf_s) \
	X(_initialize_onexit_table) X(_register_onexit_function) X(_execute_onexit_table) X(_crt_atexit) X(_crt_at_quick_exit) X(_cexit) \
	X(floorf) X(ceilf) X(sinf) X(cosf) X(tanf) X(acosf) X(sqrtf) X(fmodf) X(exp) X(pow) X(sinh) X(cosh) X(tanh) X(asinh) X(acosh) X(atanh) X(cbrt) X(modf) \
	X(log) X(cos) X(sin) X(sqrt) X(ceil) X(floor) X(fmod) X(tan) X(atan) X(asin) X(acos)

PHX_CRT_FUNCTIONS(PHX_EXPORT)

// libvcruntime's, which vcruntime140.dll exports: the memory functions every compiler emits calls to, and setjmp with its longjmp
PHX_EXPORT(memcpy)
PHX_EXPORT(memmove)
PHX_EXPORT(memset)
PHX_EXPORT(memcmp)
PHX_EXPORT(longjmp)
PHX_EXPORT(__intrinsic_setjmp)
PHX_EXPORT(__intrinsic_setjmpex)

// The host's own that the compiler knows as intrinsics, whose built-in declarations cannot carry the export
PHX_EXPORT(strcat)
PHX_EXPORT(memchr)
PHX_EXPORT(wcslen)
PHX_EXPORT(wcscpy)
PHX_EXPORT(wcscat)
PHX_EXPORT(wcscmp)

// More of the same in crt_math.c and crt_misc.c: math and integer helpers the compiler declares for itself
#define PHX_INTRINSIC_FUNCTIONS(X) \
	X(fabs) X(lrint) X(fma) X(_hypot) X(_dclass) X(_fdclass) X(_ldclass) X(_dtest) X(_fdtest) X(_ldtest) X(_hypotf) X(lrintf) X(fmaf) X(asinf) X(atanf) X(atan2f) X(expf) X(logf) X(log2f) X(log10f) X(powf) \
	X(sinhf) X(coshf) X(tanhf) X(abs) X(labs) X(llabs) X(_abs64) X(_rotl) X(_rotr) X(_lrotl) X(_lrotr) X(_rotl64) X(_rotr64) X(_byteswap_ushort) X(_byteswap_ulong) X(_byteswap_uint64)

PHX_INTRINSIC_FUNCTIONS(PHX_EXPORT)
__pragma(comment(linker, "/EXPORT:div=PhxDiv"))
__pragma(comment(linker, "/EXPORT:ldiv=PhxLongDiv"))
__pragma(comment(linker, "/EXPORT:lldiv=PhxLongLongDiv"))

// The layer's that only programs call: the rest of win32.asm's math, and the startup calls that have nothing left to do
PHX_EXPORT(atan2)
PHX_EXPORT(log2)
PHX_EXPORT(log10)
PHX_EXPORT(_configure_narrow_argv)
PHX_EXPORT(_initialize_narrow_environment)
PHX_EXPORT(_seh_filter_dll)
