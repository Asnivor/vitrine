// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Byte Attic's CERBERUS 2080 (2021) and CERBERUS 2100 (2023): a Z80 and a 65C02 sharing 64K of RAM, of which
// one runs at a time under CAT, the AVR controller, which also makes the text screen, reads the card and the
// keyboard and sounds the buzzer.
[[nodiscard]] const emu::CoreFactory& cerberus_factory();

} // namespace vitrine::cores
