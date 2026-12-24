// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <memory>
#include <span>

namespace vitrine::cores::radio86rk {

// The value of the core's "model" setting.
constexpr const char* kPartnerModel = "Partner 01.01";

// The Partner 01.01, the family's one with 64K, a floppy controller and a colour board.
[[nodiscard]] std::unique_ptr<emu::Core> make_partner(const emu::CoreCreateParams& params);
[[nodiscard]] std::span<const emu::FirmwareRequirement> partner_firmware();

} // namespace vitrine::cores::radio86rk
