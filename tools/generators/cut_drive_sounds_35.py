# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Cuts sounds/3.5inch/ from Morn's "Amiga 2000 loading Lotus Turbo Challenge 2 from floppy disk"
(Wikimedia Commons, CC BY-SA 4.0; see sounds/README.md). The output is CC BY-SA 4.0 like its source.

Usage:
  ffmpeg -i Amiga_2000_loading_Lotus_Turbo_Challenge_2_from_floppy_disk.flac -ac 1 -ar 48000 -c:a pcm_s16le amiga48.wav
  python cut_drive_sounds_35.py amiga48.wav sounds/3.5inch
"""
import sys, wave, pathlib, numpy as np

src, out_dir = sys.argv[1], pathlib.Path(sys.argv[2])
w = wave.open(src)
x = np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64) / 32768
R = 48000
def seg(a, b): return x[int(a * R):int(b * R)].copy()
def rms_db(v): return 20 * np.log10(np.sqrt(np.mean(v ** 2)))
def ramp(n): return np.linspace(0.0, 1.0, n)

# the motor running: a step-free stretch of the steady hum, its end crossfaded into its start
L, F = int(2.25 * R), int(0.12 * R)
run = seg(19.0, 19.0 + 2.25 + 0.12)
loop = run[:L].copy()
loop[:F] = run[:F] * ramp(F) + run[L:L + F] * (1 - ramp(F))

# spinning up, from rest: the hum rising, faded in, its last quarter fading as the loop joins
start = seg(1.05, 2.75)
start[:int(0.02 * R)] *= ramp(int(0.02 * R))
q = len(start) // 4
start[-q:] *= (1 - ramp(q)) ** 0.5

# spinning down: the hum slowing (pitch falling by a third) and dying away over 0.6 s
n = int(0.6 * R)
t = np.arange(n)
speed = 1.0 - (1 / 3) * (t / n)
pos = np.cumsum(speed)
hum = seg(21.4, 22.2)
stop = np.interp(pos, np.arange(len(hum)), hum) * np.exp(-4.0 * t / n) * (1 - ramp(n) ** 4)

# one head step, from its onset, with a short fade so it ends without a click
step = seg(4.955, 5.010)
step[:int(0.002 * R)] *= ramp(int(0.002 * R))
f = int(0.015 * R)
step[-f:] *= 1 - ramp(f)

# levels as the 3-inch set: the loop at -20.6 dB RMS (start and stop with the same gain), the step
# peaking at -2.4 dB
g = 10 ** ((-20.6 - rms_db(loop)) / 20)
step *= 10 ** (-2.4 / 20) / np.abs(step).max()
out_dir.mkdir(parents=True, exist_ok=True)
for name, v in [("motor_start", start * g), ("motor_loop", loop * g), ("motor_stop", stop * g), ("step", step)]:
    s = np.clip(np.round(v * 32767), -32768, 32767).astype(np.int16)
    with wave.open(str(out_dir / (name + ".wav")), "wb") as o:
        o.setnchannels(1); o.setsampwidth(2); o.setframerate(R); o.writeframes(s.tobytes())
    print(name, "%.2fs" % (len(s) / R), "rms %.1f peak %.1f" % (rms_db(v), 20 * np.log10(np.abs(v).max())))
