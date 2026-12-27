/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/kernel/include/mutex.h.
 *
 * Reached from firmware/common/unicode.c, where the only use is inside an
 * `#if 0` block (unicode.c:67-76 keeps the locked variant for reference and
 * compiles the no-op one). Upstream's version needs corelock.h and the
 * scheduler's blocking queues.
 *
 * The type and the three entry points are declared, not defined: warble
 * supplies no-op definitions and so does audio/CodecHost.c, because
 * core_alloc/buflib call them when a buflib move is in flight. rbcodec runs on
 * one task here, so no-ops are correct.
 */
#ifndef MUTEX_H
#define MUTEX_H

struct mutex;

void mutex_init(struct mutex *m);
void mutex_lock(struct mutex *m);
void mutex_unlock(struct mutex *m);

#endif /* MUTEX_H */
