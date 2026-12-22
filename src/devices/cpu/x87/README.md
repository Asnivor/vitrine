<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# x87

`X87` is the coprocessor of the x86 family: 8087, 80287, 80387, and the 80486's own. It works an instruction at a time.

| File | What |
|---|---|
| `x87.h`, `.cpp` | Registers, stack, exceptions, environment, clocks, and the instructions |
| `float80.h`, `.cpp` | 80-bit arithmetic, comparisons and conversions |
| `float80_functions.cpp` | Sine, cosine, tangent, arctangent, 2^x and logarithms |
| `uint128.h`, `float80_internal.h` | What those two are made of |

**No host floating point is used**, so results are the same bits from every compiler and on every platform. Movies need that.

## Using it

- With X86Core: the machine's `Link` has `X87* coprocessor()`. Where the machine turns coprocessor errors into an interrupt
  of its own, as an AT does with IRQ 13, it also has `processor_extension_error()`; otherwise they are exception 16.
- With an 8086 or V30: call `execute_on_bus()` from the machine's `escape()`, drive the CPU's TEST# line (`set_busy`) for
  `clocks()`, and take `error()` to the NMI, as a PC does.

## How exact

- Against the x87 unit of an AMD Ryzen 7 5800X, 12 million random instructions on random registers, control words and
  operands gave no difference in registers, tags, status or memory. The transcendental functions were allowed to
  differ in the last bit (theirs do from chip to chip), and in the C1 flag, which goes with it. 500 of the recordings
  are in `tests/`.
- Here, a transcendental result is worked out in 128 bits and rounded once. Angles are reduced with a pi of 66 bits,
  as on Intel's chips.
- Clocks are typical figures from Intel's manuals, not measured.

## Limits

- The 8087 and 80287 have no recordings to compare with. Their projective infinity, signalling NaNs, FENI, FDISI and
  FSETPM follow the manuals. They don't make "unnormal" numbers of their own from denormal ones, and FPTAN always leaves
  1 in ST(0), where theirs leaves a ratio of two numbers.
- FPTAN, FPATAN, F2XM1 and the logarithms take operands outside the 8087's narrower ranges, for which Intel leaves the
  result undefined.

Written for Vitrine from Intel's manuals; nothing is ported.
