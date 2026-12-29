// SPDX-License-Identifier: GPL-2.0-or-later AND GPL-3.0-or-later
// Copyright (c) 1999-2016 Philip Kendall, Darren Salt, Witold Filipczyk
// Copyright (c) 2015 UB880D
// Copyright (c) 2016 Fredrick Meunier
// Derived from: Fuse @ be08653c4b tape.c (tape_load_trap, trap_load_block), fuse-emulator.sourceforge.net
// Modifications: Copyright (C) 2026 Vitrine contributors, GPL-3.0-or-later

#pragma once

namespace vitrine::cores::zx {

class SpectrumBase;

// Flash loading (Fuse's tape traps): when the 48K BASIC ROM's LD-BYTES reaches its first RET NZ
// (&056B) with a standard-speed ROM block next on a stopped tape, the block's bytes go straight into
// memory, the registers are left as the ROM would leave them, and the CPU returns through the RET at
// &05E2. The tape moves on to the next block. Anything else (a turbo or custom block, a part load, a
// playing tape) loads normally. Returns true if the block was loaded (PC is then &05E2).
bool flash_load(SpectrumBase& machine);

} // namespace vitrine::cores::zx
