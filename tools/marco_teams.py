"""Official Chilean club diminutives, parsed from main/marco_teams.c.

Firmware and the host preview share that table. Unknown clubs keep the full
name when it fits; otherwise they get documented initials, then a safe trim.
"""

from __future__ import annotations

import re
import unicodedata
from collections.abc import Callable
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TEAMS_C = ROOT / "main" / "marco_teams.c"


def _load_table() -> dict[str, str]:
    text = TEAMS_C.read_text(encoding="utf-8")
    pairs = re.findall(r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*\}', text)
    return {_fold(name): code for name, code in pairs}


def _fold(name: str) -> str:
    decomposed = unicodedata.normalize("NFD", name)
    stripped = "".join(ch for ch in decomposed if unicodedata.category(ch) != "Mn")
    cleaned = []
    space = True
    for ch in stripped.upper():
        if ch in " -.'":
            if not space:
                cleaned.append(" ")
                space = True
        else:
            cleaned.append(ch)
            space = False
    return "".join(cleaned).strip()


TABLE = _load_table()


def team_diminutive(name: str) -> str | None:
    if not name:
        return None
    return TABLE.get(_fold(name))


def derive_initials(name: str) -> str:
    folded = _fold(name)
    letters: list[str] = []
    words = folded.split()
    for word in words:
        if word in {"DE", "LA", "DEL"}:
            continue
        letters.append(word[0])
        if len(letters) == 4:
            break
    if len(letters) < 2:
        letters = [ch for ch in folded if ch != " "][:3]
    return "".join(letters)


def _trim_to_width(text: str, max_px: int, width_of: Callable[[str], int]) -> str:
    out = text
    while out and width_of(out) > max_px:
        out = out[:-1]
    return out


def fit_team_name(name: str, max_px: int, width_of: Callable[[str], int]) -> str:
    if not name:
        return ""
    if width_of(name) <= max_px:
        return name
    code = team_diminutive(name) or derive_initials(name)
    if code and width_of(code) <= max_px:
        return code
    return _trim_to_width(code or name, max_px, width_of)


def fit_previous_line(
    line: str, opponent: str, max_px: int, width_of: Callable[[str], int]
) -> str:
    if width_of(line) <= max_px or not opponent or not line.endswith(opponent):
        return line
    prefix_w = width_of(line) - width_of(opponent)
    fitted = fit_team_name(opponent, max_px - prefix_w, width_of)
    return line[: -len(opponent)] + fitted
