/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/include/file_internal.h, which
 * firmware/common/pathfuncs.c includes.
 *
 * Upstream's version is the internal interface of Rockbox's own filesystem:
 * it pulls in mv.h, mutex.h, mrsw_lock.h, fs_attr.h, fat.h, dir.h and
 * dircache.h, i.e. the FAT driver. pathfuncs.c only needs it for the
 * multi-volume path syntax (<sd0>/...), and HAVE_MULTIVOLUME is not defined
 * for either of our builds - there is one filesystem.
 */
#ifndef _FILE_INTERNAL_H_
#define _FILE_INTERNAL_H_
#endif
