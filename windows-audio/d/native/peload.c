/*
 * peload: run an ARM64 Windows DLL inside an ARM64 Linux process.
 *
 * The DLL's machine code runs natively. This file maps the PE image, applies base relocations,
 * gives every import a Linux implementation (or a logging stub), provides a minimal TEB/PEB and
 * static TLS, and calls the entry point. Only what an audio processing object needs is real:
 * heap, critical sections/SRW/condition variables, events/mutexes/threads, file mappings,
 * resources, string and locale basics, time. Registry, COM activation and files fail politely.
 *
 * ABI notes: Windows ARM64 is AAPCS64 with x18 reserved for the TEB, 32-bit long, 16-bit
 * wchar_t. Build with -ffixed-x18; every function the DLL can call goes through a WINCB
 * trampoline that preserves x18 across glibc.
 */
#define _GNU_SOURCE
#include "peload.h"
#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <pthread.h>
#include <sched.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <signal.h>
#include <ucontext.h>

int pe_debug;
#define DBG(...) do { if (pe_debug) fprintf(stderr, "peload: " __VA_ARGS__); } while (0)

typedef int32_t BOOL;
typedef uint32_t DWORD;
typedef int32_t LONG;
typedef uint16_t WORD;
typedef int32_t HRESULT;
typedef void *HANDLE;
#define TRUE 1
#define FALSE 0
#define INVALID_HANDLE ((HANDLE)(intptr_t)-1)

/* ------------------------------------------------------------------ PE structures */
#pragma pack(push, 1)
typedef struct { uint16_t e_magic; uint8_t pad[58]; int32_t e_lfanew; } DOSH;
typedef struct { uint32_t VirtualAddress, Size; } DDIR;
typedef struct {
	uint32_t Signature;
	uint16_t Machine, NumberOfSections; uint32_t TimeDateStamp, PointerToSymbolTable, NumberOfSymbols;
	uint16_t SizeOfOptionalHeader, Characteristics;
	uint16_t Magic; uint8_t MajorLinker, MinorLinker; uint32_t SizeOfCode, SizeOfInit, SizeOfUninit;
	uint32_t AddressOfEntryPoint, BaseOfCode; uint64_t ImageBase; uint32_t SectionAlignment, FileAlignment;
	uint16_t v[6]; uint32_t Win32Version, SizeOfImage, SizeOfHeaders, CheckSum; uint16_t Subsystem, DllChar;
	uint64_t StackRes, StackCommit, HeapRes, HeapCommit; uint32_t LoaderFlags, NumberOfRvaAndSizes;
	DDIR dir[16];
} NTH;
typedef struct { char Name[8]; uint32_t VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData, r1, r2; uint16_t n1, n2; uint32_t Characteristics; } SECT;
typedef struct { uint32_t OriginalFirstThunk, TimeDateStamp, ForwarderChain, Name, FirstThunk; } IMPD;
typedef struct { uint32_t Characteristics, TimeDateStamp; uint16_t Major, Minor; uint32_t Name, Base, NumberOfFunctions, NumberOfNames, AddressOfFunctions, AddressOfNames, AddressOfNameOrdinals; } EXPD;
typedef struct { uint64_t StartRaw, EndRaw, AddressOfIndex, AddressOfCallBacks; uint32_t SizeOfZeroFill, Characteristics; } TLSD;
#pragma pack(pop)

static uint8_t *g_base; static size_t g_size; static NTH *g_nt;
static uint8_t *g_tls_tmpl; static size_t g_tls_raw, g_tls_size; static uint64_t *g_tls_cbs;
static WCHAR16 g_modpath[512];

/* ------------------------------------------------------------------ TEB / PEB */
typedef struct {
	uint8_t *teb; void **tlsarr; void *fls[128]; DWORD lasterr; int attached; void *self;
} ThreadCtx;
static __thread ThreadCtx tctx;
static uint8_t g_peb[0x1000] __attribute__((aligned(16)));
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static void tls_callbacks(DWORD reason);
static uint8_t *thread_teb(void)
{
	if (!tctx.teb) {
		tctx.teb = calloc(1, 0x2000);
		pthread_attr_t a; void *stk = 0; size_t ss = 0;
		if (!pthread_getattr_np(pthread_self(), &a)) { pthread_attr_getstack(&a, &stk, &ss); pthread_attr_destroy(&a); }
		*(uint64_t *)(tctx.teb + 0x08) = (uint64_t)stk + ss;      /* StackBase */
		*(uint64_t *)(tctx.teb + 0x10) = (uint64_t)stk;           /* StackLimit */
		*(uint64_t *)(tctx.teb + 0x30) = (uint64_t)tctx.teb;      /* Self */
		*(uint64_t *)(tctx.teb + 0x40) = (uint64_t)getpid();
		*(uint64_t *)(tctx.teb + 0x48) = (uint64_t)syscall(SYS_gettid);
		*(uint64_t *)(tctx.teb + 0x60) = (uint64_t)g_peb;
		if (g_tls_size) {
			tctx.tlsarr = calloc(4, sizeof(void *));
			uint8_t *blk = calloc(1, g_tls_size + 16);
			memcpy(blk, g_tls_tmpl, g_tls_raw);
			tctx.tlsarr[0] = blk;
		}
		*(uint64_t *)(tctx.teb + 0x58) = (uint64_t)tctx.tlsarr;  /* ThreadLocalStoragePointer */
	}
	return tctx.teb;
}
void pe_enter(void)
{
	uint8_t *t = thread_teb();
	if (g_base && !tctx.attached) { tctx.attached = 1; if (g_tls_cbs) { __asm__ volatile("mov x18, %0" ::"r"(t)); tls_callbacks(2 /* THREAD_ATTACH */); } }
	__asm__ volatile("mov x18, %0" ::"r"(t) : "memory");
}

/* ------------------------------------------------------------------ handles */
enum { H_EVENT = 1, H_MUTEX, H_THREAD, H_MAPPING, H_OTHER };
typedef struct Obj {
	int type, refs; pthread_mutex_t m; pthread_cond_t c;
	int manual, signaled; pid_t owner; int count;      /* event / mutex */
	pthread_t th; DWORD exitcode; int done, suspended;  /* thread */
	void *(*start)(void *); void *arg;
	void *mem; size_t size;                             /* mapping */
} Obj;
static Obj *newobj(int type)
{
	Obj *o = calloc(1, sizeof *o); o->type = type; o->refs = 1;
	pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutex_init(&o->m, &a);
	pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); pthread_cond_init(&o->c, &ca);
	return o;
}
static int isobj(HANDLE h) { return h && h != INVALID_HANDLE && (uintptr_t)h > 0x10000; }

/* Named objects are shared by name, as on Windows (two APO instances talk through them). */
typedef struct { WCHAR16 name[260]; Obj *o; } Named;
static Named named[128];
static Obj *named_find(const WCHAR16 *n, int type)
{
	if (!n || !*n) return NULL;
	for (int i = 0; i < 128; i++) if (named[i].o && named[i].o->type == type) {
		const WCHAR16 *a = named[i].name, *b = n; while (*a && *a == *b) { a++; b++; }
		if (!*a && !*b) return named[i].o;
	}
	return NULL;
}
static void named_add(const WCHAR16 *n, Obj *o)
{
	if (!n || !*n) return;
	for (int i = 0; i < 128; i++) if (!named[i].o) {
		size_t k = 0; for (; n[k] && k < 259; k++) named[i].name[k] = n[k]; named[i].name[k] = 0; named[i].o = o; return;
	}
}
static void named_drop(Obj *o) { for (int i = 0; i < 128; i++) if (named[i].o == o) named[i].o = NULL; }

static void abstime(struct timespec *ts, DWORD ms)
{
	clock_gettime(CLOCK_MONOTONIC, ts);
	ts->tv_sec += ms / 1000; ts->tv_nsec += (long)(ms % 1000) * 1000000;
	if (ts->tv_nsec >= 1000000000) { ts->tv_sec++; ts->tv_nsec -= 1000000000; }
}
static int obj_ready(Obj *o)
{
	if (o->type == H_EVENT) return o->signaled;
	if (o->type == H_MUTEX) return o->count == 0 || o->owner == (pid_t)syscall(SYS_gettid);
	if (o->type == H_THREAD) return o->done;
	return 1;
}
static void obj_take(Obj *o)
{
	if (o->type == H_EVENT && !o->manual) o->signaled = 0;
	if (o->type == H_MUTEX) { o->owner = (pid_t)syscall(SYS_gettid); o->count++; }
}
static DWORD wait_one(Obj *o, DWORD ms)
{
	struct timespec ts; if (ms != 0xffffffff) abstime(&ts, ms);
	pthread_mutex_lock(&o->m);
	while (!obj_ready(o)) {
		if (ms == 0) { pthread_mutex_unlock(&o->m); return 0x102; }
		int r = ms == 0xffffffff ? pthread_cond_wait(&o->c, &o->m) : pthread_cond_timedwait(&o->c, &o->m, &ts);
		if (r == ETIMEDOUT) { pthread_mutex_unlock(&o->m); return 0x102; /* WAIT_TIMEOUT */ }
	}
	obj_take(o);
	pthread_mutex_unlock(&o->m);
	return 0;
}

/* ------------------------------------------------------------------ string helpers */
static size_t wlen(const WCHAR16 *s) { size_t n = 0; if (s) while (s[n]) n++; return n; }
static void w2a(const WCHAR16 *s, char *d, size_t n) { size_t i = 0; if (s) for (; s[i] && i + 1 < n; i++) d[i] = s[i] < 128 ? (char)s[i] : '?'; d[i] = 0; }
static WCHAR16 wup(WCHAR16 c) { return c >= 'a' && c <= 'z' ? c - 32 : c; }
static WCHAR16 wlo(WCHAR16 c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

/* ================================================================== shims
 * Each S(name) defines name_c (the body) and the trampoline `name` the DLL calls. */
#define S(ret, name, ...) static __attribute__((used)) ret name##_c(__VA_ARGS__); WINCB(name); static ret name##_c(__VA_ARGS__)

/* ---- heap / memory */
S(HANDLE, GetProcessHeap, void) { return (HANDLE)0x50000; }
S(void *, HeapAlloc, HANDLE h, DWORD f, size_t n) { (void)h; void *p = malloc(n ? n : 1); if (p && (f & 8)) memset(p, 0, n); return p; }
S(BOOL, HeapFree, HANDLE h, DWORD f, void *p) { (void)h; (void)f; free(p); return TRUE; }
S(void *, HeapReAlloc, HANDLE h, DWORD f, void *p, size_t n)
{
	(void)h; size_t old = p ? malloc_usable_size(p) : 0; void *q = realloc(p, n ? n : 1);
	if (q && (f & 8) && n > old) memset((char *)q + old, 0, n - old);
	return q;
}
S(size_t, HeapSize, HANDLE h, DWORD f, const void *p) { (void)h; (void)f; return malloc_usable_size((void *)p); }
S(void *, LocalAlloc, DWORD f, size_t n) { void *p = malloc(n ? n : 1); if (p && (f & 0x40)) memset(p, 0, n); return p; }
S(void *, LocalFree, void *p) { free(p); return NULL; }
typedef struct { void *p; size_t n; } VReg; static VReg vregs[256];
S(void *, VirtualAlloc, void *addr, size_t n, DWORD type, DWORD prot)
{
	(void)type; (void)prot; if (addr) return addr;  /* commit of a reserved range: already RW */
	void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (p == MAP_FAILED) return NULL;
	pthread_mutex_lock(&g_lock); for (int i = 0; i < 256; i++) if (!vregs[i].p) { vregs[i] = (VReg){ p, n }; break; } pthread_mutex_unlock(&g_lock);
	return p;
}
S(BOOL, VirtualFree, void *p, size_t n, DWORD type)
{
	(void)n; if (!(type & 0x8000)) return TRUE;  /* MEM_DECOMMIT: keep */
	pthread_mutex_lock(&g_lock);
	for (int i = 0; i < 256; i++) if (vregs[i].p == p) { munmap(p, vregs[i].n); vregs[i].p = NULL; break; }
	pthread_mutex_unlock(&g_lock); return TRUE;
}
S(BOOL, VirtualProtect, void *p, size_t n, DWORD np, DWORD *old)
{
	if (old) *old = 0x04; int pr = PROT_READ;
	if (np & 0xf0) pr |= PROT_EXEC; if (np & 0x44) pr |= PROT_WRITE;
	uintptr_t a = (uintptr_t)p & ~4095UL; return mprotect((void *)a, ((uintptr_t)p + n - a + 4095) & ~4095UL, pr) == 0;
}
S(BOOL, VirtualLock, void *p, size_t n) { (void)p; (void)n; return TRUE; }
S(BOOL, VirtualUnlock, void *p, size_t n) { (void)p; (void)n; return TRUE; }
S(HRESULT, AERT_Allocate, size_t n, void **p) { *p = aligned_alloc(64, (n + 63) & ~63UL); if (*p) memset(*p, 0, n); return *p ? 0 : (HRESULT)0x8007000E; }
S(HRESULT, AERT_Free, void *p) { free(p); return 0; }
S(void *, CoTaskMemAlloc, size_t n) { return malloc(n ? n : 1); }
S(void *, CoTaskMemRealloc, void *p, size_t n) { return realloc(p, n ? n : 1); }
S(void, CoTaskMemFree, void *p) { free(p); }

/* ---- errors, pointers, misc */
S(DWORD, GetLastError, void) { return tctx.lasterr; }
S(void, SetLastError, DWORD e) { tctx.lasterr = e; }
S(void *, EncodePointer, void *p) { return p; }
S(void *, DecodePointer, void *p) { return p; }
S(BOOL, IsDebuggerPresent, void) { return FALSE; }
S(void, OutputDebugStringW, const WCHAR16 *s) { if (pe_debug) { char b[1024]; w2a(s, b, sizeof b); fprintf(stderr, "[dbg] %s\n", b); } }
S(void *, SetUnhandledExceptionFilter, void *f) { (void)f; return NULL; }
S(BOOL, IsThreadAFiber, void) { return FALSE; }
S(void, RaiseException, DWORD code, DWORD fl, DWORD n, const uintptr_t *args)
{
	(void)fl; (void)n; (void)args;
	fprintf(stderr, "peload: RaiseException 0x%08x (C++ exceptions are not supported) -- aborting\n", code); abort();
}
S(void, RtlUnwind, void *a, void *b, void *c, void *d) { (void)a; (void)b; (void)c; (void)d; fprintf(stderr, "peload: RtlUnwind\n"); abort(); }
S(void, RtlUnwindEx, void *a, void *b, void *c, void *d, void *e, void *f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; fprintf(stderr, "peload: RtlUnwindEx\n"); abort(); }
S(void *, RtlLookupFunctionEntry, uint64_t pc, uint64_t *base, void *h) { (void)pc; (void)h; if (base) *base = 0; return NULL; }
S(void *, RtlPcToFileHeader, void *pc, void **base)
{ *base = ((uint8_t *)pc >= g_base && (uint8_t *)pc < g_base + g_size) ? g_base : NULL; return *base; }
S(void, ExitProcess, DWORD c) { fprintf(stderr, "peload: ExitProcess(%u) ignored\n", c); }
S(BOOL, TerminateProcess, HANDLE h, DWORD c) { (void)h; fprintf(stderr, "peload: TerminateProcess(%u) ignored\n", c); return FALSE; }
S(uint64_t, VerSetConditionMask, uint64_t m, DWORD t, uint8_t c) { (void)t; (void)c; return m; }
S(BOOL, VerifyVersionInfoW, void *v, DWORD t, uint64_t m) { (void)v; (void)t; (void)m; return TRUE; }
S(void, GetNativeSystemInfo, uint8_t *si)
{
	memset(si, 0, 48);
	*(WORD *)si = 12;                                    /* PROCESSOR_ARCHITECTURE_ARM64 */
	*(DWORD *)(si + 4) = 4096;                           /* dwPageSize */
	*(uint64_t *)(si + 8) = 0x10000; *(uint64_t *)(si + 16) = 0x7ffffffeffff;
	*(uint64_t *)(si + 24) = 1; *(DWORD *)(si + 32) = (DWORD)sysconf(_SC_NPROCESSORS_ONLN);
	*(DWORD *)(si + 40) = 0x10000;                       /* allocation granularity */
}
S(void, GetStartupInfoW, uint8_t *si) { memset(si, 0, 104); *(DWORD *)si = 104; }
static WCHAR16 cmdw[] = { 'a', 'p', 'o', 0 }; static char cmda[] = "apo";
S(WCHAR16 *, GetCommandLineW, void) { return cmdw; }
S(char *, GetCommandLineA, void) { return cmda; }
static WCHAR16 envw[] = { 0, 0 };
S(WCHAR16 *, GetEnvironmentStringsW, void) { return envw; }
S(BOOL, FreeEnvironmentStringsW, void *p) { (void)p; return TRUE; }
S(BOOL, SetEnvironmentVariableW, const WCHAR16 *a, const WCHAR16 *b) { (void)a; (void)b; return TRUE; }
S(DWORD, GetTempPathW, DWORD n, WCHAR16 *b) { static const char t[] = "C:\\tmp\\"; if (n < 8) return 8; for (int i = 0; i < 8; i++) b[i] = t[i]; return 7; }

/* ---- time */
S(BOOL, QueryPerformanceCounter, int64_t *c) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); *c = t.tv_sec * 10000000LL + t.tv_nsec / 100; return TRUE; }
S(BOOL, QueryPerformanceFrequency, int64_t *f) { *f = 10000000; return TRUE; }
static void filetime(uint64_t *ft) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); *ft = (uint64_t)t.tv_sec * 10000000ULL + t.tv_nsec / 100 + 116444736000000000ULL; }
S(void, GetSystemTimeAsFileTime, uint64_t *ft) { filetime(ft); }
S(void, GetSystemTimePreciseAsFileTime, uint64_t *ft) { filetime(ft); }
S(DWORD, GetTimeZoneInformation, void *tz) { memset(tz, 0, 172); return 0; }
S(int, GetDateFormatW, DWORD l, DWORD f, void *t, void *fmt, void *d, int n) { (void)l; (void)f; (void)t; (void)fmt; (void)d; (void)n; return 0; }
S(int, GetTimeFormatW, DWORD l, DWORD f, void *t, void *fmt, void *d, int n) { (void)l; (void)f; (void)t; (void)fmt; (void)d; (void)n; return 0; }
S(void, Sleep, DWORD ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000 }; nanosleep(&t, NULL); }
S(BOOL, SwitchToThread, void) { sched_yield(); return TRUE; }

/* ---- process / thread identity */
S(HANDLE, GetCurrentProcess, void) { return (HANDLE)(intptr_t)-1; }
S(HANDLE, GetCurrentThread, void) { return (HANDLE)(intptr_t)-2; }
S(DWORD, GetCurrentProcessId, void) { return (DWORD)getpid(); }
S(DWORD, GetCurrentThreadId, void) { return (DWORD)syscall(SYS_gettid); }

/* ---- critical sections (pointer to a pthread mutex in the first 8 bytes) */
static pthread_mutex_t *cs_get(void *cs)
{
	pthread_mutex_t *m = *(pthread_mutex_t **)cs;
	if (!m) {
		pthread_mutex_t *n = malloc(sizeof *n); pthread_mutexattr_t a; pthread_mutexattr_init(&a);
		pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(n, &a);
		pthread_mutex_t *exp = NULL;
		if (!atomic_compare_exchange_strong((_Atomic(pthread_mutex_t *) *)cs, &exp, n)) { pthread_mutex_destroy(n); free(n); m = exp; } else m = n;
	}
	return m;
}
S(void, InitializeCriticalSection, void *cs) { memset(cs, 0, 40); cs_get(cs); }
S(BOOL, InitializeCriticalSectionEx, void *cs, DWORD spin, DWORD fl) { (void)spin; (void)fl; memset(cs, 0, 40); cs_get(cs); return TRUE; }
S(void, DeleteCriticalSection, void *cs) { pthread_mutex_t *m = *(pthread_mutex_t **)cs; if (m) { pthread_mutex_destroy(m); free(m); } memset(cs, 0, 40); }
S(void, EnterCriticalSection, void *cs) { pthread_mutex_lock(cs_get(cs)); }
S(void, LeaveCriticalSection, void *cs) { pthread_mutex_unlock(cs_get(cs)); }
S(BOOL, TryEnterCriticalSection, void *cs) { return pthread_mutex_trylock(cs_get(cs)) == 0; }

/* ---- SRW locks and condition variables (exclusive only, as imported) */
static pthread_mutex_t *srw_get(void *l) { return cs_get(l); }
S(void, AcquireSRWLockExclusive, void *l) { pthread_mutex_lock(srw_get(l)); }
S(void, ReleaseSRWLockExclusive, void *l) { pthread_mutex_unlock(srw_get(l)); }
S(BOOL, TryAcquireSRWLockExclusive, void *l) { return pthread_mutex_trylock(srw_get(l)) == 0; }
static pthread_cond_t *cv_get(void *cv)
{
	pthread_cond_t *c = *(pthread_cond_t **)cv;
	if (!c) {
		pthread_cond_t *n = malloc(sizeof *n); pthread_condattr_t a; pthread_condattr_init(&a);
		pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(n, &a);
		pthread_cond_t *exp = NULL;
		if (!atomic_compare_exchange_strong((_Atomic(pthread_cond_t *) *)cv, &exp, n)) { free(n); c = exp; } else c = n;
	}
	return c;
}
S(void, WakeConditionVariable, void *cv) { pthread_cond_signal(cv_get(cv)); }
S(void, WakeAllConditionVariable, void *cv) { pthread_cond_broadcast(cv_get(cv)); }
S(BOOL, SleepConditionVariableSRW, void *cv, void *l, DWORD ms, DWORD fl)
{
	(void)fl; pthread_mutex_t *m = srw_get(l); int r;
	if (ms == 0xffffffff) r = pthread_cond_wait(cv_get(cv), m);
	else { struct timespec ts; abstime(&ts, ms); r = pthread_cond_timedwait(cv_get(cv), m, &ts); }
	if (r) { tctx.lasterr = 1460; return FALSE; }
	return TRUE;
}

/* ---- interlocked SList (lock-protected singly linked list; Next at offset 0) */
static pthread_mutex_t slist_lock = PTHREAD_MUTEX_INITIALIZER;
S(void, InitializeSListHead, void *h) { memset(h, 0, 16); }
S(void *, InterlockedPushEntrySList, void **h, void **e) { pthread_mutex_lock(&slist_lock); void *old = *h; *e = old; *h = e; pthread_mutex_unlock(&slist_lock); return old; }
S(void *, InterlockedFlushSList, void **h) { pthread_mutex_lock(&slist_lock); void *old = *h; *h = NULL; pthread_mutex_unlock(&slist_lock); return old; }

/* ---- FLS */
static int fls_used[128]; static void *fls_cb[128];
S(DWORD, FlsAlloc, void *cb) { pthread_mutex_lock(&g_lock); for (int i = 1; i < 128; i++) if (!fls_used[i]) { fls_used[i] = 1; fls_cb[i] = cb; pthread_mutex_unlock(&g_lock); return i; } pthread_mutex_unlock(&g_lock); return 0xffffffff; }
S(void *, FlsGetValue, DWORD i) { return i < 128 ? tctx.fls[i] : NULL; }
S(BOOL, FlsSetValue, DWORD i, void *v) { if (i >= 128) return FALSE; tctx.fls[i] = v; return TRUE; }
S(BOOL, FlsFree, DWORD i) { if (i < 128) fls_used[i] = 0; return TRUE; }

/* ---- events, mutexes, waits */
S(HANDLE, CreateEventW, void *sa, BOOL manual, BOOL init, const WCHAR16 *name)
{
	(void)sa; pthread_mutex_lock(&g_lock);
	Obj *o = named_find(name, H_EVENT);
	if (o) { o->refs++; tctx.lasterr = 183; pthread_mutex_unlock(&g_lock); return o; }
	o = newobj(H_EVENT); o->manual = manual; o->signaled = init; named_add(name, o); tctx.lasterr = 0;
	pthread_mutex_unlock(&g_lock); return o;
}
S(HANDLE, OpenEventW, DWORD acc, BOOL inh, const WCHAR16 *name)
{
	(void)acc; (void)inh; pthread_mutex_lock(&g_lock); Obj *o = named_find(name, H_EVENT); if (o) o->refs++; pthread_mutex_unlock(&g_lock);
	if (!o) tctx.lasterr = 2; return o;
}
static BOOL ev_set(HANDLE h, int v, int pulse)
{
	if (!isobj(h)) return FALSE; Obj *o = h; pthread_mutex_lock(&o->m);
	o->signaled = v; if (v) pthread_cond_broadcast(&o->c); if (pulse) o->signaled = 0;
	pthread_mutex_unlock(&o->m); return TRUE;
}
S(BOOL, SetEvent, HANDLE h) { return ev_set(h, 1, 0); }
S(BOOL, ResetEvent, HANDLE h) { return ev_set(h, 0, 0); }
S(BOOL, PulseEvent, HANDLE h) { return ev_set(h, 1, 1); }
S(HANDLE, CreateMutexW, void *sa, BOOL own, const WCHAR16 *name)
{
	(void)sa; pthread_mutex_lock(&g_lock);
	Obj *o = named_find(name, H_MUTEX);
	if (o) { o->refs++; pthread_mutex_unlock(&g_lock); if (own) wait_one(o, 0xffffffff); tctx.lasterr = 183; return o; }
	o = newobj(H_MUTEX); if (own) { o->owner = (pid_t)syscall(SYS_gettid); o->count = 1; } named_add(name, o); tctx.lasterr = 0;
	pthread_mutex_unlock(&g_lock); return o;
}
S(HANDLE, OpenMutexW, DWORD acc, BOOL inh, const WCHAR16 *name)
{
	(void)acc; (void)inh; pthread_mutex_lock(&g_lock); Obj *o = named_find(name, H_MUTEX); if (o) o->refs++; pthread_mutex_unlock(&g_lock);
	if (!o) tctx.lasterr = 2; return o;
}
S(BOOL, ReleaseMutex, HANDLE h)
{
	if (!isobj(h)) return FALSE; Obj *o = h; pthread_mutex_lock(&o->m);
	if (o->count > 0 && --o->count == 0) { o->owner = 0; pthread_cond_broadcast(&o->c); }
	pthread_mutex_unlock(&o->m); return TRUE;
}
S(DWORD, WaitForSingleObject, HANDLE h, DWORD ms)
{
	if (h == (HANDLE)(intptr_t)-1 || h == (HANDLE)(intptr_t)-2) { if (ms == 0xffffffff) for (;;) pause(); Sleep_c(ms); return 0x102; }
	if (!isobj(h)) return 0xffffffff;
	return wait_one(h, ms);
}
S(DWORD, WaitForSingleObjectEx, HANDLE h, DWORD ms, BOOL a) { (void)a; return WaitForSingleObject_c(h, ms); }
S(DWORD, WaitForMultipleObjects, DWORD n, HANDLE *hs, BOOL all, DWORD ms)
{
	struct timespec end; abstime(&end, ms == 0xffffffff ? 0 : ms);
	for (;;) {
		DWORD ready = 0;
		for (DWORD i = 0; i < n; i++) {
			Obj *o = hs[i]; if (!isobj(o)) continue;
			pthread_mutex_lock(&o->m); int r = obj_ready(o);
			if (r && !all) { obj_take(o); pthread_mutex_unlock(&o->m); return i; }
			pthread_mutex_unlock(&o->m); ready += r;
		}
		if (all && ready == n) { for (DWORD i = 0; i < n; i++) wait_one(hs[i], 0); return 0; }
		if (ms == 0) return 0x102;
		if (ms != 0xffffffff) { struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now);
			if (now.tv_sec > end.tv_sec || (now.tv_sec == end.tv_sec && now.tv_nsec >= end.tv_nsec)) return 0x102; }
		struct timespec t = { 0, 1000000 }; nanosleep(&t, NULL);
	}
}
S(BOOL, CloseHandle, HANDLE h)
{
	if (!isobj(h)) return TRUE; Obj *o = h;
	if (o->type == H_MAPPING) { /* views stay valid until unmapped */ }
	pthread_mutex_lock(&g_lock); int last = --o->refs <= 0; if (last) named_drop(o); pthread_mutex_unlock(&g_lock);
	if (last && o->type != H_THREAD && o->type != H_MAPPING) { pthread_cond_destroy(&o->c); pthread_mutex_destroy(&o->m); free(o); }
	return TRUE;
}
S(BOOL, DuplicateHandle, HANDLE sp, HANDLE h, HANDLE tp, HANDLE *out, DWORD acc, BOOL inh, DWORD opt)
{ (void)sp; (void)tp; (void)acc; (void)inh; (void)opt; if (isobj(h)) ((Obj *)h)->refs++; *out = h; return TRUE; }

/* ---- threads */
typedef DWORD (*WinThreadFn)(void *);
static void thread_done(Obj *o, DWORD r)
{
	pthread_mutex_lock(&o->m); o->exitcode = r; o->done = 1; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m);
}
static void *thread_start(void *p)
{
	Obj *o = p; tctx.self = o;
	pthread_mutex_lock(&o->m); while (o->suspended) pthread_cond_wait(&o->c, &o->m); pthread_mutex_unlock(&o->m);
	DWORD r = WIN(((WinThreadFn)o->start)(o->arg));
	thread_done(o, r);
	return NULL;
}
S(HANDLE, CreateThread, void *sa, size_t stk, void *fn, void *arg, DWORD fl, DWORD *tid)
{
	(void)sa; Obj *o = newobj(H_THREAD); o->start = fn; o->arg = arg; o->suspended = !!(fl & 4); o->refs = 2;
	pthread_attr_t a; pthread_attr_init(&a); if (stk) pthread_attr_setstacksize(&a, stk < 65536 ? 65536 : stk);
	if (pthread_create(&o->th, &a, thread_start, o)) { pthread_attr_destroy(&a); free(o); return NULL; }
	pthread_attr_destroy(&a); pthread_detach(o->th);
	if (tid) *tid = (DWORD)(uintptr_t)o;
	return o;
}
S(DWORD, ResumeThread, HANDLE h) { if (!isobj(h)) return 0xffffffff; Obj *o = h; pthread_mutex_lock(&o->m); int w = o->suspended; o->suspended = 0; pthread_cond_broadcast(&o->c); pthread_mutex_unlock(&o->m); return w; }
S(void, ExitThread, DWORD c) { if (tctx.self) thread_done(tctx.self, c); pthread_exit(NULL); }
S(void, FreeLibraryAndExitThread, void *m, DWORD c) { (void)m; if (tctx.self) thread_done(tctx.self, c); pthread_exit(NULL); }
S(BOOL, GetExitCodeThread, HANDLE h, DWORD *c) { if (!isobj(h)) return FALSE; Obj *o = h; *c = o->done ? o->exitcode : 259; return TRUE; }
S(HANDLE, AvSetMmThreadCharacteristicsW, const WCHAR16 *task, DWORD *idx) { (void)task; if (idx) *idx = 1; return (HANDLE)0x60000; }
S(BOOL, AvRevertMmThreadCharacteristics, HANDLE h) { (void)h; return TRUE; }

/* ---- file mappings (anonymous shared memory only) */
S(HANDLE, CreateFileMappingW, HANDLE f, void *sa, DWORD prot, DWORD hi, DWORD lo, const WCHAR16 *name)
{
	(void)sa; (void)prot;
	if (f != INVALID_HANDLE) { tctx.lasterr = 6; return NULL; }
	size_t n = ((size_t)hi << 32) | lo;
	pthread_mutex_lock(&g_lock);
	Obj *o = named_find(name, H_MAPPING);
	if (o) { o->refs++; tctx.lasterr = 183; pthread_mutex_unlock(&g_lock); return o; }
	o = newobj(H_MAPPING); o->size = n;
	o->mem = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
	if (o->mem == MAP_FAILED) { free(o); pthread_mutex_unlock(&g_lock); return NULL; }
	named_add(name, o); tctx.lasterr = 0; pthread_mutex_unlock(&g_lock); return o;
}
S(HANDLE, OpenFileMappingW, DWORD acc, BOOL inh, const WCHAR16 *name)
{
	(void)acc; (void)inh; pthread_mutex_lock(&g_lock); Obj *o = named_find(name, H_MAPPING); if (o) o->refs++; pthread_mutex_unlock(&g_lock);
	if (!o) tctx.lasterr = 2; return o;
}
S(void *, MapViewOfFile, HANDLE h, DWORD acc, DWORD hi, DWORD lo, size_t n)
{ (void)acc; (void)n; if (!isobj(h) || ((Obj *)h)->type != H_MAPPING) return NULL; return (uint8_t *)((Obj *)h)->mem + (((size_t)hi << 32) | lo); }
S(BOOL, UnmapViewOfFile, const void *p) { (void)p; return TRUE; }

/* ---- files and console: nothing to open */
S(HANDLE, CreateFileW, const WCHAR16 *n, DWORD a, DWORD s, void *sa, DWORD c, DWORD f, HANDLE t)
{
	(void)a; (void)s; (void)sa; (void)c; (void)f; (void)t;
	if (pe_debug) { char b[512]; w2a(n, b, sizeof b); DBG("CreateFileW(%s) refused\n", b); }
	tctx.lasterr = 2; return INVALID_HANDLE;
}
S(HANDLE, GetStdHandle, DWORD n) { return (HANDLE)(uintptr_t)(0x100 + (n & 0xff)); }
S(BOOL, SetStdHandle, DWORD n, HANDLE h) { (void)n; (void)h; return TRUE; }
S(DWORD, GetFileType, HANDLE h) { return ((uintptr_t)h & ~0xffUL) == 0x100 ? 2 : 0; }
S(BOOL, WriteFile, HANDLE h, const void *b, DWORD n, DWORD *w, void *ov)
{ (void)ov; if (((uintptr_t)h & ~0xffUL) == 0x100 && pe_debug) fwrite(b, 1, n, stderr); if (w) *w = n; return TRUE; }
S(BOOL, WriteConsoleW, HANDLE h, const WCHAR16 *b, DWORD n, DWORD *w, void *r) { (void)h; (void)b; (void)r; if (w) *w = n; return TRUE; }
S(BOOL, ReadFile, HANDLE h, void *b, DWORD n, DWORD *r, void *ov) { (void)h; (void)b; (void)n; (void)ov; if (r) *r = 0; return FALSE; }
S(BOOL, ReadConsoleW, HANDLE h, void *b, DWORD n, DWORD *r, void *c) { (void)h; (void)b; (void)n; (void)c; if (r) *r = 0; return FALSE; }
S(BOOL, GetConsoleMode, HANDLE h, DWORD *m) { (void)h; (void)m; return FALSE; }
S(DWORD, GetConsoleOutputCP, void) { return 65001; }
S(BOOL, SetConsoleCtrlHandler, void *f, BOOL a) { (void)f; (void)a; return TRUE; }
S(BOOL, FlushFileBuffers, HANDLE h) { (void)h; return TRUE; }
S(BOOL, SetFilePointerEx, HANDLE h, int64_t d, int64_t *n, DWORD m) { (void)h; (void)d; (void)m; if (n) *n = 0; return FALSE; }
S(BOOL, GetFileSizeEx, HANDLE h, int64_t *s) { (void)h; *s = 0; return FALSE; }
S(BOOL, SetEndOfFile, HANDLE h) { (void)h; return FALSE; }
S(HANDLE, FindFirstFileExW, const WCHAR16 *n, int l, void *d, int s, void *f, DWORD fl) { (void)n; (void)l; (void)d; (void)s; (void)f; (void)fl; tctx.lasterr = 2; return INVALID_HANDLE; }
S(BOOL, FindNextFileW, HANDLE h, void *d) { (void)h; (void)d; return FALSE; }
S(BOOL, FindClose, HANDLE h) { (void)h; return TRUE; }

/* ---- modules and resources */
static const WCHAR16 *wbasename(const WCHAR16 *s) { const WCHAR16 *b = s; for (; *s; s++) if (*s == '\\' || *s == '/') b = s + 1; return b; }
static int wieq_a(const WCHAR16 *w, const char *a) { for (; *w && *a; w++, a++) if (wlo(*w) != tolower((unsigned char)*a)) return 0; return !*w && !*a; }
/* the loaded DLL asking for itself by name, with or without ".dll" */
static int is_self(const WCHAR16 *b)
{
	const WCHAR16 *m = wbasename(g_modpath);
	for (; *b && *m; b++, m++) if (wlo(*b) != wlo(*m)) return 0;
	return !*b && (!*m || wieq_a(m, ".dll"));
}
S(void *, GetModuleHandleW, const WCHAR16 *n)
{
	if (!n) return g_base;
	const WCHAR16 *b = wbasename(n);
	if (is_self(b)) return g_base;
	return (void *)0x70000; /* system DLLs: a token; GetProcAddress resolves shims by name */
}
S(BOOL, GetModuleHandleExW, DWORD fl, const WCHAR16 *n, void **m) { *m = (fl & 4) ? g_base : GetModuleHandleW_c(n); return *m != NULL; }
S(void *, LoadLibraryExW, const WCHAR16 *n, HANDLE f, DWORD fl) { (void)f; (void)fl; return GetModuleHandleW_c(n); }
S(BOOL, FreeLibrary, void *m) { (void)m; return TRUE; }
S(DWORD, GetModuleFileNameW, void *m, WCHAR16 *b, DWORD n) { (void)m; size_t l = wlen(g_modpath); if (n == 0) return 0; if (l >= n) l = n - 1; memcpy(b, g_modpath, l * 2); b[l] = 0; return (DWORD)l; }
static void *shim_by_name(const char *name);
S(void *, GetProcAddress, void *m, const char *name)
{
	if ((uintptr_t)name < 0x10000) return NULL;
	if (m == g_base) return pe_export(g_base, name);
	void *p = shim_by_name(name);
	DBG("GetProcAddress(%s) -> %p\n", name, p);
	return p;
}
static uint8_t *res_find(uint8_t *dir, uintptr_t id)
{
	uint8_t *rs = g_base + g_nt->dir[2].VirtualAddress;
	WORD nnamed = *(WORD *)(dir + 12), nid = *(WORD *)(dir + 14);
	uint32_t *e = (uint32_t *)(dir + 16);
	for (int i = 0; i < nnamed + nid; i++, e += 2) {
		int match = 0;
		if (id >= 0x10000) {
			if (!(e[0] & 0x80000000)) continue;
			WORD *s = (WORD *)(rs + (e[0] & 0x7fffffff)); const WCHAR16 *q = (const WCHAR16 *)id;
			size_t l = wlen(q); if (s[0] != l) continue; match = 1;
			for (size_t k = 0; k < l; k++) if (wup(s[1 + k]) != wup(q[k])) { match = 0; break; }
		} else match = !(e[0] & 0x80000000) && (e[0] & 0xffff) == id;
		if (match) return rs + (e[1] & 0x7fffffff);
	}
	return NULL;
}
S(void *, FindResourceW, void *m, const WCHAR16 *name, const WCHAR16 *type)
{
	(void)m; if (!g_nt->dir[2].VirtualAddress) return NULL;
	uint8_t *root = g_base + g_nt->dir[2].VirtualAddress;
	uint8_t *t = res_find(root, (uintptr_t)type); if (!t) return NULL;
	uint8_t *n = res_find(t, (uintptr_t)name); if (!n) return NULL;
	uint32_t *e = (uint32_t *)(n + 16);                 /* first language */
	if (*(WORD *)(n + 12) + *(WORD *)(n + 14) == 0) return NULL;
	return root + (e[1] & 0x7fffffff);                  /* IMAGE_RESOURCE_DATA_ENTRY */
}
S(void *, LoadResource, void *m, void *r) { (void)m; return r ? g_base + *(uint32_t *)r : NULL; }
S(DWORD, SizeofResource, void *m, void *r) { (void)m; return r ? ((uint32_t *)r)[1] : 0; }
S(void *, LockResource, void *h) { return h; }

/* ---- strings and locale (ASCII-level, enough for the static CRT) */
S(int, MultiByteToWideChar, DWORD cp, DWORD fl, const char *s, int n, WCHAR16 *d, int dn)
{
	(void)cp; (void)fl; if (n < 0) n = (int)strlen(s) + 1;
	if (!dn) return n; int k = n < dn ? n : dn;
	for (int i = 0; i < k; i++) d[i] = (unsigned char)s[i];
	return k;
}
S(int, WideCharToMultiByte, DWORD cp, DWORD fl, const WCHAR16 *s, int n, char *d, int dn, const char *def, BOOL *used)
{
	(void)cp; (void)fl; (void)def; if (used) *used = FALSE; if (n < 0) n = (int)wlen(s) + 1;
	if (!dn) return n; int k = n < dn ? n : dn;
	for (int i = 0; i < k; i++) d[i] = s[i] < 128 ? (char)s[i] : '?';
	return k;
}
S(DWORD, GetACP, void) { return 1252; }
S(DWORD, GetOEMCP, void) { return 437; }
S(BOOL, IsValidCodePage, DWORD cp) { return cp == 1252 || cp == 437 || cp == 65001 || cp == 20127; }
S(BOOL, GetCPInfo, DWORD cp, uint8_t *ci) { (void)cp; memset(ci, 0, 20); *(DWORD *)ci = 1; ci[4] = '?'; return TRUE; }
S(BOOL, GetStringTypeW, DWORD t, const WCHAR16 *s, int n, WORD *out)
{
	if (n < 0) n = (int)wlen(s) + 1;
	for (int i = 0; i < n; i++) {
		WCHAR16 c = s[i]; WORD f = 0;
		if (t == 1 && c < 128) {
			if (isupper(c)) f |= 0x1 | 0x100; if (islower(c)) f |= 0x2 | 0x100; if (isdigit(c)) f |= 0x4;
			if (isspace(c)) f |= 0x8; if (ispunct(c)) f |= 0x10; if (iscntrl(c)) f |= 0x20;
			if (c == ' ' || c == '\t') f |= 0x40; if (isxdigit(c)) f |= 0x80; if (isalpha(c)) f |= 0x100;
		}
		out[i] = f;
	}
	return TRUE;
}
static int lcmap(DWORD fl, const WCHAR16 *s, int n, WCHAR16 *d, int dn)
{
	if (n < 0) n = (int)wlen(s) + 1;
	if (!dn) return n; if (dn < n) { tctx.lasterr = 122; return 0; }
	for (int i = 0; i < n; i++) d[i] = (fl & 0x200) ? wup(s[i]) : (fl & 0x100) ? wlo(s[i]) : s[i];
	return n;
}
S(int, LCMapStringW, DWORD l, DWORD fl, const WCHAR16 *s, int n, WCHAR16 *d, int dn) { (void)l; return lcmap(fl, s, n, d, dn); }
S(int, LCMapStringEx, const WCHAR16 *l, DWORD fl, const WCHAR16 *s, int n, WCHAR16 *d, int dn, void *v, void *r) { (void)l; (void)v; (void)r; return lcmap(fl, s, n, d, dn); }
static int cmpw(DWORD fl, const WCHAR16 *a, int na, const WCHAR16 *b, int nb)
{
	if (na < 0) na = (int)wlen(a); if (nb < 0) nb = (int)wlen(b);
	for (int i = 0; i < na && i < nb; i++) {
		WCHAR16 x = (fl & 1) ? wup(a[i]) : a[i], y = (fl & 1) ? wup(b[i]) : b[i];
		if (x != y) return x < y ? 1 : 3;
	}
	return na == nb ? 2 : na < nb ? 1 : 3;
}
S(int, CompareStringW, DWORD l, DWORD fl, const WCHAR16 *a, int na, const WCHAR16 *b, int nb) { (void)l; return cmpw(fl, a, na, b, nb); }
S(int, CompareStringEx, const WCHAR16 *l, DWORD fl, const WCHAR16 *a, int na, const WCHAR16 *b, int nb, void *v, void *r) { (void)l; (void)v; (void)r; return cmpw(fl, a, na, b, nb); }
S(int, CompareStringOrdinal, const WCHAR16 *a, int na, const WCHAR16 *b, int nb, BOOL ic) { return cmpw(ic ? 1 : 0, a, na, b, nb); }
S(int, lstrcmpiW, const WCHAR16 *a, const WCHAR16 *b) { return cmpw(1, a, -1, b, -1) - 2; }
S(int, GetLocaleInfoW, DWORD l, DWORD t, WCHAR16 *d, int n) { (void)l; (void)t; (void)d; (void)n; return 0; }
S(int, GetLocaleInfoEx, const WCHAR16 *l, DWORD t, WCHAR16 *d, int n) { (void)l; (void)t; (void)d; (void)n; return 0; }
S(DWORD, GetUserDefaultLCID, void) { return 0x409; }
S(DWORD, GetThreadLocale, void) { return 0x409; }
S(BOOL, SetThreadLocale, DWORD l) { (void)l; return TRUE; }
S(BOOL, IsValidLocale, DWORD l, DWORD f) { (void)l; (void)f; return TRUE; }
S(BOOL, EnumSystemLocalesW, void *f, DWORD fl) { (void)f; (void)fl; return TRUE; }
S(DWORD, FormatMessageW, DWORD f, void *s, DWORD id, DWORD l, WCHAR16 *b, DWORD n, void *a) { (void)f; (void)s; (void)id; (void)l; (void)b; (void)n; (void)a; return 0; }
S(DWORD, FormatMessageA, DWORD f, void *s, DWORD id, DWORD l, char *b, DWORD n, void *a) { (void)f; (void)s; (void)id; (void)l; (void)b; (void)n; (void)a; return 0; }
S(WCHAR16 *, CharNextW, WCHAR16 *p) { return *p ? p + 1 : p; }
S(DWORD, CharUpperBuffW, WCHAR16 *p, DWORD n) { for (DWORD i = 0; i < n; i++) p[i] = wup(p[i]); return n; }
S(BOOL, UnregisterClassW, const WCHAR16 *c, void *h) { (void)c; (void)h; return TRUE; }

/* ---- registry: empty */
S(LONG, RegOpenKeyExW, void *k, const WCHAR16 *s, DWORD o, DWORD a, void **r) { (void)k; (void)s; (void)o; (void)a; if (r) *r = NULL; return 2; }
S(LONG, RegCreateKeyExW, void *k, const WCHAR16 *s, DWORD r, WCHAR16 *c, DWORD o, DWORD a, void *sa, void **res) { (void)k; (void)s; (void)r; (void)c; (void)o; (void)a; (void)sa; if (res) *res = NULL; return 5; }
S(LONG, RegQueryValueExW, void *k, const WCHAR16 *n, DWORD *r, DWORD *t, void *d, DWORD *sz) { (void)k; (void)n; (void)r; (void)t; (void)d; (void)sz; return 2; }
S(LONG, RegGetValueW, void *k, const WCHAR16 *s, const WCHAR16 *v, DWORD f, DWORD *t, void *d, DWORD *sz) { (void)k; (void)s; (void)v; (void)f; (void)t; (void)d; (void)sz; return 2; }
S(LONG, RegSetValueExW, void *k, const WCHAR16 *n, DWORD r, DWORD t, const void *d, DWORD sz) { (void)k; (void)n; (void)r; (void)t; (void)d; (void)sz; return 5; }
S(LONG, RegQueryInfoKeyW, void *k, WCHAR16 *c, DWORD *cn, DWORD *r, DWORD *a, DWORD *b, DWORD *e, DWORD *f) { (void)k; (void)c; (void)cn; (void)r; (void)a; (void)b; (void)e; (void)f; return 2; }
S(LONG, RegEnumKeyExW, void *k, DWORD i, WCHAR16 *n, DWORD *nn, DWORD *r, WCHAR16 *c, DWORD *cn, void *ft) { (void)k; (void)i; (void)n; (void)nn; (void)r; (void)c; (void)cn; (void)ft; return 259; }
S(LONG, RegDeleteValueW, void *k, const WCHAR16 *n) { (void)k; (void)n; return 2; }
S(LONG, RegDeleteKeyW, void *k, const WCHAR16 *n) { (void)k; (void)n; return 2; }
S(LONG, RegDeleteKeyExW, void *k, const WCHAR16 *n, DWORD a, DWORD r) { (void)k; (void)n; (void)a; (void)r; return 2; }
S(LONG, RegCloseKey, void *k) { (void)k; return 0; }
S(BOOL, ConvertStringSecurityDescriptorToSecurityDescriptorW, const WCHAR16 *s, DWORD rev, void **sd, DWORD *n)
{ (void)s; (void)rev; *sd = calloc(1, 64); if (n) *n = 64; return TRUE; }

/* ---- ETW: accepted, dropped */
S(DWORD, EventRegister, const void *g, void *cb, void *ctx, uint64_t *h) { (void)g; (void)cb; (void)ctx; *h = 1; return 0; }
S(DWORD, EventUnregister, uint64_t h) { (void)h; return 0; }
S(DWORD, EventWriteString, uint64_t h, uint8_t lv, uint64_t kw, const WCHAR16 *s)
{ (void)h; (void)kw; if (pe_debug > 1) { char b[1024]; w2a(s, b, sizeof b); fprintf(stderr, "[etw %u] %s\n", lv, b); } return 0; }

/* ---- COM / OLE basics */
S(HRESULT, CoInitializeEx, void *r, DWORD f) { (void)r; (void)f; return 0; }
S(void, CoUninitialize, void) {}
S(HRESULT, CoCreateInstance, const void *clsid, void *o, DWORD c, const void *iid, void **out) { (void)clsid; (void)o; (void)c; (void)iid; *out = NULL; return (HRESULT)0x80040154; }
S(HRESULT, CoCreateGuid, uint8_t *g) { for (int i = 0; i < 16; i++) g[i] = (uint8_t)rand(); return 0; }
S(int, StringFromGUID2, const uint8_t *g, WCHAR16 *s, int n)
{
	char b[40]; const uint32_t d1 = *(uint32_t *)g; const uint16_t d2 = *(uint16_t *)(g + 4), d3 = *(uint16_t *)(g + 6);
	snprintf(b, sizeof b, "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", d1, d2, d3, g[8], g[9], g[10], g[11], g[12], g[13], g[14], g[15]);
	if (n < 39) return 0; for (int i = 0; i < 39; i++) s[i] = (unsigned char)b[i]; return 39;
}
S(HRESULT, CLSIDFromString, const WCHAR16 *s, uint8_t *g)
{
	char b[64]; w2a(s, b, sizeof b); unsigned d1, d2, d3, x[8];
	if (sscanf(b, "{%8x-%4x-%4x-%2x%2x-%2x%2x%2x%2x%2x%2x}", &d1, &d2, &d3, &x[0], &x[1], &x[2], &x[3], &x[4], &x[5], &x[6], &x[7]) != 11) return (HRESULT)0x800401F3;
	*(uint32_t *)g = d1; *(uint16_t *)(g + 4) = d2; *(uint16_t *)(g + 6) = d3; for (int i = 0; i < 8; i++) g[8 + i] = x[i]; return 0;
}
S(HRESULT, PropVariantClear, uint8_t *pv)
{
	WORD vt = *(WORD *)pv;
	if (vt == 31 /* LPWSTR */ || vt == 30 /* LPSTR */) free(*(void **)(pv + 8));
	else if (vt == 65 /* BLOB */) free(*(void **)(pv + 16));
	memset(pv, 0, 24); return 0;
}
static WCHAR16 *bstr_alloc(const WCHAR16 *s, size_t n) { uint8_t *p = malloc(4 + (n + 1) * 2); *(uint32_t *)p = (uint32_t)(n * 2); WCHAR16 *w = (WCHAR16 *)(p + 4); if (s) memcpy(w, s, n * 2); w[n] = 0; return w; }
S(WCHAR16 *, SysAllocString, const WCHAR16 *s) { return s ? bstr_alloc(s, wlen(s)) : NULL; }
S(void, SysFreeString, WCHAR16 *s) { if (s) free((uint8_t *)s - 4); }
S(DWORD, SysStringLen, WCHAR16 *s) { return s ? *(uint32_t *)((uint8_t *)s - 4) / 2 : 0; }
S(HRESULT, VarBstrCmp, WCHAR16 *a, WCHAR16 *b, DWORD l, DWORD f) { (void)l; return cmpw(f & 1, a, -1, b, -1) - 1; }
S(HRESULT, VarUI4FromStr, const WCHAR16 *s, DWORD l, DWORD f, DWORD *o) { (void)l; (void)f; char b[32]; w2a(s, b, sizeof b); *o = (DWORD)strtoul(b, NULL, 0); return 0; }
S(HRESULT, LoadTypeLib, const WCHAR16 *f, void **t) { (void)f; *t = NULL; return (HRESULT)0x80029C4A; }
S(HRESULT, RegisterTypeLib, void *t, const WCHAR16 *a, const WCHAR16 *b) { (void)t; (void)a; (void)b; return (HRESULT)0x80029C4A; }
S(HRESULT, UnRegisterTypeLib, const void *g, WORD a, WORD b, DWORD l, int k) { (void)g; (void)a; (void)b; (void)l; (void)k; return 0; }
S(HRESULT, RtwqCreateAsyncResult, void *o, void *cb, void *st, void **r) { (void)o; (void)cb; (void)st; *r = NULL; return (HRESULT)0x80004001; }
S(HRESULT, RtwqPutWorkItem, DWORD q, LONG p, void *r) { (void)q; (void)p; (void)r; return (HRESULT)0x80004001; }

/* ------------------------------------------------------------------ shim table */
#define E(n) { #n, (void *)n }
static const struct { const char *name; void *fn; } shims[] = {
	E(GetProcessHeap), E(HeapAlloc), E(HeapFree), E(HeapReAlloc), E(HeapSize), E(LocalAlloc), E(LocalFree),
	E(VirtualAlloc), E(VirtualFree), E(VirtualProtect), E(VirtualLock), E(VirtualUnlock), E(AERT_Allocate), E(AERT_Free),
	E(CoTaskMemAlloc), E(CoTaskMemRealloc), E(CoTaskMemFree), E(GetLastError), E(SetLastError), E(EncodePointer),
	E(DecodePointer), E(IsDebuggerPresent), E(OutputDebugStringW), E(SetUnhandledExceptionFilter), E(IsThreadAFiber),
	E(RaiseException), E(RtlUnwind), E(RtlUnwindEx), E(RtlLookupFunctionEntry), E(RtlPcToFileHeader), E(ExitProcess),
	E(TerminateProcess), E(VerSetConditionMask), E(VerifyVersionInfoW), E(GetNativeSystemInfo), E(GetStartupInfoW),
	E(GetCommandLineW), E(GetCommandLineA), E(GetEnvironmentStringsW), E(FreeEnvironmentStringsW), E(SetEnvironmentVariableW),
	E(GetTempPathW), E(QueryPerformanceCounter), E(QueryPerformanceFrequency), E(GetSystemTimeAsFileTime),
	E(GetSystemTimePreciseAsFileTime), E(GetTimeZoneInformation), E(GetDateFormatW), E(GetTimeFormatW), E(Sleep),
	E(SwitchToThread), E(GetCurrentProcess), E(GetCurrentThread), E(GetCurrentProcessId), E(GetCurrentThreadId),
	E(InitializeCriticalSection), E(InitializeCriticalSectionEx), E(DeleteCriticalSection), E(EnterCriticalSection),
	E(LeaveCriticalSection), E(TryEnterCriticalSection), E(AcquireSRWLockExclusive), E(ReleaseSRWLockExclusive),
	E(TryAcquireSRWLockExclusive), E(WakeConditionVariable), E(WakeAllConditionVariable), E(SleepConditionVariableSRW),
	E(InitializeSListHead), E(InterlockedPushEntrySList), E(InterlockedFlushSList), E(FlsAlloc), E(FlsGetValue),
	E(FlsSetValue), E(FlsFree), E(CreateEventW), E(OpenEventW), E(SetEvent), E(ResetEvent), E(PulseEvent), E(CreateMutexW),
	E(OpenMutexW), E(ReleaseMutex), E(WaitForSingleObject), E(WaitForSingleObjectEx), E(WaitForMultipleObjects),
	E(CloseHandle), E(DuplicateHandle), E(CreateThread), E(ResumeThread), E(ExitThread), E(FreeLibraryAndExitThread),
	E(GetExitCodeThread), E(AvSetMmThreadCharacteristicsW), E(AvRevertMmThreadCharacteristics), E(CreateFileMappingW),
	E(OpenFileMappingW), E(MapViewOfFile), E(UnmapViewOfFile), E(CreateFileW), E(GetStdHandle), E(SetStdHandle),
	E(GetFileType), E(WriteFile), E(WriteConsoleW), E(ReadFile), E(ReadConsoleW), E(GetConsoleMode), E(GetConsoleOutputCP),
	E(SetConsoleCtrlHandler), E(FlushFileBuffers), E(SetFilePointerEx), E(GetFileSizeEx), E(SetEndOfFile),
	E(FindFirstFileExW), E(FindNextFileW), E(FindClose), E(GetModuleHandleW), E(GetModuleHandleExW), E(LoadLibraryExW),
	E(FreeLibrary), E(GetModuleFileNameW), E(GetProcAddress), E(FindResourceW), E(LoadResource), E(SizeofResource),
	E(LockResource), E(MultiByteToWideChar), E(WideCharToMultiByte), E(GetACP), E(GetOEMCP), E(IsValidCodePage),
	E(GetCPInfo), E(GetStringTypeW), E(LCMapStringW), E(LCMapStringEx), E(CompareStringW), E(CompareStringEx),
	E(CompareStringOrdinal), E(lstrcmpiW), E(GetLocaleInfoW), E(GetLocaleInfoEx), E(GetUserDefaultLCID),
	E(GetThreadLocale), E(SetThreadLocale), E(IsValidLocale), E(EnumSystemLocalesW), E(FormatMessageW), E(FormatMessageA),
	E(CharNextW), E(CharUpperBuffW), E(UnregisterClassW), E(RegOpenKeyExW), E(RegCreateKeyExW), E(RegQueryValueExW),
	E(RegGetValueW), E(RegSetValueExW), E(RegQueryInfoKeyW), E(RegEnumKeyExW), E(RegDeleteValueW), E(RegDeleteKeyW),
	E(RegDeleteKeyExW), E(RegCloseKey), E(ConvertStringSecurityDescriptorToSecurityDescriptorW), E(EventRegister),
	E(EventUnregister), E(EventWriteString), E(CoInitializeEx), E(CoUninitialize), E(CoCreateInstance), E(CoCreateGuid),
	E(StringFromGUID2), E(CLSIDFromString), E(PropVariantClear), E(SysAllocString), E(SysFreeString), E(SysStringLen),
	E(VarBstrCmp), E(VarUI4FromStr), E(LoadTypeLib), E(RegisterTypeLib), E(UnRegisterTypeLib), E(RtwqCreateAsyncResult),
	E(RtwqPutWorkItem),
};
static void *shim_by_name(const char *name)
{
	for (size_t i = 0; i < sizeof shims / sizeof *shims; i++) if (!strcmp(shims[i].name, name)) return shims[i].fn;
	return NULL;
}

/* Imports without a shim get one of these: log the name, return 0. */
#define NMISS 64
static const char *miss_name[NMISS];
static uint64_t miss_c(int i) { fprintf(stderr, "peload: unimplemented import %s called\n", i < NMISS && miss_name[i] ? miss_name[i] : "?"); return 0; }
#define MISS(i) static __attribute__((used)) uint64_t miss##i##_c(void) { return miss_c(i); } WINCB(miss##i);
#define M8(a) MISS(a##0) MISS(a##1) MISS(a##2) MISS(a##3) MISS(a##4) MISS(a##5) MISS(a##6) MISS(a##7)
M8(0) M8(1) M8(2) M8(3) M8(4) M8(5) M8(6) M8(7)
#define P8(a) (void *)miss##a##0, (void *)miss##a##1, (void *)miss##a##2, (void *)miss##a##3, (void *)miss##a##4, (void *)miss##a##5, (void *)miss##a##6, (void *)miss##a##7
static void *const miss_fn[NMISS] = { P8(0), P8(1), P8(2), P8(3), P8(4), P8(5), P8(6), P8(7) };

/* ------------------------------------------------------------------ privileged reads
 * The DLL reads CurrentEL (to decide whether it may read the ID registers itself), which traps
 * at EL0 on Linux. Emulate it as EL0 and continue, like a user-mode Windows process sees it. */
static struct sigaction old_ill;
static void on_sigill(int sig, siginfo_t *si, void *uc_)
{
	ucontext_t *uc = uc_; uint32_t insn = *(uint32_t *)uc->uc_mcontext.pc;
	if ((insn & 0xffffffe0) == 0xd5384240) {            /* mrs Xt, CurrentEL */
		int rt = insn & 31; if (rt != 31) uc->uc_mcontext.regs[rt] = 0;
		uc->uc_mcontext.pc += 4; return;
	}
	sigaction(SIGILL, &old_ill, NULL); (void)sig; (void)si;   /* not ours: default action */
}

/* ------------------------------------------------------------------ loader */
typedef BOOL (*DllMainFn)(void *, DWORD, void *);
typedef void (*TlsCbFn)(void *, DWORD, void *);
static void tls_callbacks(DWORD reason)
{
	for (uint64_t *cb = g_tls_cbs; cb && *cb; cb++) ((TlsCbFn)(uintptr_t)*cb)(g_base, reason, NULL);
}

void *pe_export(void *base, const char *name)
{
	NTH *nt = (NTH *)((uint8_t *)base + ((DOSH *)base)->e_lfanew);
	if (!nt->dir[0].VirtualAddress) return NULL;
	EXPD *ex = (EXPD *)((uint8_t *)base + nt->dir[0].VirtualAddress);
	uint32_t *names = (uint32_t *)((uint8_t *)base + ex->AddressOfNames);
	uint16_t *ords = (uint16_t *)((uint8_t *)base + ex->AddressOfNameOrdinals);
	uint32_t *funcs = (uint32_t *)((uint8_t *)base + ex->AddressOfFunctions);
	for (uint32_t i = 0; i < ex->NumberOfNames; i++)
		if (!strcmp((char *)base + names[i], name)) return (uint8_t *)base + funcs[ords[i]];
	return NULL;
}

void *pe_load(const char *path)
{
	if (getenv("PELOAD_DEBUG")) pe_debug = atoi(getenv("PELOAD_DEBUG"));
	struct sigaction sa = { 0 }; sa.sa_sigaction = on_sigill; sa.sa_flags = SA_SIGINFO; sigemptyset(&sa.sa_mask);
	sigaction(SIGILL, &sa, &old_ill);
	/* KUSER_SHARED_DATA: Windows maps it read-only at 0x7ffe0000; the code reads CPU feature
	 * flags from it (ProcessorFeatures[] at +0x274). */
	uint8_t *ksd = mmap((void *)0x7ffe0000, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (ksd != MAP_FAILED) {
		*(uint32_t *)(ksd + 0x26c) = 10;                 /* NtMajorVersion */
		uint8_t *pf = ksd + 0x274;
		pf[29] = 1; /* ARMv8 */ pf[30] = 1; /* crypto */ pf[31] = 1; /* CRC32 */ pf[34] = 1; /* LSE atomics */
		mprotect(ksd, 0x1000, PROT_READ);
	} else DBG("could not map KUSER_SHARED_DATA\n");
	int fd = open(path, O_RDONLY); if (fd < 0) { perror(path); return NULL; }
	struct stat st; fstat(fd, &st);
	uint8_t *f = mmap(NULL, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); close(fd);
	if (f == MAP_FAILED) return NULL;
	NTH *nt = (NTH *)(f + ((DOSH *)f)->e_lfanew);
	if (nt->Signature != 0x4550 || nt->Machine != 0xAA64 || nt->Magic != 0x20b) { fprintf(stderr, "peload: %s is not an ARM64 PE32+\n", path); return NULL; }
	size_t sz = nt->SizeOfImage;
	uint8_t *b = mmap((void *)nt->ImageBase, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
	if (b == MAP_FAILED) b = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (b == MAP_FAILED) return NULL;
	memcpy(b, f, nt->SizeOfHeaders);
	SECT *sec = (SECT *)((uint8_t *)&nt->Magic + nt->SizeOfOptionalHeader);
	for (int i = 0; i < nt->NumberOfSections; i++)
		if (sec[i].SizeOfRawData) memcpy(b + sec[i].VirtualAddress, f + sec[i].PointerToRawData, sec[i].SizeOfRawData < sec[i].VirtualSize || !sec[i].VirtualSize ? sec[i].SizeOfRawData : sec[i].VirtualSize);
	munmap(f, st.st_size);
	g_base = b; g_size = sz; g_nt = nt = (NTH *)(b + ((DOSH *)b)->e_lfanew);
	sec = (SECT *)((uint8_t *)&nt->Magic + nt->SizeOfOptionalHeader);

	/* relocations */
	int64_t delta = (int64_t)((uint64_t)b - nt->ImageBase);
	if (delta && nt->dir[5].VirtualAddress) {
		uint8_t *r = b + nt->dir[5].VirtualAddress, *end = r + nt->dir[5].Size;
		while (r < end) {
			uint32_t page = *(uint32_t *)r, bsz = *(uint32_t *)(r + 4); if (!bsz) break;
			for (uint16_t *e = (uint16_t *)(r + 8); (uint8_t *)e < r + bsz; e++) {
				int type = *e >> 12, off = *e & 0xfff;
				if (type == 10) *(uint64_t *)(b + page + off) += delta;
				else if (type != 0) { fprintf(stderr, "peload: relocation type %d not supported\n", type); return NULL; }
			}
			r += bsz;
		}
	}
	/* imports */
	int nmiss = 0;
	for (IMPD *d = (IMPD *)(b + nt->dir[1].VirtualAddress); d->Name; d++) {
		uint64_t *ilt = (uint64_t *)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
		uint64_t *iat = (uint64_t *)(b + d->FirstThunk);
		for (; *ilt; ilt++, iat++) {
			const char *name = (char *)b + (uint32_t)*ilt + 2;
			if (*ilt >> 63) {
				static const struct { int ord; const char *n; } oa[] = { { 2, "SysAllocString" }, { 6, "SysFreeString" },
					{ 7, "SysStringLen" }, { 161, "LoadTypeLib" }, { 163, "RegisterTypeLib" }, { 186, "UnRegisterTypeLib" },
					{ 277, "VarUI4FromStr" }, { 314, "VarBstrCmp" } };
				name = "(ordinal)";
				if (!strcasecmp((char *)b + d->Name, "OLEAUT32.dll"))
					for (size_t k = 0; k < sizeof oa / sizeof *oa; k++) if (oa[k].ord == (int)(*ilt & 0xffff)) name = oa[k].n;
			}
			void *fn = shim_by_name(name);
			if (!fn) {
				if (nmiss < NMISS) { miss_name[nmiss] = name; fn = miss_fn[nmiss++]; }
				DBG("no shim for %s!%s\n", (char *)b + d->Name, name);
			}
			*iat = (uint64_t)fn;
		}
	}
	/* protections */
	for (int i = 0; i < nt->NumberOfSections; i++) {
		uint32_t c = sec[i].Characteristics; int pr = PROT_READ;
		if (c & 0x20000000) pr |= PROT_EXEC; if (c & 0x80000000) pr |= PROT_WRITE;
		size_t vs = (sec[i].VirtualSize ? sec[i].VirtualSize : sec[i].SizeOfRawData);
		mprotect(b + sec[i].VirtualAddress, (vs + 4095) & ~4095UL, pr);
	}
	__builtin___clear_cache((char *)b, (char *)b + sz);
	/* PEB, TLS */
	*(uint64_t *)(g_peb + 0x30) = (uint64_t)0x50000;   /* ProcessHeap */
	static uint8_t params[0x400] __attribute__((aligned(16)));
	*(uint64_t *)(g_peb + 0x20) = (uint64_t)params;    /* ProcessParameters (all zero) */
	*(uint64_t *)(g_peb + 0x10) = (uint64_t)b;         /* ImageBaseAddress */
	{ size_t i = 0; for (; path[i] && i < 500; i++) g_modpath[i] = (unsigned char)path[i]; g_modpath[i] = 0; }
	if (nt->dir[9].VirtualAddress) {
		TLSD *t = (TLSD *)(b + nt->dir[9].VirtualAddress);
		g_tls_raw = t->EndRaw - t->StartRaw; g_tls_size = g_tls_raw + t->SizeOfZeroFill;
		g_tls_tmpl = (uint8_t *)(uintptr_t)t->StartRaw;
		*(uint32_t *)(uintptr_t)t->AddressOfIndex = 0;
		g_tls_cbs = (uint64_t *)(uintptr_t)t->AddressOfCallBacks;
	}
	tctx.attached = 1;                                 /* this thread gets PROCESS_ATTACH below */
	pe_enter();
	if (g_tls_cbs) WIN(tls_callbacks(1));
	if (nt->AddressOfEntryPoint) {
		BOOL ok = WIN(((DllMainFn)(b + nt->AddressOfEntryPoint))(b, 1, NULL));
		if (!ok) { fprintf(stderr, "peload: DllMain failed\n"); return NULL; }
	}
	DBG("loaded %s at %p (%d imports without a shim)\n", path, (void *)b, nmiss);
	return b;
}
