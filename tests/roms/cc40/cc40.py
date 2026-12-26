# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A test ROM for the CC-40, in place of the processor's own ROM (F800-FFFF): python cc40.py writes cc40.bin.

tools/testrom/asm.py doesn't know the TMS7000, so this file is the source and lays the instructions out itself.

The program sets up the HD44780, tries a cell of the fixed RAM and one of each RAM chip, writes "CC-40 RAM GOOD" (or
FAIL) on the display and, as plain text, at 0800; then it scans the keys for ever, a column of port B at a time, and
shows the column and the rows of port A of the key that is down in the display's second half and at 0820.
"""
import os

ORG = 0xF800
LCD_COMMAND, LCD_DATA = 0x011E, 0x011F
PORT_A, PORT_B = 4, 6
LOG, KEYLOG = 0x0800, 0x0820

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


def jump(opcode, target):
    emit(opcode)
    fixes.append((len(code), target, "near"))
    emit(0)


def mov_a(value): emit(0x22, value)
def mov_b(value): emit(0x52, value)
def cmp_a(value): emit(0x2D, value)
def lda(target): emit(0x8A); word(target)
def sta(target): emit(0x8B); word(target)
def lda_b(target): emit(0xAA); word(target)   # at target + B
def sta_b(target): emit(0xAB); word(target)
def call(target): emit(0x8E); word(target)
def br(target): emit(0x8C); word(target)
def rets(): emit(0x0A)
def jmp(target): jump(0xE0, target)
def jeq(target): jump(0xE2, target)
def jne(target): jump(0xE6, target)
def movp_to(value, port): emit(0xA2, value, port)
def movp_from(port): emit(0x80, port)            # to A
def inc_b(): emit(0xC3)
def dec_a(): emit(0xB2)
def a_to_b(): emit(0xC0)
def b_to_a(): emit(0x62)
def clr_b(): emit(0xC5)
def ldsp(): emit(0x0D)
def dint(): emit(0x06)


label("start")
dint()
mov_b(0x60)
ldsp()                           # the stack grows upwards from R96
for command in (0x38, 0x0C, 0x01, 0x06):   # two lines of 8-bit data; on, no cursor; clear; count on
    mov_a(command)
    sta(LCD_COMMAND)
    call("wait")
clr_b()
label("name")
lda_b("t_name")
jeq("named")
call("show")
inc_b()
jmp("name")
label("named")

for cell in (0x0900, 0x1000, 0x1800):   # the fixed RAM and both chips, wherever the second begins
    mov_a(0x5A)
    sta(cell)
    lda(cell)
    cmp_a(0x5A)
    jne("far_bad")
mov_a(ord("G")); call("show"); inc_b()
mov_a(ord("O")); call("show"); inc_b()
mov_a(ord("O")); call("show"); inc_b()
mov_a(ord("D")); call("show"); inc_b()
jmp("keys")
label("far_bad")
mov_a(ord("F")); call("show"); inc_b()
mov_a(ord("A")); call("show"); inc_b()
mov_a(ord("I")); call("show"); inc_b()
mov_a(ord("L")); call("show"); inc_b()

label("keys")
for column in range(8):
    movp_to(1 << column, PORT_B)
    movp_from(PORT_A)
    jeq("none%d" % column)
    a_to_b()                     # the rows are kept in B
    mov_a(0xC0)                  # the second half of the display
    sta(LCD_COMMAND)
    call("wait")
    mov_a(ord("0") + column)
    sta(KEYLOG)
    sta(LCD_DATA)
    call("wait")
    b_to_a()
    sta(KEYLOG + 1)
    emit(0x23, 0x0F)             # AND %>0F,A: its low four bits as a letter from @
    emit(0x24, 0x40)             # OR %>40,A
    sta(LCD_DATA)
    call("wait")
    label("none%d" % column)
br("keys")

# Writes A on the display and at LOG + B.
label("show")
sta_b(LOG)
sta(LCD_DATA)
# The display takes its time: about 3 ms here.
label("wait")
mov_a(0xFF)
label("waiting")
dec_a()
jne("waiting")
mov_a(0xFF)
label("waiting2")
dec_a()
jne("waiting2")
rets()

label("t_name")
code.extend(b"CC-40 RAM \x00")

for place, name, kind in fixes:
    target = labels[name]
    if kind == "word":
        code[place] = target >> 8
        code[place + 1] = target & 0xFF
    else:
        offset = target - (ORG + place + 1)
        assert -128 <= offset < 128, (name, offset)
        code[place] = offset & 0xFF
assert len(code) < 0x7F0, len(code)
image = bytearray(code) + b"\xFF" * (0x800 - len(code))
# the vectors at the top of memory: all to the start, the high byte first
for vector in range(0x7F4, 0x800, 2):
    image[vector] = labels["start"] >> 8
    image[vector + 1] = labels["start"] & 0xFF
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "cc40.bin"), "wb") as out:
    out.write(image)
print(len(code), "bytes of program")
