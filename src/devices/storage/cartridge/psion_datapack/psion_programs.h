// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

namespace vitrine::devices {

// Whether an Organiser II pack (.opk) puts itself into the machine's menu when it is found.
[[nodiscard]] bool psion_pack_installs(std::span<const std::uint8_t> file);

// The program in the machine's own language, OPL, that the pack's others belong to: the one that leads to most of them.
// None if there are no programs, or the file isn't a pack.
[[nodiscard]] std::optional<std::string> psion_main_program(std::span<const std::uint8_t> file);

} // namespace vitrine::devices
