/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * rbcodec build configuration.
 *
 * This is the file the rbcodec porting contract calls "rbcodecconfig.h".
 * Upstream ships two templates for it:
 *   lib/rbcodec/rbcodecconfig-example.h  (what warble uses)
 *   lib/rbcodec/test/rbcodecconfig.h
 * Everything below either comes from those or is a decision recorded in
 * rbcodec/PROVENANCE.md. It is the same for the host and for the devices, so
 * a host decode is evidence about the device decode.
 */

#ifndef RBCODECCONFIG_H_INCLUDED
#define RBCODECCONFIG_H_INCLUDED

/* Marks this as the CrossPoint port rather than a Rockbox build. Vendored
 * files test it where they had to be changed; see PROVENANCE.md. */
#define CROSSROCK 1

/* ---------------------------------------------------------------- target */

/* Rockbox splits targets into "native" (it owns the whole machine, codecs are
 * loadable binaries with their own IRAM copy) and "hosted" (it is a process
 * or a library inside something else). A module is like the hosted case: the
 * firmware's loader prepares the image, so codec_crt0.c's work must not run. */
#define PLATFORM_NATIVE   1
#define PLATFORM_HOSTED   2
#define PLATFORM_ANDROID  4
#define CONFIG_PLATFORM   PLATFORM_HOSTED

/* Rockbox keys per-CPU code off CONFIG_CPU being equal to one of a list of
 * named constants. Neither of our CPUs is in that list, so give it a value no
 * upstream constant can collide with; every `#if CONFIG_CPU == FOO` then
 * takes its generic branch. */
#define CPU_CROSSROCK     0x4352
#define CONFIG_CPU        CPU_CROSSROCK

/* Deliberately NOT defined:
 *   CPU_ARM, CPU_COLDFIRE, ARM_ARCH  - select assembly we did not vendor
 *   HAVE_BIGENDIAN                   - all targets are little endian
 *   SIMULATOR                        - selects Rockbox's UI simulator
 *   HAVE_RECORDING                   - decode only, and it would pull in
 *                                      enc_base.h and the encoder half of
 *                                      struct codec_api
 *   HAVE_FPU                         - in the vendored subset this only
 *                                      selects metadata/vtx.c (ZX Spectrum
 *                                      AY tunes), which we do not build. The
 *                                      codecs are all fixed point.
 *   HAVE_CODEC_BUFFERING             - Rockbox's codec-from-RAM loader
 */

/* Not defined here on purpose: HAVE_FAST_UNALIGNED looks like a Rockbox
 * configuration macro but is not one - firmware/export/config.h never mentions
 * it. It belongs to the vendored ffmpeg headers, which hardcode it to 0
 * (codecs/lib/ffmpeg_intreadwrite.h:137, ffmpeg_put_bits.h:35). Defining it
 * here only produced a redefinition warning and changed nothing.
 */

/* Flags that firmware/export/config.h would normally supply, and that the
 * codec sources test. */
#define ROCKBOX 1
#define HAVE_STRLCPY 1

/* Rockbox's Unicode code point type, from firmware/export/config.h:1615-1624.
 * It is a macro there, not a typedef, and both widths exist: the 16-bit one is
 * for 2 MB targets. We have the RAM for the full range, so take the 32-bit
 * form - audiobook metadata contains emoji and CJK extension characters that
 * do not fit in 16 bits. */
#define UNICODE32
#define ucschar_t unsigned int

/* ---------------------------------------------------------------- memory */

/* MEMORYSIZE is in megabytes and is upstream's single knob for "how much RAM
 * may metadata and the DSP spend". metadata.h:181-190 uses it to size the
 * ID3v2 scratch buffer:
 *
 *      >8  -> ID3V2_BUF_SIZE 1800, ID3V2_MAX_ITEM_SIZE 500
 *      >2  -> ID3V2_BUF_SIZE  900, ID3V2_MAX_ITEM_SIZE 240
 *     else -> ID3V2_BUF_SIZE  300, ID3V2_MAX_ITEM_SIZE  90
 *
 * 16 picks the top branch. The buffer it selects is the one audiobooks need: a 90- or
 * 240-byte item limit truncates long chapter titles and series names, and the
 * buffer holds every parsed ID3v2 string for the track at once. 1800 bytes of
 * PSRAM per open track is not a figure worth economising on here.
 *
 * It also keeps codecs/SOURCES' `#if MEMORYSIZE > 2` guards on the same side
 * for both builds. */
#define MEMORYSIZE 16

/* Size of the buflib pool behind core_alloc(). Upstream derives it from
 * MEMORYSIZE (firmware/core_alloc.c:51), which would be a 15 MB .bss array
 * here; that is right for Rockbox, where the same pool holds the whole
 * playback ring buffer, and wrong here, because the player owns the audio
 * buffering.
 *
 * Everything in the vendored subset that calls core_alloc:
 *   dsp/pbe.c:51         PBE_BUFSIZE
 *   dsp/surround.c:68    SURROUND_BUFSIZE
 *   dsp/compressor.c:156 int32_t[2][MAX_DLY] look-ahead delay
 *   dsp/crossfeed.c:71   delay line, sized from DSP_OUT_MAX_HZ
 *   firmware/common/unicode.c:181  one codepage table, when a legacy
 *                                  codepage is requested (never, here)
 * All of them together are well under 128 KB at a 48 kHz output rate. 256 KB
 * leaves headroom for buflib's own bookkeeping and for a second dsp instance
 * (CODEC_IDX_VOICE) if one is ever wanted.
 *
 * Note this is independent of MEMORYSIZE on purpose: metadata.h
 * sizes its buffers off MEMORYSIZE. */
#define CROSSROCK_CORE_POOL_SIZE (256 * 1024)

/* ------------------------------------------------------------------- DSP */

#define NUM_CORES 1

/* Pitch-preserving time stretch: this is the audiobook speed control, and it
 * is the reason rbcodec/dsp is vendored at all. Selects dsp/tdspeed.c, which
 * needs tdspeed_alloc_buffers() from rbcodecplatform.h. */
#define HAVE_PITCHCONTROL

/* Software bass/treble. Selects dsp/tone_controls.c. */
#define HAVE_SW_TONE_CONTROLS

/* Embedded cover art: metadata/mp4.c, metadata/id3tags.c and metadata/vorbis.c
 * record the offset and length of a picture frame instead of skipping it.
 * Costs 3 fields in struct mp3entry and no decode-path work. */
#define HAVE_ALBUMART

/* Output sample rates the DSP may be asked for. dsp_sample_io.c:100-101
 * clamps DSP_SET_OUT_FREQUENCY into [MIN,MAX] and defaults to DEFAULT;
 * crossfeed.c:71 sizes its delay line off MAX.
 *
 * Upstream's example pins all three to 44100 because warble has no way to ask
 * for anything else. 44100 stays the default, but up to 48000 is allowed so
 * a caller can decode 48 kHz Opus or FLAC with the resampler bypassed, and
 * down to 8000 so low-rate spoken-word content needs no upsampling either.
 * Widening MAX to 48000 grows the crossfeed delay line proportionally; that
 * buffer is allocated, not static. */
#define DSP_OUT_MIN_HZ      8000
#define DSP_OUT_DEFAULT_HZ 44100
#define DSP_OUT_MAX_HZ     48000

/* ---------------------------------------------------------------- C types */

#ifndef __ASSEMBLER__

/* {,u}int{8,16,32,64}_t, {,U}INT{8,16,32,64}_{MIN,MAX}, intptr_t, uintptr_t */
#include <inttypes.h>

/* bool, true, false */
#include <stdbool.h>

/* NULL, offsetof, size_t */
#include <stddef.h>

/* ssize_t, off_t, open, close, read, lseek, SEEK_SET, SEEK_CUR, SEEK_END */
#include <unistd.h>

/* {UCHAR,USHRT,UINT,ULONG,SCHAR,SHRT,INT,LONG}_{MIN,MAX} */
#include <limits.h>

/* Upstream's note on this, kept because the reason still holds: rbcodec has
 * fixed-size `char buf[MAX_PATH]` members in struct mp3entry, so MAX_PATH is
 * an ABI constant here and not a filesystem limit. 260 is what Rockbox uses.
 * PATH_MAX would be 4096 on Linux and would bloat struct mp3entry. */
#define MAX_PATH 260

/* Upstream's warble reaches Rockbox's system.h from here (see
 * lib/rbcodec/test/rbcodecconfig.h), which is where rbcodec files that
 * include only rbcodecconfig.h pick up INIT_ATTR, ICODE_ATTR, MEM_ALIGN_* and
 * friends. Our equivalents live in rbcodecplatform.h, so include it for the
 * same reason. lib/rbcodec/platform.h includes both, in this order, so the
 * include guards make that a no-op. */
#include "rbcodecplatform.h"

#endif /* __ASSEMBLER__ */

#endif /* RBCODECCONFIG_H_INCLUDED */
