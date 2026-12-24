// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <array>
#include <cstddef>
#include <memory>

namespace vitrine::cores::apricot {

// The Portable's ROM: even bytes, odd bytes.
inline constexpr std::array<const char*, 2> kPortableFirmware = {"apricot.portable.low", "apricot.portable.high"};
inline constexpr std::array<const char*, 2> kPortableSha1 = {"c7ab0e5ced477802e37f9232b5673f276b8f5623",
                                                             "8418682dcc0c52416d7d851760fea44a3cf2f914"};
inline constexpr std::size_t kPortableRomBytes = 0x8000;

[[nodiscard]] std::unique_ptr<emu::Core> make_portable(const emu::CoreCreateParams& params);

} // namespace vitrine::cores::apricot
