#!/usr/bin/env python3
"""
Make main/logo.c (an LVGL 9 RGB565 image) from a PNG.

  python3 tools/make_logo.py vscp_logo_text_box.png main/logo.c --height 240

The image is scaled to the height, put on the background colour
(transparent parts) and stored as little-endian RGB565.
Needs Pillow (pip install pillow).

This file is part of the VSCP (https://www.vscp.org)
The MIT License (MIT)
Copyright (C) 2026 Ake Hedman, the VSCP project <info@vscp.org>
"""

import argparse

from PIL import Image


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("png")
    ap.add_argument("out")
    ap.add_argument("--height", type=int, default=240)
    ap.add_argument("--name", default="vscp_logo")
    ap.add_argument("--background", default="#EEEEEE", help="colour behind transparent parts")
    args = ap.parse_args()

    im = Image.open(args.png).convert("RGBA")
    w = round(im.width * args.height / im.height)
    im = im.resize((w, args.height), Image.LANCZOS)
    bg = Image.new("RGBA", im.size, args.background)
    im = Image.alpha_composite(bg, im).convert("RGB")

    data = bytearray()
    for r, g, b in im.getdata():
        v = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)
        data += bytes((v & 0xFF, v >> 8))

    # Colour inside the frame of the logo, for the screen around it
    r, g, b = im.getpixel((12, 12))

    with open(args.out, "w") as f:
        f.write(f"// {args.name}: {w}x{args.height} RGB565, made by tools/make_logo.py from {args.png.split('/')[-1]}\n")
        f.write("// clang-format off\n#include <lvgl.h>\n\n")
        f.write(f"const uint32_t {args.name}_background = 0x{r:02X}{g:02X}{b:02X};\n\n")
        f.write(f"static const uint8_t {args.name}_map[] = {{\n")
        for i in range(0, len(data), 24):
            f.write("  " + ",".join(f"0x{x:02x}" for x in data[i:i + 24]) + ",\n")
        f.write("};\n\n")
        f.write(f"const lv_image_dsc_t {args.name} = {{\n")
        f.write("  .header = {\n")
        f.write("    .magic = LV_IMAGE_HEADER_MAGIC,\n")
        f.write("    .cf = LV_COLOR_FORMAT_RGB565,\n")
        f.write(f"    .w = {w},\n    .h = {args.height},\n    .stride = {w * 2},\n")
        f.write("  },\n")
        f.write(f"  .data_size = sizeof({args.name}_map),\n")
        f.write(f"  .data = {args.name}_map,\n")
        f.write("};\n")
    print(f"{args.out}: {w}x{args.height}, {len(data)} bytes")


if __name__ == "__main__":
    main()
