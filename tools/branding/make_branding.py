# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Draws Vitrine's icon and logo (docs/branding.md) and writes every form the builds use.

The icon: a black rounded tile, lit faintly from above with a hairline rim, holding a bold geometric
V like a piece of glass in a display case (a vitrine): one shape, cool white fading to the UI's
blue (#5b8cff), a glint of light across it, standing on a thin glass shelf that reflects it, with a
soft blue glow. The V is drawn, not set in a font.
The logo adds VITRINE in Inter Display Bold (SIL OFL 1.1, ui/fonts/inter), widely tracked.

Run from anywhere (needs Pillow): python tools/branding/make_branding.py
Writes branding/vitrine-icon.png (1024), branding/vitrine-logo.png, branding/vitrine.ico (16-256)
and ui/vitrine-icon.png (256, the window's icon).
"""
import pathlib

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = pathlib.Path(__file__).resolve().parents[2]
FONT = ROOT / "ui" / "fonts" / "inter" / "InterDisplay-Bold.ttf"
SUPERSAMPLE = 4
DESIGN = 1024  # the units the shapes are laid out in
BLUE = (91, 140, 255)  # the UI's accent


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def vertical_gradient(w, h, top, bottom):
    column = Image.new("RGB", (1, h))
    for y in range(h):
        column.putpixel((0, y), lerp(top, bottom, y / max(1, h - 1)))
    return column.resize((w, h))


def tile(w):
    """The black rounded tile, lit faintly from above, with a hairline rim; and its mask."""
    radius = int(w * 0.225)
    mask = Image.new("L", (w, w), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, w - 1, w - 1], radius=radius, fill=255)
    img = Image.new("RGBA", (w, w), (0, 0, 0, 0))
    img.paste(vertical_gradient(w, w, (24, 27, 34), (2, 2, 4)), (0, 0), mask)
    rim = Image.new("L", (w, w), 0)
    ImageDraw.Draw(rim).rounded_rectangle([0, 0, w - 1, w - 1], radius=radius, outline=255, width=max(2, w // 256))
    img.paste(Image.new("RGBA", (w, w), (60, 70, 92, 255)), (0, 0), rim)
    return img, mask


# The V, in design units: its arms' outer edges from the top corners down to a narrow foot, standing
# on the shelf.
CX, TOP, BOTTOM, OUTER, STROKE = 512, 254, 772, 286, 164
NOTCH = BOTTOM - STROKE * 1.18
HALF_FOOT = STROKE * 0.42
SHELF_Y, SHELF_H, SHELF_X0, SHELF_X1 = 772, 20, 236, 788


def v_outline(k, flip_at=None):
    pts = [(CX - OUTER, TOP), (CX - OUTER + STROKE, TOP), (CX, NOTCH), (CX + OUTER - STROKE, TOP),
           (CX + OUTER, TOP), (CX + HALF_FOOT, BOTTOM), (CX - HALF_FOOT, BOTTOM)]
    if flip_at is not None:
        pts = [(x, 2 * flip_at - y) for x, y in pts]
    return [(x * k, y * k) for x, y in pts]


def icon(size):
    """The icon at `size` pixels (drawn larger and scaled down)."""
    w = size * SUPERSAMPLE
    k = w / DESIGN
    base, tile_mask = tile(w)
    v = Image.new("L", (w, w), 0)
    ImageDraw.Draw(v).polygon(v_outline(k), fill=255)
    # the light it gives off
    glow = v.filter(ImageFilter.GaussianBlur(w * 0.045)).point(lambda a: int(a * 0.32))
    glow_layer = Image.new("RGBA", (w, w), BLUE + (0,))
    glow_layer.putalpha(glow)
    out = Image.alpha_composite(base, glow_layer)
    # its reflection in the shelf: the V upside down, faint and fading
    reflection = Image.new("L", (w, w), 0)
    ImageDraw.Draw(reflection).polygon(v_outline(k, flip_at=SHELF_Y + SHELF_H), fill=255)
    fade = vertical_gradient(w, w, (0, 0, 0), (0, 0, 0)).convert("L")
    fade_draw = ImageDraw.Draw(fade)
    top_y = int((SHELF_Y + SHELF_H) * k)
    depth = int(120 * k)
    for y in range(top_y, min(w, top_y + depth)):
        fade_draw.line([(0, y), (w, y)], fill=int(105 * (1 - (y - top_y) / depth) ** 1.5))
    out.paste(Image.new("RGBA", (w, w), (170, 196, 255, 255)), (0, 0), ImageChops.multiply(reflection, fade))
    # the V: one piece of glass, cool white above to blue below
    out.paste(vertical_gradient(w, w, (236, 242, 255), (96, 134, 245)), (0, 0), v)
    # a glint of light across it, from upper left to lower right
    glint = Image.new("L", (w, w), 0)
    gd = ImageDraw.Draw(glint)
    band = [(180 * k, 330 * k), (330 * k, 330 * k), (690 * k, 690 * k), (540 * k, 690 * k)]
    gd.polygon(band, fill=150)
    glint = glint.filter(ImageFilter.GaussianBlur(w * 0.012))
    out.paste(Image.new("RGBA", (w, w), (255, 255, 255, 255)), (0, 0), ImageChops.multiply(glint, v))
    # the glass shelf it stands on: a thin bar, its top edge catching the light
    shelf = Image.new("L", (w, w), 0)
    ImageDraw.Draw(shelf).rounded_rectangle([SHELF_X0 * k, SHELF_Y * k, SHELF_X1 * k, (SHELF_Y + SHELF_H) * k],
                                            radius=int(SHELF_H * k / 2), fill=255)
    out.paste(vertical_gradient(w, w, (205, 220, 255), BLUE), (0, 0), shelf)
    out.putalpha(tile_mask)
    return out.resize((size, size), Image.LANCZOS)


def logo(height=256):
    """The icon and VITRINE beside it, on black."""
    s = SUPERSAMPLE
    font = ImageFont.truetype(str(FONT), int(height * 0.42) * s)
    track = int(height * 0.06) * s
    probe = ImageDraw.Draw(Image.new("L", (1, 1)))
    widths = [probe.textbbox((0, 0), ch, font=font)[2] - probe.textbbox((0, 0), ch, font=font)[0] for ch in "VITRINE"]
    text_w = sum(widths) + track * 6
    gap = int(height * 0.3) * s
    width = height * s + gap + text_w + height * s // 4
    big = Image.new("RGBA", (width, height * s), (0, 0, 0, 255))
    draw = ImageDraw.Draw(big)
    cap = probe.textbbox((0, 0), "V", font=font)
    x = height * s + gap
    y = (height * s - (cap[3] - cap[1])) // 2 - cap[1]
    for ch, cw in zip("VITRINE", widths):
        draw.text((x - probe.textbbox((0, 0), ch, font=font)[0], y), ch, font=font, fill=(255, 255, 255, 255))
        x += cw + track
    out = big.resize((width // s, height), Image.LANCZOS)
    mark = icon(height)
    out.paste(mark, (0, 0), mark)
    return out


def main():
    branding = ROOT / "branding"
    branding.mkdir(exist_ok=True)
    icon(1024).save(branding / "vitrine-icon.png")
    logo(256).save(branding / "vitrine-logo.png")
    icon(256).save(ROOT / "ui" / "vitrine-icon.png")
    sizes = [16, 20, 24, 32, 40, 48, 64, 128, 256]
    # each size drawn on its own (not one image scaled by the encoder), so the small ones stay crisp
    images = [icon(n) for n in sizes]
    images[-1].save(branding / "vitrine.ico", sizes=[(n, n) for n in sizes], append_images=images[:-1])
    print("wrote", branding, "and ui/vitrine-icon.png")


if __name__ == "__main__":
    main()
