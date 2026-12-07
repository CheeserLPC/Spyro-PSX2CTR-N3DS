#!/usr/bin/env python3
"""Extract Spyro the Dragon (USA, SCUS-94228) MIPS code overlays from WAD.WAD."""
import argparse
import os
import struct

WAD_LBA = 37
SECTOR_RAW = 2352
SECTOR_USER = 2048
MODE2_DATA_OFF = 24

# WAD[2] = title/memcard overlay, WAD[9..77] (odd) = 35 level overlays, WAD[81] = special/ending overlay
OVERLAY_INDICES = [2] + list(range(9, 79, 2)) + [81]


def read_sectors(f, lba, count):
    out = bytearray()
    for s in range(count):
        f.seek((lba + s) * SECTOR_RAW + MODE2_DATA_OFF)
        out.extend(f.read(SECTOR_USER))
    return bytes(out)


def main():
    ap = argparse.ArgumentParser(description="Extract Spyro 1 code overlays from WAD.WAD in a PS1 .bin image.")
    ap.add_argument("--bin", required=True, help="Path to Spyro the Dragon (USA) .bin disc image")
    ap.add_argument("--out", required=True, help="Output directory for extracted overlay .bin files")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    with open(args.bin, "rb") as f:
        hdr = read_sectors(f, WAD_LBA, 1)
        extracted = 0
        for idx in OVERLAY_INDICES:
            off, sz = struct.unpack_from("<II", hdr, idx * 8)
            if off == 0 or sz == 0:
                continue
            lba = WAD_LBA + (off // SECTOR_USER)
            n_sec = (sz + SECTOR_USER - 1) // SECTOR_USER
            data = read_sectors(f, lba, n_sec)[:sz]
            out_path = os.path.join(args.out, f"wad_{idx:03d}.bin")
            with open(out_path, "wb") as out_f:
                out_f.write(data)
            extracted += 1
        print(f"Extracted {extracted} Spyro code overlays to {args.out}")


if __name__ == "__main__":
    main()
