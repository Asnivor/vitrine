// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Exidy Sorcerer (1979): a Z80 home computer with 16-48K of RAM, a 64 x 30 character display whose
// character generator is partly in RAM (for user-defined graphics), an 8K ROM-PAC cartridge slot, and a
// cassette interface driven by an AY-3-1015 UART. The Sorcerer II differs only in its monitor ROM.
[[nodiscard]] const emu::CoreFactory& sorcerer_factory();

} // namespace vitrine::cores
