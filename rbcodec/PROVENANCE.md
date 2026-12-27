# Provenance of `rbcodec/`

Everything under this directory is vendored, unmodified except where noted,
from **Rockbox**.

| | |
|---|---|
| Upstream | `https://git.rockbox.org/rockbox.git` |
| Commit | **`8d61df1bdd8449384a832f38d0a227358f653ed8`** |
| Vendored | 2026-12-24 |
| Licence | **GPL-2.0-or-later**; see `docs/COPYING` and the per-file headers. Some libraries differ, see below. |
| Files | 484 |
| Size | 7.0 MB |

Upstream paths are preserved exactly: a file at `lib/rbcodec/dsp/tdspeed.c`
here was `lib/rbcodec/dsp/tdspeed.c` in the Rockbox tree. Re-vendoring is
therefore a plain `cp` from a fresh checkout, followed by reapplying the four
modifications listed below.

It is a copy, not a submodule, because the Rockbox repository is 436 MB, of
which 132 MB is fonts, and we need 7 MB of it.

## What is *not* here, deliberately

- The skin engine, `tagcache`/`tagtree`, all of `apps/` except one header,
  all of `firmware/target/`, fonts, themes.
- Every codec except the six listed below. In particular: a52, ALAC, APE,
  Musepack, Speex, WavPack, WMA, ATRAC3, Cook, Shorten, TTA, SID and the
  whole `libgme` chiptune family.
- All assembly. Every `.S` and `.s` file was dropped: they are ARM, ColdFire
  and MIPS kernels selected per-library through `SOURCES`, and none of our
  targets can use any of them. libmad falls back to its
  portable `FPM_64BIT` multiply; Tremor has no assembly at all.
- `libopus`'s `celt/arm`, `celt/x86`, `celt/mips`, `celt/cf`, the matching
  `silk/` directories, `silk/fixed`, `silk/float`, `celt/tests`,
  `silk/tests`, `celt/dump_modes`, and the encoder-only translation units.
  All of their headers are reached only from `#if` branches this port never
  takes.
- `metadata/vtx.c`, which upstream guards with `#ifdef HAVE_FPU`.
- All of `librm` except two headers. `metadata/rm.c` parses RealAudio
  containers and includes `librm/rm.h`, so `rm.h` and the `bytestream.h` it
  pulls in are present. No RealAudio *codec* is vendored, so `.rm` files are
  recognised and described but cannot be decoded - which is also true of the
  other 37 container formats `metadata/` handles.
- `lib/libsetjmp`, which exists for targets whose C library has no
  `setjmp()`. Ours do.

## Codecs vendored

| Format | Library | Upstream licence |
|---|---|---|
| MP3 (layers 1-3) | `libmad` (+ `libasf` for MP3-in-ASF) | GPL-2.0+ |
| Ogg Vorbis | `libtremor` | BSD 3-clause |
| FLAC | `libffmpegFLAC` | LGPL-2.1+ |
| AAC / AAC-HE in MP4, M4A, M4B | `libfaad` + `libm4a` | GPL-2.0+ |
| Opus | `libopus` | BSD 3-clause |
| PCM and ADPCM WAV | `libpcm` | GPL-2.0+ |

The FAAD2 file headers say "version 2 ... or (at your option) any later
version", and add "Any non-GPL usage of this software or parts of this software
is strictly forbidden". `libfaad/README.rockbox` explains that newer FAAD2
releases added another clause, so do not take FAAD2 from upstream FAAD2.

`lib/tlsf` is offered under GPL-2.0 or LGPL-2.1. The modules use it under
LGPL-2.1, whose section 3 permits GPL-3.0.

Every licence text that ships with a vendored library was copied with it:
`docs/COPYING`, `libmad/{COPYING,COPYRIGHT,CREDITS,README}`,
`libtremor/{COPYING,README}`, `libffmpegFLAC/{COPYING,README}`,
`libfaad/{COPYING,README}`, `lib/tlsf/{COPYING,README}`, and each library's
`README.rockbox`. **`libopus` ships no `COPYING` in the Rockbox tree** - its
BSD 3-clause grant is in every file header, which the copy preserves.

## Modifications to vendored files

Four files differ from upstream. Each change is marked in place with a
`/* CROSSROCK: ... */` comment so a future re-vendor can find them; nothing
else in the 484 files is touched. Verify with:

```sh
# against a fresh checkout of 8d61df1bdd in $RB
cd rbcodec
find . -type f | sed 's|^\./||' | while read f; do
    cmp -s "$f" "$RB/$f" || echo "MODIFIED: $f"
done
```

| File | Change | Why |
|---|---|---|
| `lib/rbcodec/codecs/codecs.h` | `CODEC_HEADER` and `CODEC_ENC_HEADER` expand to nothing under `#ifdef CROSSROCK`. | The macro defines a `__header` symbol holding `codec_start`, `codec_run` and `&ci` for the Rockbox codec loader, which is not here to read it. |
| `lib/rbcodec/codecs/lib/codeclib.c` | The block defining `strcpy`, `strcat`, `strcmp`, `memcpy`, `memset`, `memcmp`, `memchr`, `memmove` and `qsort` is `#ifndef CROSSROCK`. | A `.codec` binary links against no C library, so codeclib forwards those through `struct codec_api`. A module does link a C library; those definitions would override it, and `ci->memcpy` - which the host naturally sets to `memcpy` - then points back into the wrapper and recurses until the stack runs out. Explicit `ci->memcpy()` calls in codec sources still work; they reach the C library through the function pointer. |
| `lib/rbcodec/dsp/tdspeed.c` | `#if defined(ROCKBOX) && !defined(WARBLE)` gains `&& !defined(CROSSROCK)`. | The guarded line writes `global_status.resume_speed`, and `global_status` lives in `apps/settings.h`, which this port does not have. Persisting the playback speed is the host application's job. Upstream already excludes warble from the same line for the same reason. |
| `firmware/core_alloc.c` | The hosted-build pool size becomes `CROSSROCK_CORE_POOL_SIZE`, defaulting to upstream's `(MEMORYSIZE-1)*1024*1024`. | Upstream's expression is a 15 MB `.bss` array at `MEMORYSIZE 16`. In a module that is 15 MB of PSRAM. In Rockbox this pool also holds the playback ring buffer; here the player owns buffering and the only `core_alloc()` callers left are four DSP filters and `unicode.c`'s codepage cache. `rbcodecconfig.h` sets 256 KB, with the measurement behind the number. |

Nothing else was reformatted, reindented, or had its copyright header
altered.

## One codec in each module

Rockbox compiles each codec into its own `.codec` binary, so every one of them
defines `codec_main()`, `codec_run()` and `ci`. A `.cpm` module contains one
codec too, so the names stay. `ci` is defined in `audio/CodecHost.c`.

`codec_crt0.c` is vendored but not compiled: it copies IRAM and clears BSS,
which the firmware's loader does. `lib/rbcodec/codecs/SOURCES` and the other
`SOURCES` files are kept so that a re-vendor can compare them with
`audio/rbcodec.json` and the `module.json` files.

## The codec allocator

`codecs/lib/codeclib.c:60-73` is a bump pointer that never frees. That is
fine, because it is reset per track rather than per allocation: `codec_init()`
sets `mem_ptr = 0` and re-fetches the arena from `ci->codec_get_buffer()`, and
every codec calls `codec_init()` either from `codec_main(CODEC_LOAD)` (mpa,
vorbis) or from `codec_run()` (flac, wav, aac). The host calls
`main(CODEC_LOAD)` before every `run()` and `main(CODEC_UNLOAD)` after, which
is what the Rockbox codec loader does, so one shared arena is reset before
each track. opus does not use the arena at all - it builds a TLSF heap over
`_ogg_malloc` and calls `ogg_malloc_init()`/`ogg_malloc_destroy()` itself.

`audio/CodecHost.c` gives it 1 MB, sized off libfaad's HE-AAC state.

## The platform layer

`audio/platform/` is **not** vendored. It is the two headers the
rbcodec porting contract asks for, plus the stubs that stand in for Rockbox
headers we did not vendor:

| File | Role |
|---|---|
| `rbcodecconfig.h` | The port's configuration. Templates: `lib/rbcodec/rbcodecconfig-example.h`, `lib/rbcodec/test/rbcodecconfig.h`. |
| `rbcodecplatform.h` | The port's services: byte order, alignment, `ffilesize`, `debugf`, `panicf`, `find_first_set_bit`, `tdspeed_alloc_buffers`. Template: `lib/rbcodec/rbcodecplatform-unix.h`. |
| `apps_glue.c` | `string_option()`, reimplemented from `apps/misc.c:1661-1673`, which `metadata/id3tags.c` calls. |
| `stubs/*.h` | 18 headers that stand in for Rockbox ones. Each says what upstream's version does and what, if anything, the vendored code actually takes from it. Most are empty: the includes are vestigial. This is the same trick as warble's `-D_FILE_H_ -DLOGF_H -DDEBUG_H -D_KERNEL_H_`, written out so the reason survives. |

Two decisions recorded here because they are easy to get wrong later:

- **`MEMORYSIZE 16`.** `metadata/metadata.h:181-190` sizes the ID3v2 scratch
  buffer off it: `>8` gives `ID3V2_BUF_SIZE 1800` and
  `ID3V2_MAX_ITEM_SIZE 500`, `>2` gives 900/240, otherwise 300/90. 16
  selects the buffer audiobooks need - a 240-byte item
  limit truncates long chapter titles and series names. It no longer also
  sizes the `core_alloc` pool; see the modification table.
- **`ICODE_ATTR` / `IBSS_ATTR` are no-ops**, as `lib/rbcodec/platform.h:100-118`
  leaves them when a port does not define them: a module is one image in PSRAM.

## Known upstream behaviour worth knowing about

Neither of these is caused by the port; both reproduce on upstream warble.

- **Opus returns `CODEC_ERROR` at normal end of stream.** `codecs/opus.c:433`
  initialises `error = CODEC_ERROR` and reaches `done:` through
  `if (get_more_data(oy) < 1) goto done;` when the file runs out, so the
  `error = CODEC_OK` at the end of the loop is never reached. Rockbox's
  playback engine treats a codec error as end-of-track, so this is invisible
  there. `audio_decode()` ignores an error at the very end of a track.
- **Opus drops the end-of-stream packet.** `codecs/opus.c:552` breaks on
  `op.e_o_s` before decoding it, so a 3.000 s file decodes to 2.9935 s - 312
  samples, 6.5 ms, short. ffmpeg's decoder returns the full 144000 samples
  from the same file. For spoken-word material this is inaudible; it would
  matter for gapless playback of a split album.

## Verifying this vendored tree

`python3 tests/test_audio_modules.py` builds the modules for the host and
decodes files made with ffmpeg.

## Complete file list

The 484 files copied from `8d61df1bdd`, by directory. Each path is also the
upstream path.

### `apps/`

fracmul.h

### `docs/`

COPYING

### `firmware/`

buflib_mempool.c core_alloc.c

### `firmware/common/`

crc32.c pathfuncs.c strlcpy.c strmemccpy.c unicode.c

### `firmware/export/`

dsp-util.h pathfuncs.h

### `firmware/include/`

bitarray.h buflib.h buflib_mempool.h chunk_alloc.h core_alloc.h crc32.h
gcc_extensions.h memset16.h rbendian.h rbunicode.h strcasecmp.h
strcasestr.h string-extra.h strlcat.h strlcpy.h strmemccpy.h strtok_r.h

### `lib/fixedpoint/`

fixedpoint.c fixedpoint.h

### `lib/rbcodec/`

SOURCES platform.h

### `lib/rbcodec/codecs/`

SOURCES aac.c codec_crt0.c codecs.h flac.c mpa.c opus.c vorbis.c wav.c

### `lib/rbcodec/codecs/lib/`

SOURCES asm_arm.h asm_mcf5249.h codeclib.c codeclib.h codeclib_misc.h
ffmpeg_bitstream.c ffmpeg_bswap.h ffmpeg_get_bits.h ffmpeg_intreadwrite.h
ffmpeg_put_bits.h fft-ffmpeg.c fft-ffmpeg_arm.h fft-ffmpeg_cf.h fft.h
mdct.c mdct.h mdct_lookup.c mdct_lookup.h osx.dummy.c

### `lib/rbcodec/codecs/libasf/`

SOURCES asf.c asf.h

### `lib/rbcodec/codecs/libfaad/`

COPYING README README.rockbox SOURCES analysis.h bits.c bits.h common.c
common.h decoder.c decoder.h drc.c drc.h drm_dec.c drm_dec.h error.c
error.h faad_config.h filtbank.c filtbank.h fixed.h hcr.c huffman.c
huffman.h ic_predict.c ic_predict.h iq_table.h is.c is.h kbd_win.h
lt_predict.c lt_predict.h mp4.c mp4.h ms.c ms.h output.c output.h pns.c
pns.h ps_dec.c ps_dec.h ps_syntax.c ps_tables.h pulse.c pulse.h rvlc.c
rvlc.h sbr_dct.c sbr_dct.h sbr_dec.c sbr_dec.h sbr_e_nf.c sbr_e_nf.h
sbr_fbt.c sbr_fbt.h sbr_hfadj.c sbr_hfadj.h sbr_hfgen.c sbr_hfgen.h
sbr_huff.c sbr_huff.h sbr_noise.h sbr_qmf.c sbr_qmf.h sbr_qmf_c.h
sbr_syntax.c sbr_syntax.h sbr_tf_grid.c sbr_tf_grid.h sine_win.h
specrec.c specrec.h structs.h syntax.c syntax.h tns.c tns.h

### `lib/rbcodec/codecs/libfaad/codebook/`

hcb.h hcb_1.h hcb_10.h hcb_11.h hcb_2.h hcb_3.h hcb_4.h hcb_5.h hcb_6.h
hcb_7.h hcb_8.h hcb_9.h hcb_sf.h

### `lib/rbcodec/codecs/libffmpegFLAC/`

COPYING README README.rockbox SOURCES arm.h bitstream.h coldfire.h
decoder.c decoder.h golomb.h shndec.c shndec.h

### `lib/rbcodec/codecs/libm4a/`

SOURCES demux.c m4a.c m4a.h

### `lib/rbcodec/codecs/libmad/`

CHANGES COPYING COPYRIGHT CREDITS D.dat D_armv5e.dat README
README.rockbox SOURCES TODO VERSION bit.c bit.h fixed.h frame.c frame.h
global.h huffman.c huffman.h imdct_s.dat layer12.c layer12.h layer3.c
layer3.h mad.h mad_iram.h qc_table.dat rq_table.dat sf_table.dat stream.c
stream.h synth.c synth.h

### `lib/rbcodec/codecs/libopus/`

README.rockbox SOURCES config.h opus.c opus.h opus_custom.h
opus_decoder.c opus_defines.h opus_header.c opus_header.h opus_private.h
opus_types.h tansig_table.h

### `lib/rbcodec/codecs/libopus/celt/`

_kiss_fft_guts.h arch.h bands.c bands.h celt.c celt.h celt_decoder.c
celt_lpc.c celt_lpc.h cpu_support.h cwrs.c cwrs.h ecintrin.h entcode.c
entcode.h entdec.c entdec.h entenc.c entenc.h fixed_c5x.h fixed_c6x.h
fixed_debug.h fixed_generic.h float_cast.h kiss_fft.c kiss_fft.h
laplace.c laplace.h log2tan_table.h mathops.c mathops.h mdct.c mdct.h
mfrngcod.h modes.c modes.h os_support.h pfa.c pfa.h pfa_tables.h pitch.c
pitch.h quant_bands.c quant_bands.h rate.c rate.h stack_alloc.h
static_modes_fixed.h static_modes_fixed_arm_ne10.h static_modes_float.h
static_modes_float_arm_ne10.h vq.c vq.h

### `lib/rbcodec/codecs/libopus/ogg/`

crctable.h framing.c ogg.h os_types.h

### `lib/rbcodec/codecs/libopus/silk/`

API.h CNG.c Inlines.h LPC_analysis_filter.c LPC_fit.c LPC_inv_pred_gain.c
MacroCount.h MacroDebug.h NLSF2A.c NLSF_VQ_weights_laroia.c NLSF_decode.c
NLSF_stabilize.c NLSF_unpack.c NSQ.h PLC.c PLC.h SigProc_FIX.h
bwexpander.c bwexpander_32.c code_signs.c control.h debug.h dec_API.c
decode_core.c decode_frame.c decode_indices.c decode_parameters.c
decode_pitch.c decode_pulses.c decoder_set_fs.c define.h errors.h
gain_quant.c init_decoder.c lin2log.c log2lin.c macros.h main.h
pitch_est_defines.h pitch_est_tables.c resampler.c resampler_private.h
resampler_private_AR2.c resampler_private_IIR_FIR.c
resampler_private_down_FIR.c resampler_private_up2_HQ.c resampler_rom.c
resampler_rom.h resampler_structs.h shell_coder.c sort.c
stereo_MS_to_LR.c stereo_decode_pred.c structs.h sum_sqr_shift.c
table_LSF_cos.c tables.h tables_LTP.c tables_NLSF_CB_NB_MB.c
tables_NLSF_CB_WB.c tables_gain.c tables_other.c tables_pitch_lag.c
tables_pulses_per_block.c tuning_parameters.h typedef.h

### `lib/rbcodec/codecs/libpcm/`

SOURCES adpcm_seek.c adpcm_seek.h dialogic_oki_adpcm.c dvi_adpcm.c
ieee_float.c ima_adpcm_common.c ima_adpcm_common.h itut_g711.c
linear_pcm.c ms_adpcm.c pcm_common.h qt_ima_adpcm.c support_formats.h
swf_adpcm.c yamaha_adpcm.c

### `lib/rbcodec/codecs/librm/`

bytestream.h rm.h

### `lib/rbcodec/codecs/libtremor/`

CHANGELOG COPYING README README.rockbox SOURCES asm_arm.h asm_mcf5249.h
backends.h bitwise.c block.c codebook.c codebook.h codec_internal.h
config-tremor.h config_types.h ctype.c ffmpeg_stuff.h floor0.c floor1.c
framing.c info.c ivorbiscodec.h ivorbisfile.h lsp_lookup.h mapping0.c
misc.h ogg.h oggmalloc.c os.h os_types.h registry.c registry.h res012.c
sharedbook.c synthesis.c vorbisfile.c window.c window.h window_lookup.h

### `lib/rbcodec/dsp/`

afr.c afr.h channel_mode.c channel_mode.h compressor.c compressor.h
crossfeed.c crossfeed.h dsp_core.c dsp_core.h dsp_filter.c dsp_filter.h
dsp_misc.c dsp_misc.h dsp_proc_database.h dsp_proc_entry.h
dsp_proc_settings.h dsp_sample_input.c dsp_sample_io.c dsp_sample_io.h
dsp_sample_output.c eq.c eq.h pbe.c pbe.h pga.c pga.h resample.c
resample.h surround.c surround.h tdspeed.c tdspeed.h tone_controls.c
tone_controls.h

### `lib/rbcodec/metadata/`

a52.c aac.c adx.c aiff.c ape.c asap.c asf.c au.c ay.c dsd.c flac.c gbs.c
hes.c id3tags.c kss.c metadata.c metadata.h metadata_common.c
metadata_common.h metadata_parsers.h mod.c monkeys.c mp3.c mp3data.c
mp3data.h mp4.c mpc.c nsf.c ogg.c oma.c replaygain.c replaygain.h rm.c
sgc.c sid.c smaf.c spc.c tta.c vgm.c vorbis.c vox.c vtx.c wave.c
wavpack.c

### `lib/tlsf/`

COPYING Changelog README SOURCES TODO

### `lib/tlsf/src/`

target.h tlsf.c tlsf.h

