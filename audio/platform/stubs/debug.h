/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/debug.h (warble's -DDEBUG_H equivalent).
 *
 * DEBUGF is the one thing the vendored subset uses. Route it to the port's
 * debugf(), which logs to the firmware. When CROSSROCK_DEBUGF is not defined it compiles away
 * but still type-checks its arguments.
 */
#ifndef DEBUG_H
#define DEBUG_H

#include "rbcodecplatform.h"

#ifdef CROSSROCK_DEBUGF
#define DEBUGF  debugf
#define LDEBUGF debugf
#else
#define DEBUGF(...)  do { if (0) { (void)sizeof((char)0, __VA_ARGS__); } } while (0)
#define LDEBUGF(...) do { if (0) { (void)sizeof((char)0, __VA_ARGS__); } } while (0)
#endif

#endif /* DEBUG_H */
