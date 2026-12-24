"""Arma un JPEG/PNG de 800x480 del tablero.

El dibujo lo hace marco_render.py con la misma fuente bitmap y las mismas
constantes que el firmware (main/marco_layout.h + main/marco_font.h).
"""

from __future__ import annotations

import argparse
import json
from dataclasses import dataclass
from datetime import date, datetime
from pathlib import Path

from marco_render import (
    Birthday,
    DayForecast,
    LOGO_INFO_X,
    TEXT_MAX_X,
    TEXT_X,
    VS_GAP_X,
    render,
    text_width,
    to_device_palette,
)
from marco_teams import fit_previous_line, fit_team_name
from PIL import Image, ImageChops, ImageDraw, ImageOps

MONTHS = "ene feb mar abr may jun jul ago sep oct nov dic".split()


@dataclass
class Match:
    opponent: str
    competition: str
    when: datetime | None
    score: str | None = None
    position: int | None = None
    penalties: str | None = None
    champion: bool = False


def next_birthday(items: list[Birthday], today: date) -> list[Birthday]:
    def key(item: Birthday) -> tuple[int, int, int]:
        year = today.year
        month, day = item.month, item.day
        if (month, day) < (today.month, today.day):
            year += 1
        if month == 2 and day == 29:
            while year % 4 != 0 or (year % 100 == 0 and year % 400 != 0):
                year += 1
        return year, month, day

    if not items:
        return []
    soon = min(key(b) for b in items)
    return [b for b in items if key(b) == soon]


def previous_lines(
    score: str | None,
    opponent: str | None,
    competition: str | None,
    penalties: str | None = None,
    champion: bool = False,
) -> list[str]:
    if not score or not opponent:
        return []
    try:
        ours_s, theirs_s = score.split("-", 1)
        ours, theirs = int(ours_s), int(theirs_s)
        if penalties:
            pens_ours_s, pens_theirs_s = penalties.split("-", 1)
            pens_ours, pens_theirs = int(pens_ours_s), int(pens_theirs_s)
            lines = [f"Previo: U {ours}({pens_ours}) - {theirs}({pens_theirs}) {opponent}"]
        else:
            lines = [f"Previo: U {ours} - {theirs} {opponent}"]
    except ValueError:
        lines = [f"Previo: U {score} {opponent}"]
    if competition:
        lines.append(f"{competition} Campeón" if champion else competition)
    elif champion:
        lines.append("Campeón")
    return lines


def previous_line(score: str | None, opponent: str | None, competition: str | None) -> str:
    lines = previous_lines(score, opponent, competition)
    return lines[0] if lines else ""


def football_lines(
    match: Match | None, previous: Match | None, now: datetime, updated: datetime | None
) -> list[str]:
    if updated is None or (now - updated).total_seconds() > 14 * 86400:
        return ["Sin datos del partido"]
    lines: list[str] = []
    next_max = TEXT_MAX_X - (TEXT_X + LOGO_INFO_X + VS_GAP_X)
    prev_max = TEXT_MAX_X - TEXT_X
    if match and match.when and match.when > now:
        lines.append(fit_team_name(match.opponent, next_max, text_width))
        lines.append(f"{match.when.day:02d}/{match.when.month:02d}/{match.when.year}")
        lines.append(f"{match.when:%H:%M}hrs")
        if match.competition:
            lines.append(match.competition)
    prev_lines = previous_lines(
        previous.score if previous else None,
        previous.opponent if previous else None,
        previous.competition if previous else None,
        previous.penalties if previous else None,
        previous.champion if previous else False,
    )
    if prev_lines and prev_lines[0].startswith("Previo:") and previous and previous.opponent:
        prev_lines[0] = fit_previous_line(
            prev_lines[0], previous.opponent, prev_max, text_width
        )
    lines.extend(prev_lines)
    return lines


def weather_word(code: int | None) -> str:
    if code is None:
        return ""
    if code == 0:
        return "despejado"
    if code in (45, 48):
        return "niebla"
    if 51 <= code <= 67 or 80 <= code <= 82:
        return "lluvia"
    if 71 <= code <= 77:
        return "nieve"
    if code >= 95:
        return "tormenta"
    return "nublado"


def compare_to_panel(preview: Image.Image, panel: Image.Image, out: Path) -> Path:
    shot = ImageOps.fit(panel.convert("RGB"), preview.size, method=Image.Resampling.BOX)
    diff = ImageChops.difference(preview.convert("RGB"), shot)
    marked = preview.convert("RGB")
    draw = ImageDraw.Draw(marked)
    pix = diff.load()
    hits = 0
    for y in range(0, preview.height, 4):
        for x in range(0, preview.width, 4):
            r, g, b = pix[x, y]
            if r + g + b > 80:
                hits += 1
                draw.rectangle((x, y, x + 3, y + 3), outline=(255, 0, 0))
    marked.save(out)
    print(f"bloques distintos {hits}")
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description="Plantilla fiel del tablero 800x480")
    parser.add_argument("--photo", type=Path, help="Foto vertical")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument(
        "--mode",
        choices=("layout", "device", "both"),
        default="both",
        help="layout: tintas teoricas. device: paleta medida del e-paper.",
    )
    parser.add_argument("--compare", type=Path, help="Foto o captura del panel para marcar diferencias")
    parser.add_argument("--date", default="2026-12-24")
    parser.add_argument(
        "--football",
        type=Path,
        default=Path(__file__).resolve().parents[1] / "data" / "udechile.json",
        help="JSON del partido, el mismo esquema que descarga el marco",
    )
    parser.add_argument(
        "--birthdays",
        type=Path,
        default=Path(__file__).resolve().parents[1] / "sd_staging" / "cumpleanos.json",
        help="Lista JSON name/month/day",
    )
    args = parser.parse_args()

    photo = Image.open(args.photo) if args.photo else None
    when = date.fromisoformat(args.date)
    now = datetime(when.year, when.month, when.day, 21, 30)
    football = ["Sin datos del partido"]
    if args.football.exists():
        payload = json.loads(args.football.read_text(encoding="utf-8"))
        updated = None
        if payload.get("updated"):
            updated = datetime.fromisoformat(payload["updated"])
        nxt = payload.get("next") or {}
        prev = payload.get("previous") or {}
        match = None
        if nxt.get("opponent") and nxt.get("kickoff"):
            match = Match(
                nxt["opponent"],
                nxt.get("competition") or "",
                datetime.fromisoformat(nxt["kickoff"]),
            )
        previous = None
        if prev.get("opponent"):
            previous = Match(
                prev["opponent"],
                prev.get("competition") or "",
                None,
                prev.get("score"),
                penalties=prev.get("penalties"),
                champion=bool(prev.get("champion")),
            )
        football = football_lines(match, previous, now, updated)
    birthdays: list[Birthday] = []
    if args.birthdays.exists():
        for item in json.loads(args.birthdays.read_text(encoding="utf-8")):
            birthdays.append(Birthday(item["name"], int(item["month"]), int(item["day"])))
    if not birthdays:
        birthdays = [Birthday("Ana", 12, 18)]
    image = render(
        photo,
        "",
        DayForecast("Mañana", 24, 14, 0, 0),
        DayForecast("Hoy", 32, 15, 61, 35),
        None,
        None,
        next_birthday(birthdays, when),
        football,
        when,
    )
    args.out.parent.mkdir(parents=True, exist_ok=True)
    stem = args.out.with_suffix("")
    if args.mode in ("layout", "both"):
        layout_path = args.out if args.mode == "layout" else Path(str(stem) + "_layout.png")
        image.save(layout_path)
        print(layout_path)
    device = to_device_palette(image)
    if args.mode in ("device", "both"):
        device_path = args.out if args.mode == "device" else Path(str(stem) + "_device.png")
        device.save(device_path)
        print(device_path)
    if args.compare:
        compare_to_panel(device, Image.open(args.compare), Path(str(stem) + "_compare.png"))


if __name__ == "__main__":
    main()
