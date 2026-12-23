// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstddef>
#include <memory>

namespace vitrine::cores::apricot {

// The F series' ROM: even bytes, odd bytes.
inline constexpr std::array<const char*, 2> kF1Firmware = {"apricot.f1.low", "apricot.f1.high"};
inline constexpr std::array<const char*, 2> kF1Sha1 = {"80b97f5b2111daf112c69b3f58d1541a4ba69da0",
                                                       "e62bed409eb3198f4848f85fccd171cd0745c7c0"};
inline constexpr std::size_t kF1RomBytes = 0x8000;

[[nodiscard]] std::unique_ptr<emu::Core> make_f1(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::apricot
