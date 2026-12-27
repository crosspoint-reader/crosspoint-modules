/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * The few apps/ helpers rbcodec calls.
 *
 * Rockbox's lib/rbcodec is almost self-contained, but a handful of metadata
 * parsers call small utilities that live in apps/. Reimplementing them here
 * keeps apps/ out of the vendored tree, which is the whole point of the
 * rbcodecconfig.h/rbcodecplatform.h contract.
 */

#include "rbcodecconfig.h"
#include "rbcodecplatform.h"

#include "misc.h"

/* Called by metadata/id3tags.c:320 (picture MIME type) and :482 (RVA2
   channel name). Behaviour is upstream's apps/misc.c:1661-1673: return the
   index of `option` in the NULL-terminated `oplist`, or -1. */
int string_option(const char *option, const char *const oplist[],
                  bool ignore_case)
{
    int (*cmp_fn)(const char *, const char *) =
        ignore_case ? strcasecmp : strcmp;

    for (int i = 0; oplist[i] != NULL; i++) {
        if (cmp_fn(oplist[i], option) == 0)
            return i;
    }

    return -1;
}
