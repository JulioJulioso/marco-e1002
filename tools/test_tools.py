import json
import tempfile
import unittest
from datetime import date, datetime
from pathlib import Path
from zoneinfo import ZoneInfo

from PIL import Image, ImageFont

from build_font import load_font, raster
from dashboard import (
    Birthday,
    DayForecast,
    Match,
    football_lines,
    next_birthday,
    previous_line,
    render,
    weather_word,
)
from prep_sd import prepare
from udechile import build_payload, pick_team

CHILE = ZoneInfo("America/Santiago")


class DashboardTests(unittest.TestCase):
    def test_size_and_photo_on_the_left(self):
        photo = Image.new("RGB", (400, 800), (220, 10, 10))
        image = render(
            photo,
            "Quilpué",
            DayForecast("Mañana", 24, 13, 3),
            DayForecast("Hoy", 22, 12, 0),
            21.4,
            48,
            [Birthday("Ana", 12, 18)],
            ["Universidad de Chile", "vs La Calera"],
            dither_pane=False,
        )
        self.assertEqual(image.size, (800, 480))
        self.assertEqual(image.getpixel((180, 240))[:3], (220, 10, 10))
        self.assertEqual(image.getpixel((700, 20))[:3], (255, 255, 255))
        self.assertEqual(image.getpixel((360, 40))[:3], (0, 0, 255))

    def test_vs_gap_clears_the_vs_label(self):
        from marco_render import GLYPHS, VS_GAP_X

        width = GLYPHS[ord("v")].advance + GLYPHS[ord("s")].advance
        self.assertGreaterEqual(VS_GAP_X, width + 8)

    def test_no_photo_keeps_the_left_column(self):
        image = render(None, "Quilpué", None, None, None, None, [], [])
        self.assertEqual(image.getpixel((360, 40))[:3], (0, 0, 255))
        self.assertNotEqual(image.getpixel((20, 20))[:3], (255, 255, 255))
        # Below the date/weather band the text column stays white.
        self.assertEqual(image.getpixel((500, 120))[:3], (255, 255, 255))

    def test_birthday_is_this_month_and_not_past(self):
        items = [
            Birthday("Ana", 12, 2),
            Birthday("Leo", 12, 18),
            Birthday("Paz", 1, 3),
            Birthday("Nico", 12, 18),
        ]
        found = next_birthday(items, date(2026, 12, 3))
        self.assertEqual([b.name for b in found], ["Leo", "Nico"])
        wrapped = next_birthday(items, date(2026, 12, 20))
        self.assertEqual([b.name for b in wrapped], ["Paz"])

    def test_weather_words(self):
        self.assertEqual(weather_word(0), "despejado")
        self.assertEqual(weather_word(61), "lluvia")
        self.assertEqual(weather_word(95), "tormenta")

    def test_stale_football_is_hidden(self):
        now = datetime(2026, 12, 3, 21, 30, tzinfo=CHILE)
        match = Match(
            "Everton",
            "Liga de Primera",
            datetime(2026, 12, 7, 18, 0, tzinfo=CHILE),
            position=2,
        )
        old = datetime(2026, 11, 1, tzinfo=CHILE)
        self.assertEqual(football_lines(match, None, now, old), ["Sin datos del partido"])
        lines = football_lines(
            match,
            Match(
                "Coquimbo Unido",
                "Copa Chile",
                datetime(2026, 11, 20, 18, 0, tzinfo=CHILE),
                "2-0",
            ),
            now,
            now,
        )
        self.assertEqual(lines[0], "Everton")
        self.assertIn("07/12/2026", lines)
        self.assertIn("18:00hrs", lines)
        self.assertIn("Previo: U 2 - 0 COQ", lines)
        self.assertIn("Copa Chile", lines)
        self.assertEqual(lines[-2:], ["Previo: U 2 - 0 COQ", "Copa Chile"])

    def test_previous_line_scoreboard(self):
        self.assertEqual(
            previous_line("2-0", "Coquimbo Unido", "Copa Chile"),
            "Previo: U 2 - 0 Coquimbo Unido",
        )

    def test_previous_penalties_and_champion(self):
        from dashboard import previous_lines

        self.assertEqual(
            previous_lines("1-1", "Colo-Colo", "Copa Chile", "3-2", True),
            ["Previo: U 1(3) - 1(2) Colo-Colo", "Copa Chile Campeón"],
        )

    def test_full_name_when_it_fits_and_diminutive_when_it_does_not(self):
        from marco_render import (
            LOGO_INFO_X,
            TEXT_MAX_X,
            TEXT_X,
            VS_GAP_X,
            text_width,
        )
        from marco_teams import fit_previous_line, fit_team_name, team_diminutive

        next_max = TEXT_MAX_X - (TEXT_X + LOGO_INFO_X + VS_GAP_X)
        prev_max = TEXT_MAX_X - TEXT_X
        self.assertEqual(team_diminutive("Universidad Católica"), "UC")
        self.assertEqual(team_diminutive("Colo-Colo"), "CC")
        self.assertEqual(fit_team_name("Everton", next_max, text_width), "Everton")
        self.assertLessEqual(text_width("Universidad Católica"), next_max)
        self.assertEqual(
            fit_team_name("Universidad Católica", next_max, text_width),
            "Universidad Católica",
        )
        self.assertGreater(text_width("Universidad de Concepción"), next_max)
        self.assertEqual(
            fit_team_name("Universidad de Concepción", next_max, text_width), "UDC"
        )
        compact = "Previo: U 1(3) - 1(2) Colo-Colo"
        self.assertGreater(text_width(compact), prev_max)
        self.assertEqual(
            fit_previous_line(compact, "Colo-Colo", prev_max, text_width),
            "Previo: U 1(3) - 1(2) CC",
        )
        long_prev = "Previo: U 2 - 0 Universidad de Concepción"
        self.assertEqual(
            fit_previous_line(
                long_prev, "Universidad de Concepción", prev_max, text_width
            ),
            "Previo: U 2 - 0 UDC",
        )
        self.assertEqual(
            fit_team_name("Club Deportivo Ejemplo Norte", 90, text_width), "CDEN"
        )

    def test_weather_and_cake_icons_use_spectra_inks(self):
        from marco_render import ASSETS

        palette = {
            (0, 0, 0),
            (255, 255, 255),
            (255, 255, 0),
            (255, 0, 0),
            (0, 255, 0),
            (0, 0, 255),
        }
        for name in ("clear", "partly", "cloudy", "fog", "rain", "snow", "storm"):
            icon = Image.open(ASSETS / "weather" / f"{name}.png").convert("RGB")
            colors = {icon.getpixel((x, y)) for y in range(icon.height) for x in range(icon.width)}
            self.assertTrue(colors <= palette, name)
            self.assertEqual(icon.size, (48, 48))
        cake = Image.open(ASSETS / "cake" / "cake.png").convert("RGB")
        colors = {cake.getpixel((x, y)) for y in range(cake.height) for x in range(cake.width)}
        self.assertTrue(colors <= palette)
        self.assertEqual(cake.size, (28, 28))

    def test_date_top_and_previo_bottom(self):
        image = render(
            None,
            "",
            DayForecast("Mañana", 24, 14, 0, 0),
            DayForecast("Hoy", 32, 15, 61, 35),
            None,
            None,
            [Birthday("Ana", 12, 18)],
            [
                "Everton",
                "09/12/2026",
                "19:00hrs",
                "Liga de Primera",
                "Previo: U 2 - 0 Coquimbo Unido",
                "Copa Chile",
            ],
            date(2026, 12, 4),
        )
        # Fecha near the top edge of the text column.
        self.assertNotEqual(image.getpixel((376, 6))[:3], (255, 255, 255))
        # Official U logo: blue field + red letter.
        self.assertEqual(image.getpixel((401, 297))[:3], (0, 0, 255))
        self.assertEqual(image.getpixel((386, 295))[:3], (255, 0, 0))
        # Previo sits on the bottom band.
        bottom = [image.getpixel((x, y))[:3] for y in range(460, 478) for x in range(376, 780)]
        self.assertTrue(any(p != (255, 255, 255) for p in bottom))

    def test_dithered_photo_uses_spectra_ink(self):
        photo = Image.new("RGB", (400, 800), (180, 40, 40))
        image = render(
            photo,
            "",
            DayForecast("Mañana", 24, 13, 3),
            DayForecast("Hoy", 22, 12, 0),
            None,
            None,
            [],
            ["Sin datos del partido"],
            date(2026, 12, 24),
        )
        palette = {
            (0, 0, 0),
            (255, 255, 255),
            (255, 255, 0),
            (255, 0, 0),
            (0, 255, 0),
            (0, 0, 255),
        }
        sample = {image.getpixel((x, y))[:3] for y in range(0, 480, 20) for x in range(0, 360, 20)}
        self.assertTrue(sample <= palette)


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

    def test_repo_json_is_fresh_on_24_dec_2026(self):
        payload = json.loads(
            (Path(__file__).resolve().parents[1] / "data" / "udechile.json").read_text(
                encoding="utf-8"
            )
        )
        now = datetime(2026, 12, 24, 21, 30, tzinfo=CHILE)
        updated = datetime.fromisoformat(payload["updated"]).replace(tzinfo=CHILE)
        self.assertLessEqual((now - updated).total_seconds(), 14 * 86400)
        self.assertIsNone(payload["next"])
        self.assertEqual(payload["previous"]["opponent"], "Colo-Colo")
        self.assertEqual(payload["previous"]["score"], "1-1")
        self.assertEqual(payload["previous"]["penalties"], "3-2")
        self.assertTrue(payload["previous"]["champion"])

    def test_final_on_penalties_marks_champion(self):
        fixtures = {
            "response": [
                {
                    "fixture": {"date": "2026-12-20T21:00:00+00:00", "status": {"short": "PEN"}},
                    "league": {"name": "Copa Chile", "round": "Final"},
                    "teams": {
                        "home": {"name": "Universidad de Chile", "winner": True},
                        "away": {"name": "Colo-Colo", "winner": False},
                    },
                    "goals": {"home": 1, "away": 1},
                    "score": {"penalty": {"home": 3, "away": 2}},
                }
            ]
        }
        payload = build_payload(fixtures, {"response": []}, datetime(2026, 12, 24, 15, 0, tzinfo=CHILE))
        self.assertIsNone(payload["next"])
        self.assertEqual(payload["previous"]["score"], "1-1")
        self.assertEqual(payload["previous"]["penalties"], "3-2")
        self.assertTrue(payload["previous"]["champion"])

    def test_semifinal_is_not_champion(self):
        fixtures = {
            "response": [
                {
                    "fixture": {"date": "2026-11-10T21:00:00+00:00", "status": {"short": "FT"}},
                    "league": {"name": "Copa Chile", "round": "Semi-finals"},
                    "teams": {
                        "home": {"name": "Universidad de Chile", "winner": True},
                        "away": {"name": "Cobresal", "winner": False},
                    },
                    "goals": {"home": 2, "away": 0},
                }
            ]
        }
        payload = build_payload(fixtures, {"response": []}, datetime(2026, 12, 24, 15, 0, tzinfo=CHILE))
        self.assertNotIn("champion", payload["previous"])

    def test_missing_key_fails(self):
        import os
        import subprocess
        import sys

        env = os.environ.copy()
        env.pop("APISPORTS_KEY", None)
        result = subprocess.run(
            [sys.executable, str(Path(__file__).resolve().parent / "udechile.py")],
            env=env,
            capture_output=True,
            text=True,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("APISPORTS_KEY", result.stderr + result.stdout)


def _ink_rows(bits: bytes, width: int, height: int) -> list[int]:
    rows = []
    stride = (width + 7) // 8
    for y in range(height):
        on = False
        for x in range(width):
            if bits[y * stride + x // 8] & (0x80 >> (x % 8)):
                on = True
                break
        rows.append(on)
    return rows


class FontTests(unittest.TestCase):
    def test_letters_share_a_baseline_and_keep_the_accent(self):
        font = load_font()
        glyphs = {ch: raster(font, ch) for ch in "Qeéuilñ"}
        bottoms = []
        for ch in "euil":
            width, height, _advance, bits = glyphs[ch]
            ink = [i for i, on in enumerate(_ink_rows(bits, width, height)) if on]
            self.assertTrue(ink, ch)
            bottoms.append(ink[-1])
        self.assertEqual(len(set(bottoms)), 1)
        q_w, q_h, _q_a, q_bits = glyphs["Q"]
        q_bottom = [i for i, on in enumerate(_ink_rows(q_bits, q_w, q_h)) if on][-1]
        self.assertGreaterEqual(q_bottom, bottoms[0])
        e_w, e_h, _e_a, e_bits = glyphs["e"]
        accent_w, accent_h, _accent_a, accent_bits = glyphs["é"]
        e_top = next(i for i, on in enumerate(_ink_rows(e_bits, e_w, e_h)) if on)
        accent_top = next(i for i, on in enumerate(_ink_rows(accent_bits, accent_w, accent_h)) if on)
        self.assertLess(accent_top, e_top)
        n_w, n_h, _n_a, n_bits = glyphs["ñ"]
        n_plain = raster(font, "n")
        plain_top = next(i for i, on in enumerate(_ink_rows(n_plain[3], n_plain[0], n_plain[1])) if on)
        n_top = next(i for i, on in enumerate(_ink_rows(n_bits, n_w, n_h)) if on)
        self.assertLess(n_top, plain_top)


if __name__ == "__main__":
    unittest.main()
