/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * A virtual file descriptor for rbcodec's metadata parsers.
 *
 * lib/rbcodec/metadata takes an `int fd` and calls read() and lseek() on it
 * directly (193 lseek and 135 read call sites across the 38 parsers). A module
 * has a CpmSource and no descriptors, so the metadata group is compiled with
 * this header -include'd: the three calls are redirected to CodecHost.c.
 *
 * The system declarations are pulled in first, so the macros below take the
 * names only after <unistd.h> has used them.
 *
 * Not applied to the codec group: codecs reach the file through ci-> only.
 */

#ifndef CROSSROCK_VFS_H
#define CROSSROCK_VFS_H

#include <sys/types.h>
#include <unistd.h>

/* The only descriptor there is. The parsers never compare it
   against anything, they only pass it back. */
#define CROSSROCK_VFS_FD 0x43520001

#ifdef __cplusplus
extern "C" {
#endif

ssize_t crossrock_vfs_read(int fd, void *buf, size_t count);
off_t crossrock_vfs_lseek(int fd, off_t offset, int whence);
int crossrock_vfs_close(int fd);

#ifdef __cplusplus
}
#endif

#define read crossrock_vfs_read
#define lseek crossrock_vfs_lseek
#define close crossrock_vfs_close

#endif /* CROSSROCK_VFS_H */
