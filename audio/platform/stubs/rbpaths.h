/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/rbpaths.h, which firmware/common/unicode.c
 * includes for CODEPAGE_DIR.
 *
 * Upstream's version needs the build system's generated autoconf.h. The only
 * name unicode.c takes from it is the directory holding the loadable
 * codepage tables (unicode.c:214), used when converting text in a legacy
 * 8-bit or multibyte codepage. rbcodec itself only ever asks for UTF-8 and
 * UTF-16, so no table is ever loaded; the path is defined so the code
 * compiles and fails to open a file if it ever is.
 */
#ifndef __RBPATHS_H__
#define __RBPATHS_H__

#define CODEPAGE_DIR "/.rockbox/codepages"

#endif
