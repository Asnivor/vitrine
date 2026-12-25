// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vitrine contributors

#pragma once

#include "emu/state_archive.h"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace vitrine::cores::astrocade {

// What is in the cartridge slot, which the machine sees at 2000h-3FFFh: 2K to 8K of ROM; a modern board of 256K or
// 512K, whose lower half shows the last bank and whose upper half shows the bank that a read of its top addresses
// chose; or AstroBASIC, whose cartridge has a socket for a cassette recorder in the half its ROM leaves free.
class Cartridge {
public:
  static constexpr std::size_t kWindow = 0x2000;

  // Throws std::runtime_error for an image of no cartridge's size.
  static void check(std::span<const std::uint8_t> image);

  void insert(std::span<const std::uint8_t> image); // empty: none
  void reset() { bank_ = 0; }

  [[nodiscard]] bool has_tape_socket() const { return tape_socket_; }
  // `offset` is into the window. read() is the CPU's: it may switch the bank.
  [[nodiscard]] std::uint8_t peek(std::size_t offset) const;
  [[nodiscard]] std::uint8_t read(std::size_t offset);

  void sync_state(emu::StateArchive& archive);

private:
  std::vector<std::uint8_t> rom_;
  std::size_t selector_ = kWindow; // from here on a read chooses the bank; the window's end: there are none
  std::uint8_t bank_ = 0;
  bool tape_socket_ = false;
};

} // namespace vitrine::cores::astrocade
