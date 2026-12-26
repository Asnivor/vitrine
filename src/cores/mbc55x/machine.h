// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstddef>
#include <memory>

namespace vitrine::cores::mbc55x {

constexpr const char* kFirmwareId = "mbc55x.rom-1.20";
constexpr std::size_t kRomBytes = 0x2000;

std::unique_ptr<emu::Core> make_machine(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::mbc55x
