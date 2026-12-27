/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/kernel/include/thread.h.
 *
 * Reached from firmware/common/unicode.c. Upstream's version pulls in the
 * whole Rockbox scheduler (corelock, per-architecture asm/thread.h, the
 * thread entry table); rbcodec itself is single-threaded with
 * NUM_CORES == 1, and decoding runs on whatever task the firmware gives us.
 *
 * The one thing unicode.c needs is yield(), called at unicode.c:334 while
 * waiting for another task to finish loading a codepage table. CodecHost.c
 * defines it as a no-op.
 */
#ifndef THREAD_H
#define THREAD_H

void yield(void);

#endif /* THREAD_H */
