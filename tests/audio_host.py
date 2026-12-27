"""Run an audio module on the host, the way a player does (abi/AudioModuleAbi.h).

Build the modules first: ./build.py --host
"""

import ctypes as c

from module_host import STATUS, Loaded, ModuleError, ReadAt, Source

ABI_VERSION = 0x4101
CODECS = ("unknown", "mpa", "vorbis", "flac", "aac", "opus", "wav")  # by CpmAudioCodec; the names of the modules

PcmWrite = c.CFUNCTYPE(c.c_uint32, c.c_void_p, c.c_void_p, c.c_uint32)
PcmWait = c.CFUNCTYPE(None, c.c_void_p)


class Tags(c.Structure):
    _fields_ = [("duration_ms", c.c_uint32), ("sample_rate", c.c_uint32), ("bitrate", c.c_uint32),
                ("chapters", c.c_uint32), ("track", c.c_uint16), ("year", c.c_uint16), ("codec", c.c_uint32),
                ("title", c.c_char * 64), ("artist", c.c_char * 64), ("album", c.c_char * 64)]


class Chapter(c.Structure):
    _fields_ = [("start_ms", c.c_uint32), ("title", c.c_char * 48)]


class Position(c.Structure):
    _fields_ = [("elapsed_ms", c.c_uint32), ("sample_rate", c.c_uint32), ("channels", c.c_uint32)]


class Sink(c.Structure):
    _fields_ = [("ctx", c.c_void_p), ("write", PcmWrite), ("wait", PcmWait)]


class AudioModule(c.Structure):
    _fields_ = [("abi", c.c_uint32), ("codec", c.c_uint32),
                ("read_tags", c.CFUNCTYPE(c.c_int, c.POINTER(Source), c.c_char_p, c.POINTER(Tags))),
                ("open", c.CFUNCTYPE(c.c_int, c.POINTER(Source), c.c_char_p, c.POINTER(Tags))),
                ("read_chapters", c.CFUNCTYPE(c.c_int, c.c_uint32, c.c_uint32, c.POINTER(Chapter),
                                              c.POINTER(c.c_uint32))),
                ("decode", c.CFUNCTYPE(c.c_int, c.POINTER(Sink))),
                ("seek", c.CFUNCTYPE(None, c.c_uint32)),
                ("seek_done", c.CFUNCTYPE(c.c_bool)),
                ("stop", c.CFUNCTYPE(None)),
                ("set_speed", c.CFUNCTYPE(c.c_int, c.c_uint32)),
                ("position", c.CFUNCTYPE(None, c.POINTER(Position))),
                ("shutdown", c.CFUNCTYPE(None))]


class Player(Loaded):
    """One audio module. Plays one track after another."""

    def __init__(self, name):
        super().__init__(name, ABI_VERSION, AudioModule)
        self.sources = {}

    def _source(self, slot, data, fail_at=None):
        def read_at(_ctx, offset, out, count):
            if fail_at is not None and offset + count > fail_at:
                return -1
            part = data[offset:offset + count]
            c.memmove(out, part, len(part))
            return len(part)

        callback = ReadAt(read_at)
        self.sources[slot] = (Source(None, None, len(data), callback), callback)
        return c.byref(self.sources[slot][0])

    def read_tags(self, data, file_name):
        tags = Tags()
        self._check(self.module.read_tags(self._source("probe", data), file_name.encode(), c.byref(tags)))
        return tags

    def open(self, data, file_name, fail_at=None):
        self.tags = Tags()
        self._check(self.module.open(self._source("track", data, fail_at), file_name.encode(), c.byref(self.tags)))
        return self.tags

    def chapters(self, first=0, count=32):
        found, written = (Chapter * count)(), c.c_uint32()
        self._check(self.module.read_chapters(first, count, found, c.byref(written)))
        return [(item.start_ms, item.title.decode()) for item in found[:written.value]]

    def position(self):
        position = Position()
        self.module.position(c.byref(position))
        return position

    def decode(self, on_audio=None, take=None):
        """The decoded track as interleaved 16-bit stereo. on_audio(frames so far) runs before each block.

        take: the most frames that the player accepts at a time, after which the module has to wait."""
        parts, frames, full = [], 0, False
        self.waits = 0
        self.errors = []

        def write(_ctx, data, count):
            nonlocal frames, full
            if self.module.seek_done():
                parts.clear()
            try:
                if on_audio:
                    on_audio(frames)
            except Exception as error:  # ctypes would only print it
                self.errors.append(error)
            if full:
                return 0
            if take is not None:
                full = count >= take
                count = min(count, take)
            parts.append(c.string_at(data, count * 4))
            frames += count
            return count

        def wait(_ctx):
            nonlocal full
            full = False
            self.waits += 1

        sink = Sink(None, PcmWrite(write), PcmWait(wait))
        status = self.module.decode(c.byref(sink))
        if self.errors:
            raise self.errors[0]
        self.partial = b"".join(parts)
        self._check(status)
        return self.partial

    def set_speed(self, permille):
        self._check(self.module.set_speed(permille))


__all__ = ["ABI_VERSION", "CODECS", "STATUS", "ModuleError", "Player"]
