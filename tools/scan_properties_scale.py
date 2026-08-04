#!/usr/bin/env python3
import struct

PATH = r"C:\Users\Travis\Desktop\zmodler\Services\PropertiesService.zms"

def main():
    data = open(PATH, "rb").read()

    print("=== movss [r14 + disp32] in setter/getter regions ===")
    for region_name, start, end in [
        ("setter", 0x7440, 0x8300),
        ("getter", 0x8340, 0x9200),
    ]:
        chunk = data[start:end]
        for disp in [0x1C, 0x20, 0x24, 0x2C, 0x30, 0x34, 0x3C, 0x40, 0x44]:
            pat = bytes([0xF3, 0x0F, 0x10, 0x86]) + struct.pack("<I", disp)
            off = 0
            hits = []
            while True:
                i = chunk.find(pat, off)
                if i < 0:
                    break
                hits.append(start + i)
                off = i + 1
            if hits:
                print(f"{region_name} +0x{disp:02X}: {[hex(h) for h in hits]}")

    print("\n=== strings near property groups ===")
    for needle in [b"Transformation", b"Rotation", b"Scale", b"Position"]:
        idx = data.find(needle)
        while idx != -1:
            ctx = data[max(0, idx - 16) : idx + len(needle) + 24]
            print(needle.decode(), "@", hex(idx), repr(ctx))
            idx = data.find(needle, idx + 1)

if __name__ == "__main__":
    main()
