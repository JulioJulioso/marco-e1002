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


def _side(fixture: dict) -> tuple[str, str | None]:
    teams = fixture.get("teams") or {}
    home = (teams.get("home") or {}).get("name") or ""
    away = (teams.get("away") or {}).get("name") or ""
    goals = fixture.get("goals") or {}
    ours_home = home == TEAM
    opponent = away if ours_home else home
    gh, ga = goals.get("home"), goals.get("away")
    score = None
    if gh is not None and ga is not None:
        ours, theirs = (gh, ga) if ours_home else (ga, gh)
        score = f"{ours}-{theirs}"
    return opponent, score


def build_payload(fixtures: dict, standings: dict, now: datetime) -> dict:
    rows = []
    for fixture in fixtures.get("response", []):
        when = _local((fixture.get("fixture") or {}).get("date"))
        if not when:
            continue
        opponent, score = _side(fixture)
        status = ((fixture.get("fixture") or {}).get("status") or {}).get("short") or ""
        league = (fixture.get("league") or {}).get("name") or ""
        rows.append(
            {"when": when, "opponent": opponent, "score": score, "status": status, "league": league}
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
        else:
            body["kickoff"] = row["when"]
        return body

    return {
        "updated": now_s,
        "team": TEAM,
        "next": match(coming, False),
        "previous": match(last, True),
    }


def fetch(key: str, now: datetime | None = None) -> dict:
    now = now or datetime.now(CHILE)
    found = pick_team(_get("/teams?search=" + urllib.parse.quote(TEAM), key))
    if not found:
        raise SystemExit("No encontre el equipo masculino")
    season = now.astimezone(CHILE).year
    fixtures = _get(f"/fixtures?team={found}&season={season}", key)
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
            print("APISPORTS_KEY no esta. No reescribo el JSON.")
            return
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
