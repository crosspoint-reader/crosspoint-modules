/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Everything in an audio module that touches rbcodec. Audio.cpp puts the
 * module interface on top of it and never includes an rbcodec header.
 *
 * Derived from CrossRock's codec_host, which follows Rockbox's
 * lib/rbcodec/test/warble.c.
 */

#ifndef CODEC_HOST_H
#define CODEC_HOST_H

#include <AudioModuleAbi.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Implemented in Audio.cpp. */
void audio_log(const char *message);
void audio_fail(CpmStatus status, const char *reason) __attribute__((noreturn));
void audio_poll(void);

/* The open track and a file that is only looked at are parsed side by side. */
enum audio_slot { AUDIO_TRACK, AUDIO_PROBE };

/* Selects the file that reads go to. */
void audio_use(enum audio_slot slot);

CpmStatus audio_read_tags(enum audio_slot slot, const CpmSource *source,
                          const char *file_name, CpmAudioTags *tags);
uint32_t audio_read_chapters(uint32_t first, uint32_t count,
                             CpmAudioChapter *out);

/* Prepares the codec for the track that audio_read_tags() parsed. */
CpmStatus audio_load(void);
CpmStatus audio_decode(const CpmPcmSink *sink);
void audio_unload(void);

void audio_seek(uint32_t ms);
bool audio_seek_done(void);
void audio_stop(void);
CpmStatus audio_set_speed(uint32_t permille);
void audio_position(CpmAudioPosition *out);

#ifdef __cplusplus
}
#endif

#endif /* CODEC_HOST_H */
