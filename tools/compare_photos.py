"""Compara la misma foto en recorte horizontal 800x480 y vertical 360x480.

Usa el mismo cover + CDR + Floyd-Steinberg de paleta medida que el preview.
"""

from __future__ import annotations

import argparse
from pathlib import Path

from PIL import Image

from marco_render import cover_resize, dither_photo, to_device_palette


def main() -> None:
    parser = argparse.ArgumentParser(description="Comparar recorte horizontal y vertical")
    parser.add_argument("--photo", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    photo = Image.open(args.photo)
    args.out.mkdir(parents=True, exist_ok=True)
    horizontal = dither_photo(cover_resize(photo, 800, 480))
    vertical = dither_photo(cover_resize(photo, 360, 480))
    horizontal.save(args.out / "horizontal_layout.png")
    vertical.save(args.out / "vertical_layout.png")
    to_device_palette(horizontal).save(args.out / "horizontal_device.png")
    to_device_palette(vertical).save(args.out / "vertical_device.png")
    print(args.out)


if __name__ == "__main__":
    main()
