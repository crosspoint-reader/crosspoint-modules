/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for apps/settings.h.
 *
 * Four dsp files include it (tdspeed.c, surround.c, pbe.c, afr.c) but
 * `grep -rn global_settings lib/rbcodec/` matches nothing outside
 * test/warble.c: rbcodec reads its configuration through dsp_configure()
 * messages, never through the settings struct, so struct user_settings is
 * deliberately absent. If something starts needing a setting, the build
 * breaks instead of picking up a zeroed struct.
 *
 * What the four files do need is the dsp declarations that upstream's
 * settings.h:33 brings in; that one include is kept.
 */
#ifndef _SETTINGS_H
#define _SETTINGS_H
#include "dsp_proc_settings.h"
#endif
