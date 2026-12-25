// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>
#include <span>

namespace vitrine::cores::spc1000 {

[[nodiscard]] std::unique_ptr<emu::Core> make_spc1500(const emu::CoreCreateParams& params);
[[nodiscard]] std::span<const emu::FirmwareRequirement> spc1500_firmware();

} // namespace vitrine::cores::spc1000
