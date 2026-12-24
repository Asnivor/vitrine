// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "cores/ut88/models.h"
#include "devices/storage/tape/tape_block.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace vitrine::cores::ut88 {

// The files these machines' tapes are kept in.
[[nodiscard]] std::vector<std::string> tape_extensions();

// The bytes after a tape's leader, played at the speed the file's extension stands for.
// A file holds a program's addresses and bytes, and mostly the sum that its own machine wrote. It is played as the monitor
// that will read it expects: a machine's file has no speed of its own.
[[nodiscard]] std::vector<devices::TapeBlock> read_tape(std::span<const std::uint8_t> image, std::string_view name,
                                                        TapeKind kind);

} // namespace vitrine::cores::ut88
