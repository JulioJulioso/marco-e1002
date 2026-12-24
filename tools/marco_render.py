"""Host preview that mirrors the firmware dashboard pixel rules.

Uses main/marco_font.h glyphs, main/marco_layout.h numbers, and the same
PNG assets the firmware embeds (U logo + weather icons).
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from datetime import date
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
MAIN = ROOT / "main"
ASSETS = Path(__file__).resolve().parent / "assets"

# Keep in sync with main/marco_layout.h (parsed below when possible).
PANEL_W = 800
PANEL_H = 480
PHOTO_W = 360
TEXT_X = 376
TEXT_MAX_X = 792
FONT_PAD_TOP = 4
DATE_Y = -3
WEATHER_ICON_GAP_Y = 4
CAKE_SIZE = 28
CAKE_GAP_X = 6
LOGO_INFO_X = 56
VS_GAP_X = 36

BLUE = (0, 0, 255)
RED = (255, 0, 0)
YELLOW = (255, 255, 0)
GREEN = (0, 255, 0)
BLACK = (0, 0, 0)
WHITE = (255, 255, 255)
MEASURED = {
    BLACK: (2, 2, 2),
    WHITE: (190, 200, 200),
    YELLOW: (205, 202, 0),
    RED: (135, 19, 0),
    BLUE: (5, 64, 158),
    GREEN: (39, 102, 60),
}
THEORETICAL = (BLACK, WHITE, YELLOW, RED, GREEN, BLUE)

MONTHS = "ene feb mar abr may jun jul ago sep oct nov dic".split()
MONTHS_FULL = (
    "Enero Febrero Marzo Abril Mayo Junio Julio Agosto Septiembre Octubre Noviembre Diciembre".split()
)
WEEKDAYS_FULL = "Domingo Lunes Martes Miércoles Jueves Viernes Sábado".split()


@dataclass
class Glyph:
    w: int
    h: int
    advance: int
    bits: bytes


@dataclass
class DayForecast:
    label: str
    high: float | None
    low: float | None
    code: int | None
    rain_pct: int | None = None


@dataclass
class Birthday:
    name: str
    month: int
    day: int


def _parse_layout() -> None:
    global PANEL_W, PANEL_H, PHOTO_W, TEXT_X, TEXT_MAX_X, FONT_PAD_TOP, DATE_Y
    global WEATHER_ICON_GAP_Y, CAKE_SIZE, CAKE_GAP_X, LOGO_INFO_X, VS_GAP_X
    text = (MAIN / "marco_layout.h").read_text(encoding="utf-8")
    defs = dict(re.findall(r"#define\s+(MARCO_\w+)\s+\(?(-?\d+)\)?", text))
    PANEL_W = int(defs["MARCO_PANEL_W"])
    PANEL_H = int(defs["MARCO_PANEL_H"])
    PHOTO_W = int(defs["MARCO_PHOTO_W"])
    TEXT_X = int(defs["MARCO_TEXT_X"])
    TEXT_MAX_X = int(defs["MARCO_TEXT_MAX_X"])
    FONT_PAD_TOP = int(defs["MARCO_FONT_PAD_TOP"])
    DATE_Y = int(defs["MARCO_DATE_Y"])
    WEATHER_ICON_GAP_Y = int(defs["MARCO_WEATHER_ICON_GAP_Y"])
    CAKE_SIZE = int(defs["MARCO_CAKE_SIZE"])
    CAKE_GAP_X = int(defs["MARCO_CAKE_GAP_X"])
    LOGO_INFO_X = int(defs["MARCO_LOGO_INFO_X"])
    VS_GAP_X = int(defs["MARCO_VS_GAP_X"])


def load_glyphs() -> tuple[dict[int, Glyph], int]:
    text = (MAIN / "marco_font.h").read_text(encoding="utf-8")
    height = int(re.search(r"#define MARCO_FONT_HEIGHT (\d+)", text).group(1))
    bitmaps: dict[int, bytes] = {}
    for m in re.finditer(
        r"static const uint8_t marco_bits_(\d+)\[\] = \{([^}]*)\};", text, re.S
    ):
        bitmaps[int(m.group(1))] = bytes(int(x) for x in m.group(2).split(",") if x.strip())
    glyphs: dict[int, Glyph] = {}
    for m in re.finditer(
        r"\{(\d+), (\d+), (\d+), (\d+), marco_bits_(\d+)\}", text
    ):
        cp, w, h, adv, bcp = map(int, m.groups())
        glyphs[cp] = Glyph(w, h, adv, bitmaps[bcp])
    return glyphs, height


_parse_layout()
GLYPHS, FONT_HEIGHT = load_glyphs()
LINE_STEP = FONT_HEIGHT


def format_today_date(today: date) -> str:
    weekday = WEEKDAYS_FULL[(today.weekday() + 1) % 7]
    return f"{weekday} {today.day} de {MONTHS_FULL[today.month - 1]} {today.year}"


def paint(img: Image.Image, x: int, y: int, rgb: tuple[int, int, int]) -> None:
    if 0 <= x < img.width and 0 <= y < img.height:
        img.putpixel((x, y), rgb)


def draw_text(
    img: Image.Image,
    x: int,
    y: int,
    text: str,
    rgb: tuple[int, int, int],
    max_x: int,
) -> None:
    pen = x
    for ch in text:
        cp = ord(ch)
        glyph = GLYPHS.get(cp)
        advance = glyph.advance if glyph else 8
        if pen + advance > max_x:
            break
        if glyph:
            bpr = (glyph.w + 7) // 8
            for row in range(glyph.h):
                yy = y + row
                if yy < 0 or yy >= img.height:
                    continue
                for col in range(glyph.w):
                    byte = glyph.bits[row * bpr + col // 8]
                    if byte & (0x80 >> (col % 8)):
                        paint(img, pen + col, yy, rgb)
        pen += advance


def text_width(text: str) -> int:
    width = 0
    for ch in text:
        glyph = GLYPHS.get(ord(ch))
        width += glyph.advance if glyph else 8
    return width


def blit_rgb(img: Image.Image, x: int, y: int, src: Image.Image) -> None:
    for row in range(src.height):
        for col in range(src.width):
            paint(img, x + col, y + row, src.getpixel((col, row))[:3])


def weather_icon_for_code(code: int | None) -> Image.Image:
    name = "cloudy"
    if code == 0:
        name = "clear"
    elif code in (1, 2):
        name = "partly"
    elif code in (45, 48):
        name = "fog"
    elif code is not None and ((51 <= code <= 67) or (80 <= code <= 82)):
        name = "rain"
    elif code is not None and 71 <= code <= 77:
        name = "snow"
    elif code is not None and code >= 95:
        name = "storm"
    return Image.open(ASSETS / "weather" / f"{name}.png").convert("RGB")


def draw_weather_column(
    img: Image.Image, x: int, y: int, max_x: int, day: DayForecast | None
) -> None:
    icon = weather_icon_for_code(day.code if day else 3)
    blit_rgb(img, x + 4, y, icon)
    ty = y + icon.height + WEATHER_ICON_GAP_Y
    label = day.label if day else ""
    draw_text(img, x, ty, label, BLACK, max_x)
    ty += LINE_STEP
    if day and day.high is not None and day.low is not None:
        draw_text(
            img,
            x,
            ty,
            f"min{round(day.low)} / max{round(day.high)}",
            BLACK,
            max_x,
        )
        ty += LINE_STEP
        if day.rain_pct is not None:
            draw_text(img, x, ty, f"Lluvia {day.rain_pct}%", BLACK, max_x)
    else:
        draw_text(img, x, ty, "sin datos", BLACK, max_x)


def _srgb_to_linear(v: int) -> float:
    s = v / 255.0
    return s / 12.92 if s <= 0.04045 else ((s + 0.055) / 1.055) ** 2.4


def _linear_to_srgb(lin: float) -> int:
    if lin <= 0.0:
        return 0
    if lin >= 1.0:
        return 255
    s = 12.92 * lin if lin <= 0.0031308 else 1.055 * (lin ** (1.0 / 2.4)) - 0.055
    return max(0, min(255, int(round(s * 255.0))))


def _luma(rgb: tuple[int, int, int]) -> float:
    return (
        0.2126729 * _srgb_to_linear(rgb[0])
        + 0.7151522 * _srgb_to_linear(rgb[1])
        + 0.0721750 * _srgb_to_linear(rgb[2])
    )


def _cdr_pixel(rgb: tuple[int, int, int]) -> tuple[int, int, int]:
    black_y = _luma(MEASURED[BLACK])
    white_y = _luma(MEASURED[WHITE])
    lr, lg, lb = _srgb_to_linear(rgb[0]), _srgb_to_linear(rgb[1]), _srgb_to_linear(rgb[2])
    y = 0.2126729 * lr + 0.7151522 * lg + 0.0721750 * lb
    compressed = black_y + y * (white_y - black_y)
    if y > 1e-6:
        scale = compressed / y
        lr, lg, lb = lr * scale, lg * scale, lb * scale
    else:
        lr = lg = lb = black_y
    return _linear_to_srgb(lr), _linear_to_srgb(lg), _linear_to_srgb(lb)


def _nearest_measured(rgb: tuple[float, float, float]) -> tuple[int, int, int]:
    best = WHITE
    best_d = 1 << 30
    for ink in THEORETICAL:
        mr, mg, mb = MEASURED[ink]
        d = (rgb[0] - mr) ** 2 + (rgb[1] - mg) ** 2 + (rgb[2] - mb) ** 2
        if d < best_d:
            best_d = d
            best = ink
    return best


def cover_resize(photo: Image.Image, width: int, height: int) -> Image.Image:
    src = photo.convert("RGB")
    scale = max(width / src.width, height / src.height)
    off_x = (int(src.width * scale) - width) // 2
    off_y = (int(src.height * scale) - height) // 2
    out = Image.new("RGB", (width, height))
    pix = src.load()
    dest = out.load()
    box = scale < 1.0
    for y in range(height):
        for x in range(width):
            if box:
                x0 = (x + off_x) / scale
                x1 = (x + 1 + off_x) / scale
                y0 = (y + off_y) / scale
                y1 = (y + 1 + off_y) / scale
                acc = [0.0, 0.0, 0.0]
                wsum = 0.0
                for vy in range(int(y0), min(src.height, int(y1) + 1)):
                    wy = min(vy + 1, y1) - max(vy, y0)
                    if wy <= 0:
                        continue
                    for vx in range(int(x0), min(src.width, int(x1) + 1)):
                        wx = min(vx + 1, x1) - max(vx, x0)
                        if wx <= 0:
                            continue
                        w = wx * wy
                        p = pix[min(src.width - 1, max(0, vx)), min(src.height - 1, max(0, vy))]
                        acc[0] += p[0] * w
                        acc[1] += p[1] * w
                        acc[2] += p[2] * w
                        wsum += w
                dest[x, y] = tuple(int(c / wsum + 0.5) for c in acc) if wsum else WHITE
            else:
                fx = (x + 0.5 + off_x) / scale - 0.5
                fy = (y + 0.5 + off_y) / scale - 0.5
                x0 = int(fx)
                y0 = int(fy)
                tx = fx - x0
                ty = fy - y0

                def sample(sx: int, sy: int) -> tuple[int, int, int]:
                    sx = min(src.width - 1, max(0, sx))
                    sy = min(src.height - 1, max(0, sy))
                    return pix[sx, sy]

                p00, p10 = sample(x0, y0), sample(x0 + 1, y0)
                p01, p11 = sample(x0, y0 + 1), sample(x0 + 1, y0 + 1)
                dest[x, y] = tuple(
                    int(
                        (p00[c] * (1 - tx) + p10[c] * tx) * (1 - ty)
                        + (p01[c] * (1 - tx) + p11[c] * tx) * ty
                        + 0.5
                    )
                    for c in range(3)
                )
    return out


def dither_photo(photo: Image.Image) -> Image.Image:
    img = photo.convert("RGB")
    w, h = img.size
    pix = [[_cdr_pixel(img.getpixel((x, y))) for x in range(w)] for y in range(h)]
    work = [[list(map(float, pix[y][x])) for x in range(w)] for y in range(h)]
    out = Image.new("RGB", (w, h))
    dest = out.load()
    for y in range(h):
        for x in range(w):
            chosen = _nearest_measured(tuple(work[y][x]))
            dest[x, y] = chosen
            measured = MEASURED[chosen]
            err = [work[y][x][c] - measured[c] for c in range(3)]
            for dx, dy, num, den in ((1, 0, 7, 16), (-1, 1, 3, 16), (0, 1, 5, 16), (1, 1, 1, 16)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < w and 0 <= ny < h:
                    for c in range(3):
                        work[ny][nx][c] += err[c] * num / den
    return out


def to_device_palette(img: Image.Image) -> Image.Image:
    out = img.copy()
    pix = out.load()
    for y in range(out.height):
        for x in range(out.width):
            rgb = pix[x, y][:3]
            pix[x, y] = MEASURED.get(rgb, MEASURED[WHITE])
    return out


def render(
    photo: Image.Image | None,
    place: str,
    tomorrow: DayForecast | None,
    today: DayForecast | None,
    here_c: float | None,
    here_rh: float | None,
    birthdays: list[Birthday],
    football: list[str],
    today_date: date | None = None,
    dither_pane: bool = True,
) -> Image.Image:
    del place, here_c, here_rh
    img = Image.new("RGB", (PANEL_W, PANEL_H), WHITE)

    if photo is not None:
        pane = cover_resize(photo, PHOTO_W, PANEL_H)
        if dither_pane:
            pane = dither_photo(pane)
        img.paste(pane, (0, 0))
    else:
        px = img.load()
        for y in range(PANEL_H):
            for x in range(PHOTO_W):
                band = ((x // 24) + (y // 24)) & 1
                px[x, y] = WHITE if band else (230, 230, 240)
        draw_text(img, 24, PANEL_H - FONT_HEIGHT - 16, "Foto vertical", BLACK, PHOTO_W - 8)

    for y in range(PANEL_H):
        paint(img, PHOTO_W, y, BLUE)
        if PHOTO_W + 1 < PANEL_W:
            paint(img, PHOTO_W + 1, y, BLUE)

    when = today_date or date.today()
    y = DATE_Y
    draw_text(img, TEXT_X, y, format_today_date(when), BLUE, TEXT_MAX_X)
    y += LINE_STEP

    col_w = (TEXT_MAX_X - TEXT_X) // 2
    left = TEXT_X
    right = TEXT_X + col_w
    draw_weather_column(img, left, y, left + col_w - 4, today)
    draw_weather_column(img, right, y, TEXT_MAX_X, tomorrow)
    icon_h = weather_icon_for_code(today.code if today else 3).height
    y += icon_h + WEATHER_ICON_GAP_Y + LINE_STEP * 3 + 4

    for x in range(TEXT_X, TEXT_MAX_X):
        paint(img, x, y, BLACK)
    y += 6

    cake = Image.open(ASSETS / "cake" / "cake.png").convert("RGB")
    cake_y = y + (FONT_HEIGHT - cake.height) // 2
    blit_rgb(img, TEXT_X, cake_y, cake)
    draw_text(img, TEXT_X + cake.width + CAKE_GAP_X, y, "Cumpleaños", BLUE, TEXT_MAX_X)
    y += LINE_STEP
    if birthdays:
        names = ", ".join(b.name for b in birthdays)
        when_b = birthdays[0]
        label = "hoy" if when_b.day == when.day else f"{when_b.day} {MONTHS[when_b.month - 1]}"
        draw_text(img, TEXT_X, y, f"Cumple  {names}  {label}", BLACK, TEXT_MAX_X)
    else:
        draw_text(img, TEXT_X, y, "-", BLACK, TEXT_MAX_X)
    y += LINE_STEP + 2

    for x in range(TEXT_X, TEXT_MAX_X):
        paint(img, x, y, BLACK)
    y += 6

    logo = Image.open(ASSETS / "udechile_logo.png").convert("RGB")
    blit_rgb(img, TEXT_X, y, logo)
    info_x = TEXT_X + LOGO_INFO_X
    row = y
    draw_text(img, info_x, row, "vs", BLACK, TEXT_MAX_X)
    bottom: list[str] = []
    stale = bool(football) and football[0].startswith("Sin datos")
    has_next = (
        bool(football)
        and not stale
        and not football[0].startswith("Previo")
        and not football[0].startswith("Sin partido")
    )
    if has_next:
        draw_text(img, info_x + VS_GAP_X, row, football[0], BLACK, TEXT_MAX_X)
        consumed = 1
        for i, extra in enumerate(football[1:3], start=1):
            row += LINE_STEP
            draw_text(img, info_x + VS_GAP_X, row, extra, BLACK, TEXT_MAX_X)
            consumed = i + 1
        block_bottom = max(y + logo.height, row + FONT_HEIGHT)
        y = block_bottom + 4
        collecting = False
        for entry in football[consumed:]:
            if entry.startswith("Previo:"):
                collecting = True
            if collecting:
                bottom.append(entry)
                continue
            draw_text(img, TEXT_X, y, entry, BLACK, TEXT_MAX_X)
            y += LINE_STEP
    elif stale:
        draw_text(img, info_x + VS_GAP_X, row, "Sin datos", BLACK, TEXT_MAX_X)
    else:
        draw_text(img, info_x + VS_GAP_X, row, "Sin partido", BLACK, TEXT_MAX_X)
        for entry in football:
            if entry.startswith("Previo:") or bottom:
                bottom.append(entry)

    if bottom:
        py = PANEL_H - len(bottom) * LINE_STEP + 2
        if py < y:
            py = y
        for entry in bottom:
            draw_text(img, TEXT_X, py, entry, BLACK, TEXT_MAX_X)
            py += LINE_STEP
    return img
