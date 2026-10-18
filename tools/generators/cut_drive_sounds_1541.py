# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Cuts sounds/1541/ from Trackers-World.net's "C64 Floppy Sounds" (Oliver, 2016: recordings of an original
Commodore 1541-II; CC BY 4.0; see sounds/README.md). The output is CC BY 4.0 like its source.

Usage:
  (the recordings, from http://twdotnet.de/wp/wp-content/uploads/2016/11/c1541ii.zip, decoded:)
  for f in c1541ii-*.mp3; do ffmpeg -i $f -ac 1 -ar 48000 -c:a pcm_s16le ${f%.mp3}.wav; done
  python cut_drive_sounds_1541.py <folder of the .wav files> sounds/1541

The recordings are quiet (the 1541-II's direct-drive motor is barely above the room) and their floor is
hiss above 8 kHz. Raising them 20 dB as they are would make the hiss the loudest thing, so first the hiss
is taken out: a spectral subtraction of the floor measured in each recording before the drive does
anything (exactly the floor: the motor's own sound is a high whine at about the hiss's level, which a
harder subtraction takes with it). Then:
  step       one tick of the stepper (the DOS steps every 22 ms)
  bump       one knock of the head against its stop, with its rebound (the init's bump; played for each
             step the DOS takes past track 1)
  motor_loop the motor running, its end crossfaded into its start
  motor_start the motor starting (the recordings have no slow spin-up: the motor is at speed within
             10 ms; the onset and the first half second)
  motor_stop the running motor slowing by a third and dying away over 0.4 s (the recordings are gated
             before the motor stops)
The gains: the motor's loop at -26 dB RMS (quieter than the other drives' -20.6, as a 1541-II is; the start
and stop with the same gain), the step peaking at -3 dB (the other drives' -2.4 or so) and the bump at
-1 dB, so the bump stays the loudest thing, as it is on the drive.
"""
import sys, wave, pathlib
import numpy as np

src, out_dir = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
R = 48000


def load(name):
    w = wave.open(str(src / name))
    return np.frombuffer(w.readframes(w.getnframes()), dtype=np.int16).astype(np.float64) / 32768


def denoise(x, floor_from, floor_to, over=1.0, keep=0.1):
    """Spectral subtraction: each STFT bin's magnitude less `over` times the floor's mean magnitude in
    that bin, kept to at least `keep` of what it was (so nothing goes to holes), the phase unchanged.
    Below 25 Hz everything goes: the disc's 5 Hz rotation and DC are inaudible and only take headroom."""
    n, hop = 2048, 512
    win = np.hanning(n)
    floor = x[int(floor_from * R):int(floor_to * R)]
    frames = [np.abs(np.fft.rfft(floor[i:i + n] * win)) for i in range(0, len(floor) - n, hop)]
    noise = np.mean(frames, axis=0)
    out = np.zeros(len(x) + n)
    norm = np.zeros(len(x) + n)
    padded = np.concatenate([x, np.zeros(n)])
    for i in range(0, len(x), hop):
        spec = np.fft.rfft(padded[i:i + n] * win)
        mag = np.abs(spec)
        clean = np.maximum(mag - over * noise, keep * mag)
        clean[:int(25 * n / R) + 1] = 0
        frame = np.fft.irfft(clean * np.exp(1j * np.angle(spec)), n)
        out[i:i + n] += frame * win
        norm[i:i + n] += win ** 2
    return out[:len(x)] / np.maximum(norm[:len(x)], 1e-9)


def seg(x, a, b):
    return x[int(a * R):int(b * R)].copy()


def ramp(n):
    return np.linspace(0.0, 1.0, n)


def rms_db(v):
    return 20 * np.log10(np.sqrt(np.mean(v ** 2)))


def peak_db(v):
    return 20 * np.log10(np.abs(v).max())


# the floor: before the motor in the spin recording (1.0-3.6 s), before anything in the init (1.0-1.9 s)
spin = denoise(load("c1541ii-disk-spin.wav"), 1.05, 3.60)
init = denoise(load("c1541ii-init.wav"), 1.05, 1.90)

# the motor running: a steady stretch, its end crossfaded into its start
L, F = int(2.25 * R), int(0.12 * R)
run = seg(spin, 5.0, 5.0 + 2.25 + 0.12)
loop = run[:L].copy()
loop[:F] = run[:F] * ramp(F) + run[L:L + F] * (1 - ramp(F))

# the motor starting: from just before its onset at 3.69 s, faded in; its last quarter fading as the
# loop joins
start = seg(spin, 3.66, 4.30)
start[:int(0.02 * R)] *= ramp(int(0.02 * R))
q = len(start) // 4
start[-q:] *= (1 - ramp(q)) ** 0.5

# the motor stopping: the running motor slowing by a third and dying away
n = int(0.4 * R)
t = np.arange(n)
pos = np.cumsum(1.0 - (1 / 3) * (t / n))
hum = seg(spin, 6.0, 6.6)
stop = np.interp(pos, np.arange(len(hum)), hum) * np.exp(-4.0 * t / n) * (1 - ramp(n) ** 4)

# one step: the tick at 2.120 s (the first of a seek), to just before the next (22 ms on)
step = seg(init, 2.118, 2.139)
step[:int(0.001 * R)] *= ramp(int(0.001 * R))
f = int(0.006 * R)
step[-f:] *= 1 - ramp(f)

# one bump: the knock at 6.938 s and its rebound, to just before the next step
bump = seg(init, 6.936, 6.958)
bump[:int(0.001 * R)] *= ramp(int(0.001 * R))
f = int(0.006 * R)
bump[-f:] *= 1 - ramp(f)

g = 10 ** ((-26.0 - rms_db(loop)) / 20)
gs = 10 ** ((-3.0 - peak_db(step)) / 20)
gb = 10 ** ((-1.0 - peak_db(bump)) / 20)
out_dir.mkdir(parents=True, exist_ok=True)
for name, v in [("motor_start", start * g), ("motor_loop", loop * g), ("motor_stop", stop * g),
                ("step", step * gs), ("bump", bump * gb)]:
    s = np.clip(np.round(v * 32767), -32768, 32767).astype(np.int16)
    with wave.open(str(out_dir / (name + ".wav")), "wb") as o:
        o.setnchannels(1)
        o.setsampwidth(2)
        o.setframerate(R)
        o.writeframes(s.tobytes())
    print(name, "%.3fs" % (len(s) / R), "rms %.1f peak %.1f" % (rms_db(v), peak_db(v)))
print("gain %.1f dB (motor), %.1f dB (step), %.1f dB (bump)" % (20 * np.log10(g), 20 * np.log10(gs),
                                                                   20 * np.log10(gb)))
