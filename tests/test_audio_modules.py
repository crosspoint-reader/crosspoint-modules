"""Host tests of the audio modules (README.md).

Run with python3 tests/test_audio_modules.py. Builds the modules with the host compiler first.
The test files are made with ffmpeg.
"""

import array
import math
import os
import random
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from audio_host import CODECS, ModuleError, Player
from module_host import ROOT

CHAPTERS = """;FFMETADATA1
title=Test Audiobook
artist=A Narrator
album=A Series
date=2026
[CHAPTER]
TIMEBASE=1/1000
START=0
END=1000
title=Chapter One
[CHAPTER]
TIMEBASE=1/1000
START=1000
END=2000
title=Chapter Two
[CHAPTER]
TIMEBASE=1/1000
START=2000
END=3000
title=Chapter Three
"""
BOOK = ["-i", "chapters.txt", "-map_metadata", "1"]
# name: (module, tone in Hz, sample rate, channels, seconds, ffmpeg options)
FILES = {
    "tone.wav": ("wav", 1000, 44100, 2, 3.0, []),
    "tone.mp3": ("mpa", 1000, 44100, 2, 3.0, ["-c:a", "libmp3lame", "-b:a", "128k"]),
    "tone.ogg": ("vorbis", 1000, 44100, 2, 3.0, ["-c:a", "libvorbis", "-q:a", "5"]),
    "tone.flac": ("flac", 1000, 44100, 2, 3.0, ["-c:a", "flac"]),
    "tone.m4a": ("aac", 1000, 44100, 2, 3.0, ["-c:a", "aac", "-b:a", "128k"]),
    # opus.c leaves out the last packet: rbcodec/PROVENANCE.md, "Known upstream behaviour".
    "tone.opus": ("opus", 1000, 48000, 2, 2.9935, ["-c:a", "libopus", "-b:a", "96k"]),
    "mono.mp3": ("mpa", 440, 22050, 1, 2.0, ["-c:a", "libmp3lame", "-b:a", "64k"]),
    "mono.flac": ("flac", 440, 22050, 1, 2.0, ["-c:a", "flac"]),
    "mono.ogg": ("vorbis", 440, 22050, 1, 2.0, ["-c:a", "libvorbis", "-q:a", "2"]),
    "alaw.wav": ("wav", 440, 22050, 1, 2.0, ["-c:a", "pcm_alaw"]),
    "u8.wav": ("wav", 440, 22050, 1, 2.0, ["-c:a", "pcm_u8"]),
    "high.flac": ("flac", 2000, 48000, 2, 2.0, ["-c:a", "flac"]),
    "book.m4b": ("aac", 1000, 44100, 2, 3.0, BOOK + ["-c:a", "aac", "-b:a", "64k"]),
    "book.mp3": ("mpa", 1000, 44100, 2, 3.0, BOOK + ["-id3v2_version", "3", "-c:a", "libmp3lame", "-b:a", "64k"]),
    "other.wma": ("unknown", 1000, 44100, 2, 3.0, ["-c:a", "wmav2"]),
}
audio = {}


def setUpModule():
    names = [name for name in CODECS if name != "unknown"]
    if not os.environ.get("CPM_TEST_NO_BUILD"):
        subprocess.run([sys.executable, ROOT / "build.py", "--host", *names], check=True)
    with tempfile.TemporaryDirectory() as folder:
        Path(folder, "chapters.txt").write_text(CHAPTERS)
        for name, (_, tone, rate, channels, seconds, options) in FILES.items():
            source = f"sine=frequency={tone}:sample_rate={rate}:duration={math.ceil(seconds)}"
            subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-f", "lavfi", "-i", source,
                            *(options[:2] if options[:1] == ["-i"] else []), "-ac", str(channels),
                            *(options[2:] if options[:1] == ["-i"] else options), name], cwd=folder, check=True)
            audio[name] = Path(folder, name).read_bytes()


def play(name, **options):
    player = Player(FILES[name][0])
    player.open(audio[name], name)
    return player.decode(**options)


def tone_of(pcm, rate):
    """(frequency by zero crossings, root mean square) of the left channel, without the start and the end."""
    left = array.array("h", pcm)[::2]
    middle = left[len(left) // 4:len(left) * 3 // 4]
    crossings = sum((a < 0) != (b < 0) for a, b in zip(middle, middle[1:]))
    return crossings * rate / 2 / len(middle), math.sqrt(sum(v * v for v in middle) / len(middle))


class DecodeTest(unittest.TestCase):
    def test_every_format(self):
        for name, (module, tone, rate, channels, seconds, _) in FILES.items():
            if module == "unknown":
                continue
            with self.subTest(name):
                player = Player(module)
                tags = player.open(audio[name], name)
                self.assertEqual((CODECS[tags.codec], tags.sample_rate), (module, rate))
                pcm = player.decode()
                position = player.position()
                self.assertEqual((position.sample_rate, position.channels), (rate, channels))
                self.assertAlmostEqual(len(pcm) / 4 / rate, seconds, delta=0.02)
                frequency, level = tone_of(pcm, rate)
                self.assertAlmostEqual(frequency, tone, delta=tone * 0.03)
                self.assertTrue(500 < level < 20000, level)

    def test_lossless(self):
        source = audio["tone.wav"]
        samples = source[source.index(b"data") + 8:]
        self.assertEqual(play("tone.wav"), samples)
        self.assertEqual(play("tone.flac"), samples)

    def test_a_full_player_makes_the_decoder_wait(self):
        for name in ("tone.mp3", "tone.ogg", "tone.flac", "tone.m4a", "tone.opus", "tone.wav"):
            with self.subTest(name):
                player = Player(FILES[name][0])
                player.open(audio[name], name)
                self.assertEqual(player.decode(take=700), play(name))
                self.assertGreater(player.waits, 50)

    def test_speed(self):
        for permille, seconds in ((1500, 2.0), (700, 4.2857)):
            player = Player("mpa")
            player.open(audio["tone.mp3"], "tone.mp3")
            player.set_speed(permille)
            pcm = player.decode()
            self.assertAlmostEqual(len(pcm) / 4 / 44100, seconds, delta=0.05)
            self.assertAlmostEqual(tone_of(pcm, 44100)[0], 1000, delta=30)
            for wrong in (499, 2001):
                self.assertRaises(ModuleError, player.set_speed, wrong)

    def test_seek(self):
        full = play("tone.flac")
        player = Player("flac")
        player.open(audio["tone.flac"], "tone.flac")
        player.module.seek(1500)
        self.assertEqual(player.decode(), full[1500 * 441 // 10 * 4:])
        for name, tolerance in (("tone.mp3", 0.05), ("tone.m4a", 0.05), ("tone.wav", 0.001)):
            with self.subTest(name):
                player = Player(FILES[name][0])
                player.open(audio[name], name)
                sought = []

                def seek_once(frames):
                    if frames > 20000 and not sought:
                        sought.append(frames)
                        player.module.seek(1500)

                self.assertAlmostEqual(len(player.decode(seek_once)) / 4 / 44100, 1.5, delta=tolerance)

    def test_stop_and_next_track(self):
        player = Player("mpa")
        for _ in range(3):
            player.open(audio["tone.mp3"], "tone.mp3")
            pcm = player.decode(lambda frames: frames > 20000 and player.module.stop())
            self.assertLess(len(pcm) // 4, 40000)
        player.open(audio["mono.mp3"], "mono.mp3")
        self.assertEqual(player.decode(), play("mono.mp3"))
        with self.assertRaises(ModuleError) as caught:
            player.decode()
        self.assertEqual(caught.exception.status, "not found")


class TagsTest(unittest.TestCase):
    def test_audiobook(self):
        for name in ("book.m4b", "book.mp3"):
            with self.subTest(name):
                player = Player(FILES[name][0])
                tags = player.open(audio[name], name)
                self.assertEqual((tags.title, tags.artist, tags.album), (b"Test Audiobook", b"A Narrator", b"A Series"))
                self.assertAlmostEqual(tags.duration_ms, 3000, delta=60)
                self.assertEqual(tags.chapters, 3)
                chapters = [(0, "Chapter One"), (1000, "Chapter Two"), (2000, "Chapter Three")]
                self.assertEqual(player.chapters(), chapters)
                self.assertEqual(player.chapters(1, 1), chapters[1:2])
                self.assertEqual(player.chapters(3), [])

    def test_every_module_names_every_format(self):
        for module in CODECS[1:]:
            player = Player(module)
            for name, (codec, *_) in FILES.items():
                with self.subTest(module=module, file=name):
                    self.assertEqual(CODECS[player.read_tags(audio[name], name).codec], codec)

    def test_wrong_module(self):
        player = Player("vorbis")
        for name in ("tone.opus", "tone.mp3", "other.wma"):
            with self.assertRaises(ModuleError) as caught:
                player.open(audio[name], name)
            self.assertEqual(caught.exception.status, "unsupported")
            self.assertEqual(CODECS[player.tags.codec], FILES[name][0])
        player.open(audio["tone.ogg"], "tone.ogg")
        self.assertEqual(player.decode(), play("tone.ogg"))

    def test_other_calls_while_playing(self):
        for name in ("book.m4b", "book.mp3", "tone.flac", "tone.ogg", "tone.opus", "tone.wav"):
            with self.subTest(name):
                player = Player(FILES[name][0])
                player.open(audio[name], name)

                def look(_frames):
                    self.assertEqual(player.read_tags(audio["book.mp3"], "book.mp3").title, b"Test Audiobook")
                    self.assertRaises(ModuleError, player.read_tags, bytes(5000), "zero.mp3")
                    self.assertEqual(len(player.chapters()), 3 if name.startswith("book") else 0)

                self.assertEqual(player.decode(look), play(name))


class FailureTest(unittest.TestCase):
    def test_card_removed(self):
        player = Player("mpa")
        player.open(audio["tone.mp3"], "tone.mp3", fail_at=20000)
        with self.assertRaises(ModuleError) as caught:
            player.decode()
        self.assertEqual(caught.exception.status, "I/O error")
        self.assertGreater(len(player.partial), 100000)
        player.open(audio["tone.mp3"], "tone.mp3")
        self.assertEqual(player.decode(), play("tone.mp3"))

    def test_out_of_memory(self):
        player = Player("aac")
        player.memory_limit = 500000
        for status in ("no memory", "damaged"):  # the module stays closed after it
            with self.assertRaises(ModuleError) as caught:
                player.open(audio["tone.m4a"], "tone.m4a")
            self.assertEqual(caught.exception.status, status)

    def test_firmware_stops_the_module(self):
        player = Player("mpa")
        player.stop_at = 0
        with self.assertRaises(ModuleError) as caught:
            player.read_tags(audio["tone.mp3"], "tone.mp3")
        self.assertEqual(caught.exception.status, "stopped")

    def test_shutdown_releases_everything(self):
        for name in ("tone.mp3", "tone.ogg", "tone.flac", "tone.m4a", "tone.opus", "tone.wav"):
            with self.subTest(name):
                player = Player(FILES[name][0])
                player.open(audio[name], name)
                player.set_speed(1500)
                player.decode()
                self.assertGreater(sum(player.live.values()), 1 << 20)
                player.module.shutdown()
                self.assertEqual(player.live, {})

    def test_damaged_files(self):
        noise = random.Random(1)
        with self.assertRaises(ModuleError) as caught:
            Player("mpa").open(noise.randbytes(20000), "noise.mp3")
        self.assertEqual(caught.exception.status, "damaged")
        with self.assertRaises(ModuleError):  # the index of the file is at its end
            Player("aac").open(audio["book.m4b"][:8000], "book.m4b")
        for name in ("tone.mp3", "tone.flac"):
            player = Player(FILES[name][0])
            player.open(audio[name][:len(audio[name]) * 2 // 5], name)
            self.assertTrue(play(name).startswith(player.decode()[:100000]))


if __name__ == "__main__":
    unittest.main()
