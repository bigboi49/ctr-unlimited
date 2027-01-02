"""Bounded decoder embedded in the Windows installer and Pack Garage.

The caller supplies the allowlisted member names and lengths, keeps the archive
locked, and verifies the uncompressed SHA-256 while writing into staging. No
archive pathname is ever used as an output path or passed to an interpreter.
"""
import lzma
import struct
import sys
import zipfile

BUFFER = 128 * 1024
MAX_DICTIONARY = 16 * 1024**2
MAX_MEMBER = 512 * 1024**2
MAX_FILES = 6
PAYLOAD = frozenset(("track.lev", "track.vrm", "track.rai", "track.ctv"))


def check(condition):
    if not condition:
        raise ValueError("Invalid track payload")


def lzma_chunks(fp, info):
    # ZIP method 14 prefixes its raw LZMA1 stream with the SDK version, the
    # length of the properties field and the properties themselves. Reading
    # these first lets us bound both dictionary memory and decoded output.
    check(info.compress_size >= 10 and info.flag_bits & 2)
    prop_len, code, dictionary = struct.unpack("<2xHBI", fp.read(9))
    check(prop_len == 5 and 4096 <= dictionary <= MAX_DICTIONARY)
    code, lc = divmod(code, 9)
    pb, lp = divmod(code, 5)
    check(pb <= 4 and lc + lp <= 4)
    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=[{
        "id": lzma.FILTER_LZMA1, "dict_size": dictionary, "lc": lc, "lp": lp, "pb": pb}])
    left = info.compress_size - 9
    remaining = info.file_size
    while not decoder.eof:
        data = b""
        if decoder.needs_input:
            check(left > 0)
            data = fp.read(min(left, BUFFER))
            check(data)
            left -= len(data)
        block = decoder.decompress(data, max_length=min(BUFFER, remaining + 1))
        remaining -= len(block)
        check(remaining >= 0)
        if block:
            yield block
    check(remaining == 0 and left == 0 and not decoder.unused_data)


def copy_track(file, expected, out):
    check(3 <= len(expected) <= MAX_FILES)
    with zipfile.ZipFile(file) as archive:
        check(len(archive.infolist()) == len(expected) + 1)
        for name, size in expected:
            info = archive.getinfo(name)
            check(0 < size == info.file_size <= MAX_MEMBER)
            check(0 < info.compress_size <= MAX_MEMBER + 1024**2)
            payload = name.rsplit("/", 1)[-1] in PAYLOAD
            method = zipfile.ZIP_LZMA if payload else zipfile.ZIP_DEFLATED
            check(info.compress_type == method and not info.flag_bits & 1)
            # open() validates the local header and name and positions the
            # archive at the start of the member, before any LZMA allocation.
            with archive.open(info) as stream:
                parts = lzma_chunks(archive.fp, info) if payload else iter(lambda: stream.read(BUFFER), b"")
                count = crc = 0
                for block in parts:
                    count += len(block)
                    check(count <= size)
                    crc = zipfile.crc32(block, crc)
                    out.write(block)
                check(count == size and crc == info.CRC)


if __name__ == "__main__":
    try:
        check(len(sys.argv) % 2 == 0)
        copy_track(sys.argv[1], [(sys.argv[i], int(sys.argv[i+1]))
                   for i in range(2, len(sys.argv), 2)], sys.stdout.buffer)
        sys.stdout.buffer.flush()
    except (OSError, ValueError, KeyError, RuntimeError, EOFError, struct.error,
            lzma.LZMAError, zipfile.BadZipFile):
        sys.exit("Invalid or incomplete LZMA track archive.")
