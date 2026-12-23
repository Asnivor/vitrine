// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace vitrine::emu {
class CoreFactory;
class SettingsValues;
} // namespace vitrine::emu

namespace vitrine::host {

// What its user would type to load and start a medium, from the moment the machine is switched on with it in place: a
// script for the Typist. Empty where the machine starts it by itself, or where Vitrine doesn't know.
// `name` is the file's, for its extension; `data` its contents.
[[nodiscard]] std::string loading_script(const emu::CoreFactory& factory, const emu::SettingsValues& sync,
                                         std::string_view name, std::span<const std::uint8_t> data);

} // namespace vitrine::host
