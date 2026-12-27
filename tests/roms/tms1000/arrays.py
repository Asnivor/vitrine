# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the logic arrays that our test programs run with: python tests/roms/tms1000/arrays.py

outputs.pla: the output array of all the games, which spreads its five inputs over the eight outputs.
The others make a TMS0970 that knows the instructions of lights.inc, with the TMS1000's opcodes. They are laid out from what
the chip has (src/devices/cpu/tms1000/tms1000_instructions.cpp), not after any game's.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))

# The micro-instructions on the outputs of the micro-instruction array, and those of them that are marked by a 0.
MICRO = ["ckm", "ckp", "ytp", "mtp", "atn", "natn", "mtn", "15tn", "ckn", "ne", "c8", "cin", "auta", "auty", "sto"]
LOW = 0x09FE
JOBS = ["ldp", "tdo", "comx", "ldx", "sbit", "rbit", "setr", "retn"]  # outputs of the instruction array, from 7 on

# What each opcode does: the first and the last, micro-instructions, jobs.
INSTRUCTIONS = [
    (0x02, 0x02, "ytp atn ne", ""),       # YNEA (this chip has no status latch)
    (0x03, 0x03, "sto", ""),              # TAM
    (0x08, 0x08, "ckp auta", ""),         # TKA
    (0x0A, 0x0A, "", "tdo"),              # TDO
    (0x0D, 0x0D, "", "setr"),             # SETR
    (0x25, 0x25, "mtp atn c8 auta", ""),  # AMAAC
    (0x28, 0x28, "mtp c8 cin auta", ""),  # IMAC
    (0x2B, 0x2B, "ytp c8 cin auty", ""),  # IYC
    (0x3C, 0x3F, "", "ldx"),              # LDX
    (0x40, 0x4F, "ckp auty", ""),         # TCY
    (0x50, 0x5F, "ytp ckn ne", ""),       # YNEC
]


def pattern(value, bits, free=0):
    """A term's inputs, bit 0 first; those in `free` don't matter."""
    return "".join("-" if free >> bit & 1 else str(value >> bit & 1) for bit in range(bits))


def write(name, inputs, outputs, terms):
    with open(os.path.join(HERE, name), "w", encoding="utf-8", newline="\n") as f:
        f.write(f"# SPDX-License-Identifier: GPL-3.0-or-later\n# Written by arrays.py\n.i {inputs}\n.o {outputs}\n")
        f.write(f".p {len(terms)}\n")
        for term in terms:
            f.write(" ".join(term) + "\n")
        f.write(".e\n")


def main():
    write("outputs.pla", 5, 8, [("1----", "10000001"), ("-1---", "01000010"), ("--1--", "00100100"),
                                ("---1-", "00011000"), ("----1", "10010000")])
    words = [""] + sorted({micro for _, _, micro, _ in INSTRUCTIONS if micro})
    decoder = []
    for first, last, micro, job in INSTRUCTIONS:
        word = words.index(micro)
        lines = word
        lines |= 1 << (7 + JOBS.index(job)) if job else 0
        decoder.append((pattern(first, 8, last - first), pattern(lines, 15)))
    write("instructions.pla", 8, 15, decoder)
    micros = []
    for index, word in enumerate(words):
        lines = sum(1 << MICRO.index(name) for name in word.split()) ^ LOW
        micros.append((pattern(int(f"{index:05b}"[::-1], 2), 5), pattern(lines, 15)))
    write("micro.pla", 5, 15, micros)
    # each of the eight numbers drives other outputs: O0 is the lights' and O1 to O3 the buttons' in Comp IV
    drives = [0b0001, 0b0011, 0b0101, 0b1001, 0b0010, 0b0100, 0b1000, 0b1111]
    write("segments.pla", 3, 8, [(pattern(number, 3), pattern(lines, 8)) for number, lines in enumerate(drives)])
    # which numbers light a line: the even ones, so that the lines take turns
    write("characters.pla", 5, 8, [("0----", "11111111")])


if __name__ == "__main__":
    main()
