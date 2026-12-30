// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

namespace vitrine::cores {

// The Agon Light of 2022 and its relatives: an eZ80 with an ESP32 for the picture, the sound and the keyboard.
[[nodiscard]] const emu::CoreFactory& agon_factory();

} // namespace vitrine::cores
