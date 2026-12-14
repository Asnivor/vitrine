# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Make Vitrine's icons and logo from the logomark (docs/branding.md).

The source is branding/vitrine-logomark.jpeg: the icon tile (the glass V on its shelf) at the left, the
VITRINE wordmark and MULTI-SYSTEM EMULATOR at the right, on black. This writes:

- branding/vitrine-logo.png: the whole logomark, 538 px tall
- branding/vitrine-icon.png: the tile alone, 1024 px, its rounded corners transparent
- ui/vitrine-icon.png: the tile, 256 px (the window's icon and the launcher's logo)
- branding/vitrine.ico: the tile at 16 to 256 px, each size resampled from the full-size tile

Run it after replacing the logomark: python tools/branding/make_branding.py (needs Pillow).
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "branding" / "vitrine-logomark.jpeg"

# The tile's box in the source: it fills the image's height at the left edge (measured from the image: its
# rim ends at x = 1077).
TILE_WIDTH = 1078
# Below this brightness a pixel is the black background (the tile's own darkest blue is about 20).
BACKGROUND = 10


def tile(source: Image.Image) -> Image.Image:
    """The icon tile, square, with everything outside its rounded rim transparent."""
    side = max(TILE_WIDTH, source.height)
    square = Image.new("RGB", (side, side), (0, 0, 0))
    square.paste(source.crop((0, 0, TILE_WIDTH, source.height)), (0, (side - source.height) // 2))
    # The background is the black reached from the corners; the tile's dark interior is inside its
    # bright rim, so a flood fill from each corner finds exactly the area outside the rounded edge.
    grey = square.convert("L")
    outside = grey.point(lambda v: 0 if v < BACKGROUND else 255)
    for corner in ((0, 0), (side - 1, 0), (0, side - 1), (side - 1, side - 1)):
        if outside.getpixel(corner) == 0:
            ImageDraw.floodfill(outside, corner, 128)
    alpha = outside.point(lambda v: 0 if v == 128 else 255).filter(ImageFilter.GaussianBlur(1.2))
    result = square.convert("RGBA")
    result.putalpha(alpha)
    return result


def resized(image: Image.Image, size: int) -> Image.Image:
    small = image.resize((size, size), Image.Resampling.LANCZOS)
    if size <= 48:
        # The small sizes lose the V's edges to the glow: sharpen them a little.
        small = small.filter(ImageFilter.UnsharpMask(radius=1, percent=80, threshold=2))
    return small


def main():
    source = Image.open(SOURCE).convert("RGB")
    branding = ROOT / "branding"
    logo_height = 538
    logo = source.resize((round(source.width * logo_height / source.height), logo_height),
                         Image.Resampling.LANCZOS)
    logo.save(branding / "vitrine-logo.png", optimize=True)
    icon = tile(source)
    resized(icon, 1024).save(branding / "vitrine-icon.png", optimize=True)
    resized(icon, 256).save(ROOT / "ui" / "vitrine-icon.png", optimize=True)
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    images = [resized(icon, n) for n in sizes]
    images[-1].save(branding / "vitrine.ico", sizes=[(n, n) for n in sizes], append_images=images[:-1])


if __name__ == "__main__":
    main()
