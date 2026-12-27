/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for apps/buffering.h, which metadata/metadata.c includes.
 *
 * Upstream's buffering.h is the ring-buffer that feeds codecs from disk.
 * metadata.c includes it but references nothing from it (checked: no
 * bufgetdata/bufread/TYPE_PACKET_AUDIO uses in metadata.c). Our ci callbacks
 * read the file directly, so there is no buffering layer to describe.
 */
#ifndef _BUFFERING_H_
#define _BUFFERING_H_
#endif
