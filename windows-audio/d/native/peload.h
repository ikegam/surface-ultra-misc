/* peload: a tiny loader for ARM64 Windows DLLs on ARM64 Linux (no Wine).
 * Everything that calls into, or is called from, Windows code must be built with -ffixed-x18. */
#pragma once
#include <stdint.h>
#include <stddef.h>

typedef uint16_t WCHAR16;

/* Load a DLL: map, relocate, resolve imports against the built-in shims, set up TLS and run
 * its entry point (DLL_PROCESS_ATTACH). Returns the image base or NULL. */
void *pe_load(const char *path);
/* Exported symbol by name. */
void *pe_export(void *base, const char *name);
/* Make sure this thread has a TEB and point x18 at it. Call right before every call into
 * Windows code (the WIN() macro does it). */
void pe_enter(void);
extern int pe_debug;

#define WIN(expr) ({ pe_enter(); (expr); })

/* Trampoline for a Linux function that Windows code calls (shims, COM vtables): saves x18
 * (reserved for the TEB on Windows, a scratch register on Linux) around the C body. Stack
 * arguments (more than 8 integer args) are not forwarded. */
#define WINCB(name)                                                                            \
	extern void name(void);                                                                    \
	__asm__(".text\n.p2align 2\n.globl " #name "\n.type " #name ",%function\n" #name ":\n"    \
		"stp x18, x30, [sp, #-16]!\nbl " #name "_c\nldp x18, x30, [sp], #16\nret\n")
