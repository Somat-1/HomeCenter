#!/usr/bin/env python3
"""
Convert SVG icons (Google Material Icons) to 18x18 1-bit C byte arrays
for use with Adafruit GFX / GxEPD2 on ESP32 e-ink display.

SVGs have viewBox="0 -960 960 960" and are rendered at 18x18 pixels.
Output is a C header file with PROGMEM bitmap arrays.
"""

import os
import io
import cairosvg
from PIL import Image

ICON_SIZE = 18
SVG_DIR = os.path.expanduser("~/Downloads")
OUTPUT_FILE = os.path.join(
    os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
    "src", "icons.h"
)

# Map of C variable name -> SVG filename (without path)
ICONS = {
    "icon_tram":           "tram_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_train":          "train_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_sunny":          "sunny_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_cloud":          "cloud_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_partly_cloudy":  "partly_cloudy_day_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_rainy":          "rainy_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_thunderstorm":   "thunderstorm_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_snowy":          "weather_snowy_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_foggy":          "foggy_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_air":            "air_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_plant":          "potted_plant_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
    "icon_heart":          "heart_smile_18dp_000000_FILL0_wght400_GRAD0_opsz20.svg",
}


def svg_to_bitmap(svg_path: str, size: int) -> list[list[int]]:
    """Render an SVG to a size×size 1-bit bitmap (list of rows of 0/1)."""
    # Render SVG to PNG at desired size
    png_data = cairosvg.svg2png(
        url=svg_path,
        output_width=size,
        output_height=size,
    )
    img = Image.open(io.BytesIO(png_data)).convert("RGBA")

    # Convert to 1-bit: black pixels (with sufficient alpha) become 1
    pixels = []
    for y in range(size):
        row = []
        for x in range(size):
            r, g, b, a = img.getpixel((x, y))
            # Pixel is "black" if alpha > 128 and luminance < 128
            lum = 0.299 * r + 0.587 * g + 0.114 * b
            is_black = a > 128 and lum < 128
            row.append(1 if is_black else 0)
        pixels.append(row)
    return pixels


def bitmap_to_c_array(pixels: list[list[int]], name: str) -> str:
    """Convert a 2D bitmap to a C PROGMEM byte array string."""
    height = len(pixels)
    width = len(pixels[0]) if pixels else 0
    byte_width = (width + 7) // 8  # bytes per row

    lines = []
    lines.append(f"// {name} {width}x{height}")
    lines.append(f"static const unsigned char {name}[] PROGMEM = {{")

    for y in range(height):
        row_bytes = []
        for bx in range(byte_width):
            byte_val = 0
            for bit in range(8):
                px = bx * 8 + bit
                if px < width and pixels[y][px]:
                    byte_val |= (1 << (7 - bit))
            row_bytes.append(f"0x{byte_val:02X}")
        lines.append("    " + ", ".join(row_bytes) + ",")

    lines.append("};")
    return "\n".join(lines)


def print_preview(pixels: list[list[int]], name: str):
    """Print ASCII art preview of a bitmap."""
    print(f"\n  {name} ({len(pixels[0])}x{len(pixels)}):")
    for row in pixels:
        print("  " + "".join("██" if p else "  " for p in row))


def main():
    print(f"Converting {len(ICONS)} SVG icons to {ICON_SIZE}x{ICON_SIZE} bitmaps...")
    print(f"Output: {OUTPUT_FILE}\n")

    header_parts = []
    header_parts.append("// Auto-generated icon bitmaps — do not edit by hand")
    header_parts.append(f"// {ICON_SIZE}x{ICON_SIZE} 1-bit bitmaps for e-ink display")
    header_parts.append("#pragma once")
    header_parts.append("#include <pgmspace.h>")
    header_parts.append(f"\n#define ICON_W {ICON_SIZE}")
    header_parts.append(f"#define ICON_H {ICON_SIZE}")
    header_parts.append("")

    for name, svg_file in ICONS.items():
        svg_path = os.path.join(SVG_DIR, svg_file)
        if not os.path.exists(svg_path):
            print(f"  ⚠ MISSING: {svg_file}")
            continue

        print(f"  Converting {svg_file} → {name}")
        pixels = svg_to_bitmap(svg_path, ICON_SIZE)
        print_preview(pixels, name)
        c_code = bitmap_to_c_array(pixels, name)
        header_parts.append(c_code)
        header_parts.append("")

    with open(OUTPUT_FILE, "w") as f:
        f.write("\n".join(header_parts) + "\n")

    print(f"\n✅ Written to {OUTPUT_FILE}")


if __name__ == "__main__":
    main()
