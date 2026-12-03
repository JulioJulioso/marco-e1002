"""Arma un JPEG de 800x480 para mirar el tablero en el marco.

El archivo es una foto normal. El marco actual la mejora cuando se sube por
su pagina. Copiar el JPEG a la tarjeta no alcanza: el rotador de la SD solo
lista bmp, png y epdgz.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from datetime import date, datetime
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont, ImageOps

WIDTH = 800
HEIGHT = 480
PHOTO_W = 360
TEXT_X = 384
BLUE = (20, 40, 160)
BLACK = (0, 0, 0)
WHITE = (255, 255, 255)

WMO = {
    0: "despejado",
    1: "parcial",
    2: "nublado",
    3: "nublado",
    45: "niebla",
    48: "niebla",
    51: "lluvia",
    53: "lluvia",
    55: "lluvia",
    61: "lluvia",
    63: "lluvia",
    65: "lluvia",
    71: "nieve",
    73: "nieve",
    75: "nieve",
    80: "chubascos",
    81: "chubascos",
    82: "chubascos",
    95: "tormenta",
    96: "tormenta",
    99: "tormenta",
}

MONTHS = "ene feb mar abr may jun jul ago sep oct nov dic".split()
WEEKDAYS = "lun mar mie jue vie sab dom".split()


def weather_word(code: int | None) -> str:
    if code is None:
        return ""
    return WMO.get(int(code), "nublado")


@dataclass
class DayForecast:
    label: str
    high: float | None
    low: float | None
    code: int | None

    def line(self) -> str:
        word = weather_word(self.code)
        if self.high is None or self.low is None:
            return ""
        temps = f"{round(self.high)} / {round(self.low)}"
        return f"{self.label}  {temps}  {word}".strip()


@dataclass
class Birthday:
    name: str
    month: int
    day: int


def next_birthday(items: list[Birthday], today: date) -> list[Birthday]:
    due = [b for b in items if b.month == today.month and b.day >= today.day]
    if not due:
        return []
    soon = min(b.day for b in due)
    return [b for b in due if b.day == soon]


@dataclass
class Match:
    opponent: str
    competition: str
    when: datetime | None
    score: str | None = None
    position: int | None = None


def football_lines(match: Match | None, previous: Match | None, now: datetime, updated: datetime | None) -> list[str]:
    if updated is None or (now - updated).total_seconds() > 3 * 86400:
        return []
    lines: list[str] = []
    if match and match.when and match.when > now:
        wd = WEEKDAYS[match.when.weekday()]
        stamp = f"{wd} {match.when.day} {MONTHS[match.when.month - 1]} {match.when:%H:%M}"
        lines.append("Universidad de Chile")
        lines.append(f"vs {match.opponent}")
        lines.append(stamp)
        if match.competition:
            lines.append(match.competition)
    tail = []
    if previous and previous.score:
        tail.append(f"Anterior {previous.score} vs {previous.opponent}")
    if previous and previous.position and "primera" in (previous.competition or "").lower():
        tail.append(f"{previous.position}°")
    elif match and match.position and match.when and match.when > now and "primera" in (match.competition or "").lower():
        tail.append(f"{match.position}°")
    if tail:
        if not lines:
            lines.append("Universidad de Chile")
        lines.append("  ".join(tail))
    return lines


def _font(size: int) -> ImageFont.ImageFont:
    try:
        return ImageFont.load_default(size=size)
    except TypeError:
        return ImageFont.load_default()


def _fit(photo: Image.Image, box_w: int, box_h: int) -> Image.Image:
    photo = ImageOps.exif_transpose(photo).convert("RGB")
    scale = min(box_w / photo.width, box_h / photo.height)
    size = (max(1, round(photo.width * scale)), max(1, round(photo.height * scale)))
    return photo.resize(size, Image.Resampling.LANCZOS)


def render(
    photo: Image.Image | None,
    place: str,
    tomorrow: DayForecast | None,
    today: DayForecast | None,
    here_c: float | None,
    here_rh: float | None,
    birthdays: list[Birthday],
    football: list[str],
) -> Image.Image:
    image = Image.new("RGB", (WIDTH, HEIGHT), WHITE)
    draw = ImageDraw.Draw(image)
    text_x = 24
    if photo is not None:
        fitted = _fit(photo, PHOTO_W, HEIGHT)
        x = (PHOTO_W - fitted.width) // 2
        y = (HEIGHT - fitted.height) // 2
        image.paste(fitted, (x, y))
        draw.rectangle((368, 0, 371, HEIGHT), fill=BLUE)
        text_x = TEXT_X

    title = _font(28)
    body = _font(22)
    small = _font(16)
    y = 18
    draw.text((text_x, y), place or "Quilpue", fill=BLUE, font=title)
    y += 40
    if tomorrow and tomorrow.line():
        draw.text((text_x, y), tomorrow.line(), fill=BLACK, font=body)
        y += 32
    if today and today.line():
        draw.text((text_x, y), today.line(), fill=BLACK, font=small)
        y += 26
    if here_c is not None:
        humid = f"  {round(here_rh)}%" if here_rh is not None else ""
        draw.text((text_x, y), f"Aca  {here_c:.1f}{humid}", fill=BLACK, font=body)
        y += 36
    if birthdays:
        names = ", ".join(b.name for b in birthdays)
        when = birthdays[0]
        label = "hoy" if when.day == date.today().day else f"{when.day} {MONTHS[when.month - 1]}"
        draw.text((text_x, y), f"Cumple  {names}", fill=BLACK, font=body)
        y += 28
        draw.text((text_x, y), label, fill=BLACK, font=small)
        y += 30
    for i, line in enumerate(football):
        font = title if i == 0 else (small if line.startswith("Anterior") or line[:1].isdigit() else body)
        draw.text((text_x, y), line, fill=BLUE if i == 0 else BLACK, font=font)
        y += 30 if font is body or font is title else 22
    return image


def main() -> None:
    parser = argparse.ArgumentParser(description="Arma el JPEG de prueba del tablero")
    parser.add_argument("--photo", type=Path, help="Foto vertical")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    photo = Image.open(args.photo) if args.photo else None
    image = render(
        photo,
        "Quilpue",
        DayForecast("Manana", 24, 13, 3),
        DayForecast("Hoy", 22, 12, 1),
        21.4,
        48,
        [Birthday("Ana", 12, 18)],
        ["Universidad de Chile", "vs Union La Calera", "dom 6 dic 18:00", "Anterior 2-1 vs Concepcion  2°"],
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    image.save(args.out, format="JPEG", quality=85, optimize=True, progressive=False)
    print(args.out)
    print("Subilo por la pagina del marco. Un JPEG copiado a la SD no entra en el rotador actual.")


if __name__ == "__main__":
    main()
