# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Make Vitrine's icons and logo from the logomark (docs/branding.md).

The source is branding/vitrine-logomark.png: the icon tile (the glass V on its shelf) at the left, the
VITRINE wordmark and MULTI-SYSTEM EMULATOR at the right, on black. This writes:

- branding/vitrine-logo.png: the whole logomark, 538 px tall
- branding/vitrine-icon.png: the tile alone, 1024 px, its rounded corners transparent
- ui/vitrine-icon.png: the tile, 256 px (the window's icon and the launcher's logo)
- branding/vitrine.ico: the tile at 16 to 256 px, each size resampled from the full-size tile
- branding/vitrine-media-icon.png, ui/vitrine-media-icon.png and branding/vitrine-media.ico: the same for vitrine-media,
  whose tile holds a floppy disk of the same glass in the V's place, drawn here

Run it after replacing the logomark: python tools/branding/make_branding.py (needs Pillow).
"""

from pathlib import Path

from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parents[2]
SOURCE = ROOT / "branding" / "vitrine-logomark.png"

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


def mixed(a, b, t):
    return tuple(round(x + (y - x) * t) for x, y in zip(a, b))


def glass(size: int, colours) -> Image.Image:
    """A square of colour from the top left to the bottom right."""
    small = Image.new("RGB", (64, 64))
    for y in range(64):
        for x in range(64):
            t = (x + y) / 126 * (len(colours) - 1)
            n = min(int(t), len(colours) - 2)
            small.putpixel((x, y), mixed(colours[n], colours[n + 1], t - n))
    return small.resize((size, size), Image.Resampling.BICUBIC)


def media_tile(icon: Image.Image) -> Image.Image:
    """The tile with a glass floppy disk where the V stands, on the same glowing shelf."""
    side = icon.width
    unit = side / 100
    result = icon.copy()
    # The V goes: each row above the shelf is drawn again from the tile's own dark edges beside it.
    left, right = round(20 * unit), round(80 * unit)
    for y in [*range(round(19 * unit), round(75 * unit)), *range(round(79.5 * unit), round(94 * unit))]:
        a, b = icon.getpixel((left, y)), icon.getpixel((right, y))
        row = Image.new("RGBA", (2, 1))
        row.putpixel((0, 0), a)
        row.putpixel((1, 0), b)
        result.paste(row.resize((right - left, 1), Image.Resampling.BILINEAR), (left, y))

    def at(*values):
        return [round(v * unit) for v in values]

    # the disk: 50 wide, standing on the shelf at 75.4, with its corner cut
    body = [(25, 27), (69, 27), (75, 33), (75, 75), (25, 75)]
    outline = [tuple(at(*p)) for p in body]
    shape = Image.new("L", (side, side), 0)
    ImageDraw.Draw(shape).polygon(outline, fill=255)
    glow = shape.filter(ImageFilter.GaussianBlur(3.2 * unit)).point(lambda v: v * 5 // 10)
    result.paste(Image.new("RGBA", (side, side), (58, 120, 255, 255)), (0, 0),
                 Image.composite(glow, Image.new("L", (side, side), 0), icon.getchannel("A")))
    colours = [(112, 226, 250), (66, 150, 250), (70, 96, 232), (150, 112, 244)]
    result.paste(glass(side, colours), (0, 0), shape.filter(ImageFilter.GaussianBlur(0.15 * unit)))

    over = Image.new("RGBA", (side, side), (0, 0, 0, 0))
    draw = ImageDraw.Draw(over)
    draw.polygon([tuple(at(*p)) for p in ((25, 27), (52, 27), (25, 66))], fill=(255, 255, 255, 42))  # light across it
    draw.rounded_rectangle(at(36, 27, 63, 43), radius=round(1.2 * unit), fill=(10, 16, 34, 205))  # the shutter
    draw.rectangle(at(53, 30, 58, 40.4), fill=(120, 214, 252, 255))
    draw.rounded_rectangle(at(32, 51, 68, 75), radius=round(1.4 * unit), fill=(222, 240, 255, 224))  # the label
    for y, end in ((57.5, 62), (63, 62), (68.5, 52)):
        draw.rounded_rectangle(at(37, y, end, y + 1.6), radius=round(0.8 * unit), fill=(62, 104, 206, 235))
    draw.line(outline + outline[:1], fill=(206, 240, 255, 225), width=max(1, round(0.7 * unit)), joint="curve")
    over = over.filter(ImageFilter.GaussianBlur(0.12 * unit))
    result = Image.alpha_composite(result, over)
    # its reflection below the shelf, fading
    depth = round(14 * unit)
    foot = result.crop((round(25 * unit), round(75 * unit) - depth, round(75 * unit), round(75 * unit)))
    foot = foot.transpose(Image.Transpose.FLIP_TOP_BOTTOM).filter(ImageFilter.GaussianBlur(0.6 * unit))
    fade = Image.linear_gradient("L").resize(foot.size).point(lambda v: (255 - v) * 22 // 100)
    result.paste(foot, (round(25 * unit), round(79.5 * unit)), fade)
    return result


def save_icons(icon: Image.Image, name: str):
    branding = ROOT / "branding"
    resized(icon, 1024).save(branding / f"{name}-icon.png", optimize=True)
    resized(icon, 256).save(ROOT / "ui" / f"{name}-icon.png", optimize=True)
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    images = [resized(icon, n) for n in sizes]
    images[-1].save(branding / f"{name}.ico", sizes=[(n, n) for n in sizes], append_images=images[:-1])


def main():
    source = Image.open(SOURCE).convert("RGB")
    branding = ROOT / "branding"
    logo_height = 538
    logo = source.resize((round(source.width * logo_height / source.height), logo_height),
                         Image.Resampling.LANCZOS)
    logo.save(branding / "vitrine-logo.png", optimize=True)
    icon = tile(source)
    save_icons(icon, "vitrine")
    save_icons(media_tile(icon), "vitrine-media")


if __name__ == "__main__":
    main()
