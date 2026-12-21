# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Decode both copies of the local Fastgammon tape offline and verify their checksums.

The Sorcerer's tape interface (Exidy schematic SC30-3135-1A, sheet 51) encodes bits as
phase-continuous FSK: a 1 bit changes the output at a quarter and three quarters of its bit cell,
a 0 bit halfway.  All transitions therefore lie at phases 0.25, 0.5 or 0.75 of the 16-tick cell
(at 1200 baud).  This script fits the bit grid from the 100-byte zero preamble, recovers the bit
clock with a second-order PLL over the transitions, and checks the monitor-SAVE header and each
256-byte data block's checksum.  Needs numpy and Python 3.

    python tools/sorcerer_tape/verify_local_tape.py ["tests/data/local/sorcerer/tapes/Fastgammon (Face A).wav"]
"""
import sys
import wave
import numpy as np

TICK_HZ = 2_106_333.0 / 110.0  # the 19.148 kHz cassette tick (110 CPU cycles)
RATE = 44100
TS = 3_500_000.0 / RATE
TICKS_PER_SEC = 1e6 / (110 / 2_106_333 * 1e6)


def load(path):
    with wave.open(path, 'rb') as w:
        rate = w.getframerate()
        x = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').astype(np.float64) / 32768.0
    return rate, x


def transitions(rate, x):
    """Band-pass the waveform (hardware input: 300 Hz high-pass, 3400 Hz low-pass), return zero crossings in ticks."""
    n = len(x)
    X = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1.0 / rate)
    H = (f / 300.0) ** 2 / np.sqrt(1 + (f / 300.0) ** 4) / np.sqrt(1 + (f / 3400.0) ** 2)
    y = np.fft.irfft(X * H, n=n)
    pos = y > 0
    idx = np.nonzero(pos[1:] != pos[:-1])[0]
    y0, y1 = y[idx], y[idx + 1]
    frac = np.where(y1 != y0, -y0 / (y1 - y0), 0.0)
    times = (idx + frac) / rate
    return times * TICK_HZ, y1 > y0


def bits_of_byte(b):
    return [0] + [(b >> i) & 1 for i in range(8)] + [1, 1]


PATTERN = [(c, 0.5) for c in range(9)] + [(9, 0.25), (9, 0.75), (10, 0.25), (10, 0.75)]


def fit_preamble(tt, rising, lo, hi):
    """Fit the bit grid to repeated 0x00 bytes (nine 0s then two 1s: 13 transitions per byte)."""
    m = (tt >= lo) & (tt <= hi)
    ot, orr = tt[m], rising[m]
    n = len(ot)
    best = None
    for j in range(13):
        frac = np.empty(n)
        for i in range(n):
            p = (j + i) % 13
            byte = (j + i) // 13
            c, ph = PATTERN[p]
            frac[i] = byte * 11 + c + ph
        A = np.column_stack([np.ones(n), frac, orr.astype(float)])
        coef, *_ = np.linalg.lstsq(A, ot, rcond=None)
        r = ot - A @ coef
        rms = np.sqrt(np.mean(r * r))
        if best is None or rms < best[0]:
            best = (rms, coef)
    rms, coef = best
    return coef[0], coef[1], coef[2], rms


def decode(tt, rising, T0, P, off_rise, nbits, kp=0.30, ki=0.0015):
    """Bit-cell PLL: a cell with one transition at +0.5P is a 0; two at +0.25P,+0.75P are a 1."""
    corr = tt - off_rise * rising.astype(float)
    grid, Per = T0, P
    bits = []
    for _ in range(nbits):
        tb = grid
        i0 = np.searchsorted(corr, tb - 0.10 * Per)
        i1 = np.searchsorted(corr, tb + 1.10 * Per)
        obs = corr[i0:i1]
        p0 = np.array([tb + 0.5 * Per])
        p1 = np.array([tb + 0.25 * Per, tb + 0.75 * Per])
        maxd = 0.30 * Per
        best = None
        for bit, pred in ((0, p0), (1, p1)):
            if len(obs) == 0:
                cost, res = 1e9, 0.0
            else:
                d = np.abs(pred[:, None] - obs[None, :])
                mp, mo = d.min(axis=1), d.min(axis=0)
                cost = np.sum(np.minimum(mp, maxd) ** 2) + np.sum(np.minimum(mo, maxd) ** 2)
                cost += 50.0 * np.sum(mp > 0.25 * Per) + 50.0 * np.sum(mo > 0.25 * Per)
                k = np.argmin(d, axis=0)
                matched = np.abs(pred[k] - obs) < 0.25 * Per
                res = float(np.mean(obs[matched] - pred[k[matched]])) if np.any(matched) else 0.0
            if best is None or cost < best[0]:
                best = (cost, bit, res)
        _, bit, res = best
        bits.append(bit)
        grid += Per + kp * res
        Per += ki * res
    return bits


def to_bytes(bits, off):
    out = bytearray()
    for k in range((len(bits) - off) // 11):
        ch = bits[off + 11 * k:off + 11 * (k + 1)]
        out.append(sum(ch[1 + i] << i for i in range(8)))
    return bytes(out)


def verify(data, hp):
    hdr = data[hp:hp + 16]
    hcs = data[hp + 16]
    hok = ((-(sum(hdr) + 16)) & 0xFF) == hcs
    pre = data.find(b'\x00' * 100 + b'\x01', hp + 17)
    start = pre + 101
    length = data[hp + 7] | (data[hp + 8] << 8)
    off, rem, ok, blocks = start, length, 0, 0
    while rem > 0:
        n = min(256, rem)
        blk = data[off:off + n]
        cs = data[off + n]
        calc = (-(sum(blk) + n)) & 0xFF
        if cs == calc:
            ok += 1
        blocks += 1
        off += n + 1
        rem -= n
    return hdr, hok, length, ok, blocks, data[hp + 17 + 100 + 1:off]


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else 'tests/data/local/sorcerer/tapes/Fastgammon (Face A).wav'
    rate, x = load(path)
    tt, rising = transitions(rate, x)
    copies = {}
    for name, (a, b) in [('copy1', (8.15, 8.88)), ('copy2', (80.62, 81.35))]:
        T0, P, orise, rms = fit_preamble(tt, rising, a * TICKS_PER_SEC, b * TICKS_PER_SEC)
        bits = decode(tt, rising, T0, P, orise, 76000)
        data = None
        for off in range(11):
            d = to_bytes(bits, off)
            hp = d.find(bytes.fromhex('4647414d2055'))
            if hp >= 0:
                data = (d, hp)
                break
        d, hp = data
        hdr, hok, length, ok, blocks, payload = verify(d, hp)
        print(f'{name}: P={P:.4f} rms={rms:.2f} header={hdr.hex()} header_ok={hok} length={length} '
              f'blocks={blocks} checksums_ok={ok}')
        copies[name] = payload
    diffs = sum(1 for a, b in zip(copies['copy1'], copies['copy2']) if a != b)
    print(f'copies differ in {diffs} payload bytes (both {len(copies["copy1"])} bytes)')


if __name__ == '__main__':
    main()
