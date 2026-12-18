"""Fail if a .uf2 writes at or past 0xAC000.

    python tools/uf2_check.py firmware/*.uf2

The nice!nano's bootloader (UF2 0.6.0) only takes writes below 0xAC000:
past it the drive never ejects and the old firmware stays. CI runs this on
every build's files and notes how much room each one has left.
"""
import struct
import sys

LIMIT = 0xAC000
UF2_MAGIC = (0x0A324655, 0x9E5D5157)


def end_of(path):
    """The highest address the file writes, and its lowest."""
    data = open(path, "rb").read()
    lo, hi = None, 0
    for at in range(0, len(data), 512):
        m0, m1, flags, addr, size = struct.unpack_from("<5I", data, at)
        if (m0, m1) != UF2_MAGIC or flags & 1:  # not a block, or "not main flash"
            continue
        lo = addr if lo is None else min(lo, addr)
        hi = max(hi, addr + size)
    return lo, hi


def main():
    bad = False
    for path in sys.argv[1:]:
        lo, hi = end_of(path)
        if lo is None:
            print(f"::error::{path}: no UF2 blocks")
            bad = True
            continue
        left = LIMIT - hi
        level = "error" if left < 0 else "notice"
        print(f"::{level}::{path}: ends at {hi:#x}, {left // 1024} KB below 0xAC000")
        bad |= left < 0
    sys.exit(1 if bad or not sys.argv[1:] else 0)


if __name__ == "__main__":
    main()
