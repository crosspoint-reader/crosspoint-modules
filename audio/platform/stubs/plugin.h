/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for apps/plugin.h, which metadata/hes.c includes.
 *
 * Upstream's plugin.h is the 700-entry plugin API table and pulls in most of
 * apps/. hes.c (Hudson Entertainment System tune metadata) references nothing
 * from it; the include is vestigial, like misc.h in id3tags.c. Empty so that
 * a real dependency fails the build rather than dragging apps/ in.
 */
#ifndef _PLUGIN_H_
#define _PLUGIN_H_
#endif
