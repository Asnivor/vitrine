# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""The 32-bit PowerPC as the 603 has it, for asm.py, in Motorola's spelling: `add r3,r4,r5`, `lwz r3,4(r4)`, `cmpwi cr1,r3,0`,
`rlwinm r3,r4,0,16,31`. A dot at the end records, as in `add. r3,r4,r5`.

`ldi r3,value` puts any 32-bit value into a register with lis and ori (eight bytes). `long` puts 32-bit values down, high
byte first, and `half` 16-bit ones. Branches take a label: b, bl, beq, bne, blt, ble, bgt, bge, bso, bns (with a field: `beq cr1,label`),
bdnz, bdz. mflr, mtctr and so on for the special registers with names; mfspr and mtspr take a number.
"""
import re
import sys

XO31 = {  # name: (code, the operands' order)
    "subfc": (8, "dab"), "addc": (10, "dab"), "subf": (40, "dab"), "neg": (104, "da"), "subfe": (136, "dab"), "adde": (138, "dab"),
    "subfze": (200, "da"), "addze": (202, "da"), "subfme": (232, "da"), "addme": (234, "da"), "mullw": (235, "dab"), "add": (266, "dab"),
    "divwu": (459, "dab"), "divw": (491, "dab"), "mulhwu": (11, "dab"), "mulhw": (75, "dab"),
    "slw": (24, "adb"), "cntlzw": (26, "ad"), "and": (28, "adb"), "andc": (60, "adb"), "nor": (124, "adb"), "eqv": (284, "adb"),
    "xor": (316, "adb"), "orc": (412, "adb"), "or": (444, "adb"), "nand": (476, "adb"), "srw": (536, "adb"), "sraw": (792, "adb"),
    "srawi": (824, "adb"), "extsh": (922, "ad"), "extsb": (954, "ad"),
    "lwzx": (23, "dab"), "lwzux": (55, "dab"), "lbzx": (87, "dab"), "stwx": (151, "dab"), "stbx": (215, "dab"), "lhzx": (279, "dab"),
    "lhax": (343, "dab"), "sthx": (407, "dab"), "lwarx": (20, "dab"), "stwcx": (150, "dab"), "lwbrx": (534, "dab"), "stwbrx": (662, "dab"),
    "lhbrx": (790, "dab"), "sthbrx": (918, "dab"), "lswi": (597, "dab"), "stswi": (725, "dab"), "lfdx": (599, "dab"), "stfdx": (727, "dab"),
    "stfiwx": (983, "dab"), "dcbst": (54, "ab"), "dcbf": (86, "ab"), "dcbz": (1014, "ab"), "icbi": (982, "ab"), "tlbie": (306, "b"),
    "tlbld": (978, "b"), "tlbli": (1010, "b"), "mfcr": (19, "d"), "mfmsr": (83, "d"), "mtmsr": (146, "d"), "mtsrin": (242, "db"),
    "mfsrin": (659, "db"),
}
PLAIN = {"sync": 0x7C0004AC, "eieio": 0x7C0006AC, "isync": 0x4C00012C, "tlbsync": 0x7C00046C, "rfi": 0x4C000064, "sc": 0x44000002, "nop": 0x60000000,
         "blr": 0x4E800020, "blrl": 0x4E800021, "bctr": 0x4E800420, "bctrl": 0x4E800421}
SIGNED = {"mulli": 7, "subfic": 8, "addic": 12, "addic.": 13, "addi": 14, "addis": 15}
LOGIC = {"ori": 24, "oris": 25, "xori": 26, "xoris": 27, "andi.": 28, "andis.": 29}
MEMORY = {"lwz": 32, "lwzu": 33, "lbz": 34, "lbzu": 35, "stw": 36, "stwu": 37, "stb": 38, "stbu": 39, "lhz": 40, "lhzu": 41, "lha": 42,
          "sth": 44, "sthu": 45, "lmw": 46, "stmw": 47, "lfs": 48, "lfd": 50, "lfdu": 51, "stfs": 52, "stfd": 54, "stfdu": 55}
CONDITIONS = {"lt": (12, 0), "gt": (12, 1), "eq": (12, 2), "so": (12, 3), "ge": (4, 0), "le": (4, 1), "ne": (4, 2), "ns": (4, 3)}
SPECIAL = {"xer": 1, "lr": 8, "ctr": 9, "dsisr": 18, "dar": 19, "dec": 22, "sdr1": 25, "srr0": 26, "srr1": 27, "sprg0": 272, "sprg1": 273,
           "sprg2": 274, "sprg3": 275, "pvr": 287, "dmiss": 976, "dcmp": 977, "hash1": 978, "hash2": 979, "imiss": 980, "icmp": 981,
           "rpa": 982, "hid0": 1008}
SPECIAL.update({f"{kind}bat{n}{half}": base + 2 * n + (half == "l") for kind, base in (("i", 528), ("d", 536)) for n in range(4) for half in "ul"})
CR_BITS = {"crnor": 33, "crandc": 129, "crxor": 193, "crnand": 225, "crand": 257, "creqv": 289, "crorc": 417, "cror": 449}
FLOAT = {  # name: (group, code, the operands' order)
    "fdivs": (59, 18, "dab"), "fsubs": (59, 20, "dab"), "fadds": (59, 21, "dab"), "fmuls": (59, 25, "dac"), "fmadds": (59, 29, "dacb"),
    "fmsubs": (59, 28, "dacb"), "fnmadds": (59, 31, "dacb"), "fdiv": (63, 18, "dab"), "fsub": (63, 20, "dab"), "fadd": (63, 21, "dab"),
    "fsel": (63, 23, "dacb"), "fmul": (63, 25, "dac"), "fmsub": (63, 28, "dacb"), "fmadd": (63, 29, "dacb"), "fnmsub": (63, 30, "dacb"),
    "fnmadd": (63, 31, "dacb"), "frsp": (63, 12, "db"), "fctiw": (63, 14, "db"), "fctiwz": (63, 15, "db"), "fneg": (63, 40, "db"),
    "fmr": (63, 72, "db"), "fnabs": (63, 136, "db"), "fabs": (63, 264, "db"), "mffs": (63, 583, "d"),
}
PLACES = {"d": 21, "a": 16, "b": 11, "c": 6}


def bad(asm, text):
    return sys.modules[type(asm).__module__].AsmError(text)  # asm.py is the main program, so it can't be imported


def field(asm, text):
    """A register's number, or a small number as itself."""
    match = re.fullmatch(r"(?:[rf]|cr)(\d+)", text.strip().lower())
    number = int(match.group(1)) if match else asm.value(text)
    if asm.passno > 1 and not 0 <= number < 32:
        raise bad(asm, f"{text!r} is no register or doesn't fit")
    return number & 31


def fields(asm, order, args):
    if len(order) != len(args):
        raise bad(asm, f"{len(order)} operands are needed")
    return sum(field(asm, text) << PLACES[place] for place, text in zip(order, args))


def value16(asm, text, signed):
    value = asm.value(text)
    if asm.passno > 1 and not (-0x8000 <= value < (0x8000 if signed else 0x10000)):
        raise bad(asm, f"{text!r} doesn't fit")
    return value & 0xFFFF


def branch(asm, args, link):
    distance = asm.value(args[-1]) - asm.pc
    if asm.passno > 1 and (distance % 4 or not -0x8000 <= distance < 0x8000):
        raise bad(asm, "too far")
    return distance & 0xFFFC | link


def compare_field(asm, args, count):
    return field(asm, args.pop(0)) << 23 if len(args) > count else 0


def encode(asm, op, args):
    args = [a.strip() for a in args]
    record = 0
    if op.endswith(".") and op not in ("addic.", "andi.", "andis."):
        op, record = op[:-1], 1
    if op == "stwcx":
        record = 1
    if op in PLAIN:
        return PLAIN[op]
    if op in SIGNED:
        return SIGNED[op] << 26 | fields(asm, "da", args[:2]) | value16(asm, args[2], op != "addis")
    if op in ("li", "lis"):
        return (14 if op == "li" else 15) << 26 | fields(asm, "d", args[:1]) | value16(asm, args[1], op == "li")
    if op in LOGIC:
        return LOGIC[op] << 26 | fields(asm, "ad", args[:2]) | value16(asm, args[2], False)
    if op in MEMORY:
        match = re.fullmatch(r"(.*)\(\s*(\w+)\s*\)", args[1])
        if not match:
            raise bad(asm, f"{args[1]!r} isn't memory")
        return MEMORY[op] << 26 | fields(asm, "da", [args[0], match.group(2)]) | (value16(asm, match.group(1), True) if match.group(1).strip() else 0)
    if op in ("b", "bl"):
        return 18 << 26 | (asm.value(args[0]) - asm.pc) & 0x03FFFFFC | (op == "bl")
    if op in ("bdnz", "bdz"):
        return 16 << 26 | (16 if op == "bdnz" else 18) << 21 | branch(asm, args, 0)
    if op[0] == "b" and op[1:3] in CONDITIONS and op[3:] in ("", "l", "lr"):
        when, bit = CONDITIONS[op[1:3]]
        if op[3:] == "lr":
            return 19 << 26 | when << 21 | (bit + (4 * field(asm, args[0]) if args else 0)) << 16 | 16 << 1
        bit += 4 * field(asm, args[0]) if len(args) > 1 else 0
        return 16 << 26 | when << 21 | bit << 16 | branch(asm, args, op[3:] == "l")
    if op in ("cmpwi", "cmplwi"):
        place = compare_field(asm, args, 2)
        return (11 if op == "cmpwi" else 10) << 26 | place | fields(asm, "a", args[:1]) | value16(asm, args[1], op == "cmpwi")
    if op in ("cmpw", "cmplw"):
        place = compare_field(asm, args, 2)
        return 31 << 26 | place | fields(asm, "ab", args) | (0 if op == "cmpw" else 32) << 1
    if op in ("fcmpu", "fcmpo"):
        place = compare_field(asm, args, 2)
        return 63 << 26 | place | fields(asm, "ab", args) | (0 if op == "fcmpu" else 32) << 1
    if op in ("mr", "not"):
        return 31 << 26 | fields(asm, "adb", [args[0], args[1], args[1]]) | (444 if op == "mr" else 124) << 1 | record
    if op in ("rlwinm", "rlwimi", "rlwnm"):
        code = {"rlwimi": 20, "rlwinm": 21, "rlwnm": 23}[op]
        return code << 26 | fields(asm, "adbc", args[:4]) | field(asm, args[4]) << 1 | record
    if op in ("slwi", "srwi"):
        by = asm.value(args[2])
        turn, first, last = (by, 0, 31 - by) if op == "slwi" else ((32 - by) & 31, by, 31)
        return 21 << 26 | fields(asm, "ad", args[:2]) | turn << 11 | first << 6 | last << 1 | record
    if op in CR_BITS:
        return 19 << 26 | fields(asm, "dab", args) | CR_BITS[op] << 1
    if op == "mcrf":
        return 19 << 26 | field(asm, args[0]) << 23 | field(asm, args[1]) << 18
    if op == "mtcrf":
        return 31 << 26 | asm.value(args[0]) << 12 | fields(asm, "d", args[1:]) | 144 << 1
    if op in ("mtsr", "mfsr"):
        segment, register = (args[0], args[1]) if op == "mtsr" else (args[1], args[0])
        return 31 << 26 | fields(asm, "d", [register]) | field(asm, segment) << 16 | (210 if op == "mtsr" else 595) << 1
    if op in ("mfspr", "mtspr", "mftb") or op[:2] in ("mf", "mt") and op[2:] in SPECIAL:
        if op == "mftb":
            number, register, code = 268, args[0], 371
        else:
            text = {"mfspr": args[-1], "mtspr": args[0]}.get(op, op[2:])
            number = SPECIAL[text] if text in SPECIAL else asm.value(text)
            register, code = args[-1] if op == "mtspr" else args[0], 339 if op[1] == "f" else 467
        return 31 << 26 | fields(asm, "d", [register]) | (number & 31) << 16 | number >> 5 << 11 | code << 1
    if op == "mtfsf":
        return 63 << 26 | asm.value(args[0]) << 17 | fields(asm, "b", args[1:]) | 711 << 1 | record
    if op in FLOAT:
        group, code, order = FLOAT[op]
        return group << 26 | fields(asm, order, args) | code << 1 | record
    if op.endswith("o") and op[:-1] in XO31:
        op, record = op[:-1], record | 0x400
    if op in XO31:
        code, order = XO31[op]
        return 31 << 26 | fields(asm, order, args) | code << 1 | record
    return None


def assemble(asm, op, args):
    op = op.lower()
    if op == "long":
        return [byte for text in args for byte in (asm.value(text) & 0xFFFFFFFF).to_bytes(4, "big")]
    if op == "half":
        return [byte for text in args for byte in (asm.value(text) & 0xFFFF).to_bytes(2, "big")]
    if op == "ldi":
        value = asm.value(args[1]) & 0xFFFFFFFF
        register = field(asm, args[0])
        words = [15 << 26 | register << 21 | value >> 16, 24 << 26 | register << 21 | register << 16 | value & 0xFFFF]
    else:
        word = encode(asm, op, args)
        if word is None:
            return None
        words = [word]
    if asm.pc % 4:
        raise bad(asm, "not at a word")
    return [byte for word in words for byte in word.to_bytes(4, "big")]
