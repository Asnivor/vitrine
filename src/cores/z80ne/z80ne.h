// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// Nuova Elettronica's Z80NE (Italy, 1979): a Z80 kit computer in cards, from the hex keypad and eight digits to the
// video card, the cassette, the floppy controller and the graphics video card. docs/z80ne.md.
[[nodiscard]] const emu::CoreFactory& z80ne_factory();

} // namespace vitrine::cores
