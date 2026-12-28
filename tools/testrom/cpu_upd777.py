# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""NEC's uPD777, for asm.py; use --scattered and --size $780. The registers are a1 to a4, m the memory that H and L point
at, h the upper part of that address; where an instruction leaves a new L behind, it is the last operand.

  ldk a3,$12       a number into a register          lhl 5,2          H and L
  ldm $12          ... into m, or keys or the beam   sth, ldh, swh    a1 to a4 to the four places at H, back, exchange
  adm 1,0          m + 1; skips on a carry           sbm 1,0          m - 1; skips on a borrow
  skm 4            skips if m is less than 4         inh 1, deh 1     H; the second skips on a borrow
  skz m,a1,0       skips if no bit is in both; sknz  ske, skne        if they are the same
  skl, sknl        if the first is less              and add or sub   the first gets the result
  mov a1,m,0       a move                            shr m,0          a shift to the right
  tone 0,a1        the two tones, and 2 the mode     letter a3,"G"    the number of a character of ours
  set gpe+kie,1    the switches and the program's upper half; `page` the half alone, `jpm` jumps by what is in m
  jp, js, ret, rets, nrm, xch, stb0, stb1, hbl, vbl, gpl, gpsw, `pd 0` skips while a dial's input is high, `npd` if not

The file is the program and then the characters: the letters of common/font.asm, from $50 on a block and two slopes, and
from $70 on wide ones."""
from asm import our_letters
from shift_counter import Pages

ADDRESSES_WORDS = True


def following(place):
    after = (place << 1 | (1 ^ (place >> 5 & 1) ^ (place >> 6 & 1))) & 0x7F
    return after or 0x7F  # which the chip never comes to


PAGES = Pages(128, following)
PLAIN = {
    "nop": 0x000, "gpl": 0x004, "nrm": 0x008, "xch": 0x018, "ret": 0x020, "stb0": 0x028, "stb1": 0x029, "hbl": 0x049,
    "vbl": 0x04A, "gpsw": 0x04C, "sth": 0x054, "ldh": 0x058, "swh": 0x05C, "rets": 0x060,
}
REGISTERS = {"a1": 0, "a2": 1, "a3": 2, "a4": 3}
PLACES = {"a1": 0, "a2": 1, "m": 2, "h": 3}
TESTS = {"skz": 0x200, "ske": 0x208, "skl": 0x20C, "sknz": 0x220, "skne": 0x228, "sknl": 0x22C}
SUMS = {"and": 0x320, "add": 0x324, "or": 0x328, "sub": 0x32C}
MOVES = {
    ("a1", "a2"): 0x310, ("a2", "a1"): 0x340, ("m", "a1"): 0x380, ("m", "a2"): 0x390, ("a1", "m"): 0x38C,
    ("a2", "m"): 0x39C, ("h", "a1"): 0x3C0, ("h", "a2"): 0x3D0, ("a1", "h"): 0x3CC, ("a2", "h"): 0x3DC,
}
SHIFTS = {"a1": 0x318, "a2": 0x358, "m": 0x398}
OUTPUTS = {"a1": 0x308, "a2": 0x348, "m": 0x388}
SWITCHES = {"sme": 0x04, "kie": 0x08, "gpe": 0x10, "disp": 0x20}


def number(asm, text, most):
    v = asm.value(text)
    if asm.passno == 2 and not 0 <= v <= most:
        raise ValueError(f"{text} is not from 0 to {most}")
    return v & most


def character(index):
    """The chip has no eighth character of eight."""
    return index // 7 * 8 + index % 7


def assemble(asm, op, args):
    if op in PLAIN and not args:
        return [PLAIN[op]]
    a = [arg.lower() for arg in args]
    if op in ("jp", "js"):
        to = asm.value(args[0])
        half = asm.pc & 0x400 if op == "jp" else 0
        if asm.passno == 2 and to & 0x400 != half:
            raise ValueError(f"{args[0]} is in the other half")
        return [(0x800 if op == "jp" else 0xC00) | to & 0x380 | PAGES.places[to & 0x7F]]
    if op == "ldk":
        return [0x600 | REGISTERS[a[0]] << 7 | number(asm, args[1], 0x7F)]
    if op == "letter":
        return [0x600 | REGISTERS[a[0]] << 7 | character(ord(args[1][1]) - 32)]
    if op == "lhl":
        return [0x580 | number(asm, args[1], 3) << 5 | number(asm, args[0], 31)]
    if op == "ldm":
        return [0x500 | number(asm, args[0], 0x7F)]
    if op in ("inh", "deh"):
        return [(0x4C0 if op == "inh" else 0x480) | number(asm, args[0], 31)]
    if op in ("adm", "sbm"):
        return [(0x100 if op == "adm" else 0x180) | number(asm, args[1], 3) << 5 | number(asm, args[0], 31)]
    if op == "skm":
        return [0x080 | number(asm, args[0], 0x7F)]
    if op == "set":
        switches = sum(SWITCHES[name] for name in a[0].split("+") if name != "none")
        return [0x440 | switches | number(asm, args[1], 1)]
    if op in ("page", "jpm"):
        return [(0x400 if op == "page" else 0x402) | number(asm, args[0], 1)]
    if op in ("pd", "npd"):
        return [(0x030 if op == "pd" else 0x070) | number(asm, args[0], 3) << 2]
    if op in TESTS or op in SUMS:
        kind = TESTS.get(op) or SUMS[op]
        return [kind | PLACES[a[0]] << 6 | PLACES[a[1]] << 4 | number(asm, args[2], 3)]
    if op == "mov":
        return [MOVES[a[0], a[1]] | number(asm, args[2], 3)]
    if op == "shr":
        return [SHIFTS[a[0]] | number(asm, args[1], 3)]
    if op == "tone":
        return [OUTPUTS[a[1]] | number(asm, args[0], 3)]
    return None


def patterns():
    """Seven rows of eleven bits for each character, the first three of a row not there."""
    letters = our_letters()
    rows = {character(at // 8): letters[at:at + 7] for at in range(0, len(letters), 8)}
    for index, row in rows.items():
        rows[index] = [line >> 1 & 0x7F for line in row]
    rows[0x50] = [0x7F] * 7
    rows[0x51] = [0x7F >> 6 - line for line in range(7)]
    rows[0x52] = [0x7F << 6 - line & 0x7F for line in range(7)]
    rows[0x70] = [0x55 ^ 0xFF if line & 1 else 0x55 for line in range(7)]
    rows[0x73] = [0xFF, 0x01, 0x01, 0x01, 0x01, 0x01, 0x01]
    bits = "".join(f"{line:011b}" for index in range(128) for line in rows.get(index, [0] * 7))
    return bytes(int(bits[at:at + 8], 2) for at in range(0, len(bits), 8))[:0x4D0]


def scatter(rom):
    out = bytearray(len(rom))
    for at in range(len(rom) // 2):
        to = at // 128 * 128 + PAGES.places[at % 128]
        out[2 * to:2 * to + 2] = rom[2 * at:2 * at + 2]
    return bytes(out) + patterns()
