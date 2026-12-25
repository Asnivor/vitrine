// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/shared/matrix_keyboard.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::homelab {

// The keys that the HomeLab 2 has outside its matrix.
inline constexpr const char* kResetKey = "Key Reset";

[[nodiscard]] const std::vector<MatrixRow>& keyboard_rows(std::string_view model);

// The host keys of every model.
[[nodiscard]] std::map<std::string, std::string> keyboard_bindings();

} // namespace vitrine::cores::homelab
