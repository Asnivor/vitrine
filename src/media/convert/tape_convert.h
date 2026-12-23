// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "media/convert/convert.h"

namespace vitrine::media {

// The formats a tape can be written in, and those that suit this one.
[[nodiscard]] std::span<const Target> tape_targets();
[[nodiscard]] std::vector<const Target*> tape_targets_for(std::string_view format);
// As convert() for a disk. Throws std::runtime_error if the tape can't be played as a signal.
[[nodiscard]] Conversion convert_tape(std::string_view format, std::span<const std::uint8_t> data,
                                      std::string_view target);

} // namespace vitrine::media
