# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Generates the 65C12 (65SC02-family CMOS) decoder from the NMOS one.

Reads src/devices/cpu/m6502/m6502_nmos.inl (convert_m6502.py's output) and writes m6502_cmos.inl:
every documented NMOS instruction the CMOS part runs unchanged is copied, and the rest is given here,
cycle by cycle, in the same style. The bus activity of each cycle follows Tom Harte's SingleStepTests
for the Synertek 65C02 (the 65SC02 set, without the Rockwell bit instructions, as the BBC Master's
65C12 is), which the device's tests run.

    python tools/porting/gen_m6502_cmos.py
"""
import pathlib
import re

DIR = pathlib.Path(__file__).resolve().parents[2] / "src/devices/cpu/m6502"
NMOS = (DIR / "m6502_nmos.inl").read_text(encoding="utf-8")

# ---- the NMOS decoder, split into instructions ----
blocks = {}
cur = None
for line in NMOS.splitlines():
    m = re.match(r"\s*/\* (.*) \*/\s*$", line)
    if m:
        cur = {"name": m.group(1).strip(), "cases": []}
        continue
    m = re.match(r"\s*case \(0x([0-9A-F]{2})<<3\)\|(\d): (.*)$", line)
    if m:
        op = int(m.group(1), 16)
        blocks.setdefault(op, cur)
        cur["cases"].append(re.sub(r"break;$", "", m.group(3)))

GD = "M6502_GD()"


def body(code):
    return code


# ---- addressing modes: lists of cycle bodies; `last` is the final cycle's operation ----
def imm(last):
    return ["M6502_SA(PC++);", last]


def zp(last):
    return ["M6502_SA(PC++);", "M6502_SA(M6502_GD());", last]


def zpx(last, reg="X"):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", f"M6502_SA((AD+{reg})&0x00FF);", last]


def abs_(last):
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", "M6502_SA((M6502_GD()<<8)|AD);", last]


def absi_read(last, reg):
    # a page crossed: the CMOS part reads the last operand byte again, not the wrong page
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();",
            f"AD|=M6502_GD()<<8;if((AD^(AD+{reg}))&0xFF00){{M6502_SA(PC-1);}}else{{M6502_SA(AD+{reg});IR++;}}",
            f"M6502_SA(AD+{reg});", last]


def izy_read(last):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "M6502_SA((AD+1)&0xFF);AD=M6502_GD();",
            "AD|=M6502_GD()<<8;if((AD^(AD+Y))&0xFF00){M6502_SA(PC-1);}else{M6502_SA(AD+Y);IR++;}",
            "M6502_SA(AD+Y);", last]


def izx(last):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "AD=(AD+X)&0xFF;M6502_SA(AD);",
            "M6502_SA((AD+1)&0xFF);AD=M6502_GD();", "M6502_SA((M6502_GD()<<8)|AD);", last]


def izp(last):
    # (zp): the CMOS mode
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "M6502_SA((AD+1)&0xFF);AD=M6502_GD();",
            "M6502_SA((M6502_GD()<<8)|AD);", last]


# stores: the effective address on the cycle before the write is computed; a write never crosses early
def st_zp(reg):
    return ["M6502_SA(PC++);", f"M6502_SA(M6502_GD());M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


def st_zpx(reg, idx="X"):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);",
            f"M6502_SA((AD+{idx})&0x00FF);M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


def st_abs(reg):
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();",
            f"M6502_SA((M6502_GD()<<8)|AD);M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


def st_absi(reg, idx):
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", "AD|=M6502_GD()<<8;M6502_SA(PC-1);",
            f"M6502_SA(AD+{idx});M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


def st_izy(reg):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "M6502_SA((AD+1)&0xFF);AD=M6502_GD();",
            "AD|=M6502_GD()<<8;M6502_SA(PC-1);", f"M6502_SA(AD+Y);M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


def st_izx(reg):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "AD=(AD+X)&0xFF;M6502_SA(AD);",
            "M6502_SA((AD+1)&0xFF);AD=M6502_GD();", f"M6502_SA((M6502_GD()<<8)|AD);M6502_SD({reg});M6502_WR();",
            "M6502_FETCH();"]


def st_izp(reg):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "M6502_SA((AD+1)&0xFF);AD=M6502_GD();",
            f"M6502_SA((M6502_GD()<<8)|AD);M6502_SD({reg});M6502_WR();", "M6502_FETCH();"]


# read-modify-write: the CMOS part reads the operand twice, then writes once. `op` turns AD into the
# value to write (and sets the flags).
def rmw_tail(op):
    return ["AD=M6502_GD();", f"{op}M6502_SD(AD);M6502_WR();", "M6502_FETCH();"]


def rmw_zp(op):
    return ["M6502_SA(PC++);", "M6502_SA(M6502_GD());"] + rmw_tail(op)


def rmw_zpx(op):
    return ["M6502_SA(PC++);", "AD=M6502_GD();M6502_SA(AD);", "M6502_SA((AD+X)&0x00FF);"] + rmw_tail(op)


def rmw_abs(op):
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", "M6502_SA((M6502_GD()<<8)|AD);"] + rmw_tail(op)


def rmw_absx(op, always_extra):
    third = ("AD|=M6502_GD()<<8;M6502_SA(PC-1);" if always_extra else
             "AD|=M6502_GD()<<8;if((AD^(AD+X))&0xFF00){M6502_SA(PC-1);}else{M6502_SA(AD+X);IR++;}")
    return ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", third, "M6502_SA(AD+X);"] + rmw_tail(op)


# ADC and SBC: in decimal mode one more cycle, on which the bus reads the operand's address again (the
# immediate forms: a fixed address, as the Synertek part shows)
def arith(fn, decimal_address=None):
    if decimal_address is None:
        return [f"{fn}(M6502_GD());if(P&M6502_DF){{}}else{{M6502_FETCH();}}", "M6502_FETCH();"]
    return [f"{fn}(M6502_GD());if(P&M6502_DF){{M6502_SA({decimal_address});}}else{{M6502_FETCH();}}", "M6502_FETCH();"]


def with_arith(mode_fn, fn, imm_address=None):
    cycles = mode_fn("@")
    tail = arith(fn, imm_address)
    return cycles[:-1] + tail


ops = {}


def define(op, name, cycles):
    ops[op] = (name, cycles)


LOGIC = {"ORA": "A|=M6502_GD();M6502_NZ(A);M6502_FETCH();",
         "AND": "A&=M6502_GD();M6502_NZ(A);M6502_FETCH();",
         "EOR": "A^=M6502_GD();M6502_NZ(A);M6502_FETCH();",
         "LDA": "A=M6502_GD();M6502_NZ(A);M6502_FETCH();",
         "CMP": "cmp(A, M6502_GD());M6502_FETCH();"}
BASES = {"ORA": 0x00, "AND": 0x20, "EOR": 0x40, "ADC": 0x60, "LDA": 0xA0, "CMP": 0xC0, "SBC": 0xE0}

for name, base in BASES.items():
    if name in ("ADC", "SBC"):
        fn = "adc_cmos" if name == "ADC" else "sbc_cmos"
        define(base + 0x01, f"{name} (zp,X)", with_arith(izx, fn))
        define(base + 0x05, f"{name} zp", with_arith(zp, fn))
        define(base + 0x09, f"{name} #", with_arith(imm, fn, "0x0056" if name == "ADC" else "0x0000"))
        define(base + 0x0D, f"{name} abs", with_arith(abs_, fn))
        define(base + 0x11, f"{name} (zp),Y", with_arith(izy_read, fn))
        define(base + 0x12, f"{name} (zp)", with_arith(izp, fn))
        define(base + 0x15, f"{name} zp,X", with_arith(zpx, fn))
        define(base + 0x19, f"{name} abs,Y", with_arith(lambda last: absi_read(last, "Y"), fn))
        define(base + 0x1D, f"{name} abs,X", with_arith(lambda last: absi_read(last, "X"), fn))
    else:
        last = LOGIC[name]
        define(base + 0x11, f"{name} (zp),Y", izy_read(last))
        define(base + 0x12, f"{name} (zp)", izp(last))
        define(base + 0x19, f"{name} abs,Y", absi_read(last, "Y"))
        define(base + 0x1D, f"{name} abs,X", absi_read(last, "X"))

define(0xBC, "LDY abs,X", absi_read("Y=M6502_GD();M6502_NZ(Y);M6502_FETCH();", "X"))
define(0xBE, "LDX abs,Y", absi_read("X=M6502_GD();M6502_NZ(X);M6502_FETCH();", "Y"))

# stores
define(0x91, "STA (zp),Y", st_izy("A"))
define(0x92, "STA (zp)", st_izp("A"))
define(0x99, "STA abs,Y", st_absi("A", "Y"))
define(0x9D, "STA abs,X", st_absi("A", "X"))
define(0x64, "STZ zp", st_zp("0"))
define(0x74, "STZ zp,X", st_zpx("0"))
define(0x9C, "STZ abs", st_abs("0"))
define(0x9E, "STZ abs,X", st_absi("0", "X"))

# read-modify-write
SHIFTS = {"ASL": (0x00, "AD=asl(AD);"), "ROL": (0x20, "AD=rol(AD);"), "LSR": (0x40, "AD=lsr(AD);"),
          "ROR": (0x60, "AD=ror(AD);")}
for name, (base, op) in SHIFTS.items():
    define(base + 0x06, f"{name} zp", rmw_zp(op))
    define(base + 0x16, f"{name} zp,X", rmw_zpx(op))
    define(base + 0x0E, f"{name} abs", rmw_abs(op))
    define(base + 0x1E, f"{name} abs,X", rmw_absx(op, False))
INCDEC = {"DEC": (0xC0, "AD--;M6502_NZ(AD);"), "INC": (0xE0, "AD++;M6502_NZ(AD);")}
for name, (base, op) in INCDEC.items():
    define(base + 0x06, f"{name} zp", rmw_zp(op))
    define(base + 0x16, f"{name} zp,X", rmw_zpx(op))
    define(base + 0x0E, f"{name} abs", rmw_abs(op))
    define(base + 0x1E, f"{name} abs,X", rmw_absx(op, True))
TSB = "if(A&AD){P&=~M6502_ZF;}else{P|=M6502_ZF;}AD|=A;"
TRB = "if(A&AD){P&=~M6502_ZF;}else{P|=M6502_ZF;}AD&=~A;"
define(0x04, "TSB zp", rmw_zp(TSB))
define(0x0C, "TSB abs", rmw_abs(TSB))
define(0x14, "TRB zp", rmw_zp(TRB))
define(0x1C, "TRB abs", rmw_abs(TRB))

# the accumulator, the stack, BIT
define(0x1A, "INC A", ["M6502_SA(PC);", "A++;M6502_NZ(A);M6502_FETCH();"])
define(0x3A, "DEC A", ["M6502_SA(PC);", "A--;M6502_NZ(A);M6502_FETCH();"])
define(0x5A, "PHY", ["M6502_SA(PC);", "M6502_SAD(0x0100|S--,Y);M6502_WR();", "M6502_FETCH();"])
define(0xDA, "PHX", ["M6502_SA(PC);", "M6502_SAD(0x0100|S--,X);M6502_WR();", "M6502_FETCH();"])
define(0x7A, "PLY", ["M6502_SA(PC);", "M6502_SA(0x0100|S++);", "M6502_SA(0x0100|S);",
                     "Y=M6502_GD();M6502_NZ(Y);M6502_FETCH();"])
define(0xFA, "PLX", ["M6502_SA(PC);", "M6502_SA(0x0100|S++);", "M6502_SA(0x0100|S);",
                     "X=M6502_GD();M6502_NZ(X);M6502_FETCH();"])
define(0x89, "BIT #", imm("if(A&M6502_GD()){P&=~M6502_ZF;}else{P|=M6502_ZF;}M6502_FETCH();"))
define(0x34, "BIT zp,X", zpx("bit(M6502_GD());M6502_FETCH();"))
define(0x3C, "BIT abs,X", absi_read("bit(M6502_GD());M6502_FETCH();", "X"))

# jumps and branches (JMP (abs): the wrong page read first, as the NMOS part takes it, then the right one)
define(0x6C, "JMP (abs)", ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", "AD|=M6502_GD()<<8;M6502_SA(AD);",
                           "M6502_SA((M6502_GA()&0xFF00)|((M6502_GA()+1)&0xFF));AD=M6502_GD();",
                           "if((M6502_GA()&0xFF)==0){M6502_SA(M6502_GA()+0x100);}",
                           "PC=(M6502_GD()<<8)|AD;M6502_FETCH();"])
define(0x7C, "JMP (abs,X)", ["M6502_SA(PC++);", "M6502_SA(PC++);AD=M6502_GD();", "AD|=M6502_GD()<<8;M6502_SA(PC-2);",
                             "M6502_SA(AD+X);", "M6502_SA(AD+X+1);AD=M6502_GD();",
                             "PC=(M6502_GD()<<8)|AD;M6502_FETCH();"])
define(0x80, "BRA #", ["M6502_SA(PC++);",
                       "M6502_SA(PC);AD=PC+static_cast<std::int8_t>(M6502_GD());",
                       "M6502_SA((PC&0xFF00)|(AD&0x00FF));if((AD&0xFF00)==(PC&0xFF00)){PC=AD;irq_pip>>=1;nmi_pip>>=1;M6502_FETCH();};",
                       "PC=AD;M6502_FETCH();"])

# the opcodes the 65C12 leaves undefined: no-operations. Columns 3, 7, B and F are one byte, one cycle
# (as Dormann's 65C02 test checks, built as b2 builds it for the Master's 65C12; Harte's Synertek set
# makes x7 and xF longer, and CB and DB other things); the rest take their column's bus activity. A
# one-cycle NOP runs into the next instruction with no interrupt poll between them: an IRQ or NMI waits
# until after that instruction (b2's NOP1 test, on a real Master: every one of them "delayed").
for op in range(256):
    lo, hi = op & 0x0F, op >> 4
    if op in ops:
        continue
    if lo == 0x2 and op not in (0xA2, 0x12, 0x32, 0x52, 0x72, 0x92, 0xB2, 0xD2, 0xF2):
        define(op, "NOP # (undefined)", ["M6502_SA(PC++);", "M6502_FETCH();"])
    elif lo in (0x3, 0x7, 0xB, 0xF):
        define(op, "NOP (undefined, one cycle)", ["no_poll_=true;M6502_FETCH();"])
    elif op == 0x44:
        define(op, "NOP zp (undefined)", zp("M6502_FETCH();"))
    elif op in (0x54, 0xD4, 0xF4):
        define(op, "NOP zp,X (undefined)", zpx("M6502_FETCH();"))
    elif op in (0x5C, 0xDC, 0xFC):
        define(op, "NOP abs (undefined)", ["M6502_SA(PC++);", "M6502_SA(PC++);", "M6502_SA(PC-1);",
                                           "M6502_FETCH();"])

# ---- the documented NMOS instructions the 65C12 runs as they are ----
UNCHANGED = []
for op in range(256):
    if op in ops:
        continue
    b = blocks[op]
    if "undoc" in b["name"] or "INVALID" in b["name"]:
        raise SystemExit(f"opcode {op:02X} ({b['name']}) has no CMOS definition")
    UNCHANGED.append(op)

out = ["""// SPDX-License-Identifier: Zlib AND GPL-3.0-or-later
// Copyright (c) 2018 Andre Weissflog
// Derived from: floooh/chips @ 7ef8776f63 m6502.h (the generated instruction decoder), zlib licence (see m6502.h)
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// GENERATED by tools/porting/gen_m6502_cmos.py: do not edit by hand. The 65C12's decoder: the NMOS
// instructions it runs unchanged, copied, and its own, in the same one-case-a-cycle style."""]
for op in range(256):
    if op in ops:
        name, cycles = ops[op]
        if op == 0x00:
            pass
    else:
        name, cycles = blocks[op]["name"], list(blocks[op]["cases"])
        if op == 0x00:
            # BRK and the interrupts: the CMOS part clears D as it takes the vector
            cycles = [c.replace("P|=(M6502_IF|M6502_BF);", "P|=(M6502_IF|M6502_BF);P&=~M6502_DF;") for c in cycles]
    if len(cycles) > 8:
        raise SystemExit(f"opcode {op:02X} has {len(cycles)} cycles")
    out.append(f"    /* {name} */")
    for i, c in enumerate(cycles):
        out.append(f"        case (0x{op:02X}<<3)|{i}: {c}break;")
(DIR / "m6502_cmos.inl").write_text("\n".join(out) + "\n", encoding="utf-8", newline="\n")
print(f"wrote m6502_cmos.inl: {len(ops)} CMOS definitions, {len(UNCHANGED)} copied")
