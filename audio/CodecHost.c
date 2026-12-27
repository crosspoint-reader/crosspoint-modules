/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * See CodecHost.h. The three things a player needs and warble.c does not have:
 *
 *   - ci->pcmbuf_insert offers the audio to the player and waits when it takes
 *     no more, instead of writing a file to completion
 *   - storage is a CpmSource, also for the metadata parsers, which reach it
 *     through the virtual descriptor at the bottom of this file
 *   - two mp3entry slots, so a file that is not playing can be named
 */

#define _DEFAULT_SOURCE

#include "CodecHost.h"

#ifdef read
#error "CodecHost.c defines the virtual descriptor, do not compile it with Vfs.h"
#endif

/* Equal to CROSSROCK_VFS_FD in Vfs.h, which this file cannot include because
   that header takes the names read/lseek/close. */
#define CROSSROCK_VFS_FD_VALUE 0x43520001

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "codecs.h"
#include "core_alloc.h"
#include "dsp_core.h"
#include "dsp_misc.h"
#include "metadata.h"
#include "mutex.h"
#include "platform.h"
#include "tdspeed.h"
#include "thread.h"

/* ====================== services the port must export ==================== */

static void log_text(const char *fmt, va_list ap) {
  char message[128];
  vsnprintf(message, sizeof(message), fmt, ap);
  audio_log(message);
}

void debugf(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  log_text(fmt, ap);
  va_end(ap);
}

void panicf(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  log_text(fmt, ap);
  va_end(ap);
  audio_fail(CPM_DAMAGED, "codec panic");
}

int find_first_set_bit(uint32_t value) { return value ? __builtin_ctz(value) : 32; }

/* Calls into a module never overlap, so the locks are free. */
void mutex_init(struct mutex *m) { (void)m; }
void mutex_lock(struct mutex *m) { (void)m; }
void mutex_unlock(struct mutex *m) { (void)m; }
void yield(void) {}

/* ================================= state ================================= */

/* Arena for codec_malloc(). codeclib.c:60-73 is a bump pointer that never
   frees; codec_init() resets it to the start of whatever this returns. Sized
   off the largest consumer in the set: libfaad's decoder state plus SBR/PS
   (~500 KB for 2-channel HE-AAC) and libtremor's TLSF pool. */
#define CODEC_ARENA_SIZE (1u << 20)

/* One dsp_process() batch. The chain always emits interleaved stereo int16,
   and dsp_process() is called in a loop until the source block is drained,
   so this bounds a batch rather than a frame. 2048 frames = 8 KB. */
#define DSP_BATCH_FRAMES 2048

/* Packet formats never ask for more than this in one request_buffer(); see
   warble.c:527-534. No format the engine decodes is atomic. */
#define REQUEST_BUF_SIZE (32 * 1024)

/* The codec front end this module is built with. Rockbox gives each codec a
   binary of its own too, so the names need no change. */
struct codec_api *ci;
enum codec_status codec_main(enum codec_entry_call_reason reason);
enum codec_status codec_run(void);

static struct codec_api codec_api;
static const CpmPcmSink *sink;

static unsigned char *codec_arena;
static int16_t dsp_batch[2 * DSP_BATCH_FRAMES];
static unsigned char request_buf[REQUEST_BUF_SIZE];

struct audio_file {
  CpmSource source;
  uint32_t pos;
  bool failed; /* a read error, which the codecs see as the end of the file */
  bool valid;
  struct mp3entry entry;
};
static struct audio_file files[2];
static struct audio_file *current = &files[AUDIO_TRACK];
static struct audio_file *const track = &files[AUDIO_TRACK];

static long codec_action = CODEC_ACTION_NULL;
static intptr_t codec_action_param;
static bool halt_requested;
static bool seek_pending; /* requested, not yet confirmed: drop the output */
static bool seek_done;

static uint32_t elapsed_ms;
static uint32_t dsp_out_rate = 44100;
static uint8_t source_channels;
static bool loaded;

/* --------------------------------- io ----------------------------------- */

void audio_use(enum audio_slot slot) { current = &files[slot]; }

static int io_read(void *dst, size_t len) {
  audio_poll();
  const CpmSource *source = &current->source;
  uint8_t *out = dst;
  size_t done = 0;
  if (current->pos >= source->size) return 0;
  if (len > source->size - current->pos) len = source->size - current->pos;
  while (done < len) {
    int32_t got = source->readAt(source->ctx, current->pos, out + done, (uint32_t)(len - done));
    if (got <= 0) {
      current->failed = true; /* there is more according to the size */
      return done ? (int)done : -1;
    }
    done += (size_t)got;
    current->pos += (uint32_t)got;
  }
  return (int)done;
}

/* Like lseek(): a position past the end is valid, reads there return 0. */
static void io_seek(uint32_t off) { current->pos = off; }

off_t ffilesize(int fd) {
  (void)fd;
  return (off_t)current->source.size;
}

/* --------------------------------- ci ----------------------------------- */

static void *ci_codec_get_buffer(size_t *size) {
  unsigned char *arena = codec_arena;
  *size = CODEC_ARENA_SIZE;
  ALIGN_BUFFER(arena, *size, MEM_ALIGN_SIZE);
  return arena;
}

/* Offers one dsp output batch to the player and waits while it is full.
   Returns false when a halt or a seek arrived meanwhile. */
static bool push_batch(const int16_t *frames, int count) {
  int done = 0;
  while (done < count) {
    int n = (int)sink->write(sink->ctx, frames + 2 * done, (uint32_t)(count - done));
    if (n > 0) {
      done += n;
      continue;
    }
    sink->wait(sink->ctx);
    if (halt_requested || seek_pending) return false;
  }
  return true;
}

static void ci_pcmbuf_insert(const void *ch1, const void *ch2, int count) {
  struct dsp_buffer src;
  src.remcount = count;
  src.pin[0] = ch1;
  src.pin[1] = ch2;
  src.proc_mask = 0;

  while (1) {
    struct dsp_buffer dst;
    dst.remcount = 0;
    dst.p16out = dsp_batch;
    dst.bufcount = DSP_BATCH_FRAMES;

    dsp_process(codec_api.dsp, &src, &dst, true);

    if (dst.remcount > 0) {
      /* A seek was asked for and the codec has not reached its next
         get_command() yet: this batch is from the old position. */
      if (seek_pending || halt_requested) continue;
      if (!push_batch(dsp_batch, dst.remcount)) return;
    } else if (src.remcount <= 0) {
      break;
    }
  }
}

static void ci_set_elapsed(unsigned long value) { elapsed_ms = (uint32_t)value; }

static size_t ci_read_filebuf(void *ptr, size_t size) {
  int got = io_read(ptr, size);
  if (got < 0) got = 0;
  codec_api.curpos += got;
  return (size_t)got;
}

static void *ci_request_buffer(size_t *realsize, size_t reqsize) {
  /* Contract (warble.c:527-534): a buffer holding up to reqsize bytes from
     the current position, without moving it. */
  if (reqsize > REQUEST_BUF_SIZE) reqsize = REQUEST_BUF_SIZE;

  uint32_t pos = current->pos;
  int got = io_read(request_buf, reqsize);
  if (got < 0) got = 0;
  io_seek(pos);

  *realsize = (size_t)got;
  return request_buf;
}

static void ci_advance_buffer(size_t amount) {
  io_seek(current->pos + (uint32_t)amount);
  codec_api.curpos += amount;
  track->entry.offset = codec_api.curpos;
}

static bool ci_seek_buffer(size_t newpos) {
  io_seek((uint32_t)newpos);
  codec_api.curpos = newpos;
  return true;
}

static void ci_seek_complete(void) {
  seek_pending = false;
  seek_done = true;
}

static void ci_set_offset(size_t value) { track->entry.offset = value; }

static void ci_configure(int setting, intptr_t value) {
  if (setting == DSP_SET_STEREO_MODE)
    source_channels = (value == STEREO_MONO) ? 1 : 2;
  dsp_configure(codec_api.dsp, setting, value);
}

static long ci_get_command(intptr_t *param) {
  long ret = codec_action;
  *param = codec_action_param;
  codec_action = CODEC_ACTION_NULL;
  return ret;
}

static void ci_strip_filesize(off_t size) { codec_api.filesize = size; }

static bool ci_should_loop(void) { return false; }

static unsigned ci_sleep(unsigned ticks) {
  (void)ticks;
  audio_poll();
  return 0;
}

static void ci_yield(void) {}

static void stub_void_void(void) {}

static void init_codec_api(void) {
  memset(&codec_api, 0, sizeof(codec_api));

  codec_api.audio_hid = -1;
  codec_api.codec_get_buffer = ci_codec_get_buffer;
  codec_api.pcmbuf_insert = ci_pcmbuf_insert;
  codec_api.set_elapsed = ci_set_elapsed;
  codec_api.read_filebuf = ci_read_filebuf;
  codec_api.request_buffer = ci_request_buffer;
  codec_api.advance_buffer = ci_advance_buffer;
  codec_api.seek_buffer = ci_seek_buffer;
  codec_api.seek_complete = ci_seek_complete;
  codec_api.set_offset = ci_set_offset;
  codec_api.configure = ci_configure;
  codec_api.get_command = ci_get_command;
  codec_api.loop_track = ci_should_loop;
  codec_api.strip_filesize = ci_strip_filesize;
  codec_api.sleep = ci_sleep;
  codec_api.yield = ci_yield;

  codec_api.commit_dcache = stub_void_void;
  codec_api.commit_discard_dcache = stub_void_void;
  codec_api.commit_discard_idcache = stub_void_void;

  codec_api.strcpy = strcpy;
  codec_api.strlen = strlen;
  codec_api.strcmp = strcmp;
  codec_api.strcat = strcat;
  codec_api.memset = memset;
  codec_api.memcpy = memcpy;
  codec_api.memmove = memmove;
  codec_api.memcmp = memcmp;
  codec_api.memchr = memchr;
  codec_api.qsort = qsort;
  codec_api.panicf = panicf;

  ci = &codec_api;
}

/* ============================== lifecycle ================================ */

/* Only for a module that plays: reading tags needs none of this. */
static void start_rbcodec(void) {
  static bool started;
  if (started) return;
  codec_arena = malloc(CODEC_ARENA_SIZE);
  core_allocator_init();
  dsp_init();
  init_codec_api();
  started = true;
}

/* ============================== metadata ================================= */

/* mp3entry keeps every string in its own id3v2buf/id3v1buf, so a copy is a
   copy of the pointers' targets, not of the pointers. */
static void copy_text(char *dst, size_t cap, const char *src) {
  if (!src) {
    dst[0] = '\0';
    return;
  }
  size_t n = strlen(src);
  if (n >= cap) {
    /* Cut on a UTF-8 character boundary: back off continuation bytes. */
    n = cap - 1;
    while (n > 0 && ((unsigned char)src[n] & 0xc0) == 0x80) n--;
  }
  memcpy(dst, src, n);
  dst[n] = '\0';
}

static CpmAudioCodec codec_of_afmt(unsigned int afmt) {
  switch (afmt) {
    case AFMT_MPA_L1:
    case AFMT_MPA_L2:
    case AFMT_MPA_L3:
      return CPM_AUDIO_MP3;
    case AFMT_OGG_VORBIS:
      return CPM_AUDIO_VORBIS;
    case AFMT_FLAC:
      return CPM_AUDIO_FLAC;
    case AFMT_MP4_AAC:
    case AFMT_MP4_AAC_HE:
    case AFMT_AAC_BSF:
      return CPM_AUDIO_AAC;
    case AFMT_OPUS:
      return CPM_AUDIO_OPUS;
    case AFMT_PCM_WAV:
    case AFMT_AIFF:
    case AFMT_WAVE64:
      return CPM_AUDIO_WAV;
    default:
      return CPM_AUDIO_UNKNOWN;
  }
}

static bool count_cb(void *vctx, unsigned long ms, const char *title) {
  (void)ms;
  (void)title;
  ++*(uint32_t *)vctx;
  return true;
}

struct collect_ctx {
  uint32_t first;
  uint32_t want;
  uint32_t seen;
  uint32_t written;
  CpmAudioChapter *out;
};

static bool collect_cb(void *vctx, unsigned long ms, const char *title) {
  struct collect_ctx *c = vctx;
  uint32_t index = c->seen++;
  if (index < c->first) return true;
  if (c->written >= c->want) return false;

  CpmAudioChapter *e = &c->out[c->written++];
  e->startMs = (uint32_t)ms;
  copy_text(e->title, sizeof(e->title), title);
  return c->written < c->want;
}

/* Walks the chapter atom the parser already located. `add` is called once
   per chapter. Returns false when the file declares no chapter list. */
static bool walk_chapters(struct mp3entry *m, chapter_add_fn *add, void *ctx) {
  if (!m->has_embedded_cuesheet) return false;

  const struct embedded_cuesheet *cs = &m->embedded_cuesheet;
  io_seek((uint32_t)cs->pos);

  switch (cs->encoding) {
    case CHAR_ENC_MP4_CHPL:
      mp4_read_chapters(CROSSROCK_VFS_FD_VALUE, cs->size, true, add, ctx);
      return true;
    case CHAR_ENC_MP4_CHAP_TRACK:
      mp4_read_chapters(CROSSROCK_VFS_FD_VALUE, cs->size, false, add, ctx);
      return true;
    case CHAR_ENC_ID3V23_CHAP:
      id3_read_chapters(CROSSROCK_VFS_FD_VALUE, cs->size, false, add, ctx);
      return true;
    case CHAR_ENC_ID3V24_CHAP:
      id3_read_chapters(CROSSROCK_VFS_FD_VALUE, cs->size, true, add, ctx);
      return true;
    default:
      return false; /* a text cuesheet, not a chapter list */
  }
}

CpmStatus audio_read_tags(enum audio_slot slot, const CpmSource *source,
                          const char *file_name, CpmAudioTags *tags) {
  struct audio_file *file = &files[slot];
  struct mp3entry *m = &file->entry;
  memset(tags, 0, sizeof(*tags));
  memset(file, 0, sizeof(*file));
  file->source = *source;

  if (!get_metadata(m, CROSSROCK_VFS_FD_VALUE, file_name))
    return file->failed ? CPM_IO_ERROR : CPM_DAMAGED;
  file->valid = true;

  tags->durationMs = (uint32_t)m->length;
  tags->sampleRate = (uint32_t)m->frequency;
  /* mp3entry.bitrate is kb/s and 0 for a VBR file with no header figure. */
  tags->bitrate = m->vbr ? 0u : (uint32_t)m->bitrate * 1000u;
  tags->track = m->tracknum > 0 ? (uint16_t)m->tracknum : 0;
  tags->year = m->year > 0 ? (uint16_t)m->year : 0;
  tags->codec = codec_of_afmt(m->codectype);
  copy_text(tags->title, sizeof(tags->title), m->title);
  copy_text(tags->artist, sizeof(tags->artist), m->artist);
  copy_text(tags->album, sizeof(tags->album), m->album);
  walk_chapters(m, count_cb, &tags->chapters);
  return CPM_OK;
}

uint32_t audio_read_chapters(uint32_t first, uint32_t count,
                             CpmAudioChapter *out) {
  if (!track->valid || count == 0) return 0;
  struct collect_ctx ctx = {first, count, 0, 0, out};
  /* The decoder may be waiting in the middle of the file. */
  uint32_t keep = track->pos;
  walk_chapters(&track->entry, collect_cb, &ctx);
  io_seek(keep);
  return ctx.written;
}

/* ================================= codec ================================= */

static int clamp_out_rate(unsigned long want) {
  if (want < DSP_OUT_MIN_HZ) return DSP_OUT_MIN_HZ;
  if (want > DSP_OUT_MAX_HZ) return DSP_OUT_MAX_HZ;
  return (int)want;
}

/* Rockbox's order: codec_main(CODEC_LOAD), codec_run() until it returns, then
   codec_main(CODEC_UNLOAD). */
CpmStatus audio_load(void) {
  audio_unload();
  start_rbcodec();

  codec_api.filesize = (off_t)track->source.size;
  codec_api.id3 = &track->entry;
  codec_api.curpos = 0;
  io_seek(0);

  const unsigned long rate = track->entry.frequency;
  codec_api.dsp = dsp_get_config(CODEC_IDX_AUDIO);
  dsp_out_rate = (uint32_t)clamp_out_rate(rate ? rate : DSP_OUT_DEFAULT_HZ);
  dsp_configure(codec_api.dsp, DSP_SET_OUT_FREQUENCY, (intptr_t)dsp_out_rate);
  dsp_configure(codec_api.dsp, DSP_RESET, 0);
  dsp_dither_enable(false);
  audio_set_speed(1000);

  codec_action = CODEC_ACTION_NULL;
  halt_requested = false;
  seek_pending = false;
  seek_done = false;
  elapsed_ms = 0;
  source_channels = 0;

  if (codec_main(CODEC_LOAD) != CODEC_OK) return CPM_DAMAGED;
  loaded = true;
  return CPM_OK;
}

CpmStatus audio_decode(const CpmPcmSink *to) {
  if (!loaded) return CPM_NOT_FOUND;
  sink = to;
  const bool ok = codec_run() == CODEC_OK;
  audio_unload();
  if (halt_requested) return CPM_OK;
  if (track->failed) return CPM_IO_ERROR;
  /* An error at the very end is none: opus.c reports one after it has decoded
     the whole track (rbcodec/PROVENANCE.md, "Known upstream behaviour"). */
  const uint32_t length = (uint32_t)track->entry.length;
  return ok || (length && elapsed_ms + 100 >= length) ? CPM_OK : CPM_DAMAGED;
}

void audio_unload(void) {
  if (loaded) codec_main(CODEC_UNLOAD);
  loaded = false;
}

/* Picked up at the codec's next get_command(). */
void audio_seek(uint32_t ms) {
  codec_action = CODEC_ACTION_SEEK_TIME;
  codec_action_param = (intptr_t)ms;
  seek_pending = true;
  seek_done = false;
}

void audio_stop(void) {
  codec_action = CODEC_ACTION_HALT;
  halt_requested = true;
}

bool audio_seek_done(void) {
  bool v = seek_done;
  seek_done = false;
  return v;
}

void audio_position(CpmAudioPosition *out) {
  out->elapsedMs = elapsed_ms;
  out->sampleRate = dsp_out_rate;
  out->channels = source_channels;
}

/* Pitch-preserving time stretch, dsp/tdspeed.c. */
CpmStatus audio_set_speed(uint32_t permille) {
  if (!codec_api.dsp) return CPM_NOT_FOUND; /* nothing was opened yet */
  if (permille < 500 || permille > 2000) return CPM_UNSUPPORTED;
  if (permille == 1000) {
    dsp_timestretch_enable(false);
    dsp_set_timestretch(PITCH_SPEED_100);
    return CPM_OK;
  }

  /* tdspeed takes percent * PITCH_SPEED_PRECISION. */
  int32_t stretch = (int32_t)((permille * PITCH_SPEED_100) / 1000);
  dsp_timestretch_enable(true);
  dsp_set_timestretch(stretch);
  return dsp_get_timestretch() == stretch ? CPM_OK : CPM_UNSUPPORTED;
}

/* ====================== the virtual file descriptor ====================== */
/*
 * The metadata group is compiled with Vfs.h -include'd, so its read(), lseek()
 * and close() land here and go to `current`. The descriptor value is never
 * inspected.
 */

ssize_t crossrock_vfs_read(int fd, void *buf, size_t count) {
  (void)fd;
  return io_read(buf, count);
}

off_t crossrock_vfs_lseek(int fd, off_t offset, int whence) {
  (void)fd;

  off_t target;
  switch (whence) {
    case SEEK_SET:
      target = offset;
      break;
    case SEEK_CUR:
      target = (off_t)current->pos + offset;
      break;
    case SEEK_END:
      target = (off_t)current->source.size + offset;
      break;
    default:
      return -1;
  }
  if (target < 0) return -1;
  io_seek((uint32_t)target);
  return target;
}

int crossrock_vfs_close(int fd) {
  (void)fd;
  return 0; /* the player owns the file, not the parser */
}
