#!/usr/bin/env python3
"""Build the modules (README.md).

  ./build.py                       every module, for the ESP32-S3
  ./build.py pdf fb2               only these
  ./build.py --target esp32s31     for another chip
  ./build.py --host                native shared libraries, for the host tests

Output: build/<target>/. Third-party sources are downloaded once to build/deps and checked against deps.json.
"""

import argparse
import concurrent.futures
import hashlib
import json
import os
import re
import shutil
import ssl
import struct
import subprocess
import sys
import tarfile
import urllib.request
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "build"
ABI_DIR = ROOT / "abi"

MAGIC, ABI_VERSION, ARCH_ESP32S3, ARCH_ESP32S31, ALIGNMENT, MAX_MEMORY = (
    int(re.search(rf"#define CPM_{name} (\w+?)u\b", (ABI_DIR / "BookModuleAbi.h").read_text())[1], 0)
    for name in ("FILE_MAGIC", "ABI_VERSION", "ARCH_ESP32S3", "ARCH_ESP32S31", "IMAGE_ALIGNMENT", "MAX_MEMORY_BYTES"))
# What the firmware asks a module for: the file that builds the function table, and the version in the file header.
INTERFACES = {
    "book": ("sdk/Book.cpp", ABI_VERSION),
    "audio": ("audio/Audio.cpp",
              int(re.search(r"#define CPM_AUDIO_ABI_VERSION (\w+?)u\b", (ABI_DIR / "AudioModuleAbi.h").read_text())[1], 0)),
}
HEADER = struct.Struct("<IHHIIIIII16s16s")
# Distances from the link address of the other two links. Any multiple of ALIGNMENT whose lower 16 bits are not 0.
OTHER_DISTANCE = 0x151000
CHECK_DISTANCE = -0xD5D000
assert OTHER_DISTANCE % ALIGNMENT == CHECK_DISTANCE % ALIGNMENT == 0
OFFSET_MASK = 0x01FFFFFF  # the code and data buses share these address bits

WARNINGS = ["-Wall", "-Wextra", "-Werror"]
TARGETS = {
    "esp32s3": {
        "arch": ARCH_ESP32S3,
        "package": "toolchain-xtensa-esp-elf",
        "prefix": "xtensa-esp32s3-elf-",
        "flags": ["-mlongcalls", "-mdisable-hardware-atomics"],
        "base": 0x3D000000,
        "instruction_bus": 0x06000000,
        # A longjmp() that is safe when a task switch interrupts it; newlib's is not.
        "deps": {"esp-longjmp": {"sources": ["esp_rom_longjmp.S"], "include": [ROOT / "sdk" / "esp32s3"]}},
    },
    # The instruction set of the firmware without Espressif's own extensions. Code finds addresses relative to itself
    # (medany); only the ready-made C library contains them.
    "esp32s31": {
        "arch": ARCH_ESP32S31,
        "package": "toolchain-riscv32-esp",
        "prefix": "riscv32-esp-elf-",
        "flags": ["-march=rv32imafcb_zicsr_zifencei_zaamo_zalrsc_zcb_zcmp_zcmt", "-mabi=ilp32f", "-mno-cm-popret",
                  "-mcmodel=medany", "-mno-relax", "-msmall-data-limit=0"],
        "base": 0x51000000,
        "instruction_bus": 0,
    },
}
DEVICE_FLAGS = ["-O2", "-ffunction-sections", "-fdata-sections", "-fno-jump-tables", "-fno-common", "-fstack-usage",
                "-DCPM_DEVICE=1", "-DCPM_OWN_HEAP=1", "-D_GNU_SOURCE",
                f"-ffile-prefix-map={ROOT}=."]  # assert() stores file names
HOST_FLAGS = ["-O1", "-g", "-fPIC", "-fno-omit-frame-pointer", "-fvisibility=hidden"]
MAX_STACK_FRAME = 20 * 1024
CXX_FLAGS = ["-std=gnu++2a", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics", "-fno-use-cxa-atexit"]


def fetch(name):
    """Return the unpacked source folder of a pinned dependency."""
    dep = json.loads((ROOT / "deps.json").read_text())[name]
    patch = (ROOT / dep["patch"]).read_bytes() if "patch" in dep else b""
    folder = OUT / "deps" / f"{name}-{hashlib.sha256(dep['sha256'].encode() + patch).hexdigest()[:12]}"
    if folder.is_dir():
        return folder
    print(f"  GET {dep['url']}")
    # Some proxy certificates fail the strict form check that Python 3.13 added; the chain is still verified.
    context = ssl.create_default_context()
    context.verify_flags &= ~ssl.VERIFY_X509_STRICT
    with urllib.request.urlopen(dep["url"], timeout=120, context=context) as response:
        data = response.read()
    if hashlib.sha256(data).hexdigest() != dep["sha256"]:
        sys.exit(f"{name}: checksum mismatch, not using {dep['url']}")
    partial = folder.with_suffix(f".{os.getpid()}")
    partial.mkdir(parents=True)
    if dep["url"].endswith(".tar.gz"):
        archive = partial / "archive.tar.gz"
        archive.write_bytes(data)
        with tarfile.open(archive) as tar:
            tar.extractall(partial / "x", filter="data")
        archive.unlink()
        (top,) = (partial / "x").iterdir()
        if patch:
            subprocess.run(["patch", "-p1", "--fuzz=0", "--quiet", "-d", top], input=patch, check=True)
        source = top
    else:
        (partial / dep["url"].rsplit("/", 1)[1]).write_bytes(data)
        source = partial
    try:
        source.rename(folder)
    except OSError:  # another build was faster
        if not folder.is_dir():
            raise
    shutil.rmtree(partial, ignore_errors=True)
    return folder


def find_toolchain(name, target):
    override = os.environ.get("CPM_TOOLCHAIN")
    candidates = [Path(override)] if override else sorted(
        Path.home().glob(f".platformio*/packages/{target['package']}/bin"))
    for folder in candidates:
        # An older compiler does not know every instruction set.
        compiler = folder / f"{target['prefix']}gcc"
        if compiler.exists() and not subprocess.run([compiler, *target["flags"], "-E", "-x", "c", os.devnull],
                                                    capture_output=True).returncode:
            print(f"  {folder}")
            return str(folder / target["prefix"])
    sys.exit(f"{name} toolchain not found. Build a firmware for this chip once with pio, or set CPM_TOOLCHAIN.")


def run(command):
    result = subprocess.run([str(part) for part in command], capture_output=True, text=True)
    if result.returncode:
        sys.exit(f"{' '.join(map(str, command))}\n{result.stdout}{result.stderr}")
    if result.stderr.strip():
        print(result.stderr, file=sys.stderr)


def rbcodec_sources(config):
    """List (source, options) of the Rockbox code in an audio module: the common parts, then those of the codec."""
    common = json.loads((ROOT / "audio" / "rbcodec.json").read_text())
    shared = [ROOT / item for item in common["include"]]
    # Our own file on top of rbcodec. Warnings in the Rockbox headers are not ours.
    sources = [(ROOT / "audio" / "CodecHost.c",
                [*WARNINGS, *(f"-D{item}" for item in common["defines"]), *(f"-isystem{item}" for item in shared)])]
    for part in common["parts"] + config["parts"]:
        folder = ROOT / part["folder"]
        options = ["-w", "-fno-strict-aliasing", *(f"-D{item}" for item in common["defines"] + part.get("defines", []))]
        if "force_include" in part:
            options += ["-include", ROOT / part["force_include"]]
        for source in (folder / item for item in part["sources"]):
            # Libraries have headers with the same name as others, so their own folders come first.
            folders = [source.parent, *(ROOT / item for item in part.get("include", [])), *shared]
            sources.append((source, options + [f"-I{item}" for item in folders]))
    return sources


def compile_jobs(module, config, deps, prefix, flags, objects):
    """List (command, object) pairs for one module."""
    folder = ROOT / module
    includes = [ABI_DIR, ROOT / "sdk", folder]
    interface = config.get("interface", "book")
    table, version = INTERFACES[interface]
    sources = [(ROOT / name, WARNINGS) for name in ("sdk/Runtime.cpp", "sdk/Libc.c", table)]
    sources += [(folder / name, WARNINGS) for name in config.get("sources", [])]
    if interface == "audio":
        sources += rbcodec_sources(config)
    for name, path in config.get("embed", {}).items():
        # Read as `extern const uint8_t embedded_<name>[], embedded_<name>_end[];`
        listing = objects / f"embed-{name}.S"
        listing.write_text(f'.section .rodata.embedded_{name}, "a"\n.balign 4\n'
                           f'.global embedded_{name}, embedded_{name}_end\n'
                           f'embedded_{name}: .incbin "{folder / path}"\nembedded_{name}_end:\n.balign 4\n')
        sources.append((listing, []))
    for name, dep in deps.items():
        base = fetch(name)
        includes += [base / item for item in dep.get("include", ["."])]
        sources += [(base / item, ["-w", "-fno-strict-aliasing"]) for item in dep.get("sources", [])]
    defines = [f"-DCPM_INTERFACE_VERSION={version}", *(f"-D{item}" for item in config.get("defines", []))]
    if interface == "audio":
        defines.append(f"-DAUDIO_CODEC={config['codec']}")
    jobs = []
    for index, (source, extra) in enumerate(sources):
        cxx = source.suffix == ".cpp"
        target = objects / f"{index:02}-{source.stem}.o"
        jobs.append(([prefix + ("g++" if cxx else "gcc"), *flags, *(CXX_FLAGS if cxx else ["-std=gnu11"]), *extra,
                      *defines, *(f"-I{item}" for item in includes), "-c", source, "-o", target], target))
    return jobs


def read_image(elf):
    """Return (image, memory size, entry offset) of a linked module."""
    data = elf.read_bytes()
    entry, _, section_table = struct.unpack_from("<III", data, 24)
    entry_size, count, _ = struct.unpack_from("<HHH", data, 46)
    parts, memory = [], 0
    for index in range(count):
        _, kind, flags, address, offset, size = struct.unpack_from("<IIIIII", data, section_table + index * entry_size)
        if not flags & 2 or not size:  # SHF_ALLOC
            continue
        start = address & OFFSET_MASK
        memory = max(memory, start + size)
        if kind != 8:  # SHT_NOBITS
            parts.append((start, data[offset:offset + size]))
    first = min(start for start, _ in parts)
    image = bytearray(max(start + len(part) for start, part in parts) - first)
    for start, part in parts:
        image[start - first:start - first + len(part)] = part
    image += bytes(-len(image) % 4)
    return bytes(image), (memory - first + 15) & ~15, (entry & OFFSET_MASK) - first


def link(target, prefix, objects, elf, base):
    # RISC-V has no register windows, so newlib's longjmp() is safe there.
    wrap = ["-Wl,--wrap=longjmp"] if target["arch"] == ARCH_ESP32S3 else []
    run([prefix + "g++", *target["flags"], "-nostartfiles", "-static", "-Wl,--gc-sections",
         "-Wl,--no-warn-rwx-segments", f"-Wl,--defsym=CPM_BASE={base:#x}",
         f"-Wl,--defsym=CPM_IBUS={target['instruction_bus']:#x}", "-Wl,-z,max-page-size=16",
         f"-T{ROOT / 'sdk' / 'module.ld'}", *wrap, *objects, "-Wl,--start-group", "-lc", "-lm", "-lgcc",
         "-Wl,--end-group", f"-Wl,-Map={elf.with_suffix('.map')}", "-o", elf])
    return read_image(elf)


def check_code(name, target, prefix, objects, elf):
    """Stop at a function that needs more stack than the firmware's worker can spare, or, on the ESP32-S3, without
    ESP-IDF's longjmp()."""
    linked = subprocess.run([prefix + "nm", elf], capture_output=True, text=True, check=True).stdout
    # newlib's stays in the image as a neighbor of setjmp(), but --wrap leaves no call to it.
    if target["arch"] == ARCH_ESP32S3 and not re.search(r" T __wrap_longjmp$", linked, re.M):
        sys.exit(f"{name}: not linked with ESP-IDF's longjmp()")
    for path in objects:
        usage = path.with_suffix(".su")
        for line in usage.read_text().splitlines() if usage.exists() else ():
            place, size, _ = line.split("\t")
            if int(size) > MAX_STACK_FRAME and re.findall(r"\w+", place.split("(")[0])[-1] in linked:
                sys.exit(f"{name}: {place} needs {size} bytes of stack")


def pack(name, version, interface, target, prefix, objects, work, out):
    """Link at three addresses. Two give the relocation list, the third proves it."""
    base = target["base"]
    bases = (base, base + OTHER_DISTANCE, base + CHECK_DISTANCE)
    with concurrent.futures.ThreadPoolExecutor() as pool:
        links = list(pool.map(lambda at: link(target, prefix, objects, work / f"{name}-{at:x}.elf", at), bases))
    check_code(name, target, prefix, objects, work / f"{name}-{base:x}.elf")
    (image, memory, entry), (other, *_), (check, *_) = links
    if not len(image) == len(other) == len(check):
        sys.exit(f"{name}: the layout depends on the load address")
    if memory > MAX_MEMORY:
        sys.exit(f"{name}: {memory:,} bytes, the firmware loads up to {MAX_MEMORY:,}")
    # RISC-V instructions start at any even offset. The lower half of a moved word always differs.
    relocations, offset = [], 0
    while offset < len(image):
        moved = image[offset:offset + 2] != other[offset:offset + 2]
        if moved:
            relocations.append(offset)
        offset += 4 if moved else 2

    def relocated(distance):
        result = bytearray(image + bytes(2))
        for offset in relocations:
            word, = struct.unpack_from("<I", result, offset)
            struct.pack_into("<I", result, offset, (word + distance) & 0xFFFFFFFF)
        return bytes(result[:len(image)])

    if relocated(OTHER_DISTANCE) != other or relocated(CHECK_DISTANCE) != check:
        sys.exit(f"{name}: the loader cannot relocate an address by adding to one 32-bit word")
    body = image + struct.pack(f"<{len(relocations)}I", *relocations)
    header = HEADER.pack(MAGIC, INTERFACES[interface][1], target["arch"], base, len(image), memory, entry, len(relocations),
                         zlib.crc32(body), name.encode(), version.encode())
    path = out / f"{name}.cpm"
    path.write_bytes(header + body)
    print(f"  {path.relative_to(ROOT)}: {path.stat().st_size:,} bytes, {memory:,} in PSRAM, "
          f"{len(relocations):,} relocations")


def main():
    names = sorted(path.parent.name for path in ROOT.glob("*/module.json"))
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("modules", nargs="*", metavar="module", help=", ".join(names))
    parser.add_argument("--target", choices=TARGETS, default="esp32s3", help="chip of the reader")
    parser.add_argument("--host", action="store_true", help="build native shared libraries")
    parser.add_argument("--sanitize", action="store_true", help="with --host: address and undefined-behavior checks")
    args = parser.parse_args()
    unknown = set(args.modules) - set(names)
    if unknown:
        parser.error(f"unknown module: {', '.join(sorted(unknown))}")

    target = TARGETS[args.target]
    out = OUT / ("host" if args.host else args.target)
    prefix = os.environ.get("CPM_HOST_PREFIX", "") if args.host else find_toolchain(args.target, target)
    flags = list(HOST_FLAGS if args.host else target["flags"] + DEVICE_FLAGS)
    if args.sanitize:
        flags += ["-fsanitize=address,undefined", "-fno-sanitize=alignment"]
    elif args.host:
        # The module must use its own malloc(), not the one of the program that loads it.
        flags += ["-DCPM_OWN_HEAP=1", "-Wl,-Bsymbolic"]

    configs = {name: json.loads((ROOT / name / "module.json").read_text()) for name in args.modules or names}
    jobs = {}
    for name, config in configs.items():
        objects = out / "obj" / name
        shutil.rmtree(objects, ignore_errors=True)
        objects.mkdir(parents=True)
        deps = config.get("deps", {}) | ({} if args.host else target.get("deps", {}))
        jobs[name] = compile_jobs(name, config, deps, prefix, flags, objects)
    with concurrent.futures.ThreadPoolExecutor(max(1, (os.cpu_count() or 2) - 2)) as pool:
        list(pool.map(run, [command for module in jobs.values() for command, _ in module]))
    for name, config in configs.items():
        objects = [path for _, path in jobs[name]]
        if args.host:
            path = out / f"{name}.so"
            run([prefix + "g++", "-shared", *flags, *objects, "-lm", "-o", path])
            print(f"  {path.relative_to(ROOT)}")
        else:
            pack(name, config["version"], config.get("interface", "book"), target, prefix, objects, out / "obj" / name, out)


if __name__ == "__main__":
    main()
