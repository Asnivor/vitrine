# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Synthesises sounds/5.25inch/: a 5.25-inch drive of the BBC Micro's era (a direct-drive TEAC FD-55 style
mechanism, as many of the BBC's drives were: a 300 rpm brushless spindle, a head-load solenoid that presses
the disc onto the head as the motor starts, a stepper motor moving the head a track at a time). No freely
licensed recording of one could be found, so the set is built from the mechanism, its spectra matched to a
measurement of a TEAC FD-55GFR (a reference recording analysed, not used: the numbers below are what was
taken from it; see sounds/README.md):

- the motor loop: exactly ten revolutions (2 s), so it repeats seamlessly. The spindle motor's whine, the
  tone clusters a brushless motor makes (about 0.8, 1.2, 2.0-2.7, 3.4 and 6.9-7.9 kHz on the FD-55GFR at
  360 rpm, scaled to 300 rpm here), over a quieter noise floor shaped as that drive's (the motor's sound
  with the idle drive's subtracted), swelling a little once a turn;
- the start: the head-load solenoid's clack, and the motor at speed within about 0.15 s (a direct drive
  barely spins up), fading over its last quarter as the player's loop takes over;
- the stop: the motor braking to a halt in about a third of a second;
- a step: the stepper's chunk, a click into the carriage's resonances (160-250 Hz, 630-800 Hz, 1.6-2 kHz,
  falling away above 4 kHz; ringing a third of its peak 30 ms on), and the head settling 20 ms later.

Deterministic (a fixed seed): running it again makes the same files.

    python tools/generators/synth_drive_sounds_525.py sounds/5.25inch
"""
import pathlib
import sys
import wave

import numpy as np

R = 48000
rng = np.random.default_rng(525)
out_dir = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else "sounds/5.25inch")
SPEED = 300 / 360  # the measured drive turned at 360 rpm; the BBC's at 300


def periodic_noise(n, shape):
    """Noise exactly periodic over n samples, its spectrum's magnitude given by shape(freqs)."""
    freqs = np.fft.rfftfreq(n, 1 / R)
    spec = shape(freqs) * np.exp(2j * np.pi * rng.random(len(freqs)))
    spec[0] = 0
    x = np.fft.irfft(spec, n)
    return x / np.sqrt(np.mean(x ** 2))


def third_octave_shape(table):
    """A spectrum's magnitude from (Hz, dB) points, interpolated on a log-frequency scale."""
    hz = np.array([h for h, _ in table], dtype=float)
    db = np.array([d for _, d in table], dtype=float)
    return lambda f: 10 ** (np.interp(np.log(np.maximum(f, 20)), np.log(hz), db) / 20)


def modes(n, partials, click_level=0.0, click_ms=1.0):
    """An impulse into damped resonances: (Hz, decay ms, level) each; a short noise click on top."""
    t = np.arange(n) / R
    x = np.zeros(n)
    for hz, decay_ms, level in partials:
        jitter = 1 + 0.004 * rng.standard_normal()
        x += level * np.sin(2 * np.pi * hz * jitter * t + rng.random() * 0.3) * np.exp(-t / (decay_ms / 1000))
    if click_level > 0:
        k = int(click_ms / 1000 * R)
        burst = rng.standard_normal(k) * np.exp(-np.arange(k) / (k / 4))
        burst = np.diff(np.concatenate([[0], burst]))  # high-passed: a tick, not a thud
        x[:k] += click_level * burst
    return x


def warp(source, speed):
    """source (a periodic loop) played at a varying speed (1 = as recorded), from its start."""
    pos = np.cumsum(speed)
    return np.interp(pos % len(source), np.arange(len(source)), source, period=len(source))


def fade(n):
    return np.linspace(0.0, 1.0, n)


# ---- the motor running: ten revolutions at 300 rpm ----
N = 2 * R
t = np.arange(N) / R
rev = 2 * np.pi * 5 * t  # once a turn
# the measured tones (Hz at 360 rpm, dB, balanced so the bands match the measurement to a dB or two),
# each a little wobbly with the spindle's turn
tones = [(291.7, -2.0), (408.3, -9.0), (843.8, -6.0), (884.8, -8.9), (1218.8, -4.7), (2044.9, -8.4),
         (2121.1, -12.3), (2173.8, -6.5), (2226.6, -8.6), (2244.1, -9.1), (2490.2, -11.4), (2519.5, -10.1),
         (2578.1, -6.8), (2660.2, -10.5), (2707.0, -7.9), (3445.3, -6.9), (6861.3, -6.2), (7101.6, -6.0),
         (7330.1, -5.9), (7371.1, -4.7), (7921.9, -7.1)]
whine = np.zeros(N)
for hz, db in tones:
    f = round(hz * SPEED * 2) / 2  # a whole number of cycles in the 2 s loop
    phase = rng.random() * 2 * np.pi
    wobble = 0.0015 * f / 5 * np.sin(rev + rng.random() * 6.28)  # +-0.15 % a turn, as phase
    whine += 10 ** (db / 20) * np.sin(2 * np.pi * f * t + phase + wobble)
whine /= np.sqrt(np.mean(whine ** 2))
# the floor: the motor's sound with the idle drive's subtracted, by third octave (dB re its peak)
floor = periodic_noise(N, third_octave_shape([(50, -19), (100, -30), (160, -8), (250, -6), (315, -11),
                                              (400, -9), (500, -20), (630, -12), (800, -9), (1000, -13),
                                              (1600, -14), (2000, -9), (2500, -11), (3200, -15), (4000, -19),
                                              (5000, -22), (6400, -13), (8000, -15), (10000, -22),
                                              (12800, -33), (20000, -50)]))
loop = whine * 0.75 + floor * 0.45
loop *= 1 + 0.06 * np.sin(rev) + 0.03 * np.sin(2 * rev + 1.1)  # the disc's drag varies round the turn
loop *= 0.093 / np.sqrt(np.mean(loop ** 2))


# ---- the head-load solenoid: a clack as the pad presses the disc onto the head ----
def clack(level):
    n = int(0.08 * R)
    x = modes(n, [(170, 20, 0.9), (240, 16, 0.6), (700, 11, 0.7), (1700, 8, 0.6), (2100, 6, 0.45),
                  (2700, 4, 0.3), (6500, 2, 0.12)], click_level=1.4, click_ms=1.5)
    return level * x / np.abs(x).max()


# ---- starting: the clack, the motor at speed within about 0.15 s, 1.0 s in all ----
n = int(1.0 * R)
tt = np.arange(n) / R
speed = 1 - np.exp(-tt / 0.05)
start = warp(loop, speed) * speed ** 2
c = clack(0.6)
start[:len(c)] += c
q = n // 4
start[-q:] *= (1 - fade(q)) ** 0.5  # the loop joins at three quarters

# ---- stopping: the motor braking to a halt in about a third of a second ----
n = int(0.5 * R)
tt = np.arange(n) / R
speed = np.clip(1 - tt / 0.35, 0, 1) ** 1.3
stop = warp(loop, speed) * speed ** 1.5
stop[-int(0.04 * R):] *= 1 - fade(int(0.04 * R))

# ---- one step: the stepper's chunk, then the head settling 20 ms later ----
# A burst shaped to the measured step's spectrum (by third octave, dB re its peak), under its measured
# decay: a sharp first part, then a ring that holds about a third of the peak for 30 ms; the carriage's
# low resonances under it for body.
STEP_SHAPE = third_octave_shape([(80, -30), (100, -18), (125, -13), (160, -1), (200, 0), (250, -3), (315, -5),
                                 (400, -7), (500, -9), (630, -3), (800, -3), (1000, -5), (1250, -7), (1600, 0),
                                 (2000, -1), (2500, -4), (3200, -8), (4000, -11), (5000, -19), (6400, -12),
                                 (8000, -14), (10000, -23), (12800, -34), (20000, -50)])


def chunk(n, level):
    t = np.arange(n) / R
    spec = np.fft.rfft(rng.standard_normal(n)) * STEP_SHAPE(np.fft.rfftfreq(n, 1 / R))
    burst = np.fft.irfft(spec, n)
    burst /= np.sqrt(np.mean(burst ** 2))
    envelope = (0.6 * np.exp(-t / 0.006) + 0.4 * np.exp(-t / 0.045)) * (1 - np.exp(-t / 0.0003))
    body = modes(n, [(165, 30, 1.0), (215, 25, 0.7)])
    body /= np.abs(body).max()
    return level * (burst * envelope + 0.3 * body * envelope)


n = int(0.1 * R)
step = chunk(n, 1.0)
step[int(0.02 * R):] += chunk(n - int(0.02 * R), 0.12)
step *= 0.76 / np.abs(step).max()
step[-int(0.02 * R):] *= 1 - fade(int(0.02 * R))


def save(name, x):
    pcm = np.clip(np.round(x * 32767), -32768, 32767).astype("<i2")
    out_dir.mkdir(parents=True, exist_ok=True)
    with wave.open(str(out_dir / name), "wb") as w:
        w.setnchannels(1)
        w.setsampwidth(2)
        w.setframerate(R)
        w.writeframes(pcm.tobytes())
    print(f"{name}: {len(x) / R:.3f} s, rms {np.sqrt(np.mean(x ** 2)):.4f}, peak {np.abs(x).max():.3f}")


save("motor_loop.wav", loop)
save("motor_start.wav", start)
save("motor_stop.wav", stop)
save("step.wav", step)
