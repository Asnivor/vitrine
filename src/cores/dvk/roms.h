// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace vitrine::cores::dvk {

inline constexpr const char* kModel1 = "dvk-1";
inline constexpr const char* kModel2 = "dvk-2";
inline constexpr const char* kModel3 = "dvk-3";

// The firmware's names: the DVK-3's, then those of the two before it.
inline constexpr const char* kMonitorRom = "dvk.monitor";
inline constexpr const char* kTerminalRom0 = "dvk.ksm0";
inline constexpr const char* kTerminalRom1 = "dvk.ksm1";
inline constexpr const char* kTerminalFont = "dvk.ksm_font";
inline constexpr const char* kFirstMonitorRom = "dvk.monitor_vm1";
inline constexpr const char* kIe15Rom = "dvk.ie15";
inline constexpr const char* kIe15Font = "dvk.ie15_font";
inline constexpr const char* kBasicRom = "dvk.basic";
inline constexpr const char* kFocalRom = "dvk.focal";

// Throws when it isn't there or has another size.
std::vector<std::uint8_t> load_rom(const emu::CoreCreateParams& params, const char* id, std::size_t size);

} // namespace vitrine::cores::dvk
