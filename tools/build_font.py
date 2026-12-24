"""Rasteriza la fuente del tablero con una linea de base comun."""

import shutil
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

CHARS = (
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    "áéíóúñüÁÉÍÓÚÑÜ°.,:/-()?%·|"
)

# Room above the ascent so accents on e/n are not clipped.
PAD_TOP = 4


def load_font(size: int = 26) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    candidates = [
        Path(r"C:\Windows\Fonts\arialbd.ttf"),
        Path(r"C:\Windows\Fonts\arial.ttf"),
        Path("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"),
        Path("/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"),
    ]
    for path in candidates:
        if path.is_file():
            return ImageFont.truetype(str(path), size=size)
    try:
        return ImageFont.load_default(size=size)
    except TypeError:
        return ImageFont.load_default()


def cell_metrics(font: ImageFont.ImageFont) -> tuple[int, int]:
    ascent, descent = font.getmetrics()
    return ascent, descent


def raster(font: ImageFont.ImageFont, char: str) -> tuple[int, int, int, bytes]:
    ascent, descent = cell_metrics(font)
    height = PAD_TOP + ascent + descent
    width = max(4, int(round(font.getlength(char))) + 1)
    image = Image.new("L", (width, height), 0)
    ImageDraw.Draw(image).text((0, PAD_TOP + ascent), char, font=font, fill=255, anchor="ls")
    bits = bytearray()
    for y in range(height):
        for x in range(0, width, 8):
            byte = 0
            for bit in range(8):
                if x + bit < width and image.getpixel((x + bit, y)) > 160:
                    byte |= 0x80 >> bit
            bits.append(byte)
    return width, height, width + 1, bytes(bits)


def main() -> None:
    font = load_font()
    glyphs = [(ord(char),) + raster(font, char) for char in CHARS]
    height = glyphs[0][2]
    out = Path(__file__).resolve().parents[1] / "main" / "marco_font.h"
    lines = [
        "#pragma once",
        "#include <stdint.h>",
        "typedef struct { uint16_t cp; uint8_t w, h, advance; const uint8_t *bits; } marco_glyph_t;",
        f"#define MARCO_FONT_HEIGHT {height}",
    ]
    for cp, width, gh, advance, bits in glyphs:
        blob = ", ".join(str(byte) for byte in bits)
        lines.append(f"static const uint8_t marco_bits_{cp}[] = {{{blob}}};")
    lines.append("static const marco_glyph_t marco_font[] = {")
    for cp, width, gh, advance, _bits in glyphs:
        lines.append(f"    {{{cp}, {width}, {gh}, {advance}, marco_bits_{cp}}},")
    lines.append("};")
    lines.append(f"#define MARCO_FONT_COUNT {len(glyphs)}")
    out.write_text("\n".join(lines) + "\n", encoding="utf-8")
    clang_format = shutil.which("clang-format-18") or shutil.which("clang-format")
    if clang_format:
        subprocess.run([clang_format, "-i", str(out)], check=True)
    print(out, "height", height)


if __name__ == "__main__":
    main()
