"""Prepara la carpeta que va a la micro SD.

Aplica la orientacion del EXIF, deja JPEG baseline y separa horizontales de
verticales. No convierte a la paleta del panel: el marco ditheriza al mostrar.
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path

from PIL import Image, ImageOps

LONG_EDGE = 1600
JPEG_QUALITY = 92
EXAMPLE_CONFIG = {
    "timezone": "CLT4CLST,M9.1.6/24,M4.1.6/24",
    "dash_start": "21:30",
    "dash_end": "23:00",
    "button_minutes": 20,
    "photo_mode": "shuffle",
    "place_name": "Quilpué",
    "latitude": -33.047,
    "longitude": -71.443,
    "temp_offset_c": 0.0,
    "football_url": "https://raw.githubusercontent.com/JulioJulioso/marco-e1002/main/data/udechile.json",
    "editor_password": "cambiar-esto",
    "ntfy_url": "",
}


def export_jpeg(src: Path, dest_dir_h: Path, dest_dir_v: Path) -> tuple[int, int]:
    with Image.open(src) as image:
        image = ImageOps.exif_transpose(image).convert("RGB")
        scale = LONG_EDGE / max(image.width, image.height)
        if scale < 1:
            size = (max(1, round(image.width * scale)), max(1, round(image.height * scale)))
            image = image.resize(size, Image.Resampling.LANCZOS)
        folder = dest_dir_v if image.height > image.width else dest_dir_h
        folder.mkdir(parents=True, exist_ok=True)
        image.save(
            folder / f"{src.stem}.jpg",
            format="JPEG",
            quality=JPEG_QUALITY,
            optimize=True,
            progressive=False,
            subsampling=0,
        )
        return image.width, image.height


def prepare(src: Path, dest: Path) -> tuple[int, int]:
    horizontal = dest / "images" / "horizontal"
    vertical = dest / "images" / "vertical"
    dest_root = dest.resolve()
    n_h = n_v = 0
    for path in sorted(src.rglob("*")):
        if not path.is_file():
            continue
        resolved = path.resolve()
        if resolved == dest_root or dest_root in resolved.parents:
            continue
        if path.suffix.lower() not in {".jpg", ".jpeg", ".png", ".webp"}:
            continue
        width, height = export_jpeg(path, horizontal, vertical)
        if height > width:
            n_v += 1
        else:
            n_h += 1
        del width, height
    config_path = dest / "marco.json"
    if not config_path.exists():
        config_path.write_text(json.dumps(EXAMPLE_CONFIG, indent=2) + "\n", encoding="utf-8")
    birthdays = dest / "cumpleanos.json"
    if not birthdays.exists():
        birthdays.write_text("[]\n", encoding="utf-8")
    return n_h, n_v


def main() -> None:
    parser = argparse.ArgumentParser(description="Arma la carpeta de la micro SD")
    parser.add_argument("--src", type=Path, required=True)
    parser.add_argument("--dest", type=Path, required=True)
    args = parser.parse_args()
    n_h, n_v = prepare(args.src, args.dest)
    print(f"horizontales {n_h}")
    print(f"verticales {n_v}")
    if n_v < 4:
        print("Hay pocas fotos verticales: el tablero va a repetirlas.")
    print("Formatea la tarjeta a FAT32. 32 GB es el maximo. Copia el contenido de esta carpeta a la raiz.")


if __name__ == "__main__":
    main()
