/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/sound.h.
 *
 * dsp/channel_mode.c and dsp/tdspeed.c include sound.h, but the only thing
 * either needs from it is the channel-configuration enum - and upstream does
 * not even declare that in sound.h: it comes in via
 * firmware/export/audiohw.h:653-663, which is a per-DAC header we have no
 * business vendoring. The enum is reproduced here with its upstream order,
 * because channel_mode.c:209-217 indexes a function table by it.
 *
 * The sound_*() setter declarations are omitted: nothing in rbcodec calls
 * them, they are the host application's job.
 */
#ifndef SOUND_H
#define SOUND_H

/* from firmware/export/audiohw.h, enum AUDIOHW_CHANNEL_CONFIG */
enum AUDIOHW_CHANNEL_CONFIG
{
    SOUND_CHAN_STEREO,
    SOUND_CHAN_MONO,
    SOUND_CHAN_CUSTOM,
    SOUND_CHAN_MONO_LEFT,
    SOUND_CHAN_MONO_RIGHT,
    SOUND_CHAN_KARAOKE,
    SOUND_CHAN_SWAP,
    SOUND_CHAN_NUM_MODES,
};

#endif /* SOUND_H */
