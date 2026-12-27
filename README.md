# Modules for CrossPoint Reader

A module is a piece of firmware that is not part of the firmware image. It is a separate `.cpm` file of compiled code on
the SD card. When the firmware needs the module, it loads the file into PSRAM (external RAM) and runs the code from
there. When the work is done, the firmware can free that memory.

Because of this, a module uses no space in flash. You can also replace a module without a new flash of the firmware,
if the two use the same interface version.

This repository contains two kinds of modules. A book module reads one book format. An audio module decodes one audio
format.

## How a module runs

The firmware loads a module in these steps:

1. It reads the `.cpm` file into PSRAM.
2. It makes sure that the interface version, the chip and the checksum are correct.
3. It adjusts the addresses in the code to the location of the module in PSRAM.
4. It synchronizes the data cache and the instruction cache.
5. It calls the entry function of the module.

A module does not link to any function in the firmware. The entry function receives four functions from the firmware:

- Allocate memory
- Release memory
- Write to the log
- Report that the module must stop

The entry function returns a table of functions, and the firmware calls the module through that table.
`abi/BookModuleAbi.h` and `abi/AudioModuleAbi.h` define these tables.

## Book modules

| Module | Files | Library |
| --- | --- | --- |
| `markdown.cpm` | `.md` | [MD4C](https://github.com/mity/md4c) |
| `fb2.cpm` | `.fb2` | [Expat](https://github.com/libexpat/libexpat) |
| `mobi.cpm` | `.mobi`, `.azw`, `.azw3`, `.prc` | own code |
| `pdf.cpm` | `.pdf` | [PDFio](https://github.com/michaelrsweet/pdfio), FreeType, zlib, stb_image |

The Markdown, FB2 and MOBI modules give the firmware the parts of an EPUB: XHTML files in reading order, a table of
contents, images and style sheets. The firmware then shows the book with its EPUB reader. The PDF module draws each
page as a gray image.

## Audio modules

| Module | Files | Library |
| --- | --- | --- |
| `mpa.cpm` | `.mp3`, `.mp2` | libmad |
| `aac.cpm` | `.m4b`, `.m4a`, `.aac` | FAAD2 |
| `vorbis.cpm` | `.ogg` | Tremor |
| `opus.cpm` | `.opus` | Opus |
| `flac.cpm` | `.flac` | the decoder of FFmpeg |
| `wav.cpm` | `.wav`, `.aiff` | rbcodec |

CrossPoint Reader does not play audio. These modules are for a future Dessen app that implements
`abi/AudioModuleAbi.h`. An audio module reads the tags and chapters of a file and decodes it to 16-bit stereo. It can
also change the playback speed and keep the pitch.

All audio modules use rbcodec, the audio library of [Rockbox](https://www.rockbox.org). A copy is in the `rbcodec`
folder. `rbcodec/PROVENANCE.md` gives its version and our changes.

## Install

The modules need an ESP32-S3 or ESP32-S31 with PSRAM. The files have the same names for both chips, so use the files
that were built for the chip of your device. Copy the `.cpm` files to `/modules` on the SD card. The file
`docs/book-modules.md` in the firmware repository lists the supported devices.

Only install modules from a source that you trust. A module is native code with full access to the device. The
firmware makes sure that a file is complete, but it cannot tell who made the file.

## Build

The build needs Python 3, the `patch` command and the compiler for the chip. PlatformIO installs that compiler when you
build a firmware for the chip. If you do not use PlatformIO, set `CPM_TOOLCHAIN` to the `bin` folder of the compiler.
The audio tests also need `ffmpeg`.

```bash
./build.py                            # all modules, to build/esp32s3
./build.py pdf                        # one module
./build.py --target esp32s31          # for the other chip, to build/esp32s31
python3 tests/test_book_modules.py    # tests on your computer
python3 tests/test_audio_modules.py
```

The build downloads each library in `deps.json` once and makes sure that its SHA-256 is correct. Each module has one
folder. The file `module.json` in that folder lists the source files and libraries.

## Releases

The workflow in `.github/workflows/modules.yml` runs the tests and builds the modules for both chips. It runs on every
pull request and on every push to `main`. The built modules are in the artifacts of the run.

When you publish a release, the workflow attaches these files to it:

- `crosspoint-modules-<version>-<chip>.zip`, one for each chip
- `SHA256SUMS`

Each archive contains a `modules` folder for the SD card, with the licenses. The workflow file gives the compiler
versions and their SHA-256.

## Interface rules

The `"interface"` field in `module.json` selects the kind of module. The header of the `.cpm` file holds the version of
that interface. A loader for books refuses an audio module for this reason.

`malloc()` never returns null in a module. If memory runs out, or a parser stops with an error, the current call ends
with an error. The firmware then must load the module again.

The build rejects a function with a stack frame larger than 20 KB. On the ESP32-S3, modules use the `longjmp()` of
ESP-IDF, because a task switch can corrupt the `longjmp()` of newlib (the C library).

### Books

`abi/BookModuleAbi.h` is a copy of `lib/BookModule/BookModuleAbi.h` in the firmware. Always change both files together.
If a change is not compatible with the old interface, change `CPM_ABI_VERSION`. The firmware refuses a module with a
different version.

If the output of a module changes, change `version` in its `module.json`. The firmware then builds its cache for
Markdown, FB2 and MOBI books again.

The firmware applies these limits:

- Each call runs in a temporary task with a 96 KB stack in PSRAM.
- The first call, which opens the book, can take 5 minutes.
- Every other call can take 60 seconds.

A long loop must call `cpm::poll()`. This function ends the call when the time is over.

### Audio

`CPM_AUDIO_ABI_VERSION` in `abi/AudioModuleAbi.h` is the version of the audio interface. A module decodes one track at
a time, at the sample rate of the file. The `decode()` function runs until the end of the track.

If the player cannot take more audio, the module calls `CpmPcmSink.wait()`. For this reason, the player must run
`decode()` in a task or a coroutine that stays alive for the whole track.

Every audio module can read the tags of every audio format. `CpmAudioTags.codec` names the module that decodes the
file. The player can ask the module for the file extension first.

An audio module uses this memory:

- PSRAM for the module: 530 to 690 KB
- PSRAM from `open()` on: 1 MB, plus 57 KB at a speed other than normal
- Stack: 8.3 KB for MP3, 7.5 KB for Opus, less than 3 KB for the other formats

The stack values come from the ESP32-S31 modules in the QEMU emulator. We did not measure HE-AAC.

## File format

A `.cpm` file contains a header (`CpmFileHeader`), the code and data, and a list of addresses to adjust. `build.py`
links each module at three addresses to make this list. A 32-bit value that differs between the first two results goes
into the list. The third result proves that the loader can adjust each value with one addition. If it cannot, the build
stops.

The ESP32-S3 shows the same PSRAM memory on the data bus and on the instruction bus, so the code runs where it is. The
ESP32-S31 has one address range for both. The C library for the ESP32-S31 contains instructions that hold only the
upper 20 bits of an address. For this reason, a module always starts at a multiple of 4 KB, which keeps the lower 12
bits the same.

## Add a book format

1. Make a folder with a `module.json` and a `CpmFormat cpmFormat` (see `sdk/Runtime.h`).
2. In the firmware, add the file extension to `BOOK_MODULE_FORMATS` in `lib/BookModule/BookModuleSupport.h`.
3. Add a test to the `tests` folder.

## Add an audio format

1. Copy the codec to `rbcodec`, from the Rockbox version that `rbcodec/PROVENANCE.md` names.
2. List the new files in `rbcodec/PROVENANCE.md`.
3. Add the codec to `CpmAudioCodec` and to `codec_of_afmt()` in `audio/CodecHost.c`.
4. Make a folder with a `module.json` that lists the sources and flags of the codec. The `SOURCES` and `.make` files of
   the codec give them. `audio/rbcodec.json` has the parts that all audio modules share.
5. Add a file to `FILES` in `tests/test_audio_modules.py`.

## License

The code in this repository uses the GNU General Public License, version 3 or later (`LICENSE`). Third-party code keeps
its own license, and each of these licenses permits use in a GPL-3.0 program. Thus each `.cpm` file as a whole is under
GPL-3.0 or later. The fonts in `pdf/fonts` keep the SIL Open Font License.

If you distribute `.cpm` files, you must do these things:

- Include `LICENSE`, the `licenses` folder and `pdf/fonts/OFL.txt`.
- Offer the source code of the modules.

`licenses/third-party.txt` lists the third-party code in each module. Some code came from CrossPoint Reader under the
MIT license, and `licenses/MIT-CrossPoint.txt` keeps that notice.
