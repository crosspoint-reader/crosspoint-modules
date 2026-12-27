#pragma once

// Contract between a player and an audio module: a .cpm file that decodes one audio format.
// The file format, CpmHost, CpmSource and CpmStatus are those of a book-format module.
// Plain C, shared by both sides. Any incompatible change must bump CPM_AUDIO_ABI_VERSION.

#include "BookModuleAbi.h"

#ifdef __cplusplus
extern "C" {
#endif

// In CpmFileHeader.abiVersion. No CPM_ABI_VERSION has this value, so a loader for books refuses an audio module.
#define CPM_AUDIO_ABI_VERSION 0x4101u

#define CPM_AUDIO_TEXT_BYTES 64
#define CPM_AUDIO_CHAPTER_BYTES 48

typedef enum CpmAudioCodec {
  CPM_AUDIO_UNKNOWN = 0,
  CPM_AUDIO_MP3,     // mpa.cpm
  CPM_AUDIO_VORBIS,  // vorbis.cpm
  CPM_AUDIO_FLAC,    // flac.cpm
  CPM_AUDIO_AAC,     // aac.cpm
  CPM_AUDIO_OPUS,    // opus.cpm
  CPM_AUDIO_WAV,     // wav.cpm
} CpmAudioCodec;

// Text is zero-terminated UTF-8, empty when the file has none.
typedef struct CpmAudioTags {
  uint32_t durationMs;
  uint32_t sampleRate;
  uint32_t bitrate;  // bits per second, 0 when it varies
  uint32_t chapters;
  uint16_t track;
  uint16_t year;
  uint32_t codec;  // CpmAudioCodec: the module that decodes this file
  char title[CPM_AUDIO_TEXT_BYTES];
  char artist[CPM_AUDIO_TEXT_BYTES];
  char album[CPM_AUDIO_TEXT_BYTES];
} CpmAudioTags;

typedef struct CpmAudioChapter {
  uint32_t startMs;
  char title[CPM_AUDIO_CHAPTER_BYTES];
} CpmAudioChapter;

typedef struct CpmAudioPosition {
  uint32_t elapsedMs;   // of the source, where the decoder is
  uint32_t sampleRate;  // of the output
  uint32_t channels;    // of the source; 0 until the decoder knows. The output is always stereo.
} CpmAudioPosition;

typedef struct CpmPcmSink {
  void* ctx;
  // Takes interleaved 16-bit stereo. Returns the number of frames taken, which can be less than offered, or 0.
  uint32_t (*write)(void* ctx, const int16_t* frames, uint32_t count);
  // Called after an incomplete write(). Returns when there is room again, or after seek() or stop().
  void (*wait)(void* ctx);
} CpmPcmSink;

// A loaded module plays one track at a time. Calls must not overlap, with one exception: while decode() is inside
// CpmPcmSink.write() or wait(), any call but open(), decode() and shutdown() is allowed.
// fileName is needed for its extension. CpmSource.title is not used. Sources stay valid until the next open().
// After CPM_NO_MEMORY, CPM_STOPPED or CPM_DAMAGED from an internal check, every further call returns CPM_DAMAGED:
// load the module again.
typedef struct CpmAudioModule {
  uint32_t abiVersion;
  uint32_t codec;  // CpmAudioCodec that open() accepts
  // Reads the tags of any audio file, also of the formats of other modules. Does not disturb the open track.
  CpmStatus (*readTags)(const CpmSource* source, const char* fileName, CpmAudioTags* tags);
  // CPM_UNSUPPORTED when tags->codec names another module.
  CpmStatus (*open)(const CpmSource* source, const char* fileName, CpmAudioTags* tags);
  // Chapters of the open track.
  CpmStatus (*readChapters)(uint32_t first, uint32_t count, CpmAudioChapter* out, uint32_t* written);
  // Decodes the open track to its end, or until stop().
  CpmStatus (*decode)(const CpmPcmSink* sink);
  // The decoder jumps at its next frame. Audio offered before seekDone() is true still belongs to the old position.
  void (*seek)(uint32_t ms);
  bool (*seekDone)(void);  // true once for each seek
  void (*stop)(void);
  // Changes the speed and keeps the pitch. 1000 is normal, 500 to 2000 is allowed. Only after open(), which sets 1000.
  CpmStatus (*setSpeed)(uint32_t permille);
  void (*position)(CpmAudioPosition* out);
  void (*shutdown)(void);  // releases every allocation; needs little stack
} CpmAudioModule;

typedef const CpmAudioModule* (*CpmAudioEntry)(const CpmHost* host);

#ifdef __cplusplus
}
#endif
