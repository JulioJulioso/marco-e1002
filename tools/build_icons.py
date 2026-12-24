"""Quantize weather and cake icons to exact Spectra 6 RGB.

Weather sources: Meteocons static flat SVGs (MIT), rasterized to
tools/assets/weather/src/*.hi.png. Cake source: OpenMoji 1F382 (CC BY-SA 4.0).

The panel paints only exact theoretical inks. Light Meteocons clouds would
vanish on white, so clouds keep a black outline and a blue fill.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
WEATHER_SRC = Path(__file__).resolve().parent / "assets" / "weather" / "src"
WEATHER_OUT = Path(__file__).resolve().parent / "assets" / "weather"
CAKE_SRC = Path(__file__).resolve().parent / "assets" / "cake" / "openmoji-1F382.png"
CAKE_OUT = Path(__file__).resolve().parent / "assets" / "cake" / "cake.png"
WEATHER_HEADER = ROOT / "main" / "weather_icons.h"
CAKE_HEADER = ROOT / "main" / "cake_icon.h"

BLACK = (0, 0, 0)
WHITE = (255, 255, 255)
YELLOW = (255, 255, 0)
RED = (255, 0, 0)
BLUE = (0, 0, 255)
GREEN = (0, 255, 0)
SPECTRA = (BLACK, WHITE, YELLOW, RED, BLUE, GREEN)

WEATHER_NAMES = ("clear", "partly", "cloudy", "fog", "rain", "snow", "storm")
WEATHER_SIZE = 48
CAKE_SIZE = 28


def nearest_spectra(rgb: tuple[int, int, int]) -> tuple[int, int, int]:
    best = WHITE
    best_d = 1 << 30
    for ink in SPECTRA:
        d = (rgb[0] - ink[0]) ** 2 + (rgb[1] - ink[1]) ** 2 + (rgb[2] - ink[2]) ** 2
        if d < best_d:
            best_d = d
            best = ink
    return best


def composite_white(im: Image.Image) -> Image.Image:
    rgba = im.convert("RGBA")
    bg = Image.new("RGBA", rgba.size, (255, 255, 255, 255))
    return Image.alpha_composite(bg, rgba).convert("RGB")


def is_cloud(rgb: tuple[int, int, int]) -> bool:
    r, g, b = rgb
    # Pure white is the panel background, not a cloud.
    if r > 245 and g > 245 and b > 245:
        return False
    # Meteocons cloud fill #e6effc and nearby antialias, plus gray volume.
    if r >= 200 and g >= 210 and b >= 245:
        return True
    if 150 <= r <= 200 and 160 <= g <= 210 and 180 <= b <= 230 and b >= r:
        return True
    return False


def is_fog_line(rgb: tuple[int, int, int]) -> bool:
    r, g, b = rgb
    return 200 <= r <= 240 and 210 <= g <= 245 and 220 <= b <= 247 and abs(r - g) < 20


def classify_weather(rgb: tuple[int, int, int]) -> tuple[int, int, int] | None:
    r, g, b = rgb
    if r > 245 and g > 245 and b > 245:
        return WHITE
    if is_cloud(rgb) or is_fog_line(rgb):
        return None
    if r > 180 and g > 120 and b < 80:
        return YELLOW
    if b > r + 30 and b > g:
        return BLUE
    if r > g + 40 and r > b + 40:
        return RED
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if luma < 80:
        return BLACK
    return nearest_spectra(rgb)


def outline_mask(mask: list[list[bool]]) -> list[list[bool]]:
    h = len(mask)
    w = len(mask[0])
    edge = [[False] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            if not mask[y][x]:
                continue
            for dy, dx in ((-1, 0), (1, 0), (0, -1), (0, 1)):
                ny, nx = y + dy, x + dx
                if ny < 0 or nx < 0 or ny >= h or nx >= w or not mask[ny][nx]:
                    edge[y][x] = True
                    break
    return edge


def quantize_weather(src: Image.Image, size: int) -> Image.Image:
    rgb = composite_white(src)
    w, h = rgb.size
    pix = rgb.load()
    cloud = [[False] * w for _ in range(h)]
    fog = [[False] * w for _ in range(h)]
    classified = [[WHITE] * w for _ in range(h)]
    for y in range(h):
        for x in range(w):
            color = pix[x, y]
            if is_fog_line(color) and not is_cloud(color):
                fog[y][x] = True
                classified[y][x] = BLACK
                continue
            if is_cloud(color):
                cloud[y][x] = True
                continue
            ink = classify_weather(color)
            classified[y][x] = ink if ink is not None else WHITE
    edge = outline_mask(cloud)
    for y in range(h):
        for x in range(w):
            if not cloud[y][x]:
                continue
            classified[y][x] = BLACK if edge[y][x] else BLUE
    hi = Image.new("RGB", (w, h), WHITE)
    dest = hi.load()
    for y in range(h):
        for x in range(w):
            dest[x, y] = classified[y][x]
    small = force_spectra(hi.resize((size, size), Image.Resampling.NEAREST))
    # Rebuild a 1 px outline at the final size so the cloud edge survives.
    pix = small.load()
    mask = [[pix[x, y] == BLUE for x in range(size)] for y in range(size)]
    edge = outline_mask(mask)
    for y in range(size):
        for x in range(size):
            if mask[y][x] and edge[y][x]:
                pix[x, y] = BLACK
            elif pix[x, y] == RED:
                pix[x, y] = YELLOW
    return small


def classify_cake(rgb: tuple[int, int, int]) -> tuple[int, int, int]:
    r, g, b = rgb
    if r > 245 and g > 245 and b > 245:
        return WHITE
    luma = 0.2126 * r + 0.7152 * g + 0.0722 * b
    if luma < 50:
        return BLACK
    if r > 180 and g > 160 and b < 90:
        return YELLOW
    if r > 140 and g < 120 and b < 120:
        return RED
    if r > 200 and g > 180 and b > 160:
        return WHITE
    return nearest_spectra(rgb)


def quantize_cake(src: Image.Image, size: int) -> Image.Image:
    rgb = composite_white(src)
    # Keep the emoji readable: nearest first, then hard Spectra.
    mid = rgb.resize((size * 2, size * 2), Image.Resampling.NEAREST)
    out = Image.new("RGB", mid.size, WHITE)
    dest = out.load()
    pix = mid.load()
    for y in range(mid.height):
        for x in range(mid.width):
            dest[x, y] = classify_cake(pix[x, y])
    small = out.resize((size, size), Image.Resampling.NEAREST)
    return force_spectra(small)


def force_spectra(im: Image.Image) -> Image.Image:
    out = im.convert("RGB")
    pix = out.load()
    for y in range(out.height):
        for x in range(out.width):
            pix[x, y] = nearest_spectra(pix[x, y])
            if pix[x, y] not in SPECTRA:
                pix[x, y] = WHITE
    return out


def write_header(path: Path, arrays: dict[str, Image.Image], extra: str) -> None:
    lines = [
        "#pragma once",
        extra.rstrip(),
        "#include <stdint.h>",
    ]
    first = next(iter(arrays.values()))
    lines.append(f"#define {path.stem.upper()}_W {first.width}")
    # weather header historically uses WEATHER_ICON_W
    if path.name == "weather_icons.h":
        lines = [
            "#pragma once",
            "// Weather icons derived from Meteocons static flat (MIT, Bas Milius).",
            "// Quantized to exact Spectra inks. Clouds use a black outline on blue.",
            "#include <stdint.h>",
            f"#define WEATHER_ICON_W {first.width}",
            f"#define WEATHER_ICON_H {first.height}",
        ]
    elif path.name == "cake_icon.h":
        lines = [
            "#pragma once",
            "// Birthday cake derived from OpenMoji 1F382 (CC BY-SA 4.0).",
            "// Quantized to exact Spectra inks.",
            "#include <stdint.h>",
            f"#define CAKE_ICON_W {first.width}",
            f"#define CAKE_ICON_H {first.height}",
        ]
    for name, im in arrays.items():
        rgb: list[str] = []
        pix = im.load()
        for y in range(im.height):
            for x in range(im.width):
                r, g, b = pix[x, y]
                rgb.extend((str(r), str(g), str(b)))
        lines.append(f"static const uint8_t {name}[] = {{")
        row: list[str] = []
        for i, value in enumerate(rgb):
            row.append(value)
            if len(row) == 18:
                lines.append("    " + ", ".join(row) + ",")
                row = []
        if row:
            lines.append("    " + ", ".join(row) + ",")
        lines.append("};")
    if path.name == "weather_icons.h":
        lines.extend(
            [
                "static const uint8_t *weather_icon_rgb_for_code(int code)",
                "{",
                "    if (code == 0)",
                "        return weather_icon_clear_rgb;",
                "    if (code == 1 || code == 2)",
                "        return weather_icon_partly_rgb;",
                "    if (code == 45 || code == 48)",
                "        return weather_icon_fog_rgb;",
                "    if ((code >= 51 && code <= 67) || (code >= 80 && code <= 82))",
                "        return weather_icon_rain_rgb;",
                "    if (code >= 71 && code <= 77)",
                "        return weather_icon_snow_rgb;",
                "    if (code >= 95)",
                "        return weather_icon_storm_rgb;",
                "    return weather_icon_cloudy_rgb;",
                "}",
            ]
        )
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def build() -> None:
    weather_images: dict[str, Image.Image] = {}
    for name in WEATHER_NAMES:
        src = Image.open(WEATHER_SRC / f"{name}.hi.png")
        icon = quantize_weather(src, WEATHER_SIZE)
        icon.save(WEATHER_OUT / f"{name}.png")
        weather_images[f"weather_icon_{name}_rgb"] = icon
        print(WEATHER_OUT / f"{name}.png")
    cake = quantize_cake(Image.open(CAKE_SRC), CAKE_SIZE)
    cake.save(CAKE_OUT)
    print(CAKE_OUT)
    write_header(WEATHER_HEADER, weather_images, "")
    write_header(CAKE_HEADER, {"cake_icon_rgb": cake}, "")
    print(WEATHER_HEADER)
    print(CAKE_HEADER)


def main() -> None:
    parser = argparse.ArgumentParser(description="Cuantiza iconos del tablero a Spectra 6")
    parser.parse_args()
    build()


if __name__ == "__main__":
    main()
