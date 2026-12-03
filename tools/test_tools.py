import json
import tempfile
import unittest
from datetime import date, datetime
from pathlib import Path
from zoneinfo import ZoneInfo

from PIL import Image

from dashboard import Birthday, DayForecast, Match, football_lines, next_birthday, render, weather_word
from prep_sd import prepare
from udechile import build_payload, pick_team

CHILE = ZoneInfo("America/Santiago")


class DashboardTests(unittest.TestCase):
    def test_size_and_photo_on_the_left(self):
        photo = Image.new("RGB", (400, 800), (220, 10, 10))
        image = render(
            photo,
            "Quilpue",
            DayForecast("Manana", 24, 13, 3),
            DayForecast("Hoy", 22, 12, 0),
            21.4,
            48,
            [Birthday("Ana", 12, 18)],
            ["Universidad de Chile", "vs La Calera"],
        )
        self.assertEqual(image.size, (800, 480))
        self.assertEqual(image.getpixel((180, 240))[:3], (220, 10, 10))
        self.assertEqual(image.getpixel((700, 20))[:3], (255, 255, 255))

    def test_no_photo_uses_the_full_width(self):
        image = render(None, "Quilpue", None, None, None, None, [], [])
        self.assertNotEqual(image.getpixel((30, 30))[:3], (255, 255, 255))

    def test_birthday_is_this_month_and_not_past(self):
        items = [
            Birthday("Ana", 12, 2),
            Birthday("Leo", 12, 18),
            Birthday("Paz", 1, 3),
            Birthday("Nico", 12, 18),
        ]
        found = next_birthday(items, date(2026, 12, 3))
        self.assertEqual([b.name for b in found], ["Leo", "Nico"])
        self.assertEqual(next_birthday(items, date(2026, 12, 20)), [])

    def test_weather_words(self):
        self.assertEqual(weather_word(0), "despejado")
        self.assertEqual(weather_word(61), "lluvia")
        self.assertEqual(weather_word(95), "tormenta")

    def test_stale_football_is_hidden(self):
        now = datetime(2026, 12, 3, 21, 30, tzinfo=CHILE)
        match = Match(
            "La Calera",
            "Liga de Primera",
            datetime(2026, 12, 6, 18, 0, tzinfo=CHILE),
            position=2,
        )
        old = datetime(2026, 11, 1, tzinfo=CHILE)
        self.assertEqual(football_lines(match, None, now, old), [])
        lines = football_lines(
            match,
            Match(
                "Concepcion",
                "Liga de Primera",
                datetime(2026, 11, 20, 18, 0, tzinfo=CHILE),
                "2-1",
                2,
            ),
            now,
            now,
        )
        self.assertIn("vs La Calera", lines)
        self.assertTrue(any("2-1" in line and "2°" in line for line in lines))


class PrepTests(unittest.TestCase):
    def test_splits_and_bakes_orientation(self):
        with tempfile.TemporaryDirectory() as raw:
            root = Path(raw)
            wide = Image.new("RGB", (2000, 1000), (10, 20, 30))
            wide.save(root / "wide.jpg", quality=90)
            tall = Image.new("RGB", (800, 1600), (1, 2, 3))
            tall.save(root / "tall.png")
            out = root / "sd"
            n_h, n_v = prepare(root, out)
            self.assertEqual((n_h, n_v), (1, 1))
            horizontal = Image.open(out / "images" / "horizontal" / "wide.jpg")
            try:
                self.assertLessEqual(max(horizontal.size), 1600)
                self.assertGreater(horizontal.width, horizontal.height)
            finally:
                horizontal.close()
            config = json.loads((out / "marco.json").read_text(encoding="utf-8"))
            self.assertEqual(config["dash_start"], "21:30")
            self.assertEqual(json.loads((out / "cumpleanos.json").read_text(encoding="utf-8")), [])
            self.assertIn(b"\xff\xd8", (out / "images" / "vertical" / "tall.jpg").read_bytes()[:2])


class FootballTests(unittest.TestCase):
    def test_picks_the_mens_team(self):
        payload = {
            "response": [
                {"team": {"id": 9, "name": "Universidad de Chile W"}},
                {"team": {"id": 3, "name": "Universidad de Chile"}},
            ]
        }
        self.assertEqual(pick_team(payload), 3)

    def test_builds_next_previous_and_hides_cup_position(self):
        fixtures = {
            "response": [
                {
                    "fixture": {"date": "2026-11-22T21:00:00+00:00", "status": {"short": "FT"}},
                    "league": {"name": "Copa Chile"},
                    "teams": {"home": {"name": "Universidad de Chile"}, "away": {"name": "Cobresal"}},
                    "goals": {"home": 1, "away": 0},
                },
                {
                    "fixture": {"date": "2026-12-06T21:00:00+00:00", "status": {"short": "NS"}},
                    "league": {"name": "Primera Division"},
                    "teams": {"home": {"name": "Universidad de Chile"}, "away": {"name": "Union La Calera"}},
                    "goals": {"home": None, "away": None},
                },
            ]
        }
        standings = {
            "response": [
                {
                    "league": {
                        "name": "Copa Chile",
                        "standings": [[{"rank": 2, "team": {"name": "Universidad de Chile"}}]],
                    }
                }
            ]
        }
        payload = build_payload(fixtures, standings, datetime(2026, 12, 3, 21, 30, tzinfo=CHILE))
        self.assertEqual(payload["next"]["opponent"], "Union La Calera")
        self.assertEqual(payload["next"]["kickoff"], "2026-12-06T18:00:00")
        self.assertIsNone(payload["next"]["position"])
        self.assertEqual(payload["previous"]["score"], "1-0")

    def test_past_kickoff_is_not_next(self):
        fixtures = {
            "response": [
                {
                    "fixture": {"date": "2026-12-03T21:00:00+00:00", "status": {"short": "1H"}},
                    "league": {"name": "Primera Division"},
                    "teams": {"home": {"name": "Audax Italiano"}, "away": {"name": "Universidad de Chile"}},
                    "goals": {"home": None, "away": None},
                }
            ]
        }
        standings = {
            "response": [
                {
                    "league": {
                        "name": "Primera Division",
                        "standings": [[{"rank": 2, "team": {"name": "Universidad de Chile"}}]],
                    }
                }
            ]
        }
        payload = build_payload(fixtures, standings, datetime(2026, 12, 3, 21, 30, tzinfo=CHILE))
        self.assertIsNone(payload["next"])


if __name__ == "__main__":
    unittest.main()
