/*
HALO_DC_PREFIX.H

Force-included ahead of every translation unit of the Dreamcast build
(sh-elf-gcc -include), in place of OpenCE's halo_linux_prefix.h. It
reproduces the MSVC/XDK environment the game's sources assume.

OpenCE compiles with clang, whose -fms-extensions accepts MSVC's keywords
(__stdcall, __int64, __declspec). GCC's -fms-extensions covers only
anonymous structure members, so this header spells the rest as macros.
*/

#ifndef __HALO_DC_PREFIX_H
#define __HALO_DC_PREFIX_H

#if !defined(__sh__) || !defined(__LITTLE_ENDIAN__)
#error the Dreamcast build targets the little-endian SH-4
#endif

/* GCC's <stddef.h> declares wchar_t only while _WCHAR_T_DEFINED (below) is
unset, so it comes first */
#include <stddef.h>

/* ---------- XDK architecture selection (MSVC predefines these)

The XDK stand-ins choose their x86 declarations with these; none of them
generates x86 code. */

#define _X86_ 1
#define _M_IX86 600
#define _STDCALL_SUPPORTED 1
#define _INTEGRAL_MAX_BITS 64
#define _WCHAR_T_DEFINED
#define _USE_MATH_DEFINES
#define __export

/* ---------- MSVC keywords

The SH-4 has one calling convention, so the x86 ones are no-ops. */

#define __stdcall
#define _stdcall
#define __cdecl
#define _cdecl
#define __fastcall
#define _fastcall
#define __int64 long long
#define __int32 int
#define __int16 short
#define __int8 char

#define __declspec(x) __halo_dc_declspec_##x
#define __halo_dc_declspec_dllexport
#define __halo_dc_declspec_dllimport
#define __halo_dc_declspec_selectany __attribute__((weak))
#define __halo_dc_declspec_noreturn __attribute__((noreturn))
#define __halo_dc_declspec_naked __attribute__((naked))
#define __halo_dc_declspec_novtable
#define __halo_dc_declspec_align(n) __attribute__((aligned(n)))

/* ---------- MSVC inline semantics

MSVC gives a C `__inline` function with external linkage COMDAT linkage.
OpenCE makes `__inline` static, which GCC rejects wherever a header already
says `static __inline` (the XDK's D3DINLINE, newlib's stdio.h). Here
`__inline` keeps its GNU89 meaning instead: each unit emits an external
copy, the link keeps the first (--allow-multiple-definition) and drops the
others (--gc-sections), as MSVC folds COMDATs. dreamcast/build.py */

#define _inline __inline__
#define __forceinline __inline__ __attribute__((always_inline))

#define DECLSPEC_SELECTANY __attribute__((weak))

/* ---------- MSVC intrinsics */

#define _InterlockedCompareExchange halo_linux_InterlockedCompareExchange
#define _InterlockedDecrement halo_linux_InterlockedDecrement
#define _InterlockedExchange halo_linux_InterlockedExchange
#define _InterlockedExchangeAdd halo_linux_InterlockedExchangeAdd
#define _InterlockedIncrement halo_linux_InterlockedIncrement

/* ---------- structured exception handling: the guarded block always runs */

#define __try if (1)
#define __except(filter) else if (0)
#define __finally
#define __leave

/* ---------- session limits and capacities (OpenCE's, for now) */

#include "halo_port_limits.h"

#ifndef HALO_LINUX_PLATFORM_LAYER
#define FD_SETSIZE HALO_PORT_FD_SETSIZE
#endif

#ifndef HALO_LINUX_PLATFORM_LAYER
#include "halo_linux_winsock_names.h"
#include "halo_linux_source_fixups.h"
#endif

#endif /* __HALO_DC_PREFIX_H */
