# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A test ROM for the Gigatron, in place of its own: python gigatron.py writes gigatron.bin beside itself.

The Gigatron's processor is a board of TTL chips with an instruction set of its own, which tools/testrom/asm.py doesn't
know, so this file is the source: it lays the instructions out itself. Every instruction takes one clock and the one
after a jump is always done, so the picture's timing is a matter of counting instructions.

What the ROM does:
- writes "GIGATRON TEST ROM" at 0040 and "RAM GOOD" or "RAM FAIL" at 0060, after trying a cell at the top of memory;
- fills 60 rows of 160 dots from page 40 (each is shown on eight lines) with slanting stripes of the 64 colours, and tables that say, for each of
  the 521 lines of a field, its sync, its row of dots, and which line comes next;
- then makes the picture for ever with one loop of exactly 200 instructions a line, with no branch in it but the one
  at its end: 24 clocks of sync in which the next line's values are looked up, 12 of porch, 160 dots and 4 more.
  The accumulator, which the board's second register takes as the sync ends, steps by one sixteenth each line: a tone
  from the four-bit sound output, with two of the four lamps lit.
"""
import os

LD, AND, OR, XOR, ADD, SUB, ST, BR = range(8)
D, RAM, AC, IN = range(4)  # what is on the bus
# where the address comes from and where the result goes
M_D, M_X, M_YD, M_YX, M_DX, M_DY, M_DOUT, M_YXOUT = range(8)
JMP, BGT, BLT, BNE, BEQ, BGE, BLE, BRA = range(8)

LO, HI, CS, CB, CP, NP, NB, SNDV, CNT, ROW = range(1, 11)
T_SYNC, T_PAGE, T_NLO, T_NHI = 0x10, 0x14, 0x18, 0x1C
FIRST_ROW, ROWS, BLANK_PAGE = 0x40, 60, 0x7F  # the RAM ends at 7FFF
LINES, SYNC_LINES, BACK_LINES, SHOWN = 521, 2, 33, 480

rom = []
labels = {}
fixes = []


def ins(op, mode, bus, operand=0):
    rom.append((op << 5 | mode << 2 | bus, operand & 0xFF))


def label(name):
    labels[name] = len(rom)


def branch(condition, name):
    fixes.append((len(rom), name))
    ins(BR, condition, D, 0)


def nop():
    ins(LD, M_D, AC)


def page():
    while len(rom) & 0xFF:
        nop()


def text(address, string):
    for offset, character in enumerate(string):
        ins(LD, M_D, D, ord(character))
        ins(ST, M_D, AC, address + offset)


# ---- at power-on: nothing here is timed ----
text(0x40, "GIGATRON TEST ROM")
ins(LD, M_DY, D, 0x7E)
ins(LD, M_D, D, 0x5A)
ins(ST, M_YD, AC, 0x10)
ins(LD, M_YD, RAM, 0x10)
ins(XOR, M_D, D, 0x5A)
branch(BNE, "bad")
nop()
text(0x60, "RAM GOOD")
branch(BRA, "tried")
nop()
label("bad")
text(0x60, "RAM FAIL")
label("tried")

# the tables, a page for each 256 lines
for base, value in (
    (T_SYNC, lambda n: 0x00 if (n + 1) % LINES < SYNC_LINES else 0x80),  # the line after this one's
    (T_PAGE, lambda n: FIRST_ROW + (n - SYNC_LINES - BACK_LINES) // 8
     if SYNC_LINES + BACK_LINES <= n < SYNC_LINES + BACK_LINES + SHOWN else BLANK_PAGE),
    (T_NLO, lambda n: (n + 1) % LINES & 0xFF),
    (T_NHI, lambda n: (n + 1) % LINES >> 8),
):
    for n in range(LINES):
        if n & 0xFF == 0:
            ins(LD, M_DY, D, base + (n >> 8))
        ins(LD, M_D, D, value(n))
        ins(ST, M_YD, AC, n & 0xFF)

# a page of nothing for the lines without dots
page()
ins(LD, M_DY, D, BLANK_PAGE)
ins(LD, M_DX, D, 0)
ins(LD, M_D, D, 0)
ins(ST, M_D, AC, CNT)
label("clear")
ins(LD, M_D, D, 0)
ins(ST, M_YXOUT, AC)  # and X counts on
ins(LD, M_D, RAM, CNT)
ins(ADD, M_D, D, 1)
branch(BNE, "clear")
ins(ST, M_D, AC, CNT)

# the rows of dots: the colour is the dot's place and the row's added
ins(LD, M_D, D, 0)
ins(ST, M_D, AC, ROW)
label("row")
ins(LD, M_D, RAM, ROW)
ins(ADD, M_D, D, FIRST_ROW)
ins(LD, M_DY, AC)
ins(LD, M_DX, D, 0)
ins(LD, M_D, D, 0)
ins(ST, M_D, AC, CNT)
label("dot")
ins(LD, M_D, RAM, CNT)
ins(ADD, M_D, RAM, ROW)
ins(AND, M_D, D, 0x3F)
ins(ST, M_YXOUT, AC)
ins(LD, M_D, RAM, CNT)
ins(ADD, M_D, D, 1)
ins(ST, M_D, AC, CNT)
ins(XOR, M_D, D, 160)
branch(BNE, "dot")
nop()
ins(LD, M_D, RAM, ROW)
ins(ADD, M_D, D, 1)
ins(ST, M_D, AC, ROW)
ins(XOR, M_D, D, ROWS)
branch(BNE, "row")
nop()

# the first line's values
for cell, value in ((LO, 0), (HI, 0), (CS, 0x00), (CB, 0x40), (CP, BLANK_PAGE), (NB, 0x40), (SNDV, 0x05)):
    ins(LD, M_D, D, value)
    ins(ST, M_D, AC, cell)
far = len(rom)
ins(LD, M_DY, D, 0)
ins(BR, JMP, D, 0)
nop()

# ---- a line: 200 clocks ----
page()
loop = len(rom)
rom[far] = (rom[far][0], loop >> 8)
ins(LD, M_DOUT, RAM, CS)  # clock 0, the first time: the sync begins
label("line")
ins(LD, M_DX, RAM, LO)  # 1
for base, cell in ((T_SYNC, CS), (T_NLO, LO), (T_NHI, HI)):  # 2-18: X still has this line's low byte
    ins(LD, M_D, RAM, HI)
    ins(ADD, M_D, D, base)
    ins(LD, M_DY, AC)
    ins(LD, M_YX, RAM)
    ins(ST, M_D, AC, cell)
    if cell == CS:
        ins(OR, M_D, D, 0x40)
        ins(ST, M_D, AC, NB)
ins(LD, M_D, RAM, SNDV)  # 19-23: what the second register takes
ins(ADD, M_D, D, 0x10)
ins(ST, M_D, AC, SNDV)
nop()
nop()
ins(LD, M_DOUT, RAM, CB)  # 24: the sync ends
ins(LD, M_DX, RAM, LO)  # 25-30: the next line's row
ins(LD, M_D, RAM, HI)
ins(ADD, M_D, D, T_PAGE)
ins(LD, M_DY, AC)
ins(LD, M_YX, RAM)
ins(ST, M_D, AC, NP)
ins(LD, M_DY, RAM, CP)  # 31-35: this line's
ins(LD, M_DX, D, 0)
ins(LD, M_D, RAM, NP)
ins(ST, M_D, AC, CP)
ins(LD, M_D, RAM, CB)
for _ in range(160):  # 36-195
    ins(OR, M_YXOUT, RAM)
ins(LD, M_DOUT, RAM, CB)  # 196
ins(LD, M_D, RAM, NB)  # 197
ins(ST, M_D, AC, CB)  # 198
branch(BRA, "line")  # 199
ins(LD, M_DOUT, RAM, CS)  # clock 0 of the next
assert len(rom) - loop == 201 and (loop >> 8) == ((len(rom) - 1) >> 8)

for at, name in fixes:
    target = labels[name]
    assert target >> 8 == (at + 1) >> 8, (name, hex(at), hex(target))  # a branch stays in its page
    rom[at] = (rom[at][0], target & 0xFF)
assert len(rom) <= 0x10000, len(rom)
image = bytearray()
for instruction, operand in rom:
    image += bytes((instruction, operand))
image += b"\xFF" * (0x20000 - len(image))
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "gigatron.bin"), "wb") as out:
    out.write(image)
print(len(rom), "instructions")
