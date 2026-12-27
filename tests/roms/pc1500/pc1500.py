# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A test ROM for the Sharp PC-1500, in place of its system ROM (C000-FFFF): python pc1500.py writes pc1500.bin.

tools/testrom/asm.py doesn't know the LH5801, so this file is the source and lays the instructions out itself.

The program writes "PC-1500 RAM GOOD" (or FAIL) as plain text at 7A00 after trying the first and the last cell of the
machine's own RAM; then a letter each for a module's RAM at 4800 and at 0000 ("M", "L" or "-"), the sum of a decimal
addition, and a "V" from a call through the table at FF00. It turns the display on with a pattern of dots and two
indicators, sounds the sounder for a moment, starts the timer, whose interrupts count at 7A40, and then scans the keys
for ever: the column (port A of the LH5810) and the rows (the processor's input pins) of a key that is down go to
7A20 and 7A21 as letters, a bit each from "A" (bit 0) by way of B, D, H and P: the H key is "AH".
"""
import os

ORG = 0xC000
SIZE = 0x4000
LOG, KEYLOG, COLUMN, TICKS = 0x7A00, 0x7A20, 0x7A30, 0x7A40
DDA, OPA, OPC = 0xF00C, 0xF00E, 0xF008

code = bytearray()
labels = {}
fixes = []  # (place, label, kind)


def here():
    return ORG + len(code)


def label(name):
    labels[name] = here()


def emit(*values):
    code.extend(values)


def word(target):
    if isinstance(target, str):
        fixes.append((len(code), target, "word"))
        emit(0, 0)
    else:
        emit(target >> 8, target & 0xFF)


# Branches go forwards (81-8F) or backwards (91-9F) by a distance without a sign: the label says which.
def branch(condition, target):
    fixes.append((len(code), target, "branch"))
    emit(0x81 + 2 * condition, 0)


def bzr(target): branch(4, target)    # not zero
def bzs(target): branch(5, target)    # zero
def bch(target):
    fixes.append((len(code), target, "always"))
    emit(0x8E, 0)
def lop(target):                      # UL down by one, and back until it was zero
    fixes.append((len(code), target, "back"))
    emit(0x88, 0)


def ldi_a(value): emit(0xB5, value)
def cpi_a(value): emit(0xB7, value)
def ldi_s(value): emit(0xAA); word(value)
def ldi_x(value):                     # a number, or a label
    emit(0x48)
    if isinstance(value, str):
        fixes.append((len(code), value, "high"))
        emit(0, 0x4A)
        fixes.append((len(code), value, "low"))
        emit(0)
    else:
        emit(value >> 8, 0x4A, value & 0xFF)


def ldi_y(value): emit(0x58, value >> 8, 0x5A, value & 0xFF)
def ldi_ul(value): emit(0x6A, value)
def lda(target): emit(0xA5); word(target)
def sta(target): emit(0xAE); word(target)
def sta_io(target): emit(0xFD, 0xAE); word(target)
def sin_x(): emit(0x41)
def tin(): emit(0xF5)
def inc_a(): emit(0xDD)
def jmp(target): emit(0xBA); word(target)
def sjp(target): emit(0xBE); word(target)
def rtn(): emit(0x9A)
def rti(): emit(0x8A)
def rec(): emit(0xF9)
def sec(): emit(0xFB)
def rol(): emit(0xDB)
def dca_x(): emit(0x8C)
def ita(): emit(0xFD, 0xBA)
def sie(): emit(0xFD, 0x81)
def sdp(): emit(0xFD, 0xC1)
def am0(): emit(0xFD, 0xCE)
def psh_a(): emit(0xFD, 0xC8)
def pop_a(): emit(0xFD, 0x8A)
def vej(number): emit(0xC0 + number)  # a call through the word at FF00 + C0 + number


def copy(source, target, count):
    ldi_x(source)
    ldi_y(target)
    ldi_ul(count - 1)
    name = "copy%d" % len(code)
    label(name)
    tin()
    lop(name)


# ---- the program ----
label("reset")
ldi_s(0x7BFF)
copy("text", LOG, 12)

ldi_a(0x55); sta(0x4000); lda(0x4000); cpi_a(0x55); bzr("bad")
ldi_a(0xAA); sta(0x47FF); lda(0x47FF); cpi_a(0xAA); bzr("bad")
copy("good", LOG + 12, 4)
bch("tried")
label("bad")
copy("fail", LOG + 12, 4)
label("tried")

# a module's RAM: 4800 and 0000
for index, (address, letter) in enumerate(((0x4800, "M"), (0x0000, "L"))):
    ldi_a(0x5A); sta(address); lda(address); cpi_a(0x5A)
    bzr("none%d" % index)             # a load changes the zero flag, so the branch comes first
    ldi_a(ord(letter))
    bch("module%d" % index)
    label("none%d" % index)
    ldi_a(ord("-"))
    label("module%d" % index)
    sta(LOG + 17 + index)

# 19 + 28 in decimal is 47
ldi_x("twenty_eight"); rec(); ldi_a(0x19); dca_x(); sta(LOG + 20)
vej(0)

# the display: a pattern of dots in both pages, and the indicators BUSY, I and RUN
sdp()
for page in (0x7600, 0x7700):
    ldi_x(page)
    ldi_ul(0x4D)
    ldi_a(0x10 if page == 0x7600 else 0x80)
    name = "dots%X" % page
    label(name)
    sin_x()
    inc_a()
    lop(name)
ldi_a(0x41); sta(0x764E)
ldi_a(0x40); sta(0x764F)

# the sounder is bit 6 of port C
ldi_ul(199)
label("tone")
ldi_a(0xC0); sta_io(OPC)
sjp("pause")
ldi_a(0x80); sta_io(OPC)
sjp("pause")
lop("tone")

ldi_a(0xFF); sta_io(DDA)
ldi_a(0x01); am0(); sie()

# the keys: a column low at a time
ldi_a(0xFE); sta(COLUMN)
label("scan")
lda(COLUMN); sta_io(OPA)
ita(); cpi_a(0xFF); bzs("next")
emit(0xBD, 0xFF, 0xBB, 0x40); sta(KEYLOG + 1)             # as a letter: the complement, with bit 6
lda(COLUMN); emit(0xBD, 0xFF, 0xBB, 0x40); sta(KEYLOG)
label("next")
lda(COLUMN); sec(); rol(); cpi_a(0xFF); bzr("keep")
ldi_a(0xFE)
label("keep")
sta(COLUMN)
bch("scan")

label("pause")
psh_a()
ldi_a(40)
label("wait")
emit(0xDF)  # DEC A
bzr("wait")
pop_a()
rtn()

label("called")
ldi_a(ord("V")); sta(LOG + 22)
rtn()

label("timer")
psh_a()
lda(TICKS); inc_a(); sta(TICKS)
pop_a()
rti()

label("ignore")
rti()

label("text"); emit(*b"PC-1500 RAM ")
label("good"); emit(*b"GOOD")
label("fail"); emit(*b"FAIL")
label("twenty_eight"); emit(0x28)

for place, target, kind in fixes:
    address = labels[target]
    if kind == "word":
        code[place] = address >> 8
        code[place + 1] = address & 0xFF
    elif kind == "high":
        code[place] = address >> 8
    elif kind == "low":
        code[place] = address & 0xFF
    else:
        after = ORG + place + 2
        distance = address - after
        if kind == "back":
            assert -255 <= distance <= 0, target
            code[place + 1] = -distance
        else:
            assert -255 <= distance <= 255, target
            if distance < 0:
                code[place] += 0x10
                distance = -distance
            code[place + 1] = distance

rom = bytearray([0xFF]) * SIZE
rom[:len(code)] = code


def vector(address, target):
    rom[address - ORG] = labels[target] >> 8
    rom[address - ORG + 1] = labels[target] & 0xFF


vector(0xFFC0, "called")   # the table's entry for the one-byte call C0
vector(0xFFF8, "ignore")   # the maskable interrupt
vector(0xFFFA, "timer")
vector(0xFFFC, "ignore")   # the non-maskable interrupt
vector(0xFFFE, "reset")

with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "pc1500.bin"), "wb") as out:
    out.write(rom)
