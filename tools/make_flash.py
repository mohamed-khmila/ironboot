#!/usr/bin/env python3
"""Compose a complete flash image (bootloader + signed application).

    python3 tools/make_flash.py --boot build-arm/ironboot.bin \
        --primary app.signed.bin -o flash.bin [--tamper-primary OFFSET]

The result is what a factory programmer would write to the chip: 512 KB,
erased (0xFF) everywhere except the bootloader and the slots given.
"""
import argparse
import pathlib

FLASH_BASE = 0x08000000
FLASH_SIZE = 0x80000
SLOTS = {"primary": 0x08020000, "secondary": 0x08040000, "backup": 0x08060000}


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--boot", required=True)
    for s in SLOTS:
        ap.add_argument(f"--{s}")
    ap.add_argument("--tamper-primary", type=lambda x: int(x, 0),
                    help="flip one bit at this offset inside the primary slot (attack simulation)")
    ap.add_argument("-o", "--output", required=True)
    a = ap.parse_args()

    img = bytearray(b"\xff" * FLASH_SIZE)
    boot = pathlib.Path(a.boot).read_bytes()
    if len(boot) > 0xC000:
        raise SystemExit("bootloader larger than its 48 KB region")
    img[: len(boot)] = boot
    for slot, addr in SLOTS.items():
        path = getattr(a, slot)
        if path:
            data = pathlib.Path(path).read_bytes()
            off = addr - FLASH_BASE
            img[off : off + len(data)] = data
    if a.tamper_primary is not None:
        img[SLOTS["primary"] - FLASH_BASE + a.tamper_primary] ^= 0x01
    pathlib.Path(a.output).write_bytes(img)
    print(f"wrote {a.output} ({len(img) // 1024} KB)")


if __name__ == "__main__":
    main()
