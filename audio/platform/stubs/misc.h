/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for apps/misc.h, which metadata/id3tags.c includes.
 *
 * Upstream's misc.h is the application's grab-bag: time formatting, the
 * shutdown path, playlist helpers. id3tags.c takes two things from it: the
 * byte-order-mark constants (apps/misc.h:134-136) and string_option()
 * (apps/misc.h:146), which the port implements in apps_glue.c.
 */
#ifndef MISC_H
#define MISC_H

#define BOM_UTF_16_LE   "\xff\xfe"
#define BOM_UTF_16_BE   "\xfe\xff"
#define BOM_UTF_16_SIZE 2

int string_option(const char *option, const char *const oplist[],
                  bool ignore_case);

#endif /* MISC_H */
