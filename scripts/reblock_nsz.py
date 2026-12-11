"""Stream a solid NSZ into a separate, seekable NSZ. Requires python-zstandard."""
import argparse
import os
from pathlib import Path
import struct
import tempfile

import zstandard as zstd

BLOCK = 1 << 20
HEAD = 0x4000


def take(src, size):
    data = src.read(size)
    if len(data) != size:
        raise ValueError("truncated input")
    return data


def copy_bytes(src, dst, size):
    while size:
        chunk = take(src, min(BLOCK, size))
        dst.write(chunk)
        size -= len(chunk)


def convert_entry(src, dst, size):
    start = src.tell()
    if size < HEAD + 16:
        raise ValueError("short NCZ")
    header = take(src, HEAD + 16)
    magic, count = struct.unpack_from("<8sQ", header, HEAD)
    if magic != b"NCZSECTN" or not 1 <= count <= 4096 or size < len(header) + 64 * count + 8:
        raise ValueError("unsupported NCZ header")
    sections = take(src, count * 64)
    end = None
    for off, length in struct.iter_unpack("<QQ48x", sections):
        if length:
            if end is not None and end != off:
                raise ValueError("discontinuous NCZ sections")
            end = off + length
    if end is None or not HEAD < end <= (64 << 30):
        raise ValueError("unexpected NCZ size")
    if take(src, 8) == b"NCZBLOCK":
        src.seek(start)
        copy_bytes(src, dst, size)
        return
    src.seek(-8, 1)
    dst.write(header)
    dst.write(sections)
    body = end - HEAD
    blocks = (body + BLOCK - 1) // BLOCK
    dst.write(struct.pack("<8sBBBBIQ", b"NCZBLOCK", 2, 1, 0, 20, blocks, body))
    table = dst.tell()
    dst.seek(4 * blocks, 1)
    sizes = []
    compressor = zstd.ZstdCompressor(level=3)

    # Check the frame terminator as well as the decoded size. Small input chunks
    # bound the memory used even for a frame full of repeated-byte blocks.
    decoder = zstd.ZstdDecompressor(max_window_size=1 << 27).decompressobj()
    buf = bytearray()
    remaining = start + size - src.tell()
    while remaining:
        chunk = take(src, min(1024, remaining))
        remaining -= len(chunk)
        buf.extend(decoder.decompress(chunk))
        if len(buf) > body:
            raise ValueError("oversized NCZ body")
        consumed = 0
        while len(buf) - consumed >= min(body, BLOCK) and body:
            n = min(body, BLOCK)
            raw = memoryview(buf)[consumed:consumed + n]
            packed = compressor.compress(raw)
            if len(packed) < n:
                dst.write(packed)
                sizes.append(len(packed))
            else:
                dst.write(raw)
                sizes.append(n)
            del raw
            consumed += n
            body -= n
        if consumed:
            del buf[:consumed]
        if decoder.eof and (decoder.unused_data or remaining):
            raise ValueError("trailing data after NCZ frame")
    if not decoder.eof or body:
        raise ValueError("truncated NCZ frame")
    pos = dst.tell()
    dst.seek(table)
    dst.write(struct.pack(f"<{blocks}I", *sizes))
    dst.seek(pos)


def reblock(source, output):
    if output.exists():
        raise FileExistsError(output)
    with source.open("rb") as src, tempfile.NamedTemporaryFile(dir=output.parent) as dst:
        header = take(src, 16)
        magic, count, names_size = struct.unpack("<4sII4x", header)
        if magic != b"PFS0" or not 1 <= count <= 65536 or names_size > 8 << 20:
            raise ValueError("expected NSZ (PFS0)")
        entries = bytearray(take(src, count * 24))
        names = take(src, names_size)
        base = src.tell()
        length = os.fstat(src.fileno()).st_size
        dst.write(header)
        dst.write(entries)
        dst.write(names)
        last = 0
        for i in range(count):
            off, size, name = struct.unpack_from("<QQI", entries, i * 24)
            if off < last or base + off + size > length or name >= names_size:
                raise ValueError("invalid PFS0 entry")
            last = off + size
            filename = names[name:names.index(b"\0", name)]
            src.seek(base + off)
            pos = dst.tell()
            if filename.lower().endswith(b".ncz"):
                convert_entry(src, dst, size)
            else:
                copy_bytes(src, dst, size)
            struct.pack_into("<QQ", entries, i * 24, pos - base, dst.tell() - pos)
        dst.seek(16)
        dst.write(entries)
        dst.flush()
        os.fsync(dst.fileno())
        os.link(dst.name, output)  # Atomic publication, never replace an existing file.


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    reblock(args.source, args.output)
