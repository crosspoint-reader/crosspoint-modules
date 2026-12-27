/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/audio.h, which codecs.h includes.
 *
 * Upstream's audio.h is the playback engine's public interface: transport
 * control, recording sources, hardware input gain. A codec
 * needs none of it - the enum a codec actually uses (CODEC_IDX_AUDIO) lives
 * in dsp/dsp_core.h, not here. Verified empty: if a vendored file turns out
 * to need something from upstream audio.h, the build breaks loudly rather
 * than silently taking a wrong default.
 */
#ifndef __AUDIO_H
#define __AUDIO_H
#endif
