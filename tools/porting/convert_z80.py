# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Vitrine contributors
"""Mechanical C# -> C++ conversion of BizHawk's Z80AOpt method bodies.

Produces the .inl fragments in src/devices/cpu/z80/ that are #included inside the Z80 class template
body. Re-run it to carry an upstream fix across, then review the diff:

    python tools/porting/convert_z80.py <BizHawk checkout>
"""
import pathlib
import re
import sys

if len(sys.argv) != 2:
    raise SystemExit(__doc__)
SRC = pathlib.Path(sys.argv[1]) / "src/BizHawk.Emulation.Cores/CPUs/Z80AOpt"
OUT = pathlib.Path(__file__).resolve().parents[2] / "src/devices/cpu/z80"

CAST_TYPES = ("ushort", "byte", "int", "bool", "uint", "short", "sbyte", "long")


def read(name):
    return (SRC / name).read_text(encoding="utf-8-sig")


def extract_method(text, name):
    m = re.search(r"(?m)^[ \t]*(?:public |private |internal )?(?:static )?void " + re.escape(name) + r"\(", text)
    if not m:
        raise SystemExit(f"method {name} not found")
    start = m.start()
    brace = text.index("{", m.end())
    depth = 0
    i = brace
    while True:
        c = text[i]
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                break
        i += 1
    return text[start:i + 1]


def all_methods(text):
    names = re.findall(r"(?m)^[ \t]*(?:public |private )void (\w+)\(", text)
    return [extract_method(text, n) for n in names]


def match_paren(s, i):
    """s[i] == '(' ; return index after the matching ')'."""
    depth = 0
    while i < len(s):
        if s[i] == "(":
            depth += 1
        elif s[i] == ")":
            depth -= 1
            if depth == 0:
                return i + 1
        i += 1
    raise ValueError("unbalanced: " + s)


def convert_casts(s):
    pat = re.compile(r"\((" + "|".join(CAST_TYPES) + r")\)\s*")
    while True:
        m = pat.search(s)
        if not m:
            return s
        t = m.group(1)
        j = m.end()
        if s[j] == "(":
            k = match_paren(s, j)
            operand = s[j + 1:k - 1]
        else:
            mm = re.match(r"-?[\w.]+(?:\[[^\]]*\])?(?:\([^()]*\))?", s[j:])
            k = j + mm.end()
            operand = s[j:k]
        s = s[:m.start()] + f"static_cast<{t}>({operand})" + s[k:]


def convert_body(code):
    # access modifiers
    code = re.sub(r"(?m)^([ \t]*)(?:public |private )void ", r"\1void ", code)
    # x.Bit(n)
    code = re.sub(r"(\b\w+(?:\[[^\]]+\])?)\.Bit\(([^)]+)\)", r"bit_of(\1, \2)", code)
    # Unsafe.Add sequencing: calls whose arguments are all micro-op operands
    ua = r"Unsafe\.Add\(ref ci0, instr_pntr\+\+\)"

    def seq(m):
        name = m.group(1)
        n = m.group(2).count("Unsafe.Add")
        args = ", ".join(f"a[{i}]" for i in range(n))
        return f"[&] {{ const auto a = take<{n}>(); {name}({args}); }}()"

    code = re.sub(r"(\w+)\(((?:" + ua + r")(?:, " + ua + r")+)\)", seq, code)
    code = re.sub(ua, "cur_instr[instr_pntr++]", code)
    code = convert_casts(code)
    return code


def dedent(code, tabs):
    out = []
    for line in code.splitlines():
        for _ in range(tabs):
            if line.startswith("\t"):
                line = line[1:]
        out.append(line.replace("\t", "  ") if line.strip() else "")
    return "\n".join(out)


HEADER = """// SPDX-License-Identifier: MIT AND GPL-3.0-or-later
// Copyright (c) BizHawk team
// Derived from: BizHawk (not upstream) src/BizHawk.Emulation.Cores/CPUs/Z80AOpt/{src}
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later
//
// Converted mechanically from the C# (tools/porting/convert_z80.py); included inside the Z80 class body.
// Keep it close to the original so upstream fixes can be carried across.

"""


def emit(name, src, methods):
    body = "\n\n".join(dedent(convert_body(m), 2) for m in methods)
    (OUT / name).write_text(HEADER.format(src=src) + body + "\n", encoding="utf-8", newline="\n")


ops = read("Operations.cs")
emit("z80_operations.inl", "Operations.cs", all_methods(ops))
emit("z80_tables_direct.inl", "Tables_Direct.cs", all_methods(read("Tables_Direct.cs")))
emit("z80_tables_indirect.inl", "Tables_Indirect.cs", all_methods(read("Tables_Indirect.cs")))
intr = read("Interrupts.cs")
emit("z80_interrupts.inl", "Interrupts.cs", [extract_method(intr, n) for n in ("NMI_", "INTERRUPT_0", "INTERRUPT_1", "INTERRUPT_2")])
emit("z80_decode.inl", "Execute.cs", [extract_method(read("Execute.cs"), "FetchInstruction")])
main = read("Z80A.cs")
emit("z80_execute.inl", "Z80A.cs", [extract_method(main, "ExecuteOne"), extract_method(main, "BlockRepeatFlags")])
print("ok")

# ---- fix-ups that are not worth a general rule ----
p = OUT / "z80_execute.inl"
s = p.read_text(encoding="utf-8")
for old, new in [
    ("""  // Bounds-check elimination for the per-cycle micro-op reads: take one ref to element 0
  // (a single bounds check) and index off it with Unsafe.Add (no per-access check). The
  // ref is re-derived every call, so it stays valid across savestate array replacement.
  // Indices are bounded by the instruction builders exactly as before, so this is safe.
  ref ushort ci0 = ref cur_instr[0];
""", ""),
    ("      TraceCallback?.Invoke(State());\n", "      if (TraceCallback) {\n        TraceCallback(nullptr);\n      }\n"),
    ("""      TraceCallback?.Invoke(new(disassembly: "====NMI====", registerInfo: string.Empty));\n""",
     """      if (TraceCallback) {\n        TraceCallback("====NMI====");\n      }\n"""),
    ("""      TraceCallback?.Invoke(new(disassembly: "====IRQ====", registerInfo: string.Empty));\n""",
     """      if (TraceCallback) {\n        TraceCallback("====IRQ====");\n      }\n"""),
    ("IFF1 = IFF2 = true;", "iff1 = iff2 = true;"),
    ("IFF1 = IFF2 = false;", "iff1 = iff2 = false;"),
    ("ushort src_t = PRE_SRC;", "src_t = PRE_SRC;"),
    ("ushort dest_t = cur_instr", "dest_t = cur_instr"),
]:
    if old not in s:
        raise SystemExit("fixup not found: " + old[:60])
    s = s.replace(old, new)
p.write_text(s, encoding="utf-8", newline="\n")
p = OUT / "z80_tables_direct.inl"
s = p.read_text(encoding="utf-8").replace("  //Console.WriteLine(TotalExecutedCycles);\n\n", "")
p.write_text(s, encoding="utf-8", newline="\n")
print("fixups ok")
