# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>
"""Turn an Alcohol 120% Mode 1 MDF into a 2048-byte ISO.

Each sector is 2352 bytes: 12 sync, 3 address, 1 mode, 2048 data, 288 ECC.
"""

import sys

SECTOR = 2352
OFF = 16
DATA = 2048
SYNC = bytes([0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00])


def main() -> None:
    src, dst = sys.argv[1], sys.argv[2]
    with open(src, "rb") as inp, open(dst, "wb") as out:
        n = 0
        while True:
            sec = inp.read(SECTOR)
            if not sec:
                break
            if len(sec) != SECTOR:
                sys.exit(f"short sector {n}: {len(sec)} bytes")
            if sec[:12] != SYNC or sec[15] != 1:
                sys.exit(f"sector {n} is not Mode 1")
            out.write(sec[OFF : OFF + DATA])
            n += 1
            if n % 50000 == 0:
                print(f"{n} sectors", flush=True)
    if n == 0:
        sys.exit("empty image")
    with open(dst, "rb") as iso:
        iso.seek(16 * DATA)
        pvd = iso.read(6)
    if pvd[:1] != b"\x01" or pvd[1:6] != b"CD001":
        sys.exit(f"no ISO 9660 primary volume descriptor at sector 16 ({pvd!r})")
    print(f"{n} sectors, {n * DATA} bytes")


if __name__ == "__main__":
    main()
