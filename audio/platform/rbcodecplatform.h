/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * rbcodec platform services.
 *
 * The other half of the rbcodec porting contract. rbcodecconfig.h says what
 * to build; this says what the host C library and the porter supply.
 * Modelled on lib/rbcodec/rbcodecplatform-unix.h (which warble uses verbatim)
 * and lib/rbcodec/test/rbcodecplatform.h.
 */

#ifndef RBCODECPLATFORM_H_INCLUDED
#define RBCODECPLATFORM_H_INCLUDED

/* assert */
#include <assert.h>

/* O_RDONLY, O_WRONLY, O_CREAT, O_APPEND */
#include <fcntl.h>

/* isdigit, islower, isprint, isspace, toupper */
#include <ctype.h>

/* memchr, memcmp, memcpy, memmove, memset, strcat, strchr, strcmp, strcpy,
 * strlen, strncmp, strrchr */
#include <string.h>

/* strcasecmp */
#include <strings.h>

/* abs, atoi, strtol, strtoul, labs, rand, malloc, free */
#include <stdlib.h>

/* snprintf, vsnprintf */
#include <stdio.h>

/* va_list */
#include <stdarg.h>

/* {,u}int{8,16,32,64}_t (rbcodecplatform.h can be reached before
   rbcodecconfig.h through the stub headers) */
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include <sys/types.h>

/* ------------------------------------------------------ C library gaps */

#include <string.h>

/* mempcpy() is a glibc extension that newlib does not have. Vendored
 * string-extra.h:33-34 falls back to __builtin_mempcpy, which on a target
 * whose libc lacks the function simply emits a call to it and fails at link
 * time. Defining the name here wins, because that header guards on #ifndef.
 *
 * Defined before any vendored header is reachable, so the guard sees it. */
#ifndef mempcpy
static inline void *crossrock_mempcpy(void *dst, const void *src, size_t n) {
  return (char *)memcpy(dst, src, n) + n;
}
#define mempcpy crossrock_mempcpy
#endif

/* ---------------------------------------------------------- byte order */

/* glibc puts these in <endian.h>; newlib (esp-idf) puts them in
 * <machine/endian.h> and has no <endian.h> of its own. */
#if defined(__has_include)
#  if __has_include(<endian.h>)
#    include <endian.h>
#  else
#    include <machine/endian.h>
#  endif
#else
#  include <endian.h>
#endif
/* <byteswap.h> is a glibc extension. newlib (esp-idf) has no such header and
 * no top-level <endian.h> either, so guard it the same way as the include
 * above and fall back to the compiler builtins, which both toolchains have. */
#if defined(__has_include)
#  if __has_include(<byteswap.h>)
#    include <byteswap.h>
#  else
#    define bswap_16(x) __builtin_bswap16(x)
#    define bswap_32(x) __builtin_bswap32(x)
#    define bswap_64(x) __builtin_bswap64(x)
#  endif
#else
#  include <byteswap.h>
#endif

/* The {be,le}{16,32,64}toh family too. glibc puts it in <endian.h>; newlib
 * has it in <sys/endian.h>, which <machine/endian.h> does not pull in. Derive
 * it from BYTE_ORDER, which <machine/endian.h> has defined by now. */
#if !defined(be16toh) && defined(BYTE_ORDER) && defined(LITTLE_ENDIAN)
#  if BYTE_ORDER == LITTLE_ENDIAN
#    define be16toh(x) bswap_16(x)
#    define be32toh(x) bswap_32(x)
#    define be64toh(x) bswap_64(x)
#    define le16toh(x) (x)
#    define le32toh(x) (x)
#    define le64toh(x) (x)
#    define htobe16(x) bswap_16(x)
#    define htobe32(x) bswap_32(x)
#    define htobe64(x) bswap_64(x)
#    define htole16(x) (x)
#    define htole32(x) (x)
#    define htole64(x) (x)
#  else
#    define be16toh(x) (x)
#    define be32toh(x) (x)
#    define be64toh(x) (x)
#    define le16toh(x) bswap_16(x)
#    define le32toh(x) bswap_32(x)
#    define le64toh(x) bswap_64(x)
#    define htobe16(x) (x)
#    define htobe32(x) (x)
#    define htobe64(x) (x)
#    define htole16(x) bswap_16(x)
#    define htole32(x) bswap_32(x)
#    define htole64(x) bswap_64(x)
#  endif
#endif

#ifndef swap16
#define swap16(x) bswap_16(x)
#endif
#ifndef swap32
#define swap32(x) bswap_32(x)
#endif

/* Rockbox spells the host<->fixed-order helpers {be,le}toh{16,32}; the C
 * library spells them {be,le}{16,32}toh. */
#ifndef betoh16
#define betoh16 be16toh
#endif
#ifndef betoh32
#define betoh32 be32toh
#endif
#ifndef letoh16
#define letoh16 le16toh
#endif
#ifndef letoh32
#define letoh32 le32toh
#endif

#if BYTE_ORDER == LITTLE_ENDIAN
#define ROCKBOX_LITTLE_ENDIAN 1
#else
#define ROCKBOX_BIG_ENDIAN 1
#endif

/* ------------------------------------------------------- IRAM placement */

/* Rockbox puts a codec's hot code and state in on-chip SRAM through these
 * attributes. A module is one image in PSRAM, so they are empty.
 *
 * MEM_ALIGN_ATTR/MEM_ALIGN_SIZE are different: they are a correctness
 * requirement for the codec bump allocator, not an optimisation, so they are
 * set properly below. */

/* All no-ops, as described above. Upstream's warble gets these from
 * firmware/export/system.h, which its rbcodecconfig.h includes; rbcodec files
 * that include only rbcodecconfig.h (dsp/channel_mode.c, for one) need them
 * before lib/rbcodec/platform.h would have supplied them. */
#define ICODE_ATTR
#define IBSS_ATTR
#define ICONST_ATTR
#define IDATA_ATTR
#define INIT_ATTR
#define INITDATA_ATTR

/* What Rockbox uses on targets with a cache. */
#define MEM_ALIGN_SIZE 32
#define MEM_ALIGN_ATTR __attribute__((aligned(MEM_ALIGN_SIZE)))
#define CACHEALIGN_ATTR MEM_ALIGN_ATTR

/* ------------------------------------------------- generic system macros */

/* The handful of macros the vendored subset takes from
 * firmware/export/system.h, which we do not vendor because the rest of it is
 * target plumbing (interrupt levels, CPU boost, cache maintenance). These are
 * reproduced from system.h lines 86-135, 227-240 and 310-313 so the
 * semantics - typeof-preserving ALIGN_*, in particular - are identical.
 * Measured need: BIT_N x23, ALIGN_UP x3, ALIGN_DOWN x2, IS_ALIGNED x2,
 * ALIGN_BUFFER x1, MASK_N x1, MEM_ALIGN_UP x1. */

#ifndef MIN
#define MIN(a, b) (((a)<(b))?(a):(b))
#endif
#ifndef MAX
#define MAX(a, b) (((a)>(b))?(a):(b))
#endif
#ifndef ARRAYLEN
#define ARRAYLEN(a) (sizeof(a)/sizeof((a)[0]))
#endif

#define P2_M1(p2)  ((1 << (p2))-1)
#define ALIGN_DOWN_P2(n, p2) ((n) & ~P2_M1(p2))
#define ALIGN_UP_P2(n, p2)   ALIGN_DOWN_P2((n) + P2_M1(p2),p2)

#define ALIGN_DOWN(n, a)     ((typeof(n))((uintptr_t)(n)/(a)*(a)))
#define ALIGN_UP(n, a)       ALIGN_DOWN((n)+((a)-1),a)

#define ALIGN_BUFFER(ptr, size, align) \
({                                           \
    size_t    __sz = (size);                 \
    size_t   __ali = (align);                \
    uintptr_t __a1 = (uintptr_t)(ptr);       \
    uintptr_t __a2 = __a1 + __sz;            \
    __a1 = ALIGN_UP(__a1, __ali);            \
    __a2 = ALIGN_DOWN(__a2, __ali);          \
    (ptr)  = (typeof (ptr))__a1;             \
    (size) = __a2 > __a1 ?  __a2 - __a1 : 0; \
})

#define IS_ALIGNED(x, a) (((x) & ((typeof(x))(a) - 1)) == 0)

#define SKIPBYTES(p, count) ((typeof (p))((char *)(p) + (count)))

#ifndef alignof
#define alignof __alignof__
#endif

#ifndef BIT_N
#define BIT_N(n) (1U << (n))
#endif
#ifndef MASK_N
#define MASK_N(type, n, shift) \
    ((type)((((type)1 << (n)) - (type)1) << (shift)))
#endif

#define MEM_ALIGN_UP(x) \
    ((typeof (x))ALIGN_UP((uintptr_t)(x), MEM_ALIGN_SIZE))
#define MEM_ALIGN_DOWN(x) \
    ((typeof (x))ALIGN_DOWN((uintptr_t)(x), MEM_ALIGN_SIZE))

/* --------------------------------------------------------------- stdio */

/* Rockbox's filesize(int fd). Supplied by the port because rbcodec must not
 * assume a particular filesystem layer. */
off_t ffilesize(int fd);

/* ------------------------------------------------------- diagnostics */

void debugf(const char *fmt, ...);
void panicf(const char *fmt, ...);

/* ------------------------------------------------------ bit operations */

int find_first_set_bit(uint32_t value);

/* ------------------------------------------- tdspeed working buffers */

/* dsp/tdspeed.c:558 calls this from DSP_PROC_INIT and tdspeed_free_buffers()
 * from DSP_PROC_CLOSE: about 57 KB at 44.1 kHz. */

static inline bool tdspeed_alloc_buffers(int32_t **buffers,
                                         const int *buf_s, int nbuf)
{
    int i;
    for (i = 0; i < nbuf; i++)
    {
        buffers[i] = malloc(buf_s[i]);
        if (!buffers[i])
            return false;
    }
    return true;
}

static inline void tdspeed_free_buffers(int32_t **buffers, int nbuf)
{
    int i;
    for (i = 0; i < nbuf; i++)
    {
        free(buffers[i]);
        buffers[i] = NULL;
    }
}

#endif /* RBCODECPLATFORM_H_INCLUDED */
