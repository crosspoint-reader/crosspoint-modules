/* SPDX-License-Identifier: GPL-3.0-or-later
 *
 * Stands in for firmware/export/load_code.h.
 *
 * codecs.h declares `struct codec_header` with a `struct lc_header` first
 * member, so the type has to exist even though the firmware loads the
 * module (see PROVENANCE.md, "One codec in each module").
 * The lc_open()/lc_close() half of upstream's header is dropped along with
 * the loader.
 *
 * struct lc_header is reproduced byte for byte from
 * firmware/export/load_code.h, Copyright (C) 2010 by Thomas Martitz, so that
 * a future re-vendor that does want the loader finds the same layout.
 */
#ifndef __LOAD_CODE_H__
#define __LOAD_CODE_H__

struct lc_header {
    unsigned long magic;
    unsigned short target_id;
    unsigned short api_version;
    unsigned char *load_addr;
    unsigned char *end_addr;
};

#endif /* __LOAD_CODE_H__ */
