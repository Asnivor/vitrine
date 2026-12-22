// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace vitrine::devices::apple_disk {

// A 2IMG file's header: a disk image of any size with its sector order, write protection and volume number, and
// after the data a comment and the creator's own chunk, which are kept as they are.
struct TwoImg {
  enum class Order : std::uint8_t { Dos = 0, ProDos = 1, Nibbles = 2 };

  Order order = Order::ProDos;
  bool write_protected = false;
  std::size_t start = 0; // the data, from the start of the file
  std::size_t length = 0;

  // Nothing if the file does not start with "2IMG". Throws std::runtime_error if it does but its data is not all there.
  static std::optional<TwoImg> parse(std::span<const std::uint8_t> file);
};

} // namespace vitrine::devices::apple_disk
