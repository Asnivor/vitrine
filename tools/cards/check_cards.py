# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Finds model cards (ui/models/<core>/<model>.png) that look badly cut out.

Use: python tools/cards/check_cards.py [--sheet out.png] [--all] [card or folder ...]

With no names it checks every card. It prints the cards with a fault, or every card's numbers with --all, and
--sheet draws the reported cards on magenta and on the start screen's dark blue. It exits with 1 when something is
wrong. It needs Pillow, numpy and OpenCV. The numbers only say where to look: a card is right when it looks right.

  holes   transparent pixels closed in by the machine (eaten keys and labels)
  veil    half-transparent pixels away from the edge (a soft black shadow doesn't count)
  stray   loose pieces far smaller than the machine
  rough   how much longer the outline is than the same outline smoothed, in per cent
  halo    per cent of the outline that is much paler than the case just inside it
"""
import argparse
import pathlib
import sys

import cv2
import numpy as np
from PIL import Image, ImageDraw

MODELS = pathlib.Path(__file__).resolve().parents[2] / "ui" / "models"
LIMITS = {"holes": 12, "veil": 60, "stray": 8, "rough": 12.0, "halo": 12.0}
# Seen by eye and right as they are: what the numbers would complain about, and why.
ACCEPTED = {
    "n64/us.png": "holes veil: the gaps inside the controller's lead",
    "n64/jp.png": "holes veil: the gaps inside the controller's lead",
    "n64/eu.png": "holes veil: the gaps inside the controller's lead",
    "n64/au.png": "holes veil: the gaps inside the controller's lead",
    "n64/br.png": "holes veil: the gaps inside the controller's lead",
    "acornsys/system2.png": "holes veil: the gap round the ribbon cable",
    "acornsys/system3.png": "holes veil: the gap round the ribbon cable",
    "megadrive/genesis_32x.png": "halo: the 32X's dark case on a white ground",
    "megadrive/megadrive_32x.png": "halo: the 32X's dark case on a white ground",
    "megadrive/megadrive_32x_jp.png": "halo: the 32X's dark case on a white ground",
    "threedo/goldstar.png": "holes veil: the gap round the controller's lead",
    "arcadia/arcadia.png": "holes: the gap behind the left stick's lead",
    "cassvisn/cassvisn.png": "halo: a pale case",
    "advision/advision.png": "halo: the case's own cream edging",
    "megadrive/megadrive.png": "holes veil: the gap round the controller's lead",
    "megadrive/megadrive_jp.png": "holes veil: the gap round the controller's lead",
    "nes/famicom.png": "holes veil: the gaps round the controllers' leads",
    "nes/famicom_disk.png": "holes veil: the gaps round the controllers' leads",
    "atari2600/vcs.png": "holes veil: the gap round the aerial lead",
    "atari2600/vcspal.png": "holes veil: the gap round the aerial lead",
    "atari2600/vcssecam.png": "holes veil: the gap round the aerial lead",
    "channelf/channelf.png": "holes veil: the gaps between the controllers' leads",
    "odyssey2/odyssey2.png": "holes veil: the gap between the sticks' leads",
    "vc4000/mpu1000.png": "holes veil: the gap round the controller's lead",
    "vc4000/vc4000.png": "holes veil: the gap round the controller's lead",
    "amiga/cd32.png": "holes veil: the pad's lead",
    "x16/x16.png": "halo: a pale case and keyboard",
    "pecom/pecom32.png": "halo: a pale case round its board",
    "pecom/pecom64.png": "halo: a pale case round its board",
    "apf/imagination.png": "rough: the controller's lead",
    "apf/m1000.png": "rough: the controller's lead",
    "apple2gs/rom00.png": "rough: the gaps between the monitor, drives and keyboard",
    "apple2gs/rom01.png": "veil: a soft shadow",
    "apple2gs/rom03.png": "veil: a soft shadow",
    "atari800/1200XL.png": "halo: a pale case round black keys",
    "c16/C116.png": "rough: the ribs at the back",
    "c64/C64Gs.png": "rough: the joystick's lead",
    "cgenie/cgenie.png": "veil: a soft shadow",
    "cgenie/cgenienz.png": "veil: a soft shadow",
    "dragon/CP400II.png": "halo: a grainy photograph",
    "einstein/TC-01.png": "holes veil: the leads and a soft shadow",
    "fmtowns/marty.png": "holes veil: the pad's lead",
    "ibmpc/1000sx.png": "halo: a pale case round a dark screen",
    "ibmpc/1000tx.png": "halo: the pale keyboard's lower edge",
    "ibmpc/5160.png": "holes veil: the keyboard's coiled lead",
    "ibmpc/pc1512.png": "veil: a soft shadow",
    "ibmpc/pc1640.png": "veil: the same picture, with its soft shadow",
    "lynx/48K.png": "rough: the vents at the back",
    "lynx/96K.png": "rough: the vents at the back",
    "lynx/128K.png": "rough: the vents at the back",
    "microtan/mt65.png": "holes veil halo: the gap round the ribbon cable",
    "msx/USA.png": "halo: a pale case with bright edges",
    "ondra/tesla.png": "rough: the vents at the back",
    "ondra/vili.png": "rough: the vents at the back",
    "orion128/z80-card-2.png": "halo: a board with bright parts at its edge",
    "rm380z/cos34.png": "holes veil: through the rack's handle, and beside the keyboard's lead",
    "rm380z/cos40.png": "holes veil: through the rack's handle, and beside the keyboard's lead",
    "specialist/specialist.png": "halo: a board with bright parts at its edge",
    "pc88/pc8801.png": "halo: a pale case round dark keys",
    "telmac/telmac1800.png": "holes: through the case's handle",
    "telmac/telmac2000.png": "holes: through the case's handle",
    "trs80/GenieI.png": "veil: a soft shadow",
    "trs80/GenieII.png": "veil: a soft shadow",
    "trs80/HT1080Z.png": "veil: a soft shadow",
    "trs80/HT1080Z2.png": "veil: a soft shadow",
    "trs80/LNW80.png": "veil: a soft shadow",
    "trs80/VideoGenie.png": "veil: a soft shadow",
    "trs80/ModelIII.png": "halo: a pale case round a dark front",
    "trs80/Model4P.png": "halo: a pale case round a dark front",
    "zx81/lambda8300.png": "halo: a pale case round dark keys",
    "zx81/ts1500.png": "veil halo: a soft shadow and a bright rim",
    "zxspectrum/MicrodigitalTK95.png": "rough: the ribs at the back",
    "zxspectrum/ZXSpectrum128Plus3.png": "rough: the ribs at the back",
}


def measure(path):
    image = Image.open(path)
    if image.mode != "RGBA" or image.width != 480:
        return {"format": f"{image.mode}, {image.width} wide"}
    rgba = np.asarray(image)
    alpha = cv2.copyMakeBorder(rgba[..., 3], 8, 8, 8, 8, cv2.BORDER_CONSTANT, value=0)
    solid = (alpha > 127).astype(np.uint8)
    count, labels, stats, _ = cv2.connectedComponentsWithStats(1 - solid, connectivity=4)
    outside = labels == labels[0, 0]
    inner = [stats[i, 4] for i in range(1, count) if i != labels[0, 0]]
    depth = cv2.distanceTransform((~outside).astype(np.uint8), cv2.DIST_L2, 5)
    pieces = cv2.connectedComponentsWithStats((alpha > 40).astype(np.uint8))[2][1:, 4]
    stray = int(sum(p for p in pieces if p < 0.004 * pieces.max()))

    whole = (~outside).astype(np.uint8) * 255
    smooth = (cv2.GaussianBlur(whole, (0, 0), 3) > 127).astype(np.uint8)
    length = [sum(cv2.arcLength(c, True) for c in cv2.findContours(m, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)[0])
              for m in ((whole > 127).astype(np.uint8), smooth)]

    grey = cv2.copyMakeBorder(rgba[..., :3].max(axis=2), 8, 8, 8, 8, cv2.BORDER_REPLICATE).astype(np.float32)
    veil = int(((alpha > 8) & (alpha < 245) & (depth > 4) & (grey > 60)).sum())
    core = (depth > 4).astype(np.float32)
    weight = cv2.GaussianBlur(core, (0, 0), 3)
    inside = cv2.GaussianBlur(grey * core, (0, 0), 3) / np.maximum(weight, 1e-3)
    edge = (depth > 0.5) & (depth < 2.2) & (alpha > 160) & (weight > 0.02)
    halo = 100.0 * float((edge & (grey > inside + 60) & (grey > 190)).sum()) / max(1, int(edge.sum()))
    return {"holes": int(sum(inner)), "veil": veil, "stray": stray,
            "rough": 100.0 * (length[0] / max(1.0, length[1]) - 1.0), "halo": halo}


def main():
    parser = argparse.ArgumentParser(description="Finds model cards that look badly cut out.")
    parser.add_argument("names", nargs="*", type=pathlib.Path)
    parser.add_argument("--all", action="store_true", help="print every card's numbers")
    parser.add_argument("--sheet", help="draw the reported cards into this picture")
    options = parser.parse_args()
    cards = []
    for name in options.names or [MODELS]:
        cards += sorted(name.rglob("*.png")) if name.is_dir() else [name]
    reported = []
    for card in cards:
        numbers = measure(card)
        key = "/".join(card.resolve().parts[-2:])
        faults = [k for k, v in numbers.items()
                  if (k == "format" or v > LIMITS[k]) and k not in ACCEPTED.get(key, "").split(":")[0].split()]
        if faults or options.all:
            shown = " ".join(f"{k} {v if isinstance(v, (int, str)) else round(v, 1)}" for k, v in numbers.items())
            print(f"{key}: {shown}" + (f"  <- {', '.join(faults)}" if faults else ""))
        if faults:
            reported.append((key, card))
    print(f"{len(cards)} cards, {len(reported)} to look at")
    if options.sheet and reported:
        rows = [reported[i:i + 3] for i in range(0, len(reported), 3)]
        sheet = Image.new("RGB", (3 * 660, len(rows) * 400), (70, 70, 70))
        for y, row in enumerate(rows):
            for x, (key, card) in enumerate(row):
                picture = Image.open(card).convert("RGBA")
                picture.thumbnail((324, 376))
                for n, colour in enumerate(((255, 0, 255), (20, 24, 36))):
                    back = Image.new("RGBA", picture.size, colour + (255,))
                    back.alpha_composite(picture)
                    sheet.paste(back.convert("RGB"), (x * 660 + n * 328, y * 400 + 20))
                ImageDraw.Draw(sheet).text((x * 660 + 4, y * 400 + 4), key, fill=(255, 255, 0))
        sheet.save(options.sheet)
    return 1 if reported else 0


if __name__ == "__main__":
    sys.exit(main())
