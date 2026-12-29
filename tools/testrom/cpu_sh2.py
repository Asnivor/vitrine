# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Hitachi's SH-2, for asm.py: every instruction, in the maker's spelling (`mov.l @(4,r1),r0`, `cmp/eq #5,r0`).

A value from the program's own bytes is `mov.l @(label,pc),r1` (or mov.w, mova with r0), and its label has to be
aligned, by `align 4`. `long` puts 32-bit values down. r15 is also sp. The instruction after a jump is executed first.
"""
import re
import sys

# n and m are registers, i an immediate of eight bits, d a distance; the number after d is what it is counted in.
FORMS = """
0002 stc sr,n|0012 stc gbr,n|0022 stc vbr,n|0003 bsrf n|0023 braf n|0004 mov.b m,@(r0,n)|0005 mov.w m,@(r0,n)
0006 mov.l m,@(r0,n)|0007 mul.l m,n|0008 clrt|0018 sett|0028 clrmac|0009 nop|0019 div0u|0029 movt n|000A sts mach,n
001A sts macl,n|002A sts pr,n|000B rts|001B sleep|002B rte|000C mov.b @(r0,m),n|000D mov.w @(r0,m),n
000E mov.l @(r0,m),n|000F mac.l @m+,@n+|2000 mov.b m,@n|2001 mov.w m,@n|2002 mov.l m,@n|2004 mov.b m,@-n
2005 mov.w m,@-n|2006 mov.l m,@-n|2007 div0s m,n|2008 tst m,n|2009 and m,n|200A xor m,n|200B or m,n|200C cmp/str m,n
200D xtrct m,n|200E mulu.w m,n|200F muls.w m,n|3000 cmp/eq m,n|3002 cmp/hs m,n|3003 cmp/ge m,n|3004 div1 m,n
3005 dmulu.l m,n|3006 cmp/hi m,n|3007 cmp/gt m,n|3008 sub m,n|300A subc m,n|300B subv m,n|300C add m,n
300D dmuls.l m,n|300E addc m,n|300F addv m,n|4000 shll n|4010 dt n|4020 shal n|4001 shlr n|4011 cmp/pz n|4021 shar n
4002 sts.l mach,@-n|4012 sts.l macl,@-n|4022 sts.l pr,@-n|4003 stc.l sr,@-n|4013 stc.l gbr,@-n|4023 stc.l vbr,@-n
4004 rotl n|4024 rotcl n|4005 rotr n|4015 cmp/pl n|4025 rotcr n|4006 lds.l @n+,mach|4016 lds.l @n+,macl
4026 lds.l @n+,pr|4007 ldc.l @n+,sr|4017 ldc.l @n+,gbr|4027 ldc.l @n+,vbr|4008 shll2 n|4018 shll8 n|4028 shll16 n
4009 shlr2 n|4019 shlr8 n|4029 shlr16 n|400A lds n,mach|401A lds n,macl|402A lds n,pr|400B jsr @n|401B tas.b @n
402B jmp @n|400E ldc n,sr|401E ldc n,gbr|402E ldc n,vbr|400F mac.w @m+,@n+|6000 mov.b @m,n|6001 mov.w @m,n
6002 mov.l @m,n|6003 mov m,n|6004 mov.b @m+,n|6005 mov.w @m+,n|6006 mov.l @m+,n|6007 not m,n|6008 swap.b m,n
6009 swap.w m,n|600A negc m,n|600B neg m,n|600C extu.b m,n|600D extu.w m,n|600E exts.b m,n|600F exts.w m,n
"""
PLACED = """
1000 mov.l m,@(d4,n)|5000 mov.l @(d4,m),n|8000 mov.b r0,@(d1,M)|8100 mov.w r0,@(d2,M)|8400 mov.b @(d1,M),r0
8500 mov.w @(d2,M),r0
"""
WIDE = """
C000 mov.b r0,@(d1,gbr)|C100 mov.w r0,@(d2,gbr)|C200 mov.l r0,@(d4,gbr)|C400 mov.b @(d1,gbr),r0
C500 mov.w @(d2,gbr),r0|C600 mov.l @(d4,gbr),r0|8800 cmp/eq #i,r0|C300 trapa #i|C800 tst #i,r0|C900 and #i,r0
CA00 xor #i,r0|CB00 or #i,r0|CC00 tst.b #i,@(r0,gbr)|CD00 and.b #i,@(r0,gbr)|CE00 xor.b #i,@(r0,gbr)
CF00 or.b #i,@(r0,gbr)|7000 add #i,n|E000 mov #i,n
"""
BRANCHES = {"bt": 0x8900, "bf": 0x8B00, "bt/s": 0x8D00, "bf/s": 0x8F00, "bra": 0xA000, "bsr": 0xB000}
SIGNED = ("add", "mov", "cmp/eq")
REGISTER = r"(r1[0-5]|r[0-9]|sp)"


def pattern(text):
    names = []

    def part(match):
        names.append(match.group(0))
        return REGISTER if match.group(0) in "nmM" else "([^,()]+|\\([^,]*\\)[^,()]*)"

    out, at = "", 0
    for match in re.finditer(r"(?<![a-z0-9/])(d[124]|[nmMi])(?![a-z0-9])", text):
        out += re.escape(text[at:match.start()]) + part(match)
        at = match.end()
    return re.compile(out + re.escape(text[at:]) + "$", re.I), names


def read_forms(text):
    forms = {}
    for entry in filter(None, re.split(r"[|\n]", text)):
        code, _, rest = entry.partition(" ")
        op, _, operands = rest.partition(" ")
        forms.setdefault(op, []).append((int(code, 16), *pattern(operands)))
    return forms


TABLE = read_forms(FORMS + PLACED + WIDE)


def bad(asm, text):
    return sys.modules[type(asm).__module__].AsmError(text)  # asm.py is the main program, so it can't be imported


def number(text):
    return 15 if text.lower() == "sp" else int(text[1:])


def assemble(asm, op, args):
    if op == "long":
        out = []
        for a in args:
            out += (asm.value(a) & 0xFFFFFFFF).to_bytes(4, "big")
        return out
    if asm.pc & 1:
        raise bad(asm, "an instruction at an odd address")
    operands = ",".join(a.strip() for a in args)
    if op in BRANCHES:
        away = asm.value(operands) - (asm.pc + 4)
        most = 4096 if op in ("bra", "bsr") else 256
        if asm.passno == 2 and (away & 1 or not -most <= away < most):
            raise bad(asm, f"{operands} is {away} bytes away")
        return list((BRANCHES[op] | (away >> 1 & (most - 1))).to_bytes(2, "big"))
    from_here = re.match(r"@\((.*),pc\),(\w+)$", operands, re.I)
    if from_here and op in ("mov.w", "mov.l", "mova"):
        size = 2 if op == "mov.w" else 4
        away = asm.value(from_here.group(1)) - ((asm.pc + 4) & -size)
        if asm.passno == 2 and (away % size or not 0 <= away // size < 256):
            raise bad(asm, f"{from_here.group(1)} is {away} bytes away")
        code = {"mov.w": 0x9000, "mov.l": 0xD000, "mova": 0xC700}[op]
        return list((code | number(from_here.group(2)) << 8 | (away // size & 0xFF)).to_bytes(2, "big"))
    for code, form, names in TABLE.get(op, []):
        match = form.match(operands)
        if not match:
            continue
        for name, text in zip(names, match.groups()):
            if name in "nmM":
                code |= number(text) << (8 if name == "n" else 4)
            elif name == "i":
                code |= asm.byte(text, op in SIGNED)
            else:
                size, most = int(name[1]), 256 if "gbr" in operands.lower() else 16
                away = asm.value(text)
                if asm.passno == 2 and (away % size or not 0 <= away // size < most):
                    raise bad(asm, f"{text} can't be reached")
                code |= away // size & (most - 1)
        return list(code.to_bytes(2, "big"))
    return None
