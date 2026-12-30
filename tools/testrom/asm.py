# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""A small two-pass assembler for Vitrine's own test ROMs (tests/roms).

    python tools/testrom/asm.py <source.asm> <out.bin> [--size N] [--fill BYTE] [--list <file>]

One instruction a line; `;` starts a comment; `name:` is a label, `.name` one local to the last full label.
Directives: cpu, org, equ (name equ value), db, dw, dwbe, ds (count[, byte]), align, include, font, phase, dephase.
`phase address` to `dephase`: code that will be copied to that address before it runs. It goes on where it is in the ROM.
`font stride[, inverse][, mirror][, tall][, narrow][, ruled][, packed][, raised][, fours]` puts our 64 letters (tests/roms/common/font.asm) there, `stride` bytes each.
inverse: ones for the paper; mirror: bit 0 for the leftmost dot; tall: every line twice;
ruled: the last of the bytes full, for an underline;
packed: eight rows of five dots run together, in five bytes; fours: the first lines of four letters, their second lines and so on.
`font 128, lines` puts line by line: the first line of 128 characters, of which ours are 32 to 95, then the second.
It takes inverse and mirror as well.
Numbers: 10, $1F, 0x1F, %1010, 'A'. Expressions: Python's operators, `$` alone for the current address, lo(x), hi(x).
For a processor that addresses words, `db` and `dw` put a word each, and --size counts words.
The output runs from the first org to the last byte. Each processor's instructions are in cpu_<name>.py.
"""
import argparse
import importlib
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


class AsmError(Exception):
    pass


def split_args(text):
    """Splits at commas outside quotes and brackets."""
    out, depth, quote, cur = [], 0, None, ""
    for ch in text:
        if quote:
            cur += ch
            if ch == quote:
                quote = None
            continue
        if ch in "'\"":
            quote = ch
        elif ch in "([":
            depth += 1
        elif ch in ")]":
            depth -= 1
        elif ch == "," and depth == 0:
            out.append(cur.strip())
            cur = ""
            continue
        cur += ch
    if cur.strip() or out:
        out.append(cur.strip())
    return out


def strip_comment(line):
    quote = None
    for i, ch in enumerate(line):
        if quote:
            if ch == quote:
                quote = None
        elif ch in "'\"" and not line[:i].endswith("af"):  # the Z80's AF' isn't a quote
            quote = ch
        elif ch == ";":
            return line[:i]
    return line


TOKEN = re.compile(r"'(.)'|\$([0-9A-Fa-f]+)\b|%([01]+)\b|0[xX][0-9A-Fa-f]+|\d+|\$|[.A-Za-z_][\w.]*|<<|>>|[-+*/%&|^~()]|\s+")
FUNCTIONS = {"lo": lambda x: x & 0xFF, "hi": lambda x: (x >> 8) & 0xFF}


def our_letters():
    """The bytes of common/font.asm."""
    path = os.path.join(HERE, "..", "..", "tests", "roms", "common", "font.asm")
    with open(path, encoding="utf-8") as f:
        lines = [line for line in f if line.strip().startswith("db")]
    return [int(value, 16) for line in lines for value in re.findall(r"\$(\w\w)", line)[:8]]


class Assembler:
    def __init__(self):
        self.symbols = {}
        self.cpu = None
        self.passno = 1
        self.pc = 0
        self.out = {}
        self.scope = ""
        self.listing = []
        self.changed = False

    # ---- values ----
    def value(self, text):
        """An expression's value. In the first pass a name not seen yet is taken as the present address."""
        code, at, operand = "", 0, True  # whether an operand comes next: % and $ mean two things
        text = text.strip()
        if not text:
            raise AsmError("a value is missing")
        while at < len(text):
            if not operand and text[at] == "%":
                code, at, operand = code + "%", at + 1, True
                continue
            m = TOKEN.match(text, at)
            if not m:
                raise AsmError(f"can't read {text!r}")
            tok, at = m.group(0), m.end()
            if tok.isspace():
                continue
            if m.group(1) is not None:
                code += str(ord(m.group(1)))
            elif m.group(2):
                code += str(int(m.group(2), 16))
            elif m.group(3):
                code += str(int(m.group(3), 2))
            elif tok == "$":
                code += str(self.pc)
            elif tok == "/":
                code += "//"
            elif tok in FUNCTIONS:
                code += tok
                continue
            elif re.match(r"[.A-Za-z_]", tok):
                name = self.scope + tok if tok.startswith(".") else tok
                if name in self.symbols:
                    code += f"({self.symbols[name]})"
                elif self.passno == 1:
                    code += str(self.pc)
                else:
                    raise AsmError(f"{tok} isn't defined")
            else:
                code += tok
            operand = tok in ("(", "+", "-", "*", "/", "&", "|", "^", "~", "<<", ">>")
        try:
            return eval(code, {"__builtins__": {}}, FUNCTIONS)  # only numbers, operators and lo/hi get here
        except (SyntaxError, TypeError, ZeroDivisionError) as e:
            raise AsmError(f"can't work out {text!r}: {e}") from e

    def byte(self, text, signed=False):
        v = self.value(text)
        if self.passno == 2 and not (-128 <= v <= (127 if signed else 255)):
            raise AsmError(f"{text} = {v} doesn't fit a byte")
        return v & 0xFF

    def word(self, text):
        v = self.value(text)
        if self.passno == 2 and not -32768 <= v <= 65535:
            raise AsmError(f"{text} = {v} doesn't fit a word")
        return v & 0xFFFF

    def relative(self, text, length):
        """A branch's offset, from the end of an instruction of `length` bytes."""
        v = self.value(text) - (self.pc + length)
        if self.passno == 2 and not -128 <= v <= 127:
            raise AsmError(f"{text} is {v} bytes away")
        return v & 0xFF

    def font(self, args):
        stride, marks = self.value(args[0]), {a.lower() for a in args[1:]}
        if marks - {"inverse", "mirror", "tall", "narrow", "ruled", "packed", "lines", "raised", "fours"}:
            raise AsmError("font takes a stride, inverse, mirror, tall, narrow, ruled, packed, raised, lines and fours")
        letters, out = our_letters(), []
        if "lines" in marks:
            for line in range(8):
                out += [0] * 32 + [letters[at + line] for at in range(0, len(letters), 8)] + [0] * (stride - 96)
            if "mirror" in marks:
                out = [int(f"{row:08b}"[::-1], 2) for row in out]
            return [row ^ 0xFF for row in out] if "inverse" in marks else out
        for at in range(0, len(letters), 8):
            rows = letters[at:at + 8]
            if "packed" in marks:
                bits = "".join(f"{row >> 2 & 31:05b}" for row in rows)
                rows = [int(bits[i:i + 8], 2) for i in range(0, 40, 8)]
            if "tall" in marks:
                rows = [row for row in rows for _ in range(2)]
            if "narrow" in marks:  # five dots in the bits 0 to 4
                rows = [row >> 2 for row in rows]
            if len(rows) == stride + 1 and not rows[-1]:
                rows.pop()  # the letters have seven rows
            if len(rows) > stride:
                raise AsmError(f"a letter of {len(rows)} bytes doesn't fit in {stride}")
            rows += [0] * (stride - len(rows))
            if "ruled" in marks:
                rows[-1] = 0xFF
            if "mirror" in marks:
                width = 5 if "narrow" in marks else 8
                rows = [int(f"{row:0{width}b}"[::-1], 2) for row in rows]
            if "raised" in marks:  # two bits further up
                rows = [row << 2 & 0xFF for row in rows]
            out += [row ^ 0xFF for row in rows] if "inverse" in marks else rows
        if "fours" in marks:  # the first lines of four letters, their second lines and so on
            out = [out[four + at + line] for four in range(0, len(out), 4 * stride) for line in range(stride)
                   for at in range(0, 4 * stride, stride)]
        return out

    # ---- lines ----
    def in_words(self):
        """Whether the processor's addresses are of words of sixteen bits, which go out with the upper byte first."""
        return getattr(self.cpu, "ADDRESSES_WORDS", False)

    def define(self, name, v):
        if name.startswith("."):
            name = self.scope + name
        if self.passno == 1 and name in self.symbols:
            raise AsmError(f"{name} is defined twice")
        if self.symbols.get(name) != v:
            self.changed = True
        self.symbols[name] = v

    def emit(self, data):
        for b in data:
            if self.passno == 2:
                at = self.pc - self.moved
                if at in self.out:
                    raise AsmError(f"${at:04X} is written twice")
                self.out[at] = b
            self.pc += 1

    def data(self, args):
        out = []
        for a in args:
            if len(a) >= 2 and a[0] == a[-1] and a[0] == '"':
                out += a[1:-1].encode("latin-1")
            else:
                out.append(self.byte(a))
        return out

    def line(self, text, folder):
        text = strip_comment(text).rstrip()
        m = re.match(r"\s*([.A-Za-z_][\w.]*)\s+equ\s+(.*)$", text, re.I)
        if m:
            self.define(m.group(1), self.value(m.group(2)))
            return
        m = re.match(r"\s*([.A-Za-z_]\w*):", text)
        if m:
            if not m.group(1).startswith("."):
                self.scope = m.group(1)
            self.define(m.group(1), self.pc)
            text = text[m.end():]
        text = text.strip()
        if not text:
            return
        op, _, rest = text.partition(" ")
        op, args = op.lower(), split_args(rest)
        if op == "cpu":
            sys.path.insert(0, HERE)
            self.cpu = importlib.import_module("cpu_" + args[0].lower())
        elif op == "org":
            if self.moved:
                raise AsmError("org inside a phase")
            self.pc = self.value(args[0])
        elif op in ("phase", "dephase"):
            self.pc -= self.moved
            self.moved = self.value(args[0]) - self.pc if op == "phase" else 0
            self.pc += self.moved
        elif op == "db":
            self.emit(self.data(args))
        elif op == "dw":
            for a in args:
                v = self.word(a)
                self.emit([v] if self.in_words() else [v & 0xFF, v >> 8])
        elif op == "dwbe":
            for a in args:
                v = self.word(a)
                self.emit([v >> 8, v & 0xFF])
        elif op == "ds":
            self.emit([self.byte(args[1]) if len(args) > 1 else 0] * self.value(args[0]))
        elif op == "align":
            self.emit([0] * (-self.pc % self.value(args[0])))
        elif op == "font":
            self.emit(self.font(args))
        elif op == "include":
            self.file(os.path.join(folder, args[0].strip('"')))
        elif self.cpu is None:
            raise AsmError("no cpu given")
        else:
            code = self.cpu.assemble(self, op, args)
            if code is None:
                raise AsmError(f"no such instruction: {text}")
            self.emit(code)

    def file(self, path):
        with open(path, encoding="utf-8") as f:
            for number, text in enumerate(f, 1):
                start, moved = self.pc, self.moved
                try:
                    self.line(text, os.path.dirname(path))
                except (AsmError, ValueError) as e:
                    if e.args and isinstance(e.args[0], str) and not getattr(e, "placed", False):
                        e = AsmError(f"{path}:{number}: {e}")
                        e.placed = True
                    raise e
                if self.passno == 2:
                    code = " ".join(f"{self.out[a - moved]:02X}" for a in range(start, min(self.pc, start + 8))
                                    if a - moved in self.out)
                    self.listing.append(f"{start:04X}  {code:<24} {text.rstrip()}")

    def assemble(self, path):
        for self.passno in (1, 2):
            self.pc, self.moved, self.scope, self.changed = 0, 0, "", False
            self.file(path)
        if self.changed:
            raise AsmError("a label moved between the passes")
        return self.out


def cross_lines(rom, address, data):
    def pins(value, order):  # the lines' levels at the pins
        return sum((value >> line & 1) << pin for line, pin in enumerate(reversed(order)))

    def lines(value, order):
        return sum((value >> pin & 1) << line for line, pin in enumerate(reversed(order)))

    out = bytearray(len(rom))
    for at in range(len(rom)):
        block = at >> len(address) << len(address)
        out[block + lines(at - block, address)] = pins(rom[at], data)
    return bytes(out)


def intel_hex(first, data):
    lines = []
    for at in range(0, len(data), 16):
        part = data[at:at + 16]
        record = bytes([len(part), *(first + at).to_bytes(2, "big"), 0]) + part
        lines.append(":" + (record + bytes([-sum(record) & 0xFF])).hex().upper())
    return "\n".join([*lines, ":00000001FF", ""]).encode()


def main():
    p = argparse.ArgumentParser(description="Assembles one of Vitrine's test ROMs.")
    p.add_argument("source")
    p.add_argument("out")
    p.add_argument("--size", type=lambda s: int(s, 0), help="fill the ROM to this many bytes")
    p.add_argument("--fill", type=lambda s: int(s, 0), default=0xFF)
    p.add_argument("--halves", action="store_true",
                   help="after the ROM, its bytes' high halves again, for a machine with a PROM for each half")
    p.add_argument("--lanes", nargs="?", const="2",
                   help="the even bytes and then the odd ones, for a machine whose sixteen data lines come from two ROMs; "
                        "4 for four ROMs of a byte each, and 2,2 for two of sixteen bits")
    p.add_argument("--hex", action="store_true", help="as a text of Intel HEX, for a machine whose firmware is one")
    p.add_argument("--crossed", nargs=2, metavar=("ADDRESS", "DATA"),
                   help="for a socket with crossed lines: which pin each of the processor's lines goes to, the highest "
                        "line first, as in 1,0,2")
    p.add_argument("--scattered", action="store_true",
                   help="for a processor that counts through a page with a shift register: each byte where it looks for it")
    p.add_argument("--list")
    a = p.parse_args()
    asm = Assembler()
    try:
        out = asm.assemble(a.source)
    except AsmError as e:
        sys.exit(str(e))
    if not out:
        sys.exit("nothing was assembled")
    first, last = min(out), max(out)
    size = a.size or last + 1 - first
    if last + 1 - first > size:
        sys.exit(f"{last + 1 - first} bytes don't fit in {size}")
    if asm.in_words():
        rom = b"".join(out.get(first + i, a.fill * 0x101).to_bytes(2, "big") for i in range(size))
    else:
        rom = bytes(out.get(first + i, a.fill) for i in range(size))
    if a.halves:
        rom += bytes(b >> 4 for b in rom)
    if a.lanes:
        lanes, wide = (int(n) for n in (a.lanes + ",1").split(",")[:2])
        rom = bytes(rom[at + i] for lane in range(lanes) for at in range(lane * wide, len(rom), lanes * wide)
                    for i in range(wide))
    if a.crossed:
        rom = cross_lines(rom, *([int(pin) for pin in pins.split(",")] for pins in a.crossed))
    if a.scattered:
        rom = asm.cpu.scatter(rom)
    if a.hex:
        rom = intel_hex(first, rom)
    with open(a.out, "wb") as f:
        f.write(rom)
    if a.list:
        with open(a.list, "w", encoding="utf-8", newline="\n") as f:
            f.write("\n".join(asm.listing) + "\n")
    print(f"{a.out}: {len(out)} bytes used of {size}, from ${first:04X}")


if __name__ == "__main__":
    main()
