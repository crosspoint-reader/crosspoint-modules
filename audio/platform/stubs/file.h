/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/include/file.h; this is exactly what warble's
 * -D_FILE_H_ plus lib/rbcodec/test/file.h achieve.
 *
 * Upstream's file.h redirects open/read/lseek through Rockbox's own
 * filesystem layer. We use the C library's, so all that is needed is the
 * declarations and the port's ffilesize().
 */
#ifndef _FILE_H_
#define _FILE_H_

#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>

off_t ffilesize(int fd);

#endif /* _FILE_H_ */
