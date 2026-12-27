/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/config.h.
 *
 * 229 of the vendored files do `#include "config.h"` expecting Rockbox's
 * generated per-target configuration. We are not a Rockbox target, so this
 * forwards to the port's own configuration instead. Everything those files
 * actually test (CONFIG_PLATFORM, CONFIG_CPU, MEMORYSIZE, HAVE_*, ROCKBOX)
 * is defined there.
 *
 * Note: libopus/config.h shadows this one for files under libopus/, because
 * `#include "config.h"` searches the including file's own directory first.
 * That is upstream's arrangement and it still works - libopus/config.h
 * includes rbcodecconfig.h itself.
 */
#ifndef CROSSROCK_CONFIG_H_SHIM
#define CROSSROCK_CONFIG_H_SHIM
#include "rbcodecconfig.h"
#endif
