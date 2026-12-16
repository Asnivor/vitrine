// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>

namespace vitrine::cores::pc88 {
std::span<const emu::FirmwareRequirement> firmware();
const std::array<const char*, 8>& chips(const std::string& model);
} // namespace vitrine::cores::pc88
