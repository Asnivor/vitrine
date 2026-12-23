// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "devices/storage/snapshot/z80_registers.h"
#include "media/contents/contents.h"
#include "media/filesystems/tape/tape_list.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// What the readers of src/media/contents share.
namespace vitrine::media {

[[nodiscard]] std::string address(std::uint32_t value); // "&4000"
[[nodiscard]] std::string yes_no(bool value);

// Puts a part among the others as a file of its own.
void add_part(TapeFiles& files, std::string name, std::string kind, std::span<const std::uint8_t> bytes,
              std::string problem = {});
// Memory from `at` on: "memory-4000.bin", "&4000 to &7FFF".
void add_memory(TapeFiles& files, std::uint32_t at, std::span<const std::uint8_t> bytes);

void add_registers(std::vector<Fact>& facts, const devices::Z80Registers& registers);

} // namespace vitrine::media
