# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Cuts sounds/3.5inch/insert.wav and eject.wav from asiekierka's "Amiga 600 floppy drive sounds"
(OpenGameArt and Freesound, CC0; see sounds/README.md).

Usage:
  ffmpeg -i floppy_insert.ogg -ac 1 -ar 48000 -c:a pcm_s16le insert48.wav
  ffmpeg -i floppy_eject.ogg -ac 1 -ar 48000 -c:a pcm_s16le eject48.wav
  python cut_drive_sounds_35_insert.py insert48.wav eject48.wav sounds/3.5inch
"""
import sys, wave, pathlib, numpy as np

R = 48000


def read(path):
    w = wave.open(path)
    assert w.getframerate() == R and w.getnchannels() == 1 and w.getsampwidth() == 2
    return np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64) / 32768


def cut(x, start, end, peak_db):
    """From `start` to `end` seconds, faded in over 5 ms and out over 40 ms, its peak at `peak_db`."""
    v = x[int(start * R):int(end * R)].copy()
    v -= np.mean(v)
    fi, fo = int(0.005 * R), int(0.04 * R)
    v[:fi] *= np.linspace(0.0, 1.0, fi)
    v[-fo:] *= np.linspace(1.0, 0.0, fo)
    return v * (10 ** (peak_db / 20) / np.max(np.abs(v)))


def write(path, v):
    w = wave.open(str(path), "wb")
    w.setnchannels(1)
    w.setsampwidth(2)
    w.setframerate(R)
    w.writeframes((np.clip(v, -1, 1) * 32767).astype(np.int16).tobytes())


insert_src, eject_src, out_dir = read(sys.argv[1]), read(sys.argv[2]), pathlib.Path(sys.argv[3])
# The disk sliding in and the shutter latching (the recording's silence before and after left out), a little below
# the head steps' peak: they are the loudest moment of a real drive, but not by much.
write(out_dir / "insert.wav", cut(insert_src, 0.045, 0.40, -4.0))
# The eject button: the spring throwing the disk out.
write(out_dir / "eject.wav", cut(eject_src, 0.0, 0.42, -4.0))
