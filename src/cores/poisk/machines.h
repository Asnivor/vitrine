// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/core.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::poisk {

// The two machines' parts that the factory puts together. Each throws std::runtime_error naming a file it lacks.
[[nodiscard]] std::unique_ptr<emu::Core> make_poisk1(const emu::CoreCreateParams& params);
[[nodiscard]] std::unique_ptr<emu::Core> make_ms1502(const emu::CoreCreateParams& params);

// A file of the firmware, which must have this size.
[[nodiscard]] std::vector<std::uint8_t> load_firmware(const emu::CoreCreateParams& params, const std::string& id,
                                                      std::size_t bytes);

} // namespace vitrine::cores::poisk
