# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes laserdisc.mmi, a LaserDisc of our own with two sides: python laserdisc.py

Side 1 has numbered pictures (CAV) and digital tracks, side 2 has neither. Each has 150 pictures, with 3 before and 3
after them. A picture's lines all have one colour: red is its number from 0, green tells the field (40h, C0h) and blue
the side (80h, 90h). Lines 101 to 110 of each field have a white bar at the dots 400 to 409. Picture 101 of side 1
carries the code at which a player stops. The analogue sound is as loud as the picture's place, 100 for each: up on the
left, down on the right.
The digital tracks are disc.iso, with nothing after it for up to 100 sectors, and 125 sectors of a square wave.
"""

import json
import pathlib
import struct
import zipfile

WIDTH, LINES, FIELD = 910, 525, 263
LEAD, PICTURES = 3, 150
STORED = LEAD + PICTURES + LEAD
STOP = 100
HERE = pathlib.Path(__file__).parent


def pack(runs):
    """QOI2: runs of (dots, colour)."""
    out = bytearray()
    colour = (0, 0, 0)
    for count, wanted in runs:
        if wanted != colour:
            out += bytes([0xFC, *wanted])
            colour = wanted
            count -= 1
        while count >= 64:
            step = min(count // 32, 29)
            out.append(0xE0 | (step - 2))
            count -= step * 32
        while count:
            step = min(count, 32)
            out.append(0xC0 | (step - 1))
            count -= step
    return bytes(out)


def picture(place, side):
    number = (place - LEAD) & 0xFF
    runs = []
    for line in range(LINES):
        colour = (number, 0xC0 if line >= FIELD else 0x40, 0x80 if side == 1 else 0x90)
        if line % FIELD in range(100, 110):
            runs += [(400, colour), (10, (255, 255, 255)), (500, colour)]
        elif side == 1 and place == LEAD + STOP and line + 1 in (16, 17, 279, 280):
            runs += code(0x82CFFF)
        else:
            runs.append((WIDTH, colour))
    return pack(runs)


def code(bits):
    """24 bits of 9/286 of a line each, from a sixth of the line on: a 1 rises in its middle."""
    edge = [160 + WIDTH * 9 * half // 572 for half in range(49)]
    runs = [(edge[0], (0, 0, 0))]
    for bit in range(24):
        one = bits >> (23 - bit) & 1
        for half in range(2):
            level = 255 if one == half else 0
            start = edge[bit * 2 + half]
            runs.append((edge[bit * 2 + half + 1] - start, (level, level, level)))
    runs.append((WIDTH - edge[-1], (0, 0, 0)))
    return runs


def video(side):
    head = struct.pack("<4sIIBBHII", b"qon1", WIDTH, LINES, 3, 0, 0, STORED, 33367)
    places, pictures = b"", b""
    for place in range(STORED):
        places += struct.pack("<Q", len(pictures))
        packed = picture(place, side)
        pictures += struct.pack("<I", len(packed)) + packed
    return head + places + pictures


def sound():
    out = bytearray()
    for sample in range(STORED * 147147 // 100):
        level = sample * 100 // 147147 * 100
        out += struct.pack("<hh", level, -level)
    return bytes(out)


def side(number, streams, kind):
    return {
        "name": f"Disc 1 Side {number}", "type": "LD", "format": kind, "sequenceNo": number - 1, "volumeNo": 1,
        "sideNo": number, "physicalType": "30cm", "masterReference": "",
        "streams": streams + [
            {"name": "AnalogAudio", "type": "RawAudio", "format": "s16le", "channels": 2,
             "file": f"Disc1Side{number}/AnalogAudio.pcm"},
            {"name": "AnalogVideo", "type": "RawVideo", "format": "NTSC-J", "file": f"Disc1Side{number}/AnalogVideo.qon",
             "framesInActiveRegion": PICTURES, "framesInLeadInRegion": LEAD, "framesInLeadOutRegion": LEAD}]}


def main():
    data = (HERE / "disc.iso").read_bytes().ljust(100 * 2048, b"\0")
    wave = b"".join(struct.pack("<hh", level, level) for level in [2000] * 50 + [-2000] * 50)
    wave = (wave * 800)[: 125 * 2352]
    cue = ('FILE "DigitalData.img" BINARY\r\n  TRACK 01 MODE1/2048\r\n    INDEX 01 00:00:00\r\n'
           'FILE "DigitalAudio.img" BINARY\r\n  TRACK 02 AUDIO\r\n    INDEX 01 00:00:00\r\n')
    info = {"name": "Vitrine's test disc", "system": "MegaLD", "regionCode": "U", "catalogId": "", "media": [
        side(1, [{"name": "DigitalAudio", "type": "Redbook", "file": "Disc1Side1/DigitalAudio.cue"}], "NTSC-CAV"),
        side(2, [], "NTSC-CLV")]}
    # A captured disc's is all stored; here only what is read as it goes.
    with zipfile.ZipFile(HERE / "laserdisc.mmi", "w") as out:
        def put(name, content, stored=False):
            entry = zipfile.ZipInfo(name, (1993, 8, 20, 0, 0, 0))
            entry.compress_type = zipfile.ZIP_STORED if stored else zipfile.ZIP_DEFLATED
            out.writestr(entry, content)
        for number in (1, 2):
            put(f"Disc1Side{number}/AnalogAudio.pcm", sound())
            put(f"Disc1Side{number}/AnalogVideo.qon", video(number), True)
        put("Disc1Side1/DigitalAudio.cue", cue)
        put("Disc1Side1/DigitalData.img", data)
        put("Disc1Side1/DigitalAudio.img", wave)
        put("MediaInfo.json", json.dumps(info, indent=2))


main()
