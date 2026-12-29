// SPDX-License-Identifier: GPL-3.0-or-later AND MIT
// Copyright (C) 2026 Vitrine contributors
// Derived from: ares @ 620acad1fa thirdparty/qon/qoi2.h, Copyright (c) 2025 Roger Sanders, based on QOI,
// Copyright (c) 2021 Dominic Szablewski

#pragma once

#include <cstdint>
#include <span>

namespace vitrine::devices::optical {

// A picture packed as QOI2, without its header, into dots of red, green and blue. False if the data ends before `out`
// is full; the rest of it stays as it was.
bool unpack_qoi2(std::span<const std::uint8_t> packed, std::span<std::uint8_t> out);

} // namespace vitrine::devices::optical
