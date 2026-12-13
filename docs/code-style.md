# Code style

How Vitrine's C++ reads. `.clang-format` handles the layout (LLVM base, 2-space indent, 120 columns); this covers
what a formatter can't. The bar: **someone who knows the machine can follow the code without its datasheet open**.
When in doubt, match a mature neighbour. Good models are `src/devices/video/tms9918/`, `src/devices/video/v9938/`,
`src/cores/msx/msx.cpp` and `src/cores/pcw/pcw.cpp`.

Every worker brief (Codex, DeepSeek, a subagent) links this file and names the existing file to match. Code that
needs restyling before it can merge is unfinished.

## Names

- **Descriptive names.** `source_x`, `line_error`, `palette_colour()`, not `a`, `e`, `col()`. Single letters only for
  loop indices and conventional maths (`x`, `y`, `i`). No type aliases like `using U = std::uint8_t`: write
  `std::uint8_t`.
- **Members end in `_`** (`regs_`, `pos_`). Constants are `kName`. Types and enums are `PascalCase`, everything else
  `snake_case`.
- **Name the hardware's numbers.** Display modes, commands, register indices and block offsets get an enum or a
  `kName` constant (`kGraphic7`, `kLmmc`, `kSeconds`). Register *bits* stay as hex masks, each with a short comment
  naming the bit (`(regs_[1] & 0x40) != 0 // BL: the display on`). Use the datasheet's own mnemonics so it can be
  searched.
- **Keep control names, state section names and setting ids stable** once they exist: movies and states depend on
  them.

## Statements

- **One statement a line; braces on every `if`, `for` and `while`**, even one-liners.
- **Comparisons are explicit** on integers: `(value & 0x08) != 0`, not `value & 8`.
- **Casts are `static_cast`**, not `U(v)` or C casts.
- Pick the common type once instead of repeating a choice. For example, a machine with two video chips gets one
  helper or a small dispatch, not `(video_ ? video_->x() : vdp_.x())` on every line.

## Files

- A device or core with real logic is a **`.h` with the class and its comments, plus a `.cpp`** with the code. Only
  trivial accessors go in the header.
- **Tests are their own `.cpp`**, in the component's `tests/` folder and registered in `tests/CMakeLists.txt`. Never
  `#include` one component's tests into another's. A brief that adds a component allows the CMake edits that it
  needs.
- **Every device folder has a `README.md`**: what the part is, where it comes from, the model, and what isn't done.

## Comments

Write at the density of the TMS9918 and V9938 code:

- **A class comment**: what the part is and which machines use it. Say what it was written from (documents, and for
  ports the files), how time is modelled (the clock unit, who calls `run_to`), and what the output is.
- **Each register write, status bit and mode** gets a short note in the hardware's terms: `// R14 counts on in the
  modes with more than 16K`.
- **Every quirk says where the fact came from**: a document and page, a ROM address seen in a trace, or a test disk.
  "The Panasonic disk ROM pulses CR1 bit 0 after each 512-byte block (seen at ROM &79CA)" lets the next reader check
  it.
- Comments say *why* and *what the hardware does*, not what the next line of C++ does.
- UK English. The docs and comments say BizHawk, never AIHawk.

## Licence headers

Vitrine's own code:

```cpp
// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors
```

Code or data tables taken from another project keep its notice, then the `Derived from:` line, then Vitrine's
line ([licensing.md](licensing.md) rule 2). For example, the V9938 takes two tables from MAME:

```cpp
// SPDX-License-Identifier: BSD-3-Clause
// copyright-holders:Aaron Giles, Nathan Woods
// Derived from: MAME src/devices/video/v9938.cpp (the command engine's timing table and Graphic 7's sprite colours)
// Modifications: SPDX-License-Identifier: GPL-3.0-or-later, Copyright (C) 2026 Vitrine contributors
```

Never put two `SPDX-License-Identifier` lines one after the other with Vitrine's first; THIRD-PARTY-NOTICES and a
`licenses/` file go in the same commit.

## Before and after

From the MSX2 work (2026-12-13). The worker's V9938 was correct and well tested, but written like this:

```cpp
  int op = 0, logic = 0, sx = 0, sy = 0, dx = 0, dy = 0, nx = 0, ny = 0, ix = 0, iy = 0, count = 0, error = 0,
      credit = 0, format = 0;
  ...
    if (format < 6 || format > 14 || format == 12 || format % 2) {
      if (!(r[25] & 64))
        return;
```

and after the restyle:

```cpp
  int command_ = kStop;
  int logical_op_ = 0;           // R46's low nibble
  int source_x_ = 0, source_y_ = 0, dest_x_ = 0, dest_y_ = 0;
  int size_x_ = 0, size_y_ = 0;  // NX, NY (in bytes for the high-speed commands)
  ...
  if (!is_command_mode(command_mode_)) {
    if ((regs_[25] & 0x40) == 0) {
      return;
    }
    command_mode_ = kGraphic7; // the V9958's CMD: outside the bitmap modes, Graphic 7's coordinates
  }
```
