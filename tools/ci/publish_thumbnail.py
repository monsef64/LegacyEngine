#!/usr/bin/env python3
"""Publish a window capture of the Qt editor as workflow annotations.

The Qt smoke check can write raw RGB captures (``LEGACY_QT_SCREENSHOT_DIR``).
Job logs and artifacts are not readable from every network, but annotations
are, so this script reduces one capture to a small indexed image and prints it
as ``::notice`` messages, to be reassembled where the annotations can be read:

    THUMB <name> <width> <height> <palette> <sha256>   header, one message
    THUMB <name> <part>/<parts> <base64>               data, in order

The palette is 16 colours as concatenated hex RRGGBB values. The data is the
zlib-compressed palette indices of the rows, left to right, top to bottom
(two 4-bit values per byte, low nibble first), in base64. Each index is stored
as its difference from the pixel to its left (modulo 16; the first pixel of a
row is absolute), which makes the flat areas of a window compress to nothing.
If the result would not fit, the image is halved until it does.

Usage: publish_thumbnail.py <capture prefix> <name>
"""
import base64
import glob
import hashlib
import os
import struct
import sys
import zlib

MAX_PARTS = 9  # A step emits at most 10 notices; one carries the header.
PART_CHARS = 3600
COLOURS = 16


def quantize(pixels):
    """Maps RGB bytes to at most COLOURS colours; returns (palette, indices)."""
    # Bins of 3 bits per channel keep one flat colour together despite dithering
    # and anti-aliasing; the palette then holds the mean colour of each common bin.
    sums = {}
    for at in range(0, len(pixels), 3):
        r, g, b = pixels[at], pixels[at + 1], pixels[at + 2]
        entry = sums.setdefault((r >> 5, g >> 5, b >> 5), [0, 0, 0, 0])
        entry[0] += 1
        entry[1] += r
        entry[2] += g
        entry[3] += b
    common = sorted(sums.items(), key=lambda item: -item[1][0])[: COLOURS - 1]
    palette = [tuple(round(c / entry[0]) for c in entry[1:]) for _, entry in common]
    nearest = {}

    def index_for(key):
        found = nearest.get(key)
        if found is None:
            centre = [(k << 5) + 16 for k in key]
            found = min(
                range(len(palette)),
                key=lambda i: sum((a - b) ** 2 for a, b in zip(centre, palette[i])),
            )
            nearest[key] = found
        return found

    indices = bytearray(len(pixels) // 3)
    for at in range(0, len(pixels), 3):
        key = (pixels[at] >> 5, pixels[at + 1] >> 5, pixels[at + 2] >> 5)
        indices[at // 3] = index_for(key) if palette else 0
    return palette, bytes(indices)


def encode(indices, width):
    """Packs the rows: each index as the difference from its left neighbour."""
    coded = bytearray(len(indices))
    for at, value in enumerate(indices):
        left = indices[at - 1] if at % width else 0
        coded[at] = (value - left) & 15
    packed = bytearray()
    for at in range(0, len(coded) - 1, 2):
        packed.append(coded[at] | (coded[at + 1] << 4))
    if len(coded) % 2:
        packed.append(coded[-1])
    return bytes(packed)


def halve(pixels, width, height):
    """Averages 2x2 blocks; returns (pixels, width, height)."""
    rows, columns = height // 2 * 2, width // 2 * 2
    smaller = bytearray()
    for y in range(0, rows, 2):
        top, below = y * width * 3, (y + 1) * width * 3
        for x in range(0, columns, 2):
            at = x * 3
            for channel in range(3):
                smaller.append((pixels[top + at + channel] + pixels[top + at + 3 + channel] +
                                pixels[below + at + channel] + pixels[below + at + 3 + channel]) // 4)
    return bytes(smaller), columns // 2, rows // 2


def notice(title, message):
    for old, new in (("%", "%25"), ("\r", ""), ("\n", "%0A")):
        message = message.replace(old, new)
    print("::notice title=" + title.replace("%", "%25") + "::" + message, flush=True)


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    prefix, name = sys.argv[1:]
    files = sorted(glob.glob(prefix + "-*x*.rgb"))
    if len(files) != 1:
        # No window was captured: the step that ran the editor reports why.
        print("::warning title=Qt window thumbnail::No " + name + " capture was written",
              flush=True)
        return 0
    stem = os.path.basename(files[0])
    width, height = (int(part) for part in stem[len(os.path.basename(prefix)) + 1:-4].split("x"))
    with open(files[0], "rb") as source:
        pixels = source.read()
    if len(pixels) != width * height * 3:
        print("::error title=Qt window thumbnail::Capture size does not match its name", flush=True)
        return 1
    parts = []
    while True:
        palette, indices = quantize(pixels)
        payload = base64.b64encode(zlib.compress(encode(indices, width), 9)).decode("ascii")
        parts = [payload[at:at + PART_CHARS] for at in range(0, len(payload), PART_CHARS)]
        if len(parts) <= MAX_PARTS:
            break
        pixels, width, height = halve(pixels, width, height)
    palette_hex = "".join("%02x%02x%02x" % colour for colour in palette)
    digest = hashlib.sha256(payload.encode("ascii")).hexdigest()
    notice("Qt window thumbnail " + name,
           "THUMB %s %d %d %s %s" % (name, width, height, palette_hex, digest))
    for number, part in enumerate(parts, 1):
        notice("Qt window thumbnail %s (%d/%d)" % (name, number, len(parts)),
               "THUMB %s %d/%d %s" % (name, number, len(parts), part))
    return 0


if __name__ == "__main__":
    sys.exit(main())
