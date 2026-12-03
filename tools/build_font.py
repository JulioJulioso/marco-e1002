"""Rasteriza la fuente del tablero a un encabezado C."""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

CHARS = (
    " 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"
    "áéíóúñüÁÉÍÓÚÑÜ°.,:/-()%"
)


def raster(font: ImageFont.ImageFont, char: str) -> tuple[int, int, int, bytes]:
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    box = probe.textbbox((0, 0), char, font=font)
    width = max(1, box[2] - box[0])
    height = max(1, box[3] - box[1])
    image = Image.new("L", (width, height), 0)
    ImageDraw.Draw(image).text((-box[0], -box[1]), char, fill=255, font=font)
    bits = bytearray()
    for y in range(height):
        for x in range(0, width, 8):
            byte = 0
            for bit in range(8):
                if x + bit < width and image.getpixel((x + bit, y)) > 80:
                    byte |= 0x80 >> bit
            bits.append(byte)
    advance = max(width + 1, 4)
    return width, height, advance, bytes(bits)


def main() -> None:
    try:
        font = ImageFont.load_default(size=18)
    except TypeError:
        font = ImageFont.load_default()
    glyphs = [(ord(char),) + raster(font, char) for char in CHARS]
    height = max(item[2] for item in glyphs)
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
    print(out)


if __name__ == "__main__":
    main()
