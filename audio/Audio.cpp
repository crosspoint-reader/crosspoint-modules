// SPDX-License-Identifier: GPL-3.0-or-later
// Function table of an audio module (abi/AudioModuleAbi.h). The work is in CodecHost.c.
#include <Call.h>

#include "CodecHost.h"

using cpm::guarded;

namespace {

CpmStatus moduleReadTags(const CpmSource* source, const char* fileName, CpmAudioTags* tags) {
  audio_use(AUDIO_PROBE);
  const CpmStatus status = guarded([=] { return audio_read_tags(AUDIO_PROBE, source, fileName, tags); });
  audio_use(AUDIO_TRACK);  // where a waiting decode() goes on
  return status;
}

CpmStatus moduleOpen(const CpmSource* source, const char* fileName, CpmAudioTags* tags) {
  return guarded([=] {
    audio_unload();
    const CpmStatus status = audio_read_tags(AUDIO_TRACK, source, fileName, tags);
    if (status != CPM_OK) return status;
    return tags->codec == AUDIO_CODEC ? audio_load() : CPM_UNSUPPORTED;
  });
}

CpmStatus moduleReadChapters(uint32_t first, uint32_t count, CpmAudioChapter* out, uint32_t* written) {
  return guarded([=] {
    *written = audio_read_chapters(first, count, out);
    return CPM_OK;
  });
}

CpmStatus moduleDecode(const CpmPcmSink* sink) {
  return guarded([sink] { return audio_decode(sink); });
}

CpmStatus moduleSetSpeed(uint32_t permille) {
  return guarded([permille] { return audio_set_speed(permille); });
}

const CpmAudioModule moduleTable = {
    CPM_AUDIO_ABI_VERSION, AUDIO_CODEC, moduleReadTags, moduleOpen,     moduleReadChapters, moduleDecode,
    audio_seek,            audio_seek_done, audio_stop, moduleSetSpeed, audio_position,     cpm::releaseEverything};

}  // namespace

void audio_log(const char* message) { cpm::host->log(message); }
void audio_fail(CpmStatus status, const char* reason) { cpm::fail(status, reason); }
void audio_poll() { cpm::poll(); }

extern "C" __attribute__((used, visibility("default"), section(".text.cpmEntry")))
const CpmAudioModule* cpmEntry(const CpmHost* hostApi) {
  return cpm::start(hostApi) ? &moduleTable : nullptr;
}
