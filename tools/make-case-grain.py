#!/usr/bin/env python3
"""assets/case_grain.bin from an image (PNG or JPEG), or back: the shelf's case grain, packed.

    tools/make-case-grain.py picture.png            -> assets/case_grain.bin
    tools/make-case-grain.py --unpack out.png       <- assets/case_grain.bin
"""
import sys
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "assets" / "case_grain.bin"


def stream(data: bytes) -> bytes:
    """xorshift32 from a fixed seed, a byte per step: the same both ways (settings_screen.c, grain_load)"""
    x = 0x2C1B3C6D
    out = bytearray(len(data))
    for i, b in enumerate(data):
        x ^= (x << 13) & 0xFFFFFFFF
        x ^= x >> 17
        x ^= (x << 5) & 0xFFFFFFFF
        out[i] = b ^ (x & 0xFF)
    return bytes(out)


def main() -> int:
    if len(sys.argv) == 3 and sys.argv[1] == "--unpack":
        Path(sys.argv[2]).write_bytes(stream(OUT.read_bytes()))
        return 0
    if len(sys.argv) != 2:
        print(__doc__.strip(), file=sys.stderr)
        return 2
    OUT.write_bytes(stream(Path(sys.argv[1]).read_bytes()))
    print(f"{OUT} ({OUT.stat().st_size} bytes)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
