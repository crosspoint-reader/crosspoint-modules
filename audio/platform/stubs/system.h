/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/system.h.
 *
 * Upstream's system.h is half generic macros and half target plumbing:
 * interrupt levels, CPU frequency boost, cache maintenance, per-CPU
 * find_first_set_bit. Only the generic half is wanted here, and it lives in
 * rbcodecplatform.h alongside the rest of the port's contract, so that
 * rbcodec files which include only rbcodecconfig.h get it too.
 *
 * Reached from firmware/common/pathfuncs.c, firmware/common/unicode.c,
 * firmware/core_alloc.c and firmware/include/buflib_mempool.h.
 */
#ifndef SYSTEM_H
#define SYSTEM_H
#include "rbcodecconfig.h"
#include "rbcodecplatform.h"
/* upstream system.h includes this too, and firmware/common/unicode.c relies
   on it for FORCE_INLINE */
#include "gcc_extensions.h"
#endif
