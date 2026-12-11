#!/usr/bin/env python3
"""Generate CEGUI 0.8's pixmap-font resources from the bundled Roboto font.

Pillow is only needed when refreshing the checked-in generated resources; it is
not a build or runtime dependency. The output uses a fixed pixel size so CEGUI
can render text even when its optional FreeType module is disabled.
"""
from __future__ import annotations

import argparse
import unicodedata
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--font", type=Path, default=ROOT / "third_party/roboto/Roboto-Regular.ttf")
    parser.add_argument("--out", type=Path, default=ROOT / "data/cegui")
    parser.add_argument("--size", type=int, default=16)
    args = parser.parse_args()

    font = ImageFont.truetype(str(args.font), args.size)
    ascent, _ = font.getmetrics()
    ranges = (
        range(32, 127),       # printable ASCII
        range(160, 0x0250),   # Latin-1 and Latin Extended
        range(0x0370, 0x0400),  # Greek and Coptic
        range(0x0400, 0x0530),  # Cyrillic
        range(0x2000, 0x2070),  # general punctuation
        range(0x20A0, 0x20D0),  # currency symbols
        range(0x2190, 0x2200),  # arrows
    )
    codepoints = sorted({codepoint for span in ranges for codepoint in span
                         if codepoint == 32 or unicodedata.category(chr(codepoint))[0] not in "CZ"})
    columns = 32
    cell_width = max(32, args.size * 2)
    cell_height = max(32, args.size * 2)
    rows = (len(codepoints) + columns - 1) // columns
    atlas = Image.new("RGBA", (columns * cell_width, rows * cell_height), (255, 255, 255, 0))
    draw = ImageDraw.Draw(atlas)
    imageset_entries: list[str] = []
    font_entries: list[str] = []

    for index, codepoint in enumerate(codepoints):
        character = chr(codepoint)
        left, top, right, bottom = font.getbbox(character)
        width = max(1, right - left)
        height = max(1, bottom - top)
        tile_x = (index % columns) * cell_width + 1
        tile_y = (index // columns) * cell_height + 1

        if right > left and bottom > top:
            draw.text((tile_x - left, tile_y - top), character, font=font,
                      fill=(255, 255, 255, 255))
        advance = font.getlength(character)
        name = f"g{codepoint:04d}"
        imageset_entries.append(
            f'    <Image name="{name}" xPos="{tile_x}" yPos="{tile_y}" '
            f'width="{width}" height="{height}" xOffset="{left}" '
            f'yOffset="{top - ascent}" />'
        )
        font_entries.append(
            f'    <Mapping codepoint="{codepoint}" image="{name}" '
            f'horzAdvance="{advance:.3f}" />'
        )

    images = args.out / "imagesets"
    fonts = args.out / "fonts"
    images.mkdir(parents=True, exist_ok=True)
    fonts.mkdir(parents=True, exist_ok=True)
    atlas.save(images / "LegacyEngineFont.png", optimize=True)
    (images / "LegacyEngineFont.imageset").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<Imageset version="2" name="LegacyEngineFont" '
        'imagefile="LegacyEngineFont.png" autoScaled="vertical" '
        'nativeHorzRes="1280" nativeVertRes="720">\n'
        + "\n".join(imageset_entries) + "\n</Imageset>\n",
        encoding="utf-8",
    )
    (fonts / "LegacyEngineFont.font").write_text(
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<Font version="3" name="LegacyEngineFont" '
        'filename="LegacyEngineFont.imageset" type="Pixmap" '
        'nativeHorzRes="1280" nativeVertRes="720" autoScaled="vertical">\n'
        + "\n".join(font_entries) + "\n</Font>\n",
        encoding="utf-8",
    )
    print(f"Generated CEGUI pixmap font resources under {args.out}")


if __name__ == "__main__":
    main()
