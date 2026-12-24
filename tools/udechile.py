"""Arma el JSON del primer equipo masculino de Universidad de Chile.

La clave va en el entorno APISPORTS_KEY. El marco solo descarga el JSON.
"""

from __future__ import annotations

import argparse
import json
import os
import urllib.parse
import urllib.request
from datetime import datetime
from pathlib import Path
from zoneinfo import ZoneInfo

API = "https://v3.football.api-sports.io"
CHILE = ZoneInfo("America/Santiago")
TEAM = "Universidad de Chile"


def _get(path: str, key: str) -> dict:
    request = urllib.request.Request(API + path, headers={"x-apisports-key": key})
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def pick_team(payload: dict) -> int | None:
    chosen = None
    for item in payload.get("response", []):
        team = item.get("team") or item
        name = team.get("name") or ""
        lowered = name.lower()
        if any(word in lowered for word in ("femen", "women", "(w)", "sub-")):
            continue
        if name == TEAM:
            return team.get("id")
        if chosen is None and "universidad de chile" in lowered:
            chosen = team.get("id")
    return chosen


def _local(iso: str | None) -> str | None:
    if not iso:
        return None
    parsed = datetime.fromisoformat(iso.replace("Z", "+00:00"))
    if parsed.tzinfo is None:
        parsed = parsed.replace(tzinfo=CHILE)
    return parsed.astimezone(CHILE).strftime("%Y-%m-%dT%H:%M:%S")


def _pair(ours_home: bool, home, away) -> str | None:
    if home is None or away is None:
        return None
    ours, theirs = (home, away) if ours_home else (away, home)
    return f"{ours}-{theirs}"


def _is_final(round_name: str) -> bool:
    lowered = (round_name or "").strip().lower()
    if "semi" in lowered or "quarter" in lowered or "cuarto" in lowered:
        return False
    return lowered == "final" or lowered.endswith(" final")


def _won(fixture: dict, ours_home: bool, score: str | None, penalties: str | None) -> bool:
    teams = fixture.get("teams") or {}
    ours = teams.get("home" if ours_home else "away") or {}
    theirs = teams.get("away" if ours_home else "home") or {}
    if ours.get("winner") is True:
        return True
    if theirs.get("winner") is True:
        return False
    pair = penalties or score
    if not pair or "-" not in pair:
        return False
    left, right = pair.split("-", 1)
    try:
        return int(left) > int(right)
    except ValueError:
        return False


def _side(fixture: dict) -> tuple[str, str | None, str | None]:
    teams = fixture.get("teams") or {}
    home = (teams.get("home") or {}).get("name") or ""
    away = (teams.get("away") or {}).get("name") or ""
    goals = fixture.get("goals") or {}
    pens = ((fixture.get("score") or {}).get("penalty") or {})
    ours_home = home == TEAM
    opponent = away if ours_home else home
    score = _pair(ours_home, goals.get("home"), goals.get("away"))
    penalties = _pair(ours_home, pens.get("home"), pens.get("away"))
    return opponent, score, penalties


def build_payload(fixtures: dict, standings: dict, now: datetime) -> dict:
    rows = []
    for fixture in fixtures.get("response", []):
        when = _local((fixture.get("fixture") or {}).get("date"))
        if not when:
            continue
        opponent, score, penalties = _side(fixture)
        status = ((fixture.get("fixture") or {}).get("status") or {}).get("short") or ""
        league_info = fixture.get("league") or {}
        league = league_info.get("name") or ""
        ours_home = ((fixture.get("teams") or {}).get("home") or {}).get("name") == TEAM
        champion = bool(
            score
            and _is_final(league_info.get("round") or "")
            and _won(fixture, ours_home, score, penalties)
        )
        rows.append(
            {
                "when": when,
                "opponent": opponent,
                "score": score,
                "penalties": penalties,
                "champion": champion,
                "status": status,
                "league": league,
            }
        )
    rows.sort(key=lambda row: row["when"])
    now_s = now.astimezone(CHILE).strftime("%Y-%m-%dT%H:%M:%S")
    coming = next(
        (row for row in rows if row["when"] > now_s and row["status"] not in {"FT", "AET", "PEN"}),
        None,
    )
    played = [row for row in rows if row["score"] and row["when"] <= now_s]
    last = played[-1] if played else None
    position = None
    table_league = ""
    for block in standings.get("response", []):
        league = block.get("league") or {}
        table_league = league.get("name") or table_league
        for group in league.get("standings") or []:
            for row in group:
                if ((row.get("team") or {}).get("name")) == TEAM:
                    position = row.get("rank")
    primera = "primera" in table_league.lower()
    rank = position if primera else None

    def match(row: dict | None, with_score: bool) -> dict | None:
        if not row:
            return None
        body = {
            "opponent": row["opponent"],
            "competition": row["league"],
            "position": rank,
        }
        if with_score:
            body["score"] = row["score"]
            if row.get("penalties"):
                body["penalties"] = row["penalties"]
            if row.get("champion"):
                body["champion"] = True
        else:
            body["kickoff"] = row["when"]
        return body

    return {
        "updated": now_s,
        "team": TEAM,
        "next": match(coming, False),
        "previous": match(last, True),
    }


def _merge_fixtures(first: dict, second: dict) -> dict:
    rows = list(first.get("response") or [])
    seen = {
        ((row.get("fixture") or {}).get("id"), (row.get("fixture") or {}).get("date"))
        for row in rows
    }
    for row in second.get("response") or []:
        key = ((row.get("fixture") or {}).get("id"), (row.get("fixture") or {}).get("date"))
        if key not in seen:
            rows.append(row)
            seen.add(key)
    return {"response": rows}


def fetch(key: str, now: datetime | None = None) -> dict:
    now = now or datetime.now(CHILE)
    found = pick_team(_get("/teams?search=" + urllib.parse.quote(TEAM), key))
    if not found:
        raise SystemExit("No encontre el equipo masculino")
    season = now.astimezone(CHILE).year
    fixtures = _get(f"/fixtures?team={found}&season={season}", key)
    try:
        nxt = _get(f"/fixtures?team={found}&season={season + 1}", key)
        fixtures = _merge_fixtures(fixtures, nxt)
    except OSError:
        pass
    standings = _get(f"/standings?league=265&season={season}", key)
    return build_payload(fixtures, standings, now)


def main() -> None:
    parser = argparse.ArgumentParser(description="JSON de Universidad de Chile")
    parser.add_argument("--out", type=Path)
    parser.add_argument("--fixture", type=Path)
    parser.add_argument("--standings", type=Path)
    args = parser.parse_args()
    if args.fixture:
        fixtures = json.loads(args.fixture.read_text(encoding="utf-8"))
        standings = (
            json.loads(args.standings.read_text(encoding="utf-8")) if args.standings else {"response": []}
        )
        payload = build_payload(fixtures, standings, datetime(2026, 12, 3, 21, 30, tzinfo=CHILE))
    else:
        key = os.environ.get("APISPORTS_KEY", "")
        if not key:
            raise SystemExit("APISPORTS_KEY no esta. No reescribo el JSON.")
        payload = fetch(key)
    text = json.dumps(payload, ensure_ascii=False, indent=2) + "\n"
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(text, encoding="utf-8")
        print(args.out)
    else:
        print(text, end="")


if __name__ == "__main__":
    main()
