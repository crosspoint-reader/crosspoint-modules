/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/logf.h (warble's -DLOGF_H equivalent).
 *
 * 19 vendored files include logf.h. Upstream's version routes logf() to a
 * circular in-RAM log buffer in a ROCKBOX_HAS_LOGF build and to DEBUGF
 * otherwise, then silences it entirely unless the including file defined
 * LOGF_ENABLE. We do not define ROCKBOX_HAS_LOGF, so only the second half
 * applies; it is reproduced here, including the include of debug.h that
 * several metadata parsers rely on for DEBUGF.
 */
#ifndef LOGF_H
#define LOGF_H

#include "gcc_extensions.h"
#include "debug.h"

#define logf(f, args...) DEBUGF(f "\n", ##args)

#endif /* LOGF_H */

/* Outside the guard, exactly as upstream: a file that did not ask for
   LOGF_ENABLE gets no logf() output even if it included logf.h earlier. */
#ifndef LOGF_ENABLE
#undef logf
#define logf(...) do { } while (0)
#endif
