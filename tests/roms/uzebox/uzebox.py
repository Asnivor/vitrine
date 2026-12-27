# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Original AVR test cartridge. Each scanline begins with the falling edge of PB0."""
from pathlib import Path
import struct

words = []
clock = 0


def emit(op, cycles=1):
    global clock
    words.append(op)
    clock += cycles


def ldi(reg, value):
    emit(0xe000 | (value & 240) << 4 | (reg - 16) << 4 | (value & 15))


def out(port, reg):
    emit(0xb800 | (port & 48) << 5 | reg << 4 | (port & 15))


def store(address, reg):
    emit(0x9200 | reg << 4, 2)
    emit(address, 0)


def wait(target):
    # LDI / DEC / BRNE costs exactly three clocks per iteration.
    assert clock <= target
    while target - clock >= 3:
        count = min((target - clock) // 3, 255)
        ldi(31, count)
        emit(0x95fa, count)
        emit(0xf7f1, 2 * count - 1)
    while clock < target:
        emit(0)


def jump(index):
    offset = index - len(words) - 1
    assert -2048 <= offset < 2048
    emit(0xc000 | offset & 4095, 2)


def result(message, address):
    for index, byte in enumerate(message.encode()):
        ldi(18, byte)
        store(address + index, 18)


# FF + 1 must produce zero with both half and full carry.
ldi(16, 255)
ldi(17, 1)
emit(0x0f01)
emit(0xb70f)  # IN r16,SREG
emit(0x3203)  # CPI r16,0x23
emit(0xf009)  # BREQ over failure jump
failure1 = len(words)
emit(0)
result("ADD OK", 0x100)
# CTC with TOP 7 returns to zero on the eighth clock.
ldi(16, 7)
store(0x88, 16)
ldi(16, 9)
store(0x81, 16)
for _ in range(6):
    emit(0)
emit(0x9100, 2)
emit(0x84, 0)
emit(0x3000)
emit(0xf009)
failure2 = len(words)
emit(0)
result("TIMER OK", 0x110)
ldi(16, 0)
store(0x81, 16)
out(5, 17)  # sync high
out(4, 17)
ldi(18, 255)
out(7, 18)
ldi(18, 12)
out(1, 18)
ldi(18, 128)
out(10, 18)
ldi(18, 0x83)
store(0xb0, 18)
store(0xb1, 17)
ldi(20, 0)
frame = len(words)
for pulse in range(18):
    clock = 0
    out(5, 16)
    wait(774 if 6 <= pulse < 12 else 68)
    out(5, 17)
    wait(908 if pulse == 17 else 910)
ldi(19, 253)
line = len(words)
emit(0)  # balance the one-clock shorter branch around the jump
clock = 0
out(5, 16)
emit(0x9543)  # INC r20, bit 3 changes every eight lines
ldi(22, 96)
emit(0xfd43)  # SBRC r20,3
ldi(22, 160)
store(0xb3, 22)
ldi(18, 12)
out(2, 18)
ldi(18, 8)
out(2, 18)
for _ in range(3):  # B, Y, Select, then Start
    out(2, 16)
    out(2, 18)
emit(0xb120)  # IN r18,PINA
emit(0x7021)
emit(0x9521)  # NEG: white when released
store(0x120, 18)
wait(136)
out(5, 17)
for index, colour in enumerate([7, 56, 192, 63, 199, 248, 255, None]):
    wait(136 + 168 + 80 + index * 160 - 1)
    if colour is None:
        emit(0x2f72)  # MOV r23,r18
    else:
        ldi(23, colour)
    out(8, 23)
wait(136 + 168 + 1360)
out(8, 16)
wait(1815)
emit(0x953a)
emit(0xf009)  # BREQ: two clocks on last line
jump(line)
assert clock + 1 == 1820
jump(frame)
for index in (failure1, failure2):
    words[index] = 0xc000 | (len(words) - index - 1)
result("FAIL", 0x130)
emit(0xcfff)
Path(__file__).with_suffix(".bin").write_bytes(struct.pack(f"<{len(words)}H", *words))
