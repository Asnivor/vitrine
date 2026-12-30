# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Writes the logic arrays that our test programs run with: python tests/roms/tms1000/arrays.py

outputs.pla: the output array of all the games, which spreads its five inputs over the eight outputs.
outputs.bin: the same as 32 bytes read from a chip, which is what some games have.
awake_outputs.pla: the same with O5 always on, which keeps the chip of XL 25 awake.
The others make a TMS0970 that knows the instructions of lights.inc, with the TMS1000's opcodes. They are laid out from what
the chip has (src/devices/cpu/tms1000/tms1000_instructions.cpp), not after any game's.
tms0980*: the same for a TMS0980, and the program of lights.inc for it, whose instructions have nine bits.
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

# The same of the TMS0980.
MICRO_0980 = ["ndmtp", "dmtp", "auty", "auta", "ckm", "sse", "ckp", "ytp", "mtp", "atn", "natn", "mtn", "15tn", "ckn", "ne",
              "c8", "sss", "cme", "cin", "sto"]
LOW_0980 = 0x43FC3
JOBS_0980 = ["ldp", "sbl", "off", "rbit", "sal", "xda", "reac", "setr", "retn", "sbit", "tdo", "comx8", "comx", "ldx", "seac"]
INSTRUCTIONS_0980 = [
    (0x02, 0x02, "ytp atn ne", ""),       # YNEA
    (0x05, 0x05, "ytp c8 cin auty", ""),  # IYC
    (0x08, 0x08, "ckp auta", ""),         # TKA
    (0x0D, 0x0D, "", "setr"),             # SETR
    (0x15, 0x15, "mtp atn c8 auta", ""),  # AMAAC
    (0x2F, 0x2F, "sto", ""),              # TAM
    (0x32, 0x32, "mtp c8 cin auta", ""),  # IMAC
    (0x40, 0x4F, "ckp auty", ""),         # TCY
    (0x50, 0x5F, "ytp ckn ne", ""),       # YNEC
    (0x90, 0x9F, "", "ldx"),              # LDX
    (0xB0, 0xB0, "", "tdo"),              # TDO
]
# lights.inc: a label, an opcode, a constant or a label to branch to.
PROGRAM_0980 = [
    ("start", 0x40, 0), ("line", 0x0D, None), ("", 0x90, 1), ("", 0x08, None), ("", 0x15, None), ("", 0x02, None),
    ("", 0xB0, None), ("", 0x90, 2), ("wait", 0x32, None), ("", 0x100, "done"), ("", 0x2F, None), ("", 0x100, "wait"),
    ("done", 0x2F, None), ("", 0x90, 1), ("", 0x32, None), ("", 0x100, "next"), ("next", 0x2F, None), ("", 0x05, None),
    ("", 0x50, 9), ("", 0x100, "line"), ("", 0x100, "start"),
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


def write_arrays(prefix, micro_names, low, jobs, instructions, opcode_bits, word_bits):
    """The two arrays that say what the opcodes do."""
    words = [""] + sorted({micro for _, _, micro, _ in instructions if micro})
    decoder = []
    for first, last, micro, job in instructions:
        lines = words.index(micro)
        lines |= 1 << (7 + jobs.index(job)) if job else 0
        decoder.append((pattern(first, opcode_bits, last - first), pattern(lines, 7 + len(jobs))))
    write(prefix + "instructions.pla", opcode_bits, 7 + len(jobs), decoder)
    micros = []
    for index, word in enumerate(words):
        lines = sum(1 << micro_names.index(name) for name in word.split()) ^ low
        micros.append((pattern(int(f"{index:0{word_bits}b}"[::-1], 2), word_bits), pattern(lines, len(micro_names))))
    write(prefix + "micro.pla", word_bits, len(micro_names), micros)


def write_program_0980():
    """In the order of the program counter, which shifts through its 128 values; the chip starts in the last page."""
    counters = [0]
    while len(counters) < 128:
        at = counters[-1]
        bit = 1 if at == 0x3F else 0 if at == 0x7F else int((at >> 6 & 1) == (at >> 5 & 1))
        counters.append((at << 1 | bit) & 0x7F)
    places = {label: counters[index] for index, (label, _, _) in enumerate(PROGRAM_0980) if label}
    words = [0x0BF] * 0x800
    for counter, (_, opcode, value) in zip(counters, PROGRAM_0980):
        if isinstance(value, str):
            opcode |= places[value]
        elif value is not None:
            opcode |= int(f"{value:04b}"[::-1], 2)
        words[15 * 128 + counter] = opcode
    with open(os.path.join(HERE, "tms0980.bin"), "wb") as f:
        f.write(b"".join(word.to_bytes(2, "big") for word in words))


def main():
    spread = [0x81, 0x42, 0x24, 0x18, 0x09]  # the outputs of each input
    terms = [("-" * line + "1" + "-" * (4 - line), pattern(out, 8)) for line, out in enumerate(spread)]
    write("outputs.pla", 5, 8, terms)
    write("awake_outputs.pla", 5, 8, terms + [("-----", pattern(0x20, 8))])
    with open(os.path.join(HERE, "outputs.bin"), "wb") as f:
        for number in range(32):
            lines = 0
            for line, out in enumerate(spread):
                lines |= out if number >> line & 1 else 0
            f.write(bytes([lines]))
    write_arrays("", MICRO, LOW, JOBS, INSTRUCTIONS, 8, 5)
    write_arrays("tms0980_", MICRO_0980, LOW_0980, JOBS_0980, INSTRUCTIONS_0980, 9, 6)
    write_program_0980()
    # each of the eight numbers drives other outputs: O0 is the lights' and O1 to O3 the buttons' in Comp IV
    drives = [0b0001, 0b0011, 0b0101, 0b1001, 0b0010, 0b0100, 0b1000, 0b1111]
    write("segments.pla", 3, 8, [(pattern(number, 3), pattern(lines, 8)) for number, lines in enumerate(drives)])
    # and here one each, for the games whose digits hang on all eight
    write("single_segments.pla", 3, 8, [(pattern(number, 3), pattern(1 << number, 8)) for number in range(8)])
    # which numbers light a line: the even ones, so that the lines take turns
    write("characters.pla", 5, 8, [("0----", "11111111")])


if __name__ == "__main__":
    main()
