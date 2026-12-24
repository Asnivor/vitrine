# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The Intel 8086's instructions and those the 80186 adds, for asm.py.

Operands as Intel's: registers, values, and memory in brackets: [bx+si+4], [name], [es:di]. Where no register tells the
size of a memory operand, `byte` or `word` stands before it. A value is never memory: `mov si,name` takes the address.

  jmp name        three bytes;  jmp short name  two;  jmp far $F000:name  five;  jmp word [..], jmp far [..]  through memory
  call, ret       the same but for short;  retf  returns far;  ret 4, retf 4  drop that many bytes
  rep, repne      stand before a string instruction on the same line: rep movsw. So do lock, cs:, ds:, es: and ss:
  shl ax,4        with a number above 1, enter, leave, pusha, popa, push 5, imul ax,bx,5, insb, outsw and bound need an 80186
"""
import re

BYTES = ["al", "cl", "dl", "bl", "ah", "ch", "dh", "bh"]
WORDS = ["ax", "cx", "dx", "bx", "sp", "bp", "si", "di"]
SEGMENTS = ["es", "cs", "ss", "ds"]
BASES = {
    ("bx", "si"): 0, ("bx", "di"): 1, ("bp", "si"): 2, ("bp", "di"): 3, ("si",): 4, ("di",): 5, ("bp",): 6, ("bx",): 7,
}
PLAIN = {
    "daa": [0x27], "das": [0x2F], "aaa": [0x37], "aas": [0x3F], "nop": [0x90], "cbw": [0x98], "cwd": [0x99],
    "wait": [0x9B], "pushf": [0x9C], "popf": [0x9D], "sahf": [0x9E], "lahf": [0x9F], "movsb": [0xA4], "movsw": [0xA5],
    "cmpsb": [0xA6], "cmpsw": [0xA7], "stosb": [0xAA], "stosw": [0xAB], "lodsb": [0xAC], "lodsw": [0xAD],
    "scasb": [0xAE], "scasw": [0xAF], "int3": [0xCC], "into": [0xCE], "iret": [0xCF], "aam": [0xD4, 0x0A],
    "aad": [0xD5, 0x0A], "xlat": [0xD7], "hlt": [0xF4], "cmc": [0xF5], "clc": [0xF8], "stc": [0xF9], "cli": [0xFA],
    "sti": [0xFB], "cld": [0xFC], "std": [0xFD], "pusha": [0x60], "popa": [0x61], "insb": [0x6C], "insw": [0x6D],
    "outsb": [0x6E], "outsw": [0x6F], "leave": [0xC9],
}
PREFIXES = {
    "lock": 0xF0, "repne": 0xF2, "repnz": 0xF2, "rep": 0xF3, "repe": 0xF3, "repz": 0xF3, "es:": 0x26, "cs:": 0x2E,
    "ss:": 0x36, "ds:": 0x3E,
}
ALU = ["add", "or", "adc", "sbb", "and", "sub", "xor", "cmp"]
SHIFTS = {"rol": 0, "ror": 1, "rcl": 2, "rcr": 3, "shl": 4, "sal": 4, "shr": 5, "sar": 7}
ONE = {"not": 2, "neg": 3, "mul": 4, "imul": 5, "div": 6, "idiv": 7}
CONDITIONS = {
    "o": 0, "no": 1, "b": 2, "c": 2, "nae": 2, "ae": 3, "nb": 3, "nc": 3, "e": 4, "z": 4, "ne": 5, "nz": 5, "be": 6,
    "na": 6, "a": 7, "nbe": 7, "s": 8, "ns": 9, "p": 10, "pe": 10, "np": 11, "po": 11, "l": 12, "nge": 12, "ge": 13,
    "nl": 13, "le": 14, "ng": 14, "g": 15, "nle": 15,
}
LOOPS = {"loopne": 0xE0, "loopnz": 0xE0, "loope": 0xE1, "loopz": 0xE1, "loop": 0xE2, "jcxz": 0xE3}


def low_high(value):
    return [value & 0xFF, value >> 8 & 0xFF]


class Operand:
    """A register, a segment register, memory or a value. `size` is 1, 2, or None where nothing tells it."""

    def __init__(self, asm, text):
        self.text = text.strip()
        self.kind, self.size, self.code, self.prefix, self.rest = "value", None, 0, [], []
        words = self.text.lower().split(None, 1)
        self.far = self.short = False
        while len(words) == 2 and words[0] in ("byte", "word", "far", "short"):
            self.size = {"byte": 1, "word": 2}.get(words[0], self.size)
            self.far |= words[0] == "far"
            self.short |= words[0] == "short"
            self.text = self.text.split(None, 1)[1].strip()
            words = self.text.lower().split(None, 1)
        name = self.text.lower()
        for kind, names, size in (("reg", BYTES, 1), ("reg", WORDS, 2), ("seg", SEGMENTS, 2)):
            if name in names:
                self.kind, self.size, self.code = kind, size, names.index(name)
                return
        if name.startswith("[") and name.endswith("]"):
            self.kind = "mem"
            self.memory(asm, self.text[1:-1].strip())

    def memory(self, asm, text):
        m = re.match(r"(es|cs|ss|ds)\s*:", text, re.I)
        if m:
            self.prefix = [PREFIXES[m.group(1).lower() + ":"]]
            text = text[m.end():]
        found = []

        def take(match):
            found.append(match.group(1).lower())
            return ""

        rest = re.sub(r"(?:(?<=^)|\+)\s*\b(bx|bp|si|di)\b\s*(?=$|[-+])", take, text.strip(), flags=re.I).strip()
        rest = rest[1:].strip() if rest.startswith("+") else rest
        if not found:
            self.code, self.rest = 0x06, low_high(asm.word(rest))
            return
        key = tuple(sorted(found, key=["bx", "bp", "si", "di"].index))
        if key not in BASES:
            raise ValueError(f"no such address: [{text}]")
        self.code = BASES[key]
        if not rest and key != ("bp",):
            return
        value = asm.word(rest) if rest else 0
        if short(asm, rest or "0", value):
            self.code |= 0x40
            self.rest = [value & 0xFF]
        else:
            self.code |= 0x80
            self.rest = low_high(value)

    @property
    def rm(self):
        return self.kind in ("reg", "mem")

    def with_reg(self, reg):
        """The ModR/M byte with this in its register field, and what follows it."""
        return [(0xC0 if self.kind == "reg" else 0) | reg << 3 | self.code] + self.rest


def short(asm, text, value):
    """Whether a word's value goes in a byte that is extended by its sign. A name not known yet is taken to need a word."""
    places = asm.__dict__.setdefault("short_values", {})
    key = (asm.pc, text)
    if asm.passno == 1:
        names = re.findall(r"(?<![\w$'])[.A-Za-z_][\w.]*", re.sub(r"'.'|\$[0-9A-Fa-f]+|0[xX][0-9A-Fa-f]+", "0", text))
        known = all(n in ("lo", "hi") or (asm.scope + n if n.startswith(".") else n) in asm.symbols for n in names)
        places[key] = known and (value < 0x80 or value >= 0xFF80)
    elif places[key] and not (value < 0x80 or value >= 0xFF80):
        raise ValueError(f"{text} has grown since the first pass")
    return places[key]


def value_of(asm, text, size):
    return [asm.byte(text)] if size == 1 else low_high(asm.word(text))


def far_address(asm, text):
    depth = 0
    for at, ch in enumerate(text):
        depth += (ch in "([") - (ch in ")]")
        if ch == ":" and depth == 0:
            return low_high(asm.word(text[at + 1:])) + low_high(asm.word(text[:at]))
    return None


def near(asm, text, length):
    return low_high(asm.value(text) - (asm.pc + length))


def sized(ops):
    """The size that the operands agree on."""
    sizes = {o.size for o in ops if o.size}
    if len(sizes) != 1:
        raise ValueError("byte or word?" if not sizes else "operands of two sizes")
    return sizes.pop()


def two(asm, op, a, b):
    if op == "mov":
        if a.kind == "seg" and b.rm and b.size != 1:
            return b.prefix + [0x8E] + b.with_reg(a.code)
        if b.kind == "seg" and a.rm and a.size != 1:
            return a.prefix + [0x8C] + a.with_reg(b.code)
    if "seg" in (a.kind, b.kind):
        return None
    if op in ("shl", "sal", "shr", "sar", "rol", "ror", "rcl", "rcr") and a.rm:
        wide = sized([a]) - 1
        if b.kind == "reg":
            return a.prefix + [0xD2 | wide] + a.with_reg(SHIFTS[op]) if b.text.lower() == "cl" else None
        count = asm.byte(b.text)
        if b.text == "1":
            return a.prefix + [0xD0 | wide] + a.with_reg(SHIFTS[op])
        return a.prefix + [0xC0 | wide] + a.with_reg(SHIFTS[op]) + [count]
    if op in ("lea", "lds", "les", "bound"):
        if a.kind != "reg" or a.size != 2 or b.kind != "mem":
            return None
        return b.prefix + [{"lea": 0x8D, "lds": 0xC5, "les": 0xC4, "bound": 0x62}[op]] + b.with_reg(a.code)
    if op == "in" and a.kind == "reg" and a.code == 0:
        if b.text.lower() == "dx":
            return [0xEC | a.size - 1]
        return [0xE4 | a.size - 1, asm.byte(b.text)] if b.kind == "value" else None
    if op == "out" and b.kind == "reg" and b.code == 0:
        if a.text.lower() == "dx":
            return [0xEE | b.size - 1]
        return [0xE6 | b.size - 1, asm.byte(a.text)] if a.kind == "value" else None
    if op == "enter" and a.kind == b.kind == "value":
        return [0xC8] + low_high(asm.word(a.text)) + [asm.byte(b.text)]
    if op not in ALU + ["mov", "test", "xchg"] or not a.rm:
        return None
    size = sized([a, b])
    wide = size - 1
    if b.kind == "value":
        if op == "mov":
            if a.kind == "reg":
                return [0xB0 | wide << 3 | a.code] + value_of(asm, b.text, size)
            return a.prefix + [0xC6 | wide] + a.with_reg(0) + value_of(asm, b.text, size)
        if op == "test":
            if a.kind == "reg" and a.code == 0:
                return [0xA8 | wide] + value_of(asm, b.text, size)
            return a.prefix + [0xF6 | wide] + a.with_reg(0) + value_of(asm, b.text, size)
        if op == "xchg":
            return None
        number = ALU.index(op)
        if size == 2 and short(asm, b.text, asm.word(b.text)):
            return a.prefix + [0x83] + a.with_reg(number) + [asm.word(b.text) & 0xFF]
        if a.kind == "reg" and a.code == 0:
            return [number << 3 | 4 | wide] + value_of(asm, b.text, size)
        return a.prefix + [0x80 | wide] + a.with_reg(number) + value_of(asm, b.text, size)
    if a.kind == b.kind == "mem":
        return None
    if op == "mov" and {a.kind, b.kind} == {"reg", "mem"}:
        reg, mem = (a, b) if a.kind == "reg" else (b, a)
        if reg.code == 0 and mem.code == 6:  # the accumulator and an address without registers
            return mem.prefix + [(0xA0 if a is reg else 0xA2) | wide] + mem.rest
    if op == "xchg" and a.kind == b.kind == "reg" and size == 2 and 0 in (a.code, b.code):
        return [0x90 | a.code | b.code]
    base = {"mov": 0x88, "test": 0x84, "xchg": 0x86}.get(op)
    if base is None:
        base = ALU.index(op) << 3
    if b.kind == "reg":
        return a.prefix + [base | wide] + a.with_reg(b.code)
    if op in ("test", "xchg"):
        return b.prefix + [base | wide] + b.with_reg(a.code)
    return b.prefix + [base | 2 | wide] + b.with_reg(a.code)


def one(asm, op, a):
    if op in ("jmp", "call"):
        code = {"jmp": 4, "call": 2}[op]
        if a.kind == "value":
            if a.far:
                return [{"jmp": 0xEA, "call": 0x9A}[op]] + (far_address(asm, a.text) or [])
            if a.short:
                return [0xEB, asm.relative(a.text, 2)] if op == "jmp" else None
            return [{"jmp": 0xE9, "call": 0xE8}[op]] + near(asm, a.text, 3)
        if a.rm and a.size != 1 and (a.kind == "mem" or not a.far):
            return a.prefix + [0xFF] + a.with_reg(code + a.far)
        return None
    if op in ("push", "pop"):
        push = op == "push"
        if a.kind == "seg":
            return None if op == "pop" and a.code == 1 else [(0x06 if push else 0x07) | a.code << 3]
        if a.kind == "reg" and a.size == 2:
            return [(0x50 if push else 0x58) | a.code]
        if a.kind == "mem" and a.size != 1:
            return a.prefix + ([0xFF] + a.with_reg(6) if push else [0x8F] + a.with_reg(0))
        if a.kind == "value" and push:
            value = asm.word(a.text)
            return [0x6A, value & 0xFF] if short(asm, a.text, value) else [0x68] + low_high(value)
        return None
    if op in ("inc", "dec") and a.rm:
        number = int(op == "dec")
        if a.kind == "reg" and a.size == 2:
            return [0x40 | number << 3 | a.code]
        return a.prefix + [0xFE | sized([a]) - 1] + a.with_reg(number)
    if op in ONE and a.rm:
        return a.prefix + [0xF6 | sized([a]) - 1] + a.with_reg(ONE[op])
    if a.kind == "value":
        if op == "int":
            return [0xCD, asm.byte(a.text)]
        if op in ("ret", "retf"):
            return [0xC2 if op == "ret" else 0xCA] + low_high(asm.word(a.text))
    return None


def assemble(asm, op, args):
    if op in PREFIXES:
        # The rest of the line is an instruction of its own. asm.py has cut it at its commas.
        inner, _, rest = ",".join(args).partition(" ")
        if not inner:
            return [PREFIXES[op]]
        from asm import split_args  # only here: asm.py itself brings this file in
        asm.pc += 1  # so that jumps and `$` count from where the instruction is
        try:
            code = assemble(asm, inner.lower(), split_args(rest))
        finally:
            asm.pc -= 1
        return None if code is None else [PREFIXES[op]] + code
    if not args:
        return PLAIN.get(op) or {"ret": [0xC3], "retf": [0xCB]}.get(op)
    if op in LOOPS:
        return [LOOPS[op], asm.relative(args[0], 2)]
    if op[0] == "j" and op[1:] in CONDITIONS:
        return [0x70 | CONDITIONS[op[1:]], asm.relative(args[0], 2)]
    ops = [Operand(asm, a) for a in args]
    if len(ops) == 1:
        return one(asm, op, ops[0])
    if op == "imul" and ops[0].kind == "reg" and ops[0].size == 2 and ops[-1].kind == "value" and len(ops) <= 3:
        source = ops[1] if len(ops) == 3 else ops[0]
        if not source.rm or source.size == 1:
            return None
        value = asm.word(ops[-1].text)
        code = [value & 0xFF] if short(asm, ops[-1].text, value) else low_high(value)
        return source.prefix + [0x6B if len(code) == 1 else 0x69] + source.with_reg(ops[0].code) + code
    return two(asm, op, *ops) if len(ops) == 2 else None
